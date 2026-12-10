// Implementation of IVP_SurfaceBuilder_Ledge_Soup (ivp_surface_builder_ledge_soup.h): the ledge
// tree split, ledge merging with vertex welding, and the mass properties and radii of the
// compiled surface.
//
// Retail: Common.dll (Ipion physics), IVP_SurfaceBuilder_Ledge_Soup.

#include "ivp_surface_builder_ledge_soup.h"
#include "ivp_surface_builder_pointsoup.h"
#include "ivp_point_hash.h"
#include "../ivp_utility/ivp_message_router.h"
#include "../ivp_utility/ivp_math.h"
#include "../ivp_collision/ivp_compact_ledge_solver.h"
#include "../ivp_collision/ivp_compact_surface.h"
#include "../ivp_physics/ivp_surface_manager.h"

#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "../ivp_utility/ivp_malloc.h"

// Types and helpers local to this file.
namespace
{
    // Raw IEEE-754 bits as a float (retail constants are kept bit-exact).
    float BitsToFloat(uint32_t bits)
    {
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    }

    // Truncation as the C runtime's ftol does it. Every use in this file only
    // keeps the low byte, so a 32-bit truncation gives the same byte.
    int32_t RetailFtol(double Value)
    {
        return static_cast<int32_t>(Value);
    }

    // The growable leaf list on the stack of ComputeSurfaceMassProperties /
    // ComputeSurfaceRadii (retail: IVP_U_BigVector): {memsize, n_elems, elems}
    // with a malloc'd buffer of the given capacity that get_all_ledges grows.
    // The destructor (also run when an exception unwinds) frees elems unless
    // it is null or points at the inline storage right after the header.
    struct FLedgeSoupLeafList
    {
        IVP_SurfaceManager_OutList List;

        explicit FLedgeSoupLeafList(int32_t Capacity)
        {
            List.Capacity = Capacity;
            List.Count = 0;
            List.Elems = static_cast<IVP_Compact_Ledge**>(std::malloc(static_cast<size_t>(Capacity) * 4u));
        }

        ~FLedgeSoupLeafList()
        {
            if (List.Elems != reinterpret_cast<IVP_Compact_Ledge**>(&List + 1) && List.Elems != nullptr)
                std::free(List.Elems);
        }

        FLedgeSoupLeafList(const FLedgeSoupLeafList&) = delete;
        FLedgeSoupLeafList& operator=(const FLedgeSoupLeafList&) = delete;
    };

    // The reflected CRC-32 table (polynomial 0xEDB88320; entry[1] =
    // 0x77073096). constexpr so the table is constant-initialised and is
    // valid for IVP_PointHashIndex callers in other translation units at any
    // time.
    struct FLedgeSoupCrc32Table
    {
        uint32_t Entry[256];

        constexpr FLedgeSoupCrc32Table()
            : Entry{}
        {
            for (uint32_t I = 0; I < 256; ++I)
            {
                uint32_t C = I;
                for (int32_t K = 0; K < 8; ++K)
                    C = ((C & 1u) != 0) ? (0xEDB88320u ^ (C >> 1)) : (C >> 1);
                Entry[I] = C;
            }
        }
    };

    constexpr FLedgeSoupCrc32Table GLedgeSoupCrc32Table;
} // namespace

// See ivp_point_hash.h.
// Retail: 0x0636cfa0
unsigned IVP_PointHashIndex(const void* Point)
{
    const uint8_t* Bytes = static_cast<const uint8_t*>(Point);
    uint32_t Crc = 0xffffffffu;
    for (int32_t I = 0; I < 12; ++I)
        Crc = GLedgeSoupCrc32Table.Entry[(Bytes[I] ^ Crc) & 0xffu] ^ (Crc >> 8);
    return Crc | 0x80000000u;
}

// See ivp_point_hash.h.
// Retail: 0x0636cfe0
int IVP_PointHashCompare(const void* A, const void* B)
{
    return std::memcmp(A, B, 12) == 0 ? 1 : 0;
}

// Types and helpers local to this file.
namespace
{
    // The point hash of IVP_SurfaceBuilder_Ledge_Soup, created by
    // BuildCompactSurface. The original name of the class is not known.
    class FLedgeSoupPointHash : public IVP_VHash
    {
    public:
        explicit FLedgeSoupPointHash(int Size)
            : IVP_VHash(Size)
        {
        }

        int Compare(void* Elem0, void* Elem1) override
        {
            return IVP_PointHashCompare(Elem0, Elem1);
        }

        ~FLedgeSoupPointHash() override
        {
        }
    };
} // namespace

// The whole object zeroed, then the bbox corners set
// to the +-1e6f sentinels.
// Retail: 0x06369e70
IVP_SurfaceBuilder_Ledge_Soup::IVP_SurfaceBuilder_Ledge_Soup()
    : m_CompactSurface(nullptr)
    , m_LeafCount(0)
    , m_SplitNodeCount(0)
    , m_MinRadius(0.0f)
    , m_LeafByteTotal(0)
    , m_BuildTreeScratch(nullptr)
    , m_Ledges()
    , m_HullNodes()
    , m_LeafNodes()
    , m_BBoxMin{ BitsToFloat(0x49742400), BitsToFloat(0x49742400), BitsToFloat(0x49742400), 0.0f }
    , m_BBoxMax{ BitsToFloat(0xc9742400), BitsToFloat(0xc9742400), BitsToFloat(0xc9742400), 0.0f }
    , m_SplitAxis(0)
    , m_Unknown54{}
    , m_Unknown58(0)
    , m_VectorD()
    , m_VectorE()
    , m_CompileOptions(nullptr)
    , m_VertexWriteCursor(nullptr)
    , m_VertexDedupBase(nullptr)
    , m_VertexDedupCount(0)
    , m_VertexDedupIndex(nullptr)
    , m_CompactNodeCursor(nullptr)
    , m_Unknown84{}
    , m_AllNodes()
{
}

// Both corners start at the constructor's +-1e6f sentinels. Per node
// S = 0.004f * radius stays unrounded; the X and Y terms are rounded to float
// as float(oct * S), the Z term and the Z max candidate stay unrounded -- see
// the body.
// Retail: 0x0636a720
void IVP_SurfaceBuilder_Ledge_Soup::ComputeNodeListBounds(const IVP_U_Vector<BuildNode>& nodes, float outMin[3], float outMax[3])
{
    outMin[0] = outMin[1] = outMin[2] = BitsToFloat(0x49742400);
    outMax[0] = outMax[1] = outMax[2] = BitsToFloat(0xc9742400);

    const double kExtentScale = (double)(BitsToFloat(0x3B83126Fu));

    // n_elems is re-read every pass.
    for (int i = 0; i < nodes.Len(); ++i)
    {
        const BuildNode* node = nodes[i];
        const double Scaled = kExtentScale * node->Radius;                           // kept unrounded

        const float TermX = (float)((double)(node->Octant[0]) * Scaled);
        const float MinX = (float)((double)(node->Center[0]) - TermX);
        const float TermY = (float)((double)(node->Octant[1]) * Scaled);
        const float MinY = (float)((double)(node->Center[1]) - TermY);
        const double TermZ = Scaled * (double)(node->Octant[2]);                    // kept unrounded
        const float MinZ = (float)((double)(node->Center[2]) - TermZ);
        const float MaxX = (float)((double)(TermX) + node->Center[0]);
        const float MaxY = (float)((double)(TermY) + node->Center[1]);
        const double MaxZ = TermZ + node->Center[2];                                             // kept unrounded

        // Min takes a candidate on less or unordered, max only on greater.
        if (!(MinX >= outMin[0])) outMin[0] = MinX;
        if (MaxX > outMax[0]) outMax[0] = MaxX;
        if (!(MinY >= outMin[1])) outMin[1] = MinY;
        if (MaxY > outMax[1]) outMax[1] = MaxY;
        if (!(MinZ >= outMin[2])) outMin[2] = MinZ;
        if (MaxZ > outMax[2]) outMax[2] = (float)(MaxZ);
    }
}

// Both corners are seeded from the first edge's start point
// (read even when the ledge has no triangles), then every triangle edge's
// start point is folded in per axis: "less (or unordered) -> min, else
// greater -> max". The Z max lives on the x87 stack and its compare is
// reversed, so it also takes an unordered point.
// Retail: 0x0635aa60
void IVP_SurfaceBuilder_Ledge_Soup::ComputeLedgeBounds(const IVP_Compact_Ledge* ledge, float outMin[3], float outMax[3])
{
    const IVP_Compact_Edge* seedEdge = ledge->GetFirstEdge();
    const IVP_U_Float_Point* seedPoint = ledge->GetPoint(seedEdge);

    outMin[0] = outMax[0] = seedPoint->X;
    outMin[1] = outMax[1] = seedPoint->Y;
    outMin[2] = outMax[2] = seedPoint->Z;

    const int16_t triCount = ledge->GetNTriangles();
    const IVP_Compact_Triangle* triangle = ledge->GetFirstTriangle();
    for (int16_t t = 0; t < triCount; ++t, ++triangle)
    {
        const IVP_Compact_Edge* edge = triangle->GetFirstEdge();
        for (int k = 0; k < 3; ++k, edge = edge->GetNextEdge())
        {
            const IVP_U_Float_Point* p = ledge->GetPoint(edge);

            if (!(p->X >= outMin[0])) outMin[0] = p->X;
            else if (p->X > outMax[0]) outMax[0] = p->X;

            if (!(p->Y >= outMin[1])) outMin[1] = p->Y;
            else if (p->Y > outMax[1]) outMax[1] = p->Y;

            // Z max: replaced when max < p.z or unordered.
            if (!(p->Z >= outMin[2])) outMin[2] = p->Z;
            else if (!(outMax[2] >= p->Z)) outMax[2] = p->Z;
        }
    }
}

