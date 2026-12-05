# ReadFile.dll

`ReadFile.dll` is the file subsystem of the game. It contains:

- The `FileSystem` component in three implementations: DOS (a Win32 directory or file), UTF (a resource archive `.cmp`, `.3db`, `.vms`, `.txm`, `.sph` and others) and MEM (an in-memory buffer).
- The `SearchPath` component (a list of roots separated by `;`).

Almost all reading of `DATA` goes through it, starting with `DALib::OpenData`.

This page describes how the objects are created and the formats. The behaviour of single functions is in the comments at the functions in `src/Engine/ReadFile/`. The port is `src/Engine/ReadFile/`. The public ABI is [src/include/ReadFile/ReadFile.h](../../src/include/ReadFile/ReadFile.h) (`IFileSystem`, `ISearchPath`, `IDataBuffer`, `FFileSystemDesc`). The rules for interfaces are in [cross_dll_protocol.md](../cross_dll_protocol.md). The binary has no official names for many `IFileSystem` slots. Unnamed slots stay `SlotNN`.

## Registration

The DLL has no PE exports, only `DllMain`. On attach it registers four factories, with the priorities of the original:

- The DOS singleton (`"FileSystem"`, `0x40000000`).
- An empty UTF object (`"FileSystem"`, `0x80000000`).
- The MEM factory (`"FileSystem"`, `0x80000000`).
- The `SearchPath` factory (`"SearchPath"`, `0x80000000`).

COManager matches the name from the descriptor and tries the factories in order until one returns `GR_OK`. The `Implementation` field of the descriptor selects the implementation.

The IIDs that are answered are `1.11_IFileSystem` (DOS, UTF, MEM), `1.11_IDataBuffer` (the MEM buffer and UTF nodes), `1.11_ISearchPath` and `1.11_IComponentFactory`. IIDs are compared bytewise. `DllMain` detach releases the saved `ICOManager` and does not call `UnregisterComponent`.

## `FileSystem` descriptor (`CreateInstance`)

The size is `0x30` or `0x34` (DOS, UTF) or `0x40` (MEM). `SearchPath` is `0x8` (size and name).

| Offset | Field |
|----------|------|
| `+0x00` / `+0x04` | size / name (`"FileSystem"`) |
| `+0x08` | implementation: `"DOS"`, `"UTF"`, `"MEM"` (NULL is allowed for UTF) |
| `+0x0C` | path |
| `+0x10…+0x24` | `CreateFile`: access (`GENERIC_READ`), share, security, disposition (`OPEN_EXISTING`), flags, template |
| `+0x28` | parent (IFS), when opening a child |
| `+0x30` | "find" identifier (only with size `0x34`), `0xFFFFFFFF` means none |

`DALib::OpenData` creates a DOS object for the data directory (size `0x34`, `"DOS"`). The DOS factory handles these cases:

- A directory gives a new DOS object (`0x170` bytes).
- A file with `"DOS"` calls `CreateFileA` (and memory mapping).
- A file with any other implementation calls `ICOManager::CreateInstance` again, with `desc+0x28 = this`. The UTF factory matches `"UTF"`.

An empty path string is accepted (only NULL is rejected). The path is resolved relative to the root of the DOS object.

MEM (`0x40`): `desc+0x28 == 0` and the implementation name is `"MEM"`. When bit 0 of `desc+0x3C` is 0, the buffer is allocated with `VirtualAlloc` of size `desc+0x38`. Otherwise the external pointer `desc+0x34` is wrapped. QI returns `IFileSystem` and `IDataBuffer`.

## UTF archive format

The header is `0x38` bytes:

- `+0x00`: magic `"UTF "` (`0x20465455`).
- `+0x04`: version `0x101`.
- `+0x08`: offset of the node tree.
- `+0x14`: node record size (`0x0C` or `0x2C`, otherwise error `0xFFFFFFFA`).
- `+0x18`: offset of the string block.
- `+0x24`: offset of the data section.

The offsets must be smaller than the file size, and the file size must be greater than `0x38`. The other header fields are not read.

