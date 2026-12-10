// CFXEffectObject, a running effect (IFxEffect): the node tree instantiated from an effect
// archetype, with its age, time and LOD inputs, and the node-class mask that selects emitters,
// fields or appearances for queries.
//
// Retail: alchemy.dll, Src\Alchemy\FxEffect.cpp.

#pragma once

#include "AlchemyInternal.h"

namespace AlchemyImpl
{
    // The node-class mask IFxEffect::IsFinished / DestroyNodes take (CFXEffectObject::
    // WalkNodesFlagged, DispatchFlagsToAlchemy): which of IGenericFx::GetIsEmitter /
    // GetIsField / GetIsAppearance a node must answer.
    enum FXNodeClass : unsigned long
    {
        FX_NODE_CLASS_EMITTER = 0x1,
        FX_NODE_CLASS_FIELD = 0x2,
        FX_NODE_CLASS_APPEARANCE = 0x4,
        FX_NODE_CLASS_ALL = FX_NODE_CLASS_EMITTER | FX_NODE_CLASS_FIELD | FX_NODE_CLASS_APPEARANCE
    };

    class CFXEffectObject final : public IFxEffect
    {
    public:
        CFXEffectObject()
            : m_RefCount(1), m_Archetype(nullptr), m_TransformExtra(nullptr), m_Nodes(nullptr),
              m_NodeCount(0), m_NodeCapacity(0), m_RootNodeCount(0)
        {
        }

        ~CFXEffectObject() noexcept(false);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        // When m_TransformExtra is set, only that node's SetNodeTransform runs and its result
        // is returned. Otherwise every root node that is not dead gets SetNodeTransform(a, b),
        // each failure FDUMPs "Failed to set node transform. Continuing.", and the result is
        // GR_OK. This never writes m_TransformExtra. a is the node transform slot index
        // (0 composed, 1 raw), b the 12-float source; ScriptPsys Tick passes (1, Xform).
        Genresult DACOM_API SetTransform(unsigned long a, const Transform* b) override;
        // m_TransformExtra's node GetNodeTransform(a, b) when set, else the first list
        // node's; no count or null test.
        Genresult DACOM_API GetTransform(unsigned long a, Transform** b) override;
        Genresult DACOM_API SetAge(float age) override;
        Genresult DACOM_API SetOuterTime(float outerTime) override;
        Genresult DACOM_API ComposeTransforms(void* arg) override;
        Genresult DACOM_API Update(void* arg) override;
        Genresult DACOM_API Draw(void* arg) override;
        // Finds the record with ID == id and sets *out to its node; a miss returns
        // GR_GENERIC.
        Genresult DACOM_API FindNodeByID(void* idRaw, void** out) override;
        // An empty list returns 1. Otherwise a per-node class query (GetIsEmitter /
        // GetIsField / GetIsAppearance), returning 0 on flags == 7 or on any query's out
        // flag. See WalkNodesFlagged.
        Genresult DACOM_API IsFinished(void* arg) override;
        // Per-node {Id,Node} enumeration callback. See WalkNodesEnumerate.
        Genresult DACOM_API EnumerateNodes(void* a, void* b) override;
        // Destroy/free effect nodes by bitmask (1=emitters, 2=fields,
        // 4=appearances, 7=all).
        Genresult DACOM_API DestroyNodes(void* arg) override;
        // SetNodeLODInput on every node. See WalkNodes.
        Genresult DACOM_API SetLODInput(float lodInput) override;
        // Combined bounding-sphere merge over the nodes' GetBoundingSphere spheres (Ritter
        // two-sphere merge). See MergeNodeBoundsSphere.
        Genresult DACOM_API GetBoundingSphere(void* arg) override;
        Genresult DACOM_API GetBoundComponent(void** out) override;
        // The original releases the archetype and deletes the object when the flag's bit 0
        // is set; here it only unbinds, and the lifetime stays with Release (factory fail
        // path).
        Genresult DACOM_API DestructorSlot() override;

        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

        void BindArchetype(IFxEffectArchetype* archetype);
        void Unbind();

