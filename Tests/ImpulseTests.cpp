#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/Impulse/Engine.h"
#include "../Source/FactoryPrograms.h"
#include "ImpulseReference.h"
#include <iostream>
#include <random>
#include <chrono>
#include <iomanip>
#include <algorithm>
#include <cstdlib>
#include <stdexcept>
using Clock=std::chrono::steady_clock;
struct Result {std::array<std::vector<float>,2> out; double seconds=0,p99=0,max=0;};
template<class DSP> Result run(DSP& dsp,const std::array<std::vector<float>,2>& input,int block,bool variable,bool toggles){
 Result result;for(auto& c:result.out)c.resize(input[0].size());std::vector<double> timings;
 for(int pos=0,k=0;pos<int(input[0].size());++k){const int n=std::min(int(input[0].size())-pos,variable?1+(k*17+31)%block:block);
  const float motion=toggles?(k/41)%2:1.f;
  const auto t=Clock::now();dsp.process(input[0].data()+pos,input[1].data()+pos,n,result.out[0].data()+pos,result.out[1].data()+pos,motion);const double elapsed=std::chrono::duration<double>(Clock::now()-t).count();result.seconds+=elapsed;timings.push_back(elapsed*1e6);pos+=n;}
 std::sort(timings.begin(),timings.end());result.p99=timings[size_t(.99*(timings.size()-1))];result.max=timings.back();return result;
}
void compare(const r7imp::Kernel& h,const r7imp::Kernel& m,int fs,int block,int length,const char* name,bool variable,bool toggles,const std::array<std::vector<float>,2>* original=nullptr){
 std::array<std::vector<float>,2> in;std::mt19937 rng(73);std::uniform_real_distribution<float> dist(-.08f,.08f);for(int c=0;c<2;++c){in[c].resize(length);for(int i=0;i<length;++i)if(i<length*3/4)in[c][i]=dist(rng);in[c][c*7]=.75f;}
 if(original){in=*original;length=int(in[0].size());}
 juce::ScopedNoDenormals noDenormals;
 r7legacy::MotionEngine legacy(h,m,fs,block);r7imp::MotionEngine next(h,m,fs,block);
 auto old=run(legacy,in,block,variable,toggles),now=run(next,in,block,variable,toggles);
 double err=0,peak=0,ref=0;for(int c=0;c<2;++c)for(int i=0;i<length;++i){double a=old.out[c][i],b=now.out[c][i],d=a-b;err+=d*d;ref+=a*a;peak=std::max(peak,std::abs(d));}
 const double db=20*log10(std::max(peak,1e-20)),rel=10*log10(std::max(err/ref,1e-40));
 std::cout<<std::fixed<<std::setprecision(2)<<name<<" "<<fs<<"Hz "<<block<<" frames variable="<<variable<<" toggles="<<toggles<<" peak "<<db<<" dBFS relative RMS "<<rel<<" dB speed "<<old.seconds/now.seconds<<"x old "<<old.seconds<<" new "<<now.seconds<<" P99us "<<old.p99<<"/"<<now.p99<<" maxus "<<old.max<<"/"<<now.max<<std::endl;
 if(!std::isfinite(rel)||!std::isfinite(db)||db>-100||rel>-90)throw std::runtime_error("null comparison failed");
 next.reset();auto reset=run(next,in,block,variable,toggles);for(int c=0;c<2;++c)if(reset.out[c]!=now.out[c])throw std::runtime_error("reset failed");
}
// Independent direct-path oracle: delays surround every partition boundary,
// including the final large stage; both inputs tested separately and no Motion.
void checkRouting(){
 r7imp::Kernel h,empty;h.resize(65539);
 const int taps[]={0,1,126,127,128,255,256,257,511,512,1023,1024,16383,16384,32768,65538};
 for(int c=0;c<4;++c)for(int i:taps)h.ch[c][i]=(c+1)*((i%2)?-.013f:.015f);
 for(int side=0;side<2;++side){
  std::array<std::vector<float>,2> input;for(auto& c:input)c.resize(70001);input[side][7]=.75f;
  r7imp::MotionEngine dsp(h,empty,96000,127);if(dsp.latency()!=0)throw std::runtime_error("Unexpected latency");
  auto r=run(dsp,input,127,true,false);
  for(int c=0;c<2;++c)for(int i=0;i<int(input[0].size());++i){
   const float expected=i>=7&&size_t(i-7)<h.size()?.75f*h.ch[2*side+c][i-7]:0.f;
   if(!std::isfinite(r.out[c][i])||std::abs(r.out[c][i]-expected)>2e-6f)throw std::runtime_error("True Stereo route or partition timing error");
  }
 }
 std::cout<<"PASS absolute True Stereo routing and zero-latency partition boundaries"<<std::endl;
}
int main(int argc,char** argv){try{
 checkRouting();
 r7imp::Kernel h,m;h.resize(120123);m.resize(31235);std::mt19937 rng(432);std::uniform_real_distribution<float> dist(-1,1);for(int c=0;c<4;++c){for(size_t i=0;i<h.size();++i)h.ch[c][i]=dist(rng)*.002f*exp(-double(i)/25000);for(size_t i=0;i<m.size();++i)m.ch[c][i]=dist(rng)*.0005f*exp(-double(i)/8000);}
 for(int fs:{44100,48000,96000,192000})compare(h,m,fs,128,fs*2,"synthetic",true,true);
 for(int b:{64,128,256,512,1024,2048})compare(h,m,48000,b,96000,"synthetic",false,false);
 if(const char* bankPath=argc>1?argv[1]:std::getenv("RAINLINE_R7_BANK")){r7imp::Bank bank(bankPath);auto p=r7::defaults();for(int rt:{2,8,30}){p[r7::RT]=float(rt);auto a=bank.build(p),b=bank.build(p,true);std::string n="Base RT"+std::to_string(rt);compare(a.ir,b.ir,96000,128,96000*(rt==30?8:4),n.c_str(),false,false);}auto gold=r7::factoryPrograms[10].params;auto a=bank.build(gold),b=bank.build(gold,true);for(int block:{64,128,256,512,2048})compare(a.ir,b.ir,48000,block,48000*5,"Gold Hall",false,false);compare(a.ir,b.ir,96000,2048,96000*5,"Gold Hall",false,false);
  // Optional private dry signal for local null tests. Never bundled in CI.
  if(argc>2){juce::WavAudioFormat wav;for(int file=2;file<argc;++file){
   std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(new juce::FileInputStream(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[file]))),true));
   if(!reader||reader->lengthInSamples<=0||reader->lengthInSamples>20000000)throw std::runtime_error("Invalid dry WAV");
   const int fs=int(reader->sampleRate),frames=int(reader->lengthInSamples);
   juce::AudioBuffer<float> dry(2,frames);if(!reader->read(&dry,0,frames,0,true,true))throw std::runtime_error("Dry WAV read failed");
   std::array<std::vector<float>,2> input;for(int c=0;c<2;++c){input[c].assign(dry.getReadPointer(c),dry.getReadPointer(c)+frames);input[c].resize(frames+fs*4,0.f);}
   compare(a.ir,b.ir,fs,128,int(input[0].size()),"Gold Hall original dry",false,false,&input);
  }}
 }
 return 0;}catch(const std::exception& ex){std::cerr<<ex.what()<<"\n";return 1;}}
