// IMaterial and its companions: the material interface, the submit flags and the submit context
// that the material batcher and the render components use.
//
// Retail: flmaterials.dll, IMaterial.

#pragma once

#include "DACOM/DACOM.h"
#include "EngBase/IEngineInstance.h" // InstanceIndex
#include "Render/IRenderPipeline.h"

#include <cstddef>

struct RpVertexSrcDesc;
struct MaterialSubmitContext;

// Flags argument of IMaterial::Submit and IMaterialBatcher2::Submit.
enum MaterialSubmitFlag
{
    MATERIAL_SUBMIT_KEEP_VERTICES = 0x4,   // sourceVertices outlives the call: the batcher queues the pointer, not a copy
    MATERIAL_SUBMIT_KEEP_INDICES = 0x8,    // Indices outlives the call: the batcher queues the pointer, not a copy
    MATERIAL_SUBMIT_SORT_DEPTH = 0x20,     // SortDepth holds the view depth as float bits
    MATERIAL_SUBMIT_COMPUTE_DEPTH = 0x40,  // FBatchedMaterial derives SortDepth from the world translation, then sets 0x20
    MATERIAL_SUBMIT_USE_BUFFERS = 0x100,   // vbListing / ibScratch are valid: draw through the bound buffers (IRPDraw + ibScratch->Bias)
    MATERIAL_SUBMIT_NO_ALPHA_TEST = 0x400,  // SinglePass skips its alpha-test scope
};

