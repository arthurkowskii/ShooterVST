"""Exercise the approved DOM and host adapter in real Chrome with stubbed JUCE IPC.

The layout assertions measure the actual WebView viewport, every panel child,
the deck mixer and the FX card internals, not only the outer panel boxes. Chrome
reserves browser chrome above the page, so the window size is derived from a
one-off probe rather than assumed. Layout is asserted again after single and
multi selection because those states add the waveform and trim controls.
"""

from pathlib import Path
import html
import os
import re
import subprocess
import tempfile
import urllib.parse

ROOT = Path(__file__).resolve().parents[1]
CHROME = os.environ.get('CHROME', 'google-chrome')
VIEWPORTS = [(900, 720), (1000, 760), (1130, 820), (1500, 1000)]

STUB = r'''
const messages = [];
const listeners = new Map();
const testParams = new URLSearchParams(location.search);
const testState = testParams.get('state') || 'single';
const testMany = Array.from({length:14},(_,i)=>({name:`long-native-sample-name-${String(i).padStart(2,'0')}.wav`}));
const testRack = [
 {id:1,type:'saturation',enabled:true,values:[12,100]},
 {id:2,type:'disperser',modelVersion:0,enabled:true,values:[30,1200,70]},
 {id:3,type:'eq3',enabled:false,values:[0,0,0,0,0,0]},
 {id:4,type:'transient',enabled:true,values:[20,35,50]},
 {id:5,type:'comp3',enabled:true,values:[-12,2.4,70]},
 {id:6,type:'saturation',enabled:true,values:[60,30]},
 {id:8,type:'disperser',modelVersion:1,enabled:true,values:[16,200,100,0.5],params:[
  {id:'amount',label:'AMOUNT',min:0,max:32,default:16,unit:'stages'},
  {id:'freq',label:'FREQUENCY',min:20,max:20000,default:200,unit:'Hz'},
  {id:'mix',label:'MIX',min:0,max:100,default:100,unit:'%'},
  {id:'pinch',label:'PINCH',min:0.5,max:16,default:0.5,unit:'Q'}]}
];
const testLibrary = {
 current:{id:'folder:Impacts/Heavy Hit.shkpreset',name:'Heavy Hit',collection:'Impacts',collectionId:'folder:Impacts',exists:true},
 collections:[{id:'root',name:'Unfiled',isRoot:true,count:0},{id:'folder:Impacts',name:'Impacts',isRoot:false,count:1}],
 presets:[{id:'folder:Impacts/Heavy Hit.shkpreset',collectionId:'folder:Impacts',collection:'Impacts',name:'Heavy Hit',tags:['impact'],favorite:false,author:'',description:'',valid:true,modified:1}]
};
const testSnap = {
 preset:'No preset', globals:[-2, 9, 1], version:'0.4.0',
 limits:{playlists:16, custom:12, nameLength:24},
 lanes:[
  {name:'Transient',
   mode:'sequence',
   rows: testState==='empty' ? [] : testState==='full' ? testMany : [{name:'native-a.wav'},{name:'native-b.wav'}],
   pan:0, volume:0, offsetMs:0,
   rack: testState==='empty' ? [] : testState==='full' ? testRack :
         testState==='models' ? [testRack.find(slot => slot.id === 8)] :
         [{id:7,type:'saturation',enabled:true,values:[12,100]}]},
  ...['Kick','Mech','Tail'].map(name => ({name,mode:'sequence',rows:[],pan:0,volume:0,offsetMs:0,rack:[]}))
 ]
};
// Stateful native playlist model: create/rename/remove and mix changes are
// visible in the next snapshot, so the UI test proves an actual round-trip.
let nativeLanes = JSON.parse(JSON.stringify(testSnap.lanes));
const statefulSnapshot = () => ({...testSnap, lanes: JSON.parse(JSON.stringify(nativeLanes))});
const playlistError = (code, message) => ({ok:false, code, message, index:-1, name:''});
const savedLayers = [];
const playlistResponse = params => {
 if (params[0] === 'layer-list') return savedLayers.slice();
 if (params[0] === 'layer-save') {
  const role = ['Attack','Body','Mech','Tail'][params[1]];
  if (!nativeLanes[params[1]].rows.length) return {ok:false,message:'Empty lane'};
  savedLayers.push({id:role+'/'+params[2],role,name:params[2]}); return {ok:true};
 }
 if (params[0] === 'layer-apply') return params.slice(1).some(Boolean)
   ? {ok:true,snapshot:statefulSnapshot()} : {ok:false,message:'No selection'};
 const name = String(params[2] ?? '').trim();
 if (params[0] === 'playlist-add') {
  const requested = String(params[1] ?? '').trim();
  if (requested === 'Forced Native Error') return playlistError('failed', 'Native rejected the name');
  if (nativeLanes.length >= testSnap.limits.playlists) return playlistError('limit-reached', 'Limit reached: 16 playlists');
  if (!requested) return playlistError('empty-name', 'A playlist name is required');
  if (requested.length > testSnap.limits.nameLength) return playlistError('name-too-long', 'Name must be 24 characters or fewer');
  if (nativeLanes.some(lane => lane.name.toLowerCase() === requested.toLowerCase()))
   return playlistError('duplicate-name', 'A playlist with this name already exists');
  nativeLanes.push({id:nativeLanes.length, name:requested, mode:'sequence', rows:[], pan:0, volume:0, offsetMs:0, rack:[], custom:true});
  return {ok:true, index:nativeLanes.length - 1, name:requested, code:'', message:''};
 }
 if (params[0] === 'playlist-rename') {
  const index = params[1];
  if (!Number.isInteger(index) || index < 0 || index >= nativeLanes.length)
   return playlistError('invalid-playlist', 'Playlist not found');
  if (!name) return playlistError('empty-name', 'A playlist name is required');
  if (name.length > testSnap.limits.nameLength) return playlistError('name-too-long', 'Name must be 24 characters or fewer');
  if (nativeLanes.some((lane, i) => i !== index && lane.name.toLowerCase() === name.toLowerCase()))
   return playlistError('duplicate-name', 'A playlist with this name already exists');
  nativeLanes[index].name = name;
  return {ok:true, index, name, code:'', message:''};
 }
 if (params[0] === 'playlist-remove') {
  const index = params[1];
  if (!Number.isInteger(index) || index < 0 || index >= nativeLanes.length)
   return playlistError('invalid-playlist', 'Playlist not found');
  if (!nativeLanes[index].custom) return playlistError('not-custom', 'Built-in playlists cannot be removed');
  nativeLanes.splice(index, 1);
  return {ok:true, index, name:'', code:'', message:''};
 }
 if (params[0] === 'playlist-mode') {
  const index = params[1];
  if (!Number.isInteger(index) || index < 0 || index >= nativeLanes.length)
   return {ok:false, index, mode:'sequence', message:'Playlist not found'};
  if (index === 2 && params[2] === 'random')
   return {ok:false, index, mode:nativeLanes[index].mode, message:'Mode rejected for test'};
  nativeLanes[index].mode = params[2] === 'random' ? 'random' : 'sequence';
  return {ok:true, index, mode:nativeLanes[index].mode, message:''};
 }
 return null;
};
const applyMix = (lane, index, value) => {
 if (!Number.isInteger(lane) || lane < 0 || lane >= nativeLanes.length) return false;
 if (index === 0) nativeLanes[lane].pan = value / 100;
 else if (index === 1) nativeLanes[lane].volume = value;
 else if (index === 2) nativeLanes[lane].offsetMs = value;
 else return false;
 return true;
};
window.__JUCE__ = {backend:{
 addEventListener(name, listener) { listeners.set(name, listener); },
 emitEvent(name, {params, resultId}) {
  messages.push(params);
  const playlist = playlistResponse(params);
  const response = playlist !== null ? playlist :
   params[0]==='drop-start' && params[2]==='bad.txt' ? false :
   params[0]==='mix' ? applyMix(params[1], params[2], params[3]) :
   params[0]==='fx-add' ? 40 : params[0]==='snapshot' ? statefulSnapshot() : params[0]==='wave' ? {
   pcm:Array.from({length:200},(_,i)=>Math.sin(i/4)),rate:1000,start:0,stop:1,tune:0,level:0,reverse:false
  } : params[0]==='presets' ? [] : params[0]==='preset-library' ? testLibrary : true;
  queueMicrotask(() => listeners.get('__juce__complete')({promiseId:resultId,result:response}));
 }
}};
'''

