#include "Model.h"
#include "../HardwareParameters.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <limits>
#include <cstring>
#include <complex>
#include <locale>
namespace r7imp {
namespace {
constexpr double pi=3.141592653589793, log60=6.907755278982137;
bool eq(float a,float b){return std::abs(a-b)<.001f;}
float gain(float db){return std::pow(10.f,db/20.f);}
float mix(float v){return v<=0?0.f:gain(v-20);}
double logr(float a,float b){return std::abs(std::log(std::max(a,.01f)/std::max(b,.01f)));}
size_t shiftMs(float m){return size_t(std::max(0.f,m)*captureRate/1000.f+.5f);}
void add(Kernel& to,const Kernel& from,float g=1,size_t offset=0){
 if(g==0||!from.size())return;
 to.resize(std::max(to.size(),from.size()+offset));
 for(int c=0;c<4;++c)for(size_t i=0;i<from.size();++i)to.ch[c][i+offset]+=g*from.ch[c][i];
}
void scale(Kernel& h,float g){for(auto& c:h.ch)for(auto& a:c)a*=g;}
double energy(const Kernel& h){double e=0;for(auto& c:h.ch)for(auto a:c)e+=double(a)*a;return e;}
Kernel blend(Kernel a,Kernel b,float t){
 double target=(1-t)*energy(a)+t*energy(b);scale(a,1-t);add(a,b,t);
 double e=energy(a);if(e>1e-20&&target>0)scale(a,float(std::sqrt(target/e)));
 return a;
}
bool inactive(const Params&a,const Params&b,int i){
 if(i==HFC&&eq(a[HF],1)&&eq(b[HF],1))return true;
 if(i==LFC&&eq(a[LF],1)&&eq(b[LF],1))return true;
 if((i==DTime||i==DMod)&&a[DLevel]<=-21&&b[DLevel]<=-21)return true;
 return false;
}
bool same(const Params&a,const Params&b){for(int i=0;i<Count;++i)if(!inactive(a,b,i)&&!eq(a[i],b[i]))return false;return true;}
bool relevant(int i,bool e){
 if(e)return i==ESelect||i==ERoll||i==VLF||i==RT;
 return i==RT||i==Size||i==Diff||i==Dens||i==Roll||i==HF||i==HFC||i==LF||i==LFC||i==VLF||i==Mod;
}
double pole(float f){return std::exp(-2*pi*std::clamp(double(f),20.,45000.)/captureRate);}
void relativeLowpass(std::vector<float>& c,float oldF,float newF){
 if(eq(oldF,newF))return;
 // Filter-ratio approximation: never allow unbounded inverse filtering.
 const double a=pole(oldF),b=pole(newF),ratio=std::clamp((1-b)/(1-a),.001,3.98);
 double prev=0,state=0;for(auto& x:c){double in=x;state=b*state+ratio*(in-a*prev);prev=in;x=float(state);}
}
void shape(Kernel& h,const Params& from,const Params& to,bool early){
 if(!h.size())return;
 const double vlow=pole(100);
 // Partition at both old and new crossovers; every component receives the
 // difference between the target and original log-amplitude decay slopes.
 std::array<float,4> crossings{from[LFC],to[LFC],from[HFC],to[HFC]};
 std::sort(crossings.begin(),crossings.end());
 const auto count=std::unique(crossings.begin(),crossings.end())-crossings.begin();
 std::array<double,5> poles{},steps{};
 auto rate=[](const Params& p,double f){
  double factor=1;
  if(f<p[LFC])factor*=p[LF];
  if(f>=p[HFC])factor*=p[HF];
  return 1./(p[RT]*factor);
 };
 bool decay=false;
 for(int i=0;i<=count;++i){
  if(i<count)poles[i]=pole(crossings[i]);
  double frequency=i==0?0.:i==count?45000.:std::sqrt(double(crossings[i-1])*crossings[i]);
  const double change=rate(to,frequency)-rate(from,frequency);
  steps[i]=std::exp(-log60*change/captureRate);
  decay=decay||std::abs(change)>1e-8;
 }
 for(auto& c:h.ch){
  relativeLowpass(c,from[early?ERoll:Roll],to[early?ERoll:Roll]);
  if(!early&&decay){
   std::array<double,5> state{},envelope{1,1,1,1,1};
   for(auto& x:c){
    const double input=x;
    double previous=0,result=0;
    for(int i=0;i<=count;++i){
     const double filtered=i==count?input:(state[i]=poles[i]*state[i]+(1-poles[i])*input);
     result+=(filtered-previous)*envelope[i];
     previous=filtered;
     envelope[i]=std::min(63.1,envelope[i]*steps[i]);
    }
    x=float(result);
   }
  }
  if(early&&!eq(to[RT],from[RT])){
   // Early Select contains the initial VLF field. Change only this low
   // component when RT moves; cap the extrapolation outside the early capture.
   double lo=0,envelope=1;
   const double step=std::exp(-log60*(1./to[RT]-1./from[RT])/captureRate);
   for(auto& x:c){lo=vlow*lo+(1-vlow)*x;x+=float((envelope-1)*lo);envelope=std::min(3.98,envelope*step);}
  }
  if(!eq(from[VLF],to[VLF])){
   float g=gain(to[VLF]-from[VLF]);double lo=0;
   size_t i=0;for(auto& x:c){
    lo=vlow*lo+(1-vlow)*x;
    double t=double(i++)/captureRate, w=t<.15?1.:std::exp(-(t-.15)/.16);
    x+=float((g-1)*lo*w);
   }
  }
 }
 // Suppress noisy artificially-amplified tails. Exact anchor paths bypass shaping.
 size_t m=std::min(h.size(),size_t(1920));for(auto& c:h.ch)for(size_t i=0;i<m;++i)c[c.size()-m+i]*=float(m-1-i)/std::max<size_t>(1,m-1);
}
std::vector<std::string> split(std::string s,char delim){std::vector<std::string> v;std::istringstream in(s);std::string x;while(std::getline(in,x,delim))v.push_back(x);return v;}
uint32_t u32(const unsigned char* b){return uint32_t(b[0])|uint32_t(b[1])<<8|uint32_t(b[2])<<16|uint32_t(b[3])<<24;}
}
Bank::Bank(const std::filesystem::path& p):root(p){
 readManifest(root/"manifest.tsv",false);
 if(anchors.empty())throw std::runtime_error("Empty bank");
 readManifest(root/"Extra"/"extra.tsv",true);
}
void Bank::readManifest(const std::filesystem::path& path,bool extra){
 std::ifstream f(path);if(!f)return;
 auto number=[](const std::string& value){
  std::istringstream input(value);input.imbue(std::locale::classic());
  float x=0;if(!(input>>x)||!std::isfinite(x))throw std::runtime_error("Bad bank value");
  return x;
 };
 std::string s;if(!extra)std::getline(f,s);
 while(std::getline(f,s)){
  auto v=split(s,'\t');const bool legacy=v.size()==4+19;if(!legacy&&v.size()!=4+Count)throw std::runtime_error("Bad R7 manifest");
  Anchor a;a.id=v[0];a.mode=v[1];a.frames=size_t(std::stoull(v[2]));a.source=v[3];
  if(a.id.size()!=4||a.id[0]!='a'||a.id.find_first_not_of("0123456789",1)!=std::string::npos||a.frames==0||a.frames>captureRate*70u)throw std::runtime_error("Invalid R7 anchor");
  if(legacy){
   for(int i=0;i<14;++i)a.p[i]=number(v[4+i]);
   a.p[Mix]=mixPositionFromPair(number(v[4+14]),number(v[4+15]));
   a.p[DTime]=number(v[4+16]);a.p[DLevel]=number(v[4+17]);a.p[DMod]=number(v[4+18]);
  }else for(int i=0;i<Count;++i)a.p[i]=number(v[4+i]);
  for(int i=0;i<Count;++i){if(!std::isfinite(a.p[i]))throw std::runtime_error("Invalid anchor parameter");a.p[i]=snapParamValue(Param(i),a.p[i]);}
  if(extra){
   if(a.mode!="full")throw std::runtime_error("Expected full capture");
   a.id="Extra/"+a.id;extras.push_back(std::move(a));
  }else anchors.push_back(std::move(a));
 }
}
Kernel Bank::load(const Anchor& a,bool motion)const{
 const std::string key=a.id+(motion?".motion.r7ir":".r7ir");
 for(auto it=cache.begin();it!=cache.end();++it){
  if(it->key==key){cache.splice(cache.begin(),cache,it);return cache.front().kernel;}
 }
 std::ifstream f(root/key,std::ios::binary);unsigned char hdr[16]{};
 if(!f.read(reinterpret_cast<char*>(hdr),16)||std::memcmp(hdr,"R7IR",4)||u32(hdr+4)!=captureRate||(!motion&&u32(hdr+8)!=a.frames)||u32(hdr+8)==0||u32(hdr+8)>captureRate*70u)throw std::runtime_error("Missing or invalid bank: "+a.id);
 uint32_t q=u32(hdr+12);float s;std::memcpy(&s,&q,4);
 if(!(s>0&&std::isfinite(s)&&s<1))throw std::runtime_error("Invalid coefficient scale");
 size_t frames=u32(hdr+8);Kernel h;h.resize(frames);std::vector<unsigned char> raw(frames*12);
 if(!f.read(reinterpret_cast<char*>(raw.data()),std::streamsize(raw.size())))throw std::runtime_error("Truncated bank: "+a.id);
 for(size_t i=0;i<frames;++i)for(int c=0;c<4;++c){
  auto b=raw.data()+i*12+c*3;int32_t v=int32_t(b[0])|(int32_t(b[1])<<8)|(int32_t(b[2])<<16);if(v&0x800000)v-=0x1000000;
  h.ch[c][i]=float(v)*s;
 }
 const size_t bytes=frames*4*sizeof(float);
 if(bytes<=cacheBudget){
  while(!cache.empty()&&cachedBytes+bytes>cacheBudget){cachedBytes-=cache.back().bytes;cache.pop_back();}
  cache.push_front({key,h,bytes});cachedBytes+=bytes;
 }
 return h;
}
const Anchor& Bank::best(const Params& p,bool early)const{
 const Anchor* selected=nullptr;double min=1e20;
 for(const auto& a:anchors){
  if(early?a.mode!="early":(a.mode!="late"&&a.mode!="struct"))continue;
  double s=0;
  if(early)s=8*std::abs(p[ESelect]-a.p[ESelect])+3*logr(p[ERoll],a.p[ERoll])+std::abs(p[VLF]-a.p[VLF])*.3;
  else{
   s=5*std::abs(p[Size]-a.p[Size])+2*std::abs(p[Diff]-a.p[Diff])+2*std::abs(p[Dens]-a.p[Dens])+
       6*logr(p[RT],a.p[RT])+1.3*logr(p[Roll],a.p[Roll])+2*logr(p[HF],a.p[HF])+2*logr(p[LF],a.p[LF])+
       .4*std::abs(p[VLF]-a.p[VLF]);
   if(!eq(p[HF],1)||!eq(a.p[HF],1))s+=logr(p[HFC],a.p[HFC]);
   if(!eq(p[LF],1)||!eq(a.p[LF],1))s+=logr(p[LFC],a.p[LFC]);
   if(!eq(p[Mod],a.p[Mod]))s+=p[Mod]<0||a.p[Mod]<0?25.:2*std::abs(p[Mod]-a.p[Mod]);
   // Avoid extending short captures by amplifying the noise floor. Beyond measured RT 4
   // prefer a genuine long measurement when no long measurement at the desired size exists.
   if(p[RT]>4.01f&&a.p[RT]<p[RT]*.67f)s+=100;
   // Prefer isolated measurements over early-subtraction estimates at equal distances.
   if(a.mode=="struct")s+=.05;
  }
  if(s<min){min=s;selected=&a;}
 }
 if(!selected)throw std::runtime_error("Incomplete R7 bank");
 return *selected;
}
Kernel Bank::early(const Params& p,bool motion)const{
 const auto& a=best(p,true);auto h=load(a,motion);
 // For a single continuously varied measured dimension, use neighboring exact captures.
 for(int i:{ERoll,VLF}){
  const Anchor *lo=nullptr,*hi=nullptr;
  for(const auto& b:anchors){
   if(b.mode!="early")continue;
   bool ok=true;
   for(int j:{ESelect,ERoll,VLF})if(j!=i&&!eq(p[j],b.p[j]))ok=false;
   if(!ok)continue;
   if(b.p[i]<=p[i]&&(!lo||b.p[i]>lo->p[i]))lo=&b;
   if(b.p[i]>=p[i]&&(!hi||b.p[i]<hi->p[i]))hi=&b;
  }
  if(lo&&hi&&lo!=hi&&p[i]>lo->p[i]&&p[i]<hi->p[i]){
   float t=i==ERoll?float(logr(p[i],lo->p[i])/logr(hi->p[i],lo->p[i])):(p[i]-lo->p[i])/(hi->p[i]-lo->p[i]);
   auto blended=blend(load(*lo,motion),load(*hi,motion),t);
   if(!eq(lo->p[RT],p[RT])){auto reference=p;reference[RT]=lo->p[RT];shape(blended,reference,p,true);}
   return blended;
  }
 }
 if(!eq(a.p[RT],p[RT])||!eq(a.p[ERoll],p[ERoll])||!eq(a.p[VLF],p[VLF]))shape(h,a.p,p,true);
 return h;
}
Kernel Bank::late(const Params& p,bool motion)const{
 const auto& a=best(p,false);auto h=load(a,motion);
 if(a.mode=="struct"){
  if(!motion){auto e=early(a.p,false);add(h,e,-mix(earlyMixLevel(a.p[Mix])));}
  else {
   // The measured full-field residual must not count the early variance twice.
   for(auto& c:h.ch)for(size_t i=0;i<c.size()&&i<14400;++i)c[i]*=std::clamp((float(i)-5760.f)/8640.f,0.f,1.f);
  }
 }
 // Interpolate between isolated captures where the other late settings match.
 for(int i:{Diff,Dens,Roll,HF,HFC,LF,LFC,VLF}){
  const Anchor *lo=nullptr,*hi=nullptr;
  for(const auto& b:anchors){
   if(b.mode!="late")continue;
   bool ok=true;
   for(int j=0;j<Count;++j)if(j!=i&&relevant(j,false)&&!inactive(p,b.p,j)&&!eq(p[j],b.p[j])){ok=false;break;}
   if(!ok)continue;
   if(b.p[i]<=p[i]&&(!lo||b.p[i]>lo->p[i]))lo=&b;
   if(b.p[i]>=p[i]&&(!hi||b.p[i]<hi->p[i]))hi=&b;
  }
  if(lo&&hi&&lo!=hi&&p[i]>lo->p[i]&&p[i]<hi->p[i]){
   float t=(i==Roll||i==HFC||i==LFC)?float(logr(p[i],lo->p[i])/logr(hi->p[i],lo->p[i])):(p[i]-lo->p[i])/(hi->p[i]-lo->p[i]);
   return blend(load(*lo,motion),load(*hi,motion),t);
  }
 }
 bool exact=true;for(int i=0;i<Count;++i)if(relevant(i,false)&&!inactive(p,a.p,i)&&!eq(a.p[i],p[i]))exact=false;
 if(!exact){
  shape(h,a.p,p,false);
  // Transfer the measured temporal energy change of unmatched structural axes.
  // This deliberately changes the build/decay envelope, not the unknown internal delay topology.
  for(int axis:{Size,Diff,Dens}){
   if(eq(p[axis],a.p[axis]))continue;
   auto closest=[&](float value)->const Anchor*{
    const Anchor* chosen=nullptr;double dist=1e20;auto base=defaults();base[Mix]=0;
    for(const auto& q:anchors)if(q.mode=="late"){
     bool ok=true;for(int j=0;j<Count;++j)if(j!=axis&&relevant(j,false)&&!inactive(base,q.p,j)&&!eq(base[j],q.p[j])){ok=false;break;}
     if(ok&&std::abs(value-q.p[axis])<dist){chosen=&q;dist=std::abs(value-q.p[axis]);}
    }return chosen;
   };
   auto* old=closest(a.p[axis]);auto* target=closest(p[axis]);
   if(!old||!target||old==target)continue;
   auto from=load(*old),to=load(*target);constexpr size_t step=1920;
   const size_t blocks=std::min(from.size(),to.size())/step;
   if(blocks<2)continue;
   std::vector<float> ratio(blocks,1.f);
   for(size_t b=0;b<blocks;++b){
    double x=0,y=0;for(int c=0;c<4;++c)for(size_t j=b*step;j<(b+1)*step;++j){x+=double(from.ch[c][j])*from.ch[c][j];y+=double(to.ch[c][j])*to.ch[c][j];}
    if(x>1e-9&&y>1e-9)ratio[b]=float(std::clamp(std::sqrt(y/x),.5,2.));
   }
   for(size_t b=1;b<blocks;++b)ratio[b]=.65f*ratio[b-1]+.35f*ratio[b];
   for(auto& c:h.ch)for(size_t i=0;i<c.size()&&i<blocks*step;++i){size_t b=i/step;float t=float(i%step)/step;c[i]*=ratio[b]+t*(ratio[std::min(b+1,blocks-1)]-ratio[b]);}
  }
 }
 // Structural distance can select the same anchor for several Mod
 // positions. Transfer the measured modulated late field continuously,
 // retaining the chosen size/RT path as the main contribution.
 if(p[Mod]>=0&&!eq(a.p[Mod],p[Mod])){
  const Anchor *lo=nullptr,*hi=nullptr;
  for(const auto& b:anchors)if(b.mode=="struct"&&b.p[Mod]>=0){
   if(b.p[Mod]<=p[Mod]&&(!lo||b.p[Mod]>lo->p[Mod]))lo=&b;
   if(b.p[Mod]>=p[Mod]&&(!hi||b.p[Mod]<hi->p[Mod]))hi=&b;
  }
  if(lo&&hi){
   auto field=load(*lo,motion);
   if(lo!=hi)field=blend(std::move(field),load(*hi,motion),(p[Mod]-lo->p[Mod])/(hi->p[Mod]-lo->p[Mod]));
   if(!motion)add(field,early(lo->p,false),-1.f);
   else for(auto& c:field.ch)for(size_t i=0;i<c.size()&&i<14400;++i)c[i]*=std::clamp((float(i)-5760.f)/8640.f,0.f,1.f);
   shape(field,lo->p,p,false);
   const double ref=energy(h),modulated=energy(field);
   if(ref>1e-16&&modulated>1e-16){
    scale(field,float(std::sqrt(ref/modulated)));
    const float weight=a.p[Mod]<0?.06f+.025f*p[Mod]:std::min(.5f,.25f*std::abs(a.p[Mod]-p[Mod]));
    h=blend(std::move(h),std::move(field),weight);
   }
  }
 }
 return h;
}
Kernel Bank::delay(const Params& p,const Kernel& lateField)const{
 if(p[DLevel]<-20.5f)return {};
 constexpr int frames=15361, halfWindow=(frames-1)/2;
 auto drive=[&](int ms,int mod){
  Anchor a;a.frames=frames;a.id="drive_"+std::to_string(ms)+"_"+std::to_string(mod);
  return load(a);
 };
 auto between=[&](const std::vector<int>& grid,float value,auto read){
  auto hi=std::lower_bound(grid.begin(),grid.end(),value);
  if(hi==grid.end())return read(grid.back());
  if(hi==grid.begin()||eq(float(*hi),value))return read(*hi);
  const int lo=*(hi-1);const float t=(value-lo)/(*hi-lo);
  auto a=read(lo);scale(a,1-t);add(a,read(*hi),t);return a;
 };
 auto filter=p[DMod]<0
  ? between({100,500,996},p[DTime],[&](int ms){return drive(ms,-1);})
  : between({0,1,5,9,10},p[DMod],[&](int mod){return drive(500,mod);});
 const float rolloff=p[Roll]>=fullFrequency-.5f?28000.f:p[Roll];
 for(auto& channel:filter.ch)relativeLowpass(channel,28000,rolloff);
 // Compose H_late * D in the kernel preparation thread. No direct delay return.
 constexpr int order=15,nfft=1<<order,hop=nfft/2;
 using Complex=std::complex<float>;
 juce::dsp::FFT fft(order);
 std::vector<Complex> time(nfft),freq(nfft),product(nfft);
 std::array<std::vector<Complex>,4> drives,spectra;
 for(int c=0;c<4;++c){drives[c].resize(nfft);spectra[c].resize(nfft);
  std::copy(filter.ch[c].begin(),filter.ch[c].end(),time.begin());
  fft.perform(time.data(),drives[c].data(),false);
 }
 Kernel result;const size_t start=shiftMs(p[DTime])-halfWindow;
 result.resize(start+lateField.size()+frames-1);
 const float level=gain(p[DLevel]+6);
 for(size_t pos=0;pos<lateField.size();pos+=hop){
  const size_t count=std::min<size_t>(hop,lateField.size()-pos);
  for(int c=0;c<4;++c){
   std::fill(time.begin(),time.end(),Complex{});
   std::copy_n(lateField.ch[c].begin()+pos,count,time.begin());
   fft.perform(time.data(),spectra[c].data(),false);
  }
  for(int in=0;in<2;++in)for(int out=0;out<2;++out){
   for(int f=0;f<nfft;++f)product[f]=spectra[out][f]*drives[2*in][f]+spectra[2+out][f]*drives[2*in+1][f];
   fft.perform(product.data(),freq.data(),true);
   for(size_t j=0;j<count+frames-1;++j)result.ch[2*in+out][start+pos+j]+=level*freq[j].real();
  }
 }
 return result;
}
Result Bank::build(Params p,bool motion)const{
 if(!valid())throw std::runtime_error("No R7 Bank/manifest.tsv");
 for(int i=0;i<Count;++i)p[i]=snapParamValue(Param(i),p[i]);
 if(p[DLevel]<-20.5f)p[DLevel]=-60;
 // Optional direct captures are full fields. Keep them out of the
 // isolated early/late search. A single take cannot identify variance.
 const Anchor* nearestCapture=nullptr;double score=1.;
 for(const auto& a:extras){
  if(motion&&!std::filesystem::exists(root/(a.id+".motion.r7ir")))continue;
  if(same(a.p,p))return {load(a,motion),a.source,true};
  const auto& q=a.p;
  const double distance=std::abs(p[Size]-q[Size])/4.+std::abs(p[Diff]-q[Diff])/3.
    +std::abs(p[Dens]-q[Dens])/3.+std::abs(p[Mod]-q[Mod])/3.
    +std::abs(p[ESelect]-q[ESelect])/2.+logr(p[RT],q[RT])/.65
    +std::abs(p[Mix]-q[Mix])/10.;
  if(distance<score){nearestCapture=&a;score=distance;}
 }
 if(!nearestCapture)return components(p,motion);
 const auto& q=nearestCapture->p;
 // Complementary time windows sum to unity at the measured settings.
 // The early/late split is an estimate, never a separate measured stem.
 auto e=load(*nearestCapture,motion);
 const auto pre=shiftMs(q[Pre]);
 Kernel l;l.resize(e.size()>pre?e.size()-pre:1);
 for(int c=0;c<4;++c)for(size_t i=pre;i<e.size();++i){
  const float u=std::clamp((float(i-pre)-960.f)/5760.f,0.f,1.f);
  const float v=e.ch[c][i]*u*u*(3.f-2.f*u);
  l.ch[c][i-pre]=v;e.ch[c][i]-=v;
 }
 shape(e,q,p,true);shape(l,q,p,false);
 add(l,delay(p,l));
 scale(e,mix(earlyMixLevel(p[Mix]))/mix(earlyMixLevel(q[Mix])));
 add(e,l,mix(reverbMixLevel(p[Mix]))/mix(reverbMixLevel(q[Mix])),shiftMs(p[Pre]));
 if(score>0)e=blend(std::move(e),components(p,motion).ir,float(score));
 return {std::move(e),"Capture with estimated edits",false};
}
Result Bank::components(Params p,bool motion)const{
 const Anchor* match=nullptr;int count=0;Kernel sum;
 for(const auto& a:anchors)if(same(a.p,p)){
  if(!match)match=&a;
  if(motion)return {load(a,true),a.source,true};
  add(sum,load(a,false));++count;
 }
 if(match){scale(sum,1.f/count);return {std::move(sum),match->source,true};}
 Kernel h;
 const float earlyLevel=earlyMixLevel(p[Mix]),reverbLevel=reverbMixLevel(p[Mix]);
 if(earlyLevel>0)add(h,early(p,motion),mix(earlyLevel));
 if(reverbLevel>0){
  auto l=late(p,motion);add(l,delay(p,l));add(h,l,mix(reverbLevel),shiftMs(p[Pre]));
 }
 if(!h.size())h.resize(1);
 return {std::move(h),"Measured components / estimated cross-parameter interpolation",false};
}
}
