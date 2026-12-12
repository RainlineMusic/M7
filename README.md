# R7 Verb 0.5.5

Rainline Music stereo reverb plugin. The editor follows the R7 hardware-style panel.

## Engine modes

The System menu selects one of three modes:

- **Lab 05** uses eight embedded excitation profiles. Auto selects by bank and slot, accounting for the seven Lab programs. User and Spaces default to Gold Hall. A fixed profile overrides Auto. The 32 calibrated early networks are separate from the profile choice. Early Base (P8) has no measured tail, so its manual profile uses a synthetic return. Supported rates are 32–192 kHz.
- **Impulse** (default): plays the measured bank and rebuilds after 400 ms without parameter edits. The previous wet engine stays active during rebuild and crossfades to the completed result. In 0.5.1, the True Stereo convolution shares input FFTs across its coherent and Motion paths and spreads tail FFT work across audio blocks. 0.5.2 uses native PFFFT SIMD spectra on Windows/Linux and supports head partitions up to 2048 samples. No kernel truncation, gain normalisation, added latency, or change to the Motion envelope.
- **Algorithmic Beta**: the recursive modal DSP engine. It does not load or play impulse responses. On x86-64 with AVX2/FMA, the same double-precision modal recurrence now processes time tiles to reuse states in CPU registers.

If the default Impulse mode cannot find a bank, the display reports **Impulse Error / No bank found** and the plugin passes the input through. Select Algorithmic Beta in System to use the algorithmic engine without a bank. Invalid or damaged banks are reported separately. Offline processing does not repeatedly rebuild an identical failed request.

The System menu also contains Field Motion, Display Level, Theme, Algorithm, and Model Status. The selected display level, theme, engine mode, motion setting, editor width, and four quick-preset assignments are shared by all instances and stored in the user's application settings. Input Gain, Wet Mix, and reverb parameters are stored per instance in the DAW project.

## Edit in 0.5.5

Both algorithmic modes use the existing measured early calibration (32 Early Select settings, early EQ, Early Rolloff and VLF) and feed eight delayed voices into the late input. Early/Reverb Mix now independently sets early and late levels. Pre Delay and the delay voices affect only the late path. Delay Time and Delay Mod need Delay Level above Off. Both modulation controls require Motion. Crossover controls have their full effect when the corresponding multiplier differs from unity.

Lab 05 uses the fitted modal groups and bass data in Lab05/P1–P8. The late network changes line lengths and propagation time with Size, all-pass coefficients with Diffusion and orthogonal mixing with Density. Feedback shelves use RT, LF/HF multipliers and crossovers. Bass pole decay follows RT and LF. Rolloff uses the legacy calibrated filter, and VLF Cut scales the LF contribution. Algorithmic Beta retains its modal decay and frequency controls.

The measured profiles include some early energy. Their separation, size scaling, delay distribution and combined control response are approximations. The new split changes the sound of existing algorithmic presets. Impulse is unchanged. Tests/EditTests.cpp checks one-at-a-time parameter response, isolation, disabled controls and block sizes, not null depth against hardware.

## Presets

The preset browser contains the six factory banks, the Lab bank, and a 50-slot User bank. Clicking a preset loads it; **Reg** opens a recall confirmation. **Store** saves the current settings into User. Enter a name in the popup or leave it blank to use the next `User Preset N` name. Right-click a preset in the browser to assign it to one of the four persistent quick-preset buttons.

The Early/Reverb Mix control follows the device's 41 positions and displays the pair, from `0/20` through `20/20` to `20/0`.

Hardware parameter controls snap to decoded discrete SysEx steps (including crossover, rolloff, predelay, reverb-time, and multiplier tables); unsupported in-between values are not shown as editable hardware settings.

## Impulse bank installation

Copy the `Bank` folder from the release archive to:

- Windows: `%APPDATA%/Rainline/R7/Bank`
- macOS: `~/Library/Application Support/Rainline/R7/Bank`

Alternatively set `RAINLINE_R7_BANK` to the Bank directory. The Algorithmic Beta mode does not require the bank.

## 0.5.3 audit

See [the audit report](AUDIT-0.5.3.md) for fixes, coverage, and remaining limitations. Global System controls are not DAW-automatable; the reverb parameters, Input and Wet remain per-instance.

## Build

Use CMake and JUCE, as configured in `CMakeLists.txt`. GitHub Actions builds Windows x64 and macOS universal packages, runs the DSP/processor regression suite (including null tests against the frozen 0.5.0 convolution implementation), and packages the measured bank with the release artifact. Build artifacts are available on the workflow run page.
