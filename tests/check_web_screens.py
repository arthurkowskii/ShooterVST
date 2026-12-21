"""Save deliberate, validated screenshots of the host adapter in Chrome.

The screenshot is taken over CDP only after the page reports the adapter ready
and the requested single, multi, empty or full state has settled at the exact
emulated viewport. This avoids capturing the initial empty editor or a failed
state after the DOM test has torn its selection down.
"""

from pathlib import Path
import base64
import json
import os
import socket
import struct
import subprocess
import tempfile
import time
import urllib.request

from websockets.sync.client import connect

from check_web_bridge import STUB, ROOT

SHOT = r'''
(async () => {
 const pause = ms => new Promise(resolve => setTimeout(resolve, ms));
 const waitUntil = async (test, label, timeout = 6000) => {
  const end = performance.now() + timeout;
  while (!test()) {
   if (performance.now() > end) throw Error(label);
   await pause(20);
  }
 };
 try {
  const params = new URLSearchParams(location.search);
  const mode = params.get('mode') || 'single';
  const wantW = Number(params.get('w')), wantH = Number(params.get('h'));
  await waitUntil(() => document.documentElement.dataset.shooterNative === 'ready',
                  'native adapter did not become ready');
  if (innerWidth !== wantW || innerHeight !== wantH)
   throw Error(`viewport ${innerWidth}x${innerHeight}, expected ${wantW}x${wantH}`);
  if (document.querySelector('.fx .footnote')) throw Error('FX footnote still visible');
  const kitBar = document.querySelector('.kit-bar');
  if (!kitBar || kitBar.parentElement !== document.querySelector('.masthead'))
   throw Error('title-line controls are not inside the masthead');
  const offset = document.querySelector('playlist-lane .mix label:nth-child(3) input');
  if (!offset || offset.min !== '0' || offset.max !== '3000' || offset.step !== '1')
   throw Error(`offset knob range ${offset?.min}..${offset?.max} step ${offset?.step}`);
  const rows = [...document.querySelectorAll('playlist-lane .row')];
  if (mode === 'single' || mode === 'multi') {
   if (rows.length < 2) throw Error('expected two native rows');
   rows[0].click();
   await waitUntil(() => editor.duration === 200 && !editor.hidden && !editor.multi,
                   'single waveform did not settle');
   if (mode === 'multi') {
    rows[1].dispatchEvent(new MouseEvent('click', {bubbles:true, ctrlKey:true}));
    await waitUntil(() => editor.multi?.entries.length === 2 &&
                          editor.plot.querySelectorAll('.multi-row').length === 2,
                    'multi waveform did not settle');
   }
  } else if (mode === 'layers' || mode === 'noir') {
   rows[0].click();
   await waitUntil(() => editor.duration === 200,'Waveform');
   document.querySelector('.fx-add summary').click();
   [...document.querySelectorAll('.fx-add-options button')].find(b=>b.textContent==='Noir Print').click();
   await waitUntil(()=>messages.some(m=>m[0]==='fx-add' && m[2]==='noir'),'Noir IPC');
   if(document.querySelectorAll('[data-type=noir] .fx-knobs input').length!==3) throw Error('Noir controls');
   const bank=document.querySelector('.layer-bank'), open=()=>document.querySelector('.bank-open').click();
   const ready=()=>waitUntil(()=>!bank.inert,'Busy');
   open(); await ready();
   const form=bank.querySelector('form'), attack=bank.querySelector('.role-row select');
   const [roll,apply]=bank.querySelectorAll('footer button');
   apply.click(); await ready();
   if(!bank.open || bank.querySelector('output').textContent!=='No selection') throw Error('Missing rejection');
   for(const name of ['Studio close','Alley crack']){
    form.querySelector('input').value=name; form.requestSubmit(); await ready();
   }
   roll.click(); const first=attack.value;
   if(!first || attack.length!==3) throw Error('Save and roll');
   const lock=bank.querySelector('input[type=checkbox]');lock.click();roll.click();
   if(attack.value!==first)throw Error('Lock');
   lock.click();roll.click();if(first===attack.value)throw Error('Reroll');
   const pick=attack.value;apply.click();await ready();
   if(bank.open || !messages.some(m=>m[0]==='layer-apply' && m[1]===pick && m.slice(2).join('')===''))throw Error('Apply');
   if(mode==='layers') {
    open(); await ready(); roll.click();
    const rect=bank.getBoundingClientRect();if(rect.left<0||rect.right>innerWidth||rect.bottom>innerHeight)throw Error('Library clipped');
   } else {
    document.querySelector('playlist-lane .row').click();
    await waitUntil(()=>editor.duration===200,'Waveform');
    document.querySelector('.fx-add summary').click();
    [...document.querySelectorAll('.fx-add-options button')].find(b=>b.textContent==='Noir Print').click();
   }
  } else if (mode === 'full') {
   if (rows.length !== 14) throw Error(`expected 14 rows, got ${rows.length}`);
   if (document.querySelectorAll('.fx-card').length !== 7) throw Error('expected seven FX cards');
  } else if (mode === 'empty') {
   if (rows.length !== 0) throw Error(`expected no rows, got ${rows.length}`);
  } else if (mode === 'models') {
   const cards = [...document.querySelectorAll('.fx-card')];
   if (cards.length !== 1 || cards[0].dataset.type !== 'disperser' ||
       cards[0].dataset.model !== '1' || cards[0].querySelectorAll('.fx-knobs input').length !== 4)
    throw Error('measured Disperser card was not rendered alone');
  } else if (mode === 'modes') {
   listeners.get('shooter-snapshot')({...testSnap,
    lanes: testSnap.lanes.map((lane, index) => ({...lane, mode: index < 2 ? 'random' : 'sequence'}))});
   await waitUntil(() => document.querySelectorAll('playlist-lane .lane-head select')[0]?.value === 'Random',
                   'Random mode did not reach the visible select');
   if (document.querySelectorAll('playlist-lane .lane-head select')[2]?.value !== 'Sequence')
    throw Error('third lane should stay Sequence');
  } else if (mode === 'header') {
   listeners.get('shooter-snapshot')({...testSnap, preset:'Taylor Kick'});
   await waitUntil(() => document.querySelector('#preset-menu > summary')?.textContent.includes('Taylor Kick'),
                   'current preset did not reach the title-line opener');
  } else if (mode === 'mix' || mode === 'mixmax') {
   const labels = [...document.querySelectorAll('playlist-lane .mix label')].slice(0, 3);
   if (labels.length !== 3) throw Error('expected three mixer knobs');
   const values = mode === 'mix' ? [-37, -12, 100] : [100, 12, 3000];
   labels.forEach((label, i) => {
    const input = label.querySelector('input');
    input.value = String(values[i]);
    input.dispatchEvent(new Event('input', {bubbles:true}));
   });
   await pause(60);
   const expected = mode === 'mix' ? '100 ms' : '3.00 s';
   if (labels[2].querySelector('output').textContent !== expected)
    throw Error(`offset readout ${labels[2].querySelector('output').textContent}, expected ${expected}`);
   const band = label => {
    const knob = label.querySelector('.knob').getBoundingClientRect();
    const cap = label.querySelector('.cap').getBoundingClientRect();
    return (knob.width - cap.width) / 2;
   };
   const bands = labels.map(band);
   if (Math.max(...bands) - Math.min(...bands) > 0.02)
    throw Error(`mixer band differs: ${bands}`);
   if (Math.min(...bands) < 2) throw Error(`mixer band too thin: ${bands}`);
  } else {
   throw Error(`unknown mode ${mode}`);
  }
  await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  document.documentElement.dataset.shot = `ready:${innerWidth}x${innerHeight}:${mode}`;
 } catch (error) {
  document.documentElement.dataset.shot = `error:${error.message}`;
 }
})();
'''

