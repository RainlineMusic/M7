"""Typed native interface and algorithmic candidate generation."""
from __future__ import annotations
import ctypes,sys,hashlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np

HERE=Path(__file__).resolve().parent
GLOBAL=30;LINES=32;NETWORKS=8;HEADER=12;STRIDE=HEADER+6*LINES
LEGACY_SIZE=GLOBAL+NETWORKS*STRIDE;SIZE=LEGACY_SIZE+80;METRICS=57;ABI=6003
FAMILIES=('Independent multitap loops','Weakly coupled loops','FDN / feedforward / output AP','Nested all-pass','Cascaded networks','Graph: coupled tanks','Adaptive signed lattice')
QUOTAS=(100,100,130,160,80,180,250)
INVALID=1.e6
def net(c,i):return c[GLOBAL+i*STRIDE:GLOBAL+(i+1)*STRIDE]
def db(x):return 20*np.log10(np.maximum(x,1.e-12))

class Engine:
    def __init__(self,threads=6,path=None):
        self.threads=max(1,min(16,int(threads)))
        base=Path(getattr(sys,'_MEIPASS',HERE))
        path=Path(path) if path else base/('r7optimizer.dll' if sys.platform=='win32' else 'r7optimizer.so')
        self.path=path;self.digest=hashlib.sha256(path.read_bytes()).hexdigest()
        self.lib=ctypes.CDLL(str(path.resolve()))
        for name,expected in [('r7_optimizer_abi',ABI),('r7_optimizer_size',SIZE),('r7_optimizer_metrics',METRICS)]:
            f=getattr(self.lib,name);f.argtypes=[];f.restype=ctypes.c_int
            if f()!=expected:raise RuntimeError(f'DLL ABI mismatch: {name}')
        f32=np.ctypeslib.ndpointer(np.float32,flags='C_CONTIGUOUS')
        self.lib.r7_architecture_search_batch.argtypes=[ctypes.c_double,f32,f32,ctypes.c_int,ctypes.c_int,f32,ctypes.c_int]
        self.lib.r7_architecture_search_batch.restype=ctypes.c_int
        self.lib.r7_architecture_fit_batch.argtypes=self.lib.r7_architecture_search_batch.argtypes
        self.lib.r7_architecture_fit_batch.restype=ctypes.c_int
        self.lib.r7_architecture_render.argtypes=[ctypes.c_double,f32,f32,ctypes.c_int,f32]
        self.lib.r7_architecture_render.restype=ctypes.c_int

    def evaluate(self,candidates,cond,fit_only=False):
        c=np.ascontiguousarray(candidates,dtype=np.float32).copy()
        if c.ndim!=2 or c.shape[1]!=SIZE or not len(c):raise ValueError('Invalid candidate matrix')
        c[:,17:22]=cond['controls']
        target=np.ascontiguousarray(cond['target'],np.float32)
        if target.ndim!=2 or target.shape[0]!=4:raise ValueError('Invalid True Stereo target')
        n=target.shape[1];m=np.empty((len(c),METRICS),np.float32)
        fn=self.lib.r7_architecture_fit_batch if fit_only else self.lib.r7_architecture_search_batch
        rc=fn(cond['fs'],c,target,n,len(c),m,self.threads)
        if rc:raise RuntimeError(f'C++ evaluation failed: {rc}')
        valid=np.all(np.isfinite(m),axis=1)&(m[:,0]<INVALID)&(m[:,46]<INVALID)
        return m,valid

    def render(self,c,fs,x,controls=None):
        c=np.ascontiguousarray(c,np.float32).copy()
        if c.shape!=(SIZE,):raise ValueError('Invalid candidate')
        if controls is not None:c[17:22]=controls
        x=np.ascontiguousarray(x,np.float32)
        if x.ndim!=2 or x.shape[1]!=2:raise ValueError('Expected interleaved stereo input')
        y=np.empty_like(x)
        rc=self.lib.r7_architecture_render(fs,c,x,len(x),y)
        if rc or not np.isfinite(y).all():raise RuntimeError(f'DSP rendering failed: {rc}')
        return y

    def impulse(self,c,fs,n,controls=None):
        x=np.zeros((n,2),np.float32);x[0,0]=1
        left=self.render(c,fs,x,controls);x[0]=[0,1]
        right=self.render(c,fs,x,controls)
        return np.ascontiguousarray(np.concatenate((left.T,right.T)))