// Compile() only calls it with a non-empty m_Ledges.
//  1. m_LeafByteTotal = 0; n = m_Ledges.n_elems; m_LeafCount = n;
//     m_BuildTreeScratch = calloc(n+1, 8); entry[0].NextIndexOrCount = 1.
//  2. For each ledge i = 0..n-1 (scratch index s = i+1):
//     a. node = a new zeroed BuildNode, appended to m_AllNodes (the
//        original's null-allocation branch is dropped: `new` throws).
//     b. ComputeLedgeBounds(ledge, &min, &max);
//        node.Center = set_interpolate(p1 = max, p2 = min, 0.5f).
//     c. v = max - Center as floats; len = v.real_length() (unrounded);
//        node.Radius = float(len).
//     d. Class-wide bbox grows by the leaf's sphere. Only the first test
//        (min X) uses the unrounded len; the other five reload the float
//        radius. Min stores on less or unordered, max only on greater.
//     e. scaled = Radius * 0.004f, unrounded; octant[k] =
//        byte(ftol((max[k] - Center[k]) / scaled)) + 1.
//     f. Ledge = ledge, Child0 = Child1 = 0, ScratchIndex = s;
//        m_LeafByteTotal += 0x28; scratch[s] = {s-1, s+1, node}.
//     g. m_MinRadius: copied when it equals 0.0f (or is unordered), else
//        when Radius < m_MinRadius or unordered.
//     h. node appended to m_LeafNodes.
//  3. scratch[s-1].NextIndexOrCount = 0 (s == n+1 here, entry[0] for n
//     == 0). When the loop counter > 1: extentX stays unrounded,
//     extentY / extentZ are rounded to float; the cascade (less or
//     unordered) picks m_SplitAxis = 2 / 1 / 2 / 0.
// Retail: 0x0636a350
void IVP_SurfaceBuilder_Ledge_Soup::BuildLeafNodes()
{
    m_LeafByteTotal = 0;
    const int32_t n = m_Ledges.Len();
    m_LeafCount = n;
    m_BuildTreeScratch = static_cast<BuildTreeScratchEntry*>(std::calloc(static_cast<size_t>(n) + 1, sizeof(BuildTreeScratchEntry)));
    BuildTreeScratchEntry* scratch = m_BuildTreeScratch;
    scratch[0].NextIndexOrCount = 1;

    const double kExtentScale = (double)(BitsToFloat(0x3B83126Fu));

    int32_t ScratchIndex = 1;
    int32_t LoopIndex = 0;
    for (; LoopIndex < n; ++LoopIndex, ++ScratchIndex)
    {
        IVP_Compact_Ledge* ledge = m_Ledges[LoopIndex];

        BuildNode* node = new BuildNode();
        m_AllNodes.Add(node);

        IVP_U_Point LedgeMin; // k[0..2] used
        IVP_U_Point LedgeMax;
        ComputeLedgeBounds(ledge, LedgeMin.k, LedgeMax.k);

        IVP_U_Point* Center = reinterpret_cast<IVP_U_Point*>(node->Center); // k[0..2] only
        Center->set_interpolate(&LedgeMax, &LedgeMin, 0.5f);

        IVP_U_Point HalfDiagonal; // max - Center, each rounded to float
        HalfDiagonal.k[0] = LedgeMax.k[0] - node->Center[0];
        HalfDiagonal.k[1] = LedgeMax.k[1] - node->Center[1];
        HalfDiagonal.k[2] = LedgeMax.k[2] - node->Center[2];
        const double Length = HalfDiagonal.real_length(); // unrounded
        node->Radius = (float)(Length);

        // The class-wide bbox grows by the leaf sphere.
        const double CandMinX = (double)(node->Center[0]) - Length; // on the unrounded length
        if (!(CandMinX >= m_BBoxMin.X)) m_BBoxMin.X = (float)(CandMinX);
        const double CandMaxX = (double)(node->Radius) + node->Center[0];
        if (CandMaxX > m_BBoxMax.X) m_BBoxMax.X = (float)(CandMaxX);

        const double CandMinY = (double)(node->Center[1]) - node->Radius;
        if (!(CandMinY >= m_BBoxMin.Y)) m_BBoxMin.Y = (float)(CandMinY);
        const double CandMaxY = (double)(node->Radius) + node->Center[1];
        if (CandMaxY > m_BBoxMax.Y) m_BBoxMax.Y = (float)(CandMaxY);

        const double CandMinZ = (double)(node->Center[2]) - node->Radius;
        if (!(CandMinZ >= m_BBoxMin.Z)) m_BBoxMin.Z = (float)(CandMinZ);
        const double CandMaxZ = (double)(node->Radius) + node->Center[2];
        if (CandMaxZ > m_BBoxMax.Z) m_BBoxMax.Z = (float)(CandMaxZ);

        // Octant bytes, ratio and division on the x87 stack.
        const double Scaled = (double)(node->Radius) * kExtentScale;
        node->Octant[0] = static_cast<uint8_t>(static_cast<uint8_t>(RetailFtol(((double)(LedgeMax.k[0]) - node->Center[0]) / Scaled)) + 1);
        node->Octant[1] = static_cast<uint8_t>(static_cast<uint8_t>(RetailFtol(((double)(LedgeMax.k[1]) - node->Center[1]) / Scaled)) + 1);
        node->Octant[2] = static_cast<uint8_t>(static_cast<uint8_t>(RetailFtol(((double)(LedgeMax.k[2]) - node->Center[2]) / Scaled)) + 1);

        m_LeafByteTotal += 0x28;
        node->Ledge = ledge;
        node->Child0 = nullptr;
        node->Child1 = nullptr;
        node->ScratchIndex = static_cast<uint32_t>(ScratchIndex);
        scratch[ScratchIndex].PrevIndex = static_cast<int16_t>(ScratchIndex - 1);
        scratch[ScratchIndex].NextIndexOrCount = static_cast<int16_t>(ScratchIndex + 1);
        scratch[ScratchIndex].Payload = node;

        // Running minimum radius, 0.0f = unset.
        const bool bMinRadiusUnset = !(m_MinRadius < 0.0f) && !(m_MinRadius > 0.0f); // equal or unordered
        if (bMinRadiusUnset)
            m_MinRadius = node->Radius;
        else if (!(node->Radius >= m_MinRadius))
            m_MinRadius = node->Radius;

        m_LeafNodes.Add(node);
    }

    // The last entry's NextIndexOrCount = 0, unconditionally.
    scratch[ScratchIndex - 1].NextIndexOrCount = 0;

    // The loop counter (n, or 0 if the loop never ran) against 1.
    if (LoopIndex <= 1)
        return;

    const double ExtentX = (double)(m_BBoxMax.X) - m_BBoxMin.X;                  // kept unrounded
    const float ExtentY = (float)((double)(m_BBoxMax.Y) - m_BBoxMin.Y);
    const float ExtentZ = (float)((double)(m_BBoxMax.Z) - m_BBoxMin.Z);

    if (!(ExtentX >= ExtentY))
        m_SplitAxis = !(ExtentY >= ExtentZ) ? 2 : 1;
    else
        m_SplitAxis = !(ExtentX >= ExtentZ) ? 2 : 0;
}

// Retail: 0x0636a050
void IVP_SurfaceBuilder_Ledge_Soup::InsertLedge(IVP_Compact_Ledge* ledge)
{
    // On a null ledge nothing is substituted: the warning goes through the
    // IVP message router (category 3) and the call returns. The router never
    // has a category level set, so the message is never printed
    // (ivp_message_router.h).
    if (ledge == nullptr)
    {
        if (G_IVPMessageRouter.IsCategoryEnabled(3) != 0)
        {
            G_IVPMessageRouter.Report(3, "warning: tried to add NULL ledge in IVP_SurfaceBuilder_Ledge_Soup::insert_ledge()\n");
        }
        return;
    }

    m_Ledges.Add(ledge);
}

