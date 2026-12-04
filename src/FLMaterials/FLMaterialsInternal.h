// Declarations of the Freelancer game materials: CMaterialImpl, the base every flmaterials
// material shares, the fifteen material classes derived from it (nomad, HUD icon and animation,
// glass, cloak, wire, shadow, backdrop, env map, planet water and others), and the aggregation
// wrapper CFlmMaterialObject.
//
// Retail: flmaterials.dll, FLMaterials\FLMaterials.cpp and libs\include\IMaterialImpl.h.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IBatchedMaterial.h"
#include "Render/IMaterial.h"
#include "Render/IFLAppearance.h"
#include "Render/RenderPipeline.h"
#include "Render/IMesh.h"
#include "Shading/Shading.h"

struct IEngine;

// Registration uses this opaque token; callers remove const explicitly.
static const void* g_RegisterPriority = (void*)0x80000000;

static const char* const g_NameGlassMaterial = "GlassMaterial";
static const char* const g_NameHighGlassMaterial = "HighGlassMaterial";
static const char* const g_NameGFGlassMaterial = "GFGlassMaterial";
static const char* const g_NameNomadMaterial = "NomadMaterial";
static const char* const g_NameNomadNoBendy = "NomadMaterialNoBendy";
static const char* const g_NameBackdropMaterial = "BackdropMaterial";
static const char* const g_NameStarsphereMaterial = "StarsphereMaterial";
static const char* const g_NameHUDIconMaterial = "HUDIconMaterial";
static const char* const g_NameHUDAnimMaterial = "HUDAnimMaterial";
static const char* const g_NameColorizeMaterial = "ColorizeMaterial";
static const char* const g_NameCloakMaterial = "CloakMaterial";
static const char* const g_NameWireMaterial = "WireMaterial";
static const char* const g_NameWireMaterial2 = "WireMaterial2";
static const char* const g_NameExclusionZoneMaterial = "ExclusionZoneMaterial";
static const char* const g_NameEnvMapMaterial = "EnvMapMaterial";
static const char* const g_NameShadowMaterial = "ShadowMaterial";
static const char* const g_NameEngineGlowMaterial = "EngineGlowMaterial";
static const char* const g_NameVisibleCounterMaterial = "VisibleCounterMaterial";
static const char* const g_NamePlanetWaterMaterial = "PlanetWaterMaterial";
static const char* const g_NameFLAppearance = "FLAppearance";

void FlmFdump(int flags, const char* file, int line, const char* kind, const char* message);

Genresult FlmCreateAppearanceInstance(AggDesc18* desc, void** instance);

// VisibleCounter slot 10 / IFLAppearance slot 13 (DAT_067045B4 / B8 / BC).
extern unsigned long g_VisibleCounterA;
extern unsigned long g_VisibleCounterB;
extern unsigned long g_VisibleCounterC;
void FlmVisibleCounterReset();
void FlmVisibleCounterCopy(unsigned long* out3);

// Borrowed engine outer component cached by g_FLAppearance initialization.
extern IEngine* g_FlmEngineOuter;

// Look up the root-instance fade value; leave Out untouched on a miss.
bool FlmLookupIDValue(int id, void** out);


// The part every flmaterials material shares (retail 0x68 bytes, base vtable 06701428; the same
// layout as Shading's material base). The fifteen material classes derive from it, add their
// own members from +0x68, and CFlmMaterialObject<> appends the aggregation tail. A virtual a
// class does not override is the body retail's vtables share.
class CMaterialImpl : public IMaterial
{
public:
    // The nondelegating controller at the end of every material object.
    class CInner final : public IDAComponent
    {
    public:
        explicit CInner(CMaterialImpl* owner) : m_RefCount(1), m_Owner(owner) {}
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
        unsigned long m_RefCount;
        CMaterialImpl* m_Owner;
    };

