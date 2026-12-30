#!/usr/bin/env python3
"""Link N95 ecam as an XIP ROM blob and redirect the firmware ECam.dll export directory
and every XIP import thunk that targets it. CAEENGINE.DLL is XIP and calls ECam ordinals
2 and 3 through thunks bound at ROM build time, so a ROFS ecam.dll alone is never reached
by CamMojave. Original work.
"""
import json, os, struct, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..'))
HERE = os.path.dirname(os.path.abspath(__file__))
B = 0x80000000
AT = 0x80370000
GCC = os.path.join(os.path.expanduser(os.environ.get('GCC14', '~/gcc-builds/gcc-14.2.0')),
                   'bin', 'arm-none-symbianelf-')
SDK = os.path.join(os.path.expanduser(os.environ.get('S60SDK', '~/work/S60_3rd_FP1')), 'Epoc32')
LIBS = ['euser', 'ws32', 'fbscli', 'scppnwdl', 'drtaeabi', 'dfpaeabi', 'estlib']


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit('%s failed (%d):\n%s%s' % (cmd[0], r.returncode, r.stdout[-2000:], r.stderr[-2000:]))
    return r.stdout


def dso_symbols(path):
    d = open(path, 'rb').read()
    shoff, = struct.unpack_from('<I', d, 0x20)
    shentsize, shnum = struct.unpack_from('<HH', d, 0x2E)
    secs = [struct.unpack_from('<IIIIIIIIII', d, shoff + i * shentsize) for i in range(shnum)]
    out = {}
    for s in secs:
        if s[1] != 11:
            continue
        strtab = secs[s[6]]
        for off in range(s[4], s[4] + s[5], 16):
            st_name, st_value, _sz, st_info, _o, st_shndx = struct.unpack_from('<IIIBBH', d, off)
            if st_shndx == 0 or st_shndx >= len(secs):
                continue
            name = d[strtab[4] + st_name:d.index(b'\0', strtab[4] + st_name)].decode()
            tgt = secs[st_shndx]
            ordinal, = struct.unpack_from('<I', d, tgt[4] + (st_value - tgt[3]))
            out[name] = (ordinal, (st_info & 0xf) == 1)
    return out


def nm(path, *flags):
    rows = []
    for ln in run([GCC + 'nm'] + list(flags) + [path]).splitlines():
        p = ln.split()
        if len(p) == 3:
            rows.append((int(p[0], 16), p[1], p[2]))
        elif len(p) == 2:
            rows.append((None, p[0], p[1]))
    return rows


def rom_dir():
    base = os.path.join(ROOT, 'build', 'roms')
    hits = []
    if os.path.isdir(base):
        for dirpath, _dn, fn in os.walk(base):
            if 'core-flat.img' in fn and 'core.json' in fn and 'n95' in dirpath.lower():
                hits.append(dirpath)
    if not hits:
        raise SystemExit('n95ecam blob: no N95 core-flat.img under build/roms (link firmware first)')
    hits.sort(key=lambda p: (0 if '35.0.001-v05' in p else 1, p))
    return hits[0]


def module_exports(core, img):
    im = core['image']
    return list(struct.unpack_from('<%dI' % im['expcount'], img, im['expdir'] - B))


