"""Build and run an instrumented x64 viewer. See idle_render.md."""
import argparse
import ctypes as c
import json
from pathlib import Path
import re
import subprocess
import time
import xml.etree.ElementTree as ET

from startup_profile import u, w, window, wait, title, send

root = Path(__file__).resolve().parents[1]
out = root / 'out' / 'idle-render'
exe = out / 'MinimalImageViewer.exe'
fields = ('paint', 'render', 'present', 'timer', 'refresh', 'io', 'fade')
probe = 0x8000 + 500


def build():
    out.mkdir(parents=True, exist_ok=True)
    edits = {
        'image_drawing': [
            ('void ViewerApp::Render() {', 'void ViewerApp::Render() { ++counts[1];'),
            ('m_ctx.swapChain->Present(1, 0)', '(++counts[2], m_ctx.swapChain->Present(1, 0))'),
            ('else if (m_ctx.isFading && !m_ctx.isLoading) {',
             'else if (m_ctx.isFading && !m_ctx.isLoading) { ++counts[6];')],
        'ui_handlers': [
            ('LRESULT ViewerApp::WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {',
             '''LRESULT ViewerApp::WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    // Snapshot all counters on the UI thread so a frame cannot split a sample.
    static unsigned snapshot[7];
    if (message == WM_APP + 500) {
        if (wParam == 0) memcpy(snapshot, counts, sizeof(snapshot));
        if (wParam < 7) return snapshot[wParam];
        if (wParam == 7) return m_ctx.isAutoRefresh;
        if (wParam == 8 && m_ctx.isAutoRefresh)
            return SetTimer(hWnd, AUTO_REFRESH_TIMER_ID, 1000, nullptr);
        return 0;
    }
    if (message == WM_PAINT) ++counts[0];
    if (message == WM_TIMER) {
        ++counts[3];
        if (wParam == AUTO_REFRESH_TIMER_ID) ++counts[4];
    }
    if (message == WM_APP_IO_READY) ++counts[5];''')]
    }
    for stem, changes in edits.items():
        # Preserve source byte encoding, including legacy punctuation in drawing strings.
        data = (root / 'src' / (stem + '.cpp')).read_bytes()
        for before, after in changes:
            if data.count(before.encode()) != 1:
                raise ValueError(before)
            data = data.replace(before.encode(), after.encode())
        data = data.replace(b'#include "viewer.h"', b'#include "viewer.h"\ninline unsigned counts[7]{};', 1)
        (out / (stem + '.cpp')).write_bytes(data)
    objects = root / 'out/x64/obj'
    wil = ET.parse(root / 'src/packages.config').find('package')
    include = root / 'packages' / (wil.get('id') + '.' + wil.get('version')) / 'include'
    subprocess.run(['cl', '/nologo', '/std:c++20', '/O2', '/MT', '/EHsc', '/utf-8', '/DUNICODE',
                    '/D_UNICODE', '/DNDEBUG', '/Isrc', '/I', include, '/Fo' + str(out) + '\\',
                    '/Fe' + str(exe), *(out / (s + '.cpp') for s in edits),
                    *(p for p in objects.glob('*.obj') if p.stem not in edits),
                    objects / 'Resource.res', 'comctl32.lib', '/link', '/LTCG', '/OPT:REF',
                    '/OPT:ICF', '/SUBSYSTEM:WINDOWS'], cwd=root, check=True)


def query(h, index):
    result = c.c_size_t()
    if not u.SendMessageTimeoutW(h, probe, index, 0, 2, 8000, c.byref(result)):
        raise RuntimeError('Counter query timed out')
    return result.value


def snapshot(h):
    # Index zero freezes all seven counters until the next snapshot.
    paint = query(h, 0)
    timestamp = time.monotonic()
    return timestamp, [paint] + [query(h, i) for i in range(1, len(fields))]


def measure(h, name, seconds):
    time.sleep(1.5)
    start, before = snapshot(h)
    if not before[2]:
        raise RuntimeError('No initial presentation')
    time.sleep(seconds)
    end, after = snapshot(h)
    row = dict(case=name, seconds=round(end - start, 3))
    row.update((key, b - a) for key, a, b in zip(fields, before, after))
    print(json.dumps(row), flush=True)
    return row


def run(image, mode, seconds):
    fade = mode != 'reload without fade'
    (out / 'MIV-settings.ini').write_text(
        f'[Settings]\nEnableFadeAnimation={int(fade)}\nAutoRefresh={int(mode == "refresh")}\n')
    rows = []
    proc = subprocess.Popen([exe, '--new-instance', *([image.resolve()] if image else [])])
    h = None
    try:
        h = wait(lambda: window(proc.pid))
        if image:
            wait(lambda: re.search(r' \d+x\d+', title(h)))
        if mode.startswith('reload'):
            time.sleep(1.5)
            send(h, 0x112, 0xf020)  # SC_MINIMIZE
            u.IsIconic.argtypes = [w.HWND]
            wait(lambda: u.IsIconic(h))
            send(h, 0x111, 1051)  # IDM_REFRESH
            rows.append(measure(h, mode, seconds))
            send(h, 0x112, 0xf120)  # SC_RESTORE
            wait(lambda: not u.IsIconic(h))
            return rows
        rows.append(measure(h, mode, seconds))
        if mode == 'static':
            send(h, 0x111, 1063)  # IDM_TOGGLE_OSD
            rows.append(measure(h, 'OSD', seconds))
        elif mode == 'refresh':
            assert query(h, 7), 'Auto Refresh setting not loaded'
            if not rows[-1]['refresh']:
                assert query(h, 8), 'Unable to arm refresh timer'
                rows.append(measure(h, 'refresh timer armed', seconds))
        elif mode == 'playing':
            assert rows[-1]['present'], 'Expected an animated GIF'
            send(h, 0x111, 1064)  # IDM_PLAY_PAUSE
            rows.append(measure(h, 'paused', seconds))
            paused_count = snapshot(h)[1][2]
            send(h, 0x111, 1065)  # IDM_RESUME_ANIM
            wait(lambda: snapshot(h)[1][2] > paused_count)
        if mode in ('static', 'playing'):
            send(h, 0x112, 0xf020)  # SC_MINIMIZE
            u.IsIconic.argtypes = [w.HWND]
            wait(lambda: u.IsIconic(h))
            rows.append(measure(h, mode + ' minimized', seconds))
    finally:
        if h and proc.poll() is None:
            send(h, 0x10)
        proc.wait(timeout=10)
    return rows


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', action='store_true')
    parser.add_argument('--reload-only', action='store_true')
    parser.add_argument('--still', type=Path)
    parser.add_argument('--gif', type=Path)
    parser.add_argument('--seconds', type=float, default=5)
    args = parser.parse_args()
    if args.build:
        build()
    if args.reload_only and not args.still:
        parser.error('--reload-only requires --still')
    if args.still:
        results = []
        for case in ('reload with fade', 'reload without fade'):
            results += run(args.still, case, args.seconds)
        (out / 'reload.json').write_text(json.dumps(results, indent=2))
    if args.still and not args.reload_only:
        results = run(None, 'empty', args.seconds)
        results += run(args.still, 'static', args.seconds)
        results += run(args.still, 'refresh', args.seconds)
        if args.gif:
            results += run(args.gif, 'playing', args.seconds)
        (out / 'results.json').write_text(json.dumps(results, indent=2))
