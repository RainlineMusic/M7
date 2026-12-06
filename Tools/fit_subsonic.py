"""Fit the VLF high-pass and low-pass jointly from raw capture band energies.
The hardware's sub-20-Hz energy matters at extreme Rolloff. Optimise scalar
cutoffs and gains only, with the actual C++ network as the response generator.
"""
import argparse,json
from pathlib import Path
import numpy as np
from scipy.signal import butter,sosfilt
from scipy.optimize import least_squares
from build_bank import read,measure,FS
from fit_algorithm import load,render,header
BANDS=[(0,10),(10,20),(20,40),(40,80),(80,160),(160,250)]
FILTERS=[butter(2,[lo,hi] if lo else hi,btype='bandpass' if lo else 'lowpass',fs=FS,output='sos') for lo,hi in BANDS]
def bands(h):
    return np.array([np.sum(sosfilt(f,h,axis=-1)**2,dtype=np.float64) for f in FILTERS])
def main():
    ap=argparse.ArgumentParser();ap.add_argument('audio',type=Path);ap.add_argument('--library',type=Path,default=Path('build-algorithmic/calibration.so'));ap.add_argument('--output',type=Path,default=Path('Calibration/subsonic_targets.json'));a=ap.parse_args()
    D={r['id']:r for r in json.loads(Path('Calibration/targets.json').read_text())['rows']};file=Path('Calibration/tuning.json');t=np.array(json.loads(file.read_text())['values']);dll=load(a.library)
    ids=['a000','a001','a002','a062','a063','a099','a100','a101','a102','a047','a048','a049','a050','a095','a096','a097','a098']
    target=[];main=[];mix=[]
    for ident in ids:
        row=D[ident];rr=[]
        for name in row['source'].split(' | '):
            _,h=measure(read(a.audio/name));rr.append(bands(h[:2,:,:round(2.6*FS)].reshape(4,-1)))
        target.append(np.mean(rr,axis=0))
        z=t.copy();z[165:167]=0;main.append(bands(render(dll,row,z,2.6,motion=1)))
        p=row['params'];level=lambda x:0 if x<=0 else 10**((x-20)/20)
        mix.append([level(p['emix']),level(p['lmix']),10**(p['vlf']/10)])
    target,main,mix=map(np.asarray,(target,main,mix))
    a.output.write_text(json.dumps({'bands_hz':BANDS,'states':ids,'raw_LR_band_energy':target.tolist()},indent=2)+'\n')
    best=None
    for lp in (65,80,100,125,150):
        z=t.copy();z[168]=lp;z[194]=0;z[165]=1;z[166]=0;z[160]=0;z[5*10+4]=0
        h=render(dll,D['a001'],z,2.6,motion=1)
        for hp in (10,14,18,22,26,30,35):
            v=bands(sosfilt(butter(2,hp,btype='highpass',fs=FS,output='sos'),h,axis=-1))
            def loss(x):
                e=mix[:,0]*np.exp(x[0]);l=mix[:,1]*np.exp(x[1])
                pw=(e*e+l*l-x[2]*e*l)*mix[:,2]
                predicted=main+pw[:,None]*v[None,:]
                err=10*np.log10(np.maximum(predicted,1e-30)/np.maximum(target,1e-30))
                return err.ravel()
            result=least_squares(loss,[np.log(max(.1,t[165])),np.log(max(.1,t[166])),t[193]],bounds=([-4,-4,0],[3,3,1.95]))
            error=np.mean(result.fun**2)
            if best is None or error<best[0]:best=(error,hp,lp,result.x)
        print('LP',lp,'best',best,flush=True)
    err,t[194],t[168],x=best;t[165:167]=np.exp(x[:2]);t[193]=x[2]
    print('Fitted VLF:',err,'HP',t[194],'LP',t[168],'gains',t[165:167],'coupling',t[193],flush=True)
    file.write_text(json.dumps({'values':t.tolist()},indent=2)+'\n');header(t,Path('Source/Calibration.h'))
if __name__=='__main__':main()
