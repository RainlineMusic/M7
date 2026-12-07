import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np
from scipy.io import wavfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'Tools'))
import measure_null as measure


class NullMeasurementTest(unittest.TestCase):
    def test_polarity_sample_peak_and_rms_have_distinct_meanings(self):
        reference = np.array([[0.5, 0.25], [0.0, 0.0]])
        candidate = -reference.copy()
        candidate[1, 0] = 0.01
        result = measure.metrics(reference, candidate, 'add')
        self.assertAlmostEqual(result['residual_sample_peak_dbfs'], -40)
        self.assertAlmostEqual(result['residual_rms_dbfs'], -46.0205999133)
        self.assertIsNone(result['residual_sample_peak_by_channel_dbfs'][1])
        self.assertIsNone(measure.metrics(reference, reference, 'subtract')['residual_sample_peak_dbfs'])

    def test_positive_and_negative_delay_alignment(self):
        x = np.arange(10.0).reshape(-1, 1)
        late = np.vstack([np.zeros((2, 1)), x])
        ref, cand, start = measure.align(x, late, 2)
        np.testing.assert_array_equal(ref, cand)
        self.assertEqual(start, 0)
        ref, cand, start = measure.align(late, x, -2)
        np.testing.assert_array_equal(ref, cand)
        self.assertEqual(start, 2)

    def test_mismatch_and_nonfinite_rejected(self):
        with self.assertRaises(ValueError):
            measure.align(np.zeros((3, 1)), np.zeros((3, 2)), 0)
        with self.assertRaises(ValueError):
            measure.align(np.zeros((3, 1)), np.zeros((3, 1)), 4)
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'bad.wav'
            wavfile.write(p, 48000, np.array([np.nan], dtype=np.float32))
            with self.assertRaises(ValueError):
                measure.read_audio(p)

    def test_pcm_scaling_and_cli_window(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            ref, cand = d / 'reference.wav', d / 'candidate.wav'
            signal = np.zeros((100, 2), dtype=np.int16)
            signal[30] = [16384, -8192]
            wavfile.write(ref, 1000, signal)
            wavfile.write(cand, 1000, -signal)
            _, audio = measure.read_audio(ref)
            np.testing.assert_allclose(audio[30], [.5, -.25])
            proc = subprocess.run([sys.executable, str(ROOT / 'Tools/measure_null.py'),
                                   str(ref), str(cand), '--operation', 'add',
                                   '--window', 'click:0.02:0.04'],
                                  text=True, capture_output=True, check=True)
            result = json.loads(proc.stdout)
            self.assertEqual(result['results'][0]['window'], 'click')
            self.assertIsNone(result['results'][0]['residual_sample_peak_dbfs'])
            self.assertFalse(result['automatically_aligned'])
            self.assertFalse(result['gain_matched'])


if __name__ == '__main__':
    unittest.main()