    Genresult DACOM_API Initialize(IDAComponent* outer) override;                  // 066f1210
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;             // 066f13e0
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;                 // 066f14f0
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // 066f15d0
    Genresult DACOM_API ResolveTextures(float delta) override;                     // LAB_066f1610
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // 066f3330
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_066f3370
    Genresult DACOM_API SetName(const char* name) override;                        // LAB_066f1670
    Genresult DACOM_API GetName(char* out, unsigned long size) override;
    Genresult DACOM_API CopyClassName(char* out, unsigned long size) override;
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f2d80
    Genresult DACOM_API GetParameterCount(unsigned long* outCount) override;
    Genresult DACOM_API GetParameterDescriptor(unsigned long index, void* outDesc) override;
    Genresult DACOM_API GetParameterValue(unsigned long index, void* inOutDesc) override;
    Genresult DACOM_API SetParameterValue(unsigned long index, void* value) override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // 066fad90
    Genresult __thiscall ApplyInitialRenderStates(void* arg) override;             // 066fad90
    Genresult __thiscall Setup() override;                                         // 066f1da0
    bool __thiscall ValueWithinDeclaredRange(unsigned long index, void* entry, void* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override; // 066f2ad0
    // FUN_066f1fc0 / FUN_066f24a0: one declared parameter loaded from / saved to the file system.
    bool LoadDeclaredParameter(IFileSystem* fileSystem, unsigned char* entry, unsigned long index);
    bool SaveParameterToFileSystem(IFileSystem* fileSystem, const unsigned char* entry, unsigned long index);
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // FUN_066F2CD0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 066fad90

protected:
    CMaterialImpl();
    ~CMaterialImpl() noexcept(false);

    void ReleaseMaterialResources();
    void SeedWhiteMaterialBlock();
    void RecomputeOpacityFlags();
    void TeardownCandidateIgnoringResult(MaterialSubmitContext* context);
    Genresult SubmitCandidateGeometry(MaterialSubmitContext* context, unsigned long primType,
                                     unsigned long start, unsigned long count,
                                     unsigned long ibStart, unsigned long indexSpan,
                                     unsigned long flags);
    void ApplyTssFromTextureBlock(unsigned long stage, const unsigned long* block);
    unsigned long TextureHandleAt(const unsigned long* block) const;
    bool ContextWantsColorVertex(MaterialSubmitContext* context) const;
    float GetDiffuseAlpha() const;

    IRenderPipeline* m_Pipeline;                  // +4
    ITextureLibrary2* m_TextureLibrary;           // +8   borrowed from the outer component
    IVertexBufferManager* m_VertexBufferManager;  // +C
    IRPDraw* m_RpDraw;                            // +10
    char* m_InstanceName;                         // +14  owned, lowercase, at most 64 bytes
    unsigned long* m_TextureBlock;                // +18  0x2C-byte texture records
    unsigned long m_TextureVerifyCount;           // +1C  number of texture records
    float m_MaterialBlock[17];                    // +20
    // +0x64: alpha-blended draw (diffuse alpha below the threshold, or a texture with more than
    // one alpha bit); selects the blend RS tables and render flag 2.
    unsigned char m_AlphaBlend;
    // +0x65: the texture's format has a 1-bit alpha (descriptor +0x38 == 1).
    unsigned char m_OneBitAlpha;
};
static_assert(sizeof(CMaterialImpl) == 0x68, "the common material part is 0x68 bytes");

// CGenericPropertyMaterial parameter ids (the rows of its property schema).
enum GenericPropertyParam
{
    GENERIC_PROPERTY_AMBIENT = 0,
    GENERIC_PROPERTY_DIFFUSE = 1,
    GENERIC_PROPERTY_EMISSIVE = 2,
    GENERIC_PROPERTY_SPECULAR = 3,
    GENERIC_PROPERTY_SPECULAR_POWER = 4,
    GENERIC_PROPERTY_OPACITY = 5,
    GENERIC_PROPERTY_TEXTURE_NAME = 6,
    GENERIC_PROPERTY_TEXTURE_WRAP = 7,
    GENERIC_PROPERTY_TEXTURE_ADDRESS_U = 8,
    GENERIC_PROPERTY_TEXTURE_ADDRESS_V = 9,
};

// The seven classes whose GetParameterAddress is retail's shared 066f7f70 map.
class CGenericPropertyMaterial : public CMaterialImpl
{
public:
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 066f7f70
};

// "BackdropMaterial" / "StarsphereMaterial" (object vtable 067010e0).
class CBackdropMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f2da0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // 066f2e30
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066f2ec0
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // 066f2cf0

protected:
    CBackdropMaterial();
    Genresult TeardownBackdrop(MaterialSubmitContext* context);
    Genresult DrawBackdrop(MaterialSubmitContext* context, unsigned long prim, unsigned long start, unsigned long count,
                           unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

    unsigned char m_Backdrop;              // +68  1 for g_BackdropMaterial, 0 for g_StarsphereMaterial
    unsigned char m_BackdropNameMatchCopy; // +69  the same predicate, stored twice
};

// "CloakMaterial" (object vtable 06701578).
class CCloakMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // 066f4000
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f4010
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // LAB_066f42e0
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066f4220
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f3ff0
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066f37d0
};

