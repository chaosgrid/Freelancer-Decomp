// Declarations of the material classes: CMaterial, the base every Shading material shares, the
// sixteen material types derived from it (g_DcDt, g_EcEt, Atmosphere, detail maps, Nebula, light
// map, null and others), the aggregation wrapper CMaterialObject, and g_BatchedMaterial.
//
// Retail: Shading.dll, Src\Shading\Materials.

#pragma once

#include "ShadingInternal.h"

class CMaterial;

// Property accessors return records from these shared contiguous schemas.
ShadingPropertyRecord* GetAtmospherePropertySchema();
ShadingPropertyRecord* GetSinglePassPropertySchema();
ShadingPropertyRecord* GetEcEtPropertySchema();
ShadingPropertyRecord* GetDcDtEtPropertySchema();

// The nondelegating controller at the end of every material object: {vptr, RefCount, Owner}.
class CMaterialInner final : public IDAComponent
{
public:
    explicit CMaterialInner(CMaterial* inOwner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    unsigned long m_RefCount; // +4
    CMaterial* m_Owner;       // +8
};
static_assert(sizeof(CMaterialInner) == 0x0C, "inner controller is vptr, count, owner");

// The part every Shading material shares (retail 0x68 bytes). The sixteen material classes
// derive from it, add their own members from +0x68, and CMaterialObject<> appends the
// aggregation tail. A virtual a class does not override is the body retail's vtables share.
class CMaterial : public IMaterial
{
public:
    Genresult DACOM_API Initialize(IDAComponent* outer) override;                  // FUN_06eb1200
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;             // LAB_06eb1370
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;                 // FUN_06eb1720
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06eb3aa0
    Genresult DACOM_API ResolveTextures(float delta) override;                     // LAB_06eb3ae0
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // LAB_06ec9560
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // LAB_06eb1a10
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // FUN_06eb3b90
    Genresult DACOM_API SetName(const char* name) override;
    Genresult DACOM_API GetName(char* out, unsigned long size) override;
    Genresult DACOM_API CopyClassName(char* out, unsigned long size) override;
    Genresult DACOM_API GetPassCount(int* out) override;                           // LAB_06eb1b40
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // LAB_06eb80b0
    Genresult DACOM_API GetParameterCount(unsigned long* outCount) override;
    Genresult DACOM_API GetParameterDescriptor(unsigned long index, void* outDesc) override;
    Genresult DACOM_API GetParameterValue(unsigned long index, void* inOutDesc) override;
    Genresult DACOM_API SetParameterValue(unsigned long index, void* value) override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // FUN_06eb1a00
    Genresult __thiscall ApplyInitialRenderStates(void* arg) override;
    Genresult __thiscall Setup() override;                                         // LAB_06eb2090
    bool __thiscall ValueWithinDeclaredRange(unsigned long index, void* entry, void* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override; // FUN_06eb23c0

    IRenderPipeline* m_Pipeline;   // +4
    ITextureLibrary2* m_TexLib;    // +8   borrowed from the outer component
    IVertexBufferManager* m_VBMgr; // +C
    IRPDraw* m_RPDraw;             // +10
    const char* m_InstanceName;    // +14
    TexBlock* m_TexBlocks;        // +18
    unsigned long m_TexCount;      // +1C
    float m_DiffuseR;              // +20
    float m_DiffuseG;
    float m_DiffuseB;
    float m_Opacity;               // +2C
    float m_Ambient[4];            // +30
    float m_Specular[4];           // +40
    float m_Emissive[4];           // +50
    float m_SpecularPower;         // +60
    unsigned char m_Alphablend;   // +64  "Oc"
    unsigned char m_Alphatest;    // +65
    unsigned char Pad66[2];

protected:
    CMaterial();
    ~CMaterial() noexcept(false);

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

// "SinglePassMaterial": g_DcDt, g_DcDtEc, g_DcDtOcOt, g_DcDtEcOcOt (object vtable 06ed27f0).
class CSinglePassMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06ebd810
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // FUN_06ebd8b0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // FUN_06ebda30
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06ebda80
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06ebd410
    void* __thiscall GetParameterAddress(unsigned long index) override;            // LAB_06ebd770

    IImaInstance* m_MatAnim; // +68

protected:
    CSinglePassMaterial();
    ~CSinglePassMaterial() noexcept(false);                                         // FUN_06ebe490
};

// "SinglePassTwoMaterial": the four *Two names (object vtable 06ed2870).
class CSinglePassTwoMaterial : public CSinglePassMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06ebdfc0
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // LAB_06ebdfa0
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

// "g_DcDtEt" (object vtable 06ed17b8).
class CDcDtEtMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06eb63b0
    Genresult DACOM_API ResolveTextures(float delta) override;                     // 06eb6170
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // FUN_06eb61e0
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // LAB_06eb6150
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06eb5db0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 06eb60b0

