# alchemy.dll: effects system

The module creates and updates effect graphs, stores node prototypes and archetypes, manages particle pools and hands geometry to the render pipeline. The sources are in `src/Engine/Alchemy/`. The public types are in [`src/include/Alchemy/Alchemy.h`](../../src/include/Alchemy/Alchemy.h).

This page describes the architecture and the formats. Addresses in the original, slots and source mappings are in the comments at the functions in `src/Engine/Alchemy/`. Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md). The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md). The rules for declaring interfaces between modules are in [cross_dll_protocol.md](../cross_dll_protocol.md).

## Loading and shared state

DACOM loads the port's `bin/alchemy.dll`. The original DLL is not used as a fallback when loading fails. The DLL has no exports. Its components are reachable through DACOM factory registration.

Process attach does these steps in order:

1. Disable thread notifications.
2. Choose the CPU and math dispatch.
3. Register Alchemy and FxRuntime.
4. Read `[Alchemy]`.
5. Create the eight appearance pools.
6. Register the remaining components.

The INI parser is built into dacom and is obtained through `IProfileParser`. luaprofile is not involved. A separate Alchemy Initialize obtains the pipeline interfaces and links the initial node. Moving the INI reading and the pools into Initialize changes the order of side effects.

Process detach frees the pools in the order Oriented, Mesh, Rect, Perp, Particle, Basic, Dust, Beam. The cleanup of the pipeline, the effects and the drawing belongs to other owners. Do not add it to the DLL detach for convenience.

Callbacks, runtime bindings, the pipeline cache, draw flags and batch lists belong to the DLL, not to an individual Alchemy instance. Independent binding parameters keep independent values, even if one caller passes identical pointers. To change the ownership of such state, check every place that creates it, uses it and frees it.

Local 3DMath caches keep independent state. An identical service name does not mean that instances can be merged, or that the number of `CreateInstance` calls can change.

After an external callback, read caches, property sets and links again, so that they hold the current value. An owning reference and a borrowed set cache may be updated at different moments of one operation. Derive the cache from the owner only if you have checked that order on all paths involved.

Alchemy and FxRuntime have an inner unknown with its own reference counter and a reference to the owner. The public facets pass QI, AddRef and Release to the controlling outer object. For a standalone object, its own inner object is the controlling outer object. The aggregation descriptor uses the shared type from `DACOM.h`. The creation descriptor of FxEffect is a different structure: archetype and root parent.

The effect library binding stores `IAlchemy*` for tree operations and `IFxNodeLibrary*` for prototype lookup, separately. The public header declares the shared node library interface, which is the base of `IAlchemy`. Load and save take `IFileSystem*`. The chunk uses the file descriptor from `ReadFile.h`.

## Object model

The node library maps the hash of an instance name to a prototype. Creation from a prototype goes through its `CloneNode`. The instance name is not the name of a DACOM factory.

The effect library maps a key to an archetype. `CreateEffect` receives a ready 32-bit key. A second lookup by name with a different hash would change the behaviour. Name hashing uses the Alchemy/DACOM CRC table without case folding.

The node loader, the node library and the effect library each have their own static buffer of resolved names. A returned borrowed string stays valid until the next name is generated in the same buffer. A call to a neighbouring generator does not overwrite it.

Both libraries keep an owning map by hash and a separate chain in insertion order. Traversal and saving walk the chain. After a callback, the current Next link is read again. Cleanup first breaks the chain, then frees the map in reverse key order.

An archetype stores node records and association pairs. An effect instance creates or clones the nodes and links parents and sibling lists. Then it links the emitter with its appearance, and the appearance with its fields. Each link owns its reference. The same numeric slot offset on different facets does not mean the same method.

In an effect instance, the root records form a separate prefix, ordered by the node sort key. The number of roots differs from the total number of records. Linked appearance fields have separate public methods for count with Out and for index with Out. Internal traversal uses borrowed references.

A node and its property set are different objects with different interfaces. Typed property sets hold values and real ramp and animation objects. The class tables describe names, hashes, kinds and bounds of properties. Enumeration walks the base set first and then the set of the specific class, and keeps the short-circuit of the callback. A generic bag of unknown values does not replace this.

