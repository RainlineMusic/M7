#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "BinaryData.h"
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
  algorithm.store(juce::jlimit(0,2,file.getIntValue("algorithm",1)));
  motion.store(juce::jlimit(0,1,file.getIntValue("motion",1)));
  const int defaults[4]={17,44,89,121};
  for(int i=0;i<4;++i){const int n=file.getIntValue("favorite"+juce::String(i),defaults[i]);favorites[size_t(i)].store(n>=0&&n<R7Processor::programCount?n:defaults[i]);}
 }
 void set(const juce::String& key,int v){setText(key,juce::String(v));}
 juce::String get(const juce::String& key){juce::ScopedLock guard(lock);return cached.getValue(key,{});}
 void setText(const juce::String& key,const juce::String& v){juce::ScopedLock guard(lock);if(cached.getValue(key,{})==v&&cached.containsKey(key))return;cached.set(key,v);juce::PropertiesFile file(options());file.setValue(key,v);file.saveIfNeeded();}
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
 layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"motion",1},"Field motion",true,juce::AudioParameterBoolAttributes().withAutomatable(false)));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"displayLevel",1},"Display Level",juce::StringArray{"Dim","1","2","3","Bright"},3,juce::AudioParameterChoiceAttributes().withAutomatable(false)));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"algorithm",1},"Algorithm",juce::StringArray{"Algorithmic Beta","Impulse","Lab 05"},sharedAlgorithm(),juce::AudioParameterChoiceAttributes().withAutomatable(false)));
 layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"labProfile",1},"Lab 05 Profile",juce::StringArray{"Auto","Gold Hall","Deep Stone","Studio A","Small Room","Medium & Dark","Snare Plate A","Late Base","Early Base"},0));
 return layout;
}
R7Processor::R7Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true).withOutput("Output",juce::AudioChannelSet::stereo(),true)),
 juce::Thread("R7 engine loader"),state(*this,nullptr,"R7State",makeLayout()){
 for(int i=0;i<r7::Count;++i)param[i]=state.getRawParameterValue(r7::descriptors[i].id);
 for(size_t i=0;i<r7::banks.size();++i)rememberedPrograms[i].store(r7::banks[i].first);
 loadProgram(r7::labPrograms + 10);
 labProfile=state.getRawParameterValue("labProfile");
 inGain=state.getRawParameterValue("input");wet=state.getRawParameterValue("wet");power=state.getRawParameterValue("power");motion=state.getRawParameterValue("motion");algorithmMode=state.getRawParameterValue("algorithm");
 editorWidth.store(sharedWindowWidth());setValue("displayLevel",float(sharedDisplayLevel()));setValue("motion",float(sharedMotion()));setValue("algorithm",float(sharedAlgorithm()));
}
R7Processor::~R7Processor(){releaseResources();}
r7::Params R7Processor::parameters()const{r7::Params p{};for(int i=0;i<r7::Count;++i)p[i]=r7::snapParamValue(r7::Param(i),param[i]->load(std::memory_order_relaxed));return p;}
float R7Processor::value(const char* id)const{
 if(juce::String(id)=="algorithm")return float(sharedAlgorithm());
 if(juce::String(id)=="motion")return float(sharedMotion());
 if(juce::String(id)=="displayLevel")return float(sharedDisplayLevel());
 auto* p=state.getRawParameterValue(id);return p?p->load(std::memory_order_relaxed):0.f;}
