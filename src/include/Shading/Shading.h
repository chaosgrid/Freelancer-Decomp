// The public ABI of the shading libraries (Shading.dll): texture queries, shading property values,
// ITextureLibrary2, IMaterialLibrary, the material batcher and IMatAnimLibrary.
//
// ShadingPropertyValue is a tagged DWORD payload with explicit string and component ownership;
// scalar payloads keep their bit patterns and their lifetime is managed explicitly.
//
// Retail: Shading.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IBatchedMaterial.h"
#include "Render/IMaterial.h"

#include <cstddef>
#include <cstring>

// Tagged DWORD payload with explicit string/component ownership.
// Scalar payloads retain their bit patterns; lifetime is managed explicitly.
struct ShadingPropertyValue
{
    unsigned long m_Type;       // +0x00
    unsigned long m_Payload0;   // +0x04
    unsigned long m_Payload1;   // +0x08
    unsigned long m_Payload2;   // +0x0C
    unsigned long m_Payload3;   // +0x10

    void SetType(unsigned long newType)
    {
        // Changing the tag releases its old owned payload; the same tag preserves it.
        if (newType == m_Type)
        {
            m_Type = newType;
            return;
        }
        if (m_Type == MATERIAL_PARAM_STRING || m_Type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            if (m_Payload0 != 0)
                HeapFree(GetProcessHeap(), 0, (void*)m_Payload0);
        }
        else if (m_Type == MATERIAL_PARAM_COMPONENT)
        {
            IDAComponent* component = (IDAComponent*)m_Payload0;
            m_Payload0 = 0; // Clear before and after the foreign Release callback.
            if (component != nullptr)
                component->Release();
        }
        m_Payload0 = 0;
        m_Type = newType;
    }

    void ReleaseOwnedPayload()
    {
        // FUN_06eb1660: only ProcessHeap strings (5/7) and COM values (6)
        // have ownership.  The tag itself deliberately remains unchanged.
        if (m_Type == MATERIAL_PARAM_STRING || m_Type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            if (m_Payload0 != 0)
                HeapFree(GetProcessHeap(), 0, (void*)m_Payload0);
        }
        else if (m_Type == MATERIAL_PARAM_COMPONENT)
        {
            IDAComponent* component = (IDAComponent*)m_Payload0;
            m_Payload0 = 0; // Clear before and after the foreign Release callback.
            if (component != nullptr)
                component->Release();
        }
        m_Payload0 = 0;
    }

    void Assign(unsigned long newType, const void* source)
    {
        // Copy scalar words, own strings, and retain component references.
        SetType(newType);

        switch (newType)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            m_Payload0 = (unsigned long)source;
            break;
        case MATERIAL_PARAM_FLOAT:
            m_Payload0 = *(const unsigned long*)source;
            break;
        case MATERIAL_PARAM_VECTOR3:
            m_Payload2 = ((const unsigned long*)source)[2];
            m_Payload1 = ((const unsigned long*)source)[1];
            m_Payload0 = ((const unsigned long*)source)[0];
            break;
        case MATERIAL_PARAM_VECTOR4:
            m_Payload3 = ((const unsigned long*)source)[3];
            m_Payload2 = ((const unsigned long*)source)[2];
            m_Payload1 = ((const unsigned long*)source)[1];
            m_Payload0 = ((const unsigned long*)source)[0];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            // Replace an old string even when the type stays the same.
            if (m_Payload0 != 0)
                HeapFree(GetProcessHeap(), 0, (void*)m_Payload0);
            m_Payload0 = 0;
            const char* text = (const char*)source;
            if (text == nullptr)
                break;

            const size_t size = std::strlen(text) + 1;
            char* copy = (char*)HeapAlloc(GetProcessHeap(), 0, size);
            m_Payload0 = (unsigned long)copy;
            // Publish before copying; the copy is mandatory.
            std::memcpy(copy, text, size);
            break;
        }
        case MATERIAL_PARAM_COMPONENT:
        {
            IDAComponent* previous = (IDAComponent*)m_Payload0;
            // Source is a const view; component reference management needs its mutable face.
            IDAComponent* component = static_cast<IDAComponent*>(const_cast<void*>(source));
            m_Payload0 = (unsigned long)component;
            if (component != nullptr)
                component->AddRef();
            if (previous != nullptr)
                previous->Release();
            break;
        }
        default:
            break;
        }
    }

    // Shading.dll FUN_06eb1d40 (retail's assignment, which returns this): the tag of source,
    // then its payload; strings are copied, components AddRef'd (Shading's Material.cpp).
    void CopyFrom(const ShadingPropertyValue* source);
};

