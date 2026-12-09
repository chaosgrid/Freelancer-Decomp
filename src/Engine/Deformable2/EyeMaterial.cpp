// The EyeMaterial implementation: parameter table and values, texture and colour state, setup,
// bind and submit of the material, and its factory registration.
//
// Retail: Deformable2.dll, EyeMaterial.

#include "EyeMaterial.h"
#include "Render/PixelFormat.h" // this module's DAT_06602c30 / DAT_06602c88, FUN_06600d90..FUN_06600dc0

#include <cstdint>
#include <cstring>
#include <cmath>
#include <new>

// Helpers local to this file.
namespace
{
    // .data:06602ad0: the __FILE__ of the one FDUMP site in the material code (line 0x23F).
    const char* const g_FdumpFileMaterialImpl =
        "C:\\work\\builds\\dalibs\\DALIBS~1\\build\\include\\imaterialimpl.h";

    // .data:066031ac: four zero bytes, the Description of every EyeMaterial parameter.
    const char g_ParamNoDescription[4] = {0, 0, 0, 0};
    // .data:06602b30.
    const char* const g_TextureNameNone = "(None)";
    // .rdata:066013fc and .rdata:0660140c: the defaults / ranges LAB_065ff750 hands FUN_065ffab0
    // by address.
    const float g_ParamZeros[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const float g_ParamOnes[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    // .rdata:06601578: FLT_EPSILON, the slack of LAB_065ff470's range test.
    const float PARAM_RANGE_SLACK = 1.1920928955078125e-07f;
    // .rdata:06601580 (a double): FUN_066001c0's dead zone.
    const double EYE_UV_DEAD_ZONE = 1.0e-4;

    void* DwordToPointer(unsigned long value)
    {
        return (void*)((uintptr_t)(value));
    }

    unsigned long PointerToDword(const void* pointer)
    {
        return (unsigned long)((uintptr_t)(pointer));
    }

    Genresult MaterialFsResult(bool ok)
    {
        return (Genresult)(((unsigned long)(ok ? 1 : 0) - 1) & 0x80004005);
    }

    void FillMaterialWriteDesc(FileSystemDesc* desc, const char* key)
    {
        desc->Init(key, g_FileSystemName);
        desc->Implementation = "UTF";
        desc->Access = 0xC0000000;
        desc->Creation = 2;
    }

    // FUN_066003a0 (FS, Key, Out): Read(h, &Data, 4, &Got, 0); *Out = Data only when the read
    // answered non-zero with Got == 4.
    Genresult MaterialFsReadDword(IFileSystem* fs, const char* key, unsigned long* out)
    {
        FileSystemDesc desc;
        desc.Init(key, g_FileSystemName);
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            unsigned long data;
            unsigned long got;
            if (fs->Read((unsigned long)(handle), &data, 4, &got, 0) != 0 && got == 4)
            {
                *out = data;
                ok = true;
            }
            fs->CloseFile((unsigned long)(handle));
        }
        return MaterialFsResult(ok);
    }

    // FUN_06600460: FUN_066003a0 with the dword moved through FLD/FSTP float.
    Genresult MaterialFsReadFloat(IFileSystem* fs, const char* key, float* out)
    {
        FileSystemDesc desc;
        desc.Init(key, g_FileSystemName);
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            float data;
            unsigned long got;
            if (fs->Read((unsigned long)(handle), &data, 4, &got, 0) != 0 && got == 4)
            {
                *out = data;
                ok = true;
            }
            fs->CloseFile((unsigned long)(handle));
        }
        return MaterialFsResult(ok);
    }

    // FUN_06600520 (FS, Key, Count, Out, OutCount): with OutCount, Count = min(GetSize(h, 0) >> 2,
    // Count) is stored through it first; then Read(h, Out, Count * 4) must deliver all of it.
    Genresult MaterialFsReadFloats(IFileSystem* fs, const char* key, unsigned long count,
                                   float* out, unsigned long* outCount)
    {
        FileSystemDesc desc;
        desc.Init(key, g_FileSystemName);
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            if (outCount != nullptr)
            {
                const unsigned long available = fs->GetSize((unsigned long)(handle), 0) >> 2;
                if (available < count)
                    count = available;
                *outCount = count;
            }
            const unsigned long bytes = count * 4;
            unsigned long got;
            ok = fs->Read((unsigned long)(handle), out, bytes, &got, 0) != 0 && got == bytes;
            fs->CloseFile((unsigned long)(handle));
        }
        return MaterialFsResult(ok);
    }

    Genresult MaterialFsReadBlock(IFileSystem* fs, const char* key, unsigned long size,
                                  char** out)
    {
        FileSystemDesc desc;
        desc.Init(key, g_FileSystemName);
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            if (size == 0)
                size = fs->GetSize((unsigned long)(handle), 0);
            char* const block = new (std::nothrow) char[size];
            if (block != nullptr)
            {
                *out = block;
                unsigned long got;
                ok = fs->Read((unsigned long)(handle), block, size, &got, 0) != 0 &&
                      got == size;
            }
            fs->CloseFile((unsigned long)(handle));
        }
        return MaterialFsResult(ok);
    }

    // IFileSystem::Write +0x18: (h, Src, Size, &Done, 0).
    bool MaterialFsWrite(IFileSystem* fs, int handle, const void* src, unsigned long size)
    {
        unsigned long done;
        return fs->Write((unsigned long)(handle), src, size, &done, nullptr) != 0 &&
               done == size;
    }

    // FUN_066006d0 (FS, Key, Src): 4 bytes.
    Genresult MaterialFsWriteDword(IFileSystem* fs, const char* key, const void* src)
    {
        FileSystemDesc desc;
        FillMaterialWriteDesc(&desc, key);
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            ok = MaterialFsWrite(fs, handle, src, 4);
            fs->CloseFile((unsigned long)(handle));
        }
        return MaterialFsResult(ok);
    }

    // FUN_06600790 (FS, Key, Count, Src): Count * 4 bytes.
    Genresult MaterialFsWriteFloats(IFileSystem* fs, const char* key, unsigned long count,
                                    const void* src)
    {
        FileSystemDesc desc;
        FillMaterialWriteDesc(&desc, key);
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            ok = MaterialFsWrite(fs, handle, src, count * 4);
            fs->CloseFile((unsigned long)(handle));
        }
        return MaterialFsResult(ok);
    }

    // FUN_06600850 (FS, Key, Size, Src): Size bytes.
    Genresult MaterialFsWriteBlock(IFileSystem* fs, const char* key, unsigned long size,
                                   const void* src)
    {
        FileSystemDesc desc;
        FillMaterialWriteDesc(&desc, key);
        bool ok = false;
        const int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            ok = MaterialFsWrite(fs, handle, src, size);
            fs->CloseFile((unsigned long)(handle));
        }
        return MaterialFsResult(ok);
    }

    // FUN_065fe590 (cdecl: Flags, Which): Which 0 -> Flags & 3, 1 -> (Flags >> 2) & 3, else 0.
    unsigned long MaterialAddressModeBits(unsigned long flags, int which)
    {
        if (which == 0)
            return flags & 3;
        if (which == 1)
            return (flags >> 2) & 3;
        return 0;
    }

    // The pair index a type-9 parameter works on (inlined twice): 0 = U, 1 = V.
    int MaterialAddressModeWhich(unsigned long flags)
    {
        if ((flags & MATERIAL_PARAM_FLAG_ADDRESS_U) != 0)
            return 0;
        if ((flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0)
            return 1;
        return 0;
    }
} // namespace

