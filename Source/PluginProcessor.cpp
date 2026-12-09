#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <chrono>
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
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"motion",1},"Field motion",true));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"displayLevel",1},"Display Level",juce::StringArray{"Dim","1","2","3","Bright"},3));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"algorithm",1},"Algorithm",juce::StringArray{"Old","New","Impulse"},0));
 return layout;
}
R7Processor::R7Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)),
 juce::Thread("R7 engine loader"),state(*this,nullptr,"R7State",makeLayout()){
 for(int i=0;i<r7::Count;++i)param[i]=state.getRawParameterValue(r7::descriptors[i].id);
 for(size_t i=0;i<r7::banks.size();++i)rememberedPrograms[i].store(r7::banks[i].first);
 loadProgram(r7::labPrograms + 10);
 inGain=state.getRawParameterValue("input");wet=state.getRawParameterValue("wet");power=state.getRawParameterValue("power");motion=state.getRawParameterValue("motion");algorithmMode=state.getRawParameterValue("algorithm");
}
R7Processor::~R7Processor(){releaseResources();}
r7::Params R7Processor::parameters()const{r7::Params p{};for(int i=0;i<r7::Count;++i)p[i]=param[i]->load(std::memory_order_relaxed);return p;}
float R7Processor::value(const char* id)const{auto* p=state.getRawParameterValue(id);return p?p->load(std::memory_order_relaxed):0.f;}
void R7Processor::setValue(const char* id,float x){
 if(auto* p=state.getParameter(id)){p->beginChangeGesture();p->setValueNotifyingHost(p->convertTo0to1(x));p->endChangeGesture();}
}
bool R7Processor::isBusesLayoutSupported(const BusesLayout& l)const{return l.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();}
namespace {
std::filesystem::path findBank(){
 if(auto* e=std::getenv("RAINLINE_R7_BANK")){std::filesystem::path p(e);if(std::filesystem::exists(p/"manifest.tsv"))return p;}
 auto app=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
 #if JUCE_MAC
 app=app.getChildFile("Application Support");
 #endif
 auto bank=app.getChildFile("Rainline").getChildFile("R7").getChildFile("Bank");
 if(bank.getChildFile("manifest.tsv").existsAsFile())return std::filesystem::path(bank.getFullPathName().toStdString());
 // Allow the original packaged Bank alongside the binary or plugin bundle.
 auto f=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
 for(int i=0;i<5;++i){auto b=f.getChildFile("Bank");if(b.getChildFile("manifest.tsv").existsAsFile())return std::filesystem::path(b.getFullPathName().toStdString());f=f.getParentDirectory();}
 return {};
}
}
void R7Processor::Prepared::process(const r7::Params& p,const float* l,const float* r,int n,float* a,float* b,float motion) noexcept {
 if(algorithm){algorithm->setParams(p);algorithm->process(l,r,n,a,b,motion);}else impulse->process(l,r,n,a,b,motion);
}
std::unique_ptr<R7Processor::Prepared> R7Processor::prepareEngine(int mode,const r7::Params& p){
 auto e=std::make_unique<Prepared>();e->mode=mode;e->params=p;
 if(mode==2){auto path=findBank();if(path.empty())throw std::runtime_error("Impulse bank missing");std::lock_guard<std::mutex> lock(impulseBankMutex);if(!impulseBank||impulseBankPath!=path){impulseBank=std::make_unique<r7imp::Bank>(path);impulseBankPath=path;}auto result=impulseBank->build(p),variance=impulseBank->build(p,true);e->impulse=std::make_unique<r7imp::MotionEngine>(result.ir,variance.ir,fs,block);if(e->impulse->latency()!=0)throw std::runtime_error("Unexpected convolution latency");}
 else {e->algorithm=std::make_unique<r7::Engine>(r7::calibration::Tuning{},mode==1);e->algorithm->prepare(fs,p);}
 return e;
}
void R7Processor::prepareToPlay(double rate,int maxBlock){
 releaseResources();fs=rate;block=std::max(1,maxBlock);fadeLength=std::max(1,int(fs*.05));fadeRemaining=0;
 for(auto* b:{&dry,&input,&newWet,&oldWet})b->setSize(2,block,false,true,false);
 gainSm.reset(fs,.02);wetSm.reset(fs,.02);onSm.reset(fs,.02);
 gainSm.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(inGain->load()));wetSm.setCurrentAndTargetValue(wet->load()/100.f);onSm.setCurrentAndTargetValue(power->load());
 initialRequestMode=requestedMode();initialRequestParams=parameters();
 try{active=prepareEngine(initialRequestMode,initialRequestParams).release();modelStatus.store(3);}catch(...){try{active=prepareEngine(0,parameters()).release();}catch(...){}modelStatus.store(4);}
 activeAlgorithm.store(active?active->mode:-1);setLatencySamples(0);startThread(juce::Thread::Priority::low);
}
void R7Processor::releaseResources(){signalThreadShouldExit();notify();stopThread(-1);delete pending.exchange(nullptr);delete retired.exchange(nullptr);delete old;old=nullptr;delete active;active=nullptr;impulseBank.reset();impulseBankPath.clear();modelStatus.store(0);}
void R7Processor::reset(){if(active){if(active->algorithm)active->algorithm->setParams(parameters());active->reset();}if(old)old->reset();}
void R7Processor::run(){
 using Clock=std::chrono::steady_clock;
 constexpr auto settle=std::chrono::milliseconds(400);
 int attemptedMode=initialRequestMode, observedMode=initialRequestMode;
 auto attemptedParams=initialRequestParams, observedParams=initialRequestParams;
 auto changedAt=Clock::now();
 while(!threadShouldExit()){
  delete retired.exchange(nullptr,std::memory_order_acq_rel);
  const int mode=requestedMode();const auto p=parameters();const auto now=Clock::now();
  // Offline rendering selects and prepares its own exact engine synchronously.
  if(isNonRealtime()) {wait(25);continue;}
  if(mode!=observedMode||(mode==2&&p!=observedParams)){
   observedMode=mode;observedParams=p;changedAt=now;attemptedMode=-1;
   // A queued engine with stale settings must not prevent preparing the latest request.
   // exchange gives exclusive ownership; the audio thread never deletes queued engines.
   delete pending.exchange(nullptr,std::memory_order_acq_rel);
   if(mode==2)modelStatus.store(1);
  }
  const bool changed=mode!=attemptedMode||(mode==2&&p!=attemptedParams);
  if(changed&&(mode!=2||now-changedAt>=settle)){
   attemptedMode=mode;attemptedParams=p;
   if(mode!=activeAlgorithm.load()||mode==2){
    modelStatus.store(2);
    try{
     auto next=prepareEngine(mode,p);
     if(threadShouldExit())break;
     if(mode!=requestedMode()||(mode==2&&p!=parameters())){
      attemptedMode=-1;observedMode=-1;continue;
     }
     delete pending.exchange(next.release(),std::memory_order_acq_rel);
    }catch(...){
     if(mode==requestedMode()&&(mode!=2||p==parameters()))modelStatus.store(4);
     else {attemptedMode=-1;observedMode=-1;}
    }
   }else modelStatus.store(3);
  }
  wait(25);
 }
 delete retired.exchange(nullptr,std::memory_order_acq_rel);
}
void R7Processor::processBlock(juce::AudioBuffer<float>& buffer,juce::MidiBuffer& midi){
 juce::ScopedNoDenormals denormals;midi.clear();
 if(buffer.getNumChannels()<2||!active)return;
 const auto params=parameters();const int wanted=requestedMode();
 if(isNonRealtime()&&(active->mode!=wanted||(wanted==2&&active->params!=params))){
  try{auto next=prepareEngine(wanted,params);delete old;old=nullptr;delete active;active=next.release();fadeRemaining=0;activeAlgorithm.store(wanted);modelStatus.store(3);}catch(...){modelStatus.store(4);}
 }else if(!old&&!retired.load(std::memory_order_acquire)){
  if(auto* next=pending.exchange(nullptr,std::memory_order_acq_rel)){
   if(next->mode!=wanted||(wanted==2&&next->params!=params)||(active->mode==wanted&&(wanted!=2||active->params==params))){
    if(active->mode==wanted&&(wanted!=2||active->params==params))modelStatus.store(3);
    retired.store(next,std::memory_order_release);
   }
   else {old=active;active=next;activeAlgorithm.store(wanted);modelStatus.store(3);fadeRemaining=fadeLength;}
  }
 }
 gainSm.setTargetValue(juce::Decibels::decibelsToGain(inGain->load()));
 wetSm.setTargetValue(wet->load()/100.f);onSm.setTargetValue(power->load());
 const float moving=motion->load(std::memory_order_relaxed);
 float pL=0,pR=0;
 for(int pos=0;pos<buffer.getNumSamples();pos+=block){
  const int n=std::min(block,buffer.getNumSamples()-pos);
  for(int c=0;c<2;++c)dry.copyFrom(c,0,buffer,c,pos,n);
  auto* dl=dry.getReadPointer(0);auto* dr=dry.getReadPointer(1);
  auto* il=input.getWritePointer(0);auto* ir=input.getWritePointer(1);
  for(int i=0;i<n;++i){
   const float g=gainSm.getNextValue();il[i]=g*dl[i];ir[i]=g*dr[i];
   pL=std::max(pL,std::abs(il[i]));pR=std::max(pR,std::abs(ir[i]));
  }
  auto* l=buffer.getWritePointer(0,pos);auto* r=buffer.getWritePointer(1,pos);
  active->process(params,il,ir,n,newWet.getWritePointer(0),newWet.getWritePointer(1),moving);
  if(old)old->process(params,il,ir,n,oldWet.getWritePointer(0),oldWet.getWritePointer(1),moving);
  for(int i=0;i<n;++i){
   const float w=wetSm.getNextValue()*onSm.getNextValue();
   float a=newWet.getSample(0,i),b=newWet.getSample(1,i);
   if(old&&fadeRemaining>0){float t=1.f-float(fadeRemaining--)/fadeLength;a=oldWet.getSample(0,i)*(1-t)+a*t;b=oldWet.getSample(1,i)*(1-t)+b*t;}
   l[i]=dl[i]*(1-w)+a*w;r[i]=dr[i]*(1-w)+b*w;
  }
  if(old&&fadeRemaining==0){retired.store(old,std::memory_order_release);old=nullptr;}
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
int R7Processor::bankSelection(int bank) const noexcept {
 if(bank<0||bank>=int(r7::banks.size()))return 0;
 const auto& span=r7::banks[size_t(bank)];
 return juce::jlimit(span.first,span.first+span.count-1,rememberedPrograms[size_t(bank)].load());
}
void R7Processor::rememberProgram(int program) noexcept {
 if(program>=0&&program<programCount)rememberedPrograms[size_t(r7::bankForProgram(program))].store(program);
}
void R7Processor::loadProgram(int i){
 if(i<0||i>=programCount)return;
 auto p=r7::defaults();
 switch(i){case 1:p[r7::EMix]=0;break;case 2:p[r7::LMix]=0;break;case 3:p[r7::RT]=.5f;break;case 4:p[r7::RT]=8;break;case 5:p[r7::RT]=30;break;
 case 6:p[r7::RT]=1.8f;p[r7::Size]=23;p[r7::Pre]=30;p[r7::Diff]=3;p[r7::Dens]=1;p[r7::Mod]=4;p[r7::Roll]=6000;p[r7::ESelect]=19;p[r7::ERoll]=15200;p[r7::HF]=.7f;p[r7::HFC]=6400;p[r7::LF]=1.25f;p[r7::LFC]=480;break;default:break;}
 if(i>=7)p=r7::factoryPrograms[i-7].params;
 for(int j=0;j<r7::Count;++j)setValue(r7::descriptors[j].id,p[j]);
 currentProgram.store(i);rememberProgram(i);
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
 currentProgram.store(juce::jlimit(0,programCount-1,int(v.getProperty("program",0))));rememberProgram(getCurrentProgram());
 setValue("input",float(v.getProperty("input",0)));setValue("wet",float(v.getProperty("wet",100)));setValue("motion",float(v.getProperty("motion",1)));
}
void R7Processor::getStateInformation(juce::MemoryBlock& out){
 auto tree=state.copyState();tree.setProperty("program",getCurrentProgram(),nullptr);tree.setProperty("editorWidth",editorWidth.load(),nullptr);
 for(size_t i=0;i<r7::banks.size();++i)tree.setProperty("bankSelection"+juce::String(int(i)),bankSelection(int(i)),nullptr);juce::ValueTree slots("Registers");{juce::ScopedLock lock(regLock);for(int i=0;i<4;++i)if(regs[i].isValid()){auto v=regs[i].createCopy();v.setProperty("slot",i,nullptr);slots.appendChild(v,nullptr);}}
 tree.appendChild(slots,nullptr);if(auto xml=tree.createXml())copyXmlToBinary(*xml,out);
}
void R7Processor::setStateInformation(const void* data,int size){
 if(auto xml=getXmlFromBinary(data,size)){
  auto tree=juce::ValueTree::fromXml(*xml);if(!tree.hasType(state.state.getType()))return;
  editorWidth.store(juce::jlimit(980,1960,int(tree.getProperty("editorWidth",1470))));
  if(!tree.getChildWithProperty("id","algorithm").isValid()){auto child=juce::ValueTree("PARAM");child.setProperty("id","algorithm",nullptr);child.setProperty("value",0,nullptr);tree.appendChild(child,nullptr);}
  for(size_t i=0;i<r7::banks.size();++i){const auto& b=r7::banks[i];int v=int(tree.getProperty("bankSelection"+juce::String(int(i)),b.first));rememberedPrograms[i].store(juce::jlimit(b.first,b.first+b.count-1,v));}
  auto slots=tree.getChildWithName("Registers");
  {juce::ScopedLock lock(regLock);for(auto& r:regs)r=juce::ValueTree{};for(auto v:slots){int i=int(v.getProperty("slot",-1));if(i>=0&&i<4)regs[i]=v.createCopy();}}
  if(slots.isValid())tree.removeChild(slots,nullptr);currentProgram.store(juce::jlimit(0,programCount-1,int(tree.getProperty("program",0))));state.replaceState(tree);
 }
}
juce::AudioProcessorEditor* R7Processor::createEditor(){return new R7Editor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new R7Processor();}