struct ShadingPropertyRecord
{
    unsigned long flags;                   // +0x00
    const char* name;                       // +0x04
    const char* description;                // +0x08
    void* callback;                         // +0x0C
    ShadingPropertyValue current;          // +0x10
    ShadingPropertyValue minimum;          // +0x24 lower bound of the range check
    ShadingPropertyValue maximum;          // +0x38 upper bound of the range check

    // Shading.dll FUN_06eb2a60, retail's constructor, run on each schema record at its first
    // use: clears the metadata, the three tags and first payload words; returns this
    // (Shading's Material.cpp).
    ShadingPropertyRecord* Construct();
};

static_assert(sizeof(ShadingPropertyValue) == 0x14, "retail typed property value stride");
static_assert(offsetof(ShadingPropertyRecord, current) == 0x10, "property current +0x10");
static_assert(offsetof(ShadingPropertyRecord, minimum) == 0x24, "property minimum +0x24");
static_assert(offsetof(ShadingPropertyRecord, maximum) == 0x38, "property maximum +0x38");
static_assert(sizeof(ShadingPropertyRecord) == 0x4C, "retail property record stride");

static const char g_IIDImaData[] = "IMAData";
static const char g_IIDImaInstance[] = "IMAInstance";


// Index into the pixel-format tables (ITextureLibrary2::GetGroupPixelFormat,
// IRenderPipeline::GetTextureFormat); DAT_06ed51d8 maps it to the D3DFMT / FourCC value.
enum TextureFormatIndex
{
    TEXTURE_FORMAT_UNKNOWN = 0,
    TEXTURE_FORMAT_P8 = 1, // 8-bit palettized: uploads carry a palette
    TEXTURE_FORMAT_R8G8B8 = 2,
    TEXTURE_FORMAT_R5G6B5 = 3,
    TEXTURE_FORMAT_X1R5G5B5 = 4,
    TEXTURE_FORMAT_A4R4G4B4 = 5,
    TEXTURE_FORMAT_A1R5G5B5 = 6,
    TEXTURE_FORMAT_A8R8G8B8 = 7,
    TEXTURE_FORMAT_X8R8G8B8 = 8,
    TEXTURE_FORMAT_DXT1 = 10,
    TEXTURE_FORMAT_DXT2 = 11,
    TEXTURE_FORMAT_DXT3 = 12,
    TEXTURE_FORMAT_DXT4 = 13,
    TEXTURE_FORMAT_DXT5 = 14,
};

// Wrap mode of a texture playback (ITextureLibrary2::SetWrapMode / GetWrapMode): what happens
// when the elapsed time leaves [0, duration].
enum TexturePlaybackWrap
{
    TEXTURE_WRAP_CLAMP = 0,    // elapsed time stops at the ends
    TEXTURE_WRAP_LOOP = 1,     // elapsed time wraps around (fmod by the duration)
    TEXTURE_WRAP_PING_PONG = 2, // the playback direction reverses at the ends
};

// Frame argument of ITextureLibrary2::GetFrame / GetTextureFrame / SetFrameHandle / SetFrameRect
// when it is not a frame index.
enum TextureFrameSelector
{
    TEXTURE_FRAME_CURRENT = -1, // the playback's current frame (GetFrame)
    TEXTURE_FRAME_LAST = -2,    // the last frame of the record
};