// =============================================================================================
// MaterialParamValue
// =============================================================================================

MaterialParamValue::MaterialParamValue()
    : Type(MATERIAL_PARAM_NONE)
{
    Value[0] = 0;
}

MaterialParamValue::MaterialParamValue(int inType)
    : Type(MATERIAL_PARAM_NONE)
{
    Value[0] = 0;
    if (inType != MATERIAL_PARAM_NONE)
        Clear();
    Type = inType;
}

MaterialParamValue::~MaterialParamValue()
{
    Clear();
}

// Retail: 0x065fe5c0
void MaterialParamValue::Clear()
{
    if (Type == MATERIAL_PARAM_STRING || Type == MATERIAL_PARAM_TEXTURE_NAME)
    {
        if (Value[0] != 0)
        {
            HeapFree(GetProcessHeap(), 0, DwordToPointer(Value[0]));
            Value[0] = 0;
        }
        Value[0] = 0;
        return;
    }
    if (Type == MATERIAL_PARAM_COMPONENT)
    {
        IDAComponent* const com = static_cast<IDAComponent*>((DwordToPointer(Value[0])));
        Value[0] = 0;
        if (com != nullptr)
        {
            com->Release();
            Value[0] = 0;
        }
        return;
    }
    Value[0] = 0;
}

// Retail: 0x065fe620
void MaterialParamValue::DupString(const char* src)
{
    if (Value[0] != 0)
    {
        HeapFree(GetProcessHeap(), 0, DwordToPointer(Value[0]));
        Value[0] = 0;
    }
    if (src == nullptr)
        return;
    const size_t length = std::strlen(src) + 1;
    char* const copy = (char*)(HeapAlloc(GetProcessHeap(), 0, length));
    Value[0] = PointerToDword(copy);
    std::memcpy(copy, src, length);
}

// Retail: 0x065fe930
void MaterialParamValue::SwapCom(IDAComponent* newCom)
{
    IDAComponent* const old = static_cast<IDAComponent*>((DwordToPointer(Value[0])));
    Value[0] = PointerToDword(newCom);
    if (newCom != nullptr)
        newCom->AddRef();
    if (old != nullptr)
        old->Release();
}

MaterialParamValue& MaterialParamValue::operator=(const MaterialParamValue& src)
{
    // The old value is cleared by the OLD type when the types differ, then copied by the new
    // one.
    if (src.Type != Type)
        Clear();
    Type = src.Type;
    switch (src.Type)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        Value[0] = src.Value[0];
        break;
    case MATERIAL_PARAM_VECTOR4:
        Value[3] = src.Value[3];
        // fall through
    case MATERIAL_PARAM_VECTOR3:
        Value[2] = src.Value[2];
        Value[1] = src.Value[1];
        Value[0] = src.Value[0];
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        DupString((const char*)(DwordToPointer(src.Value[0])));
        break;
    case MATERIAL_PARAM_COMPONENT:
        SwapCom(static_cast<IDAComponent*>((DwordToPointer(src.Value[0]))));
        break;
    default:
        break;
    }
    return *this;
}

void MaterialParamValue::Set(int inType, unsigned long arg)
{
    if (inType != Type)
        Clear();
    Type = inType;
    const unsigned long* const source = (const unsigned long*)(DwordToPointer(arg));
    switch (inType)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        Value[0] = arg;
        break;
    case MATERIAL_PARAM_FLOAT:
        Value[0] = source[0];
        break;
    case MATERIAL_PARAM_VECTOR4:
        Value[3] = source[3];
        // fall through
    case MATERIAL_PARAM_VECTOR3:
        Value[2] = source[2];
        Value[1] = source[1];
        Value[0] = source[0];
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        DupString((const char*)(DwordToPointer(arg)));
        break;
    case MATERIAL_PARAM_COMPONENT:
        SwapCom(static_cast<IDAComponent*>((DwordToPointer(arg))));
        break;
    default:
        break;
    }
}

// =============================================================================================
// MaterialParamDesc / MaterialTextureRow
// =============================================================================================

MaterialParamDesc::MaterialParamDesc()
    : Flags(0)
    , Key(nullptr)
    , Name(nullptr)
    , Description(nullptr)
{
}

MaterialParamDesc::~MaterialParamDesc()
{
    Flags = 0;
    Key = nullptr;
    Name = nullptr;
    Description = nullptr;
}

void MaterialParamDesc::Init(int type, unsigned long inFlags, const char* inKey,
                              const char* inName, const char* inDescription,
                              unsigned long defaultValue, unsigned long inMin, unsigned long inMax)
{
    Flags = inFlags;
    Key = inKey;
    Name = inName;
    Description = inDescription;
    Value.Set(type, defaultValue);
    Min.Set(type, inMin);
    Max.Set(type, inMax);
}