// Writes one ledgetree node per
// BuildNode, depth first (left son directly after its parent), and returns it.
// The node's ledge is an IVP_Compact_Ledge inside the compiled blob (repointed
// by MergeLedgesIntoSurface): LedgetreeNodeOffset is its back-link, and bits
// 0..1 of its SizeAndFlags are the has-children flag.
// Retail: 0x0636b5e0
IVP_Compact_Ledgetree_Node* IVP_SurfaceBuilder_Ledge_Soup::CompileNode(BuildNode* source)
{
    // Bump-allocate; the cursor is read before the bump.
    IVP_Compact_Ledgetree_Node* dest = m_CompactNodeCursor;
    m_CompactNodeCursor = dest + 1;

    dest->center[0] = source->Center[0];
    dest->center[1] = source->Center[1];
    dest->center[2] = source->Center[2];
    dest->radius = source->Radius;
    dest->box_sizes[0] = source->Octant[0];
    dest->box_sizes[1] = source->Octant[1];
    dest->box_sizes[2] = source->Octant[2];
    dest->free_0 = 0;

    if (source->Child0 != nullptr)
    {
        // Inner node: its hull ledge (if any) is linked both ways and flagged
        // has-children = 01.
        IVP_Compact_Ledge* Ledge = source->Ledge;
        if (Ledge == nullptr)
        {
            dest->offset_compact_ledge = 0;
        }
        else
        {
            dest->offset_compact_ledge = (int32_t)(reinterpret_cast<char*>(Ledge) - reinterpret_cast<char*>(dest));
            Ledge->LedgetreeNodeOffset = (int32_t)(reinterpret_cast<char*>(dest) - reinterpret_cast<char*>(Ledge));
            Ledge->SizeAndFlags = (Ledge->SizeAndFlags & ~0x2u) | 0x1u;
        }

        // The left son is the node written right after this one, so the first call's result is not stored; the right son's
        // offset comes from the second call.
        CompileNode(source->Child0);
        IVP_Compact_Ledgetree_Node* RightSon = CompileNode(source->Child1);
        dest->offset_right_node = (int32_t)(reinterpret_cast<char*>(RightSon) - reinterpret_cast<char*>(dest));
    }
    else
    {
        // Terminal node: its ledge gets has-children = 0.
        IVP_Compact_Ledge* Ledge = source->Ledge;
        Ledge->SizeAndFlags &= ~IVP_Compact_Ledge::kHasChildrenMask;
        dest->offset_compact_ledge = (int32_t)(reinterpret_cast<char*>(Ledge) - reinterpret_cast<char*>(dest));
        dest->offset_right_node = 0;
    }

    return dest;
}

// Compiles the tree from scratch[scratch[0].NextIndexOrCount] and clears the
// root index. The original returns 1, which its only caller ignores.
// Retail: 0x0636b740
void IVP_SurfaceBuilder_Ledge_Soup::CompileTree()
{
    BuildTreeScratchEntry* Scratch = m_BuildTreeScratch;
    const uint16_t RootIndex = (uint16_t)Scratch[0].NextIndexOrCount;
    CompileNode(Scratch[RootIndex].Payload);

    Scratch[0].NextIndexOrCount = 0;
}

// m_LeafNodes's array only (its nodes are shared with m_AllNodes),
// then every node of m_AllNodes and its array, then m_BuildTreeScratch.
// Retail: 0x0636a2b0
void IVP_SurfaceBuilder_Ledge_Soup::FreeBuildState()
{
    m_LeafNodes.Clear();

    // Deletes every node; the count is re-read each pass.
    for (int i = 0; i < m_AllNodes.Len(); ++i)
        delete m_AllNodes[i];
    m_AllNodes.Clear();

    if (m_BuildTreeScratch != nullptr)
    {
        free(m_BuildTreeScratch);
        m_BuildTreeScratch = nullptr;
    }
}

// Dispatch on the list's n_elems: == 1 returns elems[0].
//
// Shared internal-node setup:
//  - ComputeNodeListBounds(list, &m_BBoxMin, &m_BBoxMax): the class-wide
//    bbox fields are reused as scratch.
//  - center = set_interpolate(p1 = max, p2 = min, 0.5f); its fourth value is
//    never written (uninitialised in the original).
//  - v = max - center as floats; radius = float(real_length(v));
//    scaled = float(0.004f * radius).
//  - node = a new zeroed BuildNode, appended to m_AllNodes; Radius = radius,
//    ScratchIndex = 0, Center and m_Unknown10 = the four values of center
//    (the fourth is uninitialised in the original -- 0 here, see the body),
//    Ledge = 0.
//  - octant[k] = byte(ftol((max[k] - center[k]) / scaled)) + 1, ratio on
//    the x87 stack (divided by the float `scaled`).
// n_elems == 2: two empty local vectors A / B get elems[0] / elems[1],
// Child0 = recurse(A), Child1 = recurse(B), ++m_SplitNodeCount, both vectors
// cleared (B first) by their destructors.
// n_elems > 2:
//  - six heap vectors {memsize = n, n_elems = 0, elems = malloc(n*4) or
//    null}: low[0..2], high[0..2]. The original does not free them when an
//    exception is thrown.
//  - per axis: sum = 0.0f + each center[axis] on the x87 stack (ascending);
//    mean = float(sum / n); low = float(mean - eps), high =
//    float(mean + eps) (eps = 1e-6f). preferLow = 1.
//    Each element i: v < low (or unordered) -> low; v > high -> high; else
//    neighbour = elems[i-1] if i == n-1 else elems[i+1]: neighbour < low
//    (or unordered) -> high; neighbour > high -> low; else low empty ->
//    low; high empty -> high; preferLow -> low (preferLow = 0); else high
//    (preferLow = 1).
//  - ComputeNodeListBounds(low, &lmin, &lmax), ComputeNodeListBounds(high,
//    &hmin, &hmax); score[axis] = float(((|hz|*|hy|)*|hx|) +
//    ((|lz|*|ly|)*|lx|)), every extent and product on the x87 stack.
//  - best = 1e20f, chosen = 0; for i = 0..2: when best > score[i]:
//    chosen = i if both buckets are non-empty, and best = score[i]
//    regardless.
//  - Child0 = recurse(low[chosen]), Child1 = recurse(high[chosen]); the six
//    vectors are deleted in allocation order; ++m_SplitNodeCount; returns
//    the node.
// Retail: 0x0636a860
IVP_SurfaceBuilder_Ledge_Soup::BuildNode* IVP_SurfaceBuilder_Ledge_Soup::SplitBuildNodeList(IVP_U_Vector<BuildNode>& list)
{
    if (list.n_elems == 1)
        return list[0];

    // ---- Shared internal-node setup. ----
    ComputeNodeListBounds(list, &m_BBoxMin.X, &m_BBoxMax.X);

    const IVP_U_Point* ScratchMin = reinterpret_cast<const IVP_U_Point*>(&m_BBoxMin);
    const IVP_U_Point* ScratchMax = reinterpret_cast<const IVP_U_Point*>(&m_BBoxMax);

    // The fourth value is never written by set_interpolate and is copied
    // into m_Unknown10 below: the original copies uninitialised memory there
    // (nothing reads m_Unknown10); here it is zero.
    IVP_U_Point Center = {};
    Center.set_interpolate(ScratchMax, ScratchMin, 0.5f);

    IVP_U_Point HalfDiagonal; // max - center, each rounded to float
    HalfDiagonal.k[0] = ScratchMax->k[0] - Center.k[0];
    HalfDiagonal.k[1] = ScratchMax->k[1] - Center.k[1];
    HalfDiagonal.k[2] = ScratchMax->k[2] - Center.k[2];
    const float Radius = (float)(HalfDiagonal.real_length());
    const float Scaled = (float)((double)(BitsToFloat(0x3B83126Fu)) * Radius);       // 0.004f

    BuildNode* node = new BuildNode();
    m_AllNodes.Add(node);

    node->Radius = Radius;
    node->ScratchIndex = 0;
    node->Center[0] = Center.k[0];
    node->Center[1] = Center.k[1];
    node->Center[2] = Center.k[2];
    std::memcpy(&node->m_Unknown10, &Center.k[3], sizeof(node->m_Unknown10));
    node->Ledge = nullptr;

    node->Octant[0] = static_cast<uint8_t>(static_cast<uint8_t>(RetailFtol(((double)(ScratchMax->k[0]) - Center.k[0]) / Scaled)) + 1);
    node->Octant[1] = static_cast<uint8_t>(static_cast<uint8_t>(RetailFtol(((double)(ScratchMax->k[1]) - Center.k[1]) / Scaled)) + 1);
    node->Octant[2] = static_cast<uint8_t>(static_cast<uint8_t>(RetailFtol(((double)(ScratchMax->k[2]) - Center.k[2]) / Scaled)) + 1);

    if (list.n_elems == 2)
    {
        IVP_U_Vector<BuildNode> BucketA;
        IVP_U_Vector<BuildNode> BucketB;
        BucketA.Add(list[0]);
        BucketB.Add(list[1]);

        node->Child0 = SplitBuildNodeList(BucketA);
        node->Child1 = SplitBuildNodeList(BucketB);

        ++m_SplitNodeCount;
        return node; // the destructors clear B, then A
    }

    const int32_t Count = list.n_elems;
    IVP_U_Vector<BuildNode>* BucketLow[3];
    IVP_U_Vector<BuildNode>* BucketHigh[3];
    BucketLow[0] = new IVP_U_Vector<BuildNode>(Count);
    BucketLow[1] = new IVP_U_Vector<BuildNode>(Count);
    BucketLow[2] = new IVP_U_Vector<BuildNode>(Count);
    BucketHigh[0] = new IVP_U_Vector<BuildNode>(Count);
    BucketHigh[1] = new IVP_U_Vector<BuildNode>(Count);
    BucketHigh[2] = new IVP_U_Vector<BuildNode>(Count);

    const float kMeanEpsilon = BitsToFloat(0x358637BDu);
    float Score[3];

    for (int32_t Axis = 0; Axis < 3; ++Axis)
    {
        const int32_t N = list.n_elems;
        double Sum = (double)(BitsToFloat(0x00000000u));
        for (int32_t I = 0; I < N; ++I)
            Sum += GetCenterAxis(list[I], Axis);
        const float Mean = (float)(Sum / (double)(N));

        if (N > 0)
        {
            const float LowThresh = (float)((double)(Mean) - kMeanEpsilon);
            int32_t bPreferLow = 1;

            for (int32_t I = 0; I < static_cast<int32_t>(list.n_elems); ++I)
            {
                BuildNode* Element = list[I];
                const float V = GetCenterAxis(Element, Axis);

                // Less or unordered.
                if (!(V >= LowThresh))
                {
                    BucketLow[Axis]->Add(Element);
                    continue;
                }

                const float HighThresh = (float)((double)(Mean) + kMeanEpsilon);
                if (V > HighThresh)
                {
                    BucketHigh[Axis]->Add(Element);
                    continue;
                }

                const int32_t NeighbourIndex = (I == static_cast<int32_t>(list.n_elems) - 1) ? (I - 1) : (I + 1);
                const float NeighbourV = GetCenterAxis(list[NeighbourIndex], Axis);

                if (!(NeighbourV >= LowThresh))
                {
                    BucketHigh[Axis]->Add(Element);
                }
                else if (NeighbourV > HighThresh)
                {
                    BucketLow[Axis]->Add(Element);
                }
                else if (BucketLow[Axis]->n_elems == 0)
                {
                    BucketLow[Axis]->Add(Element);
                }
                else if (BucketHigh[Axis]->n_elems == 0)
                {
                    BucketHigh[Axis]->Add(Element);
                }
                else if (bPreferLow != 0)
                {
                    BucketLow[Axis]->Add(Element);
                    bPreferLow = 0;
                }
                else
                {
                    BucketHigh[Axis]->Add(Element);
                    bPreferLow = 1;
                }
            }
        }

        float LowMin[3];
        float LowMax[3];
        float HighMin[3];
        float HighMax[3];
        ComputeNodeListBounds(*BucketLow[Axis], LowMin, LowMax);
        ComputeNodeListBounds(*BucketHigh[Axis], HighMin, HighMax);

        const double Lx = std::fabs((double)(LowMax[0]) - LowMin[0]);
        const double Ly = std::fabs((double)(LowMax[1]) - LowMin[1]);
        const double Lz = std::fabs((double)(LowMax[2]) - LowMin[2]);
        const double Hx = std::fabs((double)(HighMax[0]) - HighMin[0]);
        const double Hy = std::fabs((double)(HighMax[1]) - HighMin[1]);
        const double Hz = std::fabs((double)(HighMax[2]) - HighMin[2]);
        const double HighVolume = (Hz * Hy) * Hx;
        const double LowVolume = (Lz * Ly) * Lx;
        Score[Axis] = (float)(HighVolume + LowVolume);
    }

    int32_t ChosenAxis = 0;
    float RunningBest = BitsToFloat(0x60AD78ECu);
    for (int32_t Axis = 0; Axis < 3; ++Axis)
    {
        if (RunningBest > Score[Axis])
        {
            if (BucketLow[Axis]->n_elems != 0 && BucketHigh[Axis]->n_elems != 0)
                ChosenAxis = Axis;
            RunningBest = Score[Axis];
        }
    }

    node->Child0 = SplitBuildNodeList(*BucketLow[ChosenAxis]);
    node->Child1 = SplitBuildNodeList(*BucketHigh[ChosenAxis]);

    // Cleared and deleted, in allocation order.
    delete BucketLow[0];
    delete BucketLow[1];
    delete BucketLow[2];
    delete BucketHigh[0];
    delete BucketHigh[1];
    delete BucketHigh[2];

    ++m_SplitNodeCount;
    return node;
}

