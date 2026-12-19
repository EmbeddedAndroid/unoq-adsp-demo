#!/usr/bin/env python3
"""pe-sect.py get <pe> <sect> <out> | put <pe> <sect> <data> <out> | same <a> <b> <sect>
get: write a PE section's data (VirtualSize bytes). put: replace it in place
(must fit the section's SizeOfRawData; VirtualSize updated, rest
zero-padded, nothing else moved). same: every byte outside that section's
raw data and its header's VirtualSize field is identical."""
import struct, sys


def sections(d):
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    n = struct.unpack_from('<H', d, pe + 6)[0]
    off = pe + 24 + struct.unpack_from('<H', d, pe + 20)[0]
    for i in range(n):
        h = off + 40 * i
        name, vsz, va, rsz, rp = struct.unpack_from('<8sIIII', d, h)
        yield name.rstrip(b'\0').decode(), h, vsz, rsz, rp


def find(d, s):
    return next(x for x in sections(d) if x[0] == s)


cmd = sys.argv[1]
if cmd == 'get':
    d = open(sys.argv[2], 'rb').read()
    _, _, vsz, rsz, rp = find(d, sys.argv[3])
    open(sys.argv[4], 'wb').write(d[rp:rp + min(vsz, rsz)])
elif cmd == 'put':
    d = bytearray(open(sys.argv[2], 'rb').read())
    _, h, vsz, rsz, rp = find(d, sys.argv[3])
    new = open(sys.argv[4], 'rb').read()
    assert len(new) <= rsz, (len(new), rsz)
    d[rp:rp + rsz] = new + b'\0' * (rsz - len(new))
    struct.pack_into('<I', d, h + 8, len(new))
    open(sys.argv[5], 'wb').write(d)
    print(f'{sys.argv[3]}: {vsz} -> {len(new)} bytes (raw {rsz})')
elif cmd == 'same':
    a, b = open(sys.argv[2], 'rb').read(), open(sys.argv[3], 'rb').read()
    assert len(a) == len(b)
    _, h, vsz, rsz, rp = find(a, sys.argv[4])
    skip = set(range(rp, rp + rsz)) | set(range(h + 8, h + 12))
    bad = [i for i in range(len(a)) if a[i] != b[i] and i not in skip]
    assert not bad, bad[:10]
    for (n1, _, v1, r1, p1), (n2, _, v2, r2, p2) in zip(sections(a), sections(b)):
        if n1 != sys.argv[4]:
            assert a[p1:p1 + r1] == b[p2:p2 + r2] and v1 == v2
            print(f'{n1}: identical ({r1} bytes)')
