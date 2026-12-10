#include "ImpulseReference.h"
#include <algorithm>
#include <stdexcept>
namespace r7legacy {
namespace {int head(size_t len){return len>r7::captureRate*12u?32768:len>r7::captureRate*4u?16384:len>r7::captureRate*1u?8192:4096;}}
Engine::Engine(const Kernel& h,double fs,int maximumBlock):
 block(std::max(1,maximumBlock)),queue(8),
 convL(juce::dsp::Convolution::NonUniform{head(h.size())},queue),
 convR(juce::dsp::Convolution::NonUniform{head(h.size())},queue),a(2,block),b(2,block){
 if(h.size()==0||!std::isfinite(fs)||fs<=0)throw std::runtime_error("Invalid engine parameters");
 juce::AudioBuffer<float> l(2,int(h.size())),r(2,int(h.size()));
 for(int c=0;c<2;++c){l.copyFrom(c,0,h.ch[c].data(),int(h.size()));r.copyFrom(c,0,h.ch[c+2].data(),int(h.size()));}
 using C=juce::dsp::Convolution;
 convL.loadImpulseResponse(std::move(l),r7::captureRate,C::Stereo::yes,C::Trim::no,C::Normalise::no);
 convR.loadImpulseResponse(std::move(r),r7::captureRate,C::Stereo::yes,C::Trim::no,C::Normalise::no);
 juce::dsp::ProcessSpec spec{fs,juce::uint32(block),2};
 convL.prepare(spec);convR.prepare(spec);
 if(convL.getLatency()!=convR.getLatency())throw std::runtime_error("Stereo convolution latency mismatch");
}
void Engine::process(const float* left,const float* right,int n,float* outL,float* outR) noexcept{
 for(int offset=0;offset<n;offset+=block){
  int len=std::min(block,n-offset);
  for(int c=0;c<2;++c){a.copyFrom(c,0,left+offset,len);b.copyFrom(c,0,right+offset,len);}
  auto ab=juce::dsp::AudioBlock<float>(a).getSubBlock(0,size_t(len));
  auto bb=juce::dsp::AudioBlock<float>(b).getSubBlock(0,size_t(len));
  convL.process(juce::dsp::ProcessContextReplacing<float>(ab));
  convR.process(juce::dsp::ProcessContextReplacing<float>(bb));
  juce::FloatVectorOperations::add(outL+offset,a.getReadPointer(0),b.getReadPointer(0),len);
  juce::FloatVectorOperations::add(outR+offset,a.getReadPointer(1),b.getReadPointer(1),len);
 }
}
void Engine::reset()noexcept{convL.reset();convR.reset();}
}
namespace r7legacy {
MotionEngine::MotionEngine(const Kernel& h,const Kernel& r,double fs,int maxBlock):
 main(h,fs,maxBlock),fluct(2,std::max(1,maxBlock)),increment(1.45/fs){
 if(r.size()>0){
  double e=0;for(auto& c:r.ch)for(float v:c)e+=double(v)*v;
  if(e>1e-15)fluctuating=std::make_unique<Engine>(r,fs,maxBlock);
 }
 // Measured MOD tone baseband median ~0.4 Hz, rather than an arbitrary high-rate chorus.
 amount.reset(fs,.05);amount.setCurrentAndTargetValue(1.f);prev=randomValue();next=randomValue();
}
float MotionEngine::randomValue()noexcept{
 rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
 // uniform +/-sqrt(3) -> unit variance. Smoothstep interpolation reduces variance
 // by 26/35; restore it analytically so expected branch energy equals measured variance.
 return (float(rng>>8)*(2.f/16777215.f)-1.f)*2.009592f;
}
float MotionEngine::nextEnvelope()noexcept{
 float t=float(phase);float s=t*t*(3-2*t);float g=prev+(next-prev)*s;
 phase+=increment;if(phase>=1.){phase-=1.;prev=next;next=randomValue();}
 return g;
}
void MotionEngine::process(const float* l,const float* r,int n,float* outL,float* outR,float enable)noexcept{
 enable=std::clamp(enable,0.f,1.f);if(first){amount.setCurrentAndTargetValue(enable);first=false;}else amount.setTargetValue(enable);int max=main.maxBlock();
 for(int i=0;i<n;i+=max){
  int len=std::min(max,n-i);main.process(l+i,r+i,len,outL+i,outR+i);
  if(fluctuating){
   auto* a=fluct.getWritePointer(0);auto* b=fluct.getWritePointer(1);
   fluctuating->process(l+i,r+i,len,a,b);
   for(int j=0;j<len;++j){float q=nextEnvelope()*amount.getNextValue();outL[i+j]+=q*a[j];outR[i+j]+=q*b[j];}
  }
 }
}
void MotionEngine::reset()noexcept{
 main.reset();if(fluctuating)fluctuating->reset();rng=0x81bad95du;phase=0;prev=randomValue();next=randomValue();
 amount.setCurrentAndTargetValue(amount.getTargetValue());first=true;
}
}
