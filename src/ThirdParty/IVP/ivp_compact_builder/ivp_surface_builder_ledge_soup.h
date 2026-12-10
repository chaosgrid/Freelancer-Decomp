// Declaration of IVP_SurfaceBuilder_Ledge_Soup: collects already-built IVP_Compact_Ledges and
// compiles them into one IVP_Compact_Surface blob.
//
// The blob holds a ledge tree (a recursive spatial split), the ledges (vertices welded through a
// point hash when several are merged) and the mass-property header. Details below.
//
// Retail: Common.dll (Ipion physics), IVP_SurfaceBuilder_Ledge_Soup.

#pragma once

#include <cstdint>

#include "../ivp_collision/ivp_compact_ledge.h"
#include "../ivp_collision/ivp_compact_surface.h"
#include "../ivp_utility/ivp_u_vector.h"
#include "../ivp_utility/ivp_vhash.h"

struct IVP_SurfaceManager_OutList; // ivp_surface_manager.h (retail IVP_U_BigVector)
struct IVP_U_Matrix;               // ivp_math.h

// Collects already-built IVP_Compact_Ledges via InsertLedge() and
// Compile()s them into one IVP_Compact_Surface blob: a ledge tree (built by
// a recursive spatial split), the ledges (vertices welded through a point
// hash when several are merged), and the mass-property header.
// Both callers (PhyArch::GetDefaultPart and an OBB-corner builder) use a
// stack instance, insert exactly one ledge and pass no options (default
// {0,1,0,1}), so the N-ledge split / weld paths and the options[0] root-hull
// path are never reached; they are kept anyway.
//
// The six vector members are IVP_U_Vector<T>.
//   m_Ledges: the inserted ledges.
//   m_LeafNodes / m_AllNodes / m_HullNodes: BuildNode lists (one leaf per
//     ledge; every node, owning; the root hull). m_HullNodes' only writer is
//     BuildRootConvexHull (the options[0] root hull), so it is always empty.
//   m_VectorD/E: never read or written by any code in the class; element type
//     unknown.
class IVP_SurfaceBuilder_Ledge_Soup
{
public:
    IVP_SurfaceBuilder_Ledge_Soup();

    // A null ledge is dropped (retail logs a warning first).
    void InsertLedge(IVP_Compact_Ledge* ledge);

private:
    // Unaligned 16-byte point; the alignas(16) IVP_U_Float_Point would pad
    // the class past its retail size of 0x94.
    struct RawPoint3f
    {
        float X, Y, Z, Pad;
    };

    // One node of the build tree, allocated per inserted ledge (leaf,
    // BuildLeafNodes) or per internal split (SplitBuildNodeList), held in
    // m_LeafNodes / m_AllNodes and compiled recursively by CompileNode.
    struct BuildNode
    {
        uint32_t ScratchIndex;  // +0x00: the node's 1-based slot in m_BuildTreeScratch (leaves only); never read.
        float Center[3];        // +0x04
        // +0x10: never read. SplitBuildNodeList writes it with the unwritten fourth value of its center
        // IVP_U_Point (uninitialised in the original, 0 here).
        uint32_t m_Unknown10;
        float Radius;           // +0x14
        uint8_t Octant[3];      // +0x18..+0x1a: per-axis octant/bucket-split classification bytes (0..2).
        uint8_t m_Pad1b;        // +0x1b: unused pad byte (CompileNode writes 0 to the compiled copy's byte).
        // +0x1c: the source ledge until MergeLedgesIntoSurface repoints it at its copy inside the compiled
        // blob; null on split nodes without a hull.
        IVP_Compact_Ledge* Ledge;
        BuildNode* Child0;      // +0x20: first child (0 => this is a leaf node).
        BuildNode* Child1;      // +0x24: second child.
    };
    static_assert(sizeof(BuildNode) == 0x28,
                  "must match retail size -- FUN_0636a350/FUN_0636a860 both operator_new(0x28) + REP STOSD (ECX=0xa dwords) this struct");

    // CompileNode() writes one IVP_Compact_Ledgetree_Node
    // (ivp_collision/ivp_compact_surface.h) per compiled BuildNode,
    // bump-allocated from m_CompactNodeCursor.

    // The leaf ledges of the compiled surface are collected by
    // IVP_Compact_Ledge_Solver::get_all_ledges (ivp_compact_ledge_solver.cpp)
    // into an IVP_SurfaceManager_OutList.

    // The volume / first-moment accumulator of AccumulateVolumeIntegral /
    // AccumulateLedgeVolume / AccumulateTriangleVolume. The original's
    // constructor leaves Field_0x0C unset; here every field starts at zero.
    struct FVolumeIntegralAccumulator
    {
        float Moment[3];     // sum of 0.25*D*p over every triangle vertex
        float Field_0x0C;    // nothing reads or writes it
        float NormalQuadSum; // sum of |n|^2
        float Volume6;       // sum of D = n . P0 (six times the volume)

