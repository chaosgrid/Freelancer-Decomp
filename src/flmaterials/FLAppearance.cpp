// The g_FLAppearance component (IFLAppearance, an engine component): creates the override
// materials, and draws the backdrop, starsphere and shadows, and counts visible geometry for
// the engine.
//
// Retail: flmaterials.dll, Src\FLMaterials\FLMaterials.cpp.

#include "flmaterials.h"
#include "render/slots.h"
#include "common_misc.h" // ICamera
#include "engine/engbase.h" // IEngine
#include "render/rendcomp.h" // IRenderer2
#include "render/shading.h"  // IMaterialLibrary, ITextureLibrary2
#include "x86math.h"         // CI3DMathEngine

#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <new>

namespace
{
    const char* const g_FlmFile = "E:\\FL\\Scratch\\Source\\FLMaterials\\FLMaterials.cpp";

    const char* const g_OverrideNames[] = {
        "ColorizeMaterial",        // 0
        "WireMaterial",            // 1
        "WireMaterial2",           // 2
        "CloakMaterial",           // 3
        "EnvMapMaterial",          // 4
        "BackdropMaterial",        // 5
        "StarsphereMaterial",      // 6
        "ShadowMaterial",          // 7
        "VisibleCounterMaterial",  // 8
    };
    const int OVERRIDE_COUNT = 9;

    IMaterial* g_Overrides[OVERRIDE_COUNT] = {};

    // Slot 6 writes these; no readers in this DLL. CRT-initialised defaults.
    float g_DirectionalLightDir[3] = {0.0f, -1.0f, 0.0f};
    float g_DirectionalLightColor[3] = {1.0f, 1.0f, 1.0f};
    unsigned char g_DirectionalLightEnabled = 0;

    // LAB_066fc980: native private unique-key map owns construction and CRT teardown.
    std::map<int, void*> g_IDValues;

    // Slot 11/12 flags: initialized DATA bytes are 1; BSS flag bytes stay zero.
    unsigned char g_FadingShadowFadeAlpha = 1; // DAT_0670406C
    unsigned char g_FadingShadowScaleQuad = 1; // DAT_06704068
    unsigned char g_FadingShadowAddExtent = 0; // DAT_0670463C
    unsigned char g_FadingShadowUseBounds = 1; // DAT_06704064
    unsigned char g_FixedShadowFadeAlpha = 0; // DAT_0670464C
    unsigned char g_FixedShadowScaleQuad = 0; // DAT_06704648
    unsigned char g_FixedShadowAddExtent = 1; // DAT_06704094
    unsigned char g_FixedShadowUseBounds = 0; // DAT_06704644

