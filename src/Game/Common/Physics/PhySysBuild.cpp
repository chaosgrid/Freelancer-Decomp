// PhySys body construction: builds Ipion bodies from an object's parts, attaches and detaches
// them, and deactivates, remakes or splits them.
//
// Also the CPhySurfaceManager and CRaySolverMaskedSurface that hide the ledges of detached
// parts. Other PhySys source files are listed in PhySys.cpp.
//
// Retail: Common.dll, Common\physys.cpp and Common\PhyObj.cpp.

#include "PhySysInternal.h"
#include "Common/Hierarchy.h"
#include "Common/PhyCollisionStateManager.h"
#include "Port/TextOrEmpty.h"

using namespace CmnPhySys;

// ============================================================================
// PhySys::CPhySurfaceManager / PhySys::CRaySolverMaskedSurface
// ============================================================================
//
// CPhySurfaceManager is the surface manager of every polygon body PhySys builds:
// IVP_SurfaceManager_Polygon over the part's compact surface plus the owning CObject.
// PhySys_BuildPartIVP_Real and PhySys_SplitInstance create it.
//
// The three overrides hide the ledges of parts that are no longer attached: a ledge's client
// data is its part id, and a ledge survives only while m_Owner->PartToInst(part id) != -1.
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

        // Retail: 0x06289340
        ~CPhySurfaceManager() override {}

        void get_all_ledges_within_radius(const float* center3, float radius, void* param3,
                                          void* param4, void* param5,
                                          IVP_SurfaceManager_OutList* outList) override;
        void get_all_terminal_ledges(IVP_SurfaceManager_OutList* outList) override;
        void insert_all_ledges_hitting_ray(IVP_Ray_Solver* raySolver, IVP_Real_Object* realObject) override;

        CObject* GetOwner() const { return m_Owner; }

    private:
        CObject* m_Owner;
    };

    // The ray solver CPhySurfaceManager::insert_all_ledges_hitting_ray builds on the stack: it
    // skips the ledges of detached parts.
    class CRaySolverMaskedSurface : public IVP_Ray_Solver_Os  // retail: RaySolver_MaskedSurface
    {
    public:
        CRaySolverMaskedSurface(IVP_Ray_Solver* raySolver, IVP_Real_Object* objectValue, CPhySurfaceManager* inManager)
            : IVP_Ray_Solver_Os(raySolver, objectValue)
            , m_Manager(inManager)
        {
        }

        int check_ray_against_compact_ledge_os(const IVP_Compact_Ledge* ledge) override;

    private:
        CPhySurfaceManager* m_Manager;
    };
}

// Helpers local to this file.
namespace
{
    // Whether the ledge's part is still attached: owner->PartToInst(ledge's part id) != -1.
    bool PhySys_LedgeIsAttached(CObject const* owner, IVP_Compact_Ledge const* ledge)
    {
        return owner->PartToInst((unsigned)ledge->ClientData) != -1;
    }

