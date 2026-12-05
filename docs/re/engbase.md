# EngBase.dll

`EngBase.dll` is the animation and scene core: archetypes and instance trees, their transforms, animation channels and attachment points (hardpoints). It underlies `IEngine`, `IAnimation2`, `IChannel`, `IHardpoint` and `IEngineComponent`.

This page describes the architecture and the shared formats. Addresses and details of single functions and slots are in the comments at the functions in `src/Engine/EngBase/`.

The port is `src/Engine/EngBase/`:

- `EngBase.cpp`: the factories and the module entry.
- `EngineObject.cpp`, `Anim.cpp`, `AnimationObject.cpp`, `Mixer.cpp`.
- `TypedChannel.cpp`: the typed channels.
- `ChannelArch.cpp`, `HardpointObject.cpp`.
- `EngBaseInternal.h`, `EngineObject.h`, `AnimationObject.h`, `TypedChannel.h`, `HardpointObject.h` and `ChannelArch.h`: the shared declarations.

The public interfaces are in `src/include/EngBase/EngBase.h`.

`DALib::Startup` creates `Engine`. `LoadEngineComponents` then reads the `[Engine]` section through the built-in INI parser of dacom (`luaprofile` is not involved), aggregates the listed components and builds the list of `IEngineComponent`. EngBase calls into other DLLs through `I3DMathEngine` (x86math) and `IFileSystem` (ReadFile).

## Components and their registration

`DllMain` registers four factories. After `RegisterComponent`, the factory is `Release`d. The factories are `Animation` (priority `0x40000000`), `ChannelArchetype` (`0x80000000`), `Hardpoint` (`0x80000000`) and `Engine` (`0x40000000`). A factory is a `0xC`-byte object `{vtable, refcount, name}`.

| Component | AGGDESC | Object |
|-----------|---------|--------|
| Animation | `0x18` | `calloc(0x60)`: facets `IAnimation2` (+0), `IAggregateComponent` (+4), `IChannel` (+8), `IRootData` (+0xC); controlling unknown +0x50, inner +0x54 |
| Hardpoint | `0x18` | `calloc(0x44)`: `IHardpoint` (+0), `IEngineComponent` (+4), controlling +0x34, inner +0x38 |
| Engine | `0x08` | `calloc(0x64)`: `IEngine` (+0), refcount +0x60 |
| ChannelArchetype | `0x08` | `operator new(0x20)`, refcount +0x1C, no inner; not in `[Engine]`, created when the `"Channel"` node is read |

The extended `0x18` descriptor is used for components from `[Engine]`:

- `+4`: factory name (string token).
- `+8`: controlling unknown (the Engine itself).
- `+0xC`: `void**` for the inner object (the factory writes the inner object there).
- `+0x10`: the value after `=` (may be NULL).
- `+0x14`: `ISystemContainer`.

Animation and Hardpoint factory: if `desc+8 == 0`, the controlling unknown is the inner object of the object itself. Otherwise the inner object is written to `*desc+0xC`. The hook after the constructor always returns 0.

Inner `QueryInterface` of Animation: `IAnimation2` and `IAnimation` give +0, `IChannel` gives +8, `IRootData` gives +0xC, and `IAggregateComponent` gives +4. Hardpoint: `IHardpoint` gives +0, and `IEngineComponent` and `IAggregateComponent` give +4 (the same facet). Facets at an offset from the start of the object are implemented by `this -= N` thunks.

## `LoadEngineComponents` (`IEngine` slot 3)

1. If it is already initialised, it exits. A null `ISystemContainer` produces a NOTICE through `FDUMP`.
2. It queries `ICOManager` for `"1.11_IProfileParser"`. A failure gives ERROR and `-1`. Hardpoint and Animation in `DALib` are then null.
3. `OpenSection("Engine", 3)`, then `ReadLine` by index (buffer 0x100). An empty section is a success. The original does not call `CloseSection`.
4. For each line: name token (and the value after `=`), AGGDESC `0x18`, `CreateInstance`, NOTICE "aggregation of '%s' [%s] returned %s". The inner object (`*Outer`) is added to the list of all components (+0x4C). The Engine's `QueryInterface` walks this list. The inner object goes in, because otherwise QI would recurse back into the Engine.
5. Pass 2: QI `IAggregateComponent` on each node and `Initialize`. On failure, WARNING, and the node is dropped from the list (name and pointer are zeroed; the original does not `Release`).
6. Pass 3: for the remaining nodes, QI `IEngineComponent` (with an immediate `Release`). On success the node goes into the separate list at +0x58 (non-owning pointer). Hardpoint implements `IEngineComponent`, and Animation does not.

The components in `[Engine]` are set in `bin/DACOM.INI` (Animation, Hardpoint, Deformable, RenderManager, FLAppearance, VMeshWire). A list node is `0x3C` bytes: Next, Prev, name (up to +0x38), pointer to the component (+0x38).

`SetSearchPath` creates `SearchPath` (`{size 8, "SearchPath"}`) and calls `ISearchPath::SetPath(path)`. The original pushes one more stack argument before the call, which does not belong to this frame. The port passes two (`this, path`), as the ReadFile side requires.

## Archetypes and the instance hierarchy

