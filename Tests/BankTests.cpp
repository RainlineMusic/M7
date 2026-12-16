#include "../Source/Impulse/Model.h"
#include "../Source/FactoryPrograms.h"
#include <iostream>
#include <cmath>
#include <cstdlib>
using namespace r7;
static double difference(const r7imp::Kernel& a,const r7imp::Kernel& b){
 double sum=0;
 for(int ch=0;ch<4;ch++)for(size_t i=0;i<std::max(a.size(),b.size());i++){
  const double d=(i<a.size()?a.ch[ch][i]:0)-(i<b.size()?b.ch[ch][i]:0);
  sum+=d*d;
 }
 return sum;
}
int main(){
 const char* path=std::getenv("RAINLINE_R7_BANK");
 if(!path)return 77;
 r7imp::Bank bank(path);
 if(!bank.valid())return 1;
 const bool extra=std::filesystem::exists(std::filesystem::path(path)/"Extra"/"extra.tsv");
 int count=0;
 for(auto& program:factoryPrograms){
  auto h=bank.build(program.params);
  const auto energy=difference(h.ir,{});
  if(!(energy>1e-10&&std::isfinite(energy)))throw std::runtime_error(program.name);
  if(h.measured){++count;std::cout<<"Measured "<<program.name<<" "<<energy<<std::endl;}
 }
 if(extra&&count<6)return 2;
 auto p=factoryPrograms[10].params;
 p[DLevel]=-12.f;
 auto ref=bank.build(p).ir;
 const Params target={.55f,26,9,7,1600,.3f,800,.4f,2400,-18,28,800,8,90,35,300,-6,9};
 for(int i=0;i<Count;i++){
  auto q=p;q[i]=target[i];double e=difference(ref,bank.build(q).ir);
  std::cout<<descriptors[i].id<<" "<<e<<std::endl;
  if(!std::isfinite(e)||e<1.e-14)throw std::runtime_error(descriptors[i].id);
 }
 std::cout<<"PASS 148 presets and 18 Edit controls"<<std::endl;
}
