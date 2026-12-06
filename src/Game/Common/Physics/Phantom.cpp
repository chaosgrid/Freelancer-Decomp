// PhySys phantoms: invisible collision volumes (sphere, box or part-shaped) that report each
// object entering or leaving them to a listener.
//
// A Phantom wraps an Ipion body that has been converted to a phantom; the exported
// CreatePhantom, AttachPhantom, DestroyPhantom and related functions take it as a void* handle.
//
// Retail: Common.dll, struct PhySys::Phantom.

#include "PhySysInternal.h"
#include "Common/Hierarchy.h"
#include "IVP/ivp_phantom.h" // IVP_Template_Phantom, IVP_Controller_Phantom
#include "ivp_utility/ivp_core_trap.h"      // IVP_CoreTrap -- retail's `MOV [0],0`

using namespace CmnPhySys;

// ============================================================================
// Phantoms -- PhySys::Phantom
// ============================================================================
//
// The handle every exported phantom function takes as void*. RTTI ".?AUPhantom@PhySys@@":
// struct Phantom : IVP_Listener_Set_Active<IVP_Real_Object>, vtable .rdata:0639c30c with only
// the three listener slots (no destructor slot). Retail does not export the type. All three
// CreatePhantom bodies allocate it with operator new(0x1c) and zero every field; DestroyPhantom
// inlines its non-virtual destructor.
#include "ivp_utility/ivp_malloc.h" // ivp_free_aligned (FUN_06343ff0)

namespace PhySys
{
    struct CPhantom : public IVP_Listener_Set_Active<IVP_Real_Object>  // retail: Phantom
    {
        CPhantom()
            : m_Body(nullptr)
            , m_Surface(nullptr)
            , m_SurfaceManager(nullptr)
            , m_Listener(nullptr)
            , m_Owner(nullptr)
            , m_SystemID(0)
        {
        }

        // Inlined into DestroyPhantom.
        ~CPhantom();

        // Slot 0, FUN_0628aa70
        void element_added(IVP_U_Set_Active<IVP_Real_Object>* set, IVP_Real_Object* elem) override;
        // Slot 1, FUN_0628aa90
        void element_removed(IVP_U_Set_Active<IVP_Real_Object>* set, IVP_Real_Object* elem) override;
        // Slot 2, FUN_0628aab0
        void pset_is_going_to_be_deleted(IVP_U_Set_Active<IVP_Real_Object>* set) override;

        // The tail of the three CreatePhantom bodies.
        void ConvertToPhantom(PhantomParms const& parms);

        IVP_Real_Object* GetBody() const { return m_Body; }
        void SetBody(IVP_Real_Object* value) { m_Body = value; }
        IVP_Compact_Surface* GetSurface() const { return m_Surface; }
        void SetSurface(IVP_Compact_Surface* value) { m_Surface = value; }
        IVP_SurfaceManager_Polygon* GetSurfaceManager() const { return m_SurfaceManager; }
        void SetSurfaceManager(IVP_SurfaceManager_Polygon* value) { m_SurfaceManager = value; }
        CObject* GetOwner() const { return m_Owner; }
        void SetOwner(CObject* value) { m_Owner = value; }
        void SetSystemID(unsigned value) { m_SystemID = value; }

    private:
        IVP_Real_Object* m_Body;                      // +0x04  the phantom's IVP body
        IVP_Compact_Surface* m_Surface;               // +0x08  built and owned by the box phantom only
        IVP_SurfaceManager_Polygon* m_SurfaceManager; // +0x0c  box and part phantoms
        CObjectCB* m_Listener;                        // +0x10  PhantomParms+0x40
        CObject* m_Owner;                             // +0x14  AttachPhantom
        unsigned m_SystemID;                          // +0x18  PhantomParms+0x00
    };
}

// Each owned piece is freed only when set.
PhySys::CPhantom::~CPhantom()
{
    if (m_Body != nullptr)
        PhySys_DeleteBody(m_Body);
    if (m_Surface != nullptr)
        ivp_free_aligned(m_Surface); // FUN_06343ff0
    if (m_SurfaceManager != nullptr)
        delete m_SurfaceManager;
}

// An object entered the phantom: with a listener and a client object (IVP_Real_Object+0xa4),
// the listener's slot 0 gets the client.
void PhySys::CPhantom::element_added(IVP_U_Set_Active<IVP_Real_Object>* /*Set*/, IVP_Real_Object* elem)
{
    if (m_Listener == nullptr)
        return;
    CObject* const client = static_cast<CObject*>(elem->client_data);
    if (client == nullptr)
        return;
    m_Listener->Added(client);
}

