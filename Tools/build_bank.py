"""Identify and export measured true-stereo kernels. Input: folder of extracted WAVs.
No sweeps/drums used to fit kernels. Timing: digital loopback 98922, source 105133.
"""
import argparse,csv,glob,json,math,os,re,struct,warnings
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import fftconvolve, butter, sosfilt
warnings.filterwarnings('ignore',category=wavfile.WavFileWarning)
FS=96000; START=98922; AMP=0.89573467; SHIFT=6211
KEYS=['rt','size','diff','dens','roll','hf','hfc','lf','lfc','vlf','esel','eroll','mod','pre','emix','lmix','dtime','dlevel','dmod']
BASE=dict(zip(KEYS,[2,12,5,5,28000,1,4000,1,250,0,10,22400,-1,0,20,20,500,-60,-1]))
def params(**kw):return BASE|kw
def read(p):
 s,a=wavfile.read(p)
 if s!=FS or a.ndim!=2 or a.shape[1]!=2 or a.dtype!=np.int32:raise ValueError(f'Invalid format: {p}, {s}, {a.shape}')
 return a.astype(np.float32)*np.float32(2**-31)
def db(a):return 20*math.log10(max(float(a),1e-20))
def norm(x):return float(np.linalg.norm(x.ravel()))
def null(a,b):return db(norm(a-b)/max(norm(a),1e-20))
def group(x):
 n=len(x)
 if n==39936000: return [0,74,143,212],68.5
 if n==20352000: return [0,39.5,74,108.5],33.5
 if n==1968000: return [0,5,10,15],4.40
 if n in (3216240,9792000): return [0,5,10,15],4.90
 raise ValueError(f'Unknown length {n}')
def measure(y,amp=AMP):
 times,length=group(y); n=int(length*FS)
 # First event reference anchored to AES, including actual M7 processing delay.
 a=np.stack([y[START+round(t*FS):START+round(t*FS)+n,:].T for t in times])/amp
 # Least squares, equal weights: L/R/M/S have excitation (1,0),(0,1),(1,1),(1,-1).
 h=np.stack([(a[0]+a[2]+a[3])/3,(a[1]+a[2]-a[3])/3]).reshape(4,n)
 # RT8 has residual from a prior capture before the first click; no actual response before 5 ms.
 if len(y)==20352000: h[:,:480]=0
 return h,a
