// The method bodies of CFXEffectObject: node transforms, update and draw, node lookup and
// enumeration, destroying nodes, the finished test, and binding to the archetype. Declared in
// FXEffectObject.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#include "FXEffectObject.h"

#include "Shared.h"
#include "Port/BitCast.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <set>
#include <string>

namespace AlchemyImpl
{
    // The parent index of a root node in the effect's node records.
    constexpr unsigned long NODE_PARENT_ROOT = 0x8000;

    // The node-name hash of the folder record whose node becomes the effect's transform node
    // (m_TransformExtra); the name behind it is not known.
    constexpr unsigned long TRANSFORM_FOLDER_NAME_HASH = 0xEE223B51;

    // The source path every FDUMP report of this file names.
    static const char g_FxEffectSource[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxEffect.cpp";

    // Every instance of an effect meets the same faults of its archetype; each is reported
    // once per effect and node ids.
    static bool IsFirstReport(IFxEffectArchetype* archetype, unsigned long firstID,
                              unsigned long secondID)
    {
        static std::set<std::string> s_Reported;
        char key[ALE_NAME_MAX + 24];
        std::snprintf(key, sizeof(key), "%s/%08lx/%08lx", archetype->GetName(), firstID, secondID);
        return s_Reported.insert(key).second;
    }

    // Reports one of the effect's node pairs (emitter to appearance, appearance to field)
    // that cannot be bound.
    static void ReportBadNodePair(IFxEffectArchetype* archetype, const ALERec8& pair,
                                  const char* problem)
    {
        if (!IsFirstReport(archetype, pair.a, pair.b))
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Effect %s pairs node 0x%08lx with node 0x%08lx, %s; the "
                "pair is left out\n",
                g_FxEffectSource, __LINE__, archetype->GetName(), pair.a, pair.b, problem);
    }

    // Every node this object holds is an IGenericFx; the original calls their methods
    // straight off the stored pointer with no QueryInterface, so this is a cast.
    static IGenericFx* AsFX(IDAComponent* node)
    {
        return static_cast<IGenericFx*>(node);
    }

    struct FXTemporaryInterface
    {
        FXTemporaryInterface() : Value(nullptr) {}
        ~FXTemporaryInterface() noexcept(false) { Reset(); }

        void Reset()
        {
            if (Value != nullptr)
            {
                Value->Release();
                Value = nullptr;
            }
        }

        IDAComponent* Value;
    };

    // Helpers local to this file.
    namespace
    {
        unsigned long EffectRecordDistance(const FXEffectNodeRec* first,
                                           const FXEffectNodeRec* last)
        {
            return first == last ? 0 : (unsigned long)(last - first);
        }

        FXEffectNodeRec* CopyEffectRecords(const FXEffectNodeRec* first,
                                           const FXEffectNodeRec* last,
                                           FXEffectNodeRec* destination)
        {
            while (first != last)
            {
                new (destination) FXEffectNodeRec(*first);
                ++first;
                ++destination;
            }
            return destination;
        }

        void ConstructEffectRecords(FXEffectNodeRec* destination, unsigned long count,
                                    const FXEffectNodeRec& record)
        {
            while (count != 0)
            {
                new (destination) FXEffectNodeRec(record);
                ++destination;
                --count;
            }
        }

        void AssignEffectRecords(FXEffectNodeRec* first, FXEffectNodeRec* last,
                                 const FXEffectNodeRec& record)
        {
            while (first != last)
            {
                *first = record;
                ++first;
            }
        }

        void CopyEffectRecordsBackward(const FXEffectNodeRec* first,
                                        const FXEffectNodeRec* last,
                                        FXEffectNodeRec* destinationEnd)
        {
            while (first != last)
            {
                --last;
                --destinationEnd;
                *destinationEnd = *last;
            }
        }

        void DestroyEffectRecords(FXEffectNodeRec* first, FXEffectNodeRec* last)
        {
            while (first != last)
            {
                first->~FXEffectNodeRec();
                ++first;
            }
        }
    } // namespace

