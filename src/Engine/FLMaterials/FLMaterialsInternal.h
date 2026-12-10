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

Genresult FlmCreateAppearanceInstance(EngineComponentDesc* desc, void** instance);

// The visible geometry counters: CVisibleCounterMaterial::Submit adds to them,
// CountVisibleGeometry resets and reads them.
extern unsigned long g_VisibleCounterA;
extern unsigned long g_VisibleCounterB;
extern unsigned long g_VisibleCounterC;
void FlmVisibleCounterReset();
void FlmVisibleCounterCopy(unsigned long* out3);

// Borrowed engine outer component cached by g_FLAppearance initialization.
extern IEngine* g_FlmEngineOuter;

// Look up the root-instance fade value; leave out untouched on a miss.
bool FlmLookupIDValue(int id, void** out);

// One texture of a material: CMaterialImpl::Initialize allocates one per texture-name
// parameter, GetParameterAddress hands out its parameter fields, Setup resolves the name
// through the texture library.
struct FlmTextureRecord
{
    char* Name;                  // the texture-name parameter, malloc'ed; freed on release
    int PlaybackGroupID;         // the texture library playback group, -1 when none
    unsigned long Handle;        // the current frame's texture, 0 when none
    // Nothing writes or reads these; new[] leaves them uninitialised.
    unsigned long Unused[4];
    // The wrap parameter: from 4 up it selects texture coordinate set Wrap - 4. Initially 4.
    unsigned long Wrap;
    unsigned long AddressU;      // D3DTSS_ADDRESSU minus 1; initially 0
    unsigned long AddressV;      // D3DTSS_ADDRESSV minus 1; initially 0
    // The texture has one frame: Setup fetches its handle once and ResolveTextures leaves it.
    unsigned char SingleFrame;
};


// The part every flmaterials material shares, laid out like Shading's material base. The
// fifteen material classes derive from it and CFlmMaterialObject<> appends the aggregation tail.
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

    private:
        unsigned long m_RefCount;
        CMaterialImpl* m_Owner;
    };

    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API SetName(const char* name) override;
    Genresult DACOM_API GetName(char* out, unsigned long size) override;
    Genresult DACOM_API CopyClassName(char* out, unsigned long size) override;
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    Genresult DACOM_API GetParameterCount(unsigned long* outCount) override;
    Genresult DACOM_API GetParameterDescriptor(unsigned long index, void* outDesc) override;
    Genresult DACOM_API GetParameterValue(unsigned long index, void* inOutDesc) override;
    Genresult DACOM_API SetParameterValue(unsigned long index, void* value) override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    Genresult __thiscall ApplyInitialRenderStates(void* arg) override;
    Genresult __thiscall Setup() override;
    bool __thiscall ValueWithinDeclaredRange(unsigned long index, void* entry, void* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override;
    // One declared parameter loaded from / saved to the file system.
    bool LoadDeclaredParameter(IFileSystem* fileSystem, ShadingPropertyRecord* entry, unsigned long index);
    bool SaveParameterToFileSystem(IFileSystem* fileSystem, const ShadingPropertyRecord* entry,
                                   unsigned long index);
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CMaterialImpl();
    ~CMaterialImpl() noexcept(false);

    void ReleaseMaterialResources();
    void SeedWhiteMaterial();
    void RecomputeOpacityFlags();
    void TeardownCandidateIgnoringResult(MaterialSubmitContext* context);
    Genresult SubmitCandidateGeometry(MaterialSubmitContext* context, unsigned long primType,
                                     unsigned long start, unsigned long count,
                                     unsigned long ibStart, unsigned long indexSpan,
                                     unsigned long flags);
    void ApplyTssFromTextureBlock(unsigned long stage, const FlmTextureRecord* record);
    unsigned long TextureHandleAt(const FlmTextureRecord* record) const;
    bool ContextWantsColorVertex(MaterialSubmitContext* context) const;
    float GetDiffuseAlpha() const;

    IRenderPipeline* m_Pipeline;
    ITextureLibrary2* m_TextureLibrary;           // borrowed from the outer component
    IVertexBufferManager* m_VertexBufferManager;
    IRPDraw* m_RpDraw;
    char* m_InstanceName;                         // owned, lowercase, at most 64 bytes
    FlmTextureRecord* m_TextureBlock;             // owned array of m_TextureVerifyCount records
    unsigned long m_TextureVerifyCount;           // number of texture records
    D3DMATERIAL8 m_Material;
    // Alpha-blended draw (diffuse alpha below the threshold, or a texture with more than one
    // alpha bit); selects the blend render-state tables and render flag 2.
    unsigned char m_AlphaBlend;
    // The texture's format has a 1-bit alpha.
    unsigned char m_OneBitAlpha;
};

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

