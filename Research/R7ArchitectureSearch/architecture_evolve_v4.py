#!/usr/bin/env python3
"""Full-tail, multi-band local search for the cross-coupled V3 FDN family."""
from __future__ import annotations
import argparse,ctypes,json,os,time
from pathlib import Path
import numpy as np
from architecture_common import capture_matrix,fixed_preset

HERE=Path(__file__).resolve().parent
OLD=HERE/'architecture-search'/'v3-local-leaders.npz'
LIB=HERE/'architecture-search-v4.so'
FS=16000;SECONDS=2.1;FRAMES=round(FS*SECONDS)
GH=12;NH=12;LINES=32;NET_STRIDE=NH+6*LINES;CANDIDATE_SIZE=GH+8*NET_STRIDE;METRICS=41
OLD_GH=9;OLD_STRIDE=75;OLD_SIZE=OLD_GH+8*OLD_STRIDE
LINE_COUNTS=np.array([4,8,12,16,20,24,28,32],np.float32)
SEED=812202614

def load_lib():
    lib=ctypes.CDLL(str(LIB.resolve())); f32=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS')
    lib.r7_architecture_search_batch.argtypes=[ctypes.c_double,f32,f32,ctypes.c_int,ctypes.c_int,f32]
    lib.r7_architecture_search_batch.restype=ctypes.c_int
    return lib

def convert_stage1(old:np.ndarray,seed:int)->np.ndarray:
    rng=np.random.default_rng(seed);n=len(old);new=np.zeros((n,CANDIDATE_SIZE),np.float32)
    new[:,:9]=old[:,:9];new[:,9]=0.;new[:,10]=.35;new[:,11]=1.
    for ni in range(8):
        op=old[:,OLD_GH+ni*OLD_STRIDE:OLD_GH+(ni+1)*OLD_STRIDE]
        np_=new[:,GH+ni*NET_STRIDE:GH+(ni+1)*NET_STRIDE]
        np_[:,:11]=op[:,:11];np_[:,11]=0.
        np_[:,NH:NH+LINES]=op[:,OLD_GH-OLD_GH+11:11+LINES]
        np_[:,NH+LINES:NH+2*LINES]=op[:,11+LINES:11+2*LINES]
        for off in (NH+2*LINES,NH+3*LINES,NH+4*LINES,NH+5*LINES):
            np_[:,off:off+LINES]=np.clip(rng.lognormal(0.,.13,(n,LINES)),.5,1.8)
        # A low-passed parallel network is tested as an independent VLF hypothesis.
        active=old[:,0]>ni
        vlf=rng.random(n)<.18
        np_[active & vlf,11]=np.exp(rng.uniform(np.log(42),np.log(230),int(np.sum(active & vlf))))
    return np.ascontiguousarray(new)

def score(m):
    db=lambda a:20*np.log10(np.maximum(a,1.e-12))
    err=db(m[:,0]);peak=db(m[:,1]);level=db(m[:,2]);bins=db(m[:,3:19:2]);bl=db(m[:,4:19:2])
    pe=db(m[:,19:23]);pl=db(m[:,23:27])
    band=db(m[:,31:36]);band_level=db(m[:,36:41])
    value=(.30*err+.18*peak+.16*bins.mean(axis=1)+.11*pe.mean(axis=1)+.06*pe.max(axis=1)+.19*band.mean(axis=1)
           +.06*np.maximum(0.,np.abs(level)-.75)**2
           +.01*np.maximum(0.,np.abs(bl)-2.).mean(axis=1)**2
           +.02*np.maximum(0.,np.abs(pl)-2.).mean(axis=1)**2
           +.01*np.maximum(0.,np.abs(band_level)-2.).mean(axis=1)**2)
    return np.nan_to_num(value,nan=1.e6,posinf=1.e6,neginf=1.e6)

