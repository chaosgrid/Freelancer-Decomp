// Spatial partitions: NewSpatial and FreeSpatial, BspPartition, LinearPartition and the pool
// every BSP node is allocated from.
//
// The partitions answer sphere, frustum and ray queries over a set of objects. The classes are
// declared in common_spatial.h.
//
// Retail: Common.dll.

#include "common_spatial.h"
#include "common_misc.h" // Geometry::Sphere / Geometry::Frustum
#include "Core/common_dacom_stricmp.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>
#include <vector>

#include "x87_trig.h" // X87Tan (BspPartition::QueryFrustum's FPTAN)

// Floating point: retail evaluates on the x87 stack with 53-bit precision control. A value that
// stays on the stack is kept as double here; a value retail stores with FSTP float is rounded to
// float at the same point. Summation orders follow each function's own instruction order.

namespace
{
    // DAT_0640a748 / DAT_0640a74c: zeroed by every sphere / ray query, read nowhere.
    unsigned g_SpatialQueryStatA = 0;
    unsigned g_SpatialQueryStatB = 0;
    // DAT_0640a750: +1 per Add, -1 per Remove, over all partitions; read nowhere.
    int g_SpatialObjectCount = 0;

    double LengthSquared(Vector const& v) // FUN_062c4780: (x*x + y*y) + z*z
    {
        return ((double)(v.x) * v.x + (double)(v.y) * v.y) + (double)(v.z) * v.z;
    }

    double Length(Vector const& v) // FUN_06347e60
    {
        return std::sqrt(LengthSquared(v));
    }

    double Dot(Vector const& a, Vector const& b) // FUN_062c47a0: (a.z*b.z + a.y*b.y) + a.x*b.x
    {
        return ((double)(a.z) * b.z + (double)(a.y) * b.y) + (double)(a.x) * b.x;
    }

    Vector Subtract(Vector const& a, Vector const& b) // FUN_06288800: out = a - b
    {
        Vector out;
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
        return out;
    }

    Vector AddVectors(Vector const& a, Vector const& b) // FUN_062887d0: out = a + b
    {
        Vector out;
        out.x = a.x + b.x;
        out.y = a.y + b.y;
        out.z = a.z + b.z;
        return out;
    }

    Vector Scale(Vector const& v, float s) // FUN_06288830: out = v * s
    {
        Vector out;
        out.x = s * v.x;
        out.y = s * v.y;
        out.z = s * v.z;
        return out;
    }

    void Accumulate(Vector& sum, Vector const& v) // FUN_062887a0: this += v (v + this)
    {
        sum.x = v.x + sum.x;
        sum.y = v.y + sum.y;
        sum.z = v.z + sum.z;
    }

    void ScaleInPlace(Vector& v, float s) // FUN_062e25c0: this *= s
    {
        v.x = s * v.x;
        v.y = s * v.y;
        v.z = s * v.z;
    }

    void NormalizeInPlace(Vector& v) // FUN_0632f940
    {
        double const inv = 1.0 / Length(v);
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
    }

    void DivideByLength(Vector& v, float len) // FUN_062dc410: this *= 1 / len
    {
        double const inv = 1.0 / (double)(len);
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
    }

    // FUN_06330960 (cdecl): out = in / s, through one reciprocal that x and y use rounded to
    // float (FST) and z uses at full precision.
    Vector DivideByScalar(Vector const& in, float s)
    {
        double const invD = 1.0 / (double)(s);
        float const invF = (float)(invD);
        Vector out;
        out.x = (float)(invF * in.x);
        out.y = (float)(invF * in.y);
        out.z = (float)(invD * in.z);
        return out;
    }

    // FUN_0632f980: the three counts are usable unless their unsigned sum wrapped.
    bool CountsValid(unsigned const counts[3])
    {
        unsigned const sum = counts[0] + counts[1] + counts[2];
        return counts[0] < sum && counts[1] < sum && counts[2] < sum;
    }

    // FUN_0632fff0: |c2 - c1| + 2 * c0, or 9999 when the counts are not valid.
    unsigned ScoreCounts(unsigned const counts[3])
    {
        if (!CountsValid(counts))
        {
            return 9999;
        }
        int const diff = (int)(counts[2] - counts[1]);
        return (unsigned)((diff < 0 ? -diff : diff) + (int)counts[0] * 2);
    }

    // The 0x10-byte plane at the start of every BSP node.
    struct SpatialPlane
    {
        Vector m_Normal;  // +0x00
        float m_Distance; // +0x0c

        // FUN_0632f920: ((p.z*n.z + p.y*n.y) + p.x*n.x) - d.
        double SignedDistance(Vector const& p) const
        {
            return (((double)(p.z) * m_Normal.z + (double)(p.y) * m_Normal.y) +
                    (double)(p.x) * m_Normal.x) - m_Distance;
        }

        // FUN_0632f3f0: 1 when the sphere lies beyond the plane, 2 when it lies behind it,
        // 0 when it touches it. An unordered distance lands on 0.
        int Classify(Vector const& p, float radius) const
        {
            double const s = SignedDistance(p);
            if (s > radius)
            {
                return 1;
            }
            if (s < -(double)(radius))
            {
                return 2;
            }
            return 0;
        }

        void Build(Vector const& point, Vector const& direction); // FUN_0632f8b0
        bool BuildFromEdge(SpatialEntry const& a, SpatialEntry const& b); // FUN_0632fee0
        void ComputeInitialSplit(SpatialEntry const* entries, int count);  // FUN_0632f480
        void ComputeCentroidSplit(SpatialEntry const* entries, int count); // FUN_063300e0
    };
    static_assert(sizeof(SpatialPlane) == 0x10, "FSpatialPlane size is 0x10");

    // The side test written out in FUN_06330020: ((p.y*n.y + p.x*n.x) + n.z*p.z) - d.
    int ClassifyYXZ(SpatialPlane const& plane, SpatialEntry const& entry)
    {
        double const s = (((double)(entry.position.y) * plane.m_Normal.y +
                           (double)(entry.position.x) * plane.m_Normal.x) +
                          (double)(plane.m_Normal.z) * entry.position.z) - plane.m_Distance;
        if (s > entry.radius)
        {
            return 1;
        }
        if (s < -(double)entry.radius)
        {
            return 2;
        }
        return 0;
    }

    // FUN_0632f8b0: the plane through Point whose normal is Direction normalised. The
    // normalised components stay on the x87 stack for the distance, so they are used unrounded.
    void SpatialPlane::Build(Vector const& point, Vector const& direction)
    {
        m_Normal = direction;
        double const inv = 1.0 / Length(m_Normal);
        double const x = inv * m_Normal.x;
        m_Normal.x = (float)(x);
        double const y = inv * m_Normal.y;
        m_Normal.y = (float)(y);
        double const z = inv * m_Normal.z;
        m_Normal.z = (float)(z);
        m_Distance = (float)((z * point.z + y * point.y) + x * point.x);
    }