// The same, slot 1.
void PhySys::CPhantom::element_removed(IVP_U_Set_Active<IVP_Real_Object>* /*Set*/, IVP_Real_Object* elem)
{
    if (m_Listener == nullptr)
        return;
    CObject* const client = static_cast<CObject*>(elem->client_data);
    if (client == nullptr)
        return;
    m_Listener->Deleted(client);
}

// The set goes away: only the listener pointer is dropped.
void PhySys::CPhantom::pset_is_going_to_be_deleted(IVP_U_Set_Active<IVP_Real_Object>* /*Set*/)
{
    m_Listener = nullptr;
}

// The tail all three CreatePhantom bodies share (inlined in each): the body becomes a
// phantom with manage_intruding_objects = 1 and client_data = PhantomParms+0x05; with a
// listener the phantom stores it and joins the listeners of the controller's object set.
void PhySys::CPhantom::ConvertToPhantom(PhantomParms const& parms)
{
    IVP_Template_Phantom phantomTemplate;
    phantomTemplate.manage_intruding_objects = 1;
    phantomTemplate.client_data = (void*)(uintptr_t)parms.resolveCompoundMindists;
    m_Body->convert_to_phantom(&phantomTemplate);

    CObjectCB* const listener = parms.listener;
    if (listener != nullptr)
    {
        m_Listener = listener;
        m_Body->controller_phantom->set_of_objects->listeners.Add(this);
    }
}

// The two pose helpers below are declared in PhySysInternal.h; their caller,
// PhySys_BeamObject, is in PhySysQuery.cpp.
namespace CmnPhySys
{
    // FUN_0628b740: null handle -> 1; else the body's position (the quaternion is dropped), 0.
    int PhySys_GetPhantomPosition(void* handle, Vector* outPosition)
    {
        if (handle == nullptr)
            return 1;
        IVP_U_Quat rotation;
        IVP_U_Point position;
        static_cast<PhySys::CPhantom*>(handle)->GetBody()->calc_at_time_AT(&rotation, &position);
        outPosition->x = position.x;
        outPosition->y = position.y;
        outPosition->z = position.z;
        return 0;
    }

    // FUN_0628b6e0: null handle -> 1; else beam the body to the target keeping its current
    // orientation, 0. Retail never writes the target's fourth float; the beam reads x/y/z only.
    int PhySys_SetPhantomPosition(void* handle, Vector const* newPosition)
    {
        if (handle == nullptr)
            return 1;
        IVP_Real_Object* const body = static_cast<PhySys::CPhantom*>(handle)->GetBody();
        IVP_U_Point target;
        target.set(newPosition->x, newPosition->y, newPosition->z);
        IVP_U_Quat rotation;
        IVP_U_Point position;
        body->calc_at_time_AT(&rotation, &position);
        body->beam_object_to_new_position(&rotation, &target, 0);
        return 0;
    }
}

