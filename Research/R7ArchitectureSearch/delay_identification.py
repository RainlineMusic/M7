#!/usr/bin/env python3
"""Estimate repeatable delay fingerprints from Late Base captures (analysis only)."""
import json
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import find_peaks, resample_poly

HERE=Path(__file__).resolve().parent
from r7search_paths import AUDIO_DIR as AUDIO
FS=96000;START=98922;GAIN=.89573467;N=round(2.1*FS)

def load(name):
    sr,x=wavfile.read(AUDIO/f'{name} Late Base.wav')
    if sr!=FS:raise ValueError((name,sr))
    x=x.astype(np.float64)/(2**31)
    takes=np.stack([x[START+sec*sr:START+sec*sr+N].T for sec in (0,5,10,15)])/GAIN
    return np.stack(((takes[0]+takes[2]+takes[3])/3.,(takes[1]+takes[2]-takes[3])/3.)).reshape(4,-1)

def delay_fingerprint(h):
    # Use a broad, steady-tail window and aggregate the four transfer paths.
    a=h[:,int(.08*FS):int(1.6*FS)]
    n=a.shape[1]
    nfft=1<<(2*n-1).bit_length()
    spec=np.fft.rfft(a,nfft,axis=1)
    power=np.mean(np.abs(spec)**2,axis=0)
    floor=np.max(power)*1.e-7
    # Spectral flattening suppresses the measured decay tilt before seeking
    # periodic comb/recirculation structure; it does not create an IR model.
    weighted=spec/np.sqrt(np.maximum(power,floor))[None,:]
    ac=np.fft.irfft(np.mean(weighted*np.conj(weighted),axis=0),nfft)[:int(.12*FS)]
    ac/=max(float(ac[0]),1.e-30)
    lo=int(.0015*FS);hi=int(.12*FS)
    peaks,_=find_peaks(ac[lo:hi],distance=int(.0005*FS),prominence=.001)
    peaks=peaks+lo
    order=peaks[np.argsort(ac[peaks])[::-1][:24]]
    # A real cepstrum gives an independent estimate of recurring delay periods.
    logmag=np.log(np.sqrt(np.maximum(power, floor)))
    cep=np.fft.irfft(logmag)
    q=cep[lo:hi]
    cp,_=find_peaks(q,distance=int(.0005*FS),prominence=max(np.std(q)*.35,1.e-8))
    cp=cp+lo
    co=cp[np.argsort(q[cp-lo])[::-1][:24]]
    return {'whitened_autocorrelation_peaks_ms':[(round(float(i*1000/FS),3),round(float(ac[i]),5)) for i in order],
            'cepstral_peaks_ms':[(round(float(i*1000/FS),3),round(float(cep[i]),6)) for i in co],
            'whitened_autocorrelation_at_zero':float(ac[0])}

def db(x):return float(20*np.log10(max(float(x),1.e-30)))

def main():
    h={k:load(k) for k in ('3.1','3.2','3.3')}
    mean=np.ascontiguousarray(.5*(h['3.2']+h['3.3']))
    result={'sample_rate':FS,'window_s':2.1,'start_sample':START,'capture_gain_divisor':GAIN,
            'fixed_controls':{'rt':2,'size':12,'diff':5,'dens':5,'roll':28000,'hf':1,'hfc':4000,'lf':1,'lfc':250,'vlf':0,'esel':10,'eroll':22400,'mod':-1,'pre':0,'emix':0,'lmix':20,'dtime':500,'dlevel':-60,'dmod':-1},
            'responses':{},'repeatability':{},'delay_fingerprints':{}}
    for k,v in h.items():
        result['responses'][k]={'peak_dbfs':db(np.max(np.abs(v))),'rms_dbfs':db(np.sqrt(np.mean(v*v))),
                                'path_rms_dbfs':[db(np.sqrt(np.mean(p*p))) for p in v]}
        result['delay_fingerprints'][k]=delay_fingerprint(v)
    for label,ref in [('3.2_minus_3.3',h['3.2']-h['3.3']),('3.1_minus_train_mean',h['3.1']-mean)]:
        ref_rms=np.sqrt(np.mean(mean*mean));result['repeatability'][label]={
            'residual_peak_dbfs':db(np.max(np.abs(ref))),
            'residual_rms_dbfs':db(np.sqrt(np.mean(ref*ref))),
            'residual_rms_relative_to_mean_db':db(np.sqrt(np.mean(ref*ref))/max(ref_rms,1.e-30)),
            'per_path_residual_peak_dbfs':[db(np.max(np.abs(p))) for p in ref],
            'per_path_residual_rms_dbfs':[db(np.sqrt(np.mean(p*p))) for p in ref]}
    result['delay_fingerprints']['train_mean']=delay_fingerprint(mean)
    out=HERE/'architecture-search'/'delay-identification.json';out.parent.mkdir(exist_ok=True)
    out.write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))

if __name__=='__main__':main()