- An archetype is identified by the CRC of its name (`FArchetypeName{Text, Crc}`; `Crc == 0` makes the lookup return `-1`). The archetype map is `std::map<unsigned long, FArchetypeHandle*>` keyed by CRC. Handle `0x38`: name +4, CRC +0x10, `RefCount` +0x14, children +0x1C. The free-block pools (`{size, head, limit 0x40, count}`) for handles (0x38), instances (0xEC) and own transforms (0x48) are as in the original.
- `CreateCompoundArchetype`: when `Crc == 0`, the name is generated as `anonymous-%d` until the CRC is unique. Loading a compound archetype (slot 12) creates a nested `FileSystem` with `DataPath = "Cmpnd"` and reads `Root`, `Part*` and `Cons` through nested UTF file systems of ReadFile. If `Cmpnd` fails, the node is loaded as a `.3db` leaf through `IEngineComponent`.
- Instance tree: `IEngine::CreateJoint` and `DestroyJoint` link parent and child. They maintain the map of hierarchy roots (`std::map<long, FEngineInstance*>`, keyed by handle), the lookup cache and the hit counters. A lone instance is not inserted into the map. World computation (`FUN_0661f250`): the local matrix of the joint is multiplied by the world matrix of the parent through `I3DMathEngine`. The world matrix is written only to `transform+4`.
- There are exactly seven joint types, all FK: Fixed, Prismatic, Revolute, Cylindrical, Spherical, Translation and Loose. EngBase has no IK solver (it has no strings or code for one). The angular parameters `0.5` in the jump table are a half-angle and not a degree conversion.
- `IEngine::EnumerateArchetypeChildren` calls the callback as cdecl `(parentHandle, childHandle, 0, context)`. `freelancer.exe` (`ArchLod`) depends on this order.
- The string `".."` at `DAT_0662a03c` is the argument of `OpenNode` with which the original climbs back out of the `Hardpoints/<type>` hierarchy directory and while walking the animation maps. `"."` does not go up a level (see [readfile.md](readfile.md)).

## Hardpoint

Hardpoint holds a `std::map<int handle, std::list<record>>` with an iterator cache and counters (+0x08 / +0x0C). A record has Crc, a name made with `_strdup` and `_strlwr`, and a `0x48` block (position, orientation, axis, min and max). The point type is read from the `Hardpoints/Fixed|Revolute|Prismatic` directory. Enumeration uses `"*"` outside and `"*.*"` inside, with no `.` and `..` filter. Connecting (`IHardpoint` slot 6) computes the transform through `I3DMathEngine` (orientation B is transposed) and creates a joint with `IEngine::CreateJoint`. The destructor reports "dangling hardpoints" through `FDUMP`.

## ChannelArchetype (format)

| Offset | Field |
|----------|------|
| +0x04 | frame count |
| +0x08 | rate (`> 0` is uniform, `< 0` means a timestamp at the start of each frame) |
| +0x0C | flags: 1 scalar, 2 position, 4 quaternion, 8 scalar only |
| +0x10 | frame block |
| +0x14 | stride (from the flags; +4 for timestamps) |
| +0x18 | duration |

Frames with flags `& 0x1F0` are unpacked into the shared realloc pool `DAT_0662b104`. The old block is not freed, as in the original. The packed forms are:

- 0x10: zero position.
- 0x20: identity quaternion.
- 0x40: three shorts with `W = sqrt(1-n)`.
- 0x80: axis-angle.
- 0x100: four shorts, scale `1/2(3-|q|^2)`.

Uncompressed frames use `malloc`. Quaternions are WXYZ everywhere. The `"Event map"` node is skipped when a script is loaded (EngBase has no events). `"Root height"` is read through the search handle.

## Animation and the mixer

- Playback: `std::map<long, FAnimPlayback>` (`Animation+0x14`). The playback identifier starts at `0xED` from the counter `Animation+0x10`. The `IAnimation2` methods that take a "script" (duration, `DestroyScript`, `FilterObjects`) work on the playback identifier. Animation names are a list sorted by CRC.
- Mixer: `Animation+0x3C` is a map keyed by binding. It holds lists of nodes of the types leaf (0x18), blend (0x48) and overlay (0x34). Nodes are ticked through the vtable of the node. The time step is `Dt*Weight`. The scale of the type-6 family is `Scale*Field_0x30`, without the weight. The easing table index (256 values `(1-cos(i*pi/255))*0.5`) is `ftol(floor(InvDuration*Time*255))`, taken from the time of the blend node. Details of the numeric paths are in the comments in `src/Engine/EngBase/Mixer.cpp`.
- Passing over the end of a clip (wrap): `LoopFlags & 2` and a time position outside `[0, Duration]` are taken into account. The step is `(EndA - Now) + (L*F - EndB)`.

## Differences from the original and known gaps

- Containers are modern `std::map`, `std::list` and `std::set`, not MSVC6 trees. The archetype name is a `_strdup`, and the original uses `basic_string`.
- Some functions are not fully compared with the original: the mixer paths `0x0661b120...0x0661d8d0`, the bounding-volume cache `0x0661ed90` and the size of the Sphere node.
- `IEngine` slot 34 (bounding volume): without `I3DMathEngine`, the vectors are copied without transformation.
- Other modules provide these parts: the nested UTF `CreateInstance` is ReadFile, the mesh part is the `IEngineComponent` of the nested file system, and the post-spawn of the Thorn menu is the client.
- `IEngine` slots 41 and 43 and `IEngineComponent` slots 7-12 do nothing in the original, and the port matches this. Slot 57 always returns `-1`.