// The slots of ITextureLibrary2::SetGenericSlot / GetGenericSlot that the library reads;
// slots 1, 5 and 6 have no reader.
enum TextureLibrarySlot
{
    TEXTURE_SLOT_LOD_LOAD = 0,        // TEXTURE_LOD_LOAD: nonzero skips the mip levels above the size limit
    TEXTURE_SLOT_SQUARE = 2,          // 1 square when the device needs it, 2 always
    TEXTURE_SLOT_POWER_OF_TWO = 3,    // 1 or 2 rounds the size up to powers of two
    TEXTURE_SLOT_LOD_SIZE_LIMIT = 4,  // TEXTURE_LOD_LOAD_MIN: the largest width and height loaded; 0 none
};

// Texture groups, records, frames and playback state share one library object.
struct ITextureLibrary2 : IDAComponent
{
    // 3/4 +0x0C/+0x10 LAB_06ec0d10/0d30: generic dword-slot array at this+0x10 (7 words),
    // indexed by TextureLibrarySlot.
    virtual Genresult DACOM_API SetGenericSlot(int index, unsigned long value) = 0;
    virtual Genresult DACOM_API GetGenericSlot(int index, unsigned long* out) = 0;
    // LAB_06ec1c40: load every child below "Texture library" and return the
    // id of the resulting texture group.
    virtual Genresult DACOM_API LoadTextureGroup(IFileSystem* fileSystem, int* outGroupID) = 0; // 5 +0x14 RET 0xC
    // FUN_06ec18b0: load one named child below "Texture library".
    virtual Genresult DACOM_API LoadTextureLibrary(IFileSystem* fileSystem, const char* name) = 0; // 6 +0x18 RET 0xC
    // +0x1C: RET 8 includes stack this; ECX is unused at entry (06ec1f30, exe 0041b080).
    virtual Genresult DACOM_API GarbageCollect(int groupID) = 0;
    // 8 +0x20 LAB_06ec2060: advance every playing entry's frame clock.
    virtual Genresult DACOM_API TickAllPlayback(int unused, float deltaSeconds) = 0;
    // 9/10 +0x24/+0x28 FUN_06ec20f0/21a0: rename/read a texture entry by id.
    virtual Genresult DACOM_API SetGroupName(int id, const char* name) = 0;
    virtual Genresult DACOM_API GetGroupName(int id, char* buf, unsigned long size) = 0;
    // 11 +0x2C LAB_06ec2760: find-or-create by name, returns via slot-12 style handle (§15.1).
    virtual Genresult DACOM_API FindOrCreateByName(const char* name, void** outTex) = 0;
    // 12 +0x30 LAB_06ec2810 RET 0xC: Query+4 = CRC, *OutTex = texture object (node+0x10).
    virtual Genresult DACOM_API FindTextureByCRC(void* query, void** outTex) = 0;
    // 13 +0x34 LAB_06ec3050: AddRef SourceRecord, hand back an id for slots 29–43.
    virtual Genresult DACOM_API CreatePlaybackGroup(void* sourceRecord, int* outID) = 0;
    // 14 +0x38 LAB_06ec2870: DecRef a texture RECORD pointer (FUN_06ec0bd0(record, flag=1)).
    // Callers pass FindTextureByCRC OutTex / FTexShape+0x00, not an integer id.
    virtual Genresult DACOM_API ReleaseTextureRecord(void* record) = 0;
    // 15/16 +0x3C/+0x40 FUN_06ec3140 / LAB_06ec3260: AddRef/DecRef a texture entry by id.
    virtual Genresult DACOM_API AddRefByID(int id) = 0;
    virtual Genresult DACOM_API DecRefByID(int id) = 0;
    // 17 +0x44 LAB_06ec2890: bounded copy of a resolved entry's name.
    virtual Genresult DACOM_API CopyName(void* node, char* buf, unsigned long size) = 0;
    // 18 +0x48 LAB_06ec28e0: replace a record's name and re-index it in the
    // by-name map. The port's name lookup is a linear scan over merged entries.
    virtual Genresult DACOM_API SetRecordName(void* record, const char* name) = 0;
    // 19 +0x4C LAB_06ec29d0: place a texture id into a record's child slot,
    // creating an anonymous texture record when the id is not registered.
    virtual Genresult DACOM_API SetSubTexture(void* record, int index, int textureID) = 0;
    // 20/21 +0x50/+0x54 LAB_06ec2bf0/2d60: write one frame's handle / UV rect.
    virtual Genresult DACOM_API SetFrameHandle(void* record, int index, unsigned long handle) = 0;
    virtual Genresult DACOM_API SetFrameRect(void* record, int index, float u0, float v0, float u1,
                                             float v1) = 0;
    // 22 +0x58 LAB_06ec2ee0 RET 0x10: tex* from slot 12, frame, out 5 dwords (handle+UV).
    // frame==-2 → last. Miss/null: 0,0,0,1.0,1.0 and EAX=-1. flmaterials efxshadow after +0x30.
    virtual Genresult DACOM_API GetTextureFrame(void* tex, int frame, unsigned long* out) = 0;
    // 23 +0x5C FUN_06ec3780: multi-frame record's first child's GPU pixel format.
    // Retail stdcall RET 0x10 = this + Record + Unused + OutFormat (Unused unread).
    virtual Genresult DACOM_API GetGroupPixelFormat(void* record, void* unused, int* outFormat) = 0;
    // 24/25/26 +0x60/+0x64/+0x68 LAB_06ec2fc0/2fe0/3000: TileRate + frame count on a record (§15.1).
    virtual Genresult DACOM_API SetTileRate(void* record, float value) = 0;
    virtual Genresult DACOM_API GetTileRate(void* record, float* out) = 0;
    virtual Genresult DACOM_API GetFrameCount(void* record, int* out) = 0;
    // 27 +0x6C FUN_06ec3290: resolve an id-map entry to the corresponding
    // texture record. Retail returns -1 for id==-1/miss and leaves Out intact.
    virtual Genresult DACOM_API ResolveTextureRecord(int id, void** out) = 0;
    virtual Genresult DACOM_API GetFrame(int id, int frame, unsigned long* out) = 0; // 28 +0x70 RET 0x10
    // 29–37 playback-state accessors on record+0x18, keyed by id.
    virtual Genresult DACOM_API SetElapsedTime(int id, float seconds) = 0;
    virtual Genresult DACOM_API GetElapsedTime(int id, float* out) = 0;
    virtual Genresult DACOM_API SetFrameIndex(int id, unsigned int index) = 0;
    virtual Genresult DACOM_API GetFrameIndex(int id, unsigned int* out) = 0;
    virtual Genresult DACOM_API SetLocalRate(int id, float value) = 0;
    virtual Genresult DACOM_API GetEffectiveRate(int id, float* out) = 0;
    virtual Genresult DACOM_API SetWrapMode(int id, int mode) = 0;
    virtual Genresult DACOM_API GetWrapMode(int id, int* out) = 0;
    virtual Genresult DACOM_API AdvanceTime(int id, float deltaSeconds) = 0;
    // 38 +0x98 LAB_06ec2240: peek next group id.
    virtual Genresult DACOM_API PeekNextGroupID(unsigned long* out) = 0;
    // 39 +0x9C LAB_06ec2260: ordinal 0 maps to reserved id 0; later ordinals
    // enumerate the named-group tree and return its stored id.
    virtual Genresult DACOM_API EnumGroup(int index, int* outID) = 0;
    // 40 +0xA0: root canonical count or named-group playback member count.
    virtual Genresult DACOM_API GetSubCount(int id, int* out) = 0;
    virtual Genresult DACOM_API EnumTexture(int id, int index, void** outRecord) = 0; // 41 +0xA4
    virtual Genresult DACOM_API AddSubTexture(int groupID, void* record) = 0;
    virtual Genresult DACOM_API RemoveSubTexture(int groupID, void* record) = 0;
    virtual Genresult DACOM_API PickGPUFormat(const unsigned long* src, unsigned long* outID) = 0; // 44 +0xB0 RET 0xC
    // 45 +0xB4 FUN_06ec1950: allocate a fresh unnamed group with no playback members.
    virtual Genresult DACOM_API AllocateNewTextureID(int* outID) = 0;
};

