"""NED of algorithm vs one surrogate realization of measured bank.
The mean/reference statistics are not the original repeat captures.
"""
import csv,json,argparse
from pathlib import Path
import numpy as np
from fit_algorithm import load,render
from extract_algorithm_targets import read
def ned(h,rate):
    rows=[]
    for start,end in [(5,15),(15,30),(30,50),(50,80),(80,120),(120,200),(200,400),(400,800)]:
        a,b=int(start*rate/1000),min(h.shape[1],int(end*rate/1000))
        if b<=a:continue
        x=h[:,a:b];z=np.sqrt(np.mean(x*x,axis=1,keepdims=True))
        v=(np.mean(np.abs(x)>z,axis=1)/.3173105)
        rows.append((start,end,float(v.mean())))
    return rows
def main():
    p=argparse.ArgumentParser();p.add_argument('bank',type=Path);p.add_argument('--ids',nargs='+',default=['a000','a001','a002','a064','a083','a094','a121','a127','a137']);p.add_argument('--library',type=Path,default=Path('build-algorithmic/calibration.so'));p.add_argument('--output',type=Path,default=Path('Calibration/density.csv'));a=p.parse_args()
    D={r['id']:r for r in json.loads(Path('Calibration/targets.json').read_text())['rows']};t=np.array(json.loads(Path('Calibration/tuning.json').read_text())['values']);dll=load(a.library);out=[]
    for ident in a.ids:
        h=read(a.bank/(ident+'.r7ir'));r=read(a.bank/(ident+'.motion.r7ir'));n=min(h.shape[1],r.shape[1]);h[:,:n]+=r[:,:n]
        y=render(dll,D[ident],t,.8,motion=1)
        for (s,e,nr),(_,_,nm) in zip(ned(h,96000),ned(y,96000)):
            out.append(dict(id=ident,start_ms=s,end_ms=e,NED_reference_surrogate=nr,NED_model=nm,error=nm-nr))
    with a.output.open('w',newline='') as f:
        w=csv.DictWriter(f,fieldnames=list(out[0]));w.writeheader();w.writerows(out)
if __name__=='__main__':main()
