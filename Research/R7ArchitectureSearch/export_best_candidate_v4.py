#!/usr/bin/env python3
"""Export the best native-rate V3 coefficient vector without any WAV data."""
import json
from pathlib import Path
import numpy as np

HERE=Path(__file__).resolve().parent
WORK=HERE/'architecture-search'
GH=12;NH=12;LINES=32;STRIDE=NH+6*LINES
MATRICES={0:'Hadamard',1:'Householder',2:'DCT-II',3:'random orthogonal Givens',4:'butterfly',5:'block rotations'}
DIFFUSERS={0:'none',1:'Schroeder all-pass cascade',2:'nested all-pass',3:'true-stereo multichannel all-pass'}
ROUTES={0:'seeded signed dense',1:'sparse first lines',2:'Walsh parity',3:'alternating channel split',4:'seeded alternating polarity'}

def main():
    z=np.load(WORK/'native-v4-finalists.npz')
    i=int(np.argmin(z['scores']));c=z['candidates'][i];cid=int(z['ids'][i])
    g={
      'candidate_id':cid,'native_rate_score':float(z['scores'][i]),
      'fixed_preset_controls':{'id':'a000','rt':2,'size':12,'diff':5,'dens':5,'roll':28000,'hf':1,'hfc':4000,'lf':1,'lfc':250,'vlf':0,'esel':10,'eroll':22400,'mod':-1,'pre':0,'emix':0,'lmix':20,'dtime':500,'dlevel':-60,'dmod':-1},
      'global':{'network_count':int(round(c[0])),'diffuser':DIFFUSERS[int(round(c[1]))],
                'diffuser_stages':int(round(c[2])),'diffuser_base_seconds':float(c[3]),
                'diffuser_spread':float(c[4]),'diffuser_feedback':float(c[5]),
                'stereo_feedback_coupling':float(c[6]),'seed':int(round(c[8])),
                'modulation_depth_ms':float(c[9]),'modulation_rate_hz':float(c[10]),
                'internal_rate_divisor':int(round(c[11]))},'networks':[]}
    for ni in range(g['global']['network_count']):
        o=GH+ni*STRIDE;n=int(round(c[o]));d=c[o+NH:o+NH+LINES];fb=c[o+NH+LINES:o+NH+2*LINES]
        bL=c[o+NH+2*LINES:o+NH+3*LINES];bR=c[o+NH+3*LINES:o+NH+4*LINES]
        cL=c[o+NH+4*LINES:o+NH+5*LINES];cR=c[o+NH+5*LINES:o+NH+6*LINES]
        g['networks'].append({'index':ni,'lines':n,'matrix':MATRICES[int(round(c[o+1]))],
          'gain':float(c[o+2]),'t60_seconds':float(c[o+3]),'low_t60_multiplier':float(c[o+4]),
          'high_t60_multiplier':float(c[o+5]),'low_corner_hz':float(c[o+6]),'high_corner_hz':float(c[o+7]),
          'input_route':ROUTES[int(round(c[o+8]))],'output_route':ROUTES[int(round(c[o+9]))],
          'seed':int(round(c[o+10])),'vlf_hz':float(c[o+11]),
          'delay_samples_at_96k':[int(round(float(x)*96000)) for x in d[:n]],
          'delay_seconds':[float(x) for x in d[:n]],'feedback_multipliers':[float(x) for x in fb[:n]],
          'excitation_weights_left':[float(x) for x in bL[:n]],'excitation_weights_right':[float(x) for x in bR[:n]],
          'summation_weights_left':[float(x) for x in cL[:n]],'summation_weights_right':[float(x) for x in cR[:n]]})
    metrics=json.loads((WORK/'native-v4-validation.json').read_text())
    rec=next(x for x in metrics['top_candidates'] if x['candidate_id']==cid)
    g['native_96k_metrics']=rec['captures']
    (WORK/'best-v4-configuration.json').write_text(json.dumps(g,indent=2)+'\n')
    print(json.dumps({'candidate_id':cid,'native_rate_score':g['native_rate_score'],'metrics':g['native_96k_metrics']},indent=2))

if __name__=='__main__':main()