MaterialTextureRow::MaterialTextureRow()
    : Name(nullptr)
    , Handle(-1)
    , Frame(0)
    , WrapMode(4)
    , AddressU(0)
    , AddressV(0)
    , SingleFrame(0)
{
}

MaterialTextureRow::~MaterialTextureRow()
{
    delete[] Name;
    Name = nullptr;
}

// =============================================================================================
// CEyeMaterialImpl (vtable 06601598)
// =============================================================================================

CEyeMaterialImpl::CEyeMaterialImpl()
    : m_Pipeline(nullptr)
    , m_TextureLib(nullptr)
    , m_VertexBufferMgr(nullptr)
    , m_Draw(nullptr)
    , m_Name(nullptr)
    , m_TextureRows(nullptr)
    , m_TextureRowCount(0)
    , m_Translucent(0)
    , m_OneBitAlpha(0)
{
    // Inlined in LAB_065fe070.
    const D3DCOLORVALUE white = {1.0f, 1.0f, 1.0f, 1.0f};
    m_Material = {};
    m_Material.Diffuse = white;
    m_Material.Ambient = white;
}

CEyeMaterialImpl::~CEyeMaterialImpl()
{
    // The body of FUN_06600a30 (vtable 06601598 stored first).
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        if (row->Handle != -1)
        {
            m_TextureLib->DecRefByID(row->Handle); // +0x40
            row->Handle = -1;
        }
        index += 1;
    }
    if (m_TextureRows != nullptr)
        delete[] m_TextureRows; // rows destroyed last to first, then the counted block
    m_TextureRows = nullptr;
    m_TextureLib = nullptr;
    m_Pipeline = nullptr;
    m_VertexBufferMgr = nullptr;
    delete[] m_Name;
    m_Name = nullptr;
}

// Retail: 0x065fe1b0
Genresult DACOM_API CEyeMaterialImpl::Initialize(IDAComponent* outer)
{
    if (outer == nullptr)
        return GR_GENERIC;
    if (outer->QueryInterface(Iids::g_TextureLibraryA, (void**)(&m_TextureLib)) < 0)
        return GR_GENERIC;
    m_TextureLib->Release();
    if (outer->QueryInterface(Iids::g_RenderPipeline8B, (void**)(&m_Pipeline)) < 0)
        return GR_GENERIC;
    m_Pipeline->Release();
    if (outer->QueryInterface(Iids::g_RPDraw, (void**)(&m_Draw)) < 0)
        return GR_GENERIC;
    m_Draw->Release();
    if (outer->QueryInterface(Iids::g_VertexBufferManager,
                              (void**)(&m_VertexBufferMgr)) < 0)
        return GR_GENERIC;
    m_VertexBufferMgr->Release();

    // One texture row per type-7 parameter, then every parameter's default stored through
    // slot 26.
    MaterialParamDesc* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    m_TextureRowCount = 0;
    unsigned long index = 0;
    while (index < count)
    {
        if (table[index].Value.Type == MATERIAL_PARAM_TEXTURE_NAME)
            m_TextureRowCount += 1;
        index += 1;
    }
    if (m_TextureRowCount != 0)
        m_TextureRows = new (std::nothrow) MaterialTextureRow[m_TextureRowCount];
    index = 0;
    while (index < count)
    {
        StoreParameterValue(index, &table[index], &table[index].Value);
        index += 1;
    }
    return GR_OK;
}

// Retail: 0x065fe320
Genresult DACOM_API CEyeMaterialImpl::LoadFromFileSystem(IFileSystem* fileSystem)
{
    IFileSystem* const fs = fileSystem;
    MaterialParamDesc* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    unsigned long index = 0;
    while (index < count)
    {
        MaterialParamDesc* const entry = &table[index];
        if ((entry->Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) == 0)
        {
            MaterialParamValue cell(entry->Value.Type);
            Genresult result = GR_OK;
            switch (cell.Type)
            {
            case MATERIAL_PARAM_INTEGER:
                // FUN_066003a0's body, inlined.
                result = MaterialFsReadDword(fs, entry->Key, &cell.Value[0]);
                break;
            case MATERIAL_PARAM_FLOAT:
                result = MaterialFsReadFloat(fs, entry->Key,
                                             (float*)(&cell.Value[0]));
                break;
            case MATERIAL_PARAM_VECTOR3:
            case MATERIAL_PARAM_VECTOR4:
                result = MaterialFsReadFloats(fs, entry->Key, (unsigned long)(cell.Type),
                                              (float*)(&cell.Value[0]), nullptr);
                break;
            case MATERIAL_PARAM_STRING:
            case MATERIAL_PARAM_TEXTURE_NAME:
            {
                char* text;
                result = MaterialFsReadBlock(fs, entry->Key, 0, &text);
                if (result >= 0)
                {
                    cell.DupString(text);
                    delete[] text;
                }
                break;
            }
            case MATERIAL_PARAM_WRAP_MODE:
            {
                unsigned long raw;
                result = MaterialFsReadDword(fs, entry->Key, &raw);
                if (result >= 0)
                    cell.Value[0] = (raw >> 4) & 0xF;
                break;
            }
            case MATERIAL_PARAM_ADDRESS_MODE:
            {
                unsigned long raw;
                result = MaterialFsReadDword(fs, entry->Key, &raw);
                if (result >= 0)
                    cell.Value[0] = MaterialAddressModeBits(raw,
                                                            MaterialAddressModeWhich(entry->Flags));
                break;
            }
            default:
                break;
            }
            if (result >= 0)
                StoreParameterValue(index, entry, &cell);
        }
        index += 1;
    }
    return GR_OK;
}

