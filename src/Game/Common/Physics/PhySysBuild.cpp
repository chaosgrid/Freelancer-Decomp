// PhySys body construction: builds Ipion bodies from an object's parts, attaches and detaches
// them, and deactivates, remakes or splits them.
//
// Also the PhySurfaceManager and RaySolver_MaskedSurface that hide the ledges of detached
// parts. Other PhySys source files are listed in PhySys.cpp.
//
// Retail: Common.dll, Common\physys.cpp and Common\PhyObj.cpp.

#include "PhySysInternal.h"
#include "Common/Hierarchy.h"
#include "Common/PhyCollisionStateManager.h"
#include "Port/TextOrEmpty.h"

using namespace CmnPhySys;

// ============================================================================
// PhySys::PhySurfaceManager / PhySys::RaySolver_MaskedSurface
// ============================================================================
//
// PhySurfaceManager (vtable .rdata:0639c258, operator new(0xc)) is the surface manager of
// every polygon body PhySys builds: IVP_SurfaceManager_Polygon over the part's compact surface
// plus the owning CObject. Its constructor is inlined at both allocation sites
// (BuildPartIVP_Real and the DetachInstance builder FUN_0628a0c0). It overrides slots 4, 5, 6
// and the destructor.
//
// The three overrides hide the ledges of parts that are no longer attached: a ledge's client
// data is its part id, and a ledge survives only while Owner->part_to_inst(part id) != -1.
namespace PhySys
{
    class CPhySurfaceManager : public IVP_SurfaceManager_Polygon  // retail: PhySurfaceManager
    {
    public:
        CPhySurfaceManager(const IVP_Compact_Surface* surface, CObject* inOwner)
            : IVP_SurfaceManager_Polygon(surface)
            , m_Owner(inOwner)
        {
        }

        // FUN_06289340
        ~CPhySurfaceManager() override {}

        // Slot 4, FUN_06285f10
        void get_all_ledges_within_radius(const float* center3, float radius, void* param3,
                                          void* param4, void* param5,
                                          IVP_SurfaceManager_OutList* outList) override;
        // Slot 5, FUN_06285fa0
        void get_all_terminal_ledges(IVP_SurfaceManager_OutList* outList) override;
        // Slot 6, FUN_06285e80: Param1 = IVP_Ray_Solver*, Param2 = IVP_Real_Object*.
        void insert_all_ledges_hitting_ray(IVP_Ray_Solver* param1, IVP_Real_Object* param2) override;

        CObject* m_Owner; // +0x08
    };

    // vtable .rdata:0639baec, one slot. Built on the stack by insert_all_ledges_hitting_ray.
    // Retail size 0x54.
    class CRaySolverMaskedSurface : public IVP_Ray_Solver_Os  // retail: RaySolver_MaskedSurface
    {
    public:
        CRaySolverMaskedSurface(IVP_Ray_Solver* raySolver, IVP_Real_Object* objectValue, CPhySurfaceManager* inManager)
            : IVP_Ray_Solver_Os(raySolver, objectValue)
            , m_Manager(inManager)
        {
        }

        // Slot 0, FUN_06285ec0
        int check_ray_against_compact_ledge_os(const IVP_Compact_Ledge* ledge) override;

        CPhySurfaceManager* m_Manager; // +0x50
    };
}

// Helpers local to this file.
namespace
{
    // The inlined part test: Owner->part_to_inst(Ledge's part id) != -1.
    bool PhySys_LedgeIsAttached(CObject const* owner, IVP_Compact_Ledge const* ledge)
    {
        return owner->PartToInst((unsigned)ledge->ClientData) != -1;
    }

    // The removal loop of slots 4 and 5: walk the list from the back and close up every
    // detached ledge in place.
    void PhySys_DropDetachedLedges(CObject const* owner, IVP_SurfaceManager_OutList* outList)
    {
        for (int32_t index = outList->Count - 1; index >= 0; --index)
        {
            IVP_Compact_Ledge const* const ledge = outList->Elems[index];
            if (PhySys_LedgeIsAttached(owner, ledge))
                continue;
            for (int32_t move = index; move < outList->Count - 1; ++move)
                outList->Elems[move] = outList->Elems[move + 1];
            --outList->Count;
        }
    }
} // namespace

// The base query, then the filter.
void PhySys::CPhySurfaceManager::get_all_ledges_within_radius(const float* center3, float radius, void* param3,
                                                             void* param4, void* param5,
                                                             IVP_SurfaceManager_OutList* outList)
{
    IVP_SurfaceManager_Polygon::get_all_ledges_within_radius(center3, radius, param3, param4, param5, outList);
    PhySys_DropDetachedLedges(m_Owner, outList);
}

// The base query, then the filter.
void PhySys::CPhySurfaceManager::get_all_terminal_ledges(IVP_SurfaceManager_OutList* outList)
{
    IVP_SurfaceManager_Polygon::get_all_terminal_ledges(outList);
    PhySys_DropDetachedLedges(m_Owner, outList);
}