// Every payload on the scratch chain (from entry[0]'s root
// index, unconditionally) goes into a local list; m_SplitNodeCount =
// m_LeafCount; the list is reduced by SplitBuildNodeList() into the root slot.
// The float argument is never read.
// Retail: 0x0636a640
void IVP_SurfaceBuilder_Ledge_Soup::FinalizeBuildTree(float /*unusedThreshold*/)
{
    IVP_U_Vector<BuildNode> localList;

    BuildTreeScratchEntry* scratch = m_BuildTreeScratch;

    // The chain indices are read zero-extended.
    for (uint16_t idx = (uint16_t)scratch[0].NextIndexOrCount; idx != 0; )
    {
        localList.Add(scratch[idx].Payload);
        idx = (uint16_t)scratch[idx].NextIndexOrCount;
    }

    m_SplitNodeCount = m_LeafCount;

    BuildNode* result = SplitBuildNodeList(localList);

    // The root index is re-read (zero-extended) after the call.
    scratch[(uint16_t)scratch[0].NextIndexOrCount].Payload = result;

    localList.Clear();
}

// Called once per build node from MergeLedgesIntoSurface().
//  - No vertex hash (m_VertexDedupIndex null): copies
//    (src.SizeAndFlags >> 8) << 4 bytes and returns that size (re-read from
//    the source).
//  - Vertex hash: copies (src.NTriangles + 1) * 16 bytes (header and
//    triangles only); then for every triangle of the copy (count read from
//    the copy, triangles ascending) and each of its 3 edges: the source point
//    srcPoints + (edge & 0xffff) * 16 is looked up in the hash; found -> the
//    edge's start index becomes (found - base) >> 4 (arithmetic, masked to 16
//    bits); not found -> start index = m_VertexDedupCount, the point
//    (16 bytes) is copied to base + m_VertexDedupCount * 16,
//    m_VertexDedupCount++ and the copy is inserted. Finally
//    dest.CPointOffset = base - dest and the header size is returned.
// Retail: 0x0636b3a0
uint32_t IVP_SurfaceBuilder_Ledge_Soup::CopyLedgeIntoSurface(const IVP_Compact_Ledge* sourceLedge, IVP_Compact_Ledge* destCursor)
{
    const IVP_Compact_Ledge* Source = sourceLedge;
    if (m_VertexDedupIndex == nullptr)
    {
        const uint32_t ByteSize = (Source->SizeAndFlags >> 8) << 4;
        std::memcpy(destCursor, sourceLedge, ByteSize);
        return (Source->SizeAndFlags >> 8) << 4;
    }

    const uint32_t HeaderBytes = static_cast<uint32_t>(static_cast<int32_t>(Source->NTriangles) + 1) << 4;
    std::memcpy(destCursor, sourceLedge, HeaderBytes);

    const uint8_t* SourcePoints = reinterpret_cast<const uint8_t*>(Source) + Source->CPointOffset;
    IVP_Compact_Ledge* Dest = destCursor;
    uint8_t* PointBase = m_VertexDedupBase;

    const int32_t TriangleCount = Dest->NTriangles;
    IVP_Compact_Edge* TriangleEdges = Dest->GetFirstEdge();
    for (int32_t T = 0; T < TriangleCount; ++T, TriangleEdges += 4) // to the next triangle's first edge
    {
        IVP_Compact_Edge* Edge = TriangleEdges;
        for (int32_t K = 0; K < 3; ++K, ++Edge)
        {
            uint8_t* SourcePoint = const_cast<uint8_t*>(SourcePoints + ((Edge->Data & 0xffffu) << 4));
            void* Found = m_VertexDedupIndex->FindElem(SourcePoint, IVP_PointHashIndex(SourcePoint));
            if (Found != nullptr)
            {
                const int32_t ByteOffset = static_cast<int32_t>(static_cast<uint8_t*>(Found) - PointBase);
                Edge->Data = (Edge->Data & 0xffff0000u) ^ (static_cast<uint32_t>(ByteOffset >> 4) & 0xffffu);
            }
            else
            {
                Edge->Data = (Edge->Data & 0xffff0000u) | (m_VertexDedupCount & 0xffffu);
                uint8_t* NewPoint = PointBase + (m_VertexDedupCount << 4);
                ++m_VertexDedupCount;
                std::memcpy(NewPoint, SourcePoint, 16);
                m_VertexDedupIndex->AddElem(NewPoint, IVP_PointHashIndex(NewPoint));
            }
        }
    }

    Dest->CPointOffset = static_cast<int32_t>(PointBase - reinterpret_cast<uint8_t*>(Dest));
    return HeaderBytes;
}