// Retail: 0x065fe680
Genresult DACOM_API CEyeMaterialImpl::SaveProperties(IFileSystem* fileSystem)
{
    IFileSystem* const fs = fileSystem;
    MaterialParamDesc* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    Genresult result = GR_OK;
    unsigned long index = 0;
    while (index < count)
    {
        const MaterialParamDesc* const entry = &table[index];
        if ((entry->Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) == 0)
        {
            MaterialParamValue cell(entry->Value.Type);
            const unsigned long* const address =
                (const unsigned long*)(GetParameterAddress(index));
            if (address == nullptr)
            {
                result = GR_GENERIC;
            }
            else
            {
                switch (cell.Type)
                {
                case MATERIAL_PARAM_INTEGER:
                case MATERIAL_PARAM_FLOAT:
                case MATERIAL_PARAM_WRAP_MODE:
                case MATERIAL_PARAM_ADDRESS_MODE:
                case MATERIAL_PARAM_UNKNOWN_10:
                    cell.Value[0] = address[0];
                    break;
                case MATERIAL_PARAM_VECTOR4:
                    cell.Value[3] = address[3];
                    // fall through
                case MATERIAL_PARAM_VECTOR3:
                    cell.Value[2] = address[2];
                    cell.Value[1] = address[1];
                    cell.Value[0] = address[0];
                    break;
                case MATERIAL_PARAM_STRING:
                case MATERIAL_PARAM_TEXTURE_NAME:
                    cell.DupString((const char*)(DwordToPointer(address[0])));
                    break;
                case MATERIAL_PARAM_COMPONENT:
                    cell.SwapCom(static_cast<IDAComponent*>((DwordToPointer(address[0]))));
                    break;
                default:
                    break;
                }

                Genresult writeResult = GR_OK;
                switch (cell.Type)
                {
                case MATERIAL_PARAM_INTEGER:
                case MATERIAL_PARAM_FLOAT:
                    writeResult = MaterialFsWriteDword(fs, entry->Key, &cell.Value[0]);
                    break;
                case MATERIAL_PARAM_VECTOR3:
                case MATERIAL_PARAM_VECTOR4:
                    writeResult = MaterialFsWriteFloats(fs, entry->Key,
                                                        (unsigned long)(cell.Type),
                                                        &cell.Value[0]);
                    break;
                case MATERIAL_PARAM_STRING:
                case MATERIAL_PARAM_TEXTURE_NAME:
                {
                    const char* const text = (const char*)(DwordToPointer(cell.Value[0]));
                    writeResult = MaterialFsWriteBlock(
                        fs, entry->Key, (unsigned long)(std::strlen(text) + 1), text);
                    break;
                }
                case MATERIAL_PARAM_WRAP_MODE:
                {
                    // The stored dword is read back (result ignored) and only its bits 4..7
                    // replaced.
                    unsigned long raw = 0;
                    MaterialFsReadDword(fs, entry->Key, &raw);
                    raw ^= ((cell.Value[0] << 4) ^ raw) & 0xF0;
                    writeResult = MaterialFsWriteDword(fs, entry->Key, &raw);
                    break;
                }
                case MATERIAL_PARAM_ADDRESS_MODE:
                {
                    // Retail quirk: pair 0 (U) writes bits 0..1 AND then falls into the pair-1
                    // code writing bits 2..3 as well; pair 1 writes bits 2..3.
                    unsigned long raw = 0;
                    MaterialFsReadDword(fs, entry->Key, &raw);
                    const int which = MaterialAddressModeWhich(entry->Flags);
                    const unsigned long mode = cell.Value[0];
                    if (which == 0)
                        raw ^= (raw ^ mode) & 3;
                    if (which == 0 || which == 1)
                        raw ^= ((mode << 2) ^ raw) & 0xC;
                    writeResult = MaterialFsWriteDword(fs, entry->Key, &raw);
                    break;
                }
                default:
                    break;
                }
                if (writeResult < 0)
                    result = GR_GENERIC;
            }
        }
        index += 1;
    }
    return result;
}

// Retail: 0x065fe960
Genresult DACOM_API CEyeMaterialImpl::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    return result;
}

// Retail: 0x065fe9a0
Genresult DACOM_API CEyeMaterialImpl::ResolveTextures(float /*Delta*/)
{
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        if (row->Handle == -1)
            row->Frame = 0;
        else if (row->SingleFrame == 0)
            m_TextureLib->GetFrame(row->Handle, TEXTURE_FRAME_CURRENT, &row->Frame);
        index += 1;
    }
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // Context +0x0C is the source-vertex descriptor; a non-null diffuse stream turns
    // D3DRS_COLORVERTEX on around the draw.
    bool ContextHasDiffuseStream(const MaterialSubmitContext* context)
    {
        if (context == nullptr)
            return false;
        const RpVertexSrcDesc* const source = context->SourceVertices;
        return source != nullptr && source->Diffuse.Base != nullptr;
    }
} // namespace

// Retail: 0x06600af0
Genresult DACOM_API CEyeMaterialImpl::Bind(MaterialSubmitContext* context)
{
    m_Pipeline->SetMaterial(&m_Material);
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
    return GR_OK;
}

// Retail: 0x06600b40
Genresult DACOM_API CEyeMaterialImpl::Teardown(MaterialSubmitContext* context)
{
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

// Retail: 0x065fea00
Genresult DACOM_API CEyeMaterialImpl::Submit(MaterialSubmitContext* context, unsigned long primType,
                                          unsigned long start, unsigned long count,
                                          unsigned long ibStart, unsigned long indexSpan,
                                          unsigned long flags)
{
    MaterialSubmitContext* const ctx = context;
    Genresult result;
    if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        // IRPDraw +0xC with the IB scratch bias.
        result = m_Draw->DrawIndexedPrimitive(primType, start, count, ctx->IndexScratch->Bias + ibStart,
                                            indexSpan);
        if (result >= 0)
            return result;
    }
    result = GR_GENERIC;
    if (ctx->VertexListing != nullptr)
    {
        result = m_Pipeline->DrawIndexedPrimitiveVB(primType, ctx->VertexListing->VertexBuffer,
                                                  ctx->VertexListing->BaseVertex + start, count,
                                                  ctx->Indices + ibStart, indexSpan, 0);
    }
    if (result >= 0)
        return result;

    // Copy the vertices through the VB manager and draw from its buffer.
    const RpVertexSrcDesc* const source = ctx->SourceVertices;
    if (source == nullptr || count == 0 || indexSpan == 0)
        return result;
    VertexMemoryLock lock;
    result = m_VertexBufferMgr->LockVertexMemory(source->SrcFvf, count, &lock);
    if (result < 0)
        return result;

    // The vertex stride from the locked FVF.
    const unsigned long fvf = lock.Listing.Fvf;
    unsigned long positionBytes = 0;
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        positionBytes = 0x1C;
    else if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        positionBytes = 0x10;
    else if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
        positionBytes = 0xC;
    const unsigned long normalBytes = (fvf & D3DFVF_NORMAL) != 0 ? 0xCu : 0u;
    unsigned long colorBytes = (fvf & D3DFVF_DIFFUSE) != 0 ? 4u : 0u;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        colorBytes += 4;
    unsigned long texBytes = 0;
    unsigned long texCount = (fvf >> 8) & 0xF;
    unsigned long shift = 0x10;
    while (texCount > 0)
    {
        // x86 masks the shift count to five bits.
        switch ((fvf >> (shift & 31)) & 3)
        {
        case D3DFVF_TEXTUREFORMAT2:
            texBytes += 8;
            break;
        case D3DFVF_TEXTUREFORMAT3:
            texBytes += 0xC;
            break;
        case D3DFVF_TEXTUREFORMAT4:
            texBytes += 0x10;
            break;
        case D3DFVF_TEXTUREFORMAT1:
            texBytes += 4;
            break;
        }
        shift += 2;
        texCount -= 1;
    }
    const unsigned long stride = texBytes + colorBytes + normalBytes + positionBytes;

    m_VertexBufferMgr->CopyVertexData((unsigned char*)lock.Vertices - stride * start, fvf, source, start, count); // +0x20
    m_VertexBufferMgr->UnlockVertexMemory(&lock);                                  // +0x18
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.Listing.VertexBuffer, lock.Listing.BaseVertex, count,
                                            ctx->Indices + ibStart, indexSpan, 0);
}

