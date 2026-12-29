"""Offline CLI smoke test with a temporary home and simulated Kitty terminal."""
import fcntl
import json
import os
from pathlib import Path
import pty
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time

cli = Path(sys.argv[1] if len(sys.argv) > 1 else 'bin/wrapped').resolve()
with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    for folder in ('Desktop', '.codex/sessions', 'notes'):
        (home / folder).mkdir(parents=True)
    (home / '.zsh_history').write_text('git status\n')
    (home / 'notes/2025-01-01.md').write_text('A test note about making an offline project.')
    env = dict(os.environ, HOME=tmp, LANDMARK_API_KEY='offline-test', TERM='xterm-kitty', TERM_PROGRAM='kitty')
    args = [str(cli), '--year', '2025', '--author', 'Old Name']
    result = subprocess.run(args, env=env, input='maybe\nn\nn\nn\nn\nn\n',
                            text=True, capture_output=True, check=True, timeout=5)
    assert 'Please type yes or no' in result.stderr
    assert 'Nothing will be scanned' in result.stderr
    state = home / '.mac-wrapped'
    assert not (state / 'ui-selection.json').exists()

    for answers in (b'no\nN\nyes\nY\n', b'\n\n\n\n'):
        master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 80, 800, 480))
        p = subprocess.Popen(args, env=env, stdin=slave, stdout=slave, stderr=slave)
        def wait_for(marker, timeout=6):
            end = time.monotonic() + timeout
            data = b''
            while marker not in data:
                assert time.monotonic() < end and p.poll() is None, (marker, data[-120:])
                if select.select([master], [], [], .05)[0]:
                    data = data[-2048:] + os.read(master, 16384)
            return data
        try:
            wait_for(b'Git repositories')
            os.write(master, answers)
            prompts = wait_for(b'_Gi=31')
            assert b'Starting local scan' in prompts
            os.write(master, b'\x1b_Gi=31;OK\x1b\\\x1b[?1;2c')
            report = state / 'report-2025.json'
            end = time.monotonic() + 10
            next_key = time.monotonic() + .5
            while not report.exists():
                assert time.monotonic() < end and p.poll() is None
                if select.select([master], [], [], .05)[0]:
                    os.read(master, 65536)
                # Only the review screen handles the local-only shortcut.
                if time.monotonic() >= next_key:
                    os.write(master, b'l')
                    next_key = time.monotonic() + .5
            selection = json.loads((state / 'ui-selection.json').read_text())
            assert selection['history_on'] and selection['notes_on']
            assert not selection['agents_on'] and not selection['git_on']
            assert selection['authors'] == 'Old Name'
            assert selection['history'] == '~/.zsh_history'
            assert json.loads(report.read_text())['mode'] == 'local-only'
            report.unlink()
        finally:
            if p.poll() is None:
                p.kill()
            p.wait()
            os.close(master)
            os.close(slave)
print('Passed: invalid answer, skip all, local scan, review, local report, saved defaults')