    // FUN_0632fee0: the plane perpendicular to B - A through A's position pushed out along the
    // current normal by A's radius + 0.1. Fails when the two positions are within 0.001^(1/2).
    bool SpatialPlane::BuildFromEdge(SpatialEntry const& a, SpatialEntry const& b)
    {
        float const dx = b.position.x - a.position.x;
        float const dy = b.position.y - a.position.y;
        float const dz = b.position.z - a.position.z;
        double const distSq = ((double)dx * dx + (double)dz * dz) + (double)dy * dy;
        if (!(distSq > 0.001))
        {
            return false;
        }

        double const push = (double)(a.radius) + (double)(0.1f);
        double const px = push * m_Normal.x + a.position.x;
        float const pushY = (float)(push * m_Normal.y);
        float const pushZ = (float)(push * m_Normal.z);
        double const py = (double)(pushY) + a.position.y;
        double const pz = (double)(pushZ) + a.position.z;

        m_Normal.x = dx;
        m_Normal.y = dy;
        m_Normal.z = dz;
        float const len = (float)(std::sqrt(((double)dz * dz + (double)dy * dy) +
                                                       (double)dx * dx));
        double const inv = 1.0 / (double)(len);
        float const nx = (float)(inv * m_Normal.x);
        m_Normal.x = nx;
        float const ny = (float)(inv * m_Normal.y);
        m_Normal.y = ny;
        double const nzD = inv * m_Normal.z;
        m_Normal.z = (float)(nzD);
        m_Distance = (float)((nzD * pz + (double)(ny) * py) + (double)(nx) * px);
        return true;
    }

    // FUN_06330020 / FUN_06330d90 output: the per-side counts of a candidate plane and a copy of it.
    struct SpatialSplit
    {
        unsigned m_Counts[3];  // +0x00 on, beyond, behind
        SpatialPlane m_Plane; // +0x0c

        // FUN_06330020 (thiscall, args plane, entries, count).
        void ClassifyEntries(SpatialPlane const& splitPlane, SpatialEntry const* entries, int count)
        {
            m_Plane = splitPlane;
            m_Counts[2] = 0;
            m_Counts[1] = 0;
            m_Counts[0] = 0;
            for (int index = 0; index < count; ++index)
            {
                ++m_Counts[ClassifyYXZ(m_Plane, entries[index])];
            }
        }

        // FUN_06330d90 (thiscall, args plane, vector). The vector's bounds are read again on
        // every pass.
        void ClassifyVector(SpatialPlane const& splitPlane, std::vector<SpatialEntry> const& entries)
        {
            m_Plane = splitPlane;
            m_Counts[2] = 0;
            m_Counts[1] = 0;
            m_Counts[0] = 0;
            for (size_t index = 0; index < entries.size(); ++index)
            {
                ++m_Counts[m_Plane.Classify(entries[index].position, entries[index].radius)];
            }
        }
    };
    static_assert(sizeof(SpatialSplit) == 0x1c, "FSpatialSplit size is 0x1c");

    // FUN_0632f480 (thiscall on the plane, args entries, count): start from the centroid plane
    // of the entries, then try the plane of every ordered pair (i < j) and keep the best split.
    void SpatialPlane::ComputeInitialSplit(SpatialEntry const* entries, int count)
    {
        Vector centroid;
        centroid.x = 0.0f;
        centroid.y = 0.0f;
        centroid.z = 0.0f;
        for (int index = 0; index < count; ++index)
        {
            Accumulate(centroid, entries[index].position);
        }
        ScaleInPlace(centroid, (float)(1.0 / (double)(count)));

        Vector direction;
        if (count == 2)
        {
            Vector delta = Subtract(entries[0].position, centroid);
            NormalizeInPlace(delta);
            direction = delta;
        }
        else
        {
            Vector sum;
            sum.x = 0.0f;
            sum.y = 0.0f;
            sum.z = 0.0f;
            for (int index = 0; index < count; ++index)
            {
                Vector const delta = Subtract(entries[index].position, centroid);
                double const len = Length(delta);
                if (len > 0.01) // strictly greater
                {
                    Accumulate(sum, Scale(delta, (float)(1.0 / len)));
                }
            }
            double const sumLen = Length(sum);
            if (sumLen > 0.25)
            {
                ScaleInPlace(sum, (float)(1.0 / sumLen));
                direction = sum;
            }
            else
            {
                Vector delta = Subtract(entries[0].position, centroid);
                NormalizeInPlace(delta);
                direction = delta;
            }
        }
        Build(centroid, direction);

        SpatialSplit best;
        best.m_Plane = *this;
        best.m_Counts[2] = 0;
        best.m_Counts[1] = 0;
        best.m_Counts[0] = 0;
        for (int index = 0; index < count; ++index)
        {
            ++best.m_Counts[best.m_Plane.Classify(entries[index].position, entries[index].radius)];
        }
        unsigned bestScore = ScoreCounts(best.m_Counts);
        if (bestScore == 0)
        {
            return;
        }

        for (int first = 1; first - 1 < count; ++first)
        {
            SpatialEntry const& a = entries[first - 1];
            for (int second = first; second < count; ++second)
            {
                Vector const delta = Subtract(entries[second].position, a.position);
                double const distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                                      (double)delta.x * delta.x;
                if (!(distSq > 0.001))
                {
                    continue;
                }
                float const push = (float)((double)(a.radius) + (double)(0.1f));
                Vector const point = AddVectors(a.position, Scale(m_Normal, push));
                Build(point, delta);

                SpatialSplit candidate;
                candidate.m_Plane = *this;
                candidate.m_Counts[2] = 0;
                candidate.m_Counts[1] = 0;
                candidate.m_Counts[0] = 0;
                for (int index = 0; index < count; ++index)
                {
                    ++candidate.m_Counts[candidate.m_Plane.Classify(entries[index].position, entries[index].radius)];
                }
                unsigned const score = ScoreCounts(candidate.m_Counts);
                if (score >= bestScore)
                    continue;

                best = candidate;
                bestScore = score;
                if (score == 0)
                {
                    break; // leaves this row only; the outer loop runs on
                }
            }
        }
        *this = best.m_Plane;
    }