// Retail: 0x065fec10
Genresult DACOM_API CEyeMaterialImpl::SetName(const char* inName)
{
    delete[] m_Name;
    m_Name = nullptr;
    if (inName == nullptr)
        return GR_OK;
    size_t size = std::strlen(inName) + 1;
    if (size > 0x40)
        size = 0x40;
    m_Name = new char[size];
    std::strncpy(m_Name, inName, size);
    m_Name[size - 1] = '\0';
    _strlwr(m_Name);
    return GR_OK;
}

// Retail: 0x065fec80
Genresult DACOM_API CEyeMaterialImpl::GetName(char* out, unsigned long size)
{
    if (m_Name == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_Name, size);
    out[size - 1] = '\0';
    return GR_OK;
}

// Retail: 0x065fecc0
Genresult DACOM_API CEyeMaterialImpl::CopyClassName(char* out, unsigned long size)
{
    // Slot 20 is called twice, as in retail.
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

// Retail: 0x065fed00
Genresult DACOM_API CEyeMaterialImpl::GetPassCount(int* out)
{
    *out = 1;
    return GR_OK;
}

// Retail: 0x065fed10
Genresult DACOM_API CEyeMaterialImpl::GetParameterCount(unsigned long* outCount)
{
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

// Retail: 0x065fed30
Genresult DACOM_API CEyeMaterialImpl::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    MaterialParamDesc* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    const MaterialParamDesc* const entry = &table[index];
    MaterialParamDesc* const out = static_cast<MaterialParamDesc*>(outDesc);
    out->Flags = entry->Flags;
    out->Key = entry->Key;
    out->Name = entry->Name;
    out->Description = entry->Description;
    out->Value = entry->Value;
    out->Min = entry->Min;
    out->Max = entry->Max;
    return GR_OK;
}

// Retail: 0x065ff060
Genresult DACOM_API CEyeMaterialImpl::GetParameterValue(unsigned long index, void* inOutDesc)
{
    // InOutDesc is one value cell: retyped to the parameter's type (old value cleared by its old
    // type), then filled from slot 28's address.
    MaterialParamDesc* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    MaterialParamValue* const out = static_cast<MaterialParamValue*>(inOutDesc);
    const int type = table[index].Value.Type;
    if (out->Type != type)
        out->Clear();
    out->Type = type;
    const unsigned long* const address = (const unsigned long*)(GetParameterAddress(index));
    if (address == nullptr)
        return GR_GENERIC;
    switch (out->Type)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case MATERIAL_PARAM_UNKNOWN_10:
        out->Value[0] = address[0];
        break;
    case MATERIAL_PARAM_VECTOR4:
        out->Value[3] = address[3];
        // fall through
    case MATERIAL_PARAM_VECTOR3:
        out->Value[2] = address[2];
        out->Value[1] = address[1];
        out->Value[0] = address[0];
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        out->DupString((const char*)(DwordToPointer(address[0])));
        break;
    case MATERIAL_PARAM_COMPONENT:
        out->SwapCom(static_cast<IDAComponent*>((DwordToPointer(address[0]))));
        break;
    default:
        break;
    }
    return GR_OK;
}

// Retail: 0x065ff1f0
Genresult DACOM_API CEyeMaterialImpl::SetParameterValue(unsigned long index, void* value)
{
    MaterialParamDesc* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    if (!ValueWithinDeclaredRange(index, &table[index], value))
        return GR_GENERIC;
    StoreParameterValue(index, &table[index], value);
    return GR_OK;
}

Genresult __thiscall CEyeMaterialImpl::InitializeFromDescriptor(void* /*Arg*/)
{
    // FUN_06600ba0, shared with two more slots.
    return GR_OK;
}

Genresult __thiscall CEyeMaterialImpl::ApplyInitialRenderStates(void* /*Arg*/)
{
    // FUN_06600ba0 again.
    return GR_OK;
}

Genresult CEyeMaterialImpl::UpdateTranslucency()
{
    m_Translucent = m_Material.Diffuse.a < 1.0f ? 1 : 0;
    m_OneBitAlpha = 0;
    if (m_Translucent != 0)
        return 1;
    // FUN_06600da0(0) -- the value that survives as the result when the frame is 0.
    Genresult result = PixelFormatFromD3D(0);
    if (m_TextureRows[0].Frame == 0)
        return result;
    int format;
    result = m_Pipeline->GetTextureFormat(DwordToPointer(m_TextureRows[0].Frame), &format); // +0xC8
    if (result < 0)
        return result;
    m_OneBitAlpha = PixelFormatGetDesc(format)->Alpha.Bits == 1 ? 1 : 0;
    if ((format < TEXTURE_FORMAT_DXT1 || format > TEXTURE_FORMAT_DXT5) &&
        (unsigned char)(PixelFormatGetDesc(format)->HasAlpha) == 0)
    {
        m_Translucent = 0;
        return 0;
    }
    if (m_OneBitAlpha != 0)
    {
        m_Translucent = 0;
        return 0;
    }
    m_Translucent = 1;
    return 1;
}