// FUN_0628aac0. A box phantom; HalfExtents are the box's half sizes.
int __cdecl PhySys::CreatePhantom(PhantomParms const& parms, Vector const& halfExtents, void*& outHandle)
{
    IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
    vpRealObjectConstructionTemplate.set_short_name(parms.name);
    vpRealObjectConstructionTemplate.FlagsHi = parms.physicalUnmoveable;

    // The lookup is not tested: a miss builds into the map head node's unconstructed storage
    // (retail quirk, see PhySys_FindSystem).
    CPhysicalSystem& system = PhySys_FindSystem(parms.systemID);

    CPhantom* const newPhantom = new CPhantom();
    newPhantom->SetSystemID(parms.systemID);

    {
        IVP_SurfaceBuilder_Ledge_Soup soup;
        IVP_U_Vector<IVP_U_Float_Point> points;

        // The eight corners, appended in retail's order. Retail leaves each corner's fourth
        // float as stack garbage; the port stores 0.
        const float ex = halfExtents.x;
        const float ey = halfExtents.y;
        const float ez = halfExtents.z;
        IVP_U_Float_Point corners[8] = {
            {  ex,  ey,  ez, 0.0f },
            { -ex, -ey, -ez, 0.0f },
            { -ex,  ey,  ez, 0.0f },
            {  ex, -ey, -ez, 0.0f },
            {  ex, -ey,  ez, 0.0f },
            { -ex,  ey, -ez, 0.0f },
            {  ex,  ey, -ez, 0.0f },
            { -ex, -ey,  ez, 0.0f },
        };
        for (int index = 0; index < 8; ++index)
            points.Add(&corners[index]);

        // The hull goes into the soup, compiled with options {0, 1, 0, 1}.
        IVP_Compact_Ledge* const hull = IVP_SurfaceBuilder_Pointsoup::convert_pointsoup_to_compact_ledge(&points);
        soup.InsertLedge(hull);
        const int32_t compileOptions[4] = { 0, 1, 0, 1 };
        newPhantom->SetSurface(static_cast<IVP_Compact_Surface*>(soup.Compile(compileOptions)));
    }

    // The plain IVP_SurfaceManager_Polygon over the new surface.
    newPhantom->SetSurfaceManager(new IVP_SurfaceManager_Polygon(newPhantom->GetSurface()));

    IVP_U_Point position;
    position.set(parms.position.x, parms.position.y, parms.position.z);

    // FUN_0628b070, then the (W, X, Y, Z) -> (x, y, z, w) copy.
    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(parms.orientation, rotation);

    if (vpRealObjectConstructionTemplate.Material == nullptr)
        vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;

    newPhantom->SetBody(system.GetEnvironment()->create_polygon(newPhantom->GetSurfaceManager(), &vpRealObjectConstructionTemplate,
                                                          &rotation, &position));

    newPhantom->ConvertToPhantom(parms);

    outHandle = newPhantom;
    return 0;
}

// FUN_0628b0a0. A ball phantom.
int __cdecl PhySys::CreatePhantom(PhantomParms const& parms, float radius, void*& outHandle)
{
    IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
    vpRealObjectConstructionTemplate.set_short_name(parms.name);
    vpRealObjectConstructionTemplate.FlagsHi = parms.physicalUnmoveable;

    // A miss is not tested (retail quirk, see PhySys_FindSystem).
    CPhysicalSystem& system = PhySys_FindSystem(parms.systemID);

    CPhantom* const newPhantom = new CPhantom();
    newPhantom->SetSystemID(parms.systemID);

    newPhantom->SetBody(system.CreateBallBody(parms.position, parms.orientation, radius, &vpRealObjectConstructionTemplate));

    newPhantom->ConvertToPhantom(parms);

    outHandle = newPhantom;
    return 0;
}

// FUN_0628b200. A phantom over a part's compact surface.
int __cdecl PhySys::CreatePhantom(PhantomParms const& parms, PhyArch::Part const& part,
                                   void*& outHandle)
{
    // The phantom comes first here.
    CPhantom* const newPhantom = new CPhantom();
    newPhantom->SetSystemID(parms.systemID);

    // A part without a surface is a warning and result 1 with a null handle. Retail leaks the
    // phantom on this path; so does the port.
    if (part.m_Surface == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_PhySysSource, 0x5d0, "Failed to create Phantom surface.");
        outHandle = nullptr;
        return 1;
    }

    IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
    vpRealObjectConstructionTemplate.set_short_name(parms.name);
    vpRealObjectConstructionTemplate.FlagsHi = parms.physicalUnmoveable;

    // A miss is not tested (retail quirk, see PhySys_FindSystem).
    CPhysicalSystem& system = PhySys_FindSystem(parms.systemID);

    // Over the part's own surface; phantom+0x08 stays 0, the part keeps owning it.
    newPhantom->SetSurfaceManager(new IVP_SurfaceManager_Polygon(part.m_Surface));

    IVP_U_Point position;
    position.set(parms.position.x, parms.position.y, parms.position.z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(parms.orientation, rotation);

    if (vpRealObjectConstructionTemplate.Material == nullptr)
        vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;

    newPhantom->SetBody(system.GetEnvironment()->create_polygon(newPhantom->GetSurfaceManager(), &vpRealObjectConstructionTemplate,
                                                          &rotation, &position));

    newPhantom->ConvertToPhantom(parms);

    outHandle = newPhantom;
    return 0;
}

