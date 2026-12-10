// Implementation of IVP_SurfaceManager_Polygon (ivp_surman_polygon.h): the surface queries
// answered from one compiled IVP_Compact_Surface.
//
// x87 stack values are double; each float store rounds.
//
// Retail: Common.dll (Ipion physics), IVP_SurfaceManager_Polygon.

#include "ivp_surman_polygon.h"

#include <cmath>

#include "../ivp_collision/ivp_compact_ledge_solver.h"
#include "../ivp_collision/ivp_compact_surface.h"
#include "../ivp_collision/ivp_ray_solver.h"
#include "../ivp_utility/ivp_u_bigvector.h"

// Types and helpers local to this file.
namespace
{
    void IVP_SurManPolygonAppendLedge(IVP_SurfaceManager_OutList* OutList, const IVP_Compact_Ledge* Ledge)
    {
        // Grow only when Count >= Capacity (signed).
        if (!(OutList->Count < OutList->Capacity))
            OutList->grow();
        OutList->Elems[OutList->Count] = const_cast<IVP_Compact_Ledge*>(Ledge);
        OutList->Count = OutList->Count + 1;
    }

    // The stack object get_all_ledges_within_radius builds and hands to
    // CollectLedgesWithinRadius as `this`: {observer - r (3 floats), observer + r
    // (3 floats), 0, 0}. CollectLedgesWithinRadius only passes `this` on to its own
    // recursion and never reads a field.
    struct FIVP_LedgeRadiusQuery
    {
        float   Min[3];
        float   Max[3];
        int32_t Zero[2];

        void CollectLedgesWithinRadius(const IVP_Compact_Ledgetree_Node* Node, const float* Center, float Radius,
                                       IVP_SurfaceManager_OutList* OutList) const;
    };

    // d = node.center - observer (dx unrounded, dy/dz floats). Misses when
    // reach^2 < |d|^2 or unordered, or when any box_sizes[k] * float(radius * 0.004f) + r
    // does not strictly exceed |d_k|. A node with a ledge (terminal or inner hull ledge)
    // appends it and stops; otherwise recurse left, continue right. A terminal node
    // without a ledge offset uses node + 0 as the ledge; a two-triangle ledge
    // must also pass r^2 >= calc_qlen_PF_F_space(...).
    // Retail: 0x0634a9b0
    void FIVP_LedgeRadiusQuery::CollectLedgesWithinRadius(const IVP_Compact_Ledgetree_Node* Node, const float* Center,
                                                          float Radius, IVP_SurfaceManager_OutList* OutList) const
    {
        for (;;)
        {
            const double Dx = (double)(Node->center[0]) - Center[0];
            const float Dy = (float)((double)(Node->center[1]) - Center[1]);
            const float Dz = (float)((double)(Node->center[2]) - Center[2]);
            const double Reach = (double)(Radius) + Node->radius;
            const double QuadDist = ((double)(Dz) * Dz + (double)(Dy) * Dy) + Dx * Dx;
            if (!(Reach * Reach >= QuadDist))
                return;

            const float Scale = (float)((double)(Node->radius) * (double)(0.004f));
            if (!((double)(Node->box_sizes[0]) * Scale + Radius > std::fabs(Dx)))
                return;
            if (!((double)(Node->box_sizes[1]) * Scale + Radius > std::fabs((double)(Dy))))
                return;
            if (!((double)(Node->box_sizes[2]) * Scale + Radius > std::fabs((double)(Dz))))
                return;

            if (Node->offset_compact_ledge != 0)
            {
                const IVP_Compact_Ledge* Ledge = Node->get_compact_ledge();
                if (Ledge != nullptr)
                {
                    IVP_SurManPolygonAppendLedge(OutList, Ledge);
                    return;
                }
            }

            if (Node->offset_right_node == 0)
            {
                const IVP_Compact_Ledge* Ledge = Node->get_compact_ledge();
                if (Ledge->GetNTriangles() == 2)
                {
                    const double QuadFaceDist = IVP_Compact_Ledge_Solver::calc_qlen_PF_F_space(
                        Ledge, Ledge->GetFirstTriangle(), reinterpret_cast<const IVP_U_Point*>(Center));
                    if (!((double)(Radius) * Radius >= QuadFaceDist))
                        return;
                }
                IVP_SurManPolygonAppendLedge(OutList, Ledge);
                return;
            }

            CollectLedgesWithinRadius(Node->left_son(), Center, Radius, OutList);
            Node = Node->right_son();
        }
    }
} // namespace

IVP_SurfaceManager_Polygon::IVP_SurfaceManager_Polygon(const IVP_Compact_Surface* CompactSurface)
    : compact_surface(CompactSurface)
{
}

// Only the vptr restores.
// Retail: 0x0634ad60
IVP_SurfaceManager_Polygon::~IVP_SurfaceManager_Polygon()
{
}

// Retail: 0x0634ad40
IVP_Compact_Ledge* IVP_SurfaceManager_Polygon::get_single_convex()
{
    const IVP_Compact_Ledgetree_Node* Root = compact_surface->get_compact_ledge_tree_root();
    if (Root->offset_right_node == 0)
        return const_cast<IVP_Compact_Ledge*>(Root->get_compact_ledge());
    if (Root->offset_compact_ledge != 0)
        return const_cast<IVP_Compact_Ledge*>(Root->get_compact_ledge());
    return nullptr;
}