    const unsigned long g_ShadowDrawRs[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long g_ShadowDrawTss0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long g_ShadowDrawTss1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    const char* const g_Name3DMathEngine = "3DMathEngine";
    const float CAMERA_NEAR_CONST = 1.0f;       // DAT_06701394
    const float CAMERA_FAR_CONST = 200000.0f;   // DAT_06702A8C
    const float HALF = 0.5f;                  // DAT_06702FB0
    const float SHADOW_EXTENT_X = 0.28f;        // DAT_06704090
    const float SHADOW_EXTENT_Z = 0.24f;        // DAT_0670408C
    const float SHADOW_EXTENT_ADD = 0.05f;      // DAT_06704088
    const float SHADOW_Z_BIAS = -0.1f;          // DAT_06704084
    const float SHADOW_FADE_RANGE = 50.0f;      // DAT_06704080
    const float SHADOW_FADE_QUAD = 4.0f;        // DAT_0670407C
    const float SHADOW_ALPHA_SUB = 0.8f;        // DAT_06704074
    const float SHADOW_ALPHA_CONST = 0.6f;      // DAT_06704070
    const float SHADOW_COLOR_SCALE = 255.0f;    // DAT_067022C4
    const float SHADOW_FADE_FORCE = 10.0f;      // DAT_06702FC0
    const double SHADOW_SCALE_BIAS = 0.8;       // DAT_06702FB8
    const unsigned long SHADOW_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    float g_ShadowQuadScale = 1.0f;            // DAT_06704078
    unsigned char g_ShadowFadeForce = 0;       // DAT_06704640
    CI3DMathEngine* g_MathEngine = nullptr;

    void IdentityTransform(float* m12)
    {
        m12[0] = 1.0f;
        m12[1] = 0.0f;
        m12[2] = 0.0f;
        m12[3] = 0.0f;
        m12[4] = 1.0f;
        m12[5] = 0.0f;
        m12[6] = 0.0f;
        m12[7] = 0.0f;
        m12[8] = 1.0f;
        m12[9] = 0.0f;
        m12[10] = 0.0f;
        m12[11] = 0.0f;
    }

    // Camera wrapper borrows its inner camera and adjusts the projected scale.
    class CCameraBlob : public IDAComponent
    {
    public:
        CCameraBlob()
            : m_Inner(nullptr), m_BackdropClip(0), m_OwnTransform(0), Pad0_(0), Pad1_(0), m_RefCount(1)
        {
            IdentityTransform(m_CameraTransform);
            IdentityTransform(m_ViewTransform);
            m_SidePlaneX = {1.0f, 0.0f, 0.0f};
            m_SidePlaneY = {0.0f, 1.0f, 0.0f};
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            // LAB_066ff700: immutable map contains only Camera at offset zero.
            if (std::strcmp(iid, Iids::g_Camera) != 0)
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AddRef();
            *out = static_cast<IDAComponent*>(this);
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override
        {
            m_RefCount += 1;
            return m_RefCount;
        }

        unsigned long DACOM_API Release() override
        {
            if (m_RefCount != 0)
                m_RefCount -= 1;
            const unsigned long next = m_RefCount;
            if (next == 0)
            {
                m_RefCount = 1;
                delete this;
            }
            return next;
        }

        // +0x0C LAB_066fdc60: byte+9 → this+0x30, else inner GetPosition.
        virtual float const* DACOM_API GetPosition()
        {
            if (m_OwnTransform != 0)
                return m_CameraTransform + 9;
            return (const float*)m_Inner->GetPosition();
        }

        // +0x10 LAB_066fdc80: byte+9 → this+0x0C, else inner GetOrientation.
        virtual float const* DACOM_API GetOrientation()
        {
            if (m_OwnTransform != 0)
                return m_CameraTransform;
            return (const float*)m_Inner->GetOrientation();
        }

        // +0x14 LAB_066fdcc0: tail-call inner GetViewport.
        virtual int const* DACOM_API GetViewport() { return m_Inner->GetViewport(); }

        // +0x18 LAB_066fdcd0: tail-call inner GetHalfFovXDeg. Float in ST0, not EAX.
        virtual float DACOM_API GetHalfFovXDeg() { return m_Inner->GetHalfFovXDeg(); }

        // +0x1C LAB_066fdce0: tail-call inner GetFovYDeg.
        virtual float DACOM_API GetFovYDeg() { return m_Inner->GetFovYDeg(); }

        // +0x20 LAB_066fdcf0: byte+8 → 1.0, else inner GetZNear.
        virtual float DACOM_API GetZNear()
        {
            if (m_BackdropClip != 0)
                return CAMERA_NEAR_CONST;
            return m_Inner->GetZNear();
        }

        // +0x24 LAB_066fdd10: byte+8 → 200000, else inner GetZFar.
        virtual float DACOM_API GetZFar()
        {
            if (m_BackdropClip != 0)
                return CAMERA_FAR_CONST;
            return m_Inner->GetZFar();
        }

        // +0x28 LAB_066fdd30: tail-call inner GetAspect.
        virtual float DACOM_API GetAspect() { return m_Inner->GetAspect(); }

        // Round each inner scale result to float before dividing.
        virtual double DACOM_API GetXScaleOverNear()
        {
            const float first = (float)(m_Inner->GetXScaleOverNear());
            if (m_BackdropClip == 0)
                return first;
            return (double)(m_Inner->GetZNear()) * first;
        }

        // +0x30 FUN_066fdd80: same shape as slot 11, on GetYScaleOverNear.
        virtual double DACOM_API GetYScaleOverNear()
        {
            const float first = (float)(m_Inner->GetYScaleOverNear());
            if (m_BackdropClip == 0)
                return first;
            return (double)(m_Inner->GetZNear()) * first;
        }

        // +0x34 LAB_066fddc0 RET 0x14: tail-call inner Project.
        virtual int DACOM_API Project(float* outX, float* outY, float* outZ, const Vector* world)
        {
            return m_Inner->Project(outX, outY, outZ, world);
        }

        // +0x38 LAB_066fddd0 RET 0x10: tail-call inner Unproject.
        virtual void DACOM_API Unproject(Vector* outWorld3, float screenX, float screenY)
        {
            m_Inner->Unproject(outWorld3, screenX, screenY);
        }

        // +0x3C LAB_066fddf0 RET 0xC. Byte+8 clear forwards ClassifySphere. Byte+8 set
        // classifies against this object's near/far and the axes at +0x6C/+0x78.
        virtual int DACOM_API ClassifySphere(const Vector* center, float radius)
        {
            if (m_BackdropClip == 0)
                return m_Inner->ClassifySphere(center, radius);

            const float zNear = GetZNear();
            const float zFar = GetZFar();
            const float cx = center->x;
            const float cy = center->y;
            const float cz = center->z;

            if (((double)radius - zNear) < cz)
                return SPHERE_OUTSIDE;

            int rank = SPHERE_INSIDE;
            if (!(((double)radius + cz) < -(double)zNear))
                rank = SPHERE_STRADDLING;
            if (((double)radius + cz) < -(double)zFar)
                return SPHERE_OUTSIDE;
            if (!(((double)radius - zFar) < cz))
                rank = SPHERE_STRADDLING;

            const double sumX = std::fabs((double)cx) * m_SidePlaneX.x
                + (double)cz * m_SidePlaneX.z;
            if (sumX > radius)
                return SPHERE_OUTSIDE;
            if (!(sumX < -radius))
                rank = SPHERE_STRADDLING;

            const double sumY = std::fabs((double)cy) * m_SidePlaneY.y
                + (double)cz * m_SidePlaneY.z;
            if (sumY > radius)
                return SPHERE_OUTSIDE;
            if (sumY < -radius)
                return rank;
            return SPHERE_STRADDLING;
        }

        // +0x40 LAB_066fdca0: byte+9 → this+0x3C, else inner GetViewTransform.
        virtual float const* DACOM_API GetViewTransform()
        {
            if (m_OwnTransform != 0)
                return m_ViewTransform;
            return (const float*)m_Inner->GetViewTransform();
        }

        void BindArg(void* arg, unsigned char backdropClip, unsigned char ownTransform)
        {
            m_Inner = static_cast<ICamera*>(arg);
            m_BackdropClip = backdropClip;
            m_OwnTransform = ownTransform;
        }

        void ClearArg()
        {
            m_Inner = nullptr;
            m_OwnTransform = 0;
        }

        void SetBackdropClip(unsigned char value) { m_BackdropClip = value; }
        unsigned char BackdropClip() const { return m_BackdropClip; }
        unsigned char OwnTransform() const { return m_OwnTransform; }
        float* CameraTransform() { return m_CameraTransform; }
        float* ViewTransform() { return m_ViewTransform; }
        Vector* SidePlaneX() { return &m_SidePlaneX; }
        Vector* SidePlaneY() { return &m_SidePlaneY; }
        ICamera* Inner() const { return m_Inner; }

        // FUN_066fe700: 9 floats from the orientation, then 3 from the second pointer, at +0x24.
        void SetOrientationAndTranslation(const float* matrix9, const Vector* translation)
        {
            for (int index = 0; index < 9; ++index)
                m_CameraTransform[index] = matrix9[index];
            m_CameraTransform[9] = translation->x;
            m_CameraTransform[10] = translation->y;
            m_CameraTransform[11] = translation->z;
        }

        // FUN_066fe4b0: preserve source; write inverse to the separate output transform.
        void BuildInverseTransform(float* outTransform)
        {
            if (g_MathEngine == nullptr)
                g_MathEngine = FlmCreateMathEngine();
            CI3DMathEngine* math = g_MathEngine;
            Vector dest;
            // These references view float storage without a numeric conversion.
            math->TransposeTransform(dest,
                                     reinterpret_cast<const Matrix&>(m_CameraTransform[0]),
                                     reinterpret_cast<const Vector&>(m_CameraTransform[9]));
            float transposed[12];
            transposed[0] = m_CameraTransform[0];
            transposed[1] = m_CameraTransform[3];
            transposed[2] = m_CameraTransform[6];
            transposed[3] = m_CameraTransform[1];
            transposed[4] = m_CameraTransform[4];
            transposed[5] = m_CameraTransform[7];
            transposed[6] = m_CameraTransform[2];
            transposed[7] = m_CameraTransform[5];
            transposed[8] = m_CameraTransform[8];
            transposed[9] = -dest.x;
            transposed[10] = -dest.y;
            transposed[11] = -dest.z;
            for (int index = 0; index < 12; ++index)
                outTransform[index] = transposed[index];
        }

    private:
        ICamera* m_Inner;
        // +0x08: backdrop draw: fixed near 1 / far 200000, scales times ZNear, own frustum test.
        unsigned char m_BackdropClip;
        // +0x09: starsphere draw: position / orientation / view come from the transforms below.
        unsigned char m_OwnTransform;
        unsigned char Pad0_;
        unsigned char Pad1_;
        float m_CameraTransform[12]; // +0x0C: orientation 3x3, then position
        float m_ViewTransform[12];   // +0x3C: inverse of m_CameraTransform
        Vector m_SidePlaneX;         // +0x6C: unit normal of the left/right frustum planes
        Vector m_SidePlaneY;         // +0x78: unit normal of the top/bottom frustum planes
        unsigned long m_RefCount;
    };

    static_assert(sizeof(CCameraBlob) == 0x88, "retail camera object is 0x88");

    void CopyVec3(float* dest, const float* source)
    {
        dest[0] = source[0];
        dest[1] = source[1];
        dest[2] = source[2];
    }

    void ReleaseOverrides()
    {
        for (int index = 0; index < OVERRIDE_COUNT; ++index)
        {
            if (g_Overrides[index] != nullptr)
            {
                g_Overrides[index]->Release();
                g_Overrides[index] = nullptr;
            }
        }
    }

    void CreateOneOverride(IDAComponent* library, int index)
    {
        const char* name = g_OverrideNames[index];
        g_Overrides[index] = nullptr;
        IMaterialLibrary* materials = static_cast<IMaterialLibrary*>(library);
        const Genresult found = materials->FindOrCreate(name, name, 0, &g_Overrides[index]);
        if (found != GR_OK)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:FLMaterials: couldnt create override material %s",
                  g_FlmFile, 0x49 + index, name);
            return;
        }

        unsigned long crcStruct[2];
        crcStruct[0] = (unsigned long)(name);
        crcStruct[1] = DACOM_CRC::GetCRC32(name);
        materials->RemoveMaterial(0, crcStruct);
    }

