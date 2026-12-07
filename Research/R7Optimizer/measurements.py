"""Load the original 96 kHz measurement protocol. Audio stays local."""
from __future__ import annotations
import hashlib, io, zipfile, warnings
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

FS = 96000
# These are fixed measurement labels, not optimized preset values.
BASE_CONTROLS = (2., 12., 5., 5., 0.)
SPECS = [
    ('rt_02','4 RT 0.2.wav',(.2,12,5,5,0),'main'),
    ('rt_05','4 RT 0.5.wav',(.5,12,5,5,0),'main'),
    ('late_a','3.2 Late Base.wav',BASE_CONTROLS,'main'),
    ('late_b','3.3 Late Base.wav',BASE_CONTROLS,'main'),
    ('rt_8','4 RT 8.wav',(8,12,5,5,0),'long'),
    ('size_1','126 RT3 DD1 Size 1.wav',(3,1,1,1,0),'short'),
    ('size_6','127 RT3 DD1 Size 6.wav',(3,6,1,1,0),'short'),
    ('size_12','128 RT3 DD1 Size 12.wav',(3,12,1,1,0),'short'),
    ('size_18','129 RT3 DD1 Size 18.wav',(3,18,1,1,0),'short'),
    ('size_24','130 RT3 DD1 Size 24.wav',(3,24,1,1,0),'short'),
    ('dd_19_s1','135 RT2 DD 19 S1.wav',(2,1,1,9,0),'short'),
    ('dd_91_s1','136 RT2 DD 91 S1.wav',(2,1,9,1,0),'short'),
    ('dd_99_s1','137 RT2 DD 99 S1.wav',(2,1,9,9,0),'short'),
    ('dd_19_s24','138 RT2 DD19 S24.wav',(2,24,1,9,0),'short'),
    ('dd_91_s24','139 RT2 DD 91 S24.wav',(2,24,9,1,0),'short'),
    ('dd_99_s24','140 RT2 DD 99 S24.wav',(2,24,9,9,0),'short'),
    ('dd_19_s12','141 RT2 S12 DD19.wav',(2,12,1,9,0),'short'),
    ('dd_91_s12','142 RT2 S12 DD91.wav',(2,12,9,1,0),'short'),
    ('vlf_9','64 VLF cut -9.wav',(2,12,5,5,-9),'main'),
    ('vlf_18','65 VLF cut -18.wav',(2,12,5,5,-18),'main'),
]
HOLDOUT=('holdout','3.1 Late Base.wav',BASE_CONTROLS,'main')
SIGNALS={'main':'Test Signal Main.wav','short':'Test Signal Dop.wav','long':'Test Signal 8.wav'}
POSITIONS={'main':(0,5,10,15),'short':(0,5,10,15),'long':(0,39.5,74,108.5)}
SOURCE_ONSET=105133
EXPECTED_SHIFT=-6211  # recording sample index minus original sample index

def db(x):
    return float(20*np.log10(max(float(x),1e-30)))

def rms(a):
    return float(np.sqrt(np.mean(np.square(a,dtype=np.float64))))

def stats(a,b):
    if a.shape!=b.shape or a.size==0 or not np.isfinite(a).all(): raise ValueError('Invalid comparison')
    e=a-b; ar=rms(a); br=rms(b)
    return dict(peak_dbfs=db(np.max(abs(e))),rms_dbfs=db(rms(e)),
                relative_rms_db=db(rms(e)/max(br,1e-30)),target_peak_dbfs=db(np.max(abs(b))),
                target_rms_dbfs=db(br),level_delta_db=db(ar/max(br,1e-30)),
                correlation=float(np.sum(a*b,dtype=np.float64)/max(float(np.linalg.norm(a)*np.linalg.norm(b)),1e-30)))

