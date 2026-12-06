"""Unfitted cross-parameter WAVs and musical stimuli at fixed AES alignment.
No alignment by peak, gain matching, or fitted IRs. Keep phase null separate
from energy/timbre; a changing field is not a deterministic transfer function.
"""
import argparse,csv,json,subprocess,tempfile
from pathlib import Path
import numpy as np
from scipy.signal import butter,sosfilt
from build_bank import read,measure,FS,START,AMP,SHIFT,KEYS
from fit_algorithm import load,render
def stats(model,ref):
    def e(x):return np.sum(np.square(x,dtype=np.float64))
    db=lambda x:10*np.log10(max(x,1e-30))
    bands=[]
    for lo,hi in [(20,80),(80,250),(250,1000),(1000,4000),(4000,16000),(16000,40000)]:
        f=butter(2,[lo,hi],btype='bandpass',fs=FS,output='sos')
        bands.append(db(e(sosfilt(f,model,axis=-1))/max(e(sosfilt(f,ref,axis=-1)),1e-30)))
    return [db(e(model-ref)/max(e(ref),1e-30)),db(e(model)/max(e(ref),1e-30)),*bands]
def main():
    p=argparse.ArgumentParser();p.add_argument('audio',type=Path);p.add_argument('--output',type=Path,default=Path('Calibration/hardware_validation.csv'));p.add_argument('--library',type=Path,default=Path('build-algorithmic/calibration.so'));p.add_argument('--renderer',type=Path,default=Path('build-algorithmic/R7Render'));a=p.parse_args()
    data=json.loads(Path('Calibration/targets.json').read_text());D={r['id']:r for r in data['rows']}
    t=np.array(json.loads(Path('Calibration/tuning.json').read_text())['values']);dll=load(a.library)
    cases=['a000','a001','a002','a048','a099']+[f'a{i:03}' for i in range(121,138)]
    dry=read(a.audio/'Test Signal Main.wav');rows=[]
    with tempfile.TemporaryDirectory() as td:
        root=Path(td)
        for ident in cases:
            row=D[ident];name=row['source'].split(' | ')[0];capture=read(a.audio/name)
            # Render four channels from two separate reset excitations.
            _,h=measure(capture)
            seconds=min(h.shape[-1]/FS,max(.85,row['params']['rt']*1.25))
            n=round(seconds*FS);ref=h[:2,:,:n].reshape(4,n)
            model=render(dll,row,t,seconds,motion=1)
            split='capture_holdout' if int(ident[1:])>=121 else 'calibrated_or_axis'
            rows.append([ident,name,split,'LR click',*stats(model,ref)])
            if len(capture)>=33*FS-SHIFT:
                start,end=26*FS,33*FS
                dry[start:end].astype('<f4').tofile(root/'in.raw')
                subprocess.run([str(a.renderer.resolve()),str(root/'in.raw'),str(root/'out.raw'),str(FS),'1',
                    *[k+'='+str(row['params'][k]) for k in KEYS]],check=True,stdout=subprocess.DEVNULL)
                out=np.fromfile(root/'out.raw',dtype='<f4').reshape(-1,2).T
                target=capture[start-SHIFT:end-SHIFT].T
                rows.append([ident,name,split,'drums',*stats(out,target)])
            print(ident,rows[-1][3:6],flush=True)
    with a.output.open('w',newline='') as f:
        w=csv.writer(f);w.writerow(['id','wav','split','stimulus','relative_residual_db','energy_error_db','band_20_80_db','band_80_250_db','band_250_1000_db','band_1000_4000_db','band_4000_16000_db','band_16000_40000_db']);w.writerows(rows)
if __name__=='__main__':main()