def trim(h):
 n=h.shape[1]; step=9600
 # Trailing quantization/dither threshold: energy per 100 ms versus measured background.
 # 1e-6 is a conservative RMS floor; preserve at least 250 ms and 120 ms after last significant window.
 rms=np.array([np.sqrt(np.mean(h[:,i:min(n,i+step)]**2)) for i in range(0,n,step)])
 ix=np.flatnonzero(rms>1e-6)
 end=min(n,max(int(.25*FS),(int(ix[-1])+1)*step+int(.12*FS) if len(ix) else step))
 h=h[:,:end].copy()
 m=min(end//4,1920); h[:,-m:]*=np.linspace(1,0,m,dtype=np.float32)
 return h
def write_bank(p,h):
 peak=float(np.max(np.abs(h))); scale=max(peak,1e-12)/8388600
 q=np.ascontiguousarray(np.rint(h.T/scale).astype('<i4')); b=q.view(np.uint8).reshape(-1,4)[:,:3]
 with open(p,'wb') as f:
  f.write(struct.pack('<4sIIf',b'R7IR',FS,h.shape[1],scale)); f.write(b.tobytes())
def pad(h,n):return np.pad(h,((0,0),(0,max(0,n-h.shape[1]))))[:,:n]
def convolve(x,h):
 return np.stack([fftconvolve(x[:,0],h[o])[:len(x)]+fftconvolve(x[:,1],h[o+2])[:len(x)] for o in range(2)],1)
def measured_items(files):
 used=set()
 def find(pattern):
  hit=[f for f in files if re.fullmatch(pattern,f.stem,flags=re.I)]
  if len(hit)!=1: raise ValueError(f'{pattern}: {hit}')
  used.add(hit[0]);return hit[0]
 def item(mode,pattern,**kw):return (mode,[find(pattern)],params(**kw))
 def multi(mode,patterns,**kw):return(mode,[find(p) for p in patterns],params(**kw))
 yield multi('late',[r'3\.1 Late Base',r'3\.2 Late Base',r'3\.3 Late Base',r'41 Dif 5'],emix=0)
 yield multi('early',[r'66\.1 Early Base',r'66\.2 Early Base',r'66\.3 Early Base'],lmix=0)
 yield multi('full',[r'104 20-20',r'109 Mod off'])
 for t in [.2,.5,8,30]:yield item('late',rf'4 RT {t:g}',rt=t,emix=0)
 for s in range(31):
  if s==12:continue
  k=r'8 size \(small\)' if s==0 else r'37 size Large' if s==30 else rf'\d+ size {s}'
  yield item('late',k,size=s,emix=0)
 for val,label in [(0,'low'),(1,'1'),(3,'3'),(7,'7'),(9,'9'),(10,'high')]:yield item('late',rf'\d+ Dif {label}',diff=val,emix=0)
 for val,label in [(0,'Low'),(2,'2'),(8,'8'),(10,'high')]:yield item('late',rf'\d+ Dens {label}',dens=val,emix=0)
 for f in [80,480,3200,10000]:yield item('late',rf'\d+ Roll {f}',roll=f,emix=0)
 for m in [.2,.6]:yield item('late',rf'\d+ hf rt {m:g}',hf=m,emix=0)
 for f in [200,1000,16000]:yield item('late',rf'\d+ hf rt cross {f}',hf=.2,hfc=f,emix=0)
 for m in [.2,2,4]:yield item('late',rf'\d+ lf rt {m:g}',lf=m,emix=0)
 for f in [80,1000,4800]:yield item('late',rf'\d+ lf rt cross {f}',lf=2,lfc=f,emix=0)
 for v in [-9,-18]:yield item('late',rf'(64|65) VLF cut {v}',vlf=v,emix=0)
 for s in range(32):
  if s!=10:yield item('early',rf'\d+ +E Sel {s}',esel=s,lmix=0)
 for f in [80,480,3200,10000]:yield item('early',rf'\d+ E Roll {f}',eroll=f,lmix=0)
 yield item('early',r'102 E VLF cut -9',vlf=-9,lmix=0)
 yield item('early',r'103 VLF cut -18',vlf=-18,lmix=0)
 yield item('full',r'105 10-20',emix=10)
 yield item('full',r'106 20-10',lmix=10)
 for v in [100,500]:yield item('full',rf'\d+ Pre {v}',pre=v)
 for v,label in [(0,'Low'),(1,'1'),(5,'5'),(9,'9'),(10,'Hi')]:yield item('struct',rf'\d+ Mod {label}',mod=v)
 for t in [100,500,996]:yield item('delay',rf'\d+ Delay {t}',dtime=t,dlevel=-6)
 for lev in [-13,-20]:yield item('delay',rf'\d+ Delay 500 {lev}',dlevel=lev)
 yield item('delay',r'120 Delay Mod Off',dlevel=-6)
 for v,label in [(0,'Low'),(1,'1'),(5,'5'),(9,'9'),(10,'Hi')]:yield item('delay',rf'\d+ Delay Mod {label}',dmod=v,dlevel=-6)
 for s in [1,6,12,18,24]:yield item('struct',rf'\d+ RT3 DD1 Size {s}',rt=3,diff=1,dens=1,size=s)
 for rt in [.5,4]:
  for s in [1,24]:yield item('struct',rf'\d+ DD5 S{s} RT {rt:g}',rt=rt,size=s)
 for s in [1,24]:
  for d,n in [(1,9),(9,1),(9,9)]:yield item('struct',rf'\d+ RT2 DD *{d}{n} S{s}',size=s,diff=d,dens=n)
 for d,n in [(1,9),(9,1)]:yield item('struct',rf'\d+ RT2 S12 DD{d}{n}',diff=d,dens=n)
 # Level series kept as independent validation; not selected as a nonlinear IR model.
 for v in [-1,-6,-12,-24,-36]:used.add(find(rf'\d+ {v}'))
 print('UNMAPPED',sorted(f.name for f in set(files)-used if not f.stem.startswith('Test Signal') and 'loopback' not in f.stem),flush=True)
def main():
 pa=argparse.ArgumentParser();pa.add_argument('audio',type=Path);pa.add_argument('bank',type=Path);pa.add_argument('analysis',type=Path);a=pa.parse_args()
 a.bank.mkdir(parents=True,exist_ok=True);a.analysis.mkdir(parents=True,exist_ok=True)
 files=sorted(a.audio.glob('*.wav')); items=list(measured_items(files)); rows=[]; checks=[]
 source={}
 for pattern in ['Main','8','30','MOD','Dop']:
  source[pattern]=read(a.audio/f'Test Signal {pattern}.wav')
 # Verify timing using loopback.
 loop=read(a.audio/'1 loopback.wav'); ref=source['Main']; assert np.argmax(abs(loop[:,0]))==START
 print('loopback null',null(loop[START:len(ref)-SHIFT],ref[START+SHIFT:]),flush=True)
 for i,(mode,paths,p) in enumerate(items):
  hs=[]; aa=[]
  for f in paths:
   y=read(f); h,m=measure(y)
   hs.append(h);aa.append(m)
  n=max(h.shape[1] for h in hs); h=trim(np.mean([pad(h,n) for h in hs],axis=0))
  ident=f'a{i:03d}'; write_bank(a.bank/(ident+'.r7ir'),h)
  rows.append({'id':ident,'mode':mode,'frames':h.shape[1],'source':' | '.join(f.name for f in paths),**p})
  for j,f in enumerate(paths):
   y=read(f); m=aa[j]; # independent repeat holdout if there are >=2 captures
   model=trim(np.mean([pad(z,n) for k,z in enumerate(hs) if k!=j],axis=0)) if len(hs)>1 else h
   # Late/Early base holdout leaves whole capture out; other recordings use click training only.
   q=pad(model,m.shape[2]).reshape(2,2,-1); amp=AMP
   s='30' if len(y)==39936000 else '8' if len(y)==20352000 else 'MOD' if len(y)==9792000 else 'Dop' if len(y)==1968000 else 'Main'
   metrics={'source':f.name,'mode':mode,'holdout_whole_capture':len(hs)>1,'ms_mid_residual_db':null(m[2],m[0]+m[1]),'ms_side_residual_db':null(m[3],m[0]-m[1]),'kernel_vs_LR_db':null(m[:2],q),'duration_s':len(y)/FS,'kernel_s':h.shape[1]/FS}
   if s!='Dop':
    x=source[s]
    sw,dr={'Main':(21,26),'MOD':(21,26),'8':(143.5,178),'30':(302,371)}[s]
    for lab,sec,finish in [('sweep',sw,dr-.1),('drums',dr,34-.1 if s=='MOD' else len(x)/FS)]:
     b=max(0,round(sec*FS));e=min(len(x),round(finish*FS));e=min(e,len(y)+SHIFT)
     pred=convolve(x[b:e],model); target=y[b-SHIFT:e-SHIFT]
     metrics[lab+'_null_db']=null(target,pred)
     if mode in ('late','early','full') and len(paths)>1:
      for lo,hi in [(20,80),(80,250),(250,1000),(1000,4000),(4000,16000),(16000,40000)]:
       sos=butter(3,[lo,hi],fs=FS,btype='band',output='sos')
       metrics[f'{lab}_{lo}_{hi}_db']=null(sosfilt(sos,target,axis=0),sosfilt(sos,pred,axis=0))
   checks.append(metrics)
  print(ident,mode,rows[-1]['source'],round(h.shape[1]/FS,2),flush=True)
 with open(a.bank/'manifest.tsv','w',newline='',encoding='utf8') as f:
  w=csv.DictWriter(f,fieldnames=['id','mode','frames','source']+KEYS,delimiter='\t',lineterminator='\n');w.writeheader();w.writerows(rows)
 fields=list(dict.fromkeys(k for r in checks for k in r))
 with open(a.analysis/'validation.csv','w',newline='',encoding='utf8') as f:
  w=csv.DictWriter(f,fieldnames=fields);w.writeheader();w.writerows(checks)
 # Independent level series: absolute amplitude from -1 dBFS source scaled by requested delta.
 controls=[]
 for v in [-1,-6,-12,-24,-36]:
  f=next(f for f in files if re.fullmatch(rf'\d+ {v}',f.stem)); y=read(f)
  h,m=measure(y,AMP*10**((v+1)/20)); controls.append((v,h))
 ref=controls[0][1]
 json.dump([{'level_dbfs':v,'relative_gain_db':db(norm(h)/norm(ref)),'relative_null_db':null(ref,h)} for v,h in controls],open(a.analysis/'linearity.json','w'),indent=2)
 print('DONE',len(items),'anchors',len(checks),'capture validations',flush=True)
if __name__=='__main__':main()
