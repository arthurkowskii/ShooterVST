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
    must fit a 180px card plus its horizontal scrollbar. Extra height goes to
    the playlist deck first, then to the sample and FX faces. */
 main{width:100%!important;max-width:none!important;height:100vh;margin:0!important;padding:clamp(5px,.8vh,8px) 12px!important;display:grid;--sample-plot:clamp(96px,13vh,150px);grid-template-rows:clamp(44px,6.4vh,56px) minmax(190px,1.9fr) minmax(calc(var(--sample-plot) + 88px),.4fr) minmax(246px,.3fr);gap:clamp(5px,.8vh,8px);border-radius:12px}
 main>*{min-width:0;min-height:0;margin:0!important}
 main>.context,main>.preview-note{display:none}
 .masthead{display:grid;grid-template-columns:clamp(190px,22vw,250px) minmax(0,1fr) auto;grid-template-areas:"title tools output";gap:clamp(6px,1.2vw,14px);min-height:0;padding:0 10px;align-items:center}
 .masthead>:first-child{grid-area:title;min-width:0}
 .masthead>.kit-bar{grid-area:tools;justify-content:flex-start;flex-wrap:nowrap;margin:0!important;padding:0;min-width:0;align-self:center}
 .masthead>.master-output{grid-area:output;justify-self:end}