// CColorizeMaterial parameter ids: the generic rows, then the "flcopt" options dword.
enum ColorizeParam
{
    COLORIZE_AMBIENT = 0,
    COLORIZE_DIFFUSE = 1,
    COLORIZE_EMISSIVE = 2,
    COLORIZE_SPECULAR = 3,
    COLORIZE_SPECULAR_POWER = 4,
    COLORIZE_OPACITY = 5,
    COLORIZE_TEXTURE_NAME = 6,
    COLORIZE_TEXTURE_WRAP = 7,
    COLORIZE_TEXTURE_ADDRESS_U = 8,
    COLORIZE_TEXTURE_ADDRESS_V = 9,
    COLORIZE_OPTIONS = 10,
};

// "ColorizeMaterial" (object vtable 067017c0).
class CColorizeMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // 066f4000
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f4d20
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // LAB_066f5010
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f4a90
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override; // 066f4ad0
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066f4680
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 066f4a00

protected:
    CColorizeMaterial();

    float m_ColorizeExtraW;               // +68  alpha component: render flags and base opacity
    unsigned long m_ColorizeOptionsFlags; // +6C  raw "Options" flags word
};

// "EngineGlowMaterial" (object vtable 06701900).
class CEngineGlowMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // 066f5700
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f5760
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f56e0
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // 066f6a40
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066f5370

protected:
    CEngineGlowMaterial();

    unsigned long m_Unread68; // +68  zeroed by InitializeFromDescriptor, never read. TODO: meaning unknown.
    // Retail's object is 0x80 bytes with a dword at +6C that nothing zeroes, reads or writes; the
    // port leaves it out (object 0x7C).
};

// "EnvMapMaterial" (object vtable 06701a58).
class CEnvMapMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f5af0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // 066f6240
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066f5dc0
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f56e0
    const char* __thiscall ClassName() override;

protected:
    CEnvMapMaterial();
    ~CEnvMapMaterial() noexcept(false);                                             // FUN_066f6450

    unsigned long m_EnvMapTextureRecord;  // +68  retained texture record
    unsigned long m_EnvMapFlag;
    unsigned long m_EnvMapResolvedHandle; // stage texture handle resolved by Bind and reused by Submit
    unsigned long m_EnvMapTexNameCRC;     // CRC of the texture name retained in m_EnvMapTextureRecord
};

// "ExclusionZoneMaterial" (object vtable 06701c78).
class CExclusionZoneMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f6a60
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066f6b40
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f8010
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // 066f6a40
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066f66e0

protected:
    CExclusionZoneMaterial();

    unsigned long m_Unread68; // +68  zeroed by InitializeFromDescriptor, never read. TODO: meaning unknown.
};

// "GlassMaterial" / "HighGlassMaterial" / "GFGlassMaterial" (object vtable 06701e20).
class CGlassMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f7500
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066f7640
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066f7190
};

// "HUDIconMaterial" (object vtable 06701fb8).
class CHUDIconMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f8030
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f8010
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066f7c10
};

// CNomadMaterial parameter ids: diffuse colour, diffuse texture, then the "nt" texture.
enum NomadParam
{
    NOMAD_DIFFUSE = 0,
    NOMAD_DIFFUSE_TEXTURE_NAME = 1,
    NOMAD_DIFFUSE_TEXTURE_WRAP = 2,
    NOMAD_DIFFUSE_TEXTURE_ADDRESS_U = 3,
    NOMAD_DIFFUSE_TEXTURE_ADDRESS_V = 4,
    NOMAD_NOMAD_TEXTURE_NAME = 5,
    NOMAD_NOMAD_TEXTURE_WRAP = 6,
    NOMAD_NOMAD_TEXTURE_ADDRESS_U = 7,
    NOMAD_NOMAD_TEXTURE_ADDRESS_V = 8,
};

