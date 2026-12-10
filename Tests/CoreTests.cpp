#include "../Source/Engine.h"
#include "../Source/FactoryPrograms.h"
#include "../Source/HardwareParameters.h"
#include "../Source/ProgramNavigation.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>
using namespace r7;
using Field=std::array<std::vector<float>,2>;
static void require(bool condition,const char* msg){if(!condition)throw std::runtime_error(msg);}
static Field render(const Params& p,int fs,int frames,int side=0,int block=257,float motion=0){
 Engine e;e.prepare(fs,p);require(e.latency()==0,"latency");
 std::vector<float> l(frames),r(frames);(side?r:l)[0]=1;
 Field out{std::vector<float>(frames),std::vector<float>(frames)};
 for(int pos=0;pos<frames;pos+=block){
  const int n=std::min(block,frames-pos);
  e.process(l.data()+pos,r.data()+pos,n,out[0].data()+pos,out[1].data()+pos,motion);
 }
 return out;
}
static double energy(const Field& a,int first=0,int last=-1){
 double e=0;for(const auto& c:a)for(int i=first;i<(last<0?int(c.size()):std::min(last,int(c.size())));++i){
  require(std::isfinite(c[i]),"nonfinite output");e+=double(c[i])*c[i];
 }return e;
}
static double bandEnergy(const Field& field,double center,double sampleRate){
 // Constant-Q bandpass used for a broad spectral regression, not a null test.
 const double pi=3.141592653589793, w=2*pi*center/sampleRate;
 const double beta=std::tan(w/(2*1.4)),gain=1/(1+beta);
 const double b0=1-gain,a1=-2*gain*std::cos(w),a2=2*gain-1;
 double total=0;
 for(const auto& ch:field){double x1=0,x2=0,y1=0,y2=0;
  for(float x:ch){double y=b0*(x-x2)-a1*y1-a2*y2;total+=y*y;x2=x1;x1=x;y2=y1;y1=y;}
 }
 return total;
}
static double difference(const Field& a,const Field& b,int first=0,int last=-1){
 double e=0;for(int c=0;c<2;++c)for(int i=first;i<(last<0?int(a[c].size()):std::min(last,int(a[c].size())));++i){double d=double(a[c][i])-b[c][i];e+=d*d;}return e;
}
int main(){
 try{
  require(totalPrograms==205,"program count changed");
  require(tableForParam(LFC).count==27&&snapParamValue(LFC,250)==240&&stepParamValue(LFC,240,1)==280,"LF crossover SysEx table");
  require(tableForParam(HFC).count==37&&tableForParam(Roll).count==71&&tableForParam(ERoll).count==71,"frequency SysEx table sizes");
  require(snapParamValue(Roll,28000)==fullFrequency&&stepParamValue(Roll,22000,1)==fullFrequency,"rolloff Full sentinel");
  require(tableForParam(LF).count==57&&tableForParam(Mod).count==12&&tableForParam(DMod).count==12,"multiply/modulation SysEx tables");
  require(stepParamValue(DTime,100,1)==108&&snapParamValue(DTime,996)==996,"delay-time 8 ms steps");
  require(snapParamValue(HFC,250)==240&&snapParamValue(Pre,3)==2&&snapParamValue(DTime,103)==100,"discrete hardware values");
  require(mixPositionFromPair(20,18)==22&&earlyMixLevel(22)==20&&reverbMixLevel(22)==18,"Early/Reverb Mix encoding");
  require(inputIndicatorDegrees(-24)==-135&&inputIndicatorDegrees(0)==0&&inputIndicatorDegrees(12)==135,"input indicator range");
  require(inputIndicatorDegrees(0.0000038f)==0&&inputIndicatorDegrees(-0.0000038f)==0,"unity float round-trip");
  require(inputIndicatorDegrees(-.1f)<0&&inputIndicatorDegrees(.1f)>0,"nonzero input steps");
  for(int i=0;i<int(banks.size());++i){
   const auto& b=banks[static_cast<size_t>(i)];
   require(stepPreset(b.first,-1)==b.first+b.count-1,"preset previous wrap");
   require(stepPreset(b.first+b.count-1,1)==b.first,"preset next wrap");
   const int arrowPosition=(i==6||i==7)?0:i+1; // Lab, then the six factory banks; User is browser-only.
   const auto arrowBank=[](int position){return position==0?banks[6].first:banks[static_cast<size_t>(position-1)].first;};
   require(stepBank(b.first,1)==arrowBank((arrowPosition+1)%7),"next bank");
   require(stepBank(b.first,-1)==arrowBank((arrowPosition+6)%7),"prev bank");
  }
  for(const auto& preset:factoryPrograms)for(int k=0;k<Count;++k)
   require(std::abs(snapParamValue(Param(k),preset.params[k])-preset.params[k])<.001f,"factory preset contains a value absent from the SysEx table");
  auto p=defaults();const auto start=std::chrono::steady_clock::now();
  double rateEnergy=0;
  for(int fs:{44100,48000,88200,96000,192000}){
   for(int side:{0,1}){
    auto a=render(p,fs,fs,side,127);
    auto b=render(p,fs,fs,side,509);
    require(difference(a,b)==0,"block dependence");
    for(int c=0;c<2;++c){
     double sum=0;for(float x:a[c]){require(std::isfinite(x),"nonfinite");sum+=double(x)*x;}
     require(sum>1e-7&&sum<10,"missing stereo route or unstable gain");
    }
    const double measured=energy(a);
    if(side==0){if(rateEnergy==0)rateEnergy=measured;else require(measured/rateEnergy>.65&&measured/rateEnergy<1.55,"sample-rate dependent output level");}
    std::cout<<fs<<" Hz input "<<side<<" energy "<<measured<<" block invariant\n";
   }
  }
  // Modal processing tiles must retain exact sample ordering across host
  // buffer sizes, including non-power-of-two fragments and 2048 frames.
  for(int rate:{48000,96000}){
   const int frames=rate/4;Field in{std::vector<float>(frames),std::vector<float>(frames)};
   std::mt19937 prng(73);for(auto& c:in)for(auto& x:c)x=(float(prng()%20001)/10000.f-1.f)*.1f;
   auto renderModal=[&](int block){
    Engine dsp(calibration::Tuning{},true);auto settings=factoryPrograms[10].params;dsp.prepare(rate,settings);
    Field out{std::vector<float>(frames),std::vector<float>(frames)};
    for(int pos=0;pos<frames;){
     if(pos==frames/2){settings[RT]=8.f;dsp.setParams(settings);}
     const int end=pos<frames/2?frames/2:frames;
     const int len=std::min(block,end-pos);
     dsp.process(in[0].data()+pos,in[1].data()+pos,len,out[0].data()+pos,out[1].data()+pos,pos<frames/2?1.f:0.f);pos+=len;
    }
    return out;
   };
   const auto small=renderModal(127),large=renderModal(2048);
   require(energy(small)>1e-8&&difference(small,large)==0,"modal tile or automation depends on buffer length");
  }
  std::cout<<"PASS modal 127/2048 sample block invariance with parameter and Motion changes\n";
  // Deep Stone: compare isolated late-field high/mid balance against a broad
  // tolerance around the legacy reference. This detects the prior HF collapse.
  const auto found=std::find_if(std::begin(factoryPrograms),std::end(factoryPrograms),
    [](const FactoryProgram& x){return sameText(x.bank,"Rooms")&&x.slot==7;});
  require(found!=std::end(factoryPrograms),"Deep Stone missing");
  auto room=found->params;room[Mix]=0;
  auto roomIR=render(room,48000,96000,0,257,1);
  const double tilt=10*std::log10(bandEnergy(roomIR,8000,48000)/bandEnergy(roomIR,1000,48000));
  require(tilt>0&&tilt<8,"Deep Stone late field HF balance regression");
  std::cout<<"Deep Stone 8k/1k late-field tilt "<<tilt<<" dB\n";
  const int fs=48000,n=fs*2;
  // True stereo: L and R excitations have different four paths.
  auto a=render(p,fs,n,0),b=render(p,fs,n,1);
  require(difference(a,b)>1e-6,"collapsed true stereo");
  auto early=p;early[Mix]=40;auto late=p;late[Mix]=0;
  auto earlyPre=early;earlyPre[Pre]=500;earlyPre[DLevel]=-6;
  require(difference(render(early,fs,n),render(earlyPre,fs,n))==0,"Delay or predelay leaking into Early");
  // Regression: steep Rolloff must not expose an uncontrolled subsonic
  // VLF peak. The energy bounds cover the measured 80/480 Hz anchor states.
  for(auto f:{80.f,480.f}){
   auto cut=late;cut[Roll]=f;
   const auto en=energy(render(cut,96000,192000,0,256,1))+energy(render(cut,96000,192000,1,256,1));
   require(en>0.003&&en<(f==80.f?.016:.026),"low Rolloff/VLF energy regression");
  }
  auto latePre=late;latePre[Pre]=200;latePre[VLF]=-20;auto lateCut=late;lateCut[VLF]=-20;
  require(energy(render(latePre,fs,n),0,fs/5)<energy(render(lateCut,fs,n),0,fs/5)*.15,"late predelay failed");
  auto lateDelay=late;lateDelay[DTime]=500;lateDelay[DLevel]=-6;
  require(difference(render(late,fs,n),render(lateDelay,fs,n),0,fs*4/10)==0,"delay arrives too early");
  require(difference(render(late,fs,n),render(lateDelay,fs,n),fs/2)>1e-8,"delay branch inactive");
  auto moving=p;moving[Mod]=8;moving[DMod]=8;moving[DLevel]=-6;
  auto m=render(moving,fs,n,0,127,1),m2=render(moving,fs,n,0,509,1);
  require(difference(m,m2)==0,"modulated block dependence");
  require(difference(m,render(moving,fs,n,0,127,0))>1e-7,"motion inactive");
  // All 18 DSP parameters alter an appropriate excitation. DTime/DMod
  // need enabled Delay, while crossovers need nonunity RT multipliers.
  auto base=p;base[HF]=.5f;base[LF]=2;base[DLevel]=-9;base[Mod]=4;base[DMod]=4;
  auto ref=render(base,fs,n,0,257,1);
  for(int k=0;k<Count;++k){
   auto z=base;z[k]=(std::abs(z[k]-descriptors[k].min)>0.001f)?descriptors[k].min:descriptors[k].max;
   auto v=render(z,fs,n,0,257,1);
   if(!(difference(ref,v)>1e-9))throw std::runtime_error(std::string("inactive DSP parameter: ")+descriptors[k].id);
  }
  // No outside files. All preset values survive and produce a finite stereo field.
  for(const auto& preset:factoryPrograms){
   auto h=render(preset.params,44100,44100,0,256,1);const double en=energy(h);
   if(!(en>1e-10&&en<10))throw std::runtime_error(std::string("invalid factory state: ")+preset.name);
  }
  std::cout<<"Verified "<<std::size(factoryPrograms)<<" factory programs\n";
  // Stress: RT max, LF max, extreme Size/Diff/Density, rapidly changing controls.
  Engine engine;auto stress=p;stress[RT]=30;stress[LF]=4;stress[HF]=.2f;stress[Mod]=10;stress[DLevel]=-6;stress[DMod]=10;
  engine.prepare(48000,stress);constexpr int bs=137;
  std::array<float,bs> x{},y{},u{},v{};std::mt19937 rng(501);
  double peak=0;
  for(int block=0;block<8000;++block){
   if(block<3000&&block%31==0){
    stress[Size]=float(rng()%31);stress[Diff]=float(rng()%11);stress[Dens]=float(rng()%11);
    stress[Pre]=float(rng()%501);stress[DTime]=100+float(rng()%901);stress[ESelect]=float(rng()%32);
    stress[RT]=.2f+float(rng()%597)*.05f;stress[Roll]=80+float(rng()%699)*40;engine.setParams(stress);
   }
   for(int i=0;i<bs;++i){x[i]=block<2000?(float(rng()%20001)/10000-1)*.3f:0;y[i]=-x[i]*.25f;}
   engine.process(x.data(),y.data(),bs,u.data(),v.data(),1);
   for(int i=0;i<bs;++i){require(std::isfinite(u[i])&&std::isfinite(v[i]),"nonfinite automation");peak=std::max({peak,std::abs(double(u[i])),std::abs(double(v[i]))});}
  }
  require(peak<20,"automation instability");std::cout<<"Stress peak "<<peak<<"\n";
  engine.reset();x.fill(0);y.fill(0);engine.process(x.data(),y.data(),bs,u.data(),v.data(),1);
  for(int i=0;i<bs;++i)require(u[i]==0&&v[i]==0,"reset not silent");
  std::cout<<"PASS all DSP checks in "<<std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()<<" s\n";
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}
}