// Instead of the base's plain IVP_Ray_Solver_Os, a masked one over this manager's surface.
void PhySys::CPhySurfaceManager::insert_all_ledges_hitting_ray(IVP_Ray_Solver* param1, IVP_Real_Object* param2)
{
    // The IVP base declares the slot with void* parameters (ivp_surman_polygon.h).
    CRaySolverMaskedSurface solver(param1, param2, this);
    solver.check_ray_against_compact_surface(compact_surface);
}

// A ledge of a detached part reports no hit (0); any other goes to IVP_Ray_Solver_Os's test.
int PhySys::CRaySolverMaskedSurface::check_ray_against_compact_ledge_os(const IVP_Compact_Ledge* ledge)
{
    if (!PhySys_LedgeIsAttached(m_Manager->m_Owner, ledge))
        return 0;
    return IVP_Ray_Solver_Os::check_ray_against_compact_ledge_os(ledge);
}

// Helpers local to this file.
namespace
{
    // The hasInertia block of the three template builders: an explicit inertia box replaces
    // the automatic one. Retail also stores an unwritten stack float at +0x30; the port keeps
    // the constructor's value there.
    void PhySys_FillTemplateInertia(IVP_RealObjectConstructionTemplate& vpRealObjectConstructionTemplate, Vector const& inertia)
    {
        vpRealObjectConstructionTemplate.AutoCheckRotInertia = 0;          // +0x20
        vpRealObjectConstructionTemplate.InertiaBoxVector.x = inertia.x;   // +0x24
        vpRealObjectConstructionTemplate.InertiaBoxVector.y = inertia.y;   // +0x28
        vpRealObjectConstructionTemplate.InertiaBoxVector.z = inertia.z;   // +0x2c
        vpRealObjectConstructionTemplate.RotInertiaClampFactor = 0.0f;     // +0x34
    }

    // The CreateParms inputs BuildPartIVP_Real and FUN_0628a510 copy. Both also store an
    // unwritten stack float at +0x48; the port keeps the constructor's 0.
    void PhySys_FillTemplateDamping(IVP_RealObjectConstructionTemplate& vpRealObjectConstructionTemplate, PhySys::CreateParms const& parms)
    {
        vpRealObjectConstructionTemplate.MassInput = parms.mass;                        // +0x1c <- +0x00
        vpRealObjectConstructionTemplate.SpeedDampInput = parms.linearDamping;          // +0x38 <- +0x04
        vpRealObjectConstructionTemplate.RotSpeedDampInputX = parms.angularDamping.x;  // +0x3c <- +0x08
        vpRealObjectConstructionTemplate.RotSpeedDampInputY = parms.angularDamping.y;  // +0x40 <- +0x0c
        vpRealObjectConstructionTemplate.RotSpeedDampInputZ = parms.angularDamping.z;  // +0x44 <- +0x10
    }

    // FUN_06289100, retail's BuildPartIVP_Real (cdecl).
    void PhySys_BuildPartIVP_Real(CObject* object, PhyArch::Part const* part, PhySys::CreateParms const& parms)
    {
        if (part->m_Surface == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PhySysSource, 0x215,
                  "BuildPartIVP_Real(): No surface input for part_arch");
            return;
        }

        object->m_PhyPart = part;
        object->m_SurfaceManager = new PhySys::CPhySurfaceManager(part->m_Surface, object);
        // The collision state manager, unconditionally.
        object->m_CollisionStateMgr = new PhySys::CPhyCollisionStateManager(object);

        IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
        vpRealObjectConstructionTemplate.set_short_name(parms.name);
        PhySys_FillTemplateDamping(vpRealObjectConstructionTemplate, parms);
        vpRealObjectConstructionTemplate.FlagsHi = parms.physicalUnmoveable;           // +0x0c <- +0x1c

        // Outside single player the mass centre is pinned to the object origin: an identity
        // matrix becomes the template's override.
        IVP_U_Matrix comOverride;
        if (!SinglePlayer())
        {
            memset(&comOverride, 0, sizeof(comOverride));
            comOverride.rows[0].k[0] = 1.0f;
            comOverride.rows[1].k[1] = 1.0f;
            comOverride.rows[2].k[2] = 1.0f;
            vpRealObjectConstructionTemplate.OptionalComOverride = &comOverride;
        }

        if (parms.hasInertia != 0)
            PhySys_FillTemplateInertia(vpRealObjectConstructionTemplate, parms.inertia);