// Retail: 0x065ff250
Genresult __thiscall CEyeMaterialImpl::Setup()
{
    char message[0x2000];
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        ITextureLibrary2* const library = m_TextureLib;
        const int oldHandle = row->Handle;
        row->Frame = 0;
        bool verified = true;
        row->Handle = -1;
        row->SingleFrame = 1;
        if (row->Name != nullptr)
        {
            NameKey query;
            query.Name = row->Name;
            query.CRC = DACOM_CRC::GetCRC32(row->Name);
            void* texture;
            if (library->FindTextureByCRC(&query, &texture) < 0)
            {
                // Retail compares the 7 bytes of "(None)".
                verified = std::strcmp(row->Name, g_TextureNameNone) == 0;
            }
            else
            {
                int frameCount;
                library->GetFrameCount(texture, &frameCount);
                row->SingleFrame = frameCount == 1 ? 1 : 0;
                if (library->CreatePlaybackGroup(texture, &row->Handle) >= 0 &&
                    row->SingleFrame != 0)
                    library->GetFrame(row->Handle, 0, &row->Frame);
                library->ReleaseTextureRecord(texture);
            }
        }
        if (oldHandle != -1)
            library->DecRefByID(oldHandle);
        if (!verified)
        {
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_FdumpFileMaterialImpl, 0x23F,
                  FormatFdumpText(message, "texture verify failed: %s: %s", m_Name, row->Name));
        }
        index += 1;
    }
    return UpdateTranslucency();
}

// Retail: 0x065ff470
bool __thiscall CEyeMaterialImpl::ValueWithinDeclaredRange(unsigned long /*Index*/, void* entry,
                                                        void* value)
{
    const MaterialParamDesc* const desc = static_cast<const MaterialParamDesc*>(entry);
    const MaterialParamValue* const cell = static_cast<const MaterialParamValue*>(value);
    if (cell->Type != desc->Value.Type)
        return false;
    int components = 0;
    if (desc->Value.Type == MATERIAL_PARAM_FLOAT)
        components = 1;
    else if (desc->Value.Type == MATERIAL_PARAM_VECTOR3)
        components = 3;
    else if (desc->Value.Type == MATERIAL_PARAM_VECTOR4)
        components = 4;
    else
        return true;
    const float* const minimum = (const float*)(&desc->Min.Value[0]);
    const float* const maximum = (const float*)(&desc->Max.Value[0]);
    const float* const candidate = (const float*)(&cell->Value[0]);
    int component = 0;
    while (component < components)
    {
        const double test = (double)(candidate[component]);
        if ((double)(maximum[component]) + (double)(PARAM_RANGE_SLACK) <= test)
            return false;
        if ((double)(minimum[component]) - (double)(PARAM_RANGE_SLACK) >= test)
            return false;
        component += 1;
    }
    return true;
}

// Retail: 0x065ff550
Genresult __thiscall CEyeMaterialImpl::StoreParameterValue(unsigned long index, void* entry,
                                                        void* value)
{
    const MaterialParamValue* const cell = static_cast<const MaterialParamValue*>(value);
    unsigned long* const address = (unsigned long*)(GetParameterAddress(index));
    if (address != nullptr)
    {
        switch (cell->Type)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            address[0] = cell->Value[0];
            break;
        case MATERIAL_PARAM_VECTOR4:
            address[3] = cell->Value[3];
            // fall through
        case MATERIAL_PARAM_VECTOR3:
            address[2] = cell->Value[2];
            address[1] = cell->Value[1];
            address[0] = cell->Value[0];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
        {
            char** const text = (char**)(address);
            if (*text != nullptr)
            {
                delete[] *text;
                *text = nullptr;
            }
            const char* const source = (const char*)(DwordToPointer(cell->Value[0]));
            if (source != nullptr)
            {
                const size_t length = std::strlen(source) + 1;
                *text = new char[length];
                std::memcpy(*text, source, length);
            }
            break;
        }
        case MATERIAL_PARAM_COMPONENT:
        {
            IDAComponent** const slot = reinterpret_cast<IDAComponent**>(address);
            IDAComponent* const old = *slot;
            IDAComponent* const newCom = static_cast<IDAComponent*>((DwordToPointer(cell->Value[0])));
            *slot = newCom;
            if (newCom != nullptr)
                newCom->AddRef();
            if (old != nullptr)
                old->Release();
            break;
        }
        default:
            break;
        }
    }

    const char* const key = (static_cast<const MaterialParamDesc*>(entry))->Key;
    if (key[0] == 'D' && key[1] == 'c' && key[2] == '\0')
    {
        m_Material.Ambient = m_Material.Diffuse;
        return GR_OK;
    }
    if (key[0] == 'O' && key[1] == 'c' && key[2] == '\0')
        return UpdateTranslucency();
    return GR_OK;
}

