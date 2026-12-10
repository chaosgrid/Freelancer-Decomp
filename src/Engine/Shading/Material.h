// Declarations of the material classes: CMaterial, the base every Shading material shares, the
// sixteen material types derived from it (DcDt, EcEt, Atmosphere, detail maps, Nebula, light
// map, null and others), the aggregation wrapper CMaterialObject, and CBatchedMaterial.
//
// Retail: Shading.dll, Src\Shading\Materials and include\IMaterialImpl.h.

#pragma once

#include "ShadingInternal.h"

class CMaterial;

// Property accessors return records from these shared contiguous schemas.
ShadingPropertyRecord* GetAtmospherePropertySchema();
ShadingPropertyRecord* GetSinglePassPropertySchema();
ShadingPropertyRecord* GetEcEtPropertySchema();
ShadingPropertyRecord* GetDcDtEtPropertySchema();

// The nondelegating controller at the end of every material object: the reference count and
// the owner.
class CMaterialInner final : public IDAComponent
{
public:
    explicit CMaterialInner(CMaterial* inOwner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

private:
    unsigned long m_RefCount;
    CMaterial* m_Owner;
};

// The part every Shading material shares (0x68 bytes). The sixteen material classes derive
// from it and add their own members after it; CMaterialObject<> appends the aggregation tail.
// A virtual that a class does not override is a body the original classes share.
class CMaterial : public IMaterial
{
public:
    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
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

    ~CMaterial() noexcept(false);

    struct LayoutCheck;

protected:
    IRenderPipeline* m_Pipeline;   // +4
    ITextureLibrary2* m_TexLib;    // +8   borrowed from the outer component
    IVertexBufferManager* m_VBMgr; // +C

private:
    IRPDraw* m_RPDraw;             // +10

protected:
    const char* m_InstanceName;    // +14
    TexBlock* m_TexBlocks;        // +18
    unsigned long m_TexCount;      // +1C
    D3DMATERIAL8 m_Material;       // +20  Diffuse.a is the opacity
    unsigned char m_Alphablend;   // +64  "Oc"
    unsigned char m_Alphatest;    // +65

    CMaterial();

    Genresult InitializeOwnedSchema();
    Genresult LoadDeclaredSchema(IFileSystem* fileSystem);
    void ApplyOcFlag();
    Genresult SubmitIndexedListing(MaterialSubmitContext* context, unsigned long primType,
                                   unsigned long start, unsigned long count, unsigned long ibStart,
                                   unsigned long indexSpan);
    Genresult SubmitCopiedVertices(MaterialSubmitContext* context, unsigned long primType,
                                   unsigned long start, unsigned long count, unsigned long ibStart,
                                   unsigned long indexSpan);
    Genresult SubmitKernel(MaterialSubmitContext* context, unsigned long primType, unsigned long start, unsigned long count,
                           unsigned long ibStart, unsigned long indexSpan, unsigned long flags);
    // The back-face pass of the "Two" materials: the vertices are copied with negated normals
    // and drawn with the cull mode flipped through the class own lookup table.
    Genresult SubmitBackFacePass(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                 unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                 const unsigned long* cullFlip);
};
static_assert(sizeof(CMaterial) == 0x68, "the common material part is 0x68 bytes");

// CSinglePassMaterial parameter ids (the rows of its property schema).
enum SinglePassParam
{
    SINGLE_PASS_AMBIENT = 0,
    SINGLE_PASS_DIFFUSE = 1,
    SINGLE_PASS_EMISSIVE = 2,
    SINGLE_PASS_SPECULAR = 3,
    SINGLE_PASS_SPECULAR_POWER = 4,
    SINGLE_PASS_OPACITY = 5,
    SINGLE_PASS_TEXTURE_NAME = 6,
    SINGLE_PASS_TEXTURE_WRAP = 7,
    SINGLE_PASS_TEXTURE_ADDRESS_U = 8,
    SINGLE_PASS_TEXTURE_ADDRESS_V = 9,
};

// Class name "SinglePassMaterial", registered as "DcDt", "DcDtEc", "DcDtOcOt" and "DcDtEcOcOt".
class CSinglePassMaterial : public CMaterial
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
    void* __thiscall GetParameterAddress(unsigned long index) override;

private:
    IImaInstance* m_MatAnim;

protected:
    CSinglePassMaterial();
    ~CSinglePassMaterial() noexcept(false);
};