    private:
        // WalkNodes: an empty list returns GR_OK, else every node's method gets the value
        // (SetNodeAge, SetNodeOuterTime or SetNodeLODInput). WalkNodesAlchemy: every root
        // node that is not dead goes to the IAlchemy method with arg (ComposeNodeTransforms,
        // UpdateNodes or DrawNodes); none of these walks also calls SetNodeAge.
        Genresult WalkNodes(Genresult (DACOM_API IGenericFx::*method)(float), float value);
        Genresult WalkNodesAlchemy(Genresult (DACOM_API IAlchemy::*method)(void*, IDAComponent*),
                                   void* arg);

        // Empty list → 1. Else per node (skipping m_TransformExtra's node, then any dead
        // node): flags == 7 aborts (return 0) immediately; else each set bit in {1,2,4}
        // calls GetIsEmitter / GetIsField / GetIsAppearance and aborts (return 0) if the
        // callee sets the out flag. Falling through the whole list returns 1.
        Genresult WalkNodesFlagged(unsigned long flags);

        // flags != 7: the same GetIsEmitter / GetIsField / GetIsAppearance shape as
        // WalkNodesFlagged but never aborts; a set out flag submits the node to
        // IAlchemy::SubmitNode. flags == 7 submits the live root prefix, then destroys all
        // node records and sets the count to 0 without freeing the capacity.
        Genresult DispatchFlagsToAlchemy(unsigned long flags);

        // For each node build a {Id, Node} pair and invoke the
        // caller-supplied callback(&pair, context) until it returns
        // nonzero or the list is exhausted. Always returns GR_OK.
        Genresult WalkNodesEnumerate(void* callback, void* context);

        // Merge the captured node range's float[4] spheres.
        // Distance uses the fast inverse square root and one Newton refinement. The float
        // stores, strict containment tests and unordered epsilon branch
        // are retained; no contributing sphere returns GR_GENERIC.
        Genresult MergeNodeBoundsSphere(void* arg);

        // Recursive max-duration walk over a sibling chain.
        // Per sibling: read its own duration (GetSubtreeDuration), recurse into its first
        // child for the subtree below it, and continue to the next sibling. Returns the max
        // duration seen anywhere in the chain/subtree.
        float ComputeMaxSubtreeDuration(IDAComponent* firstSibling);

        // The per-node class query of IsFinished and DestroyNodes: calls the query with the
        // out flag zeroed first and returns whatever the callee set. The call's own
        // Genresult is ignored, as in the original.
        static unsigned char CallNodeFlagSlot(
            IDAComponent* node, Genresult (DACOM_API IGenericFx::*query)(unsigned char*));

        // The enumeration record built per node for EnumerateNodes' callback.
        struct NodeIDPair
        {
            unsigned long ID;
            IDAComponent* Node;
        };

        void InsertNodeRecords(unsigned long insertIndex, unsigned long insertCount,
                               const FXEffectNodeRec& record);
        FXEffectNodeRec* InsertSingleNodeRecord(unsigned long insertIndex,
                                                const FXEffectNodeRec& record);
        FXEffectNodeRec* NodeRecordsEnd() const;
        Genresult InstantiateNodesFromArchetype(IFxEffectArchetype* initialArchetype,
                                               const FXEffectCreateDesc* desc);
        IDAComponent* FindNodeByID(unsigned long id) const;

        // Root parent comes from the descriptor; the captured end is
        // reused after the association phase for the duration walk. The archetype names the
        // effect in the log line of a node whose parent the effect does not have.
        FXEffectNodeRec* AttachAlchemyTree(const FXEffectCreateDesc* desc,
                                           IFxEffectArchetype* archetype);

        // rec8.a / rec8.b are node ids. a as IFxEmitter -> b as IFxAppearance, then the
        // emitter's AssociateAppearance(appearance), releasing both temporary interfaces.
        // Else a as IFxAppearance -> b as IFxField, then the appearance's
        // AssociateField(field), releasing both. Else FDUMP "Unknown associate
        // combination". The pairs are not kept: the destructor releases only m_Archetype
        // and the node list.
        void BindRec8Associates(IFxEffectArchetype* initialArchetype);

        void ClearNodes();
        void DestroyNodeRecords();

        unsigned long m_RefCount;
        IFxEffectArchetype* m_Archetype;
        FXEffectNodeRec* m_TransformExtra;
        FXEffectNodeRec* m_Nodes;
        unsigned long m_NodeCount;
        unsigned long m_NodeCapacity;
        long m_RootNodeCount;
    };

} // namespace AlchemyImpl
