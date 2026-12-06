"""Band decay and stereo field verification of measured anchor models."""
import argparse,csv
from pathlib import Path
import numpy as np
from scipy.signal import butter,sosfilt,correlate
from build_bank import *
from build_motion import load_bank
FREQS=[63,125,250,500,1000,2000,4000,8000,16000]
def fit_decay(e,lo,hi):
 edc=np.cumsum(e[::-1],dtype=np.float64)[::-1]
 if edc[0]<1e-20:return float('nan')
 d=10*np.log10(np.maximum(edc/edc[0],1e-20))
 pick=(d<=-lo)&(d>=-hi)
 if np.sum(pick)<FS*.005:return float('nan')
 # Fit using evenly-spaced samples, bounded by actual measured time.
 x=np.flatnonzero(pick)[::max(1,int(np.sum(pick)/4096))];b=np.polyfit(x/FS,d[x],1)[0]
 return -60/b if b<0 else float('nan')
def iacc(parts,n0,n1):
 num=np.zeros(193);denl=0.;denr=0.
 for h in parts:
  h=h[:,n0:min(n1,h.shape[1])]
  for k in [0,2]:
   a,b=h[k],h[k+1];n=len(a)
   if n<97:continue
   cc=correlate(a,b,mode='full',method='fft');num+=cc[n-1-96:n-1+97]
   denl+=norm(a)**2;denr+=norm(b)**2
 return float(np.max(abs(num))/max(np.sqrt(denl*denr),1e-20))
def main():
 ap=argparse.ArgumentParser();ap.add_argument('audio',type=Path);ap.add_argument('bank',type=Path);ap.add_argument('analysis',type=Path);args=ap.parse_args()
 rows=[];stereo=[]
 for i,(mode,files,p) in enumerate(measured_items(sorted(args.audio.glob('*.wav')))):
  ident=f'a{i:03d}';h=load_bank(args.bank/(ident+'.r7ir'));r=pad(load_bank(args.bank/(ident+'.motion.r7ir')),h.shape[1]);ref=[]
  for f in files:
   _,a=measure(read(f));ref.append(pad(a[:2].reshape(4,-1),h.shape[1]))
  for center in FREQS:
   lo=center/np.sqrt(2);hi=center*np.sqrt(2);sos=butter(2,[lo,hi],btype='bandpass',fs=FS,output='sos')
   ef=sum(np.sum(sosfilt(sos,y,axis=-1)**2,axis=0) for y in ref)/len(ref)
   em=np.sum(sosfilt(sos,h,axis=-1)**2,axis=0)+np.sum(sosfilt(sos,r,axis=-1)**2,axis=0)
   row={'id':ident,'mode':mode,'source':files[0].name,'band_hz':center,'energy_error_db':10*np.log10(max(em.sum(),1e-20)/max(ef.sum(),1e-20))}
   for key,a,b in [('EDT',0,10),('T20',5,25),('T30',5,35)]:
    row[key+'_ref_s']=fit_decay(ef,a,b);row[key+'_model_s']=fit_decay(em,a,b)
   rows.append(row)
  for a,b in [(0,.2),(.2,1),(1,4)]:
   a0=int(a*FS);b0=int(b*FS)
   if a0>=h.shape[1]:continue
   stereo.append({'id':ident,'source':files[0].name,'window_start_s':a,'window_end_s':b,'IACC_measured':np.mean([iacc([z],a0,b0) for z in ref]),'IACC_model_expected':iacc([h,r],a0,b0)})
  if i%10==0:print(ident,flush=True)
 for name,data in [('decay.csv',rows),('stereo.csv',stereo)]:
  with open(args.analysis/name,'w',newline='') as f:
   w=csv.DictWriter(f,fieldnames=list(data[0]));w.writeheader();w.writerows(data)
if __name__=='__main__':main()