CASES = [('layers','single',900,720), ('noir','single',1130,820), ('single', 'single', 1130, 820), ('multi', 'single', 1130, 820),
         ('single', 'single', 900, 720), ('full', 'full', 900, 720),
         ('full', 'full', 1130, 820), ('full', 'full', 1500, 1000),
         ('empty', 'empty', 1130, 820),
         ('header', 'single', 900, 720), ('header', 'single', 1130, 820),
         ('models', 'models', 900, 720), ('models', 'models', 1130, 820),
         ('models', 'models', 1500, 1000),
         ('mix', 'single', 900, 720), ('mix', 'single', 1500, 1000),
         ('mixmax', 'single', 900, 720), ('mixmax', 'single', 1500, 1000),
         ('modes', 'single', 900, 720), ('modes', 'single', 1130, 820)]


class CDP:
    def __init__(self, websocket):
        self.ws = websocket
        self.serial = 0

    def call(self, method, params=None):
        self.serial += 1
        message_id = self.serial
        self.ws.send(json.dumps({'id': message_id, 'method': method, 'params': params or {}}))
        while True:
            message = json.loads(self.ws.recv())
            if message.get('id') == message_id:
                if 'error' in message:
                    raise RuntimeError(f'{method}: {message["error"]}')
                return message.get('result', {})

    def value(self, expression):
        result = self.call('Runtime.evaluate', {'expression': expression, 'returnByValue': True})
        return result.get('result', {}).get('value')