    // FUN_063300e0 (thiscall on the plane, args entries, count): the plane through the centroid
    // whose normal is the mean direction from the centroid to the entries.
    void SpatialPlane::ComputeCentroidSplit(SpatialEntry const* entries, int count)
    {
        // The three sums stay on the x87 stack for the whole loop.
        double sumX = 0.0;
        double sumY = 0.0;
        double sumZ = 0.0;
        for (int index = 0; index < count; ++index)
        {
            sumX += entries[index].position.x;
            sumY += entries[index].position.y;
            sumZ += entries[index].position.z;
        }
        float const sumZF = (float)(sumZ);
        float const inv = (float)(1.0 / (double)(count));
        Vector centroid;
        centroid.x = (float)(sumX * inv);
        centroid.y = (float)(sumY * inv);
        centroid.z = (float)((double)(sumZF) * inv);

        Vector sum;
        double len = 0.0;
        bool useSum = false;
        if (count != 2)
        {
            sum.x = 0.0f;
            sum.y = 0.0f;
            sum.z = 0.0f;
            for (int index = 0; index < count; ++index)
            {
                float const dz = entries[index].position.z - centroid.z;
                float const dy = entries[index].position.y - centroid.y;
                float const dx = entries[index].position.x - centroid.x;
                double const dLen = std::sqrt(((double)dz * dz + (double)dy * dy) +
                                              (double)dx * dx);
                if (!(dLen > 0.01))
                    continue;

                double const dInv = 1.0 / dLen;
                float const tx = (float)(dx * dInv);
                float const ty = (float)(dy * dInv);
                float const tz = (float)(dz * dInv);
                sum.x = tx + sum.x;
                sum.y = ty + sum.y;
                sum.z = tz + sum.z;
            }
            len = std::sqrt(((double)(sum.z) * sum.z + (double)(sum.y) * sum.y) +
                            (double)(sum.x) * sum.x);
            useSum = len > 0.25; // strictly greater
        }
        if (!useSum)
        {
            // Two entries, or no usable mean direction: towards the first entry.
            sum.z = entries[0].position.z - centroid.z;
            sum.y = entries[0].position.y - centroid.y;
            sum.x = entries[0].position.x - centroid.x;
            len = std::sqrt(((double)(sum.z) * sum.z + (double)(sum.y) * sum.y) +
                            (double)(sum.x) * sum.x);
        }
        double const inv2 = 1.0 / len;
        m_Normal.x = (float)(sum.x * inv2);
        m_Normal.y = (float)(sum.y * inv2);
        m_Normal.z = (float)(sum.z * inv2);
        NormalizeInPlace(m_Normal);
        m_Distance = (float)(Dot(centroid, m_Normal));
    }

    // The 0xbc-byte BSP node: a split plane, three children (0 = touching, 1 = beyond,
    // 2 = behind) and an 8-entry leaf bucket. A node is a split node while its normal has
    // unit length (|1 - |n|^2| < 0.05); a fresh node is all zero, so it starts as a leaf.
    struct SpatialNode
    {
        SpatialPlane m_Plane;         // +0x00
        SpatialNode* m_Children[3];   // +0x10
        SpatialEntry m_Slots[8];      // +0x1c (Slots[7].Object at +0xa8 is the "full" test)

        bool IsSplit() const
        {
            // Not below 0.05, or unordered, is a leaf.
            return std::fabs(1.0 - LengthSquared(m_Plane.m_Normal)) < 0.05;
        }

        // The used slots: counted up to the first empty one.
        unsigned CountUsed() const
        {
            unsigned used = 0;
            while (used < 8 && m_Slots[used].object != nullptr)
            {
                ++used;
            }
            return used;
        }

        // FUN_0632f440: copy the entry into the first empty slot; false when all eight are used.
        bool AddEntry(SpatialEntry const& entry)
        {
            unsigned const used = CountUsed();
            if (used >= 8)
            {
                return false;
            }
            m_Slots[used] = entry;
            return true;
        }

        // FUN_0632f140: the node holding Object, searching this node's used slots and then the
        // three children depth first.
        SpatialNode* FindObject(void* object)
        {
            unsigned const used = CountUsed();
            for (unsigned index = 0; index < used; ++index)
            {
                if (m_Slots[index].object == object)
                {
                    return this;
                }
            }
            for (int child = 0; child < 3; ++child)
            {
                if (m_Children[child] != nullptr)
                {
                    SpatialNode* const found = m_Children[child]->FindObject(object);
                    if (found != nullptr)
                    {
                        return found;
                    }
                }
            }
            return nullptr;
        }
    };
    static_assert(sizeof(SpatialNode) == 0xbc, "FSpatialNode size is 0xbc");

    // DAT_0658e740 (guard DAT_0658e738): the zeroed node every new node is copied from, built on
    // first use (FUN_063300c0 zeroes 0x2f dwords; the AddObject / AddArray copies of the guard
    // also run the no-op entry constructor over the 8 slots, which changes nothing).
    SpatialNode const& SpatialNodeTemplate()
    {
        static SpatialNode const templateObject = []()
        {
            SpatialNode node;
            memset(&node, 0, sizeof(node));
            return node;
        }();
        return templateObject;
    }

    // DAT_0640a728: the one list every BSP node of every partition lives in. Nodes are carved
    // from 200-node malloc blocks (FUN_06332140) and go back onto a free chain when erased; the
    // blocks are released only when the list is destroyed at exit.
    class SpatialNodeList
    {
    public:
        SpatialNodeList();  // FUN_0632e850 (static initializer LAB_0632e830)
        ~SpatialNodeList(); // LAB_0632e950 (atexit) / FUN_06331950 (same body, ctor unwind)

        // FUN_0632f9b0 and the inlined insert(end(), template) at the other allocation sites:
        // append a copy of the template and return its value.
        SpatialNode* PushBack();

        // The search-and-erase inlined in LAB_0632eed0 / FUN_0632efa0 / FUN_06331890: unlink
        // the list node whose value is Node, if any, and chain it onto the free nodes.
        void Erase(SpatialNode* node);

    private:
        struct FListNode
        {
            FListNode* next;    // +0x00 (also the free-chain link)
            FListNode* prev;    // +0x04
            SpatialNode value; // +0x08
        };
        static_assert(sizeof(FListNode) == 0xc4, "FListNode size is 0xc4");

        // The payload of the +0x04 list: one malloc block (FUN_063323b0 frees it).
        struct Block
        {
            FListNode* memory; // +0x00 200 nodes
            unsigned bytes; // +0x04
        };

        FListNode* BuyNode(); // FUN_06332140

        std::list<Block> m_Blocks; // +0x04 / +0x08
        FListNode* m_FreeNodes;     // +0x0c
        unsigned m_LiveNodes;       // +0x10 nodes handed out by BuyNode, the head included
        FListNode* m_Head;          // +0x14
        unsigned m_Size;            // +0x18
    };

    SpatialNodeList::SpatialNodeList()
        : m_FreeNodes(nullptr), m_LiveNodes(0), m_Head(nullptr), m_Size(0)
    {
        m_Head = BuyNode();
        m_Head->next = m_Head;
        m_Head->prev = m_Head;
    }