    // The filter of get_all_ledges_within_radius and get_all_terminal_ledges: walk the list
    // from the back and close up every detached ledge in place.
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
// Retail: 0x06285f10
void PhySys::CPhySurfaceManager::get_all_ledges_within_radius(const float* center3, float radius, void* param3,
                                                             void* param4, void* param5,
                                                             IVP_SurfaceManager_OutList* outList)
{
    IVP_SurfaceManager_Polygon::get_all_ledges_within_radius(center3, radius, param3, param4, param5, outList);
    PhySys_DropDetachedLedges(m_Owner, outList);
}

// The base query, then the filter.
// Retail: 0x06285fa0
void PhySys::CPhySurfaceManager::get_all_terminal_ledges(IVP_SurfaceManager_OutList* outList)
{
    IVP_SurfaceManager_Polygon::get_all_terminal_ledges(outList);
    PhySys_DropDetachedLedges(m_Owner, outList);
}

// Instead of the base's plain IVP_Ray_Solver_Os, a masked one over this manager's surface.
// Retail: 0x06285e80
void PhySys::CPhySurfaceManager::insert_all_ledges_hitting_ray(IVP_Ray_Solver* raySolver, IVP_Real_Object* realObject)
{
    // The IVP base declares the slot with void* parameters (ivp_surman_polygon.h).
    CRaySolverMaskedSurface solver(raySolver, realObject, this);
    solver.check_ray_against_compact_surface(compact_surface);
}

// A ledge of a detached part reports no hit (0); any other goes to IVP_Ray_Solver_Os's test.
// Retail: 0x06285ec0
int PhySys::CRaySolverMaskedSurface::check_ray_against_compact_ledge_os(const IVP_Compact_Ledge* ledge)
{
    if (!PhySys_LedgeIsAttached(m_Manager->GetOwner(), ledge))
        return 0;
    return IVP_Ray_Solver_Os::check_ray_against_compact_ledge_os(ledge);
}

// Helpers local to this file.
namespace
{
    // The HasInertia block of the three template builders: an explicit inertia box replaces
    // the automatic one. The original copies the box as four floats, so the unused word after
    // InertiaBoxVector gets an uninitialised stack value; here it keeps the constructor's value.
    void PhySys_FillTemplateInertia(IVP_RealObjectConstructionTemplate& vpRealObjectConstructionTemplate, Vector const& inertia)
    {
        vpRealObjectConstructionTemplate.AutoCheckRotInertia = 0;
        vpRealObjectConstructionTemplate.InertiaBoxVector.x = inertia.x;
        vpRealObjectConstructionTemplate.InertiaBoxVector.y = inertia.y;
        vpRealObjectConstructionTemplate.InertiaBoxVector.z = inertia.z;
        vpRealObjectConstructionTemplate.RotInertiaClampFactor = 0.0f;
    }

    // The CreateParms inputs PhySys_BuildPartIVP_Real and PhySys_ReMakeBody copy. In the
    // original both also store an uninitialised stack float into the word after
    // RotSpeedDampInputZ; here it keeps the constructor's 0.
    void PhySys_FillTemplateDamping(IVP_RealObjectConstructionTemplate& vpRealObjectConstructionTemplate, PhySys::CreateParms const& parms)
    {
        vpRealObjectConstructionTemplate.MassInput = parms.Mass;
        vpRealObjectConstructionTemplate.SpeedDampInput = parms.LinearDamping;
        vpRealObjectConstructionTemplate.RotSpeedDampInputX = parms.AngularDamping.x;
        vpRealObjectConstructionTemplate.RotSpeedDampInputY = parms.AngularDamping.y;
        vpRealObjectConstructionTemplate.RotSpeedDampInputZ = parms.AngularDamping.z;
    }

    // retail: BuildPartIVP_Real
    // Retail: 0x06289100
    void PhySys_BuildPartIVP_Real(CObject* object, PhyArch::Part const* part, PhySys::CreateParms const& parms)
    {
        if (part->Surface == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PhySysSource, 0x215,
                  "BuildPartIVP_Real(): No surface input for part_arch");
            return;
        }

        object->PhyPart = part;
        object->SurfaceManager = new PhySys::CPhySurfaceManager(part->Surface, object);
        // The collision state manager, unconditionally.
        object->CollisionStateMgr = new PhySys::CPhyCollisionStateManager(object);

        IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
        vpRealObjectConstructionTemplate.set_short_name(parms.Name);
        PhySys_FillTemplateDamping(vpRealObjectConstructionTemplate, parms);
        vpRealObjectConstructionTemplate.FlagsHi = parms.PhysicalUnmoveable;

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

        if (parms.HasInertia != 0)
            PhySys_FillTemplateInertia(vpRealObjectConstructionTemplate, parms.Inertia);