    void CreateOverrides(IDAComponent* library)
    {
        for (int index = 0; index < OVERRIDE_COUNT; ++index)
            CreateOneOverride(library, index);

        unsigned long reserve[2];
        reserve[0] = 1;
        reserve[1] = 0;
        (static_cast<IMaterialLibrary*>(library))->SetGlobalRecord(4, reserve);
    }

    class CFLAppearanceBase : public IFLAppearance
    {
    public:
        class CEngineFace final : public IEngineComponent
        {
        public:
            Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
            unsigned long DACOM_API AddRef() override;
            unsigned long DACOM_API Release() override;
            int DACOM_API Initialize() override;
            int DACOM_API CreateArchetype(ArchetypeIndex a, IFileSystem* b) override { (void)a; (void)b; return GR_OK; }
            int DACOM_API DuplicateArchetype(ArchetypeIndex a, ArchetypeIndex b) override { (void)a; (void)b; return GR_OK; }
            int DACOM_API DestroyArchetype(ArchetypeIndex a) override { (void)a; return GR_OK; }
            int DACOM_API QueryArchetype(ArchetypeIndex a, const char* b, void** c) override
            {
                (void)a;
                (void)b;
                (void)c;
                return GR_GENERIC;
            }
            int DACOM_API CreateInstance(InstanceIndex a, ArchetypeIndex b) override { (void)a; (void)b; return GR_OK; }
            int DACOM_API DestroyInstance(InstanceIndex a) override;
            int DACOM_API UpdateInstance(InstanceIndex a, void* b) override { (void)a; (void)b; return GR_OK; }
            int DACOM_API QueryInstance(InstanceIndex a, const char* b, void** c) override
            {
                (void)a;
                (void)b;
                (void)c;
                return GR_GENERIC;
            }
            int DACOM_API Notify(void* a) override { (void)a; return GR_OK; }
        };

        class CInner final : public IDAComponent
        {
        public:
            Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
            unsigned long DACOM_API AddRef() override;
            unsigned long DACOM_API Release() override;
            unsigned long m_RefCount;
            CFLAppearanceBase* m_Owner;
        };

