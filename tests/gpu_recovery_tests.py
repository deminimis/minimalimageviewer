"""Build/run GPU recovery fault tests against real Windows graphics objects.
Usage: python tests/gpu_recovery_tests.py [x64|Win32]
Only generated test copies receive injection; production sources are untouched.
"""
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
platform = sys.argv[1] if len(sys.argv) > 1 else 'x64'
assert platform in ('x64', 'Win32')
out = root / 'out' / ('gpu-tests-' + platform)
out.mkdir(parents=True, exist_ok=True)
labels = []
for filename in ('image_drawing.cpp', 'ui_handlers.cpp'):
    source = (root / 'src' / filename).read_text(encoding='utf-8-sig')
    def inject(match):
        variable, expression = match.groups()
        methods = re.findall(r'(?:->|\.)(\w+)\(', expression)
        if 'D3D11CreateDevice(' in expression:
            method = 'D3D11CreateDevice'
        elif methods:
            method = methods[0]
        else:
            return match.group()
        label = f'{filename}:{method}:{len(labels)}'
        labels.append(label)
        if variable == 'presentHr':
            call = 'm_ctx.swapChain->Present(1, 0)'
            wrapped = f'Inject("{label}", [&]() -> HRESULT {{ return {call}; }})'
            return f'{variable} = {expression.replace(call, wrapped)};'
        return f'{variable} = Inject("{label}", [&]() -> HRESULT {{ return {expression}; }});'
    source = re.sub(r'\b(hr|bitmapHr|drawHr|presentHr) = ([^;]+);', inject, source)
    (out / filename).write_text(source, encoding='utf-8')
(out / 'stages.h').write_text('static const char* stages[] = {\n' + ''.join(f'"{s}",\n' for s in labels) + '};\n')
vswhere = Path('C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe')
vs = subprocess.check_output([str(vswhere), '-latest', '-property', 'installationPath'], text=True).strip()
arch = 'x86' if platform == 'Win32' else 'x64'
objdir = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else root / 'out' / ('gpu-after-obj' if platform == 'x64' else 'gpu-win32-obj')
objects = [p for p in objdir.glob('*.obj') if p.stem not in ('image_drawing', 'ui_handlers')]
assert objects, 'Build the matching release application first'
cmd = ['@echo off', f'call "{vs}/Common7/Tools/VsDevCmd.bat" -arch={arch} -host_arch=x64 >nul',
       f'cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /DUNICODE /D_UNICODE /I "{out}" /I src /I packages/Microsoft.Windows.ImplementationLibrary.1.0.260126.7/include /c tests/gpu_recovery_tests.cpp /Fo:"{out}/tests.obj"',
       'if errorlevel 1 exit /b 1',
       f'link /nologo /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:CONSOLE /OUT:"{out}/tests.exe" "{out}/tests.obj" ' + ' '.join(f'"{p}"' for p in objects) + ' comctl32.lib',
       'if errorlevel 1 exit /b 1', f'"{out}/tests.exe"']
script = out / 'run.cmd'
script.write_text('\n'.join(cmd))
subprocess.run(['cmd', '/c', str(script)], cwd=root, check=True)
