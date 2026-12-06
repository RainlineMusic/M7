#include "../Source/Engine.h"
#include <fstream>
#include <iostream>
#include <chrono>
int main(int argc,char**argv){
 try{
  if(argc<6)throw std::runtime_error("R7Render Bank in.f32 out.f32 sampleRate motion(0/1) [param=value...]");
  r7::Bank bank(argv[1]);auto p=r7::defaults();double fs=std::stod(argv[4]);float motion=std::stof(argv[5]);
  for(int i=6;i<argc;++i){std::string s(argv[i]);auto eq=s.find('=');if(eq==std::string::npos)throw std::runtime_error("Bad override "+s);
   bool found=false;for(int j=0;j<r7::Count;++j)if(s.substr(0,eq)==r7::descriptors[j].id){p[j]=std::stof(s.substr(eq+1));found=true;break;}if(!found)throw std::runtime_error("Unknown parameter "+s);
  }
  auto h=bank.build(p),v=bank.build(p,true);auto t0=std::chrono::steady_clock::now();
  constexpr int block=256;r7::MotionEngine e(h.ir,v.ir,fs,block);
  auto t1=std::chrono::steady_clock::now();std::ifstream in(argv[2],std::ios::binary);std::ofstream out(argv[3],std::ios::binary);
  if(!in||!out)throw std::runtime_error("Failed to open render files");
  std::array<float,block*2> input{},output{};std::array<float,block> l{},r{},a{},b{};size_t frames=0;
  while(in.read(reinterpret_cast<char*>(input.data()),sizeof(input))||in.gcount()>0){
   int size=int(in.gcount()/8);if(!size)break;
   for(int i=0;i<size;++i){l[i]=input[i*2];r[i]=input[i*2+1];}
   e.process(l.data(),r.data(),size,a.data(),b.data(),motion);
   for(int i=0;i<size;++i){output[i*2]=a[i];output[i*2+1]=b[i];}
   out.write(reinterpret_cast<const char*>(output.data()),size*8);frames+=size;
  }
  auto t2=std::chrono::steady_clock::now();std::cout<<"Frames "<<frames<<" Mode "<<(h.measured?"measured":"estimated")<<" Source "<<h.description<<" build "<<std::chrono::duration<double>(t1-t0).count()<<" s; render "<<std::chrono::duration<double>(t2-t1).count()<<" s\n";
 }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