// Material animation key data shared by the library and its instances.
struct MaDelta
{
    float duration; // +0 slot 5 tick
    // Per-second change of the matching MaKey value (FillUVMatrix): A and B are
    // offsets, C and D are scales less one.
    float rateA; // +4
    float rateB; // +8
    float rateC; // +C
    float rateD; // +10
};

static_assert(sizeof(MaDelta) == 0x14, "FMaDelta 0x14");

struct MaKey
{
    float a;
    float b;
    float c;
    float d;
};

static_assert(sizeof(MaKey) == 0x10, "FMaKey 0x10");

struct MaKeyBlock
{
    unsigned long count; // +0 MACount
    unsigned long flags; // +4 MAFlags
    MaDelta* deltas;    // +8 MADeltas
    MaKey* keys;        // +C MAKeys
};

class IImaData : public IDAComponent
{
public:
    virtual MaKeyBlock* DACOM_API KeyBlock() = 0;
    virtual void DACOM_API CRCOut(unsigned long* out) = 0;
};

class IImaInstance : public IDAComponent
{
public:
    virtual MaKeyBlock* DACOM_API GetKeyBlock() = 0;
    virtual void DACOM_API ResetTime() = 0;
    virtual void DACOM_API Tick(float dt) = 0;
    virtual unsigned char DACOM_API FillUVMatrix(float* out) = 0;
};

