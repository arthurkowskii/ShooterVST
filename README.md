# Shooter Kit (ShooterVST)

A VST3 instrument for fictional video-game weapon sound design. One MIDI note
fires one sample from every non-empty playlist at the same instant: the four
fixed defaults **Transient**, **Kick**, **Mech**, **Tail**, plus up to twelve
named custom playlists. Holding the note repeats the whole volley at an
adjustable rate; releasing it stops new hits and lets existing tails finish.

Status: v0.3.2. Linux and Windows builds have been verified with native tests,
a VST3 host probe, and editor snapshots. The plugin is distributed as a VST3
bundle, without an installer.

## Behaviour

- Any MIDI note-on triggers the next sample of every non-empty playlist
  simultaneously, at the exact note-on sample offset.
- Each playlist advances independently round-robin and wraps. Empty playlists
  are skipped and do not advance.
- `Hold Repeat` on (default): while the note is held, another hit is fired every
  `1 / Repeat Rate` seconds. `Repeat Rate` is 0.5 to 30 hits per second and does
  not change sample pitch or playback speed.
- `Hold Repeat` off (one-shot): one hit per note-on.
- Note-off stops new hits for that note; already-started samples play to their
  end. All-notes-off / all-sound-off MIDI messages are honoured.
- Up to 128 concurrent sample voices; oldest voice is stolen when exceeded.
  Nothing is allocated, locked or read from disk in `processBlock`.
- Drag WAV/AIFF/FLAC/OGG files onto a lane, or use `+` / the lane header menu.
- Four default lanes are always present and cannot be renamed or removed.
  **+ CUSTOM** adds a named lane; custom lanes can be renamed and removed from
  their header menu. The total is capped at **16 playlists** (4 + 12).
- Lanes have a fixed readable width and the strip scrolls horizontally; they are
  never squeezed to fit.
- Selection: plain click selects one sample, `Shift` selects a contiguous range
  (including across lanes), `Ctrl` toggles individual samples. Every selected
  row carries an outline, left bar, `>` marker and bold name; selection never
  relies on colour alone.
- The lower sample editor edits selected entries non-destructively: Start/End
  trim handles (single selection only), Tune in semitones, Reverse, Pan, Level
  in dB, polarity invert and L/R swap. Multi-selection shows the count and each
  differing parameter as the word `MIXED`; a batch edit changes only the control
  being touched and updates the store once.
- Edits are per entry, even when two entries reference the same file. They are
  stored on the message thread and copied into voices at trigger time, so a
  running voice is never modified and the next trigger uses the new settings.
- Audio files are decoded with native channel count (1 or 2). New entries play
  true stereo; L/R swap is audible. v0.1 states migrate with neutral edit
  settings and keep their original channel-0-only playback until L/R swap is
  explicitly used, which also promotes that entry to native stereo.
- Playlist names, order, data, per-entry edits, lane mix, racks and the whole
  plugin state are saved and restored. Missing files are labelled `[missing]`,
  counted in the lane header and named in the sample editor.
- Up to 120 s per sample. Absolute paths are stored.

No Key Range: any MIDI note always fires the kit, matching the VST3 instrument
identity and automation IDs from v0.1 (`holdRepeat`, `repeatRate`, `gainDb`).

## Mixer and bottom FX chain strip

Each lane has a **VOL** (volume, -60 to +12 dB, default 0 dB = unity) and
**PAN** (balance, default C = unity) row between its sample list and its
`+` / `CLEAR` footer.

Routing is:

```
per-entry edits -> voices summed into a stereo lane buffer
                -> lane insert chain -> lane volume/pan -> master gain
```

Neutral values (0 dB, centre, empty chain, global gain 0 dB) reproduce the v0.2
signal path with no extra gain. Lane volume/pan are smoothed, so a tail that is
already sounding follows a mixer move without clicks.

The **FX CHAIN** strip sits at the very bottom of the editor, under the sample
editor, and always shows the chain of one lane. That lane is the last playlist
clicked above: its header, its empty body and any sample row all select it, and
a `Shift` or `Ctrl` sample click selects it too. The lane is marked by an `FX`
badge and an outline, and the strip repeats its name in a compact read-only
`FX CHAIN / <LANE>` label. There is no second lane selector inside the strip,
so the top lanes are the only selector and the association is never
colour-only.

The strip draws the chain as adjacent device cards, left to right in signal
order, with the controls inside each card, like a compact device strip:

- Card header: effect name, `ON` / `BYP`, `<` / `>` to move the device earlier
  or later, and `X` to remove it. Clicking a card selects it (`> ` prefix and
  outline). No floating inspector and no menu-only actions.
- Card body: one knob per parameter with its name and its current value. Values
  are readable in place; a knob never depends on a separate pane.
- `+ ADD FX` is the last card in the chain. It lists the five native processors
  and appends one with a single click, including on an empty chain. An appended
  card is selected and revealed; the strip scrolls horizontally when the chain
  is wider than the window, and cards keep a fixed readable width instead of
  being squeezed.