    SpatialNodeList::~SpatialNodeList()
    {
        // Every node, then the head, goes onto the free chain; then the blocks are freed.
        FListNode* node = m_Head->next;
        while (node != m_Head)
        {
            FListNode* const next = node->next;
            node->prev->next = node->next;
            node->next->prev = node->prev;
            node->next = m_FreeNodes;
            m_FreeNodes = node;
            --m_LiveNodes;
            --m_Size;
            node = next;
        }
        m_Head->next = m_FreeNodes;
        m_FreeNodes = m_Head;
        --m_LiveNodes;
        m_Head = nullptr;
        m_Size = 0;
        for (std::list<Block>::iterator it = m_Blocks.begin(); it != m_Blocks.end(); ++it)
        {
            if (it->memory != nullptr)
            {
                free(it->memory);
                it->memory = nullptr;
                it->bytes = 0;
            }
        }
        m_Blocks.clear();
    }

    SpatialNodeList::FListNode* SpatialNodeList::BuyNode()
    {
        if (m_FreeNodes == nullptr)
        {
            Block block;
            block.memory = nullptr;
            block.bytes = 0;
            m_Blocks.push_back(block);
            Block& added = m_Blocks.back();
            unsigned const bytes = (unsigned)sizeof(FListNode) * 200;
            added.memory = static_cast<FListNode*>(malloc(bytes));
            added.bytes = bytes;
            for (unsigned index = 0; index < 200; ++index)
            {
                FListNode* const node = &added.memory[index];
                node->next = m_FreeNodes;
                m_FreeNodes = node;
            }
        }
        ++m_LiveNodes;
        FListNode* const node = m_FreeNodes;
        if (node != nullptr)
        {
            m_FreeNodes = node->next;
        }
        return node;
    }

    SpatialNode* SpatialNodeList::PushBack()
    {
        SpatialNode const& templateObject = SpatialNodeTemplate();
        FListNode* const node = BuyNode();
        node->next = m_Head;
        node->prev = m_Head->prev;
        m_Head->prev = node;
        node->prev->next = node;
        node->value = templateObject;
        ++m_Size;
        return &m_Head->prev->value;
    }

    void SpatialNodeList::Erase(SpatialNode* value)
    {
        for (FListNode* node = m_Head->next; node != m_Head; node = node->next)
        {
            if (&node->value != value)
                continue;

            node->prev->next = node->next;
            node->next->prev = node->prev;
            node->next = m_FreeNodes;
            m_FreeNodes = node;
            --m_LiveNodes;
            --m_Size;
            return;
        }
    }

    SpatialNodeList g_SpatialNodes;
}

// ============================================================================
// LinearPartition (RTTI .?AULinearPartition@@, vftable .rdata:063a48ec, 0x14 bytes):
// every entry in one array, every query a full scan.
// ============================================================================
struct CLinearPartition : public ISpatialPartition  // retail: LinearPartition
{
    // +0x04 allocator byte, +0x08 begin / +0x0c end / +0x10 capacity.
    std::vector<SpatialEntry> m_Entries;

    // FUN_0632ee10 / body FUN_0632ee30: the array is released.
    virtual ~CLinearPartition() override {}

    // FUN_06325390, an ICF-shared `return 0`.
    virtual int Slot04() override { return 0; }

    // LAB_0632ea80: erase(begin, end). The object count is not touched.
    virtual void Clear() override
    {
        m_Entries.clear();
    }

    // LAB_0632eae0: only the global object count drops; the entry stays in the array.
    virtual void Remove(void*) override
    {
        --g_SpatialObjectCount;
    }

    // LAB_0632eaf0: insert(end(), 1, *Entry), then count it.
    virtual void Add(SpatialEntry const* entry) override
    {
        m_Entries.push_back(*entry);
        ++g_SpatialObjectCount;
    }

    // FUN_0632ed10: Add (vtbl+0x10) for each entry.
    virtual void AddArray(SpatialEntry const* array, unsigned count) override
    {
        for (unsigned index = 0; index < count; ++index)
        {
            Add(&array[index]);
        }
    }

    // ICF-shared `return 0` (CShip::get_status).
    virtual int QueryFrustum(Geometry::Frustum const*, SpatialQueryResult*) override { return 0; }

    // LAB_0632ed50: every entry whose sphere overlaps the query sphere (strictly), in array
    // order. The differences stay unrounded on the x87 stack.
    virtual int QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result) override
    {
        g_SpatialQueryStatB = 0;
        g_SpatialQueryStatA = 0;
        for (size_t index = 0; index < m_Entries.size(); ++index)
        {
            SpatialEntry const& entry = m_Entries[index];
            double const dx = (double)(entry.position.x) - sphere->center.x;
            double const dy = (double)(entry.position.y) - sphere->center.y;
            double const dz = (double)(entry.position.z) - sphere->center.z;
            double const reach = (double)entry.radius + sphere->radius;
            double const distSq = (dx * dx + dz * dz) + dy * dy;
            if (reach * reach > distSq && entry.object != nullptr && result->count < result->capacity)
            {
                result->items[result->count] = entry.object;
                ++result->count;
            }
        }
        return (int)result->count;
    }

    // ICF-shared `return 0` (CShip::get_status).
    virtual int QueryRay(SpatialRay const*, SpatialQueryResult*) override { return 0; }

    // FUN_0632edf0: zero six dwords.
    virtual void Slot24(unsigned long out[6]) override
    {
        memset(out, 0, 6 * sizeof(unsigned long));
    }
};

// ============================================================================
// BspPartition (RTTI .?AUBspPartition@@, vftable .rdata:063a4920, 0x0c bytes).
// ============================================================================
struct CBspPartition : public ISpatialPartition  // retail: BspPartition
{
    SpatialNode* m_Root; // +0x04
    int m_EntryCount;     // +0x08 entries stored in the leaves

    CBspPartition() : m_Root(nullptr), m_EntryCount(0) {}

    // FUN_06331870 / body FUN_06331890: the same teardown as Clear.
    virtual ~CBspPartition() override
    {
        Release();
    }

    virtual int Slot04() override { return 0; } // 06325390

    // LAB_0632eed0.
    virtual void Clear() override
    {
        Release();
    }

    virtual void Remove(void* object) override;                                         // LAB_0632f060
    virtual void Add(SpatialEntry const* entry) override;                              // LAB_0632f1b0
    virtual void AddArray(SpatialEntry const* entries, unsigned count) override;       // FUN_06330340
    virtual int QueryFrustum(Geometry::Frustum const* frustum, SpatialQueryResult* result) override; // LAB_063314c0
    virtual int QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result) override;    // LAB_063315b0
    virtual int QueryRay(SpatialRay const* ray, SpatialQueryResult* result) override; // LAB_06330e70

    // FUN_0632edf0 (shared with LinearPartition).
    virtual void Slot24(unsigned long out[6]) override
    {
        memset(out, 0, 6 * sizeof(unsigned long));
    }

