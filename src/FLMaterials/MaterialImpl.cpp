// CMaterialImpl, the base of the game materials of flmaterials.dll, with its inner unknown:
// parameter tables, initialization from the descriptor, loading and saving, and the shared
// bind, submit and teardown helpers. The material classes are in FLMaterialClasses.cpp and
// Wire2Material.cpp; the classes are declared in FLMaterialsInternal.h.
//
// Retail: flmaterials.dll, libs\include\IMaterialImpl.h.

#include "FLMaterialsInternal.h"
#include "ReadFile/ReadFile.h"
#include "Render/FvfSize.h"
#include "Render/PixelFormat.h"

#include <cstdlib>
#include <cstring>
#include <new>

// Helpers local to this file.
namespace
{
    const char* const g_ImplFile = "E:\\FL\\Scratch\\libs\\include\\IMaterialImpl.h";

    // DAT_067013ec raw PE bits 0x34000000: 2^-23, kept unspilled in x87 bounds.
    const double FLM_VERIFY_EPSILON = 0x1p-23;

    // Typed strings use the process heap because their values cross material boundaries.
    void FlmAssignString(unsigned long* slot, const char* newStr)
    {
        if (slot[1] != 0)
        {
            HeapFree(GetProcessHeap(), 0, (void*)(slot[1]));
            slot[1] = 0;
        }
        if (newStr == nullptr)
            return;

        const size_t len = std::strlen(newStr) + 1;
        void* copy = HeapAlloc(GetProcessHeap(), 0, len);
        slot[1] = (unsigned long)(copy);
        std::memcpy(copy, newStr, len);
    }

    // FUN_066f1b80: owned-interface-pointer swap -- AddRef the new pointer before
    // Release-ing the old one.
    void FlmAssignInterface(unsigned long* slot, IDAComponent* newIface)
    {
        IDAComponent* old = reinterpret_cast<IDAComponent*>((slot[1]));
        slot[1] = (unsigned long)(newIface);
        if (newIface != nullptr)
            newIface->AddRef();
        if (old != nullptr)
            old->Release();
    }

    // Release the old payload when its type changes, then copy by the new type.
    ShadingPropertyValue* FlmAssignTypedValue(ShadingPropertyValue* dest, const ShadingPropertyValue* src)
    {
        // Ownership helpers also accept raw tagged DWORD storage.
        const unsigned long newType = src->m_Type;
        if (dest->m_Type != newType)
            FlmReleaseTypedValue((unsigned long*)dest);
        dest->m_Type = newType;
        switch (newType)
        {
        case MATERIAL_PARAM_VECTOR3:
            dest->m_Payload2 = src->m_Payload2;
            dest->m_Payload1 = src->m_Payload1;
            dest->m_Payload0 = src->m_Payload0;
            break;
        case MATERIAL_PARAM_VECTOR4:
            dest->m_Payload3 = src->m_Payload3;
            dest->m_Payload2 = src->m_Payload2;
            dest->m_Payload1 = src->m_Payload1;
            dest->m_Payload0 = src->m_Payload0;
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            dest->m_Payload0 = src->m_Payload0;
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignString((unsigned long*)dest, (const char*)src->m_Payload0);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterface((unsigned long*)dest, reinterpret_cast<IDAComponent*>(src->m_Payload0));
            break;
        default:
            break;
        }
        return dest;
    }

