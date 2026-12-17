# Rainline R7 Verb 0.9.2 RC3

Fresh instances and host parameter resets use Halls 11 / Gold Hall. Existing session edits are retained. For sessions saved with incorrect startup values, explicitly recall Halls 11 after checking automation.

Stereo convolution reverb for Windows x64 (VST3, AAX Developer, standalone) and macOS Universal (VST3, AU, AAX Developer, standalone). This branch keeps the R7 plug-in ID, 148 factory programs, seven Lab reference programs, 50 User slots, registers and themes. Back up your session and previous binary before testing. Projects previously using Lab 05 or Algorithmic Beta now play through convolution and will sound different. Those two controls and engines have been removed.

## Install

Extract both the Actions download and its inner zip. Quit your host and copy the complete Bank directory to one of these locations.

- Windows — %APPDATA%/RainlineMusic/R7 Verb/Bank
- macOS — ~/Library/RainlineMusic/R7 Verb/Bank

The manifest.tsv file must be directly inside Bank. The packaged bank includes Extra. Check that Bank/Extra/extra.tsv exists. Leave the base files intact. An existing RAINLINE_R7_BANK environment variable pointing to a valid bank takes priority. The standalone app can also find a nearby Bank directory.

Copy the VST3 bundle to the system VST3 folder, or the AU component to ~/Library/Audio/Plug-Ins/Components on macOS. Launch the host and rescan. Do not install two versions of R7 with the same ID. These are test builds without a signed installer or Apple notarization.

## Verify

Open System, select Impulse Bank and press Enter to reload. Measured indicates a direct coherent capture. Interpolated indicates estimated components or edits. Motion uses a second true-stereo response with a moving envelope, estimated from repeated shots where available. It cannot reproduce the device's exact modulation phase.

Preset recall bypasses the 160 ms edit settling interval. Allow the status to settle before recording. The last short response can be reused after a reset. Real-time changes use a 50 ms smooth crossfade after the incoming field has received audio for Pre Delay plus 25 ms (150 ms for an unchanged preset). Motion Off omits the second convolution after the rebuild. Offline rendering prepares the requested kernel synchronously. Rapid parameter automation can be expensive and may sound different from real-time playback.

If no valid kernel loads, the wet portion is silent and bypass still passes dry audio. A failed real-time update keeps the last working response and displays an error. Check the bank location, restore missing files, then press Enter on Impulse Bank. Missing banks also retry automatically during real-time operation.

## Validation

Actions restores the original bank from the pinned repository revision, checks SHA-256, exercises factory programs, the 18 Edit controls, the missing-bank path, processor state and VST3 loading, and runs AU validation on macOS. The numerical convolution comparison uses the frozen 0.5.0 convolution implementation with the same kernels. It does not measure agreement with hardware. CI verifies Extra and its six direct captures before packaging. The AAX bundle is checked for its binary and architecture. AAX Developer requires a developer host. Commercial Pro Tools requires PACE signing, which is not configured in this build.

R7 Verb checks a VERB key online or imports a signed .verblicense for this computer. The seven-day trial requires consent and periodic connectivity. Without a valid permit the signal passes through dry. In System select Activation and click the display to upgrade a trial.
Settings live in RainlineMusic/R7 Verb.settings beside the R7 Verb folder. The previous bank location remains a fallback.
