// Declaration of IVP_SurfaceManager_Polygon: the surface manager of every polygon (IVP_POLYGON)
// real object, answering the IVP_SurfaceManager queries from one compiled IVP_Compact_Surface.
//
// Retail: Common.dll (Ipion physics), IVP_SurfaceManager_Polygon.

#pragma once

// IVP_SurfaceManager_Polygon -- the surface manager of every polygon (IVP_POLYGON) real
// object: it answers the IVP_SurfaceManager queries from one compiled IVP_Compact_Surface.
//
// The constructor is inlined at every site in the original. PhySys::CPhySurfaceManager
// derives from it, adding an owner pointer and overriding get_all_ledges_within_radius,
// get_all_terminal_ledges, insert_all_ledges_hitting_ray and the destructor; PhySys calls
// the base implementations of those three methods directly.

#include <cstdint>
#include "ivp_surface_manager.h"

class IVP_Compact_Surface;

#pragma pack(push, 4)

class IVP_SurfaceManager_Polygon : public IVP_SurfaceManager
{
public:
    // Inlined in the original (see above): stores the surface.
    explicit IVP_SurfaceManager_Polygon(const IVP_Compact_Surface* CompactSurface);

    // Only restores the vptr.
    ~IVP_SurfaceManager_Polygon() override;

    // The root's ledge when the root is terminal, otherwise the root's
    // hull ledge if it has one, otherwise null. Returns const IVP_Compact_Ledge*.
    IVP_Compact_Ledge* get_single_convex() override;

    // Copies IVP_Compact_Surface::mass_center (3 floats) to OutVec3.
    float* get_mass_center(float* OutVec3) override;

    // Param1 = const IVP_U_Point* center, Param2 = float* radius,
    // Param3 = float* radius_deviation.
    void get_radius_and_radius_dev_to_given_center(void* Param1, float* Param2, float* Param3) override;

    // Param1 = float* out (3 floats of rotation_inertia).
    void get_rotation_inertia(void* Param1) override;

    // Center3 = observer position in object space, Param3 = root ledge
    // (const IVP_Compact_Ledge*, may be null), Param4/Param5 (other object / other reference
    // ledge) are not read by this implementation.
    void get_all_ledges_within_radius(const float* Center3, float Radius, void* Param3,
                                      void* Param4, void* Param5,
                                      IVP_SurfaceManager_OutList* OutList) override;

    // Every terminal ledge of the surface (IVP_Compact_Ledge_Solver::get_all_ledges).
    void get_all_terminal_ledges(IVP_SurfaceManager_OutList* OutList) override;

    // Param1 = IVP_Ray_Solver*, Param2 = IVP_Real_Object*.
    void insert_all_ledges_hitting_ray(IVP_Ray_Solver* Param1, IVP_Real_Object* Param2) override;

    int32_t get_type() override;

    const IVP_Compact_Surface* compact_surface;
};

#pragma pack(pop)