        CFLAppearanceBase();
        virtual ~CFLAppearanceBase() noexcept(false);

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override = 0;
        unsigned long DACOM_API AddRef() override = 0;
        unsigned long DACOM_API Release() override = 0;
        Genresult DACOM_API SetInstanceValue(int id, void* value) override;
        Genresult DACOM_API GetInstanceValue(int id, void** out) override;
        Genresult DACOM_API RemoveInstanceValue(int key) override;
        Genresult DACOM_API SetDirectionalLight(const float* first, const float* second) override;
        Genresult DACOM_API SetDirectionalLightEnabled(unsigned char flag) override;
        Genresult DACOM_API GetOverrideMaterial(unsigned long index, void** out) override;
        Genresult DACOM_API DrawBackdrop(void* a, InstanceIndex extra) override;
        Genresult DACOM_API DrawStarsphere(void* a, InstanceIndex extra) override;
        Genresult DACOM_API DrawFadingShadows(void* a, void* b, void* c, void* d) override;
        Genresult DACOM_API DrawFixedShadows(void* a, void* b, void* c, void* d) override;
        Genresult DACOM_API CountVisibleGeometry(void* a, InstanceIndex b, void* c) override;

        Genresult FinishCreate(AggDesc18* desc, void** instance);
        Genresult EngineInitialize();

        CEngineFace m_EngineFace;
        IEngine* m_Engine;
        IDAComponent* m_System;
        IRenderer2* m_Renderer;
        IRenderPipeline* m_Pipeline;
        IVertexBufferManager* m_VertexBuffers;
        ITextureLibrary2* m_TextureLibrary;
        CCameraBlob* m_Scratch88;
        IDAComponent* m_Outer;
        CInner m_Inner;
    };

