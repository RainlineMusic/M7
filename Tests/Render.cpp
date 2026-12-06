#include "../Source/Engine.h"
#include <fstream>
#include <iostream>
#include <chrono>
#include <stdexcept>
#include <string>
#include <cstdlib>
int main(int argc,char**argv){
 try{
  if(argc<5)throw std::runtime_error("R7Render in.f32 out.f32 sampleRate motion(0/1) [param=value...]");
  auto p=r7::defaults();double fs=std::stod(argv[3]);float motion=std::stof(argv[4]);
  for(int i=5;i<argc;++i){std::string s(argv[i]);auto eq=s.find('=');if(eq==std::string::npos)throw std::runtime_error("Bad override "+s);
   bool found=false;for(int j=0;j<r7::Count;++j)if(s.substr(0,eq)==r7::descriptors[j].id){p[j]=std::stof(s.substr(eq+1));found=true;break;}if(!found)throw std::runtime_error("Unknown parameter "+s);
  }
  r7::Engine e; e.prepare(fs,p);
  auto t=std::chrono::steady_clock::now();std::ifstream in(argv[1],std::ios::binary);std::ofstream out(argv[2],std::ios::binary);
  if(!in||!out)throw std::runtime_error("Failed to open render files");
  constexpr int block=256;std::array<float,block*2> buf{};std::array<float,block> l{},r{},a{},b{};size_t frames=0;
  while(in.read(reinterpret_cast<char*>(buf.data()),sizeof(buf))||in.gcount()>0){
   if(in.gcount()%8!=0)throw std::runtime_error("Truncated raw stereo input");
   int n=int(in.gcount()/8);
   for(int i=0;i<n;++i){l[i]=buf[i*2];r[i]=buf[i*2+1];}
   e.process(l.data(),r.data(),n,a.data(),b.data(),motion);
   for(int i=0;i<n;++i){buf[i*2]=a[i];buf[i*2+1]=b[i];}
   out.write(reinterpret_cast<const char*>(buf.data()),n*8);frames+=n;
  }
  if(!out)throw std::runtime_error("Output write failed");
  std::cout<<"Frames "<<frames<<" algorithmic render "<<std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count()<<" s\n";
 }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
