// The method bodies of CAlchemy: node library calls, node tree update and draw, vertex buffer
// handling, draw begin and end, and the particle render state. Declared in alchemy_alchemy.h.
//
// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp.

#include "alchemy_alchemy.h"
#include "msvcrt_compat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "alchemy_common.h"
#include "alchemy_genericfx.h"
#include "bit_cast.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    CAlchemy::FnUpdateCallback g_UpdateCallback = nullptr; // DAT_06257914
    CAlchemy::FnFilterCallback g_FilterCallback = nullptr; // DAT_06257910
    IAlchemy* g_InitializedAlchemy = nullptr; // DAT_06257bb8

    namespace
    {
        // Pre-order node walk shared by retail's tree walkers (LAB_06201910 DrawNodes,
        // FUN_06202180 FindNode, ...): visit, then first child, else next sibling, else
        // climb ancestors (stopping at StartNode) looking for an uncle sibling.
        template <typename VisitFnType>
        void WalkNodePreOrder(IDAComponent* startNode, VisitFnType&& visit)
        {
            IDAComponent* node = startNode;
            while (node != nullptr)
            {
                if (!visit(node))
                    return;
                IDAComponent* next = CallGetFirstChild(node); // GetFirstChild
                if (next != nullptr)
                {
                    node = next;
                    continue;
                }
                if (node == startNode)
                {
                    node = nullptr;
                    continue;
                }
                next = CallGetNextSibling(node); // GetNextSibling
                if (next != nullptr)
                {
                    node = next;
                    continue;
                }
                IDAComponent* parent = CallGetAttachParent(node);
                node = nullptr;
                while (parent != nullptr && parent != startNode)
                {
                    IDAComponent* sib = CallGetNextSibling(parent);
                    parent = CallGetAttachParent(parent);
                    if (sib != nullptr)
                    {
                        node = sib;
                        break;
                    }
                }
            }
        }

        // DAT_06257880: the 12-float parent transform the node walk hands to every node's
        // compose. Seeded to identity by the static initializer LAB_06201060 and re-seeded
        // by LAB_062016c0.
        Transform g_NodeWalkXform = {Matrix(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f), {0.f, 0.f, 0.f}};

        // FUN_06201620 (__thiscall on IAlchemy): for Node and each following sibling,
        // compose against g_NodeWalkXform; a node with children replaces the accumulator
        // with its own world transform for the subtree, then restores it.
        void PropagateNodeChainTransform(IDAComponent* node, void* a)
        {
            while (node != nullptr)
            {
                IGenericFx* const fx = AsFXNode(node);
                fx->ComposeNodeTransform(a, &g_NodeWalkXform);
                IDAComponent* const child = fx->GetFirstChild();
                if (child != nullptr)
                {
                    Transform* world = nullptr;
                    fx->GetNodeTransform(0, &world);
                    Transform saved;
                    saved = g_NodeWalkXform;
                    g_NodeWalkXform = *world;
                    PropagateNodeChainTransform(child, a);
                    g_NodeWalkXform = saved;
                }
                node = fx->GetNextSibling();
            }
        }

        // FUN_06201810 (used by UpdateNodes): per node, vt+0x14(A) then GetNodeFlags.
        // Flag bit0 calls this Alchemy's SubmitNode(node) (vt+0x5C on the Alchemy, not
        // on A); A carries the dt float bits.
        void WalkNodeChainFlagDispatch(CAlchemy* alchemy, IDAComponent* node, void* a)
        {
            while (node != nullptr)
            {
                IDAComponent* next = CallGetNextSibling(node);
                // +0x14 per-node update (A carries the dt float bits), then
                // +0x20 GetNodeFlags: retail stores the whole node+4 dword.
                float dt = BitCast<float>(a);
                AsFXNode(node)->UpdateNode(dt);
                unsigned long flag = 0;
                AsFXNode(node)->GetNodeFlags(&flag);
                if ((flag & 1) != 0)
                {
                    alchemy->SubmitNode(node);
                }
                else
                {
                    IDAComponent* child = CallGetFirstChild(node);
                    if (child != nullptr)
                        WalkNodeChainFlagDispatch(alchemy, child, a);
                }
                node = next;
            }
        }
    } // namespace

    // FUN_0623f450. BeginDraw calls it (0x06201b5e) after saving its six render
    // states and before the counter reset; EndDraw restores those six but not the
    // texture-stage states set here.
    void ApplyParticleDrawRenderState()
    {
        g_RenderPipeline->SetRenderState(D3DRS_LIGHTING, FALSE);
        g_RenderPipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        g_RenderPipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        g_RenderPipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

        g_RenderPipeline->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        g_RenderPipeline->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        g_RenderPipeline->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        g_RenderPipeline->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        g_RenderPipeline->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        g_RenderPipeline->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        g_RenderPipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        g_RenderPipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
        g_RenderPipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
        g_RenderPipeline->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        g_RenderPipeline->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

        g_RenderPipeline->SetTextureStageTexture(1, nullptr);
    }

    CAlchemy::~CAlchemy() noexcept(false)
    {
        struct InitNodeOwner
        {
            CAlchemy* m_Owner;

            void Release()
            {
                CAlchemy* current = m_Owner;
                m_Owner = nullptr;
                if (current->m_InitNode != nullptr)
                {
                    current->m_InitNode->Release();
                    current->m_InitNode = nullptr;
                }
            }

            ~InitNodeOwner() noexcept(false)
            {
                if (m_Owner != nullptr)
                    Release();
            }
        } initNodeOwner{this};

        // FUN_06201190: submit the InitNode child chain before releasing
        // the node or node-library storage. SubmitNodeChain preserves the
        // cached sibling, child-first tagging, global callback and detach.
        SubmitNodeChain(AsFXNode(m_InitNode)->GetFirstChild());
        initNodeOwner.Release();
        m_NodeRegistry.Destroy();
    }

    Genresult DACOM_API CAlchemy::CInnerUnknown::QueryInterface(const char* iid, void** out)
    {
        // LAB_06204260: resolve against the owner, then AddRef the selected
        // delegating interface before publishing it.
        if (Iids::EqualNoNullTest(iid, Iids::g_Alchemy) || Iids::EqualNoNullTest(iid, Iids::g_FXNodeLibrary) ||
            Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            IAlchemy* const interfaceObject = m_Owner;
            interfaceObject->AddRef();
            *out = interfaceObject;
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CAlchemy::CInnerUnknown::AddRef()
    {
        return ++m_RefCount;
    }

    unsigned long DACOM_API CAlchemy::CInnerUnknown::Release()
    {
        if (m_RefCount != 0)
            --m_RefCount;
        const unsigned long next = m_RefCount;
        if (next != 0)
            return next;

        m_RefCount = 1;
        if (m_Owner != nullptr)
            delete m_Owner;
        return 0;
    }

    Genresult DACOM_API CAlchemy::QueryInterface(const char* iid, void** out)
    {
        return m_Controller->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CAlchemy::AddRef()
    {
        return m_Controller->AddRef();
    }

    unsigned long DACOM_API CAlchemy::Release()
    {
        return m_Controller->Release();
    }

    Genresult DACOM_API CAlchemy::LoadNodeLibrary(IFileSystem* filesys)
    {
        return m_NodeRegistry.Load(this, filesys);
    }

    Genresult DACOM_API CAlchemy::SaveNodeLibrary(IFileSystem* filesys)
    {
        ALEChunk chunk;
        chunk.m_Filesys = filesys;
        chunk.CreateNode(g_NodeLibName);
        chunk.OpenNode(g_NodeLibName);
        chunk.OpenChunk(filesys, g_NodeLibName, 1);
        const unsigned long versionBits = ALE_VERSION11_BITS;
        chunk.WriteBytes(&versionBits, 4);
        chunk.WriteBytes(m_NodeRegistry.CountAddress(), 4);
        IDAComponent* node = m_NodeRegistry.First();
        while (node != nullptr)
        {
            WriteNodeLibProperties(&chunk, node);
            node = AsFXNode(node)->GetNextSibling();
        }
        chunk.OpenNode(g_ALELeaveNode);
        chunk.CloseChunk();
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::InsertNode(const char* name, IDAComponent* node,
                                                       unsigned long* outHash)
    {
        return InsertNodeByName(name, node, outHash);
    }

    Genresult DACOM_API CAlchemy::RemoveNodeByHash(unsigned long hash)
    {
        return m_NodeRegistry.Remove(hash);
    }

    Genresult DACOM_API CAlchemy::EnumerateNodes(NodeLibraryEnumCallback callback, void* context)
    {
        return m_NodeRegistry.Enumerate(callback, context);
    }

    Genresult DACOM_API CAlchemy::ClearNodeLibrary()
    {
        ClearNodeList();
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::MakeUniqueName(const char* nameRaw, const char** outRaw)
    {
        // 062277e0: borrowed original name or the independent DAT_06257d80 buffer.
        const char* currentName = nameRaw;
        const char** out = outRaw;
        char base[256];
        char ext[32];
        int suffix = 0;
        while (FindNodeEntry(HashNodeName(currentName)) != nullptr)
        {
            if (suffix == 0)
            {
                std::strcpy(base, currentName);
                char* hashMark = std::strrchr(base, '#');
                if (hashMark != nullptr)
                {
                    *hashMark = '\0';
                    suffix = MsvcrtAtoi(hashMark + 1);
                }
                const char* dot = std::strrchr(currentName, '.');
                if (dot != nullptr)
                    std::strcpy(ext, dot);
                else
                    ext[0] = '\0';
            }
            unsigned int suffixBits;
            suffixBits = (unsigned int)suffix;
            ++suffixBits;
            suffix = (int)suffixBits;
            std::sprintf(g_NodeLibraryResolvedName, "%s#%d%s", base, suffix, ext);
            currentName = g_NodeLibraryResolvedName;
        }
        *out = currentName;
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::CreateNodeByHash(unsigned long hash, IDAComponent** out)
    {
        IDAComponent* prototype = FindNodeEntry(hash);
        if (prototype == nullptr)
            return GR_ALE_CREATE_FAIL;
        return InstantiateFromNodeLibPrototype(prototype, out);
    }

    Genresult DACOM_API CAlchemy::FindNodeByHash(unsigned long hash, IDAComponent** out)
    {
        return m_NodeRegistry.FindWithRef(hash, out);
    }

    Genresult DACOM_API CAlchemy::CreateVertexBuffer()
    {
        // LAB_06201330: the entry null test and post-call global reloads differ.
        IRPVertexBuffer* vertexBuffer = g_RpVertexBuffer;
        if (vertexBuffer == nullptr)
        {
            g_VBHandle = nullptr;
            return GR_OK;
        }
        if (g_VBHandle != nullptr)
        {
            vertexBuffer->DestroyVB(&g_VBHandle);
            vertexBuffer = g_RpVertexBuffer;
            g_VBHandle = nullptr;
        }
        const Genresult result = vertexBuffer->CreateVB(
            ALCHEMY_VB_FVF, g_MaxVertices, reinterpret_cast<unsigned int**>(&g_VBHandle), RP_BUFFER_DYNAMIC);
        if (result >= 0)
            return GR_OK;

        FdumpAlchemyError(0x43, g_MsgCreateVB);
        vertexBuffer = g_RpVertexBuffer;
        if (vertexBuffer != nullptr)
            vertexBuffer->DestroyVB(&g_VBHandle);
        g_VBHandle = nullptr;
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::ReleaseVertexBuffer()
    {
        IRPVertexBuffer* const vertexBuffer = g_RpVertexBuffer;
        if (vertexBuffer != nullptr)
            vertexBuffer->DestroyVB(&g_VBHandle);
        g_VBHandle = nullptr;
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::ComposeNodeTransforms(void* a, IDAComponent* b)
    {
        // LAB_062016c0: Start = B, or g_RootNode (DAT_062578b0) when B is null, then
        // dereferenced without a null test. Start's world transform replaces
        // g_NodeWalkXform and is not restored; the child loop is FUN_06201620 inlined.
        // Start's own siblings are not visited.
        IDAComponent* startNode = b;
        if (startNode == nullptr)
            startNode = g_RootNode;
        static const float IDENTITY_XFORM12[12] = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f,
                                                   0.f, 0.f, 1.f, 0.f, 0.f, 0.f};
        std::memcpy(&g_NodeWalkXform, IDENTITY_XFORM12, sizeof(g_NodeWalkXform));
        IGenericFx* const startFX = AsFXNode(startNode);
        startFX->ComposeNodeTransform(a, &g_NodeWalkXform);
        Transform* world = nullptr;
        startFX->GetNodeTransform(0, &world);
        g_NodeWalkXform = *world;
        PropagateNodeChainTransform(startFX->GetFirstChild(), a);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::UpdateNodes(void* a, IDAComponent* b)
    {
        // LAB_06201870: B (root when null), then its descendants via FUN_06201810.
        IDAComponent* startNode = b;
        if (startNode == nullptr)
            startNode = g_RootNode;
        if (startNode == nullptr)
            return GR_OK;

        float dt = BitCast<float>(a);
        AsFXNode(startNode)->UpdateNode(dt);
        unsigned long flag = 0;
        AsFXNode(startNode)->GetNodeFlags(&flag);
        if ((flag & 1) != 0)
        {
            SubmitNode(startNode);
            return GR_OK;
        }
        IDAComponent* child = CallGetFirstChild(startNode);
        if (child != nullptr)
            WalkNodeChainFlagDispatch(this, child, a);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::DrawNodes(void* cookie, IDAComponent* startNode)
    {
        // LAB_06201910: successful child/sibling probes are called again;
        // ancestor traversal reads the parent even after finding a sibling.
        if (!g_InDraw)
        {
            FdumpAlchemyWarning(0x12C, g_MsgDrawWithoutBegin);
            return GR_GENERIC;
        }
        g_DrawCookie = (unsigned long)reinterpret_cast<unsigned int>(cookie);
        IDAComponent* start = startNode;
        if (start == nullptr)
            start = g_RootNode;
        IDAComponent* node = start;
        while (node != nullptr)
        {
            AsFXNode(node)->DrawOrEnqueue();
            if (AsFXNode(node)->GetFirstChild() != nullptr)
                node = AsFXNode(node)->GetFirstChild();
            else if (node == start)
                node = nullptr;
            else if (AsFXNode(node)->GetNextSibling() != nullptr)
                node = AsFXNode(node)->GetNextSibling();
            else
            {
                IDAComponent* parent = AsFXNode(node)->GetAttachParent();
                node = nullptr;
                while (parent != start)
                {
                    node = AsFXNode(parent)->GetNextSibling();
                    parent = AsFXNode(parent)->GetAttachParent();
                    if (node != nullptr)
                        break;
                }
            }
        }
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::CreateNamedNode(const char* name, void* /*Unused*/)
    {
        // FUN_06201d60: initializes a local FxNode and names it. Retail retains
        // its creation reference, ignores argument two, and publishes no output.
        CFXNode* const node = new (std::nothrow) CFXNode(Iids::g_FXNode, g_FXNodeFactory);
        node->InitializeFromFactory(nullptr);
        node->SetInstanceName(name);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::AttachNode(IDAComponent* parentRaw, IDAComponent* childRaw)
    {
        // FUN_06201e90: fails when the child already has a parent; links through
        // FUN_06201e00 and AddRefs the child's new parent and the child.
        IDAComponent* child = childRaw;
        if (AsFXNode(child)->GetAttachParent() != nullptr)
            return GR_GENERIC;
        IDAComponent* parent = parentRaw;
        LinkNodeTree(parent, child);
        AsFXNode(child)->GetAttachParent()->AddRef();
        child->AddRef();
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::AttachNodeFiltered(void* a, IDAComponent* b)
    {
        // LAB_06201ed0: filter the parent before attaching the child.
        unsigned long filterResult = 0;
        if (g_FilterCallback != nullptr)
            filterResult = g_FilterCallback(a, b);
        // Retail attaches to whatever the filter gave; with no callback (or one answering 0) the
        // parent is null and FUN_06201e00 dereferences it. The port fails the attach then, as
        // AttachNode fails for a child that already has a parent.
        if (filterResult == 0)
            return GR_GENERIC;
        return AttachNode(reinterpret_cast<IDAComponent*>(filterResult), b);
    }

    Genresult DACOM_API CAlchemy::DetachNode(IDAComponent* node)
    {
        IDAComponent* child = node;
        IDAComponent* originalParent = AsFXNode(child)->GetAttachParent();
        if (originalParent == nullptr)
            return GR_GENERIC;

        if (AsFXNode(child)->GetPrevSibling() != nullptr)
        {
            IDAComponent* prev = AsFXNode(child)->GetPrevSibling();
            IDAComponent* next = AsFXNode(child)->GetNextSibling();
            AsFXNode(prev)->SetNextSibling(next);
        }
        if (AsFXNode(child)->GetNextSibling() != nullptr)
        {
            IDAComponent* next = AsFXNode(child)->GetNextSibling();
            IDAComponent* prev = AsFXNode(child)->GetPrevSibling();
            AsFXNode(next)->SetPrevSibling(prev);
        }
        IDAComponent* parentAgain = AsFXNode(child)->GetAttachParent();
        if (parentAgain != nullptr)
        {
            if (AsFXNode(parentAgain)->GetFirstChild() == child)
                AsFXNode(parentAgain)->SetFirstChild(AsFXNode(child)->GetNextSibling());
        }
        else
            g_RootNode = AsFXNode(child)->GetNextSibling();
        AsFXNode(child)->SetParent(nullptr);
        AsFXNode(child)->SetNextSibling(nullptr);
        AsFXNode(child)->SetPrevSibling(nullptr);

        // Retail releases the original node-reported parent, including directly linked roots.
        originalParent->Release();
        child->Release();
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::SubmitNode(IDAComponent* node)
    {
        // FUN_06202010: children first, then tag the node (flags | 0x80000000),
        // fire the update callback and detach. Always returns 0.
        IDAComponent* nodePtr = node;
        SubmitChildNodes(nodePtr);
        unsigned long flag = 0;
        AsFXNode(nodePtr)->GetNodeFlags(&flag);
        flag |= NODE_FLAG_DEAD;
        AsFXNode(nodePtr)->SetNodeFlags(flag);
        if (g_UpdateCallback != nullptr)
            g_UpdateCallback(0, nodePtr, 0);
        DetachNode(nodePtr);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::SubmitChildNodes(IDAComponent* node)
    {
        // LAB_062020e0: every child of Node, depth-first (FUN_06202070).
        IDAComponent* nodePtr = node;
        IDAComponent* child = AsFXNode(nodePtr)->GetFirstChild();
        if (child != nullptr)
            SubmitNodeChain(child);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::GetRootNode(IDAComponent** out)
    {
        if (out == nullptr)
            return GR_GENERIC;
        *out = g_RootNode;
        if (g_RootNode == nullptr)
            return GR_OK;
        g_RootNode->AddRef();
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::FindNode(IDAComponent** out, void* searchKey, IDAComponent* startNode)
    {
        // FUN_06202180: pre-order search; each node's instance-name hash (+0x74,
        // out-parameter getter) is compared with SearchKey.
        IDAComponent** outPtr = out;
        IDAComponent* start = startNode;
        if (start == nullptr)
            start = g_RootNode;
        if (start == nullptr)
            return (Genresult)0xfffffff8;

        bool found = false;
        WalkNodePreOrder(start, [&](IDAComponent* node) {
            unsigned long key = 0;
            AsFXNode(node)->GetInstanceNameHash(&key);
            if (key == reinterpret_cast<unsigned long>(searchKey))
            {
                if (outPtr != nullptr)
                    *outPtr = node;
                found = true;
                return false; // stop the walk
            }
            return true;
        });
        return found ? GR_OK : (Genresult)0xfffffff8;
    }

    Genresult DACOM_API CAlchemy::SetUpdateCallback(void* fn)
    {
        // LAB_062024c0: raw pointer store (DAT_06257914 in retail).
        g_UpdateCallback = reinterpret_cast<FnUpdateCallback>(fn);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::SetFilterCallback(void* fn)
    {
        // LAB_062024d0: raw pointer store (DAT_06257910 in retail).
        g_FilterCallback = reinterpret_cast<FnFilterCallback>(fn);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::BeginDraw()
    {
        if (g_InDraw)
        {
            FdumpAlchemyWarning(0x151, g_MsgBeginWithoutEnd);
            return GR_GENERIC;
        }
        g_InDraw = true;
        if (g_RpVertexBuffer->SelectVB(g_VBHandle) < 0)
        {
            if (g_RpVertexBuffer == nullptr)
            {
                g_VBHandle = nullptr;
                return GR_GENERIC;
            }
            if (g_VBHandle != nullptr)
            {
                g_RpVertexBuffer->DestroyVB(&g_VBHandle);
                g_VBHandle = nullptr;
            }
            if (g_RpVertexBuffer->CreateVB(
                    ALCHEMY_VB_FVF, g_MaxVertices,
                    reinterpret_cast<unsigned int**>(&g_VBHandle), RP_BUFFER_DYNAMIC) < 0)
            {
                FdumpAlchemyError(0x43, g_MsgCreateVB);
                if (g_RpVertexBuffer != nullptr)
                    g_RpVertexBuffer->DestroyVB(&g_VBHandle);
                g_VBHandle = nullptr;
                return GR_GENERIC;
            }
        }
        // 0x06201abf: with the batcher on, zero the four batch lists (DAT_062578b4, stride
        // 0xc) before the render-state saves. EndDraw's flush does not clear them.
        if (g_Defaults.useMaterialBatcher != 0)
            ClearBatchLists();
        g_RenderPipeline->GetRenderState(D3DRS_CULLMODE, &m_SavedRsCullMode);
        g_RenderPipeline->GetRenderState(D3DRS_LIGHTING, &m_SavedRsLighting);
        g_RenderPipeline->GetRenderState(D3DRS_ZWRITEENABLE, &m_SavedRsZWriteEnable);
        g_RenderPipeline->GetRenderState(D3DRS_ALPHABLENDENABLE, &m_SavedRsAlphaBlend);
        g_RenderPipeline->GetRenderState(D3DRS_SRCBLEND, &m_SavedRsSrcBlend);
        g_RenderPipeline->GetRenderState(D3DRS_DESTBLEND, &m_SavedRsDestBlend);
        ApplyParticleDrawRenderState();
        unsigned long index = 0;
        for (index = 0; index < 9; ++index)
            g_DrawCounters[index] = 0;
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::EndDraw()
    {
        if (!g_InDraw)
        {
            FdumpAlchemyError(0x180, g_MsgEndWithoutBegin);
            return GR_GENERIC;
        }
        const unsigned char useMaterialBatcher = g_Defaults.useMaterialBatcher;
        g_InDraw = false;
        if (useMaterialBatcher != 0)
            FlushAppearanceBatches();
        g_RenderPipeline->SetRenderState(D3DRS_CULLMODE, m_SavedRsCullMode);
        g_RenderPipeline->SetRenderState(D3DRS_LIGHTING, m_SavedRsLighting);
        g_RenderPipeline->SetRenderState(D3DRS_ZWRITEENABLE, m_SavedRsZWriteEnable);
        g_RenderPipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, m_SavedRsAlphaBlend);
        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, m_SavedRsSrcBlend);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, m_SavedRsDestBlend);
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::EnqueueAppearance(void* listIndexRaw, IDAComponent* appearanceRaw)
    {
        const unsigned long listIndex =
            (unsigned long)reinterpret_cast<unsigned int>(listIndexRaw);
        return EnqueueAppearanceToList(listIndex, appearanceRaw);
    }

    Genresult DACOM_API CAlchemy::SetDrawFlags(unsigned char* pair)
    {
        const unsigned char* bytes = static_cast<const unsigned char*>(pair);
        g_DrawFlagA = bytes[0] != 0 ? 1 : 0;
        g_DrawFlagB = bytes[1] != 0 ? 1 : 0;
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::CopyCounters(unsigned char* out9Dwords)
    {
        unsigned char* const outBytes = out9Dwords;
        for (unsigned long index = 0; index < 9; ++index)
        {
            const unsigned long word = g_DrawCounters[index];
            std::memcpy(outBytes + index * sizeof(word), &word, sizeof(word));
        }
        return GR_OK;
    }

    Genresult DACOM_API CAlchemy::Initialize(Aggdesc* desc)
    {
        const Genresult qi = AcquirePipelineInterfaces(desc);
        if (qi != GR_OK)
            return qi;
        BindInitFXNode();
        return GR_OK;
    }

    Genresult CAlchemy::AcquirePipelineInterfaces(Aggdesc* desc)
    {
        g_PipelineOuter = reinterpret_cast<Faggdesc14*>(desc)->outerUnknown;
        g_InitializedAlchemy = this;
        Genresult result = g_PipelineOuter->QueryInterface(
            Iids::g_RenderPipeline8B, reinterpret_cast<void**>(&g_RenderPipeline));
        if (result < 0)
        {
            FdumpAlchemyError(0x75, g_MsgAcquirePipeline);
            return GR_GENERIC;
        }
        g_RenderPipeline->Release();

        result = g_PipelineOuter->QueryInterface(
            Iids::g_TextureLibraryA, reinterpret_cast<void**>(&g_TextureLibrary));
        if (result < 0)
        {
            FdumpAlchemyError(0x7C, g_MsgAcquireTexLib);
            return GR_GENERIC;
        }
        g_TextureLibrary->Release();

        result = g_PipelineOuter->QueryInterface(
            Iids::g_RPVertexBuffer, reinterpret_cast<void**>(&g_RpVertexBuffer));
        if (result < 0)
        {
            FdumpAlchemyError(0x8D, g_MsgAcquireVB);
            return GR_GENERIC;
        }
        g_RpVertexBuffer->Release();

        result = g_PipelineOuter->QueryInterface(
            Iids::g_RPIndexBuffer, reinterpret_cast<void**>(&g_RpIndexBuffer));
        if (result < 0)
        {
            FdumpAlchemyError(0x94, g_MsgAcquireIB);
            return GR_GENERIC;
        }
        g_RpIndexBuffer->Release();

        result = g_PipelineOuter->QueryInterface(
            Iids::g_RPDraw, reinterpret_cast<void**>(&g_RpDraw));
        if (result < 0)
        {
            FdumpAlchemyError(0x9B, g_MsgAcquireDraw);
            return GR_GENERIC;
        }
        g_RpDraw->Release();
        return GR_OK;
    }

    void CAlchemy::BindInitFXNode()
    {
        if (m_InitNode != nullptr)
        {
            m_InitNode->Release();
            m_InitNode = nullptr;
        }
        Aggdesc desc;
        desc.size = 8;
        desc.interfaceName = g_FXNodeFactory;
        DACOM_Acquire()->CreateInstance(&desc, reinterpret_cast<void**>(&m_InitNode));
        // 0x7F7FFFFF (FLT_MAX), pushed at 0x0620156b.
        AsFXNode(m_InitNode)->SetNodeDuration(BitCast<float>(0x7F7FFFFFu));
        if (g_RootNode == nullptr)
        {
            g_RootNode = m_InitNode;
            AsFXNode(m_InitNode)->SetParent(nullptr);
            AsFXNode(m_InitNode)->SetPrevSibling(nullptr);
            AsFXNode(m_InitNode)->SetNextSibling(nullptr);
            return;
        }
        // FUN_062013f0: under an existing root, m_InitNode is appended as the root's
        // last child directly -- no sort-key ordering (unlike LinkNodeTree /
        // FUN_06201e00) and no AddRef.
        AsFXNode(m_InitNode)->SetParent(g_RootNode);
        if (AsFXNode(g_RootNode)->GetFirstChild() == nullptr)
        {
            AsFXNode(g_RootNode)->SetFirstChild(m_InitNode);
            return;
        }
        IDAComponent* last = AsFXNode(g_RootNode)->GetFirstChild();
        while (AsFXNode(last)->GetNextSibling() != nullptr)
        {
            last = AsFXNode(last)->GetNextSibling();
        }
        AsFXNode(last)->SetNextSibling(m_InitNode);
        AsFXNode(m_InitNode)->SetPrevSibling(last);
        AsFXNode(m_InitNode)->SetNextSibling(nullptr);
    }

    IDAComponent* CAlchemy::FindNodeEntry(unsigned long hash)
    {
        return m_NodeRegistry.Find(hash);
    }

    // Shared unsigned-key ownership map and borrowed prototype sibling list.
    Genresult CAlchemy::InsertNodeByName(const char* name, IDAComponent* node,
                                             unsigned long* outHash)
    {
        return m_NodeRegistry.Insert(this, name, node, outHash);
    }

    void CAlchemy::ClearNodeList()
    {
        m_NodeRegistry.Clear();
    }

    void CAlchemy::SubmitNodeChain(IDAComponent* node)
    {
        // FUN_06202070: depth-first over a sibling chain, children before the node.
        // The next sibling is cached first because detaching unlinks the node.
        while (node != nullptr)
        {
            IDAComponent* next = CallGetNextSibling(node); // GetNextSibling
            IDAComponent* child = CallGetFirstChild(node); // GetFirstChild
            if (child != nullptr)
                SubmitNodeChain(child);
            unsigned long flag = 0;
            AsFXNode(node)->GetNodeFlags(&flag);
            flag |= NODE_FLAG_DEAD;
            AsFXNode(node)->SetNodeFlags(flag);
            if (g_UpdateCallback != nullptr)
                g_UpdateCallback(0, node, 0);
            DetachNode(node);
            node = next;
        }
    }

} // namespace AlchemyImpl
