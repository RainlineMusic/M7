"""Flatten the five source ZIPs into one folder, ignoring macOS metadata."""
import argparse,zipfile,shutil
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('archives',type=Path);p.add_argument('output',type=Path);a=p.parse_args()
a.output.mkdir(parents=True,exist_ok=True)
for path in sorted(a.archives.glob('*.zip')):
 with zipfile.ZipFile(path) as z:
  for f in z.infolist():
   if f.filename.startswith('__MACOSX') or not f.filename.lower().endswith('.wav'):continue
   target=a.output/Path(f.filename).name.strip()
   if target.exists():raise RuntimeError(f'Duplicate {target}')
   with z.open(f) as src,target.open('wb') as out:shutil.copyfileobj(src,out,1024*1024)
print(len(list(a.output.glob('*.wav'))),'WAV')