// FUN_0628b440
void __cdecl PhySys::DestroyPhantom(void* handle)
{
    if (handle == nullptr)
        return;
    CPhantom* const oldPhantom = static_cast<CPhantom*>(handle);

    // The phantom leaves the listeners of its controller's object set (Body not tested).
    // Retail quirk kept (inside RemoveElement): a phantom created without a listener is not in
    // the vector, so the search gives -1 and the vector is corrupted. Retail's callers always
    // pass a listener.
    oldPhantom->GetBody()->controller_phantom->set_of_objects->listeners.RemoveElement(oldPhantom);

    // The owner's phantom list loses the node directly, not through DetachPhantom (no IVP
    // split). Unlike DetachPhantom this path checks for "not found".
    CObject* const owner = oldPhantom->GetOwner();
    if (owner != nullptr)
    {
        std::list<void*>::iterator it = owner->GetMutablePhantoms().begin();
        while (it != owner->GetMutablePhantoms().end() && *it != handle)
            ++it;
        if (it != owner->GetMutablePhantoms().end())
            owner->GetMutablePhantoms().erase(it);
    }

    delete oldPhantom;
}

int __cdecl PhySys::AttachPhantom(CObject* object, void* handle)
{
    // FUN_0628b560. Object is not tested.
    if (handle == nullptr)
        return 1;
    CPhantom* const attachedPhantom = static_cast<CPhantom*>(handle);

    IVP_U_Quat phantomRotation;
    IVP_U_Point phantomPosition;
    attachedPhantom->GetBody()->calc_at_time_AT(&phantomRotation, &phantomPosition);

    // x87: sqrt((dz*dz + dy*dy) + dx*dx), rounded once.
    const double dx = (double)(object->GetPosition().x) - phantomPosition.x;
    const double dy = (double)(object->GetPosition().y) - phantomPosition.y;
    const double dz = (double)(object->GetPosition().z) - phantomPosition.z;
    const float distance = (float)(sqrt((dz * dz + dy * dy) + dx * dx));

    IVP_Merge_Object_Into_Core(object->GetBodyPtr(), attachedPhantom->GetBody(), distance);   // FUN_06343700

    object->AddPhantom(handle);
    attachedPhantom->SetOwner(object);
    return 0;
}

int __cdecl PhySys::DetachPhantom(void* handle)
{
    // FUN_0628b610. The owner is not tested.
    if (handle == nullptr)
        return 1;
    CPhantom* const detachedPhantom = static_cast<CPhantom*>(handle);

    IVP_RealObjectConstructionTemplate vpRealObjectConstructionTemplate;
    vpRealObjectConstructionTemplate.set_short_name(detachedPhantom->GetOwner()->GetBodyPtr()->name);
    vpRealObjectConstructionTemplate.FlagsHi = 1;
    vpRealObjectConstructionTemplate.Material = g_PhySysMaterial;

    // Retail quirk kept: the erase does not test for "not found", so when Handle is not in the
    // list retail unlinks and frees the list head itself. Owner is also left set.
    CObject* const owner = detachedPhantom->GetOwner();
    std::list<void*>::iterator it = owner->GetMutablePhantoms().begin();
    while (it != owner->GetMutablePhantoms().end() && *it != handle)
        ++it;
    owner->GetMutablePhantoms().erase(it);

    IVP_Split_Object_From_Core(detachedPhantom->GetBody(), &vpRealObjectConstructionTemplate);   // FUN_06343940
    return 0;
}

bool __cdecl PhySys::GetCollisionStatePhantom(void* const handle)
{
    // FUN_0628b510: the collision-detection bits (Body->flags & 0x300).
    if (handle == nullptr)
        return false;
    IVP_Real_Object* const body = static_cast<CPhantom*>(handle)->GetBody();
    if (body == nullptr)
        return false;
    return (body->flags & 0x300) != 0;
}

void __cdecl PhySys::SetCollisionStatePhantom(void* handle, bool enable)
{
    // FUN_0628b540. The body is not tested.
    if (handle == nullptr)
        return;
    static_cast<CPhantom*>(handle)->GetBody()->enable_collision_detection(enable);
}

// ============================================================================
// PhySys::CalcClosestPointOnSynapse -- FUN_0628b7a0
//
// File-local in retail (no export, one caller: GetClosestPhantomIntruderPos); the name comes
// from its own FDUMP string. Given a world-space query point and one IVP_Synapse_Real, it
// returns the world-space point on that synapse's feature (vertex, edge, face or ball surface)
// closest to the query point.
//
// Retail primitives used:
// - The narrow-phase cache slot is resolved and released around every return path
//   (ResolveNarrowPhaseCacheSlot / ReleaseNarrowPhaseCacheSlot; retail inlines the resolve).
// - FUN_0634d8d0 -> IVP_NarrowPhaseCacheSlot::transform_slot_to_world_space.
// - FUN_0634ded0 -> the feature pointer masked to its triangle and ledge (GetCompactLedge).
//   It allocates nothing.
// - FUN_06345ea0 -> get_upper_limit_radius.
// - FUN_06347ef0 -> reproduced as PhySys_Vec3Normize for its exact threshold.
// ============================================================================