- **Node `0x2C`.** All 2557 `DATA` files of the installation that was examined use exactly this one. `+0x00` is the offset of the next sibling (a linked list; the terminator is the tree base). `+0x04` is the name offset in the string block. `+0x08` holds the flags (bit `0x10` means directory). `+0x10` is the offset of the first child (directory) or of the data (leaf). `+0x1C` is the data size. `+0x20`, `+0x24` and `+0x28` hold the packed DOS date and time (converted with `DosDateTimeToFileTime`).
- **Node `0x0C`.** Siblings are consecutive records. `+0x00` bit 31 means directory, and the string is the string block plus `(value & 0x7FFFFFFF) + 4`. `+0x04` is the offset of the children or the data. `+0x08` is the child count or size.
- Name lookup uses `stricmp`. The path is split on `\` and `/`, and a leading separator is skipped. A leaf cannot be descended into. The file offset for reading is `header[+0x24] + node.data_offset + position`.
- Records are read straight from the mapped file. The tree is not built in memory. The "current node" descriptor (`OpenNode`) is stored in the object. Handle 0 in `Read`, `GetSize` and `Seek` means the root handle of the object.
- `OpenNode(".")` looks for a node with the literal name `"."`. If there is none, the call fails and the current node does not change (the parent is not returned). To go up, the original passes `".."`. Callers (the EngBase hardpoint code) must do the same.
- A nested clone (`CreateInstance` on a UTF object that is already open) opens a subtree by path. It keeps the parent and the topmost archive with `AddRef` and reads through its mapping.

## General rules

- **Path joining** (`FUN_06b75420`, used by DOS and by UTF `+0xA4`): an absolute path (leading `\`, `/` or `X:`) is copied as it is. Otherwise a separator is appended to the root, a leading `.\` is dropped, and each leading `..` removes the previous component. On a buffer overflow it fails. The original has undefined behaviour here: a root of length `OutChars-1` without a trailing separator writes the terminator past the buffer. The callers in the port provide a buffer that is one byte larger.
- **Masks** for UTF search: `*` matches the rest of the pattern, `?` matches one character, the comparison ignores case, and `\` is the same as `/`. A pattern without a dot gets `.*`. A pattern that starts with `.` gets a `*` prefix. A name without a dot gets a trailing `.`. The folding table is indexed by a signed byte, so characters `0x80…0xFF` read the 128 bytes of `.data` before the table. The port copies them from the PE. DOS `FindFirst` does not use this matcher. It calls Win32 `FindFirstFileA` on the joined path.
- **DOS `FindFirst` is broken in the original.** It checks the result of the path join the wrong way round. A successful join gives `-1` and `LastError 0xA1`. The port reproduces this. The search that works is UTF (EngBase calls it with the mask `"*"` on the `Cmpnd` node). It returns a 1-based search slot number. `FindNext` fills `WIN32_FIND_DATA` with the flags, time, size and name of the node.
- The DOS "write" slots refuse and do nothing (the original has no `WriteFile` import). MEM does the writing: `Write` and the growth of the buffer round the end up to 64 KB.
- Memory-mapping slots `+0x3C`, `+0x40` and `+0x44`: for DOS these do not create a new `CreateFileMapping` or `MapViewOfFile`. They return a token over a mapping that already exists (`protect` must be `2` and `access` must be `4`, otherwise the error is `5`). `+0x44` does not call `UnmapViewOfFile`. For a nested UTF the token gives a pointer into the mapping of the parent. A top-level UTF refuses.
- **`SearchPath`**: `SetPath` splits the string on `;` (empty segments are skipped) and opens the entries from right to left. Each entry is cut at its first component (`\\server\share`, `X:\dir`, or up to the first separator) and opened as a DOS object. The remainder is taken relative to it. `CreateInstance` tries the children in order. The initial result is `-6`. `0` is returned immediately. Otherwise the result of the last child is returned. `GetPath` copies the stored string (buffer `0x108`).

## Differences in the port and gaps

- Containers are `std::map` and `std::vector` instead of VC6 trees. MEM uses `FMemDataBuffer` composition instead of multiple-inheritance adaptors.
- The UTF allocator of the `0x0C` walker is not reproduced exactly. The installed data has no `0x0C` format.
- Some paths reproduce undefined behaviour of the original in a fixed way: dangling tokens of closed files, unbounded copies onto the stack, and sign extension in `isalpha`. The comments at those functions in `src/Engine/ReadFile/` list them.
- Changing the calling convention of an interface breaks the ABI for every caller. A partial rebuild (`Shading`, `freelancer` and `ReadFile` built at different times) once produced a crash into a null vtable slot. It looked like a missing slot.