// Retail: 0x06600b80
unsigned long __thiscall CEyeMaterialImpl::GetParameterTable(void** outBase)
{
    // No table.
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

// Retail: 0x06600ba0
void* __thiscall CEyeMaterialImpl::GetParameterAddress(unsigned long /*Index*/)
{
    return nullptr;
}

// =============================================================================================
// CEyeMaterialInner (vtable 0660156c)
// =============================================================================================

// Constants local to this file.
namespace
{
    // .rdata:06601588; no entry is indirect.
    const InterfaceEntry g_EyeMaterialInterfaces[] = {
        {Iids::g_Material, 0},
        {nullptr, 0}};
} // namespace

Genresult DACOM_API CEyeMaterialInner::QueryInterface(const char* iid, void** out)
{
    return QueryInterfaceTable(m_Owner, g_EyeMaterialInterfaces, iid, out);
}

unsigned long DACOM_API CEyeMaterialInner::AddRef()
{
    // LAB_065fe060 (the factory's AddRef too).
    m_RefCount += 1;
    return m_RefCount;
}

unsigned long DACOM_API CEyeMaterialInner::Release()
{
    // LAB_066009d0: reaching 0 re-arms the count to 1 and deletes the owner.
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    if (m_Owner != nullptr)
        delete m_Owner;
    return 0;
}

// =============================================================================================
// CEyeMaterial (vtable 066014f8)
// =============================================================================================

// Bind's fixed stage and render states: {state, value} pairs ended by state 0.
// Types and helpers local to this file.
namespace
{
    struct StateValue
    {
        int State;
        int Value;
    };

    // .rdata:0660146c -- stage 0 texture-stage states.
    const StateValue g_EyeStage0States[] = {
        {D3DTSS_COLOROP, D3DTOP_MODULATE},
        {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_DIFFUSE},
        {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE},
        {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE},
        {0, 0}
    };
    // .rdata:066014a4 -- stage 1.
    const StateValue g_EyeStage1States[] = {
        {D3DTSS_COLOROP, D3DTOP_DISABLE},
        {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_CURRENT},
        {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE},
        {D3DTSS_ALPHAARG2, D3DTA_CURRENT},
        {0, 0}
    };
    // .rdata:0660143c -- render states when translucent.
    const StateValue g_EyeBlendStates[] = {
        {D3DRS_LIGHTING, TRUE},
        {D3DRS_SPECULARENABLE, FALSE},
        {D3DRS_ALPHABLENDENABLE, TRUE},
        {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA},
        {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA},
        {0, 0}
    };
    // .rdata:0660141c -- render states when opaque.
    const StateValue g_EyeOpaqueStates[] = {
        {D3DRS_LIGHTING, TRUE},
        {D3DRS_SPECULARENABLE, FALSE},
        {D3DRS_ALPHABLENDENABLE, FALSE},
        {0, 0}
    };

    bool EyeUVClampPair(const UVDeformRecord* record, const Vector* in, float* outU,
                        float* outV)
    {
        float u = (float)((double)(record->BoneXToU) * in->x *
                                     record->PlaneDistance);
        double v = (double)(in->y) * record->BoneYToV * record->PlaneDistance;
        if (!(std::fabs((double)(u)) > EYE_UV_DEAD_ZONE) &&
            !(std::fabs(v) > EYE_UV_DEAD_ZONE))
            return false;
        if (u < record->MinDu)
            u = record->MinDu;
        else if (u > record->MaxDu)
            u = record->MaxDu;
        if (v < record->MinDv)
            v = record->MinDv;
        else if (v > record->MaxDv)
            v = record->MaxDv;
        *outU = u;
        *outV = (float)(v);
        return true;
    }
} // namespace

CEyeMaterial::CEyeMaterial()
    : m_Controlling(nullptr)
{
    m_Inner.Init(this);
}

// Retail: 0x06600a00
Genresult DACOM_API CEyeMaterial::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

// Retail: 0x06600a10
unsigned long DACOM_API CEyeMaterial::AddRef()
{
    return m_Controlling->AddRef();
}

// Retail: 0x06600a20
unsigned long DACOM_API CEyeMaterial::Release()
{
    return m_Controlling->Release();
}

// Retail: 0x065fff20
Genresult DACOM_API CEyeMaterial::Bind(MaterialSubmitContext* context)
{
    MaterialSubmitContext* const ctx = context;
    m_Pipeline->SetMaterial(&m_Material); // +0xAC
    if (ContextHasDiffuseStream(ctx))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);

    // The first texture row on stage 0: its wrap mode less 4 (0 below 4), the address modes
    // plus 1.
    IRenderPipeline* const stagePipeline = m_Pipeline;
    const MaterialTextureRow* const row = m_TextureRows;
    stagePipeline->SetTextureStageTexture(0, DwordToPointer(row->Frame)); // +0x108
    stagePipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, (int)(row->WrapMode >= 4 ? row->WrapMode - 4 : 0));
    stagePipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, (int)(row->AddressU + 1));
    stagePipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, (int)(row->AddressV + 1));

    IRenderPipeline* listPipeline = m_Pipeline;
    for (const StateValue* state = g_EyeStage0States; state->State != 0; ++state)
        listPipeline->SetTextureStageState(0, state->State, state->Value);
    listPipeline = m_Pipeline;
    for (const StateValue* state = g_EyeStage1States; state->State != 0; ++state)
        listPipeline->SetTextureStageState(1, state->State, state->Value);
    listPipeline = m_Pipeline;
    const StateValue* const renderStates = m_Translucent != 0 ? g_EyeBlendStates : g_EyeOpaqueStates;
    for (const StateValue* state = renderStates; state->State != 0; ++state)
        listPipeline->SetRenderState((D3DRENDERSTATETYPE)state->State, state->Value);

    if (ctx == nullptr)
        return GR_OK;
    UVDeformBinding* const binding = static_cast<UVDeformBinding*>(ctx->MaterialContext);
    if (binding == nullptr || binding->Record == nullptr)
        return GR_OK;
    const CBoneRuntime* const bone = binding->Bone;
    const Transform* const boneLocal =
        &bone->LocalTransform;
    Vector axis = {boneLocal->rotation.e[0][2], boneLocal->rotation.e[1][2], boneLocal->rotation.e[2][2]};
    const InstanceIndex parent = g_Engine->GetInstanceParent(bone->Instance);
    if (parent != INVALID_INSTANCE_INDEX)
    {
        const Matrix* const orientation = g_Engine->GetInstanceOrientation(parent);
        Vector inParent;
        MathTransformVec3(&inParent, orientation, &axis);
        axis = inParent;
    }
    float u;
    float v;
    if (!EyeUVClampPair(binding->Record, &axis, &u, &v))
        return GR_OK;
    const float transform[16] = {
        1.0f, 0.0f, u,    0.0f,
        0.0f, 1.0f, v,    0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f};
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    m_Pipeline->SetTextureStageTransform(0, transform);
    binding->EyeUVTransformCount += 1;
    return GR_OK;
}