// Three dword copies of mass_center. The original returns mass_center.z's bits; no
// caller reads the result, the port returns OutVec3.
// Retail: 0x0634ac70
float* IVP_SurfaceManager_Polygon::get_mass_center(float* OutVec3)
{
    OutVec3[0] = compact_surface->mass_center[0];
    OutVec3[1] = compact_surface->mass_center[1];
    OutVec3[2] = compact_surface->mass_center[2];
    return OutVec3;
}

// D = sqrt((dz*dz + dy*dy) + dx*dx) with d = mass_center - center (stack);
// *radius = float(d + upper_limit_radius);
// *radius_dev = float(d + max_factor_surface_deviation * upper_limit_radius * 0.004f), the
// deviation byte loaded as a 64-bit integer.
// Retail: 0x0634acb0
void IVP_SurfaceManager_Polygon::get_radius_and_radius_dev_to_given_center(void* Param1, float* Param2, float* Param3)
{
    const IVP_U_Point* Center = static_cast<const IVP_U_Point*>(Param1);
    float* OutRadius = Param2;
    float* OutRadiusDev = Param3;

    const double Dx = (double)(compact_surface->mass_center[0]) - Center->k[0];
    const double Dy = (double)(compact_surface->mass_center[1]) - Center->k[1];
    const double Dz = (double)(compact_surface->mass_center[2]) - Center->k[2];
    const double Dist = std::sqrt((Dz * Dz + Dy * Dy) + Dx * Dx);

    *OutRadius = (float)(Dist + compact_surface->upper_limit_radius);

    const int64_t Deviation = static_cast<int64_t>(compact_surface->max_deviation_and_size & 0xff);
    *OutRadiusDev = (float)((double)(Deviation) * compact_surface->upper_limit_radius *
                                       (double)(0.004f) + Dist);
}

// Three dword copies of rotation_inertia.
// Retail: 0x0634ac90
void IVP_SurfaceManager_Polygon::get_rotation_inertia(void* Param1)
{
    float* Out = static_cast<float*>(Param1);
    Out[0] = compact_surface->rotation_inertia[0];
    Out[1] = compact_surface->rotation_inertia[1];
    Out[2] = compact_surface->rotation_inertia[2];
}

// Builds the observer +/- radius box (floats, never read) and walks the
// ledge tree: from the surface root when no root ledge is given, otherwise from the two sons
// of the root ledge's own tree node (ledge + ledge->LedgetreeNodeOffset).
// Retail: 0x0634ab90
void IVP_SurfaceManager_Polygon::get_all_ledges_within_radius(const float* Center3, float Radius, void* Param3,
                                                              void* /*Param4*/, void* /*Param5*/,
                                                              IVP_SurfaceManager_OutList* OutList)
{
    FIVP_LedgeRadiusQuery Query;
    Query.Max[0] = (float)((double)(Radius) + Center3[0]);
    Query.Zero[0] = 0;
    Query.Zero[1] = 0;
    Query.Max[1] = (float)((double)(Radius) + Center3[1]);
    Query.Max[2] = (float)((double)(Radius) + Center3[2]);
    Query.Min[0] = (float)((double)(Center3[0]) - Radius);
    Query.Min[1] = (float)((double)(Center3[1]) - Radius);
    Query.Min[2] = (float)((double)(Center3[2]) - Radius);

    const IVP_Compact_Ledge* RootLedge = static_cast<const IVP_Compact_Ledge*>(Param3);
    if (RootLedge == nullptr)
    {
        Query.CollectLedgesWithinRadius(compact_surface->get_compact_ledge_tree_root(), Center3, Radius, OutList);
        return;
    }

    const IVP_Compact_Ledgetree_Node* RootNode = reinterpret_cast<const IVP_Compact_Ledgetree_Node*>(
        reinterpret_cast<const char*>(RootLedge) + RootLedge->LedgetreeNodeOffset);
    Query.CollectLedgesWithinRadius(RootNode->left_son(), Center3, Radius, OutList);
    Query.CollectLedgesWithinRadius(RootNode->right_son(), Center3, Radius, OutList);
}

// Retail: 0x0634ac50
void IVP_SurfaceManager_Polygon::get_all_terminal_ledges(IVP_SurfaceManager_OutList* OutList)
{
    IVP_Compact_Ledge_Solver::get_all_ledges(compact_surface, OutList);
}

// An IVP_Ray_Solver_Os on the stack, then check_ray_against_compact_surface on the
// surface -- the non-virtual compact-surface entry.
// Retail: 0x0634ab60
void IVP_SurfaceManager_Polygon::insert_all_ledges_hitting_ray(IVP_Ray_Solver* Param1, IVP_Real_Object* Param2)
{
    IVP_Ray_Solver_Os RaySolverOs(Param1, Param2);
    RaySolverOs.check_ray_against_compact_surface(compact_surface);
}

// IVP_SURMAN_POLYGON.
// Retail: 0x06325390
int32_t IVP_SurfaceManager_Polygon::get_type()
{
    return 0;
}