// Borrowed library master payload; ownership changes through library operations.
struct MaterialLibraryRecord
{
    unsigned long refCount;
    IMaterial* material;
};

// Key of a material map rule (IMaterialLibrary::AddMapRule; the "name" selector of the
// [MaterialMap] ini lines gives 0, everything else 1).
enum MaterialMapRuleKey
{
    MAP_RULE_NAME = 0, // the pattern matches the material name
    MAP_RULE_TYPE = 1, // the pattern matches the material type
};

struct IMaterialLibrary : IDAComponent
{
    // 3 +0x0C 06ecd1d0: prepend a compiled mapping rule; Key 0 matches
    // material name, Key 1 matches material type. Deformable2 uses Key 0.
    virtual Genresult DACOM_API AddMapRule(int key, const char* pattern, const char* typeName) = 0;
    // 4 +0x10 06ecd360: exact Key/Pattern lookup; third argument unused.
    virtual Genresult DACOM_API FindMapRule(int key, const char* pattern, void* unused,
                                            char* outType) = 0;
    // Match name/type rules and copy the mapped type; Unused is ignored.
    virtual Genresult DACOM_API RemapType(const char* name, const char* type,
                                          void* unused, char* outType) = 0;
    // 6 +0x18 06ecd480: remove the first exact Key/Pattern rule.
    virtual Genresult DACOM_API RemoveMapRule(int key, const char* pattern) = 0;
    virtual Genresult DACOM_API AllocateGroup(unsigned long* outID) = 0; // 7 +0x1C
    virtual Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem, void* extra) = 0; // 8 +0x20 RET 0xC
    // 9 +0x24 LAB_06eccce0: unimplemented in retail
    // — unconditional `return 0xFFFFFFF9` ignoring both args.
    virtual Genresult DACOM_API UnsupportedOperation(void* arg1, void* arg2) = 0;
    // 10 +0x28 LAB_06ecccf0: delete one group, or clear the library for id 0.
    virtual Genresult DACOM_API DeleteGroup(int groupID) = 0;
    // Verify one group, or all materials when GroupId is zero.
    virtual Genresult DACOM_API ApplyVerifyGroup(int groupID, void* context, void* extra) = 0;
    // Resolve one group, or all materials when GroupId is zero.
    virtual Genresult DACOM_API ResolveTexturesGroup(int groupID, float delta) = 0;
    // 13/14 +0x34/+0x38 FUN_06ecd080/0130: set/get the name stored on a group node.
    virtual Genresult DACOM_API SetGroupName(int groupID, const char* name) = 0;
    virtual Genresult DACOM_API GetGroupName(int groupID, char* buffer, unsigned long size) = 0;
    virtual Genresult DACOM_API FindOrCreate(const char* name, const char* type,
                                             IDAComponent* aggregateOuter, IMaterial** out) = 0; // 15 +0x3C
    // 16 +0x40 RET 0xC LAB_06ecd5c0: lookup by the query's CRC, AddRef, no create. Miss → −1.
    virtual Genresult DACOM_API FindMaterialByCRC(const NameKey* query, IMaterial** out) = 0;
    // Add to the material map and, for nonzero GroupId, to the group.
    virtual Genresult DACOM_API AddMaterial(int groupID, const NameKey* record, IMaterial* material) = 0;
    virtual Genresult DACOM_API RemoveMaterial(unsigned long groupID, const NameKey* record) = 0; // 18 +0x48 RET 0xC
    // 19 +0x4C LAB_06ecd830: group-tree size plus reserved group zero.
    virtual Genresult DACOM_API GetGroupCount(unsigned long* outCount) = 0;
    // Enumerate group IDs, including the reserved group zero.
    virtual Genresult DACOM_API EnumGroup(unsigned long index, unsigned long* outID) = 0;
    // 21/22 +0x54/+0x58 FUN_06ecd8f0/d990: group member count/enumeration;
    // group zero addresses the complete material map.
    virtual Genresult DACOM_API GetGroupMaterialCount(unsigned long groupID, int* outCount) = 0;
    virtual Genresult DACOM_API EnumGroupMaterial(unsigned long groupID, unsigned long index,
                                                   IMaterial** out) = 0;
    // 23 +0x5C LAB_06ecdaa0: grow the process-wide 8-byte record array through
    // Index, mark the selected record active, and copy Value[0] into record+4.
    virtual Genresult DACOM_API SetGlobalRecord(unsigned long index,
                                                 const unsigned long* value) = 0;
    // 24/25 +0x60/+0x64 LAB_06ecdc10/dc40: overwrite/read record+4.
    virtual Genresult DACOM_API SetGlobalRecordValue(unsigned long index,
                                                      const unsigned long* value) = 0;
    virtual Genresult DACOM_API GetGlobalRecordValue(unsigned long index,
                                                      unsigned long* outValue) = 0;
    // 26 +0x68: borrowed master record, remap byte, aggregate outer.
    virtual MaterialLibraryRecord* DACOM_API CreateAfterMap(const char* name, const char* type,
                                               unsigned char remap, IDAComponent* aggregateOuter) = 0;
};