// The base of the seven classes that share one GetParameterAddress over the generic rows.
class CGenericPropertyMaterial : public CMaterialImpl
{
public:
    void* __thiscall GetParameterAddress(unsigned long index) override;
};

// "BackdropMaterial" / "StarsphereMaterial".
class CBackdropMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;

protected:
    CBackdropMaterial();
    Genresult TeardownBackdrop(MaterialSubmitContext* context);
    Genresult DrawBackdrop(MaterialSubmitContext* context, unsigned long prim, unsigned long start, unsigned long count,
                           unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

    unsigned char m_Backdrop;              // 1 for "BackdropMaterial", 0 for "StarsphereMaterial"
    unsigned char m_BackdropNameMatchCopy; // the same predicate, stored twice
};

// "CloakMaterial".
class CCloakMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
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

// "ColorizeMaterial".
class CColorizeMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CColorizeMaterial();

    float m_ColorizeExtraW;               // alpha component: render flags and base opacity
    unsigned long m_ColorizeOptionsFlags; // raw "Options" flags word
};

// "EngineGlowMaterial".
class CEngineGlowMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;

protected:
    CEngineGlowMaterial();

    // Zeroed by InitializeFromDescriptor and never read; its purpose is not known.
    unsigned long m_Unread68;
    // The original has a dword here that nothing reads or writes; it is left out.
};

// "EnvMapMaterial".
class CEnvMapMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;

protected:
    CEnvMapMaterial();
    ~CEnvMapMaterial() noexcept(false);

    unsigned long m_EnvMapTextureRecord;  // retained texture record
    unsigned long m_EnvMapFlag;
    unsigned long m_EnvMapResolvedHandle; // stage texture handle resolved by Bind and reused by Submit
    unsigned long m_EnvMapTexNameCRC;     // CRC of the texture name retained in m_EnvMapTextureRecord
};

// "ExclusionZoneMaterial".
class CExclusionZoneMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;

protected:
    CExclusionZoneMaterial();

    // Zeroed by InitializeFromDescriptor and never read; its purpose is not known.
    unsigned long m_Unread68;
};

// "GlassMaterial" / "HighGlassMaterial" / "GFGlassMaterial".
class CGlassMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
};

// "HUDIconMaterial".
class CHUDIconMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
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

// "NomadMaterial" / "NomadMaterialNoBendy".
class CNomadMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CNomadMaterial();

    // Seconds accumulated by ResolveTextures for the bendy variant only; nothing reads it.
    float m_NomadBendElapsed;
    // Seconds accumulated by ResolveTextures; drives the second texture's phase in Submit.
    float m_NomadElapsed;
    // 0 for "NomadMaterialNoBendy"; set by InitializeFromDescriptor, read by ResolveTextures.
    unsigned char m_NomadRegular;
    // The second texture is used (set by InitializeFromDescriptor and ApplyVerify, read by Bind
    // and Submit).
    unsigned char m_SecondTexture;
    float m_NomadDiffuseColor[3];  // property 0, "Diffuse Color"
    // The original has a dword here that nothing reads or writes; it is left out.
    unsigned long m_StageCounter;
};

// "PlanetWaterMaterial".
class CPlanetWaterMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;

protected:
    CPlanetWaterMaterial();
    ~CPlanetWaterMaterial() noexcept(false);

    IImaInstance* m_MatAnim;
};

// "ShadowMaterial".
class CShadowMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;

protected:
    CShadowMaterial();
    ~CShadowMaterial() noexcept(false);
    Genresult ShadowCandidateDispatch(MaterialSubmitContext* context);
    Genresult DrawShadow(MaterialSubmitContext* context, unsigned long prim, unsigned long start, unsigned long count,
                         unsigned long ibStart, unsigned long indexSpan, unsigned long flags);

    unsigned long m_ShadowLayerCount;         // candidate layer count
    ITextureLibrary2* m_ShadowTextureLibrary; // borrowed
    unsigned long m_ShadowResolvedHandle;     // pipeline texture
    void* m_ShadowTextureRecord;              // retained
    bool m_ShadowTextureInitialized;         // one-shot lookup
};

// "VisibleCounterMaterial".
class CVisibleCounterMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

// "WireMaterial".
class CWireMaterial : public CMaterialImpl
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CWireMaterial();

    float m_WireColorR;             // RGBA, initially white
    float m_WireColorG;
    float m_WireColorB;
    float m_WireColorA;
    unsigned long m_WireColorARGB;
    unsigned long m_WireGroupIndex; // cached facegroup cursor; group zero is retried once
};

// "WireMaterial2".
class CWire2Material : public CMaterialImpl
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    Genresult __thiscall ApplyInitialRenderStates(void* arg) override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

