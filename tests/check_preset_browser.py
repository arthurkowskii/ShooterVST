"""Real-Chrome regression for the Shooter Kit preset browser.

The native IPC is replaced by a stateful in-page mock: every mutation changes
the mock library and every read returns the current data, so a permissive stub
cannot make the UI look correct. Only the native disk layer is mocked; native
persistence itself is covered by tests/TestMain.cpp.

Run: python3 tests/check_preset_browser.py
"""

from pathlib import Path
import html
import json
import os
import re
import subprocess
import tempfile
import time
import urllib.parse

from check_web_screens import CDP, free_port, png_size

ROOT = Path(__file__).resolve().parents[1]
CHROME = os.environ.get('CHROME', 'google-chrome')
VIEWPORTS = [(900, 720), (1130, 820), (1500, 1000)]

PRESET_STUB = r'''
(() => {
const messages = [];
const listeners = new Map();
window.addEventListener('error', event => { document.documentElement.dataset.jsError = `${event.message} @ ${event.filename}:${event.lineno}`; });
window.addEventListener('unhandledrejection', event => { document.documentElement.dataset.jsError = 'rejection: ' + (event.reason?.message || event.reason); });
const testParams = new URLSearchParams(location.search);
const initialState = testParams.get('state') || 'rich';
let uid = 500;

const clone = value => JSON.parse(JSON.stringify(value));

function makeLibrary() {
 const collections = [{id:'root', name:'Unfiled', isRoot:true, count:0}];
 if (initialState === 'rich') collections.push(
  {id:'folder:Impacts', name:'Impacts', isRoot:false, count:0},
  {id:'folder:Weapons', name:'Weapons', isRoot:false, count:0},
  {id:'folder:Empty Folder', name:'Empty Folder', isRoot:false, count:0});
 const presets = [];
 const add = (name, collectionId, extra = {}) => {
  const collection = collections.find(item => item.id === collectionId);
  const preset = {
   id: collectionId + '/' + name + '.shkpreset',
   collectionId,
   collection: collection ? collection.name : 'Unfiled',
   name,
   tags: [],
   favorite: false,
   author: '',
   description: '',
   valid: true,
   modified: uid++,
   ...extra
  };
  presets.push(preset);
  return preset;
 };
 if (initialState === 'rich') {
  add('Heavy Hit', 'folder:Impacts', {tags:['impact','metal'], favorite:true, author:'QA Fixture', description:'Fixture content, not a user preset.'});
  add('Shared Name', 'folder:Impacts', {tags:['impact'], author:'QA Fixture'});
  add('Shared Name', 'folder:Weapons', {tags:['metal'], favorite:true});
  add('Long Range Cannon With A Deliberately Long Descriptive Name', 'folder:Weapons', {tags:['impact','metal','long-name'], author:'QA Fixture'});
  add('Arcade Pop', 'folder:Impacts', {tags:['arcade'], favorite:true});
  add('Distant Thunder', 'folder:Weapons', {tags:['ambience'], author:'QA Fixture'});
  add('Muzzle Snap', 'folder:Impacts', {tags:['impact','muzzle']});
  add('Metal Creak', 'folder:Weapons', {tags:['metal','foley']});
  add('Deep Boom', 'root', {tags:['impact'], author:'QA Fixture'});
  add('Legacy Loose Kit', 'root', {});
  for (let i = 0; i < 24; i += 1) {
   add(`Fixture Preset ${String(i + 1).padStart(2, '0')}`, i % 2 ? 'folder:Weapons' : 'folder:Impacts',
       {tags:[i % 3 ? 'impact' : 'metal', i % 4 ? 'fixture' : 'foley'],
        favorite:i % 5 === 0, author:i % 2 ? 'QA Fixture' : '',
        description:'Fixture content only.'});
  }
  for (let i = 1; i <= 8; i += 1) {
   const name = `Fixture Folder ${String(i).padStart(2, '0')}`;
   collections.push({id:'folder:' + name, name, isRoot:false, count:0});
  }
  add('Unreadable Fixture', 'folder:Empty Folder', {valid:false});
 }
 const library = {collections, presets, current:{id:'', name:'No preset', collection:'', collectionId:'', exists:false}};
 if (presets.length) {
  const first = presets[0];
  library.current = {id:first.id, name:first.name, collection:first.collection, collectionId:first.collectionId, exists:true};
 }
 return library;
}

const library = makeLibrary();
const snapshot = () => {
 const current = library.current;
 const presetName = current && current.name ? current.name : 'No preset';
 return {
  preset: presetName,
  presetInfo: {id:current?.id || '', name:presetName, collection:current?.collection || '', collectionId:current?.collectionId || '', exists:!!current?.id},
  globals: [0, 8, 1],
  version: '0.3.15',
  lanes: [
   {name:'Transient', rows:[{name:'fixture-hit.wav'},{name:'fixture-tail.wav'}], pan:0, volume:0, offsetMs:0, rack:[]},
   {name:'Kick', rows:[], pan:0, volume:0, offsetMs:0, rack:[]},
   {name:'Mech', rows:[], pan:0, volume:0, offsetMs:0, rack:[]},
   {name:'Tail', rows:[], pan:0, volume:0, offsetMs:0, rack:[]}
  ]
 };
};

function refreshCounts() {
 for (const collection of library.collections)
  collection.count = library.presets.filter(preset => preset.collectionId === collection.id).length;
}
function setCurrent(preset) {
 library.current = preset ? {id:preset.id, name:preset.name, collection:preset.collection, collectionId:preset.collectionId, exists:true}
  : {id:'', name:'No preset', collection:'', collectionId:'', exists:false};
}
function findPreset(id) { return library.presets.find(preset => preset.id === id) || null; }
function collectionName(collectionId) {
 return library.collections.find(collection => collection.id === collectionId)?.name || '';
}
function fail(code, message) { return {ok:false, code, message}; }
function success(extra = {}) {
 refreshCounts();
 return {ok:true, ...extra, library:clone(library)};
}
function validName(name) {
 return !!name && name.trim() === name && name.length <= 64 && !/[\/\\]/.test(name);
}

function handle(params) {
 const op = params[0];
 if (op === 'snapshot') return snapshot();
 if (op === 'preset-library') { refreshCounts(); return clone(library); }
 if (op === 'presets') return library.presets.map(preset => ({name:preset.name, group:preset.collection}));
 if (op === 'preset-load') {
  const preset = findPreset(params[1]);
  if (!preset) return fail('not-found', 'Preset not found');
  setCurrent(preset);
  return {ok:true, snapshot:snapshot(), library:clone(library)};
 }
 if (op === 'preset-save-as') {
  const collectionId = String(params[1] || '');
  const name = String(params[2] || '');
  const overwrite = params[3] === true;
  if (!validName(name)) return fail('invalid-name', 'Name contains unsupported characters');
  if (!library.collections.some(collection => collection.id === collectionId))
   return fail('invalid-id', 'Collection not found');
  const id = collectionId + '/' + name + '.shkpreset';
  const existing = findPreset(id);
  if (existing && !overwrite)
   return fail('collision', `A preset named "${name}" already exists in ${collectionName(collectionId)}`);
  let preset = existing;
  if (existing) {
   existing.modified = uid++;
  } else {
   preset = {id, collectionId, collection:collectionName(collectionId), name, tags:[], favorite:false,
             author:'', description:'', valid:true, modified:uid++};
   library.presets.push(preset);
  }
  setCurrent(preset);
  return success({id, name, collectionId, collection:collectionName(collectionId)});
 }
 if (op === 'preset-duplicate') {
  const source = findPreset(params[1]);
  if (!source) return fail('not-found', 'Preset not found');
  let suffix = 1;
  let name = source.name + ' Copy';
  let id = source.collectionId + '/' + name + '.shkpreset';
  while (findPreset(id)) {
   suffix += 1;
   name = source.name + ' Copy ' + suffix;
   id = source.collectionId + '/' + name + '.shkpreset';
  }
  const copy = {...clone(source), id, name, modified:uid++};
  library.presets.push(copy);
  return success({id, name, collectionId:copy.collectionId, collection:copy.collection});
 }
 if (op === 'preset-rename') {
  const preset = findPreset(params[1]);
  const name = String(params[2] || '');
  if (!preset) return fail('not-found', 'Preset not found');
  if (!validName(name)) return fail('invalid-name', 'Name contains unsupported characters');
  const id = preset.collectionId + '/' + name + '.shkpreset';
  const existing = findPreset(id);
  if (existing && existing !== preset)
   return fail('collision', `A preset named "${name}" already exists in ${preset.collection}`);
  const wasCurrent = library.current.id === preset.id;
  preset.id = id;
  preset.name = name;
  preset.modified = uid++;
  if (wasCurrent) setCurrent(preset);
  return success({id, name, collectionId:preset.collectionId, collection:preset.collection});
 }
 if (op === 'preset-move') {
  const preset = findPreset(params[1]);
  const collectionId = String(params[2] || '');
  if (!preset) return fail('not-found', 'Preset not found');
  if (!library.collections.some(collection => collection.id === collectionId))
   return fail('invalid-id', 'Collection not found');
  if (preset.collectionId === collectionId)
   return success({id:preset.id, name:preset.name, collectionId, collection:preset.collection});
  const id = collectionId + '/' + preset.name + '.shkpreset';
  if (findPreset(id))
   return fail('collision', `A preset named "${preset.name}" already exists in ${collectionName(collectionId)}`);
  preset.id = id;
  preset.collectionId = collectionId;
  preset.collection = collectionName(collectionId);
  preset.modified = uid++;
  if (library.current.id === params[1]) setCurrent(preset);
  return success({id, name:preset.name, collectionId, collection:preset.collection});
 }
 if (op === 'preset-meta') {
  const preset = findPreset(params[1]);
  if (!preset) return fail('not-found', 'Preset not found');
  const rawTags = Array.isArray(params[2]) ? params[2] : [];
  if (rawTags.length > 8) return fail('invalid-name', 'A preset can have at most 8 tags');
  const tags = [];
  for (const raw of rawTags) {
   const tag = String(raw).trim();
   if (!tag) continue;
   if (!/^[\p{L}\p{N} &'_-]+$/u.test(tag)) return fail('invalid-name', 'Tags may only contain letters, digits, spaces, - _ & \'');
   if (!tags.some(item => item.toLowerCase() === tag.toLowerCase())) tags.push(tag);
  }
  preset.tags = tags;
  preset.favorite = params[3] === true;
  preset.author = String(params[4] || '');
  preset.description = String(params[5] || '');
  preset.modified = uid++;
  return success({id:preset.id, name:preset.name, collectionId:preset.collectionId, collection:preset.collection});
 }
 if (op === 'collection-create') {
  const name = String(params[1] || '');
  if (!validName(name)) return fail('invalid-name', 'Name contains unsupported characters');
  if (library.collections.some(collection => collection.name.toLowerCase() === name.toLowerCase()))
   return fail('collision', `A collection named "${name}" already exists`);
  const id = 'folder:' + name;
  library.collections.push({id, name, isRoot:false, count:0});
  return success({id, name, collectionId:id, collection:name});
 }
 if (op === 'collection-rename') {
  const collection = library.collections.find(item => item.id === params[1]);
  const name = String(params[2] || '');
  if (!collection || collection.isRoot) return fail('not-found', 'Collection not found');
  if (!validName(name)) return fail('invalid-name', 'Name contains unsupported characters');
  if (library.collections.some(item => item !== collection && item.name.toLowerCase() === name.toLowerCase()))
   return fail('collision', `A collection named "${name}" already exists`);
  const oldId = collection.id;
  const newId = 'folder:' + name;
  collection.id = newId;
  collection.name = name;
  for (const preset of library.presets) {
   if (preset.collectionId === oldId) {
    preset.collectionId = newId;
    preset.collection = name;
    preset.id = newId + '/' + preset.name + '.shkpreset';
   }
  }
  if (library.current.collectionId === oldId) {
   library.current.collectionId = newId;
   library.current.collection = name;
   library.current.id = newId + '/' + library.current.name + '.shkpreset';
  }
  return success({id:newId, name, collectionId:newId, collection:name});
 }
 return true;
}

window.__testMessages = messages;
window.__testLibrary = () => clone(library);
window.__JUCE__ = {backend:{
 addEventListener(name, listener) { listeners.set(name, listener); },
 async emitEvent(name, {params, resultId}) {
  messages.push(params);
  let response;
  try {
   if (params[0] === 'preset-save-as' || params[0] === 'preset-meta')
    await new Promise(resolve => setTimeout(resolve, 40));
   response = handle(params);
  } catch (error) {
   response = fail('io', error.message);
  }
  queueMicrotask(() => listeners.get('__juce__complete')({promiseId:resultId, result:response}));
 }
}};
})();
'''