// Shared material contract. Keep the declared calling conventions and slot order.
struct IMaterial : IDAComponent
{
    virtual Genresult DACOM_API Initialize(IDAComponent* outer) = 0;
    virtual Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API SaveProperties(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API ApplyVerify(void* context, void* extra) = 0;
    // Refresh texture handles; animated materials also advance by Delta.
    virtual Genresult DACOM_API ResolveTextures(float delta) = 0;
    virtual Genresult DACOM_API Bind(MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Teardown(MaterialSubmitContext* context) = 0;
    virtual Genresult DACOM_API Submit(MaterialSubmitContext* context, unsigned long primType,
                                       unsigned long start, unsigned long count,
                                       unsigned long ibStart, unsigned long indexSpan,
                                       unsigned long flags) = 0;
    virtual Genresult DACOM_API SetName(const char* name) = 0;
    virtual Genresult DACOM_API GetName(char* out, unsigned long size) = 0;
    virtual Genresult DACOM_API CopyClassName(char* out, unsigned long size) = 0;
    virtual Genresult DACOM_API GetPassCount(int* out) = 0;
    virtual Genresult DACOM_API GetRenderFlags(unsigned long* out) = 0;
    virtual Genresult DACOM_API GetParameterCount(unsigned long* outCount) = 0;
    // OutDesc receives one MATERIAL_PARAM_DESC_SIZE-byte property descriptor.
    virtual Genresult DACOM_API GetParameterDescriptor(unsigned long index, void* outDesc) = 0;
    virtual Genresult DACOM_API GetParameterValue(unsigned long index, void* inOutDesc) = 0;
    virtual Genresult DACOM_API SetParameterValue(unsigned long index, void* value) = 0;
    virtual const char* __thiscall ClassName() = 0;
    virtual void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) = 0;
    virtual Genresult __thiscall InitializeFromDescriptor(void* arg) = 0;
    virtual Genresult __thiscall ApplyInitialRenderStates(void* arg) = 0;
    virtual Genresult __thiscall Setup() = 0;
    virtual bool __thiscall ValueWithinDeclaredRange(unsigned long index, void* entry,
                                                     void* value) = 0;
    virtual Genresult __thiscall StoreParameterValue(unsigned long index, void* entry,
                                                     void* value) = 0;
    // Return the count; OutBase is optional and receives the shared contiguous table.
    virtual unsigned long __thiscall GetParameterTable(void** outBase) = 0;
    // Return the live backing address of the indexed property.
    virtual void* __thiscall GetParameterAddress(unsigned long index) = 0;
    virtual Genresult DACOM_API InnerQueryInterface(const char* iid, void** out) = 0;
    virtual unsigned long DACOM_API InnerAddRef() = 0;
    virtual unsigned long DACOM_API InnerRelease() = 0;
};
// Tag of a typed material parameter cell: ShadingPropertyValue::Type and the matching cells of
// every material's parameter descriptor table. Tag 10 is copied like the other single-dword
// tags; no table declares it.
enum MaterialParamType
{
    MATERIAL_PARAM_INTEGER = 1,     // raw dword read from the property file as is
    MATERIAL_PARAM_FLOAT = 2,       // one float (range-checked against Minimum / Maximum)
    MATERIAL_PARAM_VECTOR3 = 3,     // three floats, 12 bytes in the property file
    MATERIAL_PARAM_VECTOR4 = 4,     // four floats, 16 bytes in the property file
    MATERIAL_PARAM_STRING = 5,      // ProcessHeap copy of a string
    MATERIAL_PARAM_COMPONENT = 6,   // AddRef'd IDAComponent
    MATERIAL_PARAM_TEXTURE_NAME = 7, // string like 5; one texture block per entry ("Dt_name")
    MATERIAL_PARAM_WRAP_MODE = 8,    // texture wrap mode, bits 4..7 of the "Dt_flags" word
    MATERIAL_PARAM_ADDRESS_MODE = 9, // texture U or V address mode, a 2-bit field of "Dt_flags"
};

// Flags dword of a material parameter descriptor (ShadingPropertyRecord::Flags).
enum MaterialParamFlag
{
    MATERIAL_PARAM_FLAG_NOT_SAVED = 0x1,      // skipped by LoadProperties / SaveProperties
    MATERIAL_PARAM_FLAG_ADDRESS_U = 0x20000,  // address-mode entry that reads the U field
    MATERIAL_PARAM_FLAG_ADDRESS_V = 0x40000,  // address-mode entry that reads the V field
};

// Bits of IMaterial::GetRenderFlags that are established. The other bits of the value are set by
// the individual materials and read by the render bucket sort in RendComp.
enum MaterialRenderFlag
{
    MATERIAL_RENDER_TRANSLUCENT = 0x2, // alpha-blended; the batcher puts it in bin 1
    MATERIAL_RENDER_BATCHED = 0x10,    // added by FBatchedMaterial around the inner material's flags
};

static const unsigned long MATERIAL_PARAM_DESC_SIZE = 0x4C;
// Descriptor shared by material factories and their controlling outer component.
struct MaterialAggregateDesc
{
    unsigned long size;
    const char* nameAt4;
    IDAComponent* outerAt8;
    void** innerOutAtC;
    const char* extraAt10;
};
// Material properties retain their contiguous 17-float storage.
static_assert(sizeof(D3DMATERIAL8) == 17 * sizeof(float), "material render block size");

inline Genresult SetMaterialBlock(IRenderPipeline* pipeline, const float* block)
{
    return pipeline->SetMaterial((const D3DMATERIAL8*)block);
}

inline Genresult GetMaterialBlock(IRenderPipeline* pipeline, float* block)
{
    return pipeline->GetMaterial((D3DMATERIAL8*)block);
}

// Borrowed index-buffer handle and draw offset.
struct IBScratch
{
    void* indexBuffer;          // IRPIndexBuffer handle
    unsigned long bias;         // RendComp: VMeshData+0x1C + VMeshRef.indexStart;
};

// Borrowed context for Bind, Teardown and Submit.
struct MaterialSubmitContext
{
    InstanceIndex inst;
    const Transform* world;
    const Transform* view;
    const RpVertexSrcDesc* sourceVertices; // +0x0C
    unsigned short* indices;    // deformable2 0
    VBListing* vbListing;
    IBScratch* ibScratch;
    IMaterial* replacedMaterial; // Original facegroup material while an override draws.
    void* materialContext; // Material-specific context; meaning remains unknown.
};

static_assert(offsetof(VBListing, baseVertex) == 8, "listing+8 base vertex");
static_assert(sizeof(VBListing) == 0xC, "VB listing 12 bytes");
static_assert(offsetof(IBScratch, bias) == 4, "scratch+4 IRPDraw bias");
static_assert(sizeof(IBScratch) == 8, "IB scratch 8 bytes");
static_assert(offsetof(MaterialSubmitContext, sourceVertices) == 0x0C, "ctx+0x0C source vertices");
static_assert(offsetof(MaterialSubmitContext, indices) == 0x10, "ctx+0x10 indices");
static_assert(offsetof(MaterialSubmitContext, vbListing) == 0x14, "ctx+0x14 listing");
static_assert(offsetof(MaterialSubmitContext, ibScratch) == 0x18, "ctx+0x18 IB scratch");
static_assert(offsetof(MaterialSubmitContext, replacedMaterial) == 0x1C, "ctx+0x1C material");
static_assert(sizeof(MaterialSubmitContext) == 0x24, "submit context 0x24");
