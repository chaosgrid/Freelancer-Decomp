# luaprofile.dll

`luaprofile.dll` is a DACOM plugin with an embedded Lua 3.2. It registers a single component, `"ILua"`. In the original it takes no part in the game: it is not in `[Libraries]`, no module of the original creates `"ILua"`, and INI loading goes through the built-in parser of dacom.

This page helps to tell this module apart from `IProfileParser` and from the Lua in Thorn. The port is `src/luaprofile/` (with a separate private Lua VM in `src/luaprofile/lua32/`). The public ABI is `src/include/luaprofile.h` (`IProfileParser`, `ILua`, `FLuaTaggedValue`, `FSectionEnumCallback`, `AcquireProfileParser()`). Addresses in the original are in the comments at the functions in `src/luaprofile/luaprofile.cpp`.

## Role and boundaries

- `DllMain` registers the `"ILua"` factory (priority `0x40000000`) and nothing else. There are no PE exports. The string `"ILua"` exists only in `luaprofile.dll` itself (across all PE files and INI files of the original). Nobody calls `CreateInstance("ILua")`. The port's `bin/DACOM.INI` does not load the library either.
- `IProfileParser` is provided by the built-in parser of dacom (`ProfileParser2`, aggregated into `COManager`), see [dacom.md](dacom.md). `CreateInstance` selects a factory by the CRC of the name, so `"ILua"` is reachable only under its own name. The factories `"ProfileParser"` and `"ProfileParser2"` (priority `0x80000000`) are separate dacom components.
- This VM is not Thorn. `src/Thorn/lua32/` is a different copy of Lua 3.2. It is also not a shared `lua_State`: every `ILua` instance creates its own `lua_State` (`lua_setstate(0)` and `lua_open`). A shared public header must not expose internals (`kRegisterPriority` conflicts with a constant in Shading).

## Object creation

`CreateInstance` requires an AGGDESC of size `0x14` and a name byte-for-byte equal to `"ILua"`. The fields are:

- `+8`: the outer `IUnknown` (controlling unknown, object `+0x18`).
- `+0xC`: the `IUnknown**` for the inner one (object `+0x1C`).
- `+0x10`: not read.

This is the same layout as `SystemContainer`. The comment in `dacom.h` about the "IID at `+8`" refers to a different descriptor.

The result is the object base (the `ILua` facet at +0), not the parser facet. The parser is obtained through QI on the inner object: the `IProfileParser` facet is at `+4` and `IAggregateComponent` at `+8`. Out of memory gives `0xFFFFFFFC`. A wrong size or name gives `0xFFFFFFFD`.

The object is `calloc(0x28)`. The constructor prepares the VM. It defines the Lua helpers `__get_profile_line(i)` and `__get_table_line(table, i)` (`next` and `nextvar`, 0-based index, only strings and numbers are counted). It registers the C callback `_ERRORMESSAGE`, which writes the string `"%s(%d) : ERROR:General:%s"` through `FDUMP`. The last `Release` closes the VM.

## `IProfileParser` slots (ILua facet)

| Slot | Behaviour |
|------|-----------|
| 3 | `flags != 0` → `-1`; otherwise `lua_dofile(path)`, the result is discarded, always `GR_OK`. The slot has no name (the binary has no method strings) — do not name it |
| 4 | walk of Lua global **tables** via `lua_nextvar`, callback `cb(parser, name, ctx)`; `0` — stop (the method returns 0), end of the walk — 1 |
| 5 `OpenSection` | allows only `flags == 3`; name `"$"` → ref `-1`, otherwise `getglobal` + `istable` + `lua_ref` |
| 6 `CloseSection` | release the ref and free the handle (8 bytes: next, ref) |
| 7 `ReadLine` | `key=value`; lines are taken via `__get_table_line`; on the `"$"` handle the path is never executed (in the PE at `06801413` there is `MOV EAX, lua_callfunction` instead of `CALL`, so the branch below is unreachable) |
| 8 `GetString` | length/0; on `"$"` — `getglobal(key)` |

The built-in parser of dacom behaves the same for slots 5–8. EngBase, system, RP8, Shading, alchemy, Deformable2, SoundManager and RendComp open a section with `flags == 3`. Its slots 3 and 4 differ: INI file loading, and a walk over section names. Therefore slot 3 and 4 have no names. This DLL has no converter from INI sections to Lua tables. On a new `ILua`, `OpenSection("Engine")` returns 0 until slot 3 has executed Lua with an `Engine` table.

The `ILua` facet (slot 3) calls a global Lua function `(name, out_rec*, argc, argv**)`. If the name is not a function, the result is `0xFFFFFFFE`, and the previous `lua_State` is not restored. Arguments are records of `tag` and payload (tag 9 is a string, 5 is a float, 6 is a double, bit `0x1000` marks an integer). The original has no callers. In the port, `InvokeGlobal` sets only the active `Payload.String`. The original copies an uninitialized word into the inactive bytes of the union, and the port does not reproduce this.

## Known differences

- `luaV_tostring` prints a number with the UCRT `sprintf("%.16g")`. The original uses MSVCRT. For `1e20` this gives `"1e+20"` in the port and `"1e+020"` in the original. The result is interned and visible to Lua. The difference is recorded in [crt_compat.md](../crt_compat.md).
- The port does not use `FL_DevOnlyLibs.ini` (it is not in the repository). It is not known what the development version of the original loaded through it.
