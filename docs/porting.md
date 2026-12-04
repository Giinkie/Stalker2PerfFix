# Porting & Fix Development Guide

Workflow for profiling *S.T.A.L.K.E.R. 2: Heart of Chornobyl*, finding/porting UE 5.1.1 byte patterns, and verifying fixes.

Baseline Steam build: `TimeDateStamp 0x2B1AEEBF`, `SizeOfImage 0xB954000` (`Stalker2-Win64-Shipping.exe`).

## 1. Check What Moved After a Game Update
```powershell
python tools\find_patterns.py
```
- `1 -> 1`: pattern is unique and unchanged.
- `1 -> 0`: function/layout changed — shorten pattern or locate via strings/xrefs.
- `1 -> 2+`: pattern is no longer unique — extend surrounding context bytes.

Run the offline self-test against the target binary:
```powershell
powershell -ExecutionPolicy Bypass -File src\Stalker2PerfFix\build.ps1 -SelfTest
```

## 2. Finding & Porting Engine Targets
1. **Profile first (never guess):** capture CPU sampling traces (Windows Performance Recorder / Superluminal) in heavy hubs (e.g. Zalissya, Rostok) and traversal hitches.
2. **Anchor via strings / CVars / imports:**
   ```powershell
   python tools\find_patterns.py --strings "r.D3D12" --limit 20
   python tools\find_patterns.py --find "48 89 5C 24 ?? 57 48 83 EC ??"
   python tools\find_patterns.py --dump 0x123456 --len 128
   ```
3. **Disassemble around candidate RVAs** (`ImageBase = 0x140000000`):
   ```bat
   dumpbin /nologo /disasm /range:0x140123400,0x140123600 Stalker2-Win64-Shipping.exe
   ```
   Or inspect decompilation/xrefs in Ghidra.
4. **Document every pattern** in the fix's `.cpp` file with the exact expected x64 disassembly and `exe+0x...` RVA comments. Keep literal bytes for instructions the patch relies on; wildcard volatile displacements and stack offsets (`??`).

## 3. Verification Gates (Required per Fix)
1. **Offline Self-Test:** `build.ps1 -SelfTest` passes 100% (`exit 0`), including unit/fake-object tests for the new fix.
2. **Coexistence Smoke Check:** launch with OptiScaler (`dxgi.dll`), S2AE (`winmm.dll`), and UE4SS (`dwmapi.dll`) and verify `Stalker2PerfFix.log` shows clean initialization with no errors.
3. **A/B Benchmark:** compare Stock vs Fix using `presentmon` + deterministic UE4SS Lua camera/traversal benchmark (>= 3 runs each: avg FPS, 1%/0.1% low, frames >33 ms and >50 ms).
4. **Visual/Behavioral Parity:** verify screenshots and gameplay behavior match vanilla.