        // A miss only reports.
        std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(parms.SystemID);
        if (systemIt == g_PhysicalSystems.end())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PhySysSource, 0x211,
                  "Tried to create physics before Ipion was initialized.");
            return;
        }
        systemIt->second.CreatePolygonBody(object, &vpRealObjectConstructionTemplate);
    }

    // The part-map entry {part id, instance, not a shield part} PhySys::BuildIVPReal and its
    // walk append.
    void PhySys_AppendPart(CObject* object, unsigned partID, long instance)
    {
        PartMapEntry entry;
        entry.PartID = partID;
        entry.EngineInstanceID = instance;
        entry.ShieldPart = 0;
        object->PartMap.push_back(entry);
    }

    // One engine instance of PhySys::BuildIVPReal's walk. A free ('!fxd') part becomes an
    // object of its own; any other instance stays with owner. Then the instance's children,
    // owned by whichever of the two it went to.
    // Retail: 0x06288b30
    void PhySys_BuildInstanceIVP_Real(CObject* owner, long instance, PhySys::CreateParms const& parms)
    {
        IEngine* const engine = DALib::g_Engine;

        // The part id is the CRC half of the instance name.
        NameKey name;
        engine->GetInstanceName(&name, instance);
        unsigned const partID = name.CRC;

        PhyArch::Part const* const part = owner->GetArchetype()->GetPhyPart(partID);
        CObject* recursionOwner = owner;
        if (part != nullptr && part->NotFixed == 0)
        {
            CObject* const newObject = CObject::Alloc(CObject::CLASS_OBJECT);
            newObject->Open(owner->GetArchetype());
            engine->SetInstanceTransform(instance, newObject);
            PhySys_SetInstanceObject(instance, newObject);
            PhySys_AppendPart(newObject, partID, instance);
            PhySys_BuildPartIVP_Real(newObject, part, parms);
            PhySys::AttachGolemController(newObject, parms);
            recursionOwner = newObject;
        }
        else
        {
            PhySys_SetInstanceObject(instance, owner);
            PhySys_AppendPart(owner, partID, instance);
        }

        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); child != -1;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
        {
            PhySys_BuildInstanceIVP_Real(recursionOwner, child, parms);
        }
    }
} // namespace

// ============================================================================
// PhySys::BuildIVPReal
// ============================================================================

// Retail: 0x06288970
void __cdecl PhySys::BuildIVPReal(CObject* object, CreateParms const& parms)
{
    long const instance = object->GetIndex();

    PhySys_SetInstanceObject(instance, object);

    // The root part id, registered in the object's part map.
    NameKey name;
    DALib::g_Engine->GetInstanceName(&name, instance);
    PhySys_AppendPart(object, name.CRC, instance);

    PhyArch::Part const* part = object->GetArchetype()->GetPhyPart(name.CRC);
    if (part == nullptr)
        part = PhyArch::GetDefaultPart();
    PhySys_BuildPartIVP_Real(object, part, parms);

    // No body, no children.
    if (object->BodyPtr == nullptr)
    {
        char const* const partName = TextOrEmpty(name.Name);
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: BuildIVP_Real(): failed to create ivp_real for part (%s) in file (%s).",
              g_PhySysSource, 0x27a, partName, object->GetArchetype()->DAArchetype.Value);
        return;
    }

    // The child parts get a copy without PhysicalUnmoveable, with the golem-child (golem) or
    // default (merged) mass and damping.
    CreateParms childParms = parms;
    childParms.PhysicalUnmoveable = 0;
    if (parms.Type == PhySys::ANIM_TECHNIQUE_GOLEM)
    {
        childParms.Mass = g_GolemChildMass;
        childParms.LinearDamping = g_GolemChildLinearDamp;
        childParms.AngularDamping.x = g_GolemChildAngularDamp.x;
        childParms.AngularDamping.y = g_GolemChildAngularDamp.y;
        childParms.AngularDamping.z = g_GolemChildAngularDamp.z;
    }
    else if (parms.Type == PhySys::ANIM_TECHNIQUE_MERGED)
    {
        childParms.Mass = 1.0f;
        childParms.LinearDamping = g_DefaultLinearDamping;
        childParms.AngularDamping.x = g_DefaultAngularDamping.x;
        childParms.AngularDamping.y = g_DefaultAngularDamping.y;
        childParms.AngularDamping.z = g_DefaultAngularDamping.z;
    }

    for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); child != -1;
         child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
    {
        PhySys_BuildInstanceIVP_Real(object, child, childParms);
    }

    if (parms.EnableCollisions != 0)
        object->EnableCollisionsR(true);
}

// ============================================================================
// PhySys::BuildIVPSphere
// ============================================================================

