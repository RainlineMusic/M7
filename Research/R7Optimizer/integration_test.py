"""Fast synthetic end-to-end checks, including durable recovery and dedup."""
from pathlib import Path
from tempfile import TemporaryDirectory
import contextlib,io,json,sqlite3
import numpy as np
from engine import Engine,generate,canonical,key,graph_output_fit,LEGACY_SIZE,coordinate_pair,assess,condition_score,lattice_readout_fit
from search import Job,ProjectLock,project_folder
from measurements import FS
from identify import spectral_signature

class SyntheticData:
    fingerprint='synthetic-integration-v1'
    report={'synthetic':True}
    shift=0
    def __init__(self,e):
        self.e=e;self.c=generate(0,np.random.default_rng(4))
        self.c[11]=1;self.c[22:26]=1
    def cases(self,stage):
        fs=(48000,96000,96000)[stage];n=int(fs*.15)
        return [dict(name='late_a',target=self.e.impulse(self.c,fs,n),controls=(2,12,5,5,0),fs=fs),
                dict(name='late_b',target=self.e.impulse(self.c,fs,n),controls=(2,12,5,5,0),fs=fs)]
    def training_audio(self):
        # Keep the same protocol windows, but synthesize a short deterministic
        # input and matching reference; no external measurement is needed.
        n=26*FS+2000
        x=np.zeros((n,2),np.float32);x[100]=[.8,.8];x[21*FS]=[.8,0];x[26*FS]=[.4,-.1]
        y=self.e.render(self.c,FS,x)
        return x,0,n,[y,y]

