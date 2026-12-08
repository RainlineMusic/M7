"""Fail closed if evaluator, renderer, timebase or scoring is broken."""
from __future__ import annotations
import argparse,json,time
import numpy as np
from scipy.signal import resample_poly
from engine import Engine,generate,mutate,key,assess,condition_score,SIZE,net
from measurements import derive_target,stats,FS

def require(value,message):
    if not bool(value):raise RuntimeError('SELF-TEST FAILED: '+message)

def native_selftest(engine,quick=False,say=print):
    t=time.monotonic();records=[]
    rates=(48000,96000) if quick else (8000,24000,48000,96000)
    for family in range(7):
        c=generate(family,np.random.default_rng(71+family));c[6]=.24 if family else 0
        # Compact geometry that fits the test window for all cascades.
        c[0]=2 if family>=4 else 1
        for i in range(int(c[0])):
            p=net(c,i);p[0]=4;p[12:16]=np.array([.004,.007,.009,.012]);p[8]=0;p[9]=2;p[2]=.15;p[3]=.8;p[11]=80
        if family==5:
            from engine import LEGACY_SIZE
            g=c[LEGACY_SIZE:];g[:]=0;g[1]=.1;g[8]=.2;g[64:66]=[.8,.5];g[72:74]=[1.,-.6]
        c[28]=1
        if family in (2,3,4,5):c[2]=2;c[3]=.001
        c[22:26]=[.8,-.4,.5,1.1]
        for fs in rates:
            n=int(fs*.12)
            controls=(2,12,5,5,0)
            h=engine.impulse(c,fs,n,controls)
            require(np.max(abs(h))>1e-6,'silent synthetic reference')
            cond=dict(name='synthetic',target=h,controls=controls,fs=fs)
            m,v=engine.evaluate(c[None,:],cond)
            require(v[0],'known stable candidate rejected')
            require(m[0,0]<2e-6 and m[0,46]<1e-6,f'True Stereo evaluator != audio renderer (family={family}, fs={fs}, residual={m[0,0]})')
            require(abs(m[0,2]-1)<2e-6,'energy ratio not unity')
            # Full stereo signal must equal the sum of the independent probes
            # for deterministic modulation-off linear systems.
            x=np.zeros((n,2),np.float32);x[0]=[.6,-.3]
            y=engine.render(c,fs,x,controls)
            require(np.max(abs(y.T-(.6*h[:2]-.3*h[2:])))<2e-6,'stereo superposition')
            silent=c.copy();silent[22:26]=0
            mm,vv=engine.evaluate(silent[None,:],cond)
            require(vv[0] and abs(mm[0,0]-1)<1e-5,'silence residual is not the reference')
            require(condition_score(m,2)[0]<condition_score(mm,2)[0],'silent candidate beats exact solution')
            # Check explicit absolute peak and RMS against NumPy for wrong model.
            wrong=c.copy();wrong[22:26]*=.7
            hw=engine.impulse(wrong,fs,n,controls);mw,vw=engine.evaluate(wrong[None,:],cond)
            require(vw[0] and abs(mw[0,46]-np.max(abs(hw-h)))<1e-6,'absolute peak calculation')
            # Candidate coefficients and metrics must be deterministic across threads.
            batch=np.stack([c,wrong,silent,c])
            a,va=engine.evaluate(batch,cond)
            old=engine.threads;engine.threads=1
            b,vb=engine.evaluate(batch,cond);engine.threads=old
            require(np.array_equal(va,vb) and np.array_equal(a,b),'thread-dependent scores')
            records.append(dict(family=family,rate=fs,relative_rms=float(m[0,0]),absolute_peak=float(m[0,46])))
    # Resampling a unit discrete impulse must preserve DC gain.
    pulse=np.zeros(12001);pulse[6000]=1.
    for f in (4,12):
        down=resample_poly(pulse,1,f)*f
        require(abs(np.sum(down)-1)<.003,'decimation changed discrete impulse gain')
    # Four click captures, two sources, exact gain / shift reconstruction.
    n=960;target=np.arange(4*n,dtype=np.float32).reshape(4,n)*1e-6
    amps=np.array([[.8,0],[0,.8],[.8,.8],[.8,-.8]],np.float32)
    raw=np.zeros((5000,2),np.float32);pos=np.array([10,1100,2200,3300]);shift=-3
    takes=np.einsum('ji,ikn->jkn',amps,target.reshape(2,2,n))
    for j,p in enumerate(pos):raw[p+shift:p+shift+n]=takes[j].T
    estimated,err=derive_target(raw,pos,amps,shift,n/FS)
    require(np.max(abs(estimated-target))<1e-7 and err<1e-6,'True Stereo capture extraction')
    # Ridge fitting must recover an exact match if the true weights are unity.
    c=generate(0,np.random.default_rng(1234));c[22:26]=1
    h=engine.impulse(c,8000,2000);cond=dict(name='synthetic',target=h,controls=(2,12,5,5,0),fs=8000)
    fit,s,m,v=assess(engine,c[None,:],[cond],0)
    require(v[0] and m[0,0,0]<1e-4,'ridge gain fit fails on exact solution')
    say(f'SELF-TEST PASS: {len(records)} family/rate combinations, stereo, peak/RMS, threads, LS and capture protocol ({time.monotonic()-t:.2f}s)')
    return dict(passed=True,records=records,seconds=time.monotonic()-t)

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--threads',type=int,default=4);args=p.parse_args()
    print(json.dumps(native_selftest(Engine(args.threads)),indent=2))
