#include "PluginProcessor.h"
#include "PluginEditor.h"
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
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"motion",1},"Field motion",true));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"displayLevel",1},"Display Level",juce::StringArray{"Dim","1","2","3","Bright"},3));
 return layout;
}
R7Processor::R7Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)),
 state(*this,nullptr,"R7State",makeLayout()){
 for(int i=0;i<r7::Count;++i)param[i]=state.getRawParameterValue(r7::descriptors[i].id);
 for(size_t i=0;i<r7::banks.size();++i)rememberedPrograms[i].store(r7::banks[i].first);
 loadProgram(r7::labPrograms + 10);
 inGain=state.getRawParameterValue("input");wet=state.getRawParameterValue("wet");power=state.getRawParameterValue("power");motion=state.getRawParameterValue("motion");
}
R7Processor::~R7Processor(){releaseResources();}
r7::Params R7Processor::parameters()const{r7::Params p{};for(int i=0;i<r7::Count;++i)p[i]=param[i]->load(std::memory_order_relaxed);return p;}
float R7Processor::value(const char* id)const{auto* p=state.getRawParameterValue(id);return p?p->load(std::memory_order_relaxed):0.f;}
void R7Processor::setValue(const char* id,float x){
 if(auto* p=state.getParameter(id)){p->beginChangeGesture();p->setValueNotifyingHost(p->convertTo0to1(x));p->endChangeGesture();}
}
bool R7Processor::isBusesLayoutSupported(const BusesLayout& l)const{return l.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();}
void R7Processor::prepareToPlay(double rate,int maxBlock){
 releaseResources();fs=rate;block=std::max(1,maxBlock);
 for(auto* b:{&dry,&input,&newWet})b->setSize(2,block,false,true,false);
 gainSm.reset(fs,.02);wetSm.reset(fs,.02);onSm.reset(fs,.02);
 gainSm.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(inGain->load()));
 wetSm.setCurrentAndTargetValue(wet->load()/100.f);onSm.setCurrentAndTargetValue(power->load());
 try{
  engine=std::make_unique<r7::Engine>();engine->prepare(rate,parameters());
  modelStatus.store(3);
 }catch(...){engine.reset();modelStatus.store(4);}
 setLatencySamples(0);
}
void R7Processor::releaseResources(){engine.reset();modelStatus.store(0);}
void R7Processor::reset(){if(engine){engine->setParams(parameters());engine->reset();}}
void R7Processor::processBlock(juce::AudioBuffer<float>& buffer,juce::MidiBuffer& midi){
 juce::ScopedNoDenormals denormals;midi.clear();
 if(buffer.getNumChannels()<2||!engine)return;
 engine->setParams(parameters());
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
  engine->process(il,ir,n,newWet.getWritePointer(0),newWet.getWritePointer(1),moving);
  for(int i=0;i<n;++i){
   const float w=wetSm.getNextValue()*onSm.getNextValue();
   l[i]=dl[i]*(1-w)+newWet.getSample(0,i)*w;r[i]=dr[i]*(1-w)+newWet.getSample(1,i)*w;
  }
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
 auto tree=state.copyState();tree.setProperty("program",getCurrentProgram(),nullptr);
 for(size_t i=0;i<r7::banks.size();++i)tree.setProperty("bankSelection"+juce::String(int(i)),bankSelection(int(i)),nullptr);juce::ValueTree slots("Registers");{juce::ScopedLock lock(regLock);for(int i=0;i<4;++i)if(regs[i].isValid()){auto v=regs[i].createCopy();v.setProperty("slot",i,nullptr);slots.appendChild(v,nullptr);}}
 tree.appendChild(slots,nullptr);if(auto xml=tree.createXml())copyXmlToBinary(*xml,out);
}
void R7Processor::setStateInformation(const void* data,int size){
 if(auto xml=getXmlFromBinary(data,size)){
  auto tree=juce::ValueTree::fromXml(*xml);if(!tree.hasType(state.state.getType()))return;
  for(size_t i=0;i<r7::banks.size();++i){const auto& b=r7::banks[i];int v=int(tree.getProperty("bankSelection"+juce::String(int(i)),b.first));rememberedPrograms[i].store(juce::jlimit(b.first,b.first+b.count-1,v));}
  auto slots=tree.getChildWithName("Registers");
  {juce::ScopedLock lock(regLock);for(auto& r:regs)r=juce::ValueTree{};for(auto v:slots){int i=int(v.getProperty("slot",-1));if(i>=0&&i<4)regs[i]=v.createCopy();}}
  if(slots.isValid())tree.removeChild(slots,nullptr);currentProgram.store(juce::jlimit(0,programCount-1,int(tree.getProperty("program",0))));state.replaceState(tree);
 }
}
juce::AudioProcessorEditor* R7Processor::createEditor(){return new R7Editor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new R7Processor();}
