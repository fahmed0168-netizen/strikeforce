#!/usr/bin/env python3
"""Verify packaged startup with valid, truncated and missing imported models."""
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

    soldier = assets / 'Models' / 'soldier.glb'
    for label in ('soldier-intact', 'soldier-truncated', 'soldier-missing'):
        if label == 'soldier-truncated':
            soldier.write_bytes(soldier.read_bytes()[:80])
        elif label == 'soldier-missing':
            soldier.unlink()
        cmd = [str(exe), '--simulate-match', '20', '--bots', '9', '--width', '640',
               '--height', '360', '--preset', 'LOW']
        run = subprocess.run(cmd, cwd=work, capture_output=True, text=True, timeout=20)
        log = run.stdout + run.stderr
        assert run.returncode == 0 and 'MATCH_CHECK_OK' in log, log
        assert '5 attackers (you and 4 allies) against 5 defenders' in log, log
        if label == 'soldier-intact':
            assert 'Character: imported soldier in use for every bot' in log, log
        else:
            assert 'Character: imported soldier unavailable' in log, log
            assert 'keeping the built-in rig' in log, log
        print(f'{label}: starts and simulates a 5v5 match')

    for mode in ('truncated', 'missing'):
        for weapon in ('pistol', 'smg', 'shotgun', 'sniper', 'machinegun', 'knife'):
            path = assets / 'Models' / (weapon + '.glb')
            if mode == 'truncated':
                path.write_bytes(path.read_bytes()[:80])
            else:
                path.unlink()
        cmd = [str(exe), '--capture-weapons', '--bots', '0', '--width', '640', '--height', '360',
               '--capture-dir', str(work / ('weapons-' + mode))]
        run = subprocess.run(cmd, cwd=work, capture_output=True, text=True, timeout=20)
        log = run.stdout + run.stderr
        assert run.returncode == 0, log
        for weapon in ('pistol', 'smg', 'shotgun', 'sniper', 'machinegun', 'knife'):
            assert f'Weapon {weapon}: keeping fallback' in log, log
            assert len(list((work / ('weapons-' + mode)).glob(f'{weapon}-*.png'))) == 1, log
        print(f'all six additional meshes {mode}: fallbacks render')
