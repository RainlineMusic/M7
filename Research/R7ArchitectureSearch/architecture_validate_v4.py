#!/usr/bin/env python3
"""Native-rate validation for full-tail multi-band Architecture V4."""
import csv,ctypes,json,os,sys,time
from pathlib import Path
import numpy as np
from scipy.signal import butter,sosfilt,correlate
from scipy.io import wavfile

HERE=Path(__file__).resolve().parent;WORK=HERE/'architecture-search'
from r7search_paths import REPO_ROOT as ROOT, AUDIO_DIR as AUDIO
FS=96000;START=98922;AMP=.89573467;FRAMES=round(2.1*FS);METRICS=41
sys.path.insert(0,str(HERE));import architecture_evolve_v4 as evo

def load_v2():
    lib=ctypes.CDLL(str((HERE/'architecture-search-v4.so').resolve()))
    f32=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS')
    lib.r7_architecture_search_batch.argtypes=[ctypes.c_double,f32,f32,ctypes.c_int,ctypes.c_int,f32]
    lib.r7_architecture_search_batch.restype=ctypes.c_int
    lib.r7_architecture_render.argtypes=[ctypes.c_double,f32,f32,ctypes.c_int,f32]
    lib.r7_architecture_render.restype=ctypes.c_int
    return lib

def native_capture(name):
    sr,x=wavfile.read(AUDIO/f'{name} Late Base.wav')
    if sr!=FS or x.ndim!=2:raise ValueError((name,sr,x.shape))
    x=x.astype(np.float32)/np.float32(2**31)
    a=np.stack([x[START+sec*sr:START+sec*sr+FRAMES].T for sec in (0,5,10,15)])/np.float32(AMP)
    return np.ascontiguousarray(np.stack(((a[0]+a[2]+a[3])/3.,(a[1]+a[2]-a[3])/3.)).reshape(4,-1),np.float32)

def db(x):return float(20*np.log10(max(float(x),1.e-30)))
def summary(m,t):
    r=np.sqrt(np.mean(t.astype(np.float64)**2));p=np.max(np.abs(t))
    return {'relative_rms_residual_db':db(m[0]),'absolute_rms_residual_dbfs':db(m[0]*r),
            'relative_peak_residual_db':db(m[1]),'absolute_peak_residual_dbfs':db(m[1]*p),
            'output_level_delta_db':db(m[2]),'target_rms_dbfs':db(r),'target_peak_dbfs':db(p)}

def impulse_paths(lib,candidate):
    x=np.zeros((FRAMES,2),np.float32);y=np.empty_like(x)
    x[0,0]=1.;rc=lib.r7_architecture_render(FS,candidate,x.reshape(-1),FRAMES,y.reshape(-1))
    if rc:raise RuntimeError('left impulse render failed')
    h0=y.T.copy();x.fill(0);x[0,1]=1.
    rc=lib.r7_architecture_render(FS,candidate,x.reshape(-1),FRAMES,y.reshape(-1))
    if rc:raise RuntimeError('right impulse render failed')
    return np.ascontiguousarray(np.stack((h0[0],h0[1],y[:,0],y[:,1])),np.float32)

def t20(y,rate=FS):
    e=np.sum(y.astype(np.float64)**2,axis=0)
    sch=np.cumsum(e[::-1])[::-1]
    if sch[0]<=1.e-30:return None
    curve=10*np.log10(np.maximum(sch/sch[0],1.e-30));t=np.arange(len(curve))/rate
    use=(curve<=-5.)&(curve>=-25.)
    if np.sum(use)<100:return None
    slope=float(np.polyfit(t[use],curve[use],1)[0])
    return -60./slope if slope<0 else None

def band_analysis(reference,prediction):
    result={};frequencies=[63,125,250,500,1000,2000,4000,8000,16000]
    for fc in frequencies:
        lo=fc/np.sqrt(2.);hi=fc*np.sqrt(2.)
        sos=butter(2,[lo,hi],fs=FS,btype='bandpass',output='sos')
        ref=sosfilt(sos,reference,axis=-1);pred=sosfilt(sos,prediction,axis=-1);err=pred-ref
        result[str(fc)]={'relative_residual_db':db(np.linalg.norm(err)/max(np.linalg.norm(ref),1.e-30)),
                         'level_delta_db':db(np.linalg.norm(pred)/max(np.linalg.norm(ref),1.e-30)),
                         'reference_t20_s':t20(ref),'candidate_t20_s':t20(pred)}
    return result