// Retail: 0x06289370
void __cdecl PhySys::BuildIVPSphere(CObject* object, float radius, CreateParms const& parms)
{
    IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
    vpRealObjectConstructionTemplate.set_short_name(parms.Name);

    vpRealObjectConstructionTemplate.MassInput = parms.Mass;
    vpRealObjectConstructionTemplate.FlagsHi = parms.PhysicalUnmoveable;
    vpRealObjectConstructionTemplate.SpeedDampInput = parms.LinearDamping;
    vpRealObjectConstructionTemplate.RotSpeedDampInputX = parms.AngularDamping.x;
    vpRealObjectConstructionTemplate.RotSpeedDampInputY = parms.AngularDamping.y;
    vpRealObjectConstructionTemplate.RotSpeedDampInputZ = parms.AngularDamping.z;
    // The original also stores an uninitialised stack float into the word after
    // RotSpeedDampInputZ; here it keeps the constructor's zero.

    // No miss test: a miss builds into the map head node's unconstructed storage (as in the
    // original, see PhySys_FindSystem).
    CPhysicalSystem& system = PhySys_FindSystem(parms.SystemID);

    if (vpRealObjectConstructionTemplate.Material == nullptr)
        vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;

    IVP_Ball* const body = system.CreateBallBody(object->GetPosition(), object->GetOrientation(), radius, &vpRealObjectConstructionTemplate);
    object->SetBody(body, system.SystemID);
    body->client_data = object;

    // With EnableCollisions and a body, a collision state manager, enabled immediately.
    if (parms.EnableCollisions != 0 && object->BodyPtr != nullptr)
    {
        CPhyCollisionStateManager* const manager = new CPhyCollisionStateManager(object);
        object->CollisionStateMgr = manager;
        manager->EnableCollisions(true, true);
    }

    PhySys_SetInstanceObject(object->GetIndex(), object);
}

// ============================================================================
// PhySys::Attach / Detach
// ============================================================================
//
// IVP_Merge_Object_Into_Core joins a body into its parent's core (attach / weld);
// IVP_Split_Object_From_Core gives a body a core of its own again.

// Types and helpers local to this file.
namespace
{
    // The {object, desired collision state} records Attach / Detach save while they pull a
    // subtree apart.
    using CollisionSaveList = std::vector<std::pair<CObject*, bool>>;

    // Merges child's body into parent's core under parent's collision group name. Nothing
    // happens unless both have a body.
    // Retail: 0x06284a90
    void PhySys_LinkBodies(CObject* parent, CObject* child)
    {
        IVP_Real_Object* const parentBody = parent->BodyPtr;
        if (parentBody == nullptr)
            return;
        IVP_Real_Object* const childBody = child->BodyPtr;
        if (childBody == nullptr)
            return;

        strncpy(childBody->name, parentBody->name, 8);

        IVP_Merge_Object_Into_Core(parentBody, childBody, -1.0f);

        child->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_MERGED;
    }

    // Detach object's body from the core it shares, with parms as the new core's mass /
    // damping / inertia.
    // Retail: 0x062847e0
    void PhySys_DetachBody(CObject* object, PhySys::DetachParms const& parms)
    {
        IVP_Real_Object* const body = object->BodyPtr;
        if (body != nullptr)
        {
            // Named only for a non-empty name.
            IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
            if (parms.Name[0] != 0)
                vpRealObjectConstructionTemplate.set_short_name(parms.Name);

            // The original also stores uninitialised stack floats into the words after
            // InertiaBoxVector and RotSpeedDampInputZ; here they keep the constructor's values.
            vpRealObjectConstructionTemplate.MassInput = parms.Mass;
            if (parms.HasInertia != 0)
                PhySys_FillTemplateInertia(vpRealObjectConstructionTemplate, parms.Inertia);

            vpRealObjectConstructionTemplate.SpeedDampInput = parms.LinearDamping;
            vpRealObjectConstructionTemplate.RotSpeedDampInputX = parms.AngularDamping.x;
            vpRealObjectConstructionTemplate.RotSpeedDampInputY = parms.AngularDamping.y;
            vpRealObjectConstructionTemplate.RotSpeedDampInputZ = parms.AngularDamping.z;
            vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;
            vpRealObjectConstructionTemplate.FlagsHi = 0;

            // A ball keeps its radius.
            if (body->object_type == IVP_BALL)
                vpRealObjectConstructionTemplate.ExtraRadius = body->extra_radius;

            IVP_Split_Object_From_Core(body, &vpRealObjectConstructionTemplate);
        }

        object->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
    }

