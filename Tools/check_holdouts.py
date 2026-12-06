"""Remove selected captures entirely, render their drums or clicks and compare at the fixed loopback offset."""
import argparse
import csv
import subprocess
import tempfile
from pathlib import Path
import numpy as np
from build_bank import FS, SHIFT, KEYS, read, measure, AMP

parser = argparse.ArgumentParser(description=__doc__)
for arg in ('bank','audio','renderer','output'):
    parser.add_argument(arg,type=Path)
args = parser.parse_args()
cases = ('a048','a099','a125','a134')
with (args.bank/'manifest.tsv').open() as f:
    rows = list(csv.DictReader(f, delimiter='\t'))
source = read(args.audio/'Test Signal Main.wav')
start, end = 26*FS, 33*FS
results = []
with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    for kernel in args.bank.glob('*.r7ir'):
        (root/kernel.name).symlink_to(kernel.resolve())
    for key in cases:
        row = next(r for r in rows if r['id']==key)
        with (root/'manifest.tsv').open('w',newline='') as f:
            w = csv.DictWriter(f, fieldnames=row, delimiter='\t')
            w.writeheader()
            w.writerows(r for r in rows if r['id']!=key)
        capture = read(args.audio/row['source'])
        if len(capture) >= end-SHIFT:
            input_signal = source[start:end]
            target = capture[start-SHIFT:end-SHIFT]
            stimulus = 'drums'
        else:
            _, measurements = measure(capture)
            target = measurements[0].T * AMP
            input_signal = np.zeros_like(target)
            input_signal[0, 0] = AMP
            stimulus = 'left click'
        input_signal.astype('<f4').tofile(root/'in.raw')
        for motion in (0,1):
            subprocess.run([str(args.renderer.resolve()),str(root),str(root/'in.raw'),str(root/'out.raw'),str(FS),str(motion),
                            *(k+'='+row[k] for k in KEYS)],check=True,stdout=subprocess.DEVNULL)
            out = np.fromfile(root/'out.raw',dtype='<f4').reshape(-1,2)
            rms = lambda x: np.sqrt(np.mean(np.square(x,dtype=np.float64)))
            null = 20*np.log10(rms(out-target)/rms(target))
            level = 20*np.log10(rms(out)/rms(target))
            results.append((key,row['source'],stimulus,motion,round(null,3),round(level,3)))
with args.output.open('w',newline='') as f:
    w = csv.writer(f)
    w.writerow(('id','held_out_wav','stimulus','motion','relative_residual_db','level_error_db'))
    w.writerows(results)
