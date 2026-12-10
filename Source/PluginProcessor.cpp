#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "HardwareParameters.h"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <chrono>
#include <sstream>
#include <algorithm>
static constexpr const char* registerType="R7Register";
namespace {
struct SharedPreferences {
 juce::CriticalSection lock;
 static juce::PropertiesFile::Options options(){juce::PropertiesFile::Options o;o.applicationName="R7 Verb";o.folderName="Rainline Music";o.filenameSuffix="settings";o.osxLibrarySubFolder="Application Support";o.millisecondsBeforeSaving=-1;return o;}
 juce::StringPairArray cached;
 std::atomic<int> width{1470},theme{0},display{3},algorithm{1},motion{1};
 std::array<std::atomic<int>,4> favorites{};
 // Keep only plain data at DLL scope. PropertiesFile owns a Timer and
 // ChangeBroadcaster, which must be destroyed before the JUCE module shuts down.
 SharedPreferences(){
  juce::PropertiesFile file(options());cached=file.getAllProperties();
  width.store(juce::jlimit(980,1960,file.getIntValue("windowWidth",1470)));
  theme.store(juce::jlimit(0,3,file.getIntValue("theme",0)));
  display.store(juce::jlimit(0,4,file.getIntValue("displayLevel",3)));
  algorithm.store(juce::jlimit(0,1,file.getIntValue("algorithm",1)));
  motion.store(juce::jlimit(0,1,file.getIntValue("motion",1)));
  const int defaults[4]={17,44,89,121};
  for(int i=0;i<4;++i){const int n=file.getIntValue("favorite"+juce::String(i),defaults[i]);favorites[size_t(i)].store(n>=0&&n<R7Processor::programCount?n:defaults[i]);}
 }
 void set(const juce::String& key,int v){setText(key,juce::String(v));}
 juce::String get(const juce::String& key){juce::ScopedLock guard(lock);return cached.getValue(key,{});}
 void setText(const juce::String& key,const juce::String& v){juce::ScopedLock guard(lock);cached.set(key,v);juce::PropertiesFile file(options());file.setValue(key,v);file.saveIfNeeded();}
};
SharedPreferences& shared(){static SharedPreferences prefs;return prefs;}
juce::NormalisableRange<float> exactRange(r7::Param p){
 const auto& d=r7::descriptors[p];const auto table=r7::tableForParam(p);
 if(!table.count)return juce::NormalisableRange<float>(d.min,d.max,d.step);
 const auto* values=table.values;const auto count=table.count;
 auto indexOf=[values,count](float value){size_t best=0;float distance=std::abs(value-values[0]);for(size_t i=1;i<count;++i){const float next=std::abs(value-values[i]);if(next<distance){best=i;distance=next;}}return best;};
 auto from=[values,count](float,float,float proportion){const float x=std::clamp(proportion,0.f,1.f)*float(count-1);return values[size_t(std::lround(x))];};
 auto to=[indexOf,count](float,float,float value){return count<=1?0.f:float(indexOf(value))/float(count-1);};
 auto snap=[values,indexOf](float,float,float value){return values[indexOf(value)];};
 return juce::NormalisableRange<float>(d.min,d.max,from,to,snap);
}
juce::String userKey(int slot){return "userPreset"+juce::String(slot);}
}
juce::AudioProcessorValueTreeState::ParameterLayout R7Processor::makeLayout(){
 juce::AudioProcessorValueTreeState::ParameterLayout layout;
 for(int i=0;i<r7::Count;++i){
  const auto& d=r7::descriptors[i];const auto id=r7::Param(i);
  auto range=exactRange(id);
  if(!r7::tableForParam(id).count&&(d.max>=4800||juce::String(d.id)=="rt"))range.setSkewForCentre(std::sqrt(std::max(.01f,d.min)*d.max));
  layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{d.id,1},d.label,range,d.initial));
 }
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"input",1},"Input gain",juce::NormalisableRange<float>{-24,12,.1f},0));
 layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"wet",1},"Wet mix",juce::NormalisableRange<float>{0,100,.1f},100));
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"power",1},"Power",true));
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"motion",1},"Field motion",true));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"displayLevel",1},"Display Level",juce::StringArray{"Dim","1","2","3","Bright"},3));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"algorithm",1},"Algorithm",juce::StringArray{"Algorithmic Beta","Impulse"},sharedAlgorithm()));
 return layout;
}
R7Processor::R7Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)),
 juce::Thread("R7 engine loader"),state(*this,nullptr,"R7State",makeLayout()){
 for(int i=0;i<r7::Count;++i)param[i]=state.getRawParameterValue(r7::descriptors[i].id);
 for(size_t i=0;i<r7::banks.size();++i)rememberedPrograms[i].store(r7::banks[i].first);
 loadProgram(r7::labPrograms + 10);
 inGain=state.getRawParameterValue("input");wet=state.getRawParameterValue("wet");power=state.getRawParameterValue("power");motion=state.getRawParameterValue("motion");algorithmMode=state.getRawParameterValue("algorithm");
 editorWidth.store(sharedWindowWidth());setValue("displayLevel",float(sharedDisplayLevel()));setValue("motion",float(sharedMotion()));setValue("algorithm",float(sharedAlgorithm()));
}
R7Processor::~R7Processor(){releaseResources();}
r7::Params R7Processor::parameters()const{r7::Params p{};for(int i=0;i<r7::Count;++i)p[i]=r7::snapParamValue(r7::Param(i),param[i]->load(std::memory_order_relaxed));return p;}
float R7Processor::value(const char* id)const{auto* p=state.getRawParameterValue(id);return p?p->load(std::memory_order_relaxed):0.f;}
void R7Processor::setValue(const char* id,float x){
 if(const int i=int(std::find_if(std::begin(r7::descriptors),std::end(r7::descriptors),[id](const auto& d){return juce::String(d.id)==id;})-std::begin(r7::descriptors));i>=0&&i<r7::Count)x=r7::snapParamValue(r7::Param(i),x);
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
 if(mode==1){auto path=findBank();if(path.empty())throw std::runtime_error("No bank found");std::lock_guard<std::mutex> lock(impulseBankMutex);if(!impulseBank||impulseBankPath!=path){impulseBank=std::make_unique<r7imp::Bank>(path);impulseBankPath=path;}auto result=impulseBank->build(p),variance=impulseBank->build(p,true);e->impulse=std::make_unique<r7imp::MotionEngine>(result.ir,variance.ir,fs,block);if(e->impulse->latency()!=0)throw std::runtime_error("Unexpected convolution latency");}
 else {e->algorithm=std::make_unique<r7::Engine>(r7::calibration::Tuning{},true);e->algorithm->prepare(fs,p);}
 return e;
}
void R7Processor::prepareToPlay(double rate,int maxBlock){
 releaseResources();fs=rate;block=std::max(1,maxBlock);fadeLength=std::max(1,int(fs*.05));fadeRemaining=0;
 for(auto* b:{&dry,&input,&newWet,&oldWet})b->setSize(2,block,false,true,false);
 gainSm.reset(fs,.02);wetSm.reset(fs,.02);onSm.reset(fs,.02);
 gainSm.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(inGain->load()));wetSm.setCurrentAndTargetValue(wet->load()/100.f);onSm.setCurrentAndTargetValue(power->load());
 initialRequestMode=requestedMode();initialRequestParams=parameters();
 try{active=prepareEngine(initialRequestMode,initialRequestParams).release();modelStatus.store(3);}catch(...){active=nullptr;modelStatus.store(4);}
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
  if(mode!=observedMode||(mode==1&&p!=observedParams)){
   observedMode=mode;observedParams=p;changedAt=now;attemptedMode=-1;
   // A queued engine with stale settings must not prevent preparing the latest request.
   // exchange gives exclusive ownership; the audio thread never deletes queued engines.
   delete pending.exchange(nullptr,std::memory_order_acq_rel);
   if(mode==1)modelStatus.store(1);
  }
  const bool changed=mode!=attemptedMode||(mode==1&&p!=attemptedParams);
  if(changed&&(mode!=1||now-changedAt>=settle)){
   attemptedMode=mode;attemptedParams=p;
   if(mode!=activeAlgorithm.load()||mode==1){
    modelStatus.store(2);
    try{
     auto next=prepareEngine(mode,p);
     if(threadShouldExit())break;
     if(mode!=requestedMode()||(mode==1&&p!=parameters())){
      attemptedMode=-1;observedMode=-1;continue;
     }
     delete pending.exchange(next.release(),std::memory_order_acq_rel);
    }catch(...){
     if(mode==requestedMode()&&(mode!=1||p==parameters()))modelStatus.store(4);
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
 if(buffer.getNumChannels()<2)return;
 const auto params=parameters();const int wanted=requestedMode();
 if(isNonRealtime()&&(!active||active->mode!=wanted||(wanted==1&&active->params!=params))){
  try{auto next=prepareEngine(wanted,params);delete old;old=nullptr;delete active;active=next.release();fadeRemaining=0;activeAlgorithm.store(wanted);modelStatus.store(3);}catch(...){modelStatus.store(4);}
 }else if(!old&&!retired.load(std::memory_order_acquire)){
  if(auto* next=pending.exchange(nullptr,std::memory_order_acq_rel)){
   if(next->mode!=wanted||(wanted==1&&next->params!=params)||(active&&active->mode==wanted&&(wanted!=1||active->params==params))){
    if(active&&active->mode==wanted&&(wanted!=1||active->params==params))modelStatus.store(3);
    retired.store(next,std::memory_order_release);
   }
   else {old=active;active=next;activeAlgorithm.store(wanted);modelStatus.store(3);fadeRemaining=old?fadeLength:0;}
  }
 }
 if(!active)return;
 // If a requested engine failed to load (for example Impulse with no bank),
 // do not silently keep rendering the previous engine. Leave the host buffer
 // untouched so the explicit error state is also acoustically transparent.
 if(wanted!=active->mode&&modelStatus.load(std::memory_order_acquire)==4)return;
 gainSm.setTargetValue(juce::Decibels::decibelsToGain(inGain->load()));
 wetSm.setTargetValue(wet->load()/100.f);onSm.setTargetValue(power->load());
 const float moving=float(sharedMotion());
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
int R7Processor::sharedWindowWidth(){return shared().width.load(std::memory_order_relaxed);}
void R7Processor::setSharedWindowWidth(int v){v=juce::jlimit(980,1960,v);shared().width.store(v,std::memory_order_relaxed);shared().set("windowWidth",v);}
int R7Processor::sharedTheme(){return shared().theme.load(std::memory_order_relaxed);}
void R7Processor::setSharedTheme(int v){v=juce::jlimit(0,3,v);shared().theme.store(v,std::memory_order_relaxed);shared().set("theme",v);}
int R7Processor::sharedDisplayLevel(){return shared().display.load(std::memory_order_relaxed);}
void R7Processor::setSharedDisplayLevel(int v){v=juce::jlimit(0,4,v);shared().display.store(v,std::memory_order_relaxed);shared().set("displayLevel",v);}
int R7Processor::sharedAlgorithm(){return shared().algorithm.load(std::memory_order_relaxed);}
void R7Processor::setSharedAlgorithm(int v){v=juce::jlimit(0,1,v);shared().algorithm.store(v,std::memory_order_relaxed);shared().set("algorithm",v);}
int R7Processor::sharedMotion(){return shared().motion.load(std::memory_order_relaxed);}
void R7Processor::setSharedMotion(int v){v=v?1:0;shared().motion.store(v,std::memory_order_relaxed);shared().set("motion",v);}
int R7Processor::favoritePreset(int slot){return slot<0||slot>=4?0:shared().favorites[size_t(slot)].load(std::memory_order_relaxed);}
void R7Processor::setFavoritePreset(int slot,int program){if(slot<0||slot>=4||program<0||program>=programCount)return;shared().favorites[size_t(slot)].store(program,std::memory_order_relaxed);shared().set("favorite"+juce::String(slot),program);}
R7Processor::UserPreset R7Processor::getUserPreset(int slot)const{
 UserPreset result;if(slot<0||slot>=r7::userBankSize)return result;
 juce::StringArray parts;parts.addTokens(shared().get(userKey(slot)),";","");
 if(parts.size()!=r7::Count+1)return result;
 result.name=parts[0];if(result.name.isEmpty())return result;
 for(int i=0;i<r7::Count;++i){const float v=parts[i+1].getFloatValue();if(!std::isfinite(v))return UserPreset{};result.params[i]=r7::snapParamValue(r7::Param(i),v);}
 result.valid=true;return result;
}
int R7Processor::storeCurrentUserPreset(const juce::String& proposed){
 int slot=-1;const int current=getCurrentProgram();
 if(current>=r7::userBankFirst&&current<programCount)slot=current-r7::userBankFirst;
 if(slot<0||getUserPreset(slot).valid==false){slot=-1;for(int i=0;i<r7::userBankSize;++i)if(!getUserPreset(i).valid){slot=i;break;}}
 if(slot<0)return -1;
 const auto name=proposed.trim().isEmpty()?"User Preset "+juce::String(slot+1):proposed.trim().substring(0,16).toUpperCase();
 const auto params=parameters();juce::String data=name;
 for(float v:params)data<<";"<<juce::String(v,7);
 shared().setText(userKey(slot),data);
 currentProgram.store(r7::userBankFirst+slot);rememberProgram(getCurrentProgram());return getCurrentProgram();
}
juce::String R7Processor::programName(int i){
 static const char* names[]={"Gold Base","Late Base","Early Base","Short 0.5s","Long 8s","Long 30s","Gold Hall Ref"};
 if(i<0||i>=programCount)return {};
 if(i<r7::labPrograms)return names[i];
 if(i<r7::userBankFirst)return r7::factoryPrograms[i-r7::labPrograms].name;
 R7Processor* unused=nullptr;(void)unused;
 const int slot=i-r7::userBankFirst;juce::StringArray parts;parts.addTokens(shared().get(userKey(slot)),";","");
 return parts.size()>1?parts[0]:"(Empty)";
}
const juce::String R7Processor::getProgramName(int i){
 if(i<0||i>=programCount)return {};
 if(i<r7::labPrograms)return "Lab / "+programName(i);
 if(i>=r7::userBankFirst)return "User "+juce::String(i-r7::userBankFirst+1).paddedLeft('0',2)+" / "+programName(i);
 const auto& preset=r7::factoryPrograms[i-r7::labPrograms];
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
 if(i==1)p[r7::Mix]=0;
 switch(i){case 2:p[r7::Mix]=40;break;case 3:p[r7::RT]=.5f;break;case 4:p[r7::RT]=8;break;case 5:p[r7::RT]=30;break;
 case 6:p[r7::RT]=1.8f;p[r7::Size]=23;p[r7::Pre]=30;p[r7::Diff]=3;p[r7::Dens]=1;p[r7::Mod]=4;p[r7::Roll]=6000;p[r7::ESelect]=19;p[r7::ERoll]=15200;p[r7::HF]=.7f;p[r7::HFC]=6400;p[r7::LF]=1.25f;p[r7::LFC]=480;break;default:break;}
 if(i>=r7::userBankFirst){auto u=getUserPreset(i-r7::userBankFirst);if(!u.valid)return;p=u.params;}
 else if(i>=r7::labPrograms)p=r7::factoryPrograms[i-r7::labPrograms].params;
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
  // v0.4 stored Early and Reverb Mix independently and offered Old/New/Impulse.
  // Convert the old balance to the closest physical 41-step position and map
  // Old/New to the tested New engine. Impulse remains the second live choice.
  auto mixNode=tree.getChildWithProperty("id","mix");
  if(!mixNode.isValid()){
   auto e=tree.getChildWithProperty("id","emix"),l=tree.getChildWithProperty("id","lmix");
   if(e.isValid()&&l.isValid()){
    float ev=float(e.getProperty("value",0)),lv=float(l.getProperty("value",1));
    if(ev>=0&&ev<=1)ev*=20;if(lv>=0&&lv<=1)lv*=20;
    const float position=r7::mixPositionFromPair(ev,lv);
    auto node=juce::ValueTree("PARAM");node.setProperty("id","mix",nullptr);node.setProperty("value",position/40.f,nullptr);tree.appendChild(node,nullptr);
   }
  }
  for(int i=tree.getNumChildren();--i>=0;){auto c=tree.getChild(i);const auto id=c.getProperty("id").toString();if(id=="emix"||id=="lmix")tree.removeChild(i,nullptr);}
  auto algorithmNode=tree.getChildWithProperty("id","algorithm");
  if(!algorithmNode.isValid()){algorithmNode=juce::ValueTree("PARAM");algorithmNode.setProperty("id","algorithm",nullptr);tree.appendChild(algorithmNode,nullptr);}
  float oldMode=float(algorithmNode.getProperty("value",sharedAlgorithm()));
  const int oldIndex=oldMode>1.f?int(std::lround(oldMode)):int(std::lround(oldMode*2.f));
  algorithmNode.setProperty("value",oldIndex>=2?1.f:0.f,nullptr);
  editorWidth.store(sharedWindowWidth());
  for(size_t i=0;i<r7::banks.size();++i){const auto& b=r7::banks[i];int v=int(tree.getProperty("bankSelection"+juce::String(int(i)),b.first));rememberedPrograms[i].store(juce::jlimit(b.first,b.first+b.count-1,v));}
  auto slots=tree.getChildWithName("Registers");
  {juce::ScopedLock lock(regLock);for(auto& r:regs)r=juce::ValueTree{};for(auto v:slots){int i=int(v.getProperty("slot",-1));if(i>=0&&i<4)regs[i]=v.createCopy();}}
  if(slots.isValid())tree.removeChild(slots,nullptr);currentProgram.store(juce::jlimit(0,programCount-1,int(tree.getProperty("program",0))));state.replaceState(tree);
  setValue("displayLevel",float(sharedDisplayLevel()));setValue("motion",float(sharedMotion()));setValue("algorithm",float(sharedAlgorithm()));
 }
}
juce::AudioProcessorEditor* R7Processor::createEditor(){return new R7Editor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new R7Processor();}