    // Walk objID's children; an instance of another object (not null, not prevRef) is linked
    // onto newParent and becomes prevRef for its own subtree, any other instance is descended
    // into with prevRef unchanged.
    // Retail: 0x06284ae0
    void PhySys_ReparentSubtree(long objID, CObject* newParent, CObject* prevRef)
    {
        if (objID == -1)
            return;

        for (long childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,-1); childID != -1;
             childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,childID))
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

    // The direct children of container's instance (the id is read once), each linked onto
    // newParent unless it is container's own (or nobody's), then PhySys_ReparentSubtree below
    // it. Caller: PhySys_SplitInstance with newParent == container.
    // Retail: 0x06284bc0
    void PhySys_LinkAllDirectChildren(CObject* newParent, CObject* container)
    {
        long const objID = container->GetIndex();
        if (objID == -1)
            return;

        for (long childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,-1); childID != -1;
             childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,childID))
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

    // Walk objID's children. Every instance of another object (not null, not ref) has its
    // desired collision state saved, its collisions switched off and its body detached with
    // default parms, and becomes ref for its own subtree; any other instance is descended into
    // with ref unchanged.
    // Retail: 0x06284690
    void PhySys_DisableCollisionsAndDetachSubtree(long objID, CObject* ref, CollisionSaveList& saveList)
    {
        if (objID == -1)
            return;

        for (long childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,-1); childID != -1;
             childID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,childID))
        {
            CObject* const childObject = PhySys_InstanceObject(childID);
            if (childObject != nullptr && childObject != ref)
            {
                // False without a body. The collision manager itself is not tested.
                bool const desired = (childObject->BodyPtr != nullptr)
                    ? childObject->CollisionStateMgr->GetDesiredCollisionState()
                    : false;
                saveList.push_back(std::make_pair(childObject, desired));

                if (childObject->BodyPtr != nullptr)
                    childObject->CollisionStateMgr->EnableCollisions(false, true);

                PhySys::DetachParms defaults;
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
            if (saved->BodyPtr != nullptr)
                saved->CollisionStateMgr->EnableCollisions(saveList[index].second, true);
        }
    }
} // namespace

// child's subtree is pulled apart (collision states saved), child is linked onto parent, then
// every other object hanging off child's instance, and the saved collision states come back.
// Retail: 0x06284ca0
void __cdecl PhySys::Attach(CObject* parent, CObject* child)
{
    CollisionSaveList saveList;
    PhySys_DisableCollisionsAndDetachSubtree(child->GetIndex(), child, saveList);

    PhySys_LinkBodies(parent, child);

    long const childID = child->GetIndex();
    if (childID != -1)
    {
        for (long belowID = PhySys_RelatedInstance(childID, RELATED_CHILDREN,-1); belowID != -1;
             belowID = PhySys_RelatedInstance(childID, RELATED_CHILDREN,belowID))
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

// ANIM_TECHNIQUE_MERGED: pull the subtree apart, detach the body with parms, re-link
// everything below object onto object, restore the collision states. ANIM_TECHNIQUE_GOLEM:
// delete the controller. Every mode ends at ANIM_TECHNIQUE_NONE.
// Retail: 0x06284910
void __cdecl PhySys::Detach(CObject* object, DetachParms const& parms)
{
    if (object->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_MERGED)
    {
        CollisionSaveList saveList;
        PhySys_DisableCollisionsAndDetachSubtree(object->GetIndex(), object, saveList);

        PhySys_DetachBody(object, parms);

        long const objID = object->GetIndex();
        if (objID != -1)
        {
            for (long belowID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,-1); belowID != -1;
                 belowID = PhySys_RelatedInstance(objID, RELATED_CHILDREN,belowID))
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
        object->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
        return;
    }

    if (object->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_GOLEM)
    {
        IVP_Controller* const controller = object->GolemController;
        if (controller != nullptr)
            delete controller;
        object->GolemController = nullptr;
    }

    object->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_NONE;
}

// Deletes a body through its virtual destructor; null is ignored. Callers pass the object's
// old body pointer after clearing the field. Shared by DeactivatePhysics and UnMakePhysicalR,
// which releases only the body (no controller or collision state manager). In the original
// this is a generic "delete through the virtual destructor if not null" body that IVP code
// calls too.
// Retail: 0x06345450
void CmnPhySys::PhySys_DeleteBody(IVP_Real_Object* body)
{
    // ~IVP_Object is virtual, so this reaches the IVP_Polygon or IVP_Ball destructor.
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
        IVP_Real_Object* const body = object->BodyPtr;
        object->ClearBody();
        PhySys_DeleteBody(body);
    }
} // namespace

// No null test on object.
// Retail: 0x06285350
void __cdecl PhySys::DeactivatePhysics(CObject* object)
{
    // The golem / remote controller; cleared either way.
    IVP_Controller* const controller = object->GolemController;
    if (controller != nullptr)
        delete controller;
    object->GolemController = nullptr;

    CPhyCollisionStateManager* const manager = object->CollisionStateMgr;
    if (manager != nullptr)
        delete manager;
    object->CollisionStateMgr = nullptr;

    // Only with a body are BodyPtr / PhysicsSystemID cleared.
    IVP_Real_Object* const body = object->BodyPtr;
    if (body != nullptr)
    {
        object->ClearBody();
        PhySys_DeleteBody(body);
    }

    IVP_SurfaceManager* const surfaceManager = object->SurfaceManager;
    if (surfaceManager != nullptr)
        delete surfaceManager;
    object->SurfaceManager = nullptr;
}

// Helpers local to this file.
namespace
{
    // The companion PhySys::DeactivatePhysicsR calls when a child instance belongs to object
    // itself. A child object other than object goes through DeactivatePhysics and is recursed
    // into with its own instance; a child that is object itself is recursed into with the raw
    // child instance. Neither the engine nor the child object is tested.
    // Retail: 0x06285490
    void PhySys_DeactivatePhysicsSelfLoop(CObject* object, long instance)
    {
        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); child != -1;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
        {
            CObject* const childObject = PhySys_InstanceObject(child);
            if (childObject != object)
            {
                PhySys::DeactivatePhysics(childObject);
                PhySys_DeactivatePhysicsSelfLoop(childObject, childObject->GetIndex());
            }
            else
            {
                PhySys_DeactivatePhysicsSelfLoop(childObject, child);
            }
        }
    }
} // namespace

