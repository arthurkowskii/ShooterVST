"""Real pointer/keyboard regression for the host knobs.

Uses the Chrome DevTools Protocol Input domain, so the page receives trusted
pointer events with a real pointer id (the artwork calls setPointerCapture).
The in-page DOM checks dispatch synthetic events and cannot exercise that path.

Covers the reported defect: the per-playlist Offset knob (0..3000 ms) must move
through and beyond 100 ms under a real drag and reach the native mix index 2,
while the Cadence knob (0.5..30 Hz) must cross the 100 ms interval (10 Hz) in
both directions without being confused with Offset.

Exit code 0 only when every assertion passes.
"""

from pathlib import Path
import base64
import json
import os
import socket
import subprocess
import sys
import time
import urllib.request

from websockets.sync.client import connect

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))

from check_web_bridge import STUB  # noqa: E402

STUB_JS = STUB

TAIL = r'''
<script>
window.__rect = selector => { const el = document.querySelector(selector); if (!el) return null;
 const r = el.getBoundingClientRect(); return [r.left, r.top, r.width, r.height]; };
window.__messages = () => messages;
window.__lanes = nativeLanes;
window.__statefulSnapshot = statefulSnapshot;
</script>
'''


def build_page(root):
    page = (ROOT / 'ui/shooter-kit.html').read_text().replace('loadPersistedPresets();', '')
    page = page.replace('<main>', '<link rel="stylesheet" href="preset-browser.css">\n<main>')
    page = page.replace('</html>', '<script>' + STUB_JS + '</script>'
                        + '<script src="preset-browser.js"></script>'
                        + '<script src="adapter.js"></script>' + TAIL + '</html>')
    (root / 'page.html').write_text(page)
    (root / 'preset-browser.css').write_bytes((ROOT / 'ui/preset-browser.css').read_bytes())
    (root / 'preset-browser.js').write_bytes((ROOT / 'ui/preset-browser.js').read_bytes())
    (root / 'adapter.js').write_bytes((ROOT / 'ui/native-bridge.js').read_bytes())
    return root / 'page.html'


def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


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