def generate(family,rng):
    """Shared parametric geometry plus reproducible stochastic routing.

    A few dozen controls of topology, delay distribution, decay and filters
    generate per-line coefficients. Mutations can then refine individual lines.
    """
    c=np.zeros(SIZE,np.float32)
    nets=1 if family in (0,1) else int(rng.integers(2 if family>=4 else 1,5))
    c[:30]=[nets,0 if family<2 else int(rng.integers(1,4)),0 if family<2 else int(rng.integers(1,7)),
      np.exp(rng.uniform(np.log(.00025),np.log(.035))),rng.random(),rng.uniform(.12,.85),
      rng.uniform(-.5,.5),family,rng.integers(1,2**24),0.,.35,rng.choice([1,1,1,2,4]),
      rng.uniform(-.08,.55),rng.uniform(.65,1.35),rng.uniform(.4,2.),rng.uniform(-.8,.8),rng.uniform(.02,.9),
      2,12,5,5,0,1,1,1,1,rng.uniform(-.05,.45),rng.uniform(-.7,.7),
      rng.integers(1,4) if family==2 else rng.integers(0,3),rng.uniform(.15,.8)]
    # Fixed modulation-off measurements initially; no randomized modulation
    # phase that would invalidate a deterministic impulse null.
    for i in range(nets):
        p=net(c,i);n=int(rng.choice([4,8,12,16,24,32] if family<2 else [4,8,12,16]))
        p[:HEADER]=[n,6 if family==0 else 7 if family==1 else rng.integers(0,6),
            (rng.uniform(.4,1.2) if family==4 and i<nets-1 else np.exp(rng.uniform(np.log(.006),np.log(.25)))),np.exp(rng.uniform(np.log(.45),np.log(4.))),
            np.exp(rng.uniform(np.log(.4),np.log(2.3))),np.exp(rng.uniform(np.log(.22),np.log(1.5))),
            rng.uniform(40,500),rng.uniform(800,14000),rng.integers(0,5),rng.integers(0,5),rng.integers(1,2**24),
            rng.choice([0.,rng.uniform(30,180)])]
        # Hypotheses from the measured autocorrelation, mixed with independent
        # delay geometries. Repeat periods are not asserted to be physical lines.
        center=rng.uniform(.009,.065);spread=rng.uniform(.2,1.2)
        d=center*np.exp(rng.uniform(-spread,spread,n))
        if rng.random()<.45:
            d[:min(2,n)]=np.array([3707,3822])[:min(2,n)]/96000*rng.uniform(.96,1.04)
        p[HEADER:HEADER+n]=np.clip(d,.002,.11)
        p[HEADER+LINES:HEADER+LINES+n]=rng.uniform(.94,1.,n)
        for k in range(4):
            p[HEADER+(2+k)*LINES:HEADER+(2+k)*LINES+n]=np.exp(rng.normal(0,.25,n)).clip(.25,2.5)
    if family==5:
        g=c[LEGACY_SIZE:];m=g[:64].reshape(8,8)
        for i in range(nets):
            g[64+i]=rng.uniform(.2,1.);g[72+i]=rng.uniform(-1.,1.)
            for j in range(i+1,nets):
                if rng.random()<.45:m[i,j]=rng.uniform(-.6,.6)
                if rng.random()<.45:m[j,i]=rng.uniform(-.5,.5)
    if family==6:
        for i in range(nets):
            p=net(c,i);ln=int(p[0]);p[1]=8
            for k in range(2,6):p[HEADER+k*LINES:HEADER+k*LINES+ln]=rng.uniform(-1.5,1.5,ln)
            c[LEGACY_SIZE+i*8:LEGACY_SIZE+(i+1)*8]=rng.uniform(-1.2,1.2,8)
    return canonical(c)