Every lane owns an independent chain (including every custom lane), empty by
default, up to eight inserts. Chains follow the lane, not the row index: after
deleting a lane or loading a preset the strip re-resolves the edited lane by its
stable lane id and falls back to lane 0 with the header label and badge updated.
Selection of samples is untouched by chain actions.

### Native processors

All five are original implementations written for this project. They are not
ports, wrappers, presets or clones of any commercial product.

| Effect | Controls | Implementation |
|---|---|---|
| Transient Shaper | Attack, Sustain, Sensitivity | fast/slow envelope difference, gated and gain-smoothed |
| Disperser | Amount, Frequency, Mix | six cascaded first-order all-pass stages per channel (phase dispersion; magnitude-flat wet path) |
| 3-Band EQ | Low gain/freq (low shelf), Mid gain/freq (peak), High gain/freq (high shelf) | RBJ biquads, coefficients clamped per sample rate |
| 3-Band Comp | Depth, Mix, Speed | exact-sum 3-band split, per-band upward and downward envelope gain, bounded |
| Saturation | Drive, Mix | normalized tanh with DC blocker, unity dry at Mix 0 |

DSP state is preallocated per lane/slot and reset by the audio thread when a
slot is removed or retyped. Slots carry stable ids, so reordering never moves
filter memory into another effect. Chains and lane order use fixed triple
buffers published by an atomic index and acknowledged by the audio thread: no
allocation, free or timer-based reclamation happens for chain changes.

## Presets (internal library)

The header preset bar is independent of the host/REAPER:

- **SAVE AS** stores the complete kit: sample paths (by reference), per-entry
  edits, playlist names/order/lane ids, volume/pan, all insert chains and their
  parameters, plus the global controls (`holdRepeat`, `repeatRate`, `gainDb`).
- **LOAD** applies the selected preset. **REFRESH** rescans the folder.
- Presets live under the app data directory:
  `<appData>/ShooterKit/Presets/<Collection>/<Name>.shkpreset`.
  Collections are sub-folders and are typed in the Save dialog.
- Files are versioned XML, validated before load and written through a
  temporary file then atomically moved into place. Nothing here runs on the
  audio thread.
- Saving never overwrites silently: if the name exists, a numbered copy is
  created (`Name 2`, `Name 3`, ...).
- A corrupt, wrong-version or missing preset is rejected before any state is
  applied, so the current kit stays intact. A preset whose sample path no longer
  exists still loads, and the entry is explicitly marked `[missing]`.

No copyrighted samples are bundled. No third-party code or asset is loaded at
runtime.

## Layout

```
src/Dsp.*             five native insert processors, descriptors, bounded state
src/Engine.*          RT sampler + per-lane buffers, chains, mixer, master
src/Selection.h       GUI-free selection model and mixed-value aggregation
src/PlaylistStore.*   playlists, stereo decoding, edits, racks, mix, state v3
src/PresetLibrary.*   validated, atomic preset files in app-local collections
src/Processor.*       VST3 processor, parameters, state, preset API
src/PluginEditor.*    lanes, mixer rows, bottom FX device strip, sample editor, preset bar
src/Entry.cpp         plugin factory
tests/TestMain.cpp    DSP, routing, racks, presets, migration, legacy audio, editor layout/gestures
tests/fixtures/       actual v0.1 state XML used for migration verification
tools/HostProbe.cpp   headless VST3 load / MIDI / state / identity probe
tools/EditorSnapshot.cpp  renders the editor to a PNG (single/multi/empty/min)
```

## Build

