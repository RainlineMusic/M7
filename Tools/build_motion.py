"""Estimate fluctuating field energy from L/R vs M/S and repeated captures.
A zero-mean moving residual is separate from the coherent IR. Bands use
complementary causal lowpasses; block RMS is time-smoothed to avoid pumping.
"""
import argparse,csv,math,struct
from pathlib import Path
import numpy as np
from scipy.signal import butter,sosfilt
from scipy.ndimage import gaussian_filter1d
from build_bank import *
BANDS=[100,250,2000,8000]
STEP=1920 # 20 ms
def load_bank(f):
 with open(f,'rb') as b:
  tag,fs,n,scale=struct.unpack('<4sIIf',b.read(16));a=np.frombuffer(b.read(),np.uint8).reshape(n,4,3)
  v=a[:,:,0].astype(np.int32)|(a[:,:,1].astype(np.int32)<<8)|(a[:,:,2].astype(np.int32)<<16)
  v=(v^0x800000)-0x800000
  return (v.T.astype(np.float32)*scale)
def split_bands(x):
 prev=np.zeros_like(x)
 for fc in BANDS:
  lp=sosfilt(butter(2,fc,fs=FS,output='sos'),x,axis=-1).astype(np.float32)
  yield lp-prev;prev=lp
 yield x-prev
def block_energy(x):
 n=x.shape[-1];p=(-n)%STEP
 a=np.pad(x,((0,0),(0,p))) if p else x
 return np.mean(a.reshape(a.shape[0],-1,STEP)**2,axis=(0,2))
def residual_model(h,ds):
 n=h.shape[-1]; ds=[pad(d,n) for d in ds]
 ref=max(ds,key=lambda d:norm(d-h))
 residual=ref-h
 output=np.zeros_like(h)
 # Band-separated variance: target E[direct^2] = coherent^2 + residual^2.
 # Residual directions retain measured phase/time distribution; only RMS corrected.
 iters=[split_bands(h),split_bands(residual)]+[split_bands(d) for d in ds]
 for parts in zip(*iters):
  coh,res,*direct=parts
  ec=gaussian_filter1d(block_energy(coh),1.5)
  ed=gaussian_filter1d(np.mean([block_energy(d) for d in direct],axis=0),1.5)
  er=gaussian_filter1d(block_energy(res),1.5)
  target=np.maximum(ed-ec,0)
  g=np.sqrt(target/np.maximum(er,1e-20));g=np.where(ed>1e-13,np.clip(g,0,4),0)
  xx=(np.arange(len(g))+.5)*STEP
  mult=np.interp(np.arange(n),xx,g).astype(np.float32)
  output+=res*mult
 # Do not extrapolate residual across the leading empty region or tail.
 output[:,:480]=0
 return trim(output)
def energies(h):
 return [norm(b)**2 for b in split_bands(h)]
def metrics(x,y,h,res):
 p=convolve(x,h);v=convolve(x,res)
 # Prediction is mean energy over motion phase, not the exact time-domain residual.
 target=energies(y.T);pred=energies(p.T);var=energies(v.T)
 return [10*math.log10(max(a+b,1e-20)/max(c,1e-20)) for a,b,c in zip(pred,var,target)]
def main():
 ap=argparse.ArgumentParser();ap.add_argument('audio',type=Path);ap.add_argument('bank',type=Path);ap.add_argument('analysis',type=Path);args=ap.parse_args()
 rows=[]; items=list(measured_items(sorted(args.audio.glob('*.wav'))))
 for i,(mode,paths,pars) in enumerate(items):
  ident=f'a{i:03d}';h=load_bank(args.bank/(ident+'.r7ir'));direct=[];coherent=[]
  for f in paths:
   y=read(f);hh,a=measure(y);direct.append(a[:2].reshape(4,-1));coherent.append(hh)
  res=residual_model(h,direct);write_bank(args.bank/(ident+'.motion.r7ir'),res)
  denergy=np.mean([energies(pad(d,h.shape[1])) for d in direct],axis=0);ce=energies(h);re=energies(pad(res,h.shape[1]))
  row={'id':ident,'source':' | '.join(f.name for f in paths),'residual_frames':res.shape[1]}
  for b,(x,y,z) in enumerate(zip(denergy,ce,re)):
   row[f'band{b}_coherent_error_db']=10*math.log10(max(y,1e-20)/max(x,1e-20))
   row[f'band{b}_motion_error_db']=10*math.log10(max(y+z,1e-20)/max(x,1e-20))
  rows.append(row)
  print(ident,round(h.shape[1]/FS,2),round(res.shape[1]/FS,2),flush=True)
  # Held-out whole captures where multiple repeats were recorded; signal validation for these bases.
  if len(paths)>1:
   for j,f in enumerate(paths):
    hh=trim(np.mean([c for k,c in enumerate(coherent) if k!=j],axis=0));rr=residual_model(hh,[d for k,d in enumerate(direct) if k!=j])
    data=read(f);src=read(args.audio/('Test Signal MOD.wav' if len(data)==9792000 else 'Test Signal Main.wav'))
    start=26*FS;end=min(33*FS,len(src),len(data)+SHIFT)
    q=src[start:end];y=data[start-SHIFT:end-SHIFT]
    err=metrics(q,y,hh,rr);coh=metrics(q,y,hh,np.zeros((4,1),np.float32))
    row2={'id':ident,'source':f.name,'holdout':True,'residual_frames':rr.shape[1]}
    for b,(a,c) in enumerate(zip(coh,err)):
     row2[f'band{b}_coherent_error_db']=a;row2[f'band{b}_motion_error_db']=c
    rows.append(row2)
 fields=list(dict.fromkeys(k for r in rows for k in r))
 with open(args.analysis/'motion_energy.csv','w',newline='') as f:
  w=csv.DictWriter(f,fieldnames=fields);w.writeheader();w.writerows(rows)
if __name__=='__main__':main()