        // A miss only reports.
        std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(parms.systemID);
        if (systemIt == g_PhysicalSystems.end())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PhySysSource, 0x211,
                  "Tried to create physics before Ipion was initialized.");
            return;
        }
        systemIt->second.CreatePolygonBody(object, &vpRealObjectConstructionTemplate);
    }

    // The part-map entry {part id, instance, not a shield part} BuildIVP_Real and its walk
    // append.
    void PhySys_AppendPart(CObject* object, unsigned partID, long instance)
    {
        PartMapEntry entry;
        entry.partID = partID;
        entry.engineInstanceID = instance;
        entry.shieldPart = 0;
        object->m_PartMap.push_back(entry);
    }

    // FUN_06288b30 (cdecl): one engine instance of BuildIVP_Real's walk. A free ('!fxd') part
    // becomes an object of its own; any other instance stays with Owner. Then the instance's
    // children, owned by whichever of the two it went to.
    void PhySys_BuildInstanceIVP_Real(CObject* owner, long instance, PhySys::CreateParms const& parms)
    {
        IEngine* const engine = DALib::g_Engine;

        // The part id is the CRC half of the instance name.
        NameKey name;
        engine->GetInstanceName(&name, instance);
        unsigned const partID = name.crc;

        PhyArch::Part const* const part = owner->m_Archetype->GetPhyPart(partID);
        CObject* recursionOwner = owner;
        if (part != nullptr && part->m_NotFixed == 0)
        {
            CObject* const newObject = CObject::Alloc(CObject::CLASS_OBJECT);   // Alloc(1)
            newObject->Open(owner->m_Archetype);                                 // vtbl +0x4c
            engine->SetInstanceTransform(instance, newObject); // IEngine +0x70
            PhySys_SetInstanceObject(instance, newObject);                     // IEngine +0x7c
            PhySys_AppendPart(newObject, partID, instance);                    // FUN_0628f700
            PhySys_BuildPartIVP_Real(newObject, part, parms);                  // FUN_06289100
            PhySys::AttachGolemController(newObject, parms);                   // FUN_06288e60
            recursionOwner = newObject;
        }
        else
        {
            PhySys_SetInstanceObject(instance, owner);
            PhySys_AppendPart(owner, partID, instance);
        }

        for (long child = PhySys_RelatedInstance(instance, 1, -1); child != -1;
             child = PhySys_RelatedInstance(instance, 1, child))
        {
            PhySys_BuildInstanceIVP_Real(recursionOwner, child, parms);
        }
    }
} // namespace

// ============================================================================
// PhySys::BuildIVP_Real
// ============================================================================

// FUN_06288970
void __cdecl PhySys::BuildIVPReal(CObject* object, CreateParms const& parms)
{
    long const instance = object->m_EngineInstanceID;

    PhySys_SetInstanceObject(instance, object);

    // The root part id, registered in the object's part map.
    NameKey name;
    DALib::g_Engine->GetInstanceName(&name, instance);
    PhySys_AppendPart(object, name.crc, instance);

    PhyArch::Part const* part = object->m_Archetype->GetPhyPart(name.crc);
    if (part == nullptr)
        part = PhyArch::GetDefaultPart();
    PhySys_BuildPartIVP_Real(object, part, parms);

    // No body, no children.
    if (object->m_BodyPtr == nullptr)
    {
        char const* const partName = TextOrEmpty(name.name);
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: BuildIVP_Real(): failed to create ivp_real for part (%s) in file (%s).",
              g_PhySysSource, 0x27a, partName, object->m_Archetype->m_DAArchetype.m_Value);
        return;
    }

    // The child parts get a copy without physicalUnmoveable, with the golem-child (golem) or
    // default (merged) mass and damping.
    CreateParms childParms = parms;
    childParms.physicalUnmoveable = 0;
    if (parms.type == PhySys::ANIM_TECHNIQUE_GOLEM)
    {
        childParms.mass = g_GolemChildMass;
        childParms.linearDamping = g_GolemChildLinearDamp;
        childParms.angularDamping.x = g_GolemChildAngularDamp.x;
        childParms.angularDamping.y = g_GolemChildAngularDamp.y;
        childParms.angularDamping.z = g_GolemChildAngularDamp.z;
    }
    else if (parms.type == PhySys::ANIM_TECHNIQUE_MERGED)
    {
        childParms.mass = 1.0f;
        childParms.linearDamping = g_DefaultLinearDamping;
        childParms.angularDamping.x = g_DefaultAngularDamping.x;
        childParms.angularDamping.y = g_DefaultAngularDamping.y;
        childParms.angularDamping.z = g_DefaultAngularDamping.z;
    }

    for (long child = PhySys_RelatedInstance(instance, 1, -1); child != -1;
         child = PhySys_RelatedInstance(instance, 1, child))
    {
        PhySys_BuildInstanceIVP_Real(object, child, childParms);
    }

    if (parms.enableCollisions != 0)
        object->EnableCollisionsR(true);
}

// ============================================================================
// PhySys::BuildIVP_Sphere
// ============================================================================

// FUN_06289370
void __cdecl PhySys::BuildIVPSphere(CObject* object, float radius, CreateParms const& parms)
{
    IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
    vpRealObjectConstructionTemplate.set_short_name(parms.name);

    vpRealObjectConstructionTemplate.MassInput = parms.mass;                        // +0x1c <- +0x00
    vpRealObjectConstructionTemplate.FlagsHi = parms.physicalUnmoveable;           // +0x0c <- +0x1c
    vpRealObjectConstructionTemplate.SpeedDampInput = parms.linearDamping;          // +0x38 <- +0x04
    vpRealObjectConstructionTemplate.RotSpeedDampInputX = parms.angularDamping.x;  // +0x3c <- +0x08
    vpRealObjectConstructionTemplate.RotSpeedDampInputY = parms.angularDamping.y;  // +0x40 <- +0x0c
    vpRealObjectConstructionTemplate.RotSpeedDampInputZ = parms.angularDamping.z;  // +0x44 <- +0x10
    // Retail stores an unwritten stack float at +0x48; the port keeps the constructor's zero.

    // No miss test: a miss builds into the map head node's unconstructed storage (retail
    // quirk, see PhySys_FindSystem).
    CPhysicalSystem& system = PhySys_FindSystem(parms.systemID);

    if (vpRealObjectConstructionTemplate.Material == nullptr)
        vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;

    IVP_Ball* const body = system.CreateBallBody(object->m_WorldPosition, object->m_Orientation, radius, &vpRealObjectConstructionTemplate);
    object->m_BodyPtr = body;
    object->m_PhysicsSystemID = system.m_SystemID;
    body->client_data = object;

    // With enableCollisions and a body, a collision state manager, enabled immediately.
    if (parms.enableCollisions != 0 && object->m_BodyPtr != nullptr)
    {
        CPhyCollisionStateManager* const manager = new CPhyCollisionStateManager(object);
        object->m_CollisionStateMgr = manager;
        manager->EnableCollisions(true, true);
    }

    PhySys_SetInstanceObject(object->m_EngineInstanceID, object);
}

