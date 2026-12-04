#!/usr/bin/env python3
"""Analyze Windows Performance Recorder (WPR) .etl CPU traces for Stalker2-Win64-Shipping.exe.

Uses advapi32 OpenTraceW/ProcessTrace + PE .pdata function boundaries + System32 export tables.
Standard library only.
"""
from __future__ import annotations

import argparse
import bisect
import ctypes
import struct
import uuid
from collections import Counter, defaultdict
from ctypes import wintypes
from pathlib import Path

from find_patterns import PeImage, find_steam_exe

PERFINFO_GUID = uuid.UUID('ce1dbfb4-137e-4da6-87b0-3f59aa102cbc').bytes_le
IMAGELOAD_GUID = uuid.UUID('2cb15d1d-5fc1-11d2-abe1-00a0c911f518').bytes_le
THREAD_GUID = uuid.UUID('3d6fa8d1-fe05-11d0-9dda-00c04fd7ba7c').bytes_le
STACKWALK_GUID = uuid.UUID('def2fe46-7bd6-4b80-bd94-f57fe20d0ce3').bytes_le


class EVENT_HEADER(ctypes.Structure):
    _fields_ = [
        ('Size', wintypes.USHORT),
        ('HeaderType', wintypes.USHORT),
        ('Flags', wintypes.USHORT),
        ('EventProperty', wintypes.USHORT),
        ('ThreadId', wintypes.ULONG),
        ('ProcessId', wintypes.ULONG),
        ('TimeStamp', ctypes.c_int64),
        ('ProviderId', ctypes.c_ubyte * 16),
        ('Id', wintypes.USHORT),
        ('Version', ctypes.c_ubyte),
        ('Channel', ctypes.c_ubyte),
        ('Level', ctypes.c_ubyte),
        ('Opcode', ctypes.c_ubyte),
        ('Task', wintypes.USHORT),
        ('Keyword', ctypes.c_uint64),
        ('KernelTime', wintypes.ULONG),
        ('UserTime', wintypes.ULONG),
        ('ActivityId', ctypes.c_ubyte * 16),
    ]


class ETW_BUFFER_CONTEXT(ctypes.Structure):
    _fields_ = [
        ('ProcessorNumber', wintypes.USHORT),
        ('Alignment', wintypes.USHORT),
    ]


class EVENT_RECORD(ctypes.Structure):
    _fields_ = [
        ('EventHeader', EVENT_HEADER),
        ('BufferContext', ETW_BUFFER_CONTEXT),
        ('ExtendedDataCount', wintypes.USHORT),
        ('UserDataLength', wintypes.USHORT),
        ('ExtendedData', ctypes.c_void_p),
        ('UserData', ctypes.c_void_p),
        ('UserContext', ctypes.c_void_p),
    ]


EVENT_CALLBACK = ctypes.WINFUNCTYPE(None, ctypes.POINTER(EVENT_RECORD))


def load_pdata(img: PeImage) -> tuple[list[int], list[int]]:
    va, blob = img.section_bytes('.pdata')
    if va is None or not blob:
        return [], []
    begins: list[int] = []
    ends: list[int] = []
    for off in range(0, len(blob) - 11, 12):
        b, e, _ = struct.unpack_from('<III', blob, off)
        if b == 0 and e == 0:
            continue
        begins.append(b)
        ends.append(e)
    pairs = sorted(zip(begins, ends))
    return [p[0] for p in pairs], [p[1] for p in pairs]


def resolve_pdata(rva: int, begins: list[int], ends: list[int]) -> int:
    idx = bisect.bisect_right(begins, rva) - 1
    if idx >= 0 and begins[idx] <= rva < ends[idx]:
        return begins[idx]
    return rva & ~0x3F


