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
 {id:2,type:'disperser',enabled:true,values:[30,1,70]},
 {id:3,type:'eq3',enabled:false,values:[0,0,0,0,0,0]},
 {id:4,type:'transient',enabled:true,values:[20,35,50]},
 {id:5,type:'comp3',enabled:true,values:[-12,2.4,70]},
 {id:6,type:'saturation',enabled:true,values:[60,30]}
];
const testSnap = {
 preset:'No preset', globals:[-2, 9, 1], version:'0.3.12',
 lanes:[
  {name:'Transient',
   rows: testState==='empty' ? [] : testState==='full' ? testMany : [{name:'native-a.wav'},{name:'native-b.wav'}],
   pan:0, volume:0,
   rack: testState==='empty' ? [] : testState==='full' ? testRack : [{id:7,type:'saturation',enabled:true,values:[12,100]}]},
  ...['Kick','Mech','Tail'].map(name => ({name,rows:[],pan:0,volume:0,rack:[]}))
 ]
};
window.__JUCE__ = {backend:{
 addEventListener(name, listener) { listeners.set(name, listener); },
 emitEvent(name, {params, resultId}) {
  messages.push(params);
  const response = params[0]==='drop-start' && params[2]==='bad.txt' ? false :
   params[0]==='snapshot' ? testSnap : params[0]==='wave' ? {
   pcm:Array.from({length:200},(_,i)=>Math.sin(i/4)),rate:1000,start:0,stop:1,tune:0,level:0,reverse:false
  } : params[0]==='presets' ? [] : true;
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
  check(box(main).width === innerWidth, `${phase}: layout must use host width`);
  check(box(islands).height >= 195.5,
        `${phase}: sample row collapsed to ${box(islands).height}px, expected at least 196px`);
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
  for (const selector of ['.cadence-knob', '.preview-hold', '.cadence-note', '.cadence > label']) {
   const el = required(selector);
   check(visible(el) && inside(el, cadence), `${phase}: ${selector} escapes cadence panel`);
  }
  const repeatLabel = required('.cadence > label');
  check(repeatLabel.textContent.includes('Repeat while held'),
        `${phase}: repeat label must remain visible and named`);
  check(inside(required('.fx-head'), fx), `${phase}: FX head escapes FX panel`);
  check(inside(strip, fx) && inside(required('.fx .footnote'), fx),
        `${phase}: FX contents escape FX panel`);
  check(box(required('.fx .footnote')).bottom <= box(fx).bottom + 0.5,
        `${phase}: FX footnote clipped`);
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
   check(inside(mix, deck), `${phase}: lane mix escapes deck`);
   for (const part of mix.querySelectorAll('label, output'))
    check(visible(part) && inside(part, mix), `${phase}: mixer control escapes mix strip`);
  }
  check(getComputedStyle(strip).overflowX === 'auto',
        `${phase}: FX strip must scroll only when needed`);
  const badge = required('[data-plugin-version]');
  check(badge.textContent === 'v0.3.12', `${phase}: native-backed version label: ${badge.textContent}`);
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
   add.querySelector('summary').click(); await pause(60);
  }

  if (testState === 'full') {
   const rows = [...document.querySelectorAll('playlist-lane .row')];
   check(rows.length === 14 && rows.every(row => row.title.startsWith('long-native-')), 'native full lane rows');
   check(document.querySelectorAll('.fx-card').length === 6, 'full FX chain rendered');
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
  }

  const badge = required('[data-plugin-version]');
  listeners.get('shooter-snapshot')({...testSnap, version:'9.9.9'});
  await waitUntil(() => badge.textContent === 'v9.9.9', 'version label is not driven by the native snapshot');
  listeners.get('shooter-snapshot')(testSnap);
  await waitUntil(() => badge.textContent === 'v0.3.12', 'version label did not restore with the snapshot');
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
    page = page.replace('</html>', '<script>' + STUB + '</script><script src="adapter.js"></script>'
                        + '<script>' + CHECK + '</script></html>')
    (root / 'page.html').write_text(page)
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
