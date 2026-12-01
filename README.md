# Shooter Kit (ShooterVST)

A VST3 instrument for fictional video-game weapon sound design. One MIDI note
fires one sample from every non-empty playlist at the same instant: the four
fixed defaults **Transient**, **Kick**, **Mech**, **Tail**, plus up to twelve
named custom playlists. Holding the note repeats the whole volley at an
adjustable rate; releasing it stops new hits and lets existing tails finish.

Status: native editor build v0.3.6; WebView editor candidate v0.3.15. Linux and
Windows native tests, a VST3 host probe and editor snapshots cover the audio
engine. The 0.3.15 preset browser is verified in Chrome with stateful mocked
native IPC and native temp-root tests. The plugin is distributed as a VST3
bundle, without an installer.

## Behaviour

- Any MIDI note-on triggers the next sample of every non-empty playlist
  simultaneously, at the exact note-on sample offset.
- Each playlist has a real **Sequence** or **Random** mode. Sequence advances
  that lane's own round-robin cursor and wraps; Random draws uniformly from the
  lane on every hit (it may repeat the same sample consecutively) and leaves the
  sequence cursor untouched, so switching back resumes where it left. The mode
  is stored in project and preset state; states without the optional property
  restore as Sequence.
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
- Four default lanes are always present and cannot be removed. Any lane,
  including a default lane, can be renamed without changing its routing id;
  custom lanes can be removed with an explicit confirmation. The total is
  capped at **16 playlists** (4 + 12); names are case-insensitively unique and
  limited to 24 characters.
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
| Disperser (legacy model 0) | Amount, Frequency, Mix | six cascaded first-order all-pass stages per channel (phase dispersion; magnitude-flat wet path) |
| Disperser (measured model 1) | Amount (0..32 stages), Frequency (20..20000 Hz), Mix, Pinch (0.5..16 Q) | 0..32 cascaded RBJ all-pass biquads per channel, measured against the Kilohearts reference matrix; static model, not bit-identical |
| 3-Band EQ | Low gain/freq (low shelf), Mid gain/freq (peak), High gain/freq (high shelf) | RBJ biquads, coefficients clamped per sample rate |
| 3-Band Comp | Depth, Mix, Speed | exact-sum 3-band split, per-band upward and downward envelope gain, bounded |
| Saturation | Drive, Mix | normalized tanh with DC blocker, unity dry at Mix 0 |

DSP state is preallocated per lane/slot and reset by the audio thread when a
slot is removed or retyped. Slots carry stable ids, so reordering never moves
filter memory into another effect. Chains and lane order use fixed triple
buffers published by an atomic index and acknowledged by the audio thread: no
allocation, free or timer-based reclamation happens for chain changes.

## Presets (internal library)

The header **Presets** control opens a three-column browser inside the editor.
It is independent of the host/REAPER and never uses browser storage.

- **Collections** are one-level folders under
  `<appData>/ShooterKit/Presets/<Collection>/<Name>.shkpreset`. Empty folders
  are listed. Root-level `.shkpreset` files form the legacy **Unfiled**
  pseudo-collection; a real folder named Unfiled is shown as a distinct
  collection.
- **Save current as** stores the complete kit: sample paths (by reference),
  per-entry edits, playlist names/order/lane ids, volume/pan, all insert chains
  and their parameters, plus the global controls (`holdRepeat`, `repeatRate`,
  `gainDb`). A new name is required; an existing name returns a collision and
  only an explicit two-step **Replace existing preset** confirmation overwrites
  it. Nothing is overwritten silently.
- **Load** is explicit. Selecting a row shows details, tags, author and
  description without touching the current kit. A deliberate double-click or
  the **Load** button applies the native kit. Metadata edits, rename, duplicate,
  move and refresh never reload or reset the current kit.
- **Duplicate** creates a deterministic safe name (`Name Copy`, `Name Copy 2`,
  ...), preserving the complete kit and metadata. **Rename** and **Move** report
  collisions and preserve the existing files.
