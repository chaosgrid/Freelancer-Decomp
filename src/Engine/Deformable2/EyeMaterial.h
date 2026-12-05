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
    int m_Type;                // +0x00
    unsigned long m_Value[4];  // +0x04

    // FUN_065ffc20 per cell (also inlined): Type = 0, Value[0] = 0 (the other three dwords are
    // left as they were).
    MaterialParamValue();
    // Inlined: default construction, then Clear() when the wanted type is not 0, then
    // Type = InType. Value[0] is 0 either way.
    explicit MaterialParamValue(int inType);
    // FUN_065fe5c0 at every scope exit, and per cell in FUN_066002c0.
    ~MaterialParamValue();

    // FUN_065fef00; inlined twice in LAB_065fed30.
    MaterialParamValue& operator=(const MaterialParamValue& src);
    MaterialParamValue(const MaterialParamValue&) = delete;

    // FUN_065fe5c0: 5/7 HeapFree Value[0]; 6 Release; Value[0] = 0 in every case.
    void Clear();
    // FUN_065fe620: HeapFree Value[0], then a HeapAlloc copy of Src (null Src leaves 0).
    void DupString(const char* src);
    // FUN_065fe930: Value[0] = NewCom, AddRef it, Release the old one.
    void SwapCom(IDAComponent* newCom);
    // FUN_065ffab0 (Type, Arg). Arg is the value itself for 1/8/9/10, a pointer
    // to the value for 2/3/4, the string for 5/7 and the object for 6.
    void Set(int inType, unsigned long arg);
};

static_assert(sizeof(MaterialParamValue) == 0x14, "material parameter cell is 0x14 bytes");

// One entry of a material's parameter table (0x4C bytes, the stride of IMaterial slots
// 17/18/19).
struct MaterialParamDesc
{
    unsigned long m_Flags;      // +0x00 bit0 = skipped by Load/SaveProperties; 0x20000 / 0x40000
                              //       pick the U / V bit pair of an address-mode dword (type 9)
    const char* m_Key;          // +0x04 file key ("Dc", "Dt_name", ...)
    const char* m_Name;         // +0x08 display name
    const char* m_Description;  // +0x0C every EyeMaterial entry: the empty string .data:066031ac
    MaterialParamValue m_Value; // +0x10 default
    MaterialParamValue m_Min;   // +0x24
    MaterialParamValue m_Max;   // +0x38

    // FUN_065ffc20 (thiscall, no args): the four header dwords and every cell's Type/Value[0].
    MaterialParamDesc();
    // The body of FUN_066002c0 per entry: the header is zeroed, then the cells are cleared
    // Max, Min, Value -- member destruction order.
    ~MaterialParamDesc();
    MaterialParamDesc(const MaterialParamDesc&) = delete;
    MaterialParamDesc& operator=(const MaterialParamDesc&) = delete;

    void Init(int type, unsigned long inFlags, const char* inKey, const char* inName,
              const char* inDescription, unsigned long defaultValue, unsigned long inMin,
              unsigned long inMax);
};

static_assert(sizeof(MaterialParamDesc) == 0x4C, "material parameter descriptor is 0x4C bytes");
static_assert(offsetof(MaterialParamDesc, m_Value) == 0x10, "descriptor value cell +0x10");
static_assert(offsetof(MaterialParamDesc, m_Min) == 0x24, "descriptor min cell +0x24");
static_assert(offsetof(MaterialParamDesc, m_Max) == 0x38, "descriptor max cell +0x38");

// One texture row (0x2C bytes), one per type-7 parameter (FUN_065fe1b0 counts them).
struct MaterialTextureRow
{
    char* name;                 // +0x00 owned char[] from StoreParameterValue
    int handle;                 // +0x04 ITextureLibrary2 playback group id, -1 = none
    unsigned long frame;        // +0x08 current stage handle (+0x70 GetFrame)
    unsigned char field0C[0x10]; // +0x0C TODO: never read or written by this module (the
                                 //       ctor skips it)
    unsigned long wrapMode;     // +0x1C "Texture Wrap Mode", default 4
    unsigned long addressU;     // +0x20 "Texture U Address Mode"
    unsigned long addressV;     // +0x24 "Texture V Address Mode"
    unsigned char singleFrame; // +0x28 Setup: GetFrameCount == 1

    // Inlined at 065fe2c0; +0x0C is left alone.
    MaterialTextureRow();
    // Rows release their owned name buffers in reverse array order.
    ~MaterialTextureRow();
    MaterialTextureRow(const MaterialTextureRow&) = delete;
    MaterialTextureRow& operator=(const MaterialTextureRow&) = delete;
};

// RGBA colours and shininess share the D3DMATERIAL8 storage layout.
struct MaterialColors
{
    float diffuse[4];   // +0x00
    float ambient[4];   // +0x10
    float specular[4];  // +0x20
    float emissive[4];  // +0x30
    float power;        // +0x40
};

static_assert(sizeof(MaterialColors) == 0x44, "D3DMATERIAL8 is 0x44 bytes");
static_assert(offsetof(MaterialColors, diffuse) == 0x00, "material diffuse +0x00");
static_assert(offsetof(MaterialColors, ambient) == 0x10, "material ambient +0x10");
static_assert(offsetof(MaterialColors, specular) == 0x20, "material specular +0x20");
static_assert(offsetof(MaterialColors, emissive) == 0x30, "material emissive +0x30");
static_assert(offsetof(MaterialColors, power) == 0x40, "material power +0x40");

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

// Retail vtable 06601598.
class CEyeMaterialImpl : public IMaterial
{
public:
    CEyeMaterialImpl();
    virtual ~CEyeMaterialImpl();