    bool m_SecondaryTextureEnabled; // +68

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

// "g_EcEt" (object vtable 06ed1d28).
class CEcEtMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // FUN_06eb8a40
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06eb8770
    void* __thiscall GetParameterAddress(unsigned long index) override;            // LAB_06eb89e0
};

// "g_EcEtTwo" (object vtable 06ed1da8).
class CEcEtTwoMaterial : public CEcEtMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 06eb8d90
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // LAB_06ebdfa0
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

// "g_AtmosphereMaterial" (object vtable 06ed11f0).
class CAtmosphereMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06eb2cb0
    Genresult DACOM_API ResolveTextures(float delta) override;                     // LAB_06eb2c40
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // FUN_06eb2b40
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06eb2d40
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 06eb2b30
    const char* __thiscall ClassName() override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;             // FUN_06eb2b10
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // LAB_06eb25c0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 06eb2a90

    float m_FadeOff;                  // +68  property 6, default 1.0 (DAT_06ed11c4)
    float m_Alpha;                    // +6C  property 7, default 0.75 (DAT_06ed11c8)
    float m_Scale;                    // +70  property 8, default DAT_06ed11cc (about 1.025)
    unsigned char m_AtmosphereReady; // +74
    unsigned char Pad75[3];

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

// "g_BtDetailMapMaterial" (object vtable 06ed1598).
class CBtDetailMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06eb52b0
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // FUN_06eb5100
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // FUN_06eb50a0
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // LAB_06eb6150
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06eb4990
    void* __thiscall GetParameterAddress(unsigned long index) override;            // 06eb4fd0

    bool m_SecondaryTextureEnabled;  // +68
    bool m_SecondaryTextureVerified; // +69

protected:
    CBtDetailMapMaterial();
};

// "g_BtDetailMapTwoMaterial" (object vtable 06ed1618).
class CBtDetailMapTwoMaterial : public CBtDetailMapMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06eb55b0
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // LAB_06eb5590
    const char* __thiscall ClassName() override;
};

// Parameter ids shared by CDetailMap2PassMaterial and CDetailMapMaterial (retail shares LAB_06eb6b80 / FUN_06eb6c40).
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

// "g_DetailMap2Dm1Msk2PassMaterial" (object vtable 06ed19c8).
class CDetailMap2PassMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06eb6ef0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // FUN_06eb6e80
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06eb7560
    Genresult DACOM_API GetPassCount(int* out) override;                           // LAB_06eb6e60
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 06ebb3e0
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override; // FUN_06eb6c40
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06eb67c0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // LAB_06eb6b80

    unsigned long m_DetailFlipU;        // +68
    unsigned long m_DetailFlipV;        // +6C
    float m_DetailTileRate0;            // +70
    unsigned long m_DetailPassCount;    // +74  1 or 2
    bool m_DetailMultiPassEnabled;     // +78  global record 0 gate
    bool m_DetailSecondStageVerified;  // +79

protected:
    CDetailMap2PassMaterial();
    bool ApplyDetailPassState(unsigned long pass);                                  // FUN_06eb71f0
};

