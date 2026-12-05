# DACOM (dacom.dll)

`dacom.dll` is the root of the whole architecture. It contains the component manager `COManager` (`ICOManager`), the factory registry, the library loader driven by `DACOM.INI`, the built-in INI parser (`IProfileParser`) and the emergency output `FDUMP`. This page is meant for anyone who changes module loading or INI parsing.

The port is `src/Engine/DACOM/`:

- `DACOM.cpp`: the manager, the library loader, the CRC and `DllMain`.
- `INIParser.cpp`: the built-in INI parser and its factories.
- `RegExp.cpp`: the `RegExp` component.
- `DACOMInternal.h`: what they share.

The public ABI is `src/include/DACOM/DACOM.h`. Addresses and slots of single functions are in the comments at the functions in those files.

## Conventions

- The exports `DACOM_Acquire`, `DACOM_GetDllVersion` and `DACOM_GetVersion` are `__cdecl`. Interface methods are `__stdcall` with `this` on the stack. There are 15 exports in total (including `DACOM_CRC::*`, `LogStream::*`, the `FDUMP` data and `stricmp`). `src/Engine/DACOM/dacom.def` lists all of them.
- IIDs are strings such as `"1.11_ICOManager"` and `"1.11_IProfileParser"`. In code they are `Iids::` names from `src/include/DACOM/IIDs.h`.
- `AddRef` and `Release` of `COManager` always return 1. It is a singleton that lives as long as the process.

## Who answers `IProfileParser`

The built-in parser of dacom answers `IProfileParser`. `luaprofile.dll` does not.

`COManager::COManager` (`065b1f80`) registers the factories `"ProfileParser"` and `"ProfileParser2"` with priority `0x80000000`. It creates `ProfileParser2` as an aggregated object (outer = `COManager`). `COManager+0x28` is its `IProfileParser*`, and `+0x2c` is the inner `IUnknown`.

`COManager::QueryInterface` (`065b2090`) answers `"1.11_ICOManager"` itself. It hands every other request to the inner `IUnknown`, which knows `"1.11_IProfileParser"` and `"1.11_IProfileParser2"`.

EngBase, system, alchemy, rendcomp, rp8 (RP9 in the port), shading, sound and deformable2 obtain the parser through `DACOM_Acquire()->QueryInterface`. They do not use `CreateInstance`. The parser factories (`065b4750`) accept only the extended descriptor `{0x14, name, outer, …}`. A plain 8-byte AGGDESC gives `-3`.

`luaprofile.dll` registers only `"ILua"`. No module of the original creates such a component, and the original does not load it (it is not in `[Libraries]`). It is not in the port's `bin/DACOM.INI` either.

## Library loading

- `DllPath` comes from `[DACOM]` in the INI. An absolute value (`\`, `/`, `X:`) is used as it is. A relative value is built from the exe directory, and leading `..\` go up. `DllPath = .\` gives the exe directory. If `IgnoreDACOMEnv` is not `true`, the `DACOM` environment variable overrides `DllPath`.
- `AddLibrary` looks up the name only with `SearchPathA(DllPath, name, …)`. There are no fallback paths. A name that is not found gives an error through `FDUMP` and `-1`. A `LoadLibrary` error gives `-2`. On success, `{HMODULE, name}` is written to the library list. While the DLL is loading, its name (without extension) is in `COManager+0x30` and tags the components that it registers from `DllMain`.
- A name that is not found in `bin\` must therefore fail with an error, and must not be loaded from another folder.

## Component registry

- `RegisterComponent(factory, name, priority)` inserts the reference before the first reference with a priority less than or equal to the new one (unsigned). Among equal priorities, the one registered last wins. The registry is `map<CRC32(name), list<reference>>` in ascending CRC order (a `std::map` in the port, with the same iteration order). The CRC folds case with the table of the original. The index is signed, and bytes >= 0x80 read the tail of the table.
- `CreateInstance(desc, out)` sets `*out = 0`. If `desc == NULL`, there is no name, or the name is `"COManager"`, the result is the manager itself. Otherwise it takes the bucket for the CRC of the name. No bucket gives `-3`. The factories are tried in order, and the first success wins. If none succeeds, the code of the last one is returned.
- `SetINIConfig(text, flags)`: with `flags & 2`, `text` is an INI in memory (`IProfileParser2::LoadFromMemory`). Otherwise it is a file path. After loading, `LoadConfiguration` runs (`[DACOM]` and `[Libraries]`). Load errors of single libraries do not change the result.

## `FDUMP`

`DllMain` installs the default handler. It formats with `vsprintf` into a 0x1000 buffer and calls `OutputDebugStringA`. For levels 0, 1 and 2 (until Ignore is pressed) it shows a `MessageBoxA` "DACOM::STANDARD_DUMP" (Abort, Retry, Ignore):

- Abort calls `PostQuitMessage(-1)` and `abort()`.
- Retry executes `INT3`.
- Ignore at level 2 stops showing warnings.

Common.dll (`ErrorHandler::activate`) then replaces `FDUMP` with its own handler. The default handler of the port returns `void`, and the one of the original returns `int` 0.

## The `RegExp` component

`DllMain` registers it, so `COManager` is already constructed when dacom.dll attaches. `CreateInstance` requires an 8-byte AGGDESC `{8, "RegExp"}`. The interfaces are `IRegExp` and `IDAComponent`.

Internally it is the regexp of Henry Spencer with extensions: `\<`, `\>`, `\` escaping in literals and classes, and `\d \n \r \s \t`. The compiler and the matcher share global cursors, so the engine is not reentrant. The expression and source strings are borrowed. The program and the capture buffer belong to the object. In the port, `isalnum` in the matcher is applied to an unsigned byte, which differs from the original.

## Built-in INI parser (format)

The parser object contains the `IProfileParser` facet (+0), `IProfileParser2` (+4, visible only inside dacom), the section base and the counter of the inner `IUnknown`. QI, AddRef and Release of both facets go to the outer object.

- `IProfileParser` slots: file load (`flags & 1` gives `-1`), section walk `cb(this, name, ctx)` (0 stops), `OpenSection` (`flags != 3` gives NULL), `CloseSection` (returns 1), and `ReadLine` and `GetString` (without a buffer they return the required length). `IProfileParser2` adds `LoadFromMemory`, `EnumerateSections` and `EnumerateKeys` (a visitor with a `Visit` method).
- Lexer: the separators are `\t \r ' '`. `;` starts a comment up to the end of the line. The tokens are `\n`, `[`, `]` and `=`. A word ends at `" \r\n\t[];="`. The word `@include` (case-insensitive) is a separate token.
- A `key = value` line: the key is the words up to `=`. The value is the words up to the end of the line. A repeated `=` is part of the value.
- `@include file`: the path is relative to the directory of the current file if the name has no drive and does not start with `\`.
- Sections are stored sorted by `_stricmp`. Duplicates are kept (the new one after the equal ones). A lookup returns the first.
- A key outside a section dereferences NULL (a crash in the original). An unexpected token executes `INT3`. The port reproduces this behaviour.