// ============================================================================
// PhySys::Attach / Detach
// ============================================================================
//
// The recursive helpers of this cluster pass their arguments on the stack.
// The two IVP calls are
//   FUN_06343700(ParentBody, ChildBody, -1.0f) -- IVP_Merge_Object_Into_Core (Attach / weld);
//   FUN_06343940(Body, &Template)              -- IVP_Split_Object_From_Core.

// Types and helpers local to this file.
namespace
{
    // The {object, desired collision state} records Attach / Detach save while they pull a
    // subtree apart.
    using CollisionSaveList = std::vector<std::pair<CObject*, bool>>;

    // FUN_06284a90 (cdecl). Also inlined with the same shape in FUN_06284ae0, FUN_06284bc0 and
    // PhySys::Attach.
    void PhySys_LinkBodies(CObject* parent, CObject* child)
    {
        IVP_Real_Object* const parentBody = parent->m_BodyPtr;
        if (parentBody == nullptr)
            return;
        IVP_Real_Object* const childBody = child->m_BodyPtr;
        if (childBody == nullptr)
            return;

        strncpy(childBody->name, parentBody->name, 8);

        IVP_Merge_Object_Into_Core(parentBody, childBody, -1.0f);

        child->m_PhysicsControlMode = PhySys::ANIM_TECHNIQUE_MERGED;
    }

    // FUN_062847e0 (cdecl): detach Object's body from the core it shares, with DetachParms as
    // the new core's mass / damping / inertia.
    void PhySys_DetachBody(CObject* object, PhySys::DetachParms const& parms)
    {
        IVP_Real_Object* const body = object->m_BodyPtr;
        if (body != nullptr)
        {
            // Named only for a non-empty name.
            IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
            if (parms.name[0] != 0)
                vpRealObjectConstructionTemplate.set_short_name(parms.name);

            // Retail stores an unwritten stack float at +0x30 and +0x48; the port keeps the
            // constructor's values.
            vpRealObjectConstructionTemplate.MassInput = parms.mass;                            // +0x1c <- +0x18
            if (parms.hasInertia != 0)
                PhySys_FillTemplateInertia(vpRealObjectConstructionTemplate, parms.inertia);    // +0x20..+0x34

            vpRealObjectConstructionTemplate.SpeedDampInput = parms.linearDamping;              // +0x38 <- +0x00
            vpRealObjectConstructionTemplate.RotSpeedDampInputX = parms.angularDamping.x;       // +0x3c <- +0x04
            vpRealObjectConstructionTemplate.RotSpeedDampInputY = parms.angularDamping.y;       // +0x40 <- +0x08
            vpRealObjectConstructionTemplate.RotSpeedDampInputZ = parms.angularDamping.z;       // +0x44 <- +0x0c
            vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;                       // +0x18 <- DAT_063fc0bc
            vpRealObjectConstructionTemplate.FlagsHi = 0;                                       // +0x0c

            // A ball (object_type 3) keeps its radius.
            if (body->object_type == IVP_BALL)
                vpRealObjectConstructionTemplate.ExtraRadius = body->extra_radius;

            IVP_Split_Object_From_Core(body, &vpRealObjectConstructionTemplate);
        }

        object->m_PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
    }

    // FUN_06284ae0 (cdecl): walk ObjId's children; an instance of another object (not null,
    // not PrevRef) is linked onto NewParent and becomes PrevRef for its own subtree, any other
    // instance is descended into with PrevRef unchanged.
    void PhySys_ReparentSubtree(long objID, CObject* newParent, CObject* prevRef)
    {
        if (objID == -1)
            return;

        for (long childID = PhySys_RelatedInstance(objID, 1, -1); childID != -1;
             childID = PhySys_RelatedInstance(objID, 1, childID))
        {
            CObject* const childObject = PhySys_InstanceObject(childID);
            if (childObject != nullptr && childObject != prevRef)
            {
                PhySys_LinkBodies(newParent, childObject);
                PhySys_ReparentSubtree(childID, newParent, childObject);
            }
            else
            {
                PhySys_ReparentSubtree(childID, newParent, prevRef);
            }
        }
    }