void R7Processor::setValue(const char* id,float x){
 if(const int i=int(std::find_if(std::begin(r7::descriptors),std::end(r7::descriptors),[id](const auto& d){return juce::String(d.id)==id;})-std::begin(r7::descriptors));i>=0&&i<r7::Count)x=r7::snapParamValue(r7::Param(i),x);
 if(auto* p=state.getParameter(id)){if(!std::isfinite(x))x=p->convertFrom0to1(p->getDefaultValue());x=p->getNormalisableRange().snapToLegalValue(juce::jlimit(p->getNormalisableRange().start,p->getNormalisableRange().end,x));p->beginChangeGesture();p->setValueNotifyingHost(p->convertTo0to1(x));p->endChangeGesture();}
}
bool R7Processor::isBusesLayoutSupported(const BusesLayout& l)const{return l.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();}
namespace {
struct MissingBank : std::runtime_error { MissingBank():std::runtime_error("No bank found"){} };
std::filesystem::path nativePath(const juce::String& path){
#if JUCE_WINDOWS
 return std::filesystem::path(path.toWideCharPointer());
#else
 return std::filesystem::path(path.toStdString());
#endif
}
std::filesystem::path findBank(){
 if(auto e=juce::SystemStats::getEnvironmentVariable("RAINLINE_R7_BANK",{});e.isNotEmpty()){auto p=nativePath(e);if(std::filesystem::exists(p/"manifest.tsv"))return p;}
 auto app=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
 #if JUCE_MAC
 app=app.getChildFile("Application Support");
 #endif
 auto bank=app.getChildFile("Rainline").getChildFile("R7").getChildFile("Bank");
 if(bank.getChildFile("manifest.tsv").existsAsFile())return nativePath(bank.getFullPathName());
 // Allow the original packaged Bank alongside the binary or plugin bundle.
 auto f=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
 for(int i=0;i<5;++i){auto b=f.getChildFile("Bank");if(b.getChildFile("manifest.tsv").existsAsFile())return nativePath(b.getFullPathName());f=f.getParentDirectory();}
 return {};
}
}
void R7Processor::Prepared::process(int program,int profile,const r7::Params& p,const float* l,const float* r,int n,float* a,float* b,float motion) noexcept {
 if(lab){
  const int index=program-r7::labPrograms;
  int j=profile-1;
  if(j<0){
   if(index<0)j=program==6?0:6;
   else if(index>=r7::factoryProgramCount)j=0;
   else {
    const auto& preset=r7::factoryPrograms[index];
    if(r7::sameText(preset.bank,"Plates"))j=5;
    else if(r7::sameText(preset.bank,"Rooms"))
     j=preset.slot==7?1:preset.slot==1?2:preset.params[r7::RT]<=.65f?3:2;
    else if(r7::sameText(preset.bank,"Chambers"))j=1;
    else if(r7::sameText(preset.bank,"Ambience"))j=4;
    else j=0;
   }
  }
  algorithm->attachLab(lab.get(),j);
 }
 if(algorithm){algorithm->setParams(p);algorithm->process(l,r,n,a,b,motion);}else impulse->process(l,r,n,a,b,motion);
}
std::unique_ptr<R7Processor::Prepared> R7Processor::prepareEngine(int mode,const r7::Params& p){
 auto e=std::make_unique<Prepared>();e->mode=mode;e->params=p;
 if(mode==1){auto path=findBank();if(path.empty())throw MissingBank();std::lock_guard<std::mutex> lock(impulseBankMutex);if(!impulseBank||impulseBankPath!=path){impulseBank=std::make_unique<r7imp::Bank>(path);impulseBankPath=path;}auto result=impulseBank->build(p),variance=impulseBank->build(p,true);e->impulse=std::make_unique<r7imp::MotionEngine>(result.ir,variance.ir,fs,block);if(e->impulse->latency()!=0)throw std::runtime_error("Unexpected convolution latency");}
 else if(mode==2){
        const double rate=fs;
        if(rate<32000||rate>192000)throw std::runtime_error("Unsupported Lab 05 rate");
        auto d=std::make_unique<lab5::Core>(rate);
        const double seconds[]={2.25,1.8,.875,.6,1.125,1.8,2.4,.55};
        const float levels[]={.35924854f,.21302029f,.3314942f,.35924854f,.25018377f,.22175862f,.27f,0};
        for(int i=0;i<8;i++){
            auto read=[i](const char* suffix){
                int size=0;
                auto id="P"+std::to_string(i+1)+suffix;
                auto* data=R7Artwork::getNamedResource(id.c_str(),size);
                if(!data||size<1)throw std::runtime_error("missing profile");
                return std::istringstream(std::string(data,size));
            };
            auto a=read("_r7m"),b=read("_lf");
            d->load(i,a,b,seconds[i],levels[i],i==2?1920:i==7?0:3840);
        }
        e->lab=std::move(d);
        e->algorithm=std::make_unique<r7::Engine>(r7::calibration::Tuning{},true);
        e->algorithm->attachLab(e->lab.get(),0);
        e->algorithm->prepare(fs,p);
 }
 else {e->algorithm=std::make_unique<r7::Engine>(r7::calibration::Tuning{},true);e->algorithm->prepare(fs,p);}
 return e;
}
void R7Processor::prepareToPlay(double rate,int maxBlock){
 releaseResources();offlineFailedMode=-1;
 if(!std::isfinite(rate)||rate<8000||rate>384000){modelError.store(2);modelStatus.store(4);return;}
 fs=rate;block=std::max(1,maxBlock);fadeLength=std::max(1,int(fs*.05));fadeRemaining=0;
 for(auto* b:{&dry,&input,&newWet,&oldWet})b->setSize(2,block,false,true,false);
 gainSm.reset(fs,.02);wetSm.reset(fs,.02);onSm.reset(fs,.02);
 gainSm.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(inGain->load()));wetSm.setCurrentAndTargetValue(wet->load()/100.f);onSm.setCurrentAndTargetValue(power->load());
 preparedForAudio=true;initialRequestMode=requestedMode();initialRequestParams=parameters();
 try{active=prepareEngine(initialRequestMode,initialRequestParams).release();modelError.store(0);modelStatus.store(3);}catch(...){active=nullptr;try{throw;}catch(const MissingBank&){modelError.store(1);}catch(...){modelError.store(2);}modelStatus.store(4);offlineFailedMode=initialRequestMode;offlineFailedParams=initialRequestParams;}
 activeAlgorithm.store(active?active->mode:-1);setLatencySamples(0);startThread(juce::Thread::Priority::low);
}
void R7Processor::releaseResources(){preparedForAudio=false;signalThreadShouldExit();notify();stopThread(-1);delete pending.exchange(nullptr);delete retired.exchange(nullptr);delete old;old=nullptr;delete active;active=nullptr;impulseBank.reset();impulseBankPath.clear();activeAlgorithm.store(-1);modelError.store(0);modelStatus.store(0);meterL.store(0);meterR.store(0);}
void R7Processor::reset(){if(active){if(active->algorithm)active->algorithm->setParams(parameters());active->reset();}if(old)old->reset();}
void R7Processor::run(){
 using Clock=std::chrono::steady_clock;
 constexpr auto settle=std::chrono::milliseconds(400);
 int attemptedMode=initialRequestMode, observedMode=initialRequestMode;
 auto attemptedParams=initialRequestParams, observedParams=initialRequestParams;
 auto changedAt=Clock::now();bool wasOffline=false;
 while(!threadShouldExit()){
  delete retired.exchange(nullptr,std::memory_order_acq_rel);
  const int mode=requestedMode();const auto p=parameters();const auto now=Clock::now();
  // Offline rendering selects and prepares its own exact engine synchronously.
  if(isNonRealtime()) {wasOffline=true;wait(25);continue;}
  if(wasOffline){wasOffline=false;attemptedMode=-1;observedMode=-1;}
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
     if(isNonRealtime()){wasOffline=true;continue;}
     if(mode!=requestedMode()||(mode==1&&p!=parameters())){
      attemptedMode=-1;observedMode=-1;continue;
     }
     delete pending.exchange(next.release(),std::memory_order_acq_rel);
    }catch(...){
     if(isNonRealtime()){wasOffline=true;continue;}
     if(mode==requestedMode()&&(mode!=1||p==parameters())){try{throw;}catch(const MissingBank&){modelError.store(1);}catch(...){modelError.store(2);}modelStatus.store(4);}
     else {attemptedMode=-1;observedMode=-1;}
    }
   }else {modelError.store(0);modelStatus.store(3);}
  }
  wait(25);
 }
 delete retired.exchange(nullptr,std::memory_order_acq_rel);
}
void R7Processor::processBlock(juce::AudioBuffer<float>& buffer,juce::MidiBuffer& midi){
 juce::ScopedNoDenormals denormals;midi.clear();
 if(!preparedForAudio||buffer.getNumChannels()<2)return;
 const auto params=parameters();const int wanted=requestedMode();
 const bool offline=isNonRealtime();
 if(!offline)offlineFailedMode=-1;
 else if(old){delete old;old=nullptr;fadeRemaining=0;}
 if(offline&&(!active||active->mode!=wanted||(wanted==1&&active->params!=params))){
  if(offlineFailedMode!=wanted||offlineFailedParams!=params){
   try{auto next=prepareEngine(wanted,params);delete old;old=nullptr;delete active;active=next.release();fadeRemaining=0;activeAlgorithm.store(wanted);offlineFailedMode=-1;modelError.store(0);modelStatus.store(3);}catch(...){offlineFailedMode=wanted;offlineFailedParams=params;try{throw;}catch(const MissingBank&){modelError.store(1);}catch(...){modelError.store(2);}modelStatus.store(4);}
  }
 }else if(!offline&&!old&&!retired.load(std::memory_order_acquire)){
  if(auto* next=pending.exchange(nullptr,std::memory_order_acq_rel)){
   if(next->mode!=wanted||(wanted==1&&next->params!=params)||(active&&active->mode==wanted&&(wanted!=1||active->params==params))){
    if(active&&active->mode==wanted&&(wanted!=1||active->params==params))modelStatus.store(3);
    retired.store(next,std::memory_order_release);
   }
   else {old=active;active=next;activeAlgorithm.store(wanted);modelStatus.store(3);fadeRemaining=old?fadeLength:0;modelError.store(0);}
  }
 }
 if(!active){meterL.store(0);meterR.store(0);return;}
 // If a requested engine failed to load (for example Impulse with no bank),
 // do not silently keep rendering the previous engine. Leave the host buffer
 // untouched so the explicit error state is also acoustically transparent.
 if(modelStatus.load(std::memory_order_acquire)==4&&(wanted!=active->mode||(offline&&wanted==1&&active->params!=params))){meterL.store(0);meterR.store(0);return;}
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
   const float g=gainSm.getNextValue();il[i]=g*(std::isfinite(dl[i])?dl[i]:0.f);ir[i]=g*(std::isfinite(dr[i])?dr[i]:0.f);
   pL=std::max(pL,std::abs(il[i]));pR=std::max(pR,std::abs(ir[i]));
  }
  auto* l=buffer.getWritePointer(0,pos);auto* r=buffer.getWritePointer(1,pos);
  active->process(getCurrentProgram(),int(labProfile->load()),params,il,ir,n,newWet.getWritePointer(0),newWet.getWritePointer(1),moving);
  if(old)old->process(getCurrentProgram(),int(labProfile->load()),params,il,ir,n,oldWet.getWritePointer(0),oldWet.getWritePointer(1),moving);
  for(int i=0;i<n;++i){
   const float w=wetSm.getNextValue()*onSm.getNextValue();
   float a=newWet.getSample(0,i),b=newWet.getSample(1,i);
   if(old&&fadeRemaining>0){float t=1.f-float(fadeRemaining--)/fadeLength;a=oldWet.getSample(0,i)*(1-t)+a*t;b=oldWet.getSample(1,i)*(1-t)+b*t;}
   l[i]=(std::isfinite(dl[i])?dl[i]:0.f)*(1-w)+a*w;r[i]=(std::isfinite(dr[i])?dr[i]:0.f)*(1-w)+b*w;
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
void R7Processor::setSharedAlgorithm(int v){v=juce::jlimit(0,2,v);shared().algorithm.store(v,std::memory_order_relaxed);shared().set("algorithm",v);}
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
 const auto name=proposed.trim().isEmpty()?"User Preset "+juce::String(slot+1):proposed.trim().replaceCharacter(';','_').substring(0,16).toUpperCase();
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
 auto tree=state.copyState();for(auto id:{"algorithm","motion","displayLevel"}){auto node=tree.getChildWithProperty("id",id);if(node.isValid())node.setProperty("value",value(id),nullptr);}tree.setProperty("program",getCurrentProgram(),nullptr);tree.setProperty("editorWidth",sharedWindowWidth(),nullptr);
 for(size_t i=0;i<r7::banks.size();++i)tree.setProperty("bankSelection"+juce::String(int(i)),bankSelection(int(i)),nullptr);juce::ValueTree slots("Registers");{juce::ScopedLock lock(regLock);for(int i=0;i<4;++i)if(regs[i].isValid()){auto v=regs[i].createCopy();v.setProperty("slot",i,nullptr);slots.appendChild(v,nullptr);}}
 tree.appendChild(slots,nullptr);if(auto xml=tree.createXml())copyXmlToBinary(*xml,out);
}
void R7Processor::setStateInformation(const void* data,int size){
 if(auto xml=getXmlFromBinary(data,size)){
  auto tree=juce::ValueTree::fromXml(*xml);if(!tree.hasType(state.state.getType()))return;
  // v0.4 stored Early and Reverb Mix independently. Convert the old
  // balance to the closest physical 41-step position.
  auto mixNode=tree.getChildWithProperty("id","mix");
  if(!mixNode.isValid()){
   auto e=tree.getChildWithProperty("id","emix"),l=tree.getChildWithProperty("id","lmix");
   if(e.isValid()&&l.isValid()){
    float ev=float(e.getProperty("value",0)),lv=float(l.getProperty("value",1));
    if(ev>=0&&ev<=1&&lv>=0&&lv<=1){ev*=20;lv*=20;}
    const float position=r7::mixPositionFromPair(ev,lv);
    auto node=juce::ValueTree("PARAM");node.setProperty("id","mix",nullptr);node.setProperty("value",position,nullptr);tree.appendChild(node,nullptr);
   }
  }
  for(int i=tree.getNumChildren();--i>=0;){auto c=tree.getChild(i);const auto id=c.getProperty("id").toString();if(id=="emix"||id=="lmix")tree.removeChild(i,nullptr);}
  // System preferences are global. State nodes are denormalised values;
  // keep saved host metadata consistent with the actual global selection.
  for(auto id:{"algorithm","motion","displayLevel"}){
   auto node=tree.getChildWithProperty("id",id);
   if(!node.isValid()){node=juce::ValueTree("PARAM");node.setProperty("id",id,nullptr);tree.appendChild(node,nullptr);}
   node.setProperty("value",value(id),nullptr);
  }
  for(int i=0;i<r7::Count;++i){auto node=tree.getChildWithProperty("id",r7::descriptors[i].id);if(node.isValid())node.setProperty("value",r7::snapParamValue(r7::Param(i),float(node.getProperty("value",r7::descriptors[i].initial))),nullptr);}
  for(auto id:{"input","wet","power"}){auto node=tree.getChildWithProperty("id",id);if(node.isValid())if(auto* parameter=state.getParameter(id)){const auto& range=parameter->getNormalisableRange();float v=float(node.getProperty("value",parameter->convertFrom0to1(parameter->getDefaultValue())));if(!std::isfinite(v))v=parameter->convertFrom0to1(parameter->getDefaultValue());node.setProperty("value",range.snapToLegalValue(juce::jlimit(range.start,range.end,v)),nullptr);}}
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
