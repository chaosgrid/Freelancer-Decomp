// Declarations of the EyeMaterial class: an IMaterial implementation with a parameter table,
// built on a shared material base and an aggregated inner unknown.
//
// The cell and descriptor types here hold the tagged DWORD values of the material parameters.
// Materials named by the pattern "^eye*" are bound to this class (BindEyeMaterials).
//
// Retail: Deformable2.dll, EyeMaterial (shared material base in imaterialimpl.h).

#pragma once

#include "Deformable2Internal.h"

// Values retain their tagged DWORD representation.
// String cells use the process heap; component cells hold references.
struct MaterialParamValue
{
    int Type;                // +0x00
    unsigned long Value[4];  // +0x04

    // Type = 0, Value[0] = 0 (the other three dwords are left as they were).
    MaterialParamValue();
    // Default construction, then Clear() when the wanted type is not 0, then Type = inType.
    // Value[0] is 0 either way.
    explicit MaterialParamValue(int inType);
    // Clears the value.
    ~MaterialParamValue();

    MaterialParamValue& operator=(const MaterialParamValue& src);
    MaterialParamValue(const MaterialParamValue&) = delete;

    // MATERIAL_PARAM_STRING and MATERIAL_PARAM_TEXTURE_NAME free Value[0], MATERIAL_PARAM_COMPONENT
    // releases it; Value[0] = 0 in every case.
    void Clear();
    // HeapFree Value[0], then a HeapAlloc copy of src (null src leaves 0).
    void DupString(const char* src);
    // Value[0] = newCom, AddRef it, Release the old one.
    void SwapCom(IDAComponent* newCom);
    // arg is the value itself for MATERIAL_PARAM_INTEGER, MATERIAL_PARAM_WRAP_MODE,
    // MATERIAL_PARAM_ADDRESS_MODE and MATERIAL_PARAM_UNKNOWN_10, a pointer to the value for
    // MATERIAL_PARAM_FLOAT, MATERIAL_PARAM_VECTOR3 and MATERIAL_PARAM_VECTOR4, the string for
    // MATERIAL_PARAM_STRING and MATERIAL_PARAM_TEXTURE_NAME and the object for
    // MATERIAL_PARAM_COMPONENT.
    void Set(int inType, unsigned long arg);
};

static_assert(sizeof(MaterialParamValue) == 0x14, "material parameter cell is 0x14 bytes");

// One entry of a material's parameter table (0x4C bytes, the stride of the table).
struct MaterialParamDesc
{
    // +0x00 MATERIAL_PARAM_FLAG_NOT_SAVED: skipped by LoadFromFileSystem / SaveProperties;
    // MATERIAL_PARAM_FLAG_ADDRESS_U / MATERIAL_PARAM_FLAG_ADDRESS_V pick the bit pair of a
    // MATERIAL_PARAM_ADDRESS_MODE dword
    unsigned long Flags;
    const char* Key;          // +0x04 file key ("Dc", "Dt_name", ...)
    const char* Name;         // +0x08 display name
    const char* Description;  // +0x0C the empty string for every EyeMaterial entry
    MaterialParamValue Value; // +0x10 default
    MaterialParamValue Min;   // +0x24
    MaterialParamValue Max;   // +0x38

    // Zeroes the four header dwords and every cell's Type/Value[0].
    MaterialParamDesc();
    // The header is zeroed, then the cells are cleared Max, Min, Value -- member destruction
    // order.
    ~MaterialParamDesc();
    MaterialParamDesc(const MaterialParamDesc&) = delete;
    MaterialParamDesc& operator=(const MaterialParamDesc&) = delete;

    void Init(int type, unsigned long inFlags, const char* inKey, const char* inName,
              const char* inDescription, unsigned long defaultValue, unsigned long inMin,
              unsigned long inMax);
};

static_assert(sizeof(MaterialParamDesc) == 0x4C, "material parameter descriptor is 0x4C bytes");
static_assert(offsetof(MaterialParamDesc, Value) == 0x10, "descriptor value cell +0x10");
static_assert(offsetof(MaterialParamDesc, Min) == 0x24, "descriptor min cell +0x24");
static_assert(offsetof(MaterialParamDesc, Max) == 0x38, "descriptor max cell +0x38");

// One texture row, one per MATERIAL_PARAM_TEXTURE_NAME parameter (Initialize counts them).
struct MaterialTextureRow
{
    char* Name;                 // owned char[] from StoreParameterValue
    int Handle;                 // ITextureLibrary2 playback group id, -1 = none
    unsigned long Frame;        // current stage handle (GetFrame)
    // The original has 16 bytes here that nothing writes or reads.
    unsigned long WrapMode;     // "Texture Wrap Mode", default 4
    unsigned long AddressU;     // "Texture U Address Mode"
    unsigned long AddressV;     // "Texture V Address Mode"
    unsigned char SingleFrame; // Setup: GetFrameCount == 1

    MaterialTextureRow();
    // Rows release their owned name buffers in reverse array order.
    ~MaterialTextureRow();
    MaterialTextureRow(const MaterialTextureRow&) = delete;
    MaterialTextureRow& operator=(const MaterialTextureRow&) = delete;
};

// CEyeMaterial parameter ids (the rows of its property table).
enum EyeMaterialParam
{
    EYE_MATERIAL_AMBIENT = 0,
    EYE_MATERIAL_DIFFUSE = 1,
    EYE_MATERIAL_EMISSIVE = 2,
    EYE_MATERIAL_SPECULAR = 3,
    EYE_MATERIAL_SPECULAR_POWER = 4,
    EYE_MATERIAL_OPACITY = 5,
    EYE_MATERIAL_TEXTURE_NAME = 6,
    EYE_MATERIAL_TEXTURE_WRAP = 7,
    EYE_MATERIAL_TEXTURE_ADDRESS_U = 8,
    EYE_MATERIAL_TEXTURE_ADDRESS_V = 9,
};