// Class name "SinglePassTwoMaterial", registered under the four "...Two" names.
class CSinglePassTwoMaterial : public CSinglePassMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;

private:
    Genresult SubmitSecondPass(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan);
};

// CDcDtEtMaterial parameter ids: diffuse colour, diffuse texture, emissive texture.
enum DcDtEtParam
{
    DC_DT_ET_DIFFUSE = 0,
    DC_DT_ET_DIFFUSE_TEXTURE_NAME = 1,
    DC_DT_ET_DIFFUSE_TEXTURE_WRAP = 2,
    DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_U = 3,
    DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_V = 4,
    DC_DT_ET_EMISSIVE_TEXTURE_NAME = 5,
    DC_DT_ET_EMISSIVE_TEXTURE_WRAP = 6,
    DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_U = 7,
    DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_V = 8,
};

// Class name "DcDtEt".
class CDcDtEtMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

private:
    bool m_SecondaryTextureEnabled;

protected:
    CDcDtEtMaterial();
};

// CEcEtMaterial parameter ids: emissive colour and emissive texture.
enum EcEtParam
{
    EC_ET_EMISSIVE = 0,
    EC_ET_EMISSIVE_TEXTURE_NAME = 1,
    EC_ET_EMISSIVE_TEXTURE_WRAP = 2,
    EC_ET_EMISSIVE_TEXTURE_ADDRESS_U = 3,
    EC_ET_EMISSIVE_TEXTURE_ADDRESS_V = 4,
};

// Class name "EcEt".
class CEcEtMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;
};

// Class name "EcEtTwo".
class CEcEtTwoMaterial : public CEcEtMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

// CAtmosphereMaterial parameter ids.
enum AtmosphereParam
{
    ATMOSPHERE_AMBIENT = 0,
    ATMOSPHERE_DIFFUSE = 1,
    ATMOSPHERE_FADE_TEXTURE_NAME = 2,
    ATMOSPHERE_FADE_TEXTURE_WRAP = 3,
    ATMOSPHERE_FADE_TEXTURE_ADDRESS_U = 4,
    ATMOSPHERE_FADE_TEXTURE_ADDRESS_V = 5,
    ATMOSPHERE_FADE_OFF = 6,
    ATMOSPHERE_ALPHA = 7,
    ATMOSPHERE_SCALE = 8,
};

// Class name "AtmosphereMaterial".
class CAtmosphereMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

private:
    float m_FadeOff;                  // ATMOSPHERE_FADE_OFF, default 1.0
    float m_Alpha;                    // ATMOSPHERE_ALPHA, default 0.75
    float m_Scale;                    // ATMOSPHERE_SCALE, default about 1.025
    unsigned char m_AtmosphereReady;

protected:
    CAtmosphereMaterial();
    Genresult SubmitAtmosphereLock(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                   unsigned long count, unsigned long ibStart, unsigned long indexSpan);
};

// CBtDetailMapMaterial parameter ids (the single-pass rows, then the "Bt" detail texture).
enum BtDetailParam
{
    BT_DETAIL_AMBIENT = 0,
    BT_DETAIL_DIFFUSE = 1,
    BT_DETAIL_EMISSIVE = 2,
    BT_DETAIL_SPECULAR = 3,
    BT_DETAIL_SPECULAR_POWER = 4,
    BT_DETAIL_OPACITY = 5,
    BT_DETAIL_TEXTURE_NAME = 6,
    BT_DETAIL_TEXTURE_WRAP = 7,
    BT_DETAIL_TEXTURE_ADDRESS_U = 8,
    BT_DETAIL_TEXTURE_ADDRESS_V = 9,
    BT_DETAIL_DETAIL_TEXTURE_NAME = 10,
    BT_DETAIL_DETAIL_TEXTURE_WRAP = 11,
    BT_DETAIL_DETAIL_TEXTURE_ADDRESS_U = 12,
    BT_DETAIL_DETAIL_TEXTURE_ADDRESS_V = 13,
};