CHECK = r'''
(async () => {
 const pause = ms => new Promise(resolve => setTimeout(resolve, ms));
 const check = (ok, text) => { if (!ok) throw Error(text); };
 const required = selector => {
  const node = document.querySelector(selector);
  check(node !== null, `required element missing: ${selector}`);
  return node;
 };
 const box = node => node.getBoundingClientRect();
 const inside = (node, parent, tol = 1) => {
  if (!node || !parent) return false;
  const a = box(node), b = box(parent);
  return a.top >= b.top - tol && a.bottom <= b.bottom + tol &&
         a.left >= b.left - tol && a.right <= b.right + tol;
 };
 const overlaps = (a, b) => !(a.right <= b.left + 0.5 || b.right <= a.left + 0.5 ||
                              a.bottom <= b.top + 0.5 || b.bottom <= a.top + 0.5);
 const visible = node => {
  if (!node) return false;
  const r = box(node);
  return r.width > 0.5 && r.height > 0.5 && getComputedStyle(node).display !== 'none' &&
         getComputedStyle(node).visibility !== 'hidden';
 };
 const waitUntil = async (test, label, timeout = 6000) => {
  const end = performance.now() + timeout;
  while (!test()) {
   if (performance.now() > end) throw Error(label);
   await pause(20);
  }
 };
 const click = node => {
  if (!node) throw Error('click target missing @ ' + (new Error().stack || ''));
  node.dispatchEvent(new MouseEvent('click', {bubbles:true, cancelable:true}));
 };
 const setValue = (node, value) => {
  node.value = value;
  node.dispatchEvent(new Event('input', {bubbles:true}));
 };
 const setSelect = (node, value) => {
  node.value = value;
  node.dispatchEvent(new Event('change', {bubbles:true}));
 };
 const button = (root, text) => [...root.querySelectorAll('button')]
  .find(item => item.textContent.trim() === text);
 const messages = window.__testMessages;
 const count = op => messages.filter(message => message[0] === op).length;

 const params = new URLSearchParams(location.search);
 const state = params.get('state') || 'rich';
 const wantW = Number(params.get('w')), wantH = Number(params.get('h'));

 const assertLayout = phase => {
  const overlay = required('[data-shp-overlay]');
  const dialog = required('[data-shp-dialog]');
  check(!overlay.hidden && visible(dialog), `${phase}: dialog is not visible`);
  const o = box(overlay), d = box(dialog);
  check(d.left >= o.left - 0.5 && d.right <= o.right + 0.5 &&
        d.top >= o.top - 0.5 && d.bottom <= o.bottom + 0.5, `${phase}: dialog escapes viewport`);
  check(document.documentElement.scrollWidth <= innerWidth + 1 &&
        document.documentElement.scrollHeight <= innerHeight + 1,
        `${phase}: page overflows the host viewport`);
  const head = required('.shp-head'), toolbar = required('.shp-toolbar');
  const tagbar = required('.shp-tagbar'), main = required('.shp-main'), foot = required('.shp-foot');
  for (const [name, node] of [['head', head], ['toolbar', toolbar], ['tagbar', tagbar],
                              ['main', main], ['foot', foot]])
   check(inside(node, dialog), `${phase}: ${name} escapes the dialog`);
  check(box(head).bottom <= box(toolbar).top + 1, `${phase}: head overlaps toolbar`);
  check(box(toolbar).bottom <= box(tagbar).top + 1, `${phase}: toolbar overlaps tags`);
  check(box(tagbar).bottom <= box(main).top + 1, `${phase}: tags overlap columns`);
  check(box(main).bottom <= box(foot).top + 1, `${phase}: columns overlap footer`);

  const columns = [...dialog.querySelectorAll('.shp-collections, .shp-list-panel, .shp-details')];
  check(columns.length === 3, `${phase}: expected three columns`);
  columns.forEach((column, index) => check(inside(column, main), `${phase}: column ${index} escapes main`));
  check(!overlaps(box(columns[0]), box(columns[1])), `${phase}: collections overlap list`);
  check(!overlaps(box(columns[1]), box(columns[2])), `${phase}: list overlaps details`);
  check(!overlaps(box(columns[0]), box(columns[2])), `${phase}: collections overlap details`);

  const collectionList = required('.shp-col-list');
  for (const item of collectionList.querySelectorAll('.shp-col-item')) {
   const r = box(item), c = box(collectionList);
   check(r.left >= c.left - 1 && r.right <= c.right + 1,
         `${phase}: collection item escapes its column horizontally`);
  }
  if (collectionList.scrollHeight > collectionList.clientHeight + 1)
   check(getComputedStyle(collectionList).overflowY === 'auto',
         `${phase}: collection list must scroll vertically`);
  const list = required('.shp-list');
  check(inside(list, columns[1]), `${phase}: list escapes its column`);
  for (const row of list.querySelectorAll('.shp-row')) {
   const r = box(row), l = box(list);
   check(r.left >= l.left - 1 && r.right <= l.right + 1,
         `${phase}: row escapes list horizontally: ${r.left}-${r.right} vs ${l.left}-${l.right}`);
   check(r.width > 40 && r.height > 20, `${phase}: row collapsed`);
  }
  const details = required('.shp-details');
  check(details.scrollWidth <= details.clientWidth + 1,
        `${phase}: details content is clipped horizontally (${details.scrollWidth} > ${details.clientWidth})`);
  if (details.scrollHeight > details.clientHeight + 1)
   check(getComputedStyle(details).overflowY === 'auto', `${phase}: details must scroll vertically`);

  const search = required('[data-shp-search]');
  check(inside(search, toolbar) && visible(search), `${phase}: search escapes toolbar`);
  for (const tab of dialog.querySelectorAll('[data-shp-tab]'))
   check(inside(tab, toolbar), `${phase}: tab escapes toolbar`);
  check(inside(required('[data-shp-sort]'), toolbar), `${phase}: sort escapes toolbar`);
  for (const chip of tagbar.querySelectorAll('.shp-chip'))
   check(inside(chip, tagbar, 2), `${phase}: tag chip escapes tag bar`);

  const action = details.querySelector('.shp-action-grid');
  details.scrollTop = details.scrollHeight;
  if (action) check(inside(action, details), `${phase}: actions escape details after scroll`);
  for (const control of details.querySelectorAll('button')) {
   const r = box(control), dr = box(details);
   check(control.offsetWidth > 0, `${phase}: invisible detail button`);
   check(r.left >= dr.left - 1 && r.right <= dr.right + 1,
         `${phase}: detail button clipped horizontally`);
  }
  check(box(foot).bottom <= d.bottom + 1, `${phase}: footer clipped`);
 };

 try {
  const overlay = required('[data-shp-overlay]');
  const summary = required('#preset-menu > summary');
  await waitUntil(() => document.documentElement.dataset.shooterNative === 'ready',
                  'native adapter did not become ready', 8000);
  check(required('.kit-bar').parentElement === required('.masthead'),
        'preset controls are not on the title line');
  check(document.querySelector('.fx .footnote') === null,
        'FX explanatory footnote is still visible');
  const offsetInput = required('playlist-lane .mix label:nth-child(3) input');
  check(offsetInput.min === '0' && offsetInput.max === '3000' && offsetInput.step === '1',
        'offset knob is not 0..3000 ms');
  click(summary);
  await waitUntil(() => !overlay.hidden && overlay.dataset.ready === 'true',
                  'preset browser did not open and load', 8000);
  await waitUntil(() => document.activeElement === required('[data-shp-search]'),
                  'search did not receive focus');
  assertLayout('open');

  if (state === 'empty') {
   check(required('.shp-empty').textContent.includes('No presets yet'),
         'empty onboarding copy missing');
   check(window.__testLibrary().presets.length === 0, 'empty fixture must start empty');
   check(window.__testLibrary().collections.length === 1,
         'empty fixture must start with only the Unfiled collection');

   click(required('[data-shp-new-collection]'));
   await waitUntil(() => visible(required('[data-shp-collections] .shp-inline-form')),
                   'collection form did not open');
   setValue(required('[data-shp-collections] .shp-inline-form input'), 'Impacts');
   click(button(required('[data-shp-collections]'), 'Create'));
   await waitUntil(() => window.__testLibrary().collections.some(c => c.name === 'Impacts'),
                   'collection was not created');
   check(window.__testLibrary().collections.length === 2,
         'collection creation did not add exactly one folder');
   check(messages.some(message => message[0] === 'collection-create' && message[1] === 'Impacts'),
         'collection creation did not reach native');
   check(window.__testLibrary().presets.length === 0, 'collection creation must not create a preset');

   click(required('[data-shp-save-new]'));
   await waitUntil(() => visible(required('[data-shp-save-name]')), 'save form did not open');
   setSelect(required('[data-shp-save-collection]'), 'folder:Impacts');
   setValue(required('[data-shp-save-name]'), 'First Kit');
   click(button(required('[data-shp-details]'), 'Save as new'));
   await waitUntil(() => window.__testLibrary().presets.length === 1,
                   'save as did not create a preset', 8000);
   await waitUntil(() => required('.shp-detail-name').textContent === 'First Kit',
                   'saved preset details did not render');
   check(count('preset-load') === 0, 'saving must not load the preset');
   check(required('.shp-badge[data-current]').textContent === 'Current',
         'saved preset must become current');
   check(required('#preset-menu > summary').textContent.includes('First Kit'),
         'title-line preset opener did not follow the save');
   check(required('[data-shp-collections]').textContent.includes('Impacts'),
         'new collection is not listed');
   assertLayout('empty after save');

   // Rename the selected collection and keep the saved preset current.
   const impactsItem = [...document.querySelectorAll('.shp-col-item')]
    .find(item => item.textContent.startsWith('Impacts'));
   check(impactsItem, 'created collection row missing');
   click(impactsItem);
   click(required('[data-shp-rename-collection]'));
   await waitUntil(() => visible(required('.shp-collections .shp-inline-form')),
                   'collection rename form did not open');
   setValue(required('.shp-collections .shp-inline-form input'), 'Impacts Renamed');
   click(button(required('.shp-collections'), 'Rename'));
   await waitUntil(() => window.__testLibrary().collections.some(c => c.name === 'Impacts Renamed'),
                   'collection was not renamed');
   check(window.__testLibrary().presets[0].collectionId === 'folder:Impacts Renamed',
         'preset did not follow the collection rename');
   check(required('#preset-menu > summary').textContent.includes('First Kit'),
         'title-line preset opener changed during collection rename');

   required('[data-shp-search]').dispatchEvent(new KeyboardEvent('keydown',
    {bubbles:true, key:'Escape', code:'Escape'}));
   await waitUntil(() => overlay.hidden, 'Escape did not close the browser');
   check(document.activeElement === summary, 'focus did not return to the Presets opener');

   document.documentElement.dataset.result = 'pass';
   return;
  }

  const all = window.__testLibrary();
  check(all.presets.length > 20, 'rich fixture must contain many presets');
  const rows = () => [...document.querySelectorAll('.shp-list .shp-row')];
  check(rows().length > 20, 'rich library did not render all presets');

  // Search by author, tag chip, favorites and sort compose and reset.
  const search = required('[data-shp-search]');
  setValue(search, 'fixture');
  await waitUntil(() => rows().length < all.presets.length && rows().length > 0,
                  'author search did not filter');
  check(rows().every(row => row.textContent.toLowerCase().includes('fixture')),
        'author search returned a non-matching row');
  setValue(search, '');
  await waitUntil(() => rows().length === all.presets.length, 'clearing search did not restore rows');

  const impact = [...document.querySelectorAll('.shp-tagbar .shp-chip')]
   .find(chip => chip.textContent.startsWith('impact'));
  check(impact, 'impact tag chip missing');
  click(impact);
  const expectedImpact = all.presets.filter(preset => preset.tags.includes('impact')).length;
  await waitUntil(() => rows().length === expectedImpact, 'tag chip did not filter');
  click([...document.querySelectorAll('.shp-tagbar .shp-chip')]
   .find(chip => chip.textContent.startsWith('All tags')));

  click([...document.querySelectorAll('[data-shp-tab]')].find(tab => tab.dataset.shpTab === 'favorites'));
  const expectedFavorites = all.presets.filter(preset => preset.favorite).length;
  await waitUntil(() => rows().length === expectedFavorites, 'favorites tab did not filter');

  // Combined search + tag + favorites filter.
  setValue(search, 'fixture');
  const combinedImpact = [...document.querySelectorAll('.shp-tagbar .shp-chip')]
   .find(chip => chip.textContent.startsWith('impact'));
  click(combinedImpact);
  const expectedCombined = all.presets.filter(preset => preset.favorite &&
   preset.tags.includes('impact') &&
   [preset.name, preset.author, ...preset.tags].join(' ').toLowerCase().includes('fixture')).length;
  await waitUntil(() => rows().length === expectedCombined,
                  `combined filters returned ${rows().length}, expected ${expectedCombined}`);
  click([...document.querySelectorAll('.shp-tagbar .shp-chip')]
   .find(chip => chip.textContent.startsWith('All tags')));
  setValue(search, '');
  click([...document.querySelectorAll('[data-shp-tab]')].find(tab => tab.dataset.shpTab === 'all'));
  await waitUntil(() => rows().length === all.presets.length, 'combined filters did not reset');

  setSelect(required('[data-shp-sort]'), 'name-desc');
  const sorted = all.presets.slice().sort((a, b) => b.name.localeCompare(a.name));
  await waitUntil(() => rows()[0]?.dataset.id === sorted[0].id, 'name-desc sort did not apply');
  setSelect(required('[data-shp-sort]'), 'name');
  await pause(40);

  // A deliberately long preset name wraps in the details column without
  // creating horizontal overflow.
  const longRow = rows().find(row => row.textContent.includes('Long Range Cannon'));
  check(longRow, 'long-name fixture row missing');
  click(longRow);
  await waitUntil(() => required('.shp-details').dataset.preset === longRow.dataset.id,
                  'long-name details did not render');
  assertLayout('long name selected');

  // Invalid presets are listed but cannot be loaded or duplicated.
  const invalidRow = rows().find(row => row.textContent.includes('Unreadable Fixture'));
  check(invalidRow, 'unreadable fixture row missing');
  click(invalidRow);
  await waitUntil(() => required('.shp-details').dataset.preset === invalidRow.dataset.id,
                  'unreadable preset details did not render');
  check(required('.shp-badge[data-invalid]').textContent === 'Unreadable',
        'unreadable preset badge missing');
  const invalidLoad = button(required('[data-shp-details]'), 'Load');
  check(invalidLoad && invalidLoad.disabled, 'unreadable preset Load must be disabled');

  // Selection shows details without loading; Load is explicit.
  const beforeLoad = count('preset-load');
  const first = rows()[0];
  click(first);
  await waitUntil(() => required('.shp-details').dataset.preset === first.dataset.id,
                  'selection did not update details');
  check(count('preset-load') === beforeLoad, 'selecting a row must not load it');
  const detailName = required('.shp-detail-name').textContent;
  click(button(required('[data-shp-details]'), 'Load'));
  await waitUntil(() => count('preset-load') === beforeLoad + 1, 'Load did not reach native');
  await waitUntil(() => required('.shp-status').textContent.includes('Loaded'),
                  'load feedback missing');
  check(required('.shp-badge[data-current]').textContent === 'Current',
        'loaded preset is not marked current');

  // Metadata edits persist through the mock without reloading the kit.
  const beforeMetaSnapshot = count('snapshot');
  setValue(required('[aria-label="Preset tags"]'), 'test, impact');
  setValue(required('[aria-label="Preset author"]'), 'QA Fixture');
  setValue(required('[aria-label="Preset description"]'), 'Fixture content only.');
  click(button(required('[data-shp-details]'), 'Save details'));
  await waitUntil(() => required('.shp-status').textContent.includes('details saved'),
                  'metadata save did not report success');
  check(count('snapshot') === beforeMetaSnapshot, 'metadata edit requested a kit snapshot');
  const savedMeta = window.__testLibrary().presets.find(preset => preset.id === first.dataset.id);
  check(savedMeta.tags.includes('test') && savedMeta.tags.includes('impact'),
        'tags were not persisted');
  check(savedMeta.author === 'QA Fixture', 'author was not persisted');

  // Favorite a non-favorite preset and check the Favorites view.
  const favoriteRow = rows().find(row =>
   row.querySelector('.shp-row-heart')?.getAttribute('aria-pressed') === 'false');
  check(favoriteRow, 'no non-favorite row available for the favorite test');
  click(favoriteRow);
  await waitUntil(() => required('.shp-details').dataset.preset === favoriteRow.dataset.id,
                  'favorite target was not selected');
  const favoriteId = favoriteRow.dataset.id;
  const star = required('[data-shp-details] [aria-label="Add to favorites"]');
  click(star);
  await waitUntil(() => required('.shp-status').textContent.includes('Added to favorites'),
                  'favorite did not report success');
  await waitUntil(() => !required('[data-shp-overlay]').dataset.busy,
                  'favorite busy state did not clear');
  check(required('[data-shp-details] [aria-label="Remove from favorites"]'),
        'favorite star did not change shape');
  click([...document.querySelectorAll('[data-shp-tab]')].find(tab => tab.dataset.shpTab === 'favorites'));
  await waitUntil(() => rows().some(row => row.dataset.id === favoriteId),
                  'favorited preset missing from Favorites');
  click([...document.querySelectorAll('[data-shp-tab]')].find(tab => tab.dataset.shpTab === 'all'));

  // Duplicate is deterministic and does not load.
  const beforeDuplicateLoad = count('preset-load');
  const beforeCount = window.__testLibrary().presets.length;
  const currentRow = rows().find(row => row.querySelector('[data-current]'));
  check(currentRow, 'current row missing');
  click(currentRow);
  const duplicateButton = button(required('[data-shp-details]'), 'Duplicate');
  check(duplicateButton && !duplicateButton.disabled, 'duplicate button is unavailable');
  click(duplicateButton);
  await waitUntil(() => required('.shp-detail-name').textContent.endsWith('Copy'),
                  'duplicate was not selected in the details panel');
  await waitUntil(() => !required('[data-shp-overlay]').dataset.busy,
                  'duplicate busy state did not clear');
  check(window.__testLibrary().presets.length === beforeCount + 1,
        'duplicate did not add a preset');
  check(count('preset-load') === beforeDuplicateLoad, 'duplicate must not load the preset');

  // Renaming the current preset updates the visible kit identity.
  const currentRowAfterDuplicate = rows().find(row => row.querySelector('[data-current]'));
  check(currentRowAfterDuplicate, 'current row missing after duplicate');
  click(currentRowAfterDuplicate);
  const currentName = required('.shp-detail-name').textContent;
  click(button(required('[data-shp-details]'), 'Rename...'));
  await waitUntil(() => visible(required('[data-shp-rename]')), 'rename form did not open');
  setValue(required('[data-shp-rename]'), 'Renamed By Test');
  click(button(required('[data-shp-details]'), 'Rename'));
  await waitUntil(() => required('.shp-status').textContent.includes('Renamed'),
                  'rename did not report success');
  check(required('#preset-menu > summary').textContent.includes('Renamed By Test'),
        'title-line preset opener did not follow the current rename');
  check(window.__testLibrary().current.name === 'Renamed By Test', 'mock current did not rename');

  // Move a non-current preset to another collection.
  const moveTarget = rows().find(row => !row.querySelector('[data-current]'));
  click(moveTarget);
  const moveId = moveTarget.dataset.id;
  const movePreset = window.__testLibrary().presets.find(p => p.id === moveId);
  const moveCollection = movePreset.collectionId === 'folder:Weapons'
   ? 'folder:Impacts' : 'folder:Weapons';
  click(button(required('[data-shp-details]'), 'Move...'));
  await waitUntil(() => visible(required('[data-shp-move-target]')), 'move form did not open');
  setSelect(required('[data-shp-move-target]'), moveCollection);
  click(button(required('[data-shp-details]'), 'Move'));
  await waitUntil(() => required('.shp-status').textContent.includes('Moved'),
                  'move did not report success');
  await waitUntil(() => window.__testLibrary().presets.some(p =>
                    p.name === movePreset.name && p.collectionId === moveCollection),
                  'move did not update the library');

  // Rename collision is reported and preserves both presets.
  const beforeCollision = window.__testLibrary().presets.length;
  const collisionSource = rows().find(row => row.textContent.includes('Heavy Hit')) || rows()[0];
  click(collisionSource);
  click(button(required('[data-shp-details]'), 'Rename...'));
  await waitUntil(() => visible(required('[data-shp-rename]')), 'rename form did not open for collision');
  setValue(required('[data-shp-rename]'), 'Shared Name');
  click(button(required('[data-shp-details]'), 'Rename'));
  await waitUntil(() => required('.shp-status').textContent.toLowerCase().includes('already exists'),
                  'rename collision not reported');
  check(window.__testLibrary().presets.length === beforeCollision,
        'rename collision changed the preset count');
  click(button(required('[data-shp-details]'), 'Cancel'));

  // Save As collision requires an explicit second confirmation and overwrites
  // only after that confirmation.
  const beforeSave = window.__testLibrary().presets.length;
  click(required('[data-shp-save-new]'));
  await waitUntil(() => visible(required('[data-shp-save-name]')), 'save form did not open');
  setSelect(required('[data-shp-save-collection]'), 'folder:Impacts');
  setValue(required('[data-shp-save-name]'), 'Heavy Hit');
  click(button(required('[data-shp-details]'), 'Save as new'));
  await waitUntil(() => required('.shp-details').textContent.includes('Replace existing preset'),
                  'save collision did not offer an explicit replace');
  check(window.__testLibrary().presets.length === beforeSave,
        'save collision must not overwrite before confirmation');
  check(required('[data-shp-dialog]').getAttribute('aria-busy') === 'false',
        'busy state did not clear after the collision');
  click(button(required('[data-shp-details]'), 'Replace existing preset...'));
  await waitUntil(() => visible(button(required('[data-shp-details]'), 'Confirm replace')),
                  'replace confirmation did not appear');
  click(button(required('[data-shp-details]'), 'Confirm replace'));
  await waitUntil(() => required('.shp-status').textContent.includes('Saved'),
                  'confirmed overwrite did not report success');
  check(window.__testLibrary().presets.length === beforeSave,
        'confirmed overwrite changed the preset count');

  // Loading feedback exists while a native mutation is in flight.
  click(required('[data-shp-save-new]'));
  await waitUntil(() => visible(required('[data-shp-save-name]')), 'save form did not reopen');
  setValue(required('[data-shp-save-name]'), 'Busy Feedback Fixture');
  click(button(required('[data-shp-details]'), 'Save as new'));
  await waitUntil(() => required('[data-shp-dialog]').getAttribute('aria-busy') === 'true',
                  'busy state was not exposed during save');
  await waitUntil(() => required('.shp-status').textContent.includes('Saved'),
                  'busy save did not finish');

  // Keyboard: arrows move the active row and Enter loads it.
  const list = required('.shp-list');
  list.focus();
  const beforeKey = list.getAttribute('aria-activedescendant');
  list.dispatchEvent(new KeyboardEvent('keydown', {bubbles:true, key:'ArrowDown', code:'ArrowDown'}));
  await waitUntil(() => list.getAttribute('aria-activedescendant') !== beforeKey,
                  'ArrowDown did not move the selection');
  const beforeKeyLoad = count('preset-load');
  list.dispatchEvent(new KeyboardEvent('keydown', {bubbles:true, key:'Enter', code:'Enter'}));
  await waitUntil(() => count('preset-load') === beforeKeyLoad + 1,
                  'Enter did not load the active preset');

  const searchAgain = required('[data-shp-search]');
  searchAgain.focus();
  searchAgain.dispatchEvent(new KeyboardEvent('keydown', {bubbles:true, key:'Escape', code:'Escape'}));
  await waitUntil(() => required('[data-shp-overlay]').hidden, 'Escape did not close the browser');
  check(document.activeElement === required('#preset-menu > summary'),
        'focus did not return to the Presets opener');

  document.documentElement.dataset.result = 'pass';
 } catch (error) {
  document.documentElement.dataset.result = error.message + ' @ ' + (error.stack || '');
 }
})();
'''