    unsigned long FsOpen(IFileSystem* fileSystem, const char* path)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        return (unsigned long)(fileSystem
            ->OpenByDesc(&desc)); // +0x7C
    }

    bool FsRead(IFileSystem* fileSystem, unsigned long handle, void* buffer, unsigned long size)
    {
        unsigned long bytesRead = 0;
        const int result = fileSystem
                               ->Read(handle, buffer, size, &bytesRead, 0); // +0x14
        return result != 0 && bytesRead == size;
    }

    // FUN_066f30a0: required filesystem; only a successful four-byte read
    // publishes the caller output. The property decoder is a separate function.
    Genresult FlmReadPackedWord(IFileSystem* fileSystem, const char* path,
                                unsigned long* outValue)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        const unsigned long handle = fileSystem->OpenByDesc(&desc);
        if (handle == (unsigned long)(-1))
            return GR_GENERIC;
        unsigned long rawValue;
        unsigned long bytesRead = 0;
        const int readResult = fileSystem->Read(handle, &rawValue, 4, &bytesRead, 0);
        const bool read = readResult != 0 && bytesRead == 4;
        if (read)
            *outValue = rawValue;
        fileSystem->CloseFile(handle);
        return read ? GR_OK : GR_GENERIC;
    }

    unsigned long FlmUnpackTwoBitField(unsigned long value, int fieldIndex)
    {
        // FUN_066f2470: unknown field indices return zero.
        if (fieldIndex == 0)
            return value & 3ul;
        if (fieldIndex == 1)
            return (value >> 2) & 3ul;
        return 0;
    }

    // FUN_066f29b0: field0 deliberately falls through to field1.
    void FlmPackTwoBitField(unsigned long* inOutWord, unsigned long value, int fieldIndex)
    {
        if (fieldIndex == 0)
        {
            const unsigned long orig = *inOutWord;
            *inOutWord = orig ^ ((orig ^ value) & 3ul);
        }
        if (fieldIndex == 0 || fieldIndex == 1)
        {
            const unsigned long orig = *inOutWord;
            const unsigned long shifted = value << 2;
            *inOutWord = orig ^ ((orig ^ shifted) & 0xCul);
        }
    }

    // FUN_066f24a0 write descriptors and FUN_066f3160: UTF create/write.
    unsigned long FsOpenForWrite(IFileSystem* fileSystem, const char* path)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        desc.m_Implementation = "UTF";
        desc.m_Access = GENERIC_READ | GENERIC_WRITE;
        desc.m_Creation = CREATE_ALWAYS;
        return (unsigned long)(fileSystem
            ->OpenByDesc(&desc)); // +0x7C
    }

    bool FsWrite(IFileSystem* fileSystem, unsigned long handle, const void* buffer, unsigned long size)
    {
        unsigned long bytesWritten = 0;
        // +0x18: typed source, byte-count output, optional position override.
        const int result = fileSystem
                               ->Write(handle, buffer, size, &bytesWritten, nullptr);
        return result != 0 && bytesWritten == size;
    }

    // FUN_066f3160: UTF create/write descriptor; the third argument is
    // the caller's four-byte buffer, passed unchanged through Write.
    unsigned long FlmWriteSmallConfigValue(IFileSystem* fileSystem, const char* path,
                                            const unsigned long* value)
    {
        const unsigned long handle = FsOpenForWrite(fileSystem, path);
        if (handle == (unsigned long)(-1))
            return 0x80004005;
        const bool ok = FsWrite(fileSystem, handle, value, 4);
        fileSystem->CloseFile(handle);
        return ok ? 0ul : 0x80004005ul;
    }

    // Keep the copied property value alive through serialization and unwind cleanup.
    struct FlmScopedTypedValue
    {
        unsigned long words[5] = {};
        ~FlmScopedTypedValue() noexcept(false) { FlmReleaseTypedValue(words); }
    };

    Genresult RpDrawIndexed(IRPDraw* rpDraw, unsigned long prim, unsigned long start, unsigned long count,
                            const void* indices, unsigned long indexSpan)
    {
        return rpDraw->DrawIndexedPrimitive(
            prim, (unsigned int)(start), (unsigned int)(count),
            (unsigned int)((unsigned long)(indices)),
            (unsigned int)(indexSpan));
    }

    // Lock, copy through the vertex manager, unlock, then draw with the granted buffer offset.
    Genresult FlmFillMeshAndDraw(IRenderPipeline* pipeline, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                                unsigned long prim, unsigned long start, unsigned long count,
                                unsigned long ibStart, unsigned long indexSpan, unsigned long /*Flags*/)
    {
        // 066f60d0: all pointers required, and lock/draw results pass through.
        MaterialSubmitContext* submit = context;
        IVertexBufferManager* manager = vbMgr;
        const unsigned long requestedFvf =
            submit->sourceVertices->srcFvf;
        VertexMemoryLock lockOut;
        const Genresult result = manager->LockVertexMemory(requestedFvf, count, &lockOut);
        if (result < 0)
            return result;

        const unsigned long grantedFvf = lockOut.listing.fvf;
        unsigned long textureBytes = 0;
        unsigned long textureCount = (grantedFvf >> 8) & 0xf;
        unsigned long shift = 16;
        while (textureCount != 0)
        {
            // x86 masks the shift count to five bits.
            const unsigned long lane = (grantedFvf >> (shift & 31)) & 3;
            if (lane == D3DFVF_TEXTUREFORMAT2)
                textureBytes += 8;
            else if (lane == D3DFVF_TEXTUREFORMAT3)
                textureBytes += 12;
            else if (lane == D3DFVF_TEXTUREFORMAT4)
                textureBytes += 16;
            else
                textureBytes += 4;
            shift += 2;
            --textureCount;
        }
        const unsigned long stride = (unsigned long)(FvfPositionSize(grantedFvf) +
            FvfNormalSize(grantedFvf) + FvfColorSize(grantedFvf)) + textureBytes;
        void* destBase = (void*)((uintptr_t)(lockOut.vertices) -
            stride * start);
        manager->CopyVertexData(destBase, grantedFvf, submit->sourceVertices,
            start, count);
        manager->UnlockVertexMemory(&lockOut);
        void* indices = (void*)((uintptr_t)(submit->indices) +
            ibStart * 2);
        return pipeline->DrawIndexedPrimitiveVB(prim, lockOut.listing.vertexBuffer, lockOut.listing.baseVertex,
            count, indices, indexSpan, 0);
    }

    // LAB_066f3370: same draw core, with inline granted-FVF fill in retail.
    // FlmFillMeshAndDraw preserves that complete calculation and call sequence.
    Genresult SubmitRpDrawGeometry(IRPDraw* rpDraw, IRenderPipeline* pipeline, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                                 unsigned long prim, unsigned long start, unsigned long count,
                                 unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
    {
        return FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start, count, ibStart,
                              indexSpan, flags);
    }
} // namespace

// Typed property values own strings and interfaces according to their current type.

// Release the value resource for its current type, then clear the payload.
void FlmReleaseTypedValue(unsigned long* slot)
{
    const unsigned long oldType = slot[0];
    if (oldType == MATERIAL_PARAM_STRING || oldType == MATERIAL_PARAM_TEXTURE_NAME)
    {
        if (slot[1] != 0)
        {
            HeapFree(GetProcessHeap(), 0, (void*)(slot[1]));
            slot[1] = 0;
        }
        return;
    }
    if (oldType == MATERIAL_PARAM_COMPONENT)
    {
        IDAComponent* old = reinterpret_cast<IDAComponent*>((slot[1]));
        slot[1] = 0;
        if (old != nullptr)
            old->Release();
        slot[1] = 0; // Retail repeats the clear after the Release callback.
        return;
    }
    slot[1] = 0;
}

