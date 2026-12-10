// Declarations of IVP ray casting: IVP_Ray_Solver, IVP_Ray_Solver_Os, IVP_Ray_Solver_Min_Hash and
// IVP_Ray_Hit_Listener, plus the IVP_Ray_Solver_Template a caller fills.
//
// IVP_Ray_Solver_Min_Hash derives from IVP_Ray_Solver, which derives from IVP_Ray_Hit_Listener.
// IVP_Ray_Solver_Os has one virtual function, check_ray_against_compact_ledge_os, and no virtual
// destructor; PhySys::CRaySolverMaskedSurface overrides that function.
//
// Retail: Common.dll (Ipion physics), IVP_Ray_Solver.

#pragma once

#include <cstddef>
#include <cstdint>
#include "../ivp_utility/ivp_math.h"
#include "../ivp_utility/ivp_min_hash.h"

class IVP_Real_Object;
class IVP_Environment;
class IVP_OV_Node;
class IVP_OV_Tree_Manager;
class IVP_Compact_Ledge;
class IVP_Compact_Triangle;
class IVP_Compact_Surface;
class IVP_Compact_Ledgetree_Node;

#pragma pack(push, 4)

// What a caller fills before constructing an IVP_Ray_Solver.
struct IVP_Ray_Solver_Template
{
    IVP_U_Point ray_start_point;        // x, y, z read
    IVP_U_Point ray_normized_direction; // x, y, z read
    float       ray_length;
    int32_t     ray_flags;              // see IVP_Ray_Solver::ray_flags
};

// Receives the hits a ray solver finds.
class IVP_Ray_Hit_Listener
{
public:
    // Called with (object, ledge, triangle, hit distance, hit surface normal in the
    // object's space). The ball path passes ledge = triangle = nullptr.
    virtual void add_hit_object(IVP_Real_Object* Object, const IVP_Compact_Ledge* Ledge,
                                const IVP_Compact_Triangle* Triangle, float HitDist,
                                IVP_U_Point* HitSurfaceNormal) = 0;

    virtual ~IVP_Ray_Hit_Listener() {}
};

// check_ray_against_box: the Cohen-Sutherland out-code of a ray end point against
// the box [Min, Max] (a bit set when the point lies below Min / above Max on that axis).
enum EIVP_RayBoxOutCode
{
    IVP_RAY_OUT_BELOW_X = 0x01,
    IVP_RAY_OUT_ABOVE_X = 0x02,
    IVP_RAY_OUT_BELOW_Y = 0x04,
    IVP_RAY_OUT_ABOVE_Y = 0x08,
    IVP_RAY_OUT_BELOW_Z = 0x10,
    IVP_RAY_OUT_ABOVE_Z = 0x20,
};

// IVP_Ray_Solver::ray_flags: which objects check_ray_against_object skips.
// Static means the movement state IVP_MT_STATIC.
enum EIVP_RaySolverFlag
{
    IVP_RAY_SOLVER_IGNORE_PHANTOMS = 0x1, // objects with a controller_phantom
    IVP_RAY_SOLVER_IGNORE_MOVEABLES = 0x2, // objects that are not static
    IVP_RAY_SOLVER_IGNORE_STATICS = 0x4,   // static objects
};

// Casts one ray in world space against the objects of an environment.
class IVP_Ray_Solver : public IVP_Ray_Hit_Listener
{
public:
    IVP_U_Point ray_start_point;
    IVP_U_Point ray_end_point;          // start + length * direction
    IVP_U_Point ray_center_point;       // start + (length * 0.5) * direction
    IVP_U_Point ray_normized_direction;
    float       ray_length;
    // Filter bits tested by check_ray_against_object (EIVP_RaySolverFlag).
    int32_t     ray_flags;

    explicit IVP_Ray_Solver(const IVP_Ray_Solver_Template* Template);

    // For the two axes AxisB then AxisA:
    // V = direction[k] * length * PlaneDist must lie within
    // [(Lo[k] - start[k]) * Scale, (Hi[k] - start[k]) * Scale]; returns 1 when both do.
    int check_ray_against_box_face(float PlaneDist, float Scale, const float* Lo, const float* Hi,
                                   int16_t AxisA, int16_t AxisB);

    // Segment start..end against the box [Min, Max].
    int check_ray_against_box(const float* Min, const float* Max);

    // Retail takes the IVP_Ball as an IVP_Real_Object.
    void check_ray_against_ball(IVP_Real_Object* Ball);

    void check_ray_against_object(IVP_Real_Object* Object);

    // Recursive walk of the OV (object volume) tree.
    void check_ray_against_ov_node(IVP_OV_Node* Node, IVP_OV_Tree_Manager* Manager);

    void check_ray_against_all_objects_in_sim(const IVP_Environment* Environment);
};

// One hit recorded by IVP_Ray_Solver_Min_Hash. Only x/y/z of the normal are written.
struct IVP_Ray_Hit
{
    IVP_U_Point                 hit_surface_direction_os; // x, y, z; hesse not written
    IVP_Real_Object*            hit_real_object;
    const IVP_Compact_Ledge*    hit_compact_ledge;
    const IVP_Compact_Triangle* hit_compact_triangle;
    float                       hit_distance;
};

// Collects up to 0x100 hits, ordered by distance in min_hash. The hit count
// is min_hash.counter, raised by min_hash.add.
// The original has no out-of-line constructor: PhySys builds it inline.
class IVP_Ray_Solver_Min_Hash : public IVP_Ray_Solver
{
public:
    IVP_U_Min_Hash min_hash;
    IVP_Ray_Hit    hits[0x100];

    explicit IVP_Ray_Solver_Min_Hash(const IVP_Ray_Solver_Template* Template)
        : IVP_Ray_Solver(Template)
        , min_hash(8)
    {
    }

    ~IVP_Ray_Solver_Min_Hash() override {}

    // Defined in ivp_ray_solver.cpp.
    void add_hit_object(IVP_Real_Object* Object, const IVP_Compact_Ledge* Ledge,
                        const IVP_Compact_Triangle* Triangle, float HitDist,
                        IVP_U_Point* HitSurfaceNormal) override;
};

// The ray carried into one object's space. Built on the stack by
// IVP_SurfaceManager_Polygon::insert_all_ledges_hitting_ray and by PhySys.
class IVP_Ray_Solver_Os
{
public:
    IVP_U_Point      ray_start_point;        // object space
    IVP_U_Point      ray_center_point;
    IVP_U_Point      ray_end_point;
    IVP_U_Point      ray_normized_direction;
    IVP_Ray_Solver*  ray_solver;             // receives add_hit_object
    IVP_Real_Object* object;
    float            ray_length;

    IVP_Ray_Solver_Os(IVP_Ray_Solver* RaySolver, IVP_Real_Object* Object);

    // Returns 1 when a hit was reported.
    virtual int check_ray_against_compact_ledge_os(const IVP_Compact_Ledge* Ledge);

    // Recursive ledge-tree walk.
    void check_ray_against_ledge_tree_node(const IVP_Compact_Ledgetree_Node* Node);

    void check_ray_against_compact_surface(const IVP_Compact_Surface* Surface);
};

#pragma pack(pop)