// "g_DetailMapMaterial" (object vtable 06ed1ba0).
class CDetailMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06eb80d0
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // LAB_06eb81e0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // FUN_06eb8170
    const char* __thiscall ClassName() override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override; // FUN_06eb6c40
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06eb7ce0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // LAB_06eb6b80

    unsigned long m_DetailFlipU;        // +68
    unsigned long m_DetailFlipV;        // +6C
    float m_DetailTileRate0;            // +70
    bool m_DetailMultiPassEnabled;     // +74
    bool m_DetailSecondStageVerified;  // +75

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

// What g_IllumDetailMapMaterial and g_Masked2DetailMapMaterial have in common: retail shares
// GetPassCount, GetRenderFlags, StoreParameterValue and GetParameterAddress between the two.
class CTwoDetailMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API GetPassCount(int* out) override;                           // 06ec9a50
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 06ebb3e0
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry, void* value) override; // FUN_06ebb3f0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // LAB_06ebb2e0

    unsigned long m_DetailFlipU;        // +68
    unsigned long m_DetailFlipV;        // +6C
    float m_DetailTileRate0;            // +70
    float m_DetailTileRate1;            // +74
    unsigned long m_DetailPassCount;    // +78  1 or 2
    bool m_DetailMultiPassEnabled;     // +7C  global record 0 gate
    bool m_DetailSecondStageVerified;  // +7D

protected:
    CTwoDetailMapMaterial();
};

// "g_IllumDetailMapMaterial" (object vtable 06ed1fd8).
class CIllumDetailMapMaterial : public CTwoDetailMapMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06eb9920
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // FUN_06eb98b0
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06eb9e40
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06eb93c0

protected:
    bool ApplyIllumDetailPassState(unsigned long pass);
};

// "g_Masked2DetailMapMaterial" (object vtable 06ed2338).
class CMasked2DetailMapMaterial : public CTwoDetailMapMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // LAB_06ebb680
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // FUN_06ebb610
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06ebbc40
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06ebae00

protected:
    bool ApplyMaskedDetailPassState(unsigned long pass);
};

// Parameter ids shared by CNebulaMaterial and CFLightMapMaterial (one texture; retail shares LAB_06ebc5a0).
enum NebulaParam
{
    NEBULA_TEXTURE_NAME = 0,
    NEBULA_TEXTURE_WRAP = 1,
    NEBULA_TEXTURE_ADDRESS_U = 2,
    NEBULA_TEXTURE_ADDRESS_V = 3,
};

// "g_LightMap" (object vtable 06ed2138).
class CFLightMapMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // FUN_06eba720
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // LAB_06eba860
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 06eba700
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06eba540
    void* __thiscall GetParameterAddress(unsigned long index) override;            // LAB_06ebc5a0
};

// "Nebula" (object vtable 06ed24a0).
class CNebulaMaterial : public CMaterial
{
public:
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                              // FUN_06ebc600
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 06eba700
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // 06ebc3f0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // LAB_06ebc5a0
};

// "g_NebulaTwo" (object vtable 06ed2520).
class CNebulaTwoMaterial : public CNebulaMaterial
{
public:
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 06ebc970
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 06ebc950
    const char* __thiscall ClassName() override;
};

// "g_NullMaterial" (object vtable 06ed25d8).
class CNullMaterial : public CMaterial
{
public:
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;          // 06ebcf70
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                          // LAB_06ec9560
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                               unsigned long flags) override;                      // 06ebcf80
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;               // 06ebcf60
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;           // LAB_06eb3da0
    void* __thiscall GetParameterAddress(unsigned long index) override;            // FUN_06eb1a00
};

// The complete object retail allocates: the material class, then the aggregation tail
// {Outer, Inner}. The tail sits at a different offset per class, which is why retail has one
// QueryInterface / AddRef / Release triple per object size.
template <class ImplType>
class CMaterialObject final : public ImplType
{
public:
    CMaterialObject() : m_Outer(&m_Inner), m_Inner(this) {}

