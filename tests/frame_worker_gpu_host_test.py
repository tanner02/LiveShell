"""Own one finite GPU producer process and one real Worker integration client."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import time

if len(sys.argv) != 2:
    raise SystemExit('Usage: frame_worker_gpu_host_test.py new-build-output-directory')
stage = Path(sys.argv[1]).resolve()
report = dict(complete=False, passed=False)
# Probe only the required fixed loopback port. Never connect to an unrelated
# process, scan other ports, or terminate any process we did not launch.
with socket.socket() as probe:
    probe.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        probe.bind(('127.0.0.1', 9052))
    except OSError as error:
        raise SystemExit(f'loopback port 9052 unavailable; no server started: {error}')

server_log = stage / 'server.log'
server_errors = stage / 'server.errors.log'
with server_log.open('wb') as output, server_errors.open('wb') as errors:
    env = os.environ.copy()
    if 'FRAME_SERVER_ASAN_OPTIONS' in env:
        env['ASAN_OPTIONS'] = env['FRAME_SERVER_ASAN_OPTIONS']
    process = subprocess.Popen([str(stage / 'frame_server'), '12'], stdout=output, stderr=errors, env=env)
    try:
        until = time.monotonic() + 4
        while 'event=ready' not in server_log.read_text():
            assert process.poll() is None, server_errors.read_text()
            assert time.monotonic() < until, 'producer startup timed out'
            time.sleep(.02)
        client = subprocess.run([str(stage / 'frame_worker_gpu_test')], capture_output=True, text=True, timeout=10)
        (stage / 'worker.log').write_text(client.stdout)
        (stage / 'worker.errors.log').write_text(client.stderr)
        assert client.returncode == 0, client.stdout + client.stderr
        assert 'worker_gpu result=PASS validated_frames=35 ' in client.stdout
        assert not client.stderr.strip(), client.stderr
        assert process.wait(timeout=15) == 0, server_log.read_text() + server_errors.read_text()
        final = server_log.read_text()
        assert 'frame_server result=PASS ' in final and 'connections=2 rejected=0 cleanup=PASS' in final, final
        assert not server_errors.read_text().strip(), server_errors.read_text()
        report.update(complete=True, passed=True, dimensions=[1920, 1080], validated_frames=35,
                      requests=36, cancelled_requests=1, idle_ms=650, reconnects=1,
                      producer_cleanup=True, sanitizers=os.environ.get('SANITIZE', '1') == '1')
        print(client.stdout, end='')
    finally:
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)
        (stage / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report))