// Called from BuildCompactSurface().
//  - m_LeafNodes (only when options[2] == 0): each node's Ledge is replaced by
//    the output cursor before the copy, CopyLedgeIntoSurface() advances the
//    cursor, and the source ledge is freed (ivp_free_aligned) when options[1]
//    == 1 and it is non-null.
//  - m_HullNodes (the root hull of BuildRootConvexHull()) the same way, with
//    no options tests: the source is freed whenever it is non-null.
//  - Then m_Ledges is cleared.
// Retail: 0x0636b520
void IVP_SurfaceBuilder_Ledge_Soup::MergeLedgesIntoSurface()
{
    const int32_t* options = m_CompileOptions;
    uint8_t* cursor = m_VertexWriteCursor;

    if (options[2] == 0)
    {
        for (int i = 0; i < m_LeafNodes.Len(); ++i)
        {
            BuildNode* node = m_LeafNodes[i];
            IVP_Compact_Ledge* sourceLedge = node->Ledge;
            node->Ledge = reinterpret_cast<IVP_Compact_Ledge*>(cursor);
            const uint32_t size = CopyLedgeIntoSurface(sourceLedge, node->Ledge);
            cursor += size;
            if (options[1] == 1 && sourceLedge != nullptr)
                ivp_free_aligned(sourceLedge);
        }
    }

    for (int i = 0; i < m_HullNodes.Len(); ++i)
    {
        BuildNode* node = m_HullNodes[i];
        IVP_Compact_Ledge* sourceLedge = node->Ledge;
        node->Ledge = reinterpret_cast<IVP_Compact_Ledge*>(cursor);
        const uint32_t size = CopyLedgeIntoSurface(sourceLedge, node->Ledge);
        cursor += size;
        if (sourceLedge != nullptr)
            ivp_free_aligned(sourceLedge);
    }

    m_Ledges.Clear();
}

// Compile()'s fourth callee. Header packing:
// max_deviation_and_size = ((dataBytes + splitNodeBytes + header size) << 8) |
// the low byte already there (uninitialised: ivp_malloc_aligned does not
// zero; kept as in the original). offset_ledgetree_root = dataBytes + header
// size (the ledgetree node array, without splitNodeBytes); dummy[] = 0;
// m_CompactNodeCursor = blob + offset_ledgetree_root.
// Retail: 0x0636b190
bool IVP_SurfaceBuilder_Ledge_Soup::BuildCompactSurface()
{
    const int32_t* options = m_CompileOptions;

    uint32_t byteTotal = 0;       // summed (SizeAndFlags >> 8) << 4
    int32_t TriangleTotal = 0;    // summed ledge NTriangles
    int32_t totalNodeCount = 0;

    // m_LeafNodes only when options[2] == 0.
    if (options[2] == 0)
    {
        const int32_t CountC = m_LeafNodes.Len();
        if (CountC > 0)
        {
            totalNodeCount = CountC;
            for (int32_t i = 0; i < CountC; ++i)
            {
                const IVP_Compact_Ledge* ledge = m_LeafNodes.elems[i]->Ledge;
                byteTotal += (ledge->SizeAndFlags >> 8) << 4;
                TriangleTotal += ledge->NTriangles;
            }
        }
    }

    // m_HullNodes always.
    const int32_t CountB = m_HullNodes.Len();
    if (CountB > 0)
    {
        totalNodeCount += CountB;
        for (int32_t i = 0; i < CountB; ++i)
        {
            const IVP_Compact_Ledge* ledge = m_HullNodes.elems[i]->Ledge;
            byteTotal += (ledge->SizeAndFlags >> 8) << 4;
            TriangleTotal += ledge->NTriangles;
        }
    }

    const uint32_t splitNodeBytes = (uint32_t)m_SplitNodeCount * sizeof(IVP_Compact_Ledgetree_Node);
    const uint32_t allocSize = (splitNodeBytes + byteTotal + 0x3f) & ~static_cast<uint32_t>(0xF);

    void* blob = ivp_malloc_aligned(allocSize, 0x10);
    IVP_Compact_Surface* const surface = static_cast<IVP_Compact_Surface*>(blob);
    m_CompactSurface = surface;
    if (blob == nullptr)
        return false;

    // The vertex hash is built when more than one
    // ledge is merged with options[2] == 0 and options[3] in {1, 2}; with
    // another options[3] value m_VertexDedupBase / m_VertexDedupIndex are
    // left as they are.
    if (totalNodeCount > 1 && options[2] == 0)
    {
        const int32_t Mode = options[3];
        if (Mode == 1 || Mode == 2)
        {
            int32_t HashSize = 2;
            if (TriangleTotal != 0)
            {
                int32_t Rest = TriangleTotal;
                do
                {
                    Rest >>= 1;
                    HashSize <<= 1;
                } while (Rest != 0);
            }
            m_VertexDedupIndex = new FLedgeSoupPointHash(HashSize);
            m_VertexDedupBase = static_cast<uint8_t*>(blob) + ((totalNodeCount + TriangleTotal + 3) << 4);
        }
    }
    else
    {
        m_VertexDedupBase = nullptr;
        m_VertexDedupIndex = nullptr;
    }

    m_VertexWriteCursor = static_cast<uint8_t*>(blob) + sizeof(IVP_Compact_Surface);
    m_VertexDedupCount = 0;

    MergeLedgesIntoSurface();

    // With a hash, delete it and
    // size the data area as (pooled points + ledges + triangles) * 16.
    uint32_t leadingOffset;
    if (m_VertexDedupIndex != nullptr)
    {
        delete m_VertexDedupIndex;
        leadingOffset = (m_VertexDedupCount + static_cast<uint32_t>(totalNodeCount) + static_cast<uint32_t>(TriangleTotal)) << 4;
        m_VertexDedupIndex = nullptr;
    }
    else
    {
        leadingOffset = byteTotal;
    }

    uint8_t* blobHeader = static_cast<uint8_t*>(blob);

    // Uninitialised low byte, read as retail does (see above).
    const uint32_t existingLowByte = surface->max_deviation_and_size & 0xFFu;
    const uint32_t packedTotalSize = leadingOffset + splitNodeBytes + sizeof(IVP_Compact_Surface);
    surface->max_deviation_and_size = (packedTotalSize << 8) | existingLowByte;

    const uint32_t treeArrayOffset = leadingOffset + sizeof(IVP_Compact_Surface); // without splitNodeBytes
    surface->offset_ledgetree_root = static_cast<int32_t>(treeArrayOffset);
    surface->dummy[0] = 0;
    surface->dummy[1] = 0;
    surface->dummy[2] = 0;

    m_CompactNodeCursor = reinterpret_cast<IVP_Compact_Ledgetree_Node*>(blobHeader + treeArrayOffset);

    return true;
}

// Components walked z, y, x. Min copies when other < this or unordered; max
// only when other > this.
// Retail: 0x06348040
void IVP_SurfaceBuilder_Ledge_Soup::ComponentwiseMin3(float inout[3], const float other[3])
{
    for (int i = 2; i >= 0; --i)
    {
        if (!(other[i] >= inout[i]))
            inout[i] = other[i];
    }
}

// Retail: 0x06348070
void IVP_SurfaceBuilder_Ledge_Soup::ComponentwiseMax3(float inout[3], const float other[3])
{
    for (int i = 2; i >= 0; --i)
    {
        if (other[i] > inout[i])
            inout[i] = other[i];
    }
}

// The fallback tail of ComputeMassProperties:
//  - ComputeLedgeBounds(leaves[0], &min, &max) seeds the box;
//  - for i = count-1 down to 1: ComputeLedgeBounds(leaves[i], &lmin, &lmax);
//    ComponentwiseMin3(min, lmin); ComponentwiseMax3(max, lmax);
//  - centerOfMass = set_interpolate(min, max, 0.5f);
//  - d_i = min_i - max_i; len = sqrt(d2*d2 + d1*d1 + d0*d0) on the x87
//    stack; v = len*0.5f; v = v*v; v = v*0.5f; that one value is stored as a
//    float into all three inertia components.
void IVP_SurfaceBuilder_Ledge_Soup::ComputeBoundingSphereMassPropertiesFallback(
    const IVP_SurfaceManager_OutList& leaves,
    float outCenterOfMass[3], float outRotationInertia[3])
{
    IVP_U_Point BBoxMin;
    IVP_U_Point BBoxMax;
    ComputeLedgeBounds(leaves.Elems[0], BBoxMin.k, BBoxMax.k);

    for (int32_t i = leaves.Count - 1; i > 0; --i)
    {
        float leafMin[3];
        float leafMax[3];
        ComputeLedgeBounds(leaves.Elems[i], leafMin, leafMax);
        ComponentwiseMin3(BBoxMin.k, leafMin);
        ComponentwiseMax3(BBoxMax.k, leafMax);
    }

    // set_interpolate(p1 = min, p2 = max, 0.5f) writes k[0..2] only.
    reinterpret_cast<IVP_U_Point*>(outCenterOfMass)->set_interpolate(&BBoxMin, &BBoxMax, 0.5f);
    const float* bboxMin = BBoxMin.k;
    const float* bboxMax = BBoxMax.k;

    const double D0 = (double)(bboxMin[0]) - (double)(bboxMax[0]);
    const double D1 = (double)(bboxMin[1]) - (double)(bboxMax[1]);
    const double D2 = (double)(bboxMin[2]) - (double)(bboxMax[2]);
    double Value = std::sqrt(D2 * D2 + D1 * D1 + D0 * D0);
    Value = Value * 0.5;
    Value = Value * Value;
    Value = Value * 0.5;
    const float Isotropic = (float)(Value);
    outRotationInertia[0] = Isotropic;
    outRotationInertia[1] = Isotropic;
    outRotationInertia[2] = Isotropic;
}

