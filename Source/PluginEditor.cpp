#include "PluginEditor.h"
#include "DisplayFont.h"
#include "BinaryData.h"
#include <cmath>
PanelControl::PanelControl(juce::String name,std::function<void()> a,std::function<void(int)> b):press(std::move(a)),step(std::move(b)){
 setName(name);setTitle(name);setTooltip(name);setWantsKeyboardFocus(true);setMouseCursor(step?juce::MouseCursor::UpDownResizeCursor:juce::MouseCursor::PointingHandCursor);
}
void PanelControl::paint(juce::Graphics&g){
 if(down&&!step){g.setColour(juce::Colours::black.withAlpha(.25f));g.fillRoundedRectangle(getLocalBounds().toFloat(),2);}
 if(hasKeyboardFocus(true)){g.setColour(juce::Colour(0x66ff493e));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1),3,1);}
}
void PanelControl::mouseDown(const juce::MouseEvent&){grabKeyboardFocus();down=true;last=0;dragged=false;repaint();}
void PanelControl::mouseDrag(const juce::MouseEvent& e){
 if(!step)return;int pos=(e.getDistanceFromDragStartX()-e.getDistanceFromDragStartY())/4;int delta=pos-last;
 if(delta){step(delta);last=pos;dragged=true;}
}
void PanelControl::mouseUp(const juce::MouseEvent&e){if(down&&!dragged&&!step&&getLocalBounds().contains(e.getPosition())&&press)press();down=false;repaint();}
void PanelControl::mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails& w){if(step&&std::abs(w.deltaY)>.001f)step(w.deltaY>0?1:-1);}
bool PanelControl::keyPressed(const juce::KeyPress& k){
 if(step&&(k==juce::KeyPress::upKey||k==juce::KeyPress::rightKey)){step(1);return true;}
 if(step&&(k==juce::KeyPress::downKey||k==juce::KeyPress::leftKey)){step(-1);return true;}
 if(press&&(k==juce::KeyPress::returnKey||k==juce::KeyPress::spaceKey)){press();return true;}return false;
}
R7Editor::R7Editor(R7Processor& proc):AudioProcessorEditor(proc),p(proc){
 plate=juce::ImageCache::getFromMemory(R7Artwork::hardware_png,R7Artwork::hardware_pngSize);
 labels=juce::ImageCache::getFromMemory(R7Artwork::silkscreen_png,R7Artwork::silkscreen_pngSize);
 setOpaque(true);setResizable(true,true);setResizeLimits(980,112,1960,225);
 if(auto* c=getConstrainer())c->setFixedAspectRatio(1960./225.);
 control("input",219,119.4f,83,83,true);control("encoder",1023,120.8f,113,113,true);
 control("prev",867,87.6f,50,31);control("next",867,150.1f,50,31);
 control("prog",1149,62.7f,51,30);control("reg",1215,62.7f,51,30);
 control("system",1149,113.2f,51,30);control("store",1215,113.2f,51,30);
 control("edit",1149,163.8f,51,30);control("enter",1215,163.8f,51,30);
 for(int i=0;i<4;++i)control(("favorite"+std::to_string(i+1)).c_str(),1344.f+85.f*i,67.4f,51,30);
 control("tap",1674,150.6f,50,30);control("power",1760,81.1f,54,54);
 setSize(1470,169);startTimerHz(25);
}
R7Editor::~R7Editor(){stopTimer();}
void R7Editor::control(const char* name,float x,float y,float w,float h,bool rotary){
 juce::String id(name);std::function<void(int)> fn;
 if(rotary)fn=[this,id](int n){if(id=="input")p.setValue("input",juce::jlimit(-24.f,12.f,p.value("input")+.5f*n));else turn(n);repaint();};
 auto zone=std::make_unique<PanelControl>(id,[this,id]{action(id);},std::move(fn));
 addAndMakeVisible(*zone);zones.push_back({std::move(zone),{x-w*.5f,y-h*.5f,w,h}});
}
void R7Editor::resized(){
 float sx=getWidth()/1960.f,sy=getHeight()/225.f;
 for(auto& z:zones)z.zone->setBounds(juce::Rectangle<float>(z.logical.getX()*sx,z.logical.getY()*sy,z.logical.getWidth()*sx,z.logical.getHeight()*sy).toNearestInt());
 cache=juce::Image(juce::Image::RGB,getWidth(),getHeight(),true);
 juce::Graphics g(cache);g.fillAll(juce::Colour(0xff181818));g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
 if(plate.isValid())g.drawImage(plate,getLocalBounds().toFloat());
 if(labels.isValid())g.drawImage(labels,getLocalBounds().toFloat());
}
void R7Editor::paint(juce::Graphics& g){
 if(cache.isValid())g.drawImageAt(cache,0,0);else g.fillAll(juce::Colour(0xff181818));
 juce::Graphics::ScopedSaveState save(g);g.addTransform(juce::AffineTransform::scale(getWidth()/1960.f,getHeight()/225.f));
 auto dot=[&](float x,float y,float radius,float deg,float size){float a=deg*juce::MathConstants<float>::pi/180.f;float px=x+std::sin(a)*radius,py=y-std::cos(a)*radius;g.setColour(juce::Colour(0xff110a06));g.fillEllipse(px-size,py-size,2*size,2*size);g.setColour(juce::Colour(0xff793526));g.fillEllipse(px-size*.63f,py-size*.63f,size*1.26f,size*1.26f);};
 dot(219,119.4f,32,-135.f+(p.value("input")+24.f)*7.5f,3.2f);
 dot(1760,81.1f,20,p.value("power")>.5f?43.f:-43.f,3.f);
 display(g);
}
juce::String R7Editor::formatted(int i)const{
 float v=p.value(r7::descriptors[i].id);
 if((i==r7::Mod||i==r7::DMod)&&v<0)return "Off";
 if(i==r7::DLevel&&v<-20.5f)return "Off";
 if(i==r7::Size&&v==0)return "Small";if(i==r7::Size&&v==30)return "Large";
 if((i==r7::Diff||i==r7::Dens||i==r7::Mod||i==r7::DMod)&&v==0)return "Low";
 if((i==r7::Diff||i==r7::Dens||i==r7::Mod||i==r7::DMod)&&v==10)return "High";
 if(i==r7::RT)return juce::String(v,2)+" s";
 if(i==r7::HF||i==r7::LF)return juce::String(v,2)+" x";
 if(i==r7::HFC||i==r7::LFC||i==r7::Roll||i==r7::ERoll)return juce::String(int(v))+" Hz";
 if(i==r7::Pre||i==r7::DTime)return juce::String(int(v))+" ms";
 if(i==r7::VLF||i==r7::DLevel)return juce::String(int(v))+" dB";
 return juce::String(int(v));
}
std::pair<juce::String,juce::String> R7Editor::lines()const{
 if(p.modelStatus.load()==0)return {"Bank unavailable","See README"};
 if(p.modelStatus.load()==1)return {"Loading model","Please wait"};
 if(p.modelStatus.load()==4)return {"Model error","Previous model"};
 if(mode==Mode::edit)return {r7::descriptors[edit].label,formatted(edit)};
 if(mode==Mode::tap)return {"Pre Delay",formatted(r7::Pre)};
 if(mode==Mode::system){switch(system){case 0:return {"Wet Mix",juce::String(p.value("wet"),1)+" %"};case 1:return {"Input Gain",juce::String(p.value("input"),1)+" dB"};case 2:return {"Motion",p.value("motion")>.5f?"Measured field":"Coherent only"};default:return {"Model status",p.modelStatus.load()==2?"Measured IR":"Interpolated"};}}
 if(mode==Mode::reg)return {"Recall Register",juce::String(slot+1)};
 if(mode==Mode::store)return {"Store Register",juce::String(slot+1)+" ?"};
 const int program=p.getCurrentProgram();
 if(program>=7){const auto& f=r7::factoryPrograms[program-7];return {f.name,juce::String(f.bank)+" "+juce::String(f.slot)};}
 return {R7Processor::programName(program),p.modelStatus.load()==2?"Measured V1":"V1 estimate"};
}
void R7Editor::display(juce::Graphics& g){
 if(p.value("power")<.5f)return;
 auto [line1,line2]=lines();juce::String values[2]={line1,line2};
 for(int row=0;row<2;++row)for(int col=0;col<16;++col){
  char c=col<values[row].length()?char(values[row][col]):' ';auto bitmap=glyph(c);
  float x=369.5f+68+col*22.4f,y=62+15+row*46;
  for(int dy=0;dy<7;++dy)for(int dx=0;dx<5;++dx){
   float xx=x+dx*3.10f,yy=y+dy*3.68f;bool on=(bitmap[dy]&(1<<(4-dx)))!=0;
   g.setColour(on?juce::Colour(0xfff0291f):juce::Colour(0x1b5b0c0c));g.fillRect(xx,yy,2.25f,2.88f);
   if(on){g.setColour(juce::Colour(0xffff5a45));g.fillRect(xx+.25f,yy+.30f,1.77f,2.28f);}
  }
 }
 for(int c=0;c<2;++c)for(int i=0;i<9;++i){
  float v=c?meterR:meterL;float d=juce::Decibels::gainToDecibels(v,-80.f);bool on=d>=(-6.f*i);
  g.setColour(on?juce::Colour(i<2?0xffee3429:0xffbc3827):juce::Colour(0x3670271c));g.fillRect(369.5f+17+c*10,62.f+9+i*10,7.4f,3.f);
 }
}
void R7Editor::turn(int n){
 if(p.value("power")<.5f)return;
 if(mode==Mode::edit||mode==Mode::tap){int i=mode==Mode::tap?r7::Pre:edit;auto d=r7::descriptors[i];float v=p.value(d.id);
  if(i==r7::DLevel){if(v<-20.5f&&n>0)v=-21;if(v<=-20&&n<0)v=-60;else v+=n*d.step;}else if(i==r7::Roll||i==r7::ERoll||i==r7::HFC||i==r7::LFC){const float next=std::round(v*std::pow(1.07f,float(n))/d.step)*d.step;v=n>0?std::max(v+d.step,next):std::min(v-d.step,next);}
  else v+=n*d.step;
  p.setValue(d.id,juce::jlimit(d.min,d.max,v));
 }else if(mode==Mode::program){int program=(p.getCurrentProgram()+n%R7Processor::programCount+R7Processor::programCount)%R7Processor::programCount;p.loadProgram(program);}
 else if(mode==Mode::reg||mode==Mode::store)slot=(slot+n%4+4)%4;
 else if(mode==Mode::system){if(system==0)p.setValue("wet",juce::jlimit(0.f,100.f,p.value("wet")+n));if(system==1)p.setValue("input",juce::jlimit(-24.f,12.f,p.value("input")+n*.5f));if(system==2)p.setValue("motion",n>0?1.f:0.f);}
 repaint();
}
void R7Editor::select(int n){
 if(mode==Mode::edit)edit=(edit+n+r7::Count)%r7::Count;else if(mode==Mode::system)system=(system+n+4)%4;else turn(n);repaint();
}
void R7Editor::action(const juce::String& id){
 if(id=="power"){p.setValue("power",p.value("power")>.5f?0.f:1.f);repaint();return;}
 if(p.value("power")<.5f)return;
 if(id=="prev")select(-1);else if(id=="next")select(1);
 else if(id=="prog")mode=Mode::program;else if(id=="edit")mode=Mode::edit;else if(id=="system")mode=Mode::system;
 else if(id=="reg")mode=Mode::reg;else if(id=="store")mode=Mode::store;
 else if(id=="enter"){if(mode==Mode::reg)p.recallRegister(slot);else if(mode==Mode::store)p.saveRegister(slot);mode=Mode::program;}
 else if(id.startsWith("favorite")){slot=juce::jlimit(0,3,id.getTrailingIntValue()-1);if(mode==Mode::store)p.saveRegister(slot);else p.recallRegister(slot);mode=Mode::program;}
 else if(id=="tap"){double t=juce::Time::getMillisecondCounterHiRes();if(previousTap>0&&t-previousTap>=30&&t-previousTap<=3000)p.setValue("pre",float(juce::jlimit(0.,500.,t-previousTap)));previousTap=t;mode=Mode::tap;}
 repaint();
}
void R7Editor::timerCallback(){meterL=std::max(p.meterL.load(),meterL*.85f);meterR=std::max(p.meterR.load(),meterR*.85f);repaint();}
