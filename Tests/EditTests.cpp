#include "../Source/Engine.h"
#include "../Lab05/Core.h"
#include <iostream>
using namespace r7;
using Audio=std::vector<float>;
double residual(const Audio& a,const Audio& b){
    double sum=0;
    for(size_t i=0;i<a.size();++i){
        double d=a[i]-b[i];
        if(!std::isfinite(d))throw std::runtime_error("nonfinite Edit output");
        sum+=d*d;
    }
    return sum;
}
int main(){
    constexpr int rate=48000,n=rate/2;
    auto lab=std::make_unique<lab5::Core>(rate);
    const double seconds[]={2.25,1.8,.875,.6,1.125,1.8,2.4,.55};
    const float levels[]={.35924854f,.21302029f,.3314942f,.35924854f,.25018377f,.22175862f,.27f,0};
    for(int i=0;i<8;i++){
        auto name="Lab05/P"+std::to_string(i+1);
        std::ifstream a(name+".r7m",std::ios::binary),b(name+".lf");
        lab->load(i,a,b,seconds[i],levels[i],i==2?1920:i==7?0:3840);
    }
    for(int mode:{0,1}){
        Engine engine({},true);
        if(mode)engine.attachLab(lab.get(),6);
        Params p=defaults();p[HF]=.65f;p[LF]=1.4f;p[DLevel]=-12;
        engine.prepare(rate,p);
        auto render=[&](Params settings,int block=127,float motion=1){
            engine.setParams(settings);engine.reset();lab->reset();
            Audio in(n),out(2*n);in[0]=1;in[29]=-.3f;
            for(int i=0;i<n;i+=block)
                engine.process(in.data()+i,in.data()+i,std::min(block,n-i),out.data()+i,out.data()+n+i,motion);
            return out;
        };
        auto ref=render(p);
        if(residual(ref,render(p,2048))>1.e-14)throw std::runtime_error("block size dependence");
        const Params target={.55f,26,9,1,1600,.3f,800,.4f,2400,-18,28,800,8,90,35,300,-6,9};
        for(int i=0;i<Count;i++){
            auto q=p;q[i]=target[i];
            double d=residual(ref,render(q));
            std::cout<<mode<<" "<<descriptors[i].id<<" "<<d<<std::endl;
            if(d<1e-12)throw std::runtime_error("inactive Edit control");
        }
        auto early=p;early[Mix]=40;auto changed=early;changed[Pre]=500;changed[DLevel]=-6;
        if(residual(render(early),render(changed))!=0)throw std::runtime_error("delay leaked to early");
        auto late=p;late[Mix]=0;changed=late;changed[ERoll]=80;changed[ESelect]=26;
        if(residual(render(late),render(changed))!=0)throw std::runtime_error("early leaked to late");
        auto bassEnergy=[&](const Audio& signal){
            double energy=0;
            for(int ch=0;ch<2;ch++){
                double x=0,y=0;
                for(int i=0;i<n;++i){
                    x+=.01*(signal[ch*n+i]-x);y+=.01*(x-y);energy+=y*y;
                }
            }
            return energy;
        };
        changed=late;changed[VLF]=-20;
        if(bassEnergy(render(changed))>.5*bassEnergy(render(late)))
            throw std::runtime_error("insufficient VLF attenuation");
        auto off=p;off[DLevel]=-60;changed=off;changed[DTime]=996;changed[DMod]=10;
        if(residual(render(off),render(changed))!=0)throw std::runtime_error("disabled delay");
        changed=p;changed[DMod]=10;changed[Mod]=10;
        if(residual(render(p,127,0),render(changed,127,0))!=0)throw std::runtime_error("motion switch");
        if(mode)for(int j=0;j<8;++j){
            engine.attachLab(lab.get(),j);
            if(residual(render(late),Audio(2*n))<1e-10)throw std::runtime_error("silent profile");
        }
    }
}