private:
    void Release();                                                                       // LAB_0632eed0 / FUN_06331890 body
    void FreeNode(SpatialNode* node);                                                    // FUN_0632efa0
    void InsertWalk(SpatialNode* node, SpatialEntry const* entry);                      // FUN_0632fa30
    void InsertSplit(SpatialNode* node, SpatialEntry const* entry);                     // FUN_0632fbe0
    SpatialPlane SplitEntries(std::vector<SpatialEntry> const& entries, std::vector<SpatialEntry>& touching,
                               std::vector<SpatialEntry>& beyond, std::vector<SpatialEntry>& behind); // FUN_06330630
    void Build(SpatialNode* node, std::vector<SpatialEntry> const& entries);           // FUN_06330990
    void QueryRayNode(SpatialNode* node, SpatialRay const* ray, SpatialQueryResult* result);      // FUN_063311e0
    void QuerySphereNode(SpatialNode* node, Geometry::Sphere const* sphere, SpatialQueryResult* result); // FUN_06331730
};

namespace
{
    // FUN_063311c0 (thiscall on the result): append Object when set and there is room.
    void AppendResult(SpatialQueryResult* result, void* object)
    {
        if (object != nullptr && result->count < result->capacity)
        {
            result->items[result->count] = object;
            ++result->count;
        }
    }

    // FUN_063310c0 (cdecl): where the ray crosses the plane. *OutSide is the side the origin is
    // on (1 beyond, 2 otherwise) and is written before any failure.
    bool IntersectRayPlane(SpatialRay const* ray, SpatialPlane const* plane, Vector* outHit, int* outSide)
    {
        double const s = (((double)(ray->origin.z) * plane->m_Normal.z +
                           (double)(ray->origin.y) * plane->m_Normal.y) +
                          (double)(ray->origin.x) * plane->m_Normal.x) - plane->m_Distance;
        double const dn = ((double)(ray->direction.z) * plane->m_Normal.z +
                           (double)(ray->direction.y) * plane->m_Normal.y) +
                          (double)(plane->m_Normal.x) * ray->direction.x;
        double num;
        double den;
        if (s > 0.0)
        {
            *outSide = 1;
            num = s;
            den = -dn;
        }
        else
        {
            *outSide = 2;
            num = -s;
            den = dn;
        }
        if (den < 0.001) // strictly below (NaN continues)
        {
            return false;
        }
        float const t = (float)(num / den);
        if (t < 0.0f)
        {
            return false;
        }
        if (t > ray->length)
        {
            return false;
        }
        outHit->x = (float)((double)t * ray->direction.x + ray->origin.x);
        outHit->y = (float)((double)t * ray->direction.y + ray->origin.y);
        outHit->z = (float)((double)t * ray->direction.z + ray->origin.z);
        return true;
    }

    // The leaf test of both ray walks: the entry's sphere contains the origin, or it lies
    // ahead of the origin and the ray passes closer than its radius. Dist is the float that
    // retail stores and reuses; DistSphere is the value it compares against the radius first.
    bool RayHitsEntry(SpatialRay const* ray, SpatialEntry const& entry, Vector delta, double distExact)
    {
        float const dist = (float)(distExact);
        if (distExact < entry.radius) // strictly below
        {
            return true;
        }
        DivideByLength(delta, dist);
        double const proj = Dot(ray->direction, delta);
        if (proj < 0.0)
        {
            return false;
        }
        double const along = proj * dist;
        double const perpSq = (double)(dist) * dist - along * along;
        double const radiusSq = (double)entry.radius * entry.radius;
        return radiusSq > perpSq;
    }
}

void CBspPartition::Release()
{
    if (m_Root == nullptr)
    {
        return;
    }
    if (m_Root->IsSplit())
    {
        for (int child = 0; child < 3; ++child)
        {
            FreeNode(m_Root->m_Children[child]);
        }
    }
    g_SpatialNodes.Erase(m_Root);
    m_Root = nullptr;
    m_EntryCount = 0;
}

void CBspPartition::FreeNode(SpatialNode* node)
{
    if (node == nullptr)
    {
        return;
    }
    if (node->IsSplit())
    {
        for (int child = 0; child < 3; ++child)
        {
            FreeNode(node->m_Children[child]);
        }
    }
    g_SpatialNodes.Erase(node);
}

void CBspPartition::Remove(void* object)
{
    // Retail quirk kept: the root is not tested, so on an empty partition this is a null
    // dereference.
    SpatialNode* node = nullptr;
    unsigned const rootUsed = m_Root->CountUsed();
    for (unsigned index = 0; index < rootUsed; ++index)
    {
        if (m_Root->m_Slots[index].object == object)
        {
            node = m_Root;
            break;
        }
    }
    if (node == nullptr)
    {
        for (int child = 0; child < 3 && node == nullptr; ++child)
        {
            if (m_Root->m_Children[child] != nullptr)
            {
                node = m_Root->m_Children[child]->FindObject(object);
            }
        }
        if (node == nullptr)
        {
            return;
        }
    }

    // The last used slot moves into the hole and is cleared. m_EntryCount is not touched.
    unsigned const used = node->CountUsed();
    for (unsigned index = 0; index < used; ++index)
    {
        if (node->m_Slots[index].object == object)
        {
            node->m_Slots[index] = node->m_Slots[used - 1];
            node->m_Slots[used - 1].object = nullptr;
            break;
        }
    }
    --g_SpatialObjectCount;
}

void CBspPartition::Add(SpatialEntry const* entry)
{
    SpatialNode* node = m_Root;
    if (node != nullptr)
    {
        if (node->IsSplit())
        {
            InsertWalk(node, entry);
        }
        else if (node->m_Slots[7].object == nullptr)
        {
            node->AddEntry(*entry);
            ++m_EntryCount;
        }
        else
        {
            // A full root leaf: split it and push its eight entries down with InsertSplit.
            node->m_Plane.ComputeInitialSplit(node->m_Slots, 8);
            for (int index = 0; index < 8; ++index)
            {
                SpatialEntry& slot = node->m_Slots[index];
                int const side = node->m_Plane.Classify(slot.position, slot.radius);
                SpatialNode* child = node->m_Children[side];
                if (child != nullptr)
                {
                    InsertSplit(child, &slot);
                }
                else
                {
                    child = g_SpatialNodes.PushBack();
                    node->m_Children[side] = child;
                    child->AddEntry(slot);
                    ++m_EntryCount;
                }
                slot.object = nullptr;
                --m_EntryCount;
            }
            InsertWalk(node, entry);
        }
        ++g_SpatialObjectCount;
        return;
    }

    // The first root is a split node on the plane x = 0 (normal (1,0,0) normalised in place,
    // distance (z + y + x) * 0).
    node = g_SpatialNodes.PushBack();
    m_Root = node;
    node->m_Plane.m_Normal.x = 1.0f;
    node->m_Plane.m_Normal.y = 0.0f;
    node->m_Plane.m_Normal.z = 0.0f;
    {
        double const inv = 1.0 / Length(node->m_Plane.m_Normal);
        double const x = inv * node->m_Plane.m_Normal.x;
        node->m_Plane.m_Normal.x = (float)(x);
        double const y = inv * node->m_Plane.m_Normal.y;
        node->m_Plane.m_Normal.y = (float)(y);
        double const z = inv * node->m_Plane.m_Normal.z;
        node->m_Plane.m_Normal.z = (float)(z);
        node->m_Plane.m_Distance = (float)(((z + y) + x) * (double)(0.0f));
    }
    if (node->IsSplit())
    {
        InsertWalk(node, entry);
    }
    else if (node->m_Slots[7].object == nullptr)
    {
        node->AddEntry(*entry);
        ++m_EntryCount;
    }
    else
    {
        node->m_Plane.ComputeInitialSplit(node->m_Slots, 8);
        for (int index = 0; index < 8; ++index)
        {
            InsertWalk(node, &node->m_Slots[index]);
            node->m_Slots[index].object = nullptr;
            --m_EntryCount;
        }
        InsertWalk(node, entry);
    }
    ++g_SpatialObjectCount;
}

