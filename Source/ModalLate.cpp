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
#if defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#endif
namespace r7 {
namespace {constexpr double piValue=3.14159265358979323846;double gain(double db){return std::pow(10.,db/20.);}}
namespace {
#if defined(__x86_64__) || defined(_M_X64)
#if defined(__GNUC__) || defined(__clang__)
__attribute__((target("avx2"),noinline))
#elif defined(_MSC_VER)
__declspec(noinline)
#endif
void stepAvx(int n,const double* pr,const double* pi,double* ar,double* ai,double* br,double* bi,const double* const* w,double x,double y,double& a,double& b) noexcept {
 auto aa=_mm256_setzero_pd(),bb=aa,xx=_mm256_set1_pd(x),yy=_mm256_set1_pd(y);
 for(int k=0;k<n;k+=4){
  auto p=_mm256_loadu_pd(pr+k),q=_mm256_loadu_pd(pi+k),ar0=_mm256_loadu_pd(ar+k),ai0=_mm256_loadu_pd(ai+k),br0=_mm256_loadu_pd(br+k),bi0=_mm256_loadu_pd(bi+k);
  auto u=_mm256_add_pd(_mm256_sub_pd(_mm256_mul_pd(ar0,p),_mm256_mul_pd(ai0,q)),xx),v=_mm256_add_pd(_mm256_mul_pd(ar0,q),_mm256_mul_pd(ai0,p));
  auto z=_mm256_add_pd(_mm256_sub_pd(_mm256_mul_pd(br0,p),_mm256_mul_pd(bi0,q)),yy),t=_mm256_add_pd(_mm256_mul_pd(br0,q),_mm256_mul_pd(bi0,p));
  _mm256_storeu_pd(ar+k,u);_mm256_storeu_pd(ai+k,v);_mm256_storeu_pd(br+k,z);_mm256_storeu_pd(bi+k,t);
  aa=_mm256_add_pd(aa,_mm256_add_pd(_mm256_sub_pd(_mm256_mul_pd(_mm256_loadu_pd(w[0]+k),u),_mm256_mul_pd(_mm256_loadu_pd(w[1]+k),v)),_mm256_sub_pd(_mm256_mul_pd(_mm256_loadu_pd(w[2]+k),z),_mm256_mul_pd(_mm256_loadu_pd(w[3]+k),t))));
  bb=_mm256_add_pd(bb,_mm256_add_pd(_mm256_sub_pd(_mm256_mul_pd(_mm256_loadu_pd(w[4]+k),u),_mm256_mul_pd(_mm256_loadu_pd(w[5]+k),v)),_mm256_sub_pd(_mm256_mul_pd(_mm256_loadu_pd(w[6]+k),z),_mm256_mul_pd(_mm256_loadu_pd(w[7]+k),t))));
 }
 double v[4];_mm256_storeu_pd(v,aa);a=v[0]+v[1]+v[2]+v[3];_mm256_storeu_pd(v,bb);b=v[0]+v[1]+v[2]+v[3];
}
bool hasAvx() noexcept {
#ifdef _MSC_VER
 int c[4];__cpuid(c,1);if((c[2]&(1<<27))==0||(c[2]&(1<<28))==0||(_xgetbv(0)&6)!=6)return false;__cpuidex(c,7,0);return (c[1]&(1<<5))!=0;
#else
 return __builtin_cpu_supports("avx2");
#endif
}
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
void stepNeon(int n,const double* pr,const double* pi,double* ar,double* ai,double* br,double* bi,const double* const* w,double x,double y,double& a,double& b) noexcept {
 auto aa=vdupq_n_f64(0),bb=aa,xx=vdupq_n_f64(x),yy=vdupq_n_f64(y);
 for(int k=0;k<n;k+=2){
  auto p=vld1q_f64(pr+k),q=vld1q_f64(pi+k),ar0=vld1q_f64(ar+k),ai0=vld1q_f64(ai+k),br0=vld1q_f64(br+k),bi0=vld1q_f64(bi+k);
  auto u=vaddq_f64(vsubq_f64(vmulq_f64(ar0,p),vmulq_f64(ai0,q)),xx),v=vaddq_f64(vmulq_f64(ar0,q),vmulq_f64(ai0,p));
  auto z=vaddq_f64(vsubq_f64(vmulq_f64(br0,p),vmulq_f64(bi0,q)),yy),t=vaddq_f64(vmulq_f64(br0,q),vmulq_f64(bi0,p));
  vst1q_f64(ar+k,u);vst1q_f64(ai+k,v);vst1q_f64(br+k,z);vst1q_f64(bi+k,t);
  aa=vaddq_f64(aa,vaddq_f64(vsubq_f64(vmulq_f64(vld1q_f64(w[0]+k),u),vmulq_f64(vld1q_f64(w[1]+k),v)),vsubq_f64(vmulq_f64(vld1q_f64(w[2]+k),z),vmulq_f64(vld1q_f64(w[3]+k),t))));
  bb=vaddq_f64(bb,vaddq_f64(vsubq_f64(vmulq_f64(vld1q_f64(w[4]+k),u),vmulq_f64(vld1q_f64(w[5]+k),v)),vsubq_f64(vmulq_f64(vld1q_f64(w[6]+k),z),vmulq_f64(vld1q_f64(w[7]+k),t))));
 }
 a=vaddvq_f64(aa);b=vaddvq_f64(bb);
}
#endif

}
void ModalLate::prepare(double rate){
 fs=rate; modes.resize(modaldata::count);for(int k=0;k<modaldata::count;++k){auto& m=modes[k];const auto& v=modaldata::modes[k];m.hz=std::atan2(v[1],v[0])*96000/(2*piValue);m.decay=-std::log(std::hypot(v[0],v[1]))*96000;std::copy_n(v+2,8,m.residue.begin());}
 for(auto* a:{&pr,&pi,&ar,&ai,&br,&bi})a->resize(modes.size());
 for(auto& a:weights)a.resize(modes.size());
 for(auto& a:onset)a.resize(size_t(std::ceil(rate*.04))+4);
 configured=false;configure(defaults());reset();
}
void ModalLate::configure(const Params& p) noexcept {
 if(configured&&p==last)return;
 last=p;configured=true;
 const double size=std::pow(2.,(12.-p[Size])/60.);const double rt=p[RT]/2.;
 delay=std::clamp(int(std::lround(modaldata::onset*fs/96000/size*(1.+(5.-p[Diff])*.035))),1,int(onset[0].size())-2);
 mod=p[Mod]<0?0:0.0001*(1+p[Mod]);active=int(modes.size());
 for(int k=0;k<active;++k){auto& m=modes[k];double f=m.hz*size;
  const double low=1./(1.+std::pow(f/std::max(1.f,p[LFC]),4.));const double high=1./(1.+std::pow(std::max(1.f,p[HFC])/std::max(1.,f),4.));
  const double mult=std::pow(p[LF],low)*std::pow(p[HF],high);
  const double radius=std::exp(-m.decay/(fs*rt*mult));const double a=2*piValue*f/fs;pr[k]=radius*std::cos(a);pi[k]=radius*std::sin(a);
  const double roll=p[Roll]>=27999?1.:std::min(1.,std::sqrt((1.+std::pow(f/28000.,2.))/(1.+std::pow(f/p[Roll],2.))));
  const double vlf=1.+(gain(p[VLF])-1.)/(1.+std::pow(f/120.,4.));
  const double density=1.+(p[Dens]-5.)*.035*std::cos(k*2.399963229728653);
  const double diffusion=1.+(p[Diff]-5.)*.025*std::sin(k*1.618033988749895);
  const double w=f>=fs*.49?0:roll*vlf*density*diffusion*96000./fs;
  for(int j=0;j<8;++j)weights[j][k]=m.residue[j]*w;
 }
}
void ModalLate::reset() noexcept {for(auto* a:{&ar,&ai,&br,&bi})std::fill(a->begin(),a->end(),0.);for(auto& a:onset)std::fill(a.begin(),a.end(),0.f);pos=0;phase=0;}
void ModalLate::tick(float l,float r,float& outL,float& outR,float motion) noexcept {
 // Fractional excitation delay modulation; zero modulation preserves the fitted response exactly.
 const int n=int(onset[0].size());const double d=std::clamp(double(delay)+motion*mod*fs*std::sin(phase),1.,double(n-2));phase+=2*piValue*.37/fs;if(phase>=2*piValue)phase-=2*piValue;
 const int di=int(d);const double frac=d-di;const int i=(pos+n-di)%n,j=(i+n-1)%n;
 const double x=(1-frac)*onset[0][i]+frac*onset[0][j],y=(1-frac)*onset[1][i]+frac*onset[1][j];onset[0][pos]=l;onset[1][pos]=r;if(++pos==n)pos=0;
 double a=0,b=0;
#if defined(__x86_64__) || defined(_M_X64)
 static const bool avx=hasAvx();
 if(avx){const double* w[8];for(int j=0;j<8;++j)w[j]=weights[j].data();stepAvx(active,pr.data(),pi.data(),ar.data(),ai.data(),br.data(),bi.data(),w,x,y,a,b);outL=float(a);outR=float(b);return;}
#elif defined(__aarch64__) || defined(_M_ARM64)
 {const double* w[8];for(int j=0;j<8;++j)w[j]=weights[j].data();stepNeon(active,pr.data(),pi.data(),ar.data(),ai.data(),br.data(),bi.data(),w,x,y,a,b);outL=float(a);outR=float(b);return;}
#endif
 for(int k=0;k<active;++k){const double u=ar[k]*pr[k]-ai[k]*pi[k]+x,v=ar[k]*pi[k]+ai[k]*pr[k];const double z=br[k]*pr[k]-bi[k]*pi[k]+y,t=br[k]*pi[k]+bi[k]*pr[k];ar[k]=u;ai[k]=v;br[k]=z;bi[k]=t;a+=weights[0][k]*u-weights[1][k]*v+weights[2][k]*z-weights[3][k]*t;b+=weights[4][k]*u-weights[5][k]*v+weights[6][k]*z-weights[7][k]*t;}
 outL=float(a);outR=float(b);
}
}