def free_port():
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        return sock.getsockname()[1]


def build_page(root):
    page = (ROOT / 'ui/shooter-kit.html').read_text().replace('loadPersistedPresets();', '')
    page = page.replace('<main>', '<link rel="stylesheet" href="preset-browser.css">\n<main>')
    page = page.replace('</html>', '<script>' + STUB + '</script>'
                        + '<script src="preset-browser.js"></script>'
                        + '<script src="adapter.js"></script>'
                        + '<script>' + SHOT + '</script></html>')
    (root / 'shot.html').write_text(page)
    (root / 'preset-browser.css').write_bytes((ROOT / 'ui/preset-browser.css').read_bytes())
    (root / 'preset-browser.js').write_bytes((ROOT / 'ui/preset-browser.js').read_bytes())
    (root / 'adapter.js').write_bytes((ROOT / 'ui/native-bridge.js').read_bytes())
    return root / 'shot.html'


def png_size(path):
    with open(path, 'rb') as image:
        header = image.read(24)
    if header[:8] != b'\x89PNG\r\n\x1a\n':
        raise SystemExit(f'not a PNG: {path}')
    return struct.unpack('>II', header[16:24])


def capture(page_url, target, width, height, profile):
    port = free_port()
    chrome = subprocess.Popen(
        [os.environ.get('CHROME', 'google-chrome'), '--headless', '--disable-gpu',
         '--disable-background-networking', '--no-first-run', '--remote-allow-origins=*',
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
        with connect(page['webSocketDebuggerUrl'], max_size=None, open_timeout=15) as websocket:
            cdp = CDP(websocket)
            cdp.call('Page.enable')
            cdp.call('Runtime.enable')
            cdp.call('Emulation.setDeviceMetricsOverride',
                     {'width': width, 'height': height, 'deviceScaleFactor': 1, 'mobile': False})
            cdp.call('Page.navigate', {'url': page_url})
            expected = f'ready:{width}x{height}:{target}'
            for _ in range(300):
                status = cdp.value('document.documentElement.dataset.shot || ""')
                if status == expected:
                    break
                if isinstance(status, str) and status.startswith('error:'):
                    raise SystemExit(f'{target} {width}x{height}: {status}')
                time.sleep(0.05)
            else:
                raise SystemExit(f'{target} {width}x{height}: shot state timeout ({status!r})')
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


def main():
    shots = Path(os.environ.get('SHOOTER_SHOTS', ROOT.parent / 'web-shots'))
    shots.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='shooter-shot-') as tmp:
        root = Path(tmp)
        page = build_page(root)
        for index, (mode, state, width, height) in enumerate(CASES, 1):
            url = page.as_uri() + f'?state={state}&mode={mode}&w={width}&h={height}'
            target = shots / f'{mode}-{width}x{height}.png'
            image = capture(url, mode, width, height, root / f'profile-{mode}-{width}')
            target.write_bytes(image)
            actual = png_size(target)
            if actual != (width, height):
                raise SystemExit(f'{target}: image {actual[0]}x{actual[1]}, expected {width}x{height}')
            print(f'WROTE [{index}/{len(CASES)}] {target} viewport={width}x{height} state={mode} ready')


if __name__ == '__main__':
    main()
