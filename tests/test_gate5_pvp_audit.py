#!/usr/bin/env python3
"""Audit the headless PvP HTTP and WebSocket interface."""

import base64
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent
FORBIDDEN = (b'tray_drinks', b'tray_slots', b'shuffled_tray',
             b'tray_base_abvs', b'slot1_')
raw_frames = []


def fd_count(proc):
    fd_dir = Path(f'/proc/{proc.pid}/fd')
    if fd_dir.exists():
        return len(list(fd_dir.iterdir()))
    if sys.platform == 'darwin':
        try:
            output = subprocess.check_output(['lsof', '-p', str(proc.pid), '-Fn'],
                                             stderr=subprocess.DEVNULL, text=True)
            return sum(line.startswith('f') for line in output.splitlines())
        except (OSError, subprocess.CalledProcessError):
            pass
    return None


def http_get(port):
    with socket.create_connection(('127.0.0.1', port), timeout=1) as sock:
        sock.settimeout(2)
        sock.sendall(b'GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n')
        data = bytearray()
        while True:
            part = sock.recv(65536)
            if not part:
                break
            data.extend(part)
        header, body = bytes(data).split(b'\r\n\r\n', 1)
        assert header.split(b'\r\n', 1)[0] == b'HTTP/1.1 200 OK', header
        return body


