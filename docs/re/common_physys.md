# Physics: `PhySys`, `CObject`, IVP

In the original, Ipion Virtual Physics (IVP), statically linked into `Common.dll`, does the physics. `PhySys` is a thin layer between the game objects (`CObject`, `CShip`, `CBeam`, and others) and IVP.

In the port, `PhySys` is in `src/Game/Common/Physics/PhySys*.cpp` and `Collision.cpp`, and the world is in `PhysicalSystem.cpp` in the same directory. IVP itself is a separate tree, `src/ThirdParty/IVP/`, linked into `Common.dll`. This page describes the structure of the layer. Addresses in the original and quirks of single functions are in the comments at the functions.

## The world (`PhysicalSystem`)

- `PhySys::Startup(systemId)` creates (or finds) a `PhysicalSystem` in `std::map<unsigned, PhysicalSystem>` and increments the reference counter. `Shutdown` decrements it, and at zero it deletes the IVP environment (the material too, when no world is left).
- The class is `PhysicalSystem : IVP_Listener_Object, IVP_Listener_Collision, IVP_Collision_Filter_Coll_Group_Ident` (confirmed by RTTI). Its fields are the system id, `IVP_Environment*`, a vector of `PhySys::CollisionEvent` (filled by `event_pre_collision`, cleared every tick, read by `GetCollisions`), a `set<CObject*>` of moving objects (`MovingObjectCount`) and a reference counter.
- The first `AddRef` builds the environment: creation parameters with the collision filter of the world and a `PhyPerfCounter` counter, `create_environment("digitalanvil", 0x11c2de34)`, PSI step = `1/PHYSICAL_SIM_RATE`, zero gravity, both listeners, anomaly limits and the look-ahead time of the range manager (`RMGR_LOOK_AHEAD_*`). The values come from `[PhySysConsts]`. Before the INI is loaded they are `2.1 / PHYSICAL_SIM_RATE`.
- `PhySys::Update(systemId, dt)`: in single player it makes one `simulate_dtime` step with `dt`, at most `0.0999`. In multiplayer it uses a `double` accumulator with steps of `0.0999`. After the step, the pose of each moving object is copied from the IVP body into the `CObject`.
- The physics constants are `[PhySysConsts]` in `constants.ini`: `PHYSICAL_SIM_RATE`, `ANOM_LIMITS_*`, `RMGR_*`, `DEFAULT_*_DAMPING`, `GOLEM_*`, `MATERIAL_FRICTION/ELASTICITY`, `MAX_SPAWNED_MINDIST_COUNT` and `RC_*`. The value of `MAX_SPAWNED_MINDIST_COUNT` is copied into `IVP_Mindist_Settings` (global `.data:0658aa10`).

## Objects and bodies

- `CObject` (`0x9c`) holds the class (`Class`), the archetype, a reference counter, a pointer to the IVP body, the part map (`PartMap`: part id to engine instance), a list of phantoms, `PhyCollisionStateManager*` and advisors (`advise`). The object registry is a list per class. `Alloc(class)` creates an object of the required type (`0x503` is `CShip`, `0x2001` is `CEquipmentObj`, `0x67` is `CBeam`, `0xa7` is `CGuided`, and so on). `Find`, `FindFirst` and `FindNext` walk the list. The destructor detaches advisors and phantoms, and calls `PhySys::DeactivatePhysics` and `Root::Release`.
- `PhySys::BuildIVP_Real(object, CreateParms)` creates a body (a hull from `.sur`, `IVP_Real_Object` through the builders in `src/ThirdParty/IVP/ivp_compact_builder`). `BuildIVP_Sphere` creates a sphere body. `CreateParms` is 13 dwords. Mass, inertia, damping, impulses, `Attach` and `Detach` (compound cores), `BeamR`, collision groups and states go through the methods of `IVP_Real_Object` and `IVP_Core`.
- Phantoms (`PhySys::Phantom`) are an IVP body and a `CObjectCB` listener. The queries are `FindRayCollisions`, `FindRayIntersect` and `FindSphereCollisions` (`IVP_Ray_Solver_Min_Hash`, `IVP_Sphere_Object_Query`), and `GenerateCollisions` for rays (`PhysicalSystem::GenerateCollisions`).
- Controllers (`PhySys::Controller`, `RCBegin`, `RCSet` and `RCEnd` for remote correction) work with the first registered core. `CRemotePhysicsSimulation` is the network part.
- `PhyArch` stores the parts from `.sur` (extents, `!fxd`, the hardpoint list). `Root::get_phy_part(id)` looks up a part, and `GetDefaultPart()` returns the unit box.

## IVP in the port (`src/ThirdParty/IVP`)

| Directory | Contents |
|---|---|
| `ivp_physics` | environment, cores, objects, controllers, contact point/friction, impulses, materials, listeners, hull manager, simulation manager |
| `ivp_collision` | mindist (creation, minimization, manager, complex mindist, contact frame), listmanager topology, ray/sphere queries, ledge solvers |
| `ivp_compact_builder` | compact hull builders (pointsoup, ledgesoup, polygon_convex) |
| `ivp_utility` | hashes, vectors, memory, active values, message router |

These names in the original and in Ipion correspond: `IVP_ListManager` is IVP_Friction_System. The contact point is `IVP_Contact_Point`, and its contact frame is `IVP_Impact_Solver_Long_Term` (0xd8). Both are declared in `ivp_mindist.h`. `IVP_Linear_Constraint_Solver` and `IVP_Great_Matrix_Many_Zero` (`ivp_physics/ivp_great_matrix.*`) are the linear friction solver (Dantzig-like). The sources do not mark any part of IVP as unported.

## Known differences

- There is no home-made solver beside IVP. Only IVP moves objects.
- The `Heap::Malloc` pools of the original are replaced by `new`. Containers are modern STL. `CEquipManager` stores its lists by pointer.
- The deliberate differences in behaviour from the original are in [deviations.md](../deviations.md). Defects of the original that the port corrects are in [retail_bugs_fixed.md](../retail_bugs_fixed.md), and those it keeps in [retail_bugs_kept.md](../retail_bugs_kept.md).