// Straight-line code:
//   P0 = edge0, P1 = next(edge0), P2 = prev(edge0).
//   b = P2 - P0 rounded to float; a = P1 - P0 kept on the x87 stack.
//   n.x = float(a.y*b.z - a.z*b.y), n.y = float(a.z*b.x - a.x*b.z) are
//   rounded, n.z = a.x*b.y - a.y*b.x stays unrounded.
//   D = float((n.z*z0 + n.x*x0) + n.y*y0).
//   NormalQuadSum = float(((n.z^2 + n.y^2) + n.x^2) + NormalQuadSum);
//   Volume6 = float(D + Volume6).
//   q = D * 0.25f stays unrounded; for P0, P1, P2 in turn every moment
//   component becomes float(q*p + moment), each rounded once.
// Retail: 0x0636d360
void IVP_SurfaceBuilder_Ledge_Soup::AccumulateTriangleVolume(FVolumeIntegralAccumulator& Acc, const IVP_Compact_Ledge* Ledge,
                                                             const IVP_Compact_Triangle* Triangle)
{
    const IVP_Compact_Edge* Edge0 = Triangle->GetFirstEdge();
    const IVP_U_Float_Point* P0 = Ledge->GetPoint(Edge0);
    const IVP_U_Float_Point* P1 = Ledge->GetPoint(Edge0->GetNextEdge());
    const IVP_U_Float_Point* P2 = Ledge->GetPoint(Edge0->GetPrevEdge());

    const float Bx = (float)((double)(P2->X) - P0->X);
    const float By = (float)((double)(P2->Y) - P0->Y);
    const float Bz = (float)((double)(P2->Z) - P0->Z);
    const double Ax = (double)(P1->X) - P0->X;
    const double Ay = (double)(P1->Y) - P0->Y;
    const double Az = (double)(P1->Z) - P0->Z;

    const float Nx = (float)(Ay * Bz - Az * By);
    const float Ny = (float)(Az * Bx - Ax * Bz);
    const double Nz = Ax * By - Ay * Bx;

    const float D = (float)((Nz * P0->Z + (double)(Nx) * P0->X) + (double)(Ny) * P0->Y);

    Acc.NormalQuadSum = (float)(((Nz * Nz + (double)(Ny) * Ny) + (double)(Nx) * Nx) +
                                           Acc.NormalQuadSum);
    Acc.Volume6 = (float)((double)(D) + Acc.Volume6);

    const double Q = (double)(D) * (double)(BitsToFloat(0x3E800000u)); // 0.25f
    const IVP_U_Float_Point* const Points[3] = { P0, P1, P2 };
    for (int32_t I = 0; I < 3; ++I)
    {
        const float NewY = (float)(Q * Points[I]->Y + Acc.Moment[1]);
        const float NewZ = (float)(Q * Points[I]->Z + Acc.Moment[2]);
        const float NewX = (float)(Q * Points[I]->X + Acc.Moment[0]);
        Acc.Moment[1] = NewY;
        Acc.Moment[2] = NewZ;
        Acc.Moment[0] = NewX;
    }
}

// Triangles ascending; the signed 16-bit count is re-read every pass.
// Retail: 0x0636d510
void IVP_SurfaceBuilder_Ledge_Soup::AccumulateLedgeVolume(FVolumeIntegralAccumulator& Acc, const IVP_Compact_Ledge* Ledge)
{
    const IVP_Compact_Triangle* Triangle = Ledge->GetFirstTriangle();
    for (int32_t I = 0; I < static_cast<int32_t>(Ledge->GetNTriangles()); ++I, ++Triangle)
        AccumulateTriangleVolume(Acc, Ledge, Triangle);
}

// Leaves descending.
// Retail: 0x0636d550
void IVP_SurfaceBuilder_Ledge_Soup::AccumulateVolumeIntegral(FVolumeIntegralAccumulator& Acc, const IVP_SurfaceManager_OutList& Leaves)
{
    for (int32_t I = Leaves.Count - 1; I >= 0; --I)
        AccumulateLedgeVolume(Acc, Leaves.Elems[I]);
}

// One triangle into the {Csys, mass, sumA, sumB} accumulator. Every term
// below is in the original's x87 order: unrounded values are double, rounded
// ones float.
// Retail: 0x0636d040
void IVP_SurfaceBuilder_Ledge_Soup::AccumulateTriangleAxisIntegral(FAxisIntegralAccumulator& Acc, const IVP_Compact_Ledge* Ledge,
                                                                   const IVP_Compact_Triangle* Triangle,
                                                                   int32_t AxisA, int32_t AxisB, int32_t AxisC)
{
    const double kEpsilon = (double)(BitsToFloat(0x358637BDu));
    const double kHalf = (double)(BitsToFloat(0x3F000000u));
    const double kMinusHalf = (double)(BitsToFloat(0xBF000000u));
    const double kQuarter = (double)(BitsToFloat(0x3E800000u));
    const double kOneThird = (double)(BitsToFloat(0x3EAAAAABu));
    const double kOneFifth = (double)(BitsToFloat(0x3E4CCCCDu));

    // The face normal of edge0, normalised in place (the normize result is
    // not tested).
    const IVP_Compact_Edge* Edge0 = Triangle->GetFirstEdge();
    IVP_U_Point Normal;
    IVP_Compact_Ledge_Solver::calc_hesse_vec_object_not_normized(Edge0, Ledge, &Normal);
    Normal.normize();

    // |n[C]| < |n[B]| (or unordered) -> slope over B; otherwise slope over C
    // when |n[C]| > eps.
    int32_t bUseSlopeOverC;
    float SlopeCOverB;
    float SlopeBOverC;
    const double AbsC = std::fabs((double)(Normal.k[AxisC]));
    const double AbsB = std::fabs((double)(Normal.k[AxisB]));
    if (!(AbsC >= AbsB))
    {
        bUseSlopeOverC = 0;
        SlopeBOverC = 0.0f;
        SlopeCOverB = (float)((double)(Normal.k[AxisC]) * kHalf / Normal.k[AxisB]);
    }
    else
    {
        bUseSlopeOverC = 1;
        if (AbsC > kEpsilon)
            SlopeBOverC = (float)((double)(Normal.k[AxisB]) * kMinusHalf / Normal.k[AxisC]);
        else
            SlopeBOverC = 0.0f;
        SlopeCOverB = 0.0f;
    }

    float TriMass = 0.0f;
    float TriSumA = 0.0f;
    float TriSumB = 0.0f;

    // The three edges of the triangle.
    for (int32_t K = 0; K < 3; ++K)
    {
        const IVP_Compact_Edge* CurEdge = Triangle->GetEdge(K);
        IVP_U_Point Cur;
        IVP_U_Point Nxt;
        Acc.Csys->vimult4(reinterpret_cast<const IVP_U_Point*>(Ledge->GetPoint(CurEdge)), &Cur);
        Acc.Csys->vimult4(reinterpret_cast<const IVP_U_Point*>(Ledge->GetPoint(CurEdge->GetNextEdge())), &Nxt);

        IVP_U_Point EdgeVec; // floats
        EdgeVec.k[0] = Nxt.k[0] - Cur.k[0];
        EdgeVec.k[1] = Nxt.k[1] - Cur.k[1];
        EdgeVec.k[2] = Nxt.k[2] - Cur.k[2];

        // The edge is skipped when |E| * eps > float(|E[A]|).
        const float AbsEA = (float)(std::fabs((double)(EdgeVec.k[AxisA])));
        if (EdgeVec.real_length() * kEpsilon > AbsEA)
            continue;

        const double M = (double)(EdgeVec.k[AxisB]) / EdgeVec.k[AxisA];
        const float MF = (float)(M);
        const double B0 = (double)(Cur.k[AxisB]) - M * Cur.k[AxisA];
        const float B0F = (float)(B0);

        double V;
        double W;
        double Y;
        if (bUseSlopeOverC != 0)
        {
            Y = ((double)(B0F) * B0F) * SlopeBOverC;
            const double T = ((double)(B0F) * MF) * SlopeBOverC;
            W = T + T;
            V = ((double)(MF) * MF) * SlopeBOverC;
        }
        else
        {
            const double M2 = (double)(EdgeVec.k[AxisC]) / EdgeVec.k[AxisA];
            const float M2F = (float)(M2);
            const double B0C = (double)(Cur.k[AxisC]) - M2 * Cur.k[AxisA];
            const float B0CF = (float)(B0C);
            Y = (B0C * SlopeCOverB + B0F) * B0CF;
            const double T = ((double)(B0CF) * M2F) * SlopeCOverB;
            W = ((T + T) + (double)(M2F) * B0F) + (double)(B0CF) * MF;
            V = ((double)(M2F) * SlopeCOverB + MF) * M2F;
        }

        const double CA = Cur.k[AxisA];
        const double NA = Nxt.k[AxisA];
        const double NA2 = NA * NA;
        const float CA2 = (float)(CA * CA);
        const float S1 = (float)((NA2 - CA2) * kHalf);
        const double NA3 = NA2 * NA;
        const float CA3 = (float)((double)(CA2) * CA);
        const float S2 = (float)((NA3 - CA3) * kOneThird);
        const double NA4 = NA3 * NA;
        const float CA4 = (float)((double)(CA3) * CA);
        const float S3 = (float)((NA4 - CA4) * kQuarter);

        const double DA = NA - CA;
        TriMass = (float)(((DA * Y + (double)(S2) * V) + (double)(S1) * W) + TriMass);
        TriSumA = (float)((((double)(S3) * V + (double)(S2) * W) + (double)(S1) * Y) + TriSumA);

        const double NA5 = NA4 * NA;
        const double CA5 = (double)(CA4) * CA;
        const double S4 = (NA5 - CA5) * kOneFifth;
        TriSumB = (float)(((S4 * V + (double)(S3) * W) + (double)(S2) * Y) + TriSumB);
    }

    Acc.Mass = (float)((double)(TriMass) + Acc.Mass);
    Acc.SumA = (float)((double)(TriSumA) + Acc.SumA);
    Acc.SumB = (float)((double)(TriSumB) + Acc.SumB);
}