        FVolumeIntegralAccumulator()
            : Moment{ 0.0f, 0.0f, 0.0f }
            , Field_0x0C(0.0f)
            , NormalQuadSum(0.0f)
            , Volume6(0.0f)
        {
        }
    };

    // The accumulator of AccumulateAxisIntegral /
    // AccumulateTriangleAxisIntegral; starts as {csys, 0, 0, 0}.
    struct FAxisIntegralAccumulator
    {
        const IVP_U_Matrix* Csys;
        float Mass;
        float SumA;
        float SumB;

        explicit FAxisIntegralAccumulator(const IVP_U_Matrix* InCsys)
            : Csys(InCsys)
            , Mass(0.0f)
            , SumA(0.0f)
            , SumB(0.0f)
        {
        }
    };

    // An entry of the calloc'd m_BuildTreeScratch array (a doubly linked
    // index). Entry [0] is a header whose NextIndexOrCount holds the current
    // root entry's index (read by CompileTree()); entries [1..n] are the
    // build-tree nodes.
    struct BuildTreeScratchEntry
    {
        // Previous entry's index in the doubly-linked chain (or the root-slot's own bookkeeping for entry 0).
        int16_t PrevIndex;
        // Next entry's index (0 = end of chain), or for entry [0] the current root entry's index.
        int16_t NextIndexOrCount;
        // The BuildNode this entry represents (entries [1..n] only; entry [0]'s payload is never written or read).
        BuildNode* Payload;
    };

    IVP_Compact_Surface* m_CompactSurface;     // +0x00: the built surface blob; handed to the caller (and cleared) at the end of Compile().

    int32_t m_LeafCount;        // +0x04: m_Ledges.Len() at BuildLeafNodes() time; Compile() shrink-copies the blob when > 1.
    int32_t m_SplitNodeCount;   // +0x08: ledgetree node count to reserve: FinalizeBuildTree seeds it with m_LeafCount, each internal split adds one. Sizes the node array in BuildCompactSurface().
    float m_MinRadius;          // +0x0c: smallest leaf radius so far; 0.0f means "unset".
    int32_t m_LeafByteTotal;    // +0x10: += 0x28 per leaf built; never read.

    BuildTreeScratchEntry* m_BuildTreeScratch;                   // +0x14: calloc(n+1, sizeof(BuildTreeScratchEntry)) from BuildLeafNodes(); walked by CompileTree(), freed by FreeBuildState().
    IVP_U_Vector<IVP_Compact_Ledge> m_Ledges;   // +0x18: the inserted ledges.
    IVP_U_Vector<BuildNode> m_HullNodes;        // +0x20: always empty (only writer: BuildRootConvexHull).
    IVP_U_Vector<BuildNode> m_LeafNodes;        // +0x28: one leaf per ledge, appended by BuildLeafNodes().
    RawPoint3f m_BBoxMin;                       // +0x30: constructor sets 1e6f per axis; SplitBuildNodeList reuses it as scratch.
    RawPoint3f m_BBoxMax;                       // +0x40: constructor sets -1e6f per axis; same scratch reuse.
    int32_t m_SplitAxis;                        // +0x50: axis (0/1/2) of the largest bbox extent, set by BuildLeafNodes() only when m_LeafCount > 1; never read.
    uint8_t m_Unknown54[0x4];                   // +0x54..+0x57: zeroed by the constructor; never accessed
    uint32_t m_Unknown58;                       // +0x58: zeroed by the constructor; never read
    IVP_U_Vector<void> m_VectorD;                // +0x5c: never used (see the class comment).
    IVP_U_Vector<void> m_VectorE;                // +0x64: never used.
    const int32_t* m_CompileOptions;                // +0x6c: the 4-dword options block; Compile() defaults a null one to {0,1,0,1} (both callers pass null).

    uint8_t* m_VertexWriteCursor; // +0x70: blob + 0x30 seeded by BuildCompactSurface(); read once by MergeLedgesIntoSurface() and never written back.
    uint8_t* m_VertexDedupBase;   // +0x74: welded-point pool (weld path only); zeroed otherwise.
    uint32_t m_VertexDedupCount;  // +0x78: welded-point count (weld path only); zeroed otherwise.
    // +0x7c: point hash built by BuildCompactSurface() when more than one ledge is merged with options[2]==0
    // and options[3] in {1,2}; deleted after MergeLedgesIntoSurface().
    IVP_VHash* m_VertexDedupIndex;

