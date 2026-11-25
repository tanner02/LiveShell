"""Independent wire/pixel test around a real owned host GPU-server process."""
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import time

if len(sys.argv) != 2:
    raise SystemExit('Usage: frame_server_host_test.py build-output-directory')
stage = Path(sys.argv[1]).resolve()
assert stage.is_dir()
log = stage / 'server.log'
errors = stage / 'server.errors.log'
report = dict(complete=False, passed=False)
with log.open('wb') as output, errors.open('wb') as error:
    server_env = os.environ.copy()
    # Mesa can retain process-global driver caches after explicit EGL cleanup.
    # Scope any integration-test leak override to the GPU server, not the client.
    if 'FRAME_SERVER_ASAN_OPTIONS' in server_env:
        server_env['ASAN_OPTIONS'] = server_env['FRAME_SERVER_ASAN_OPTIONS']
    process = subprocess.Popen([str(stage / 'frame_server'), '12'], stdout=output,
                               stderr=error, env=server_env)
    try:
        deadline = time.monotonic() + 4
        while 'event=ready' not in log.read_text():
            assert process.poll() is None
            assert time.monotonic() < deadline
            time.sleep(.02)
        # Executable C++ oracle, also built unchanged as an on-console client.
        client = subprocess.run([str(stage / 'frame_client')], capture_output=True, text=True, timeout=20)
        (stage / 'client.log').write_text(client.stdout + client.stderr)
        assert client.returncode == 0 and 'result=PASS dimensions=1920x1080 frames=4 pixel_checks=8294400' in client.stdout
        def exact(connection, size):
            result = bytearray()
            while len(result) < size:
                data = connection.recv(size - len(result))
                assert data
                result += data
            return bytes(result)
        pixel_checks = 0
        def frame(connection, seq, width, height, active):
            request = struct.pack('<4sHHIHHQII', b'LSRQ', 1, 32, seq, width, height, active, 1, 0)
            for part in (request[:1], request[1:7], request[7:13], request[13:]):
                connection.sendall(part)
            response = struct.unpack('<4sHHIHHIIII', exact(connection, 32))
            assert response == (b'LSRP', 1, 32, seq, width, height, width * height * 4, 1, 0, 0)
            pixels = exact(connection, width * height * 4)
            blue = (active // 500000) % 2 * 255
            for y in range(height):
                green = 255 if y < height // 2 else 0
                expected = bytes((0, green, blue, 255)) * (width // 2) + bytes((255, green, blue, 255)) * (width // 2)
                assert pixels[y * width * 4:(y + 1) * width * 4] == expected
            return width * height, pixels
        with socket.create_connection(('127.0.0.1', 9052), timeout=4) as connection:
            for seq, (width, height) in enumerate(((320,180),(640,360),(1280,720),(1920,1080)), 1):
                checked, _ = frame(connection, seq, width, height, seq * 500000)
                pixel_checks += checked
        # Client disconnect and an idle pause do not advance animation time.
        time.sleep(2.2)
        with socket.create_connection(('127.0.0.1', 9052), timeout=4) as connection:
            checked, _ = frame(connection, 1, 320, 180, 500000)
            pixel_checks += checked
            # Duplicate sequence is rejected before generating another frame.
            connection.sendall(struct.pack('<4sHHIHHQII', b'LSRQ', 1, 32, 1, 320, 180, 500000, 1, 0))
            assert not connection.recv(1)
        # Bogus dimensions and reserved fields must never trigger an allocation/draw.
        for w, h, reserved in ((65535,65535,0),(320,180,1)):
            with socket.create_connection(('127.0.0.1', 9052), timeout=4) as connection:
                connection.sendall(struct.pack('<4sHHIHHQII', b'LSRQ', 1, 32, 1, w, h, 0, 1, reserved))
                assert not connection.recv(1)
        assert process.wait(timeout=15) == 0
        final = log.read_text()
        assert 'result=PASS frames=9 ' in final and 'rejected=3 cleanup=PASS' in final
        assert not errors.read_text().strip()
        report.update(complete=True, passed=True, frames=9, native_client_pixel_checks=8294400,
                      independent_wire_pixel_checks=pixel_checks, rejected_requests=3,
                      dimensions=[[320,180],[640,360],[1280,720],[1920,1080]], cleanup=True)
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