// Class name "BtDetailMapMaterial".
class CBtDetailMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

private:
    bool m_SecondaryTextureEnabled;
    bool m_SecondaryTextureVerified;

protected:
    CBtDetailMapMaterial();
};

// Class name "BtDetailMapTwoMaterial".
class CBtDetailMapTwoMaterial : public CBtDetailMapMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

// Parameter ids shared by CDetailMap2PassMaterial and CDetailMapMaterial (the original shares
// their GetParameterAddress and StoreParameterValue).
enum DetailMapParam
{
    DETAIL_MAP_AMBIENT = 0,
    DETAIL_MAP_DIFFUSE = 1,
    DETAIL_MAP_DIFFUSE_TEXTURE_NAME = 2,
    DETAIL_MAP_DIFFUSE_TEXTURE_WRAP = 3,
    DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U = 4,
    DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V = 5,
    DETAIL_MAP_FLIP_U = 6,
    DETAIL_MAP_FLIP_V = 7,
    DETAIL_MAP_DETAIL_TEXTURE_NAME = 8,
    DETAIL_MAP_DETAIL_TEXTURE_WRAP = 9,
    DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U = 10,
    DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V = 11,
    DETAIL_MAP_TILE_RATE = 12,
};

// Class name "DetailMap2Dm1Msk2PassMaterial".
class CDetailMap2PassMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

private:
    unsigned long m_DetailFlipU;
    unsigned long m_DetailFlipV;
    float m_DetailTileRate0;
    unsigned long m_DetailPassCount;    // 1 or 2
    bool m_DetailMultiPassEnabled;     // gated by global record 0
    bool m_DetailSecondStageVerified;

protected:
    CDetailMap2PassMaterial();
    bool ApplyDetailPassState(unsigned long pass);
};

// Class name "DetailMapMaterial".
class CDetailMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

private:
    unsigned long m_DetailFlipU;
    unsigned long m_DetailFlipV;
    float m_DetailTileRate0;
    bool m_DetailMultiPassEnabled;
    bool m_DetailSecondStageVerified;

protected:
    CDetailMapMaterial();
};

// Parameter ids shared by CIllumDetailMapMaterial and CMasked2DetailMapMaterial (CTwoDetailMapMaterial).
enum TwoDetailMapParam
{
    TWO_DETAIL_MAP_AMBIENT = 0,
    TWO_DETAIL_MAP_DIFFUSE = 1,
    TWO_DETAIL_MAP_DIFFUSE_TEXTURE_NAME = 2,
    TWO_DETAIL_MAP_DIFFUSE_TEXTURE_WRAP = 3,
    TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U = 4,
    TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V = 5,
    TWO_DETAIL_MAP_FLIP_U = 6,
    TWO_DETAIL_MAP_FLIP_V = 7,
    TWO_DETAIL_MAP_ALPHA0_TEXTURE_NAME = 8,
    TWO_DETAIL_MAP_ALPHA0_TEXTURE_WRAP = 9,
    TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_U = 10,
    TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_V = 11,
    TWO_DETAIL_MAP_TILE_RATE0 = 12,
    TWO_DETAIL_MAP_ALPHA1_TEXTURE_NAME = 13,
    TWO_DETAIL_MAP_ALPHA1_TEXTURE_WRAP = 14,
    TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_U = 15,
    TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_V = 16,
    TWO_DETAIL_MAP_TILE_RATE1 = 17,
};

// What CIllumDetailMapMaterial and CMasked2DetailMapMaterial have in common: the original
// shares GetPassCount, GetRenderFlags, StoreParameterValue and GetParameterAddress between them.
class CTwoDetailMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

private:
    unsigned long m_DetailFlipU;
    unsigned long m_DetailFlipV;

protected:
    float m_DetailTileRate0;
    float m_DetailTileRate1;
    unsigned long m_DetailPassCount;    // 1 or 2
    bool m_DetailMultiPassEnabled;     // gated by global record 0
    bool m_DetailSecondStageVerified;

    CTwoDetailMapMaterial();
};

// Class name "IllumDetailMapMaterial".
class CIllumDetailMapMaterial : public CTwoDetailMapMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;

protected:
    bool ApplyIllumDetailPassState(unsigned long pass);
};