// The accumulator starts as {csys, 0, 0, 0}; leaves descending, triangles
// ascending (signed 16-bit count, re-read each pass). mass < 1e-10f or
// unordered gives mass = 0, n1 = 0, n2 = 1.0f; otherwise n1 = sumA / mass,
// mass, n2 = sumB / mass.
// Retail: 0x0636d580
void IVP_SurfaceBuilder_Ledge_Soup::AccumulateAxisIntegral(const IVP_SurfaceManager_OutList& Leaves, int32_t AxisA, int32_t AxisB,
                                                             int32_t AxisC, const IVP_U_Matrix* Csys, float* OutNormalized1,
                                                             float* OutRawMass, float* OutNormalized2)
{
    FAxisIntegralAccumulator Acc(Csys);

    for (int32_t I = Leaves.Count - 1; I >= 0; --I)
    {
        const IVP_Compact_Ledge* Ledge = Leaves.Elems[I];
        const IVP_Compact_Triangle* Triangle = Ledge->GetFirstTriangle();
        for (int32_t T = 0; T < static_cast<int32_t>(Ledge->GetNTriangles()); ++T, ++Triangle)
            AccumulateTriangleAxisIntegral(Acc, Ledge, Triangle, AxisA, AxisB, AxisC);
    }

    if (!(Acc.Mass >= BitsToFloat(0x2EDBE6FFu)))
    {
        *OutRawMass = 0.0f;
        *OutNormalized1 = 0.0f;
        *OutNormalized2 = 1.0f;
        return;
    }

    *OutNormalized1 = (float)((double)(Acc.SumA) / Acc.Mass);
    *OutRawMass = Acc.Mass;
    *OutNormalized2 = (float)((double)(Acc.SumB) / Acc.Mass);
}

// Mirtich's polyhedral mass properties ("Fast and Accurate Computation of
// Polyhedral Mass Properties", 1996); see the header. The vector scaling
// out[i] = float(scale * vec[i]) is written inline below, like its other two
// file-local copies (Phantom.cpp PhySys_Vec3Scale, ivp_friction_solver.cpp).
// Retail: 0x0636d6f0
bool IVP_SurfaceBuilder_Ledge_Soup::ComputeMassProperties(const IVP_SurfaceManager_OutList& leaves,
                                                            float outCenterOfMass[3], float outRotationInertia[3])
{
    // Csys starts as the identity; the accumulator starts zeroed.
    IVP_U_Matrix Csys;
    Csys.init();
    FVolumeIntegralAccumulator Accumulator;

    AccumulateVolumeIntegral(Accumulator, leaves);

    // metric = sqrt(NormalQuadSum)^3 * 1e-9f, unrounded; the Mirtich path is
    // taken only when Volume6 > metric (equal or unordered -> fallback).
    const double SqrtTerm = std::sqrt((double)(Accumulator.NormalQuadSum));
    const double VolumeMetric = SqrtTerm * SqrtTerm * SqrtTerm * (double)(BitsToFloat(0x3089705Fu));
    if (!((double)(Accumulator.Volume6) > VolumeMetric))
    {
        ComputeBoundingSphereMassPropertiesFallback(leaves, outCenterOfMass, outRotationInertia);
        return false;
    }

    Csys.init();

    // scale = float(1.0f / Volume6); com.k[i] = float(scale * Moment[i]) and
    // com's fourth value is never written. com goes to *outCenterOfMass and
    // all four values to Csys.vv (the original copies uninitialised memory
    // into vv.hesse, which vimult4 never reads; here it is zero).
    const float InvVolume = (float)(1.0 / (double)(Accumulator.Volume6));
    IVP_U_Point Com = {};
    Com.k[0] = (float)((double)(InvVolume) * Accumulator.Moment[0]);
    Com.k[1] = (float)((double)(InvVolume) * Accumulator.Moment[1]);
    Com.k[2] = (float)((double)(InvVolume) * Accumulator.Moment[2]);
    outCenterOfMass[0] = Com.k[0];
    outCenterOfMass[1] = Com.k[1];
    outCenterOfMass[2] = Com.k[2];
    Csys.vv.k[0] = Com.k[0];
    Csys.vv.k[1] = Com.k[1];
    Csys.vv.k[2] = Com.k[2];
    Csys.vv.k[3] = Com.k[3];

    // AccumulateAxisIntegral with (0,1,2), (1,2,0) and (2,0,1); only the last
    // out-parameter (B1 / B2 / B3) is read later.
    float Normalized1[3];
    float RawMass;
    float B1;
    float B2;
    float B3;
    AccumulateAxisIntegral(leaves, 0, 1, 2, &Csys, &Normalized1[0], &RawMass, &B1);
    AccumulateAxisIntegral(leaves, 1, 2, 0, &Csys, &Normalized1[1], &RawMass, &B2);
    AccumulateAxisIntegral(leaves, 2, 0, 1, &Csys, &Normalized1[2], &RawMass, &B3);

    // Squares stay on the x87 stack;
    // x = sqrt(B3^2 + B2^2), y = sqrt(B3^2 + B1^2), z = sqrt(B1^2 + B2^2).
    const double B1Sq = (double)(B1) * B1;
    const double B2Sq = (double)(B2) * B2;
    const double B3Sq = (double)(B3) * B3;
    outRotationInertia[0] = (float)(std::sqrt(B3Sq + B2Sq));
    outRotationInertia[1] = (float)(std::sqrt(B3Sq + B1Sq));
    outRotationInertia[2] = (float)(std::sqrt(B1Sq + B2Sq));
    return true;
}

// Collects every leaf ledge of the compiled surface into a local growable
// array (capacity 0x80) through get_all_ledges, runs ComputeMassProperties on
// it and returns its result. FLedgeSoupLeafList frees the array on both the
// normal and the exception path.
// Retail: 0x0636d650
bool IVP_SurfaceBuilder_Ledge_Soup::ComputeSurfaceMassProperties(const void* CompiledSurface,
                                                                   float outCenterOfMass[3], float outRotationInertia[3])
{
    FLedgeSoupLeafList Leaves(0x80);
    IVP_Compact_Ledge_Solver::get_all_ledges(static_cast<const IVP_Compact_Surface*>(CompiledSurface), &Leaves.List);
    return ComputeMassProperties(Leaves.List, outCenterOfMass, outRotationInertia);
}

