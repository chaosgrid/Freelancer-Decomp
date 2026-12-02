// The EyeMaterial implementation: parameter table and values, texture and colour state, setup,
// bind and submit of the material, and its factory registration.
//
// Retail: Deformable2.dll, EyeMaterial.

#include "EyeMaterial.h"

#include <cstdint>
#include <cstring>
#include <cmath>
#include <new>

// .data:06602ad0: the __FILE__ of the one FDUMP site in the material code (line 0x23F).
static const char* const g_FdumpFileMaterialImpl =
    "C:\\work\\builds\\dalibs\\DALIBS~1\\build\\include\\imaterialimpl.h";

// .data:066031ac: four zero bytes, the Description of every EyeMaterial parameter.
static const char g_ParamNoDescription[4] = {0, 0, 0, 0};
// .data:06602b30.
static const char* const g_TextureNameNone = "(None)";
// .rdata:066013fc and .rdata:0660140c: the defaults / ranges LAB_065ff750 hands FUN_065ffab0
// by address.
static const float g_ParamZeros[4] = {0.0f, 0.0f, 0.0f, 0.0f};
static const float g_ParamOnes[4] = {1.0f, 1.0f, 1.0f, 1.0f};
// .rdata:06601578: FLT_EPSILON, the slack of LAB_065ff470's range test.
static const float PARAM_RANGE_SLACK = 1.1920928955078125e-07f;
// .rdata:06601580 (a double): FUN_066001c0's dead zone.
static const double EYE_UV_DEAD_ZONE = 1.0e-4;

static void* DwordToPointer(unsigned long value)
{
    return (void*)((uintptr_t)(value));
}

static unsigned long PointerToDword(const void* pointer)
{
    return (unsigned long)((uintptr_t)(pointer));
}


namespace
{
    struct PixelFormatChannel
    {
        unsigned long bits;
        unsigned long mask;
        unsigned long shift;
        unsigned long loss;
    };

    // DAT_06602c88 entry (0x4C).
    struct PixelFormatDesc
    {
        unsigned long id;            // +0x00
        unsigned long bpp;           // +0x04
        PixelFormatChannel red;     // +0x08
        PixelFormatChannel green;   // +0x18
        PixelFormatChannel blue;    // +0x28
        PixelFormatChannel alpha;   // +0x38
        unsigned long hasAlpha;      // +0x48 (low byte read)
    };

    static_assert(sizeof(PixelFormatDesc) == 0x4C, "PixelFormat descriptor is 0x4C bytes");

    // DAT_06602c30 (.data, 0x16 dwords), read verbatim from the PE bytes.
    unsigned long g_PixelFormatD3D[0x16] = {
        0x0,        0x29,       0x14,       0x17,       0x18,       0x1a,
        0x19,       0x15,       0x16,       0x0,        0x31545844, 0x32545844,
        0x33545844, 0x34545844, 0x35545844, 0x504f4144, 0x544f4144, 0x41414144,
        0x4c414144, 0x31414144, 0x34414144, 0x38414144};

