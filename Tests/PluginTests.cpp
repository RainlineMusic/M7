#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/EditLayout.h"
#include "../Source/License.h"
#include <iostream>
#include <cmath>
#include <iomanip>
#include <cstdlib>
#include <limits>
// This standalone DSP harness substitutes only the access decision at link time.
// Packaged formats link AudioAccess.cpp and are checked separately by FormatSmoke.
bool r7AudioAccess(const r7license::LicenseState&) noexcept { return true; }
static void check(bool result,const char* msg){if(!result)throw std::runtime_error(msg);}
static void checkGoldStartup(bool installed){
 constexpr int gold = r7::labPrograms + 10;
 const r7::Params expected{1.8f,23,3,1,6000,.7f,6400,1.25f,480,0,19,15200,4,30,20,100,-60,-1};
 auto verify = [&](R7Processor& processor){
  check(processor.getCurrentProgram()==gold && processor.getProgramName(gold)=="Halls 11 / Gold Hall","startup program");
  const auto actual=processor.parameters();
  for(int j=0;j<r7::Count;++j){
   auto* param=processor.state.getParameter(r7::descriptors[j].id);
   if(!param || std::abs(param->convertFrom0to1(param->getDefaultValue())-expected[j])>.004f
      || std::abs(actual[j]-expected[j])>.004f)
    throw std::runtime_error(std::string("Gold Hall startup/default mismatch: ")+r7::descriptors[j].id);
  }
 };
 R7Processor fresh;
 verify(fresh);
 // Reproduce a host restoring all registered defaults without recalling a program.
 for(int j=0;j<r7::Count;++j){
  auto* param=fresh.state.getParameter(r7::descriptors[j].id);
  param->setValueNotifyingHost(param->getDefaultValue());
 }
 verify(fresh);
 R7Processor manual;
 manual.setCurrentProgram(0);
 check(manual.parameters()==r7::defaults(),"Lab Gold Base changed");
 manual.setCurrentProgram(gold);
 verify(manual);
 if(installed){
  for(auto* processor:{&fresh,&manual}){
   processor->prepareToPlay(48000,256);
   check(processor->modelStatus.load()==3 && processor->measured.load(),"Gold Hall measured IR missing");
  }
  juce::AudioBuffer<float> a(2,256),b(2,256);
  juce::MidiBuffer midi;
  float peak=0,delta=0;
  for(int k=0;k<410;++k){
   a.clear();b.clear();
   if(k==0){a.setSample(0,0,.5f);b.setSample(0,0,.5f);}
   fresh.processBlock(a,midi);manual.processBlock(b,midi);
   for(int c=0;c<2;++c)for(int j=0;j<256;++j){
    const float x=a.getSample(c,j),y=b.getSample(c,j);
    check(std::isfinite(x)&&std::isfinite(y),"invalid Gold Hall output");
    if(k>0)peak=std::max(peak,std::abs(x));
    delta=std::max(delta,std::abs(x-y));
   }
  }
  check(peak>1.e-6f && delta<1.e-6f,"startup audio differs from manual Gold Hall recall");
  std::cout<<"Gold Hall startup vs recall peak error "<<delta<<" wet peak "<<peak<<std::endl;
  fresh.releaseResources();manual.releaseResources();
 }
 fresh.setValue("size",12);
 juce::MemoryBlock saved;
 fresh.getStateInformation(saved);
 manual.setStateInformation(saved.getData(),int(saved.getSize()));
 check(manual.getCurrentProgram()==gold && manual.parameters()==fresh.parameters(),"edited Gold Hall state overwritten");
 std::cout<<"PASS Gold Hall startup, 18 host defaults and edited state"<<std::endl;
}
int main(int argc,char** argv){
 try{
  juce::ScopedJuceInitialiser_GUI gui;
  R7Processor::setSharedMotion(0);
  {
   const char* testModulus="d9e67e9d7ca5bc5705091a6113e25363a49c144a211d20fbce54180c64e444c6ddfec6c4507108eed772df16633050c7af25c69425f303d30e3f985257014a0b0f622d26181f1d76012406ca76be01a6f352de8ff5b06fe10cc254f0ee893d7cac27768946b15cf0486d6ecc516184938b9afc2da2844440599eabdc31c9b5936c07fcb25d097e697dad5ca2868f96e433aa4ae5ee124957b7b352e938ae235cfc1a6a75755ca1980395815a604e69ffd90663174843f50bae2f06792c31df8a483dcaef5a153bf11071cd187dc936c5e5f74bf0ca67f1812e4ce6a56a4d20e568818db52e0537bf97db846993214187e7bbe19ea958197d4fcdb22b0099e24b";
   const juce::String device="202030433671993288877924875005945457153090",token="RV2.12345678-1234-4234-8234-0123456789ab.202030433671993288877924875005945457153090.9cc2b55fc8ec5330104fb17985ad66aebedd9470e081791f14194aa4529cb2e77f16e8ab98b4c212433cb577d50d4280191eb1b67ea072d2c0134bfa552da1ed4148c71071254248d17185e15e167c5f005c0bc5a6c7a0890f92aa923b33dacdaa8ee2e047518a123caec698ee76d75ad5cd1a11ccbbbd41d5f51fd0cda583e7f188c4ce301657a80aa76569ea2aa4f26e747f79ce162ed4c62851a4c86ba0752a12676a6426e3d6ed6f8fd3c897b7abd3c62ad8dd57b909e67d82dd142707ae2b21607bf1db015c5dcf646129b9d687601503fb83f41397f571bae5731e92d53dca763f8a5322cd9f1f33363a8cb4e3e26b18ed707c9bcc131e3f0e574a3518";
   check(r7license::canonicalDeviceCode(device)==device,"device checksum");
   check(r7license::verifyLicense(token,device,testModulus)&&r7auth::paidSignature(token,device,testModulus),"RV2 signature");
   check(!r7license::verifyLicense(token,device)&&!r7license::verifyLicense(token.replace("RV2","CP2"),device,testModulus),"foreign token");
   const juce::String trial="TR2|R7Verb|12345678-1234-4234-8234-0123456789ab|202030433671993288877924875005945457153090|1800000000|1800604800|1800000000|1800086400|0123456789abcdef0123456789abcdef|active|1|2b8cb3d543370b004cfc1fd1b3152948f2b18b64d7c5ae23995954e858a2096d9b89bacd0a643828dc30caf3b0ae2d68fc73c3ada101ad69372b1bce3c13f60e0d10f96c4b111d411d61d6e4fbe22aa3374258a9e675d227bb7c1a40b6da32f46609282467d028d51a39c97d4804531370e42902accd14b285129f01ad2d3560a66a88d22438ad59fd7fd16fc1bc3242da304394fd3fa347b15b651bddf85dba1b3ab112ef352c8954ddbece83416300251ec275611d2232b27e8c29a95285ae47e8d4b335be675610183705c9dc07bfd053b8186c711430b51f5b480af2e66ee7cd35e9a70dbe60b20e050cdd4e9fcc8e784aa720a42356c8c386e1d6a6ba2d",nonce="0123456789abcdef0123456789abcdef";
   check(rainlinetrial::verifyPermit(trial,"R7Verb",device,testModulus,nonce).valid && r7auth::trialSignature(trial,testModulus),"TR2 signature");
   check(!rainlinetrial::verifyPermit(trial,"R7Verb",device,testModulus,"bad").valid,"nonce mismatch");
  }
  checkGoldStartup(std::getenv("RAINLINE_R7_BANK")!=nullptr);
  R7Processor p;p.setNonRealtime(true);
  for(int index=r7::labPrograms;index<r7::userBankFirst;++index){
   p.setCurrentProgram(index);auto actual=p.parameters();const auto& preset=r7::factoryPrograms[index-7];
   for(int j=0;j<r7::Count;++j) if(std::abs(actual[j]-preset.params[j])>.004f)
     throw std::runtime_error(std::string("Rounded factory value: ")+preset.name+" / "+r7::descriptors[j].id);
   check(p.getCurrentProgram()==index&&!p.getProgramName(index).isEmpty(),"host program");
  }
  std::cout<<"Verified "<<std::size(r7::factoryPrograms)<<" factory programs through host API\n";
  p.setCurrentProgram(0);
  const bool installed=std::getenv("RAINLINE_R7_BANK")!=nullptr;
  check(!p.state.getParameter("algorithm")&&!p.state.getParameter("labProfile"),"removed engine choices exposed");
  p.prepareToPlay(96000,256);
  check(p.modelStatus.load()==(installed?3:4)&&p.getLatencySamples()==0,"Impulse prepare");
  if(argc>1){std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
   auto image=editor->createComponentSnapshot(editor->getLocalBounds(),true,1.0f);juce::File file(juce::String::fromUTF8(argv[1]));file.deleteFile();
   if(auto stream=file.createOutputStream()){juce::PNGImageFormat png;check(png.writeImageToStream(image,*stream),"editor PNG failed");}
  }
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
  // Drive the same UI entry points as the rack controls, including display clicks.
  const int rackHeight=ed->getHeight(),rackWidth=ed->getWidth();
  auto* panel=ed->findChildWithID("edit-panel");
  check(panel!=nullptr,"no Edit extension");
  R7Processor::setEditMode(R7Processor::Classic);
  press("edit");
  check(!panel->isVisible(),"Classic opened automatically");
  press("display");
  check(panel->isVisible() && ed->getHeight()>rackHeight && ed->getWidth()==rackWidth,"Classic expansion");
  auto mouse=[](juce::Component* target,juce::Point<float> pt,int count){
   const auto now=juce::Time::getCurrentTime();
   return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pt,juce::ModifierKeys::leftButtonModifier,
                           1,0,0,0,0,target,target,now,pt,now,count,false);
  };
  auto rackClick=[&]{ed->mouseDown(mouse(ed.get(),{15,15},1));};
  rackClick();
  check(panel->isVisible(),"Classic closed on rack click");
  press("display");
  check(!panel->isVisible() && ed->getHeight()==rackHeight,"Classic did not collapse");
  press("display");press("prog");check(!panel->isVisible(),"Classic exit");
  press("system");press("prev");press("prev");press("encoder",juce::KeyPress::upKey);
  check(R7Processor::editMode()==R7Processor::Edit,"System Edit Mode");
  press("edit");rackClick();
  check(panel->isVisible(),"Edit closed inside Edit");
  const auto originalProgram=p.getCurrentProgram();
  p.loadProgram(r7::labPrograms+10);
  auto gold=p.parameters();
  for(auto item:r7::panel::items){
   const float scale=panel->getWidth()/1440.f;
   juce::Point<float> pt{item.x*scale,(item.y-147)*scale};
   auto& d=r7::descriptors[item.param];
   if(item.param==r7::ESelect){
    p.setValue(d.id,5);
    pt.x+=54*scale;
    for(int click=1;click<=3;++click){
     auto e=mouse(panel,pt,click);panel->mouseDown(e);panel->mouseUp(e);
     if(click==2)panel->mouseDoubleClick(e);
    }
    check(p.parameters()[item.param]==8,"Early Select rapid clicks");
    p.setValue(d.id,gold[item.param]);continue;
   }
   if(item.param==r7::Mix){
    auto e=mouse(panel,pt,1);panel->mouseDown(e);panel->mouseUp(e);
    check(p.parameters()[r7::Mix]==40,"left endpoint must be early only");
    press("encoder",juce::KeyPress::upKey);
    check(p.parameters()[r7::Mix]==39,"encoder should move towards reverb");
    pt.x+=item.width*scale;
    auto right=mouse(panel,pt,1);panel->mouseDown(right);panel->mouseUp(right);
    check(p.parameters()[r7::Mix]==0,"right endpoint must be reverb only");
    panel->mouseDoubleClick(mouse(panel,pt,2));
   }
   const int delta=(gold[item.param]>=d.max?-1:1)*(item.param==r7::Mix?-1:1);
   juce::MouseWheelDetails wheel{};
   wheel.deltaY=float(delta);
   panel->mouseWheelMove(mouse(panel,pt,1),wheel);
   auto changed=p.parameters();
   check(changed[item.param]!=gold[item.param],"Edit wheel failed");
   panel->mouseDoubleClick(mouse(panel,pt,2));
   check(p.parameters()==gold,"Edit reset failed");
   press("encoder",delta>0?juce::KeyPress::upKey:juce::KeyPress::downKey);
   check(p.parameters()==changed,"Edit step differs from encoder");
   panel->mouseDoubleClick(mouse(panel,pt,2));
  }
  {
   auto picker=dynamic_cast<R7Editor*>(ed.get())->createPresetBrowserContent();
   auto* list=dynamic_cast<juce::ListBox*>(picker->findChildWithID("preset-programs"));
   check(list!=nullptr,"Edit browser");
   list->getListBoxModel()->returnKeyPressed(1);
   check(panel->isVisible() && p.getCurrentProgram()==r7::banks[0].first+1,"preset recall left Edit");
  }
  p.loadProgram(originalProgram);
  press("prog");
  check(!panel->isVisible() && ed->getHeight()==rackHeight,"Edit did not close");
  press("system");press("encoder",juce::KeyPress::upKey);
  check(panel->isVisible() && R7Processor::editMode()==R7Processor::Always,"Always in System");
  p.setValue("rt",2.f);
  juce::MouseWheelDetails w{};w.deltaY=1;
  const float sc=panel->getWidth()/1440.f;
  panel->mouseWheelMove(mouse(panel,{637*sc,58*sc},1),w);
  check(p.value("rt")>2 && R7Processor::editMode()==R7Processor::Always,"Always changed System");
  press("prog");check(panel->isVisible(),"Always closed in Program");
  {R7Processor other;std::unique_ptr<juce::AudioProcessorEditor> view(other.createEditor());
   check(view->findChildWithID("edit-panel")->isVisible(),"Always not shared");}
  press("system");press("encoder",juce::KeyPress::downKey);press("next");press("next");press("prog");
  check(!panel->isVisible() && R7Processor::editMode()==R7Processor::Edit,"Edit restore");
  p.loadProgram(originalProgram);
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
  press("prev");press("enter");check(p.getCurrentProgram()==r7::banks[5].first,"factory bank wrap failed");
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
  check(bl&&ps&&bl->getListBoxModel()->getNumRows()==7,"browser bank list");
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
  check(modeRestored.editorWidth.load()==savedWidth,"size state restore");
  {std::unique_ptr<juce::AudioProcessorEditor> restoredEditor(modeRestored.createEditor());
   check(restoredEditor->getWidth()==savedWidth,"restored session editor size lost");}
  // APVTS persists physical values. A legacy 20/18 pair is position 22,
  // not 22/40; check the real restoration path rather than the helper alone.
  {auto legacy=p.state.copyState();auto mixNode=legacy.getChildWithProperty("id","mix");legacy.removeChild(mixNode,nullptr);
   for(auto pair:{std::pair<const char*,float>{"emix",20.f},{"lmix",18.f}}){juce::ValueTree node("PARAM");node.setProperty("id",pair.first,nullptr);node.setProperty("value",pair.second,nullptr);legacy.appendChild(node,nullptr);}
   juce::MemoryBlock encoded;auto xml=legacy.createXml();juce::AudioProcessor::copyXmlToBinary(*xml,encoded);
   R7Processor migrated;migrated.setStateInformation(encoded.getData(),int(encoded.getSize()));check(migrated.value("mix")==22.f,"legacy mix physical range migration");}
  p.setValue("power",1);p.setValue("wet",100);p.setValue("motion",0);p.setCurrentProgram(1);
  p.releaseResources();
  if(installed){
   p.prepareToPlay(96000,256);
   check(p.modelStatus.load()==3&&p.measured.load(),"measured late base preparation failed");
   double e=0;juce::AudioBuffer<float> chunk(2,256);juce::MidiBuffer mi;
   for(int k=0;k<48;++k){chunk.clear();if(k==0)chunk.setSample(0,0,.5f);p.processBlock(chunk,mi);
    for(int c=0;c<2;++c)for(int j=0;j<256;++j){const float v=chunk.getSample(c,j);check(std::isfinite(v),"non-finite mode output");e+=double(v)*v;}}
   check(e>1e-9&&e<10,"invalid mode energy");
   chunk.clear();chunk.setSample(0,0,std::numeric_limits<float>::quiet_NaN());chunk.setSample(1,0,std::numeric_limits<float>::infinity());p.processBlock(chunk,mi);
   for(int k=0;k<8;++k){for(int c=0;c<2;++c)for(int j=0;j<256;++j)check(std::isfinite(chunk.getSample(c,j)),"nonfinite input corrupted DSP");chunk.clear();p.processBlock(chunk,mi);}
   p.releaseResources();
  }
  if(std::getenv("RAINLINE_R7_BANK")==nullptr){
   p.prepareToPlay(96000,256);
   check(p.modelStatus.load()==4&&p.modelError.load()==1,"missing bank error");
   juce::AudioBuffer<float> missing(2,256);missing.clear();juce::MidiBuffer missingMidi;for(int i=0;i<20;++i)p.processBlock(missing,missingMidi);
   check(p.modelStatus.load()==4,"missing bank offline state changed unexpectedly");
   missing.setSample(0,0,.75f);p.processBlock(missing,missingMidi);
   check(missing.getSample(0,0)==0.f,"missing bank leaked dry audio to send");
  }
  // Hosts may stop, release, then invoke an empty or stray audio block.
  p.releaseResources();{juce::AudioBuffer<float> b(2,32);b.clear();b.setSample(0,0,.25f);juce::MidiBuffer midi;p.processBlock(b,midi);check(b.getSample(0,0)==.25f&&p.modelStatus.load()==0,"processing after release rebuilt the engine");}
  if(installed){
   p.setNonRealtime(false);p.setCurrentProgram(1);p.prepareToPlay(48000,127);
   juce::MidiBuffer midi;juce::AudioBuffer<float> audio(2,127);
   p.setValue("rt",2.35f);
   auto deadline=juce::Time::getMillisecondCounterHiRes()+15000.;
   while(p.measured.load()&&juce::Time::getMillisecondCounterHiRes()<deadline){
    audio.clear();p.processBlock(audio,midi);juce::Thread::sleep(5);
   }
   check(!p.measured.load()&&p.modelStatus.load()==3,"background request stalled");
   p.setNonRealtime(true);p.setCurrentProgram(1);audio.clear();p.processBlock(audio,midi);
   check(p.measured.load()&&p.modelStatus.load()==3,"offline did not select exact kernel");
   p.releaseResources();
  }
  p.setValue("rt",3.2f);p.setValue("input",3.5f);p.setValue("wet",63.5f);
  const int savedUser=p.storeCurrentUserPreset("R7; CHECK");
  check(savedUser>=r7::userBankFirst&&R7Processor::programName(savedUser)=="R7_ CHECK","User bank store/name");
  auto user=p.getUserPreset(savedUser-r7::userBankFirst);
  check(user.valid&&std::abs(user.params[r7::RT]-3.2f)<.001f,"User bank parameter persistence");
  check(p.storeCurrentUserPreset("")==savedUser&&R7Processor::programName(savedUser)=="R7_ CHECK","blank overwrite lost preset name");
  r7::Params userBase;
  p.setValue("rt",1.f);
  check(p.programValues(savedUser,userBase)&&std::abs(userBase[r7::RT]-3.2f)<.001f,"User reset base followed edits");
  R7Processor p3;check(R7Processor::programName(savedUser)=="R7_ CHECK","User bank shared between instances");
  check(R7Processor::favoritePreset(0)==17&&R7Processor::favoritePreset(1)==44&&R7Processor::favoritePreset(2)==89&&R7Processor::favoritePreset(3)==121,"factory quick preset defaults");
  R7Processor::setSharedTheme(1);R7Processor::setSharedDisplayLevel(3);R7Processor::setSharedMotion(1);R7Processor::setSharedWindowWidth(1470);
  check(R7Processor::sharedTheme()==1&&R7Processor::sharedDisplayLevel()==3&&R7Processor::sharedMotion()==1&&R7Processor::sharedWindowWidth()==1470,"global UI settings between instances");
  R7Processor::setSharedTheme(0);R7Processor::setSharedMotion(0);
  ed.reset();p.releaseResources();std::cout<<"PASS processor state, Impulse routing/reset, editor construction and bypass\n";
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