// Retail leaf vector helpers, reproduced locally.

// Helpers local to this file.
namespace
{
    // FUN_0628bdf0 / FUN_0628bf60 (two identical bodies): Dst = Src.
    void PhySys_Vec3Copy(Vector& dst, Vector const& src)
    {
        dst.x = src.x;
        dst.y = src.y;
        dst.z = src.z;
    }

    // FUN_0628be10(this=Dst; Src, Scale): Dst = Src * Scale.
    void PhySys_Vec3Scale(Vector& dst, Vector const& src, float scale)
    {
        dst.x = src.x * scale;
        dst.y = src.y * scale;
        dst.z = src.z * scale;
    }

    // FUN_0628be40(this=A; B): dot(A, B) as (z*z' + y*y') + x*x', returned in ST0 (double). Each
    // caller decides whether it is stored as float.
    double PhySys_Vec3Dot(Vector const& a, Vector const& b)
    {
        return ((double)(b.z) * a.z + (double)(b.y) * a.y) +
               (double)(b.x) * a.x;
    }
} // namespace

// FUN_0628be60(this=Dst; A, B, Scale): Dst = A + B * Scale. Retail passes Scale == -1.0f for a
// plain subtraction. Declared in PhySysInternal.h (BeamBodyToWorldPose uses it too).
void CmnPhySys::PhySys_Vec3AddMul(Vector& dst, Vector const& a, Vector const& b, float scale)
{
    // x87: one rounding per component.
    float const rx = (float)((double)(scale) * b.x + a.x);
    float const ry = (float)((double)(scale) * b.y + a.y);
    float const rz = (float)((double)(scale) * b.z + a.z);
    dst.x = rx;
    dst.y = ry;
    dst.z = rz;
}

// Helpers local to this file.
namespace
{
    // FUN_0628bea0(this=Dst; A, B): Dst = A - B.
    void PhySys_Vec3Sub(Vector& dst, Vector const& a, Vector const& b)
    {
        float const rx = a.x - b.x;
        float const ry = a.y - b.y;
        float const rz = a.z - b.z;
        dst.x = rx;
        dst.y = ry;
        dst.z = rz;
    }

    // FUN_0628bed0(this=Dst; A, B): Dst = A x B, the standard right-handed cross product.
    // x87: products and differences stay double; every operand is read before the first store.
    void PhySys_Vec3Cross(Vector& dst, Vector const& a, Vector const& b)
    {
        double const rz = (double)(a.x) * b.y - (double)(a.y) * b.x;
        double const ry = (double)(b.x) * a.z - (double)(a.x) * b.z;
        double const rx = (double)(a.y) * b.z - (double)(a.z) * b.y;
        dst.x = (float)(rx);
        dst.y = (float)(ry);
        dst.z = (float)(rz);
    }

    // FUN_06347ef0(this=V): normalize in place unless |V|^2 is below 1e-10f (DAT_063a53d8); returns
    // whether it normalized (every caller here discards it). Retail takes the normalizing path on
    // qlen >= 1e-10f, while ivp_math.h's normize() uses >, so this stays a local copy. x87: the
    // reciprocal stays double.
    bool PhySys_Vec3Normize(Vector& v)
    {
        double const quadLen = ((double)(v.x) * v.x + (double)(v.y) * v.y) +
                               (double)(v.z) * v.z;
        if (!(quadLen >= 1e-10f))   // NaN bails too.
            return false;
        double const inv = 1.0 / sqrt(quadLen);
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
        return true;
    }

    // FUN_0628bf10(this=Dst; A, B): cross, then normalize. Not a duplicate of FUN_0628bed0; the
    // trailing normalize is the difference.
    void PhySys_Vec3CrossNormalize(Vector& dst, Vector const& a, Vector const& b)
    {
        PhySys_Vec3Cross(dst, a, b);
        PhySys_Vec3Normize(dst);
    }

    // FUN_062c4780: |V|^2 = (x*x + y*y) + z*z, returned in ST0 (double).
    double PhySys_Vec3QuadLength(Vector const& v)
    {
        return ((double)(v.x) * v.x + (double)(v.y) * v.y) +
               (double)(v.z) * v.z;
    }

