# system.dll: SystemContainer

`system.dll` is a DACOM aggregate that owns the components of the `[System]` section of `DACOM.INI` (the render pipeline, sound, textures, Alchemy and others). `DALib::Startup` creates one instance and obtains the engine interfaces from it through `QueryInterface`.

This page describes how aggregation works, the layout of the object and the load order. The port is `src/System/SystemContainer.cpp`. Slot addresses are in the comments at the functions in that file.

The DLL has no named PE exports. Only `DllMain` exists. It registers the `"SystemContainer"` factory with `ICOManager` at priority `0x40000000`. The factory answers QI only for `"1.11_IComponentFactory"` (case-sensitive comparison, including the NUL).

## Creation descriptor (`0x14` bytes)

`CreateInstance` requires size `0x14` and the name `"SystemContainer"`. Anything else gives `0xFFFFFFFD`. The fields are:

- `+8`: the outer (controlling) `IUnknown`.
- `+0xC`: the `IUnknown**` for the inner one (written if an outer one is given).
- `+0x10`: reserved. If it equals `"SystemContainer"`, creation refuses with `-1`.

Out of memory gives `0xFFFFFFFC`.

This is `FAGGDESC14` from `src/include/DACOM/DACOM.h`. The flat two-field `AGGDESC` is for ordinary factories. For other components (ILua) the `+8` field may mean something else, so `SystemContainer.cpp` has its own local `FSystemAggDesc`.

## Object (`0x28` bytes, `calloc`)

| Offset | Field |
|----------|------|
| `+0x00` | vptr of `ISystemContainer` / `IAggregateComponent` / `ISystemComponent` (one pointer for all three) |
| `+0x04` | vptr of `IDAConnectionPointContainer` |
| `+0x08` / `+0x0C` | head / tail of the child component list |
| `+0x10` | inner non-delegating `IUnknown` (vptr, counter, back reference) |
| `+0x1C` | controlling unknown (the inner one by default) |
| `+0x20` | `bAggregated` (an outer unknown is set) |
| `+0x24` | `bLoaded` (after a successful `LoadSystemComponents`) |

QI for `ISystemContainer`, `IAggregateComponent` and `ISystemComponent` returns the same pointer (offset 0). QI for `IDAConnectionPointContainer` returns offset 4. An unknown IID is forwarded to the inner unknowns of the children. If none answers, the result is `0xFFFFFFFD` and `*out = 0`.

A child node (`0x14` bytes) holds `Next`, the inner `IUnknown*`, the created object, and the cached `ISystemComponent*` and `IAggregateComponent*` (without AddRef).

## Interfaces

- `IAggregateComponent::Initialize` and `Shutdown` walk the children. If `Initialize` fails, the child is removed from the list. No child of any DLL of the original has the string `ISystemComponent` (they implement only `IAggregateComponent`), so `Shutdown` does nothing on the path that Freelancer uses. `DALib::Shutdown` releases Pipeline and Sound and calls `ICOManager::Shutdown`.
- `ISystemContainer` has `LoadSystemComponents`, `UnloadSystemComponents` and `AddComponent(AGGDESC*)`.
- `IDAConnectionPointContainer` has two methods with two pointer arguments each. They are not `Advise` and `Unadvise`, and not OLE `EnumConnectionPoints`. Both iterate over the children and stop at the first success. If none succeeds, the lookup gives `-1` and the second method gives `1`. No child has such a facet, and nothing in Freelancer calls them. The names `FindConnectionPoint` and `EnumConnectionPoints` come from the argument count, and the purpose of the second method is not known beyond that.

## Loading components

`DALib::Startup` creates the container (`CreateInstance("SystemContainer", 0x14)`), calls `Initialize` (there are no children yet), takes `ISystemContainer` and calls `LoadSystemComponents`. That function does these steps:

1. QI on `ICOManager` for `"1.11_IProfileParser"` (the built-in parser of dacom, see [dacom.md](dacom.md)).
2. `OpenSection("System", 3)`, then `ReadLine` by index.
3. For each non-empty line, `CreateInstance(name)` with the container as the outer unknown, and a NOTICE through `FDUMP` ("Loading '%s' [%s] returned %s").
4. If the container is not aggregated, its `Initialize` is called at the end. It initialises the children.

The original does not call `CloseSection`. If QI or `OpenSection` fails, the function returns OK, creates no children and does not set `bLoaded`. `DALib` then gets a null Pipeline and Sound. The cause is not in system.dll.

The components of the `[System]` section are set in `bin/DACOM.INI` (VMeshLibrary, DirectX9, SoundManager, SoundStreamer, TextureLibrary, MaterialAnimation, MaterialBatcher, Alchemy, FxRuntime).

## Behaviour that the port repeats literally

The port reproduces the behaviour of the original without any guards of its own:

- There are no null checks where the original has none (child QI, container forwarding, factory).
- `Tail` stays stale after a failed `Initialize`.
- `Shutdown` returns the same EAX value as the original.
- `AddComponent` restores `Outer` and `InnerOut` on success too.
- `DllMain` `DETACH` does nothing.

No differences are known. In `bin/DACOM.INI` the library is listed by name and found through `DllPath` (`.\`).