Requirements: CMake 3.22+, a C++17 compiler, JUCE 9 checkout. The `JUCE` source
tree is not vendored here; pass its path:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DSHOOTER_JUCE_DIR=/path/to/JUCE
cmake --build build --parallel
cmake --build build --target ShooterVST_VST3 --parallel
```

The VST3 is written to
`build/ShooterVST_artefacts/Release/VST3/Shooter Kit.vst3` (Linux `.so`,
Windows `.vst3` with the same bundle layout).

### HTML editor repair preview (0.3.12)

Pass `-DSHOOTER_WEB_EDITOR=ON` in a separate build directory to compile the
approved OpenVST artwork into the VST3. The checked-in HTML is the exact
`.hermes/prototypes/shooter-kit.html` from OpenVST commit `a748cf7`.
`ui/native-bridge.js` connects the design to the native processor rather than
running the prototype's demo player or browser preset storage. The unflagged
0.3.6 build continues to use the native JUCE controls.

On Linux this requires `webkit2gtk-4.1` and `gtk+-x11-3.0` development packages.
On Windows it requires the Edge WebView2 runtime and Microsoft WebView2 SDK
(`-DJUCE_WEBVIEW2_PACKAGE_LOCATION=/path/to/parent/of/sdk-package`). If the
platform backend is unavailable, the plugin uses the 0.3.6 editor.
The approved CSS requests Satoshi from Fontshare; offline it uses its fallback.

This is a preview, not a drop-in replacement for the installed Library build.
Drop WAV, AIFF, FLAC or Ogg files onto a playlist (up to 32 MiB per file).
Dropped files are copied into Shooter Kit's local `Imported Audio` folder so
projects can reopen them. **+ Add** still references the original file directly.
The host adapter uses a fluid layout at a minimum 900 x 720, without shrinking
the entire page. The sample row is sized from its real editor controls (196 px
at 900 x 720), and the FX strip reserves the height of its 190 px cards plus the
horizontal scrollbar. Extra height goes to the playlist deck first, then to the
sample and FX faces. Only overflowing playlists and FX chains scroll; the empty
chain no longer forces a scrollbar. The version shown in the kit bar comes from
`JucePlugin_VersionString` through the native snapshot, not a JavaScript
constant. **Hold to fire** gates the native
kit engine (all lanes, edits, FX and mixer), with an independent **Repeat while
held** checkbox. Release, focus loss, editor destruction and a one-second
heartbeat timeout stop new shots, leaving existing sample tails to finish.
The host must keep processing the instrument for audition to sound.
Single-sample local audition is still unavailable. Demo-only controls without
a native equivalent remain disabled; this is not yet full feature parity.

## Verification

`python3 tests/check_web_asset.py` verifies the original artwork. Run
`python3 tests/check_web_bridge.py` to exercise the adapter in Chrome against
stubbed JUCE IPC. `SHOOTER_SHOTS=/path python3 tests/check_web_screens.py`
captures intentional single, multi, empty and full-chain states after the
adapter reports ready at the emulated viewport; it requires the Python
`websockets` package for the CDP screenshot. For an actual Linux REAPER UI capture run
`bash tools/capture-web-reaper.sh /path/to/reaper /path/to/Shooter\ Kit.vst3 /path/to/output.png`
with `TMPDIR` set to scratch. The script starts an isolated REAPER profile and
never modifies the running REAPER session.

```sh
./build/shooter_tests
./build/shooter_host_probe "build/ShooterVST_artefacts/Release/VST3/Shooter Kit.vst3"
xvfb-run -a ./build/shooter_editor_snapshot artifacts/editor-v031-single.png single
xvfb-run -a ./build/shooter_editor_snapshot artifacts/editor-v031-multi.png multi
xvfb-run -a ./build/shooter_editor_snapshot artifacts/editor-v031-empty.png empty
xvfb-run -a ./build/shooter_editor_snapshot artifacts/editor-v031-min.png min
```

`shooter_tests` generates WAV fixtures in the temp directory and checks
simultaneous starts, independent round-robin, exact repeat intervals, note-off
tails, one-shot mode, empty-lane skipping, MIDI sample offset, source sample-rate
duration, stereo preservation, L/R swap, legacy mono, invert/pan/level, pitch,
reverse, trim, next-trigger semantics, custom playlist rules, per-entry edits,
batch atomicity, selection, v2/v3 save/restore, v0.1 and v0.2 migration, the five
processors (neutral, extreme, NaN/Inf, block partition, sample rates), lane
mixer, chain routing and bypass, lane removal isolation, and preset round-trip,
recall, non-overwrite and rejection paths.

`shooter_host_probe` loads the built bundle through JUCE's VST3 hosting code,
instantiates it, sends MIDI, renders blocks, round-trips its state and prints the
plugin identity/version.

## REAPER recipe (Windows)

1. Copy `Shooter Kit.vst3` to `%LOCALAPPDATA%\Programs\Common\VST3\`.
2. In REAPER: insert a new track, arm it, and add **Shooter Kit** as an
   instrument (rescan VST3 if needed). Enable record monitoring.
3. Drag a few WAVs into the fixed lanes, use **+ CUSTOM** for more. Play MIDI
   notes: each note triggers one file per non-empty lane. Hold for repeats;
   release to stop.
4. Set **VOL** / **PAN** per lane. The bottom **FX CHAIN** strip follows the last
   lane you clicked above: add inserts with the `+ ADD FX` card, edit parameters
   on the cards themselves, and use each card's `ON` / `BYP`, `<` / `>` and `X`
   header controls.
5. Save and reopen the project to confirm lanes, names, edits, mixer, chains and
   rate restore. Use the header preset bar for kits you want to reuse across
   projects.

## Known limits

- v0.1 entries keep left-only playback until L/R swap is used; this is the
  deliberate migration path for bit-identical v0.1 audio.
- Absolute sample paths are stored; moving a sample file marks it missing.
  Presets reference samples, they do not copy them.
- Decoded samples stay in memory until the plugin instance is destroyed.
- Loading a preset (or project state) resets active voices and lane DSP; this is
  deliberate so no old tail or filter state can leak into the new kit.
- Presets are organised by folder on disk; moving a preset between collections
  is a file operation. The Save dialog chooses the collection.
- Rows can be added/removed but not drag-reordered. Inserts are reordered with
  each card's `<` / `>` header controls, not by dragging.
- 16 playlists and 8 inserts per lane are fixed, documented limits. The editor
  refuses to shrink below 1120 x 800 so cards and knobs stay legible.
- Candidates are unsigned developer builds with no installer.