// The shared material base: pipeline interfaces, name, texture rows and the D3D material.
class CEyeMaterialImpl : public IMaterial
{
public:
    CEyeMaterialImpl();
    virtual ~CEyeMaterialImpl();

    Genresult DACOM_API Initialize(IDAComponent* outer) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;
    Genresult DACOM_API ApplyVerify(void* context, float extra) override;
    Genresult DACOM_API ResolveTextures(float delta) override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart,
                               unsigned long indexSpan, unsigned long flags) override;
    Genresult DACOM_API SetName(const char* inName) override;
    Genresult DACOM_API GetName(char* out, unsigned long size) override;
    Genresult DACOM_API CopyClassName(char* out, unsigned long size) override;
    Genresult DACOM_API GetPassCount(int* out) override;
    Genresult DACOM_API GetParameterCount(unsigned long* outCount) override;
    Genresult DACOM_API GetParameterDescriptor(unsigned long index, void* outDesc) override;
    Genresult DACOM_API GetParameterValue(unsigned long index, void* inOutDesc) override;
    Genresult DACOM_API SetParameterValue(unsigned long index, void* value) override;
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;
    Genresult __thiscall ApplyInitialRenderStates(void* arg) override;
    Genresult __thiscall Setup() override;
    bool __thiscall ValueWithinDeclaredRange(unsigned long index, void* entry,
                                             void* value) override;
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry,
                                             void* value) override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;

protected:
    IRenderPipeline* m_Pipeline;
    ITextureLibrary2* m_TextureLib;
    IVertexBufferManager* m_VertexBufferMgr;
    IRPDraw* m_Draw;
    char* m_Name;
    MaterialTextureRow* m_TextureRows;     // new[] block
    unsigned long m_TextureRowCount;
    D3DMATERIAL8 m_Material;
    unsigned char m_Translucent;           // GetRenderFlags: 0xA : 8
    unsigned char m_OneBitAlpha;           // texture format has 1 alpha bit

    // The tail of Setup, and of StoreParameterValue behind the "Oc" key. Returns Setup's result.
    Genresult UpdateTranslucency();
};

// The inner (non-delegating) unknown of CEyeMaterial.
class CEyeMaterial;

struct CEyeMaterialInner : IDAComponent
{
private:
    unsigned long m_RefCount;  // 1 at construction
    CEyeMaterial* m_Owner;

public:
    // The live inner unknown: one reference, pointing at its object.
    void Init(CEyeMaterial* owner)
    {
        m_RefCount = 1;
        m_Owner = owner;
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
};

// The EyeMaterial component: the material base with its parameter table, the bone-driven eye UV
// offset and aggregation.
class CEyeMaterial : public CEyeMaterialImpl
{
public:
    CEyeMaterial();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;
    const char* __thiscall ClassName() override;
    unsigned long __thiscall GetParameterTable(void** outBase) override;
    void* __thiscall GetParameterAddress(unsigned long index) override;
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API InnerAddRef() override;
    unsigned long DACOM_API InnerRelease() override;

private:
    IDAComponent* m_Controlling;  // +0x68 the descriptor's outer, or &m_Inner when that is null
    CEyeMaterialInner m_Inner;    // +0x6C

    struct LayoutCheck;

public:
    // The aggregate wiring: an outer controls the object and receives the inner unknown;
    // without one the inner unknown controls it.
    void AttachController(IDAComponent* outer, IDAComponent** innerOut)
    {
        m_Controlling = outer;
        if (outer != nullptr)
            *innerOut = &m_Inner;
        else
            m_Controlling = &m_Inner;
    }
};

static_assert(sizeof(CEyeMaterial) == 0x78, "EyeMaterial is operator new(0x78)");
struct CEyeMaterial::LayoutCheck
{
    static_assert(offsetof(CEyeMaterial, m_Pipeline) == 0x04, "EyeMaterial pipeline +0x04");
    static_assert(offsetof(CEyeMaterial, m_TextureLib) == 0x08, "EyeMaterial texture library +0x08");
    static_assert(offsetof(CEyeMaterial, m_VertexBufferMgr) == 0x0C, "EyeMaterial VB manager +0x0C");
    static_assert(offsetof(CEyeMaterial, m_Draw) == 0x10, "EyeMaterial IRPDraw +0x10");
    static_assert(offsetof(CEyeMaterial, m_Name) == 0x14, "EyeMaterial name +0x14");
    static_assert(offsetof(CEyeMaterial, m_TextureRows) == 0x18, "EyeMaterial texture rows +0x18");
    static_assert(offsetof(CEyeMaterial, m_TextureRowCount) == 0x1C, "EyeMaterial row count +0x1C");
    static_assert(offsetof(CEyeMaterial, m_Material) == 0x20, "EyeMaterial D3DMATERIAL8 +0x20");
    static_assert(offsetof(CEyeMaterial, m_Translucent) == 0x64, "EyeMaterial translucent +0x64");
    static_assert(offsetof(CEyeMaterial, m_OneBitAlpha) == 0x65, "EyeMaterial 1-bit alpha +0x65");
    static_assert(offsetof(CEyeMaterial, m_Controlling) == 0x68, "EyeMaterial controlling +0x68");
    static_assert(offsetof(CEyeMaterial, m_Inner) == 0x6C, "EyeMaterial inner +0x6C");
};

bool RegisterEyeMaterialFactory();
// Registers the factory, then maps "^eye*" materials to it.
void BindEyeMaterials(IMaterialLibrary* materialLib);