// Raw property storage needs its own assignment path, distinct from typed values.
void FlmAssignStringRaw(void** slot, const unsigned long* value)
{
    if (*slot != nullptr)
    {
        std::free(*slot);
        *slot = nullptr;
    }
    const char* source = (const char*)(value[1]);
    if (source == nullptr)
        return;

    const size_t len = std::strlen(source) + 1;
    void* copy = std::malloc(len);
    if (copy == nullptr)
        throw std::bad_alloc();
    *slot = copy;
    // All four retail bodies reload Value[1] after publishing the
    // allocation. Preserve that order even when Value aliases Slot.
    source = (const char*)(value[1]);
    char* dest = (char*)(copy);
    char character;
    do
    {
        character = *source++;
        *dest++ = character;
    } while (character != '\0');
}

void FlmAssignInterfaceRaw(void** slot, IDAComponent* newIface)
{
    IDAComponent* old = static_cast<IDAComponent*>((*slot));
    *slot = newIface;
    if (newIface != nullptr)
        newIface->AddRef();
    if (old != nullptr)
        old->Release();
}

// Type-nine properties use descriptor-owned sub-blocks.

// Sub-block setters take the new type and a pointer to the untagged payload.
void FlmSetDescriptorSubBlockValue(unsigned long* subBlock, int newType, const void* valuePtr)
{
    const int oldType = (int)(subBlock[0]);
    if (oldType != newType)
        FlmReleaseTypedValue(subBlock);
    subBlock[0] = (unsigned long)(newType);
    const int* values = (const int*)(valuePtr);
    switch (newType)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case 10:
        subBlock[1] = (unsigned long)(valuePtr);
        break;
    case MATERIAL_PARAM_FLOAT:
        subBlock[1] = (unsigned long)(values[0]);
        break;
    case MATERIAL_PARAM_VECTOR3:
        subBlock[3] = (unsigned long)(values[2]);
        subBlock[2] = (unsigned long)(values[1]);
        subBlock[1] = (unsigned long)(values[0]);
        break;
    case MATERIAL_PARAM_VECTOR4:
        subBlock[4] = (unsigned long)(values[3]);
        subBlock[3] = (unsigned long)(values[2]);
        subBlock[2] = (unsigned long)(values[1]);
        subBlock[1] = (unsigned long)(values[0]);
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        FlmAssignString(subBlock, (const char*)(valuePtr));
        break;
    case MATERIAL_PARAM_COMPONENT:
        // COM ownership requires a mutable face from this const payload parameter.
        FlmAssignInterface(subBlock,
                          reinterpret_cast<IDAComponent*>(const_cast<void*>(valuePtr)));
        break;
    default:
        break;
    }
}

// Try the direct draw and existing vertex listing before copying vertices.
Genresult FlmMeshDrawPass(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                          unsigned long prim, unsigned long start, unsigned long count,
                          unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
{
    MaterialSubmitContext* submit = context;
    if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        const uintptr_t ibBase = submit->ibScratch->bias;
        const Genresult result = RpDrawIndexed(rpDraw, prim, start, count,
            (const void*)(ibBase + ibStart), indexSpan);
        if (result >= 0)
            return result;
    }

    // Every listing explicitly discards a failed RpDraw result here.
    Genresult result = (Genresult)(-1);
    if (submit->vbListing != nullptr)
    {
        const VBListing* listing = submit->vbListing;
        result = pipeline->DrawIndexedPrimitiveVB(prim, listing->vertexBuffer,
            listing->baseVertex + start, count,
            (void*)((uintptr_t)(submit->indices) + ibStart * 2),
            indexSpan, 0);
    }
    if (result >= 0 || submit->sourceVertices == nullptr || count == 0 || indexSpan == 0)
        return result;
    return FlmFillMeshAndDraw(pipeline, vbMgr, context, prim, start, count, ibStart,
                             indexSpan, flags);
}

// FUN_066f3ca0: only the first payload word of each typed block is cleared.
FlmMaterialParamDesc* FlmMaterialParamDesc::Construct()
{
    m_Type0 = 0;
    m_Value0[0] = 0;
    m_Type1 = 0;
    m_Value1[0] = 0;
    m_Type2 = 0;
    m_Value2[0] = 0;
    m_Path = 0;
    m_ShortTag = nullptr;
    m_Name = nullptr;
    m_Metadata = nullptr;
    return this;
}

// FUN_066f3de0, including fragments LAB_066f3e5e/066f3f09:
// header stores precede three ordered type-dependent assignments.
void FlmMaterialParamDesc::Set(int type, unsigned long flags, const char* tag, const char* nameText,
                               const char* metadataText, const void* currentValue,
                               const void* minimumValue, const void* maximumValue)
{
    m_Path = flags;
    m_ShortTag = tag;
    m_Name = nameText;
    m_Metadata = metadataText;
    FlmSetDescriptorSubBlockValue(&m_Type0, type, currentValue);
    FlmSetDescriptorSubBlockValue(&m_Type1, type, minimumValue);
    FlmSetDescriptorSubBlockValue(&m_Type2, type, maximumValue);
}

// FUN_066f3cd0: borrowed header clear, then typed resource cleanup in
// reverse order. RAII keeps earlier subblocks on the retail EH path.
void FlmMaterialParamDesc::Reset()
{
    m_Path = 0;
    m_ShortTag = nullptr;
    m_Name = nullptr;
    m_Metadata = nullptr;
    struct ReleaseSubBlock
    {
        unsigned long* value;
        ~ReleaseSubBlock() noexcept(false) { FlmReleaseTypedValue(value); }
    };
    ReleaseSubBlock first{&m_Type0};
    ReleaseSubBlock second{&m_Type1};
    ReleaseSubBlock third{&m_Type2};
}