SHOT = r"""
(async () => {
 const pause = ms => new Promise(resolve => setTimeout(resolve, ms));
 const waitUntil = async (test, label, timeout = 8000) => {
  const end = performance.now() + timeout;
  while (!test()) {
   if (performance.now() > end) throw Error(label);
   await pause(20);
  }
 };
 try {
  const params = new URLSearchParams(location.search);
  const state = params.get('state') || 'rich';
  const wantW = Number(params.get('w')), wantH = Number(params.get('h'));
  const overlay = document.querySelector('[data-shp-overlay]');
  const summary = document.querySelector('#preset-menu > summary');
  await waitUntil(() => document.documentElement.dataset.shooterNative === 'ready',
                  'native adapter did not become ready');
  summary.click();
  await waitUntil(() => overlay && !overlay.hidden && overlay.dataset.ready === 'true',
                  'preset browser did not become ready');
  if (innerWidth !== wantW || innerHeight !== wantH)
   throw Error(`viewport ${innerWidth}x${innerHeight}, expected ${wantW}x${wantH}`);
  if (state === 'rich') {
   const rows = [...document.querySelectorAll('.shp-list .shp-row')];
   if (!rows.length) throw Error('rich screenshot has no preset rows');
   rows[0].click();
   await waitUntil(() => document.querySelector('.shp-details')?.dataset.preset === rows[0].dataset.id,
                   'details did not settle');
  } else {
   if (!document.querySelector('.shp-empty')?.textContent.includes('No presets yet'))
    throw Error('empty screenshot is missing onboarding');
  }
  await pause(180);
  document.documentElement.dataset.shot = `ready:${innerWidth}x${innerHeight}:${state}`;
 } catch (error) {
  document.documentElement.dataset.shot = `error:${error.message}`;
 }
})();
"""

