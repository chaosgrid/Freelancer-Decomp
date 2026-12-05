# zlib.dll

`zlib.dll` is a third-party compression library (zlib and MiniZip). It is not a DACOM component. In the original, only `DALib.dll` uses it, to compress DirectPlay network packets.

This page explains why the port uses zlib 1.3.1 with a special ABI, and what must not be changed in `src/ThirdParty/zlib/`. The port is `src/ThirdParty/zlib/` and builds `bin\zlib.dll`. The zlib and MiniZip sources are in `src/ThirdParty/zlib/vendor/`.

## The DLL of the original

It is standard zlib 1.1.4 (the Windows build by Gilles Vollant and Alessandro Iacopetti, 2002) plus MiniZip (`unz*`, `zip*`), without Digital Anvil wrappers. It imports the CRT and KERNEL32. `DllMain` is the ordinary CRT one and does no game initialization. `zlibVersion()` returns `"1.1.4"`. `deflateInit2_` and `inflateInit_` accept only a version that starts with `'1'` and `stream_size == 0x38` (56 bytes).

**The calling convention is `__stdcall` (WINAPI).** The standard `zlib1.dll` uses cdecl. The export names are undecorated (set by the `.def`). `gzprintf` has variable arguments and is cdecl. `DALib` of the original calls `deflateInit_` with four pushes and no `ADD ESP`. A cdecl build would corrupt the stack.

## Exports

The ordinal base is 1. There are 87 slots and 65 named exports. The empty ordinals (RVA 0) 42–60, 69, 79 and 85 are reserved and are not filled. The zlib 1.1.4 core is ordinals 1–41. MiniZip is ordinals 61–87, with the signatures of 2002: `unzGetCurrentFileInfo` takes 8 arguments, `zipOpenNewFileInZip` 10 and `zipOpenNewFileInZip2` 11. No additional APIs (`inflateBack`, `compressBound`, `*64`) are exported.

The names and ordinals of `bin\zlib.dll` must be identical to those of the zlib.dll of the original.

`DALib` imports functions by ordinal: 4 `deflate`, 6 `deflateEnd`, 8 `deflateInit_`, 10 `deflateReset`, 19 `inflate`, 20 `inflateEnd`, 22 `inflateInit_`, 23 `inflateReset`. These ordinals must not change.

The user in the original is the network codec class (`FUN_065c1000`). It has two consecutive `z_stream`s (deflate at level 6, and inflate). It makes one-shot calls with `Z_FINISH`, each followed by `Reset`. Compression rejects input shorter than `0x20` bytes.

## How the port is built

The port does not rewrite inflate and deflate. It uses a compatible C implementation:

- zlib 1.3.1 and MiniZip from the same archive. The bit stream is compatible with 1.1.4. `z_stream` is still 56 bytes on Win32. `inflateInit_` accepts `"1.1.4"`.
- It is built with `ZLIB_WINAPI` (`ZEXPORT` = `WINAPI`) and without `ZLIB_DLL`, so that `__declspec(dllexport)` does not conflict with the `.def`.
- `src/ThirdParty/zlib/zlib.def` sets the undecorated names and the exact ordinals. `zlibVersion` is exported as an alias of `FreelancerZlibVersion` (`src/ThirdParty/zlib/ZlibVersion.c`), which returns `"1.1.4"`.
- Known differences: the code is zlib 1.3.1 while `zlibVersion` and the version resource in `zlib.rc` report the original's `1.1.4` (see [third_party.md](../third_party.md)). `gzFile` is the opaque 1.3.1 pointer and not `FILE*`. MiniZip uses Zip64 types internally, but the exported 32-bit structures keep the layout of 2002.

`DALib` of the port (`src/Engine/DALib/DPNetCodec.cpp`) is built with `ZLIB_WINAPI`, includes `vendor/zlib.h` and links against `zlib.lib`. The DLL is not loaded through `[Libraries]`. It is loaded only as a PE dependency of `DALib`. Do not put it on the search path of applications that expect a cdecl `zlib1.dll`.
