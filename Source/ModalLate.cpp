#include "ModalLate.h"
#include "ModalCoefficients.h"
#include <algorithm>
#include <cmath>
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#ifdef _MSC_VER
#include <intrin.h>
#endif
#endif
#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
#include <arm_neon.h>
#endif
namespace r7 {
namespace {constexpr double piValue=3.14159265358979323846;double gain(double db){return std::pow(10.,db/20.);}}
namespace {
#if defined(__x86_64__) || defined(_M_X64)
#if defined(__GNUC__) || defined(__clang__)
__attribute__((target("avx2,fma"),noinline))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
void stepAvx(int modes,int n,const double* pr,const double* pi,double* ar,double* ai,double* br,double* bi,const double* const* w,const double* x,const double* y,float* outL,float* outR) noexcept {
 // Cache each pole and both complex states in registers for a full time tile.
 // Accumulate vector lanes in exactly the same mode order as the old loop.
 alignas(32) double sumsL[64][4]{},sumsR[64][4]{};
 for(int k=0;k<modes;k+=4){
  const auto p=_mm256_loadu_pd(pr+k),q=_mm256_loadu_pd(pi+k);
  auto u=_mm256_loadu_pd(ar+k),v=_mm256_loadu_pd(ai+k),z=_mm256_loadu_pd(br+k),t=_mm256_loadu_pd(bi+k);
  const auto w0=_mm256_loadu_pd(w[0]+k),w1=_mm256_loadu_pd(w[1]+k),w2=_mm256_loadu_pd(w[2]+k),w3=_mm256_loadu_pd(w[3]+k);
  // Right-channel weights remain L1-resident memory operands to avoid register spills.
  for(int s=0;s<n;++s){
   const auto xx=_mm256_broadcast_sd(x+s),yy=_mm256_broadcast_sd(y+s);
   const auto nu=_mm256_fnmadd_pd(v,q,_mm256_fmadd_pd(u,p,xx)),nv=_mm256_fmadd_pd(v,p,_mm256_mul_pd(u,q));
   const auto nz=_mm256_fnmadd_pd(t,q,_mm256_fmadd_pd(z,p,yy)),nt=_mm256_fmadd_pd(t,p,_mm256_mul_pd(z,q));
   u=nu;v=nv;z=nz;t=nt;
   auto oa=_mm256_mul_pd(w0,u);oa=_mm256_fnmadd_pd(w1,v,oa);oa=_mm256_fmadd_pd(w2,z,oa);oa=_mm256_fnmadd_pd(w3,t,oa);
   auto ob=_mm256_mul_pd(_mm256_loadu_pd(w[4]+k),u);ob=_mm256_fnmadd_pd(_mm256_loadu_pd(w[5]+k),v,ob);ob=_mm256_fmadd_pd(_mm256_loadu_pd(w[6]+k),z,ob);ob=_mm256_fnmadd_pd(_mm256_loadu_pd(w[7]+k),t,ob);
   _mm256_store_pd(sumsL[s],_mm256_add_pd(_mm256_load_pd(sumsL[s]),oa));_mm256_store_pd(sumsR[s],_mm256_add_pd(_mm256_load_pd(sumsR[s]),ob));
  }
  _mm256_storeu_pd(ar+k,u);_mm256_storeu_pd(ai+k,v);_mm256_storeu_pd(br+k,z);_mm256_storeu_pd(bi+k,t);
 }
 for(int s=0;s<n;++s){auto* a=sumsL[s];auto* b=sumsR[s];outL[s]=float(a[0]+a[1]+a[2]+a[3]);outR[s]=float(b[0]+b[1]+b[2]+b[3]);}
}
bool hasAvx() noexcept {
#ifdef _MSC_VER
 int c[4];__cpuid(c,1);if((c[2]&(1<<27))==0||(c[2]&(1<<28))==0||(c[2]&(1<<12))==0||(_xgetbv(0)&6)!=6)return false;__cpuidex(c,7,0);return (c[1]&(1<<5))!=0;
#else
 return __builtin_cpu_supports("avx2")&&__builtin_cpu_supports("fma");
#endif
}
#endif
#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
void stepNeon(int n,const double* pr,const double* pi,double* ar,double* ai,double* br,double* bi,const double* const* w,double x,double y,double& a,double& b) noexcept {
 auto aa=vdupq_n_f64(0),bb=aa,xx=vdupq_n_f64(x),yy=vdupq_n_f64(y);
 for(int k=0;k<n;k+=2){
  auto p=vld1q_f64(pr+k),q=vld1q_f64(pi+k),ar0=vld1q_f64(ar+k),ai0=vld1q_f64(ai+k),br0=vld1q_f64(br+k),bi0=vld1q_f64(bi+k);
  auto u=vfmsq_f64(vfmaq_f64(xx,ar0,p),ai0,q),v=vfmaq_f64(vmulq_f64(ar0,q),ai0,p);
  auto z=vfmsq_f64(vfmaq_f64(yy,br0,p),bi0,q),t=vfmaq_f64(vmulq_f64(br0,q),bi0,p);
  vst1q_f64(ar+k,u);vst1q_f64(ai+k,v);vst1q_f64(br+k,z);vst1q_f64(bi+k,t);
  auto oa=vfmaq_f64(vdupq_n_f64(0),vld1q_f64(w[0]+k),u);oa=vfmsq_f64(oa,vld1q_f64(w[1]+k),v);oa=vfmaq_f64(oa,vld1q_f64(w[2]+k),z);oa=vfmsq_f64(oa,vld1q_f64(w[3]+k),t);
  auto ob=vfmaq_f64(vdupq_n_f64(0),vld1q_f64(w[4]+k),u);ob=vfmsq_f64(ob,vld1q_f64(w[5]+k),v);ob=vfmaq_f64(ob,vld1q_f64(w[6]+k),z);ob=vfmsq_f64(ob,vld1q_f64(w[7]+k),t);
  aa=vaddq_f64(aa,oa);bb=vaddq_f64(bb,ob);
 }
 a=vaddvq_f64(aa);b=vaddvq_f64(bb);
}
#endif

}
void ModalLate::prepare(double rate){
 fs=rate; modes.resize(modaldata::count);for(int k=0;k<modaldata::count;++k){auto& m=modes[k];const auto& v=modaldata::modes[k];m.hz=std::atan2(v[1],v[0])*96000/(2*piValue);m.decay=-std::log(std::hypot(v[0],v[1]))*96000;std::copy_n(v+2,8,m.residue.begin());}
 for(auto* a:{&pr,&pi,&ar,&ai,&br,&bi})a->resize(modes.size());
 for(auto& a:weights)a.resize(modes.size());
 for(size_t i=0;i<weights.size();++i)weightPointers[i]=weights[i].data();
 // Include the hardware predelay range (0–500 ms) after the fitted onset.
 for(auto& a:onset)a.resize(size_t(std::ceil(rate*.505))+4);
 configured=false;configure(defaults());reset();
}
void ModalLate::configure(const Params& p) noexcept {
 if(configured&&p==last)return;
 last=p;configured=true;
 const double size=std::pow(2.,(12.-p[Size])/60.);const double rt=p[RT]/2.;
 delay=std::clamp(int(std::lround(modaldata::onset*fs/96000/size*(1.+(5.-p[Diff])*.035)
                                  +(p[Pre]*fs/1000.))),1,int(onset[0].size())-2);
 mod=p[Mod]<0?0:0.0001*(1+p[Mod]);active=int(modes.size());
 for(int k=0;k<active;++k){auto& m=modes[k];double f=m.hz*size;
  const double low=1./(1.+std::pow(f/std::max(1.f,p[LFC]),4.));const double high=1./(1.+std::pow(std::max(1.f,p[HFC])/std::max(1.,f),4.));
  const double mult=std::pow(p[LF],low)*std::pow(p[HF],high);
  const double radius=std::exp(-m.decay/(fs*rt*mult));const double a=2*piValue*f/fs;pr[k]=radius*std::cos(a);pi[k]=radius*std::sin(a);
  const double roll=p[Roll]>=fullFrequency-.5f?1.:std::min(1.,std::sqrt((1.+std::pow(f/28000.,2.))/(1.+std::pow(f/p[Roll],2.))));
  const double vlf=1.+(gain(p[VLF])-1.)/(1.+std::pow(f/120.,4.));
  const double density=1.+(p[Dens]-5.)*.035*std::cos(k*2.399963229728653);
  const double diffusion=1.+(p[Diff]-5.)*.025*std::sin(k*1.618033988749895);
  const double w=f>=fs*.49?0:roll*vlf*density*diffusion*96000./fs;
  for(int j=0;j<8;++j)weights[j][k]=float(m.residue[j]*w);
 }
}
void ModalLate::reset() noexcept {for(auto* a:{&ar,&ai,&br,&bi})std::fill(a->begin(),a->end(),0.);for(auto& a:onset)std::fill(a.begin(),a.end(),0.f);pos=0;phase=0;}
void ModalLate::process(const float* l,const float* r,const float* motion,int count,float* outL,float* outR) noexcept {
 // Coefficients are constant within each <=64-sample control tile.
 double x[64]{},y[64]{};const int n=int(onset[0].size());
 for(int s=0;s<count;++s){
  if(mod>0&&motion[s]!=0){const double d=std::clamp(double(delay)+motion[s]*mod*fs*std::sin(phase),1.,double(n-2));const int di=int(d);const double frac=d-di;const int i=(pos+n-di)%n,j=(i+n-1)%n;x[s]=(1-frac)*onset[0][i]+frac*onset[0][j];y[s]=(1-frac)*onset[1][i]+frac*onset[1][j];}
  else {const int i=(pos+n-delay)%n;x[s]=onset[0][i];y[s]=onset[1][i];}
  phase+=2*piValue*.37/fs;if(phase>=2*piValue)phase-=2*piValue;
  onset[0][pos]=std::isfinite(l[s])?l[s]:0.f;onset[1][pos]=std::isfinite(r[s])?r[s]:0.f;if(++pos==n)pos=0;
 }
#if defined(__x86_64__) || defined(_M_X64)
 static const bool avx=hasAvx();
 if(avx){stepAvx(active,count,pr.data(),pi.data(),ar.data(),ai.data(),br.data(),bi.data(),weightPointers.data(),x,y,outL,outR);return;}
#endif
 for(int s=0;s<count;++s){double a=0,b=0;
#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
  stepNeon(active,pr.data(),pi.data(),ar.data(),ai.data(),br.data(),bi.data(),weightPointers.data(),x[s],y[s],a,b);
#else
  for(int k=0;k<active;++k){const double u=ar[k]*pr[k]-ai[k]*pi[k]+x[s],v=ar[k]*pi[k]+ai[k]*pr[k];const double z=br[k]*pr[k]-bi[k]*pi[k]+y[s],t=br[k]*pi[k]+bi[k]*pr[k];ar[k]=u;ai[k]=v;br[k]=z;bi[k]=t;a+=weights[0][k]*u-weights[1][k]*v+weights[2][k]*z-weights[3][k]*t;b+=weights[4][k]*u-weights[5][k]*v+weights[6][k]*z-weights[7][k]*t;}
#endif
  outL[s]=float(a);outR[s]=float(b);
 }
}
}