class Archive:
    def __init__(self, root):
        self.root=Path(root).resolve(); self.files={};self.members={}
        if not self.root.is_dir():raise ValueError(f'Folder does not exist: {root}')
        for p in sorted(self.root.rglob('*')):
            if not p.is_file():continue
            if p.suffix.lower()=='.wav' and not p.name.startswith('._'):
                self.files.setdefault(p.name.casefold(),p)
            elif p.suffix.lower()=='.zip':
                with zipfile.ZipFile(p) as z:
                    for m in z.namelist():
                        name=Path(m).name
                        if name.lower().endswith('.wav') and not name.startswith('._'):
                            self.members.setdefault(name.casefold(),(p,m))
    def has(self,name):return name.casefold() in self.files or name.casefold() in self.members
    def source(self,name):
        key=name.casefold()
        if key in self.files:return self.files[key].read_bytes()
        if key in self.members:
            p,m=self.members[key]
            with zipfile.ZipFile(p) as z:return z.read(m)
        raise FileNotFoundError(name)
    def read(self,name):
        raw=self.source(name)
        sha=hashlib.sha256(raw).hexdigest()
        with warnings.catch_warnings():
            warnings.simplefilter('ignore',wavfile.WavFileWarning)
            sr,x=wavfile.read(io.BytesIO(raw))
        if sr!=FS or x.ndim!=2 or x.shape[1]!=2:raise ValueError(f'{name}: expected 96 kHz stereo, got {sr}, {x.shape}')
        if x.dtype.kind=='i':
            x=x.astype(np.float32)/float(2**(x.dtype.itemsize*8-1))
        elif x.dtype.kind=='f':x=x.astype(np.float32)
        else:raise ValueError(f'{name}: unsupported sample encoding {x.dtype}')
        if not np.isfinite(x).all() or np.max(abs(x))>1.001:raise ValueError(f'{name}: invalid full-scale values')
        return np.ascontiguousarray(x),sha

def derive_target(x, positions, amps, shift, seconds):
    n=round(seconds*FS)
    # Four independent experimental input vectors (L, R, M, S). Use the
    # simultaneous LS estimate of the two transfer columns, not a single
    # simultaneous render that loses the distinction between sources.
    starts=np.array(positions)+shift
    if np.min(starts)<0 or np.max(starts)+n>len(x):raise ValueError('Incomplete capture')
    takes=np.stack([x[s:s+n].T for s in starts])
    inverse=np.linalg.pinv(amps.astype(np.float64))
    h=np.einsum('ij,jkn->ikn',inverse,takes).reshape(4,n).astype(np.float32)
    recon=np.einsum('ji,ikn->jkn',amps,h.reshape(2,2,n))
    consistency=rms(recon-takes)/max(rms(takes),1e-30)
    if rms(h)<1e-8 or not np.isfinite(h).all():raise ValueError('Silent or invalid target')
    return np.ascontiguousarray(h),float(consistency)

