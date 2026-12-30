"""Compare viewer builds: python tests/startup_profile.py [--image PATH] [--playback] EXE..."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import re
import statistics
import subprocess
import time

u = c.WinDLL('user32', use_last_error=True)
k = c.WinDLL('kernel32', use_last_error=True)
p = c.WinDLL('psapi', use_last_error=True)
ENUM = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
u.EnumWindows.argtypes = [ENUM, w.LPARAM]
u.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
u.GetClassNameW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
u.GetWindowTextW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
u.GetWindowRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
u.SendMessageTimeoutW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT, c.POINTER(c.c_size_t)]
u.SendMessageTimeoutW.restype = w.LPARAM
k.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
k.OpenProcess.restype = w.HANDLE
k.CloseHandle.argtypes = [w.HANDLE]

class Memory(c.Structure):
    _fields_ = [('cb', w.DWORD), ('faults', w.DWORD)] + [(name, c.c_size_t) for name in
        ('peak_ws', 'ws', 'peak_paged', 'paged', 'peak_nonpaged', 'nonpaged', 'pagefile', 'peak_pagefile', 'private')]
p.GetProcessMemoryInfo.argtypes = [w.HANDLE, c.POINTER(Memory), w.DWORD]

def memory(handle):
    m = Memory()
    m.cb = c.sizeof(m)
    assert p.GetProcessMemoryInfo(handle, c.byref(m), m.cb)
    return dict(working_set_mib=m.ws / 1048576, private_commit_mib=m.private / 1048576, page_faults=m.faults)

def window(pid):
    found = []
    @ENUM
    def visit(h, _):
        owner = w.DWORD()
        u.GetWindowThreadProcessId(h, c.byref(owner))
        if owner.value == pid:
            name = c.create_unicode_buffer(128)
            u.GetClassNameW(h, name, len(name))
            if name.value == 'MinimalImageViewerIndependent':
                found.append(h)
        return True
    u.EnumWindows(visit, 0)
    return found[0] if found else None

def title(h):
    value = c.create_unicode_buffer(1024)
    u.GetWindowTextW(h, value, len(value))
    return value.value

def send(h, msg, wp=0, lp=0):
    result = c.c_size_t()
    assert u.SendMessageTimeoutW(h, msg, wp, lp, 2, 8000, c.byref(result)), 'UI timeout'

def wait(check):
    deadline = time.perf_counter() + 45
    while time.perf_counter() < deadline:
        result = check()
        if result:
            return result
        time.sleep(.001)
    raise RuntimeError('Viewer timeout')

def run(exe, image, playback):
    # Use dedicated build directories: this overwrites their portable test settings.
    exe.with_name('MIV-settings.ini').write_text('[Settings]\nEnableFadeAnimation=0\n')
    start = time.perf_counter()
    process = subprocess.Popen([str(exe), '--new-instance'] + ([str(image)] if image else []))
    handle = k.OpenProcess(0x410, False, process.pid)
    assert handle
    h = None
    try:
        h = wait(lambda: window(process.pid))
        send(h, 0)
        result = dict(startup_ms=(time.perf_counter() - start) * 1000, startup=memory(handle))
        probes = []
        if image:
            deadline = time.perf_counter() + 45
            while not re.search(r'\.(?:jpg|bmp|png|gif) \d+x\d+', title(h), re.I):
                assert time.perf_counter() < deadline
                tick = time.perf_counter()
                send(h, 0)
                probes.append((time.perf_counter() - tick) * 1000)
                time.sleep(.001)
            send(h, 0xf)
            result.update(first_image_ms=(time.perf_counter() - start) * 1000, first_image=memory(handle),
                          max_loading_probe_ms=max(probes, default=0))
        if playback:
            frames = []
            previous = title(h)
            deadline = time.perf_counter() + 5
            while time.perf_counter() < deadline:
                current = title(h)
                if current != previous:
                    frames.append(time.perf_counter())
                    previous = current
                time.sleep(.001)
            intervals = [(b-a)*1000 for a,b in zip(frames, frames[1:])]
            assert intervals, 'No playback observed'
            result.update(frame_changes=len(frames), median_frame_ms=statistics.median(intervals),
                          p95_frame_ms=sorted(intervals)[int(.95*(len(intervals)-1))])
        elif image:
            rect = w.RECT()
            u.GetWindowRect(h, c.byref(rect))
            point = ((rect.left+rect.right)//2 & 65535) | (((rect.top+rect.bottom)//2 & 65535) << 16)
            zoom = []
            for _ in range(24):
                tick = time.perf_counter()
                send(h, 0x20a, 120 << 16, point)
                send(h, 0xf)
                zoom.append((time.perf_counter()-tick)*1000)
            result['max_zoom_paint_ms'] = max(zoom)
        time.sleep(1)
        result['idle'] = memory(handle)
        return result
    finally:
        if h and process.poll() is None:
            send(h, 0x10)
        process.wait(timeout=10)
        k.CloseHandle(handle)
        assert process.returncode == 0

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--image', type=Path)
    parser.add_argument('--playback', action='store_true')
    parser.add_argument('--runs', type=int, default=5)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('exe', nargs='+', type=Path)
    args = parser.parse_args()
    results = {str(exe): [] for exe in args.exe}
    for attempt in range(args.runs):
        for exe in args.exe:
            result = run(exe.resolve(), args.image.resolve() if args.image else None, args.playback)
            results[str(exe)].append(result)
            print(exe.parent.name, attempt+1, json.dumps(result), flush=True)
    args.output.write_text(json.dumps(results, indent=2))
