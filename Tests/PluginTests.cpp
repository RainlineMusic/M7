#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <iostream>
#include <cmath>
#include <iomanip>
#include <cstdlib>
#include <limits>
static void check(bool result,const char* msg){if(!result)throw std::runtime_error(msg);}
int main(int argc,char** argv){
 try{
  juce::ScopedJuceInitialiser_GUI gui;
  R7Processor::setSharedAlgorithm(0);
  R7Processor::setSharedMotion(0);
  R7Processor p;p.setNonRealtime(true);
  for(int index=r7::labPrograms;index<r7::userBankFirst;++index){
   p.setCurrentProgram(index);auto actual=p.parameters();const auto& preset=r7::factoryPrograms[index-7];
   for(int j=0;j<r7::Count;++j) if(std::abs(actual[j]-preset.params[j])>.004f)
     throw std::runtime_error(std::string("Rounded factory value: ")+preset.name+" / "+r7::descriptors[j].id);
   check(p.getCurrentProgram()==index&&!p.getProgramName(index).isEmpty(),"host program");
  }
  std::cout<<"Verified "<<std::size(r7::factoryPrograms)<<" factory programs through host API\n";
  p.setCurrentProgram(0);
  p.setValue("motion",0);p.setValue("algorithm",0);p.prepareToPlay(96000,256);
  check(p.modelStatus.load()==3&&p.getLatencySamples()==0,"Processor failed to initialize algorithmic engine");
  if(argc>1){std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
   auto image=editor->createComponentSnapshot(editor->getLocalBounds(),true,1.0f);juce::File file(juce::String::fromUTF8(argv[1]));file.deleteFile();
   if(auto stream=file.createOutputStream()){juce::PNGImageFormat png;check(png.writeImageToStream(image,*stream),"editor PNG failed");}
  }
  auto testImpulse=[&](const r7::Params& params){
   r7::Engine e(r7::calibration::Tuning{},true);e.prepare(96000,params);
   double error=0,norm=0;juce::MidiBuffer midi;constexpr int length=96000;
   for(int pos=0;pos<length;){
    int n=std::min(177,length-pos);juce::AudioBuffer<float> buf(2,n);buf.clear();
    std::vector<float> l(n),r(n),a(n),b(n);if(pos==0){buf.setSample(0,0,1);l[0]=1;}
    e.process(l.data(),r.data(),n,a.data(),b.data(),0);p.processBlock(buf,midi);
    for(int i=0;i<n;++i)for(int c=0;c<2;++c){
     const double target=c?b[i]:a[i],delta=buf.getSample(c,i)-target;norm+=target*target;error+=delta*delta;
    }pos+=n;
   }
   const double db=10*std::log10(std::max(error/norm,1e-30));
   std::cout<<"Processor null vs standalone DSP "<<db<<" dB\n";
   check(norm>1e-8&&db<-85,"Routing or state error");
  };
  testImpulse(r7::defaults());
  p.setValue("mix",0);p.reset();auto q=r7::defaults();q[r7::Mix]=0;testImpulse(q);
  p.setValue("rt",8);p.setValue("size",24);p.saveRegister(1);
  p.setValue("rt",2);p.setValue("size",12);p.recallRegister(1);
  check(std::abs(p.value("rt")-8)<.02f&&std::abs(p.value("size")-24)<.01f,"register restore");
  p.setValue("input",3.5f);p.setValue("wet",64.3f);
  juce::MemoryBlock state;p.getStateInformation(state);R7Processor p2;p2.setStateInformation(state.getData(),int(state.getSize()));
  check(std::abs(p2.value("rt")-8)<.02&&std::abs(p2.value("size")-24)<.01&&std::abs(p2.value("input")-3.5f)<.01f&&std::abs(p2.value("wet")-64.3f)<.01f,"per-instance session state restore");
  p2.recallRegister(1);check(std::abs(p2.value("rt")-8)<.02&&std::abs(p2.value("input"))<.01f&&std::abs(p2.value("wet")-100)<.01f,"saved register");
  std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());check(ed&&ed->getWidth()>0,"editor missing");
  // Simulate the actual panel controls through keyboard activation. Browsing
  // does not change the host program until ENTER is pressed.
  auto press=[&](const char* name,int key=juce::KeyPress::returnKey){
   auto* control=dynamic_cast<PanelControl*>(ed->findChildWithID(name));
   check(control!=nullptr,"missing control");check(control->keyPressed(juce::KeyPress(key)),"control did not handle key");
  };
  for(const char* name : {"input", "mix", "encoder", "system", "display"}) {
   auto* c=dynamic_cast<PanelControl*>(ed->findChildWithID(name));
   check(c && !c->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)), "panel consumed space");
   check(!c->getMouseClickGrabsKeyboardFocus(), "panel mouse click grabs focus");
  }
  auto h=r7::banks[0],pl=r7::banks[1];
  for(const auto& bank:r7::banks)p.rememberProgram(bank.first);
  p.setCurrentProgram(h.first);
  press("next");press("encoder",juce::KeyPress::upKey);
  check(p.getCurrentProgram()==h.first,"browse changed loaded program");
  press("enter");check(p.getCurrentProgram()==pl.first+1,"bank/preset navigation did not load");
  p.setCurrentProgram(h.first+h.count-1);
  press("encoder",juce::KeyPress::upKey);check(p.getCurrentProgram()==h.first+h.count-1,"encoder changed running program");
  press("enter");check(p.getCurrentProgram()==h.first,"encoder failed to wrap within bank");
  press("next");press("prog");press("enter");
  check(p.getCurrentProgram()==h.first,"PROG did not cancel pending program");
  press("prev");press("enter");check(p.getCurrentProgram()==0,"bank wrap to Lab failed");
  // Every bank retains its last browsed preset, including after state restore.
  auto room=r7::banks[2];
  p.setCurrentProgram(room.first+4);press("prev");press("enter");
  press("next");press("enter");
  check(p.getCurrentProgram()==room.first+4,"per-bank preset selection not remembered");
  juce::MemoryBlock bankState;p.getStateInformation(bankState);R7Processor restored;
  restored.setStateInformation(bankState.getData(),int(bankState.getSize()));
  check(restored.bankSelection(2)==room.first+4,"bank selection not saved in session");
  p.setValue("input",4);press("input");check(std::abs(p.value("input"))<.001f,"input reset failed");
  p.setValue("wet",50);press("mix",juce::KeyPress::upKey);
  check(std::abs(p.value("wet")-51)<.01f,"mix control failed");
  {
   auto* mix=dynamic_cast<PanelControl*>(ed->findChildWithID("mix"));
   check(mix!=nullptr,"Mix hit target");
   const auto now=juce::Time::getCurrentTime();
   juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(),{5.f,5.f},juce::ModifierKeys::leftButtonModifier,1,0,0,0,0,mix,mix,now,{5.f,5.f},now,2,false);
   mix->mouseDoubleClick(click);
   check(std::abs(p.value("wet")-100)<.01f,"Mix double click reset");
  }
  check(int(p.value("displayLevel"))==3,"Display Level default");
  press("system");press("next");press("next");press("next");
  press("encoder",juce::KeyPress::upKey);
  check(int(p.value("displayLevel"))==3,"Display Level committed before Enter");
  press("enter");check(int(p.value("displayLevel"))==4,"Display Level Bright commit");
  juce::MemoryBlock lightState;p.getStateInformation(lightState);R7Processor lightRestored;
  lightRestored.setStateInformation(lightState.getData(),int(lightState.getSize()));
  check(int(lightRestored.value("displayLevel"))==4,"Display Level state restore");
  press("encoder",juce::KeyPress::downKey);press("enter");check(int(p.value("displayLevel"))==3,"Display Level 3 restore");
  press("prog");
  check(ed->findChildWithID("display")!=nullptr,"preset browser hit target missing");
  const float inputDb=p.value("input");
  std::cout<<"Unity gain parameter "<<std::setprecision(10)<<inputDb<<" dB, indicator "<<r7::inputIndicatorDegrees(inputDb)<<" degrees\n";
  check(std::abs(inputDb)<=r7::unityToleranceDb,"input gain is not unity after register/program recall");
  check(r7::inputIndicatorDegrees(inputDb)==0.f,"unity indicator is not at noon");
  // Verify the actual JUCE parameter round trip at the nearest nonzero steps.
  for(float db:{-0.1f,0.1f}){
   p.setValue("input",db);
   check(std::abs(p.value("input")-db)<r7::unityToleranceDb,"input gain step lost");
   check(db*r7::inputIndicatorDegrees(p.value("input"))>0.f,"nonzero input indicator was snapped");
  }
  p.setValue("input",0.f);
  check(std::abs(p.value("input"))<=r7::unityToleranceDb&&r7::inputIndicatorDegrees(p.value("input"))==0.f,"input unity restoration");
  p.setCurrentProgram(0);
  auto browser=dynamic_cast<R7Editor*>(ed.get())->createPresetBrowserContent();
  auto* bl=dynamic_cast<juce::ListBox*>(browser->findChildWithID("preset-banks"));
  auto* ps=dynamic_cast<juce::ListBox*>(browser->findChildWithID("preset-programs"));
  check(bl&&ps&&bl->getListBoxModel()->getNumRows()==8,"browser bank list");
  check(!bl->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) && !ps->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)), "browser list consumed space");
  check(!bl->getMouseClickGrabsKeyboardFocus() && !ps->getMouseClickGrabsKeyboardFocus(), "browser list mouse click grabs focus");
  bl->selectRow(1);check(ps->getListBoxModel()->getNumRows()==pl.count,"browser did not change preset bank");
  ps->selectRow(2);check(p.getCurrentProgram()==0,"browser focus changed running program");
  ps->getListBoxModel()->returnKeyPressed(2);check(p.getCurrentProgram()==pl.first+2,"browser load failed");
  if(argc>1){
   auto img=browser->createComponentSnapshot(browser->getLocalBounds(),true,1.f);
   auto file=juce::File(juce::String::fromUTF8(argv[1])).getSiblingFile("r7-preset-browser.png");
   file.deleteFile();if(auto stream=file.createOutputStream()){juce::PNGImageFormat png;check(png.writeImageToStream(img,*stream),"browser PNG failed");}
  }
  browser.reset();
  std::cout<<"PASS panel bank navigation, preset wrap, Enter/Prog, unity angle and browser lists\n";
  // Power bypass (declick ramp allowed).
  p.setValue("power",0);juce::MidiBuffer m;
  juce::AudioBuffer<float> b(2,4096);b.clear();p.processBlock(b,m);b.clear();b.setSample(0,0,.5f);b.setSample(1,0,-.3f);p.processBlock(b,m);
  check(std::abs(b.getSample(0,0)-.5f)<1e-6&&std::abs(b.getSample(1,0)+.3f)<1e-6,"bypass failed");
  p2.setCurrentProgram(17);p2.getStateInformation(state);p.setStateInformation(state.getData(),int(state.getSize()));check(p.getCurrentProgram()==17,"program ID after session restore");
  // Actual System menu selection, persistence and editor recreation.
  press("system");press("next");press("next"); // from Display Level to Algorithm
  press("encoder",juce::KeyPress::upKey);check(int(p.value("algorithm"))==0,"algorithm committed before Enter");
  press("enter");check(int(p.value("algorithm"))==1,"New selection failed");
  press("encoder",juce::KeyPress::upKey);check(p.value("algorithm")==1,"Lab premature commit");
  press("enter");check(p.value("algorithm")==2,"Lab selection failed");
  press("encoder",juce::KeyPress::downKey);press("enter");
  for(int width:{980,1960,1470,1250}){
   ed->setSize(width,juce::roundToInt(width*225./1960.));
   check(p.editorWidth.load()==width,"editor size not recorded");
   ed.reset();ed.reset(p.createEditor());
   check(ed->getWidth()==width&&p.editorWidth.load()==width,"editor size lost on reopen");
   auto* display=ed->findChildWithID("display");check(display&&!display->getBounds().isEmpty(),"editor controls not laid out");
  }
  const int savedWidth=ed->getWidth();
  juce::MemoryBlock modeState;p.getStateInformation(modeState);R7Processor modeRestored;
  modeRestored.setStateInformation(modeState.getData(),int(modeState.getSize()));
  check(int(modeRestored.value("algorithm"))==1&&modeRestored.editorWidth.load()==savedWidth,"mode/size state restore");
  {std::unique_ptr<juce::AudioProcessorEditor> restoredEditor(modeRestored.createEditor());
   check(restoredEditor->getWidth()==savedWidth,"restored session editor size lost");}
  // APVTS persists physical values. A legacy 20/18 pair is position 22,
  // not 22/40; check the real restoration path rather than the helper alone.
  {auto legacy=p.state.copyState();auto mixNode=legacy.getChildWithProperty("id","mix");legacy.removeChild(mixNode,nullptr);
   for(auto pair:{std::pair<const char*,float>{"emix",20.f},{"lmix",18.f}}){juce::ValueTree node("PARAM");node.setProperty("id",pair.first,nullptr);node.setProperty("value",pair.second,nullptr);legacy.appendChild(node,nullptr);}
   juce::MemoryBlock encoded;auto xml=legacy.createXml();juce::AudioProcessor::copyXmlToBinary(*xml,encoded);
   R7Processor migrated;migrated.setStateInformation(encoded.getData(),int(encoded.getSize()));check(migrated.value("mix")==22.f,"legacy mix physical range migration");}
  R7Processor::setSharedAlgorithm(0);check(modeRestored.value("algorithm")==0.f,"global mode stale in another instance");R7Processor::setSharedAlgorithm(1);
  // Offline mode switch must be immediate; each mode must generate finite wet output.
  p.setValue("power",1);p.setValue("wet",100);p.setValue("motion",0);p.setCurrentProgram(1);
  p.releaseResources();
  for(int mode=0;mode<3;++mode){
   if(mode==1&&std::getenv("RAINLINE_R7_BANK")==nullptr)continue;
   R7Processor::setSharedAlgorithm(mode);p.setValue("algorithm",float(mode));p.prepareToPlay(96000,256);
   check(p.modelStatus.load()==3&&p.activeAlgorithm.load()==mode,"mode preparation failed");
   double e=0;juce::AudioBuffer<float> chunk(2,256);juce::MidiBuffer mi;
   for(int k=0;k<48;++k){chunk.clear();if(k==0)chunk.setSample(0,0,.5f);p.processBlock(chunk,mi);
    for(int c=0;c<2;++c)for(int j=0;j<256;++j){const float v=chunk.getSample(c,j);check(std::isfinite(v),"non-finite mode output");e+=double(v)*v;}}
   check(e>1e-9&&e<10,"invalid mode energy");
   chunk.clear();chunk.setSample(0,0,std::numeric_limits<float>::quiet_NaN());chunk.setSample(1,0,std::numeric_limits<float>::infinity());p.processBlock(chunk,mi);
   for(int k=0;k<8;++k){for(int c=0;c<2;++c)for(int j=0;j<256;++j)check(std::isfinite(chunk.getSample(c,j)),"nonfinite input corrupted DSP");chunk.clear();p.processBlock(chunk,mi);}
   p.releaseResources();
  }
  if(std::getenv("RAINLINE_R7_BANK")==nullptr){
   R7Processor::setSharedAlgorithm(1);p.setValue("algorithm",1);p.prepareToPlay(96000,256);
   check(p.modelStatus.load()==4&&p.activeAlgorithm.load()==-1&&p.modelError.load()==1,"missing impulse bank did not fail explicitly");
   juce::AudioBuffer<float> missing(2,256);missing.clear();juce::MidiBuffer missingMidi;for(int i=0;i<20;++i)p.processBlock(missing,missingMidi);
   check(p.modelStatus.load()==4,"missing bank offline state changed unexpectedly");
   R7Processor::setSharedAlgorithm(0);p.setValue("algorithm",0);p.prepareToPlay(96000,256);
  }
  // Hosts may stop, release, then invoke an empty or stray audio block.
  p.releaseResources();{juce::AudioBuffer<float> b(2,32);b.clear();b.setSample(0,0,.25f);juce::MidiBuffer midi;p.processBlock(b,midi);check(b.getSample(0,0)==.25f&&p.modelStatus.load()==0,"processing after release rebuilt the engine");}
  // Exercise loader handover at a non-power-of-two host block size, then
  // switch to offline and require the requested model immediately.
  if(std::getenv("RAINLINE_R7_BANK")){
   R7Processor::setSharedAlgorithm(0);p.setNonRealtime(false);p.prepareToPlay(48000,127);R7Processor::setSharedAlgorithm(1);
   juce::MidiBuffer midi;juce::AudioBuffer<float> audio(2,127);const auto deadline=juce::Time::getMillisecondCounterHiRes()+10000.;
   while(p.activeAlgorithm.load()!=1&&juce::Time::getMillisecondCounterHiRes()<deadline){audio.clear();p.processBlock(audio,midi);juce::Thread::sleep(10);}
   check(p.activeAlgorithm.load()==1&&p.modelStatus.load()==3,"realtime loader mode transition");
   p.setNonRealtime(true);R7Processor::setSharedAlgorithm(0);audio.clear();p.processBlock(audio,midi);check(p.activeAlgorithm.load()==0,"offline transition did not select exact engine");p.releaseResources();R7Processor::setSharedAlgorithm(1);
  }
  p.setValue("rt",3.2f);p.setValue("input",3.5f);p.setValue("wet",63.5f);
  const int savedUser=p.storeCurrentUserPreset("R7; CHECK");
  check(savedUser>=r7::userBankFirst&&R7Processor::programName(savedUser)=="R7_ CHECK","User bank store/name");
  auto user=p.getUserPreset(savedUser-r7::userBankFirst);
  check(user.valid&&std::abs(user.params[r7::RT]-3.2f)<.001f,"User bank parameter persistence");
  R7Processor p3;check(R7Processor::programName(savedUser)=="R7_ CHECK","User bank shared between instances");
  check(R7Processor::favoritePreset(0)==17&&R7Processor::favoritePreset(1)==44&&R7Processor::favoritePreset(2)==89&&R7Processor::favoritePreset(3)==121,"factory quick preset defaults");
  R7Processor::setSharedTheme(2);R7Processor::setSharedDisplayLevel(3);R7Processor::setSharedMotion(1);R7Processor::setSharedWindowWidth(1470);
  check(R7Processor::sharedTheme()==2&&R7Processor::sharedDisplayLevel()==3&&R7Processor::sharedMotion()==1&&R7Processor::sharedWindowWidth()==1470,"global UI settings between instances");
  R7Processor::setSharedTheme(0);R7Processor::setSharedMotion(0);R7Processor::setSharedAlgorithm(1);
  ed.reset();p.releaseResources();std::cout<<"PASS processor state, algorithmic routing/reset, editor construction and bypass\n";
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
