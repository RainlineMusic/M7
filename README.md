# R7 Verb 0.4.0

Rainline Music stereo reverb plugin. The interface is based on the theme-enabled branch.

## Algorithm selection

Open System, use the arrows to find Algorithm, turn Adjust and press Enter.

- Old: the original v0.3.1 algorithmic DSP.
- New: an experimental recursive modal algorithm. The preset controls use provisional mappings; performance and sound may vary by preset and sample rate.
- Impulse: the original v0.1.1 bank-based convolution engine.

The selected mode and editor size are retained in the DAW session. Preset recall retains the selected mode.

Impulse recalculates the final parameter setting after 400 ms of inactivity. The previous wet engine continues playing while the worker prepares the new one. A 50 ms crossfade applies the completed setting. Decoded anchor caching is bounded to 32 MiB per instance. Offline rendering uses the requested setting synchronously.

## Impulse bank installation

Use the Bank folder included in the build archive. Copy it to:

- Windows: `%APPDATA%/Rainline/R7/Bank`
- macOS: `~/Library/Application Support/Rainline/R7/Bank`

Alternatively set `RAINLINE_R7_BANK` to the Bank directory. Old and New do not require the bank. A missing Bank is reported in System / Model status.

## Build

Use CMake and JUCE, as configured in CMakeLists.txt. The GitHub Actions workflow builds Windows x64 and macOS universal packages and retrieves the existing bank from the original repository revision. Build artifacts are available on the workflow run page.
