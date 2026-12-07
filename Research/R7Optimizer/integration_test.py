"""Fast synthetic end-to-end checks, including durable recovery and dedup."""
from pathlib import Path
from tempfile import TemporaryDirectory
import contextlib,io,json,sqlite3
import numpy as np
from engine import Engine,generate,canonical,key
from search import Job,ProjectLock
from measurements import FS

class SyntheticData:
    fingerprint='synthetic-integration-v1'
    report={'synthetic':True}
    shift=0
    def __init__(self,e):
        self.e=e;self.c=generate(0,np.random.default_rng(4))
        self.c[11]=1;self.c[22:26]=1
    def cases(self,stage):
        fs=(8000,24000,96000)[stage];n=int(fs*.15)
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
            # Catch wrong settings before touching the existing search.
            try:
                bad=Job(p,e,d,8,17,40);bad.db.close()
                raise AssertionError('Incompatible settings accepted')
            except ValueError:pass
            assert j.db.execute('PRAGMA integrity_check').fetchone()[0]=='ok'
            j.export();assert (p/'history.json').is_file()
            j.db.close()
    print('INTEGRATION PASS: exact target, dedup, project lock, checkpoint recovery, settings rejection, DB integrity')
if __name__=='__main__':test()