    // Native C++ installs the retail pure QI/refcount base phase before callbacks.
    class CFLAppearance final : public CFLAppearanceBase
    {
    public:
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Outer->QueryInterface(iid, out);
        }
        unsigned long DACOM_API AddRef() override { return m_Outer->AddRef(); }
        unsigned long DACOM_API Release() override { return m_Outer->Release(); }
    };

    CFLAppearanceBase* OwnerFromEngineFace(CFLAppearanceBase::CEngineFace* face)
    {
        return reinterpret_cast<CFLAppearanceBase*>(((char*)face -
                                                offsetof(CFLAppearanceBase, m_EngineFace)));
    }

    CFLAppearanceBase::CFLAppearanceBase()
        : m_Engine(nullptr),
          m_System(nullptr),
          m_Renderer(nullptr),
          m_Pipeline(nullptr),
          m_VertexBuffers(nullptr),
          m_TextureLibrary(nullptr),
          m_Scratch88(nullptr),
          m_Outer(nullptr)
    {
        m_Inner.m_RefCount = 1;
        m_Inner.m_Owner = this;
    }

    CFLAppearanceBase::~CFLAppearanceBase() noexcept(false)
    {
        // LAB_066ff8d0: base phase, overrides, direct camera deletion, owner free.
        ReleaseOverrides();
        delete m_Scratch88;
    }

    Genresult DACOM_API CFLAppearanceBase::CEngineFace::QueryInterface(const char* iid, void** out)
    {
        return OwnerFromEngineFace(this)->QueryInterface(iid, out);
    }

    unsigned long DACOM_API CFLAppearanceBase::CEngineFace::AddRef()
    {
        return OwnerFromEngineFace(this)->AddRef();
    }

    unsigned long DACOM_API CFLAppearanceBase::CEngineFace::Release()
    {
        return OwnerFromEngineFace(this)->Release();
    }

    int DACOM_API CFLAppearanceBase::CEngineFace::Initialize()
    {
        return OwnerFromEngineFace(this)->EngineInitialize();
    }

    int DACOM_API CFLAppearanceBase::CEngineFace::DestroyInstance(InstanceIndex instance)
    {
        // LAB_066fda20: adjust the receiver and forward to IFLAppearance slot 5.
        return OwnerFromEngineFace(this)->RemoveInstanceValue(
            (int)((unsigned long)(instance)));
    }

    Genresult DACOM_API CFLAppearanceBase::CInner::QueryInterface(const char* iid, void** out)
    {
        // LAB_066ff810: the immutable map contains these three owner faces only.
        IDAComponent* face;
        if (std::strcmp(iid, Iids::g_FLAppearance) == 0)
            face = static_cast<IFLAppearance*>(m_Owner);
        else if (std::strcmp(iid, Iids::g_AggregateComponent) == 0 ||
                 std::strcmp(iid, Iids::g_EngineComponent) == 0)
            face = static_cast<IEngineComponent*>(&m_Owner->m_EngineFace);
        else
        {
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        face->AddRef();
        *out = face;
        return GR_OK;
    }

    unsigned long DACOM_API CFLAppearanceBase::CInner::AddRef()
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    unsigned long DACOM_API CFLAppearanceBase::CInner::Release()
    {
        // LAB_066ff8d0: zero skips decrement, then still enters destruction.
        if (m_RefCount != 0)
            m_RefCount -= 1;
        const unsigned long next = m_RefCount;
        if (next == 0)
        {
            m_RefCount = 1;
            if (m_Owner != nullptr)
            {
                delete m_Owner;
            }
        }
        return next;
    }

    Genresult CFLAppearanceBase::FinishCreate(AggDesc18* desc, void** instance)
    {
        if (desc->outerAt8 != nullptr)
        {
            m_Outer = static_cast<IDAComponent*>(desc->outerAt8);
            *desc->innerOutAtC = static_cast<IDAComponent*>(&m_Inner);
        }
        else
        {
            m_Outer = &m_Inner;
        }

        const Genresult engineQi =
            QueryInterface(Iids::g_Engine, (void**)(&m_Engine));
        if (engineQi < 0)
        {
            FlmFdump(FDUMP_ERROR, g_FlmFile, 0xCA, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IEngine, unable to continue.");
            return GR_GENERIC;
        }
        m_Engine->Release();

        m_System = desc->systemAt14;
        if (m_System == nullptr)
        {
            FlmFdump(FDUMP_ERROR, g_FlmFile, 0xD1, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_ISystem, unable to continue.");
            return GR_GENERIC;
        }

        *instance = this;
        return GR_OK;
    }

    Genresult CFLAppearanceBase::EngineInitialize()
    {
        if (m_System == nullptr)
            return GR_GENERIC;

        // Unwind@06700da0: retain the local library across every QI and allocation.
        struct MaterialLibraryReference
        {
            IDAComponent* library = nullptr;
            ~MaterialLibraryReference() noexcept(false)
            {
                if (library != nullptr)
                {
                    library->Release();
                    library = nullptr;
                }
            }
        } reference;
        Genresult result =
            m_System->QueryInterface(Iids::g_MaterialLibrary, (void**)(&reference.library));
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, g_FlmFile, 0x118, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IMaterialLibrary, unable to continue.");
            return GR_GENERIC;
        }

        result = m_System->QueryInterface(Iids::g_RenderPipeline8B, (void**)(&m_Pipeline));
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, g_FlmFile, 0x11E, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IRenderPipeline, unable to continue.");
            return GR_GENERIC;
        }
        // Released right after the successful QI; the raw pointer is kept.
        m_Pipeline->Release();

        result =
            m_System->QueryInterface(Iids::g_VertexBufferManager, (void**)&m_VertexBuffers);
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, g_FlmFile, 0x125, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IVertexBufferManager, unable to continue.");
            return GR_GENERIC;
        }
        m_VertexBuffers->Release();

        result =
            m_System->QueryInterface(Iids::g_TextureLibraryA, (void**)(&m_TextureLibrary));
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, g_FlmFile, 300, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_ITextureLibrary, unable to continue.");
            return GR_GENERIC;
        }
        m_TextureLibrary->Release();

        result = m_Engine->QueryInterface(Iids::g_Renderer, (void**)&m_Renderer);
        if (result < 0)
        {
            FlmFdump(FDUMP_ERROR, g_FlmFile, 0x133, "ERROR",
                     "FLAppearance: Initialize: Unable to acquire IID_IRenderer, unable to continue.");
            return GR_GENERIC;
        }
        m_Renderer->Release();

        // FUN_066FCA80's first statement (DAT_06704630 = arg). See flmaterials.h.
        g_FlmEngineOuter = m_Engine;
        CreateOverrides(reference.library);

        CCameraBlob* camera = new (std::nothrow) CCameraBlob();
        m_Scratch88 = camera;
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::SetInstanceValue(int id, void* value)
    {
        if (id == -1)
            return (Genresult)-1;
        // LAB_066fdf20: unique insert with initial null value, then assign caller value.
        g_IDValues[id] = value;
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::GetInstanceValue(int id, void** out)
    {
        if (id == -1)
            return (Genresult)-1;
        std::map<int, void*>::const_iterator found = g_IDValues.find(id);
        if (found == g_IDValues.end())
            return (Genresult)-1;
        *out = found->second;
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::RemoveInstanceValue(int key)
    {
        if (key == -1)
            return (Genresult)-1;
        g_IDValues.erase(key);
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::SetDirectionalLight(const float* first, const float* second)
    {
        // LAB_066fe1f0: flag precedes both mandatory vector reads.
        g_DirectionalLightEnabled = 1;
        CopyVec3(g_DirectionalLightDir, first);
        CopyVec3(g_DirectionalLightColor, second);
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::SetDirectionalLightEnabled(unsigned char flag)
    {
        g_DirectionalLightEnabled = flag;
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::GetOverrideMaterial(unsigned long index, void** out)
    {
        *out = g_Overrides[index];
        if (*out != nullptr)
            return GR_OK;
        return (Genresult)-1;
    }

    void CallSetPerspective(IRenderPipeline* pipeline, CCameraBlob* camera)
    {
        // Retail evaluates these virtual calls in push order, rounding each to float.
        const float farPlane = camera->GetZFar();
        const float nearPlane = camera->GetZNear();
        const float aspect = camera->GetAspect();
        const float fov = camera->GetFovYDeg();
        PipelineSetPerspective(pipeline, fov, aspect, nearPlane, farPlane);
    }

    double CameraAxisLength(const Vector* axis) // FUN_066fe480
    {
        const double x = axis->x;
        const double y = axis->y;
        const double z = axis->z;
        return std::sqrt((x * x + y * y) + z * z);
    }

    void FillLocalAxes(CCameraBlob* camera)
    {
        const int* viewport = camera->Inner()->GetViewport();
        const long width = (long)viewport[2] - (long)viewport[0];
        const float halfWidth = (float)((double)width * HALF);
        const float horizontal = (float)((double)halfWidth / camera->GetXScaleOverNear());
        const float vertical = (float)((double)horizontal / camera->GetAspect());
        Vector* right = camera->SidePlaneX();
        *right = {1.0f, 0.0f, horizontal};
        const double rightScale = (double)CAMERA_NEAR_CONST / CameraAxisLength(right);
        right->x = (float)(rightScale * right->x);
        right->y = (float)(rightScale * right->y);
        right->z = (float)(rightScale * right->z);
        Vector* up = camera->SidePlaneY();
        *up = {0.0f, 1.0f, vertical};
        const double upScale = (double)CAMERA_NEAR_CONST / CameraAxisLength(up);
        up->x = (float)(upScale * up->x);
        up->y = (float)(upScale * up->y);
        up->z = (float)(upScale * up->z);
    }

    class AppearanceRenderStateScope
    {
    public:
        explicit AppearanceRenderStateScope(IRenderPipeline* pipeline)
            : pipeline(pipeline)
        {
            PipelineGetRenderState(pipeline, D3DRS_AMBIENT, &saved);
            PipelineSetRenderState(pipeline, D3DRS_AMBIENT, (unsigned long)-1);
        }
        ~AppearanceRenderStateScope() noexcept(false) { PipelineSetRenderState(pipeline, D3DRS_AMBIENT, saved); }
    private:
        IRenderPipeline* pipeline;
        unsigned long saved;
    };

    struct ShadowTextureScope // FUN_066ff260
    {
        explicit ShadowTextureScope(ITextureLibrary2* library) : library(library), record(nullptr) {}
        ~ShadowTextureScope() noexcept(false)
        {
            if (record != nullptr)
            {
                library->ReleaseTextureRecord(record);
                record = nullptr;
            }
        }
        ITextureLibrary2* library;
        void* record;
    };

    struct ShadowRenderStateScope // FUN_066f3080
    {
        ShadowRenderStateScope(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state, unsigned long value)
            : pipeline(pipeline), state(state)
        {
            PipelineGetRenderState(pipeline, state, &saved);
            PipelineSetRenderState(pipeline, state, value);
        }
        ~ShadowRenderStateScope() noexcept(false) { PipelineSetRenderState(pipeline, state, saved); }
        IRenderPipeline* pipeline;
        D3DRENDERSTATETYPE state;
        unsigned long saved;
    };

    struct ShadowInterfacesScope
    {
        ShadowInterfacesScope(IRenderPipeline* pipeline, IVertexBufferManager* manager)
            : pipeline(pipeline), manager(manager)
        {
            if (pipeline != nullptr)
                pipeline->AddRef();
            if (manager != nullptr)
                manager->AddRef();
        }
        ~ShadowInterfacesScope() noexcept(false)
        {
            if (pipeline != nullptr)
            {
                pipeline->Release();
                pipeline = nullptr;
            }
            if (manager != nullptr)
            {
                manager->Release();
                manager = nullptr;
            }
        }
        IRenderPipeline* pipeline;
        IVertexBufferManager* manager;
    };

    struct ShadowInstance
    {
        InstanceIndex id;
        float radius;
    };

    struct ShadowCorner
    {
        float x;
        float y;
        float z;
        unsigned long color;
        float u;
        float v;
    };

    struct ShadowVertWriter
    {
        char* xyz;
        char* color;
        char* uv;
        int stride;
        int written;
        int maxVerts;
        unsigned long colorValue;
        float u;
        float v;
        unsigned long expanderCount;
        ShadowCorner saved[2];
    };

    void ShadowWriterReset(ShadowVertWriter* writer, char* dest, int maxVerts, unsigned long fvf)
    {
        writer->xyz = dest;
        const unsigned long positionBytes = (fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4 ? 28 :
            ((fvf & D3DFVF_XYZRHW) != 0 ? 16 : ((fvf & D3DFVF_XYZ) != 0 ? 12 : 0));
        const unsigned long normalBytes = (fvf & D3DFVF_NORMAL) != 0 ? 12 : 0;
        const unsigned long colorBytes = ((fvf & D3DFVF_DIFFUSE) != 0 ? 4 : 0) + ((fvf & D3DFVF_SPECULAR) != 0 ? 4 : 0);
        unsigned long textureBytes = 0;
        for (unsigned long index = 0; index < ((fvf >> 8) & 15); ++index)
        {
            const unsigned long lane = (fvf >> ((16 + index * 2) & 31)) & 3;
            textureBytes += lane == D3DFVF_TEXTUREFORMAT2 ? 8 : (lane == D3DFVF_TEXTUREFORMAT3 ? 12 : (lane == D3DFVF_TEXTUREFORMAT4 ? 16 : 4));
        }
        writer->color = dest + positionBytes + normalBytes;
        writer->uv = dest + positionBytes + normalBytes + colorBytes;
        writer->stride = (int)(positionBytes + normalBytes + colorBytes + textureBytes);
        writer->written = 0;
        writer->maxVerts = maxVerts;
        writer->colorValue = 0xFFFFFFFF;
        writer->u = 0.0f;
        writer->v = 0.0f;
        writer->expanderCount = 0;
    }

    void ShadowWriterRaw(ShadowVertWriter* writer, const ShadowCorner* corner)
    {
        float* xyz = (float*)writer->xyz;
        xyz[0] = corner->x;
        xyz[1] = corner->y;
        xyz[2] = corner->z;
        writer->xyz += writer->stride;
        *(unsigned long*)writer->color = corner->color;
        writer->color += writer->stride;
        float* uv = (float*)writer->uv;
        uv[0] = corner->u;
        uv[1] = corner->v;
        writer->uv += writer->stride;
        writer->written += 1;
    }

    // FUN_066FF460 + bit4 expander: 4 corners → 6-vert triangle list (0,1,2)+(3,0,2).
    void ShadowWriterEmit(ShadowVertWriter* writer, float x, float y, float z)
    {
        ShadowCorner corner;
        corner.x = x;
        corner.y = y;
        corner.z = z;
        corner.color = writer->colorValue;
        corner.u = writer->u;
        corner.v = writer->v;
        ShadowWriterRaw(writer, &corner);
        const unsigned long index = writer->expanderCount;
        if ((index & 1) == 0)
            writer->saved[index >> 1] = corner;
        writer->expanderCount = index + 1;
        if (writer->expanderCount > 3)
        {
            writer->expanderCount = 0;
            ShadowWriterRaw(writer, &writer->saved[0]);
            ShadowWriterRaw(writer, &writer->saved[1]);
        }
    }

    Genresult DrawShadowLike(CFLAppearanceBase* appearance, unsigned char fadeAlpha, unsigned char scaleQuad,
                             unsigned char addExtent, unsigned char useBounds, void* a, void* b, void* c,
                             void* d)
    {
        (void)d;
        unsigned long ability = 0;
        PipelineQueryDeviceAbility(appearance->m_Pipeline, Render::DEVICE_ABILITY_DEPTH_BIAS, &ability);
        if (ability == 0)
            return (Genresult)-1;
        const int instanceCount = (int)((unsigned long)(c));
        if (instanceCount == 0)
            return GR_OK;

        ShadowTextureScope texture(appearance->m_TextureLibrary);
        unsigned long handle = 0;
        unsigned long crc[2] = {(unsigned long)("efxshadow"), DACOM_CRC::GetCRC32("efxshadow")};
        const Genresult found = texture.library->FindTextureByCRC(crc, &texture.record);
        if (found < 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  "E:\\FL\\Scratch\\Source\\FLMaterials\\shadows_inl.h", 0x24,
                  "couldnt find texture 'efxshadow' (from efx.txm?)");
        }
        else
        {
            unsigned long frame[5];
            if (texture.library->GetTextureFrame(texture.record, 0, frame) >= 0)
                handle = frame[0];
        }
        if (handle == 0)
            return (Genresult)-1;

        PipelineApplyRsTable(appearance->m_Pipeline, g_ShadowDrawRs);
        PipelineSetModelview(appearance->m_Pipeline, (const float*)(static_cast<ICamera*>(a))->GetViewTransform());
        ShadowRenderStateScope depthFunction(appearance->m_Pipeline, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        ShadowRenderStateScope cullMode(appearance->m_Pipeline, D3DRS_CULLMODE, D3DCULL_NONE);
        ShadowRenderStateScope depthBias(appearance->m_Pipeline, D3DRS_ZBIAS, 4);
        ShadowRenderStateScope depthWrite(appearance->m_Pipeline, D3DRS_ZWRITEENABLE, FALSE);
        PipelineSetTextureStageState(appearance->m_Pipeline, 0, D3DTSS_TEXCOORDINDEX, 0);
        PipelineSetTextureStageTexture(appearance->m_Pipeline, 0, handle);
        PipelineApplyTssTable(appearance->m_Pipeline, 0, g_ShadowDrawTss0);
        PipelineApplyTssTable(appearance->m_Pipeline, 1, g_ShadowDrawTss1);

        ShadowInterfacesScope interfaces(appearance->m_Pipeline, appearance->m_VertexBuffers);
        const unsigned long quadVertsBits = (unsigned long)instanceCount * 4;
        const int quadVerts = (int)quadVertsBits;
        const unsigned long lockCount = quadVertsBits + (unsigned long)(quadVerts / 4) * 2;
        if (quadVerts == 0)
            return GR_OK;

        VertexMemoryLock lockOut = {{nullptr, SHADOW_FVF, 0}, nullptr};
        if (interfaces.manager->LockVertexMemory(SHADOW_FVF, lockCount, &lockOut) == GR_OK)
        {
            ShadowVertWriter writer;
            ShadowWriterReset(&writer, (char*)lockOut.vertices, (int)lockCount, lockOut.listing.fvf);
            const ShadowInstance* instances = static_cast<const ShadowInstance*>(b);
            for (int index = 0; index < instanceCount; ++index)
            {
                IEngine* engine = appearance->m_Engine;
                const Transform* transform = engine->GetInstanceTransform(instances[index].id);
                float posX = transform->translation.x;
                float posY = transform->translation.y;
                float posZ = transform->translation.z;
                ArchetypeIndex archetype = engine->GetInstanceArchetype(instances[index].id);
                engine->ReleaseHandle(archetype);
                float extents[6];
                bool usedFallback = true;
                if (useBounds != 0 && archetype != INVALID_ARCHETYPE_INDEX)
                    usedFallback = appearance->m_Renderer->GetBounds(archetype, 1.0f, extents) < 0;
                if (usedFallback)
                {
                    extents[0] = SHADOW_EXTENT_X;
                    extents[1] = -SHADOW_EXTENT_X;
                    extents[2] = 0.0f;
                    extents[3] = SHADOW_EXTENT_ADD;
                    extents[4] = SHADOW_EXTENT_Z;
                    extents[5] = -SHADOW_EXTENT_Z;
                    const float offsetX = (float)((double)SHADOW_Z_BIAS * transform->rotation.e[0][2]);
                    const float offsetY = (float)((double)SHADOW_Z_BIAS * transform->rotation.e[1][2]);
                    const float offsetZ = (float)((double)SHADOW_Z_BIAS * transform->rotation.e[2][2]);
                    posX = (float)((double)offsetX + posX);
                    posY = (float)((double)offsetY + posY);
                    posZ = (float)((double)offsetZ + posZ);
                }
                float radius = instances[index].radius;
                if (addExtent != 0)
                    radius = (float)((double)radius + extents[3]);
                double fade = (double)posY - radius;
                // Unordered is kept; only negative becomes zero.
                if (fade < 0.0)
                    fade = 0.0;
                if (g_ShadowFadeForce != 0)
                    fade = SHADOW_FADE_FORCE;
                // Skips only ordered-greater values.
                if (fade > SHADOW_FADE_RANGE)
                    continue;
                fade /= SHADOW_FADE_RANGE;
                if (scaleQuad != 0)
                    g_ShadowQuadScale = (float)((fade * fade) * SHADOW_FADE_QUAD + SHADOW_SCALE_BIAS);
                double alpha = SHADOW_ALPHA_CONST;
                if (fadeAlpha != 0)
                {
                    alpha = (double)SHADOW_ALPHA_SUB - fade;
                    // Negative skips; <= 1 and unordered are kept.
                    if (alpha < 0.0)
                        continue;
                    if (alpha > 1.0)
                        alpha = 1.0;
                }
                // Skips <= 0 and unordered.
                if (!(alpha > 0.0))
                    continue;
                const int colorByte = (int)((alpha * alpha) * SHADOW_COLOR_SCALE);
                writer.colorValue = ((unsigned long)colorByte << 24) | 0x00FFFFFF;
                const double angle = std::atan2((double)transform->rotation.e[0][2], (double)transform->rotation.e[2][2]);
                const double sinA = std::sin(angle) * g_ShadowQuadScale;
                const double cosA = std::cos(angle) * g_ShadowQuadScale;
                const double widthX = (double)extents[0] - extents[1];
                const float widthZ = (float)((double)extents[4] - extents[5]);
                const float centerX = (float)((0.5 * widthX + extents[1]) + posX);
                const float centerZ = (float)(((double)widthZ * 0.5 + extents[5]) + posZ);
                const float hx = (float)(widthX * cosA);
                const float hy = (float)(widthX * sinA);
                const float zx = (float)((double)widthZ * cosA);
                const float zy = (float)((double)widthZ * sinA);
                const float left = (float)((double)centerX - hx);
                writer.u = 0.0f;
                writer.v = 0.0f;
                ShadowWriterEmit(&writer, (float)((double)left + zy), radius,
                    (float)(((double)zx + hy) + centerZ));
                writer.u = 0.0f;
                writer.v = 1.0f;
                ShadowWriterEmit(&writer, (float)((double)left - zy), radius,
                    (float)(((double)hy + centerZ) - zx));
                const double back = (double)centerZ - hy;
                const float backStored = (float)back;
                writer.u = 1.0f;
                writer.v = 1.0f;
                ShadowWriterEmit(&writer, (float)(((double)hx + centerX) - zy), radius,
                    (float)(back - zx));
                writer.u = 1.0f;
                writer.v = 0.0f;
                ShadowWriterEmit(&writer, (float)(((double)zy + hx) + centerX), radius,
                    (float)((double)backStored + zx));
            }
            interfaces.manager->UnlockVertexMemory(&lockOut);
            if (writer.written != 0)
                PipelineDrawPrimitiveVB(interfaces.pipeline, D3DPT_TRIANGLELIST, lockOut.listing.vertexBuffer, lockOut.listing.baseVertex,
                    (unsigned long)writer.written, nullptr);
        }
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::DrawBackdrop(void* a, InstanceIndex extra)
    {
        if (m_Renderer == nullptr)
            return GR_OK;
        CCameraBlob* camera = m_Scratch88;
        IDAComponent* const override = g_Overrides[5];
        camera->BindArg(a, 1, 0);
        CallSetPerspective(m_Pipeline, camera);
        FillLocalAxes(camera);
        if (camera->OwnTransform() != 0)
        {
            const Vector translation = {};
            camera->SetOrientationAndTranslation((const float*)(static_cast<ICamera*>(a))->GetOrientation(), &translation);
            float inverse[12];
            camera->BuildInverseTransform(inverse);
            float* dest = camera->ViewTransform();
            for (int index = 0; index < 12; ++index)
                dest[index] = inverse[index];
        }
        // LAB_066fe41c: Inst is the second argument, Extra is the Backdrop override.
        IRenderer2* const renderer = m_Renderer;
        camera = m_Scratch88;
        renderer->RenderInstance(camera, extra, 1.0f, 0, nullptr, override);
        camera = m_Scratch88;
        if (camera->BackdropClip() != 0)
        {
            camera->SetBackdropClip(0);
            CallSetPerspective(m_Pipeline, camera);
        }
        camera->ClearArg();
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::DrawStarsphere(void* a, InstanceIndex extra)
    {
        if (m_Renderer == nullptr)
            return GR_OK;
        // The pipeline (+0x14) is used with no null test, as in retail.
        AppearanceRenderStateScope savedState(m_Pipeline);
        IDAComponent* const override = g_Overrides[6];
        CCameraBlob* camera = m_Scratch88;
        camera->BindArg(a, 0, 1);
        {
            const float* orientation = (const float*)(static_cast<ICamera*>(a))->GetOrientation();
            Vector translation = {};
            camera->SetOrientationAndTranslation(orientation, &translation);
            float inverse[12];
            camera->BuildInverseTransform(inverse);
            float* dest = camera->ViewTransform();
            for (int index = 0; index < 12; ++index)
                dest[index] = inverse[index];
        }
        // LAB_066fe667: Inst is the second argument, Extra is the Starsphere override.
        IRenderer2* const renderer = m_Renderer;
        camera = m_Scratch88;
        renderer->RenderInstance(camera, extra, 1.0f, DRAW_KEEP_CURRENT, nullptr, override);
        camera = m_Scratch88;
        if (camera->BackdropClip() != 0)
        {
            camera->SetBackdropClip(0);
            CallSetPerspective(m_Pipeline, camera);
        }
        camera->ClearArg();
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::DrawFadingShadows(void* a, void* b, void* c, void* d)
    {
        DrawShadowLike(this, g_FadingShadowFadeAlpha, g_FadingShadowScaleQuad, g_FadingShadowAddExtent, g_FadingShadowUseBounds, a, b, c, d);
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::DrawFixedShadows(void* a, void* b, void* c, void* d)
    {
        DrawShadowLike(this, g_FixedShadowFadeAlpha, g_FixedShadowScaleQuad, g_FixedShadowAddExtent, g_FixedShadowUseBounds, a, b, c, d);
        return GR_OK;
    }

    Genresult DACOM_API CFLAppearanceBase::CountVisibleGeometry(void* a, InstanceIndex b, void* c)
    {
        void* visible = nullptr;
        const Genresult got = GetOverrideMaterial(8, &visible);
        if (got < 0)
            return GR_OK;
        FlmVisibleCounterReset();
        // FUN_066ff620: both renderer and result destination are mandatory.
        m_Renderer->RenderInstance(a, b, 1.0f, DRAW_KEEP_CURRENT, nullptr, visible);
        FlmVisibleCounterCopy((unsigned long*)c);
        return GR_OK;
    }
}

CI3DMathEngine* FlmCreateMathEngine() // FUN_067006d0, shared by all three retail callers
{
    MathDesc desc = {0x0C, g_Name3DMathEngine, nullptr};
    ICOManager* manager = DACOM_Acquire();
    void* created = nullptr;
    manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &created);
    return static_cast<CI3DMathEngine*>(created);
}

IEngine* g_FlmEngineOuter = nullptr;

bool FlmLookupIDValue(int id, void** out)
{
    if (id == -1)
        return false;
    std::map<int, void*>::const_iterator found = g_IDValues.find(id);
    if (found == g_IDValues.end())
        return false;
    *out = found->second;
    return true;
}

Genresult FlmCreateAppearanceInstance(AggDesc18* desc, void** instance)
{
    CFLAppearance* appearance = new (std::nothrow) CFLAppearance();
    if (appearance == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    const Genresult result = appearance->FinishCreate(desc, instance);
    if (result >= 0)
        return result;

    // LAB_066fd92a: clear published inner before base destruction callbacks.
    if (desc->innerOutAtC != nullptr)
        *desc->innerOutAtC = nullptr;
    delete appearance;
    *instance = nullptr;
    return result;
}