def load_dll_exports(dll_path: Path) -> tuple[list[int], list[str]]:
    if not dll_path.exists():
        return [], []
    try:
        pe_img = PeImage(dll_path)
    except SystemExit:
        return [], []
    d = pe_img.data
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    exp_rva = struct.unpack_from('<I', d, pe + 24 + 112)[0]
    if exp_rva == 0:
        return [], []
    exp_off = pe_img.rva_to_offset(exp_rva)
    if exp_off is None:
        return [], []
    nnames = struct.unpack_from('<I', d, exp_off + 24)[0]
    f_rva, nm_rva, ord_rva = struct.unpack_from('<III', d, exp_off + 28)
    f_off = pe_img.rva_to_offset(f_rva)
    nm_off = pe_img.rva_to_offset(nm_rva)
    ord_off = pe_img.rva_to_offset(ord_rva)
    if f_off is None or nm_off is None or ord_off is None:
        return [], []
    items: list[tuple[int, str]] = []
    for i in range(nnames):
        nr = struct.unpack_from('<I', d, nm_off + i * 4)[0]
        ord_idx = struct.unpack_from('<H', d, ord_off + i * 2)[0]
        fr = struct.unpack_from('<I', d, f_off + ord_idx * 4)[0]
        no = pe_img.rva_to_offset(nr)
        if no is None:
            continue
        end = d.find(b'\0', no)
        items.append((fr, d[no:end].decode(errors='replace')))
    items.sort()
    return [x[0] for x in items], [x[1] for x in items]