// "NomadMaterial" / "NomadMaterialNoBendy" (object vtable 06702160).
class CNomadMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // 066f8bf0
    Genresult DACOM_API ResolveTextures(float delta) override;                     // 066f88b0
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f8940
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // 066f8bd0
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066f8c50
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f8930
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // 066f8840
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066f84a0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 066f87a0

protected:
    CNomadMaterial();

    // +68: seconds accumulated by ResolveTextures only for the bendy variant; no reader in the port.
    float m_NomadBendElapsed;
    // +6C: seconds accumulated by ResolveTextures; drives the second texture's phase in Submit.
    float m_NomadElapsed;
    // +70: 0 for "NomadMaterialNoBendy" (InitializeFromDescriptor 066f8887; ResolveTextures reads it).
    unsigned char m_NomadRegular;
    // +71: the second texture is used (set by InitializeFromDescriptor and ApplyVerify, read by
    // Bind 066f898c and Submit 066f8d20).
    unsigned char m_SecondTexture;
    float m_NomadDiffuseColor[3];  // +74  property 0, "Diffuse Color"
    // Retail has a dword at +80 that nothing accesses; the port leaves it out (object 0x94,
    // retail 0x98).
    unsigned long m_StageCounter;  // +80 (retail +84)
};

// "PlanetWaterMaterial" (object vtable 067023d8).
class CPlanetWaterMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // 066f9c00
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f9cd0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // 066f9e50
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // FUN_066f9ea0
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066f9890

protected:
    CPlanetWaterMaterial();
    ~CPlanetWaterMaterial() noexcept(false);                                        // 066fa160

    IImaInstance* m_MatAnim; // +68
};

// "ShadowMaterial" (object vtable 067024e0).
class CShadowMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066fa3f0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // 066fa530
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066fa5c0
    const char* __thiscall ClassName() override;

protected:
    CShadowMaterial();
    ~CShadowMaterial() noexcept(false);                                             // 066faad0
    Genresult ShadowCandidateDispatch(MaterialSubmitContext* context);
    Genresult DrawShadow(MaterialSubmitContext* context, unsigned long prim, unsigned long start, unsigned long count,
                         unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

    unsigned long m_ShadowLayerCount;         // +68  candidate layer count
    ITextureLibrary2* m_ShadowTextureLibrary; // +6C  borrowed
    unsigned long m_ShadowResolvedHandle;     // +70  pipeline texture
    void* m_ShadowTextureRecord;              // +74  retained
    bool m_ShadowTextureInitialized;         // +78  one-shot lookup
};

// "VisibleCounterMaterial" (object vtable 06702628).
class CVisibleCounterMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066fadb0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // 066fadb0
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_066FADC0
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f56e0
    const char* __thiscall ClassName() override;
};

// "WireMaterial" (object vtable 06702788).
class CWireMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066fb490
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066fb540
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066fb1e0
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // 066fb1b0
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override; // 066fb1f0
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066fb090
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 066fbe40

protected:
    CWireMaterial();

    float m_WireColorR;             // +68  RGBA, initially white
    float m_WireColorG;
    float m_WireColorB;
    float m_WireColorA;
    unsigned long m_WireColorARGB;  // +78
    unsigned long m_WireGroupIndex; // +7C  cached facegroup cursor; group zero is retried once
};

// "WireMaterial2" (object vtable 06702900).
class CWire2Material : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // 066fc0d0
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 066f32e0
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 066fc150
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066fb1e0
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // 066fbe60
    Genresult __thiscall ApplyInitialRenderStates(void* arg) override;             // 066fc060
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override; // 066fbe90
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066fbd20
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 066fbe40

protected:
    CWire2Material();

    float m_WireColorR;               // +68  RGBA, initially white
    float m_WireColorG;
    float m_WireColorB;
    float m_WireColorA;
    unsigned long m_WireColorARGB;    // +78
    unsigned long m_WireColorRGB555;  // +7C  reduced RGB for the shifted duplicate points
    unsigned long m_WireGroupIndex;   // +80  cached facegroup cursor; group zero is retried once
};

// "HUDAnimMaterial" (object vtable 06703158).
class CHUDAnimMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Initialize(IDAComponent* outer) override;                  // LAB_066ffee0
    Genresult DACOM_API ResolveTextures(float delta) override;                     // LAB_066fff20
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // 06700070
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // 06700200
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06700260
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 066f56e0
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 066ffb70