// Class name "Masked2DetailMapMaterial".
class CMasked2DetailMapMaterial : public CTwoDetailMapMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;

protected:
    bool ApplyMaskedDetailPassState(unsigned long pass);
};

// Parameter ids shared by CNebulaMaterial and CFLightMapMaterial (one texture; the original
// shares their GetParameterAddress).
enum NebulaParam
{
    NEBULA_TEXTURE_NAME = 0,
    NEBULA_TEXTURE_WRAP = 1,
    NEBULA_TEXTURE_ADDRESS_U = 2,
    NEBULA_TEXTURE_ADDRESS_V = 3,
};

// Class name "LightMap".
class CFLightMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;
};

// Class name "Nebula".
class CNebulaMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;
};

// Class name "NebulaTwo".
class CNebulaTwoMaterial : public CNebulaMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
};

// Class name "NullMaterial".
class CNullMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;
};

// The complete material object: the material class, then the aggregation tail (the
// controlling outer and the inner unknown). The tail sits at a different place per class, which
// is why the original has one QueryInterface / AddRef / Release triple per object size.
template <class ImplType>
class CMaterialObject final : public ImplType
{
public:
    CMaterialObject() : m_Outer(&m_Inner), m_Inner(this) {}

    // The public face always delegates to the controlling outer.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        return m_Outer->QueryInterface(iid, out);
    }
    unsigned long DACOM_API AddRef() override { return m_Outer->AddRef(); }
    unsigned long DACOM_API Release() override { return m_Outer->Release(); }
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override
    {
        return m_Inner.QueryInterface(iid, out);
    }
    unsigned long DACOM_API InnerAddRef() override { return m_Inner.AddRef(); }
    unsigned long DACOM_API InnerRelease() override { return m_Inner.Release(); }

    // Inline in every material factory's CreateInstance in the original.
    void ConfigureAggregation(AggregatedComponentDesc* desc)
    {
        m_Outer = desc->Outer;
        if (m_Outer == nullptr)
            m_Outer = &m_Inner;
        else
            *desc->InnerOut = &m_Inner;
    }

private:
    IDAComponent* m_Outer;  // the controlling outer: the aggregating component, or Inner
    CMaterialInner m_Inner;
};

class CBatchedFace final : public IBatchedMaterial
{
public:
    explicit CBatchedFace(class CBatchedMaterial* owner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API CreateInnerMaterial(void* name) override;
    Genresult DACOM_API SetBatchBin(void* value) override;
    Genresult DACOM_API GetBatchBin(void** out) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start, unsigned long count,
                              unsigned long ibStart, unsigned long indexSpan, unsigned long flags) override;

private:
    class CBatchedMaterial* m_Owner; // the material that holds this face
};

class CBatchedController final : public IDAComponent
{
public:
    explicit CBatchedController(class CBatchedMaterial* owner) : m_Owner(owner) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

private:
    class CBatchedMaterial* m_Owner; // the material that holds this face
};

class CBatchedMaterial final : public IMaterial
{
public:
    CBatchedMaterial();
    ~CBatchedMaterial() noexcept(false);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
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
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    Genresult __thiscall ApplyInitialRenderStates(void* arg) override;
    Genresult __thiscall Setup() override;
    bool __thiscall ValueWithinDeclaredRange(unsigned long index, void* entry, void* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API InnerAddRef() override;
    unsigned long DACOM_API InnerRelease() override;
    void ConfigureAggregation(AggregatedComponentDesc* desc);
    Genresult InitializeFromDescriptor(AggregatedComponentDesc* desc);

private:
    // The batched face and the non-delegating unknown work on the material's own state.
    friend class CBatchedFace;
    friend class CBatchedController;

    CBatchedFace m_Batched; // the IBatchedMaterial face
    unsigned long m_BatchBin; // -1 until set or cached by ApplyVerify
    IDAComponent* m_InnerController; // retained nondelegating factory controller
    IMaterial* m_Inner;
    IMaterialBatcher2* m_Batcher; // queried in Initialize, borrowed
    unsigned long m_RefCount;
    IDAComponent* m_Outer;

    CBatchedController m_Controller;

public:
    IMaterial* InnerMaterial() const;
};
