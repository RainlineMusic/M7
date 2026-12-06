"""Estimate low-rate envelope motion from the five measured tones.
No claim of uniquely identifying physical delay voices. Tone peak frequencies from dry MOD.
"""
import argparse,csv
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import sosfiltfilt,butter,welch
FS=96000; FREQ=[68,563,1741,4373,10009]
def read(f):
 s,a=wavfile.read(f);assert s==FS;return a.astype(np.float32)*np.float32(2**-31)
def analyze(y):
 # Signal is steady for 34-89 s; use central 40-80 s.
 y=y[40*FS:80*FS]; t=np.arange(len(y))/FS
 out=[]
 # Decimate complex baseband to 100 Hz. 15 Hz cutoff.
 sos=butter(4,15,fs=FS,output='sos')
 for f in FREQ:
  z=sosfiltfilt(sos,y*np.exp(-2j*np.pi*f*t)[:,None],axis=0)[::960]
  z=z[100:-100]
  carrier=np.mean(z,axis=0);d=z-carrier
  ff,ps=welch(d,fs=100,nperseg=1000,axis=0,return_onesided=False)
  pos=(ff>.08)&(ff<15); fp=ff[pos];power=ps[pos].sum(axis=1);order=np.argsort(fp);fp=fp[order];power=power[order]
  rate=float(fp[np.searchsorted(np.cumsum(power),np.sum(power)*.5)]) if np.sum(power)>0 else 0
  ratio=10*np.log10((np.mean(abs(d)**2)+1e-20)/(np.mean(abs(carrier)**2)+1e-20))
  out.append((f,float(ratio),rate))
 return out
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('audio',type=Path);p.add_argument('output',type=Path);args=p.parse_args()
 rows=[]
 for f in sorted(args.audio.glob('*Mod*.wav')):
  a=analyze(read(f))
  for freq,ratio,rate in a: rows.append([f.name,freq,ratio,rate])
  print(f.name,a,flush=True)
 with open(args.output,'w',newline='') as f:
  w=csv.writer(f);w.writerow(['file','tone_hz','side_vs_carrier_db','sideband_median_hz']);w.writerows(rows)
