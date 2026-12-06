"""Second pass: calibrated default motion, late buildup and RT/Size gain laws.
All fitting targets are one-parameter states; combination states a121-a137
remain outside fitting. Run after fit_algorithm.py.
"""
import json, argparse
from pathlib import Path
import numpy as np
from fit_algorithm import load,render,broadband,t20,header,band_energy
def main():
    p=argparse.ArgumentParser();p.add_argument('--library',type=Path,default=Path('build-algorithmic/calibration.so'));p.add_argument('--targets',type=Path,default=Path('Calibration/targets.json'));p.add_argument('--tuning',type=Path,default=Path('Calibration/tuning.json'));p.add_argument('--header',type=Path,default=Path('Source/Calibration.h'));a=p.parse_args()
    D={r['id']:r for r in json.loads(a.targets.read_text())['rows']};dll=load(a.library);t=np.array(json.loads(a.tuning.read_text())['values']);t[187:193]=0
    row=D['a000'];target=np.array(row['broad_quant_ms']);best=None
    for scatter in (23,27,31):
        for line in (15,21,27):
            tmp=t.copy();tmp[161:164]=[scatter,line,7]
            h=render(dll,row,tmp,2.6,motion=1)
            q,e=broadband(h);rt=t20(h)
            loss=np.mean(np.log((q+10)/(target+10))**2)+.5*np.log(rt/row['t20_s'][4])**2
            if best is None or loss<best[0]:best=(loss,tmp,q,e,rt)
    _,t,q,e,rt=best;t[160]*=10**((row['broad_energy_db']-e)/20);t[164]*=row['t20_s'][4]/rt
    print('late refined',q.round(2),'target',target.round(2),'params',t[160:165],flush=True)
    # Correct the default-on moving field, not only the motion-off lab render.
    for row in [D['a001']]+[D[f'a{i:03}'] for i in range(64,95)]:
        i=int(row['params']['esel']);h=render(dll,row,t,.85,motion=1)
        t[5*i+4]*=10**((row['broad_energy_db']-broadband(h)[1])/20)
    # Gain difference is modeled by five real-valued knots across log RT.
    # No waveform or reverb tails; the analytic network still makes the shape.
    for slot,ident in enumerate(['a003','a004','a000','a005','a006']):
        row=D[ident];h=render(dll,row,t,max(1.2,1.05*row['params']['rt']),motion=1)
        t[187+slot]=row['broad_energy_db']-broadband(h)[1]
        print('RT gain',row['params']['rt'],t[187+slot],flush=True)
    # Least squares slope in dB against Size, constrained to zero at base 12.
    x=[];y=[]
    for ident in ['a007','a012','a018','a024','a030','a036']:
        row=D[ident];h=render(dll,row,t,2.8,motion=1);x.append((row['params']['size']-12)/18);y.append(row['broad_energy_db']-broadband(h)[1])
    t[192]=np.dot(x,y)/np.dot(x,x);print('Size correction',t[192],flush=True)
    # Match measured low-band energy excess again after changing delay interpolation.
    for base,cut,ei,li,k in [('a001','a100',20,0,165),('a000','a063',0,20,166)]:
        row=D[base];z=t.copy();z[5*int(row['params']['esel'])+4]=0;z[160]=0
        h=render(dll,row,z,2.6,motion=1,override={'emix':ei,'lmix':li})
        wanted=max(1e-10,sum(10**(np.array(D[base]['bands_db'][:2])/10)-10**(np.array(D[cut]['bands_db'][:2])/10)))
        got=sum(10**(band_energy(h)[:2]/10))
        t[k]*=np.sqrt(wanted/max(got,1e-20));print('VLF',base,t[k],flush=True)
    a.tuning.write_text(json.dumps({'values':t.tolist()},indent=2)+'\n');header(t,a.header)
if __name__=='__main__':main()