    // FUN_0628bf80(P, A, B, Out): closest point on the segment A..B to P:
    // t = -dot(A - P, B - A) / |B - A|^2 clamped to [0,1], Out = A + (B - A) * t.
    // x87: Dy, Ex, Ey are stored as floats; Dz and Dx stay on the stack; Ez is stored but its
    // unrounded value multiplies Dz.
    void PhySys_ClosestPointOnSegment(Vector const& p, Vector const& a, Vector const& b, Vector& out)
    {
        float const dyF = (float)((double)(a.y) - p.y);
        double const dz = (double)(a.z) - p.z;
        double const dx = (double)(a.x) - p.x;
        float const exF = (float)((double)(b.x) - a.x);
        float const eyF = (float)((double)(b.y) - a.y);
        double const ez = (double)(b.z) - a.z;
        float const ezF = (float)(ez);

        double const s = (dz * ez + (double)(eyF) * dyF) + (double)(exF) * dx;
        double const l = ((double)(ezF) * ezF + (double)(eyF) * eyF) +
                         (double)(exF) * exF;
        double t = -(s / l);
        // A NaN T takes neither branch and passes through unclamped.
        if (t < 0.0f)
            t = 0.0f;
        else if (t > 1.0f)
            t = 1.0f;

        // Retail's store order: y, z, x.
        float const outY = (float)((double)(eyF) * t + a.y);
        float const outZ = (float)((double)(ezF) * t + a.z);
        float const outX = (float)((double)(exF) * t + a.x);
        out.y = outY;
        out.z = outZ;
        out.x = outX;
    }
} // namespace

// The synapse is IVP_Synapse_Real (ivp_mindist.h): l_obj +0x10, edge +0x14 (masked with ~0xf
// for faces, unused for balls), status +0x1a (the switch key). The caller picks one of a
// mindist's two synapses at +0x18 / +0x34.

// Feature-type switch keys. The compare is unsigned, so anything outside 0..3 (negatives
// included) falls into the FDUMP branch.
enum PhySysSynapseFeature
{
    PHY_SYS_SYNAPSE_VERTEX = 0,
    PHY_SYS_SYNAPSE_EDGE   = 1,
    PHY_SYS_SYNAPSE_FACE   = 2,
    PHY_SYS_SYNAPSE_BALL   = 3
};

// Helpers local to this file.
namespace
{
    // FUN_0634d8d0: one compact-mesh vertex from the cached slot's local space to world space.
    // Only the first three floats of either side are touched.
    void PhySys_SlotPointToWorld(IVP_NarrowPhaseCacheSlot* slot,
                                  IVP_U_Float_Point const* localPoint, Vector& outWorld)
    {
        slot->transform_slot_to_world_space(reinterpret_cast<IVP_U_Point const*>(localPoint), reinterpret_cast<IVP_U_Point*>(&outWorld));
    }

    void PhySys_CalcClosestPointOnSynapse(Vector const& queryPos, IVP_Synapse_Real const* syn, Vector& out)
    {
        IVP_Real_Object* const object = syn->l_obj;

        // Every return path below drops this reference again.
        IVP_NarrowPhaseCacheSlot* const slot = object->ResolveNarrowPhaseCacheSlot();

        switch ((int)syn->status)
        {
        case PHY_SYS_SYNAPSE_VERTEX:
        {
            // The edge's start point, in world space.
            IVP_Compact_Edge const* const edge =
                syn->edge;
            IVP_Compact_Ledge const* const ledge = edge->GetCompactLedge();
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(edge), out);
            break;
        }

        case PHY_SYS_SYNAPSE_EDGE:
        {
            // A = this edge's start point, B = the opposite edge's start point.
            IVP_Compact_Edge const* const edge =
                syn->edge;
            IVP_Compact_Ledge const* const ledge = edge->GetCompactLedge();

            Vector a;
            Vector b;
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(edge), a);
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(edge->GetOppositeEdge()), b);

            Vector aMinusQuery;
            PhySys_Vec3Sub(aMinusQuery, a, queryPos);
            Vector dir;
            PhySys_Vec3Sub(dir, b, a);