class Dataset:
    def __init__(self,root,say=print,allow_partial=False):
        self.archive=Archive(root);self.native=[];self.hashes={};self.probes={};self.report={}
        missing=[f for f in [*SIGNALS.values(),'1 loopback.wav',*[s[1] for s in SPECS],HOLDOUT[1]] if not self.archive.has(f)]
        mandatory=[*SIGNALS.values(),'1 loopback.wav',*[s[1] for s in SPECS[:5]],HOLDOUT[1]]
        if any(not self.archive.has(f) for f in mandatory) or (missing and not allow_partial):
            raise FileNotFoundError('Missing recordings:\n'+'\n'.join(missing))
        # Protocol integrity: verify exact L/R/M/S input vectors and all
        # probe positions from the actual dry WAVs.
        for key,name in SIGNALS.items():
            x,sha=self.archive.read(name);self.hashes[name]=sha
            ix=np.array([SOURCE_ONSET+round(s*FS) for s in POSITIONS[key]])
            if np.max(ix)+8>=len(x):raise ValueError(f'{name}: incomplete probes')
            amps=x[ix].copy()
            expected=np.array([[1,0],[0,1],[1,1],[1,-1]],np.float32)
            amp=float(amps[0,0])
            if amp<.1 or np.max(abs(amps-amp*expected))>1e-5:
                raise ValueError(f'{name}: unexpected excitation at fixed protocol timestamps')
            for j in ix:
                if np.max(abs(np.concatenate((x[j-8:j],x[j+1:j+9]))))>1e-4:
                    raise ValueError(f'{name}: probe is not an isolated one-sample click')
            self.probes[key]=(ix,amps)
        loop,sha=self.archive.read('1 loopback.wav');self.hashes['1 loopback.wav']=sha
        ix,amps=self.probes['main']
        shifts=[]
        for j,vec in zip(ix,amps):
            ch=int(np.argmax(abs(vec)));lo=j-12000;hi=j+12000
            pos=lo+int(np.argmax(abs(loop[lo:hi,ch])))
            shifts.append(pos-int(j))
            if abs(float(loop[pos,ch])/float(vec[ch])-1.)>.05:raise ValueError('Loopback gain differs by more than 5%')
        if len(set(shifts))!=1 or shifts[0]!=EXPECTED_SHIFT:
            raise ValueError(f'Loopback mismatch: {shifts}; expected {EXPECTED_SHIFT}. Check measurement set.')
        self.shift=int(shifts[0]);self.report['fixed_shift_samples']=self.shift
        self.report['captures']={}
        for label,name,controls,key in SPECS:
            if not self.archive.has(name):continue
            say(f'Load {label}...')
            x,sha=self.archive.read(name);self.hashes[name]=sha
            # At RT 8 use a longer decay window. Other probes are spaced 5 s.
            duration=8.5 if key=='long' else 2.1
            h,consistency=derive_target(x,*self.probes[key],self.shift,duration)
            if consistency>.65:
                raise ValueError(f'{name}: incompatible L/R/M/S responses, consistency={consistency:.3f}')
            self.report['captures'][label]={'target_peak_dbfs':db(np.max(abs(h))),
                'target_rms_dbfs':db(rms(h)),'probe_consistency_rms_ratio':consistency,'controls':list(controls)}
            self.native.append(dict(name=label,target=h,controls=controls))
        # Holdout is intentionally not decoded or used for scores/preflight.
        a=self.native[2]['target'];b=self.native[3]['target']
        self.report['training_repeatability']=stats(a,b)
        if self.report['training_repeatability']['relative_rms_db']>-6:
            raise ValueError('Late Base 3.2/3.3 are not sufficiently consistent; incorrect files or alignment')
        self.report['missing_optional']=missing
        self.report['training_files_sha256']=self.hashes
        self.fingerprint=hashlib.sha256(repr(sorted(self.hashes.items())).encode()).hexdigest()
        self._training_audio=None

    def training_audio(self):
        if self._training_audio is None:
            dry,sha=self.archive.read(SIGNALS['main'])
            if sha!=self.hashes[SIGNALS['main']]:raise ValueError('Dry audio changed during search')
            a,sha=self.archive.read(SPECS[2][1])
            if sha!=self.hashes[SPECS[2][1]]:raise ValueError('Training capture A changed during search')
            b,sha=self.archive.read(SPECS[3][1])
            if sha!=self.hashes[SPECS[3][1]]:raise ValueError('Training capture B changed during search')
            # Full dry signal is rendered from sample zero; score the original
            # clicks, sweep and excerpts individually with fixed compensation.
            start=max(0,-self.shift);stop=min(len(dry),len(a)-self.shift,len(b)-self.shift)
            refs=[a[start+self.shift:stop+self.shift],b[start+self.shift:stop+self.shift]]
            self._training_audio=(dry,start,stop,refs)
        return self._training_audio

    def cases(self,stage):
        if stage==0: fs,seconds,items=48000,.18,self.native[:5]
        elif stage==1:
            fs,seconds=96000,.48
            items=[d for i,d in enumerate(self.native) if i<5 or d['name'] in ('size_1','size_24','vlf_9','vlf_18')]
        else:fs,seconds,items=96000,None,self.native
        out=[]
        for d in items:
            t=d['target'] if seconds is None else d['target'][:,:round(seconds*FS)]
            if fs!=FS:
                # A unit-sample impulse is discrete, not a continuous sinusoid.
                # Preserve discrete transfer-function gain when decimating.
                factor=FS//fs
                t=resample_poly(t,1,factor,axis=-1)*factor
            out.append(dict(d,target=np.ascontiguousarray(t,np.float32),fs=fs))
        return out

    def holdout(self):
        _,name,controls,key=HOLDOUT
        x,sha=self.archive.read(name)
        h,consistency=derive_target(x,*self.probes[key],self.shift,2.1)
        return dict(name='holdout',target=h,controls=controls,fs=FS,sha256=sha,consistency=consistency)

    def original(self,holdout=False):
        dry,_=self.archive.read(SIGNALS['main'])
        name=HOLDOUT[1] if holdout else SPECS[2][1]
        wet,sha=self.archive.read(name)
        # Leave both signals at their recorded level. Crop only the region
        # for which the fixed loopback alignment has valid samples.
        start=max(0,-self.shift);stop=min(len(dry),len(wet)-self.shift)
        return dry,start,stop,wet,sha
