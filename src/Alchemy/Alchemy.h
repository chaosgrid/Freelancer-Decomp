// CAlchemy, the Alchemy component (IAlchemy and IFxNodeLibrary): the node library (load, save,
// insert, enumerate, create by hash), the node tree (create, attach, compose, update, draw),
// the particle vertex buffer, and the draw begin/end with the fixed particle render state.
//
// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp.

#pragma once

#include "AlchemyInternal.h"
#include "AlDrawContext.h"
#include "AppearancePool.h"
#include "Shared.h"
#include "FXNodeLibrary.h"

namespace AlchemyImpl
{
    // FUN_0623f450: the fixed particle-draw render-state and texture-stage
    // block, applied to g_RenderPipeline (DAT_06257bc0). Retail
    // callers: CAlchemy::BeginDraw (0x06201b5e) and the two material Bind slots
    // in FALMaterial.cpp (LAB_06203300 / LAB_06203320).
    void ApplyParticleDrawRenderState();

    class CAlchemy final : public IAlchemy
    {
    public:
        // DLL-global callbacks set by LAB_062024c0 / LAB_062024d0.
        using FnUpdateCallback = void(__cdecl*)(unsigned long, void*, unsigned long);
        using FnFilterCallback = unsigned long(__cdecl*)(void*, void*);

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
        // FUN_062274b0: name, prototype, optional output hash.
        Genresult DACOM_API InsertNode(const char* name, IDAComponent* node,
                                       unsigned long* outHash) override;
        Genresult DACOM_API RemoveNodeByHash(unsigned long hash) override;
        // FUN_06228b00: enumerate node-lib entries, Callback(Node, Context),
        // stop at first nonzero result.
        Genresult DACOM_API EnumerateNodes(NodeLibraryEnumCallback callback, void* context) override;
        Genresult DACOM_API ClearNodeLibrary() override;
        // FUN_062277e0: MakeUniqueName-style "#N" collision avoidance.
        Genresult DACOM_API MakeUniqueName(const char* name, const char** out) override;
        // LAB_06227710: find prototype by hash, then CloneNode(Out).
        Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) override;
        // LAB_06227770: find CRC, write stored ptr, AddRef.
        Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) override;

        Genresult DACOM_API CreateVertexBuffer() override;
        Genresult DACOM_API ReleaseVertexBuffer() override;
        Genresult DACOM_API ComposeNodeTransforms(void* a, IDAComponent* b) override;
        Genresult DACOM_API UpdateNodes(void* a, IDAComponent* b) override;
        Genresult DACOM_API DrawNodes(void* cookie, IDAComponent* startNode) override;
        Genresult DACOM_API GetDrawCookie() override
        {
            return (Genresult)g_DrawCookie;
        }
        Genresult DACOM_API CreateNamedNode(const char* name, void* unused) override;
        Genresult DACOM_API AttachNode(IDAComponent* parentRaw, IDAComponent* childRaw) override;
        Genresult DACOM_API AttachNodeFiltered(void* a, IDAComponent* b) override;
        Genresult DACOM_API DetachNode(IDAComponent* node) override;
        Genresult DACOM_API SubmitNode(IDAComponent* node) override;
        Genresult DACOM_API SubmitChildNodes(IDAComponent* node) override;
        Genresult DACOM_API GetRootNode(IDAComponent** out) override;
        // FUN_06202180: Out is written through; StartNode is never read.
        Genresult DACOM_API FindNode(IDAComponent** out, void* searchKey, IDAComponent* startNode) override;
        Genresult DACOM_API SetUpdateCallback(void* fn) override;
        Genresult DACOM_API SetFilterCallback(void* fn) override;

        Genresult DACOM_API BeginDraw() override;
        Genresult DACOM_API EndDraw() override;

        Genresult DACOM_API SetUseMaterialBatcher(unsigned char value) override
        {
            g_Defaults.useMaterialBatcher = value;
            return GR_OK;
        }
        Genresult DACOM_API GetUseMaterialBatcher() override
        {
            return (Genresult)g_Defaults.useMaterialBatcher;
        }
        Genresult DACOM_API EnqueueAppearance(void* listIndexRaw, IDAComponent* appearanceRaw) override;
        void* DACOM_API GetVertexBufferHandle() override
        {
            return g_VBHandle;
        }
        Genresult DACOM_API SetDrawFlags(unsigned char* pair) override;
        Genresult DACOM_API CopyCounters(unsigned char* out9Dwords) override;

        Genresult DACOM_API Initialize(Aggdesc* desc) override;

        Genresult DACOM_API Slot38() override { return GR_OK; }
        Genresult DACOM_API GetFlagA() override
        {
            return (Genresult)g_DrawFlagA;
        }
        Genresult DACOM_API GetFlagB() override
        {
            return (Genresult)g_DrawFlagB;
        }

    private:
        class CInnerUnknown final : public IDAComponent
        {
        public:
            explicit CInnerUnknown(CAlchemy* owner) : m_RefCount(1), m_Owner(owner) {}

            Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
            unsigned long DACOM_API AddRef() override;
            unsigned long DACOM_API Release() override;

        private:
            unsigned long m_RefCount;
            CAlchemy* m_Owner;
        };

        Genresult AcquirePipelineInterfaces(Aggdesc* desc);
        void BindInitFXNode();
        IDAComponent* FindNodeEntry(unsigned long hash);
        Genresult InsertNodeByName(const char* name, IDAComponent* node,
                                  unsigned long* outHash = nullptr);
        void ClearNodeList();
        // FUN_06202070: shared submit walk used by SubmitNode/SubmitChildNodes.
        void SubmitNodeChain(IDAComponent* node);
        // FUN_06201810 (thiscall, RET 8; used by UpdateNodes): A is the first argument.
        void WalkNodeChainFlagDispatch(void* a, IDAComponent* node);

        CInnerUnknown m_Inner;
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
