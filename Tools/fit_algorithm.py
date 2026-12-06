"""Offline calibration of *the same C++ DSP* used by the plugin.

Fits compact time/gain/filter coefficients to the archived measured statistics.
No recorded waveform, IR samples, FFT bins or response kernel enter compilation.
Run from repository root after compiling CalibrationBridge (see README).
"""
import argparse, ctypes, json, math, time
from pathlib import Path
import numpy as np
from scipy.signal import butter, sosfilt
from scipy.optimize import least_squares
from extract_algorithm_targets import features, BANDS, quant, db
RATE=96000
PARAMS='rt size diff dens roll hf hfc lf lfc vlf esel eroll mod pre emix lmix dtime dlevel dmod'.split()
def load(lib):
    dll=ctypes.CDLL(str(lib.resolve()))
    fp=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS')
    dll.r7_render.argtypes=[ctypes.c_double,fp,fp,ctypes.c_int,fp,ctypes.c_int]
    dll.r7_render.restype=ctypes.c_int
    return dll
def render(dll,row,t,seconds,rate=RATE,motion=0,override=None):
    p=dict(row['params']);p.update(override or {})
    v=np.array([p[k] for k in PARAMS],np.float32);out=np.empty((4,round(seconds*rate)),np.float32)
    if dll.r7_render(rate,v,np.asarray(t,np.float32),out.shape[1],out,motion):raise RuntimeError('DSP render failed')
    return out
def broadband(h,rate=RATE):
    x=sosfilt(butter(2,400,btype='highpass',fs=rate,output='sos'),h,axis=-1)
    e=np.sum(x*x,axis=0)
    return np.array(quant(e,rate)),db(e.sum())
def t20(h,rate=RATE):
    e=np.sum(sosfilt(butter(2,[707,1414],btype='bandpass',fs=rate,output='sos'),h,axis=-1)**2,axis=0)
    d=10*np.log10(np.maximum(np.cumsum(e[::-1])[::-1]/max(e.sum(),1e-30),1e-15))
    ix=np.flatnonzero((d<=-5)&(d>=-25))
    return -60/np.polyfit(ix/rate,d[ix],1)[0] if len(ix)>20 else float('nan')
def fit_early(dll,t,rows):
    # 32 discrete measured Early Select settings. Fit timing independently,
    # using quantiles only; gain follows absolute broadband energy.
    for row in rows:
        i=int(row['params']['esel']);target=np.array(row['broad_quant_ms']);rt=float(np.median([v for v in row['t20_s'][3:] if v is not None]))
        # Positive finite propagation: use energy median and width to set initial geometry.
        line=max(1.3,min(10.,(target[3]-target[1])*.12))
        lead=max(2.,min(14.,target[0]-line*1.25-1.0))
        scatter=max(.4,(target[2]-lead-line-rt*50)/3.)
        best=None
        # Deterministic bounded coordinate candidates, no raw-response matching.
        # Delays are quantized in C++, so numerical gradients are unsuitable.
        for size in [.72,1.,1.36]:
            for lshift in [-2.,1.,4.]:
                tr=np.array([max(1,lead+lshift),max(.4,scatter*size),line,max(.025,rt*.9),.5])
                tmp=t.copy();tmp[5*i:5*i+5]=tr
                h=render(dll,row,tmp,max(.35,target[3]*.001+rt*1.5),override={'vlf':-20})
                q,e=broadband(h);err=np.mean((np.log((q+5)/(target+5)))**2)
                if best is None or err<best[0]:best=(err,tr,q,e)
        _,tr,q,e=best
        tr[4]*=10**((row['broad_energy_db']-e)/20)
        t[5*i:5*i+5]=tr
        print('early',i,'target',target.round(1),'model',q.round(1),'gain',round(tr[4],3),flush=True)
def band_energy(h,rate=RATE):
    return np.array([db(np.sum(sosfilt(butter(2,[fc/np.sqrt(2),fc*np.sqrt(2)],fs=rate,btype='bandpass',output='sos'),h,axis=-1)**2)) for fc in BANDS])
def eq_fit(dll,t,row,offset,seconds):
    # Measured band energies from VLF-min states are mostly the main fields.
    # Adapt the response with smooth overlapping parametric sections.
    target=np.array(row['bands_db'])
    for iteration in range(5):
        h=render(dll,row,t,seconds,override={'vlf':-20})
        error=target-band_energy(h)
        # Below 125 Hz the VLF subtraction is uncertain; limit corrections.
        error=np.clip(error,-6,6)
        t[offset:offset+9]=np.clip(t[offset:offset+9]+error*.70,-18,18)
        print('EQ',row['mode'],iteration,error.round(2),flush=True)
