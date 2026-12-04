#!/usr/bin/env python3
"""Scan Stalker2-Win64-Shipping.exe for byte patterns, RVAs, hex dumps, and .rdata strings.

Standard library only. Prints RVAs as exe+0x... matching source comments and Stalker2PerfFix.log.
"""
from __future__ import annotations

import argparse
import os
import re
import struct
import sys
from pathlib import Path
from typing import Iterable

HEX_LITERAL = re.compile(r'^(?:[0-9A-Fa-f?]{2})(?:\s+(?:[0-9A-Fa-f?]{2}))*$')
STRING_RUN = re.compile(r'((?:"(?:[^"\\]|\\.)*"\s*)+)')
NAME_BEFORE = re.compile(r'(?:constexpr\s+char|const\s+char\s*\*\s*const)\s+(\w+)\s*(?:\[\])?\s*=\s*$')


class PeImage:
    """Minimal PE32+ image reader for offline pattern and string scanning."""

    def __init__(self, path: str | Path) -> None:
        self.path = Path(path)
        self.data = self.path.read_bytes()
        d = self.data
        if len(d) < 0x40 or d[:2] != b'MZ':
            raise SystemExit(f'{self.path}: not a valid MZ/PE file')
        pe = struct.unpack_from('<I', d, 0x3C)[0]
        if d[pe:pe + 4] != b'PE\0\0':
            raise SystemExit(f'{self.path}: invalid PE signature')
        nsec = struct.unpack_from('<H', d, pe + 6)[0]
        self.timestamp = struct.unpack_from('<I', d, pe + 8)[0]
        optsz = struct.unpack_from('<H', d, pe + 20)[0]
        opt = pe + 24
        self.image_base = struct.unpack_from('<Q', d, opt + 24)[0]
        self.size_of_image = struct.unpack_from('<I', d, opt + 56)[0]
        self.sections: list[tuple[str, int, int, int, int]] = []
        for i in range(nsec):
            o = opt + optsz + i * 40
            name = d[o:o + 8].rstrip(b'\0').decode(errors='replace')
            vsize, va, rsize, raw = struct.unpack_from('<IIII', d, o + 8)
            self.sections.append((name, va, vsize, raw, rsize))

    def section_bytes(self, name: str) -> tuple[int | None, bytes]:
        for sec_name, va, vsize, raw, rsize in self.sections:
            if sec_name == name:
                span = min(vsize, rsize) if vsize else rsize
                return va, self.data[raw:raw + span]
        return None, b''

    def rva_to_offset(self, rva: int) -> int | None:
        for _, va, vsize, raw, rsize in self.sections:
            span = max(vsize, rsize)
            if va <= rva < va + span:
                off = rva - va + raw
                return off if off < len(self.data) else None
        return None


def pattern_to_regex(pattern: str) -> re.Pattern[bytes]:
    tokens = pattern.split()
    if not tokens:
        raise SystemExit('Empty pattern')
    parts: list[bytes] = []
    for tok in tokens:
        if tok in ('??', '?'):
            parts.append(b'.')
        else:
            parts.append(re.escape(bytes([int(tok, 16)])))
    return re.compile(b''.join(parts), re.DOTALL)


def search_section(img: PeImage, section: str, pattern: str, limit: int = 32) -> list[int]:
    va, blob = img.section_bytes(section)
    if va is None or not blob:
        return []
    rx = pattern_to_regex(pattern)
    hits: list[int] = []
    for m in rx.finditer(blob):
        hits.append(va + m.start())
        if len(hits) >= limit:
            break
    return hits


def iter_source_patterns(src_dir: Path) -> Iterable[tuple[str, int, str, str]]:
    if not src_dir.exists():
        return
    for path in sorted(src_dir.rglob('*')):
        if path.suffix not in ('.cpp', '.h'):
            continue
        rel = path.relative_to(src_dir)
        if 'lab' in rel.parts:
            continue
        text = path.read_text(encoding='utf-8-sig')
        for m in STRING_RUN.finditer(text):
            parts = re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1))
            joined = ' '.join(''.join(parts).split())
            if not HEX_LITERAL.match(joined) or len(joined.split()) < 4:
                continue
            line = text.count('\n', 0, m.start()) + 1
            before = text[max(0, m.start() - 120):m.start()]
            nm = NAME_BEFORE.search(before)
            yield rel.as_posix(), line, (nm.group(1) if nm else ''), joined


def find_steam_exe() -> Path | None:
    env_dir = os.environ.get('S2PF_GAME_DIR')
    candidates: list[Path] = []
    if env_dir:
        candidates.append(Path(env_dir))
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam') as k:
            steam = winreg.QueryValueEx(k, 'SteamPath')[0]
        libs = [Path(steam)]
        vdf = Path(steam) / 'steamapps' / 'libraryfolders.vdf'
        if vdf.exists():
            txt = vdf.read_text(encoding='utf-8', errors='replace')
            for m in re.finditer(r'"path"\s+"([^"]+)"', txt):
                libs.append(Path(m.group(1).replace('\\\\', '\\')))
        for lib in libs:
            candidates.append(lib / 'steamapps' / 'common' / 'S.T.A.L.K.E.R. 2 Heart of Chornobyl')
    except OSError:
        pass

    for root in candidates:
        exe = root / 'Stalker2' / 'Binaries' / 'Win64' / 'Stalker2-Win64-Shipping.exe'
        if exe.exists():
            return exe
    return None


