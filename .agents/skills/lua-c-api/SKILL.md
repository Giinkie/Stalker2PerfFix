---
name: lua-c-api
description: >-
  Use when writing, debugging, or reviewing Lua 5.4 C API bindings, C++/Lua FFI boundaries,
  userdata lifetimes, or UE4SS Lua/C++ interop for S.T.A.L.K.E.R. 2 modding and automated benchmarking.
---

# Lua C API & UE4SS Interop

Guidelines for safe, leak-free Lua C API integration and UE4SS Lua/C++ modding on Windows x64.

## 1. Stack Discipline
- Maintain a **net-zero stack delta** (or documented return count) across every helper function.
- Assert `lua_gettop(L)` before and after blocks in debug builds; use `lua_checkstack(L, n)` before pushing dynamic numbers of items (Lua guarantees only `LUA_MINSTACK` = 20 slots by default).
- Never use negative stack indices after operations that push/pop unless recalculated or converted with `lua_absindex(L, idx)`.

## 2. Error Handling & C++ Exception Boundaries
- **Never let a C++ exception unwind across a Lua C API frame** (Lua compiled as C uses `setjmp`/`longjmp`, skipping C++ destructors and corrupting state; even when compiled as C++, mixing boundaries across DLLs/ABIs is unsafe).
- Wrap C++ bodies called from Lua in `try { ... } catch (const std::exception& e) { lua_pushstring(L, e.what()); }` and invoke `lua_error(L)` **outside** any live RAII scope (so all C++ destructors run before `longjmp`).
- From C++ calling Lua, always use `lua_pcall(L, nargs, nresults, msgh)` (or `lua_resume`), never unprotected `lua_call`, and pop the error object from the stack on failure.

## 3. Userdata, Lifetimes & Registry References
- Allocate C++ objects in full userdata via `lua_newuserdatauv` + placement `new`, attach a named metatable via `luaL_newmetatable`, and always define `__gc` to invoke the C++ destructor (`~T()`) without freeing Lua's block.
- Validate types with `luaL_checkudata(L, 1, "TypeName")`; guard against use-after-close by storing a validity flag or `std::weak_ptr` inside the userdata.
- Keep long-lived Lua callbacks/tables in `LUA_REGISTRYINDEX` with `luaL_ref` and release them deterministically with `luaL_unref` in shutdown/destructor paths to prevent registry leaks.
- Never store raw `lua_State*` from a coroutine without pinning the coroutine thread in the registry; main-thread `lua_State*` outlives coroutines.

## 4. UE4SS Lua & Native DLL Boundary (S.T.A.L.K.E.R. 2 Benchmarking)
- UE4SS executes Lua mods on the game thread or async hooks depending on the callback (`RegisterHook`, `LoopAsync`, `ExecuteInGameThread`). Do **not** touch UObjects or Unreal containers from off-thread callbacks—marshal via `ExecuteInGameThread`.
- When coordinating between a native C++ DLL (`version.dll` / `Stalker2PerfFix.dll`) and UE4SS benchmark Lua scripts (`Bench.lua`), prefer simple, lock-free file/IPC/exported-C-ABI or console-variable boundaries over hooking UE4SS's internal `lua_State*` directly (avoids Lua version/allocator/CRT mismatches across DLLs).
- Keep benchmark Lua scripts deterministic: disable async input races, use explicit tick/state-machine phases (`WAIT_LOAD` -> `WARMUP` -> `MEASURE` -> `EXIT`), and flush telemetry logs before terminating the game process.