// Per triangle: N = calc_hesse_vec_object_not_normized(edge0),
// inv = 1 / |N|^2; per edge start point: d = p - com,
// MaxDistSq = max(|d|^2), MaxAuxSq = max(|d x N|^2 * inv) (squared distance
// from the line com + t*N). Tail (also reached with no triangles):
// *upper = max(*upper, sqrt(MaxDistSq)); when the dev pointer is non-null,
// *dev = max(*dev, sqrt(MaxAuxSq)).
// Retail: 0x0635ac10
void IVP_SurfaceBuilder_Ledge_Soup::AccumulateLeafLedgeRadii(const IVP_Compact_Ledge* leaf, const float centerOfMass[3],
                                                               float* upperLimitRadiusAccum, float* maxSurfaceDeviationAccum)
{
    float MaxDistSq = 0.0f;
    float MaxAuxSq = 0.0f;

    const IVP_Compact_Triangle* Triangle = leaf->GetFirstTriangle();
    for (int32_t Remaining = leaf->GetNTriangles(); Remaining > 0; --Remaining, ++Triangle)
    {
        // inv = 1.0f / ((N.y^2 + N.z^2) + N.x^2) stays on the x87 stack.
        IVP_U_Point N;
        IVP_Compact_Ledge_Solver::calc_hesse_vec_object_not_normized(Triangle->GetFirstEdge(), leaf, &N);
        const double InvNormSq = 1.0 / (((double)(N.k[1]) * N.k[1] + (double)(N.k[2]) * N.k[2]) +
                                        (double)(N.k[0]) * N.k[0]);

        // The start point of each of the three edges.
        for (int32_t K = 0; K < 3; ++K)
        {
            const IVP_U_Float_Point* P = leaf->GetPoint(Triangle->GetEdge(K));
            const float Dx = (float)((double)(P->X) - centerOfMass[0]);
            const float Dy = (float)((double)(P->Y) - centerOfMass[1]);
            const double DzExt = (double)(P->Z) - centerOfMass[2];
            const float Dz = (float)(DzExt);

            // dz stays unrounded and is multiplied by its float copy.
            const double DistSq = (DzExt * Dz + (double)(Dx) * Dx) + (double)(Dy) * Dy;
            if (DistSq > MaxDistSq) MaxDistSq = (float)(DistSq);

            // cross(d, N), each component on the x87 stack.
            const double T1 = (double)(N.k[2]) * Dy - (double)(Dz) * N.k[1];
            const double T2 = (double)(Dz) * N.k[0] - (double)(N.k[2]) * Dx;
            const double T3 = (double)(N.k[1]) * Dx - (double)(Dy) * N.k[0];
            const double AuxSq = ((T2 * T2 + T3 * T3) + T1 * T1) * InvNormSq;
            if (AuxSq > MaxAuxSq) MaxAuxSq = (float)(AuxSq);
        }
    }

    const double Dist = std::sqrt((double)(MaxDistSq));
    if (Dist > *upperLimitRadiusAccum) *upperLimitRadiusAccum = (float)(Dist);

    if (maxSurfaceDeviationAccum != nullptr)
    {
        const double Aux = std::sqrt((double)(MaxAuxSq));
        if (Aux > *maxSurfaceDeviationAccum) *maxSurfaceDeviationAccum = (float)(Aux);
    }
}

// Zeroes both outputs, collects the leaves into a local list (capacity
// 0x400) with get_all_ledges and runs AccumulateLeafLedgeRadii() on each,
// descending.
// Retail: 0x0635ada0
void IVP_SurfaceBuilder_Ledge_Soup::ComputeSurfaceRadii(const void* CompiledSurface, const float centerOfMass[3],
                                                          float* outUpperLimitRadius, float* outMaxSurfaceDeviation)
{
    *outUpperLimitRadius = 0.0f;
    *outMaxSurfaceDeviation = 0.0f;

    FLedgeSoupLeafList Leaves(0x400);
    IVP_Compact_Ledge_Solver::get_all_ledges(static_cast<const IVP_Compact_Surface*>(CompiledSurface), &Leaves.List);

    for (int32_t i = Leaves.List.Count - 1; i >= 0; --i)
        AccumulateLeafLedgeRadii(Leaves.List.Elems[i], centerOfMass,
                                 outUpperLimitRadius, outMaxSurfaceDeviation);
}

// Compile()'s mass-property
// step between CompileTree() and FreeBuildState(). Writes mass_center,
// rotation_inertia and upper_limit_radius into the compiled surface header
// and splices max_factor_surface_deviation into the low byte of
// max_deviation_and_size.
// Retail: 0x0636b6a0
void IVP_SurfaceBuilder_Ledge_Soup::ApplyMassPropertyHeader()
{
    // Its return value is ignored.
    float CenterOfMass[3];
    float RotationInertia[3];
    ComputeSurfaceMassProperties(m_CompactSurface, CenterOfMass, RotationInertia);

    float UpperLimitRadius;
    float MaxSurfaceDeviation;
    ComputeSurfaceRadii(m_CompactSurface, CenterOfMass, &UpperLimitRadius, &MaxSurfaceDeviation);

    // Inertia first, then com, then upper.
    IVP_Compact_Surface* const Blob = static_cast<IVP_Compact_Surface*>(m_CompactSurface);
    std::memcpy(Blob->rotation_inertia, RotationInertia, sizeof(RotationInertia));
    std::memcpy(Blob->mass_center, CenterOfMass, sizeof(CenterOfMass));
    std::memcpy(&Blob->upper_limit_radius, &UpperLimitRadius, sizeof(UpperLimitRadius));

    // byte(ftol(dev / (upper * 0.004f) + 1.0f)) into the low byte of
    // max_deviation_and_size, all on the x87 stack: the deviation in units of
    // upper / 250.
    const double Scaled = (double)(UpperLimitRadius) * (double)(BitsToFloat(0x3B83126Fu));
    const double Bucket = (double)(MaxSurfaceDeviation) / Scaled + 1.0;
    const uint32_t ClassifiedByte = static_cast<uint32_t>(static_cast<int32_t>(Bucket)) & 0xffu;

    uint32_t PackedSizeAndFlags = Blob->max_deviation_and_size;
    PackedSizeAndFlags = (PackedSizeAndFlags & ~0xffu) | ClassifiedByte;
    Blob->max_deviation_and_size = PackedSizeAndFlags;
}

// while (Node) { if (Node->ledge) { OutLedges.Add(ledge); return; }
// if (Node->Child0) recurse(Child0); Node = Node->Child1; }.
// Retail: 0x0636a190
void IVP_SurfaceBuilder_Ledge_Soup::CollectNodeLedges(IVP_U_Vector<IVP_Compact_Ledge>& OutLedges, const BuildNode* Node)
{
    while (Node != nullptr)
    {
        if (Node->Ledge != nullptr)
        {
            OutLedges.Add(Node->Ledge);
            return;
        }
        if (Node->Child0 != nullptr)
            CollectNodeLedges(OutLedges, Node->Child0);
        Node = Node->Child1;
    }
}

// root = scratch[scratch[0].NextIndexOrCount (zero-extended)].Payload; a
// local FLedgeConvexHullBuilder (ledge vector with 0x80 preallocated slots)
// collects every ledge below the root (CollectNodeLedges) and builds their
// convex hull; the hull is appended to m_Ledges, stored as the root's ledge
// and the root is appended to m_HullNodes; the builder's destructor releases
// its vector.
// Retail: 0x0636a1e0
void IVP_SurfaceBuilder_Ledge_Soup::BuildRootConvexHull()
{
    const BuildTreeScratchEntry* Scratch = m_BuildTreeScratch;
    const uint16_t RootIndex = static_cast<uint16_t>(Scratch[0].NextIndexOrCount);
    BuildNode* Root = Scratch[RootIndex].Payload;

    FLedgeConvexHullBuilder HullBuilder;
    CollectNodeLedges(HullBuilder.Ledges, Root);
    IVP_Compact_Ledge* Hull = HullBuilder.Build();

    m_Ledges.Add(Hull);
    Root->Ledge = Hull;
    m_HullNodes.Add(Root);
}

// Retail: 0x0636a0b0
void* IVP_SurfaceBuilder_Ledge_Soup::Compile(const void* options)
{
    // Retail defaults to a local {0,1,0,1} block; m_CompileOptions is only
    // read by callees before Compile() returns.
    const int32_t defaultOptions[4] = { 0, 1, 0, 1 };
    if (options == nullptr)
        options = defaultOptions;
    m_CompileOptions = static_cast<const int32_t*>(options);

    if (m_Ledges.Len() == 0)
        return nullptr;

    BuildLeafNodes();
    FinalizeBuildTree(1.0f);

    // options[0] != 0 and more than one ledge (unsigned compare).
    const int32_t* optArr = m_CompileOptions;
    if (optArr[0] != 0 && m_Ledges.n_elems > 1)
        BuildRootConvexHull();

    BuildCompactSurface(); // return value ignored (a failed allocation is not checked)
    CompileTree();
    ApplyMassPropertyHeader();

    FreeBuildState();

    void* result = m_CompactSurface;
    if (m_LeafCount > 1)
    {
        const int32_t flag2 = optArr[2];
        const int32_t flag3 = optArr[3];
        if (flag2 == 0 && flag3 == 1)
        {
            // Shrink-copy into a new aligned block of
            // (max_deviation_and_size >> 8) bytes.
            const IVP_Compact_Surface* header = static_cast<const IVP_Compact_Surface*>(result);
            const int32_t packedSize = static_cast<int32_t>(header->max_deviation_and_size);
            const int32_t byteSize = packedSize >> 8;
            void* newBlock = ivp_malloc_aligned(static_cast<unsigned>(byteSize), 0x10);
            std::memcpy(newBlock, result, static_cast<size_t>(byteSize));
            ivp_free_aligned(result);
            result = newBlock;
        }
    }

    m_CompactSurface = nullptr; // ownership transferred to the caller.
    return result;
}