def main():
    obj = os.path.join(ROOT, 'build', 'adaptation', 'n95ecam', 'obj', 'n95ecam.o')
    if not os.path.exists(obj):
        raise SystemExit('n95ecam blob: compile n95ecam.o first')
    rd = rom_dir()
    img = open(os.path.join(rd, 'core-flat.img'), 'rb').read()
    corej = json.load(open(os.path.join(rd, 'core.json')))
    byname = {}
    for f in corej['files']:
        if f.get('image'):
            byname[f['path'].split('/')[-1].lower()] = f
    ecam = byname['ecam.dll']
    orig_ex = module_exports(ecam, img)

    libdir = os.path.join(SDK, 'release', 'armv5', 'lib')
    symtab = {}
    for lib in LIBS:
        dso = os.path.join(libdir, lib + '.dso')
        if not os.path.exists(dso):
            continue
        dll = lib + '.dll'
        for name, (o, isdata) in dso_symbols(dso).items():
            symtab.setdefault(name, (dll, o, isdata))

    undef = sorted({n for _a, t, n in nm(obj, '-u') if t in 'Uw'})
    libgcc = run([GCC + 'g++', '-march=armv5t', '-mfloat-abi=soft', '-print-libgcc-file-name']).strip()
    supcxx = os.path.normpath(os.path.join(os.path.dirname(GCC), '..', 'arm-none-symbianelf', 'lib', 'libsupc++.a'))
    have = {n for _a, t, n in nm(libgcc, '--defined-only') if t in 'TtDdRrBbWw'}
    have |= {n for _a, t, n in nm(supcxx, '--defined-only') if t in 'TtDdRrBbWw'}
    veneers, defsyms, unresolved = [], [], []

    def add_rom(n):
        dll, o, isdata = symtab[n]
        mod = byname.get(dll)
        if not mod:
            unresolved.append('%s (%s missing from ROM)' % (n, dll))
            return False
        ex = module_exports(mod, img)
        if o < 1 or o > len(ex):
            unresolved.append('%s (%s ord %d)' % (n, dll, o))
            return False
        (defsyms if isdata else veneers).append((n, ex[o - 1], dll, o))
        return True

    for n in undef:
        if n in symtab:
            add_rom(n)
        elif n not in have:
            unresolved.append(n)
    if unresolved:
        raise SystemExit('n95ecam blob: unresolved imports: %s' % unresolved[:12])

    out = os.path.join(rd, 'recovered', 'ecam')
    gen = os.path.join(out, 'gen')
    os.makedirs(gen, exist_ok=True)
    asm = os.path.join(gen, 'imports.S')
    with open(asm, 'w') as fh:
        fh.write('@ N95 ecam veneers to ROM exports\n\t.text\n\t.arm\n')
        for n, a, dll, o in veneers:
            fh.write('\t.global %s\n\t.type %s, %%function\n\t.align 2\n%s:\n\tldr\tpc, [pc, #-4]\n\t.word\t0x%08x\t@ %s ord %d\n'
                     % (n, n, n, a, dll, o))
    run([GCC + 'as', '-march=armv5t', '-o', os.path.join(gen, 'imports.o'), asm])
    lds = os.path.join(gen, 'blob.ld')
    open(lds, 'w').write('''SECTIONS
{
	. = RECOVERED_BASE;
	.text : { *(.text .text.*) *(.glue_7 .glue_7t .vfp11_veneer .v4_bx) }
	.rodata : { *(.rodata .rodata.*) }
	.ARM.extab : { *(.ARM.extab*) }
	.ARM.exidx : { *(.ARM.exidx*) }
	.data : { *(.data .data.*) }
	.bss : { *(.bss .bss.* COMMON) }
	/DISCARD/ : { *(.comment .note* .ARM.attributes) }
}
''')
    # export symbols from ecam.def
    exports = []
    for ln in open(os.path.join(HERE, 'ecam.def')):
        if '@' in ln:
            exports.append(ln.split()[0])
    belf = os.path.join(out, 'ecam.elf')
    keep = sum((['-u', s] for s in exports), [])
    # Whole libsupc++ pulls a host EH runtime (__cxa_throw, thread globals) that fights the ROM.
    # The E32 DLL imports that runtime from DRTAEABI; the blob only needs the personality routine.
    pers = os.path.join(gen, 'eh_personality.o')
    subprocess.run([GCC + 'ar', 'x', supcxx, 'eh_personality.o'], cwd=gen, check=True)
    def link_blob():
        run([GCC + 'ld', '-nostdlib', '--no-undefined', '--no-demangle', '-T', lds,
             '--defsym', 'RECOVERED_BASE=0x%x' % AT, '--gc-sections'] + keep
            + sum((['--defsym', '%s=0x%x' % (n, a)] for n, a, _d, _o in defsyms), [])
            + ['-Map', os.path.join(out, 'ecam.map'), '-o', belf, obj, os.path.join(gen, 'imports.o'),
               pers, libgcc])

    import re
    linked = False
    last = None
    for _try in range(8):
        try:
            link_blob()
            linked = True
            break
        except SystemExit as e:
            last = e
            extra = re.findall(r"undefined reference to [`']([^'`]+)[`']", str(e))
            known = {v[0] for v in veneers} | {v[0] for v in defsyms}
            added = 0
            missing = []
            for n in extra:
                if n in known:
                    continue
                if n in symtab and add_rom(n):
                    known.add(n)
                    added += 1
                else:
                    missing.append(n)
            if not added:
                raise SystemExit('n95ecam blob: link failed, still undefined: %s\n%s' % (missing[:12], e))
            with open(asm, 'w') as fh:
                fh.write('@ N95 ecam veneers to ROM exports\n\t.text\n\t.arm\n')
                for n, a, dll, o in veneers:
                    fh.write('\t.global %s\n\t.type %s, %%function\n\t.align 2\n%s:\n\tldr\tpc, [pc, #-4]\n\t.word\t0x%08x\t@ %s ord %d\n'
                             % (n, n, n, a, dll, o))
            run([GCC + 'as', '-march=armv5t', '-o', os.path.join(gen, 'imports.o'), asm])
    if not linked:
        raise last
    # writable check
    data = bss = 0
    for ln in run([GCC + 'size', '-A', belf]).splitlines():
        p = ln.split()
        if len(p) >= 2 and p[1].isdigit():
            if p[0].startswith('.data'):
                data += int(p[1])
            if p[0].startswith('.bss'):
                bss += int(p[1])
    if data or bss:
        raise SystemExit('n95ecam blob: writable data %d bss %d' % (data, bss))
    bbin = os.path.join(out, 'ecam.bin')
    run([GCC + 'objcopy', '-O', 'binary', belf, bbin])
    syms = {n: a for a, _t, n in nm(belf, '--defined-only') if a is not None}
    new = {}
    for i, s in enumerate(exports, 1):
        if s not in syms:
            raise SystemExit('n95ecam blob: export %d %s missing' % (i, s))
        new[i] = syms[s] | 1 if (syms[s] & 1) == 0 and (orig_ex[i - 1] & 1) else syms[s]
        # keep the original Thumb bit if our symbol is ARM-aligned even; GCC Thumb exports already have bit 0
        if orig_ex[i - 1] & 1:
            new[i] = syms[s] | 1
        else:
            new[i] = syms[s] & ~1

    lines = []
    expdir = ecam['image']['expdir']
    for o in range(1, 10):
        at = expdir + 4 * (o - 1)
        old = struct.unpack_from('<I', img, at - B)[0]
        if old != orig_ex[o - 1]:
            raise SystemExit('ECam export %d mismatch' % o)
        lines.append('%08x  %s  %s   # ECam.dll export %d -> n95ecam blob' % (
            at, struct.pack('<I', old).hex(), struct.pack('<I', new[o]).hex(), o))
    byaddr = {}
    for o, a in enumerate(orig_ex, 1):
        byaddr.setdefault(a, []).append(o)
    nth = 0
    for f in corej['files']:
        im = f.get('image')
        if not im or f['path'].lower().endswith('/ecam.dll'):
            continue
        code, size = im['code'], im['codesize']
        blob = img[code - B:code - B + size]
        nwords = size // 4
        if nwords < 2:
            continue
        words = struct.unpack_from('<%dI' % nwords, blob)
        for k in range(nwords - 1):
            if words[k] == 0xE51FF004 and words[k + 1] in byaddr:
                ords = byaddr[words[k + 1]]
                at = code + k * 4 + 4
                old = struct.unpack_from('<I', img, at - B)[0]
                dest = new[ords[0]]
                lines.append('%08x  %s  %s   # %s: ECam.dll ord %d -> n95ecam blob' % (
                    at, struct.pack('<I', old).hex(), struct.pack('<I', dest).hex(),
                    f['path'].split('/')[-1], ords[0]))
                nth += 1
    open(os.path.join(out, 'redirect.txt'), 'w').write(
        '# N95 ECam.dll XIP redirect to src/adaptation/n95ecam blob\n' + '\n'.join(lines) + '\n')
    open(os.path.join(out, 'blob.addr'), 'w').write('0x%x\n' % AT)
    print('n95ecam blob %d bytes at 0x%x, %d exports, %d XIP thunks -> %s'
          % (os.path.getsize(bbin), AT, len(new), nth, out))


if __name__ == '__main__':
    main()
