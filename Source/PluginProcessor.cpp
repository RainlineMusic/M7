#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cstdlib>
#include <cmath>
static constexpr const char* registerType="R7Register";
juce::AudioProcessorValueTreeState::ParameterLayout R7Processor::makeLayout(){
 juce::AudioProcessorValueTreeState::ParameterLayout layout;
 for(auto& d:r7::descriptors){
  auto range=juce::NormalisableRange<float>(d.min,d.max,d.step);
  if(d.max>=4800||juce::String(d.id)=="rt")range.setSkewForCentre(std::sqrt(std::max(.01f,d.min)*d.max));
  layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{d.id,1},d.label,range,d.initial));
 }
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"input",1},"Input gain",juce::NormalisableRange<float>{-24,12,.1f},0));
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"wet",1},"Wet mix",juce::NormalisableRange<float>{0,100,.1f},100));
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"power",1},"Power",true));
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"motion",1},"Measured motion",true));
 return layout;
}
R7Processor::R7Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)),
 Thread("R7 kernel loader"),state(*this,nullptr,"R7State",makeLayout()){
 for(int i=0;i<r7::Count;++i)param[i]=state.getRawParameterValue(r7::descriptors[i].id);
 inGain=state.getRawParameterValue("input");wet=state.getRawParameterValue("wet");power=state.getRawParameterValue("power");motion=state.getRawParameterValue("motion");
}
R7Processor::~R7Processor(){releaseResources();}
r7::Params R7Processor::parameters()const{r7::Params p{};for(int i=0;i<r7::Count;++i)p[i]=param[i]->load(std::memory_order_relaxed);return p;}
float R7Processor::value(const char* id)const{auto* p=state.getRawParameterValue(id);return p?p->load(std::memory_order_relaxed):0.f;}
void R7Processor::setValue(const char* id,float x){
 if(auto* p=state.getParameter(id)){p->beginChangeGesture();p->setValueNotifyingHost(p->convertTo0to1(x));p->endChangeGesture();}
}
std::filesystem::path R7Processor::findBank(){
 if(auto* e=std::getenv("RAINLINE_R7_BANK")){std::filesystem::path p(e);if(std::filesystem::exists(p/"manifest.tsv"))return p;}
 auto app=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
 #if JUCE_MAC
 app=app.getChildFile("Application Support");
 #endif
 auto data=app.getChildFile("Rainline").getChildFile("R7").getChildFile("Bank");
 if(data.getChildFile("manifest.tsv").existsAsFile())return std::filesystem::path(data.getFullPathName().toStdString());
 #ifdef R7_DEV_BANK_DIR
 std::filesystem::path dev(R7_DEV_BANK_DIR);if(std::filesystem::exists(dev/"manifest.tsv"))return dev;
 #endif
 return {};
}
bool R7Processor::isBusesLayoutSupported(const BusesLayout& l)const{return l.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();}
void R7Processor::prepareToPlay(double rate,int maxBlock){
 releaseResources();fs=rate;block=std::max(1,maxBlock);fadeLength=std::max(1,int(fs*.1));fadeRemaining=0;
 for(auto* b:{&dry,&input,&newWet,&oldWet})b->setSize(2,block,false,true,false);
 gainSm.reset(fs,.02);wetSm.reset(fs,.02);onSm.reset(fs,.02);
 gainSm.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(inGain->load()));wetSm.setCurrentAndTargetValue(wet->load()/100.f);onSm.setCurrentAndTargetValue(power->load());
 workerLast=parameters();modelStatus.store(1);
 try{
  auto path=findBank();if(path.empty())throw std::runtime_error("Bank directory not found");
  bank=std::make_unique<r7::Bank>(path);active=prepareEngine(workerLast).release();setLatencySamples(active->engine->latency());modelStatus.store(active->measured?2:3);
  startThread(juce::Thread::Priority::low);
 }catch(...){bank.reset();modelStatus.store(0);setLatencySamples(0);}
}
void R7Processor::releaseResources(){
 signalThreadShouldExit();notify();stopThread(-1);
 delete pending.exchange(nullptr);delete retired.exchange(nullptr);delete old;old=nullptr;delete active;active=nullptr;bank.reset();modelStatus.store(0);
}
std::unique_ptr<R7Processor::Prepared> R7Processor::prepareEngine(const r7::Params& p){
 auto result=bank->build(p),variance=bank->build(p,true);
 auto engine=std::make_unique<r7::MotionEngine>(result.ir,variance.ir,fs,block);
 return std::make_unique<Prepared>(Prepared{p,result.measured,std::move(engine)});
}
void R7Processor::retire(Prepared* p)noexcept{
 if(p)retired.store(p,std::memory_order_release);
}
void R7Processor::run(){
 while(!threadShouldExit()){
  delete retired.exchange(nullptr,std::memory_order_acq_rel);
  auto p=parameters();
  if(p!=workerLast&&pending.load(std::memory_order_acquire)==nullptr){
   modelStatus.store(1);
   try{
    auto engine=prepareEngine(p);
    if(threadShouldExit())break;
    if(p!=parameters())continue; // never publish stale preset/automation values
    workerLast=p;pending.store(engine.release(),std::memory_order_release);
   }catch(...){workerLast=p;modelStatus.store(4);}
  }
  wait(25);
 }
 delete retired.exchange(nullptr,std::memory_order_acq_rel);
}
void R7Processor::processBlock(juce::AudioBuffer<float>& buffer,juce::MidiBuffer& midi){
 juce::ScopedNoDenormals denormals; midi.clear();
 if(buffer.getNumChannels()<2)return;
 if(isNonRealtime()&&bank){
  // Offline is allowed to wait: a render begun immediately after a preset change
  // must not print an old or half-crossfaded kernel.
  const auto wanted=parameters();
  if(!active||active->parameters!=wanted){
   try{
    std::unique_ptr<Prepared> next(pending.exchange(nullptr,std::memory_order_acq_rel));
    if(!next||next->parameters!=wanted)next=prepareEngine(wanted);
    delete old;old=nullptr;delete active;active=next.release();fadeRemaining=0;
    modelStatus.store(active->measured?2:3);
   }catch(...){modelStatus.store(4);}
  }else if(old){delete old;old=nullptr;fadeRemaining=0;}
  // Discard any duplicate ready engine from a concurrent background request.
  if(auto* duplicate=pending.exchange(nullptr,std::memory_order_acq_rel))delete duplicate;
  if(active&&active->parameters==wanted)modelStatus.store(active->measured?2:3);
 }else if(!old&&retired.load(std::memory_order_acquire)==nullptr){
  if(auto* prepared=pending.exchange(nullptr,std::memory_order_acq_rel)){
   if(prepared->parameters!=parameters()||(active&&prepared->parameters==active->parameters)){retire(prepared);if(active&&active->parameters==parameters())modelStatus.store(active->measured?2:3);}
   else{
    old=active;active=prepared;fadeRemaining=old?fadeLength:0;
    modelStatus.store(active->measured?2:3);
   }
  }
 }
 gainSm.setTargetValue(juce::Decibels::decibelsToGain(inGain->load()));wetSm.setTargetValue(wet->load()/100.f);onSm.setTargetValue(power->load());
 float pL=0,pR=0;
 for(int pos=0;pos<buffer.getNumSamples();pos+=block){
  int n=std::min(block,buffer.getNumSamples()-pos);
  for(int c=0;c<2;++c)dry.copyFrom(c,0,buffer,c,pos,n);
  auto* dl=dry.getReadPointer(0);auto* dr=dry.getReadPointer(1);auto* il=input.getWritePointer(0);auto* ir=input.getWritePointer(1);
  for(int i=0;i<n;++i){float g=gainSm.getNextValue();il[i]=g*dl[i];ir[i]=g*dr[i];pL=std::max(pL,std::abs(il[i]));pR=std::max(pR,std::abs(ir[i]));}
  auto* l=buffer.getWritePointer(0,pos);auto* r=buffer.getWritePointer(1,pos);
  if(active)active->engine->process(il,ir,n,newWet.getWritePointer(0),newWet.getWritePointer(1),motion->load());
  if(old)old->engine->process(il,ir,n,oldWet.getWritePointer(0),oldWet.getWritePointer(1),motion->load());
  for(int i=0;i<n;++i){
   float w=wetSm.getNextValue()*onSm.getNextValue();
   if(!active){l[i]=dl[i];r[i]=dr[i];continue;}
   float a=newWet.getSample(0,i),b=newWet.getSample(1,i);
   if(old&&fadeRemaining>0){float t=1.f-float(fadeRemaining)/fadeLength;a=oldWet.getSample(0,i)*(1-t)+a*t;b=oldWet.getSample(1,i)*(1-t)+b*t;--fadeRemaining;}
   l[i]=dl[i]*(1-w)+a*w;r[i]=dr[i]*(1-w)+b*w;
  }
  if(old&&fadeRemaining==0){retire(old);old=nullptr;}
 }
 meterL.store(pL,std::memory_order_relaxed);meterR.store(pR,std::memory_order_relaxed);
}
const char* R7Processor::programName(int i){static const char* names[]={"Gold Base","Late Base","Early Base","Short 0.5s","Long 8s","Long 30s","Gold Hall Ref"};return i>=7&&i<programCount?r7::factoryPrograms[i-7].name:names[juce::jlimit(0,6,i)];}
const juce::String R7Processor::getProgramName(int i){
 if(i<0||i>=programCount)return {};
 if(i<7)return "Lab / "+juce::String(programName(i));
 const auto& preset=r7::factoryPrograms[i-7];
 return juce::String(preset.bank)+" "+juce::String(preset.slot).paddedLeft('0',2)+" / "+preset.name;
}
void R7Processor::loadProgram(int i){
 if(i<0||i>=programCount)return;
 auto p=r7::defaults();
 switch(i){case 1:p[r7::EMix]=0;break;case 2:p[r7::LMix]=0;break;case 3:p[r7::RT]=.5f;break;case 4:p[r7::RT]=8;break;case 5:p[r7::RT]=30;break;
 case 6:p[r7::RT]=1.8f;p[r7::Size]=23;p[r7::Pre]=30;p[r7::Diff]=3;p[r7::Dens]=1;p[r7::Mod]=4;p[r7::Roll]=6000;p[r7::ESelect]=19;p[r7::ERoll]=15200;p[r7::HF]=.7f;p[r7::HFC]=6400;p[r7::LF]=1.25f;p[r7::LFC]=480;break;default:break;}
 if(i>=7)p=r7::factoryPrograms[i-7].params;
 for(int j=0;j<r7::Count;++j)setValue(r7::descriptors[j].id,p[j]);
 currentProgram.store(i);
}
void R7Processor::saveRegister(int i){
 if(i<0||i>=4)return;juce::ScopedLock lock(regLock);juce::ValueTree v(registerType);
 auto p=parameters();for(int j=0;j<r7::Count;++j)v.setProperty(r7::descriptors[j].id,p[j],nullptr);
 v.setProperty("program",getCurrentProgram(),nullptr);v.setProperty("input",value("input"),nullptr);v.setProperty("wet",value("wet"),nullptr);v.setProperty("motion",value("motion"),nullptr);regs[i]=v;
}
void R7Processor::recallRegister(int i){
 if(i<0||i>=4)return;juce::ValueTree v;{juce::ScopedLock lock(regLock);v=regs[i].createCopy();}
 if(!v.isValid()){loadProgram(i);return;}
 for(int j=0;j<r7::Count;++j)setValue(r7::descriptors[j].id,float(v.getProperty(r7::descriptors[j].id,r7::descriptors[j].initial)));
 currentProgram.store(juce::jlimit(0,programCount-1,int(v.getProperty("program",0))));
 setValue("input",float(v.getProperty("input",0)));setValue("wet",float(v.getProperty("wet",100)));setValue("motion",float(v.getProperty("motion",1)));
}
void R7Processor::getStateInformation(juce::MemoryBlock& out){
 auto tree=state.copyState();tree.setProperty("program",getCurrentProgram(),nullptr);juce::ValueTree slots("Registers");{juce::ScopedLock lock(regLock);for(int i=0;i<4;++i)if(regs[i].isValid()){auto v=regs[i].createCopy();v.setProperty("slot",i,nullptr);slots.appendChild(v,nullptr);}}
 tree.appendChild(slots,nullptr);if(auto xml=tree.createXml())copyXmlToBinary(*xml,out);
}
void R7Processor::setStateInformation(const void* data,int size){
 if(auto xml=getXmlFromBinary(data,size)){
  auto tree=juce::ValueTree::fromXml(*xml);if(!tree.hasType(state.state.getType()))return;
  auto slots=tree.getChildWithName("Registers");
  {juce::ScopedLock lock(regLock);for(auto& r:regs)r=juce::ValueTree{};for(auto v:slots){int i=int(v.getProperty("slot",-1));if(i>=0&&i<4)regs[i]=v.createCopy();}}
  if(slots.isValid())tree.removeChild(slots,nullptr);currentProgram.store(juce::jlimit(0,programCount-1,int(tree.getProperty("program",0))));state.replaceState(tree);
 }
}
juce::AudioProcessorEditor* R7Processor::createEditor(){return new R7Editor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new R7Processor();}