protected:
    CHUDAnimMaterial();
    ~CHUDAnimMaterial() noexcept(false);                                            // 06700590

    IImaInstance* m_MatAnim;             // +68
    // The object is 0x84 bytes; the order of the two members below is not verified.
    unsigned long m_HUDAnimFlag;
    IMaterialLibrary* m_MaterialLibrary; // borrowed from the outer container
};

// The complete object retail allocates: the material class, then the aggregation tail
// {controlling outer, inner controller}.
template <class ImplType>
class CFlmMaterialObject final : public ImplType
{
public:
    CFlmMaterialObject() : m_ControllingOuter(&m_Inner), m_Inner(this) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        // LAB_066f51c0: the public face always delegates to its controlling outer.
        return m_ControllingOuter->QueryInterface(iid, out);
    }
    unsigned long DACOM_API AddRef() override { return m_ControllingOuter->AddRef(); }   // LAB_066f58f0
    unsigned long DACOM_API Release() override { return m_ControllingOuter->Release(); } // LAB_066f5900
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override
    {
        return m_Inner.QueryInterface(iid, out);
    }
    unsigned long DACOM_API InnerAddRef() override { return m_Inner.AddRef(); }
    unsigned long DACOM_API InnerRelease() override { return m_Inner.Release(); }

    // Inlined into every retail CreateInstance (066f52cb in EngineGlow's): the controller is
    // installed before Slot22.
    void ConfigureAggregation(AggDesc14* desc)
    {
        m_ControllingOuter = desc->outer;
        if (m_ControllingOuter == nullptr)
            m_ControllingOuter = &m_Inner;
        else
            *desc->innerOut = &m_Inner;
    }

    void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override
    {
        // Destruction runs once; bit 0 selects deallocation. Return the original address.
        void* storage = this;
        this->~CFlmMaterialObject();
        if ((deleteFlag & 1) != 0)
            ::operator delete(storage);
        return storage;
    }

    IDAComponent* m_ControllingOuter;
    CMaterialImpl::CInner m_Inner;
};

// Object sizes are the operator_new arguments of the fifteen retail CreateInstance bodies.
static_assert(sizeof(CFlmMaterialObject<CBackdropMaterial>) == 0x7C, "BackdropMaterial");
static_assert(sizeof(CFlmMaterialObject<CCloakMaterial>) == 0x78, "CloakMaterial");
static_assert(sizeof(CFlmMaterialObject<CColorizeMaterial>) == 0x80, "ColorizeMaterial");
static_assert(sizeof(CFlmMaterialObject<CEngineGlowMaterial>) == 0x7C, "EngineGlowMaterial (retail 0x80)");
static_assert(sizeof(CFlmMaterialObject<CEnvMapMaterial>) == 0x88, "EnvMapMaterial");
static_assert(sizeof(CFlmMaterialObject<CExclusionZoneMaterial>) == 0x7C, "ExclusionZoneMaterial");
static_assert(sizeof(CFlmMaterialObject<CGlassMaterial>) == 0x78, "GlassMaterial");
static_assert(sizeof(CFlmMaterialObject<CHUDIconMaterial>) == 0x78, "HUDIconMaterial");
static_assert(sizeof(CFlmMaterialObject<CNomadMaterial>) == 0x94, "NomadMaterial (retail 0x98)");
static_assert(sizeof(CFlmMaterialObject<CPlanetWaterMaterial>) == 0x7C, "PlanetWaterMaterial");
static_assert(sizeof(CFlmMaterialObject<CShadowMaterial>) == 0x8C, "ShadowMaterial");
static_assert(sizeof(CFlmMaterialObject<CVisibleCounterMaterial>) == 0x78, "VisibleCounterMaterial");
static_assert(sizeof(CFlmMaterialObject<CWireMaterial>) == 0x90, "WireMaterial");
static_assert(sizeof(CFlmMaterialObject<CWire2Material>) == 0x94, "WireMaterial2");
static_assert(sizeof(CFlmMaterialObject<CHUDAnimMaterial>) == 0x84, "HUDAnimMaterial");

// Helpers of the material sources (MaterialImpl.cpp, FLMaterialClasses.cpp, Wire2Material.cpp)
// that more than one of them uses.

// DAT_067016D8 = double 1.0.
const double CLOAK_COLORIZE_THRESHOLD = 1.0;