void CBspPartition::InsertWalk(SpatialNode* node, SpatialEntry const* entry)
{
    for (;;)
    {
        // Written out in place: ((n.y*p.y + n.z*p.z) + p.x*n.x) - d, the same value as Classify.
        int const side = node->m_Plane.Classify(entry->position, entry->radius);
        SpatialNode* child = node->m_Children[side];
        if (child == nullptr)
        {
            child = g_SpatialNodes.PushBack();
            node->m_Children[side] = child;
            child->AddEntry(*entry);
            ++m_EntryCount;
            return;
        }
        if (!child->IsSplit())
        {
            if (child->m_Slots[7].object == nullptr)
            {
                child->AddEntry(*entry);
                ++m_EntryCount;
                return;
            }
            child->m_Plane.ComputeInitialSplit(child->m_Slots, 8);
            for (int index = 0; index < 8; ++index)
            {
                InsertWalk(child, &child->m_Slots[index]);
                child->m_Slots[index].object = nullptr;
                --m_EntryCount;
            }
        }
        node = child;
    }
}

void CBspPartition::InsertSplit(SpatialNode* node, SpatialEntry const* entry)
{
    for (;;)
    {
        if (!node->IsSplit())
        {
            if (node->m_Slots[7].object == nullptr)
            {
                node->AddEntry(*entry);
                ++m_EntryCount;
                return;
            }

            // A full leaf: centroid plane first, then every edge plane over pairs (i < j).
            node->m_Plane.ComputeCentroidSplit(node->m_Slots, 8);
            SpatialSplit best;
            best.ClassifyEntries(node->m_Plane, node->m_Slots, 8);
            unsigned bestScore = ScoreCounts(best.m_Counts);
            if (bestScore != 0)
            {
                for (int first = 1; first - 1 < 8; ++first)
                {
                    for (int second = first; second < 8; ++second)
                    {
                        if (!node->m_Plane.BuildFromEdge(node->m_Slots[first - 1], node->m_Slots[second]))
                        {
                            continue;
                        }
                        SpatialSplit candidate;
                        candidate.ClassifyEntries(node->m_Plane, node->m_Slots, 8);
                        unsigned const score = ScoreCounts(candidate.m_Counts);
                        if (score >= bestScore)
                            continue;

                        best = candidate;
                        bestScore = score;
                        if (score == 0)
                        {
                            break; // leaves this row only
                        }
                    }
                }
                node->m_Plane = best.m_Plane;
            }

            for (int index = 0; index < 8; ++index)
            {
                SpatialEntry& slot = node->m_Slots[index];
                int const side = node->m_Plane.Classify(slot.position, slot.radius);
                SpatialNode* child = node->m_Children[side];
                if (child != nullptr)
                {
                    InsertSplit(child, &slot);
                }
                else
                {
                    child = g_SpatialNodes.PushBack();
                    node->m_Children[side] = child;
                    child->AddEntry(slot);
                    ++m_EntryCount;
                }
                slot.object = nullptr;
                --m_EntryCount;
            }
        }

        int const side = node->m_Plane.Classify(entry->position, entry->radius);
        SpatialNode* child = node->m_Children[side];
        if (child != nullptr)
        {
            node = child;
            continue;
        }
        child = g_SpatialNodes.PushBack();
        node->m_Children[side] = child;
        child->AddEntry(*entry);
        ++m_EntryCount;
        return;
    }
}

SpatialPlane CBspPartition::SplitEntries(std::vector<SpatialEntry> const& entries, std::vector<SpatialEntry>& touching,
                                         std::vector<SpatialEntry>& beyond, std::vector<SpatialEntry>& behind)
{
    int const count = (int)entries.size();
    Vector sum;
    sum.x = 0.0f;
    sum.y = 0.0f;
    sum.z = 0.0f;
    for (int index = 0; index < count; ++index)
    {
        Accumulate(sum, entries[index].position);
    }
    Vector const centroid = DivideByScalar(sum, (float)(count));

    // Retail leaves the best plane uninitialised until a candidate wins; the port starts it at
    // zero (only reachable when every entry sits on the centroid).
    int bestScore = 9999;
    SpatialPlane best;
    memset(&best, 0, sizeof(best));
    for (int index = 0; index < count; ++index)
    {
        Vector const delta = Subtract(entries[index].position, centroid);
        double const distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                              (double)delta.x * delta.x;
        if (distSq < 0.05) // strictly below
        {
            continue;
        }
        SpatialPlane candidate;
        candidate.m_Normal = delta;
        double const inv = 1.0 / Length(candidate.m_Normal);
        candidate.m_Normal.x = (float)(candidate.m_Normal.x * inv);
        candidate.m_Normal.y = (float)(candidate.m_Normal.y * inv);
        candidate.m_Normal.z = (float)(candidate.m_Normal.z * inv);
        candidate.m_Distance = (float)(Dot(candidate.m_Normal, centroid));

        unsigned counts[3] = { 0, 0, 0 };
        for (size_t other = 0; other < entries.size(); ++other)
        {
            ++counts[candidate.Classify(entries[other].position, entries[other].radius)];
        }
        int const score = (int)ScoreCounts(counts);
        if (score < bestScore) // signed (JGE)
        {
            bestScore = score;
            best = candidate;
            if (score == 0)
            {
                break;
            }
        }
    }

    for (int index = 0; index < count; ++index)
    {
        SpatialEntry const& entry = entries[index];
        int const side = best.Classify(entry.position, entry.radius);
        if (side == 1)
        {
            beyond.push_back(entry);
        }
        else if (side == 2)
        {
            behind.push_back(entry);
        }
        else
        {
            touching.push_back(entry);
        }
    }
    return best;
}