    // FUN_06284bc0 (cdecl): the direct children of Container's instance (the id is read once),
    // each linked onto NewParent unless it is Container's own (or nobody's), then
    // PhySys_ReparentSubtree below it. Caller: PhySys_SplitInstance with NewParent ==
    // Container.
    void PhySys_LinkAllDirectChildren(CObject* newParent, CObject* container)
    {
        long const objID = container->m_EngineInstanceID;
        if (objID == -1)
            return;

        for (long childID = PhySys_RelatedInstance(objID, 1, -1); childID != -1;
             childID = PhySys_RelatedInstance(objID, 1, childID))
        {
            CObject* const childObject = PhySys_InstanceObject(childID);
            if (childObject != nullptr && childObject != container)
            {
                PhySys_LinkBodies(newParent, childObject);
                PhySys_ReparentSubtree(childID, newParent, childObject);
            }
            else
            {
                PhySys_ReparentSubtree(childID, newParent, container);
            }
        }
    }

    // FUN_06284690 (cdecl): walk ObjId's children. Every instance of another object (not null,
    // not Ref) has its desired collision state saved, its collisions switched off and its body
    // detached with default parms, and becomes Ref for its own subtree; any other instance is
    // descended into with Ref unchanged.
    void PhySys_DisableCollisionsAndDetachSubtree(long objID, CObject* ref, CollisionSaveList& saveList)
    {
        if (objID == -1)
            return;

        for (long childID = PhySys_RelatedInstance(objID, 1, -1); childID != -1;
             childID = PhySys_RelatedInstance(objID, 1, childID))
        {
            CObject* const childObject = PhySys_InstanceObject(childID);
            if (childObject != nullptr && childObject != ref)
            {
                // False without a body. The collision manager itself is not tested.
                bool const desired = (childObject->m_BodyPtr != nullptr)
                    ? childObject->m_CollisionStateMgr->GetDesiredCollisionState()
                    : false;
                saveList.push_back(std::make_pair(childObject, desired));

                if (childObject->m_BodyPtr != nullptr)
                    childObject->m_CollisionStateMgr->EnableCollisions(false, true);

                // Retail leaves the unread bytes of the defaults unwritten; the port zeroes
                // them.
                PhySys::DetachParms defaults = {};
                defaults.linearDamping = PhySys::g_DefaultLinearDamping;
                defaults.angularDamping = PhySys::g_DefaultAngularDamping;
                defaults.name[0] = 0;
                defaults.mass = 1.0f;
                defaults.hasInertia = 0;
                defaults.inertia.x = 0.0f;
                defaults.inertia.y = 0.0f;
                defaults.inertia.z = 0.0f;
                PhySys_DetachBody(childObject, defaults);

                PhySys_DisableCollisionsAndDetachSubtree(childID, childObject, saveList);
            }
            else
            {
                PhySys_DisableCollisionsAndDetachSubtree(childID, ref, saveList);
            }
        }
    }

    // The restore loop Attach and Detach inline: every saved object that has a body gets its
    // saved state back, immediately.
    void PhySys_RestoreCollisionStates(CollisionSaveList const& saveList)
    {
        for (size_t index = 0; index < saveList.size(); ++index)
        {
            CObject* const saved = saveList[index].first;
            if (saved->m_BodyPtr != nullptr)
                saved->m_CollisionStateMgr->EnableCollisions(saveList[index].second, true);
        }
    }
} // namespace

// FUN_06284ca0. Child's subtree is pulled apart (collision states saved), Child is linked onto
// Parent, then every other object hanging off Child's instance, and the saved collision states
// come back.
void __cdecl PhySys::Attach(CObject* parent, CObject* child)
{
    CollisionSaveList saveList;
    PhySys_DisableCollisionsAndDetachSubtree(child->m_EngineInstanceID, child, saveList);

    PhySys_LinkBodies(parent, child);

    long const childID = child->m_EngineInstanceID;
    if (childID != -1)
    {
        for (long belowID = PhySys_RelatedInstance(childID, 1, -1); belowID != -1;
             belowID = PhySys_RelatedInstance(childID, 1, belowID))
        {
            CObject* const belowObject = PhySys_InstanceObject(belowID);
            if (belowObject != nullptr && belowObject != child)
            {
                PhySys_LinkBodies(parent, belowObject);
                PhySys_ReparentSubtree(belowID, parent, belowObject);
            }
            else
            {
                PhySys_ReparentSubtree(belowID, parent, child);
            }
        }
    }

    PhySys_RestoreCollisionStates(saveList);
}

// FUN_06284910. Mode 2 (welded): pull the subtree apart, detach the body with Parms, re-link
// everything below Object onto Object, restore the collision states. Mode 1 (golem): delete
// the controller. Every mode ends at 0.
void __cdecl PhySys::Detach(CObject* object, DetachParms const& parms)
{
    if (object->m_PhysicsControlMode == PhySys::ANIM_TECHNIQUE_MERGED)
    {
        CollisionSaveList saveList;
        PhySys_DisableCollisionsAndDetachSubtree(object->m_EngineInstanceID, object, saveList);

        PhySys_DetachBody(object, parms);

        long const objID = object->m_EngineInstanceID;
        if (objID != -1)
        {
            for (long belowID = PhySys_RelatedInstance(objID, 1, -1); belowID != -1;
                 belowID = PhySys_RelatedInstance(objID, 1, belowID))
            {
                CObject* const belowObject = PhySys_InstanceObject(belowID);
                if (belowObject != nullptr && belowObject != object)
                {
                    PhySys_LinkBodies(object, belowObject);
                    PhySys_ReparentSubtree(belowID, object, belowObject);
                }
                else
                {
                    PhySys_ReparentSubtree(belowID, object, object);
                }
            }
        }

        PhySys_RestoreCollisionStates(saveList);
        object->m_PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
        return;
    }

    if (object->m_PhysicsControlMode == PhySys::ANIM_TECHNIQUE_GOLEM)
    {
        IVP_Controller* const controller = object->m_GolemController;
        if (controller != nullptr)
            delete controller;
        object->m_GolemController = nullptr;
    }

    object->m_PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
}

