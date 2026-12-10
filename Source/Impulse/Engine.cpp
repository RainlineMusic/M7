#include "Engine.h"
#include <algorithm>
#include <stdexcept>
#include <cstring>
namespace r7imp {
namespace {
using Vec=std::vector<float>;
using F=juce::FloatVectorOperations;
using Channels=std::array<Vec,4>;
// Match the original JUCE Convolution resampler and its non-normalised gain.
Channels resample(const Kernel& h,double fs){
 Channels result;
 if(!h.size())return result;
 for(const auto& c:h.ch)if(c.size()!=h.size())throw std::runtime_error("Invalid IR channels");
 if(juce::approximatelyEqual(double(captureRate),fs))return h.ch;
 juce::AudioBuffer<float> original(4,int(h.size()));
 for(int c=0;c<4;++c)original.copyFrom(c,0,h.ch[c].data(),int(h.size()));
 juce::MemoryAudioSource source(original,false);
 juce::ResamplingAudioSource resampler(&source,false,4);
 const double ratio=captureRate/fs;
 const int count=juce::roundToInt(std::max(1.,h.size()/ratio));
 juce::AudioBuffer<float> output(4,count);
 resampler.setResamplingRatio(ratio);resampler.prepareToPlay(count,captureRate);
 resampler.getNextAudioBlock({&output,0,count});output.applyGain(float(ratio));
 for(int c=0;c<4;++c)result[c].assign(output.getReadPointer(c),output.getReadPointer(c)+count);
 return result;
}
struct Spectra {
 int bins,stride;
 Vec data;
 Spectra(int count,int p):bins(p+1),stride(2*(p+1)),data(size_t(count)*stride,0.f){}
 float* at(int i){return data.data()+size_t(i)*stride;}
 const float* at(int i)const{return data.data()+size_t(i)*stride;}
 void clear(){std::fill(data.begin(),data.end(),0.f);}
};
struct Stage {
 const int p,parts,outputs,bins;
 const int initialPhase;
 juce::dsp::FFT fft;
 Spectra ir,history,accum,work;
 Vec scratch;
 std::array<Vec,2> input;
 std::array<Vec,4> overlap;
 std::vector<unsigned char> nonzero,activeRoute;
 std::vector<juce::dsp::Complex<float>> complexIn,complexOut;
 std::array<bool,2> currentNonzero{};
 int pos=0,write=0,pending=-1,done=0;
 bool any=false,outputAny=false;
 Stage(int partSize,int partCount,int outCount,int phase,const Channels& h,const Channels& motion,size_t offset)
 :p(partSize),parts(partCount),outputs(outCount),bins(p+1),initialPhase(phase),fft(juce::roundToInt(std::log2(2*p))),
 ir(parts*outputs*2,p),history(parts*2,p),accum(outputs,p),work(outputs,p),scratch(4*p,0.f),nonzero(parts*2,0),activeRoute(parts*outputs*2,0){
  pos=initialPhase;
#if !JUCE_MAC && !JUCE_IOS
  // JUCE fallback real FFT allocates scratch for 32768-point transforms.
  // Use its allocation-free complex transform with owned scratch instead.
  if(p>=16384){complexIn.resize(2*p);complexOut.resize(2*p);}
#endif
  for(auto& c:input)c.resize(p);
  for(int o=0;o<outputs;++o)overlap[o].resize(p);
  for(int k=0;k<parts;++k)for(int o=0;o<outputs;++o)for(int in=0;in<2;++in){
   auto& channel=o<2?h[2*in+o]:motion[2*in+o-2];
   const size_t start=offset+size_t(k)*p;
   std::fill(scratch.begin(),scratch.end(),0.f);
   if(start>=channel.size())continue;
   const auto count=std::min(size_t(p),channel.size()-start);
   if(std::none_of(channel.data()+start,channel.data()+start+count,[](float x){return x!=0.f;}))continue;
   std::copy_n(channel.data()+start,count,scratch.data());
   const int route=(k*outputs+o)*2+in;activeRoute[route]=1;forward(ir.at(route));
  }
 }
 void forward(float* dest)noexcept{
  if(!complexIn.empty()){
   for(int i=0;i<2*p;++i)complexIn[i]={scratch[i],0.f};
   fft.perform(complexIn.data(),complexOut.data(),false);
   for(int i=0;i<bins;++i){dest[i]=complexOut[i].real();dest[bins+i]=complexOut[i].imag();}return;
  }
  fft.performRealOnlyForwardTransform(scratch.data(),true);
  for(int i=0;i<bins;++i){dest[i]=scratch[2*i];dest[bins+i]=scratch[2*i+1];}
 }
 void inverse(const float* src)noexcept{
  if(!complexIn.empty()){
   complexIn[0]={src[0],0.f};complexIn[p]={src[p],0.f};
   for(int i=1;i<p;++i){complexIn[i]={src[i],src[bins+i]};complexIn[2*p-i]=std::conj(complexIn[i]);}
   fft.perform(complexIn.data(),complexOut.data(),true);
   for(int i=0;i<2*p;++i)scratch[i]=complexOut[i].real();return;
  }
  for(int i=0;i<bins;++i){scratch[2*i]=src[i];scratch[2*i+1]=src[bins+i];}
  // JUCE's inverse supports the nonnegative half spectrum. Set DC/Nyquist imaginary to zero.
  scratch[1]=scratch[2*p+1]=0.f;
  fft.performRealOnlyInverseTransform(scratch.data());
 }
 void multiply(float* y,const float* x,const float* h)noexcept{
  F::addWithMultiply(y,x,h,bins);F::subtractWithMultiply(y,x+bins,h+bins,bins);
  F::addWithMultiply(y+bins,x,h+bins,bins);F::addWithMultiply(y+bins,x+bins,h,bins);
 }
 bool addRoute(Spectra& target,int k,int latest,int o)noexcept{
  int index=latest-k;if(index<0)index+=parts;bool active=false;
  for(int in=0;in<2;++in){const int slot=2*index+in,route=(k*outputs+o)*2+in;
   if(nonzero[slot]&&activeRoute[route]){multiply(target.at(o),history.at(slot),ir.at(route));active=true;}
  }
  return active;
 }
 void addPartition(Spectra& target,int k,int latest)noexcept{
  for(int o=0;o<outputs;++o)if(addRoute(target,k,latest,o))any=true;
 }
 void capture(const float* l,const float* r,int n)noexcept{
  const float* sources[]={l,r};
  for(int in=0;in<2;++in){
   std::copy_n(sources[in],n,input[in].data()+pos);
   if(!currentNonzero[in]){for(int i=0;i<n;++i)if(sources[in][i]!=0.f){currentNonzero[in]=true;break;}}
  }
 }
 void transformInput()noexcept{
  for(int in=0;in<2;++in){const int slot=2*write+in;nonzero[slot]=currentNonzero[in];if(!currentNonzero[in])continue;
   std::copy(input[in].begin(),input[in].end(),scratch.begin());std::fill(scratch.begin()+p,scratch.end(),0.f);forward(history.at(slot));
  }
 }
 void advance()noexcept{
  write=(write+1)%parts;pos=0;currentNonzero={};for(auto& c:input)std::fill(c.begin(),c.end(),0.f);
 }
 void reset()noexcept{
  pos=initialPhase;write=done=0;pending=-1;any=outputAny=false;currentNonzero={};std::fill(nonzero.begin(),nonzero.end(),0);
  for(auto& c:input)std::fill(c.begin(),c.end(),0.f);
  for(auto& c:overlap)std::fill(c.begin(),c.end(),0.f);
  accum.clear();work.clear(); // history is invalidated by its flags.
 }
 // Two zero-latency early partitions. Only the first partition and partial
 // input FFT need recalculating when the host supplies a short block.
 void processHead(const float* l,const float* r,int n,Channels& output)noexcept{
  if(pos==0){accum.clear();any=false;if(parts>1)addPartition(accum,1,write);}
  capture(l,r,n);transformInput();
  const bool previous=any;std::copy(accum.data.begin(),accum.data.end(),work.data.begin());
  addPartition(work,0,write);
  for(int o=0;o<outputs;++o){
   if(any)inverse(work.at(o));else std::fill_n(scratch.data(),2*p,0.f);
   for(int j=0;j<n;++j)output[o][j]=scratch[pos+j]+overlap[o][pos+j];
   if(pos+n==p)std::copy_n(scratch.data()+p,p,overlap[o].data());
  }
  any=previous;pos+=n;if(pos==p)advance();
 }
 // A tail stage starts at 2*p. The completed input block has one entire
 // partition period before its output is due. Spread multiply-accumulates
 // over that period so long IRs don't cause one giant burst on the audio thread.
 void processTail(const float* l,const float* r,int n,uint64_t time,Channels& ring,size_t mask)noexcept{
  int consumed=0;
  while(consumed<n){
   const int step=std::min(n-consumed,p-pos);capture(l+consumed,r+consumed,step);
   pos+=step;consumed+=step;
   if(pending>=0){
    const int target=int(int64_t(parts)*outputs*pos/p);
    while(done<target){
     const int o=done/parts,k=done%parts;
     if(addRoute(accum,k,pending,o))outputAny=true;
     ++done;
     if(k==parts-1){
      // All products for this output are ready. Its inverse FFT can run
      // early, independently of the other outputs, before the deadline.
      if(outputAny){inverse(accum.at(o));const size_t start=size_t(time+consumed+p-pos)&mask;
       const size_t first=std::min(size_t(2*p),mask+1-start);
       F::add(ring[o].data()+start,scratch.data(),int(first));
       if(first<size_t(2*p))F::add(ring[o].data(),scratch.data()+first,2*p-int(first));
      }
      outputAny=false;
     }
    }
   }
   if(pos==p){
    transformInput();pending=write;done=0;accum.clear();any=outputAny=false;advance();
   }
  }
 }
};
}
class MotionEngine::Matrix {
public:
 const int block,outputs;
 Matrix(const Kernel& coherent,const Kernel& fluctuation,double fs,int maxBlock)
 :block(std::min(256,juce::nextPowerOfTwo(std::max(1,maxBlock)))),outputs(hasMotion(fluctuation)?4:2){
  if(!coherent.size()||!std::isfinite(fs)||fs<=0)throw std::runtime_error("Invalid engine parameters");
  const auto h=resample(coherent,fs),m=outputs==4?resample(fluctuation,fs):Channels{};
  const size_t length=std::max(h[0].size(),m[0].size());
  head=std::make_unique<Stage>(block,length>size_t(block)?2:1,outputs,0,h,m,0);
  // Up to 8192 samples per tail partition. Larger IRs use 16384 to keep the
  // total arithmetic bounded; spectral work is spread across audio blocks.
  const int cap=length>size_t(fs*8)?16384:8192;
  int p=block,maxP=block;
  while(size_t(2*p)<length){const size_t remaining=length-size_t(2*p);
   const int count=p>=cap?int((remaining+p-1)/p):int(std::min(size_t(2),(remaining+p-1)/p));
   const int stageOutputs=m[0].size()>size_t(2*p)?outputs:2;
   // Stagger the FFT boundaries of different partition sizes. The initial
   // partial input is zero padded, retaining the exact absolute IR timing.
   tails.push_back(std::make_unique<Stage>(p,count,stageOutputs,p==block?0:p/2,h,m,size_t(2*p)));maxP=p;
   if(p>=cap)break;
   p*=2;
  }
  mask=size_t(4*maxP-1);
  for(int o=0;o<outputs;++o){ring[o].resize(mask+1);output[o].resize(block);}
 }
 static bool hasMotion(const Kernel& h){double energy=0;for(const auto& c:h.ch)for(float x:c)energy+=double(x)*x;return energy>1e-15;}
 int step(const float* l,const float* r,int n)noexcept{
  n=std::min(n,block-head->pos);
  head->processHead(l,r,n,output);
  for(auto& t:tails)t->processTail(l,r,n,time,ring,mask);
  const size_t start=size_t(time)&mask;
  const int first=std::min(n,int(mask+1-start));
  for(int o=0;o<outputs;++o){
   F::add(output[o].data(),ring[o].data()+start,first);F::clear(ring[o].data()+start,first);
   if(first<n){F::add(output[o].data()+first,ring[o].data(),n-first);F::clear(ring[o].data(),n-first);}
  }
  time+=n;return n;
 }
 void reset()noexcept{time=0;head->reset();for(auto& t:tails)t->reset();for(auto& r:ring)std::fill(r.begin(),r.end(),0.f);}
 Channels output;
private:
 std::unique_ptr<Stage> head;
 std::vector<std::unique_ptr<Stage>> tails;
 Channels ring;
 uint64_t time=0;size_t mask=0;
};
MotionEngine::MotionEngine(const Kernel& h,const Kernel& r,double fs,int maxBlock):
 matrix(std::make_unique<Matrix>(h,r,fs,maxBlock)),increment(1.45/fs){
 amount.reset(fs,.05);amount.setCurrentAndTargetValue(1.f);prev=randomValue();next=randomValue();
}
MotionEngine::~MotionEngine()=default;
float MotionEngine::randomValue()noexcept{
 rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
 return (float(rng>>8)*(2.f/16777215.f)-1.f)*2.009592f;
}
float MotionEngine::nextEnvelope()noexcept{
 float t=float(phase);float s=t*t*(3-2*t);float g=prev+(next-prev)*s;
 phase+=increment;if(phase>=1.){phase-=1.;prev=next;next=randomValue();}return g;
}
void MotionEngine::process(const float* l,const float* r,int n,float* outL,float* outR,float enable)noexcept{
 enable=std::clamp(enable,0.f,1.f);if(first){amount.setCurrentAndTargetValue(enable);first=false;}else amount.setTargetValue(enable);
 for(int i=0;i<n;){const int count=matrix->step(l+i,r+i,n-i);const auto& o=matrix->output;
  std::copy_n(o[0].data(),count,outL+i);std::copy_n(o[1].data(),count,outR+i);
  if(matrix->outputs==4)for(int j=0;j<count;++j){const float q=nextEnvelope()*amount.getNextValue();outL[i+j]+=q*o[2][j];outR[i+j]+=q*o[3][j];}
  i+=count;
 }
}
void MotionEngine::reset()noexcept{
 matrix->reset();rng=0x81bad95du;phase=0;prev=randomValue();next=randomValue();amount.setCurrentAndTargetValue(amount.getTargetValue());first=true;
}
}
