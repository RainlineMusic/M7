# R7 Verb Lab 05

Standalone research VST3 for stereo tracks on Windows x64 AVX2/FMA and macOS Apple Silicon. Install alongside R7 Verb. Eight static profiles, no external bank, no measured audio in the renderer. 32 to 192 kHz, internally 96 kHz. Full wet by default. Input trims the effect send. Tail sets the FDN return and Decay scales its feedback time. Early Base has no FDN return. The controls do not reproduce the entire M7 parameter space. Profiles are recalled as a plug-in parameter. Double-click a knob to restore its default. No modulation. Experimental build, no signing or notarization.

Configure from repository root with cmake -S Lab05 -B build -DJUCE_DIR=/absolute/path/to/JUCE using JUCE 8.0.12. Build R7FormatSmoke in Release and run ctest. render.cpp is a separate raw stereo f32 test driver, run in this folder with arguments profile (1-8), rate and block size.

The original six profiles are from Lab 04. Profiles 7 and 8 use only clicks from separate late/early sessions for calibration. No source audio, IR playback or convolution reverb. Fixed-rate conversion uses a bandlimited interpolator. Binary mode data records group delays, time constants, pole frequencies and complex weights. LF files contain low resonator parameters.