// FUN_06345450: the body's virtual scalar deleting destructor, null-tested. Retail calls it
// with the object's old body pointer, after the field is cleared. Shared by DeactivatePhysics
// and UnMakePhysicalR (FUN_0628a7d0), which releases only the body (no controller or collision
// state manager).
void CmnPhySys::PhySys_DeleteBody(IVP_Real_Object* body)
{
    // ~IVP_Object is virtual, so this dispatches to IVP_Polygon / IVP_Ball as the vtable call
    // does.
    if (body != nullptr)
    {
        delete body;
    }
}

// Helpers local to this file.
namespace
{
    void PhySys_ReleaseBody(CObject* object)
    {
        IVP_Real_Object* const body = object->m_BodyPtr;
        object->m_BodyPtr = nullptr;
        object->m_PhysicsSystemID = 0;
        PhySys_DeleteBody(body);
    }
} // namespace

void __cdecl PhySys::DeactivatePhysics(CObject* object)
{
    // FUN_06285350. No null test on Object.

    // The golem / remote controller; cleared either way.
    IVP_Controller* const controller = object->m_GolemController;
    if (controller != nullptr)
        delete controller;
    object->m_GolemController = nullptr;

    CPhyCollisionStateManager* const manager = object->m_CollisionStateMgr;
    if (manager != nullptr)
        delete manager;
    object->m_CollisionStateMgr = nullptr;

    // Only with a body are m_BodyPtr / m_PhysicsSystemID cleared.
    IVP_Real_Object* const body = object->m_BodyPtr;
    if (body != nullptr)
    {
        object->m_BodyPtr = nullptr;
        object->m_PhysicsSystemID = 0;
        PhySys_DeleteBody(body);
    }

    IVP_SurfaceManager* const surfaceManager = object->m_SurfaceManager;
    if (surfaceManager != nullptr)
        delete surfaceManager;
    object->m_SurfaceManager = nullptr;
}

// Helpers local to this file.
namespace
{
    // FUN_06285490 (cdecl Object, Instance), the companion DeactivatePhysicsR calls when a child
    // instance belongs to Object itself.
    // A child object other than Object gets the inlined DeactivatePhysics body and is
    // recursed into with its own instance; a child that is Object itself is recursed into with the
    // raw child instance. Neither the engine nor the child object is tested.
    void PhySys_DeactivatePhysicsSelfLoop(CObject* object, long instance)
    {
        for (long child = PhySys_RelatedInstance(instance, 1, -1); child != -1;
             child = PhySys_RelatedInstance(instance, 1, child))
        {
            CObject* const childObject = PhySys_InstanceObject(child);
            if (childObject != object)
            {
                PhySys::DeactivatePhysics(childObject);
                PhySys_DeactivatePhysicsSelfLoop(childObject, childObject->m_EngineInstanceID);
            }
            else
            {
                PhySys_DeactivatePhysicsSelfLoop(childObject, child);
            }
        }
    }
} // namespace

// FUN_062853c0. The inlined DeactivatePhysics body on Object, then every child instance: a
// child object other than Object goes through DeactivatePhysicsR, Object itself through
// FUN_06285490 with the child instance. Nothing is tested.
void __cdecl PhySys::DeactivatePhysicsR(CObject* object)
{
    DeactivatePhysics(object);

    long const instance = object->m_EngineInstanceID;
    for (long child = PhySys_RelatedInstance(instance, 1, -1); child != -1;
         child = PhySys_RelatedInstance(instance, 1, child))
    {
        CObject* const childObject = PhySys_InstanceObject(child);
        if (childObject == object)
            PhySys_DeactivatePhysicsSelfLoop(childObject, child);
        else
            DeactivatePhysicsR(childObject);
    }
}

// ============================================================================
// ReMakePhysicalR / UnMakePhysicalR
// ============================================================================

// Helpers local to this file.
namespace
{
    void PhySys_ReMakeInstance(CObject* owner, long instance, PhySys::CreateParms const& parms);

