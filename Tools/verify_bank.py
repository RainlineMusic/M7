"""Verify every listed SHA-256 and reject unexpected or unlisted kernel files."""
import hashlib
import sys
from pathlib import Path

root = Path(sys.argv[1])
if len(sys.argv) == 3 and sys.argv[2] == '--write':
    files = [root / 'manifest.tsv', *sorted(root.glob('*.r7ir'))]
    (root / 'SHA256SUMS').write_text(''.join(
        f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n' for p in files))
expected = {}
for line in (root / 'SHA256SUMS').read_text().splitlines():
    digest, filename = line.split('  ', 1)
    if filename in expected or Path(filename).name != filename:
        raise ValueError(f'Invalid checksum entry {filename}')
    expected[filename] = digest
if set(expected) != {'manifest.tsv', *(p.name for p in root.glob('*.r7ir'))}:
    raise ValueError('Bank inventory differs from SHA256SUMS')
for name, digest in expected.items():
    if hashlib.sha256((root / name).read_bytes()).hexdigest() != digest:
        raise ValueError(f'Checksum failed for {name}')
print(f'Verified {len(expected)} bank files')
