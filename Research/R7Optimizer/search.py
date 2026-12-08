"""Autonomous resumable architecture search. All persistent data is numeric."""
from __future__ import annotations
from concurrent.futures import ThreadPoolExecutor
import argparse,contextlib,ctypes,hashlib,json,os,sqlite3,sys,time,traceback,shutil
from pathlib import Path
import numpy as np
from engine import Engine,FAMILIES,QUOTAS,SIZE,INVALID,generate,mutate,net,key,assess,canonical,LEGACY_SIZE,ABI,seed_delays,to_graph,differential,graph_output_fit,coordinate_pair
from measurements import Dataset,db,stats,rms,FS,BASE_CONTROLS
from scipy.signal import butter,sosfilt,resample_poly

from identify import identify,spectral_signature,spectral_loss
VERSION='2.1.0'
SCHEMA=2
TOP=(48,24,8)
NF=len(FAMILIES)
STRATEGIES=('topology','attack','spectrum','decay','mixed','local')

def say(s): print(s,flush=True)
def event(d): say('@'+json.dumps(d,ensure_ascii=True,allow_nan=False))
def atomic_json(path,value):
    path=Path(path);tmp=path.with_suffix(path.suffix+'.tmp')
    with tmp.open('w',encoding='utf-8') as out:
        json.dump(value,out,indent=2,ensure_ascii=False,allow_nan=False);out.write('\n');out.flush();os.fsync(out.fileno())
    os.replace(tmp,path)

def signature():
    # Changes to scoring, generator or native DSP invalidate old checkpoints.
    root=Path(__file__).resolve().parent;h=hashlib.sha256()
    for f in ('search.py','engine.py','measurements.py','identify.py'):
        if (root/f).is_file():h.update((root/f).read_bytes())
    return h.hexdigest()

class ProjectLock:
    def __init__(self,folder):self.path=folder/'optimizer.lock'
    def __enter__(self):
        self.f=self.path.open('a+b')
        self.f.seek(0);self.f.write(b'0');self.f.flush();self.f.seek(0)
        try:
            if os.name=='nt':
                import msvcrt
                msvcrt.locking(self.f.fileno(),msvcrt.LK_NBLCK,1)
            else:
                import fcntl
                fcntl.flock(self.f,fcntl.LOCK_EX|fcntl.LOCK_NB)
        except OSError:
            self.f.close();raise RuntimeError('This project is already running.')
        return self
    def __exit__(self,*exc):
        self.f.close()

