#include "../Source/Engine.h"
#include "../Source/FactoryPrograms.h"
#include <iostream>
#include <stdexcept>
#include <cmath>
#include <random>
#include <chrono>
static void require(bool c,const char* message){if(!c)throw std::runtime_error(message);}
int main(int argc,char**argv){
 try{
  if(argc<2)throw std::runtime_error("Usage: R7CoreTests Bank");
  r7::Bank b(argv[1]);require(b.valid(),"bank missing");
  auto p=r7::defaults();int tested=0;
  for(auto& a:b.catalog()){
   auto h=b.load(a);require(h.size()==a.frames,"length");
   for(auto& c:h.ch)for(float x:c)require(std::isfinite(x),"non-finite");
   auto v=b.load(a,true);require(v.size()>0,"motion missing");for(auto& c:v.ch)for(float x:c)require(std::isfinite(x),"non-finite motion");
   auto model=b.build(a.p);require(model.measured,"anchor not found");++tested;
  }
  std::cout<<"Verified "<<tested<<" anchor records and all PCM frames\n";
  auto h=b.build(p).ir;
  for(double fs:{96000.,48000.,44100.}){
   r7::Engine engine(h,fs,256);
   for(int side=0;side<2;++side){
    engine.reset();int len=int(fs*std::min(3.,double(h.size())/r7::captureRate));
    std::vector<float> l(len),r(len),oL(len),oR(len);(side? r:l)[0]=1;
    int pos=0;while(pos<len){int n=std::min(127+(pos%129),len-pos);engine.process(l.data()+pos,r.data()+pos,n,oL.data()+pos,oR.data()+pos);pos+=n;}
    double sum=0,err=0;for(int i=0;i<len;++i){sum+=double(oL[i])*oL[i]+double(oR[i])*oR[i];if(fs==96000){double eL=oL[i]-h.ch[side*2][i],eR=oR[i]-h.ch[side*2+1][i];err+=eL*eL+eR*eR;}}
    require(sum>1e-10&&std::isfinite(sum),"no usable output");
    std::cout<<fs<<" Hz input "<<side<<" energy "<<sum<<" latency "<<engine.latency();
    if(fs==96000){double db=10*std::log10(std::max(err/sum,1e-30));std::cout<<" numerical null "<<db<<" dB";require(db<-85,"convolution routing or precision error");}
    std::cout<<"\n";
   }
  }
  {
   auto res=b.build(p,true).ir;r7::MotionEngine em(h,res,96000,256);
   constexpr int len=96000;std::vector<float> l(len),r(len),a(len),c(len),u(len),v(len);l[0]=1;
   em.process(l.data(),r.data(),len,a.data(),c.data(),0);
   double err=0,energy=0;for(int i=0;i<len;++i){double x=a[i]-h.ch[0][i],y=c[i]-h.ch[1][i];err+=x*x+y*y;energy+=double(a[i])*a[i]+double(c[i])*c[i];}
   require(10*std::log10(std::max(err/energy,1e-30))<-85,"coherent bypass inaccurate");
   em.reset();em.process(l.data(),r.data(),len,u.data(),v.data(),1);
   double diff=0;for(int i=0;i<len;++i){double x=u[i]-a[i],y=v[i]-c[i];diff+=x*x+y*y;require(std::isfinite(u[i])&&std::isfinite(v[i]),"bad motion");}
   require(diff>1e-8,"motion not active");std::cout<<"Motion difference energy "<<diff<<" ; coherent bypass accurate\n";
   em.reset();em.process(l.data(),r.data(),len,a.data(),c.data(),1);
   double repeat=0;for(int i=0;i<len;++i)repeat+=double(u[i]-a[i])*(u[i]-a[i])+double(v[i]-c[i])*(v[i]-c[i]);
   require(repeat<1e-12,"motion not repeatable after reset");
  }
  std::mt19937 r(502);for(int k=0;k<12;++k){
   auto v=p;v[r7::Size]=float(r()%31);v[r7::RT]=k==0?30.f:.5f+float(r()%40)*.1f;
   v[r7::Diff]=float(r()%11);v[r7::Dens]=float(r()%11);v[r7::HF]=.4f;v[r7::LF]=2;v[r7::Pre]=37;
   v[r7::ESelect]=float(r()%32);v[r7::VLF]=-7;v[r7::DLevel]=-13;v[r7::DTime]=440;
   auto z=b.build(v);require(z.ir.size()>0,"empty mapped combination");
   for(auto& c:z.ir.ch)for(float x:c)require(std::isfinite(x),"bad mapped output");
   std::cout<<"Combination "<<k<<" frames "<<z.ir.size()<<"\n";
  }
  for(const auto& preset:r7::factoryPrograms){
   for(bool motion:{false,true}){
    auto model=b.build(preset.params,motion);
    require(model.ir.size()>0,"empty factory kernel");
    double energy=0;
    for(const auto& channel:model.ir.ch)for(float sample:channel){
     require(std::isfinite(sample),"non-finite factory kernel");
     energy+=double(sample)*sample;
    }
    if(!motion&&!(energy>1e-10&&energy<100.0))
     throw std::runtime_error(std::string("factory kernel energy: ")+preset.name);
   }
  }
  std::cout<<"Verified "<<std::size(r7::factoryPrograms)<<" factory kernels and motion fields\n";
  std::cout<<"PASS\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}
}