protected:
    CWire2Material();

    float m_WireColorR;               // RGBA, initially white
    float m_WireColorG;
    float m_WireColorB;
    float m_WireColorA;
    unsigned long m_WireColorARGB;
    unsigned long m_WireColorRGB555;  // reduced RGB for the shifted duplicate points
    unsigned long m_WireGroupIndex;   // cached facegroup cursor; group zero is retried once
};

// "HUDAnimMaterial".
class CHUDAnimMaterial : public CGenericPropertyMaterial
{
public:
    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;

protected:
    CHUDAnimMaterial();
    ~CHUDAnimMaterial() noexcept(false);

    IImaInstance* m_MatAnim;
    unsigned long m_HUDAnimFlag;
    IMaterialLibrary* m_MaterialLibrary; // borrowed from the outer container
};

// The complete material object: the material class, then the aggregation tail
// {controlling outer, inner controller}.
template <class ImplType>
class CFlmMaterialObject final : public ImplType
{
public:
    CFlmMaterialObject() : m_ControllingOuter(&m_Inner), m_Inner(this) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        // The public face always delegates to its controlling outer.
        return m_ControllingOuter->QueryInterface(iid, out);
    }
    unsigned long DACOM_API AddRef() override { return m_ControllingOuter->AddRef(); }
    unsigned long DACOM_API Release() override { return m_ControllingOuter->Release(); }
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override
    {
        return m_Inner.QueryInterface(iid, out);
    }
    unsigned long DACOM_API InnerAddRef() override { return m_Inner.AddRef(); }
    unsigned long DACOM_API InnerRelease() override { return m_Inner.Release(); }

    // Installs the controlling outer before InitializeFromDescriptor runs.
    void ConfigureAggregation(AggregatedComponentDesc* desc)
    {
        m_ControllingOuter = desc->Outer;
        if (m_ControllingOuter == nullptr)
            m_ControllingOuter = &m_Inner;
        else
            *desc->InnerOut = &m_Inner;
    }

private:
    IDAComponent* m_ControllingOuter;
    CMaterialImpl::CInner m_Inner;
};

// Helpers of the material sources (MaterialImpl.cpp, FLMaterialClasses.cpp, Wire2Material.cpp)
// that more than one of them uses.

const double CLOAK_COLORIZE_THRESHOLD = 1.0;

// The low byte of component * 255, without clamp (FLM_WIRE_COLOR_SCALE in FLMaterialClasses.cpp).
unsigned char FlmWireColorByte(float component);

// Size of one declared property descriptor.
const int FLM_PARAM_DESC_SIZE = 0x4C;

// Colorize declared property descriptor; some fields are type-dependent.
struct FlmMaterialParamDesc
{
    unsigned long Path; // EntryFlags for the U/V address-mode entries, else 0
    const char* ShortTag;
    const char* Name;
    const char* Metadata; // "", or "flcopt" for Colorize Options
    unsigned long Type0;
    unsigned long Value0[4];
    unsigned long Type1;
    unsigned long Value1[4];
    unsigned long Type2;
    unsigned long Value2[4];

    // The constructor body: only the first payload word of each typed block is cleared. Called
    // where the original constructs the entry.
    FlmMaterialParamDesc* Construct();
    void Set(int type, unsigned long flags, const char* tag, const char* nameText,
             const char* metadataText, const void* currentValue, const void* minimumValue,
             const void* maximumValue);
    // The destructor body.
    void Reset();
};
static_assert(sizeof(FlmMaterialParamDesc) == sizeof(ShadingPropertyRecord), "shared property descriptor size");
static_assert(offsetof(FlmMaterialParamDesc, Type0) == offsetof(ShadingPropertyRecord, Current), "current value boundary");
static_assert(offsetof(FlmMaterialParamDesc, Type1) == offsetof(ShadingPropertyRecord, Minimum), "minimum value boundary");
static_assert(offsetof(FlmMaterialParamDesc, Type2) == offsetof(ShadingPropertyRecord, Maximum), "maximum value boundary");

// The one-entry colour table of CWireMaterial, or of CWire2Material when wire2 is set. The
// entry is constructed once; its defaults are filled on every call while its Type0 is zero.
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

// Holds a queried interface and releases it at scope exit, also when an exception unwinds.
// Pass Object as the output of the query so that it is owned from the start.
struct ScopedComponentReference
{
    void* Object = nullptr;
    ~ScopedComponentReference() noexcept(false)
    {
        if (Object != nullptr)
        {
            (static_cast<IDAComponent*>(Object))->Release();
            Object = nullptr;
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

// OpenFaceGroupChannels returns a status; only -8 has its own branch. The index count comes
// from the edge-index channel. Each accepted edge writes two vertices for Wire, twelve for
// Wire2.
Genresult WireDrawEdges(IRenderPipeline* pipeline, IVertexBufferManager* vertexBufferManager,
                       IMesh* mesh, const unsigned long& color0, const unsigned long& color1, bool wire2);
