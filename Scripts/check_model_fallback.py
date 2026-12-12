#!/usr/bin/env python3
"""Verify the packaged asset path with valid, missing and truncated rifle files."""
import pathlib
import shutil
import subprocess
import sys
import tempfile

binary = pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as temp:
    work = pathlib.Path(temp)
    exe = work / binary.name
    shutil.copy2(binary, exe)
    assets = work / 'Assets'
    shutil.copytree(binary.parent / 'Assets', assets, ignore=shutil.ignore_patterns('Shaders'))
    rifle = assets / 'Models' / 'rifle.glb'
    for label in ('intact', 'truncated', 'missing'):
        if label == 'truncated':
            rifle.write_bytes(rifle.read_bytes()[:80])
        elif label == 'missing':
            rifle.unlink()
        captures = work / label
        cmd = [str(exe), '--walk-route', 'A-short', '--bots', '0', '--width', '640', '--height', '360',
               '--preset', 'LOW', '--capture-frames', '1', '--capture-dir', str(captures)]
        run = subprocess.run(cmd, cwd=work, capture_output=True, text=True, timeout=20)
        log = run.stdout + run.stderr
        assert run.returncode == 0, log
        assert 'Imported weapon bore' in log if label == 'intact' else 'Imported weapon bore' not in log, log
        if label == 'truncated':
            assert 'not used: GLB length does not match its header' in log, log
        pixels = (captures / 'walk-000.png').read_bytes()
        assert pixels.startswith(b'\x89PNG\r\n\x1a\n'), log
        if label == 'intact':
            intact = pixels
        elif label == 'truncated':
            fallback = pixels
            assert fallback != intact, log
        else:
            assert pixels == fallback, log
        print(f'{label}: starts and renders')
