// CAlchemy, the Alchemy component (IAlchemy and IFxNodeLibrary): the node library (load, save,
// insert, enumerate, create by hash), the node tree (create, attach, compose, update, draw),
// the particle vertex buffer, and the draw begin/end with the fixed particle render state.
//
// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "DACOM/DacomInnerUnknown.h"
#include "AlDrawContext.h"
#include "AppearancePool.h"
#include "Shared.h"
#include "FXNodeLibrary.h"

namespace AlchemyImpl
{
    // The fixed particle-draw render-state and texture-stage block, applied to
    // g_RenderPipeline. Callers: CAlchemy::BeginDraw and the Bind of CFALMaterial and
    // CFALBatchedMaterialFacet.
    void ApplyParticleDrawRenderState();

    class CAlchemy final : public IAlchemy
    {
    public:
        // DLL-global callbacks set by SetUpdateCallback / SetFilterCallback.
        using FnUpdateCallback = void(__cdecl*)(unsigned long, void*, unsigned long);
        using FnFilterCallback = IDAComponent*(__cdecl*)(void*, void*);

        CAlchemy()
            : m_Inner(this), m_Controller(&m_Inner), m_InitNode(nullptr)
        {
            m_SavedRsCullMode = 0;
            m_SavedRsAlphaBlend = 0;
            m_SavedRsSrcBlend = 0;
            m_SavedRsDestBlend = 0;
            m_SavedRsLighting = 0;
            m_SavedRsZWriteEnable = 0;
        }

        ~CAlchemy() noexcept(false);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        void SetController(IDAComponent* outerUnknown)
        {
            m_Controller = outerUnknown != nullptr ? outerUnknown : &m_Inner;
        }
        IDAComponent* InnerUnknown() { return &m_Inner; }

        Genresult DACOM_API LoadNodeLibrary(IFileSystem* filesys) override;
        Genresult DACOM_API SaveNodeLibrary(IFileSystem* filesys) override;
        unsigned long DACOM_API HashNodeName(const char* name) override
        {
            return HashNameCRC(name);
        }
        // Name, prototype, optional output hash.
        Genresult DACOM_API InsertNode(const char* name, IDAComponent* node,
                                       unsigned long* outHash) override;
        Genresult DACOM_API RemoveNodeByHash(unsigned long hash) override;
        // Enumerate node-lib entries, Callback(Node, Context),
        // stop at first nonzero result.
        Genresult DACOM_API EnumerateNodes(NodeLibraryEnumCallback callback, void* context) override;
        Genresult DACOM_API ClearNodeLibrary() override;
        // MakeUniqueName-style "#N" collision avoidance.
        Genresult DACOM_API MakeUniqueName(const char* name, const char** out) override;
        // Find prototype by hash, then CloneNode(Out).
        Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) override;
        // Find CRC, write stored ptr, AddRef.
        Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) override;

        Genresult DACOM_API CreateVertexBuffer() override;
        Genresult DACOM_API ReleaseVertexBuffer() override;
        Genresult DACOM_API ComposeNodeTransforms(void* a, IDAComponent* b) override;
        Genresult DACOM_API UpdateNodes(void* a, IDAComponent* b) override;
        Genresult DACOM_API DrawNodes(void* cookie, IDAComponent* startNode) override;
        Genresult DACOM_API GetDrawCookie() override
        {
            return (Genresult)reinterpret_cast<unsigned long>(g_DrawCookie);
        }
        Genresult DACOM_API CreateNamedNode(const char* name, void* unused) override;
        Genresult DACOM_API AttachNode(IDAComponent* parentRaw, IDAComponent* childRaw) override;
        Genresult DACOM_API AttachNodeFiltered(void* a, IDAComponent* b) override;
        Genresult DACOM_API DetachNode(IDAComponent* node) override;
        Genresult DACOM_API SubmitNode(IDAComponent* node) override;
        Genresult DACOM_API SubmitChildNodes(IDAComponent* node) override;
        Genresult DACOM_API GetRootNode(IDAComponent** out) override;
        // out is written only when a node matches; a null startNode means the root.
        Genresult DACOM_API FindNode(IDAComponent** out, void* searchKey, IDAComponent* startNode) override;
        Genresult DACOM_API SetUpdateCallback(void* fn) override;
        Genresult DACOM_API SetFilterCallback(void* fn) override;

        Genresult DACOM_API BeginDraw() override;
        Genresult DACOM_API EndDraw() override;

        Genresult DACOM_API SetUseMaterialBatcher(unsigned char value) override
        {
            g_Defaults.UseMaterialBatcher = value;
            return GR_OK;
        }
        Genresult DACOM_API GetUseMaterialBatcher() override
        {
            return (Genresult)g_Defaults.UseMaterialBatcher;
        }
        Genresult DACOM_API EnqueueAppearance(void* listIndexRaw, IDAComponent* appearanceRaw) override;
        void* DACOM_API GetVertexBufferHandle() override
        {
            return g_VBHandle;
        }
        Genresult DACOM_API SetDrawFlags(unsigned char* pair) override;
        Genresult DACOM_API CopyCounters(unsigned char* out9Dwords) override;

        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

        Genresult DACOM_API Slot38() override { return GR_OK; }
        Genresult DACOM_API GetUseDynamicVB() override
        {
            return (Genresult)g_UseDynamicVB;
        }
        Genresult DACOM_API GetCopyToDynamicVB() override
        {
            return (Genresult)g_CopyToDynamicVB;
        }

    private:
        friend class CDacomInnerUnknown<CAlchemy>;
        // The inner unknown's QueryInterface and its destruction of the object at a count of 0.
        Genresult NonDelegatingQueryInterface(const char* iid, void** out);
        void DestroyFromInner();

        Genresult AcquirePipelineInterfaces(ComponentDesc* desc);
        void BindInitFXNode();
        // Shared submit walk used by SubmitNode/SubmitChildNodes.
        void SubmitNodeChain(IDAComponent* node);
        // The descendant walk of UpdateNodes; a carries the frame time as float bits.
        void WalkNodeChainFlagDispatch(void* a, IDAComponent* node);

        CDacomInnerUnknown<CAlchemy> m_Inner;
        IDAComponent* m_Controller;
        NodePrototypeRegistry m_NodeRegistry;
        IDAComponent* m_InitNode;
        int m_SavedRsCullMode;
        int m_SavedRsAlphaBlend;
        int m_SavedRsSrcBlend;
        int m_SavedRsDestBlend;
        int m_SavedRsLighting;
        int m_SavedRsZWriteEnable;
    };

} // namespace AlchemyImpl