def chrome_command(width, height, profile, extra):
    return [CHROME, '--headless', '--disable-gpu', '--disable-background-networking',
            '--no-first-run', f'--window-size={width},{height}',
            f'--user-data-dir={profile}', *extra]


def chrome_offset(tmp):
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
    page = page.replace('</html>', '<script>' + PRESET_STUB + '</script>'
                        + '<script src="preset-browser.js"></script>'
                        + '<script src="adapter.js"></script>'
                        + '<script>' + CHECK + '</script></html>')
    (root / 'preset-page.html').write_text(page)
    (root / 'preset-browser.css').write_bytes((ROOT / 'ui/preset-browser.css').read_bytes())
    (root / 'preset-browser.js').write_bytes((ROOT / 'ui/preset-browser.js').read_bytes())
    (root / 'adapter.js').write_bytes((ROOT / 'ui/native-bridge.js').read_bytes())
    return root / 'preset-page.html'


def run_case(root, state, width, height, offset):
    profile = root / f'profile-preset-{state}-{width}'
    url = (root / 'preset-page.html').as_uri() + f'?state={state}&w={width}&h={height}'
    result = subprocess.run(chrome_command(width, height + offset, profile,
                                           ['--virtual-time-budget=15000', '--dump-dom', url]),
                            check=True, capture_output=True, text=True, timeout=60)
    line = next((line for line in result.stdout.splitlines() if line.startswith('<html')), '')
    match = re.search(r'data-result="([^"]*)"', line)
    if not match:
        raise SystemExit(f'{state} {width}x{height}: no test result in DOM')
    message = html.unescape(urllib.parse.unquote(match.group(1)))
    if message != 'pass':
        raise SystemExit(f'{state} {width}x{height}: {message}')