def canonical(c):
    c=np.ascontiguousarray(c,np.float32).copy()
    for i in (0,1,2,7,8,11,28):c[i]=round(float(c[i]))
    c[17:22]=[2,12,5,5,0]
    family=int(c[7]);n=max(1,min(NETWORKS,int(c[0])))
    if family<2:n=1;c[1:3]=0
    if family==2:c[1]=1;c[2]=max(1,c[2]);c[28]=max(1,c[28])
    if family==3:c[1]=2;c[2]=max(1,c[2])
    if family>=4:n=max(2,n)
    c[0]=n
    if family==0:c[6]=0
    if c[28]==0:c[29]=.5
    if c[1]==0 and c[28]==0:
        # AP base/spread also affect the independent VLF / weak matrix, so
        # they cannot be removed wholesale.
        c[2]=0
    for i in range(NETWORKS):
        p=net(c,i)
        if i>=n:p.fill(0);continue
        for j in (0,1,8,9,10):p[j]=round(float(p[j]))
        ln=max(4,min(LINES,int(p[0])));p[0]=ln
        if family==0:p[1]=6
        if family==1:p[1]=7
        if family==6:p[1]=8
        if p[1]==0 and ln&(ln-1):p[1]=1
        for j in range(6):p[HEADER+j*LINES+ln:HEADER+(j+1)*LINES]=0
        p[HEADER:HEADER+ln]=np.round(p[HEADER:HEADER+ln]*96000)/96000
    g=c[LEGACY_SIZE:]
    if family==6:
        g[:64]=np.clip(g[:64],-1.55,1.55);g[n*8:]=0
    elif family!=5:g[:]=0
    else:
        m=g[:64].reshape(8,8);m[n:,:]=0;m[:,n:]=0;np.fill_diagonal(m,0)
        g[64+n:72]=0;g[72+n:80]=0
        m[:]=np.clip(m,-1.,1.);g[64:]=np.clip(g[64:],-2.,2.)
        if not np.any(abs(g[64:64+n])>.05):g[64]=1
        if not np.any(abs(g[72:72+n])>.05):g[72]=1
    return c

def key(c):
    a=canonical(c);a[22:26]=1 # analytically fitted, not independent genotype
    return hashlib.blake2b(a.astype('<f4').tobytes(),digest_size=16).digest()