            // x87: the numerator is stored as a float, the denominator stays on the stack, and
            // the first compare sees the unrounded T.
            float const numF = (float)(PhySys_Vec3Dot(aMinusQuery, dir));
            double const t = -((double)(numF) / PhySys_Vec3Dot(dir, dir));
            float tf = (float)(t);
            // Clamp when T < 0 or TF > 1 (a NaN passes unclamped). The clamp path re-tests the
            // old TF: strictly below 0 keeps 0, anything else stores 1.
            if (t < 0.0 || tf > 1.0f)
            {
                float const oldTF = tf;
                tf = 0.0f;
                if (!(oldTF < 0.0f))
                    tf = 1.0f;
            }

            PhySys_Vec3AddMul(out, a, dir, tf);
            break;
        }

        case PHY_SYS_SYNAPSE_FACE:
        {
            // The feature pointer masked down to its IVP_Compact_Triangle; V0/V1/V2 come from its
            // three edges.
            IVP_Compact_Edge const* const edge =
                syn->edge;
            IVP_Compact_Ledge const* const ledge = edge->GetCompactLedge();
            IVP_Compact_Triangle const* const tri = edge->GetCompactTriangle();

            Vector v0;
            Vector v1;
            Vector v2;
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(tri->GetEdge(0)), v0);
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(tri->GetEdge(1)), v1);
            PhySys_SlotPointToWorld(slot, ledge->GetPoint(tri->GetEdge(2)), v2);

            Vector edge0;  // V1 - V0
            Vector edge1;  // V2 - V0
            Vector edge2;  // V2 - V1  -- retail computes it and never reads it.
            PhySys_Vec3AddMul(edge0, v1, v0, -1.0f);
            PhySys_Vec3AddMul(edge1, v2, v0, -1.0f);
            PhySys_Vec3AddMul(edge2, v2, v1, -1.0f);
            (void)edge2;

            // Note the operand order: cross(Edge1, Edge0).
            Vector normal;
            PhySys_Vec3CrossNormalize(normal, edge1, edge0);
            Vector tangent;
            PhySys_Vec3Cross(tangent, normal, edge1);

            // Bails only when -1e-5 < Denom < +1e-5 with both compares ordered (NaN proceeds).
            // On the bail path Out is left untouched. x87: Denom stays double.
            double const denom = PhySys_Vec3Dot(edge0, tangent);
            if (denom > -1e-5f && denom < 1e-5f)
                break;

            float const invDenom = (float)(1.0 / denom);

            Vector queryMinusV0;
            PhySys_Vec3AddMul(queryMinusV0, queryPos, v0, -1.0f);

            // The two barycentric weights, each rounded to float.
            float const b1 = (float)(PhySys_Vec3Dot(queryMinusV0, tangent) * invDenom);
            Vector crossQE0;
            PhySys_Vec3Cross(crossQE0, queryMinusV0, edge0);
            float const b2 = (float)(PhySys_Vec3Dot(normal, crossQE0) * invDenom);

            // The query point projected onto the triangle's plane.
            PhySys_Vec3Scale(out, v0, (float)((1.0 - b1) - b2));
            PhySys_Vec3AddMul(out, out, v1, b1);
            PhySys_Vec3AddMul(out, out, v2, b2);

            // Written as the outside test because every retail compare is strictly ordered: NaN
            // weights land on the inside path and keep the planar projection.
            bool const outside = (b1 < 0.0f) || (b1 > 1.0f) ||
                                  (b2 < 0.0f) || (b2 > 1.0f) ||
                                  (((double)(b2) + b1) > 1.0f); // x87: double sum
            if (!outside)
                break;

            // Outside: the closest point on each edge to the planar projection (not to the
            // original query point), keeping the nearest.
            Vector candV0V1;
            Vector candV0V2;
            Vector candV1V2;
            PhySys_ClosestPointOnSegment(out, v0, v1, candV0V1);
            PhySys_ClosestPointOnSegment(out, v0, v2, candV0V2);
            PhySys_ClosestPointOnSegment(out, v1, v2, candV1V2);

            Vector delta;
            PhySys_Vec3AddMul(delta, out, candV0V1, -1.0f);
            // x87: D1 and D2 are stored as floats; D3 stays double.
            float const d1 = (float)(PhySys_Vec3QuadLength(delta));
            PhySys_Vec3AddMul(delta, out, candV0V2, -1.0f);
            float const d2 = (float)(PhySys_Vec3QuadLength(delta));
            PhySys_Vec3AddMul(delta, out, candV1V2, -1.0f);
            double const d3 = PhySys_Vec3QuadLength(delta);

            // Ordered <= tests (NaN fails them). The final else is IVP's core trap (retail's
            // `MOV [0],0`), reachable only with a NaN distance.
            if (d1 <= d2 && d1 <= d3)
                PhySys_Vec3Copy(out, candV0V1);
            else if (d2 <= d1 && d2 <= d3)
                PhySys_Vec3Copy(out, candV0V2);
            else if (d3 <= d1)
                PhySys_Vec3Copy(out, candV1V2);
            else
                IVP_CoreTrap();
            break;
        }

        case PHY_SYS_SYNAPSE_BALL:
        {
            // Out = Center - normalize(Center - P) * Radius: the point on the ball's surface
            // facing the query point. Center is MWorldFCore.vv; Radius is get_upper_limit_radius.
            IVP_Core* const core = object->core;
            Vector center;
            center.x = core->MWorldFCore.vv.k[0];
            center.y = core->MWorldFCore.vv.k[1];
            center.z = core->MWorldFCore.vv.k[2];

            PhySys_Vec3Copy(out, center);

            Vector dir;
            PhySys_Vec3Sub(dir, out, queryPos);
            PhySys_Vec3Normize(dir);

            float const radius = object->get_upper_limit_radius();
            PhySys_Vec3AddMul(out, out, dir, -radius);
            break;
        }

        default:
            // Retail's own error text and line number. The zero-fill is an ICF-folded helper
            // (AmbientScriptInfo::clear).
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: PhySys::CalcClosestPointOnSynapse(): Unknown IVP_Synapse type (%d).",
                  g_PhySysSource, 0x6d6, (int)syn->status);
            out.x = 0.0f;
            out.y = 0.0f;
            out.z = 0.0f;
            break;
        }

        object->ReleaseNarrowPhaseCacheSlot(slot);
    }
} // namespace

