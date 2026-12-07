"""Measure an audio null without automatically changing gain, phase or timing.

Windows are specified in reference-file seconds. A positive delay means the
candidate is late by that many samples; it is advanced for the comparison.
"""
import argparse
import json
import math
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt


def read_audio(path):
    rate, x = wavfile.read(path)
    if x.ndim == 1:
        x = x[:, None]
    if x.ndim != 2 or not x.size:
        raise ValueError(f'{path}: expected non-empty mono or multichannel WAV')
    if np.issubdtype(x.dtype, np.unsignedinteger):
        half = (np.iinfo(x.dtype).max + 1) / 2
        x = (x.astype(np.float64) - half) / half
    elif np.issubdtype(x.dtype, np.signedinteger):
        # scipy returns 24-bit PCM left-justified in int32, so its int32
        # scaling is also correct here.
        x = x.astype(np.float64) / -float(np.iinfo(x.dtype).min)
    elif np.issubdtype(x.dtype, np.floating):
        x = x.astype(np.float64)
    else:
        raise ValueError(f'{path}: unsupported sample format {x.dtype}')
    if not np.isfinite(x).all():
        raise ValueError(f'{path}: non-finite audio samples')
    return rate, x


def align(reference, candidate, delay):
    if reference.shape[1] != candidate.shape[1]:
        raise ValueError('channel counts must match; no implicit channel mixing')
    ref_start, cand_start = max(0, -delay), max(0, delay)
    length = min(len(reference) - ref_start, len(candidate) - cand_start)
    if length <= 0:
        raise ValueError('delay leaves no overlapping samples')
    return (reference[ref_start:ref_start + length],
            candidate[cand_start:cand_start + length], ref_start)


def db(amplitude):
    return 20 * math.log10(amplitude) if amplitude > 0 else None


def metrics(reference, candidate, operation):
    residual = reference + candidate if operation == 'add' else reference - candidate
    ref_rms = float(np.sqrt(np.mean(np.square(reference))))
    rms = float(np.sqrt(np.mean(np.square(residual))))
    peaks = np.max(np.abs(residual), axis=0)
    return {
        'reference_rms_dbfs': db(ref_rms),
        'residual_rms_dbfs': db(rms),
        'residual_rms_relative_db': db(rms / ref_rms) if ref_rms else None,
        'residual_sample_peak_dbfs': db(float(np.max(peaks))),
        'residual_sample_peak_by_channel_dbfs': [db(float(x)) for x in peaks],
    }


def parse_window(value):
    parts = value.split(':')
    if len(parts) != 3:
        raise argparse.ArgumentTypeError('window must be LABEL:START:END (seconds)')
    try:
        label, start, end = parts[0], float(parts[1]), float(parts[2])
    except ValueError as exc:
        raise argparse.ArgumentTypeError('window times must be numbers') from exc
    if not label or not all(map(math.isfinite, (start, end))) or start < 0 or end <= start:
        raise argparse.ArgumentTypeError('window requires a label and 0 <= start < end')
    return label, start, end


def parse_band(value):
    try:
        lo, hi = map(float, value.split(':'))
    except ValueError as exc:
        raise argparse.ArgumentTypeError('band must be LOW:HIGH (Hz)') from exc
    if not all(map(math.isfinite, (lo, hi))) or not 0 < lo < hi:
        raise argparse.ArgumentTypeError('band requires 0 < low < high')
    return lo, hi


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('reference', type=Path)
    p.add_argument('candidate', type=Path)
    p.add_argument('--operation', choices=('subtract', 'add'), default='subtract',
                   help='use add when one of the files is already phase inverted')
    p.add_argument('--candidate-delay-samples', type=int, default=0,
                   help='known delay relative to reference; positive means candidate is late')
    p.add_argument('--window', action='append', type=parse_window, default=[],
                   help='LABEL:START:END in reference-file seconds; can be repeated')
    p.add_argument('--band', action='append', type=parse_band, default=[],
                   help='additional fourth-order LOW:HIGH Hz filtered comparison; can repeat')
    p.add_argument('--output', type=Path, help='optional JSON report')
    a = p.parse_args(argv)
    try:
        rate, ref = read_audio(a.reference)
        rate2, cand = read_audio(a.candidate)
        if rate != rate2:
            raise ValueError('sample rates must match; no automatic resampling')
        ref, cand, ref_start = align(ref, cand, a.candidate_delay_samples)
        windows = a.window or [('entire_overlap', ref_start / rate, (ref_start + len(ref)) / rate)]
        segments = []
        for label, start, end in windows:
            left, right = round(start * rate) - ref_start, round(end * rate) - ref_start
            if left < 0 or right > len(ref) or left >= right:
                raise ValueError(f'window {label!r} is outside aligned overlap')
            segments.append((label, left, right))
        comparisons = [('full_band', ref, cand)]
        for lo, hi in a.band:
            if hi >= rate / 2:
                raise ValueError('band upper frequency must be below Nyquist')
            filt = butter(4, [lo, hi], btype='bandpass', fs=rate, output='sos')
            # Filter the complete overlap first so each window retains the
            # filter history accumulated before it.
            comparisons.append((f'{lo:g}-{hi:g}Hz', sosfilt(filt, ref, axis=0),
                                sosfilt(filt, cand, axis=0)))
        results = []
        for name, r, c in comparisons:
            for label, left, right in segments:
                results.append({'window': label, 'band': name,
                                'start_seconds': (left + ref_start) / rate,
                                'end_seconds': (right + ref_start) / rate,
                                **metrics(r[left:right], c[left:right], a.operation)})
        report = {'sample_rate_hz': rate, 'channels': ref.shape[1],
                  'operation': a.operation, 'candidate_delay_samples': a.candidate_delay_samples,
                  'gain_matched': False, 'automatically_aligned': False,
                  'peak_definition': 'sample peak, not oversampled true peak', 'results': results}
        output = json.dumps(report, indent=2, allow_nan=False) + '\n'
        if a.output:
            a.output.write_text(output, encoding='utf-8')
        print(output, end='')
    except (OSError, ValueError) as exc:
        p.error(str(exc))


if __name__ == '__main__':
    main()