    // FUN_0628a510 (cdecl): a new body for an object that keeps its surface manager (or a
    // ball of Radius without one), in Parms' system, then the same for every other object
    // hanging off its instance tree.
    void PhySys_ReMakeBody(CObject* object, PhySys::CreateParms const& parms, float radius)
    {
        IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
        vpRealObjectConstructionTemplate.set_short_name(parms.name);
        // FlagsHi is 0 here (the build paths copy physicalUnmoveable instead).
        PhySys_FillTemplateDamping(vpRealObjectConstructionTemplate, parms);
        vpRealObjectConstructionTemplate.FlagsHi = 0;
        if (parms.hasInertia != 0)
            PhySys_FillTemplateInertia(vpRealObjectConstructionTemplate, parms.inertia);

        // A miss is not tested (retail quirk, see PhySys_FindSystem).
        CPhysicalSystem& system = PhySys_FindSystem(parms.systemID);

        if (object->m_SurfaceManager != nullptr)
        {
            system.CreatePolygonBody(object, &vpRealObjectConstructionTemplate);
        }
        else
        {
            if (vpRealObjectConstructionTemplate.Material == nullptr)
                vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;
            IVP_Ball* const body = system.CreateBallBody(object->m_WorldPosition, object->m_Orientation, radius, &vpRealObjectConstructionTemplate);
            object->m_BodyPtr = body;
            object->m_PhysicsSystemID = system.m_SystemID;
            body->client_data = object;
        }

        long const instance = object->m_EngineInstanceID;
        for (long child = PhySys_RelatedInstance(instance, 1, -1); child != -1;
             child = PhySys_RelatedInstance(instance, 1, child))
        {
            PhySys_ReMakeInstance(object, child, parms);
        }
    }

    // FUN_0628a700 (cdecl): an instance that belongs to another object rebuilds that object
    // (as a ball of radius 0 if it has no surface manager) and re-attaches it to Owner's root;
    // an instance of Owner (or of nobody) is descended into.
    void PhySys_ReMakeInstance(CObject* owner, long instance, PhySys::CreateParms const& parms)
    {
        CObject* const child = PhySys_InstanceObject(instance);
        if (child != nullptr && child != owner)
        {
            PhySys_ReMakeBody(child, parms, 0.0f);
            CObject* const root = PhySys_InstanceObject(GetRoot(owner->m_EngineInstanceID));
            PhySys::Attach(root, child);
            // No test on the manager.
            if (parms.enableCollisions != 0)
                child->m_CollisionStateMgr->EnableCollisions(true, true);
            return;
        }

        for (long below = PhySys_RelatedInstance(instance, 1, -1); below != -1;
             below = PhySys_RelatedInstance(instance, 1, below))
        {
            PhySys_ReMakeInstance(owner, below, parms);
        }
    }
} // namespace

// FUN_0628a4e0
void __cdecl PhySys::ReMakePhysicalR(CObject* object, CreateParms const& parms, float radius)
{
    PhySys_ReMakeBody(object, parms, radius);
    if (parms.enableCollisions != 0)
        object->EnableCollisionsR(true);
}

// Helpers local to this file.
namespace
{
    // FUN_0628a8b0 (cdecl Owner, Instance): walks the instances below Instance that still resolve
    // to Owner (or to no CObject). An instance that resolves to a different CObject has that
    // object's body released, and the walk continues rooted at it. Nothing is tested but the user
    // data.
    void PhySys_UnMakePhysicalWalk(CObject* owner, long instance)
    {
        CObject* const owning = PhySys_InstanceObject(instance);
        if (owning == nullptr || owning == owner)
        {
            for (long child = PhySys_RelatedInstance(instance, 1, -1); child != -1;
                 child = PhySys_RelatedInstance(instance, 1, child))
            {
                PhySys_UnMakePhysicalWalk(owner, child);
            }
            return;
        }

        PhySys_ReleaseBody(owning);

        // Its own instance, re-read every step.
        if (owning->m_EngineInstanceID == -1)
            return;
        for (long child = PhySys_RelatedInstance(owning->m_EngineInstanceID, 1, -1); child != -1;
             child = PhySys_RelatedInstance(owning->m_EngineInstanceID, 1, child))
        {
            PhySys_UnMakePhysicalWalk(owning, child);
        }
    }
} // namespace

// FUN_0628a7d0. FUN_0628a990 is an instruction-identical copy, called for a child owned by
// another object; the port recurses into this function instead. Object is not tested.
void __cdecl PhySys::UnMakePhysicalR(CObject* object)
{
    PhySys_ReleaseBody(object);

    // The instance is re-read every step.
    if (object->m_EngineInstanceID == -1)
        return;
    for (long child = PhySys_RelatedInstance(object->m_EngineInstanceID, 1, -1); child != -1;
         child = PhySys_RelatedInstance(object->m_EngineInstanceID, 1, child))
    {
        CObject* const owning = PhySys_InstanceObject(child);
        if (owning != nullptr && owning != object)
        {
            PhySys::UnMakePhysicalR(owning);
            continue;
        }

        // Otherwise each of the child's own children through FUN_0628a8b0.
        for (long grandchild = PhySys_RelatedInstance(child, 1, -1); grandchild != -1;
             grandchild = PhySys_RelatedInstance(child, 1, grandchild))
        {
            PhySys_UnMakePhysicalWalk(object, grandchild);
        }
    }
}