def envelope_metrics(ref,pred):
    e1=np.mean(ref.astype(np.float64)**2,axis=0);e2=np.mean(pred.astype(np.float64)**2,axis=0)
    hop=max(1,FS//100);n=min(len(e1),len(e2));
    a=np.array([np.sqrt(np.mean(e1[i:min(n,i+hop)])) for i in range(0,n,hop)])
    b=np.array([np.sqrt(np.mean(e2[i:min(n,i+hop)])) for i in range(0,n,hop)])
    floor=max(np.max(a)*1.e-8,1.e-15);valid=a>floor
    ar=np.maximum(a[valid],floor);br=np.maximum(b[valid],floor)
    return {'rms_envelope_error_db':db(np.linalg.norm(b-a)/max(np.linalg.norm(a),1.e-30)),
            'mean_envelope_level_delta_db':db(np.linalg.norm(b)/max(np.linalg.norm(a),1.e-30)),
            'energy_quantile_ms':{str(q):round(float(np.searchsorted(np.cumsum(e1),np.sum(e1)*q)*1000/FS),3) for q in (.01,.1,.5,.9)}}

def baseline_eval(targets):
    oldpath=HERE/'old-search-full.so'
    if not oldpath.exists():return None
    try:
        import full_parameter_search as old
    except ImportError:
        return None
    lib=old.load_library(oldpath);row=next(r for r in json.loads((ROOT/'Calibration'/'targets.json').read_text())['rows'] if r['id']=='a000')
    p=np.array([[row['params'][k] for k in old.PARAMS]],np.float32)
    vals=np.array(json.loads((ROOT/'Calibration'/'tuning.json').read_text())['values'],np.float32)
    tune=np.zeros((1,old.TUNE_COUNT),np.float32);tune[0,:len(vals)]=vals;tune[0,195:]=[.83,1.,0.,8.,3.,.08]
    out={}
    for name,t in targets.items():
        m=np.empty((1,old.METRIC_COUNT),np.float32)
        rc=lib.r7_search_batch_full(float(FS),p.reshape(-1),tune.reshape(-1),np.ascontiguousarray(t).reshape(-1),FRAMES,1,0,m.reshape(-1))
        if rc:raise RuntimeError(f'baseline eval failed {rc}')
        out[name]=summary(m[0],t)
    return out

def main():
    os.environ.setdefault('OMP_NUM_THREADS','8');os.environ.setdefault('OMP_DYNAMIC','FALSE')
    z=np.load(WORK/'v4-leaders.npz');order=np.argsort(z['scores']);take=order[:128]
    candidates=np.ascontiguousarray(z['candidates'][take]);ids=z['ids'][take]
    files={k:native_capture(k) for k in ('3.1','3.2','3.3')};targets={'3.1':files['3.1'],'3.2':files['3.2'],'3.3':files['3.3'],'train_mean':np.ascontiguousarray(.5*(files['3.2']+files['3.3']))}
    lib=load_v2();metrics={};runstart=time.time()
    for name,t in targets.items():
        m=np.empty((len(candidates),METRICS),np.float32)
        rc=lib.r7_architecture_search_batch(float(FS),candidates,np.ascontiguousarray(t).reshape(-1),FRAMES,len(candidates),m)
        if rc:raise RuntimeError(f'{name} native evaluation failed: {rc}')
        metrics[name]=m
        print('native 96k',name,'candidates',len(candidates),'seconds',round(time.time()-runstart,1),flush=True)
    scores=evo.score(metrics['train_mean']);ranking=np.argsort(scores)
    labels={'train_mean':'training_mean','3.1':'holdout_C','3.2':'training_A','3.3':'training_B'}
    baseline=baseline_eval(targets)
    if baseline is not None:baseline={labels[k]:v for k,v in baseline.items()}
    report={'sample_rate':FS,'frames':FRAMES,'seconds':FRAMES/FS,'training':'equal-weight mean of training captures A and B','holdout':'independent capture C','alignment':'fixed capture onset from the measurement protocol; no per-candidate timing/gain fit','fixed_controls':evo.fixed_preset()['params'],'summary':{},'baseline':baseline,'top_candidates':[]}
    records=[]
    for r,j in enumerate(ranking[:64],1):
        rec={'rank':r,'candidate_id':int(ids[j]),'score':float(scores[j]),'architecture':{'networks':int(round(candidates[j,0])),'diffuser_type':int(round(candidates[j,1])),'diffuser_stages':int(round(candidates[j,2])),'internal_rate_divisor':int(round(candidates[j,11]))},'captures':{labels[k]:summary(metrics[k][j],t) for k,t in targets.items()}}
        report['top_candidates'].append(rec);records.append((j,rec))
    report['summary']['coarse_best_score']=float(np.min(z['scores']))
    # Render detailed impulse responses for the top 12 and score spectrum,
    # decay by band, 10 ms energy envelopes, and the actual four transfer paths.
    for j,rec in records[:12]:
        h=impulse_paths(lib,candidates[j]);ref=targets['train_mean']
        rec['spectral_decay']=band_analysis(ref,h)
        rec['envelope']=envelope_metrics(ref,h)
        peak=max(float(np.max(np.abs(ref))),1.e-30);rec['absolute_peak_residual_dbfs']=db(np.max(np.abs(h-ref)))
        np.savez_compressed(WORK/f"native-v4-ir-{rec['candidate_id']}.npz",candidate=candidates[j],reference=ref,response=h)
        print('detailed',rec['candidate_id'],'peak null dBFS',round(rec['absolute_peak_residual_dbfs'],2),flush=True)
    WORK.joinpath('native-v4-validation.json').write_text(json.dumps(report,indent=2)+'\n')
    rows=[]
    for rec in report['top_candidates']:
        row={'rank':rec['rank'],'candidate_id':rec['candidate_id'],'score':rec['score'],'networks':rec['architecture']['networks'],'diffuser':rec['architecture']['diffuser_type'],'stages':rec['architecture']['diffuser_stages'],'internal_rate_divisor':rec['architecture']['internal_rate_divisor']}
        for n in ('training_mean','holdout_C','training_A','training_B'):
            for k,v in rec['captures'][n].items():row[f'{n}_{k}']=v
        rows.append(row)
    with (WORK/'native-v4-validation.csv').open('w',newline='') as f:
        w=csv.DictWriter(f,fieldnames=list(rows[0]));w.writeheader();w.writerows(rows)
    np.savez_compressed(WORK/'native-v4-finalists.npz',ids=ids,candidates=candidates,scores=scores,
        metrics_31=metrics['3.1'],metrics_32=metrics['3.2'],metrics_33=metrics['3.3'],metrics_train=metrics['train_mean'])
    print('native validation written; baseline:',json.dumps(report['baseline'],separators=(',',':')))

if __name__=='__main__':main()