// DeactivatePhysics on object, then every child instance: a child object other than object
// goes through DeactivatePhysicsR, object itself through PhySys_DeactivatePhysicsSelfLoop with
// the child instance. Nothing is tested.
// Retail: 0x062853c0
void __cdecl PhySys::DeactivatePhysicsR(CObject* object)
{
    DeactivatePhysics(object);

    long const instance = object->GetIndex();
    for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); child != -1;
         child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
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

    // A new body for an object that keeps its surface manager (or a ball of radius without
    // one), in parms' system, then the same for every other object hanging off its instance
    // tree.
    // Retail: 0x0628a510
    void PhySys_ReMakeBody(CObject* object, PhySys::CreateParms const& parms, float radius)
    {
        IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
        vpRealObjectConstructionTemplate.set_short_name(parms.Name);
        // FlagsHi is 0 here (the build paths copy PhysicalUnmoveable instead).
        PhySys_FillTemplateDamping(vpRealObjectConstructionTemplate, parms);
        vpRealObjectConstructionTemplate.FlagsHi = 0;
        if (parms.HasInertia != 0)
            PhySys_FillTemplateInertia(vpRealObjectConstructionTemplate, parms.Inertia);

        // A miss is not tested (as in the original, see PhySys_FindSystem).
        CPhysicalSystem& system = PhySys_FindSystem(parms.SystemID);

        if (object->SurfaceManager != nullptr)
        {
            system.CreatePolygonBody(object, &vpRealObjectConstructionTemplate);
        }
        else
        {
            if (vpRealObjectConstructionTemplate.Material == nullptr)
                vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;
            IVP_Ball* const body = system.CreateBallBody(object->GetPosition(), object->GetOrientation(), radius, &vpRealObjectConstructionTemplate);
            object->SetBody(body, system.SystemID);
            body->client_data = object;
        }

        long const instance = object->GetIndex();
        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); child != -1;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
        {
            PhySys_ReMakeInstance(object, child, parms);
        }
    }

    // An instance that belongs to another object rebuilds that object (as a ball of radius 0
    // if it has no surface manager) and re-attaches it to owner's root; an instance of owner
    // (or of nobody) is descended into.
    // Retail: 0x0628a700
    void PhySys_ReMakeInstance(CObject* owner, long instance, PhySys::CreateParms const& parms)
    {
        CObject* const child = PhySys_InstanceObject(instance);
        if (child != nullptr && child != owner)
        {
            PhySys_ReMakeBody(child, parms, 0.0f);
            CObject* const root = PhySys_InstanceObject(GetRoot(owner->GetIndex()));
            PhySys::Attach(root, child);
            // No test on the manager.
            if (parms.EnableCollisions != 0)
                child->CollisionStateMgr->EnableCollisions(true, true);
            return;
        }

        for (long below = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); below != -1;
             below = PhySys_RelatedInstance(instance, RELATED_CHILDREN,below))
        {
            PhySys_ReMakeInstance(owner, below, parms);
        }
    }
} // namespace