def build_shot_page(root):
    page = (ROOT / 'ui/shooter-kit.html').read_text().replace('loadPersistedPresets();', '')
    page = page.replace('<main>', '<link rel="stylesheet" href="preset-browser.css">\n<main>')
    page = page.replace('</html>', '<script>' + PRESET_STUB + '</script>'
                        + '<script src="preset-browser.js"></script>'
                        + '<script src="adapter.js"></script>'
                        + '<script>' + SHOT + '</script></html>')
    (root / 'preset-shot.html').write_text(page)
    (root / 'preset-browser.css').write_bytes((ROOT / 'ui/preset-browser.css').read_bytes())
    (root / 'preset-browser.js').write_bytes((ROOT / 'ui/preset-browser.js').read_bytes())
    (root / 'adapter.js').write_bytes((ROOT / 'ui/native-bridge.js').read_bytes())
    return root / 'preset-shot.html'


def capture_preset_shot(url, target, width, height, profile):
    port = free_port()
    chrome = subprocess.Popen(
        [CHROME, '--headless', '--disable-gpu', '--disable-background-networking',
         '--no-first-run', '--remote-allow-origins=*',
         f'--remote-debugging-port={port}', f'--user-data-dir={profile}', 'about:blank'],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for _ in range(100):
            try:
                with urllib.request.urlopen(f'http://127.0.0.1:{port}/json/list', timeout=1) as reply:
                    targets = json.load(reply)
                page = next(item for item in targets if item.get('type') == 'page')
                break
            except Exception:
                time.sleep(0.1)
        else:
            raise SystemExit(f'cannot reach Chrome DevTools on port {port}')
        import base64
        from websockets.sync.client import connect
        with connect(page['webSocketDebuggerUrl'], max_size=None, open_timeout=15) as websocket:
            cdp = CDP(websocket)
            cdp.call('Page.enable')
            cdp.call('Runtime.enable')
            cdp.call('Emulation.setDeviceMetricsOverride',
                     {'width': width, 'height': height, 'deviceScaleFactor': 1, 'mobile': False})
            cdp.call('Page.navigate', {'url': url})
            time.sleep(0.5)
            expected = f'ready:{width}x{height}:{target}'
            for _ in range(40):
                status = cdp.value('document.documentElement.dataset.shot || ""')
                if status == expected:
                    break
                if isinstance(status, str) and status.startswith('error:'):
                    raise SystemExit(f'{target} {width}x{height}: {status}')
                time.sleep(0.5)
            else:
                raise SystemExit(f'{target} {width}x{height}: shot state timeout ({status!r}) jsError={cdp.value("document.documentElement.dataset.jsError||\"\"")!r} module={cdp.value("typeof window.ShooterPresetBrowser")!r} juce={cdp.value("typeof window.__JUCE__")!r} ready={cdp.value("document.readyState")!r}')
            viewport = cdp.value('[innerWidth, innerHeight]')
            if viewport != [width, height]:
                raise SystemExit(f'{target}: viewport {viewport}, expected {[width, height]}')
            shot = cdp.call('Page.captureScreenshot',
                            {'format': 'png', 'fromSurface': True, 'captureBeyondViewport': False})
            return base64.b64decode(shot['data'])
    finally:
        chrome.terminate()
        try:
            chrome.wait(timeout=5)
        except subprocess.TimeoutExpired:
            chrome.kill()


def write_shots(root):
    shots = Path(os.environ.get('SHOOTER_PRESET_SHOTS', ROOT.parent / 'preset-browser-shots'))
    shots.mkdir(parents=True, exist_ok=True)
    page = build_shot_page(root)
    cases = [('empty', 'empty', 900, 720), ('rich', 'rich', 900, 720),
             ('rich', 'rich', 1130, 820), ('rich', 'rich', 1500, 1000)]
    for index, (target, state, width, height) in enumerate(cases, 1):
        url = page.as_uri() + f'?state={state}&w={width}&h={height}'
        path = shots / f'preset-browser-{target}-{width}x{height}.png'
        image = capture_preset_shot(url, target, width, height, root / f'shot-profile-{target}-{width}')
        path.write_bytes(image)
        actual = png_size(path)
        if actual != (width, height):
            raise SystemExit(f'{path}: image {actual[0]}x{actual[1]}, expected {width}x{height}')
        print(f'WROTE [{index}/{len(cases)}] {path} viewport={width}x{height} state={state} ready')

def main():
    with tempfile.TemporaryDirectory(prefix='shooter-preset-test-') as tmp:
        root = Path(tmp)
        offset = chrome_offset(tmp)
        build_page(root)
        cases = [('empty', 900, 720)] + [('rich', width, height) for width, height in VIEWPORTS]
        for index, (state, width, height) in enumerate(cases, 1):
            run_case(root, state, width, height, offset)
            print(f'PASS [{index}/{len(cases)}] {state} {width}x{height}: '
                  'preset browser workflows, layout, keyboard, stateful IPC')
        print(f'{len(cases)} of {len(cases)} Chrome preset-browser cases passed')
        write_shots(root)


if __name__ == '__main__':
    main()
