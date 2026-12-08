"""Compact model hypotheses from the training recordings only.

Recurrence lags describe predictive dependencies, not proved hardware delays.
No samples of the measured impulse are retained or used by the DSP.
"""
import numpy as np
from scipy.signal import correlate,find_peaks,butter,sosfilt
from scipy.ndimage import median_filter

def lag_peaks(h,fs=96000,max_lag=.15):
    h=np.asarray(h,dtype=np.float64)
    # Ignore attack, use early/middle decay with a fixed time window.
    x=h[:,int(.08*fs):min(h.shape[1],int(.8*fs))]
    if x.shape[1]<64:return []
    L=min(int(fs*max_lag),x.shape[1]//3)
    if L<10:return []
    maps=[]
    for p in x:
        ac=correlate(p,p,method='fft')[len(p)-1:len(p)+L]
        maps.append(ac/max(ac[0],1e-30))
    strength=np.mean(np.abs(maps),axis=0)
    peaks,_=find_peaks(strength,distance=max(2,int(.00035*fs)))
    peaks=peaks[peaks>=int(.0015*fs)]
    return [(int(k),float(strength[k])) for k in sorted(peaks,key=lambda k:strength[k],reverse=True)[:24]]

def identify(native):
    cases={x['name']:x for x in native}
    if 'late_a' not in cases or 'late_b' not in cases:return {'lag_priors':[]}
    a=cases['late_a']['target'];b=cases['late_b']['target'];fs=96000
    report={}
    for name,c in cases.items():
        peaks=lag_peaks(c['target'],fs)
        report[name]={'controls':list(c['controls']),'peaks':[{'samples':k,'strength':v} for k,v in peaks[:12]]}
    pa=lag_peaks(a);pb=lag_peaks(b)
    stable=[(k,(v+max((w for j,w in pb if abs(j-k)<=2),default=0))/2) for k,v in pa if any(abs(j-k)<=2 for j,w in pb)]
    # Shared sparse scalar recurrence on 4 paths. Select the next lag against
    # the residual, then refit all coefficients jointly on A; evaluate B.
    lags=sorted({k for k,v in pa+pb}|{3707,3822,7414,7644})
    L=max(lags,default=1);stop=min(a.shape[1],int(.9*fs))
    chosen=[];scores=[]
    if stop>L+32:
        ix=np.arange(max(L,int(.15*fs)),stop,7)
        def regression(h):
            y=h[:,ix].reshape(-1).astype(np.float64)
            x=np.column_stack([h[:,ix-k].reshape(-1) for k in lags]).astype(np.float64)
            return x,y
        X,y=regression(a);V,z=regression(b)
        residual=y.copy()
        norms=np.linalg.norm(X,axis=0);reg=1e-3*np.mean(norms**2)
        for _ in range(min(12,len(lags))):
            dots=np.abs(X.T@residual)/np.maximum(norms,1e-20);dots[chosen]=-1
            j=int(np.argmax(dots));chosen.append(j)
            q=X[:,chosen];coef=np.linalg.solve(q.T@q+reg*np.eye(len(chosen)),q.T@y)
            residual=y-q@coef;err=z-V[:,chosen]@coef
            scores.append({'lags':[lags[i] for i in chosen],'coefficients':coef.tolist(),
                'relative_rms_a_db':float(20*np.log10(max(np.linalg.norm(residual)/max(np.linalg.norm(y),1e-20),1e-12))),
                'relative_rms_b_db':float(20*np.log10(max(np.linalg.norm(err)/max(np.linalg.norm(z),1e-20),1e-12)))})
    priors=sorted({k for k,v in stable}|{lags[i] for i in chosen}|{3707,3822})
    # Fit shared cross-output recurrence using both input probes as
    # independent realizations of a common 2x2 delayed linear operator.
    cross=[]
    plags=sorted(set([3707,3822]+[lags[i] for i in chosen[:6]]))
    if stop>max(plags)+32:
        ix=np.arange(max(max(plags),int(.15*fs)),stop,7)
        def xy(h):
            v=h.reshape(2,2,-1)
            Y=v[:,:,ix].transpose(0,2,1).reshape(-1,2)
            X=np.concatenate([v[:,:,ix-k].transpose(0,2,1).reshape(-1,2) for k in plags],axis=1)
            return X.astype(float),Y.astype(float)
        X,Y=xy(a);V,Z=xy(b);G=X.T@X;ridge=max(float(np.trace(G))/len(G)*.01,1e-20)
        M=np.linalg.solve(G+ridge*np.eye(len(G)),X.T@Y)
        cross={'lags':plags,'matrices':M.reshape(-1,2,2).transpose(0,2,1).tolist(),
               'repeat_b_relative_db':float(20*np.log10(max(np.linalg.norm(Z-V@M)/max(np.linalg.norm(Z),1e-30),1e-12)))}
    vlf={}
    if 'vlf_9' in cases and 'vlf_18' in cases:
        data=[a,b,cases['vlf_9']['target'],cases['vlf_18']['target']]
        n=min(x.shape[1] for x in data);Y=np.stack([x[:,:n] for x in data]).astype(float)
        X=np.array([[1.,1.],[1.,1.],[1.,10**(-9/20)],[1.,10**(-18/20)]])
        parts=(np.linalg.pinv(X)@Y.reshape(4,-1)).reshape(2,4,n)
        error=Y.reshape(4,-1)-X@parts.reshape(2,-1)
        vlf={'mix_residual_db':float(20*np.log10(max(np.linalg.norm(error)/max(np.linalg.norm(Y),1e-30),1e-12))),
             'vlf_to_late_db':float(20*np.log10(max(np.linalg.norm(parts[1])/max(np.linalg.norm(parts[0]),1e-30),1e-12)))}
        spec=np.sum(abs(np.fft.rfft(parts[1],axis=-1))**2,axis=0)
        freq=np.fft.rfftfreq(n,1/fs);vlf['median_energy_hz']=float(freq[min(len(freq)-1,np.searchsorted(np.cumsum(spec),.5*spec.sum()))])
    decay={}
    for name in ('rt_02','rt_05','late_a','rt_8'):
        if name not in cases:continue
        h=cases[name]['target'];values=[]
        for lo,hi in ((35,150),(250,2000),(4000,12000)):
            f=sosfilt(butter(2,[lo,hi],fs=fs,btype='bandpass',output='sos'),h,axis=-1)
            e=np.cumsum(np.sum(f*f,axis=0)[::-1])[::-1];curve=10*np.log10(np.maximum(e/max(e[0],1e-30),1e-30))
            mask=(curve<=-5)&(curve>=-25)
            sl=np.polyfit(np.flatnonzero(mask)/fs,curve[mask],1)[0] if mask.sum()>100 else 0
            values.append(float(-60/sl) if sl<0 else None)
        decay[name]=values
    return {'rate':fs,'lag_priors':priors,'cross_recurrence':cross,'vlf_identification':vlf,'decay_priors':decay,'shared_recurrence_steps':scores,'stable_repeat_peaks':stable,
            'conditions':report,'note':'Predictive lag hypotheses only; no impulse coefficients exported to the audio engine.'}

def spectral_signature(h,fs):
    # Only relative narrowband structure; use 170ms windows at 96 kHz and
    # ignore the first 100ms. Aggregate each True Stereo path independently.
    n=min(16384,h.shape[-1]//2)
    if n<512:return None
    starts=list(range(int(.10*fs),h.shape[-1]-n+1,max(n//2,1)))
    if not starts:starts=[max(0,h.shape[-1]-n)]
    # Limit cost on long responses, favour the audible first 1.5 seconds.
    starts=[s for s in starts if s<=int(1.5*fs)][:16]
    w=np.hanning(n);z=np.stack([np.abs(np.fft.rfft(h[:,s:s+n]*w,axis=-1))**2 for s in starts])
    f=np.fft.rfftfreq(n,1/fs);sel=(f>=4000)&(f<=min(16000,fs*.46))
    if not np.any(sel):return None
    db=10*np.log10(np.maximum(z,1e-30))
    width=max(5,int(200/(fs/n))|1)
    local=db-median_filter(db,size=(1,1,width))
    # Ignore bins below a local -65dB energy floor relative to each frame's HF
    # maximum, which could otherwise reward fitting quantization noise.
    mask=db[:,:,sel]>np.max(db[:,:,sel],axis=-1,keepdims=True)-65
    r=local[:,:,sel][mask]
    if len(r)==0:return None
    return np.array([np.std(r),np.percentile(r,95),np.percentile(r,99),np.mean(r>12)],float)

def spectral_loss(pred,target,fs):
    a=spectral_signature(pred,fs);b=spectral_signature(target,fs)
    if a is None or b is None:return 0.,None
    d=a-b
    # penalize excess narrow peaks primarily; retain modest penalty for
    # excessively flat responses relative to the measured reference.
    penalty=float(np.mean(np.maximum(d[:3],0)/8)+.25*np.mean(np.abs(d[:3])/8)+2*max(d[3],0))
    return penalty,{'candidate':a.tolist(),'reference':b.tolist(),'penalty':penalty}