.master-output label{display:grid;grid-template-columns:auto auto;grid-template-rows:auto auto;align-items:center;justify-items:start;column-gap:5px;row-gap:0}
.master-output label .knob{grid-row:1/3;--size:clamp(30px,4.5vh,38px)}
.master-output .knob-name{font-size:10px}.master-output output{font-size:9px}
 .demo-mark{display:none!important}.preset-label{display:none!important}
 .wordmark{font-size:clamp(32px,4.4vh,36px)}.byline{font-size:11px}
 .kit-bar{z-index:10;min-height:0;gap:5px}
 .kit-bar #preset-menu{min-width:0;flex:0 1 auto}
 .kit-bar #preset-menu>summary{display:block;max-width:clamp(90px,17vw,210px);overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
 .kit-bar .kit-status{flex:1 1 50px;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
 .knob:focus-within{outline:none}.knob.is-keyboard-focus{outline:2px solid #303238;outline-offset:2px}.knob input:focus{outline:none}
 /* One explicit indicator-band metric for every knob size. The cap is inset by
    exactly --ring, so the visible band has the same width whether the arc is
    empty, partly filled or full. The old percentage inset plus the cap's
    downward shadow made the inactive track look thinner than the dark arc. */
 .knob{--ring:clamp(2px,calc(var(--size)*.075),4px);box-shadow:inset 0 0 0 1px #6f747d59}
 .knob .cap{inset:var(--ring);box-shadow:inset 0 -1px 1px #22293259,0 1px 1px #393f4a2e}
 .knob .index:before{box-shadow:0 0 0 1px #f6f7f9b8}
 .knob[data-center]:before{z-index:3}
 .playlist-add-control{appearance:none;flex:0 0 auto;width:26px;height:26px;padding:0;border:1px solid #b7bdc4;border-radius:7px;background:linear-gradient(#fff,#e1e4e8);box-shadow:inset 0 1px #fff;color:#30343a;font:700 15px/1 var(--ui-font);cursor:pointer}
 .playlist-add-control:hover{background:#fff}
 .playlist-add-control:focus-visible{outline:2px solid #35363a;outline-offset:1px}
 .plugin-version{margin-left:2px;font:600 10px/1 ui-monospace,monospace;letter-spacing:.08em;color:#4c525b;border:1px solid #b9c0c8;border-radius:6px;padding:3px 7px;background:#f4f5f7b8;white-space:nowrap}
 .deck{padding:clamp(5px,.8vh,8px) 10px;gap:clamp(8px,1.1vh,12px);overflow-x:auto;overflow-y:hidden;align-items:stretch}
 playlist-lane{display:flex;flex-direction:column;flex:1 0 174px;min-width:174px;min-height:0}
 .window{flex:1;min-height:0;grid-template-rows:40px minmax(0,1fr) clamp(20px,2.8vh,24px);border-radius:14px}
 .body{min-height:0;overflow-x:hidden;overflow-y:auto;padding:5px 8px}
 .lane-head{padding:4px 8px;gap:1px}.lane-head .title{font-size:18px}.lane-head .mode{font-size:10px}
 .footer{padding:3px 8px}.footer button{padding:1px 4px}
 .mix{height:clamp(58px,8.6vh,72px);min-height:clamp(58px,8.6vh,72px);padding:3px 4px 1px;align-items:end}.mix label{gap:2px;font-size:10px}.mix label:nth-child(2){font-size:11px}.mix .knob,.mix label:nth-child(2) .knob{--size:clamp(28px,3.9vh,32px)}
 .sample-islands{display:grid;grid-template-columns:minmax(0,1fr) clamp(168px,17%,230px);gap:10px}
 .sample-islands .sample-section{min-height:0;padding:6px 10px;display:grid;grid-template-columns:minmax(0,1fr) clamp(220px,22%,260px);grid-template-rows:18px 1fr 1fr 22px;column-gap:12px;row-gap:0;align-items:center}
 .wave-zone,.wave-zone sample-waveform,.sample-section .bar,.sample-section .tools{display:contents}
 .sample-section .file{grid-area:1/1;display:flex;min-width:0}
 .sample-section .wave-preview{grid-area:2/1/5;min-width:0;align-self:center}
 .sample-section .plot{height:var(--sample-plot);min-height:0;aspect-ratio:auto}
 .sample-controls{grid-area:2/2;grid-template-columns:1fr 1fr auto;padding:4px}
 .sample-controls [data-reverse]{grid-area:1/3}
 .sample-controls .knob,.sample-section .sensitivity .knob{--size:36px}
 .sample-section .trim-tools{grid-area:3/2;display:flex;justify-content:space-evenly;padding:2px 4px;border:0;border-radius:12px;background:#c5c5c8}
 .sample-section .trim-tools button{min-height:21px;padding:2px 5px}
 .sample-section [data-audition]{grid-area:4/2;justify-self:center;min-height:20px;padding:1px 7px}
 .wave-status{grid-area:1/1/5}
 .sample-islands .cadence{display:flex;flex-direction:column;justify-content:center;align-items:center;padding:5px 6px;gap:3px}
 .cadence-knob .knob{--size:clamp(76px,11vh,112px)}.cadence-knob label{font-size:13px}
 .cadence label{font-size:11px}.cadence>label{display:flex;align-items:center;gap:4px;white-space:nowrap}.cadence-note{font-size:10px!important;margin:0!important}
 .cadence-status:empty{display:none}
 .fx{display:flex;flex-direction:column;padding:6px 8px;min-height:0}
 .fx-head{margin:0 7px 2px}
 .fx .fx-strip{--fx-face-height:180px;flex:1;min-height:0;overflow-x:auto;overflow-y:hidden;scrollbar-gutter:auto;padding:4px 6px 10px}
 .fx .fx-card{flex:0 0 211px;padding-top:3px}
 .fx .fx-add{flex:0 0 75px;min-height:0;padding:2px;align-items:start}
 .fx .fx-add summary{padding:4px 3px;font-size:9px}
 .fx .fx-add strong{width:26px;height:26px;margin:0 auto 3px;font-size:16px}
 .fx .fx-add-options{gap:2px;padding:0 2px 2px}
 .fx .fx-add-options button{padding:2px 4px;font-size:9px;line-height:1.3;min-height:18px}
 .fx .fx-add[open]{flex-basis:132px}
 .fx .plate{min-height:56px;height:56px}.fx .plate svg{height:26px}
 .fx .fx-knobs{margin-top:4px}.fx .fx-knobs .knob{--size:26px}
 .fx .fx-knobs label{grid-template-rows:26px auto auto}
 .fx .fx-knobs label.freq,.fx .fx-card[data-type=transient] .fx-knobs label:nth-child(n+3){grid-template-rows:20px auto auto}
 .fx .fx-knobs .fx-column .knob,.fx .fx-knobs .fx-column .freq .knob{--size:20px}
 .fx .fx-card[data-type=disperser][data-model="1"] .fx-knobs{gap:2px}
 .fx .fx-card[data-type=disperser][data-model="1"] .fx-knobs .knob{--size:24px}
 .fx .fx-card[data-type=disperser][data-model="1"] .fx-knobs label{font-size:9px;gap:1px}
 .fx .fx-card[data-type=disperser][data-model="1"] .fx-knobs .knob-name{font-size:8px}
 .fx .fx-card[data-type=eq3] .fx-knobs .fx-column{gap:1px}
 .fx .fx-card[data-type=eq3] .fx-knobs .fx-column .knob{--size:22px}
 .fx .fx-card[data-type=eq3] .fx-knobs .fx-column .freq .knob{--size:18px}
 .fx .fx-card[data-type=eq3] .fx-knobs label{gap:0}
 .fx .fx-card[data-type=disperser][data-model="0"] .fx-caption{color:#6a4b22}
 .fx .fx-caption{margin-top:2px}.fx .footnote{display:none!important}
 @media (max-height:745px){
  main{padding:5px 12px!important;gap:5px;--sample-plot:104px;grid-template-rows:42px minmax(190px,1.9fr) minmax(184px,.4fr) minmax(246px,.3fr)}
  .masthead{padding:0 8px;gap:6px}.wordmark{font-size:31px}.byline{display:none}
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
 hostStyle.textContent += `
 /* Ivory cabinet / ink rails. Selected lanes carry a diamond as well as contrast. */
 body main{background:#e2e1da!important;color:#1c252c;box-shadow:none!important;border-radius:4px}
 .masthead .wordmark{color:#172834}.masthead .byline{font-style:normal;color:#47535d}
 main .deck,main .sample-islands .sample-section,main .sample-islands .cadence,main .fx{border-radius:10px;background:#f6f5f0;box-shadow:0 1px 2px #17283426,inset 0 0 0 1px #fff}
 .deck .window{border-radius:8px;box-shadow:0 1px 2px #22374920;border-color:#c3c6c6}
 .deck .lane-head{background:#eceeea;border-bottom:1px solid #bec5c7}
 .lane-head .title{letter-spacing:.01em}.deck .lane-head .mode{font-size:11px}
 .deck playlist-lane[data-active] .window{outline-color:#203746}
 .deck [data-active] .lane-head{background:#203746;color:white}
 .deck [data-active] .lane-head :is(.title,.mode,select,.active-dot){color:white;background:transparent}
 .deck select option{color:#132332;background:white}
 .deck .row[aria-selected=true]{background:#e0eaf0;border-color:transparent;box-shadow:inset 3px 0 #203746}
 .deck .row{font-size:12px}.mix output,.sample-controls output,.fx-knobs output{font-variant-numeric:tabular-nums}
 main .sample-islands .sample-controls{background:#e4e6e3;border-radius:7px;box-shadow:none}
 main .cadence .preview-hold,.kit-bar .bank-open,.layer-bank .primary{background:#203746;color:white;border:1px solid #172834;border-radius:5px;font-weight:700;cursor:pointer;text-shadow:none}
 main .cadence .preview-hold{width:85%;letter-spacing:.08em}
 main .cadence .preview-hold:active,.kit-bar .bank-open:hover,.layer-bank .primary:hover{background:#99432b}
 .kit-bar .bank-open{height:25px;padding:0 10px;font-size:12px}
 main .fx .fx-strip{background-color:#d8dcda;background-image:radial-gradient(#a6adac .7px, transparent .9px);background-size:9px 9px;border-radius:8px;box-shadow:inset 0 1px 3px #16283230}
 main .fx .fx-card{background:#fcfcf8;border-radius:8px;box-shadow:0 1px 3px #11273830}
 main .fx .fx-card .plate{background:#203746;border-radius:5px}
 main .fx .fx-card[data-type=noir] .plate{background:#743c2e}
 .layer-bank{box-sizing:border-box;width:min(760px,94vw);padding:24px;border:0;border-radius:12px;background:#f8f7f1;color:#172834;font:13px var(--ui-font);box-shadow:0 24px 70px #11243555}
 .layer-bank::backdrop{background:#10222f99}.layer-bank h2{font-size:24px;margin:0}
 .layer-bank p{margin:6px 0 18px;color:#465764}.layer-bank form,.layer-bank footer,.layer-bank header{display:flex;align-items:center;gap:10px}
 .layer-bank header,.layer-bank footer{justify-content:space-between}.layer-bank form{padding:14px;background:#e6e8e4;border-radius:7px}
 .layer-bank :is(input,select,button){min-width:0;height:34px;background:white;color:#192f3e;border:1px solid #bbc1c3;border-radius:5px;padding:0 10px;font:inherit}
 .layer-bank input{flex:1}.layer-bank button{cursor:pointer;font-weight:650}.layer-bank button:hover{border-color:#172834}.layer-bank button:disabled{opacity:.5;cursor:default}
 .layer-bank .role-row{display:grid;grid-template-columns:150px 1fr 85px;align-items:center;gap:14px;padding:12px 0;border-bottom:1px solid #ced2ce}
 .layer-bank .role-row strong{font-size:16px}.layer-bank small{display:block;color:#52606b;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-weight:400}
 .layer-bank label{display:flex;align-items:center;gap:5px}.layer-bank input[type=checkbox]{flex:none;width:16px;accent-color:#172834}
 .layer-bank output{display:block;min-height:20px;margin:12px 0;color:#7c361c;overflow-wrap:anywhere}
`;
 document.head.append(hostStyle);
// Keep the designed keyboard ring while suppressing the web-like ring that a
// mouse click used to draw through .knob:focus-within. Pointerdown clears the
// modality, Tab sets it again, and only knob focus is affected.
let keyboardFocus = false;
window.addEventListener('pointerdown', () => { keyboardFocus = false; }, true);
window.addEventListener('keydown', event => {
 if (event.key === 'Tab') keyboardFocus = true;
}, true);
document.addEventListener('focusin', event => {
 const knob = event.target instanceof Element ? event.target.closest('.knob') : null;
 if (knob) knob.classList.toggle('is-keyboard-focus', keyboardFocus);
}, true);
document.addEventListener('focusout', event => {
 const knob = event.target instanceof Element ? event.target.closest('.knob') : null;
 if (knob) knob.classList.remove('is-keyboard-focus');
}, true);
// Header consolidation: the original second toolbar becomes part of the title
// line, and its redundant preset-name label gives way to one browser opener.
const masthead = document.querySelector('.masthead');
const kitBar = document.querySelector('.kit-bar');
if (masthead && kitBar) masthead.append(kitBar);
document.querySelector('.demo-mark')?.remove();
document.querySelector('.preset-label')?.setAttribute('hidden', '');
// The user explicitly does not want the visible FX explanatory footnote.
document.querySelector('.fx .footnote')?.remove();
const presetSummary = document.querySelector('#preset-menu > summary');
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
 // The native gate fires the whole kit through its real FX. The decorative
 // "Full kit / Post-FX" caption and its row are removed; the hold gate, the
 // real status region and Repeat while held remain.
 document.querySelector('.cadence-note')?.remove();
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
 // Host FX cards use the descriptor of the stored slot, not a global type map.
 // Legacy Disperser keeps its three original controls; measured model 1 adds
 // Pinch and uses native units with the measured gesture laws.
 const legacyDisperserParams = [
  param('Frequency', 200, 8000, 1200, 'Hz'), pct('Amount', 35), pct('Mix', 100)
 ];
 const measuredDisperserParams = [
  {id: 'amount', label: 'Amount', min: 0, max: 32, value: 16, step: 1,
   format: v => `${Math.round(v)} st`},
  {id: 'freq', label: 'Frequency', min: 20, max: 20000, value: 200, step: 1,
   format: v => formatHz(v)},
  {id: 'mix', label: 'Mix', min: 0, max: 100, value: 100, step: 1,
   format: v => `${Math.round(v)} %`},
  {id: 'pinch', label: 'Pinch', min: 0.5, max: 16, value: 0.5, step: 0.01,
   format: v => formatQ(v)}
 ];
 const measuredDisperserUi = [
  measuredDisperserParams[1], measuredDisperserParams[0],
  measuredDisperserParams[2], measuredDisperserParams[3]
 ];
 catalog.noir = {name:'Noir Print',icon:'M8 9H64V43H8ZM15 26H21L25 16L32 36L39 12L45 31L49 26H57',params:[param('Drive',0,24,9,'dB'),pct('Age',55),pct('Mix',75)]};
 catalog.transient.params[1] = pct('Sensitivity', 50);
 catalog.disperser.params = measuredDisperserParams;
 const hzMin = 20, hzLogRange = Math.log(1000);
 const hzFromNorm = n => hzMin * Math.exp(hzLogRange * n);
 const normFromHz = hz => Math.log(Math.max(hzMin, Number(hz) || hzMin) / hzMin) / hzLogRange;
 const qFromNorm = n => 0.5 + 15.5 * Math.pow(n, 4);
 const normFromQ = q => Math.pow(Math.min(1, Math.max(0, ((Number(q) || 0.5) - 0.5) / 15.5)), 0.25);
 function formatHz(v) {
  return v >= 1000 ? `${(v / 1000).toFixed(v >= 10000 ? 1 : 2)} kHz` : `${Math.round(v)} Hz`;
 }
 function formatQ(v) { return `${v.toFixed(2)} Q`; }
 function fxOrder(slot) {
  if (slot.type === 'disperser') return slot.modelVersion === 1 ? [1, 0, 2, 3] : [1, 0, 2];
  if (slot.type === 'transient') return [0, 2, 1, null];
  return Array.from({length: slot.values?.length || 0}, (_, i) => i);
 }
 function fxParams(slot) {
  if (slot.type === 'disperser')
   return slot.modelVersion === 1 ? measuredDisperserUi : legacyDisperserParams;
  return catalog[slot.type]?.params || [];
 }
 function makeHostFxKnob(slot, paramInfo, nativeIndex) {
  if (slot.type === 'disperser' && slot.modelVersion === 1 && paramInfo.id === 'freq') {
   const n = normFromHz(slot.values?.[nativeIndex]);
   const el = makeKnob({...paramInfo, min: 0, max: 1, step: 0.001, value: n, initial: n,
    format: v => formatHz(hzFromNorm(v))});
   el.classList.add('freq');
   const input = el.querySelector('input');
   input.setAttribute('aria-label', 'Frequency');
   input.addEventListener('input', () => { slot.values[nativeIndex] = hzFromNorm(input.valueAsNumber); kitChanged(); });
   return el;
  }
  if (slot.type === 'disperser' && slot.modelVersion === 1 && paramInfo.id === 'pinch') {
   const n = normFromQ(slot.values?.[nativeIndex]);
   const el = makeKnob({...paramInfo, min: 0, max: 1, step: 0.001, value: n, initial: n,
    format: v => formatQ(qFromNorm(v))});
   const input = el.querySelector('input');
   input.addEventListener('input', () => { slot.values[nativeIndex] = qFromNorm(input.valueAsNumber); kitChanged(); });
   return el;
  }
  const el = makeKnob({...paramInfo, initial: slot.values?.[nativeIndex] ?? paramInfo.value});
  const input = el.querySelector('input');
  input.addEventListener('input', () => { slot.values[nativeIndex] = input.valueAsNumber; kitChanged(); });
  return el;
 }
 function renderHostRack(scrollToEnd = false) {
  const lane = state.active;
  if (!lane) return;
  const rack = getRack(lane);
  const left = lane === shownLane ? strip.scrollLeft : 0;
  shownLane = lane;
  document.querySelector('#fx-lane').textContent = lane.label;
  strip.replaceChildren();
  if (!rack.length) {
   const empty = document.createElement('span');
   empty.className = 'fx-empty'; empty.textContent = 'Aucun effet'; strip.append(empty);
  }
  for (const [idx, slot] of rack.entries()) {
   const def = catalog[slot.type];
   if (!def) continue;
   const legacy = slot.type === 'disperser' && slot.modelVersion === 0;
   const card = document.createElement('article');
   card.className = 'fx-card'; card.dataset.slot = slot.id; card.dataset.type = slot.type;
   card.dataset.model = String(slot.modelVersion ?? 0);
   const power = textButton('\u23fb', () => {slot.enabled = !slot.enabled; showBypass(); kitChanged();});
   power.className = 'fx-chip power'; power.setAttribute('aria-label', `Bypass ${def.name}`);
   const menu = document.createElement('details'); menu.className = 'fx-menu';
   const trigger = document.createElement('summary');
   trigger.textContent = '\u22ef'; trigger.setAttribute('aria-label', `Actions ${def.name}`);
   const actions = document.createElement('div');
   const leftBtn = textButton('\u2190 \u00c0 gauche', () => moveSlot(rack, idx, idx - 1));
   leftBtn.disabled = idx === 0;
   const rightBtn = textButton('\u00c0 droite \u2192', () => moveSlot(rack, idx, idx + 1));
   rightBtn.disabled = idx === rack.length - 1;
   actions.append(leftBtn, rightBtn, textButton('Retirer', () => {
    rack.splice(idx, 1); renderHostRack(); kitChanged(); strip.querySelector('.fx-add summary')?.focus();
   }));
   menu.append(trigger, actions);
   const plate = document.createElement('div'); plate.className = 'plate'; plate.draggable = true;
   plate.innerHTML = `<svg viewBox="0 0 72 52" aria-hidden="true"><path d="${def.icon}"/></svg><span>${def.name}</span>`;
   const grip = document.createElement('span');
   grip.className = 'fx-grip'; grip.draggable = true; grip.title = 'D\u00e9placer le module';
   grip.setAttribute('aria-hidden', 'true');
   const startDrag = e => {dragging = {rack, slot}; e.dataTransfer.setData('text/plain', String(slot.id)); e.dataTransfer.effectAllowed = 'move';};
   const stopDrag = () => {dragging = null; strip.querySelectorAll('[data-drop]').forEach(el => el.removeAttribute('data-drop'));};
   for (const handle of [grip, plate]) {handle.ondragstart = startDrag; handle.ondragend = stopDrag;}
   card.ondragover = e => {
    if (dragging?.rack !== rack || dragging.slot === slot) return;
    e.preventDefault(); card.setAttribute('data-drop', ''); e.dataTransfer.dropEffect = 'move';
   };
   card.ondragleave = e => {if (!card.contains(e.relatedTarget)) card.removeAttribute('data-drop');};
   card.ondrop = e => {
    if (dragging?.rack !== rack) return;
    e.preventDefault(); const source = dragging.slot; dragging = null;
    moveSlot(rack, rack.indexOf(source), idx);
   };
   const knobs = document.createElement('div'); knobs.className = 'fx-knobs';
   const caption = document.createElement('div'); caption.className = 'fx-caption';
   let stopIcon = () => {};
   const showBypass = () => {
    if (!slot.enabled) stopIcon();
    card.toggleAttribute('data-bypass', !slot.enabled);
    power.setAttribute('aria-pressed', !slot.enabled);
    caption.textContent = !slot.enabled ? (legacy ? 'BYPASS / LEGACY' : 'BYPASS') : (legacy ? 'LEGACY' : '');
   };
   const params = fxParams(slot), order = fxOrder(slot);
   params.forEach((paramInfo, visualIndex) => {
    if (visualIndex >= order.length) return;
    const nativeIndex = order[visualIndex];
    let knob;
    if (nativeIndex === null) {
     knob = makeKnob({...paramInfo, initial: paramInfo.value});
     unavailable(knob.querySelector('input'), paramInfo.label);
    } else {
     knob = makeHostFxKnob(slot, paramInfo, nativeIndex);
    }
    if (def.columns) {
     if (visualIndex % 2 === 0) {
      const col = document.createElement('div'); col.className = 'fx-column'; knobs.append(col);
     } else knob.classList.add('freq');
     knobs.lastElementChild.append(knob);
    } else knobs.append(knob);
   });
   if (typeof mountFxIcon === 'function')
    stopIcon = mountFxIcon(plate, slot, [...knobs.querySelectorAll('input')]);
   showBypass();
   card.append(power, grip, menu, plate, knobs, caption);
   strip.append(card);
  }
  if (rack.length < 8) {
   const add = document.createElement('details'); add.className = 'fx-add';
   const summary = document.createElement('summary');
   summary.innerHTML = '<strong aria-hidden="true">+</strong>Add FX'; add.append(summary);
   const choices = document.createElement('div'); choices.className = 'fx-add-options';
   for (const [id, def] of Object.entries(catalog)) {
    choices.append(textButton(def.name, () => {
     const slot = makeSlot(id);
     slot.modelVersion = id === 'disperser' ? 1 : 0;
     slot.params = (catalog[id].params || []).map(p => ({...p}));
     if (id === 'transient') slot.values = [slot.values[0], slot.values[2], slot.values[1]];
     rack.push(slot); renderHostRack(true); focusCard(slot.id);
     status.textContent = `${def.name} ajout\u00e9 \u00e0 ${lane.label}`; kitChanged();
    }));
   }
   add.append(choices); strip.append(add);
  }
  strip.scrollLeft = scrollToEnd ? strip.scrollWidth : left;
 }
 renderRack = renderHostRack;
 let fxQueue = Promise.resolve();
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
     sent.push({...slot, nativeId, values: [...slot.values]});
    }
    const previous = sent[from];
    while (from > j) {
     if (!await call('fx-move', i, previous.nativeId, -1)) break;
     [sent[from - 1], sent[from]] = [sent[from], sent[from - 1]]; --from;
    }
    if (slot.enabled !== previous.enabled) await call('fx-power', i, previous.nativeId, slot.enabled);
    for (let k = 0; k < slot.values.length; ++k)
     if (slot.values[k] !== previous.values[k])
      await call('fx-param', i, previous.nativeId, k, slot.values[k]);
    previous.enabled = slot.enabled; previous.values = [...slot.values];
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
 updatePresetLabel = () => {
 presetLabel.textContent = '';
 presetLabel.hidden = true;
 if (presetSummary) {
  presetSummary.textContent = selectedPreset ? `Presets: ${selectedPreset}` : 'Presets';
  presetSummary.title = selectedPreset
   ? `Open preset browser - current: ${selectedPreset}`
   : 'Open preset browser';
 }
};
 // The rich preset browser replaces the tiny menu. Host-specific work lives in
 // ui/preset-browser.js; the artwork panel is never used for native storage.
 renderPresetMenu = () => {
  const panel = document.querySelector('#preset-menu-panel');
  if (panel) panel.replaceChildren();
 };
 const playlistMenu = document.querySelector('#playlist-menu');
 playlistMenu.addEventListener('toggle', () => {
  if (playlistMenu.open) {
   // openPlaylistDraft() already rendered the form; a second render from the
   // asynchronous <details> toggle would replace the focused input mid-typing.
   if (!nativePlaylistDraft) renderPlaylistMenu();
  } else {
   nativePlaylistDraft = null;
  }
 });
 // Playlist create/rename is a native operation. The artwork panel classes are
 // reused, but every action calls the validating store through the bridge and
 // shows the native result; remove is custom-only and never deletes audio.
 const playlistLimits = { playlists: 16, custom: 12, nameLength: 24 };
 let nativePlaylistDraft = null;
 const playlistPanel = () => document.querySelector('#playlist-menu-panel');
 const closePlaylistMenu = () => { playlistMenu.open = false; nativePlaylistDraft = null; };
 const currentLanes = () => lanes();
 function openPlaylistDraft(draft) {
  nativePlaylistDraft = draft;
  playlistMenu.open = true;
  renderPlaylistMenuNative();
 }
 function focusPlaylistNameInput() {
  requestAnimationFrame(() => {
   const input = playlistPanel()?.querySelector('.kit-form input');
   if (!input) return;
   input.focus({preventScroll:true});
   try { input.setSelectionRange(input.value.length, input.value.length); } catch {}
  });
 }
 const focusPlaylistTrigger = () => requestAnimationFrame(() => {
  playlistMenu.querySelector('summary')?.focus({preventScroll:true});
 });
 // The lane is mounted when the menu closes. Don't wait for a paint in a hidden host.
 const focusLaneTitle = lane => {
  if (lane?.isConnected) lane.querySelector('.title')?.focus({preventScroll:true});
 };
 function renderPlaylistMenuNative() {
  const panel = playlistPanel();
  if (!panel) return;
  panel.replaceChildren();
  const list = document.createElement('div'); list.className = 'kit-list';
  for (const lane of currentLanes()) {
   const button = document.createElement('button');
   button.type = 'button'; button.className = 'kit-item';
   button.dataset.playlistName = lane.label;
   button.textContent = `${lane.label} (${lane.custom ? 'custom' : 'base'})`;
   if (lane === state.active) { button.dataset.current = ''; button.setAttribute('aria-current', 'true'); }
   button.addEventListener('click', () => {
    activate(lane); lane.scrollIntoView({block:'nearest', inline:'nearest'});
    closePlaylistMenu();
   });
   list.append(button);
  }
  panel.append(list);
  const draft = nativePlaylistDraft;
  if (draft?.mode === 'remove') {
   const form = document.createElement('div'); form.className = 'kit-form';
   const note = document.createElement('p'); note.className = 'kit-note';
   note.textContent = `Remove the custom playlist "${draft.lane.label}" and its samples and FX? The audio files stay on disk.`;
   const error = document.createElement('p'); error.className = 'kit-error'; error.setAttribute('role', 'alert');
   error.textContent = draft.error || '';
   const actions = document.createElement('div'); actions.className = 'kit-actions';
   const remove = document.createElement('button');
   remove.type = 'button'; remove.className = 'kit-action danger'; remove.dataset.confirmRemove = '';
   remove.textContent = draft.busy ? 'Removing...' : 'Remove playlist'; remove.disabled = !!draft.busy;
   remove.addEventListener('click', () => confirmRemovePlaylist(draft.lane));
   const cancel = document.createElement('button');
   cancel.type = 'button'; cancel.className = 'kit-action'; cancel.textContent = 'Cancel';
   cancel.disabled = !!draft.busy;
   cancel.addEventListener('click', () => { nativePlaylistDraft = null; renderPlaylistMenuNative(); focusPlaylistTrigger(); });
   actions.append(remove, cancel);
   form.append(note, error, actions); panel.append(form);
   return;
  }
  if (draft?.mode === 'add' || draft?.mode === 'rename') {
   const form = document.createElement('form'); form.className = 'kit-form';
   const label = document.createElement('label');
   label.textContent = draft.mode === 'add' ? 'New playlist name' : `Rename "${draft.lane.label}"`;
   const input = document.createElement('input');
   input.type = 'text'; input.maxLength = playlistLimits.nameLength; input.value = draft.value;
   input.required = true; input.setAttribute('aria-label', label.textContent);
   input.addEventListener('input', () => { draft.value = input.value; });
   input.addEventListener('keydown', event => {
    if (event.key === 'Escape') { event.preventDefault(); nativePlaylistDraft = null; renderPlaylistMenuNative(); }
   });
   label.append(input);
   const error = document.createElement('p'); error.className = 'kit-error'; error.setAttribute('role', 'alert');
   error.textContent = draft.error || '';
   const actions = document.createElement('div'); actions.className = 'kit-actions';
   const submit = document.createElement('button');
   submit.type = 'submit'; submit.className = 'kit-action'; submit.dataset.playlistSubmit = '';
   submit.textContent = draft.busy ? 'Working...' : (draft.mode === 'add' ? 'Create' : 'Rename');
   submit.disabled = !!draft.busy;
   const cancel = document.createElement('button');
   cancel.type = 'button'; cancel.className = 'kit-action'; cancel.dataset.playlistCancel = '';
   cancel.textContent = 'Cancel'; cancel.disabled = !!draft.busy;
   cancel.addEventListener('click', () => { nativePlaylistDraft = null; renderPlaylistMenuNative(); focusPlaylistTrigger(); });
   form.addEventListener('submit', event => { event.preventDefault(); submitPlaylistDraft(); });
   actions.append(submit, cancel);
   form.append(label, error, actions); panel.append(form);
   if (!draft.busy) focusPlaylistNameInput();
   return;
  }
  const actions = document.createElement('div'); actions.className = 'kit-actions';
  actions.append(menuButton('+ Add playlist', () => {
   openPlaylistDraft({mode:'add', value:'', error:'', busy:false});
  }, {'data-playlist-add':''}));
  if (state.active) {
   actions.append(menuButton('Rename playlist', () => {
    openPlaylistDraft({mode:'rename', lane:state.active, value:state.active.label, error:'', busy:false});
   }, {'data-playlist-rename':''}));
   if (state.active.custom) {
    const remove = menuButton('Remove custom playlist', () => {
     openPlaylistDraft({mode:'remove', lane:state.active, error:'', busy:false});
    }, {'data-playlist-remove':''});
    remove.classList.add('danger'); actions.append(remove);
   }
  }
  panel.append(actions);
  const note = document.createElement('p'); note.className = 'kit-note';
  note.textContent = `${currentLanes().length} of ${playlistLimits.playlists} playlists. The four base playlists stay; any playlist can be renamed.`;
  panel.append(note);
 }
 renderPlaylistMenu = renderPlaylistMenuNative;
 const syncPresetIdentityFromLibrary = library => {
  const current = library?.current;
  if (!current) return;
  selectedPreset = current.name && current.name !== 'No preset' ? current.name : null;
  updatePresetLabel();
  if (kitBadge) {
   const title = document.createElement('span'); title.textContent = 'Kit';
   kitBadge.replaceChildren(title, selectedPreset || 'Shooter Kit');
  }
 };
 async function submitPlaylistDraft() {
  const draft = nativePlaylistDraft;
  if (!draft || draft.busy) return;
  const name = draft.value.trim();
  const lane = draft.lane;
  if (!name) { draft.error = 'A playlist name is required.'; renderPlaylistMenuNative(); return; }
  if (name.length > playlistLimits.nameLength) {
   draft.error = `Name must be ${playlistLimits.nameLength} characters or fewer.`;
   renderPlaylistMenuNative(); return;
  }
  if (currentLanes().some(item => item !== lane && item.label.toLowerCase() === name.toLowerCase())) {
   draft.error = 'A playlist with this name already exists.';
   renderPlaylistMenuNative(); return;
  }
  if (draft.mode === 'add' && currentLanes().length >= playlistLimits.playlists) {
   draft.error = `Limit reached: ${playlistLimits.playlists} playlists.`;
   renderPlaylistMenuNative(); return;
  }
  if (draft.mode === 'rename' && lane && name === lane.label) {
   closePlaylistMenu(); return;
  }
  draft.busy = true; draft.error = ''; renderPlaylistMenuNative();
  try {
   await fxQueue;
   if (draft.mode === 'add') {
    const result = await call('playlist-add', name);
    if (!result?.ok) {
     draft.busy = false; draft.error = result?.message || 'Playlist could not be created.';
     renderPlaylistMenuNative(); return;
    }
    nativePlaylistDraft = null;
    populate(await call('snapshot'));
    const created = currentLanes()[result.index];
    if (created) {
     activate(created);
     created.scrollIntoView({block:'nearest', inline:'nearest'});
    }
    closePlaylistMenu();
    focusLaneTitle(created);
    setStatus(`Created playlist "${result.name || name}".`);
   } else {
    const result = await call('playlist-rename', lane.nativeIndex, name);
    if (!result?.ok) {
     draft.busy = false; draft.error = result?.message || 'Playlist could not be renamed.';
     renderPlaylistMenuNative(); return;
    }
    lane.setLabel(result.name || name);
    nativePlaylistDraft = null;
    closePlaylistMenu();
    renderRack();
    focusLaneTitle(lane);
    setStatus(`Renamed playlist to "${result.name || name}".`);
   }
  } catch (error) {
   draft.busy = false; draft.error = error?.message || 'Playlist update failed.';
   renderPlaylistMenuNative();
  }
 }
 async function confirmRemovePlaylist(lane) {
  const draft = nativePlaylistDraft;
  if (!draft || draft.busy || !lane) return;
  draft.busy = true; draft.error = ''; renderPlaylistMenuNative();
  try {
   await fxQueue;
   const label = lane.label;
   const result = await call('playlist-remove', lane.nativeIndex);
   if (!result?.ok) {
    draft.busy = false; draft.error = result?.message || 'Playlist could not be removed.';
    renderPlaylistMenuNative(); return;
   }
   nativePlaylistDraft = null;
   populate(await call('snapshot'), false);
   closePlaylistMenu();
   focusLaneTitle(currentLanes()[0]);
   setStatus(`Removed custom playlist "${label}". Audio files were kept.`);
  } catch (error) {
   draft.busy = false; draft.error = error?.message || 'Playlist could not be removed.';
   renderPlaylistMenuNative();
  }
 }
 // A discoverable create control on the title line, next to Playlists, so a new
 // custom playlist does not need the panel to be found first and adds no row.
 const addPlaylistControl = document.createElement('button');
 addPlaylistControl.type = 'button';
 addPlaylistControl.className = 'playlist-add-control';
 addPlaylistControl.textContent = '+';
 addPlaylistControl.setAttribute('aria-label', 'Create playlist');
 addPlaylistControl.title = 'Create playlist';
 addPlaylistControl.addEventListener('click', () => {
  openPlaylistDraft({mode:'add', value:'', error:'', busy:false});
 });
 playlistMenu.after(addPlaylistControl);

 // The artwork's knob closures capture min/max at creation, and populate()
 // recreates the lanes. Patch the shared Offset spec before that, so both the
 // arc and the pointer drag use the native 0..3000 ms range; setting only the
 // input attributes left the drag clamped at the old 100 ms preview limit.
 const offsetText = value => value >= 1000
  ? `${(value / 1000).toFixed(2)} s` : `${Math.round(value)} ms`;
 Object.assign(specs[2], {min: 0, max: 3000, step: 1, format: offsetText});

 const modeText = value => value === 'random' ? 'Random' : 'Sequence';
 const applyLaneModes = snapshot => {
  if (!snapshot?.lanes) return;
  const current = currentLanes();
  snapshot.lanes.forEach((data, i) => {
   const lane = current[i];
   if (!lane) return;
   const mode = modeText(data.mode);
   if (lane.modeInput.value !== mode) lane.modeInput.value = mode;
   lane.nativeMode = mode;
   lane.modeInput.setAttribute('aria-label', `Mode ${lane.label}: ${mode}`);
  });
 };

 function populate(snapshot, keepSelection = true) {
  if (!snapshot?.lanes) return;
  if (snapshot.limits) {
   if (Number.isInteger(snapshot.limits.playlists)) playlistLimits.playlists = snapshot.limits.playlists;
   if (Number.isInteger(snapshot.limits.custom)) playlistLimits.custom = snapshot.limits.custom;
   if (Number.isInteger(snapshot.limits.nameLength)) playlistLimits.nameLength = snapshot.limits.nameLength;
  }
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
   lane.configure({label: data.name, mode: modeText(data.mode), custom: data.custom,
    rows: data.rows.map(({name, missing}) => ({title: name, missing, demo: false}))});
   lane.nativeIndex = i;
   lane.nativeMode = modeText(data.mode);
   lane.modeInput.setAttribute('aria-label', `Mode ${data.name}: ${lane.nativeMode}`);
   const nativeRack = (data.rack || []).filter(entry => catalog[entry.type]).map(entry => {
    const slot = makeSlot(entry.type);
    slot.nativeId = entry.id; slot.enabled = entry.enabled;
    slot.modelVersion = entry.modelVersion ?? 0;
    slot.params = entry.params || [];
    slot.values = entry.values || slot.values;
    return slot;
   });
   racks.set(lane, nativeRack);
   lane.sentRack = nativeRack.map(slot => ({...slot, values: [...slot.values]}));
   lane.modeInput.addEventListener('change', async () => {
    const requested = lane.modeInput.value;
    const previous = lane.nativeMode || 'Sequence';
    lane.modeInput.disabled = true;
    try {
     const result = await call('playlist-mode', i, requested.toLowerCase());
     if (!result?.ok) {
      if (lane.isConnected) lane.modeInput.value = previous;
      setStatus(`Mode change failed: ${result?.message || 'native rejected it'}.`);
      return;
     }
     const snap = await call('snapshot');
     applyLaneModes(snap);
     const actual = lane.isConnected ? lane.modeInput.value : modeText(result.mode);
     if (actual !== requested) {
      if (lane.isConnected) lane.modeInput.value = previous;
      setStatus(`Mode change failed: native kept ${actual}.`);
      return;
     }
     setStatus(`Playlist "${lane.label}" mode: ${actual}.`);
    } catch (error) {
     if (lane.isConnected) lane.modeInput.value = previous;
     setStatus(`Mode change failed: ${error?.message || 'IPC error'}.`);
    } finally {
     if (lane.isConnected) lane.modeInput.disabled = false;
    }
   });
   [...lane.body.querySelectorAll('.row')].forEach((row, j) => { row.nativeIndex = j; });
   lane.setMix([data.pan * 100, data.volume, data.offsetMs ?? 0]);
   lane.mixInputs.forEach((control, j) => {
    const input = control.querySelector('input');
    input.addEventListener('input', () => call('mix', i, j,
     j === 0 ? input.valueAsNumber / 100 : input.valueAsNumber));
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
  selectedPreset = snapshot.presetInfo?.name && snapshot.presetInfo.name !== 'No preset'
   ? snapshot.presetInfo.name : (snapshot.preset === 'No preset' ? null : snapshot.preset);
  presetDirty = false;
  updatePresetLabel();
  if (typeof snapshot.version === 'string' && snapshot.version.length > 0)
   versionBadge.textContent = `v${snapshot.version}`;
  if (kitBadge) {
   const title = document.createElement('span'); title.textContent = 'Kit';
   kitBadge.replaceChildren(title, selectedPreset || 'Shooter Kit');
  }
  if (playlistMenu.open) renderPlaylistMenuNative();
  document.documentElement.dataset.shooterNative = 'ready';
 }
 backend.addEventListener('shooter-snapshot', populate);
 if (window.ShooterPresetBrowser) {
  ShooterPresetBrowser.init({
   call,
   beforeSave: async () => { await fxQueue; },
   loadPreset: async id => {
    await fxQueue;
    const result = await call('preset-load', id);
    if (result?.ok && result.snapshot) populate(result.snapshot);
    return result;
   },
   onLibrary: syncPresetIdentityFromLibrary
  });
 }
 // The bank is disk-backed; rolls are drafts until Apply. Empty IDs retain current lanes.
 const bankButton = document.createElement('button');
 bankButton.className = 'bank-open'; bankButton.textContent = 'Layers';
 versionBadge.before(bankButton);
 const bank = document.createElement('dialog');
 bank.className = 'layer-bank'; bank.setAttribute('aria-label','Layer library');
 bank.innerHTML = `<header><h2>Layer library</h2><button type="button">Close</button></header>
  <p>Save a playlist with edits, mix and FX. Audio stays at its original location.</p>
  <form><select aria-label="Source lane"></select><input aria-label="Layer name" required maxlength="60" placeholder="Layer name"><button>Save layer</button></form>
  <div class="roles"></div><output role="status"></output>
  <footer><button>Roll unlocked</button><button class="primary">Apply patch</button></footer>`;
 document.body.append(bank);
 const source = bank.querySelector('select'), layerName = bank.querySelector('input');
 const notice = bank.querySelector('output'), [roll, apply] = bank.querySelectorAll('footer button');
 const roles = ['Attack','Body','Mech','Tail'].map((role,i) => {
  const row = document.createElement('div'); row.className = 'role-row';
  row.innerHTML = `<strong>${role}<small></small></strong><select aria-label="${role}"></select><label><input type="checkbox">Lock</label>`;
  bank.querySelector('.roles').append(row);
  return {role, i, title:row.querySelector('small'), menu:row.querySelector('select'), lock:row.querySelector('input')};
 });
 const refreshLayers = async () => {
  const entries = await call('layer-list');
  if (!Array.isArray(entries)) throw Error('Layer library unavailable');
  for (const {role,menu} of roles) {
   const prior = menu.value, pool = entries.filter(e => e.role === role);
   menu.replaceChildren(new Option(`Keep current  /  ${pool.length} saved`,''));
   for (const e of pool) menu.add(new Option(e.name,e.id));
   if (pool.some(e => e.id === prior)) menu.value = prior;
  }
 };
 let bankBusy = false;
 const bankAction = async fn => {
  if (bankBusy) return;
  bankBusy = true; bank.inert = true; notice.textContent = '';
  try { await fxQueue; await fn(); } catch(e) { notice.textContent = e.message; }
  finally { bankBusy = false; bank.inert = false; }
 };
 bankButton.onclick = () => {
  fire(false); bank.showModal(); source.replaceChildren();
  const lanes = deck.querySelectorAll('playlist-lane');
  for (const {role,i,title,menu,lock} of roles) {
   const lane = lanes[i]; title.textContent = lane?.label || role;
   source.add(new Option(`${role} / ${title.textContent}`,String(i)));
   menu.value = ''; lock.checked = false;
  }
  source.selectedIndex = state.active?.nativeIndex < roles.length ? state.active.nativeIndex : 0;
  bankAction(refreshLayers);
 };
 bank.querySelector('header button').onclick = () => bank.close();
 bank.addEventListener('cancel',e => { if (bankBusy) e.preventDefault(); });
 bank.addEventListener('keydown',e => e.stopPropagation());
 bank.querySelector('form').onsubmit = e => {
  e.preventDefault(); bankAction(async () => {
   const result = await call('layer-save',Number(source.value),layerName.value.trim());
   if (!result?.ok) throw Error(result?.message || 'Save failed');
   await refreshLayers(); layerName.value = ''; notice.textContent = 'Layer saved.';
  });
 };
 roll.onclick = () => {
  let count = 0;
  for (const {menu,lock} of roles) {
   if (lock.checked || menu.length < 2) continue;
   const pool = [...menu.options].slice(1).filter(o => menu.length === 2 || o.value !== menu.value);
   menu.value = pool[Math.floor(Math.random()*pool.length)].value; ++count;
  }
  notice.textContent = count ? 'Draft only. Apply replaces the selected lanes.' : 'Save layers first or unlock a role.';
 };
 apply.onclick = () => bankAction(async () => {
  const result = await call('layer-apply',...roles.map(r => r.menu.value));
  if (!result?.ok || !result.snapshot) throw Error(result?.message || 'Patch rejected');
  populate(result.snapshot,false); bank.close();
 });
 call('snapshot').then(populate);
})();