    // The public face always delegates to the controlling outer (06eb91e0 / 06eb91f0 / 06eb9200
    // for the 0x78-byte objects).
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

    // Inlined into every retail CreateInstance (06ebced5 in g_NullMaterial's).
    void ConfigureAggregation(MaterialAggregateDesc* desc)
    {
        m_Outer = desc->outerAt8;
        if (m_Outer == nullptr)
            m_Outer = &m_Inner;
        else
            *desc->innerOutAtC = &m_Inner;
    }

    void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override
    {
        void* storage = this;
        this->~CMaterialObject();
        // Destruction has already run; the flag selects deallocation only.
        if ((deleteFlag & 1) != 0)
            ::operator delete(storage);
        return storage;
    }

    IDAComponent* m_Outer;  // the controlling outer: the aggregating component, or Inner
    CMaterialInner m_Inner;
};

// Object sizes are the operator_new arguments of the sixteen retail CreateInstance bodies.
static_assert(sizeof(CMaterialObject<CSinglePassMaterial>) == 0x7C, "SinglePassMaterial");
static_assert(sizeof(CMaterialObject<CSinglePassTwoMaterial>) == 0x7C, "SinglePassTwoMaterial");
static_assert(sizeof(CMaterialObject<CDcDtEtMaterial>) == 0x7C, "DcDtEt");
static_assert(sizeof(CMaterialObject<CEcEtMaterial>) == 0x78, "EcEt");
static_assert(sizeof(CMaterialObject<CEcEtTwoMaterial>) == 0x78, "EcEtTwo");
static_assert(sizeof(CMaterialObject<CAtmosphereMaterial>) == 0x88, "AtmosphereMaterial");
static_assert(sizeof(CMaterialObject<CBtDetailMapMaterial>) == 0x7C, "BtDetailMapMaterial");
static_assert(sizeof(CMaterialObject<CBtDetailMapTwoMaterial>) == 0x7C, "BtDetailMapTwoMaterial");
static_assert(sizeof(CMaterialObject<CDetailMap2PassMaterial>) == 0x8C, "DetailMap2Dm1Msk2PassMaterial");
static_assert(sizeof(CMaterialObject<CDetailMapMaterial>) == 0x88, "DetailMapMaterial");
static_assert(sizeof(CMaterialObject<CIllumDetailMapMaterial>) == 0x90, "IllumDetailMapMaterial");
static_assert(sizeof(CMaterialObject<CMasked2DetailMapMaterial>) == 0x90, "Masked2DetailMapMaterial");
static_assert(sizeof(CMaterialObject<CFLightMapMaterial>) == 0x78, "LightMap");
static_assert(sizeof(CMaterialObject<CNebulaMaterial>) == 0x78, "Nebula");
static_assert(sizeof(CMaterialObject<CNebulaTwoMaterial>) == 0x78, "NebulaTwo");
static_assert(sizeof(CMaterialObject<CNullMaterial>) == 0x78, "NullMaterial");

class CBatchedFace final : public IBatchedMaterial
{
public:
    CBatchedFace();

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

    class CBatchedMaterial* OwnerFromThis();
};

class CBatchedController final : public IDAComponent
{
public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    class CBatchedMaterial* OwnerFromThis();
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
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;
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
    void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override;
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
    void ConfigureAggregation(MaterialAggregateDesc* desc);
    Genresult InitializeFromDescriptor(MaterialAggregateDesc* desc);
    CBatchedFace m_Batched; // +4  QI 1.11_IBatchedMaterial (vptr only)
    unsigned long m_BatchBin; // +8  LAB_06eb4480 / FUN_06eb40f0 default -1
    IDAComponent* m_InnerController; // +C retained nondelegating factory controller
    IMaterial* m_Inner;     // +10 LAB_06eb4380
    IMaterialBatcher2* m_Batcher; // +14 Initialize QI IMaterialBatcher
    unsigned long m_RefCount;
    IDAComponent* m_Outer;

    CBatchedController m_Controller;
    IMaterial* InnerMaterial() const;
};