- **Tags**, **favorites**, **author** and **description** are stored in a
  backward-compatible `<METADATA version="1">` child of the preset XML. Files
  without it load unchanged. Tags are trimmed, deduplicated case-insensitively
  and limited to eight per preset.
- Search covers names, tags and authors. Tag chips, favorites, collection and
  sort compose, with explicit empty and no-results states. Sort orders are name,
  reverse name, most recent and collection. There are no fabricated factory
  banks: the library only shows presets that exist on disk.
- Files are versioned XML, validated before load and written through a
  temporary file then atomically moved into place. Nothing here runs on the
  audio thread.
- The editor only sees opaque native preset ids, never filesystem paths.
  Path traversal, separators, reserved Windows names and symbolic-link escapes
  are rejected natively.
- A corrupt, wrong-version or missing preset is rejected before any state is
  applied, so the current kit stays intact. A preset whose sample path no longer
  exists still loads, and the entry is explicitly marked `[missing]`.
- The current preset identity (opaque id, name and collection) is stored in the
  host state, so it survives project reopen and remains correct when two
  collections contain the same preset name.
- No delete action is provided. Preset operations never touch sample audio
  files.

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
src/WebEditor.cpp     WebView host adapter, native preset-browser IPC
ui/native-bridge.js   artwork-to-native adapter, firing/layout/import wiring
ui/preset-browser.*   three-column preset browser overlay (CSS + JS)
tests/TestMain.cpp    DSP, routing, racks, presets, migration, legacy audio, editor layout/gestures, preset library/browser
tests/fixtures/       actual v0.1 state XML used for migration verification
tests/check_preset_browser.py  stateful Chrome DOM/layout/preset-browser regression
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

### HTML editor preset browser (0.3.15)

Pass `-DSHOOTER_WEB_EDITOR=ON` in a separate build directory to compile the
approved OpenVST artwork into the VST3. The checked-in HTML is the exact
`.hermes/prototypes/shooter-kit.html` from OpenVST commit `a748cf7` and remains
byte-identical. `ui/native-bridge.js` connects the design to the native
processor rather than running the prototype's demo player or browser preset
storage. `ui/preset-browser.js` and `ui/preset-browser.css` add the native
preset browser overlay; all four assets are compiled into the binary data
resources.
The unflagged 0.3.6 build continues to use the native JUCE controls.

On Linux this requires `webkit2gtk-4.1` and `gtk+-x11-3.0` development packages.
On Windows it requires the Edge WebView2 runtime and Microsoft WebView2 SDK
(`-DJUCE_WEBVIEW2_PACKAGE_LOCATION=/path/to/parent/of/sdk-package`). If the
platform backend is unavailable, the plugin uses the 0.3.6 editor.
The approved CSS requests Satoshi from Fontshare; offline it uses its fallback.