CHECK = r'''
(async () => {
 const pause = ms => new Promise(resolve => setTimeout(resolve, ms));
 const check = (ok, text) => { if (!ok) throw Error(text); };
 const required = selector => {
  const el = document.querySelector(selector);
  check(el !== null, `required element missing: ${selector}`);
  return el;
 };
 const box = el => el.getBoundingClientRect();
 const inside = (el, parent, tol = 0.75) => {
  if (!el || !parent) return false;
  const r = box(el), p = box(parent);
  return r.top >= p.top - tol && r.bottom <= p.bottom + tol &&
         r.left >= p.left - tol && r.right <= p.right + tol;
 };
 const overlaps = (a, b) => !(a.right <= b.left + 0.5 || b.right <= a.left + 0.5 ||
                              a.bottom <= b.top + 0.5 || b.bottom <= a.top + 0.5);
 const visible = el => {
  if (!el) return false;
  const r = box(el);
  return r.width > 0.5 && r.height > 0.5 && getComputedStyle(el).display !== 'none' &&
         getComputedStyle(el).visibility !== 'hidden';
 };
 const waitUntil = async (test, label, timeout = 3000) => {
  const end = performance.now() + timeout;
  while (!test()) {
   if (performance.now() > end) throw Error(label);
   await pause(20);
  }
 };
 const assertLayout = phase => {
  const main = required('main');
  const deck = required('.deck');
  const islands = required('.sample-islands');
  const sample = required('.sample-section');
  const cadence = required('.cadence');
  const kit = required('.kit-bar');
  const fx = required('.fx');
  const strip = required('.fx-strip');
  const output = required('.master-output');
  const masthead = required('.masthead');
  const title = required('.wordmark');
  check(box(main).width === innerWidth, `${phase}: layout must use host width`);
  check(kit.parentElement === masthead, `${phase}: controls must be on the title line`);
  check(inside(kit, masthead), `${phase}: title-line controls escape the masthead`);
  check(box(kit).top >= box(masthead).top - 1 && box(kit).bottom <= box(masthead).bottom + 1,
        `${phase}: title-line controls do not share the title row`);
  check(!overlaps(box(title), box(kit)), `${phase}: title overlaps controls`);
  check(!overlaps(box(kit), box(output)), `${phase}: controls overlap output`);
  check(box(deck).top >= box(masthead).bottom - 0.5,
        `${phase}: deck overlaps the title line`);
  check(box(deck).top - box(masthead).bottom <= 12,
        `${phase}: a second toolbar row remains below the title`);
  check(document.querySelector('.demo-mark') === null,
        `${phase}: redundant kit badge must be consolidated`);
  check(getComputedStyle(required('.preset-label')).display === 'none',
        `${phase}: redundant preset label must be hidden`);
  // 0.4.0 rebalances height toward the playlist deck: 184px is the measured
  // content minimum of the sample editor at 720px with its compact controls and
  // 104px plot, down from 196px, while the plot stays readable and nothing
  // overflows.
  check(box(islands).height >= 183.5,
        `${phase}: sample row collapsed to ${box(islands).height}px, expected at least 184px`);
  const samplePlot = document.querySelector('.sample-section .plot');
  if (visible(samplePlot))
   check(box(samplePlot).height >= 90,
         `${phase}: waveform plot too short: ${box(samplePlot).height}px`);
  check(box(islands).bottom <= box(fx).top + 0.5,
        `${phase}: sample row overlaps FX: ${box(islands).bottom} > ${box(fx).top}`);
  check(inside(sample, islands) && inside(cadence, islands),
        `${phase}: sample/cadence escapes the middle row`);
  check(sample.scrollHeight <= sample.clientHeight + 1,
        `${phase}: sample content overflows its panel`);
  check(cadence.scrollHeight <= cadence.clientHeight + 1,
        `${phase}: cadence content overflows its panel`);
  for (const selector of ['.sample-section .file', '.sample-section .plot', '.sample-controls',
                          '.sample-section .trim-tools', '.sample-section [data-audition]']) {
   const el = document.querySelector(selector);
   if (visible(el)) check(inside(el, sample), `${phase}: ${selector} escapes sample panel`);
  }
  const controls = required('.sample-controls');
  check(visible(controls) && inside(controls, sample), `${phase}: sample controls escape sample panel`);
  for (const selector of ['.cadence-knob', '.preview-hold', '.cadence > label']) {
   const el = required(selector);
   check(visible(el) && inside(el, cadence), `${phase}: ${selector} escapes cadence panel`);
  }
  check(document.querySelector('.cadence-note') === null,
        `${phase}: decorative cadence caption must be removed, not hidden`);
  const repeatLabel = required('.cadence > label');
  check(repeatLabel.textContent.includes('Repeat while held'),
        `${phase}: repeat label must remain visible and named`);
  check(inside(required('.fx-head'), fx), `${phase}: FX head escapes FX panel`);
  check(document.querySelector('.fx .footnote') === null,
        `${phase}: visible FX explanatory footnote must be removed`);
  check(inside(strip, fx), `${phase}: FX strip escapes FX panel`);
  check(box(strip).bottom <= box(fx).bottom + 0.5,
        `${phase}: FX strip clipped by the panel bottom`);
  check(fx.scrollHeight <= fx.clientHeight + 1,
        `${phase}: FX panel content overflows`);
  for (const card of document.querySelectorAll('.fx-card')) {
   const cr = box(card), sr = box(strip);
   check(cr.top >= sr.top - 0.75 && cr.bottom <= sr.bottom + 0.75,
         `${phase}: FX card escapes strip vertically: ${cr.top}-${cr.bottom} vs ${sr.top}-${sr.bottom}`);
   check(inside(card.querySelector('.fx-knobs'), card), `${phase}: FX knobs escape card`);
   const caption = card.querySelector('.fx-caption');
   if (caption) {
    check(inside(caption, card), `${phase}: FX caption escapes card`);
    const labels = [...card.querySelectorAll('.fx-knobs label')];
    const lastBottom = Math.max(...labels.map(label => box(label).bottom));
    check(box(caption).top >= lastBottom - 0.75,
          `${phase}: FX caption overlaps knob labels (${card.dataset.type}: ${box(caption).top} < ${lastBottom})`);
   }
  }
  const deckContentLeft = box(deck).left - deck.scrollLeft;
  for (const lane of document.querySelectorAll('playlist-lane')) {
   const windowEl = lane.querySelector('.window');
   const head = lane.querySelector('.lane-head');
   const body = lane.querySelector('.body');
   const footer = lane.querySelector('.footer');
   const mix = lane.querySelector('.mix');
   check(windowEl && head && body && footer && mix, `${phase}: incomplete playlist lane`);
   check(head.scrollHeight <= head.clientHeight + 1,
         `${phase}: lane header clipped: ${head.scrollHeight} > ${head.clientHeight}`);
   check(inside(body, windowEl), `${phase}: lane body escapes window`);
   check(inside(footer, windowEl), `${phase}: lane footer escapes window`);
   // The deck scrolls horizontally when the lanes exceed the window, so a mix
   // strip is contained by the deck's scroll content, not its visible box.
   check(box(mix).left >= deckContentLeft - 0.75 &&
         box(mix).right <= deckContentLeft + deck.scrollWidth + 0.75,
         `${phase}: lane mix escapes the deck content`);
   for (const part of mix.querySelectorAll('label, output'))
    check(visible(part) && inside(part, mix), `${phase}: mixer control escapes mix strip`);
  }
  const bodies = [...document.querySelectorAll('playlist-lane .body')];
  if (bodies.length) {
   const minBody = Math.min(...bodies.map(body => body.clientHeight));
   // 0.3.12 measured 48px of playlist body at 900x720; this must gain
   // most of the removed toolbar row rather than leaving an empty header.
   // A classic horizontal scrollbar (Linux Chrome, 15px) legitimately costs
   // body height once the lane strip overflows; WebView2 uses an overlay
   // scrollbar that does not. Keep the stricter bound whenever it does not.
   const deckScrolls = deck.scrollWidth > deck.clientWidth + 1;
   const minimum = innerHeight <= 745 ? (deckScrolls ? 60 : 68) : (deckScrolls ? 68 : 76);
   check(minBody >= minimum,
         `${phase}: playlist body height ${minBody}px is below ${minimum}px after reclaiming the toolbar row`);
  }
  check(getComputedStyle(strip).overflowX === 'auto',
        `${phase}: FX strip must scroll only when needed`);
  const badge = required('[data-plugin-version]');
  check(badge.textContent === 'v0.4.0', `${phase}: native-backed version label: ${badge.textContent}`);
  check(box(badge).width > 0 && inside(badge, kit), `${phase}: version label must be visible in the kit bar`);
  check(!overlaps(box(badge), box(output)), `${phase}: version label overlaps the output control`);
  return {sample, cadence, fx, strip};
 };
 try {
  const qparams = new URLSearchParams(location.search);
  const testState = qparams.get('state') || 'single';
  const wantW = Number(qparams.get('w')), wantH = Number(qparams.get('h'));
  await waitUntil(() => document.documentElement.dataset.shooterNative === 'ready',
                  'native page initialization', 4000);
  check(innerWidth === wantW && innerHeight === wantH,
        `real viewport ${innerWidth}x${innerHeight}, expected ${wantW}x${wantH}`);
  check(getComputedStyle(document.documentElement).overflowY === 'hidden', 'page must not expose a scrollbar');
  check(getComputedStyle(document.body).transform === 'none', 'native controls must not be globally scaled');
  check(document.body.scrollWidth <= innerWidth + 1 && document.body.scrollHeight <= innerHeight + 1,
        'page content must not overflow the host viewport');
  const initial = assertLayout('initial');
  const {sample, fx, strip, cadence} = initial;

  // Playlist management stays reachable after moving the controls into the
  // title line; its dropdown must not be clipped by the masthead.
  const playlistMenu = required('#playlist-menu');
  const playlistSummary = playlistMenu.querySelector('summary');
  playlistSummary.click();
  await waitUntil(() => visible(playlistMenu.querySelector('.kit-panel')),
                  'playlist menu did not open from the title line');
  const playlistPanel = playlistMenu.querySelector('.kit-panel');
  const pp = box(playlistPanel);
  check(pp.left >= 0 && pp.right <= innerWidth + 1 && pp.top >= 0 && pp.bottom <= innerHeight + 1,
        `playlist menu escapes the viewport: ${JSON.stringify(pp)}`);
  playlistSummary.click();
  await pause(60);

  if (testState === 'empty') {
   check(document.querySelectorAll('playlist-lane .row').length === 0, 'empty kit must not invent demo rows');
   check(strip.scrollWidth <= strip.clientWidth + 1, 'empty FX chain must not force a scrollbar');
   check(document.querySelectorAll('.fx-card').length === 0, 'empty FX chain must not invent cards');
   const add = required('.fx-add');
   add.querySelector('summary').click();
   await waitUntil(() => visible(add.querySelector('.fx-add-options')), 'empty FX add menu did not open');
   const options = add.querySelector('.fx-add-options');
   check(visible(options) && inside(options, strip), 'empty FX add menu escapes the strip');
   const choices = [...options.querySelectorAll('button')];
   check(choices.length >= 5 && choices.every(button => visible(button) && inside(button, strip)),
         'empty FX effect choices must remain reachable');
   // New Add FX creates the measured four-control model, not the legacy card.
   const disperserChoice = choices.find(button => button.textContent === 'Disperser');
   check(disperserChoice !== undefined, 'Disperser must be offered by Add FX');
   disperserChoice.click();
   await waitUntil(() => document.querySelector('.fx-card[data-type=disperser][data-model="1"]'),
                   'new Disperser card did not appear');
   const newCard = required('.fx-card[data-type=disperser][data-model="1"]');
   const newLabels = [...newCard.querySelectorAll('.fx-knobs label .knob-name')].map(el => el.textContent);
   check(newLabels.length === 4 && newLabels.join('|') === 'Frequency|Amount|Mix|Pinch',
         `measured Disperser labels ${newLabels.join('|')}`);
   const newOutputs = [...newCard.querySelectorAll('.fx-knobs output')].map(el => el.textContent);
   check(newOutputs.join('|') === '200 Hz|16 st|100 %|0.50 Q',
         `measured Disperser defaults ${newOutputs.join('|')}`);
   const frequencyInput = newCard.querySelector('input[aria-label="Frequency"]');
   check(frequencyInput !== null && frequencyInput.min === '0' && frequencyInput.max === '1',
         'measured Frequency must expose the normalized logarithmic gesture');
   frequencyInput.value = '0.5';
   frequencyInput.dispatchEvent(new Event('input', {bubbles:true}));
   await waitUntil(() => messages.some(m => m[0] === 'fx-param' && m[3] === 1 &&
                                           Math.abs(m[4] - 632.4555) < 0.1),
                   'measured Frequency did not convert to Hz');
   assertLayout('measured Add FX');
   add.querySelector('summary').click(); await pause(60);
  }

  if (testState === 'full') {
   const rows = [...document.querySelectorAll('playlist-lane .row')];
   check(rows.length === 14 && rows.every(row => row.title.startsWith('long-native-')), 'native full lane rows');
   check(document.querySelectorAll('.fx-card').length === 7, 'full FX chain rendered');
   const legacyCard = required('.fx-card[data-type=disperser][data-model="0"]');
   const legacyLabels = [...legacyCard.querySelectorAll('.fx-knobs label .knob-name')].map(el => el.textContent);
   check(legacyLabels.length === 3 && legacyLabels.join('|') === 'Frequency|Amount|Mix',
         `legacy Disperser must keep three controls, got ${legacyLabels.join('|')}`);
   check(legacyCard.querySelector('.fx-caption')?.textContent === 'LEGACY',
         'legacy Disperser must be labelled');
   const measuredCard = required('.fx-card[data-type=disperser][data-model="1"]');
   const measuredLabels = [...measuredCard.querySelectorAll('.fx-knobs label .knob-name')].map(el => el.textContent);
   check(measuredLabels.length === 4 && measuredLabels.join('|') === 'Frequency|Amount|Mix|Pinch',
         `measured Disperser controls ${measuredLabels.join('|')}`);
   const body = document.querySelector('playlist-lane .body');
   check(body.scrollHeight > body.clientHeight && getComputedStyle(body).overflowY === 'auto',
         'long sample list must scroll inside its lane');
   if (strip.scrollWidth > strip.clientWidth) {
    check(strip.scrollWidth > strip.clientWidth + 1, 'FX chain should report horizontal overflow');
    check(strip.scrollHeight <= strip.clientHeight + 1,
          `FX strip content clipped vertically: ${strip.scrollHeight} > ${strip.clientHeight}`);
   }
   const firstMenu = required('.fx-card .fx-menu');
   firstMenu.querySelector('summary').click();
   await waitUntil(() => visible(firstMenu.querySelector('div')), 'FX card menu did not open');
   const menu = firstMenu.querySelector('div');
   check(inside(menu, strip), 'FX card menu must not be clipped');
   firstMenu.querySelector('summary').click(); await pause(60);
   strip.scrollLeft = strip.scrollWidth; await pause(80);
   const add = required('.fx-add');
   add.querySelector('summary').click();
   await waitUntil(() => inside(add, strip), 'opened FX add card did not scroll into view');
   check(inside(add, strip), 'opened FX add card must scroll into view');
   const options = add.querySelector('.fx-add-options');
   check(visible(options) && inside(options, strip), 'full FX add menu escapes the strip');
   const choices = [...options.querySelectorAll('button')];
   check(choices.length >= 5 && choices.every(button => visible(button) && inside(button, strip)),
         'full FX effect choices must remain reachable');
   add.querySelector('summary').click(); await pause(80);
   strip.scrollLeft = 0; await pause(60);
   // A native snapshot restores measured values without converting or bouncing
   // the slot back to legacy ranges.
   const restoredRack = testRack.map(entry => entry.id === 8
     ? {...entry, values:[24,800,80,8]} : entry);
   listeners.get('shooter-snapshot')({...testSnap, lanes: testSnap.lanes.map((lane, index) =>
     index === 0 ? {...lane, rack:restoredRack} : lane)});
   await waitUntil(() => {
     const outputs = [...document.querySelectorAll('.fx-card[data-model="1"] .fx-knobs output')]
       .map(output => output.textContent);
     return outputs.join('|') === '800 Hz|24 st|80 %|8.00 Q';
   }, 'measured Disperser values were not restored from the native snapshot');
   assertLayout('full after menus');
  }

  if (testState === 'single') {
   const rows = [...document.querySelectorAll('playlist-lane .row')];
   check(rows.length === 2 && rows.every(row => row.title.startsWith('native-')), 'no demo samples');
   check(required('.master-output').querySelector('input').valueAsNumber === -2 &&
         document.querySelector('.cadence-knob input').valueAsNumber === 9, 'native parameter state');
   rows[0].click();
   await waitUntil(() => editor.duration === 200 && !editor.hidden && !editor.multi,
                   'native single waveform did not settle');
   assertLayout('single selection');
   const height = editor.plot.getBoundingClientRect().height;
   check(height > 100, 'waveform must remain readable');
   rows[1].dispatchEvent(new MouseEvent('click', {bubbles:true, ctrlKey:true}));
   await waitUntil(() => editor.multi?.entries.length === 2 &&
                         editor.plot.querySelectorAll('.multi-row').length === 2,
                   'native multi waveform did not settle');
   assertLayout('multi selection');
   check(editor.plot.getBoundingClientRect().height === height, 'plot jumped after switching to multi');
   tune.value = 3; tune.dispatchEvent(new Event('input', {bubbles:true}));
   document.querySelector('[data-slot] .power').click(); await pause(120);
   check(messages.some(m => m[0] === 'edit' && m[1] === 2 && m[2].length === 2 && m[3] === 3),
         'batch edit routing');
   check(messages.some(m => m[0] === 'fx-power' && m[1] === 0 && m[2] === 7 && m[3] === false),
         'FX bypass routing');
   check(!previewButton.disabled && previewButton.textContent === 'Hold to fire', 'native fire button enabled');
   previewButton.dispatchEvent(new PointerEvent('pointerdown', {bubbles:true, button:0, pointerId:41}));
   previewButton.dispatchEvent(new PointerEvent('pointerup', {bubbles:true, button:0, pointerId:41}));
   await pause(80);
   check(messages.some(m => m[0] === 'preview' && m[1] === true) &&
         messages.some(m => m[0] === 'preview' && m[1] === false), 'hold/release reaches native engine');
   previewButton.dispatchEvent(new KeyboardEvent('keydown', {bubbles:true, key:' ', code:'Space'}));
   check(previewButton.getAttribute('aria-pressed') === 'true', 'keyboard fires kit');
   window.dispatchEvent(new Event('blur'));
   check(previewButton.getAttribute('aria-pressed') === 'false', 'focus loss releases trigger');
   const repeat = document.querySelector('input[aria-label="Repeat while held"]');
   repeat.checked = false; repeat.dispatchEvent(new Event('change'));
   check(messages.some(m => m[0] === 'global' && m[1] === 2 && m[2] === 0),
         'repeat mode remains independently editable');

  // Offset is ms (0..3000), not the old disabled 0..100 preview, and must not
  // accidentally write the volume parameter.
  const offsetControl = document.querySelector('playlist-lane .mix label:nth-child(3)');
  const offsetInput = offsetControl.querySelector('input');
  check(offsetInput.min === '0' && offsetInput.max === '3000' && offsetInput.step === '1',
        `offset range ${offsetInput.min}..${offsetInput.max} step ${offsetInput.step}`);
  offsetInput.value = '1500';
  offsetInput.dispatchEvent(new Event('input', {bubbles:true}));
  await pause(40);
  check(messages.some(m => m[0] === 'mix' && m[1] === 0 && m[2] === 2 && m[3] === 1500),
        'offset knob does not reach native mix index 2');
  check(!messages.some(m => m[0] === 'mix' && m[2] === 1 && m[3] === 1500),
        'offset must not write the volume parameter');
  const offsetOutput = offsetControl.querySelector('output');
  check(offsetOutput.textContent === '1.50 s' &&
        offsetInput.getAttribute('aria-valuetext') === '1.50 s',
        `offset readout ${offsetOutput.textContent} / ${offsetInput.getAttribute('aria-valuetext')}`);
  check(offsetInput.closest('.knob').style.background.includes('conic-gradient'),
        'offset progress arc was not redrawn');

  // Mouse focus must not draw the web-like ring; keyboard focus must stay
  // visible on the designed knob.
  const focusKnob = required('.mix .knob');
  const focusInput = focusKnob.querySelector('input');
  window.dispatchEvent(new PointerEvent('pointerdown', {bubbles:true, pointerId:77}));
  focusInput.focus();
  await pause(20);
  check(!focusKnob.classList.contains('is-keyboard-focus') &&
        getComputedStyle(focusKnob).outlineStyle === 'none',
        'mouse focus still draws a knob ring');
  focusInput.blur();
  await pause(10);
  window.dispatchEvent(new KeyboardEvent('keydown', {bubbles:true, key:'Tab', code:'Tab'}));
  focusInput.focus();
  await pause(20);
  check(focusKnob.classList.contains('is-keyboard-focus') &&
        getComputedStyle(focusKnob).outlineStyle !== 'none',
        `keyboard focus ring missing: class=${focusKnob.className} outline=${getComputedStyle(focusKnob).outlineStyle} active=${document.activeElement === focusInput} visible=${focusInput.matches(':focus-visible')}`);

  const data = new DataTransfer();
   data.items.add(new File(['bad'], 'bad.txt'));
   data.items.add(new File([new Uint8Array(65536), 'ABCD'], 'dropped.wav'));
   const laneBodies = document.querySelectorAll('playlist-lane .body');
   const target = laneBodies[1];
   const drag = new DragEvent('dragover', {bubbles:true, cancelable:true, dataTransfer:data});
   target.dispatchEvent(drag);
   check(drag.defaultPrevented, 'playlist accepts external file drag');
   target.dispatchEvent(new DragEvent('drop', {bubbles:true, cancelable:true, dataTransfer:data}));
   check(laneBodies[1].querySelectorAll('.row').length === 0, 'demo drop handler must not invent a row');
   await waitUntil(() => messages.some(m => m[0] === 'drop-finish'), 'file import did not finish', 6000);
   check(messages.some(m => m[0] === 'drop-start' && m[1] === 1 && m[2] === 'dropped.wav' &&
                            m[3] === 65540), 'drop targets correct playlist');
   const chunks = messages.filter(m => m[0] === 'drop-chunk');
   check(chunks.length === 2 && atob(chunks[0][1]).length === 65536 &&
         chunks[1][1] === 'QUJDRA==' && messages.filter(m => m[0] === 'drop-finish').length === 1,
         'file bytes reach native adapter in bounded chunks: ' +
         JSON.stringify(chunks.map(chunk => [chunk[1].length, chunk[1] === 'QUJDRA==' ? 'tail' : 'head'])) + ' ' +
         JSON.stringify(messages.filter(m => m[0].startsWith('drop')).map(m => [m[0], m[2] || null])));
   check(kitStatus.textContent.includes('bad.txt'), 'rejected file has visible feedback');
   assertLayout('after import');

   // A long current preset name must stay on the title line without overlap.
   const longName = 'Very Long Current Preset Name For Header Layout 01';
   listeners.get('shooter-snapshot')({...testSnap, preset:longName});
   await waitUntil(() => required('#preset-menu > summary').textContent.includes(longName),
                   'long preset name did not reach the title-line opener');
   assertLayout('long preset name');
   listeners.get('shooter-snapshot')(testSnap);

   // The decorative "Full kit / Post-FX" caption is gone; the gate, the real
   // status region and Repeat while held remain.
   check(document.querySelector('.cadence-note') === null, 'cadence caption must be removed');
   check(required('.preview-hold').textContent === 'Hold to fire', 'hold-to-fire gate must remain');
   check(required('.cadence > label').textContent.includes('Repeat while held'),
         'repeat checkbox must remain');
   check(!visible(required('.cadence-status')), 'an empty status must not reserve a visible row');

   // One indicator-band metric for every knob size and every fill state.
   const bandOf = label => {
    const knob = label.querySelector('.knob');
    const cap = label.querySelector('.cap');
    return (knob.getBoundingClientRect().width - cap.getBoundingClientRect().width) / 2;
   };
   const expectedBand = knob => {
    const size = knob.getBoundingClientRect().width;
    return Math.min(4, Math.max(2, size * 0.075));
   };
   const mixLabels = [...document.querySelectorAll('playlist-lane .mix label')].slice(0, 3);
   const mixBands = mixLabels.map(bandOf);
   check(mixBands.length === 3 && Math.max(...mixBands) - Math.min(...mixBands) < 0.02,
         `Pan/Volume/Offset bands differ: ${mixBands}`);
   for (const label of mixLabels) {
    const knob = label.querySelector('.knob');
    check(Math.abs(bandOf(label) - expectedBand(knob)) < 0.06,
          `mix band ${bandOf(label)} vs expected ${expectedBand(knob)} for ${label.querySelector('.knob-name').textContent}`);
    const tick = getComputedStyle(label.querySelector('.index'), '::before');
    check(tick.width === '2px' && tick.height === '4px', `mix tick ${tick.width}x${tick.height}`);
   }
   for (const selector of ['.sample-controls .knob', '.fx-knobs .knob', '.cadence-knob .knob',
                           '.master-output .knob']) {
    const knob = document.querySelector(selector);
    if (!knob) continue;
    const cap = knob.querySelector('.cap');
    const band = (knob.getBoundingClientRect().width - cap.getBoundingClientRect().width) / 2;
    check(Math.abs(band - expectedBand(knob)) < 0.06,
          `${selector} band ${band} vs ${expectedBand(knob)} (size ${knob.getBoundingClientRect().width})`);
   }
   const setMixValue = (label, value) => {
    const input = label.querySelector('input');
    input.value = String(value);
    input.dispatchEvent(new Event('input', {bubbles:true}));
   };
   setMixValue(mixLabels[0], -100);
   setMixValue(mixLabels[1], -60);
   setMixValue(mixLabels[2], 3000);
   await pause(40);
   const acrossBands = mixLabels.map(bandOf);
   check(Math.max(...acrossBands) - Math.min(...acrossBands) < 0.02,
         `band changed with values: ${acrossBands}`);
   check(required('playlist-lane .mix label:nth-child(3) output').textContent === '3.00 s',
         'offset maximum must read 3.00 s');

   // Native-backed playlist create / rename / remove through the panel.
   let promptCalls = 0;
   const realPrompt = window.prompt, realConfirm = window.confirm;
   window.prompt = () => { ++promptCalls; return 'x'; };
   window.confirm = () => { ++promptCalls; return true; };
   const laneCount = () => document.querySelectorAll('playlist-lane').length;
   const laneByLabel = label => [...document.querySelectorAll('playlist-lane')]
     .find(lane => lane.label === label);
   const openPlaylistPanel = async () => {
    const menu = required('#playlist-menu');
    if (!menu.open) { menu.querySelector('summary').click(); }
    await waitUntil(() => visible(document.querySelector('#playlist-menu-panel .kit-list')),
                    'playlist menu did not open');
   };
   const submitDraft = async name => {
    const input = required('#playlist-menu-panel .kit-form input');
    input.value = name;
    input.dispatchEvent(new Event('input', {bubbles:true}));
    required('#playlist-menu-panel [data-playlist-submit]').click();
   };

   const addControl = required('.playlist-add-control');
   check(visible(addControl) && addControl.getAttribute('aria-label') === 'Create playlist',
         'create-playlist control must be visible and named without adding a row');
   addControl.click();
   await waitUntil(() => visible(document.querySelector('#playlist-menu-panel .kit-form input')),
                   'create form did not open from the title-line control');
   await submitDraft('Muzzle Flash');
   await waitUntil(() => laneCount() === 5 && laneByLabel('Muzzle Flash'),
                   'custom playlist was not created');
   check(messages.some(m => m[0] === 'playlist-add' && m[1] === 'Muzzle Flash'),
         'create reached native playlist-add');
   check(document.querySelector('#active-name').textContent === 'Muzzle Flash',
         'the new playlist must become active');
   check(!required('#playlist-menu').open, 'the menu must close after create');
   await waitUntil(() => document.activeElement === laneByLabel('Muzzle Flash')?.querySelector('.title'),
                   'focus did not return to the new lane title');
   assertLayout('after playlist create');

   // Built-in lanes can be renamed; their samples and FX survive.
   const transient = laneByLabel('Transient');
   transient.querySelector('.title').click();
   await pause(40);
   await openPlaylistPanel();
   check(document.querySelector('#playlist-menu-panel [data-playlist-remove]') === null,
         'base playlists must not offer remove');
   required('#playlist-menu-panel [data-playlist-rename]').click();
   await waitUntil(() => visible(document.querySelector('#playlist-menu-panel .kit-form input')),
                   'rename form did not open');
   await submitDraft('Impact');
   await waitUntil(() => laneByLabel('Impact'), 'base playlist was not renamed');
   check(messages.some(m => m[0] === 'playlist-rename' && m[1] === 0 && m[2] === 'Impact'),
         'base rename reached native playlist-rename');
   const renamed = laneByLabel('Impact');
   check(renamed.querySelectorAll('.row').length === 2, 'rename must keep the samples');
   check(document.querySelectorAll('.fx-card').length === 1 &&
         document.querySelector('#fx-lane').textContent === 'Impact',
         'rename must keep the active FX chain');
   check(!renamed.custom, 'a renamed base playlist stays a base playlist');
   await waitUntil(() => document.activeElement === laneByLabel('Impact')?.querySelector('.title'),
                   'focus did not return to the renamed lane title');

   // Sequence/Random is a native control, refreshed both ways from snapshots.
   const baseMode = laneByLabel('Impact').modeInput;
   check(!baseMode.disabled, 'mode select must be enabled');
   check(baseMode.value === 'Sequence', `lane mode starts Sequence, got ${baseMode.value}`);
   baseMode.value = 'Random';
   baseMode.dispatchEvent(new Event('change', {bubbles:true}));
   await waitUntil(() => messages.some(m => m[0] === 'playlist-mode' && m[1] === 0 && m[2] === 'random'),
                   'mode change did not reach native playlist-mode');
   await waitUntil(() => laneByLabel('Impact')?.modeInput.value === 'Random'
                          && laneByLabel('Impact')?.modeInput.getAttribute('aria-label').includes('Random')
                          && nativeLanes[0].mode === 'random',
                   'mode change did not refresh from the native snapshot');
   check(laneByLabel('Impact').modeInput.getAttribute('aria-label').includes('Random'),
         'mode accessible name must include the actual mode');

   // Native -> UI: a fresh snapshot must update the visible select.
   nativeLanes[1].mode = 'random';
   listeners.get('shooter-snapshot')(statefulSnapshot());
   await waitUntil(() => laneByLabel('Kick')?.modeInput.value === 'Random',
                   'snapshot mode did not reach the visible control');
   check(laneByLabel('Kick').modeInput.getAttribute('aria-label').includes('Random'),
         'snapshot mode accessible name');

   // A rejected IPC change must revert and report, not fake success.
   const mechMode = laneByLabel('Mech').modeInput;
   mechMode.value = 'Random';
   mechMode.dispatchEvent(new Event('change', {bubbles:true}));
   await waitUntil(() => kitStatus.textContent.includes('Mode rejected'),
                   'rejected mode did not surface a status error');
   check(mechMode.value === 'Sequence', `rejected mode must revert, got ${mechMode.value}`);
   check(nativeLanes[2].mode === 'sequence', 'rejected mode must not change native state');
   check(!mechMode.disabled, 'mode select must be re-enabled after a failed IPC call');

   // The custom lane uses the same native mode path.
   const customMode = laneByLabel('Muzzle Flash').modeInput;
   check(!customMode.disabled, 'custom lane mode select must be enabled');
   customMode.value = 'Random';
   customMode.dispatchEvent(new Event('change', {bubbles:true}));
   await waitUntil(() => messages.some(m => m[0] === 'playlist-mode' && m[1] === 4 && m[2] === 'random'),
                   'custom lane mode did not reach native');
   await waitUntil(() => laneByLabel('Muzzle Flash')?.modeInput.value === 'Random'
                          && laneByLabel('Muzzle Flash')?.modeInput.getAttribute('aria-label').includes('Random')
                          && nativeLanes[4].mode === 'random',
                   'custom lane mode did not refresh from snapshot');

   // Duplicate and native errors stay in the form and never mutate the kit.
   addControl.click();
   await waitUntil(() => visible(document.querySelector('#playlist-menu-panel .kit-form input')),
                   'duplicate form did not open');
   await submitDraft('Impact');
   await waitUntil(() => document.querySelector('#playlist-menu-panel .kit-error')?.textContent
                          .includes('already exists'), 'duplicate-name error missing');
   check(laneCount() === 5, 'duplicate names must not create a playlist');
   await submitDraft('Forced Native Error');
   await waitUntil(() => document.querySelector('#playlist-menu-panel .kit-error')?.textContent
                          === 'Native rejected the name', 'native error message not shown');
   check(laneCount() === 5, 'a native failure must not create a playlist');
   required('#playlist-menu-panel [data-playlist-cancel]').click();
   required('#playlist-menu').open = false;
   await pause(40);

   // Remove is explicit, custom-only and keeps the audio files.
   const custom = laneByLabel('Muzzle Flash');
   custom.querySelector('.title').click();
   await pause(40);
   await openPlaylistPanel();
   required('#playlist-menu-panel [data-playlist-remove]').click();
   await waitUntil(() => document.querySelector('#playlist-menu-panel [data-confirm-remove]'),
                   'remove confirmation did not open');
   check(document.querySelector('#playlist-menu-panel').textContent.includes('audio files stay on disk'),
         'remove confirmation must say the audio files are kept');
   document.querySelector('#playlist-menu-panel [data-confirm-remove]').click();
   await waitUntil(() => laneCount() === 4 && !laneByLabel('Muzzle Flash'),
                   'custom playlist was not removed');
   check(messages.some(m => m[0] === 'playlist-remove' && m[1] === 4),
         'remove reached native playlist-remove');
   check(laneByLabel('Impact')?.querySelectorAll('.row').length === 2,
         'removing a custom playlist kept the other samples');
   check(promptCalls === 0, 'playlist actions must not depend on window.prompt/confirm');

   // Sixteen playlists: the deck scrolls inside its panel, the page does not.
   for (let i = 0; i < 12; ++i) {
    nativeLanes.push({id:nativeLanes.length, name:`Extra ${i + 1}`, mode:'sequence', rows:[],
                      pan:0, volume:0, offsetMs:0, rack:[], custom:true});
   }
   listeners.get('shooter-snapshot')(statefulSnapshot());
   await waitUntil(() => laneCount() === 16, 'sixteen playlists did not render');
   check(document.documentElement.scrollWidth === document.documentElement.clientWidth,
         `page horizontal scrollbar at 16 lanes: ${document.documentElement.scrollWidth}/${document.documentElement.clientWidth}`);
   check(document.documentElement.scrollHeight === document.documentElement.clientHeight,
         `page vertical scrollbar at 16 lanes: ${document.documentElement.scrollHeight}/${document.documentElement.clientHeight}`);
   const deckEl = required('.deck');
   check(deckEl.scrollWidth > deckEl.clientWidth, 'deck must scroll internally with 16 lanes');
   const lastLane = [...document.querySelectorAll('playlist-lane')].at(-1);
   lastLane.scrollIntoView({block:'nearest', inline:'nearest'});
   await pause(40);
   check(lastLane.getBoundingClientRect().right <= deckEl.getBoundingClientRect().right + 1,
         'last playlist must be reachable by the deck scroll');
   addControl.click();
   await waitUntil(() => visible(document.querySelector('#playlist-menu-panel .kit-form input')),
                   'limit form did not open');
   await submitDraft('Overflow');
   await waitUntil(() => document.querySelector('#playlist-menu-panel .kit-error')?.textContent
                          .includes('Limit reached'), '16-playlist limit error missing');
   check(laneCount() === 16, 'limit error must not create a playlist');
   document.querySelector('#playlist-menu-panel [data-playlist-cancel]')?.click();
   window.prompt = realPrompt;
   window.confirm = realConfirm;
  }

  const badge = required('[data-plugin-version]');
  listeners.get('shooter-snapshot')({...testSnap, version:'9.9.9'});
  await waitUntil(() => badge.textContent === 'v9.9.9', 'version label is not driven by the native snapshot');
  listeners.get('shooter-snapshot')(testSnap);
  await waitUntil(() => badge.textContent === 'v0.4.0', 'version label did not restore with the snapshot');
  document.documentElement.dataset.result = 'pass';
 } catch (error) {
  document.documentElement.dataset.result = error.message;
 }
})();
'''

