"""Fit the independent VLF field against low-band energies of raw L/R captures.
Uses only scalar band energies, not audio samples as coefficients."""
import argparse,json
from pathlib import Path
import numpy as np
from scipy.signal import butter,sosfilt
from scipy.optimize import minimize_scalar
from build_bank import read,measure,FS
from fit_algorithm import load,render,header
BANDS=[(20,40),(40,80),(80,160),(160,250)]
def band(h):
    return np.array([np.sum(sosfilt(butter(2,[lo,hi],btype='bandpass',fs=FS,output='sos'),h,axis=-1)**2) for lo,hi in BANDS])
def main():
    p=argparse.ArgumentParser();p.add_argument('audio',type=Path);p.add_argument('--library',type=Path,default=Path('build-algorithmic/calibration.so'));p.add_argument('--output',type=Path,default=Path('Calibration/vlf_targets.json'));a=p.parse_args()
    D={r['id']:r for r in json.loads(Path('Calibration/targets.json').read_text())['rows']};file=Path('Calibration/tuning.json');t=np.array(json.loads(file.read_text())['values']);dll=load(a.library)
    groups=[('a001','a099','a100'),('a000','a062','a063')]
    target={}
    for group in groups:
        for ident in group:
            row=D[ident];energies=[]
            for name in row['source'].split(' | '):
                _,h=measure(read(a.audio/name));energies.append(band(h[:2,:,:round(2.6*FS)].reshape(4,-1)))
            target[ident]=np.mean(energies,axis=0)
    
    mains=[]
    for group in groups:
        z=t.copy();z[165:167]=0
        mains.append(band(render(dll,D[group[0]],z,2.6,motion=1)))
    best=None
    for cutoff in [65,75,85,95,105,125,145]:
        tmp=t.copy();tmp[168]=cutoff;loss=0;gains=[]
        for idx,group in enumerate(groups):
            z=tmp.copy();z[165+idx]=1;z[160]=0
            z[5*int(D[group[0]]['params']['esel'])+4]=0
            v=band(render(dll,D[group[0]],z,2.6,motion=1))
            def error(g):
                vals=[]
                for ident in group:
                    pred=mains[idx]+g*g*v*10**(D[ident]['params']['vlf']/10)
                    vals.extend((10*np.log10(pred/target[ident]))**2)
                return np.mean(vals)
            opt=minimize_scalar(error,bounds=(.01,12),method='bounded')
            gains.append(opt.x);loss+=opt.fun
        print('cutoff',cutoff,'error',loss,'gains',gains,flush=True)
        if best is None or loss<best[0]:best=(loss,cutoff,gains)
    _,t[168],g=best;t[165:167]=g;print('best',best,flush=True)
    # The same shared VLF pair is used for both fields; fit non-additive
    # balance from full and 10/20 or 20/10 captures, separately from holdouts.
    t[193]=0;terms=[]
    for ident in ('a002','a101','a102'):
        row=D[ident];energies=[]
        for name in row['source'].split(' | '):
            _,h=measure(read(a.audio/name));energies.append(band(h[:2,:,:round(2.6*FS)].reshape(4,-1)))
        target[ident]=np.mean(energies,axis=0)
        z=t.copy();z[165:167]=0;main=band(render(dll,row,z,2.6,motion=1))
        z=t.copy();z[5*int(row['params']['esel'])+4]=0;z[160]=0;v=band(render(dll,row,z,2.6,motion=1))
        e=t[165]*10**((row['params']['emix']-20)/20);l=t[166]*10**((row['params']['lmix']-20)/20)
        terms.append((target[ident],main,v,e,l))
    def shared_error(c):
        return sum(np.mean((10*np.log10((m+v*max(0,1-c*e*l/(e*e+l*l)))/r))**2) for r,m,v,e,l in terms)
    t[193]=minimize_scalar(shared_error,bounds=(0,1.9),method='bounded').x
    print('Shared VLF mix coefficient',t[193],flush=True)
    a.output.write_text(json.dumps({'bands_hz':BANDS,'raw_LR_band_energy':{k:v.tolist() for k,v in target.items()}},indent=2)+'\n')
    file.write_text(json.dumps({'values':t.tolist()},indent=2)+'\n');header(t,Path('Source/Calibration.h'))
if __name__=='__main__':main()