def mutate(parents:np.ndarray,count:int,rng:np.random.Generator)->np.ndarray:
    pool=len(parents);rank=np.arange(pool,dtype=np.float64)
    prob=np.exp(-rank/max(80.,pool*.20));prob/=prob.sum()
    ia=rng.choice(pool,count,p=prob);ib=rng.choice(pool,count,p=prob)
    child=parents[ia].copy();other=parents[ib]
    # Crossover whole network modules; each module stays internally consistent.
    swap=rng.random((count,8))<.06
    for ni in range(8):
        a=GH+ni*NET_STRIDE;b=a+NET_STRIDE
        mask=swap[:,ni];child[mask,a:b]=other[mask,a:b]
    # Global all-pass topology, coupling, modulation and internal DSP-rate mutations.
    child[:,0]=np.clip(np.rint(child[:,0]+rng.choice([-1,0,0,0,1],count)),1,8)
    for col,scale,lo,hi in [(3,.08,.0007,.03),(5,.06,.08,.92),(10,.08,.05,4.)]:
        child[:,col]=np.clip(child[:,col]*np.exp(rng.normal(0,scale,count)),lo,hi)
    mod_depth=child[:,9].copy();zero=mod_depth<.005
    activate=zero&(rng.random(count)<.30)
    mod_depth[activate]=np.exp(rng.uniform(np.log(.02),np.log(.9),int(activate.sum())))
    live=(~zero)&(rng.random(count)>=.08)
    mod_depth[live]*=np.exp(rng.normal(0,.22,int(live.sum())))
    mod_depth[(~zero)&(~live)]=0.
    child[:,9]=np.clip(mod_depth,0.,1.5)
    child[:,4]=np.clip(child[:,4]+rng.normal(0,.06,count),0.,1.)
    child[:,6]=np.clip(child[:,6]+rng.normal(0,.08,count),-1.,1.)
    child[:,1]=np.where(rng.random(count)<.06,rng.integers(0,4,count),child[:,1])
    child[:,2]=np.where(rng.random(count)<.07,rng.integers(0,7,count),child[:,2])
    child[:,8]=np.where(rng.random(count)<.08,rng.integers(1,2**24,count),child[:,8])
    rate_change=rng.random(count)<.05
    child[rate_change,11]=rng.choice(np.array([1.,2.,4.,8.],np.float32),int(rate_change.sum()))
    child[:,7]=1.
    for ni in range(8):
        off=GH+ni*NET_STRIDE;active=child[:,0]>ni
        if not np.any(active):continue
        idx=np.flatnonzero(active);n=len(idx);q=child[idx,off:off+NET_STRIDE]
        q[:,0]=np.where(rng.random(n)<.06,rng.choice(LINE_COUNTS,n),q[:,0])
        q[:,1]=np.where(rng.random(n)<.08,rng.integers(0,6,n),q[:,1])
        for col,sigma,lo,hi in [(2,.07,0.,2.5),(3,.07,.35,6.),(4,.07,.2,2.4),(5,.07,.15,1.8),(6,.07,35.,1500.),(7,.07,350.,22000.)]:
            q[:,col]=np.clip(q[:,col]*np.exp(rng.normal(0,sigma,n)),lo+1.e-5,hi)
        q[:,8]=np.where(rng.random(n)<.05,rng.integers(0,5,n),q[:,8])
        q[:,9]=np.where(rng.random(n)<.05,rng.integers(0,5,n),q[:,9])
        q[:,10]=np.where(rng.random(n)<.08,rng.integers(1,2**24,n),q[:,10])
        vlf_change=rng.random(n)<.10
        vlf_choices=np.array([0.,42.,60.,80.,120.,180.,240.],np.float32)
        q[vlf_change,11]=rng.choice(vlf_choices,int(vlf_change.sum()))
        delay=q[:,NH:NH+LINES]
        changed=rng.random((n,LINES))<.65
        # Local delay refinements are quantized to 16 kHz samples; each value is
        # rounded again to exact samples at the final validation sample rate.
        step=rng.choice(np.array([-8,-4,-2,-1,1,2,4,8],np.float32),(n,LINES))/FS
        delay[:]=np.clip(delay+changed*step,.0015,.105)
        fb=q[:,NH+LINES:NH+2*LINES]
        fb[:]=np.clip(fb+rng.normal(0,.010,(n,LINES)),.70,1.015)
        for k in range(4):
            w=q[:,NH+(2+k)*LINES:NH+(3+k)*LINES]
            w[:]=np.clip(w*np.exp(rng.normal(0,.05,(n,LINES))),.35,2.2)
        child[idx,off:off+NET_STRIDE]=q
    return np.ascontiguousarray(child)

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--budget',type=int,default=100000);ap.add_argument('--generation-size',type=int,default=10000);ap.add_argument('--threads',type=int,default=8);ap.add_argument('--resume',action='store_true');a=ap.parse_args()
    os.environ['OMP_NUM_THREADS']=str(a.threads);os.environ['OMP_DYNAMIC']='FALSE'
    root=HERE/'architecture-search';batches=root/'v4-generations';batches.mkdir(parents=True,exist_ok=True)
    statepath=root/'v4-checkpoint.json';leaderpath=root/'v4-leaders.npz';logpath=root/'v4-evolution.log'
    start_gen=0;completed=0
    target=np.ascontiguousarray(.5*(capture_matrix('3.2',FS,FRAMES)+capture_matrix('3.3',FS,FRAMES)),np.float32).reshape(-1)
    lib=load_lib();runstart=time.time()
    if a.resume and statepath.exists():
        s=json.loads(statepath.read_text());start_gen=int(s['next_generation']);completed=int(s['completed_variants'])
        z=np.load(leaderpath);parents=z['candidates'];parent_metrics=z['metrics'];parent_scores=z['scores'];parent_ids=z['ids']
    else:
        old=np.load(OLD);parents=old['candidates'].copy()
        parent_metrics=np.empty((len(parents),METRICS),np.float32)
        rc=lib.r7_architecture_search_batch(float(FS),parents,target,FRAMES,len(parents),parent_metrics)
        if rc:raise RuntimeError(f'initial v2 scoring failed: {rc}')
        parent_scores=score(parent_metrics);parent_ids=old['ids'].astype(np.int64)+4_000_000
        order=np.argsort(parent_scores)[:2048];parents, parent_metrics,parent_scores,parent_ids=parents[order],parent_metrics[order],parent_scores[order],parent_ids[order]
        np.savez_compressed(leaderpath,candidates=parents,metrics=parent_metrics,scores=parent_scores,ids=parent_ids)
    with logpath.open('a',buffering=1) as log:
        log.write(f'\nstart generation={start_gen} completed={completed} budget={a.budget} generation_size={a.generation_size} FS={FS} frames={FRAMES} threads={a.threads} architecture=v4-full-tail-multiband\n')
        log.write('fixed preset '+json.dumps(fixed_preset(),separators=(',',':'))+'\n')
        ngen=(a.budget+a.generation_size-1)//a.generation_size
        for gen in range(start_gen,ngen):
            n=min(a.generation_size,a.budget-completed);rng=np.random.default_rng(SEED+gen)
            child=mutate(parents,n,rng);metrics=np.empty((n,METRICS),np.float32);t0=time.time()
            rc=lib.r7_architecture_search_batch(float(FS),child,target,FRAMES,n,metrics)
            if rc:raise RuntimeError(f'generation {gen} failed: {rc}')
            scores=score(metrics);ids=np.arange(completed,completed+n,dtype=np.int64)+4_100_000
            local=np.argsort(scores)[:min(128,n)]
            cc=np.concatenate((parents,child[local]));mm=np.concatenate((parent_metrics,metrics[local]));ss=np.concatenate((parent_scores,scores[local]));ii=np.concatenate((parent_ids,ids[local]))
            take=np.argsort(ss)[:2048];parents,parent_metrics,parent_scores,parent_ids=cc[take],mm[take],ss[take],ii[take]
            np.savez_compressed(batches/f'gen-{gen:03d}.npz',ids=ids[local],candidates=child[local],metrics=metrics[local],scores=scores[local])
            completed+=n;elapsed=time.time()-t0
            np.savez_compressed(leaderpath,candidates=parents,metrics=parent_metrics,scores=parent_scores,ids=parent_ids)
            s={'next_generation':gen+1,'completed_variants':completed,'budget':a.budget,'generation_size':a.generation_size,'seed':SEED,'sample_rate':FS,'frames':FRAMES,'threads':a.threads,'last_generation_s':round(elapsed,3),'best_score':float(parent_scores[0]),'best_candidate_id':int(parent_ids[0]),'elapsed_run_s':round(time.time()-runstart,3),'created_utc':time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime())}
            statepath.write_text(json.dumps(s,indent=2)+'\n')
            line=f'gen {gen+1}/{ngen} candidates {completed:,}/{a.budget:,} speed {n/max(elapsed,1e-9):.1f}/s best {parent_scores[0]:.3f} id {parent_ids[0]} rms/peak/level {np.round(20*np.log10(np.maximum(parent_metrics[0,:3],1.e-12)),1).tolist()}'
            print(line,flush=True);log.write(line+'\n')
    print('Checkpoint:',statepath)

if __name__=='__main__':main()
