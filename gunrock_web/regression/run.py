#!/usr/bin/env python3
"""Run local filesystem and HTTP regressions using disposable disk images."""
import http.client
from pathlib import Path
import socket
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def run(*args, **kwargs):
    return subprocess.run([str(a) for a in args], cwd=ROOT, check=True,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kwargs)


def mkfs(path, inodes=256, blocks=32):
    run(ROOT / 'mkfs', '-f', path, '-i', inodes, '-d', blocks)


def request(port, method, path, body=None):
    connection = http.client.HTTPConnection('127.0.0.1', port, timeout=10)
    try:
        connection.request(method, path, body=body)
        response = connection.getresponse()
        return response.status, response.read()
    finally:
        connection.close()


with tempfile.TemporaryDirectory(prefix='ecs150-p4-') as temp:
    temp = Path(temp)
    local = temp / 'local'
    run('c++', '-g', '-Wall', '-Werror', '-std=c++11', '-fsanitize=address,undefined',
        '-Iinclude', '-Ishared/include', 'regression/local.cpp', 'LocalFileSystem.cpp',
        'Disk.cpp', '-o', local)
    disk = temp / 'local.img'
    mkfs(disk)
    print(run(local, disk).stdout.decode(), end='')

    # Partial inode-table blocks and multi-block bitmaps must not overrun buffers.
    for count in (33, 32769):
        image = temp / f'geometry-{count}.img'
        mkfs(image, count, count)
        run(ROOT / 'ds3touch', image, 0, 'binary')
        source = temp / 'binary'
        source.write_bytes(bytes(range(256)) * 33)
        run(ROOT / 'ds3cp', image, source, 1)
        actual = run(ROOT / 'ds3cat', image, 1).stdout.split(b'\nFile data\n', 1)[1]
        assert actual == source.read_bytes()
        run(ROOT / 'ds3rm', image, 0, 'binary')
    print('Non-aligned inode tables, multi-block bitmaps, and binary CLI checks passed')

    disk = temp / 'http.img'
    mkfs(disk)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    with (temp / 'server.log').open('wb') as log:
        server = subprocess.Popen([str(ROOT / 'gunrock_web'), '-p', str(port), '-i', str(disk)],
                                  cwd=ROOT, stdout=log, stderr=log)
        try:
            for _ in range(100):
                try:
                    assert request(port, 'GET', '/ds3/') == (200, b'')
                    break
                except ConnectionRefusedError:
                    time.sleep(0.05)
            else:
                raise RuntimeError('Server did not start')

            payload = bytes(range(256)) * 40
            assert request(port, 'PUT', '/ds3/a/b/file', payload)[0] == 200
            assert request(port, 'GET', '/ds3/a/b/file') == (200, payload)
            assert request(port, 'GET', '/ds3/') == (200, b'a/\n')
            assert request(port, 'GET', '/ds3/a/b/') == (200, b'file\n')
            assert request(port, 'GET', '/ds3/a/b') == (200, b'file\n')
            assert request(port, 'PUT', '/ds3/a/b/file', b'\0short')[0] == 200
            assert request(port, 'GET', '/ds3/a/b/file') == (200, b'\0short')
            assert request(port, 'PUT', '/ds3/z', b'')[0] == 200
            assert request(port, 'GET', '/ds3/') == (200, b'a/\nz\n')

            for method, path, body, status in [
                ('PUT', '/ds3/a/b/file/child', b'x', 409),
                ('PUT', '/ds3/a', b'x', 400),
                ('PUT', '/ds3/', b'x', 400),
                ('DELETE', '/ds3/a', None, 400),
                ('DELETE', '/ds3/', None, 400),
                ('DELETE', '/ds3/missing', None, 404),
                ('GET', '/ds3/missing', None, 404),
                ('PUT', '/ds3/new/' + 'x' * 28, b'x', 400),
                ('PUT', '/ds3/new/large', b'x' * (30 * 4096 + 1), 400),
                # Intermediate directories and partial writes must all roll back.
                ('PUT', '/ds3/new/deep/large', b'x' * (30 * 4096), 507),
                ('PUT', '/ds3/a/b/file', b'x' * (30 * 4096), 507),
            ]:
                before = disk.read_bytes()
                actual = request(port, method, path, body)[0]
                assert actual == status, (method, path, actual, status)
                assert disk.read_bytes() == before, (method, path, 'changed disk on failure')
            assert request(port, 'GET', '/ds3/a/b/file') == (200, b'\0short')
            assert request(port, 'DELETE', '/ds3/a/b/file')[0] == 200
            assert request(port, 'DELETE', '/ds3/a/b')[0] == 200
            assert request(port, 'DELETE', '/ds3/a')[0] == 200
            assert request(port, 'DELETE', '/ds3/z')[0] == 200
            assert request(port, 'GET', '/ds3/') == (200, b'')
            assert request(port, 'PUT', '/ds3/persist', b'after restart')[0] == 200
        finally:
            server.terminate()
            server.wait(timeout=10)
        server = subprocess.Popen([str(ROOT / 'gunrock_web'), '-p', str(port), '-i', str(disk)],
                                  cwd=ROOT, stdout=log, stderr=log)
        try:
            for _ in range(100):
                try:
                    assert request(port, 'GET', '/ds3/persist') == (200, b'after restart')
                    break
                except ConnectionRefusedError:
                    time.sleep(0.05)
            else:
                raise RuntimeError('Server did not restart')
        finally:
            server.terminate()
            server.wait(timeout=10)
    log_text = (temp / 'server.log').read_text()
    assert 'ERROR: AddressSanitizer' not in log_text, log_text
    print('HTTP CRUD, error codes, byte-for-byte rollback, and restart persistence passed')
