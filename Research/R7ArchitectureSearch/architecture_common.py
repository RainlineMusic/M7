"""Shared measurement transforms and fixed-preset loading for the search."""
from __future__ import annotations
import json
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly
from r7search_paths import REPO_ROOT, AUDIO_DIR

FS_SOURCE=96000
START=98922
CAPTURE_GAIN=.89573467
FIXED_KEYS='rt size diff dens roll hf hfc lf lfc vlf esel eroll mod pre emix lmix dtime dlevel dmod'.split()

def capture_matrix(name: str, rate: int, frames: int) -> np.ndarray:
    path=AUDIO_DIR/f'{name} Late Base.wav'
    sr,x=wavfile.read(path)
    if sr!=FS_SOURCE or x.ndim!=2:
        raise ValueError(f'{path}: expected stereo 96 kHz, got {sr} {x.shape}')
    x=x.astype(np.float32)/np.float32(2**31)
    takes=np.stack([x[START+sec*sr:START+sec*sr+round(2.1*sr)].T for sec in (0,5,10,15)])
    if takes.shape[-1]!=round(2.1*sr):
        raise ValueError(f'{path}: incomplete capture window')
    takes/=np.float32(CAPTURE_GAIN)
    h=np.stack(((takes[0]+takes[2]+takes[3])/3.,(takes[1]+takes[2]-takes[3])/3.)).reshape(4,-1)
    if rate==sr:
        y=h
    else:
        if sr%rate:
            raise ValueError('search rate must divide source rate')
        factor=sr//rate
        y=resample_poly(h,1,factor,axis=-1)*factor
    return np.ascontiguousarray(y[:,:frames],dtype=np.float32)

def fixed_preset() -> dict:
    data=json.loads((REPO_ROOT/'Calibration'/'targets.json').read_text())
    row=next(r for r in data['rows'] if r['id']=='a000')
    return {'id':row['id'],'params':{k:row['params'][k] for k in FIXED_KEYS}}