void CBspPartition::AddArray(SpatialEntry const* entries, unsigned count)
{
    std::vector<SpatialEntry> all;
    if (count != 0)
    {
        all.reserve((int)count >= 0 ? count : 0);
        for (unsigned index = 0; index < count; ++index)
        {
            all.push_back(entries[index]);
        }
    }

    // Only an empty partition is built; entries offered to a populated one are dropped.
    if (m_Root != nullptr)
    {
        return;
    }
    m_Root = g_SpatialNodes.PushBack();
    if (all.size() <= 8)
    {
        for (size_t index = 0; index < all.size(); ++index)
        {
            m_Root->AddEntry(all[index]);
            ++m_EntryCount;
        }
        return;
    }

    std::vector<SpatialEntry> touching;
    std::vector<SpatialEntry> beyond;
    std::vector<SpatialEntry> behind;
    m_Root->m_Plane = SplitEntries(all, touching, beyond, behind);
    for (size_t index = 0; index < touching.size(); ++index)
    {
        InsertWalk(m_Root, &touching[index]);
    }
    if (!beyond.empty())
    {
        SpatialNode* const child = g_SpatialNodes.PushBack();
        m_Root->m_Children[1] = child;
        Build(child, beyond);
    }
    if (!behind.empty())
    {
        SpatialNode* const child = g_SpatialNodes.PushBack();
        m_Root->m_Children[2] = child;
        Build(child, behind);
    }
}

void CBspPartition::Build(SpatialNode* node, std::vector<SpatialEntry> const& entries)
{
    if (entries.size() <= 8)
    {
        for (size_t index = 0; index < entries.size(); ++index)
        {
            node->AddEntry(entries[index]);
            ++m_EntryCount;
        }
        return;
    }

    std::vector<SpatialEntry> touching;
    std::vector<SpatialEntry> beyond;
    std::vector<SpatialEntry> behind;

    int const count = (int)entries.size();
    Vector sum;
    sum.x = 0.0f;
    sum.y = 0.0f;
    sum.z = 0.0f;
    for (int index = 0; index < count; ++index)
    {
        Accumulate(sum, entries[index].position);
    }
    Vector const centroid = DivideByScalar(sum, (float)(count));

    // Same uninitialised-best case as SplitEntries; zero here.
    int bestScore = 9999;
    SpatialPlane best;
    memset(&best, 0, sizeof(best));
    for (int index = 0; index < count; ++index)
    {
        Vector const delta = Subtract(entries[index].position, centroid);
        if (LengthSquared(delta) < 0.05)
        {
            continue;
        }
        SpatialPlane candidate;
        candidate.Build(centroid, delta);
        SpatialSplit split;
        split.ClassifyVector(candidate, entries);
        int const score = (int)ScoreCounts(split.m_Counts);
        if (score >= bestScore) // signed (JGE)
            continue;

        best = candidate;
        bestScore = score;
        if (score == 0)
        {
            break;
        }
    }

    for (int index = 0; index < count; ++index)
    {
        SpatialEntry const& entry = entries[index];
        int const side = best.Classify(entry.position, entry.radius);
        if (side == 1)
        {
            beyond.push_back(entry);
        }
        else if (side == 2)
        {
            behind.push_back(entry);
        }
        else
        {
            touching.push_back(entry);
        }
    }
    node->m_Plane = best;

    for (size_t index = 0; index < touching.size(); ++index)
    {
        SpatialEntry const& entry = touching[index];
        int const side = node->m_Plane.Classify(entry.position, entry.radius);
        SpatialNode* child = node->m_Children[side];
        if (child != nullptr)
        {
            InsertSplit(child, &entry);
        }
        else
        {
            child = g_SpatialNodes.PushBack();
            node->m_Children[side] = child;
            child->AddEntry(entry);
            ++m_EntryCount;
        }
    }
    if (!beyond.empty())
    {
        SpatialNode* const child = g_SpatialNodes.PushBack();
        node->m_Children[1] = child;
        Build(child, beyond);
    }
    if (!behind.empty())
    {
        SpatialNode* const child = g_SpatialNodes.PushBack();
        node->m_Children[2] = child;
        Build(child, behind);
    }
}

int CBspPartition::QueryFrustum(Geometry::Frustum const* frustum, SpatialQueryResult* result)
{
    // The frustum's bounding sphere, then this object's own sphere query (vtbl+0x1c).
    // angleY unless it is (ordered) below angleX.
    float const angle = !(frustum->angleY < frustum->angleX) ? frustum->angleY : frustum->angleX;
    double const half = X87Tan((double)(angle) * 0.5) * frustum->distance;
    float radius;
    double offset;
    // Below or unordered takes this arm.
    if (!((double)(frustum->distance) >= half))
    {
        radius = (float)(half);
        offset = frustum->distance;
    }
    else
    {
        double const r = (half * half + (double)(frustum->distance) * frustum->distance) /
                         ((double)(frustum->distance) + frustum->distance);
        radius = (float)(r);
        offset = r;
    }
    Matrix const& m = frustum->xform.rotation;
    float const offsetX = (float)(m.e[0][2] * offset);
    double const offsetY = offset * m.e[1][2];
    float const offsetZ = (float)(m.e[2][2] * offset);
    Geometry::Sphere bounds;
    bounds.center.x = frustum->xform.translation.x - offsetX;
    bounds.center.y = (float)(frustum->xform.translation.y - offsetY);
    bounds.center.z = frustum->xform.translation.z - offsetZ;
    bounds.radius = radius;
    return QuerySphere(&bounds, result);
}

int CBspPartition::QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result)
{
    g_SpatialQueryStatB = 0;
    g_SpatialQueryStatA = 0;
    SpatialNode* node = m_Root;
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < 8; ++index)
            {
                SpatialEntry const& slot = node->m_Slots[index];
                if (slot.object == nullptr)
                {
                    break;
                }
                Vector const delta = Subtract(slot.position, sphere->center);
                double const reach = (double)(slot.radius) + sphere->radius;
                double const distSq = ((double)delta.x * delta.x + (double)delta.y * delta.y) +
                                      (double)delta.z * delta.z;
                if (reach * reach > distSq)
                {
                    AppendResult(result, slot.object);
                }
            }
            break;
        }
        double const s = Dot(sphere->center, node->m_Plane.m_Normal) - node->m_Plane.m_Distance;
        if (s > sphere->radius)
        {
            QuerySphereNode(node->m_Children[1], sphere, result);
        }
        else if (s < -(double)(sphere->radius))
        {
            QuerySphereNode(node->m_Children[2], sphere, result);
        }
        else
        {
            QuerySphereNode(node->m_Children[1], sphere, result);
            QuerySphereNode(node->m_Children[2], sphere, result);
        }
        node = node->m_Children[0];
    }
    return (int)result->count;
}

