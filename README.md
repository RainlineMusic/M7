# R7 Verb v0.3.1 — algorithmic research build

An independent C++ algorithmic reverb research implementation based on public
functional descriptions of the M7 V1 and the Rainline hardware measurements.

**No convolution, recorded impulse responses, external IR bank or neural audio
processing.** The product executes ten recursive mono reverb components, analytic
delay lines, scattering matrices and IIR filters. No measured audio is compiled
or opened at runtime. The measured v0.1.1 implementation is retained at
`c4646cc893851a031410adac076b313bae376f4d` on main for laboratory comparison.

This is an experimental algorithmic starting point, not a claim of proprietary
topology recovery or phase-identical emulation.

## Signal path

- Early: four independently excited mono reverberant paths (LL, RL, LR, RR),
  each with a three-stage 4-port scattering diffuser and eight recursive lines.
- Late: four separate eight-line recursive paths with dispersive excitation,
  orthogonal butterfly mixing, inter-path rotations and frequency-dependent
  damping. Size changes physical delay lengths; Density changes feedback
  scattering; Diffusion changes the excitation spread/timing.
- VLF: two independent coupled eight-line low-passed components with their own
  nonlinear RT dependence. VLF Cut scales this field, separately from LF
  multiplication. Shared between Early and Late levels. An identified subsonic high-pass
  controls the low-frequency energy; IIR filtering uses double-precision states.
- Extra Delay: eight independently moving voices over a 65 ms group; drives
  Late exclusively. Predelay shifts the Late excitation, not the Early field.
- V1 modulation is restrained; the motion switch disables ongoing motion for
  deterministic laboratory measurements. A fixed state is repeatable after reset.
- Feedback coefficients are calculated from physical line durations and decay
  targets, with bounded low/high shelves. No block FFT or partitions; host
  latency is zero (wet propagation/predelay is part of the reverb).
- All 19 original DSP parameter IDs, 148 V1 programs and seven lab programs
  retained. JUCE editor, APVTS state and register storage retained. The sound of
  a legacy v0.1.1 session will change on loading v0.3.0.

The 4+4+2 interpretation comes from an informal online description, not a
manufacturer-disclosed topology. The 8-line networks, exact matrices,
secondary paths, filter coefficients and coupling are our testable
implementation hypotheses, not disclosed Bricasti internals.
The detailed measurement report is retained privately.

## Preset navigation

In program mode, the cursor arrows select a bank (Halls, Plates, Rooms,
Chambers, Ambience, Spaces, Lab). The encoder browses presets within that bank.
An asterisk indicates a pending selection; Enter loads it and Prog returns to
the running program. Clicking the display opens a larger two-column preset
browser: select a bank, then click a preset to load and audition it. The browser
supports keyboard selection and Enter. Each bank remembers the last browsed preset. Input defaults to 0 dB with its indicator
at twelve o'clock; its original -24 to +12 dB range is unchanged.

## Build

With a C++17 compiler only (no JUCE or measurements):

```bash
bash Tests/build_headless.sh
```

CMake DSP tools without JUCE:

```bash
cmake -S . -B build-dsp -DR7_DSP_ONLY=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-dsp --config Release
ctest --test-dir build-dsp -C Release --output-on-failure
```

Product, using the pinned JUCE 8.0.12 revision:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Use `-DJUCE_DIR=/path/to/JUCE` for a local JUCE checkout. The product targets
are VST3/Standalone and AU on Apple. GitHub Actions packages Windows x64 and
macOS universal **without Bank**. No additional support directory is needed.

## Offline identification

The private laboratory file `Calibration/targets.json` stores scalar measured statistics across 138
capture states (energy, nine band energies, temporal quantiles, IACC and
hardware decay estimates). The band energies and quantiles are a surrogate
from coherent + residual bank energy; the T20 and EDT estimates come from
the actual measured captures. Measurement targets and validation logs are not
included in this public branch. None are compiled or read by the plugin.

`Calibration/tuning.json` is the actual compact set of 195 model coefficients;
`Source/Calibration.h` is its compiled C++ representation. The first
calibration fits 32 Early Select profiles, baseline Late and VLF/EQ; the
refinement fits baseline late buildup, RT and Size gain laws, shared VLF balance
and subsonic high-pass/low-pass cutoffs. Cross-parameter
states a121–a137 are reserved for verification, not used for fitting. This is
a first parametric identification, not recovery of the exact delay topology.

The old Bank can be obtained in a separate local worktree without affecting
the product branch:

```bash
git worktree add --detach ../R7-lab c4646cc893851a031410adac076b313bae376f4d
cd ../R7-lab
cmake -P Tools/restore_bank.cmake
cd -
python -m pip install numpy scipy
python Tools/extract_algorithm_targets.py ../R7-lab/Bank ../R7-lab/Analysis/decay.csv Calibration/targets.json
mkdir -p build-algorithmic
c++ -O3 -DNDEBUG -std=c++17 -shared -fPIC Source/Engine.cpp Tools/CalibrationBridge.cpp -o build-algorithmic/calibration.so
python Tools/fit_algorithm.py
python Tools/refine_algorithm.py
# With privately retained hardware captures:
python Tools/refine_vlf.py /path/to/measurements
python Tools/fit_subsonic.py /path/to/measurements
python Tools/evaluate_algorithm.py
python Tools/compare_density.py ../R7-lab/Bank
```