class WebSocket:
    def __init__(self, port):
        self.sock = socket.create_connection(('127.0.0.1', port), timeout=2)
        self.buf = bytearray()
        key = base64.b64encode(os.urandom(16))
        self.sock.sendall(b'GET /ws HTTP/1.1\r\nHost: localhost\r\n'
                          b'Upgrade: websocket\r\nConnection: Upgrade\r\n'
                          b'Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ' + key + b'\r\n\r\n')
        while b'\r\n\r\n' not in self.buf:
            self._read()
        header, rest = bytes(self.buf).split(b'\r\n\r\n', 1)
        self.buf = bytearray(rest)
        lines = header.split(b'\r\n')
        assert lines[0] == b'HTTP/1.1 101 Switching Protocols', header
        headers = {}
        for line in lines[1:]:
            name, value = line.split(b':', 1)
            headers[name.lower()] = value.strip()
        expected = base64.b64encode(hashlib.sha1(key + b'258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest())
        assert headers.get(b'sec-websocket-accept') == expected, headers

    def _read(self):
        data = self.sock.recv(65536)
        if not data:
            raise AssertionError('WebSocket closed unexpectedly')
        self.buf.extend(data)

    def _take(self, n):
        while len(self.buf) < n:
            self._read()
        data = bytes(self.buf[:n])
        del self.buf[:n]
        return data

    def send_frame(self, opcode, payload):
        mask = os.urandom(4)
        n = len(payload)
        length = bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack('!H', n)
        self.sock.sendall(bytes([0x80 | opcode]) + length + mask +
                          bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))

    def send(self, message):
        self.send_frame(1, json.dumps(message, separators=(',', ':')).encode())

    def receive(self, timeout=3):
        self.sock.settimeout(timeout)
        while True:
            first, second = self._take(2)
            assert first & 0x80 and not first & 0x70, 'invalid or fragmented server frame'
            assert not second & 0x80, 'server frame must not be masked'
            n = second & 0x7f
            if n == 126:
                n = struct.unpack('!H', self._take(2))[0]
            elif n == 127:
                n = struct.unpack('!Q', self._take(8))[0]
            payload = self._take(n)
            opcode = first & 15
            if opcode == 9:
                self.send_frame(10, payload)
                continue
            assert opcode == 1, f'unexpected WebSocket opcode {opcode}'
            raw_frames.append(payload)
            assert not any(word in payload.lower() for word in FORBIDDEN), payload
            return json.loads(payload.decode('utf-8'))

    def until(self, predicate, timeout=3):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            message = self.receive(max(0.01, deadline - time.monotonic()))
            if predicate(message):
                return message
        raise AssertionError('timed out waiting for expected WebSocket message')


def main():
    html = (ROOT / 'web_pvp/femme_ctrl.html').read_bytes()
    assert len(html) < 24576
    assert not re.search(rb'https?://', html, re.IGNORECASE)
    binary = os.environ.get('OPENREFLUX_BIN', str(ROOT / 'build/x86_64_rel/openreflux'))
    with socket.socket() as probe:
        probe.bind(('127.0.0.1', 0))
        port = probe.getsockname()[1]
    command = [binary, '--headless', '--pvp-port', str(port), '--seed', '12345']
    pak = (Path(os.environ['OPENREFLUX_TEST_PAK']) if os.environ.get('OPENREFLUX_TEST_PAK')
           else Path(tempfile.gettempdir()) / 'reflux_test.pak')
    if pak.is_file():
        command += ['--pak', str(pak)]
    proc = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    client = None
    try:
        deadline = time.monotonic() + 10
        while True:
            assert proc.poll() is None, f'server exited with {proc.returncode}'
            try:
                body = http_get(port)
                break
            except (OSError, socket.timeout):
                if time.monotonic() >= deadline:
                    raise AssertionError('server did not become ready')
                time.sleep(0.05)
        assert body == html, 'HTTP body differs from controller file'
        # Allow the server to process the HTTP client's close before measuring.
        time.sleep(0.1)
        baseline = fd_count(proc)
        client = WebSocket(port)
        client.send({'t': 'JOIN', 'pin': '9999', 'seat': 1})
        error = client.receive()
        assert error == {'t': 'ERR', 'code': 'BAD_PIN'}, error
        assert all(json.loads(frame).get('t') != 'STATE' for frame in raw_frames)
        client.send({'t': 'JOIN', 'pin': '2345', 'seat': 1})
        state = client.until(lambda m: m.get('t') == 'STATE')
        assert type(state.get('tok')) is int, state
        lineup = state.get('lineup')
        assert isinstance(lineup, list) and lineup and lineup == sorted(lineup), state
        assert all(isinstance(item, str) and re.fullmatch(r'[^:]+:\d+', item) for item in lineup), state
        assert all(key in state for key in ('intuition', 'phase', 'turn')), state
        token = state['tok']
        client.send({'t': 'BLUFF', 'emote': 1, 'seat': 1, 'tok': token})
        client.until(lambda m: m.get('t') == 'STATE' and m.get('bluff_tokens') == 0)
        client.send({'t': 'RULE', 'pick': 1, 'seat': 1, 'tok': token})
        # A ping/pong round trip proves responsiveness even when RULE is inapplicable.
        client.send_frame(9, b'audit')
        # Server sends pong; inspect frames directly while preserving all text frames.
        deadline = time.monotonic() + 3
        while True:
            client.sock.settimeout(max(0.01, deadline - time.monotonic()))
            first, second = client._take(2)
            assert first & 0x80 and not first & 0x70 and not second & 0x80
            n = second & 0x7f
            if n == 126:
                n = struct.unpack('!H', client._take(2))[0]
            elif n == 127:
                n = struct.unpack('!Q', client._take(8))[0]
            payload = client._take(n)
            if first & 15 == 10:
                assert payload == b'audit'
                break
            assert first & 15 == 1
            raw_frames.append(payload)
            assert not any(word in payload.lower() for word in FORBIDDEN), payload
            json.loads(payload.decode('utf-8'))
        client.sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
        client.sock.close()
        client = None
        deadline = time.monotonic() + 1
        current = fd_count(proc)
        while baseline is not None and current is not None and current > baseline and time.monotonic() < deadline:
            time.sleep(0.01)
            current = fd_count(proc)
        if baseline is not None and current is not None:
            assert current <= baseline, 'server leaked a client file descriptor'
        assert proc.poll() is None, 'server crashed after TCP RST'
        client = WebSocket(port)
        client.send({'t': 'JOIN', 'pin': '2345', 'seat': 1})
        client.until(lambda m: m.get('t') == 'STATE')
        assert proc.poll() is None
    finally:
        if client is not None:
            client.sock.close()
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
    print('PASS: Gate 5 PvP WebSocket + Fog-of-War + TCP RST audit')


if __name__ == '__main__':
    main()
