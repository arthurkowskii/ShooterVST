# Shooter Kit 0.4.0 | Web editor beta

Build from this snapshot with JUCE: `cmake -S . -B build -DSHOOTER_WEB_EDITOR=ON -DSHOOTER_JUCE_DIR=/path/to/JUCE` then `cmake --build build --config Release --target ShooterVST_VST3 shooter_tests shooter_host_probe -j1`. On Windows configure the WebView2 SDK package root as well. The native fallback is not the 0.4.0 UI. The older README is historical.

Layers > Save layer stores one of the first four playlists, including its file references, edits, mode, mix, offset and rack, in ShooterKit/Shooter Kit Layers beside Presets. Roles are positional even when renamed: Transient = Attack, Kick = Body, Mech, Tail. No sample copying. Lock affects Roll unlocked only. Apply patch replaces selected lanes; save the old kit first. Presets > Save As stores the result. No library undo or audition yet. Sample changes are decoded synchronously outside the audio callback.

Noir Print: parallel mono print with adjustable bandwidth, saturating transfer, and output filtering. Age narrows the band. Not a calibrated optical film emulator. Pulp ABC: dry, default Noir on Attack + Tail, then 15 dB / 92% / 100% on every lane. RMS matched, not perceptually matched.

Tested Linux x86_64 with native suite, VST3 probe, Chrome with simulated IPC. Windows and live REAPER not validated. No vendor Disperser comparison data present.
