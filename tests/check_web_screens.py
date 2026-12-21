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
  } else if (mode === 'full') {
   if (rows.length !== 14) throw Error(`expected 14 rows, got ${rows.length}`);
   if (document.querySelectorAll('.fx-card').length !== 6) throw Error('expected six FX cards');
  } else if (mode === 'empty') {
   if (rows.length !== 0) throw Error(`expected no rows, got ${rows.length}`);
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

CASES = [('single', 'single', 1130, 820), ('multi', 'single', 1130, 820),
         ('single', 'single', 900, 720), ('full', 'full', 900, 720),
         ('full', 'full', 1500, 1000), ('empty', 'empty', 1130, 820)]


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
    page = page.replace('</html>', '<script>' + STUB + '</script><script src="adapter.js"></script>'
                        + '<script>' + SHOT + '</script></html>')
    (root / 'shot.html').write_text(page)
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