// Retail: 0x0628a4e0
void __cdecl PhySys::ReMakePhysicalR(CObject* object, CreateParms const& parms, float radius)
{
    PhySys_ReMakeBody(object, parms, radius);
    if (parms.EnableCollisions != 0)
        object->EnableCollisionsR(true);
}

// Helpers local to this file.
namespace
{
    // Walks the instances below instance that still resolve to owner (or to no CObject). An
    // instance that resolves to a different CObject has that object's body released, and the
    // walk continues rooted at it. Nothing is tested but the user data.
    // Retail: 0x0628a8b0
    void PhySys_UnMakePhysicalWalk(CObject* owner, long instance)
    {
        CObject* const owning = PhySys_InstanceObject(instance);
        if (owning == nullptr || owning == owner)
        {
            for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); child != -1;
                 child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
            {
                PhySys_UnMakePhysicalWalk(owner, child);
            }
            return;
        }

        PhySys_ReleaseBody(owning);

        // Its own instance, re-read every step.
        if (owning->GetIndex() == -1)
            return;
        for (long child = PhySys_RelatedInstance(owning->GetIndex(), RELATED_CHILDREN,-1); child != -1;
             child = PhySys_RelatedInstance(owning->GetIndex(), RELATED_CHILDREN,child))
        {
            PhySys_UnMakePhysicalWalk(owning, child);
        }
    }
} // namespace

// The original has an identical copy of this function for a child owned by another object;
// here the function recurses into itself. object is not tested.
// Retail: 0x0628a7d0
void __cdecl PhySys::UnMakePhysicalR(CObject* object)
{
    PhySys_ReleaseBody(object);

    // The instance is re-read every step.
    if (object->GetIndex() == -1)
        return;
    for (long child = PhySys_RelatedInstance(object->GetIndex(), RELATED_CHILDREN,-1); child != -1;
         child = PhySys_RelatedInstance(object->GetIndex(), RELATED_CHILDREN,child))
    {
        CObject* const owning = PhySys_InstanceObject(child);
        if (owning != nullptr && owning != object)
        {
            PhySys::UnMakePhysicalR(owning);
            continue;
        }

        // Otherwise each of the child's own children through PhySys_UnMakePhysicalWalk.
        for (long grandchild = PhySys_RelatedInstance(child, RELATED_CHILDREN,-1); grandchild != -1;
             grandchild = PhySys_RelatedInstance(child, RELATED_CHILDREN,grandchild))
        {
            PhySys_UnMakePhysicalWalk(object, grandchild);
        }
    }
}