Private C++ classes and containers use the modern CRT and STL. Their binary layout does not have to match VC6. A cross-module interface is declared once in a shared header, and the caller and the receiver keep the known type.

## ALE formats

In the UTF container, the catalogs `ALEffectLib` and `AlchemyNodeLibrary` contain data leaves of the same name. Enter the catalog first, then open the leaf from inside it. On a normal exit the library moves to `..` before it closes the chunk. Error exits have their own cleanup order. The `FileSystem` that is passed in serves the whole operation, including errors and cleanup.

`ALEffectLib` starts with a float version and a signed effect count. An effect record contains:

- the name,
- for version 1.1, an additional Header16,
- a count and an array of 16-byte node records,
- a count and an array of 8-byte associations.

The public `FAleRec16` and `FAleRec8` describe the record values: IDs, links and prototype keys. The permutation of fields between the file and the accessor API must be kept.

A string is a uint16 length with NUL, then the bytes. An odd length is padded with one byte. Numeric fields are little-endian.

The node property stream is a sequence of records. Each record starts with a uint16 Type. Zero ends the stream. Otherwise a uint32 Hash and the payload follow. `Kind = Type & 0x7fff`. For the bool type, the high bit of Type holds the value, with no additional bytes.

| Kind | Payload |
|------|---------|
| 1 | Bool in the high bit of Type |
| 2, 3 | Four-byte scalar value |
| 0x100, 0x101 | Mode, key count, scalar/color ramp keys |
| 0x102 | AnimatedSingle track |
| 0x103 | String with length and padding |
| 0x104 | Pair of 32-bit values |
| 0x105 | AnimatedTransform and its nested tracks |
| 0x200–0x202 | Nested ramp/animation data, version-dependent |

The remapping of hashes and kinds from older files is applied before the typed accessor is chosen. An unknown type takes an error path. Do not guess the payload size and continue reading.

The format includes how short reads, resets, the order of changes and cleanup after exceptions are handled. Loading reads the chunk directly. Reset, setters and key additions are interleaved with the file reads. Temporary references to targets and children are released on normal exits and on a short read. Cleanup on exceptions matches the exception handling chain of the original.

## Pools, simulation and drawing

Basic, Particle, Rect, Perp, Mesh, Oriented, Dust and Beam have separate pools. A pool owns the item storage, the free and used lists, and the counters. Spawn, reclaim, unlink, re-creation and teardown keep the owner of the record. The additional COM objects in a Mesh or Particle item are released by their own rules. Do not mix up the factory pointer and the created object.

Issuing and returning pool memory does not release the COM references of the record. The eraser first breaks the list and cleans up the objects of the record, then returns the memory to the pool. Temporary owners of these references keep the cleanup order when a callback throws an exception. The memory of the COM object itself is freed after a successful destructor.

The emitter computes the frequency and the number of new items. The appearance applies fields, integration and its own transform and rotation rules. Begin, Apply and End of fields, and the order of ramp evaluation, are part of the graph. The math dispatch was checked against the actual users, not against the generic name "x87".

Small numeric operations are in `MathKernels.cpp`. In all configurations it is built with `/O2 /Oi /fp:fast /arch:IA32`. The compiler then emits direct x87 instructions and a single final `float` store. The rest of the arithmetic keeps the precise floating-point mode of the project. A conversion to integer changes only the x87 rounding to truncation for the moment, and restores it after a successful conversion. MXCSR is not touched.

`BeginDraw` and `EndDraw` manage the draw protocol, VB recovery, saving and restoring of render states, the four batch lists and the counters. The material state block defines render states and texture-stage states. It is not a vertex-format declaration. When a buffer cannot be created, do not add a repeated SelectVB, and do not change InDraw in a way that differs from the original.

The appearance builds the geometry of its kind. Mesh obtains the object that the client created through the public `IFxMeshFactory`. The camera, the textures and the pipeline belong to other modules. A null fallback or approximate geometry does not match the original.