// Retail: 0x06600270
Genresult DACOM_API CEyeMaterial::Teardown(MaterialSubmitContext* context)
{
    if (context == nullptr)
        return GR_OK;
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

// Retail: 0x065ffef0
Genresult DACOM_API CEyeMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Translucent != 0 ? 0xAu : 0x8u;
    return GR_OK;
}

// Retail: 0x066014dc
const char* __thiscall CEyeMaterial::ClassName()
{
    return g_EyeMaterialName;
}

// Retail: 0x065ff750
unsigned long __thiscall CEyeMaterial::GetParameterTable(void** outBase)
{
    static MaterialParamDesc table[10];
    if (table[0].Value.Type == MATERIAL_PARAM_NONE)
    {
        const unsigned long ones = PointerToDword(g_ParamOnes);
        const unsigned long zeros = PointerToDword(g_ParamZeros);
        table[0].Init(MATERIAL_PARAM_VECTOR3, 0, "Ac", "Ambient Color", g_ParamNoDescription, ones, zeros, ones);
        table[1].Init(MATERIAL_PARAM_VECTOR3, 0, "Dc", "Diffuse Color", g_ParamNoDescription, ones, zeros, ones);
        table[2].Init(MATERIAL_PARAM_VECTOR3, 0, "Ec", "Emissive Color", g_ParamNoDescription, zeros, zeros, ones);
        table[3].Init(MATERIAL_PARAM_VECTOR3, 0, "Sc", "Specular Color", g_ParamNoDescription, zeros, zeros, ones);
        table[4].Init(MATERIAL_PARAM_FLOAT, 0, "Sp", "Specular Power", g_ParamNoDescription, zeros, zeros, ones);
        table[5].Init(MATERIAL_PARAM_FLOAT, 0, "Oc", "Opacity ", g_ParamNoDescription, ones, zeros, ones);
        table[6].Init(MATERIAL_PARAM_TEXTURE_NAME, 0, "Dt_name", "Texture Name", g_ParamNoDescription,
                      PointerToDword(g_TextureNameNone), 0, 0);
        table[7].Init(MATERIAL_PARAM_WRAP_MODE, 0, "Dt_flags", "Texture Wrap Mode", g_ParamNoDescription, 4, 0, 0);
        table[8].Init(MATERIAL_PARAM_ADDRESS_MODE, MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode", g_ParamNoDescription, 2,
                      0, 0);
        // The last one goes through the FUN_065ffc50 constructor.
        table[9].Init(MATERIAL_PARAM_ADDRESS_MODE, MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode", g_ParamNoDescription, 2,
                      0, 0);
    }
    if (outBase != nullptr)
        *outBase = table;
    return 10;
}

// Retail: 0x065ffe60
void* __thiscall CEyeMaterial::GetParameterAddress(unsigned long index)
{
    // 6..9 are offsets from the row pointer itself (no null test).
    switch (index)
    {
    case EYE_MATERIAL_AMBIENT:
        return &m_Material.Ambient;
    case EYE_MATERIAL_DIFFUSE:
        return &m_Material.Diffuse;
    case EYE_MATERIAL_EMISSIVE:
        return &m_Material.Emissive;
    case EYE_MATERIAL_SPECULAR:
        return &m_Material.Specular;
    case EYE_MATERIAL_SPECULAR_POWER:
        return &m_Material.Power;
    case EYE_MATERIAL_OPACITY:
        return &m_Material.Diffuse.a;
    case EYE_MATERIAL_TEXTURE_NAME:
        return &m_TextureRows[0].Name;
    case EYE_MATERIAL_TEXTURE_WRAP:
        return &m_TextureRows[0].WrapMode;
    case EYE_MATERIAL_TEXTURE_ADDRESS_U:
        return &m_TextureRows[0].AddressU;
    case EYE_MATERIAL_TEXTURE_ADDRESS_V:
        return &m_TextureRows[0].AddressV;
    default:
        return nullptr;
    }
}

Genresult DACOM_API CEyeMaterial::InnerQueryInterface(const char* iid, void** out)
{
    return m_Inner.QueryInterface(iid, out);
}

unsigned long DACOM_API CEyeMaterial::InnerAddRef()
{
    return m_Inner.AddRef();
}

unsigned long DACOM_API CEyeMaterial::InnerRelease()
{
    return m_Inner.Release();
}

// =============================================================================================
// Factory (vtable 066014e8)
// =============================================================================================

// Types and helpers local to this file.
namespace
{
    struct CEyeMaterialFactory : CDacomComponentFactory
    {
        using CDacomComponentFactory::CDacomComponentFactory;
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
    };
} // namespace

Genresult DACOM_API CEyeMaterialFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    // LAB_065fe070. The desc is {0x14, name, outer, inner-out}.
    if (desc->Size != sizeof(AggregatedComponentDesc) || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AggregatedComponentDesc* const aggregate = static_cast<AggregatedComponentDesc*>(desc);
    CEyeMaterial* const object = new (std::nothrow) CEyeMaterial();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    IDAComponent* const outer = aggregate->Outer;
    object->AttachController(outer, aggregate->InnerOut);

    const Genresult result = object->InitializeFromDescriptor(desc); // +0x58
    if (result == GR_OK)
    {
        *out = static_cast<IMaterial*>(object);
        return GR_OK;
    }
    if (aggregate->InnerOut != nullptr)
        *aggregate->InnerOut = nullptr;
    delete object;
    *out = nullptr;
    return result;
}

// FUN_065fdfb0. The FUN_065fdfd0 result is dropped; no test.
void BindEyeMaterials(IMaterialLibrary* materialLib)
{
    RegisterEyeMaterialFactory();
    materialLib->AddMapRule(MAP_RULE_NAME, g_EyeMaterialPattern,
                                                       g_EyeMaterialName);
}

// Retail: 0x065fdfd0
bool RegisterEyeMaterialFactory()
{
    CEyeMaterialFactory* const factory = new (std::nothrow) CEyeMaterialFactory(g_EyeMaterialName);
    if (factory == nullptr)
        return false;
    ICOManager* const dacom = DACOM_Acquire();
    dacom->RegisterComponent(factory, g_EyeMaterialName,
                             (void*)(0x80000000));
    factory->Release();
    return true;
}