// Helpers local to this file.
namespace
{
    // DetachInstance's sub-part branch. instance becomes a new object of owner's archetype
    // with a polygon body of its own part, takes along every part-map entry and instance below
    // it, and inherits owner's velocity.
    // Retail: 0x0628a0c0
    CObject* PhySys_SplitInstance(CObject* owner, long instance, PhySys::DetachParms const& parms)
    {
        IEngine* const engine = DALib::g_Engine;

        CObject* const newObject = CObject::Alloc(CObject::CLASS_OBJECT);
        engine->SetInstanceTransform(instance, newObject);
        newObject->Open(owner->GetArchetype());

        // The part of instance, or the default part.
        NameKey name;
        engine->GetInstanceName(&name, instance);
        PhyArch::Part const* part = owner->GetArchetype()->GetPhyPart(name.CRC);
        if (part == nullptr)
            part = PhyArch::GetDefaultPart();

        // No surface test here (PhySys_BuildPartIVP_Real has one).
        newObject->PhyPart = part;
        newObject->SurfaceManager = new PhySys::CPhySurfaceManager(part->Surface, newObject);
        newObject->CollisionStateMgr = new PhySys::CPhyCollisionStateManager(newObject);

        // The original also stores an uninitialised stack float into the word after
        // RotSpeedDampInputZ (and, with an inertia, after InertiaBoxVector); here they keep the
        // constructor's values.
        IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
        vpRealObjectConstructionTemplate.FlagsHi = 0;
        vpRealObjectConstructionTemplate.MassInput = parms.Mass;
        vpRealObjectConstructionTemplate.SpeedDampInput = parms.LinearDamping;
        vpRealObjectConstructionTemplate.RotSpeedDampInputX = parms.AngularDamping.x;
        vpRealObjectConstructionTemplate.RotSpeedDampInputY = parms.AngularDamping.y;
        vpRealObjectConstructionTemplate.RotSpeedDampInputZ = parms.AngularDamping.z;
        vpRealObjectConstructionTemplate.set_short_name(parms.Name);
        if (parms.HasInertia != 0)
            PhySys_FillTemplateInertia(vpRealObjectConstructionTemplate, parms.Inertia);

        // owner's system; a miss is not tested (as in the original, see PhySys_FindSystem).
        PhySys_FindSystem(owner->PhysicsSystemID).CreatePolygonBody(newObject, &vpRealObjectConstructionTemplate);

        PhySys_SetInstanceObject(instance, newObject);

        // Every instance below instance (relation 0) that owner owned now belongs to newObject.
        for (long below = PhySys_RelatedInstance(instance, RELATED_DESCENDANTS,-1); below != -1;
             below = PhySys_RelatedInstance(instance, RELATED_DESCENDANTS,below))
        {
            if (PhySys_InstanceObject(below) == owner)
                PhySys_SetInstanceObject(below, newObject);
        }

        // The part-map entries under instance move to newObject, in order.
        std::vector<PartMapEntry>::iterator entry = owner->PartMap.begin();
        while (entry != owner->PartMap.end())
        {
            if (IsDescendant(instance, entry->EngineInstanceID))
            {
                newObject->PartMap.push_back(*entry);
                entry = owner->PartMap.erase(entry);
            }
            else
            {
                ++entry;
            }
        }

        PhySys_LinkAllDirectChildren(newObject, newObject);

        if (PhySys::GetCollisionState(owner) && newObject->BodyPtr != nullptr)
            newObject->CollisionStateMgr->EnableCollisions(true, true);

        PhySys::AddToVelocity(newObject, PhySys::GetVelocity(owner));
        return newObject;
    }
} // namespace

// ---- Instance detach helpers ----
// Callers: CNonPhysAttachment::Disconnect, CPhysAttachment::Disconnect, ArchGroup::Destroy.
// Neither function has null guards, as in the original.

// Retail: 0x0628a410
void __cdecl DetachInstanceInPlace(long instanceID)
{
    long const parentID = PhySys_InstanceParent(instanceID);
    DALib::g_Engine->DestroyJoint(parentID, instanceID);
    CObject* const owner = PhySys_InstanceObject(instanceID);

    if (owner->GetIndex() == instanceID)
    {
        owner->Release();
        return;
    }

    // A sub-part: erase every PartMap entry whose instance descends from it, then destroy the
    // instance.
    std::vector<PartMapEntry>::iterator entry = owner->PartMap.begin();
    while (entry != owner->PartMap.end())
    {
        if (IsDescendant(instanceID, entry->EngineInstanceID))
            entry = owner->PartMap.erase(entry);
        else
            ++entry;
    }
    DALib::g_Engine->DestroyInstance(instanceID);
}

// Retail: 0x0628a050
CObject* __cdecl DetachInstance(long instanceID, PhySys::DetachParms const& parms)
{
    long const parentID = PhySys_InstanceParent(instanceID);
    DALib::g_Engine->DestroyJoint(parentID, instanceID);
    CObject* const owner = PhySys_InstanceObject(instanceID);
    if (owner->GetIndex() == instanceID)
    {
        PhySys::Detach(owner, parms);
        return owner;
    }
    // A sub-part is split into a new object.
    return PhySys_SplitInstance(owner, instanceID, parms);
}
