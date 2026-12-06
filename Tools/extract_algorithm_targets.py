"""Extract compact statistical targets from the archived measured v0.1.1 bank.
No response samples are exported. Coherent+residual energies approximate the
mean measured field; use the original WAVs for a truly independent validation.
"""
import argparse, csv, json, struct
from pathlib import Path
import numpy as np
from scipy.signal import butter, sosfilt, correlate
FS=96000
BANDS=[63,125,250,500,1000,2000,4000,8000,16000]
def read(path):
    with open(path,'rb') as f:
        tag,fs,n,s=struct.unpack('<4sIIf',f.read(16))
        if tag!=b'R7IR' or fs!=FS: raise ValueError(path)
        a=np.frombuffer(f.read(),np.uint8).reshape(n,4,3)
    v=a[:,:,0].astype(np.int32)|(a[:,:,1].astype(np.int32)<<8)|(a[:,:,2].astype(np.int32)<<16)
    return ((v^0x800000)-0x800000).T.astype(np.float32)*s
def quant(e,fs):
    return (np.searchsorted(np.cumsum(e,dtype=np.float64), np.sum(e,dtype=np.float64)*np.array([.01,.1,.5,.9]))*1000/fs).tolist()
def db(e):return float(10*np.log10(max(e,1e-30)))
def features(parts,fs):
    n=max(x.shape[1] for x in parts)
    def summed_energy(f=None):
        e=np.zeros(n,dtype=np.float64)
        for x in parts:
            y=x if f is None else sosfilt(f,x,axis=-1)
            e[:y.shape[1]]+=np.sum(y*y,axis=0,dtype=np.float64)
        return e
    e=summed_energy()
    broad=summed_energy(butter(2,400,btype='highpass',fs=fs,output='sos'))
    bands=[db(summed_energy(butter(2,[fc/np.sqrt(2),fc*np.sqrt(2)],btype='bandpass',fs=fs,output='sos')).sum()) for fc in BANDS if fc*np.sqrt(2)<fs/2]
    # IACC in first 200 ms; same input-major order as archived bank.
    lag=round(fs*.001);n0=min(n,round(fs*.2));corr=np.zeros(2*lag+1);denl=denr=0.
    for x in parts:
        for k in (0,2):
            a,b=x[k,:n0],x[k+1,:n0]; m=len(a)
            if m<=lag:continue
            corr+=correlate(a,b,mode='full',method='fft')[m-1-lag:m+lag]
            denl+=np.dot(a,a);denr+=np.dot(b,b)
    return dict(energy_db=db(e.sum()),broad_energy_db=db(broad.sum()),quant_ms=quant(e,fs),broad_quant_ms=quant(broad,fs),bands_db=bands,iacc_200=float(np.max(np.abs(corr))/max(np.sqrt(denl*denr),1e-20)))
def main():
    p=argparse.ArgumentParser();p.add_argument('bank',type=Path);p.add_argument('decay',type=Path);p.add_argument('output',type=Path);a=p.parse_args()
    decay={}
    for r in csv.DictReader(a.decay.open()):decay.setdefault(r['id'],[]).append(r)
    rows=[]
    for r in csv.DictReader((a.bank/'manifest.tsv').open(),delimiter='\t'):
        ident=r['id'];parts=[read(a.bank/(ident+s+'.r7ir')) for s in ('','.motion')]
        f=features(parts,FS)
        f['t20_s']=[float(x['T20_ref_s']) if np.isfinite(float(x['T20_ref_s'])) else None for x in decay[ident]]
        f['edt_s']=[float(x['EDT_ref_s']) if np.isfinite(float(x['EDT_ref_s'])) else None for x in decay[ident]]
        rows.append(dict(id=ident,mode=r['mode'],source=r['source'],params={k:float(v) for k,v in r.items() if k not in ('id','mode','source','frames')},**f))
        print(ident,flush=True)
    a.output.write_text(json.dumps(dict(fs=FS,bands_hz=BANDS,provenance='v0.1.1 coherent + motion energy surrogate; T20/EDT from hardware captures',rows=rows),indent=2,allow_nan=False)+'\n')
if __name__=='__main__':main()
