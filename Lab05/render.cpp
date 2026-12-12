#include "Core.h"
#include <iostream>
#if defined(_WIN32)
#include <io.h>
#include <fcntl.h>
#endif
int main(int argc,char**argv){
    if(argc!=4)return 1;
#if defined(_WIN32)
    _setmode(_fileno(stdin),_O_BINARY);_setmode(_fileno(stdout),_O_BINARY);
#endif
#if defined(__AVX2__)
    _mm_setcsr(_mm_getcsr()|0x8040);
#endif
    int j=std::stoi(argv[1])-1,block=std::stoi(argv[3]);
    if(j<0||j>=8||block<1||block>4096)return 2;
    auto d=std::make_unique<lab5::Core>(std::stod(argv[2]));
    std::ifstream f("tuning.csv");std::string line;getline(f,line);
    for(int i=0;i<8;i++){
        getline(f,line);std::replace(line.begin(),line.end(),',',' ');
        int id,lag;double rt;float g;
        if(!(std::istringstream(line)>>id>>rt>>g>>lag)||id!=i+1)return 3;
        auto name="P"+std::to_string(id);
        std::ifstream a(name+".r7m",std::ios::binary),b(name+".lf");
        d->load(i,a,b,rt,g,lag);
    }
    float io[8192],a[4096],b[4096];
    while(std::cin.read((char*)io,block*8)||std::cin.gcount()){
        int n=int(std::cin.gcount()/8);
        for(int i=0;i<n;i++){a[i]=io[2*i];b[i]=io[2*i+1];}
        d->process(j,a,b,n,a,b);
        for(int i=0;i<n;i++){io[2*i]=a[i];io[2*i+1]=b[i];}
        std::cout.write((char*)io,n*8);
    }
}
