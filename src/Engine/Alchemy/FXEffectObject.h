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
        FX_NODE_CLASS_APPEARANCE = 0x4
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

        // FUN_0621f610: when m_TransformExtra (this+0x18) is set, only that node's
        // SetTransform (vtable+0x3C) runs and its result is returned. Otherwise every
        // node not disabled (vtable+0x1C) gets SetTransform(unsigned long, const Transform*), each failure FDUMPs
        // "Failed to set node transform. Continuing." (0x100002), and the result is
        // GR_OK. This slot never writes this+0x18. A is the node transform slot index
        // (0 composed, 1 raw -- FUN_062400f0), B the 12-float source; ScriptPsys Tick
        // passes (1, Xform).
        Genresult DACOM_API SetTransform(unsigned long a, const Transform* b) override;
        // LAB_0621f6a0: m_TransformExtra's node IFxNode+0x40 (A, B) when set, else the
        // first list node's; no count or null test.
        Genresult DACOM_API GetTransform(unsigned long a, Transform** b) override;
        Genresult DACOM_API SetAge(float age) override;
        Genresult DACOM_API SetOuterTime(float outerTime) override;
        Genresult DACOM_API ComposeTransforms(void* arg) override;
        Genresult DACOM_API Update(void* arg) override;
        Genresult DACOM_API Draw(void* arg) override;
        // LAB_0621fa40: find list rec+8 == id, *out = rec[0]. Empty → -1.
        Genresult DACOM_API FindNodeByID(void* idRaw, void** out) override;
        // LAB_0621fa80: empty list → AL=1 (kept). Non-empty: per-node flag
        // dispatch to +0x94/+0x98/+0x90, aborting (return 0) on flags==7 or
        // on any callback out-flag. See WalkNodesFlagged.
        Genresult DACOM_API IsFinished(void* arg) override;
        // LAB_0621fb50: per-node {Id,Node} enumeration callback. See WalkNodesEnumerate.
        Genresult DACOM_API EnumerateNodes(void* a, void* b) override;
        // FUN_0621fba0: destroy/free effect nodes by bitmask (1=emitters, 2=fields,
        // 4=appearances, 7=all).
        Genresult DACOM_API DestroyNodes(void* arg) override;
        // LAB_0621f850: per-node call to node+0x88(node, Arg). See WalkNodes.
        Genresult DACOM_API SetLODInput(float lodInput) override;
        // LAB_0621f880: combined bounding-sphere merge over node+0x8C
        // spheres (Ritter two-sphere merge). See MergeNodeBoundsSphere.
        Genresult DACOM_API GetBoundingSphere(void* arg) override;
        Genresult DACOM_API GetBoundComponent(void** out) override;
        // FUN_06220d70 thiscall (this, flag): Release +0x1c; flag&1 → delete.
        // Port: unbind only. Lifetime stays on Release (factory fail path).
        Genresult DACOM_API DestructorSlot() override;

        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

        void BindArchetype(IFxEffectArchetype* archetype);
        void Unbind();

    private:
        // LAB_0621f7f0: empty list → 0. Else CALL [node+Off](node, arg) stdcall RET 8.
        // Slot 5 Off=0x64 = SetNodeAge (node+0x84 store, e.g. cone LAB_0621c300).
        // Slot 6 (LAB_0621f820) Off=0x5C = SetNodeOuterTime (node+0x8c).
        // Slot 14 (LAB_0621f850) Off=0x88 = SetNodeLODInput (node+0x90).
        // LAB_0621f820, FUN_0621f6d0, FUN_0621f730 and FUN_0621f790 are each a
        // single-offset walk (0x5C / 0x3C / 0x40 / 0x44); none also calls 0x64.

        // FUN_0621f6d0 / 730 / 790: if node+0x1C AL==0, Alchemy+Off(dt, node).
        Genresult WalkNodes(Genresult (DACOM_API IGenericFx::*method)(float), float value);
        Genresult WalkNodesAlchemy(Genresult (DACOM_API IAlchemy::*method)(void*, IDAComponent*),
                                   void* arg);

        // LAB_0621fa80: empty list → 1. Else per node (skipping a self match
        // against *m_TransformExtra, then any node+0x1C-disabled node): flags==7
        // aborts (return 0) immediately; else each set bit in {1,2,4} calls
        // node+0x94/+0x98/+0x90(node, &outFlag) and aborts (return 0) if the
        // callee sets outFlag. Falling through the whole list returns 1.
        Genresult WalkNodesFlagged(unsigned long flags);

        // FUN_0621fba0, flags != 7: same +0x94/+0x98/+0x90 shape as
        // WalkNodesFlagged but never aborts; a set out-flag additionally
        // submits the node to IAlchemy::SubmitNode (+0x5C, DAT_06257a3c).
        // flags==7 submits the enabled root prefix, then destroys all node
        // records and sets vector end=begin without freeing its capacity.
        Genresult DispatchFlagsToAlchemy(unsigned long flags);

        // LAB_0621fb50: for each node build a {Id, Node} pair and invoke the
        // caller-supplied CDECL Callback(&pair, Context) until it returns
        // nonzero or the list is exhausted. Always returns GR_OK.
        Genresult WalkNodesEnumerate(void* callback, void* context);

        // LAB_0621f880: merge the captured node range's float[4] spheres.
        // Distance uses 0x5f3759df and one Newton refinement. The float
        // stores, strict containment tests and unordered epsilon branch
        // are retained; no contributing sphere returns GR_GENERIC.
        Genresult MergeNodeBoundsSphere(void* arg);

        // FUN_0621ee50: recursive max-duration walk over a sibling chain.
        // Per sibling: read its own duration via +0x68 (out-param accessor;
        // this call shape differs from IGenericFx::EmitOne's declared 3-arg
        // form at the same offset, so it is read through a local vtable
        // cast rather than the interface's virtual), recurse into its child
        // (+0x2C) for the subtree below it, and continue to the next
        // sibling (+0x34). Returns the max duration seen anywhere in the
        // chain/subtree.
        float ComputeMaxSubtreeDuration(IDAComponent* firstSibling);

        // FUN_0621fa80 / FUN_0621fba0 per-node callback: calls
        // node+Off(node, &OutFlag) (OutFlag zeroed first) and returns
        // whatever the callee set. The call's own Genresult return value is
        // ignored by retail in both slots.
        static unsigned char CallNodeFlagSlot(
            IDAComponent* node, Genresult (DACOM_API IGenericFx::*query)(unsigned char*));

        // LAB_0621fb50 enumeration record built per node for EnumerateNodes' callback.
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

        // 0621f2ce: root parent comes from the descriptor; the captured end is
        // reused after the association phase for the duration walk.
        FXEffectNodeRec* AttachAlchemyTree(const FXEffectCreateDesc* desc);

        // FUN_0621eed0 after GetRec8Count (+0x30) / GetRec8 (+0x38):
        // rec8.A / rec8.B are node ids. QI A as IFxEmitter -> B as
        // IFxAppearance, then [emitter+0x9C](appearance), release both
        // temp interfaces. Else QI A as IFxAppearance -> B as IFxField,
        // then [appearance+0xAC](field), release both temp interfaces.
        // Else FDUMP line 0x17b. The pairs are not kept: the destructor
        // (FUN_0621ed80 / FUN_06220d90) releases only Archetype_ (+0x1c) and the node
        // list (+0xc/+0x10).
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