def main():
    failures = []
    checks = 0

    def check(condition, message):
        nonlocal checks
        checks += 1
        if not condition:
            failures.append(message)
            print(f'FAIL: {message}')

    import tempfile
    with tempfile.TemporaryDirectory(prefix='shooter-input-') as tmp:
        root = Path(tmp)
        page = build_page(root)
        port = free_port()
        chrome = subprocess.Popen(['google-chrome', '--headless', '--disable-gpu',
            '--disable-background-networking', '--no-first-run', '--remote-allow-origins=*',
            f'--remote-debugging-port={port}', f'--user-data-dir={root / "profile"}', 'about:blank'],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            for _ in range(150):
                try:
                    with urllib.request.urlopen(f'http://127.0.0.1:{port}/json/list', timeout=1) as r:
                        targets = json.load(r)
                    target = next(t for t in targets if t.get('type') == 'page')
                    break
                except Exception:
                    time.sleep(0.1)
            else:
                raise SystemExit('cannot reach Chrome DevTools')
            with connect(target['webSocketDebuggerUrl'], max_size=None, open_timeout=20) as ws:
                cdp = CDP(ws)
                cdp.call('Page.enable')
                cdp.call('Runtime.enable')
                cdp.call('Emulation.setDeviceMetricsOverride',
                         {'width': 1130, 'height': 820, 'deviceScaleFactor': 1, 'mobile': False})
                cdp.call('Page.navigate', {'url': page.as_uri()})
                for _ in range(400):
                    if cdp.value("document.documentElement.dataset.shooterNative || ''") == 'ready':
                        break
                    time.sleep(0.05)
                else:
                    raise SystemExit('adapter did not become ready')
                if cdp.value('[innerWidth, innerHeight]') != [1130, 820]:
                    raise SystemExit(f'viewport {cdp.value("[innerWidth,innerHeight]")}')

                def rect(selector):
                    value = cdp.value(f'window.__rect({json.dumps(selector)})')
                    if value is None:
                        raise SystemExit(f'missing {selector}')
                    return value

                def mouse(kind, x, y, buttons=1):
                    cdp.call('Input.dispatchMouseEvent', {'type': kind, 'x': x, 'y': y,
                                                          'button': 'left' if kind != 'mouseMoved' else 'none',
                                                          'buttons': buttons, 'clickCount': 1 if kind != 'mouseMoved' else 0})

                def click(selector):
                    x, y, w, h = rect(selector)
                    mouse('mouseMoved', x + w / 2, y + h / 2, buttons=0)
                    mouse('mousePressed', x + w / 2, y + h / 2)
                    mouse('mouseReleased', x + w / 2, y + h / 2, buttons=0)
                    time.sleep(0.15)

                def press(key, code, vk, modifiers=0, text=None):
                    for kind in ('keyDown', 'keyUp'):
                        event = {'type': kind, 'key': key, 'code': code,
                                 'windowsVirtualKeyCode': vk, 'nativeVirtualKeyCode': vk,
                                 'modifiers': modifiers}
                        if text is not None and kind == 'keyDown':
                            event['text'] = text
                            event['unmodifiedText'] = text
                        cdp.call('Input.dispatchKeyEvent', event)
                        time.sleep(0.03)

                def wait_for(expression, message, tries=200):
                    for _ in range(tries):
                        if cdp.value(expression):
                            return
                        time.sleep(0.05)
                    raise SystemExit(message)

                def drag(selector, dy, steps=6):
                    x, y, w, h = rect(selector)
                    cx, cy = x + w / 2, y + h / 2
                    # Move to the knob first: a press immediately after a drag in
                    # another position can otherwise be coalesced with the old
                    # pointer state in headless Chrome.
                    mouse('mouseMoved', cx, cy, buttons=0)
                    time.sleep(0.05)
                    mouse('mousePressed', cx, cy)
                    for i in range(1, steps + 1):
                        mouse('mouseMoved', cx, cy + dy * i / steps)
                    mouse('mouseReleased', cx, cy + dy, buttons=0)
                    time.sleep(0.3)

                offset = 'playlist-lane .mix label:nth-child(3) .knob'
                offset_input = 'playlist-lane .mix label:nth-child(3) input'
                cadence = '.cadence-knob .knob'
                cadence_input = '.cadence-knob input'

                start = cdp.value(f'document.querySelector({json.dumps(offset_input)}).valueAsNumber')
                check(start == 0, f'offset starts at 0, got {start}')

                # 90 px up on a 180 px full-range drag is half of 0..3000 ms.
                drag(offset, -90)
                value = cdp.value(f'document.querySelector({json.dumps(offset_input)}).valueAsNumber')
                check(100 < value <= 3000, f'offset drag must pass 100 ms, got {value}')
                check(abs(value - 1500) <= 40, f'offset half drag expected about 1500 ms, got {value}')
                readout = cdp.value("document.querySelector('playlist-lane .mix label:nth-child(3) output').textContent")
                check(readout.endswith(' s'), f'offset readout above one second: {readout!r}')
                messages = cdp.value('window.__messages()')
                check(any(m[0] == 'mix' and m[1] == 0 and m[2] == 2 and m[3] == value for m in messages),
                      f'offset reached native mix index 2 with {value}: {messages[-6:]}')
                check(not any(m[0] == 'mix' and m[2] == 1 and m[3] == value for m in messages),
                      'offset must not write volume')

                drag(offset, -100)
                value = cdp.value(f'document.querySelector({json.dumps(offset_input)}).valueAsNumber')
                check(value == 3000, f'offset must clamp at 3000 ms, got {value}')
                readout = cdp.value("document.querySelector('playlist-lane .mix label:nth-child(3) output').textContent")
                check(readout == '3.00 s', f'offset max readout {readout!r}')

                # Readback: a native snapshot with 1500 ms must move the knob.
                cdp.value("window.__lanes[0].offsetMs = 1500; listeners.get('shooter-snapshot')(window.__statefulSnapshot())")
                time.sleep(0.2)
                value = cdp.value(f'document.querySelector({json.dumps(offset_input)}).valueAsNumber')
                check(value == 1500, f'offset restore from native snapshot expected 1500, got {value}')

                # Cadence crosses 100 ms (10 Hz) in both directions.
                cd_start = cdp.value(f'document.querySelector({json.dumps(cadence_input)}).valueAsNumber')
                check(abs(cd_start - 9) < 0.01, f'cadence starts at 9 Hz, got {cd_start}')
                drag(cadence, -30)   # about +4.9 Hz
                fast = cdp.value(f'document.querySelector({json.dumps(cadence_input)}).valueAsNumber')
                check(fast > 10, f'cadence above 10 Hz (interval below 100 ms), got {fast}')
                drag(cadence, 60)    # about -9.8 Hz from fast
                slow = cdp.value(f'document.querySelector({json.dumps(cadence_input)}).valueAsNumber')
                check(0.5 <= slow < 10, f'cadence below 10 Hz (interval above 100 ms), got {slow}')
                messages = cdp.value('window.__messages()')
                check(any(m[0] == 'global' and m[1] == 1 and abs(m[2] - fast) < 0.05 for m in messages),
                      f'cadence fast value reached native global 1: {messages[-6:]}')
                check(any(m[0] == 'global' and m[1] == 1 and abs(m[2] - slow) < 0.05 for m in messages),
                      f'cadence slow value reached native global 1: {messages[-8:]}')

                # Keyboard: the focused range input must also move and clamp.
                ox, oy, ow, oh = rect(offset)
                mouse('mousePressed', ox + ow / 2, oy + oh / 2)
                mouse('mouseReleased', ox + ow / 2, oy + oh / 2, buttons=0)
                time.sleep(0.1)
                before = cdp.value(f'document.querySelector({json.dumps(offset_input)}).valueAsNumber')
                cdp.call('Input.dispatchKeyEvent', {'type': 'keyDown', 'key': 'ArrowRight', 'code': 'ArrowRight',
                                                    'windowsVirtualKeyCode': 39, 'nativeVirtualKeyCode': 39})
                cdp.call('Input.dispatchKeyEvent', {'type': 'keyUp', 'key': 'ArrowRight', 'code': 'ArrowRight',
                                                    'windowsVirtualKeyCode': 39, 'nativeVirtualKeyCode': 39})
                time.sleep(0.1)
                after = cdp.value(f'document.querySelector({json.dumps(offset_input)}).valueAsNumber')
                check(after > before, f'keyboard must step the focused offset knob: {before} -> {after}')

                # Playlist create/rename with real pointer, typing and Enter.
                cdp.value("window.__promptCalls = 0; window.prompt = () => { window.__promptCalls += 1; return 'x'; };"
                          " window.confirm = () => { window.__promptCalls += 1; return true; };")
                click('.playlist-add-control')
                wait_for("document.activeElement === document.querySelector('#playlist-menu-panel .kit-form input')",
                         'create form did not focus its name field')
                cdp.call('Input.insertText', {'text': 'CDP Custom'})
                press('Enter', 'Enter', 13, text='\r')
                wait_for("document.querySelectorAll('playlist-lane').length === 5 &&"
                         " [...document.querySelectorAll('playlist-lane')].some(lane => lane.label === 'CDP Custom')",
                         'custom playlist was not created from real input')
                check(cdp.value("document.activeElement === [...document.querySelectorAll('playlist-lane')]"
                                ".find(lane => lane.label === 'CDP Custom')?.querySelector('.title')"),
                      'focus must return to the new lane title')
                check(cdp.value("(() => { const lane = [...document.querySelectorAll('playlist-lane')]"
                                ".find(lane => lane.label === 'CDP Custom');"
                                " return !!lane && lane.hasAttribute('data-active') &&"
                                " lane.querySelector('.title').getAttribute('aria-pressed') === 'true'; })()"),
                      'new lane must be selected without relying on colour')

                click('#playlist-menu > summary')
                click('#playlist-menu-panel [data-playlist-rename]')
                wait_for("document.activeElement === document.querySelector('#playlist-menu-panel .kit-form input')",
                         'rename form did not focus its name field')
                cdp.call('Input.dispatchKeyEvent', {'type': 'keyDown', 'key': 'a', 'code': 'KeyA',
                                                    'windowsVirtualKeyCode': 65, 'nativeVirtualKeyCode': 65,
                                                    'modifiers': 2, 'commands': ['selectAll']})
                cdp.call('Input.dispatchKeyEvent', {'type': 'keyUp', 'key': 'a', 'code': 'KeyA',
                                                    'windowsVirtualKeyCode': 65, 'nativeVirtualKeyCode': 65,
                                                    'modifiers': 2})
                cdp.call('Input.insertText', {'text': 'CDP Renamed'})
                press('Enter', 'Enter', 13, text='\r')
                wait_for("[...document.querySelectorAll('playlist-lane')].some(lane => lane.label === 'CDP Renamed')",
                         'custom playlist was not renamed from real input')
                check(cdp.value("document.activeElement === [...document.querySelectorAll('playlist-lane')]"
                                ".find(lane => lane.label === 'CDP Renamed')?.querySelector('.title')"),
                      'focus must return to the renamed lane title')

                click('.playlist-add-control')
                wait_for("document.activeElement === document.querySelector('#playlist-menu-panel .kit-form input')",
                         'duplicate form did not focus')
                cdp.call('Input.insertText', {'text': 'CDP Renamed'})
                press('Enter', 'Enter', 13, text='\r')
                wait_for("document.querySelector('#playlist-menu-panel .kit-error')?.textContent"
                         ".includes('already exists')", 'duplicate name error not shown')
                check(cdp.value("document.querySelectorAll('playlist-lane').length === 5"),
                      'duplicate name must not create a lane')
                click('#playlist-menu-panel [data-playlist-cancel]')
                wait_for("document.activeElement === document.querySelector('#playlist-menu > summary')",
                         'cancel must return focus to the Playlists trigger')
                check(cdp.value('window.__promptCalls === 0'),
                      'playlist actions must not use window.prompt/confirm')

                # Sequence/Random through the real keyboard path.
                click('playlist-lane .lane-head select')
                press('ArrowDown', 'ArrowDown', 40)
                press('Enter', 'Enter', 13, text='\r')
                wait_for("messages.some(message => message[0] === 'playlist-mode' && message[1] === 0"
                         " && message[2] === 'random')", 'mode keyboard did not reach native playlist-mode')
                wait_for("document.querySelector('playlist-lane .lane-head select').value === 'Random'"
                         " && document.querySelector('playlist-lane .lane-head select')"
                         ".getAttribute('aria-label').includes('Random')",
                         'mode change did not refresh the visible select')
                check(cdp.value("document.querySelector('playlist-lane .lane-head select')"
                                ".getAttribute('aria-label').includes('Random')"),
                      'mode accessible name must include Random')

        finally:
            chrome.terminate()
            try:
                chrome.wait(timeout=5)
            except subprocess.TimeoutExpired:
                chrome.kill()

    print(f'{checks - len(failures)} of {checks} input checks passed')
    if failures:
        print('FAILED')
        return 1
    print('PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main())
