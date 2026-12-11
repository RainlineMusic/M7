# R7 Verb 0.5.3 engineering audit

Scope: processor lifetime and real-time/offline handover, state and legacy migration, shared preferences, bank loading, editor interactions, DSP paths and CI. Base: 303257e (successful Windows build). Both audio engines retain the 0.5.2 DSP algorithms and coefficients; the bank is unchanged.

## Fixed

- Processor lifecycle: reject unsupported rates, safely pass audio through before preparation/after release; clear stale engine and meter status on release. The host must serialize prepare/release/process as required by the JUCE contract.
- Offline: memoize failed construction by mode and parameters instead of rebuilding on each block; stop an in-progress realtime crossfade when entering offline processing. Worker re-evaluates the request when returning realtime, and discards completed work if the host switched to offline. A new parameter selection or prepare retries a failed request.
- Bank: use native Unicode filesystem paths on Windows; distinguish missing bank from preparation failure. Error message no longer hides System/Edit/Store/Recall menus, so users can select Algorithmic Beta without a bank. Existing explicit dry pass-through on missing bank is retained (on sends this means a dry feed until fixed).
- Audio: non-finite input is excluded from DSP state and output mixing during valid processing; finite normal signals retain the same DSP. Parameter writes and restored scalar state are bounded and finite.
- Project state: correct legacy Early/Reverb Mix migration to the physical 0–40 range expected by APVTS; global System values are reflected in saved state rather than stale per-instance copies. Global system controls are marked non-automatable; Input, Wet, Power and reverb parameters remain per-instance. Editor size remains global.
- User presets: sanitize delimiter in names, check actual slot validity instead of comparing its label, recall targets the loaded preset. Prevent redundant window-size preference writes.
- CI: previous Windows hang was isolated to VST3 load/unload; retain the successful lifetime fix and step output. Test 90 s max, job 15 min max, cancellation of superseded jobs, additional no-bank run, VST3 reprepare at 48 kHz/127 and 96 kHz/2048.

## Verification

- Existing CoreTests: 44.1/48/88.2/96/192 kHz, 148 factory presets, modal block invariance, Deep Stone spectral regression and stress tests passed locally in 37.37 s.
- Processor tests added for physical legacy state migration, global system value visibility, delimiter-containing User preset, processing after release, realtime-to-offline engine handover and missing-bank state. CI runs all four original test targets plus no-bank processor test. Windows and macOS jobs are the native build gates; the environment used for the local audit is Linux, not Ableton.

## Limitations and follow-up risks

- Algorithmic Beta is a fitted modal approximation, not the original M7 topology. Early Select, Early Rolloff, Delay Time, Delay Level and Delay Mod do not have independent modeled paths in this engine; Early/Reverb Mix uses a combined gain. Its resonance/phase mismatch and CPU cost require separate DSP work; no sound-altering approximation was made in this audit.
- Impulse parameter interpolation is estimated between measured anchors, kernel preparation can consume memory and time, and rapid automation of kernel-changing parameters intentionally waits 400 ms in realtime. Offline rebuilding is synchronous; a failing bank is retried only after a new request or prepare.
- Both engines currently support stereo-in/stereo-out, not mono or surround. Host-specific editor scaling, plugin scanning, project restore and offline behavior need testing in actual DAWs; native smoke tests are not a full Ableton/Pro Tools certification. AAX is not built here.
- System settings are shared inside a plugin module and persisted on disk. Simultaneous separate DAW processes do not live-sync in-memory settings. User bank definitions are global, while the loaded parameter values themselves are preserved in project state.
- The worker can take time finishing an in-progress bank build before release; it never force-kills a thread holding DSP memory. This is bounded by the bank and host configuration, not a hard realtime operation. No claim of exhaustive absence of bugs is made.