This is a preview, not a drop-in replacement for the installed Library build.
The 0.3.15 candidate keeps the 0.3.12 native layout repairs and **Hold to fire**.
Drop WAV, AIFF, FLAC or Ogg files onto a playlist (up to 32 MiB per file).
Dropped files are copied into Shooter Kit's local `Imported Audio` folder so
projects can reopen them. **+ Add** still references the original file directly.
The host adapter uses a fluid layout at a minimum 900 x 720, without shrinking
the entire page. **Playlists**, the single **Presets: <current>** opener and the
native version sit on the same horizontal line as the **Shooter** title; the
previous second toolbar row is gone. The gained vertical room goes to the
playlist bodies, not to an empty header or larger FX cards. The visible FX
explanatory footnote is removed while the FX panel bottom remains checked. The
sample row is sized from its real editor controls (196 px at 900 x 720), and the
FX strip reserves the height of its cards plus the horizontal scrollbar. Only
overflowing playlists and FX chains scroll; the empty chain no longer forces a
scrollbar. The version shown in the title line comes from
`JucePlugin_VersionString` through the native snapshot, not a JavaScript
constant. Mouse clicks no longer draw the web-like focus ring around knobs;
keyboard Tab still draws the designed ring. Text fields keep their normal
caret and focus outline. The knob indicator uses one explicit band metric
(`--ring`, 2..4 px) for every knob size, and the cap is inset by exactly that
band; the cap's old 5 px downward shadow no longer makes the inactive track
look thinner than the dark arc. The position tick keeps its 2 x 4 px shape and
gains a 1 px light halo so it reads on both the light track and the dark arc.
**Hold to fire** gates the native
kit engine (all lanes, edits, FX and mixer), with an independent **Repeat while
held** checkbox. Release, focus loss, editor destruction and a one-second
heartbeat timeout stop new shots, leaving existing sample tails to finish.
The host must keep processing the instrument for audition to sound.
The decorative **Full kit / Post-FX** cadence caption and its row are removed;
the gate, the real status region and **Repeat while held** remain.
Single-sample local audition is still unavailable. The lane **Offset** knob is
0..3000 ms with a 1 ms step, reads `ms` below one second and seconds above,
and its pointer drag, keyboard steps and progress arc all use that native
range. The snapshot exposes `offsetMs` and `mix` index 2 routes directly to
`PlaylistStore::setPlaylistOffsetMs`; the backend clamps finite values to
0..3000 ms and rejects non-finite input. Rendered audio is checked at 1500 ms
and at the 3000 ms endpoint, and the same values round-trip through project
state and presets.
Playlists are real native objects in this editor: the title-line **+** control
and the **Playlists** panel create a custom lane; **Rename playlist** works for
base and custom lanes; **Remove custom playlist** is explicit, custom-only and
states that the audio files stay on disk. Names are trimmed, unique
case-insensitively, at most 24 characters, and the native refusals (duplicate,
empty, too long, 16-playlist limit) appear in the form instead of silently
succeeding. Renaming keeps the lane id, samples, edits, mixer, offset and FX
chain; project and preset round-trips are tested in fresh instances. Create
returns focus to the new lane title, rename returns it to the renamed lane, and
cancel returns it to the Playlists trigger; the flow uses no `window.prompt` or
`window.confirm`. Each lane header shows a native **Sequence/Random** select.
Changing it calls the store, refreshes the actual mode from a snapshot, reverts
and reports a native refusal, and keeps the value readable as text rather than
relying on colour. The deck scrolls internally at 16 playlists; the page itself
keeps no horizontal or vertical scrollbar.
Disperser cards
are model-aware: legacy slots keep the original three controls and ranges,
new Add FX slots use the measured model with Amount, Frequency, Mix and Pinch.
Frequency uses the `20 * 1000^normalized` logarithmic gesture and Pinch uses
`0.5 + 15.5 * normalized^4`; native values are units, never normalized. The
measured static model is not bit-identical to the commercial reference (worst
active RMS relative `2.55285792e-5` in the 23-case matrix) and no exact identity
is claimed. Demo-only controls without a native equivalent remain disabled.

## Verification

`python3 tests/check_web_asset.py` verifies the original artwork. Run
`python3 tests/check_web_bridge.py` to exercise the adapter in Chrome against
stubbed JUCE IPC. `python3 tests/check_web_input.py` drives real CDP pointer and
keyboard events through the Offset (0..3000 ms) and Cadence (0.5..30 Hz) knobs,
including the 100 ms crossing and the native IPC round-trip.
`python3 tests/check_preset_browser.py` exercises the full
browser with a stateful native mock at 900x720, 1130x820 and 1500x1000 and
writes ready-state screenshots to `../preset-browser-shots/` by default
(override with `SHOOTER_PRESET_SHOTS`); its `Fixture Preset ...` rows are test
fixtures, not user presets. `SHOOTER_SHOTS=/path python3 tests/check_web_screens.py`
captures intentional single, multi, empty, full-chain, title-line header,
isolated measured-Disperser and mixer-value states after the
adapter reports ready at the emulated viewport; it requires the Python
`websockets` package for the CDP screenshot. For an actual Linux REAPER UI capture run
`bash tools/capture-web-reaper.sh /path/to/reaper /path/to/Shooter\ Kit.vst3 /path/to/output.png`
with `TMPDIR` set to scratch. The script starts an isolated REAPER profile and
never modifies the running REAPER session.

