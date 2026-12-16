"""Check the supplementary bank and AAX package before upload."""
from pathlib import Path
import hashlib
import sys
import platform
import subprocess

root = Path(sys.argv[1])
files = {f"a{i}.r7ir" for i in range(138,144)} | {"a138.motion.r7ir","extra.tsv"}
for line in (root/"SHA256SUMS").read_text().splitlines():
    digest, name = line.split("  ", 1)
    files.remove(name)
    if hashlib.sha256((root/name).read_bytes()).hexdigest() != digest:
        raise ValueError(name)
if files:
    raise ValueError(files)
if len(sys.argv)>2:
    release = Path(sys.argv[2])
    if not (release/"VST3"/"R7 Verb.vst3").is_dir():
        raise ValueError("Missing R7 Verb VST3")
    bundle = release/"AAX"/"R7 Verb.aaxplugin"/"Contents"
    if platform.system()=="Darwin":
        binary = bundle/"MacOS"/"R7 Verb"
        subprocess.run(["lipo",str(binary),"-verify_arch","arm64","x86_64"],check=True)
    else:
        binary = bundle/"x64"/"R7 Verb.aaxplugin"
    if not binary.is_file() or binary.stat().st_size<65536:
        raise ValueError(binary)
    print("Verified",binary,"(developer build, no PACE signature)")
