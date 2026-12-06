"""Estimate the additional stereo delay drive from calibrated Gold Hall returns."""
import argparse
import csv
import struct
from pathlib import Path
import numpy as np
from scipy.signal import fftconvolve
from scipy.signal.windows import tukey

FS = 96000
PAD = 7680
FFT = 524288


def read(path):
    data = path.read_bytes()
    magic, fs, frames, scale = struct.unpack_from('<4sIIf', data)
    assert magic == b'R7IR' and fs == FS
    x = np.frombuffer(data, np.uint8, offset=16).reshape(frames, 2, 2, 3).astype(np.int32)
    pcm = ((x[..., 0] | x[..., 1] << 8 | x[..., 2] << 16) << 8) >> 8
    return (pcm * scale).transpose(0, 2, 1)  # frame, output, input


def write(path, h):
    scale = np.max(abs(h)) / 8388607
    pcm = np.rint(h.transpose(0, 2, 1) / scale).astype(np.int32)
    bytes3 = np.stack([pcm >> (8 * i) for i in range(3)], axis=-1).astype(np.uint8)
    path.write_bytes(struct.pack('<4sIIf', b'R7IR', FS, len(h), scale) + bytes3.tobytes())


def main(bank, report):
    with (bank / 'manifest.tsv').open() as f:
        rows = list(csv.DictReader(f, delimiter='\t'))
    def by_source(name):
        row = next(r for r in rows if name in r['source'].split(' | '))
        return read(bank / (row['id'] + '.r7ir'))
    late = by_source('3.1 Late Base.wav')
    base = by_source('104 20-20.wav')
    u, s, vh = np.linalg.svd(np.fft.rfft(late, n=FFT, axis=0))
    ridge = np.maximum(0.15 * s[:, 0], 0.04)
    inverse = (vh.conj().transpose(0, 2, 1) * (s / (s*s + ridge[:, None]**2))[:, None, :]) @ u.conj().transpose(0, 2, 1)
    def difference(source):
        h = by_source(source)
        overlap = min(len(h), len(base))
        h[:overlap] -= base[:overlap]
        return h
    kernels = {}
    for r in rows:
        if r['mode'] != 'delay' or float(r['dlevel']) != -6 or r['source'].startswith('120 '):
            continue
        ms, mod = int(r['dtime']), int(r['dmod'])
        d = np.fft.rfft(difference(r['source']), n=FFT, axis=0)
        estimate = np.fft.irfft(inverse @ d, axis=0)
        start = ms * 96 - PAD
        kernel = estimate[start:start + 2*PAD+1].copy() * tukey(2*PAD+1, 0.15)[:, None, None]
        write(bank / f'drive_{ms}_{mod}.r7ir', kernel)
        kernels[ms, mod] = kernel
    # Hold the repeated Delay OffMod take out of the drive fit.
    k = kernels[500, -1]
    measured = difference('120 Delay Mod Off.wav')
    offset = 500 * 96 - PAD
    output = np.zeros_like(measured)
    for o in range(2):
        for i in range(2):
            for m in range(2):
                v = fftconvolve(late[:, o, m], k[:, m, i])
                n = min(len(output)-offset, len(v))
                output[offset:offset+n,o,i] += v[:n]
    delta = output[offset:] - measured[offset:]
    value = 10*np.log10(np.sum(delta**2)/np.sum(measured[offset:]**2))
    report.write_text(f'comparison,start_frame,normalized_residual_db\nheld-out_120_delay_mod_off,{offset},{value:.4f}\n')
    print(f'{len(kernels)} stereo drive matrices. Held-out wet delay residual {value:.2f} dB')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('bank', type=Path)
    parser.add_argument('report', type=Path)
    args = parser.parse_args()
    main(args.bank, args.report)