```sh
SHOOTER_DISPERSER_REFERENCE_DIR=/path/to/kilo-reference-data/matrix \
  SHOOTER_DISPERSER_MANIFEST=/path/to/manifest-initial-system.json \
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
recall, non-overwrite and rejection paths. The 0.3.14 additions cover empty
collections, create/rename/move, duplicate/collision safety, tags/favorites,
legacy files without metadata, duplicate names across collections, current
identity across host-state reopen, traversal/symlink rejection, measured
Disperser preset round-trip (legacy model 0 and measured model 1 with all four
parameters), model-aware native card controls and out-of-range clamping through
the real PlaylistStore descriptor. The 0.3.15 additions cover built-in playlist
rename with immutable lane ids and preserved samples/edits/mixer/offset/FX,
validated create/rename error codes, name resolution after project and preset
restore (including swapped base names), rendered 1500 ms/3000 ms offset audio,
repeat intervals at 30 Hz, 12 Hz and 9.6 Hz (33.3, 83.3 and 104.2 ms), and
native Sequence/Random: exact sequence wrapping, bounded random draws from
distinct fixtures, per-lane independence, cursor preservation across a mode
switch, offset/repeat/preview hits and project/preset restore. The 23-case
Kilohearts matrix runs only when `SHOOTER_DISPERSER_REFERENCE_DIR` and
`SHOOTER_DISPERSER_MANIFEST` are set; a missing matrix prints a skip and does
not count those cases. The Linux suite passed 2,238 checks without the matrix;
the Windows MSVC suite passed 2,285 checks with all 23 reference cases. The
Windows host probe also passed against the installed 0.3.15 bundle. These
checks do not validate the editor interactions or Explorer drag-and-drop
inside REAPER. The runner also passes under `ulimit -s 1024`; `Engine` keeps its
measured DSP banks on the heap and static-asserts a 64 KiB stack footprint.
`shooter_host_probe` calls `prepareToPlay (sampleRate, blockSize)` in the
required order.

`shooter_host_probe` loads the built bundle through JUCE's VST3 hosting code,
instantiates it, sends MIDI, renders blocks, round-trips its state and prints the
plugin identity/version.

## REAPER recipe (Windows)

1. Copy `Shooter Kit.vst3` to `%LOCALAPPDATA%\Programs\Common\VST3\`.
2. In REAPER: insert a new track, arm it, and add **Shooter Kit** as an
   instrument (rescan VST3 if needed). Enable record monitoring.
3. Use **+** in the WebView editor's title bar to create a playlist (or
   **+ CUSTOM** in the native fallback). Drag in a few WAVs and choose
   **Sequence** or **Random** in the WebView playlist. Play MIDI notes: each
   note triggers one file per non-empty lane. With repeat enabled, hold for
   repeats and release to stop.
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
- Collections are flat one-level folders; arbitrary nested trees are not
  offered. Presets can be moved between them from the browser. Preset deletion
  is not implemented, and preset operations never delete sample audio files.
- Rows can be added/removed but not drag-reordered. Inserts are reordered with
  each card's `<` / `>` header controls, not by dragging.
- 16 playlists and 8 inserts per lane are fixed, documented limits. The native
  JUCE editor keeps its 1120 x 800 minimum; the WebView editor supports
  900 x 720 and larger with per-column scrolling where needed. The native 0.3.6
  fallback displays `Sequence (fixed)` because it has no Random control; the
  WebView editor is the supported path for both modes.
- The 0.3.15 height rebalance gives the playlist deck priority: at 900 x 720 the
  sample editor is 184 px (104 px waveform) and the FX card is 180 px, which
  yields more visible sample rows than 0.3.14. Selecting a sample still shows
  its waveform and trim controls without overflow; the sample panel does not
  grow or shrink when selection changes.
- Random is a uniform per-hit draw, not a shuffle bag: the same sample can play
  twice in a row. Repeat, preview, MIDI and delayed offset hits all use the same
  per-lane generator; no allocation or lock is added to the audio callback.
- Candidates are unsigned developer builds with no installer.
