#include "../Source/PluginProcessor.h"
#include <iostream>
#include <cmath>
static void check(bool result,const char* msg){if(!result)throw std::runtime_error(msg);}
int main(int argc,char** argv){
 try{
  if(argc<2)throw std::runtime_error("Usage: R7PluginTests Bank");
  juce::ScopedJuceInitialiser_GUI gui;
  r7::Bank bank(argv[1]);R7Processor p;p.setNonRealtime(true);
  for(int index=7;index<p.getNumPrograms();++index){
   p.setCurrentProgram(index);auto actual=p.parameters();const auto& preset=r7::factoryPrograms[index-7];
   for(int j=0;j<r7::Count;++j) if(std::abs(actual[j]-preset.params[j])>.004f)
     throw std::runtime_error(std::string("Rounded factory value: ")+preset.name+" / "+r7::descriptors[j].id);
   check(p.getCurrentProgram()==index&&!p.getProgramName(index).isEmpty(),"host program");
  }
  std::cout<<"Verified "<<std::size(r7::factoryPrograms)<<" factory programs through host API\n";
  p.setCurrentProgram(0);
  p.setValue("motion",0);p.prepareToPlay(96000,256);
  check(p.modelStatus.load()==2,"Processor failed to load default model");
  if(argc>2){std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
   auto image=editor->createComponentSnapshot(editor->getLocalBounds(),true,1.0f);juce::File file(juce::String::fromUTF8(argv[2]));file.deleteFile();
   if(auto stream=file.createOutputStream()){juce::PNGImageFormat png;check(png.writeImageToStream(image,*stream),"editor PNG failed");}
  }
  auto testImpulse=[&](const r7::Params& params){
   auto h=bank.build(params).ir;double e=0,norm=0;juce::MidiBuffer midi;int length=int(std::min<size_t>(h.size(),96000));
   for(int pos=0;pos<length;){int n=std::min(177,length-pos);juce::AudioBuffer<float> buf(2,n);buf.clear();if(pos==0)buf.setSample(0,0,1);p.processBlock(buf,midi);
    for(int i=0;i<n;++i)for(int c=0;c<2;++c){double target=h.ch[c][pos+i];double delta=buf.getSample(c,i)-target;norm+=target*target;e+=delta*delta;}pos+=n;
   }
   double db=10*std::log10(std::max(e/norm,1e-30));std::cout<<"Processor null vs kernel "<<db<<" dB\n";check(db<-85,"Routing or state error");
  };
  testImpulse(r7::defaults());
  // Immediate offline preset change must replace kernel before sample zero.
  p.setValue("emix",0);auto q=r7::defaults();q[r7::EMix]=0;testImpulse(q);
  p.setValue("rt",8);p.setValue("size",24);p.saveRegister(1);
  p.setValue("rt",2);p.setValue("size",12);p.recallRegister(1);
  check(std::abs(p.value("rt")-8)<.02f&&std::abs(p.value("size")-24)<.01f,"register restore");
  juce::MemoryBlock state;p.getStateInformation(state);R7Processor p2;p2.setStateInformation(state.getData(),int(state.getSize()));
  check(std::abs(p2.value("rt")-8)<.02&&std::abs(p2.value("size")-24)<.01,"session state restore");
  p2.recallRegister(1);check(std::abs(p2.value("rt")-8)<.02,"saved register");
  std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());check(ed&&ed->getWidth()>0,"editor missing");
  // Power bypass (declick ramp allowed).
  p.setValue("power",0);juce::MidiBuffer m;
  juce::AudioBuffer<float> b(2,4096);b.clear();p.processBlock(b,m);b.clear();b.setSample(0,0,.5f);b.setSample(1,0,-.3f);p.processBlock(b,m);
  check(std::abs(b.getSample(0,0)-.5f)<1e-6&&std::abs(b.getSample(1,0)+.3f)<1e-6,"bypass failed");
  p2.setCurrentProgram(17);p2.getStateInformation(state);p.setStateInformation(state.getData(),int(state.getSize()));check(p.getCurrentProgram()==17,"program ID after session restore");
  ed.reset();p.releaseResources();std::cout<<"PASS processor state, immediate offline switch, editor construction and bypass\n";
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