def main() -> int:
    repo_root = Path(__file__).resolve().parent.parent
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('exe', nargs='?', help='Path to Stalker2-Win64-Shipping.exe')
    ap.add_argument('--src', default=str(repo_root / 'src' / 'Stalker2PerfFix' / 'src'))
    ap.add_argument('--baseline', default=str(repo_root / 'tools' / 'pattern-baseline.tsv'))
    ap.add_argument('--save', metavar='TSV', help='Save current pattern match counts to TSV')
    ap.add_argument('--find', metavar='HEX', help='Search .text for one hex pattern (with ?? wildcards)')
    ap.add_argument('--section', default='.text', help='Target section for --find (default: .text)')
    ap.add_argument('--dump', metavar='RVA', help='Hex dump bytes at RVA (e.g. 0x1000)')
    ap.add_argument('--len', type=int, default=64, help='Byte length for --dump')
    ap.add_argument('--strings', metavar='TEXT', help='Search .rdata for ASCII and UTF-16LE substring')
    ap.add_argument('--limit', type=int, default=20, help='Max hits for --find / --strings')
    args = ap.parse_args()

    exe_path = Path(args.exe) if args.exe else find_steam_exe()
    if not exe_path or not exe_path.exists():
        raise SystemExit('Could not locate Stalker2-Win64-Shipping.exe; pass path explicitly or set S2PF_GAME_DIR')

    img = PeImage(exe_path)
    print(f'Image: {img.path} (TimeDateStamp=0x{img.timestamp:08X}, SizeOfImage=0x{img.size_of_image:X})')

    if args.dump:
        rva = int(args.dump, 16) if args.dump.lower().startswith('0x') else int(args.dump)
        off = img.rva_to_offset(rva)
        if off is None:
            raise SystemExit(f'RVA 0x{rva:X} not mapped in file')
        chunk = img.data[off:off + args.len]
        for i in range(0, len(chunk), 16):
            row = chunk[i:i + 16]
            hex_col = ' '.join(f'{b:02X}' for b in row)
            asc_col = ''.join(chr(b) if 32 <= b < 127 else '.' for b in row)
            print(f'exe+0x{rva + i:07X}: {hex_col:<47}  {asc_col}')
        return 0

    if args.find:
        hits = search_section(img, args.section, args.find, limit=args.limit)
        print(f'Found {len(hits)} hit(s) in {args.section}:')
        for rva in hits:
            print(f'  exe+0x{rva:07X} (VA=0x{img.image_base + rva:X})')
        return 0

    if args.strings:
        va, blob = img.section_bytes('.rdata')
        if va is None:
            raise SystemExit('.rdata section missing')
        shown = 0
        for label, needle in (('ascii', args.strings.encode('utf-8')), ('utf16', args.strings.encode('utf-16le'))):
            start = 0
            while shown < args.limit:
                idx = blob.find(needle, start)
                if idx < 0:
                    break
                rva = va + idx
                print(f'[{label}] exe+0x{rva:07X} (VA=0x{img.image_base + rva:X})')
                shown += 1
                start = idx + len(needle)
        print(f'Shown {shown} hit(s) in .rdata (limit={args.limit})')
        return 0

    patterns = list(iter_source_patterns(Path(args.src)))
    if not patterns:
        print(f'No byte patterns found under {args.src} (Stage 0 baseline).')
        if args.save:
            Path(args.save).write_text('# fname\tline\tname\tcount\tpattern\n', encoding='utf-8')
            print(f'Saved empty baseline to {args.save}')
        return 0

    baseline: dict[tuple[str, str], int] = {}
    base_path = Path(args.baseline)
    if base_path.exists():
        for line in base_path.read_text(encoding='utf-8').splitlines():
            if not line or line.startswith('#'):
                continue
            cols = line.split('\t')
            if len(cols) >= 5:
                baseline[(cols[0], cols[4])] = int(cols[3])

    rows: list[str] = ['# fname\tline\tname\tcount\tpattern']
    changed = 0
    for fname, line_no, sym, pat in patterns:
        hits = search_section(img, '.text', pat, limit=64)
        cnt = len(hits)
        rows.append(f'{fname}\t{line_no}\t{sym}\t{cnt}\t{pat}')
        prev = baseline.get((fname, pat))
        flag = ''
        if prev is not None and prev != cnt:
            flag = f'  CHANGED ({prev} -> {cnt})'
            changed += 1
        rva_note = f' @ exe+0x{hits[0]:X}' if cnt == 1 else ''
        print(f'{cnt:3d}  {fname}:{line_no} {sym}{rva_note}{flag}')

    if args.save:
        Path(args.save).write_text('\n'.join(rows) + '\n', encoding='utf-8')
        print(f'Saved {len(patterns)} pattern(s) to {args.save}')
    elif base_path.exists():
        print(f'Done: {len(patterns)} pattern(s), {changed} changed vs baseline.')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