The shared-library command is for Linux; on macOS/Windows use the CMake
`R7Calibration` shared target and pass its path to the Python tools with
`--library`. The final coefficients are already committed, so fitting is
**not** required for building or running the plugin. The fitting scripts
optimize the current model; they may select different coefficients from the
historical intermediate architecture. Exact committed coefficients can be
reproduced by the `header()` helper from `Calibration/tuning.json`.

Standalone renderer accepts interleaved float32 stereo PCM, little endian:

```bash
build-algorithmic/R7Render in.f32 out.f32 96000 1 rt=2 size=12 emix=0
```

The algorithm's statistical evaluation is not a hardware null test.
Earlier v0.1.1 bank-based reports remain in the archived main revision as a
separate laboratory baseline.

## Comparing recordings

`Tools/measure_null.py` measures a null with no implicit gain matching,
polarity reversal, resampling, or delay adjustment. Use the same input level,
routing and parameter settings for the reference and candidate. Set a known
delay explicitly; a positive value means the candidate is late. Select `add`
when one file is already polarity inverted. Specify windows in seconds on the
reference timeline; windows outside the aligned overlap are rejected.

```bash
python -m pip install -r Tools/requirements.txt
python Tools/measure_null.py reference.wav candidate.wav \
  --operation add --candidate-delay-samples 0 \
  --window click:1.2:3.7 --window music:26:33 \
  --band 20:250 --band 250:16000 --output results.json
python -m unittest -v Tests/test_measure_null.py
```

The JSON distinguishes the largest residual sample peak in dBFS, per-channel
peaks, residual RMS in dBFS, and residual RMS relative to the reference RMS.
Sample peak is not oversampled true peak. Band-filtered values diagnose the
residual and are not the peak of the original full-band signal. Reports may
contain private audio measurements; review them before sharing.

## v0.3.0 listening and measurement notes

The display now shows Input Gain or Wet Mix briefly during adjustment. The Mix
knob controls a linear dry/wet blend from 0 to 100%; double-click Input to
restore 0 dB. The last browsed preset is stored per bank in the plugin state.
The product name is R7 Verb; the existing plugin IDs and parameter IDs remain
unchanged to reduce host-session compatibility risk, but some hosts may need a
rescan after the product name or filename changes.

The revised late Rolloff has a smooth empirical transition between the isolated
measured sweep and the older IR-based model's cross-parameter extrapolation.
The latter is an estimate, not a direct measurement of each factory preset;
the interpolation between these models is a provisional listening hypothesis.
It can alter the sound of existing sessions. Output scaling also compensates
for sample-rate-dependent energy in this network. Validate loudness and sound
at the intended sample rate before replacing a version in an existing mix.

For closer identification, capture on the hardware using digital I/O at a fixed
sample rate and level, both input channels separately, wet only, with all four
output paths retained:

1. Record each complete factory preset of interest (including Deep Stone) with
   the displayed parameters saved, especially Rolloff, Early Rolloff, HF/LF
   multipliers and crossovers, early and late levels, predelay and modulation.
   These direct captures independently test both models.
2. Repeat each capture several times, with modulation enabled and disabled;
   measure level, timing alignment and noise floor. Capture long enough to
   include the full audible tail. Do not normalize individual recordings.
3. For selected presets isolate Early and Late, then sweep Rolloff and HF
   controls separately and at a few combinations of Size, RT and Density.
   This tests whether the current cross-parameter interpolation is valid.
4. Capture short, long and spaced impulses at several safe input levels, plus
   representative drums, voice and music. Compare time-varying band decay,
   build-up, stereo correlation, echo density and spectral balance, as well as
   response to continuous audio. Capture each conversion and routing delay.
5. Check full preset recall and compare across 44.1/48/96 kHz with the hardware
   and host configured identically; note digital or analog path and gain.

A hybrid version can later store a small bank of early-reflection kernels and
use a procedural late field, or use compact multi-resolution convolution where
measured tails are essential. That is a separate design to benchmark for RAM,
CPU, latency and preset transition artifacts; the current product does not
use impulse responses.


## v0.3.1 panel and musical validation

The panel uses a 5880 × 675 Cycles render with a separate three-dimensional
Mix knob at the former Tap position. The silkscreen uses vector paths from
the original Liberation Sans lettering, not a raster overlay. The browser
has its own Blender enclosure and the native 5×7 display glyphs. Panel
reproduction recipes are under `Tools/Artwork`; the CC0 texture maps from
the original artwork archive are needed for the panel recipe.

Double-click Mix to return to 100%, or Input for 0 dB. System → Display Level:
turn the encoder (Dim, 1, 2, 3, Bright), then Enter to confirm. Default 3.
The confirmed value is saved in the plug-in's DAW session state. Preset bank
navigation and audio parameter IDs remain compatible with earlier versions.

The algorithmic DSP is unchanged in this UI-focused version. Offline tests use
the recorded dry drum segment at 96 kHz, fixed loopback alignment, wet-only
processing, matched parameter sets and no gain normalization. In six
direct hardware comparisons, full-band energy was approximately 1.8–2.3 dB
lower than hardware, while 4–16 kHz errors ranged from -1.4 to +3.4 dB.
This indicates further work on frequency-dependent energy and gain.
The older convolution model is a useful reference but its arbitrary factory
preset combinations are interpolated, not direct hardware measurements.
Recorded WAVs and per-capture data remain private.