def header(t,out):
    def f(x):return f'{float(x):.8f}f'
    s=['#pragma once','#include <array>','namespace r7::calibration {','// Derived by Tools/fit_algorithm.py from measured statistical targets.',
       '// These are network times, scalar gains and IIR coefficients (dB), not sampled responses.',
       'struct EarlyProfile {float leadMs,scatterMs,delayMs,rt,gain;};','inline constexpr std::array<EarlyProfile,32> early = {{']
    for i in range(32):s.append('    {'+', '.join(f(x) for x in t[5*i:5*i+5])+'},')
    s+=['}};']
    names='lateGain lateScatterMs lateLineMs lateLeadMs lateRtScale earlyVlfGain lateVlfGain vlfRt vlfCutoff'.split()
    for k,v in zip(names,t[160:169]):s.append(f'inline constexpr float {k}={f(v)};')
    s+=['inline constexpr std::array<float,9> eqFreq={63,125,250,500,1000,2000,4000,8000,16000};']
    for name,offset in [('earlyEq',169),('lateEq',178)]:s.append('inline constexpr std::array<float,9> '+name+'={'+', '.join(f(x) for x in t[offset:offset+9])+'};')
    s+=['inline constexpr std::array<float,5> rtGainDb={'+', '.join(f(x) for x in t[187:192])+'};','inline constexpr float sizeGainDb='+f(t[192])+';','inline constexpr float vlfMixCoupling='+f(t[193])+';','inline constexpr float vlfHighpass='+f(t[194])+';','struct Tuning {','    std::array<EarlyProfile,32> earlyProfiles=early;']
    for k in names:s.append(f'    float {k}=calibration::{k};')
    s+=['    std::array<float,5> rtGainDb=calibration::rtGainDb;','    float sizeGainDb=calibration::sizeGainDb;','    float vlfMixCoupling=calibration::vlfMixCoupling;','    float vlfHighpass=calibration::vlfHighpass;','    std::array<float,9> earlyEq=calibration::earlyEq,lateEq=calibration::lateEq;','};','}']
    out.write_text('\n'.join(s)+'\n')
def main():
    p=argparse.ArgumentParser();p.add_argument('--library',type=Path,default=Path('build-algorithmic/calibration.so'));p.add_argument('--targets',type=Path,default=Path('Calibration/targets.json'));p.add_argument('--output',type=Path,default=Path('Source/Calibration.h'));p.add_argument('--checkpoint',type=Path,default=Path('Calibration/tuning.json'));p.add_argument('--resume',action='store_true');a=p.parse_args()
    dll=load(a.library);rows=json.loads(a.targets.read_text())['rows'];D={r['id']:r for r in rows}
    t=np.zeros(195,np.float64)
    for i in range(32):t[5*i:5*i+5]=[7+i*1.1,3+i*.48,2.5+i*.21,.07+i*.006,.23]
    t[160:169]=[.30,24,27,7,1.035,.13,.16,.72,125];t[194]=5
    if a.resume:
        v=np.array(json.loads(a.checkpoint.read_text())['values']);t[:len(v)]=v
    else:
        fit_early(dll,t,[D['a001']]+[D[f'a{i:03}'] for i in range(64,95)])
        a.checkpoint.write_text(json.dumps({'values':t.tolist()},indent=2))
    # Late baseline shape: target 4 broadband quantiles and mid-band T20.
    row=D['a000'];target=np.array(row['broad_quant_ms'])
    best=None
    for scatter in (15,19,23,27):
        for line in (17,24,31):
            tmp=t.copy();tmp[161:164]=[scatter,line,7]
            h=render(dll,row,tmp,2.6,override={'vlf':-20})
            q,e=broadband(h);rt=t20(h)
            loss=np.mean(np.log((q+10)/(target+10))**2)+.5*np.log(rt/row['t20_s'][4])**2
            if best is None or loss<best[0]:best=(loss,tmp,q,e,rt)
    _,t,q,e,rt=best
    t[160]*=10**((row['broad_energy_db']-e)/20)
    t[164]*=row['t20_s'][4]/rt
    print('late',target.round(1),q.round(1),t[160:165],flush=True)
    # Match broad coloration on the base states at minimum VLF.
    eq_fit(dll,t,D['a100'],169,.85);eq_fit(dll,t,D['a063'],178,2.6)
    # Fit the two VLF field levels from the observed excess low-band energy.
    # Both controls use the same two networks; only amount differs.
    for base,cut,ei,li,gainidx in [('a001','a100',20,0,165),('a000','a063',0,20,166)]:
        # Force the main VLF amount off in the comparable render.
        r=D[base];z=t.copy();z[165:167]=0
        h0=render(dll,r,z,2.6,override={'emix':ei,'lmix':li})
        z=t.copy();z[5*int(r['params']['esel'])+4]=0;z[160]=0
        hv=render(dll,r,z,2.6,override={'emix':ei,'lmix':li})
        wanted=max(1e-10,sum(10**(np.array(D[base]['bands_db'][:2])/10)-10**(np.array(D[cut]['bands_db'][:2])/10)))
        got=sum(10**(band_energy(hv)[:2]/10))
        t[gainidx]*=math.sqrt(wanted/max(got,1e-20))
        print('VLF',base,'wanted',wanted,'render',got,'gain',t[gainidx],flush=True)
    # Recalibrate broad output levels after EQ without changing timing.
    for row in [D['a001']]+[D[f'a{i:03}'] for i in range(64,95)]:
        i=int(row['params']['esel']);h=render(dll,row,t,.85,override={'vlf':-20})
        t[5*i+4]*=10**((row['broad_energy_db']-broadband(h)[1])/20)
    h=render(dll,D['a000'],t,2.6,override={'vlf':-20})
    t[160]*=10**((D['a000']['broad_energy_db']-broadband(h)[1])/20)
    a.checkpoint.write_text(json.dumps({'values':t.tolist()},indent=2)+'\n');header(t,a.output)
    print('Saved',a.output,flush=True)
if __name__=='__main__':main()