    IVP_Compact_Ledgetree_Node* m_CompactNodeCursor; // +0x80: bump cursor into the blob's ledgetree node array; CompileNode() advances it by 0x1c.
    uint8_t m_Unknown84[0x8];                   // +0x84..+0x8b: zeroed by the constructor; never accessed
    IVP_U_Vector<BuildNode> m_AllNodes;         // +0x8c: owns the BuildNodes (FreeBuildState frees them).

    // AABB of a BuildNode list into caller-supplied outMin / outMax
    // (SplitBuildNodeList passes m_BBoxMin / m_BBoxMax as scratch).
    static void ComputeNodeListBounds(const IVP_U_Vector<BuildNode>& nodes, float outMin[3], float outMax[3]);

    // One center axis, as SplitBuildNodeList reads it.
    static float GetCenterAxis(const BuildNode* node, int axis) { return node->Center[axis]; }

    // AABB of one ledge over every triangle edge's start point.
    static void ComputeLedgeBounds(const IVP_Compact_Ledge* ledge, float outMin[3], float outMax[3]);

    // One leaf BuildNode per ledge (center = bbox midpoint,
    // radius = distance to the max corner, 3 octant bytes), linked into a
    // fresh m_BuildTreeScratch; grows m_BBoxMin / m_BBoxMax over every leaf
    // sphere and, with more than one ledge, sets m_SplitAxis.
    void BuildLeafNodes();

    // Recursively compiles one BuildNode (and, for internal nodes, both its
    // children) into a bump-allocated IVP_Compact_Ledgetree_Node at
    // m_CompactNodeCursor. Returns the node written (the cursor value read on
    // entry, before the bump).
    IVP_Compact_Ledgetree_Node* CompileNode(BuildNode* source);

    // Compiles the tree from m_BuildTreeScratch's root entry via
    // CompileNode(), then clears the root index.
    void CompileTree();

    // Frees m_LeafNodes's array (its nodes are shared with
    // m_AllNodes), every BuildNode in m_AllNodes and its array, and
    // m_BuildTreeScratch.
    void FreeBuildState();

    // Collects m_BuildTreeScratch's root chain, seeds
    // m_SplitNodeCount = m_LeafCount, reduces the chain to one root via
    // SplitBuildNodeList() and stores it in the root slot. The float
    // argument (Compile() passes 1.0f) is unused.
    void FinalizeBuildTree(float unusedThreshold);

    // Reduces a BuildNode list to one node. 1 element: that element; 2: one
    // split node; more: a recursive spatial split (per-axis mean +- epsilon
    // buckets, neighbour tie-breaks, bbox-volume axis choice). Only the
    // 1-element case is ever reached.
    BuildNode* SplitBuildNodeList(IVP_U_Vector<BuildNode>& list);

    // Copies one source IVP_Compact_Ledge into the m_CompactSurface blob at
    // destCursor and returns the number of bytes written. Without a vertex
    // hash it copies the whole ledge ((SizeAndFlags>>8)<<4 bytes); with one it
    // copies header+triangles only and welds the points into the shared pool
    // at m_VertexDedupBase.
    uint32_t CopyLedgeIntoSurface(const IVP_Compact_Ledge* sourceLedge, IVP_Compact_Ledge* destCursor);

    // Depth-first collection of the source ledges below a build node (a node
    // with a ledge is a leaf; otherwise Child0 is recursed and the walk
    // continues with Child1).
    static void CollectNodeLedges(IVP_U_Vector<IVP_Compact_Ledge>& OutLedges, const BuildNode* Node);

    // Compile()'s options[0] step - convex hull of every ledge below the root
    // build node, added to m_Ledges, stored as the root's ledge and queued in
    // m_HullNodes.
    void BuildRootConvexHull();

    // Walks m_LeafNodes then m_HullNodes, copying each node's
    // ledge into the blob via CopyLedgeIntoSurface() and repointing the
    // node at the copy; frees the source ledges when m_CompileOptions[1]
    // == 1 (the default), then clears m_Ledges.
    void MergeLedgesIntoSurface();

    // Allocates the blob (m_SplitNodeCount ledgetree nodes plus
    // every node's ledge, 16-byte aligned), writes the header, builds the
    // point hash when welding (see m_VertexDedupIndex), runs
    // MergeLedgesIntoSurface() and sets m_CompactNodeCursor. False when the
    // allocation fails.
    bool BuildCompactSurface();

    // Componentwise min / max (components z, y, x): min copies on less or
    // unordered, max only on greater. Only caller: the fallback of
    // ComputeMassProperties.
    static void ComponentwiseMin3(float inout[3], const float other[3]);
    static void ComponentwiseMax3(float inout[3], const float other[3]);