def run_trace(etl_path: Path, callback_fn) -> int:
    advapi = ctypes.WinDLL('advapi32')
    advapi.OpenTraceW.argtypes = [ctypes.c_void_p]
    advapi.OpenTraceW.restype = ctypes.c_uint64
    advapi.ProcessTrace.argtypes = [ctypes.POINTER(ctypes.c_uint64), wintypes.ULONG, ctypes.c_void_p, ctypes.c_void_p]
    advapi.ProcessTrace.restype = wintypes.ULONG
    advapi.CloseTrace.argtypes = [ctypes.c_uint64]

    cb = EVENT_CALLBACK(callback_fn)
    path_buf = ctypes.create_unicode_buffer(str(etl_path))
    raw = ctypes.create_string_buffer(0x200)
    struct.pack_into('<Q', raw, 0x00, ctypes.addressof(path_buf))
    struct.pack_into('<I', raw, 0x1C, 0x10001000)  # PROCESS_TRACE_MODE_EVENT_RECORD | RAW_TIMESTAMP
    struct.pack_into('<Q', raw, 0x1A8, ctypes.cast(cb, ctypes.c_void_p).value)

    handle = advapi.OpenTraceW(ctypes.addressof(raw))
    if handle == 0xFFFFFFFFFFFFFFFF:
        raise SystemExit(f'OpenTraceW failed for {etl_path}')
    try:
        arr = (ctypes.c_uint64 * 1)(handle)
        return int(advapi.ProcessTrace(arr, 1, None, None))
    finally:
        advapi.CloseTrace(handle)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('etl', type=Path, help='Path to .etl trace file')
    ap.add_argument('--exe', type=Path, help='Path to Stalker2-Win64-Shipping.exe')
    ap.add_argument('--thread', help='Case-insensitive filter to inspect specific thread name(s)')
    ap.add_argument('--top', type=int, default=12, help='Top items per section')
    ap.add_argument('--no-stacks', action='store_true', help='Skip StackWalk aggregation')
    args = ap.parse_args()

    exe_path = args.exe or find_steam_exe()
    if not exe_path or not exe_path.exists():
        raise SystemExit('Could not locate Stalker2-Win64-Shipping.exe')

    img = PeImage(exe_path)
    p_begins, p_ends = load_pdata(img)

    sys32 = Path(r'C:\Windows\System32')
    export_tables: dict[str, tuple[list[int], list[str]]] = {}
    for dll in ('ntdll.dll', 'kernel32.dll', 'KernelBase.dll', 'D3D12Core.dll', 'dxgi.dll'):
        export_tables[dll.lower()] = load_dll_exports(sys32 / dll)

    # Pass 1: discover Stalker2 PID, module layout, thread PIDs and thread names
    s2_pids: set[int] = set()
    mods_by_pid: dict[int, list[tuple[int, int, str]]] = defaultdict(list)
    tid_to_pid: dict[int, int] = {}
    thread_names: dict[int, str] = {}

    def pass1(rec_ptr) -> None:
        rec = rec_ptr.contents
        hdr = rec.EventHeader
        prov = bytes(hdr.ProviderId)
        op = hdr.Opcode
        ulen = rec.UserDataLength
        if not rec.UserData or ulen < 8:
            return
        if prov == THREAD_GUID:
            buf = ctypes.string_at(rec.UserData, ulen)
            if op in (1, 3) and ulen >= 8:
                pid, tid = struct.unpack_from('<II', buf, 0)
                tid_to_pid[tid] = pid
                if ulen >= 74 and tid not in thread_names:
                    nm = buf[72:].decode('utf-16le', errors='ignore').split('\x00')[0]
                    if nm and nm.isprintable():
                        thread_names[tid] = nm
            elif op == 72 and ulen >= 10:
                pid, tid = struct.unpack_from('<II', buf, 0)
                tid_to_pid[tid] = pid
                nm = buf[8:].decode('utf-16le', errors='ignore').split('\x00')[0]
                if nm:
                    thread_names[tid] = nm
        elif prov == IMAGELOAD_GUID and op in (1, 3, 4, 10) and ulen > 40:
            buf = ctypes.string_at(rec.UserData, ulen)
            base, size, pid = struct.unpack_from('<QQI', buf, 0)
            txt = buf[32:].decode('utf-16le', errors='ignore')
            parts = [x for x in txt.split('\x00') if '\\' in x or '.dll' in x.lower() or '.exe' in x.lower()]
            nm = parts[0].split('\\')[-1] if parts else f'mod_{hex(base)}'
            mods_by_pid[pid].append((base, base + size, nm))
            if nm.lower() == 'stalker2-win64-shipping.exe':
                s2_pids.add(pid)

    run_trace(args.etl, pass1)
    if not s2_pids:
        raise SystemExit(f'Stalker2-Win64-Shipping.exe not found in {args.etl}')

    target_pid = sorted(s2_pids)[0]
    mod_list = sorted(set(mods_by_pid[target_pid]))
    mod_begins = [m[0] for m in mod_list]
    s2_base, s2_end = next((b, e) for b, e, nm in mod_list if nm.lower() == 'stalker2-win64-shipping.exe')

    def resolve_ip(ip: int) -> tuple[str, str]:
        if s2_base <= ip < s2_end:
            fn = resolve_pdata(ip - s2_base, p_begins, p_ends)
            return 'Stalker2-Win64-Shipping.exe', f'exe+0x{fn:07X}'
        if ip >= 0xFFFF800000000000:
            return '[kernel]', '[kernel]'
        idx = bisect.bisect_right(mod_begins, ip) - 1
        if idx >= 0 and mod_begins[idx] <= ip < mod_list[idx][1]:
            base, _, nm = mod_list[idx]
            rva = ip - base
            tbl = export_tables.get(nm.lower())
            if tbl and tbl[0]:
                ei = bisect.bisect_right(tbl[0], rva) - 1
                if ei >= 0:
                    return nm, f'{nm}!{tbl[1][ei]}+0x{rva - tbl[0][ei]:X}'
            return nm, f'{nm}+0x{rva:X}'
        return '[unknown]', '[unknown]'

    # Pass 2: sample + matched StackWalk aggregation
    total_samples = 0
    matched_stacks = 0
    self_mod = Counter()
    self_tid = Counter()
    tid_mod: dict[int, Counter[str]] = defaultdict(Counter)
    tid_self_fn: dict[int, Counter[str]] = defaultdict(Counter)
    tid_incl_fn: dict[int, Counter[str]] = defaultdict(Counter)
    tid_sys_leaf: dict[int, Counter[str]] = defaultdict(Counter)
    tid_sys_caller: dict[int, Counter[str]] = defaultdict(Counter)
    last_sample_ts: dict[int, int] = {}

    def pass2(rec_ptr) -> None:
        nonlocal total_samples, matched_stacks
        rec = rec_ptr.contents
        hdr = rec.EventHeader
        prov = bytes(hdr.ProviderId)
        op = hdr.Opcode
        ulen = rec.UserDataLength
        if not rec.UserData or ulen < 12:
            return

        if prov == PERFINFO_GUID and op == 46:
            ip, tid = struct.unpack_from('<QI', ctypes.string_at(rec.UserData, 12), 0)
            pid = hdr.ProcessId if hdr.ProcessId not in (0, 0xFFFFFFFF) else tid_to_pid.get(tid, 0)
            if pid != target_pid:
                return
            total_samples += 1
            last_sample_ts[tid] = hdr.TimeStamp
            mod, sym = resolve_ip(ip)
            self_mod[mod] += 1
            self_tid[tid] += 1
            tid_mod[tid][mod] += 1
            if mod == 'Stalker2-Win64-Shipping.exe':
                tid_self_fn[tid][sym] += 1
            elif mod in ('ntdll.dll', 'D3D12Core.dll', 'amdxc64.dll'):
                tid_sys_leaf[tid][sym] += 1

        elif not args.no_stacks and prov == STACKWALK_GUID and op == 32 and ulen >= 24:
            buf = ctypes.string_at(rec.UserData, ulen)
            ev_ts, pid, tid = struct.unpack_from('<QII', buf, 0)
            if pid != target_pid or last_sample_ts.get(tid) != ev_ts:
                return
            matched_stacks += 1
            nframes = (ulen - 16) // 8
            ips = struct.unpack_from(f'<{nframes}Q', buf, 16)
            seen_exe: set[str] = set()
            first_exe_after_sys = None
            leaf_mod, _ = resolve_ip(ips[0]) if ips else ('', '')
            in_sys_or_kernel = leaf_mod in ('ntdll.dll', '[kernel]', 'D3D12Core.dll', 'amdxc64.dll', 'KernelBase.dll', 'kernel32.dll')
            for ip in ips:
                mod, sym = resolve_ip(ip)
                if mod == 'Stalker2-Win64-Shipping.exe':
                    seen_exe.add(sym)
                    if in_sys_or_kernel and first_exe_after_sys is None:
                        first_exe_after_sys = sym
            for sym in seen_exe:
                tid_incl_fn[tid][sym] += 1
            if first_exe_after_sys:
                tid_sys_caller[tid][f'{leaf_mod} <- {first_exe_after_sys}'] += 1

    run_trace(args.etl, pass2)

    print(f'=== ETL: {args.etl.name} (PID={target_pid}, samples={total_samples}, matched_stacks={matched_stacks}) ===')
    print('\n--- Top Modules (Self) ---')
    for nm, cnt in self_mod.most_common(args.top):
        print(f'  {cnt:6d} ({cnt*100.0/max(total_samples,1):5.2f}%)  {nm}')

    print('\n--- Top Threads (Self) ---')
    for tid, cnt in self_tid.most_common(15):
        tname = thread_names.get(tid, '<unnamed>')
        print(f'  TID {tid:6d} ({cnt*100.0/max(total_samples,1):5.2f}%): {cnt:6d}  {tname}')

    # Deep dive on key engine threads (or --thread filter)
    focus_tids: list[int] = []
    if args.thread:
        needle = args.thread.lower()
        focus_tids = [tid for tid, _ in self_tid.most_common() if needle in thread_names.get(tid, '').lower()][:6]
    else:
        wanted = ('GameThread', 'RenderThread 0', 'RHIThread')
        for w in wanted:
            for tid, _ in self_tid.most_common():
                if thread_names.get(tid) == w:
                    focus_tids.append(tid)
                    break

    for tid in focus_tids:
        tot = self_tid[tid]
        tname = thread_names.get(tid, f'TID {tid}')
        print(f'\n=== THREAD DEEP DIVE: {tname} (TID {tid}, {tot} samples = {tot*100.0/max(total_samples,1):.2f}% of proc) ===')
        mods_str = ', '.join(f'{m}={c*100.0/tot:.1f}%' for m, c in tid_mod[tid].most_common(6))
        print(f'  Modules: {mods_str}')
        print(f'  Top Self .exe functions:')
        for sym, c in tid_self_fn[tid].most_common(args.top):
            print(f'    {c:5d} ({c*100.0/tot:5.1f}%)  {sym}')
        if tid_incl_fn[tid]:
            print(f'  Top Inclusive .exe functions (StackWalk):')
            for sym, c in tid_incl_fn[tid].most_common(args.top):
                print(f'    {c:5d} ({c*100.0/tot:5.1f}%)  {sym}')
        if tid_sys_leaf[tid]:
            print(f'  Top System/Driver Leaves:')
            for sym, c in tid_sys_leaf[tid].most_common(6):
                print(f'    {c:5d} ({c*100.0/tot:5.1f}%)  {sym}')
        if tid_sys_caller[tid]:
            print(f'  Top .exe Callers into Kernel/System/Driver:')
            for sym, c in tid_sys_caller[tid].most_common(8):
                print(f'    {c:5d} ({c*100.0/tot:5.1f}%)  {sym}')

    return 0


if __name__ == '__main__':
    raise SystemExit(main())