    // DAT_06602c88 (.data, 15 x 0x4C), read verbatim from the PE bytes.
    PixelFormatDesc g_PixelFormatDescs[15] = {
        {0, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
        {1, 8, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
        {2, 0x18, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0}, {0, 0, 0, 0}, 0},
        {3, 0x10, {5, 0xf800, 0xb, 3}, {6, 0x7e0, 5, 2}, {5, 0x1f, 0, 3}, {0, 0, 0, 0}, 0},
        {4, 0x10, {5, 0x7c00, 0xa, 3}, {5, 0x3e0, 5, 3}, {5, 0x1f, 0, 3}, {0, 0, 0, 0}, 0},
        {5, 0x10, {4, 0xf00, 8, 4}, {4, 0xf0, 4, 4}, {4, 0xf, 0, 4}, {4, 0xf000, 0xc, 4}, 1},
        {6, 0x10, {5, 0x7c00, 0xa, 3}, {5, 0x3e0, 5, 3}, {5, 0x1f, 0, 3}, {1, 0x8000, 0xf, 7}, 1},
        {7, 0x20, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0},
         {8, 0xff000000, 0x18, 0}, 1},
        {8, 0x20, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0}, {0, 0, 0, 0}, 0},
        {9, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
        {0xa, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {1, 0, 0, 0}, 1},
        {0xb, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
        {0xc, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
        {0xd, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
        {0xe, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1}};
}

// FUN_06600d90.
static unsigned long* PixelFormatGetD3DFormats()
{
    return g_PixelFormatD3D;
}

// FUN_06600da0 (cdecl): the index of the first entry equal to D3DFormat among 0x16, else 0.
static int PixelFormatFromD3D(unsigned long D3DFormat)
{
    const unsigned long* const formats = PixelFormatGetD3DFormats();
    int index = 0;
    while (index < 0x16)
    {
        if (formats[index] == D3DFormat)
            return index;
        index += 1;
    }
    return 0;
}

// FUN_06600dc0 (cdecl). The bound test is signed.
static PixelFormatDesc* PixelFormatGetDesc(int id)
{
    if (id > 0xe)
        return &g_PixelFormatDescs[0];
    return &g_PixelFormatDescs[id];
}


static Genresult MaterialFsResult(bool ok)
{
    return (Genresult)(((unsigned long)(ok ? 1 : 0) - 1) & 0x80004005);
}

static void FillMaterialWriteDesc(FileSystemDesc* desc, const char* key)
{
    desc->Init(key, g_FileSystemName);
    desc->m_Implementation = "UTF";
    desc->m_Access = 0xC0000000;
    desc->m_Creation = 2;
}

// FUN_066003a0 (FS, Key, Out): Read(h, &Data, 4, &Got, 0); *Out = Data only when the read
// answered non-zero with Got == 4.
static Genresult MaterialFsReadDword(IFileSystem* fs, const char* key, unsigned long* out)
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
static Genresult MaterialFsReadFloat(IFileSystem* fs, const char* key, float* out)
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
static Genresult MaterialFsReadFloats(IFileSystem* fs, const char* key, unsigned long count,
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

static Genresult MaterialFsReadBlock(IFileSystem* fs, const char* key, unsigned long size,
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
static bool MaterialFsWrite(IFileSystem* fs, int handle, const void* src, unsigned long size)
{
    unsigned long done;
    return fs->Write((unsigned long)(handle), src, size, &done, nullptr) != 0 &&
           done == size;
}

// FUN_066006d0 (FS, Key, Src): 4 bytes.
static Genresult MaterialFsWriteDword(IFileSystem* fs, const char* key, const void* src)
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
static Genresult MaterialFsWriteFloats(IFileSystem* fs, const char* key, unsigned long count,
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
static Genresult MaterialFsWriteBlock(IFileSystem* fs, const char* key, unsigned long size,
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
static unsigned long MaterialAddressModeBits(unsigned long flags, int which)
{
    if (which == 0)
        return flags & 3;
    if (which == 1)
        return (flags >> 2) & 3;
    return 0;
}

// The pair index a type-9 parameter works on (inlined twice): 0 = U, 1 = V.
static int MaterialAddressModeWhich(unsigned long flags)
{
    if ((flags & MATERIAL_PARAM_FLAG_ADDRESS_U) != 0)
        return 0;
    if ((flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0)
        return 1;
    return 0;
}

// =============================================================================================
// MaterialParamValue
// =============================================================================================

MaterialParamValue::MaterialParamValue()
    : m_Type(0)
{
    m_Value[0] = 0;
}

MaterialParamValue::MaterialParamValue(int inType)
    : m_Type(0)
{
    m_Value[0] = 0;
    if (inType != 0)
        Clear();
    m_Type = inType;
}

MaterialParamValue::~MaterialParamValue()
{
    Clear();
}

void MaterialParamValue::Clear()
{
    if (m_Type == MATERIAL_PARAM_STRING || m_Type == MATERIAL_PARAM_TEXTURE_NAME)
    {
        if (m_Value[0] != 0)
        {
            HeapFree(GetProcessHeap(), 0, DwordToPointer(m_Value[0]));
            m_Value[0] = 0;
        }
        m_Value[0] = 0;
        return;
    }
    if (m_Type == MATERIAL_PARAM_COMPONENT)
    {
        IDAComponent* const com = static_cast<IDAComponent*>((DwordToPointer(m_Value[0])));
        m_Value[0] = 0;
        if (com != nullptr)
        {
            com->Release();
            m_Value[0] = 0;
        }
        return;
    }
    m_Value[0] = 0;
}

void MaterialParamValue::DupString(const char* src)
{
    if (m_Value[0] != 0)
    {
        HeapFree(GetProcessHeap(), 0, DwordToPointer(m_Value[0]));
        m_Value[0] = 0;
    }
    if (src == nullptr)
        return;
    const size_t length = std::strlen(src) + 1;
    char* const copy = (char*)(HeapAlloc(GetProcessHeap(), 0, length));
    m_Value[0] = PointerToDword(copy);
    std::memcpy(copy, src, length);
}

void MaterialParamValue::SwapCom(IDAComponent* newCom)
{
    IDAComponent* const old = static_cast<IDAComponent*>((DwordToPointer(m_Value[0])));
    m_Value[0] = PointerToDword(newCom);
    if (newCom != nullptr)
        newCom->AddRef();
    if (old != nullptr)
        old->Release();
}

MaterialParamValue& MaterialParamValue::operator=(const MaterialParamValue& src)
{
    // The old value is cleared by the OLD type when the types differ, then copied by the new
    // one.
    if (src.m_Type != m_Type)
        Clear();
    m_Type = src.m_Type;
    switch (src.m_Type)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case 10:
        m_Value[0] = src.m_Value[0];
        break;
    case MATERIAL_PARAM_VECTOR4:
        m_Value[3] = src.m_Value[3];
        // fall through
    case MATERIAL_PARAM_VECTOR3:
        m_Value[2] = src.m_Value[2];
        m_Value[1] = src.m_Value[1];
        m_Value[0] = src.m_Value[0];
        break;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        DupString((const char*)(DwordToPointer(src.m_Value[0])));
        break;
    case MATERIAL_PARAM_COMPONENT:
        SwapCom(static_cast<IDAComponent*>((DwordToPointer(src.m_Value[0]))));
        break;
    default:
        break;
    }
    return *this;
}

void MaterialParamValue::Set(int inType, unsigned long arg)
{
    if (inType != m_Type)
        Clear();
    m_Type = inType;
    const unsigned long* const source = (const unsigned long*)(DwordToPointer(arg));
    switch (inType)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case 10:
        m_Value[0] = arg;
        break;
    case MATERIAL_PARAM_FLOAT:
        m_Value[0] = source[0];
        break;
    case MATERIAL_PARAM_VECTOR4:
        m_Value[3] = source[3];
        // fall through
    case MATERIAL_PARAM_VECTOR3:
        m_Value[2] = source[2];
        m_Value[1] = source[1];
        m_Value[0] = source[0];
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
    : m_Flags(0)
    , m_Key(nullptr)
    , m_Name(nullptr)
    , m_Description(nullptr)
{
}

MaterialParamDesc::~MaterialParamDesc()
{
    m_Flags = 0;
    m_Key = nullptr;
    m_Name = nullptr;
    m_Description = nullptr;
}

void MaterialParamDesc::Init(int type, unsigned long inFlags, const char* inKey,
                              const char* inName, const char* inDescription,
                              unsigned long defaultValue, unsigned long inMin, unsigned long inMax)
{
    m_Flags = inFlags;
    m_Key = inKey;
    m_Name = inName;
    m_Description = inDescription;
    m_Value.Set(type, defaultValue);
    m_Min.Set(type, inMin);
    m_Max.Set(type, inMax);
}

MaterialTextureRow::MaterialTextureRow()
    : name(nullptr)
    , handle(-1)
    , frame(0)
    , wrapMode(4)
    , addressU(0)
    , addressV(0)
    , singleFrame(0)
{
}

MaterialTextureRow::~MaterialTextureRow()
{
    delete[] name;
    name = nullptr;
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
    std::memset(&m_Colors, 0, sizeof(m_Colors));
    int index = 0;
    while (index < 4)
    {
        m_Colors.diffuse[index] = 1.0f;
        m_Colors.ambient[index] = 1.0f;
        index += 1;
    }
}

CEyeMaterialImpl::~CEyeMaterialImpl()
{
    // The body of FUN_06600a30 (vtable 06601598 stored first).
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        if (row->handle != -1)
        {
            m_TextureLib->DecRefByID(row->handle); // +0x40
            row->handle = -1;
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

void* __thiscall CEyeMaterialImpl::ScalarDeletingDestructor(unsigned char deleteFlag)
{
    if ((deleteFlag & 1) != 0)
        delete this;
    else
        this->~CEyeMaterialImpl();
    return this;
}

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
        if (table[index].m_Value.m_Type == MATERIAL_PARAM_TEXTURE_NAME)
            m_TextureRowCount += 1;
        index += 1;
    }
    if (m_TextureRowCount != 0)
        m_TextureRows = new (std::nothrow) MaterialTextureRow[m_TextureRowCount];
    index = 0;
    while (index < count)
    {
        StoreParameterValue(index, &table[index], &table[index].m_Value);
        index += 1;
    }
    return GR_OK;
}

Genresult DACOM_API CEyeMaterialImpl::LoadFromFileSystem(IFileSystem* fileSystem)
{
    IFileSystem* const fs = fileSystem;
    MaterialParamDesc* table = nullptr;
    const unsigned long count = GetParameterTable((void**)(&table));
    unsigned long index = 0;
    while (index < count)
    {
        MaterialParamDesc* const entry = &table[index];
        if ((entry->m_Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) == 0)
        {
            MaterialParamValue cell(entry->m_Value.m_Type);
            Genresult result = GR_OK;
            switch (cell.m_Type)
            {
            case MATERIAL_PARAM_INTEGER:
                // FUN_066003a0's body, inlined.
                result = MaterialFsReadDword(fs, entry->m_Key, &cell.m_Value[0]);
                break;
            case MATERIAL_PARAM_FLOAT:
                result = MaterialFsReadFloat(fs, entry->m_Key,
                                             (float*)(&cell.m_Value[0]));
                break;
            case MATERIAL_PARAM_VECTOR3:
            case MATERIAL_PARAM_VECTOR4:
                result = MaterialFsReadFloats(fs, entry->m_Key, (unsigned long)(cell.m_Type),
                                              (float*)(&cell.m_Value[0]), nullptr);
                break;
            case MATERIAL_PARAM_STRING:
            case MATERIAL_PARAM_TEXTURE_NAME:
            {
                char* text;
                result = MaterialFsReadBlock(fs, entry->m_Key, 0, &text);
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
                result = MaterialFsReadDword(fs, entry->m_Key, &raw);
                if (result >= 0)
                    cell.m_Value[0] = (raw >> 4) & 0xF;
                break;
            }
            case MATERIAL_PARAM_ADDRESS_MODE:
            {
                unsigned long raw;
                result = MaterialFsReadDword(fs, entry->m_Key, &raw);
                if (result >= 0)
                    cell.m_Value[0] = MaterialAddressModeBits(raw,
                                                            MaterialAddressModeWhich(entry->m_Flags));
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
        if ((entry->m_Flags & MATERIAL_PARAM_FLAG_NOT_SAVED) == 0)
        {
            MaterialParamValue cell(entry->m_Value.m_Type);
            const unsigned long* const address =
                (const unsigned long*)(GetParameterAddress(index));
            if (address == nullptr)
            {
                result = GR_GENERIC;
            }
            else
            {
                switch (cell.m_Type)
                {
                case MATERIAL_PARAM_INTEGER:
                case MATERIAL_PARAM_FLOAT:
                case MATERIAL_PARAM_WRAP_MODE:
                case MATERIAL_PARAM_ADDRESS_MODE:
                case 10:
                    cell.m_Value[0] = address[0];
                    break;
                case MATERIAL_PARAM_VECTOR4:
                    cell.m_Value[3] = address[3];
                    // fall through
                case MATERIAL_PARAM_VECTOR3:
                    cell.m_Value[2] = address[2];
                    cell.m_Value[1] = address[1];
                    cell.m_Value[0] = address[0];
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
                switch (cell.m_Type)
                {
                case MATERIAL_PARAM_INTEGER:
                case MATERIAL_PARAM_FLOAT:
                    writeResult = MaterialFsWriteDword(fs, entry->m_Key, &cell.m_Value[0]);
                    break;
                case MATERIAL_PARAM_VECTOR3:
                case MATERIAL_PARAM_VECTOR4:
                    writeResult = MaterialFsWriteFloats(fs, entry->m_Key,
                                                        (unsigned long)(cell.m_Type),
                                                        &cell.m_Value[0]);
                    break;
                case MATERIAL_PARAM_STRING:
                case MATERIAL_PARAM_TEXTURE_NAME:
                {
                    const char* const text = (const char*)(DwordToPointer(cell.m_Value[0]));
                    writeResult = MaterialFsWriteBlock(
                        fs, entry->m_Key, (unsigned long)(std::strlen(text) + 1), text);
                    break;
                }
                case MATERIAL_PARAM_WRAP_MODE:
                {
                    // The stored dword is read back (result ignored) and only its bits 4..7
                    // replaced.
                    unsigned long raw = 0;
                    MaterialFsReadDword(fs, entry->m_Key, &raw);
                    raw ^= ((cell.m_Value[0] << 4) ^ raw) & 0xF0;
                    writeResult = MaterialFsWriteDword(fs, entry->m_Key, &raw);
                    break;
                }
                case MATERIAL_PARAM_ADDRESS_MODE:
                {
                    // Retail quirk: pair 0 (U) writes bits 0..1 AND then falls into the pair-1
                    // code writing bits 2..3 as well; pair 1 writes bits 2..3.
                    unsigned long raw = 0;
                    MaterialFsReadDword(fs, entry->m_Key, &raw);
                    const int which = MaterialAddressModeWhich(entry->m_Flags);
                    const unsigned long mode = cell.m_Value[0];
                    if (which == 0)
                        raw ^= (raw ^ mode) & 3;
                    if (which == 0 || which == 1)
                        raw ^= ((mode << 2) ^ raw) & 0xC;
                    writeResult = MaterialFsWriteDword(fs, entry->m_Key, &raw);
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

Genresult DACOM_API CEyeMaterialImpl::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    Setup();
    Bind(nullptr);
    const Genresult result = m_Pipeline->VerifyState();
    Teardown(nullptr);
    return result;
}

Genresult DACOM_API CEyeMaterialImpl::ResolveTextures(float /*Delta*/)
{
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        if (row->handle == -1)
            row->frame = 0;
        else if (row->singleFrame == 0)
            m_TextureLib->GetFrame(row->handle, TEXTURE_FRAME_CURRENT, &row->frame);
        index += 1;
    }
    return GR_OK;
}

// Context +0x0C is the source-vertex descriptor; a non-null diffuse stream turns
// D3DRS_COLORVERTEX on around the draw.
static bool ContextHasDiffuseStream(const MaterialSubmitContext* context)
{
    if (context == nullptr)
        return false;
    const RpVertexSrcDesc* const source = context->sourceVertices;
    return source != nullptr && source->diffuse.base != nullptr;
}

Genresult DACOM_API CEyeMaterialImpl::Bind(MaterialSubmitContext* context)
{
    m_Pipeline->SetMaterial(reinterpret_cast<const D3DMATERIAL8*>(&m_Colors));
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);
    return GR_OK;
}

Genresult DACOM_API CEyeMaterialImpl::Teardown(MaterialSubmitContext* context)
{
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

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
        result = m_Draw->DrawIndexedPrimitive(primType, start, count, ctx->ibScratch->bias + ibStart,
                                            indexSpan);
        if (result >= 0)
            return result;
    }
    result = GR_GENERIC;
    if (ctx->vbListing != nullptr)
    {
        result = m_Pipeline->DrawIndexedPrimitiveVB(primType, ctx->vbListing->vertexBuffer,
                                                  ctx->vbListing->baseVertex + start, count,
                                                  ctx->indices + ibStart, indexSpan, 0);
    }
    if (result >= 0)
        return result;

    // Copy the vertices through the VB manager and draw from its buffer.
    const RpVertexSrcDesc* const source = ctx->sourceVertices;
    if (source == nullptr || count == 0 || indexSpan == 0)
        return result;
    VertexMemoryLock lock;
    result = m_VertexBufferMgr->LockVertexMemory(source->srcFvf, count, &lock);
    if (result < 0)
        return result;

    // The vertex stride from the locked FVF.
    const unsigned long fvf = lock.listing.fvf;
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

    m_VertexBufferMgr->CopyVertexData((unsigned char*)lock.vertices - stride * start, fvf, source, start, count); // +0x20
    m_VertexBufferMgr->UnlockVertexMemory(&lock);                                  // +0x18
    return m_Pipeline->DrawIndexedPrimitiveVB(primType, lock.listing.vertexBuffer, lock.listing.baseVertex, count,
                                            ctx->indices + ibStart, indexSpan, 0);
}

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

Genresult DACOM_API CEyeMaterialImpl::GetName(char* out, unsigned long size)
{
    if (m_Name == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_Name, size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CEyeMaterialImpl::CopyClassName(char* out, unsigned long size)
{
    // Slot 20 is called twice, as in retail.
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CEyeMaterialImpl::GetPassCount(int* out)
{
    *out = 1;
    return GR_OK;
}

Genresult DACOM_API CEyeMaterialImpl::GetParameterCount(unsigned long* outCount)
{
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

Genresult DACOM_API CEyeMaterialImpl::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    MaterialParamDesc* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    const MaterialParamDesc* const entry = &table[index];
    MaterialParamDesc* const out = static_cast<MaterialParamDesc*>(outDesc);
    out->m_Flags = entry->m_Flags;
    out->m_Key = entry->m_Key;
    out->m_Name = entry->m_Name;
    out->m_Description = entry->m_Description;
    out->m_Value = entry->m_Value;
    out->m_Min = entry->m_Min;
    out->m_Max = entry->m_Max;
    return GR_OK;
}

Genresult DACOM_API CEyeMaterialImpl::GetParameterValue(unsigned long index, void* inOutDesc)
{
    // InOutDesc is one value cell: retyped to the parameter's type (old value cleared by its old
    // type), then filled from slot 28's address.
    MaterialParamDesc* table = nullptr;
    if (GetParameterTable((void**)(&table)) <= index)
        return GR_GENERIC;
    MaterialParamValue* const out = static_cast<MaterialParamValue*>(inOutDesc);
    const int type = table[index].m_Value.m_Type;
    if (out->m_Type != type)
        out->Clear();
    out->m_Type = type;
    const unsigned long* const address = (const unsigned long*)(GetParameterAddress(index));
    if (address == nullptr)
        return GR_GENERIC;
    switch (out->m_Type)
    {
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case 10:
        out->m_Value[0] = address[0];
        break;
    case MATERIAL_PARAM_VECTOR4:
        out->m_Value[3] = address[3];
        // fall through
    case MATERIAL_PARAM_VECTOR3:
        out->m_Value[2] = address[2];
        out->m_Value[1] = address[1];
        out->m_Value[0] = address[0];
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
    m_Translucent = m_Colors.diffuse[3] < 1.0f ? 1 : 0;
    m_OneBitAlpha = 0;
    if (m_Translucent != 0)
        return 1;
    // FUN_06600da0(0) -- the value that survives as the result when the frame is 0.
    Genresult result = PixelFormatFromD3D(0);
    if (m_TextureRows[0].frame == 0)
        return result;
    int format;
    result = m_Pipeline->GetTextureFormat(DwordToPointer(m_TextureRows[0].frame), &format); // +0xC8
    if (result < 0)
        return result;
    m_OneBitAlpha = PixelFormatGetDesc(format)->alpha.bits == 1 ? 1 : 0;
    if ((format < TEXTURE_FORMAT_DXT1 || format > TEXTURE_FORMAT_DXT5) &&
        (unsigned char)(PixelFormatGetDesc(format)->hasAlpha) == 0)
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

Genresult __thiscall CEyeMaterialImpl::Setup()
{
    char message[0x2000];
    unsigned long index = 0;
    while (index < m_TextureRowCount)
    {
        MaterialTextureRow* const row = &m_TextureRows[index];
        ITextureLibrary2* const library = m_TextureLib;
        const int oldHandle = row->handle;
        row->frame = 0;
        bool verified = true;
        row->handle = -1;
        row->singleFrame = 1;
        if (row->name != nullptr)
        {
            EngineName query;
            query.text = row->name;
            query.crc = DACOM_CRC::GetCRC32(row->name);
            void* texture;
            if (library->FindTextureByCRC(&query, &texture) < 0)
            {
                // Retail compares the 7 bytes of "(None)".
                verified = std::strcmp(row->name, g_TextureNameNone) == 0;
            }
            else
            {
                int frameCount;
                library->GetFrameCount(texture, &frameCount);
                row->singleFrame = frameCount == 1 ? 1 : 0;
                if (library->CreatePlaybackGroup(texture, &row->handle) >= 0 &&
                    row->singleFrame != 0)
                    library->GetFrame(row->handle, 0, &row->frame);
                library->ReleaseTextureRecord(texture);
            }
        }
        if (oldHandle != -1)
            library->DecRefByID(oldHandle);
        if (!verified)
        {
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_FdumpFileMaterialImpl, 0x23F,
                  FormatDeformMessage(message, "texture verify failed: %s: %s", m_Name, row->name));
        }
        index += 1;
    }
    return UpdateTranslucency();
}

bool __thiscall CEyeMaterialImpl::ValueWithinDeclaredRange(unsigned long /*Index*/, void* entry,
                                                        void* value)
{
    const MaterialParamDesc* const desc = static_cast<const MaterialParamDesc*>(entry);
    const MaterialParamValue* const cell = static_cast<const MaterialParamValue*>(value);
    if (cell->m_Type != desc->m_Value.m_Type)
        return false;
    int components = 0;
    if (desc->m_Value.m_Type == MATERIAL_PARAM_FLOAT)
        components = 1;
    else if (desc->m_Value.m_Type == MATERIAL_PARAM_VECTOR3)
        components = 3;
    else if (desc->m_Value.m_Type == MATERIAL_PARAM_VECTOR4)
        components = 4;
    else
        return true;
    const float* const minimum = (const float*)(&desc->m_Min.m_Value[0]);
    const float* const maximum = (const float*)(&desc->m_Max.m_Value[0]);
    const float* const candidate = (const float*)(&cell->m_Value[0]);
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

Genresult __thiscall CEyeMaterialImpl::StoreParameterValue(unsigned long index, void* entry,
                                                        void* value)
{
    const MaterialParamValue* const cell = static_cast<const MaterialParamValue*>(value);
    unsigned long* const address = (unsigned long*)(GetParameterAddress(index));
    if (address != nullptr)
    {
        switch (cell->m_Type)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            address[0] = cell->m_Value[0];
            break;
        case MATERIAL_PARAM_VECTOR4:
            address[3] = cell->m_Value[3];
            // fall through
        case MATERIAL_PARAM_VECTOR3:
            address[2] = cell->m_Value[2];
            address[1] = cell->m_Value[1];
            address[0] = cell->m_Value[0];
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
            const char* const source = (const char*)(DwordToPointer(cell->m_Value[0]));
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
            IDAComponent* const newCom = static_cast<IDAComponent*>((DwordToPointer(cell->m_Value[0])));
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

    const char* const key = (static_cast<const MaterialParamDesc*>(entry))->m_Key;
    if (key[0] == 'D' && key[1] == 'c' && key[2] == '\0')
    {
        int component = 0;
        while (component < 4)
        {
            m_Colors.ambient[component] = m_Colors.diffuse[component];
            component += 1;
        }
        return GR_OK;
    }
    if (key[0] == 'O' && key[1] == 'c' && key[2] == '\0')
        return UpdateTranslucency();
    return GR_OK;
}

unsigned long __thiscall CEyeMaterialImpl::GetParameterTable(void** outBase)
{
    // No table.
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

void* __thiscall CEyeMaterialImpl::GetParameterAddress(unsigned long /*Index*/)
{
    // FUN_06600ba0.
    return nullptr;
}

// =============================================================================================
// CEyeMaterialInner (vtable 0660156c)
// =============================================================================================

namespace
{
    // .rdata:06601588: {IID, offset} pairs, a null IID ends the list. An offset with bit 31
    // set would name a pointer to load instead of a sub-object; this table has none.
    struct InterfaceOffset
    {
        const char* iid;
        unsigned long offset;
    };

    const InterfaceOffset g_EyeMaterialInterfaces[] = {
        {Iids::g_Material, 0},
        {nullptr, 0}};
}

Genresult DACOM_API CEyeMaterialInner::QueryInterface(const char* iid, void** out)
{
    int index = 0;
    while (g_EyeMaterialInterfaces[index].iid != nullptr)
    {
        if (std::strcmp(g_EyeMaterialInterfaces[index].iid, iid) == 0)
        {
            const unsigned long offset = g_EyeMaterialInterfaces[index].offset;
            unsigned char* const base = (unsigned char*)(m_Owner);
            IDAComponent* face;
            if ((offset & 0x80000000) != 0)
                face = *reinterpret_cast<IDAComponent**>((base + (offset & 0x7FFFFFFF)));
            else
                face = reinterpret_cast<IDAComponent*>((base + offset));
            face->AddRef();
            *out = face;
            return GR_OK;
        }
        index += 1;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CEyeMaterialInner::AddRef()
{
    // LAB_065fe060 (the factory's AddRef too).
    m_RefCount += 1;
    return m_RefCount;
}

unsigned long DACOM_API CEyeMaterialInner::Release()
{
    // LAB_066009d0: reaching 0 re-arms the count to 1 and deletes the owner through slot 21.
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    if (m_Owner != nullptr)
        m_Owner->ScalarDeletingDestructor(1);
    return 0;
}

// =============================================================================================
// CEyeMaterial (vtable 066014f8)
// =============================================================================================

// Bind's fixed stage and render states: {state, value} pairs ended by state 0.
namespace
{
    struct StateValue
    {
        int state;
        int value;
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
}

static bool EyeUVClampPair(const UVDeformRecord* record, const Vector* in, float* outU,
                           float* outV)
{
    float u = (float)((double)(record->boneXToU) * in->x *
                                 record->planeDistance);
    double v = (double)(in->y) * record->boneYToV * record->planeDistance;
    if (!(std::fabs((double)(u)) > EYE_UV_DEAD_ZONE) &&
        !(std::fabs(v) > EYE_UV_DEAD_ZONE))
        return false;
    if (u < record->minDu)
        u = record->minDu;
    else if (u > record->maxDu)
        u = record->maxDu;
    if (v < record->minDv)
        v = record->minDv;
    else if (v > record->maxDv)
        v = record->maxDv;
    *outU = u;
    *outV = (float)(v);
    return true;
}

CEyeMaterial::CEyeMaterial()
    : m_Controlling(nullptr)
{
    m_Inner.m_RefCount = 1;
    m_Inner.m_Owner = this;
}

Genresult DACOM_API CEyeMaterial::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

unsigned long DACOM_API CEyeMaterial::AddRef()
{
    return m_Controlling->AddRef();
}

unsigned long DACOM_API CEyeMaterial::Release()
{
    return m_Controlling->Release();
}

Genresult DACOM_API CEyeMaterial::Bind(MaterialSubmitContext* context)
{
    MaterialSubmitContext* const ctx = context;
    m_Pipeline->SetMaterial(reinterpret_cast<const D3DMATERIAL8*>(&m_Colors)); // +0xAC
    if (ContextHasDiffuseStream(ctx))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, TRUE);

    // The first texture row on stage 0: its wrap mode less 4 (0 below 4), the address modes
    // plus 1.
    IRenderPipeline* const stagePipeline = m_Pipeline;
    const MaterialTextureRow* const row = m_TextureRows;
    stagePipeline->SetTextureStageTexture(0, DwordToPointer(row->frame)); // +0x108
    stagePipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, (int)(row->wrapMode >= 4 ? row->wrapMode - 4 : 0));
    stagePipeline->SetTextureStageState(0, D3DTSS_ADDRESSU, (int)(row->addressU + 1));
    stagePipeline->SetTextureStageState(0, D3DTSS_ADDRESSV, (int)(row->addressV + 1));

    IRenderPipeline* listPipeline = m_Pipeline;
    for (const StateValue* state = g_EyeStage0States; state->state != 0; ++state)
        listPipeline->SetTextureStageState(0, state->state, state->value);
    listPipeline = m_Pipeline;
    for (const StateValue* state = g_EyeStage1States; state->state != 0; ++state)
        listPipeline->SetTextureStageState(1, state->state, state->value);
    listPipeline = m_Pipeline;
    const StateValue* const renderStates = m_Translucent != 0 ? g_EyeBlendStates : g_EyeOpaqueStates;
    for (const StateValue* state = renderStates; state->state != 0; ++state)
        listPipeline->SetRenderState((D3DRENDERSTATETYPE)state->state, state->value);

    if (ctx == nullptr)
        return GR_OK;
    UVDeformBinding* const binding = static_cast<UVDeformBinding*>(ctx->materialContext);
    if (binding == nullptr || binding->record == nullptr)
        return GR_OK;
    const CBoneRuntime* const bone = binding->bone;
    const Transform* const boneLocal =
        &bone->m_LocalTransform;
    Vector axis = {boneLocal->rotation.e[0][2], boneLocal->rotation.e[1][2], boneLocal->rotation.e[2][2]};
    const InstanceIndex parent = g_Engine->GetInstanceParent(bone->m_Instance);
    if (parent != INVALID_INSTANCE_INDEX)
    {
        const Matrix* const orientation = g_Engine->GetInstanceOrientation(parent);
        Vector inParent;
        MathTransformVec3(&inParent, orientation, &axis);
        axis = inParent;
    }
    float u;
    float v;
    if (!EyeUVClampPair(binding->record, &axis, &u, &v))
        return GR_OK;
    const float transform[16] = {
        1.0f, 0.0f, u,    0.0f,
        0.0f, 1.0f, v,    0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f};
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    m_Pipeline->SetTextureStageTransform(0, transform);
    binding->eyeUVTransformCount += 1;
    return GR_OK;
}

Genresult DACOM_API CEyeMaterial::Teardown(MaterialSubmitContext* context)
{
    if (context == nullptr)
        return GR_OK;
    m_Pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    if (ContextHasDiffuseStream(context))
        m_Pipeline->SetRenderState(D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

Genresult DACOM_API CEyeMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_Translucent != 0 ? 0xAu : 0x8u;
    return GR_OK;
}

const char* __thiscall CEyeMaterial::ClassName()
{
    // .rdata:066014dc.
    return g_EyeMaterialName;
}

unsigned long __thiscall CEyeMaterial::GetParameterTable(void** outBase)
{
    static MaterialParamDesc table[10];
    if (table[0].m_Value.m_Type == 0)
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

void* __thiscall CEyeMaterial::GetParameterAddress(unsigned long index)
{
    // 6..9 are offsets from the row pointer itself (no null test).
    switch (index)
    {
    case EYE_MATERIAL_AMBIENT:
        return m_Colors.ambient;
    case EYE_MATERIAL_DIFFUSE:
        return m_Colors.diffuse;
    case EYE_MATERIAL_EMISSIVE:
        return m_Colors.emissive;
    case EYE_MATERIAL_SPECULAR:
        return m_Colors.specular;
    case EYE_MATERIAL_SPECULAR_POWER:
        return &m_Colors.power;
    case EYE_MATERIAL_OPACITY:
        return &m_Colors.diffuse[3];
    case EYE_MATERIAL_TEXTURE_NAME:
        return &m_TextureRows[0].name;
    case EYE_MATERIAL_TEXTURE_WRAP:
        return &m_TextureRows[0].wrapMode;
    case EYE_MATERIAL_TEXTURE_ADDRESS_U:
        return &m_TextureRows[0].addressU;
    case EYE_MATERIAL_TEXTURE_ADDRESS_V:
        return &m_TextureRows[0].addressV;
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

namespace
{
    struct CEyeMaterialFactory : CDeformableFactory
    {
        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override;
    };
}

Genresult DACOM_API CEyeMaterialFactory::CreateInstance(Aggdesc* desc, void** out)
{
    // LAB_065fe070. The desc is {0x14, name, outer, inner-out}.
    Faggdesc14* const aggregate = reinterpret_cast<Faggdesc14*>(desc);
    if (aggregate->size != sizeof(Faggdesc14) || std::strcmp(aggregate->nameAt4, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CEyeMaterial* const object = new (std::nothrow) CEyeMaterial();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    IDAComponent* const outer = aggregate->outerUnknown;
    object->m_Controlling = outer;
    if (outer != nullptr)
        *aggregate->innerUnknown = &object->m_Inner;
    else
        object->m_Controlling = &object->m_Inner;

    const Genresult result = object->InitializeFromDescriptor(desc); // +0x58
    if (result == GR_OK)
    {
        *out = static_cast<IMaterial*>(object);
        return GR_OK;
    }
    if (aggregate->innerUnknown != nullptr)
        *aggregate->innerUnknown = nullptr;
    object->ScalarDeletingDestructor(1); // +0x54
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

bool RegisterEyeMaterialFactory()
{
    // FUN_065fdfd0.
    CEyeMaterialFactory* const factory = new (std::nothrow) CEyeMaterialFactory();
    if (factory == nullptr)
        return false;
    factory->m_RefCount = 1;
    factory->m_Name = g_EyeMaterialName;
    ICOManager* const dacom = DACOM_Acquire();
    dacom->RegisterComponent(factory, g_EyeMaterialName,
                             (void*)(0x80000000));
    factory->Release();
    return true;
}