// The low byte of component * 255, without clamp (FLM_WIRE_COLOR_SCALE in FLMaterialClasses.cpp).
unsigned char FlmWireColorByte(float component);

// Size of one declared property descriptor.
const int FLM_PARAM_DESC_SIZE = 0x4C;

// Size of one per-instance texture verification record.
const unsigned long FLM_TEXTURE_VERIFY_ENTRY_SIZE = 0x2C;

// Colorize declared property descriptor; some fields are type-dependent.
struct FlmMaterialParamDesc
{
    unsigned long m_Path; // EntryFlags for the U/V address-mode entries, else 0
    const char* m_ShortTag;
    const char* m_Name;
    const char* m_Metadata; // "" (067016d4), or "flcopt" for Colorize Options
    unsigned long m_Type0;
    unsigned long m_Value0[4];
    unsigned long m_Type1;
    unsigned long m_Value1[4];
    unsigned long m_Type2;
    unsigned long m_Value2[4];

    // FUN_066f3ca0 (thiscall), the retail constructor body: only the first payload word of
    // each typed block is cleared. Called where retail constructs the entry.
    FlmMaterialParamDesc* Construct();
    // FUN_066f3de0 (thiscall).
    void Set(int type, unsigned long flags, const char* tag, const char* nameText,
             const char* metadataText, const void* currentValue, const void* minimumValue,
             const void* maximumValue);
    // FUN_066f3cd0 (thiscall), the retail destructor body.
    void Reset();
};
static_assert(sizeof(FlmMaterialParamDesc) == sizeof(ShadingPropertyRecord), "shared property descriptor size");
static_assert(offsetof(FlmMaterialParamDesc, m_Type0) == offsetof(ShadingPropertyRecord, current), "current value boundary");
static_assert(offsetof(FlmMaterialParamDesc, m_Type1) == offsetof(ShadingPropertyRecord, minimum), "minimum value boundary");
static_assert(offsetof(FlmMaterialParamDesc, m_Type2) == offsetof(ShadingPropertyRecord, maximum), "maximum value boundary");

// LAB_066fb090 / LAB_066fbd20: construction guard precedes construction;
// m_Type0 independently gates the mutable defaults on every invocation.
void* FlmWireColorDescBase(bool wire2);

// Typed property values own strings and interfaces according to their current type.
// Release the value resource for its current type, then clear the payload.
void FlmReleaseTypedValue(unsigned long* slot);

// Raw property storage needs its own assignment path, distinct from typed values.
void FlmAssignStringRaw(void** slot, const unsigned long* value);

void FlmAssignInterfaceRaw(void** slot, IDAComponent* newIface);

// Type-nine properties use descriptor-owned sub-blocks.
// Sub-block setters take the new type and a pointer to the untagged payload.
void FlmSetDescriptorSubBlockValue(unsigned long* subBlock, int newType, const void* valuePtr);

// The retail material binds hold the QI reference in an EH-unwound smart
// pointer. Own the out-param before QI so an exception also releases it.
struct ScopedComponentReference
{
    void* object = nullptr;
    ~ScopedComponentReference() noexcept(false)
    {
        if (object != nullptr)
        {
            (static_cast<IDAComponent*>(object))->Release();
            object = nullptr;
        }
    }
};

// Try the direct draw and existing vertex listing before copying vertices.
Genresult FlmMeshDrawPass(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                          unsigned long prim, unsigned long start, unsigned long count,
                          unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

// Both listings: select current group, retry zero on any nonzero result.
// The caller owns the QI pointer before the call, including negative QI outputs.
bool MeshSelectAndAdvanceCursor(IMesh* mesh, unsigned long* cursor);

// Slot18 is a status, only -8 has a special branch. Count comes from Slot24(80).
// Each accepted edge emits two vertices in 066fb540, twelve in 066fc150.
Genresult WireDrawEdges(IRenderPipeline* pipeline, IVertexBufferManager* vertexBufferManager,
                       IMesh* mesh, const unsigned long& color0, const unsigned long& color1, bool wire2);

struct ShadowBatchedReference
{
    void* object = nullptr;
    ~ShadowBatchedReference() noexcept(false)
    {
        if (object != nullptr)
        {
            (static_cast<IDAComponent*>(object))->Release();
            object = nullptr;
        }
    }
};