    // The fallback tail of ComputeMassProperties: the combined AABB of every leaf, its midpoint as center of
    // mass and an isotropic inertia from its diagonal. See the .cpp.
    static void ComputeBoundingSphereMassPropertiesFallback(const IVP_SurfaceManager_OutList& leaves,
                                                              float outCenterOfMass[3], float outRotationInertia[3]);

    // One triangle's volume / first-moment contribution.
    static void AccumulateTriangleVolume(FVolumeIntegralAccumulator& Acc, const IVP_Compact_Ledge* Ledge,
                                         const IVP_Compact_Triangle* Triangle);
    // Every triangle of one ledge, ascending.
    static void AccumulateLedgeVolume(FVolumeIntegralAccumulator& Acc, const IVP_Compact_Ledge* Ledge);
    // Every leaf ledge, descending.
    static void AccumulateVolumeIntegral(FVolumeIntegralAccumulator& Acc, const IVP_SurfaceManager_OutList& Leaves);

    // One triangle's axis-integral contribution (A, B, C an axis
    // permutation). Points go through Acc.Csys->vimult4.
    static void AccumulateTriangleAxisIntegral(FAxisIntegralAccumulator& Acc, const IVP_Compact_Ledge* Ledge,
                                               const IVP_Compact_Triangle* Triangle, int32_t AxisA, int32_t AxisB,
                                               int32_t AxisC);

    // The axis integral of every leaf (descending) in the Csys frame;
    // ComputeMassProperties calls it with (0,1,2), (1,2,0), (2,0,1).
    // Mass below 1e-10 (or unordered) gives (0, 0, 1.0f).
    static void AccumulateAxisIntegral(const IVP_SurfaceManager_OutList& Leaves, int32_t AxisA, int32_t AxisB, int32_t AxisC,
                                       const IVP_U_Matrix* Csys, float* OutNormalized1, float* OutRawMass,
                                       float* OutNormalized2);

    // Mirtich's polyhedral mass properties over every leaf ledge:
    //  1. Csys = identity; a zeroed accumulator; AccumulateVolumeIntegral.
    //  2. Mirtich path only when Volume6 > sqrt(NormalQuadSum)^3 * 1e-9f;
    //     otherwise the fallback (returns 0).
    //  3. Identity again; com = acc.Moment * float(1 / Volume6)
    //     -> *outCenterOfMass and Csys.vv.
    //  4. AccumulateAxisIntegral with (0,1,2) / (1,2,0) / (2,0,1); inertia =
    //     (sqrt(B3^2+B2^2), sqrt(B3^2+B1^2), sqrt(B1^2+B2^2)); returns 1.
    static bool ComputeMassProperties(const IVP_SurfaceManager_OutList& leaves,
                                       float outCenterOfMass[3], float outRotationInertia[3]);

    // Leaf collection (get_all_ledges) + ComputeMassProperties.
    static bool ComputeSurfaceMassProperties(const void* CompiledSurface,
                                              float outCenterOfMass[3], float outRotationInertia[3]);

    // Folds the farthest vertex distance from com into *upper and, when the
    // dev pointer is non-null, the largest distance of a vertex from the line
    // com + t*N of its triangle (N = calc_hesse_vec_object_not_normized) into
    // *dev -- the lever arm that bounds the normal speed of a rotating
    // surface (Ipion's max_surface_deviation).
    static void AccumulateLeafLedgeRadii(const IVP_Compact_Ledge* leaf, const float centerOfMass[3],
                                          float* upperLimitRadiusAccum, float* maxSurfaceDeviationAccum);

    // Zeroes both outputs, collects the leaves (get_all_ledges into a list of
    // capacity 0x400) and runs AccumulateLeafLedgeRadii on each, descending.
    // com is input only.
    static void ComputeSurfaceRadii(const void* CompiledSurface, const float centerOfMass[3],
                                     float* outUpperLimitRadius, float* outMaxSurfaceDeviation);

    // ComputeSurfaceMassProperties + ComputeSurfaceRadii, then com / inertia /
    // upper into the compiled surface header and a classification byte into
    // the low byte of max_deviation_and_size. See the .cpp.
    void ApplyMassPropertyHeader();

public:
    // Builds and returns the compact surface (owned by the
    // caller); nullptr when no ledge was inserted.
    // Order: BuildLeafNodes, FinalizeBuildTree,
    // [BuildRootConvexHull], BuildCompactSurface, CompileTree,
    // ApplyMassPropertyHeader, FreeBuildState, optional shrink-copy.
    void* Compile(const void* options = nullptr);
};
static_assert(sizeof(IVP_SurfaceBuilder_Ledge_Soup) == 0x94,
              "must match retail object size -- Common.dll+0x6369e70's ctor zeroes exactly 0x94 bytes (REP STOSD, ECX=0x25 dwords)");