def mutate(parent,rng,kind='mixed',scale=1.):
    c=parent.copy();family=int(c[7]);other=generate(family,rng)
    c[22:26]=1
    n=int(c[0]);i=int(rng.integers(n));p=net(c,i)
    if kind=='topology' or (kind=='mixed' and rng.random()<.22):
        # Architecture-level moves: replace or insert a tank, vary matrix,
        # routing, all-pass placement, line count. Preserve family semantics.
        choice=int(rng.integers(6))
        if family>=2 and choice==0:
            if n<8 and rng.random()<.65:net(c,n)[:]=net(other,0);c[0]=n+1
            elif n>(2 if family>=4 else 1):c[0]=n-1
        elif choice==1:
            ln=int(rng.choice([4,8,12,16,24,32]));old=int(p[0])
            if ln>old:
                q=net(other,0)
                for k in range(6):
                    default=(.04,.98,1.,1.,1.,1.)[k]
                    p[HEADER+k*LINES+old:HEADER+k*LINES+ln]=default
            p[0]=ln
        elif choice==2:p[1]=rng.integers(0,6);p[8:10]=rng.integers(0,5,2);p[10]=rng.integers(1,2**24)
        elif choice==3:c[1]=rng.integers(0,4);c[2]=rng.integers(0,7);c[28]=rng.integers(0,7)
        elif choice==4:c[8]=rng.integers(1,2**24);c[27]=rng.uniform(-.9,.9)
        else:c[11]=rng.choice([1,2,4,8])
    elif kind=='spectrum':
        j=int(rng.choice([4,5,6,7,11]));p[j]*=np.exp(rng.normal(0,.25*scale))
        if j==11 and p[j]==0:p[j]=rng.uniform(20,180)
    elif kind=='attack':
        j=int(rng.choice([3,4,5,12,26,27,29]));c[j]+=rng.normal(0,.12*scale)*max(abs(float(c[j])),.001)
        ln=int(p[0]);j=int(rng.integers(ln));p[HEADER+j]+=rng.normal(0,.003*scale)
    elif kind=='decay':
        j=int(rng.choice([2,3,4,5]));p[j]*=np.exp(rng.normal(0,.22*scale));c[13]+=rng.normal(0,.12*scale)
    elif kind=='local':
        # Integer delay moves at 96 kHz, plus small physical coefficient moves.
        ln=int(p[0]);j=int(rng.integers(ln))
        if rng.random()<.65:p[HEADER+j]+=int(rng.choice([-16,-4,-1,1,4,16]))/96000
        else:
            k=int(rng.choice([2,3,4,5,6,7]));p[k]*=np.exp(rng.normal(0,.035*scale))
    else:
        ln=int(p[0]);j=int(rng.integers(ln));p[HEADER+j]*=np.exp(rng.normal(0,.14*scale))
        p[2:8]*=np.exp(rng.normal(0,.13*scale,6))
        c[6]+=rng.normal(0,.06*scale);c[26]+=rng.normal(0,.06*scale)
        c[14]+=rng.normal(0,.12*scale);c[15]+=rng.normal(0,.1*scale);c[16]+=rng.normal(0,.05*scale)
        for k in range(2,6):
            ix=HEADER+k*LINES+int(rng.integers(ln));p[ix]*=np.exp(rng.normal(0,.16*scale))
    if family==6:
        ni=int(rng.integers(int(c[0])));q=net(c,ni);ln=int(q[0])
        j=HEADER+int(rng.integers(2,6))*LINES+int(rng.integers(ln))
        q[j]+=rng.normal(0,.13*scale)
        c[LEGACY_SIZE+ni*8+int(rng.integers(8))]+=rng.normal(0,.10*scale)
    if family==5 and rng.random()<.55:
        g=c[LEGACY_SIZE:];n=int(c[0]);i,j=rng.choice(n,2,replace=False)
        if kind=='topology':
            g[i*8+j]=rng.choice([0.,rng.uniform(-.8,.8)])
        elif rng.random()<.6:g[i*8+j]+=rng.normal(0,.09*scale)
        else:g[int(rng.choice([64,72]))+i]+=rng.normal(0,.15*scale)
        if n>int(parent[0]):
            g[64+n-1]=.4;g[72+n-1]=.4
    c[3]=np.clip(c[3],.00025,.06);c[4]=np.clip(c[4],0,1);c[5]=np.clip(c[5],.03,.92)
    c[6]=np.clip(c[6],-.95,.95);c[12]=np.clip(c[12],-.3,.85);c[13]=np.clip(c[13],.2,2)
    c[14]=np.clip(c[14],.2,2.5);c[15]=np.clip(c[15],-1,1);c[16]=np.clip(c[16],0,1)
    c[26]=np.clip(c[26],-.45,.65);c[27]=np.clip(c[27],-.9,.9);c[29]=np.clip(c[29],.03,.9)
    for i in range(int(c[0])):
        p=net(c,i);ln=int(p[0]);p[2:8]=np.clip(p[2:8],[.0001,.08,.15,.12,25,100],[3,12,3,2,1000,20000])
        p[11]=np.clip(p[11],0,250);p[HEADER:HEADER+ln]=np.clip(p[HEADER:HEADER+ln],.001,.15)
        p[HEADER+LINES:HEADER+LINES+ln]=np.clip(p[HEADER+LINES:HEADER+LINES+ln],.8,1)
        for k in range(2,6):p[HEADER+k*LINES:HEADER+k*LINES+ln]=np.clip(p[HEADER+k*LINES:HEADER+k*LINES+ln],-3 if family==6 else .1,3)
    return canonical(c)