// Helpers local to this file.
namespace
{
    // FUN_0628a0c0 (cdecl): DetachInstance's sub-part branch. Instance becomes a new object of
    // Owner's archetype with a polygon body of its own part, takes along every part-map entry and
    // instance below it, and inherits Owner's velocity.
    CObject* PhySys_SplitInstance(CObject* owner, long instance, PhySys::DetachParms const& parms)
    {
        IEngine* const engine = DALib::g_Engine;

        CObject* const newObject = CObject::Alloc(CObject::CLASS_OBJECT);
        engine->SetInstanceTransform(instance, newObject);
        newObject->Open(owner->m_Archetype);

        // The part of Instance, or the default part.
        NameKey name;
        engine->GetInstanceName(&name, instance);
        PhyArch::Part const* part = owner->m_Archetype->GetPhyPart(name.crc);
        if (part == nullptr)
            part = PhyArch::GetDefaultPart();

        // No surface test here (BuildPartIVP_Real has one).
        newObject->m_PhyPart = part;
        newObject->m_SurfaceManager = new PhySys::CPhySurfaceManager(part->m_Surface, newObject);
        newObject->m_CollisionStateMgr = new PhySys::CPhyCollisionStateManager(newObject);

        // Retail stores an unwritten stack float at +0x48 (and +0x30 with an inertia); the port
        // keeps the constructor's values.
        IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
        vpRealObjectConstructionTemplate.FlagsHi = 0;                                          // +0x0c
        vpRealObjectConstructionTemplate.MassInput = parms.mass;                               // +0x1c <- +0x18
        vpRealObjectConstructionTemplate.SpeedDampInput = parms.linearDamping;                 // +0x38 <- +0x00
        vpRealObjectConstructionTemplate.RotSpeedDampInputX = parms.angularDamping.x;          // +0x3c <- +0x04
        vpRealObjectConstructionTemplate.RotSpeedDampInputY = parms.angularDamping.y;          // +0x40 <- +0x08
        vpRealObjectConstructionTemplate.RotSpeedDampInputZ = parms.angularDamping.z;          // +0x44 <- +0x0c
        vpRealObjectConstructionTemplate.set_short_name(parms.name);                           // +0x10
        if (parms.hasInertia != 0)
            PhySys_FillTemplateInertia(vpRealObjectConstructionTemplate, parms.inertia);       // +0x20..+0x34 <- +0x20..+0x28

        // Owner's system; a miss is not tested (retail quirk, see PhySys_FindSystem).
        PhySys_FindSystem(owner->m_PhysicsSystemID).CreatePolygonBody(newObject, &vpRealObjectConstructionTemplate);

        PhySys_SetInstanceObject(instance, newObject);

        // Every instance below Instance (relation 0) that Owner owned now belongs to New.
        for (long below = PhySys_RelatedInstance(instance, 0, -1); below != -1;
             below = PhySys_RelatedInstance(instance, 0, below))
        {
            if (PhySys_InstanceObject(below) == owner)
                PhySys_SetInstanceObject(below, newObject);
        }

        // The part-map entries under Instance move to New, in order.
        std::vector<PartMapEntry>::iterator entry = owner->m_PartMap.begin();
        while (entry != owner->m_PartMap.end())
        {
            if (IsDescendant(instance, entry->engineInstanceID))
            {
                newObject->m_PartMap.push_back(*entry);
                entry = owner->m_PartMap.erase(entry);
            }
            else
            {
                ++entry;
            }
        }

        PhySys_LinkAllDirectChildren(newObject, newObject);

        if (PhySys::GetCollisionState(owner) && newObject->m_BodyPtr != nullptr)
            newObject->m_CollisionStateMgr->EnableCollisions(true, true);

        PhySys::AddToVelocity(newObject, PhySys::GetVelocity(owner));
        return newObject;
    }
} // namespace

// ---- Instance detach helpers ----
// Callers: CNonPhysAttachment::Disconnect, CPhysAttachment::Disconnect, CArchGroup::Destroy.
// Retail has no null guards in either function.

// FUN_0628a410
void __cdecl DetachInstanceInPlace(long instanceID)
{
    long const parentID = PhySys_InstanceParent(instanceID);
    DALib::g_Engine->DestroyJoint(parentID, instanceID);
    CObject* const owner = PhySys_InstanceObject(instanceID);

    if (owner->m_EngineInstanceID == instanceID)
    {
        owner->Release();
        return;
    }

    // A sub-part: erase every m_PartMap entry whose instance descends from it, then destroy the
    // instance.
    std::vector<PartMapEntry>::iterator entry = owner->m_PartMap.begin();
    while (entry != owner->m_PartMap.end())
    {
        if (IsDescendant(instanceID, entry->engineInstanceID))
            entry = owner->m_PartMap.erase(entry);
        else
            ++entry;
    }
    DALib::g_Engine->DestroyInstance(instanceID);
}

// FUN_0628a050
CObject* __cdecl DetachInstance(long instanceID, PhySys::DetachParms const& parms)
{
    long const parentID = PhySys_InstanceParent(instanceID);
    DALib::g_Engine->DestroyJoint(parentID, instanceID);
    CObject* const owner = PhySys_InstanceObject(instanceID);
    if (owner->m_EngineInstanceID == instanceID)
    {
        PhySys::Detach(owner, parms);
        return owner;
    }
    // A sub-part is split into a new object.
    return PhySys_SplitInstance(owner, instanceID, parms);
}