    Genresult DACOM_API Initialize(IDAComponent* outer) override;             // FUN_065fe1b0
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) override;        // LAB_065fe320
    Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) override;            // FUN_065fe680
    Genresult DACOM_API ApplyVerify(void* context, void* extra) override;     // FUN_065fe960
    Genresult DACOM_API ResolveTextures(float delta) override;                  // LAB_065fe9a0
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                         // FUN_06600af0
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                     // LAB_06600b40
    Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                               unsigned long count, unsigned long ibStart,
                               unsigned long indexSpan, unsigned long flags) override; // LAB_065fea00
    Genresult DACOM_API SetName(const char* inName) override;                 // LAB_065fec10
    Genresult DACOM_API GetName(char* out, unsigned long size) override;      // LAB_065fec80
    Genresult DACOM_API CopyClassName(char* out, unsigned long size) override; // FUN_065fecc0
    Genresult DACOM_API GetPassCount(int* out) override;                            // LAB_065fed00
    Genresult DACOM_API GetParameterCount(unsigned long* outCount) override;  // LAB_065fed10
    Genresult DACOM_API GetParameterDescriptor(unsigned long index, void* outDesc) override; // LAB_065fed30
    Genresult DACOM_API GetParameterValue(unsigned long index, void* inOutDesc) override;    // FUN_065ff060
    Genresult DACOM_API SetParameterValue(unsigned long index, void* value) override;        // LAB_065ff1f0
    void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override; // FUN_06600a30
    Genresult __thiscall InitializeFromDescriptor(void* arg) override;                           // FUN_06600ba0
    Genresult __thiscall ApplyInitialRenderStates(void* arg) override;                           // FUN_06600ba0
    Genresult __thiscall Setup() override;                                     // LAB_065ff250
    bool __thiscall ValueWithinDeclaredRange(unsigned long index, void* entry,
                                             void* value) override;          // LAB_065ff470
    Genresult __thiscall StoreParameterValue(unsigned long index, void* entry,
                                             void* value) override;          // FUN_065ff550
    unsigned long __thiscall GetParameterTable(void** outBase) override;      // LAB_06600b80
    void* __thiscall GetParameterAddress(unsigned long index) override;       // FUN_06600ba0

protected:
    IRenderPipeline* m_Pipeline;          // +0x04
    ITextureLibrary2* m_TextureLib;         // +0x08
    IVertexBufferManager* m_VertexBufferMgr; // +0x0C
    IRPDraw* m_Draw;                        // +0x10
    char* m_Name;                           // +0x14
    MaterialTextureRow* m_TextureRows;     // +0x18 new[] block (count cookie at -4)
    unsigned long m_TextureRowCount;        // +0x1C
    MaterialColors m_Colors;               // +0x20
    unsigned char m_Translucent;           // +0x64 GetRenderFlags: 0xA : 8
    unsigned char m_OneBitAlpha;           // +0x65 texture format has 1 alpha bit

    // The tail of LAB_065ff250 and, inlined a second time, of FUN_065ff550 behind the "Oc" key.
    // Returns the value Setup leaves in EAX.
    Genresult UpdateTranslucency();
};

// The inner (non-delegating) unknown at +0x6C. Its vtable is 0660156c (IMaterial slots
// 29..31 of 066014f8): LAB_06600910 / LAB_065fe060 / LAB_066009d0.
class CEyeMaterial;

// Retail size 0xc.
struct CEyeMaterialInner : IDAComponent
{
private:
    unsigned long m_RefCount;  // +0x04 (object +0x70) = 1 at construction
    CEyeMaterial* m_Owner;     // +0x08 (object +0x74)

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

// Retail vtable 066014f8.
class CEyeMaterial : public CEyeMaterialImpl
{
public:
    CEyeMaterial();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override; // LAB_06600a00
    unsigned long DACOM_API AddRef() override;                                // LAB_06600a10
    unsigned long DACOM_API Release() override;                               // LAB_06600a20
    Genresult DACOM_API Bind(MaterialSubmitContext* context) override;                         // LAB_065fff20
    Genresult DACOM_API Teardown(MaterialSubmitContext* context) override;                     // LAB_06600270
    Genresult DACOM_API GetRenderFlags(unsigned long* out) override;          // LAB_065ffef0
    const char* __thiscall ClassName() override;                              // LAB_065fff10
    unsigned long __thiscall GetParameterTable(void** outBase) override;      // LAB_065ff750
    void* __thiscall GetParameterAddress(unsigned long index) override;       // LAB_065ffe60
    Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API InnerAddRef() override;
    unsigned long DACOM_API InnerRelease() override;

private:
    IDAComponent* m_Controlling;  // +0x68 desc+8, or &Inner when that is null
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
    static_assert(offsetof(CEyeMaterial, m_Colors) == 0x20, "EyeMaterial D3DMATERIAL8 +0x20");
    static_assert(offsetof(CEyeMaterial, m_Translucent) == 0x64, "EyeMaterial translucent +0x64");
    static_assert(offsetof(CEyeMaterial, m_OneBitAlpha) == 0x65, "EyeMaterial 1-bit alpha +0x65");
    static_assert(offsetof(CEyeMaterial, m_Controlling) == 0x68, "EyeMaterial controlling +0x68");
    static_assert(offsetof(CEyeMaterial, m_Inner) == 0x6C, "EyeMaterial inner +0x6C");
};

bool RegisterEyeMaterialFactory();
// FUN_065fdfb0: registers the factory, then maps "^eye*" materials to it.
void BindEyeMaterials(IMaterialLibrary* materialLib);