def chrome_command(window_width, window_height, profile, extra):
    return [CHROME, '--headless', '--disable-gpu', '--disable-background-networking',
            '--no-first-run', f'--window-size={window_width},{window_height}',
            f'--user-data-dir={profile}', *extra]


def chrome_offset(tmp):
    """Headless Chrome reserves browser chrome above the page; measure it once."""
    probe = Path(tmp) / 'probe.html'
    probe.write_text('<script>document.documentElement.dataset.vp = innerWidth + "x" + innerHeight</script>')
    result = subprocess.run(chrome_command(800, 600, Path(tmp) / 'probe-profile',
                                           ['--virtual-time-budget=1000', '--dump-dom', probe.as_uri()]),
                            check=True, capture_output=True, text=True, timeout=30)
    line = next(line for line in result.stdout.splitlines() if line.startswith('<html'))
    match = re.search(r'data-vp="(\d+)x(\d+)"', line)
    if not match:
        raise SystemExit(f'cannot measure Chrome viewport: {line[:300]}')
    return 600 - int(match.group(2))


def build_page(root):
    page = (ROOT / 'ui/shooter-kit.html').read_text().replace('loadPersistedPresets();', '')
    page = page.replace('<main>', '<link rel="stylesheet" href="preset-browser.css">\n<main>')
    page = page.replace('</html>', '<script>' + STUB + '</script>'
                        + '<script src="preset-browser.js"></script>'
                        + '<script src="adapter.js"></script>'
                        + '<script>' + CHECK + '</script></html>')
    (root / 'page.html').write_text(page)
    (root / 'preset-browser.css').write_bytes((ROOT / 'ui/preset-browser.css').read_bytes())
    (root / 'preset-browser.js').write_bytes((ROOT / 'ui/preset-browser.js').read_bytes())
    (root / 'adapter.js').write_bytes((ROOT / 'ui/native-bridge.js').read_bytes())
    return root / 'page.html'