class Job:
    def __init__(self,folder,engine,dataset,batch,seed,initial_budget,*,init=True):
        self.folder=Path(folder);self.engine=engine;self.dataset=dataset;self.batch=batch;self.seed=seed
        self.folder.mkdir(parents=True,exist_ok=True)
        if init and not (self.folder/'search.sqlite3').exists():
            upgrade_v20(self.folder,dataset.fingerprint,seed,initial_budget,engine.digest,signature(),batch)
        self.db=sqlite3.connect(self.folder/'search.sqlite3',timeout=10)
        self.db.execute('PRAGMA journal_mode=WAL');self.db.execute('PRAGMA synchronous=FULL')
        self.db.executescript('''
        CREATE TABLE IF NOT EXISTS meta(k TEXT PRIMARY KEY,v TEXT NOT NULL);
        CREATE TABLE IF NOT EXISTS seen(stage INTEGER,k BLOB,family INTEGER,valid INTEGER,PRIMARY KEY(stage,k)) WITHOUT ROWID;
        CREATE TABLE IF NOT EXISTS elite(stage INTEGER,family INTEGER,k BLOB,score REAL,c BLOB,metrics TEXT,PRIMARY KEY(stage,k)) WITHOUT ROWID;
        CREATE INDEX IF NOT EXISTS elite_rank ON elite(stage,family,score);
        CREATE TABLE IF NOT EXISTS history(id INTEGER PRIMARY KEY,time REAL,stage INTEGER,family INTEGER,n INTEGER,valid INTEGER,best REAL,strategy TEXT);
        ''')
        self.quota=[initial_budget*q//1000 for q in QUOTAS];self.quota[-1]+=initial_budget-sum(self.quota)
        self.identity=dict(schema=SCHEMA,version=VERSION,dll=engine.digest,code=signature(),dataset=dataset.fingerprint,seed=seed,
                           batch=batch,initial_budget=initial_budget,quota=self.quota)
        existing=self.db.execute("SELECT v FROM meta WHERE k='identity'").fetchone()
        if existing:
            if json.loads(existing[0])!=self.identity:
                self.db.close()
                raise ValueError('Checkpoint incompatible with this dataset, build or immutable search settings. Select a new project directory or restore the original settings.')
        elif not init:
            self.db.close()
            raise FileNotFoundError('No completed project checkpoint')
        else:
            with self.db:
                self.put('identity',self.identity);self.put('state',dict(sequence=0,initial=[0]*NF,cycle=0,last_refine=0,
                    stagnation=[0]*NF,old_best=[None]*NF,phase='random',round=0,invalid_streak=0,counts=[[0]*NF for _ in range(3)],valid_counts=[[0]*NF for _ in range(3)]))
        self.state=self.get('state')
        if 'screened' not in self.state:
            self.state['screened']=list(self.state['counts'][0])
            self.state['last_refine']=self.screen_count()
            with self.db:self.put('state',self.state)
        if self.db.execute('PRAGMA quick_check').fetchone()[0]!='ok':
            self.db.close();raise RuntimeError('SQLite integrity check failed; restore a healthy checkpoint')
        self.cases={i:dataset.cases(i) for i in range(3)}
        self.screen_cases=[dict(q,target=np.ascontiguousarray(resample_poly(q['target'][:,:int(.12*q['fs'])],1,int(q['fs']//16000),axis=-1)*(q['fs']//16000),np.float32),fs=16000)
            for q in self.cases[0] if q['name'] in ('late_a','rt_02','rt_8')]
        if not self.screen_cases:raise ValueError('No screen conditions')
        atomic_json(self.folder/'data-report.json',dataset.report)
        self.started=time.monotonic();self.started_count=self.screen_count()
        self.identification=identify(getattr(dataset,'native',[]))
        atomic_json(self.folder/'identification.json',self.identification)
        self.priors=self.identification['lag_priors']
        self.legacy=self.load_legacy()
        self.spectral_ref={}
        for stage in (1,2):
            case=next((d for d in self.cases[stage] if d['name']=='late_a'),None)
            if case:self.spectral_ref[stage]=spectral_signature(case['target'],case['fs'])

    def load_legacy(self):
        old=self.folder.parent/'search.sqlite3'
        if not old.is_file():return {}
        conn=sqlite3.connect(old.resolve().as_uri()+'?mode=ro',uri=True)
        try:
            identity=json.loads(conn.execute("SELECT v FROM meta WHERE k='identity'").fetchone()[0])
            if identity.get('version')!='1.0.0':return {}
            if identity.get('dataset')!=self.dataset.fingerprint:
                say('Legacy data fingerprint differs; no candidates imported.')
                return {}
            out={i:[] for i in range(NF)};seen=set()
            for family in range(NF-1):
                for (raw,) in conn.execute('SELECT c FROM elite WHERE family=? ORDER BY stage DESC,score LIMIT 12',(family,)):
                    v=np.frombuffer(raw,dtype='<f4')
                    if len(v)!=LEGACY_SIZE:continue
                    c=np.zeros(SIZE,np.float32);c[:LEGACY_SIZE]=v;c=canonical(c);k=key(c)
                    if k in seen:continue
                    seen.add(k);out[family].append(c)
                    if family>=2 and len(out[5])<16:out[5].append(to_graph(c))
            say(f'Imported {sum(map(len,out.values()))} seed architectures from 1.0; all will be re-scored.')
            atomic_json(self.folder/'legacy-import.json',{'version':'1.0.0','seed_counts':[len(out[i]) for i in range(NF)],'old_scores_used':False})
            return out
        finally:conn.close()
    def get(self,k):return json.loads(self.db.execute('SELECT v FROM meta WHERE k=?',(k,)).fetchone()[0])
    def put(self,k,v):self.db.execute('INSERT OR REPLACE INTO meta VALUES(?,?)',(k,json.dumps(v,allow_nan=False)))
    def count(self,stage):return sum(self.state['counts'][stage])
    def screen_count(self):return sum(self.state['screened'])
    def rows(self,stage,family=None,limit=32):
        if family is None:
            return self.db.execute('SELECT k,score,c,metrics,family FROM elite WHERE stage=? ORDER BY score LIMIT ?',(stage,limit)).fetchall()
        return self.db.execute('SELECT k,score,c,metrics,family FROM elite WHERE stage=? AND family=? ORDER BY score LIMIT ?',(stage,family,limit)).fetchall()
    def candidate(self,row):return np.frombuffer(row[2],dtype='<f4').copy()
    def distinct(self,stage,candidates,n):
        out=[];keys=[];seen=set()
        for c in candidates:
            k=key(c)
            if k in seen:continue
            if self.db.execute('SELECT 1 FROM seen WHERE stage=? AND k=?',(stage,k)).fetchone():continue
            if stage==-1 and self.db.execute('SELECT 1 FROM seen WHERE stage=0 AND k=?',(k,)).fetchone():continue
            seen.add(k);out.append(c);keys.append(k)
            if len(out)==n:break
        return (np.ascontiguousarray(out,np.float32),keys) if out else (None,[])
    def metric_rows(self,m,cases):
        result={}
        for z,cond in zip(m,cases):
            result[cond['name']]=dict(relative_rms_db=db(z[0]),peak_relative_db=db(z[1]),level_delta_db=db(z[2]),
                rms_dbfs=db(z[45]),peak_dbfs=db(z[46]),target_peak_dbfs=db(z[48]),
                envelope_delta_db=[float(x) for x in 20*np.log10(np.maximum(z[4:19:2],1e-12))],
                band_delta_db=[float(x) for x in 20*np.log10(np.maximum(z[38:45],1e-12))],
                path_rms_db=[float(x) for x in 20*np.log10(np.maximum(z[19:23],1e-12))])
        return result
    def batch_eval(self,stage,family,candidates,keys,strategy,initial=False,screen=None):
        if not keys:return 0
        if self.state['sequence']%50==0 and shutil.disk_usage(self.folder).free<1024**3:
            raise RuntimeError('Less than 1 GiB free on project disk; checkpoint retained. Free space before continuing.')
        event({'activity':{'stage':stage,'family':FAMILIES[family],'batch':len(keys),'strategy':strategy}})
        n=len(keys);c,score,m,valid=assess(self.engine,candidates,self.cases[stage],stage)
        audio_metrics={}
        if stage in (1,2) and self.spectral_ref.get(stage) is not None:
            cond=next(x for x in self.cases[stage] if x['name']=='late_a')
            def narrow(i):
                try:
                    h=self.engine.impulse(c[i],cond['fs'],cond['target'].shape[1],cond['controls'])
                    a=spectral_signature(h,cond['fs']);b=self.spectral_ref[stage]
                    if a is None:return i,None,0.
                    d=a-b
                    sc=float(np.mean(np.maximum(d[:3],0)/8)+.25*np.mean(np.abs(d[:3])/8)+2*max(d[3],0))
                    return i,{'candidate':a.tolist(),'reference':b.tolist(),'penalty':sc},sc
                except RuntimeError:return i,None,INVALID
            ids=np.flatnonzero(valid)
            if len(ids):
                with ThreadPoolExecutor(max_workers=min(4,self.engine.threads,len(ids))) as pool:
                    for i,d,sc in pool.map(narrow,ids):
                        if sc==INVALID:valid[i]=False;score[i]=INVALID
                        elif d is not None:
                            audio_metrics[i]={'hf_resonance':d};score[i]+=.12*sc
        if stage==2:
            # Rank by the actual original audio as well as transfer paths.
            # Only training A/B are accessible here. Validate C once, after
            # freezing a candidate chosen using training alone.
            ids=np.flatnonzero(valid)
            if len(ids):
                dry,start,stop,refs=self.dataset.training_audio()
                def original_score(i):
                    try:y=self.engine.render(c[i],FS,dry,BASE_CONTROLS)[start:stop]
                    except RuntimeError:return i,None,INVALID
                    if np.max(abs(y))>10:return i,None,INVALID
                    measured={};loss=[]
                    bounds=((start,20*FS),(21*FS,26*FS),(26*FS,stop))
                    for j,ref in enumerate(refs):
                        for k,(a,b) in enumerate(bounds):
                            a=max(a,start);b=min(b,stop)
                            z=stats(y[a-start:b-start],ref[a-start:b-start])
                            measured[f"training_audio_{j}_{k}"]=z
                            r=10**(z['relative_rms_db']/20)
                            p=10**((z['peak_dbfs']-z['target_peak_dbfs'])/20)
                            level=abs(z['level_delta_db'])/12
                            loss.append(.70*r+.30*p+.24*min(level,4))
                    return i,measured,.8*float(np.mean(loss))+.2*float(np.max(loss))
                with ThreadPoolExecutor(max_workers=min(4,self.engine.threads,len(ids))) as pool:
                    for i,d,sc in pool.map(original_score,ids):
                        if d is None:valid[i]=False;score[i]=INVALID
                        else:audio_metrics.setdefault(i,{}).update(d);score[i]=.68*score[i]+.32*sc
        # Commit counts, candidate identities, elites and checkpoint together.
        # A power cut can lose at most one executing batch, not a whole night.
        with self.db:
            if screen is not None:
                sk,sv=screen
                self.db.executemany('INSERT INTO seen VALUES(?,?,?,?)',[(-1,k,family,int(v)) for k,v in zip(sk,sv)])
                self.state['screened'][family]+=len(sk)
                if initial:self.state['initial'][family]+=len(sk)
                self.db.execute('INSERT INTO history(time,stage,family,n,valid,best,strategy) VALUES(?,?,?,?,?,?,?)',
                                (time.time(),-1,family,len(sk),int(np.sum(sv)),None,'16k-screen'))
            for i,k in enumerate(keys):
                self.db.execute('INSERT INTO seen VALUES(?,?,?,?)',(stage,k,family,int(valid[i])))
                if valid[i]:
                    self.db.execute('INSERT OR REPLACE INTO elite VALUES(?,?,?,?,?,?)',
                        (stage,family,k,float(score[i]),c[i].astype('<f4').tobytes(),
                         json.dumps({**self.metric_rows(m[:,i,:],self.cases[stage]),**audio_metrics.get(i,{})},allow_nan=False)))
            self.db.execute('DELETE FROM elite WHERE stage=? AND family=? AND k NOT IN (SELECT k FROM elite WHERE stage=? AND family=? ORDER BY score LIMIT ?)',
                            (stage,family,stage,family,TOP[stage]))
            self.state['sequence']+=1
            self.state['counts'][stage][family]+=n;self.state['valid_counts'][stage][family]+=int(valid.sum())
            if initial and screen is None:self.state['initial'][family]+=n
            if stage==0 and screen is None:self.state['screened'][family]+=n
            best=self.rows(stage,family,1);value=float(best[0][1]) if best else None
            self.db.execute('INSERT INTO history(time,stage,family,n,valid,best,strategy) VALUES(?,?,?,?,?,?,?)',
                            (time.time(),stage,family,n,int(valid.sum()),value,strategy))
            self.state['invalid_streak']=self.state['invalid_streak']+1 if stage==0 and not valid.any() else (0 if stage==0 else self.state['invalid_streak'])
            self.put('state',self.state)
        self.progress(stage,family,n,int(valid.sum()),strategy)
        if self.state['invalid_streak']>=12:
            raise RuntimeError('Twelve consecutive coarse batches returned no meaningful results. Stopped to avoid wasting computation. Inspect data-report and log.')
        return n
    def progress(self,stage,family,n,valid,strategy):
        totals=[self.count(i) for i in range(3)]
        counts=[dict(family=FAMILIES[i],coarse=self.state['counts'][0][i],
                     valid=self.state['valid_counts'][0][i],
                     best=[(self.rows(s,i,1)[0][1] if self.rows(s,i,1) else None) for s in range(3)]) for i in range(NF)]
        speed=(self.screen_count()-self.started_count)/max(time.monotonic()-self.started,1e-6)
        best=self.rows(2,limit=1)
        native=None
        if best:
            mm=json.loads(best[0][3]);native=dict(id=best[0][0].hex(),family=FAMILIES[best[0][4]],score=best[0][1],
                training_late_a=mm['late_a'],training_late_b=mm['late_b'])
        state=dict(version=VERSION,stage=stage,family=FAMILIES[family],batch=n,valid=valid,strategy=strategy,
                   evaluated=self.screen_count(),coarse_evaluated=totals[0],medium_evaluated=totals[1],native_evaluated=totals[2],
                   speed_per_second=round(speed,2),initial_completed=self.state['initial'],initial_quota=self.quota,
                   cycles=self.state['cycle'],phase=self.state['phase'],families=counts,native_best=native)
        atomic_json(self.folder/'status.json',state);event(state)
    def rng(self,stage,family):
        return np.random.default_rng(np.random.SeedSequence([self.seed,self.state['sequence'],stage,family]))
    def residual_strategy(self,family):
        r=self.rows(1,family,1) or self.rows(0,family,1)
        if not r:return 'mixed'
        m=json.loads(r[0][3]);a=m['late_a']
        early=np.mean(np.abs(a['envelope_delta_db'][:3]));late=np.mean(np.abs(a['envelope_delta_db'][4:]))
        band=np.mean(np.abs(a['band_delta_db']))
        if m.get('hf_resonance',{}).get('penalty',0)>.1:return 'spectrum'
        return ('attack','decay','spectrum')[int(np.argmax([early,late,band]))]
    def choose_coarse(self,limit=None):
        # Round-robin family coverage plus early mutations; quotas now report
        # exploratory budget, never force a million random trials first.
        family=self.state['round']%NF
        self.state['round']+=1
        n=self.batch if limit is None else min(self.batch,limit)
        initial=self.state['initial'][family]<self.quota[family]
        if initial:n=min(n,self.quota[family]-self.state['initial'][family])
        rng=self.rng(0,family)
        parents=self.rows(1,family,12)+self.rows(0,family,24)
        self.state['phase']='adaptive'
        kind=self.residual_strategy(family) if parents else 'mixed'
        stale=self.state['stagnation'][family]
        def pool():
            # Try old leader geometries before random variants.
            yield from self.legacy.get(family,[])
            for j in range(n*8):
                if not parents or rng.random()<(.4 if stale>=3 else .25):
                    c=generate(family,rng)
                    yield seed_delays(c,self.priors,rng) if rng.random()<.55 else c
                else:
                    p=self.candidate(parents[int(rng.integers(len(parents)))])
                    if len(parents)>=3 and rng.random()<.25:
                        a,b=[self.candidate(parents[int(i)]) for i in rng.choice(len(parents),2,replace=False)]
                        q=differential(p,a,b,rng)
                        if q is not None:yield q;continue
                    yield mutate(p,rng,'topology' if stale>=2 and rng.random()<.5 else kind if rng.random()<.5 else 'mixed',min(2.5,1+.2*stale))
        c,k=self.distinct(-1,pool(),n)
        if not k:raise RuntimeError('Candidate generator stalled')
        event({'activity':{'stage':-1,'family':FAMILIES[family],'batch':len(k),'strategy':'16k-screen'}})
        _,scores,_,valid=assess(self.engine,c,self.screen_cases,0)
        # Keep 25% of promoted slots as random exploration, including
        # cases invalid only at 16k. Low-rate ranking cannot guarantee fidelity.
        take=min(len(k),max(4,int(np.ceil(len(k)*.25))))
        random_n=max(1,take//4) if take>1 else 0
        rank=np.argsort(np.where(valid,scores,INVALID),kind='stable')
        elite=list(rank[:take-random_n])
        omitted=np.setdiff1d(np.arange(len(k)),elite)
        extra=list(rng.choice(omitted,random_n,replace=False)) if random_n else []
        selected=elite+extra
        self.batch_eval(0,family,c[selected],[k[i] for i in selected],'48k-promoted:16k+explore',initial,screen=(k,valid))

    def refine(self,stop,medium_count=8,native_count=2):
        cycle=self.state['cycle']+1
        # Short 96k search covers every family, while longer real-audio
        # verification rotates through families. Staged scores are distinct.
        for family in range(NF):
            if stop():return False
            rng=self.rng(1,family);coarse=self.rows(0,family,TOP[0]);parents=self.rows(1,family,TOP[1])
            if not coarse:continue
            kind=self.residual_strategy(family);stale=self.state['stagnation'][family]
            if stale>=2:kind='topology'
            pool=[self.candidate(r) for r in coarse[:2]]
            if cycle==1:
                pool.extend(self.legacy.get(family,[])[:1])
                if family==5:pool.insert(1,mutate(pool[0],rng,'topology',1.))
            if parents:
                lead=self.candidate(parents[0])
                pool=coordinate_pair(lead,rng)+pool
                if family==5:
                    fitted=graph_output_fit(self.engine,lead,self.cases[1])
                    if fitted is not None:pool.insert(0,fitted)
                # Symmetric 1-sample finite moves at native rate (integer
                # coordinate search); then continuous coefficients and DE.
                for j in range(medium_count*3):
                    p=self.candidate(parents[int(rng.integers(len(parents)))]) if j%4 else lead
                    if j%4==1 and len(parents)>=3:
                        u,v=[self.candidate(parents[int(i)]) for i in rng.choice(len(parents),2,replace=False)]
                        q=differential(p,u,v,rng)
                        if q is not None:pool.append(q);continue
                    pool.append(mutate(p,rng,'local' if j%3==0 else kind, min(2.,1+.2*stale)))
            pool.extend(self.candidate(r) for r in coarse)
            c,k=self.distinct(1,pool,medium_count)
            if k:self.batch_eval(1,family,c,k,'96k-short:'+kind)
            leader=self.rows(1,family,1)
            now=leader[0][1] if leader else None;prev=self.state['old_best'][family]
            self.state['stagnation'][family]=self.state['stagnation'][family]+1 if now is None or (prev is not None and prev-now<1e-4) else 0
            self.state['old_best'][family]=now
            with self.db:self.put('state',self.state)
        # Rotate full checks fairly, giving one extra slot to strongest
        # short-rate family every third cycle. Never rank across fidelities.
        families=[(2*(cycle-1))%NF,(2*(cycle-1)+1)%NF]
        if cycle==1 or cycle%3==0:
            best=self.rows(1,limit=1)
            if best and best[0][4] not in families:families.append(best[0][4])
        for family in families:
            if stop():return False
            medium=self.rows(1,family,TOP[1]);native=self.rows(2,family,TOP[2])
            if not medium:continue
            rng=self.rng(2,family);pool=[self.candidate(r) for r in medium[:6]]
            if native:
                pool.insert(1,mutate(self.candidate(native[0]),rng,'local',.7))
            c,k=self.distinct(2,pool,native_count)
            if k:self.batch_eval(2,family,c,k,'96k-full:audio')
        self.state['cycle']=cycle;self.state['last_refine']=self.screen_count()
        with self.db:self.put('state',self.state)
        self.export()
        self.progress(2,0,0,0,'cycle complete')
        say(f'Refinement cycle {cycle} complete.')
        return True

    def export(self):
        def record(r):
            c=self.candidate(r)
            nets=[]
            for i in range(int(c[0])):
                p=net(c,i);ln=int(p[0]);nets.append(dict(header=p[:12].tolist(),
                   delays_samples_96k=np.rint(p[12:12+ln]*96000).astype(int).tolist(),
                   line_feedback=p[44:44+ln].tolist(),input_L=p[76:76+ln].tolist(),input_R=p[108:108+ln].tolist(),
                   output_L=p[140:140+ln].tolist(),output_R=p[172:172+ln].tolist()))
            return dict(id=r[0].hex(),score=r[1],family=FAMILIES[r[4]],abi=ABI,header=c[:30].tolist(),networks=nets,graph=c[LEGACY_SIZE:].tolist(),
                        training_metrics=json.loads(r[3]))
        allbest=[]
        for family in range(NF):
            r=self.rows(2,family,1)
            if r:allbest.append(record(r[0]))
        if allbest:atomic_json(self.folder/'best-families.json',allbest)
        r=self.rows(2,limit=1)
        if r:atomic_json(self.folder/'best-candidate.json',record(r[0]))
        # Compact, append-only numeric improvement history, safe to share.
        history=self.db.execute('SELECT id,time,stage,family,n,valid,best,strategy FROM history ORDER BY id').fetchall()
        atomic_json(self.folder/'history.json',history)
        short=self.rows(1,limit=1)
        if short:atomic_json(self.folder/'best-short-96k.json',record(short[0]))
    def training_target(self):
        r=self.rows(2,limit=1)
        if not r:return False
        metrics=json.loads(r[0][3])
        return all(passes(metrics[k]) for k in ('late_a','late_b')) and all(passes(v) for k,v in metrics.items() if k.startswith('training_audio_'))
    def validate(self):
        r=self.rows(2,limit=1)
        if not r:raise RuntimeError('No native candidate yet. Run refinement first.')
        r=r[0];c=self.candidate(r);ident=r[0].hex()
        # Candidate selected exclusively by training. Holdout result never
        # controls mutation, candidate ranking or gain/time fitting.
        hold=self.dataset.holdout()
        h=self.engine.impulse(c,FS,hold['target'].shape[1],hold['controls'])
        ir=stats(h,hold['target']);details=diagnostics(h,hold['target'])
        say('Rendering complete original 96 kHz dry signal; fixed hardware alignment...')
        dry,start,stop,wet,sha=self.dataset.original(holdout=True)
        y=self.engine.render(c,FS,dry,BASE_CONTROLS)
        pred=y[start:stop];ref=wet[start+self.dataset.shift:stop+self.dataset.shift]
        intervals={'full':(start,stop),'click_L':(0,5*FS),'click_R':(5*FS,10*FS),
            'click_M':(10*FS,15*FS),'click_S':(15*FS,20*FS),
            'sweep_and_decay':(21*FS,26*FS),'musical_or_drum_signal_and_decay':(26*FS,stop)}
        signals={}
        for name,(a,b) in intervals.items():
            a=max(a,start);b=min(b,stop)
            if a<b:signals[name]=stats(pred[a-start:b-start],ref[a-start:b-start])
        result=dict(candidate_id=ident,holdout_sha256=hold['sha256'],original_wet_sha256=sha,
                    sample_rate=FS,fixed_alignment_samples=self.dataset.shift,
                    fixed_controls=list(BASE_CONTROLS),holdout_ir=ir,holdout_diagnostics=details,
                    original_test_signal=signals,confirmation='No per-candidate time, gain or loudness adjustment.',
                    passes_target=passes(ir) and all(passes(m) for m in signals.values()))
        atomic_json(self.folder/'validation-96k.json',result)
        event(dict(validation=result))
        return result

def passes(m):
    # Absolute peak alone may pass for quiet targets/zero output. Require
    # relative RMS improvement against zero and a credible output level.
    return m['peak_dbfs']<=-60 and m['relative_rms_db']<=-15 and abs(m['level_delta_db'])<=1.5

def rt60(h):
    e=np.sum(h.astype(np.float64)**2,axis=0);sch=np.cumsum(e[::-1])[::-1]
    if sch[0]<1e-30:return None
    curve=10*np.log10(np.maximum(sch/sch[0],1e-30));use=(curve<=-5)&(curve>=-25)
    if use.sum()<100:return None
    slope=np.polyfit(np.flatnonzero(use)/FS,curve[use],1)[0]
    return float(-60/slope) if slope<0 else None

def diagnostics(h,t):
    bands={}
    for lo,hi in ((20,80),(80,250),(250,1000),(1000,4000),(4000,16000),(16000,40000)):
        sos=butter(2,[lo,hi],fs=FS,btype='bandpass',output='sos')
        a=sosfilt(sos,h,axis=-1);b=sosfilt(sos,t,axis=-1)
        bands[f'{lo}-{hi}']=dict(**stats(a,b),candidate_rt60_s=rt60(a),reference_rt60_s=rt60(b))
    windows={}
    for a,b in ((0,.01),(.01,.03),(.03,.1),(.1,.25),(.25,.5),(.5,1),(1,2.1)):
        x=h[:,int(a*FS):int(b*FS)];y=t[:,int(a*FS):int(b*FS)]
        if not x.size:continue
        def density(z):
            r=np.sqrt(np.mean(z.astype(np.float64)**2,axis=1,keepdims=True))
            return float(np.mean(np.abs(z)>r)/.3173105)
        windows[f'{a}-{b}']=dict(**stats(x,y),candidate_density=density(x),reference_density=density(y))
    def stereo(z):
        return [float(np.sum(z[i]*z[i+1],dtype=np.float64)/max(float(np.linalg.norm(z[i])*np.linalg.norm(z[i+1])),1e-30)) for i in (0,2)]
    return dict(bands=bands,windows=windows,candidate_stereo_correlation=stereo(h),reference_stereo_correlation=stereo(t),paths=[stats(h[i],t[i]) for i in range(4)])

@contextlib.contextmanager
def wake_lock():
    if os.name=='nt':
        # Prevent automatic system sleep during a long optimizer session.
        ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)
    try:yield
    finally:
        if os.name=='nt':ctypes.windll.kernel32.SetThreadExecutionState(0x80000000)

def checkpoint_version(folder):
    db=folder/'search.sqlite3'
    if not db.is_file():return ''
    with contextlib.closing(sqlite3.connect(db.resolve().as_uri()+'?mode=ro',uri=True)) as c:
        row=c.execute("SELECT v FROM meta WHERE k='identity'").fetchone()
        return json.loads(row[0]).get('version','') if row else ''

def project_folder(path):
    p=Path(path).resolve()
    v=checkpoint_version(p)
    if v.startswith('1.'):
        # Existing v2 child is preferred; a pristine 1.0 can seed a new v2.1.
        p=p/'v2' if (p/'v2'/'search.sqlite3').is_file() else p/'v2.1'
        v=checkpoint_version(p)
    if v=='2.0.0':p=p/'v2.1'
    return p

def upgrade_v20(folder,dataset,seed,budget,dll,code,batch):
    source=folder.parent/'search.sqlite3'
    if not source.is_file():return
    tmp=folder/'migration.sqlite3.tmp'
    try:
        with contextlib.closing(sqlite3.connect(source.resolve().as_uri()+'?mode=ro',uri=True)) as src:
            row=src.execute("SELECT v FROM meta WHERE k='identity'").fetchone()
            old=json.loads(row[0]) if row else {}
            if old.get('version')!='2.0.0':return
            if old.get('schema')!=2 or old.get('dataset')!=dataset or old.get('seed')!=seed or old.get('initial_budget')!=budget:
                raise ValueError('2.0 checkpoint dataset/seed/budget mismatch: keep original settings.')
            if src.execute('PRAGMA quick_check').fetchone()[0]!='ok':raise RuntimeError('Old checkpoint failed SQLite integrity check')
            with contextlib.closing(sqlite3.connect(tmp)) as dst:
                src.backup(dst)
                new=dict(old,version=VERSION,dll=dll,code=code,batch=batch)
                with dst:
                    dst.execute("UPDATE meta SET v=? WHERE k='identity'",(json.dumps(new),))
                    dst.execute("INSERT OR REPLACE INTO meta VALUES(?,?)",('migrated_from',json.dumps(old)))
                if dst.execute('PRAGMA quick_check').fetchone()[0]!='ok':raise RuntimeError('Migration integrity check failed')
                dst.execute('PRAGMA journal_mode=DELETE')
        os.replace(tmp,folder/'search.sqlite3')
        say('2.0 checkpoint copied to 2.1: exact 48/96k scores, counters and history retained.')
    finally:
        if tmp.exists():tmp.unlink()

def run(args):
    folder=project_folder(args.project);folder.mkdir(parents=True,exist_ok=True)
    with ProjectLock(folder),wake_lock():
        stop_path=folder/'pause.request'
        if stop_path.exists() and not args.pause_prepared:stop_path.unlink()
        stop=lambda:stop_path.exists()
        engine=Engine(args.threads)
        from selftest import native_selftest
        native_selftest(engine,quick=True,say=say)
        dataset=Dataset(args.data,say=say)
        job=Job(folder,engine,dataset,args.batch,args.seed,args.initial_budget,init=not args.validate)
        if args.validate:
            try:job.validate()
            finally:job.db.close()
            return
        start=job.screen_count();end=start+args.max_candidates if args.max_candidates else None
        reason='candidate limit or frozen threshold check'
        try:
            while not stop():
                if end is not None and job.screen_count()>=end:break
                job.choose_coarse(None if end is None else end-job.screen_count())
                current=job.screen_count()
                if current-job.state['last_refine']>=args.refine_every:
                    if not job.refine(stop,args.medium_count,args.native_count):break
                    if args.auto_confirm and job.training_target():
                        result=job.validate()
                        say('Training threshold reached. Frozen independent check: '+('PASS' if result['passes_target'] else 'FAIL'))
                        break
            if not stop() and args.final_refine and job.screen_count()>job.state['last_refine']:
                job.refine(stop,args.medium_count,args.native_count)
        except KeyboardInterrupt:
            reason='keyboard interrupt';say('Interrupted; last atomic checkpoint retained.')
        finally:
            job.export();job.db.close()
        say('Search stopped: '+('pause.request received' if stop() else reason)+'. All committed batches can be resumed.')

def parser():
    p=argparse.ArgumentParser()
    p.add_argument('--data',required=True);p.add_argument('--project',required=True)
    p.add_argument('--threads',type=int,default=6);p.add_argument('--batch',type=int,default=128)
    p.add_argument('--seed',type=int,default=20261207);p.add_argument('--initial-budget',type=int,default=1000000)
    p.add_argument('--refine-every',type=int,default=2048)
    p.add_argument('--medium-count',type=int,default=4);p.add_argument('--native-count',type=int,default=1)
    p.add_argument('--max-candidates',type=int,default=0,help='0 = run indefinitely')
    p.add_argument('--pause-prepared',action='store_true',help=argparse.SUPPRESS)
    p.add_argument('--validate',action='store_true');p.add_argument('--no-auto-confirm',dest='auto_confirm',action='store_false')
    p.add_argument('--no-final-refine',dest='final_refine',action='store_false')
    return p

if __name__=='__main__':
    args=parser().parse_args()
    if min(args.batch,args.refine_every,args.medium_count,args.native_count,args.initial_budget,args.threads)<1:raise ValueError('Positive settings required')
    run(args)
