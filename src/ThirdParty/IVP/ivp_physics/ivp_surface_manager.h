// Declarations of IVP_SurfaceManager, the interface through which an object presents its ledge
// geometry to collision detection, and its default implementation.
//
// IVP_SurfaceManager_OutList is the growable output list the queries fill.
//
// Retail: Common.dll (Ipion physics), IVP_SurfaceManager.

#pragma once

#include <cstddef>
#include <cstdint>

class IVP_Compact_Ledge; // ivp_compact_ledge.h
class IVP_Ray_Solver;     // ivp_ray_solver.h
class IVP_Real_Object;    // ivp_real_object.h

// ============================================================================
// IVP_SurfaceManager: the interface through which an object presents its
// ledge geometry to collision detection (IVP_Real_Object::surface_manager),
// plus this module's one concrete default implementation and its single
// static instance.
//
// add_reference_to_ledge / remove_reference_to_ledge are empty base defaults
// the derived class inherits. Four default methods crash on purpose in the
// original (get_radius_and_radius_dev_to_given_center, get_rotation_inertia,
// get_all_terminal_ledges before its real work, insert_all_ledges_hitting_ray);
// the port uses IVP_CoreTrap.
// ============================================================================

#pragma pack(push, 4)

// Growable pointer array used by get_all_ledges_within_radius and
// get_all_terminal_ledges. Not IVP_U_Vector: 32-bit fields (capacity +0x00,
// count +0x04, elems +0x08), grown by grow() to 2*old+1. Every list holds
// compact ledges.
struct IVP_SurfaceManager_OutList
{
    int32_t Capacity; // +0x00
    int32_t Count;    // +0x04
    IVP_Compact_Ledge** Elems; // +0x08

    // Grows to 2*capacity+1, copying the live elements; the old buffer is
    // freed unless it is the inline buffer right after the header (or null).
    // Callers: the compact ledge solver, the polygon surface manager,
    // IVP_Create_Exact_Mindists' ledge lists.
    void grow();

    // Grows only when the vector is full (count >= capacity). The original's
    // sole caller (IVP_Create_Exact_Mindists) is ported with this test inlined
    // (ivp_mindist_create.cpp, FLedgeList::Add), so nothing calls it here.
    void ensure_room();
};
static_assert(offsetof(IVP_SurfaceManager_OutList, Capacity) == 0x00, "IVP_SurfaceManager_OutList+0x00");
static_assert(offsetof(IVP_SurfaceManager_OutList, Count) == 0x04, "IVP_SurfaceManager_OutList+0x04");
static_assert(offsetof(IVP_SurfaceManager_OutList, Elems) == 0x08, "IVP_SurfaceManager_OutList+0x08");

// Abstract base with no data members.
class IVP_SurfaceManager
{
public:
    // Method names: the Ipion IVP_SurfaceManager API, matched against the bodies
    // of IVP_SurfaceManager_Polygon (see ivp_surman_polygon.h).
    // The single convex ledge.
    virtual IVP_Compact_Ledge* get_single_convex() = 0;

    // Writes a 3-float vector through OutVec3 and returns it.
    virtual float* get_mass_center(float* OutVec3) = 0;

    // Three arguments. The default traps; IVP_SurfaceManager_Polygon
    // implements it as (const IVP_U_Point* In, float* OutA, float* OutB), see
    // IVP_Real_Object::init_core_rest_state_and_damping. Parameter types stay generic.
    virtual void get_radius_and_radius_dev_to_given_center(void* Param1, float* Param2, float* Param3) = 0;

    // One argument. As above: the polygon manager writes an IVP_U_Point
    // through it.
    virtual void get_rotation_inertia(void* Param1) = 0;

    // Six arguments; the default is a sphere-overlap collect.
    virtual void get_all_ledges_within_radius(const float* Center3, float Radius, void* Param3,
                                              void* Param4, void* Param5,
                                              IVP_SurfaceManager_OutList* OutList) = 0;

    virtual void get_all_terminal_ledges(IVP_SurfaceManager_OutList* OutList) = 0;

    virtual void insert_all_ledges_hitting_ray(IVP_Ray_Solver* Param1, IVP_Real_Object* Param2) = 0;

    // Empty base defaults (not pure).
    virtual void add_reference_to_ledge(IVP_Compact_Ledge* Param1);
    virtual void remove_reference_to_ledge(IVP_Compact_Ledge* Param1);

    // Pure in the base yet with a body: a pure virtual destructor with a
    // definition.
    virtual ~IVP_SurfaceManager() = 0;

    // The default returns 1.
    virtual int32_t get_type() = 0;
};

// The module's one concrete implementation. "_Default" is a port name: it
// backs the module's single static instance, which IVP_Ball installs. The
// original name is not known.
class IVP_SurfaceManager_Default : public IVP_SurfaceManager
{
public:
    IVP_SurfaceManager_Default();
    ~IVP_SurfaceManager_Default() override;

    IVP_Compact_Ledge*   get_single_convex() override;
    float*  get_mass_center(float* OutVec3) override;
    void    get_radius_and_radius_dev_to_given_center(void* Param1, float* Param2, float* Param3) override;
    void    get_rotation_inertia(void* Param1) override;
    void    get_all_ledges_within_radius(const float* Center3, float Radius, void* Param3,
                                         void* Param4, void* Param5,
                                         IVP_SurfaceManager_OutList* OutList) override;
    void    get_all_terminal_ledges(IVP_SurfaceManager_OutList* OutList) override;
    void    insert_all_ledges_hitting_ray(IVP_Ray_Solver* Param1, IVP_Real_Object* Param2) override;
    int32_t get_type() override;

    // A zero-filled 0x20-byte block, 16-byte aligned, from the module's
    // aligned allocator ivp_malloc_aligned (which stores magic 0x65981234 at
    // the raw base and the raw pointer just below the aligned address); freed
    // with ivp_free_aligned. Never written again in this module:
    // get_single_convex returns it and get_all_ledges_within_radius /
    // get_all_terminal_ledges append it to the caller's list. Contents opaque:
    // a zero record is not a valid IVP_Compact_Ledge, although
    // get_single_convex returns it typed as one (the original does the same).
    void* GeometryBlock;
};

// GeometryBlock's size and alignment.
constexpr std::size_t kIVPSurfaceManagerGeometryBlockSize  = 0x20;
constexpr std::size_t kIVPSurfaceManagerGeometryBlockAlign = 0x10;

// The module's single static IVP_SurfaceManager_Default, built by a static
// initializer and destroyed at exit. The original has no getter: IVP_Ball's
// constructor takes the address directly.
extern IVP_SurfaceManager_Default g_IVP_DefaultSurfaceManager;

#pragma pack(pop)