def run_state(root, state, width, height, offset):
    profile = root / f'profile-{state}-{width}'
    url = (root / 'page.html').as_uri() + f'?state={state}&w={width}&h={height}'
    result = subprocess.run(chrome_command(width, height + offset, profile,
                                           ['--virtual-time-budget=9000', '--dump-dom', url]),
                            check=True, capture_output=True, text=True, timeout=45)
    line = next((line for line in result.stdout.splitlines() if line.startswith('<html')), '')
    match = re.search(r'data-result="([^"]*)"', line)
    if not match:
        raise SystemExit(f'{state} {width}x{height}: no test result in DOM')
    message = html.unescape(urllib.parse.unquote(match.group(1)))
    if message != 'pass':
        raise SystemExit(f'{state} {width}x{height}: {message}')


def main():
    with tempfile.TemporaryDirectory(prefix='shooter-web-test-') as tmp:
        root = Path(tmp)
        offset = chrome_offset(tmp)
        build_page(root)
        cases = ([(state, width, height) for state in ('empty', 'full') for width, height in VIEWPORTS]
                 + [('single', 900, 720), ('single', 1130, 820), ('single', 1500, 1000)])
        for index, (state, width, height) in enumerate(cases, 1):
            run_state(root, state, width, height, offset)
            print(f'PASS [{index}/{len(cases)}] {state} {width}x{height}: '
                  'layout, version, native wiring (stubbed JUCE IPC)')
        print(f'{len(cases)} of {len(cases)} Chrome cases passed')


if __name__ == '__main__':
    main()
