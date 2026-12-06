"""Render the algorithm and compare its statistical response to measurements.
These are bank-surrogate target comparisons, NOT independent hardware nulls.
Explicitly labels cross-parameter holdout states (not used in v0.2.0 fitting).
"""
import argparse,csv,json
from pathlib import Path
import numpy as np
from scipy.signal import butter,sosfilt
from extract_algorithm_targets import BANDS,features
from fit_algorithm import load,render
def decay(h,rate,center):
    x=sosfilt(butter(2,[center/np.sqrt(2),center*np.sqrt(2)],btype='bandpass',fs=rate,output='sos'),h,axis=-1)
    e=np.sum(x*x,axis=0);edc=np.cumsum(e[::-1],dtype=np.float64)[::-1]
    d=10*np.log10(np.maximum(edc/max(edc[0],1e-30),1e-20))
    ix=np.flatnonzero((d<=-5)&(d>=-25))
    if len(ix)<rate*.005:return None
    ix=ix[::max(1,len(ix)//4096)]
    slope=np.polyfit(ix/rate,d[ix],1)[0]
    return -60/slope if slope<0 else None
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--library',type=Path,default=Path('build-algorithmic/calibration.so'));ap.add_argument('--targets',type=Path,default=Path('Calibration/targets.json'));ap.add_argument('--tuning',type=Path,default=Path('Calibration/tuning.json'));ap.add_argument('--output',type=Path,default=Path('Calibration/evaluation.csv'));ap.add_argument('--ids',nargs='*');ap.add_argument('--motion',type=int,default=1);a=ap.parse_args()
    data=json.loads(a.targets.read_text());t=np.array(json.loads(a.tuning.read_text())['values']);dll=load(a.library);fs=data['fs']
    rows=[]
    for row in data['rows']:
        ident=row['id']
        if a.ids and ident not in a.ids:continue
        i=int(ident[1:]);rate=fs
        p=row['params']
        seconds=max(.85,p['rt']*1.3, max(row['quant_ms'])*.001+1)
        if row['mode']=='early':seconds=max(.85,max(row['quant_ms'])*.001+.5)
        if p['dlevel']>-60:seconds+=p['dtime']*.001
        h=render(dll,row,t,seconds,motion=a.motion)
        f=features([h],rate)
        t20=[decay(h,rate,fc) for fc in BANDS]
        d=np.array(f['bands_db'])-np.array(row['bands_db'])
        rec=dict(id=ident,mode=row['mode'],split='cross_parameter_holdout' if i>=121 else ('calibration' if i in (0,1,63,100) or 64<=i<=94 else 'not_fitted_state'),source=row['source'],
            energy_error_db=f['energy_db']-row['energy_db'],broad_energy_error_db=f['broad_energy_db']-row['broad_energy_db'],
            median_abs_band_error_db=float(np.median(abs(d))),max_abs_band_error_db=float(np.max(abs(d))),
            q01_error_ms=f['broad_quant_ms'][0]-row['broad_quant_ms'][0],q10_error_ms=f['broad_quant_ms'][1]-row['broad_quant_ms'][1],
            q50_error_ms=f['broad_quant_ms'][2]-row['broad_quant_ms'][2],q90_error_ms=f['broad_quant_ms'][3]-row['broad_quant_ms'][3],
            iacc_error=f['iacc_200']-row['iacc_200'],t20_1k_ref=row['t20_s'][4],t20_1k_model=t20[4])
        for k,fc in enumerate(BANDS):rec[f'db_{fc}']=d[k];rec[f'T20_{fc}_ref']=row['t20_s'][k];rec[f'T20_{fc}_model']=t20[k]
        rows.append(rec)
        print(ident,'energy',round(rec['energy_error_db'],2),'med band',round(rec['median_abs_band_error_db'],2),'q50',round(rec['q50_error_ms'],1),'T20 1k',row['t20_s'][4], None if t20[4] is None else round(t20[4],3),flush=True)
    with a.output.open('w',newline='') as f:
        w=csv.DictWriter(f,fieldnames=list(rows[0]));w.writeheader();w.writerows(rows)
if __name__=='__main__':main()