// Flush callbacks; FieldA/FieldB are borrowed tags stored with the queued record.
struct IMaterialBatcherEvents : IDAComponent
{
    virtual void DACOM_API BeginFlush(unsigned char clear) = 0;                         // 3 +0x0c
    virtual void DACOM_API EndFlush(unsigned char clear) = 0;                           // 4 +0x10
    virtual void DACOM_API BeginRecord(void* material, void* fieldA, void* fieldB) = 0; // 5 +0x14
    virtual void DACOM_API EndRecord(void* material, void* fieldA, void* fieldB) = 0;   // 6 +0x18
};

// Kind of a batching rule (IMaterialBatcher2::AddRule; the "type" and "name" keys of the
// [BatchedMaterials] ini section).
enum BatchRuleKind
{
    BATCH_RULE_TYPE = 1, // the pattern matches the material type
    BATCH_RULE_NAME = 2, // the pattern matches the material name
};

// Sort order of a batcher bin (IMaterialBatcher2::SetBinSortKind, ini key Bin1SortOrder).
enum BatchSortOrder
{
    BATCH_SORT_ASCENDING = 2,           // records by ascending sort key
    BATCH_SORT_DESCENDING = 3,          // records by descending sort key
    BATCH_SORT_ASCENDING_TRIANGLES = 4,  // as BATCH_SORT_ASCENDING, then the triangles of every record by ascending depth
    BATCH_SORT_DESCENDING_TRIANGLES = 5, // as BATCH_SORT_DESCENDING, then the triangles of every record by descending depth
};