def condition_score(m,stage):
    """Level-invariant phase plus absolute level & time/frequency structure.
    A zero/quiet response cannot improve the phase term by shrinking energy.
    """
    level=np.abs(np.clip(db(m[:,2]),-48,48))
    env=np.mean(np.abs(np.clip(db(m[:,4:19:2]),-48,48)),axis=1)
    band=np.mean(np.abs(np.clip(db(m[:,38:45]),-48,48)),axis=1)
    stereo=np.mean(np.abs(np.clip(db(m[:,23:27]),-48,48)),axis=1)
    # Phase error if both waveforms had unit energy, used only as a metric;
    # the actual output remains at its fixed fitted gain.
    corr=np.clip((1+m[:,2]**2-m[:,0]**2)/(2*np.maximum(m[:,2],1e-9)),-1,1)
    phase=np.sqrt(np.maximum(0,2-2*corr))
    w=(.18,.32,.48)[stage]
    structure=.28*level/6+.32*env/12+.30*band/12+.10*stereo/6
    return w*phase+(1-w)*structure+.18*level/6+.05*np.minimum(m[:,1],8)

def evaluate_cases(engine,c,cases,fit_only=False):
    # For native finalists n=1, the per-candidate native batch uses only one
    # core; distribute independent measured settings instead. For large
    # batches keep the existing per-candidate parallelism.
    jobs=max(1,min(len(cases),engine.threads//max(1,len(c))))
    if jobs==1:return [engine.evaluate(c,q,fit_only=fit_only) for q in cases]
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        return list(pool.map(lambda q:engine.evaluate(c,q,fit_only=fit_only),cases))

def assess(engine,candidates,cases,stage,fit=True):
    c=np.ascontiguousarray(candidates,np.float32).copy();n=len(c)
    if fit:
        # Ridge variable projection. Four output path weights are shared by all
        # training conditions. A positive regularizer towards level-matched
        # output prevents the optimizer from winning simply by muting the tank.
        c[:,22:26]=1
        dots=np.zeros((n,4));powers=np.zeros_like(dots);target=np.zeros(4)
        valid=np.ones(n,bool)
        # Full condition sharing at each stage; never include the holdout.
        for case,(m,v) in zip(cases,evaluate_cases(engine,c,cases,True)):
            valid&=v
            e=np.sum(case['target'].astype(np.float64)**2,axis=1)
            weight=1/max(float(e.sum()),1e-20)
            dots+=np.where(v[:,None],m[:,49:53],0)*weight
            powers+=np.where(v[:,None],m[:,53:57],0)*weight
            target+=e*weight
        # Constrained least squares: optimum real signed gain at matched
        # aggregate path energy (across all training settings). No arbitrary
        # per-condition normalization, no benefit from fading output.
        sign=np.where(dots<0,-1.,1.)
        gain=sign*np.sqrt(target[None,:]/np.maximum(powers,1.e-30))
        c[:,22:26]=np.clip(gain,-8,8).astype(np.float32)
    else:valid=np.ones(n,bool)
    metrics=[];scores=[]
    for m,v in evaluate_cases(engine,c,cases):
        valid&=v
        metrics.append(m);scores.append(condition_score(m,stage))
    vals=np.stack(scores);score=.8*np.mean(vals,axis=0)+.2*np.max(vals,axis=0)
    # Require meaningful output energy, even at the native phase-driven stage.
    levels=np.stack([m[:,2] for m in metrics])
    valid&=(np.min(levels,axis=0)>.08)&(np.max(levels,axis=0)<8.)
    # Prevent a quiet almost-null response from being a native finalist.
    base_ix=[i for i,x in enumerate(cases) if x['name'] in ('late_a','late_b')]
    if base_ix:valid&=(np.min(levels[base_ix],axis=0)>.50)&(np.max(levels[base_ix],axis=0)<2.)
    score=np.where(valid&np.isfinite(score),score,INVALID)
    return c,score,np.stack(metrics),valid

def seed_delays(c,priors,rng):
    if not priors:return c
    c=c.copy()
    for ni in range(int(c[0])):
        p=net(c,ni);n=int(p[0])
        for j in rng.choice(n,min(n,2),replace=False):
            lag=int(rng.choice(priors))
            p[HEADER+j]=np.clip((lag+rng.integers(-3,4))/96000,.001,.15)
    return canonical(c)

def to_graph(c):
    c=canonical(c);n=max(2,int(c[0]))
    if c[0]<2:net(c,1)[:]=net(c,0);net(c,1)[2]*=.2
    c[0]=n;c[7]=5;g=c[LEGACY_SIZE:];g[:]=0
    g[64:64+n]=1;g[72:72+n]=1
    return canonical(c)

def differential(parent,a,b,rng):
    """Continuous differential-evolution move on compatible layouts only."""
    if any(int(x[0])!=int(parent[0]) or int(x[7])!=int(parent[7]) for x in (a,b)):return None
    c=parent.copy();ids=[3,4,5,6,12,13,14,15,16,26,27,29]
    for i in range(int(c[0])):
        p=net(c,i)
        if int(net(a,i)[0])!=int(p[0]) or int(net(b,i)[0])!=int(p[0]):return None
        off=GLOBAL+i*STRIDE;ids+=list(range(off+2,off+8))
        ids+=list(range(off+HEADER,off+HEADER+int(p[0])))
    if int(c[7]) in (5,6):ids+=list(range(LEGACY_SIZE,SIZE))
    ids=np.array(ids);ids=ids[rng.random(len(ids))<.35]
    if not len(ids):return None
    c[ids]+=rng.uniform(.3,.8)*(a[ids]-b[ids])
    c[3:7]=np.clip(c[3:7],[.00025,0,.03,-.95],[.06,1,.92,.95])
    c[12:17]=np.clip(c[12:17],[-.3,.2,.2,-1,0],[.85,2,2.5,1,1])
    c[26:30]=np.clip(c[26:30],[-.45,-.9,0,.03],[.65,.9,6,.9])
    for i in range(int(c[0])):
        p=net(c,i);p[2:8]=np.clip(p[2:8],[.0001,.08,.15,.12,25,100],[3,12,3,2,1000,20000])
        p[HEADER:HEADER+int(p[0])]=np.clip(p[HEADER:HEADER+int(p[0])],.001,.15)
    return canonical(c)

def graph_output_fit(engine,c,cases):
    """Variable projection of graph output weights (no waveform export).

    A graph's output weights do not feed back into its tanks. The fixed VLF
    offset is subtracted to expose the linear basis. Fit one vector of weights
    from both training repeat captures, then rank it on all conditions.
    """
    if int(c[7])!=5:return None
    n=int(c[0]);base=c.copy();base[LEGACY_SIZE+72:LEGACY_SIZE+80]=0
    # Direct native evaluation deliberately bypasses canonical() so zero output
    # weights are allowed when constructing the linear basis.
    cond=next((x for x in cases if x['name']=='late_a'),None)
    other=next((x for x in cases if x['name']=='late_b'),None)
    if cond is None or other is None:return None
    t=cond['target'];rate=cond['fs'];controls=cond['controls']
    if controls!=other['controls'] or t.shape!=other['target'].shape:return None
    size=t.shape[1]
    try:
        fixed=engine.impulse(base,rate,size,controls).astype(np.float64)
        cols=[]
        for i in range(n):
            q=base.copy();q[LEGACY_SIZE+72+i]=1
            cols.append((engine.impulse(q,rate,size,controls)-fixed).reshape(-1))
        A=np.column_stack(cols)
        y=((t.astype(np.float64)+other['target'])*.5-fixed).reshape(-1)
        G=A.T@A;ridge=max(float(np.trace(G))/n*1e-3,1e-20)
        prior=c[LEGACY_SIZE+72:LEGACY_SIZE+72+n].astype(np.float64)
        w=np.linalg.solve(G+ridge*np.eye(n),A.T@y+ridge*prior)
        result=c.copy();result[LEGACY_SIZE+72:LEGACY_SIZE+72+n]=np.clip(w,-2,2)
        return canonical(result)
    except (RuntimeError,np.linalg.LinAlgError):return None

def coordinate_pair(c,rng):
    """Rank two symmetric native-rate coordinate moves as ordinary candidates.
    Neither trial escapes the normal DB accounting or full training score."""
    ni=int(rng.integers(int(c[0])));off=GLOBAL+ni*STRIDE
    params=[(3,.00025,.06),(5,.03,.92),(12,-.3,.85),(14,.2,2.5),
            (26,-.45,.65),(27,-.9,.9),(29,.03,.9),
            (off+3,.08,12),(off+4,.15,3),(off+5,.12,2),
            (off+6,25,1000),(off+7,100,20000)]
    if int(c[7])==5:
        params += [(LEGACY_SIZE+72+i,-2,2) for i in range(int(c[0]))]
    i,lo,hi=params[int(rng.integers(len(params)))]
    center=float(c[i]);h=max(abs(center)*.035,(hi-lo)*.003)
    out=[]
    for sign in (-1,1):
        q=c.copy();q[i]=np.clip(center+sign*h,lo,hi);out.append(canonical(q))
    return out


def lattice_readout_fit(engine,c,cases,rng):
    """Fit signed C readout for one bank by native-rate ridge regression.
    All columns are generated by the recurrent network, never measured taps.
    """
    if int(c[7])!=6:return None
    ni=int(rng.integers(int(c[0])));p=net(c,ni);ln=int(p[0])
    cond=next((x for x in cases if x['name']=='late_a'),None)
    other=next((x for x in cases if x['name']=='late_b'),None)
    if cond is None or other is None or cond['target'].shape!=other['target'].shape:return None
    fs=cond['fs'];controls=cond['controls'];length=min(cond['target'].shape[1],int(fs*.20))
    ids=list(rng.choice(ln,min(6,ln),replace=False));dest=int(rng.integers(2))
    offset=GLOBAL+ni*STRIDE+HEADER+(4+dest)*LINES
    base=c.copy();base[offset+np.array(ids)]=0
    try:
        # Target/prediction sampled only for the fit; normal 96k assessment
        # independently recomputes full metrics and fixed gains.
        fixed=engine.impulse(base,fs,length,controls)[dest::2,::3].astype(np.float64)
        y=(((cond['target'][dest::2,:length:3].astype(np.float64)+other['target'][dest::2,:length:3])*.5)-fixed).reshape(-1)
        cols=[]
        for i in ids:
            q=base.copy();q[offset+i]=1
            cols.append((engine.impulse(q,fs,length,controls)[dest::2,::3]-fixed).reshape(-1))
        A=np.column_stack(cols);G=A.T@A;prior=c[offset+np.array(ids)].astype(np.float64)
        ridge=max(float(np.trace(G))/len(ids)*.15,1e-20)
        w=np.linalg.solve(G+ridge*np.eye(len(ids)),A.T@y+ridge*prior)
        out=c.copy();out[offset+np.array(ids)]=np.clip(w,-3,3)
        return canonical(out)
    except (RuntimeError,np.linalg.LinAlgError):return None

def directed_proposals(c,rng):
    """Paired coordinate probes targeted at the filter/decay mismatch."""
    out=[]
    for ni in range(int(c[0])):
        off=GLOBAL+ni*STRIDE
        for ix,lo,hi in [(off+3,.08,12),(off+4,.15,3),(off+5,.12,2),(off+6,25,1000),(off+7,100,20000)]:
            for f in (.72,1.38):
                q=c.copy();q[ix]=np.clip(q[ix]*f,lo,hi);out.append(canonical(q))
    rng.shuffle(out)
    return out


def seed_decay(c,ident,rng):
    """Measured decay laws constrain seed ranges, not known preset controls."""
    d=ident.get('decay_priors',{}).get('late_a')
    if not d or any(v is None or v<=0 for v in d):return c
    c=c.copy();low,mid,high=d
    for i in range(int(c[0])):
        p=net(c,i)
        p[3]=np.clip(mid*rng.uniform(.7,1.5),.08,12)
        p[4]=np.clip(low/mid*rng.uniform(.8,1.25),.15,3)
        p[5]=np.clip(high/mid*rng.uniform(.8,1.25),.12,2)
    vlf=ident.get('vlf_identification',{}).get('median_energy_hz')
    if vlf and 15<vlf<250:net(c,0)[11]=np.clip(vlf*rng.uniform(.7,1.5),15,250)
    return canonical(c)