def test():
    e=Engine(2);d=SyntheticData(e)
    case=d.cases(0)[0]
    exact=d.c.copy();exact[22:26]=1
    quiet=exact.copy();quiet[22:26]=.25
    m,v=e.evaluate(np.array([exact,quiet]),case)
    assert condition_score(m,2)[0]<condition_score(m,2)[1]
    c,score,m,v=assess(e,quiet[None,:],d.cases(0),0)
    assert v[0] and np.max(abs(m[:,0,2]-1))<1e-4
    for fs in (16000,48000,96000):
        cands=np.array([generate(f,np.random.default_rng(501+f)) for f in range(7)])
        cond=dict(d.cases(0)[0],fs=fs)
        full,v=e.evaluate(cands,cond);fitted,w=e.evaluate(cands,cond,fit_only=True)
        assert np.array_equal(v,w)
        assert np.array_equal(full[v,49:57],fitted[v,49:57])
    with TemporaryDirectory() as tmp:
        p=Path(tmp)
        with ProjectLock(p):
            try:
                with ProjectLock(p):raise AssertionError('Double lock not rejected')
            except RuntimeError:pass
            j=Job(p,e,d,4,17,40)
            exact=d.c;c=canonical(exact)
            k=key(c)
            # Exact synthetic target is ranked and stored, before noise.
            j.batch_eval(0,0,c[None,:],[k],'known')
            assert j.count(0)==1 and j.rows(0,0)
            assert j.rows(0,0)[0][1]<.2,j.rows(0,0)[0][1]
            cands,ks=j.distinct(0,[c,c],4);assert cands is None and not ks
            for _ in range(3):j.choose_coarse()
            count=j.count(0);seq=j.state['sequence'];state=json.loads(json.dumps(j.state));j.db.close()
            # Simulate process restart. Committed counters and elites survive.
            j=Job(p,e,d,4,17,40)
            assert j.state==state and j.count(0)==count and j.state['sequence']==seq
            j.choose_coarse();assert j.count(0)>count
            assert j.db.execute('SELECT COUNT(*) FROM seen WHERE stage=0').fetchone()[0]==j.count(0)
            assert j.db.execute('SELECT COUNT(*) FROM seen WHERE stage=-1').fetchone()[0]>0
            assert j.screen_count()>=j.count(0)
            # Catch wrong settings before touching the existing search.
            try:
                bad=Job(p,e,d,8,17,40);bad.db.close()
                raise AssertionError('Incompatible settings accepted')
            except ValueError:pass
            assert j.db.execute('PRAGMA integrity_check').fetchone()[0]=='ok'
            j.export();assert (p/'history.json').is_file()
            j.db.close()
    with TemporaryDirectory() as tmp:
        p=Path(tmp).resolve();old=p/'search.sqlite3'
        j=Job(p,e,d,4,17,40);c=canonical(d.c)
        j.batch_eval(0,0,c[None,:],[key(c)],'known')
        state=j.get('state');state.pop('screened');identity=j.get('identity');identity['version']='2.0.0'
        with j.db:j.put('identity',identity);j.put('state',state)
        j.db.close();original=old.read_bytes()
        folder=project_folder(p);assert folder==p/'v3'
        j=Job(folder,e,d,8,17,40)
        assert j.screen_count()==0 and j.count(0)==0
        assert len(j.legacy[0])==1
        j.choose_coarse();assert j.screen_count()>1
        j.db.close();assert old.read_bytes()==original
    # The new graph's same two output weights can be recovered from both
    # training repeats, without storing samples in its configuration.
    rng=np.random.default_rng(50);g=generate(5,rng)
    g[11]=1;g[22:26]=1
    n=int(g[0]);g[LEGACY_SIZE+72:LEGACY_SIZE+72+n]=np.linspace(.2,1,n)
    h=e.impulse(g,96000,24000)
    cases=[dict(name=name,target=h,controls=(2,12,5,5,0),fs=96000) for name in ('late_a','late_b')]
    wrong=g.copy();wrong[LEGACY_SIZE+72:LEGACY_SIZE+72+n]=-.5
    q=graph_output_fit(e,wrong,cases);assert q is not None
    assert np.linalg.norm(e.impulse(q,96000,24000)-h)<.2*np.linalg.norm(e.impulse(wrong,96000,24000)-h)
    assert len(coordinate_pair(g,rng))==2
    # Adaptive lattice readout is linear in the selected C coefficients.
    g=generate(6,np.random.default_rng(410));g[11]=1;g[22:26]=1
    h=e.impulse(g,96000,24000);cases=[dict(name=name,target=h,controls=(2,12,5,5,0),fs=96000) for name in ('late_a','late_b')]
    wrong=g.copy()
    from engine import net,HEADER,LINES
    for ni in range(int(wrong[0])):
        q=net(wrong,ni);q[HEADER+4*LINES:HEADER+6*LINES]*=.30
    q=lattice_readout_fit(e,wrong,cases,np.random.default_rng(22))
    assert q is not None
    assert np.linalg.norm(e.impulse(q,96000,24000)-h)<np.linalg.norm(e.impulse(wrong,96000,24000)-h)
    noise=rng.normal(size=(4,48000));tones=noise.copy()+3*np.sin(2*np.pi*7000*np.arange(48000)/96000)
    a=spectral_signature(noise,96000);b=spectral_signature(tones,96000)
    assert b[3]>a[3],(a,b)
    with TemporaryDirectory() as tmp:
        p=Path(tmp).resolve();old=p/'search.sqlite3'
        with contextlib.closing(sqlite3.connect(old)) as conn, conn:
            conn.execute('CREATE TABLE meta(k TEXT,v TEXT)')
            conn.execute('INSERT INTO meta VALUES(?,?)',('identity',json.dumps(dict(version='1.0.0',dataset=d.fingerprint))))
            conn.execute('CREATE TABLE elite(stage INT,family INT,score REAL,c BLOB)')
            conn.execute('INSERT INTO elite VALUES(?,?,?,?)',(2,0,.01,d.c[:LEGACY_SIZE].astype('<f4').tobytes()))
        original=old.read_bytes();folder=project_folder(p);assert folder==p/'v3'
        folder.mkdir();j=Job(folder,e,d,4,17,40)
        assert len(j.legacy[0])==1 and j.count(0)==0
        j.db.close();assert old.read_bytes()==original
    print('V3 PASS: energy-constrained scores, signed lattice LS, graph LS, HF detector, read-only legacy import')
    print('INTEGRATION PASS: exact target, dedup, project lock, checkpoint recovery, settings rejection, DB integrity')
if __name__=='__main__':test()