// Queues geometry in two ordered bins and drives flush callbacks.
struct IMaterialBatcher2 : IDAComponent
{
    // 3 +0x0C 06ec8f20: Clear compiled name/type rules.
    virtual Genresult DACOM_API ClearRules() = 0;
    // 4 +0x10 06ec8fa0: Append Kind/pattern rule.
    virtual Genresult DACOM_API AddRule(unsigned long kind, const char* pattern) = 0;
    // 5 +0x14 06ec9080: Remove first exact Kind/pattern rule.
    virtual Genresult DACOM_API RemoveRule(unsigned long kind, const char* pattern) = 0;
    // 6 +0x18 06ec9140: Select one of two queue bins.
    virtual Genresult DACOM_API SelectBin(unsigned long index) = 0;
    // 7 +0x1C 06ec9160: Set queue sorting kind.
    virtual Genresult DACOM_API SetBinSortKind(unsigned long index, void* value) = 0;
    // 8 +0x20 06ec9190: Set signed bin ordering key; negative disables batching.
    virtual Genresult DACOM_API SetBinOrder(unsigned long index, long key) = 0;
    // 9 +0x24 06ec9270: Flush one indexed bin.
    virtual Genresult DACOM_API FlushBin(unsigned long index, unsigned char clear) = 0;
    // 10 +0x28 06ec9350: Flush bins in configured order.
    virtual Genresult DACOM_API FlushAll(unsigned char clear) = 0;
    // 11 +0x2C 06ec9570: Draw immediately or queue context/geometry in the selected bin.
    virtual Genresult DACOM_API Submit(IMaterial* material, MaterialSubmitContext* context,
                                       unsigned long primType, unsigned long start,
                                       unsigned long count, unsigned long ibStart,
                                       unsigned long indexSpan, void* sortDepth,
                                       unsigned long flags) = 0;
    // 12 +0x30 06ec9480: Clear both bin queues and synchronize frame value.
    virtual Genresult DACOM_API ClearBins() = 0;
    // 13 +0x34 06ec9560: Retail success stub; ignores argument.
    virtual Genresult DACOM_API NoOp(void* arg) = 0;
    // 14 +0x38 06ec99f0: Publish/AddRef events sink and Release previous sink.
    virtual Genresult DACOM_API SetEvents(void* newValue) = 0;
    // 15 +0x3C 06ec9a20: Return referenced events sink.
    virtual Genresult DACOM_API GetEvents(void* arg) = 0;
    // 16 +0x40 06ec9a40: Set borrowed record tag (BeginRecord/EndRecord argument 2).
    virtual Genresult DACOM_API SetRecordTag(void* value) = 0;
    // 17 +0x44 06ec9a50: Get borrowed record tag.
    virtual Genresult DACOM_API GetRecordTag(void* arg) = 0;
    // 18 +0x48 06ec9a70: Set borrowed tag context (BeginRecord/EndRecord argument 3).
    virtual Genresult DACOM_API SetRecordTagContext(void* value) = 0;
    // 19 +0x4C 06ec9a80: Get borrowed tag context.
    virtual Genresult DACOM_API GetRecordTagContext(void* arg) = 0;
};

struct IMatAnimLibrary : IDAComponent
{
    // Load the MaterialAnim directories into an opaque group.
    virtual void* DACOM_API LoadAnimationGroup(IFileSystem* fileSystem) = 0;
    // +0x10 LAB_06ec70c0 RET 4: null/-1 no-op; first erase current data CRCs
    // from the library map, then release all group references and the group.
    virtual Genresult DACOM_API UnloadAnimationGroup(void* arg) = 0;
    // +0x14 LAB_06ec7190 RET 0xC: the query's CRC -> IMAInstance; Unused ignored.
    virtual Genresult DACOM_API CreateAnimationInstance(int unused, const NameKey* query, IImaInstance** outInstance) = 0;
    // +0x18 LAB_06ec7430 RET 8: Filter==-1 ticks every linked instance.
    virtual Genresult DACOM_API TickAnimationInstances(int filter, float dt) = 0;
};
