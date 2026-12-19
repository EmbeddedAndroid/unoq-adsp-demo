#!/usr/bin/env python3
"""mkmbn.py OUT.mbn FP ELF [ELF...]: pack the PT_LOAD segments of one or
more Hexagon ELF32 images into one PIL image (.mbn) for Linux remoteproc
(qcom_mdt_loader) and the OP-TEE qcom PAS.

Layout: ELF header, program headers, then the hash segment, then the
segments. phdr 0 is the PT_NULL ELF-header segment (MI_PBT type 7),
phdr 1 the PT_NULL hash segment (type 2): an MBN v6 header (no signature,
no certificate chain) followed by one SHA-384 per phdr (header segment:
ELF header + phdrs, hash segment: zeros, loads: file bytes). Not
relocatable: Linux loads the lowest segment at the carveout base and the
PAS starts the core there, so the first ELF must be linked there.
The entry is the lowest segment address. FP is written to a .fp file
next to OUT and must appear inside every input image."""
import hashlib, struct, sys
from elftools.elf.elffile import ELFFile

out, fp, elfs = sys.argv[1], sys.argv[2].encode(), sys.argv[3:]
segs, machine, eflags, seen_fp = [], None, None, False
for path in elfs:
    raw = open(path, 'rb').read()
    assert fp in raw, f'fingerprint {fp.decode()} missing from {path}: stale input'
    seen_fp = True
    e = ELFFile(open(path, 'rb'))
    assert e.elfclass == 32 and e['e_machine'] == 'EM_QDSP6', path
    if machine is None:
        machine, eflags = e.header['e_machine'], e.header['e_flags']
    for p in e.iter_segments():
        if p['p_type'] != 'PT_LOAD' or p['p_memsz'] == 0:
            continue
        segs.append(dict(paddr=p['p_paddr'], vaddr=p['p_vaddr'], data=p.data(),
                         memsz=p['p_memsz'], flags=p['p_flags'] & 7, align=p['p_align'],
                         src=path))
assert seen_fp, 'fingerprint not found in any input image'
segs.sort(key=lambda s: s['paddr'])
for a, b in zip(segs, segs[1:]):
    assert a['paddr'] + a['memsz'] <= b['paddr'], f"overlap {a['paddr']:#x} {b['paddr']:#x}"
base = segs[0]['paddr']
nph = 2 + len(segs)
ehsz, phsz = 52, 32
hdr_len = ehsz + nph * phsz
HL = 48
hash_len = HL + nph * HL
hash_off = (hdr_len + 0xfff) & ~0xfff
off = (hash_off + hash_len + 0xfff) & ~0xfff
for s in segs:
    s['off'] = off
    off = (off + len(s['data']) + 0xfff) & ~0xfff

def ehdr():
    ident = b'\x7fELF' + bytes([1, 1, 1, 0]) + bytes(8)
    return ident + struct.pack('<HHIIIIIHHHHHH', 2, 164, 1, base, ehsz, 0, eflags,
                               ehsz, phsz, nph, 40, 0, 0)

def phdrs():
    ph = struct.pack('<IIIIIIII', 0, 0, 0, 0, hdr_len, 0, 0x07000000, 0)
    ph += struct.pack('<IIIIIIII', 0, hash_off, 0, 0, hash_len, 0x1000, 0x02200000, 0x1000)
    for s in segs:
        ph += struct.pack('<IIIIIIII', 1, s['off'], s['vaddr'], s['paddr'], len(s['data']),
                          s['memsz'], s['flags'], max(s['align'], 4))
    return ph

head = ehdr() + phdrs()
assert len(head) == hdr_len
hashes = hashlib.sha384(head).digest() + bytes(HL)
for s in segs:
    hashes += hashlib.sha384(s['data']).digest()
mbnhdr = struct.pack('<12I', 0, 6, 0, 0, len(hashes), len(hashes), 0, 0, 0, 0, 0, 0)
img = bytearray(off)
img[0:hdr_len] = head
img[hash_off:hash_off + hash_len] = mbnhdr + hashes
for s in segs:
    img[s['off']:s['off'] + len(s['data'])] = s['data']
open(out, 'wb').write(img)
open(out + '.fp', 'w').write(fp.decode() + '\n')
print(f'{out}: {len(img)} bytes, base {base:#x}, {len(segs)} loads')
for s in segs:
    print(f"  paddr {s['paddr']:#010x} filesz {len(s['data']):#x} memsz {s['memsz']:#x} flags {s['flags']} {s['src'].rsplit('/', 1)[-1]}")