    CFXEffectObject::~CFXEffectObject() noexcept(false)
    {
        struct NodeStorageOwner
        {
            CFXEffectObject* Owner;

            ~NodeStorageOwner() noexcept(false)
            {
                FXEffectNodeRec* record = Owner->m_Nodes;
                FXEffectNodeRec* const end = Owner->m_NodeCount == 0 ?
                    Owner->m_Nodes : Owner->m_Nodes + Owner->m_NodeCount;
                DestroyEffectRecords(record, end);
                ::operator delete(Owner->m_Nodes);
                Owner->m_Nodes = nullptr;
                Owner->m_NodeCount = 0;
                Owner->m_NodeCapacity = 0;
            }
        } storage{this};

        if (m_Archetype != nullptr)
        {
            m_Archetype->Release();
            m_Archetype = nullptr;
        }
    }

    Genresult DACOM_API CFXEffectObject::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, Iids::g_FXEffect) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IFxEffect*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x06222810
    unsigned long DACOM_API CFXEffectObject::Release()
    {
        // The decrement saturates at 0.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        // The original sets the count back to 1 before the deleting destructor, so a
        // reentrant Release does not reach 0 again.
        this->~CFXEffectObject();
        ::operator delete(this);
        return 0;
    }

    // Retail: 0x0621f610
    Genresult DACOM_API CFXEffectObject::SetTransform(unsigned long a, const Transform* b)
    {
        // See the header. Initialize sets m_TransformExtra as an alias to the
        // override-folder record. On a node, SetNodeTransform's a is the slot index
        // (0 composed, 1 raw, else -2) and b the 12-float source. Callers:
        // ScriptPsys.cpp (1, Xform), ParticleEffect.cpp (0, &World).

        // The override node takes the call alone, with no null test on the node.
        const unsigned long slotIndex = a;
        const Transform* const source = b;
        if (m_TransformExtra != nullptr)
        {
            IDAComponent* const node = m_TransformExtra->Node;
            return AsFX(node)->SetNodeTransform(slotIndex, source);
        }

        // Every root-prefix record (m_RootNodeCount), no null test on the node. Only the low
        // byte of IsNodeDead is tested, as in the original.
        FXEffectNodeRec* record = m_Nodes;
        for (long index = 0; index < m_RootNodeCount; ++index, ++record)
        {
            IGenericFx* const fx = AsFX(record->Node);
            if ((unsigned char)fx->IsNodeDead() != 0)
                continue;
            if (fx->SetNodeTransform(slotIndex, source) == GR_OK)
                continue;
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_FxEffectSource,
                  0x19e, "Failed to set node transform. Continuing.");
        }
        return GR_OK;
    }

    // Retail: 0x0621f6a0
    Genresult DACOM_API CFXEffectObject::GetTransform(unsigned long a, Transform** b)
    {
        // m_TransformExtra takes priority over the node list, no null test. a = slot index,
        // b = the out pointer.
        const unsigned long slotIndex = a;
        Transform** const outSlot = b;
        if (m_TransformExtra != nullptr)
        {
            IDAComponent* const node = m_TransformExtra->Node;
            return AsFX(node)->GetNodeTransform(slotIndex, outSlot);
        }
        // Otherwise the first record's node takes it, with neither a count nor a null test.
        return AsFX(m_Nodes[0].Node)->GetNodeTransform(slotIndex, outSlot);
    }

    // Retail: 0x0621f6d0
    Genresult DACOM_API CFXEffectObject::ComposeTransforms(void* arg)
    {
        // The ComposeNodeTransforms walk only (no SetNodeAge call).
        return WalkNodesAlchemy(&IAlchemy::ComposeNodeTransforms, arg);
    }

    // Retail: 0x0621f730
    Genresult DACOM_API CFXEffectObject::Update(void* arg)
    {
        // The UpdateNodes walk only.
        return WalkNodesAlchemy(&IAlchemy::UpdateNodes, arg);
    }

    // Retail: 0x0621f790
    Genresult DACOM_API CFXEffectObject::Draw(void* arg)
    {
        // The DrawNodes walk only.
        return WalkNodesAlchemy(&IAlchemy::DrawNodes, arg);
    }

    // Retail: 0x0621fa40
    Genresult DACOM_API CFXEffectObject::FindNodeByID(void* idRaw, void** out)
    {
        const unsigned long id =
            (unsigned long)reinterpret_cast<unsigned int>(idRaw);
        for (unsigned long index = 0; index < m_NodeCount; ++index)
        {
            if (m_Nodes[index].ID != id)
                continue;
            *out = m_Nodes[index].Node;
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // Retail: 0x0621fa80
    Genresult DACOM_API CFXEffectObject::IsFinished(void* arg)
    {
        return WalkNodesFlagged((unsigned long)reinterpret_cast<unsigned int>(arg));
    }

    // Retail: 0x0621fb50
    Genresult DACOM_API CFXEffectObject::EnumerateNodes(void* a, void* b)
    {
        return WalkNodesEnumerate(a, b);
    }

    // Retail: 0x0621fba0
    Genresult DACOM_API CFXEffectObject::DestroyNodes(void* arg)
    {
        return DispatchFlagsToAlchemy((unsigned long)reinterpret_cast<unsigned int>(arg));
    }

    // Retail: 0x0621f880
    Genresult DACOM_API CFXEffectObject::GetBoundingSphere(void* arg)
    {
        return MergeNodeBoundsSphere(arg);
    }

    // Retail: 0x0621fd00
    Genresult DACOM_API CFXEffectObject::GetBoundComponent(void** out)
    {
        // AddRef with no null test.
        IFxEffectArchetype* const bound = m_Archetype;
        *out = bound;
        bound->AddRef();
        return GR_OK;
    }

    // Retail: 0x06220d70
    Genresult DACOM_API CFXEffectObject::DestructorSlot()
    {
        Unbind();
        return GR_OK;
    }

    // Retail: 0x0621eed0
    Genresult DACOM_API CFXEffectObject::Initialize(ComponentDesc* desc)
    {
        // Reads desc->Archetype unconditionally (no size or null test); CreateEffect
        // passes {8, "FxEffect", archetype, rootParent}.
        FXEffectCreateDesc* extended = static_cast<FXEffectCreateDesc*>(desc);
        IFxEffectArchetype* const initialArchetype = extended->Archetype;
        BindArchetype(initialArchetype);
        return InstantiateNodesFromArchetype(initialArchetype, extended);
    }

    void CFXEffectObject::BindArchetype(IFxEffectArchetype* archetype)
    {
        // Initialize's inline rebind: if the archetype changes, release the old, store and
        // AddRef the new.
        if (m_Archetype == archetype)
            return;
        if (m_Archetype != nullptr)
            m_Archetype->Release();
        m_Archetype = archetype;
        if (m_Archetype != nullptr)
            m_Archetype->AddRef();
    }

    void CFXEffectObject::Unbind()
    {
        ClearNodes();
        if (m_Archetype != nullptr)
        {
            m_Archetype->Release();
            m_Archetype = nullptr;
        }
    }

    Genresult CFXEffectObject::WalkNodesAlchemy(
        Genresult (DACOM_API IAlchemy::*method)(void*, IDAComponent*), void* arg)
    {
        Genresult result = GR_OK;
        FXEffectNodeRec* record = m_Nodes;
        for (long index = 0; index < m_RootNodeCount; ++index, ++record)
        {
            IDAComponent* node = record->Node;
            if ((unsigned char)AsFX(node)->IsNodeDead() != 0)
                continue;
            result = (g_EffectAlchemy->*method)(arg, node);
        }
        return result;
    }

    unsigned char CFXEffectObject::CallNodeFlagSlot(
        IDAComponent* node, Genresult (DACOM_API IGenericFx::*query)(unsigned char*))
    {
        unsigned char outFlag = 0;
        (AsFX(node)->*query)(&outFlag);
        return outFlag;
    }

    Genresult CFXEffectObject::WalkNodesFlagged(unsigned long flags)
    {
        const unsigned long count = m_NodeCount;
        FXEffectNodeRec* record = m_Nodes;
        for (unsigned long index = 0; index < count; ++index, ++record)
        {
            if (m_TransformExtra != nullptr &&
                record->Node == m_TransformExtra->Node)
                continue;
            if ((unsigned char)AsFX(record->Node)->IsNodeDead() != 0)
                continue;

            if (flags == FX_NODE_CLASS_ALL)
                return 0;
            if ((flags & FX_NODE_CLASS_EMITTER) != 0 && CallNodeFlagSlot(record->Node, &IGenericFx::GetIsEmitter) != 0)
                return 0;
            if ((flags & FX_NODE_CLASS_FIELD) != 0 && CallNodeFlagSlot(record->Node, &IGenericFx::GetIsField) != 0)
                return 0;
            if ((flags & FX_NODE_CLASS_APPEARANCE) != 0 && CallNodeFlagSlot(record->Node, &IGenericFx::GetIsAppearance) != 0)
                return 0;
        }
        return 1;
    }

    Genresult CFXEffectObject::DispatchFlagsToAlchemy(unsigned long flags)
    {
        FXEffectNodeRec* record = m_Nodes;
        if (flags == FX_NODE_CLASS_ALL)
        {
            const unsigned long count = m_NodeCount;
            for (long index = 0; index < m_RootNodeCount &&
                                  (unsigned long)index < count; ++index, ++record)
            {
                IDAComponent* node = record->Node;
                if ((unsigned char)AsFX(node)->IsNodeDead() == 0)
                    g_EffectAlchemy->SubmitNode(node);
            }
            DestroyNodeRecords();
            return GR_OK;
        }
        if (m_NodeCount == 0)
            return GR_OK;
        // The original submits a node once per matching class test; a node has one class
        // tag, so here it is submitted once.
        do
        {
            IDAComponent* node = record->Node;
            if ((unsigned char)AsFX(node)->IsNodeDead() == 0)
            {
                if (((flags & FX_NODE_CLASS_EMITTER) != 0 &&
                     CallNodeFlagSlot(record->Node, &IGenericFx::GetIsEmitter) != 0) ||
                    ((flags & FX_NODE_CLASS_FIELD) != 0 &&
                     CallNodeFlagSlot(record->Node, &IGenericFx::GetIsField) != 0) ||
                    ((flags & FX_NODE_CLASS_APPEARANCE) != 0 &&
                     CallNodeFlagSlot(record->Node, &IGenericFx::GetIsAppearance) != 0))
                    g_EffectAlchemy->SubmitNode(node);
            }
            ++record;
        } while (record != m_Nodes + m_NodeCount);
        return GR_OK;
    }

    Genresult CFXEffectObject::WalkNodesEnumerate(void* callback, void* context)
    {
        using FnEnumFn = unsigned long(__cdecl*)(const NodeIDPair*, void*);
        FnEnumFn fnEnumFn = reinterpret_cast<FnEnumFn>(callback);
        const unsigned long count = m_NodeCount;
        FXEffectNodeRec* record = m_Nodes;
        for (unsigned long index = 0; index < count; ++index, ++record)
        {
            NodeIDPair pair;
            pair.ID = record->ID;
            pair.Node = record->Node;
            if (fnEnumFn(&pair, context) != 0)
                break;
        }
        return GR_OK;
    }

    Genresult CFXEffectObject::MergeNodeBoundsSphere(void* arg)
    {
        float* sphere = static_cast<float*>(arg);
        unsigned long sphereCount = 0;
        FXEffectNodeRec* record = m_Nodes;
        FXEffectNodeRec* const end = m_NodeCount == 0 ? m_Nodes : m_Nodes + m_NodeCount;
        for (; record != end; ++record)
        {
            IGenericFx* fx = AsFX(record->Node);
            if (sphereCount == 0)
            {
                if (fx->GetBoundingSphere(sphere) == GR_OK)
                    sphereCount = 1;
                continue;
            }

            float nodeSphere[4];
            if (fx->GetBoundingSphere(nodeSphere) != GR_OK)
                continue;
            ++sphereCount;

            // Volatile float stores keep the original's float rounding points.
            const volatile float dx = (float)((double)nodeSphere[0] - sphere[0]);
            const volatile float dy = (float)((double)nodeSphere[1] - sphere[1]);
            const double dzWide = (double)nodeSphere[2] - sphere[2];
            const volatile float dz = (float)dzWide;
            const double dot = (dzWide * dz + (double)dy * dy) + (double)dx * dx;
            const volatile float dotStored = (float)dot;
            const float dotForBits = dotStored;
            const std::uint32_t dotBits = BitCast<std::uint32_t>(dotForBits);
            const std::uint32_t seedBits = 0x5f3759df - (std::uint32_t)((std::int32_t)dotBits >> 1);
            const float seed = BitCast<float>(seedBits);
            const double seedSquared = (double)seed * seed;
            const double correction = 1.5 - (seedSquared * dot) * 0.5;
            const volatile float distance = (float)((correction * seed) * dot);

            if ((double)distance + sphere[3] < nodeSphere[3])
            {
                sphere[0] = nodeSphere[0];
                sphere[1] = nodeSphere[1];
                sphere[2] = nodeSphere[2];
                sphere[3] = nodeSphere[3];
            }
            else if (!((double)nodeSphere[3] + distance < sphere[3]))
            {
                const double newRadius = (((double)nodeSphere[3] + sphere[3]) + distance) * 0.5;
                // An ordered <= epsilon skips; unordered continues.
                if (!((double)distance <= 1e-6))
                {
                    const double reciprocal = 1.0 / distance;
                    const double normalX = (double)dx * reciprocal;
                    const volatile float normalY = (float)(reciprocal * dy);
                    const volatile float normalZ = (float)((double)dz * reciprocal);
                    const double offset = newRadius - sphere[3];
                    const volatile float offsetStored = (float)offset;
                    const double shiftX = offset * normalX;
                    const double shiftY = (double)normalY * offsetStored;
                    const volatile float shiftZ = (float)((double)normalZ * offsetStored);
                    sphere[0] = (float)(shiftX + sphere[0]);
                    sphere[1] = (float)(shiftY + sphere[1]);
                    sphere[2] = (float)((double)shiftZ + sphere[2]);
                }
                sphere[3] = (float)newRadius;
            }
        }
        return sphereCount != 0 ? GR_OK : GR_GENERIC;
    }

    // Retail: 0x0621ee50
    float CFXEffectObject::ComputeMaxSubtreeDuration(IDAComponent* firstSibling)
    {
        float maxDuration = 0.0f;
        for (IDAComponent* sibling = firstSibling; sibling != nullptr;)
        {
            IGenericFx* fx = AsFX(sibling);

            float ownDuration = 0.0f;
            fx->GetSubtreeDuration(&ownDuration);
            if (ownDuration > maxDuration)
                maxDuration = ownDuration;

            IDAComponent* child = fx->GetFirstChild();
            if (child != nullptr)
            {
                // The original evaluates the child subtree a second time to take its value;
                // the walk only reads stored durations and links, so here the first result
                // is kept.
                const float subtreeMax = ComputeMaxSubtreeDuration(child);
                if (!(subtreeMax < maxDuration))
                    maxDuration = subtreeMax;
            }

            sibling = fx->GetNextSibling();
        }
        return maxDuration;
    }

    FXEffectNodeRec* CFXEffectObject::NodeRecordsEnd() const
    {
        return m_NodeCount == 0 ? m_Nodes : m_Nodes + m_NodeCount;
    }

    // Copy ranges keep captured cursors; container endpoints are reloaded only
    // where the original reloads them after reference callbacks.
    // Retail: 0x06220ef0
    void CFXEffectObject::InsertNodeRecords(unsigned long insertIndex,
                                           unsigned long insertCount,
                                           const FXEffectNodeRec& record)
    {
        FXEffectNodeRec* const position = insertIndex == 0 ? m_Nodes : m_Nodes + insertIndex;
        FXEffectNodeRec* const entryEnd = NodeRecordsEnd();
        if (m_NodeCapacity - m_NodeCount < insertCount)
        {
            const unsigned long growth = m_NodeCount > insertCount ? m_NodeCount : insertCount;
            const unsigned long capacity = m_NodeCount + growth;
            const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
            FXEffectNodeRec* next = static_cast<FXEffectNodeRec*>(
                ::operator new(sizeof(FXEffectNodeRec) * allocationCount));
            FXEffectNodeRec* const newPosition = CopyEffectRecords(m_Nodes, position, next);
            ConstructEffectRecords(newPosition, insertCount, record);
            CopyEffectRecords(position, NodeRecordsEnd(), newPosition + insertCount);
            DestroyEffectRecords(m_Nodes, NodeRecordsEnd());
            ::operator delete(m_Nodes);
            m_NodeCapacity = capacity;
            const unsigned long currentCount = m_Nodes != nullptr ? m_NodeCount : 0;
            m_Nodes = next;
            m_NodeCount = currentCount + insertCount;
            return;
        }

        if (EffectRecordDistance(position, entryEnd) < insertCount)
        {
            CopyEffectRecords(position, entryEnd, position + insertCount);
            FXEffectNodeRec* const constructAt = NodeRecordsEnd();
            ConstructEffectRecords(constructAt,
                insertCount - EffectRecordDistance(position, constructAt), record);
            AssignEffectRecords(position, NodeRecordsEnd(), record);
        }
        else if (insertCount != 0)
        {
            CopyEffectRecords(entryEnd - insertCount, entryEnd, entryEnd);
            FXEffectNodeRec* const shiftEnd = NodeRecordsEnd();
            CopyEffectRecordsBackward(position, shiftEnd - insertCount, shiftEnd);
            AssignEffectRecords(position, position + insertCount, record);
        }
        m_NodeCount += insertCount;
    }

    // Single-element overload, including its own returned position.
    // Retail: 0x06220ac0
    FXEffectNodeRec* CFXEffectObject::InsertSingleNodeRecord(unsigned long insertIndex,
                                                            const FXEffectNodeRec& record)
    {
        FXEffectNodeRec* const position = insertIndex == 0 ? m_Nodes : m_Nodes + insertIndex;
        FXEffectNodeRec* const entryEnd = NodeRecordsEnd();
        if (m_NodeCapacity - m_NodeCount < 1)
        {
            const unsigned long growth = m_NodeCount > 1 ? m_NodeCount : 1;
            const unsigned long capacity = m_NodeCount + growth;
            const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
            FXEffectNodeRec* next = static_cast<FXEffectNodeRec*>(
                ::operator new(sizeof(FXEffectNodeRec) * allocationCount));
            FXEffectNodeRec* const newPosition = CopyEffectRecords(m_Nodes, position, next);
            new (newPosition) FXEffectNodeRec(record);
            CopyEffectRecords(position, NodeRecordsEnd(), newPosition + 1);
            DestroyEffectRecords(m_Nodes, NodeRecordsEnd());
            ::operator delete(m_Nodes);
            m_NodeCapacity = capacity;
            const unsigned long currentCount = m_Nodes != nullptr ? m_NodeCount : 0;
            m_Nodes = next;
            m_NodeCount = currentCount + 1;
            return insertIndex == 0 ? next : next + insertIndex;
        }
        if (EffectRecordDistance(position, entryEnd) < 1)
        {
            CopyEffectRecords(position, entryEnd, entryEnd);
            FXEffectNodeRec* const constructAt = NodeRecordsEnd();
            ConstructEffectRecords(constructAt,
                1 - EffectRecordDistance(position, constructAt), record);
            AssignEffectRecords(position, NodeRecordsEnd(), record);
        }
        else
        {
            CopyEffectRecords(entryEnd - 1, entryEnd, entryEnd);
            FXEffectNodeRec* const shiftEnd = NodeRecordsEnd();
            CopyEffectRecordsBackward(position, shiftEnd - 1, shiftEnd);
            AssignEffectRecords(position, position + 1, record);
        }
        FXEffectNodeRec* const resultBase = m_Nodes;
        ++m_NodeCount;
        return insertIndex == 0 ? resultBase : resultBase + insertIndex;
    }

    Genresult CFXEffectObject::InstantiateNodesFromArchetype(
        IFxEffectArchetype* initialArchetype, const FXEffectCreateDesc* desc)
    {
        const unsigned long recCount = initialArchetype->GetRec16Count();
        DestroyNodeRecords();
        if (m_NodeCapacity < recCount)
        {
            const unsigned long allocationCount = (long)recCount < 0 ? 0 : recCount;
            FXEffectNodeRec* next = static_cast<FXEffectNodeRec*>(
                ::operator new(sizeof(FXEffectNodeRec) * allocationCount));
            CopyEffectRecords(m_Nodes, NodeRecordsEnd(), next);
            DestroyEffectRecords(m_Nodes, NodeRecordsEnd());
            ::operator delete(m_Nodes);
            m_NodeCapacity = recCount;
            const unsigned long currentCount = m_Nodes != nullptr ? m_NodeCount : 0;
            m_Nodes = next;
            m_NodeCount = currentCount;
        }
        unsigned long sortedRootCount = 0;
        unsigned long overrideID = NODE_PARENT_ROOT;
        for (long index = 0; index < (long)recCount; ++index)
        {
            ALERec16 rec = {};
            initialArchetype->GetRec16((unsigned long)index, &rec);

            FXTemporaryInterface created;
            IDAComponent*& node = created.Value;
            if (rec.a == 0)
            {
                // rec.b is the node-name hash (HashNameCRC, as LoadNodeLibrary inserts it),
                // not rec.c, the parent tag used later for the list insert.
                const Genresult lookup =
                    g_EffectNodeLibrary->CreateNodeByHash(rec.b, &node);
                if (lookup < 0)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                          g_FxEffectSource,
                          0x113, "couldn't create instace of node\n");
                    return GR_GENERIC;
                }
            }
            else
            {
                ComponentDesc desc = {};
                desc.Size = 8;
                desc.InterfaceName = g_FXNodeFactory;
                if (DACOM_Acquire()->CreateInstance(&desc, reinterpret_cast<void**>(&node)) < 0)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                          g_FxEffectSource,
                          0x11d, "couldn't create instace of folder\n");
                    return GR_GENERIC;
                }
                if (rec.b == TRANSFORM_FOLDER_NAME_HASH)
                    overrideID = rec.d;
            }

            const bool root = rec.c == NODE_PARENT_ROOT;
            unsigned long insertIndex = m_NodeCount;
            if (root)
            {
                insertIndex = 0;
                if (sortedRootCount != 0)
                {
                    const int sortKey = AsFX(node)->GetSortKey();
                    while (insertIndex < sortedRootCount &&
                           AsFX(m_Nodes[insertIndex].Node)->GetSortKey() <= sortKey)
                        ++insertIndex;
                }
            }
            {
                FXEffectNodeRec inserted(node, rec.a, rec.d, rec.c);
                if (root)
                    InsertNodeRecords(insertIndex, 1, inserted);
                else
                    InsertSingleNodeRecord(m_NodeCount, inserted);
            }
            if (root)
                ++sortedRootCount;
        }
        m_TransformExtra = nullptr;
        if (overrideID != NODE_PARENT_ROOT)
        {
            unsigned long index = 0;
            while (index < m_NodeCount && m_Nodes[index].ID != overrideID)
                ++index;
            // A transform folder naming no node of the effect leaves the effect without a
            // transform node.
            if (index < m_NodeCount)
                m_TransformExtra = &m_Nodes[index];
            else if (IsFirstReport(initialArchetype, overrideID, NODE_PARENT_ROOT))
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: Effect %s names node 0x%08lx as its transform node, "
                        "which the effect does not have; the effect has no transform node\n",
                        g_FxEffectSource, __LINE__, initialArchetype->GetName(), overrideID);
        }
        FXEffectNodeRec* const attachedEnd = AttachAlchemyTree(desc, initialArchetype);
        BindRec8Associates(initialArchetype);

        // Every record of kind 1 (Kind = rec.a, the "FxNode" groups) gets the max duration
        // of its subtree (ComputeMaxSubtreeDuration) through SetNodeDuration; a group with
        // no children gets 0. Leaf nodes keep their own 100.0 default.
        FXEffectNodeRec* durationRecord = m_Nodes;
        for (; durationRecord != attachedEnd; ++durationRecord)
        {
            if (durationRecord->Kind != 1)
                continue;
            IDAComponent* child = AsFX(durationRecord->Node)->GetFirstChild();
            const float maxDuration = (child != nullptr) ? ComputeMaxSubtreeDuration(child) : 0.0f;
            AsFX(durationRecord->Node)->SetNodeDuration(maxDuration);
        }

        return GR_OK;
    }

    // Inline in the original's Initialize, which returns the node of the record the loop
    // stops on, so a miss reads past the array. Here a miss answers null, as the public
    // FindNodeByID does with GR_GENERIC; its callers skip the record.
    IDAComponent* CFXEffectObject::FindNodeByID(unsigned long id) const
    {
        const FXEffectNodeRec* const end = NodeRecordsEnd();
        for (const FXEffectNodeRec* record = m_Nodes; record != end; ++record)
        {
            if (record->ID == id)
                return record->Node;
        }
        return nullptr;
    }

    FXEffectNodeRec* CFXEffectObject::AttachAlchemyTree(const FXEffectCreateDesc* desc,
                                                        IFxEffectArchetype* archetype)
    {
        FXEffectNodeRec* const end = NodeRecordsEnd();
        FXEffectNodeRec* record = m_Nodes;
        m_RootNodeCount = 0;
        for (; record != end; ++record)
        {
            IDAComponent* parent = desc->RootParent;
            if (record->Parent != NODE_PARENT_ROOT)
            {
                parent = FindNodeByID(record->Parent);
                // A parent id this effect does not have: the node stays out of the tree.
                if (parent == nullptr)
                {
                    if (IsFirstReport(archetype, record->ID, record->Parent))
                        g_Fdump(FDUMP_ERROR,
                                "%s(%d) : *** ERROR: Effect %s puts node 0x%08lx under node "
                                "0x%08lx, which the effect does not have; the node is left out\n",
                                g_FxEffectSource, __LINE__, archetype->GetName(), record->ID,
                                record->Parent);
                    continue;
                }
            }
            else
            {
                ++m_RootNodeCount;
            }
            g_EffectAlchemy->AttachNode(parent, record->Node);
        }
        return end;
    }

    void CFXEffectObject::BindRec8Associates(IFxEffectArchetype* initialArchetype)
    {
        const unsigned long rec8Count = initialArchetype->GetRec8Count();
        for (long index = 0; index < (long)rec8Count; ++index)
        {
            ALERec8 rec8 = {};
            initialArchetype->GetRec8((unsigned long)index, &rec8);
            IDAComponent* nodeA = FindNodeByID(rec8.a);
            // A pair naming a node this effect does not have is skipped.
            if (nodeA == nullptr)
            {
                ReportBadNodePair(initialArchetype, rec8, "but the effect has no node with the first id");
                continue;
            }
            FXTemporaryInterface emitter;
            FXTemporaryInterface appearance;
            if (nodeA->QueryInterface(Iids::g_FXEmitter,
                                     reinterpret_cast<void**>(&emitter.Value)) >= 0)
            {
                appearance.Reset();
                IDAComponent* nodeB = FindNodeByID(rec8.b);
                if (nodeB == nullptr)
                {
                    ReportBadNodePair(initialArchetype, rec8, "but the effect has no node with the second id");
                    continue;
                }
                // An emitter paired with a node of another kind keeps no appearance. Two nodes
                // of one name share their id, so the lookup can find either of them.
                if (nodeB->QueryInterface(Iids::g_FXAppearance,
                                          reinterpret_cast<void**>(&appearance.Value)) < 0)
                    ReportBadNodePair(initialArchetype, rec8,
                                      "but the second node is no appearance; two nodes may share one name");
                AsFX(emitter.Value)->AssociateAppearance(appearance.Value);
                continue;
            }
            appearance.Reset();
            if (nodeA->QueryInterface(Iids::g_FXAppearance,
                                     reinterpret_cast<void**>(&appearance.Value)) >= 0)
            {
                FXTemporaryInterface field;
                IDAComponent* nodeB = FindNodeByID(rec8.b);
                if (nodeB == nullptr)
                {
                    ReportBadNodePair(initialArchetype, rec8, "but the effect has no node with the second id");
                    continue;
                }
                // Every field an appearance holds is run on each update, so a node of another
                // kind is not stored. Two nodes of one name share their id, so the lookup can
                // find either of them.
                if (nodeB->QueryInterface(Iids::g_FXField, reinterpret_cast<void**>(&field.Value)) < 0)
                {
                    ReportBadNodePair(initialArchetype, rec8,
                                      "but the second node is no field; two nodes may share one name");
                    continue;
                }
                AsFX(appearance.Value)->AssociateField(field.Value);
                continue;
            }

            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  g_FxEffectSource,
                  0x17b, "Unknown associate combination\n");
        }
    }

    void CFXEffectObject::ClearNodes()
    {
        DestroyNodeRecords();
        ::operator delete(m_Nodes);
        m_Nodes = nullptr;
        m_NodeCapacity = 0;
    }

    void CFXEffectObject::DestroyNodeRecords()
    {
        const unsigned long count = m_NodeCount;
        FXEffectNodeRec* record = m_Nodes;
        for (unsigned long index = 0; index < count; ++index, ++record)
        {
            record->~FXEffectNodeRec();
        }
        m_NodeCount = 0;
    }

} // namespace AlchemyImpl