// FUN_066f1fc0 (thiscall): the typed load result is committed through Slot26 only
// after successful I/O. Type6/default cases still commit their zero value.
bool CMaterialImpl::LoadDeclaredParameter(IFileSystem* fileSystem, unsigned char* entry,
                                          unsigned long index)
{
    FlmScopedTypedValue value;
    const unsigned long type = *(const unsigned long*)(entry + 0x10);
    value.words[0] = type;
    if (type == MATERIAL_PARAM_ADDRESS_MODE)
    {
        const char* path = *(const char* const*)(entry + 4);
        unsigned long rawValue;
        if (FlmReadPackedWord(fileSystem, path, &rawValue) < 0)
            return false;
        const unsigned long flags = *(const unsigned long*)entry;
        const int fieldIndex = (flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 && (flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0 ? 1 : 0;
        value.words[1] = FlmUnpackTwoBitField(rawValue, fieldIndex);
        StoreParameterValue(index, entry, value.words);
        return true;
    }
    if (type >= MATERIAL_PARAM_INTEGER && type <= MATERIAL_PARAM_WRAP_MODE && type != MATERIAL_PARAM_COMPONENT)
    {
        const char* path = *(const char* const*)(entry + 4);
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        IFileSystem* fs = fileSystem;
        const unsigned long handle = fs->OpenByDesc(&desc);
        if (handle == (unsigned long)-1)
            return false;
        if (type == MATERIAL_PARAM_STRING || type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            const unsigned long size = fs->GetSize(handle, 0);
            char* buffer = new (std::nothrow) char[size];
            if (buffer == nullptr)
            {
                fs->CloseFile(handle);
                return false;
            }
            const bool ok = FsRead(fs, handle, buffer, size);
            fs->CloseFile(handle);
            if (!ok)
                return false; // Retail 066f2272 branches before buffer delete.
            FlmAssignString(value.words, buffer);
            delete[] buffer;
        }
        else
        {
            const unsigned long size = type == MATERIAL_PARAM_VECTOR3 ? 12ul : type == MATERIAL_PARAM_VECTOR4 ? 16ul : 4ul;
            const bool ok = FsRead(fs, handle, value.words + 1, size);
            fs->CloseFile(handle);
            if (!ok)
                return false;
            if (type == MATERIAL_PARAM_WRAP_MODE)
                value.words[1] = (value.words[1] >> 4) & 0xful;
        }
    }
    StoreParameterValue(index, entry, value.words);
    return true;
}

// FUN_066f24a0 (thiscall).
bool CMaterialImpl::SaveParameterToFileSystem(IFileSystem* fileSystem, const unsigned char* entry,
                                              unsigned long index)
{
    FlmScopedTypedValue value;
    const unsigned long type = *(const unsigned long*)(entry + 0x10);
    value.words[0] = type;
    const unsigned long* raw = (const unsigned long*)(GetParameterAddress(index));
    if (raw == nullptr)
        return false;
    switch (type)
    {
    case MATERIAL_PARAM_VECTOR4: value.words[4] = raw[3]; [[fallthrough]];
    case MATERIAL_PARAM_VECTOR3:
        value.words[3] = raw[2];
        value.words[2] = raw[1];
        [[fallthrough]];
    case MATERIAL_PARAM_INTEGER: case MATERIAL_PARAM_FLOAT: case MATERIAL_PARAM_WRAP_MODE: case MATERIAL_PARAM_ADDRESS_MODE: case 10:
        value.words[1] = raw[0];
        break;
    case MATERIAL_PARAM_STRING: case MATERIAL_PARAM_TEXTURE_NAME:
        FlmAssignString(value.words, (const char*)(raw[0]));
        break;
    case MATERIAL_PARAM_COMPONENT:
        FlmAssignInterface(value.words, reinterpret_cast<IDAComponent*>((raw[0])));
        break;
    default:
        break;
    }
    const char* path = *(const char* const*)(entry + 4);
    if (type == MATERIAL_PARAM_COMPONENT || type == 0 || type > MATERIAL_PARAM_ADDRESS_MODE)
        return true;
    if (type == MATERIAL_PARAM_WRAP_MODE)
    {
        unsigned long packed = 0;
        const unsigned long handle = FsOpen(fileSystem, path);
        if (handle != (unsigned long)(-1))
        {
            unsigned long readValue;
            if (FsRead(fileSystem, handle, &readValue, 4))
                packed = readValue;
            fileSystem->CloseFile(handle);
        }
        packed ^= (packed ^ (value.words[1] << 4)) & 0xf0ul;
        // 066f28cb / 066f2924 reread the path after filesystem callbacks.
        const char* writePath = *(const char* const*)(entry + 4);
        return (long)(FlmWriteSmallConfigValue(fileSystem, writePath, &packed)) >= 0;
    }
    if (type == MATERIAL_PARAM_ADDRESS_MODE)
    {
        unsigned long packed = 0;
        FlmReadPackedWord(fileSystem, path, &packed);
        const unsigned long flags = *(const unsigned long*)(entry);
        const int fieldIndex = (flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 && (flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0 ? 1 : 0;
        FlmPackTwoBitField(&packed, value.words[1], fieldIndex);
        // 066f28cb / 066f2924 reread the path after filesystem callbacks.
        const char* writePath = *(const char* const*)(entry + 4);
        return (long)(FlmWriteSmallConfigValue(fileSystem, writePath, &packed)) >= 0;
    }
    const void* buffer = value.words + 1;
    unsigned long size = 4;
    if (type == MATERIAL_PARAM_VECTOR3)
        size = 12;
    else if (type == MATERIAL_PARAM_VECTOR4)
        size = 16;
    else if (type == MATERIAL_PARAM_STRING || type == MATERIAL_PARAM_TEXTURE_NAME)
    {
        buffer = (const char*)(value.words[1]);
        size = (unsigned long)(std::strlen((const char*)(buffer))) + 1;
    }
    const unsigned long handle = FsOpenForWrite(fileSystem, path);
    if (handle == (unsigned long)(-1))
        return false;
    const bool ok = FsWrite(fileSystem, handle, buffer, size);
    fileSystem->CloseFile(handle);
    return ok;
}

CMaterialImpl::CMaterialImpl()
    : m_Pipeline(nullptr),
      m_TextureLibrary(nullptr),
      m_VertexBufferManager(nullptr),
      m_RpDraw(nullptr),
      m_InstanceName(nullptr),
      m_TextureBlock(nullptr),
      m_TextureVerifyCount(0),
      m_AlphaBlend(0),
      m_OneBitAlpha(0)
{
    for (int index = 0; index < 17; ++index)
        m_MaterialBlock[index] = 0.0f;
    m_MaterialBlock[0] = 1.0f;
    m_MaterialBlock[5] = 1.0f;
    m_MaterialBlock[10] = 1.0f;
}

// The Colorize (066f45bd), Wire (066fafc1), Wire2 (066fbc51), Shadow, EngineGlow (066f529b) and
// HUDAnim (066ffa98) factories clear all 17 words, then seed only Diffuse and Ambient RGBA to
// white.
void CMaterialImpl::SeedWhiteMaterialBlock()
{
    for (int index = 0; index < 17; ++index)
        m_MaterialBlock[index] = index < 8 ? 1.0f : 0.0f;
}

// The base part is destroyed after the class's own destructor, also when that one throws
// (retail's unwind funclets 06700c30 / 06700d30 / 06700eb0 call 066f6ec0 for the same reason).
CMaterialImpl::~CMaterialImpl() noexcept(false)
{
    ReleaseMaterialResources();
}

void CMaterialImpl::ReleaseMaterialResources()
{
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                               index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
        int* playbackGroupID = (int*)(entry + 4);
        if (*playbackGroupID != -1)
        {
            m_TextureLibrary->DecRefByID(*playbackGroupID);
            *playbackGroupID = -1;
        }
    }
    // 06700643 -> 0670071b: all groups are released before reverse element teardown.
    if (m_TextureBlock != nullptr)
    {
        for (unsigned long remaining = m_TextureVerifyCount; remaining != 0; --remaining)
        {
            unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                                   (remaining - 1) * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
            std::free(*(void**)(entry));
            *(void**)(entry) = nullptr;
        }
    }
    delete[] m_TextureBlock;
    m_TextureBlock = nullptr;
    m_TextureVerifyCount = 0;
    m_TextureLibrary = nullptr;
    m_Pipeline = nullptr;
    m_VertexBufferManager = nullptr;
    std::free(m_InstanceName); // 06700661: owned name, after texture-array destruction.
    m_InstanceName = nullptr;
}

Genresult DACOM_API CMaterialImpl::CInner::QueryInterface(const char* iid, void** out)
{
    // LAB_066f5830, map 06701980: one IMaterial face at offset zero, then null.
    if (std::strcmp(iid, Iids::g_Material) == 0)
    {
        IMaterial* face = m_Owner;
        face->AddRef(); // AddRef precedes publishing the output, and may call the outer.
        *out = face;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CMaterialImpl::CInner::AddRef()
{
    return ++m_RefCount;
}

unsigned long DACOM_API CMaterialImpl::CInner::Release()
{
    // LAB_066f5190: saturating decrement, reset before callback into owner teardown.
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        if (m_Owner != nullptr)
            m_Owner->ScalarDeletingDestructor(1);
    }
    return remaining;
}

Genresult DACOM_API CMaterialImpl::Initialize(IDAComponent* outer)
{
    // FUN_066F1210 — QI then Release (container holds the objects).
    if (outer == nullptr)
        return GR_GENERIC;

    Genresult result = outer->QueryInterface(Iids::g_TextureLibraryA, (void**)(&m_TextureLibrary));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, g_ImplFile, 0xAD, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_ITextureLibrary\n");
        return GR_GENERIC;
    }
    m_TextureLibrary->Release();

    result = outer->QueryInterface(Iids::g_RenderPipeline8B, (void**)(&m_Pipeline));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, g_ImplFile, 0xB3, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IRenderPipeline\n");
        return GR_GENERIC;
    }
    m_Pipeline->Release();

    result = outer->QueryInterface(Iids::g_RPDraw, (void**)(&m_RpDraw));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, g_ImplFile, 0xB9, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IRPDraw\n");
        return GR_GENERIC;
    }
    m_RpDraw->Release();

    result = outer->QueryInterface(Iids::g_VertexBufferManager,
                                   (void**)(&m_VertexBufferManager));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, g_ImplFile, 0xBF, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IVertexBufferManager\n");
        return GR_GENERIC;
    }
    m_VertexBufferManager->Release();

    void* paramBase = nullptr;
    const unsigned long paramCount = GetParameterTable(&paramBase);
    unsigned char* descriptors = (unsigned char*)(paramBase);
    m_TextureVerifyCount = 0;
    for (unsigned long index = 0; index < paramCount; ++index)
    {
        const unsigned char* entry = descriptors + index * FLM_PARAM_DESC_SIZE;
        if (*(const unsigned long*)(entry + 0x10) == 7)
            ++m_TextureVerifyCount;
    }
    if (m_TextureVerifyCount != 0)
    {
        const size_t wordCount = (size_t)(m_TextureVerifyCount) *
                                 (FLM_TEXTURE_VERIFY_ENTRY_SIZE / sizeof(unsigned long));
        m_TextureBlock = new unsigned long[wordCount];
        for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
        {
            unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                                   index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
            *(void**)(entry) = nullptr;
            *(int*)(entry + 4) = -1;
            *(unsigned long*)(entry + 8) = 0;
            *(unsigned long*)(entry + 0x1C) = 4;
            *(unsigned long*)(entry + 0x20) = 0;
            *(unsigned long*)(entry + 0x24) = 0;
            entry[0x28] = 0;
        }
    }
    for (unsigned long index = 0; index < paramCount; ++index)
    {
        unsigned char* entry = descriptors +
                               index * FLM_PARAM_DESC_SIZE;
        StoreParameterValue(index, entry, entry + 0x10);
    }

    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::LoadFromFileSystem(IFileSystem* fileSystem)
{
    // LAB_066f13e0: bit0 skips loading; failed mandatory (bit2) entries
    // report a diagnostic, while the loop and final success continue.
    void* base = nullptr;
    const unsigned long count = GetParameterTable(&base);
    for (unsigned long index = 0; index < count; ++index)
    {
        unsigned char* entry = (unsigned char*)(base) + index * FLM_PARAM_DESC_SIZE;
        if ((*entry & 1) != 0)
            continue;
        if (LoadDeclaredParameter(fileSystem, entry, index) ||
            (*(const unsigned long*)(entry) & 4) == 0)
            continue;

        const char* instance = m_InstanceName != nullptr ? m_InstanceName : "(Unnamed)";
        const char* classObject = ClassName();
        const char* description = *(const char* const*)(entry + 8);
        char message[0x2000];
        FormatFdumpText(message, "Unable to load parameter '%s' for '%s' (%s)\n",
                  description, instance, classObject);
        g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", g_ImplFile, 0xfd, message);
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::SaveProperties(IFileSystem* fileSystem)
{
    // LAB_066f14f0: save each descriptor with bit 0 clear. A failed write is
    // reported, but the loop continues and returns -1 after the last entry.
    void* base = nullptr;
    const unsigned long count = GetParameterTable(&base);

    Genresult result = GR_OK;
    for (unsigned long index = 0; index < count; ++index)
    {
        unsigned char* entry = (unsigned char*)(base) + index * FLM_PARAM_DESC_SIZE;
        if ((*entry & 1) != 0)
            continue;
        if (SaveParameterToFileSystem(fileSystem, entry, index))
            continue;

        const char* instance = m_InstanceName != nullptr ? m_InstanceName : "(Unnamed)";
        const char* classObject = ClassName();
        const char* description = *(const char* const*)(entry + 8);
        char message[0x2000];
        FormatFdumpText(message, "Unable to save parameter '%s' for '%s' (%s)\n",
                  description, instance, classObject);
        g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", g_ImplFile, 0x119, message);
        result = (Genresult)(-1);
    }
    return result;
}

Genresult DACOM_API CMaterialImpl::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // 066f15d0.
    Setup();
    Bind(nullptr);
    const Genresult verify = PipelineVerifyState(m_Pipeline);
    Teardown(nullptr);
    return verify;
}

Genresult DACOM_API CMaterialImpl::ResolveTextures(float /*Delta*/)
{
    // LAB_066f1610: mandatory storage/library, unsigned count re-read each iteration.
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                               index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
        const int playbackGroupID = *(const int*)(entry + 4);
        unsigned long* handle = (unsigned long*)(entry + 8);
        if (playbackGroupID == -1)
            *handle = 0;
        else if (entry[0x28] == 0)
            m_TextureLibrary->GetFrame(playbackGroupID, -1, handle);
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::Teardown(MaterialSubmitContext* context)
{
    // 066f3330: per-vertex colour is reset only when the context enabled it. The pipeline (+0x4)
    // is never null-tested in flmaterials.dll: a failed QI in Initialize fails the creation.
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                          unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                          unsigned long flags)
{
    // LAB_066f3370: the shared draw of Colorize, EngineGlow and HUDIcon.
    return SubmitRpDrawGeometry(m_RpDraw, m_Pipeline, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CMaterialImpl::SetName(const char* name)
{
    // LAB_066f1670: at most 64 bytes, lowercased.
    std::free(m_InstanceName);
    m_InstanceName = nullptr;
    if (name == nullptr)
        return GR_OK;

    size_t nameBytes = std::strlen(name) + 1;
    if (nameBytes > 64)
        nameBytes = 64;
    m_InstanceName = (char*)(std::malloc(nameBytes));
    if (m_InstanceName == nullptr)
        throw std::bad_alloc(); // Same allocation failure as retail operator new.
    std::strncpy(m_InstanceName, name, nameBytes);
    m_InstanceName[nameBytes - 1] = '\0';
    _strlwr(m_InstanceName);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetName(char* out, unsigned long size)
{
    // LAB_066f16e0: the only early return is an unset name.
    if (m_InstanceName == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_InstanceName, size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::CopyClassName(char* out, unsigned long size)
{
    // FUN_066f1720: two virtual class-name reads; mandatory output and size.
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetPassCount(int* out)
{
    if (out != nullptr)
        *out = 1;
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetRenderFlags(unsigned long* out)
{
    *out = 8; // 066f2d80: Backdrop / Starsphere, Glass, PlanetWater and Shadow; no alpha bit
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetParameterCount(unsigned long* outCount)
{
    // 066f1770: virtual Slot27(null), then mandatory output publication.
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    // Copy the indexed declared-property descriptor including its owned typed values.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return (Genresult)-1;

    const ShadingPropertyRecord* entry = static_cast<const ShadingPropertyRecord*>(base) + index;
    ShadingPropertyRecord* out = static_cast<ShadingPropertyRecord*>(outDesc);
    // Preserve the four ordered stores even when the output aliases the source.
    out->flags = entry->flags;
    out->name = entry->name;
    out->description = entry->description;
    out->callback = entry->callback;

    FlmAssignTypedValue(&out->current, &entry->current);
    FlmAssignTypedValue(&out->minimum, &entry->minimum);
    FlmAssignTypedValue(&out->maximum, &entry->maximum);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetParameterValue(unsigned long index, void* inOutDesc)
{
    // Read the live property into the caller's typed value with ownership preserved.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return (Genresult)-1;

    const ShadingPropertyRecord* entry = static_cast<const ShadingPropertyRecord*>(base) + index;
    const unsigned long realType = entry->current.m_Type;

    ShadingPropertyValue* result = static_cast<ShadingPropertyValue*>(inOutDesc);
    if (result->m_Type != realType)
        FlmReleaseTypedValue((unsigned long*)result);
    result->m_Type = realType;

    void* raw = GetParameterAddress(index);
    if (raw == nullptr)
        return (Genresult)-1;
    const unsigned long* rawWords = (const unsigned long*)raw;

    // 066f1c29 reloads the output type after virtual Slot28 returns.
    switch (result->m_Type)
    {
    case MATERIAL_PARAM_VECTOR3:
        result->m_Payload2 = rawWords[2];
        result->m_Payload1 = rawWords[1];
        result->m_Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_VECTOR4:
        result->m_Payload3 = rawWords[3];
        result->m_Payload2 = rawWords[2];
        result->m_Payload1 = rawWords[1];
        result->m_Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case 10:
        result->m_Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        FlmAssignString((unsigned long*)result, (const char*)rawWords[0]);
        return GR_OK;
    case MATERIAL_PARAM_COMPONENT:
        FlmAssignInterface((unsigned long*)result, reinterpret_cast<IDAComponent*>(rawWords[0]));
        return GR_OK;
    default:
        return GR_OK;
    }
}

Genresult DACOM_API CMaterialImpl::SetParameterValue(unsigned long index, void* value)
{
    // Validate before storing the indexed property.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return (Genresult)-1;

    ShadingPropertyRecord* entry = static_cast<ShadingPropertyRecord*>(base) + index;
    if (!ValueWithinDeclaredRange(index, entry, value))
        return (Genresult)-1;
    StoreParameterValue(index, entry, value);
    return GR_OK; // Independent of Slot26's result, as in retail.
}

Genresult __thiscall CMaterialImpl::InitializeFromDescriptor(void* /*Arg*/)
{
    return GR_OK;
}

Genresult __thiscall CMaterialImpl::ApplyInitialRenderStates(void* /*Arg*/)
{
    return GR_OK;
}

Genresult __thiscall CMaterialImpl::Setup()
{
    // LAB_066f1da0: resolve new groups before dropping old IDs.
    void* resolvedRecord; // Retail does not preclear the Slot12 output scratch.
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                               index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
        ITextureLibrary2* library = m_TextureLibrary;
        const int oldPlaybackGroupID = *(int*)(entry + 4);
        int* playbackGroupID = (int*)(entry + 4);
        unsigned long* resolvedHandle = (unsigned long*)(entry + 8);
        const char* name = *(const char* const*)(entry);
        unsigned char* singleFrameFlag = entry + 0x28;
        *resolvedHandle = 0;
        *playbackGroupID = -1;
        *singleFrameFlag = 1;
        bool verified = true;
        if (name != nullptr)
        {
            NameKey query = {name, DACOM_CRC::GetCRC32(name)};
            if (library->FindTextureByCRC(&query, &resolvedRecord) >= 0)
            {
                int frameCount;
                library->GetFrameCount(resolvedRecord, &frameCount);
                *singleFrameFlag = frameCount == 1 ? 1 : 0;
                if (library->CreatePlaybackGroup(resolvedRecord, playbackGroupID) >= 0 &&
                    *singleFrameFlag != 0)
                    library->GetFrame(*playbackGroupID, 0, resolvedHandle);
                library->ReleaseTextureRecord(resolvedRecord);
            }
            else
            {
                name = *(const char* const*)(entry);
                verified = std::strcmp(name, "(None)") == 0;
            }
        }
        if (oldPlaybackGroupID != -1)
            library->DecRefByID(oldPlaybackGroupID);
        if (verified)
            continue;

        char message[0x2000];
        name = *(const char* const*)(
            (const unsigned char*)(m_TextureBlock) +
            index * FLM_TEXTURE_VERIFY_ENTRY_SIZE);
        FormatFdumpText(message, "texture verify failed: %s: %s",
                     m_InstanceName, name);
        FlmFdump(FDUMP_NOTICE, g_ImplFile, 0x23F, "NOTICE", message);
    }
    // The zero-count branch also reaches this tail; it uses threshold 1.0.
    RecomputeOpacityFlags();
    return GR_OK;
}

bool __thiscall CMaterialImpl::ValueWithinDeclaredRange(unsigned long index, void* entry, void* value)
{
    // Require the declared type, then check the type-specific range.
    const ShadingPropertyRecord* record = static_cast<const ShadingPropertyRecord*>(entry);
    const ShadingPropertyValue* typed = static_cast<const ShadingPropertyValue*>(value);
    const unsigned long entryType = record->current.m_Type; // +0x10
    if (entryType != typed->m_Type)
        return false;

    unsigned long componentCount = 0;
    if (entryType == MATERIAL_PARAM_FLOAT)
        componentCount = 1;
    else if (entryType == MATERIAL_PARAM_VECTOR3)
        componentCount = 3;
    else if (entryType == MATERIAL_PARAM_VECTOR4)
        componentCount = 4;
    else
        return true; // non-range types: retail always accepts

    const float* lo = (const float*)(&record->minimum.m_Payload0); // +0x28
    const float* hi = (const float*)(&record->maximum.m_Payload0); // +0x3C
    const float* val = (const float*)(&typed->m_Payload0);         // Value+4

    for (unsigned long component = 0; component < componentCount; ++component)
    {
        // Unordered passes both tests.
        if ((double)(val[component]) >=
            (double)(hi[component]) + FLM_VERIFY_EPSILON)
            return false;
        if ((double)(val[component]) <=
            (double)(lo[component]) - FLM_VERIFY_EPSILON)
            return false;
    }
    return true;
}

Genresult __thiscall CMaterialImpl::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    void* raw = GetParameterAddress(index);
    if (raw != nullptr)
    {
        const unsigned long* srcWords = (const unsigned long*)(value);
        unsigned long* destWords = (unsigned long*)(raw);
        switch (srcWords[0])
        {
        case MATERIAL_PARAM_VECTOR3:
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_VECTOR4:
            destWords[3] = srcWords[4];
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignStringRaw((void**)(raw), srcWords);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterfaceRaw((void**)(raw),
                                  reinterpret_cast<IDAComponent*>((srcWords[1])));
            break;
        default:
            break;
        }
    }

    // 066f2b21: the entry and its ShortTag are required by retail.
    const char* shortTag = *(const char* const*)(
        (const unsigned char*)(entry) + 4);
    if (shortTag[0] == 'D' && shortTag[1] == 'c' && shortTag[2] == '\0')
    {
        m_MaterialBlock[4] = m_MaterialBlock[0];
        m_MaterialBlock[5] = m_MaterialBlock[1];
        m_MaterialBlock[6] = m_MaterialBlock[2];
        m_MaterialBlock[7] = m_MaterialBlock[3];
        return GR_OK;
    }
    if (shortTag[0] == 'O' && shortTag[1] == 'c' && shortTag[2] == '\0')
        RecomputeOpacityFlags();
    return GR_OK;
}

void CMaterialImpl::RecomputeOpacityFlags()
{
    // Shared 066f2bf5 and Colorize 066f4c43. Equal/greater/unordered clear the flag.
    m_AlphaBlend = m_MaterialBlock[3] < (float)(CLOAK_COLORIZE_THRESHOLD) ? 1 : 0;
    m_OneBitAlpha = 0;
    if (m_AlphaBlend != 0)
        return;
    int actualFormat = PixelFormatFromD3D(0); // FUN_06700690(0)
    const unsigned long handle = m_TextureBlock[2];
    if (handle == 0)
        return;
    if (m_Pipeline->GetTextureFormat((void*)(handle), &actualFormat) < 0)
        return;
    // FUN_067006b0: DAT_067040f0 (Render/PixelFormat.h).
    const PixelFormatDesc* actualDescriptor = PixelFormatGetDesc(actualFormat);
    m_OneBitAlpha = actualDescriptor->alpha.bits == 1 ? 1 : 0;
    if ((actualFormat >= TEXTURE_FORMAT_DXT1 && actualFormat <= TEXTURE_FORMAT_DXT5) ||
        (PixelFormatGetDesc(actualFormat)->hasAlpha & 0xff) != 0)
        m_AlphaBlend = m_OneBitAlpha == 0 ? 1 : 0;
    else
        m_AlphaBlend = 0;
}

unsigned long __thiscall CMaterialImpl::GetParameterTable(void** outBase)
{
    // FUN_066F2CD0: the zero-property base.
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

void* __thiscall CMaterialImpl::GetParameterAddress(unsigned long /*Index*/)
{
    return nullptr;
}

// Apply this texture entry's coordinates and wrapping to the selected stage.
void CMaterialImpl::ApplyTssFromTextureBlock(unsigned long stage, const unsigned long* block)
{
    unsigned long const coord = (block[7] >= 4) ? (block[7] - 4) : 0;
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_TEXCOORDINDEX, coord);
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_ADDRESSU, block[8] + 1);
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_ADDRESSV, block[9] + 1);
}

// Block+0x08, the texture handle handed to the pipeline's SetTexture (vt+0x108) right before
// the stage setup above.
unsigned long CMaterialImpl::TextureHandleAt(const unsigned long* block) const
{
    return block[2];
}

bool CMaterialImpl::ContextWantsColorVertex(MaterialSubmitContext* context) const
{
    if (context == nullptr)
        return false;
    const RpVertexSrcDesc* source = (context)->sourceVertices;
    if (source == nullptr)
        return false;
    return source->diffuse.base != nullptr;
}

float CMaterialImpl::GetDiffuseAlpha() const
{
    return m_MaterialBlock[3];
}

void CMaterialImpl::TeardownCandidateIgnoringResult(MaterialSubmitContext* context)
{
    // 066f42e0 / 066f5010 / 066f6240: optional candidate, result discarded.
    if (context == nullptr)
        return;
    MaterialSubmitContext* submit = context;
    if (submit->replacedMaterial == nullptr)
        return;
    ShadowBatchedReference batched;
    if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        (static_cast<IBatchedMaterial*>(batched.object))->Teardown(context);
    else
        submit->replacedMaterial->Teardown(context);
}

Genresult CMaterialImpl::SubmitCandidateGeometry(MaterialSubmitContext* context, unsigned long primType,
                                                unsigned long start, unsigned long count,
                                                unsigned long ibStart,
                                                unsigned long indexSpan,
                                                unsigned long flags)
{
    // 066f4220: caller owns the optional candidate checks and material flag.
    MaterialSubmitContext* submit = context;
    ShadowBatchedReference batched;
    if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        return (static_cast<IBatchedMaterial*>(batched.object))->Submit(context, primType, start,
            count, ibStart, indexSpan, flags);
    return submit->replacedMaterial->Submit(context, primType, start,
        count, ibStart, indexSpan, flags);
}
