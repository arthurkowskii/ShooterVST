/* Host adapter for the approved Shooter Kit artwork. The processor owns all edits. */
(() => {
 'use strict';
 const backend = window.__JUCE__?.backend;
 if (!backend) return;
 let serial = 0;
 const pending = new Map();
 backend.addEventListener('__juce__complete', ({promiseId, result}) => {
  const resolve = pending.get(promiseId);
  if (resolve) { pending.delete(promiseId); resolve(result); }
 });
 const call = (...params) => new Promise(resolve => {
  const resultId = ++serial;
  pending.set(resultId, resolve);
  backend.emitEvent('__juce__invoke', {name: 'shooter', params, resultId});
 });
 const unavailable = (control, label) => {
  control.disabled = true;
  control.title = `${label}: unavailable in this preview`;
 };
 const ref = row => [row.parentElement.closest('playlist-lane').nativeIndex, row.nativeIndex];
 const selected = () => [...state.selection].map(ref);
 const edit = (field, value) => call('edit', field, selected(), value);
 const hasFiles = dt => !!dt && (dt.types.includes
  ? dt.types.includes('Files') : Array.from(dt.types).includes('Files'));
 // Host layout is fluid, not a scaled poster. Keep text and hit targets at
 // native size; only lane lists and the FX strip scroll when they overflow.
 const hostStyle = document.createElement('style');
 hostStyle.textContent = `
 html,body{width:100%;height:100%;overflow:hidden}
 body{padding:0!important}
 /* Host layout is fluid, not a scaled poster. Minimums come from the panels'
    real content: the sample row must fit its editor controls, and the FX strip
    must fit a 190px card plus its horizontal scrollbar. Extra height goes to
    the playlist deck first, then to the sample and FX faces. */
 main{width:100%!important;max-width:none!important;height:100vh;margin:0!important;padding:clamp(5px,.8vh,8px) 12px!important;display:grid;--sample-plot:clamp(112px,17vh,168px);grid-template-rows:clamp(44px,6.4vh,56px) clamp(24px,3.1vh,26px) minmax(156px,1.7fr) minmax(min(242px,max(196px,calc(var(--sample-plot) + 72px))),.4fr) minmax(256px,.3fr);gap:clamp(5px,.8vh,8px);border-radius:12px}
 main>*{min-width:0;min-height:0;margin:0!important}
 main>.context,main>.preview-note{display:none}
 .masthead{min-height:0;padding:0 16px;align-items:center}
 .wordmark{font-size:clamp(32px,4.4vh,36px)}.byline{font-size:11px}
 .kit-bar{z-index:10;min-height:0}
 .plugin-version{margin-left:2px;font:600 10px/1 ui-monospace,monospace;letter-spacing:.08em;color:#4c525b;border:1px solid #b9c0c8;border-radius:6px;padding:3px 7px;background:#f4f5f7b8;white-space:nowrap}
 .deck{padding:clamp(5px,.8vh,8px) 10px;gap:clamp(8px,1.1vh,12px);overflow-x:auto;overflow-y:hidden;align-items:stretch}
 playlist-lane{display:flex;flex-direction:column;flex:1 0 174px;min-width:174px;min-height:0}
 .window{flex:1;min-height:0;grid-template-rows:40px minmax(0,1fr) clamp(20px,2.8vh,24px);border-radius:14px}
 .body{min-height:0;overflow-x:hidden;overflow-y:auto;padding:5px 8px}
 .lane-head{padding:4px 8px;gap:1px}.lane-head .title{font-size:18px}.lane-head .mode{font-size:10px}
 .footer{padding:3px 8px}.footer button{padding:1px 4px}
 .mix{height:clamp(58px,8.6vh,72px);min-height:clamp(58px,8.6vh,72px);padding:3px 4px 1px;align-items:end}.mix label{gap:2px;font-size:10px}.mix label:nth-child(2){font-size:11px}.mix .knob,.mix label:nth-child(2) .knob{--size:clamp(28px,3.9vh,32px)}
 .sample-islands{display:grid;grid-template-columns:minmax(0,1fr) clamp(168px,17%,230px);gap:10px}
 .sample-islands .sample-section{min-height:0;padding:8px 12px;display:grid;grid-template-columns:minmax(0,1fr) clamp(220px,22%,260px);grid-template-rows:20px 1fr 1fr 24px;column-gap:12px;row-gap:0;align-items:center}
 .wave-zone,.wave-zone sample-waveform,.sample-section .bar,.sample-section .tools{display:contents}
 .sample-section .file{grid-area:1/1;display:flex;min-width:0}
 .sample-section .wave-preview{grid-area:2/1/5;min-width:0;align-self:center}
 .sample-section .plot{height:var(--sample-plot);min-height:0;aspect-ratio:auto}
 .sample-controls{grid-area:2/2;grid-template-columns:1fr 1fr auto;padding:4px}
 .sample-controls [data-reverse]{grid-area:1/3}
 .sample-section .trim-tools{grid-area:3/2;display:flex;justify-content:space-evenly;padding:4px;border:0;border-radius:12px;background:#c5c5c8}
 .sample-section [data-audition]{grid-area:4/2;justify-self:center}
 .wave-status{grid-area:1/1/5}
 .sample-islands .cadence{display:flex;flex-direction:column;justify-content:center;align-items:center;padding:5px 6px;gap:3px}
 .cadence-knob .knob{--size:clamp(76px,11vh,112px)}.cadence-knob label{font-size:13px}
 .cadence label{font-size:11px}.cadence>label{display:flex;align-items:center;gap:4px;white-space:nowrap}.cadence-note{font-size:10px!important;margin:0!important}
 .cadence-status:empty{display:none}
 .fx{display:flex;flex-direction:column;padding:6px 8px;min-height:0}
 .fx-head{margin:0 7px 2px}
 .fx .fx-strip{--fx-face-height:190px;flex:1;min-height:0;overflow-x:auto;overflow-y:hidden;scrollbar-gutter:auto;padding:4px 6px 10px}
 .fx .fx-card{flex:0 0 211px;padding-top:5px}
 .fx .fx-add{flex:0 0 75px;min-height:0;padding:2px;align-items:start}
 .fx .fx-add summary{padding:4px 3px;font-size:9px}
 .fx .fx-add strong{width:26px;height:26px;margin:0 auto 3px;font-size:16px}
 .fx .fx-add-options{gap:2px;padding:0 2px 2px}
 .fx .fx-add-options button{padding:2px 4px;font-size:9px;line-height:1.3;min-height:18px}
 .fx .fx-add[open]{flex-basis:132px}
 .fx .plate{min-height:64px;height:64px}.fx .plate svg{height:30px}
 .fx .fx-knobs{margin-top:4px}.fx .fx-knobs .knob{--size:26px}
 .fx .fx-knobs label{grid-template-rows:26px auto auto}
 .fx .fx-knobs label.freq,.fx .fx-card[data-type=transient] .fx-knobs label:nth-child(n+3){grid-template-rows:20px auto auto}
 .fx .fx-knobs .fx-column .knob,.fx .fx-knobs .fx-column .freq .knob{--size:20px}
 .fx .fx-caption{margin-top:6px}.fx .footnote{font-size:9px;line-height:11px}
 @media (max-height:745px){
  main{padding:5px 12px!important;gap:5px;--sample-plot:112px;grid-template-rows:42px 22px minmax(160px,1.7fr) minmax(196px,.4fr) minmax(256px,.3fr)}
  .masthead{padding:0 12px}.wordmark{font-size:31px}.byline{display:none}
  .master-output label{grid-template-columns:auto auto;grid-template-rows:auto auto;align-items:center;justify-items:start;column-gap:5px;row-gap:0}
  .master-output label .knob{grid-row:1/3;--size:34px}
  .master-output .knob-name{font-size:10px}.master-output output{font-size:9px}
  .deck{padding:4px 8px;gap:8px}
  .window{grid-template-rows:35px minmax(0,1fr) 20px}
  .lane-head{padding:2px 8px;gap:0}.lane-head .title{font-size:16px}.lane-head .mode{font-size:9px}
  .footer{padding:2px 6px}.footer button{font-size:10px;padding:1px 3px}
  .mix{height:59px;min-height:59px;padding:2px 4px 0}.mix .knob,.mix label:nth-child(2) .knob{--size:26px}
  .body{padding:3px 8px}
  .cadence-knob .knob{--size:74px}
 }
 `;
 document.head.append(hostStyle);
 const laneOf = event => event.target instanceof Element ? event.target.closest('playlist-lane') : null;
 // External files are handled here, at the window capture phase, so the demo
 // drag handlers shipped inside the artwork never get to invent local rows.
 for (const type of ['dragenter', 'dragover'])
  window.addEventListener(type, event => {
   if (!hasFiles(event.dataTransfer)) return;
   const lane = laneOf(event);
   if (!lane) return;
   event.preventDefault();
   event.stopPropagation();
   event.dataTransfer.dropEffect = 'copy';
   lane.body.setAttribute('data-drop', '');
  }, true);
 window.addEventListener('dragleave', event => {
  if (!hasFiles(event.dataTransfer) || event.relatedTarget) return;
  document.querySelectorAll('[data-drop]').forEach(el => el.removeAttribute('data-drop'));
 }, true);
 window.addEventListener('drop', event => {
  if (!hasFiles(event.dataTransfer)) return;
  const lane = laneOf(event);
  if (!lane) return;
  event.preventDefault();
  event.stopPropagation();
  document.querySelectorAll('[data-drop]').forEach(el => el.removeAttribute('data-drop'));
  activate(lane);
  importDrop(lane, [...event.dataTransfer.files]);
 }, true);
 let dropping = false;
 async function importDrop(lane, files) {
  if (dropping) return;
  dropping = true;
  const failures = [];
  try {
   for (const file of files) {
    if (!lane.isConnected) break;
    try {
     if (!await call('drop-start', lane.nativeIndex, file.name, file.size)) throw Error('Unsupported file or over 32 MiB');
     for (let offset = 0; offset < file.size; offset += 65536) {
      const bytes = new Uint8Array(await file.slice(offset, offset + 65536).arrayBuffer());
      let binary = '';
      for (const byte of bytes) binary += String.fromCharCode(byte);
      if (!await call('drop-chunk', btoa(binary))) throw Error('Transfer failed');
     }
     if (!await call('drop-finish')) throw Error('Audio could not be imported');
    } catch (error) {
     await call('drop-cancel');
     failures.push(`${file.name}: ${error.message}`);
    }
   }
   await fxQueue;
   populate(await call('snapshot'));
   setStatus(failures.join(' / '));
  } finally { dropping = false; }
 }
 const updateGlobal = ([gain, hz, repeat]) => {
  if (!output.hasPointerCapture(globalDrags.get(output))) setInput(output, gain);
  if (!cadence.hasPointerCapture(globalDrags.get(cadence))) setInput(cadence, hz);
  repeatEnabled = repeat > .5;
  repeatToggle.checked = repeatEnabled;
 };
 const globalDrags = new Map();
 let repeatEnabled = true;
 const repeatLabel = document.createElement('label');
 const repeatToggle = document.createElement('input');
 repeatToggle.type = 'checkbox';
 repeatToggle.setAttribute('aria-label', 'Repeat while held');
 repeatLabel.append(repeatToggle, ' Repeat while held');
 previewButton.after(repeatLabel);
 repeatToggle.addEventListener('change', () => call('global', 2, Number(repeatToggle.checked), 'change'));
 previewButton.textContent = 'Hold to fire';
 previewButton.title = 'Play the complete kit through its native FX and mixer';
 document.querySelector('.cadence-note').textContent = 'Full kit / Post-FX';
 let fireHeld = false, fireHeartbeat = null;
 const fire = held => {
  if (held === fireHeld) return;
  fireHeld = held;
  previewButton.setAttribute('aria-pressed', String(held));
  call('preview', held);
  clearInterval(fireHeartbeat);
  fireHeartbeat = held ? setInterval(() => call('preview', true), 250) : null;
 };
 previewButton.addEventListener('pointerdown', event => {
  event.stopImmediatePropagation();
  if (event.button !== 0) return;
  event.preventDefault();
  if (event.isTrusted) previewButton.setPointerCapture(event.pointerId);
  fire(true);
 }, true);
 for (const type of ['pointerup', 'pointercancel', 'lostpointercapture'])
  previewButton.addEventListener(type, event => { event.stopImmediatePropagation(); fire(false); }, true);
 previewButton.addEventListener('keydown', event => {
  event.stopImmediatePropagation();
  if (event.code === 'Space' || event.code === 'Enter') { event.preventDefault(); if (!event.repeat) fire(true); }
 }, true);
 previewButton.addEventListener('keyup', event => {
  event.stopImmediatePropagation();
  if (event.code === 'Space' || event.code === 'Enter') { event.preventDefault(); fire(false); }
 }, true);
 previewButton.addEventListener('click', event => { event.preventDefault(); event.stopImmediatePropagation(); }, true);
 previewButton.addEventListener('blur', () => fire(false));
 window.addEventListener('blur', () => fire(false));
 window.addEventListener('pagehide', () => fire(false));
 document.addEventListener('visibilitychange', () => { if (document.hidden) fire(false); });
 // The artwork's knob computes its sweep from these same limits.
 for (const [input, id] of [[output, 0], [cadence, 1]]) {
  input.addEventListener('pointerdown', event => {
   if (event.button === 0) globalDrags.set(input, event.pointerId);
  });
  input.addEventListener('input', () => {
   if (!syncing) call('global', id, input.valueAsNumber, globalDrags.has(input) ? 'drag' : 'change');
  });
  for (const event of ['pointerup', 'pointercancel', 'lostpointercapture'])
   input.addEventListener(event, () => {
    if (globalDrags.delete(input)) call('global', id, input.valueAsNumber, 'end');
   });
 }
 backend.addEventListener('shooter-globals', updateGlobal);

 // Use the existing single/multi renderer with bounded peaks from decoded native PCM.
 load = async row => {
  const data = await call('wave', ...ref(row));
  if (!data) throw Error(`Unavailable: ${row.title}`);
  const duration = Math.floor(data.pcm.length / data.rate * 1000);
  return {channels: [Float32Array.from(data.pcm)], rate: data.rate, tune: data.tune,
   level: data.level, reverse: data.reverse,
   trim: {start: Math.round(data.start * duration), stop: Math.round(data.stop * duration)}};
 };
 tune.addEventListener('input', () => { if (!syncing && selected().length) edit(2, tune.valueAsNumber); });
 level.addEventListener('input', () => { if (!syncing && selected().length) edit(4, level.valueAsNumber); });
 reverse.addEventListener('click', () => {
  if (selected().length) edit(5, +(reverse.getAttribute('aria-pressed') === 'true'));
 });
 editor.addEventListener('trim-change', event => {
  if (selected().length !== 1 || !editor.duration) return;
  const {start, stop} = event.detail;
  edit(1, stop / editor.duration);
  edit(0, start / editor.duration);
 });
 autoTrimButton.onclick = async () => {
  if (state.selection.size !== 1 || !current) return;
  const [row] = state.selection;
  const start = await call('next', ...ref(row), sensitivity.valueAsNumber / 100);
  if (typeof start === 'number' && state.selection.size === 1 && state.selection.has(row)) {
   current.trim.start = editor.trim.start = Math.round(start * editor.duration);
   editor.drawTrim();
  }
 };
 // Never leave demo-only menus or Web Audio connected to a native project.
 auditionButton.onclick = null;
 unavailable(auditionButton, 'Audition');
 // Firing is a native engine gate, never the artwork's Web Audio demo.
 // Match the labels to the DSP descriptor without replacing the approved cards.
 const fxMap = {saturation: [0, 1], disperser: [1, 0, 2], eq3: [0, 1, 2, 3, 4, 5],
  transient: [0, 2, 1, null], comp3: [0, 1, 2]};
 catalog.transient.params[1] = pct('Sensitivity', 50);
 const baseRack = renderRack;
 let fxQueue = Promise.resolve();
 renderRack = function (...args) {
  baseRack(...args);
  for (const input of strip.querySelectorAll('[data-type="transient"] input[aria-label="Speed"]'))
   unavailable(input, 'Speed');
 };
 document.addEventListener('kit-change', () => {
  const lane = state.active;
  if (!lane || !Number.isInteger(lane.nativeIndex) || !lane.sentRack) return;
  const desired = getRack(lane).map(slot => ({...slot, values: [...slot.values]}));
  fxQueue = fxQueue.then(async () => {
   if (!lane.isConnected) return;
   const i = lane.nativeIndex, sent = lane.sentRack;
   for (let j = sent.length - 1; j >= 0; --j) {
    if (desired.some(slot => slot.id === sent[j].id)) continue;
    await call('fx-remove', i, sent[j].nativeId); sent.splice(j, 1);
   }
   for (const [j, slot] of desired.entries()) {
    let from = sent.findIndex(item => item.id === slot.id);
    if (from < 0) {
     const nativeId = await call('fx-add', i, slot.type);
     if (!Number.isInteger(nativeId) || nativeId < 0) {
      populate(await call('snapshot')); setStatus('FX limit reached.'); return;
     }
     from = sent.length;
     sent.push({...slot, nativeId, values: catalog[slot.type].params.map(p => p.value)});
    }
    const previous = sent[from];
    while (from > j) {
     if (!await call('fx-move', i, previous.nativeId, -1)) break;
     [sent[from - 1], sent[from]] = [sent[from], sent[from - 1]]; --from;
    }
    if (slot.enabled !== previous.enabled) await call('fx-power', i, previous.nativeId, slot.enabled);
    for (const [k, value] of slot.values.entries()) {
     const nativeParam = fxMap[slot.type]?.[k];
     if (nativeParam != null && value !== previous.values[k])
      await call('fx-param', i, previous.nativeId, nativeParam, value);
    }
    previous.enabled = slot.enabled; previous.values = slot.values;
   }
  });
 });
 const kitBadge = document.querySelector('.demo-mark');
 const versionBadge = document.createElement('span');
 versionBadge.className = 'plugin-version';
 versionBadge.setAttribute('data-plugin-version', '');
 versionBadge.title = 'Plugin build';
 document.querySelector('.preset-label').after(versionBadge);
 strip.addEventListener('toggle', event => {
  const add = event.target;
  if (add instanceof HTMLDetailsElement && add.classList.contains('fx-add') && add.open)
   requestAnimationFrame(() => {
    const max = strip.scrollWidth - strip.clientWidth;
    strip.scrollLeft = Math.max(0, Math.min(max, add.offsetLeft + add.offsetWidth - strip.clientWidth + 10));
   });
 }, true);
 updatePresetLabel = () => { presetLabel.textContent = `Preset: ${selectedPreset || 'none'}`; };
 renderPresetMenu = async () => {
  const panel = document.querySelector('#preset-menu-panel');
  const saved = await call('presets');
  const list = document.createElement('div'); list.className = 'kit-list';
  for (const {name, group} of saved || []) {
   const button = menuButton(`${group} / ${name}`, async () => {
    await fxQueue;
    const result = await call('preset-load', group, name);
    if (result?.lanes) { populate(result, false); closeMenu('preset-menu'); }
    else setStatus(result || 'Cannot load preset');
   });
   list.append(button);
  }
  const form = document.createElement('div'); form.className = 'kit-form';
  const group = document.createElement('input'); group.placeholder = 'Collection'; group.setAttribute('aria-label', 'Collection');
  const name = document.createElement('input'); name.placeholder = 'Preset name'; name.setAttribute('aria-label', 'Preset name');
  form.append(group, name, menuButton('Save as', async () => {
   if (!name.value.trim()) return;
   await fxQueue;
   const result = await call('preset-save', group.value, name.value);
   if (result?.lanes) { populate(result); closeMenu('preset-menu'); }
   else setStatus(result || 'Cannot save preset');
  }));
  panel.replaceChildren(list, form);
 };
 for (const id of ['preset-menu', 'playlist-menu']) {
  const menu = document.querySelector(`#${id}`);
  menu.addEventListener('toggle', () => {
   if (menu.open) (id === 'preset-menu' ? renderPresetMenu : renderPlaylistMenu)();
  });
 }
 addCustomPlaylist = async name => {
  await fxQueue;
  const i = await call('playlist-add', name);
  if (i >= 0) { populate(await call('snapshot')); activate(lanes()[i]); }
 };
 removeCustomLane = async lane => {
  await fxQueue;
  if (await call('playlist-remove', lane.nativeIndex)) populate(await call('snapshot'), false);
  playlistDraft = null; closeMenu('playlist-menu');
 };

 function populate(snapshot, keepSelection = true) {
  if (!snapshot?.lanes) return;
  const priorLane = state.active?.nativeIndex ?? 0;
  const priorSelection = keepSelection ? selected() : [];
  ++selectionVersion;
  const old = [...deck.querySelectorAll('playlist-lane')];
  for (const lane of old) { racks.delete(lane); lane.remove(); }
  state.active = null;
  state.selection.clear();
  state.anchor = null;
  const lanes = snapshot.lanes.map((data, i) => {
   const lane = document.createElement('playlist-lane');
   lane.configure({label: data.name, mode: 'Sequence', custom: data.custom,
    rows: data.rows.map(({name, missing}) => ({title: name, missing, demo: false}))});
   lane.nativeIndex = i;
   const renameLocal = lane.setLabel.bind(lane);
   lane.setLabel = async name => {
    if (await call('playlist-rename', lane.nativeIndex, name)) { renameLocal(name); renderRack(); }
   };
   const nativeRack = (data.rack || []).filter(slot => fxMap[slot.type]).map(entry => {
    const slot = makeSlot(entry.type);
    slot.nativeId = entry.id; slot.enabled = entry.enabled;
    slot.values = fxMap[entry.type].map((k, j) => k == null ? slot.values[j] : entry.values[k]);
    return slot;
   });
   racks.set(lane, nativeRack);
   lane.sentRack = nativeRack.map(slot => ({...slot, values: [...slot.values]}));
   lane.modeInput.disabled = true;
   [...lane.body.querySelectorAll('.row')].forEach((row, j) => { row.nativeIndex = j; });
   lane.setMix([data.pan * 100, data.volume, 0]);
   lane.mixInputs.forEach((control, j) => {
    const input = control.querySelector('input');
    if (j === 2) unavailable(input, 'Offset');
    else input.addEventListener('input', () => call('mix', i, j, input.valueAsNumber / (j === 0 ? 100 : 1)));
   });
   lane.body.addEventListener('drop', event => { if (hasFiles(event.dataTransfer)) event.stopImmediatePropagation(); }, true);
   lane.querySelector('.add').addEventListener('click', event => {
    event.stopImmediatePropagation(); activate(lane); call('browse', i);
   }, true);
   const removeRows = lane.removeRows.bind(lane);
   lane.removeRows = rows => {
    const indices = rows.map(row => row.nativeIndex).sort((a, b) => b - a);
    if (indices.length) {
     if (indices.length === lane.body.querySelectorAll('.row').length) call('clear', i);
     else for (const j of indices) call('remove', i, j);
    }
    removeRows(rows);
    [...lane.body.querySelectorAll('.row')].forEach((row, j) => { row.nativeIndex = j; });
   };
   deck.append(lane);
   return lane;
  });
  for (const [i, j] of priorSelection) {
   const row = lanes[i]?.body.querySelectorAll('.row')[j];
   if (row) state.selection.add(row);
  }
  activate(lanes[priorLane] || lanes[0]);
  updateGlobal(snapshot.globals);
  selectedPreset = snapshot.preset === 'No preset' ? null : snapshot.preset;
  updatePresetLabel();
  if (typeof snapshot.version === 'string' && snapshot.version.length > 0)
   versionBadge.textContent = `v${snapshot.version}`;
  if (kitBadge) {
   const title = document.createElement('span'); title.textContent = 'Kit';
   kitBadge.replaceChildren(title, selectedPreset || 'Shooter Kit');
  }
  document.documentElement.dataset.shooterNative = 'ready';
 }
 backend.addEventListener('shooter-snapshot', populate);
 call('snapshot').then(populate);
})();
