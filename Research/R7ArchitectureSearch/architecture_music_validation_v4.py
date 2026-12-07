#!/usr/bin/env python3
"""Render the native-rate best V4 candidate on the supplied stereo signal."""
import csv,ctypes,json
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter,sosfilt

HERE=Path(__file__).resolve().parent;WORK=HERE/'architecture-search'
from r7search_paths import AUDIO_DIR as AUDIO
FS=96000;SHIFT=6211;START=20*FS;END=33*FS;WARMUP=6*FS

def db(x):return float(20*np.log10(max(float(x),1.e-30)))
def metric(y,ref):
    err=y-ref;nr=np.linalg.norm(ref);ne=np.linalg.norm(err)
    row={'relative_rms_residual_db':db(ne/max(nr,1.e-30)),
         'absolute_rms_residual_dbfs':db(np.sqrt(np.mean(err.astype(np.float64)**2))),
         'absolute_peak_residual_dbfs':db(np.max(np.abs(err))),
         'output_level_delta_db':db(np.linalg.norm(y)/max(nr,1.e-30)),
         'target_peak_dbfs':db(np.max(np.abs(ref))),
         'per_channel_peak_residual_dbfs':[db(np.max(np.abs(x))) for x in err.T],
         'bands':{}}
    for lo,hi in ((20,80),(80,250),(250,1000),(1000,4000),(4000,16000),(16000,40000)):
        sos=butter(3,[lo,hi],fs=FS,btype='bandpass',output='sos')
        a=sosfilt(sos,ref,axis=0);b=sosfilt(sos,y,axis=0)
        row['bands'][f'{lo}-{hi}']={'relative_residual_db':db(np.linalg.norm(b-a)/max(np.linalg.norm(a),1.e-30)),
                                   'level_delta_db':db(np.linalg.norm(b)/max(np.linalg.norm(a),1.e-30))}
    return row

def main():
    z=np.load(WORK/'native-v4-finalists.npz');j=int(np.argmin(z['scores']));candidate=z['candidates'][j];candidate_id=int(z['ids'][j])
    sr,dry=wavfile.read(AUDIO/'Test Signal Main.wav')
    if sr!=FS or dry.ndim!=2:raise ValueError((sr,dry.shape))
    dry=dry.astype(np.float32)/np.float32(2**31);segment=np.ascontiguousarray(dry[START:END])
    lib=ctypes.CDLL(str((HERE/'architecture-search-v4.so').resolve()));f32=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS')
    lib.r7_architecture_render.argtypes=[ctypes.c_double,f32,f32,ctypes.c_int,f32];lib.r7_architecture_render.restype=ctypes.c_int
    out=np.empty_like(segment);rc=lib.r7_architecture_render(FS,candidate,segment.reshape(-1),len(segment),out.reshape(-1))
    if rc:raise RuntimeError(f'render failed: {rc}')
    results={'candidate_id':candidate_id,'sample_rate':FS,'source_description':'music test input (local file)','comparison_window_s':[26.,33.],
             'alignment':'fixed hardware loopback correction SHIFT=6211 samples; no candidate-specific alignment or level fit',
             'fixed_controls':{'rt':2,'size':12,'diff':5,'dens':5,'roll':28000,'hf':1,'hfc':4000,'lf':1,'lfc':250,'vlf':0,'esel':10,'eroll':22400,'mod':-1,'pre':0,'emix':0,'lmix':20,'dtime':500,'dlevel':-60,'dmod':-1},'captures':{}}
    for name in ('3.1','3.2','3.3'):
        sr,recording=wavfile.read(AUDIO/f'{name} Late Base.wav')
        if sr!=FS:raise ValueError((name,sr))
        recording=recording.astype(np.float32)/np.float32(2**31)
        ref=np.ascontiguousarray(recording[START-SHIFT:END-SHIFT])
        # Ignore the first six seconds of this 13 s segment as a fixed warm-up,
        # matching the already-used comparison window and without fitting delay.
        label={'3.1':'holdout_C','3.2':'training_A','3.3':'training_B'}[name]
        results['captures'][label]=metric(out[WARMUP:],ref[WARMUP:])
    (WORK/'music-v4-validation.json').write_text(json.dumps(results,indent=2)+'\n')
    print(json.dumps(results,indent=2))

if __name__=='__main__':main()