void CBspPartition::QuerySphereNode(SpatialNode* node, Geometry::Sphere const* sphere, SpatialQueryResult* result)
{
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < 8; ++index)
            {
                SpatialEntry const& slot = node->m_Slots[index];
                if (slot.object == nullptr)
                {
                    return;
                }
                // The differences stay unrounded on the x87 stack here.
                double const dx = (double)(slot.position.x) - sphere->center.x;
                double const dy = (double)(slot.position.y) - sphere->center.y;
                double const dz = (double)(slot.position.z) - sphere->center.z;
                double const reach = (double)(slot.radius) + sphere->radius;
                double const distSq = (dz * dz + dx * dx) + dy * dy;
                if (reach * reach > distSq)
                {
                    AppendResult(result, slot.object);
                }
            }
            return;
        }
        double const s = (((double)(sphere->center.z) * node->m_Plane.m_Normal.z +
                           (double)(sphere->center.y) * node->m_Plane.m_Normal.y) +
                          (double)(node->m_Plane.m_Normal.x) * sphere->center.x) - node->m_Plane.m_Distance;
        if (s > sphere->radius)
        {
            QuerySphereNode(node->m_Children[1], sphere, result);
        }
        else if (s < -(double)(sphere->radius))
        {
            QuerySphereNode(node->m_Children[2], sphere, result);
        }
        else
        {
            QuerySphereNode(node->m_Children[1], sphere, result);
            QuerySphereNode(node->m_Children[2], sphere, result);
        }
        node = node->m_Children[0];
    }
}

int CBspPartition::QueryRay(SpatialRay const* ray, SpatialQueryResult* result)
{
    g_SpatialQueryStatB = 0;
    g_SpatialQueryStatA = 0;
    SpatialNode* const node = m_Root;
    if (node == nullptr)
    {
        return (int)result->count;
    }

    if (!node->IsSplit())
    {
        for (int index = 0; index < 8; ++index)
        {
            SpatialEntry const& slot = node->m_Slots[index];
            if (slot.object == nullptr)
            {
                break;
            }
            Vector const delta = Subtract(slot.position, ray->origin);
            if (RayHitsEntry(ray, slot, delta, Length(delta)))
            {
                AppendResult(result, slot.object);
            }
        }
        return (int)result->count;
    }

    if (node->m_Children[0] != nullptr)
    {
        QueryRayNode(node->m_Children[0], ray, result);
    }
    Vector hit;
    int side = 0;
    if (!IntersectRayPlane(ray, &node->m_Plane, &hit, &side))
    {
        if (node->m_Children[side] != nullptr)
        {
            QueryRayNode(node->m_Children[side], ray, result);
        }
        return (int)result->count;
    }

    int const other = side ^ 3;
    if (node->m_Children[side] != nullptr)
    {
        // The near side up to the hit point.
        SpatialRay nearObject;
        nearObject.origin = ray->origin;
        nearObject.direction = ray->direction;
        Vector const toHit = Subtract(hit, ray->origin);
        nearObject.length = (float)(std::sqrt(((double)(toHit.z) * toHit.z +
                                                    (double)(toHit.x) * toHit.x) +
                                                   (double)(toHit.y) * toHit.y));
        QueryRayNode(node->m_Children[side], &nearObject, result);
    }
    if (node->m_Children[other] == nullptr)
        return (int)result->count;

    // The far side from the hit point, with the full length again.
    SpatialRay farObject;
    farObject.origin = hit;
    farObject.direction = ray->direction;
    farObject.length = ray->length;
    QueryRayNode(node->m_Children[other], &farObject, result);
    return (int)result->count;
}

void CBspPartition::QueryRayNode(SpatialNode* node, SpatialRay const* ray, SpatialQueryResult* result)
{
    while (node != nullptr)
    {
        if (!node->IsSplit())
        {
            for (int index = 0; index < 8; ++index)
            {
                SpatialEntry const& slot = node->m_Slots[index];
                if (slot.object == nullptr)
                {
                    return;
                }
                Vector const delta = Subtract(slot.position, ray->origin);
                double const dist = std::sqrt(((double)delta.y * delta.y + (double)delta.z * delta.z) +
                                              (double)delta.x * delta.x);
                if (RayHitsEntry(ray, slot, delta, dist))
                {
                    AppendResult(result, slot.object);
                }
            }
            return;
        }

        if (node->m_Children[0] != nullptr)
        {
            QueryRayNode(node->m_Children[0], ray, result);
        }
        double const s = Dot(ray->origin, node->m_Plane.m_Normal) - node->m_Plane.m_Distance;
        double const dn = ((double)(ray->direction.z) * node->m_Plane.m_Normal.z +
                           (double)(ray->direction.y) * node->m_Plane.m_Normal.y) +
                          (double)(ray->direction.x) * node->m_Plane.m_Normal.x;
        int side;
        double num;
        double den;
        if (s > 0.0)
        {
            side = 1;
            num = s;
            den = -dn;
        }
        else
        {
            side = 2;
            num = -s;
            den = dn;
        }
        bool crosses = false;
        float t = 0.0f;
        if (!(den < 0.001))
        {
            t = (float)(num / den);
            crosses = !(t < 0.0f) && !(t > ray->length);
        }
        if (!crosses)
        {
            node = node->m_Children[side];
            continue;
        }

        Vector const hit = AddVectors(ray->origin, Scale(ray->direction, t));
        int const other = side ^ 3;
        SpatialNode* const nearChild = node->m_Children[side];
        if (nearChild != nullptr)
        {
            // Unrounded differences on the x87 stack; only the length is stored.
            double const dx = (double)(hit.x) - ray->origin.x;
            double const dy = (double)(hit.y) - ray->origin.y;
            double const dz = (double)(hit.z) - ray->origin.z;
            SpatialRay nearObject;
            nearObject.origin = ray->origin;
            nearObject.direction = ray->direction;
            nearObject.length = (float)(std::sqrt((dz * dz + dx * dx) + dy * dy));
            QueryRayNode(nearChild, &nearObject, result);
        }
        SpatialNode* const farChild = node->m_Children[other];
        if (farChild == nullptr)
        {
            return;
        }
        SpatialRay farObject;
        farObject.origin = hit;
        farObject.direction = ray->direction;
        farObject.length = ray->length;
        QueryRayNode(farChild, &farObject, result);
        return;
    }
}

void __cdecl FreeSpatial(ISpatialPartition* spatial)
{
    // FUN_06331940
    if (spatial != nullptr)
    {
        delete spatial;
    }
}

ISpatialPartition* __cdecl NewSpatial(char const* type)
{
    // FUN_0632e9f0. "QuadTree" is compared but has no partition behind it: it returns 0 like
    // an unknown name (retail).
    if (CallDacomStricmp(type, "BSP") == 0)
    {
        return new CBspPartition();
    }
    if (CallDacomStricmp(type, "Linear") == 0)
    {
        return new CLinearPartition();
    }
    CallDacomStricmp(type, "QuadTree");
    return nullptr;
}