bool __cdecl PhySys::GetClosestPhantomIntruderPos(void* handle, unsigned filterA, unsigned filterB,
                                                    CSimple*& outObject, Vector& outPos)
{
    // FUN_0628c080. A null handle, or a phantom body that is not a ball (object_type != 3),
    // -> false. The out parameters are written only when a closer intruder is found.
    if (handle == nullptr)
        return false;
    IVP_Real_Object* const body = static_cast<CPhantom*>(handle)->GetBody();
    if (body->object_type != IVP_BALL)
        return false;

    // The core's world translation.
    IVP_U_Point queryPoint;
    body->get_core_position_ws(&queryPoint);
    Vector queryPos;
    queryPos.x = queryPoint.x;
    queryPos.y = queryPoint.y;
    queryPos.z = queryPoint.z;

    // The phantom controller's mindist set, walked from slot SizeMm down to 0.
    IVP_Controller_Phantom* const controller = body->controller_phantom;
    float bestDistSq = FLT_MAX;
    for (int slot = controller->mindist_set.SizeMm; slot >= 0; --slot)
    {
        IVP_Mindist_Base* const mindist = static_cast<IVP_Mindist_Base*>(controller->mindist_set.Elems[slot].Elem);
        if (mindist == nullptr)
            continue;

        // The intruder's synapse is whichever one is not the phantom body's.
        IVP_Synapse_Real const* synapse = &mindist->synapse[0];
        if (synapse->l_obj == body)
            synapse = &mindist->synapse[1];

        // An intruder that is itself a phantom is skipped.
        IVP_Real_Object* const intruder = synapse->l_obj;
        if (intruder->controller_phantom != nullptr)
            continue;

        // The root of its client must exist, have class bits 3 (a CSimple), share a type bit
        // with FilterA and not carry the id FilterB.
        CObject* const root = GetRoot(static_cast<CObject*>(intruder->client_data));
        if (root == nullptr)
            continue;
        if (!IsObjectClass(root, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(root);
        if ((simple->GetType() & filterA) == 0)
            continue;
        if (simple->GetID() == filterB)
            continue;

        Vector closest;
        PhySys_CalcClosestPointOnSynapse(queryPos, synapse, closest);

        // x87: (dy*dy + dz*dz) + dx*dx, unrounded for the compare.
        const double dx = (double)(closest.x) - queryPos.x;
        const double dy = (double)(closest.y) - queryPos.y;
        const double dz = (double)(closest.z) - queryPos.z;
        const double distSq = (dy * dy + dz * dz) + dx * dx;

        // Only a strictly smaller distance is taken.
        if (distSq < bestDistSq)
        {
            bestDistSq = (float)(distSq);
            outPos = closest;
            outObject = simple;
        }
    }

    return bestDistSq < FLT_MAX;
}

