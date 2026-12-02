// Internal declarations shared by the Shading module: the D3D8-numbered render and texture
// stage state constants, the aggregation descriptors, the texture entry and frame records, the
// [MaterialMap] and [BatchedMaterials] rule records, and forward declarations of the five
// service classes.
//
// Retail: Shading.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "X86Math/X86Math.h"
#include "LuaProfile/LuaProfile.h"
#include "Shading/Shading.h"
#include "ReadFile/ReadFile.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>
#include "MaterialRegex.h"
#include <utility>
#include <string>
#include <vector>

static const void* g_RegisterPriority = (const void*)0x80000000;

// D3D8 numbers (enum names are d3d8.h matches, not DLL strings).
static const D3DRENDERSTATETYPE RS_LIGHTING = D3DRS_LIGHTING;
static const D3DRENDERSTATETYPE RS_COLOR_VERTEX = D3DRS_COLORVERTEX;
static const D3DRENDERSTATETYPE RS_ALPHA_BLEND_ENABLE = D3DRS_ALPHABLENDENABLE;
static const D3DRENDERSTATETYPE RS_SRC_BLEND = D3DRS_SRCBLEND;
static const D3DRENDERSTATETYPE RS_DEST_BLEND = D3DRS_DESTBLEND;
static const D3DRENDERSTATETYPE RS_Z_WRITE_ENABLE = D3DRS_ZWRITEENABLE;
static const D3DRENDERSTATETYPE RS_Z_FUNC = D3DRS_ZFUNC;
static const D3DRENDERSTATETYPE RS_CULL_MODE = D3DRS_CULLMODE;
static const D3DRENDERSTATETYPE RS_ALPHA_TEST_ENABLE = D3DRS_ALPHATESTENABLE;

static const unsigned long TSS_COLOR_OP = D3DTSS_COLOROP;
static const unsigned long TSS_COLOR_ARG1 = D3DTSS_COLORARG1;
static const unsigned long TSS_COLOR_ARG2 = D3DTSS_COLORARG2;
static const unsigned long TSS_ALPHA_OP = D3DTSS_ALPHAOP;
static const unsigned long TSS_ALPHA_ARG1 = D3DTSS_ALPHAARG1;
static const unsigned long TSS_ALPHA_ARG2 = D3DTSS_ALPHAARG2;
static const unsigned long TSS_TEX_COORD_INDEX = D3DTSS_TEXCOORDINDEX;
static const unsigned long TSS_ADDRESS_U = D3DTSS_ADDRESSU;
static const unsigned long TSS_ADDRESS_V = D3DTSS_ADDRESSV;

// DAT_06ed4848 dword[4]: NONE stays, CW↔CCW. Indexed by D3DRS_CULLMODE (0x16).
static const unsigned long g_CullFlip[4] = {0, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};

// ShadingPropertyValue / ShadingPropertyRecord (FUN_06eb28f0, stride 0x4C) live in
// render/shading.h because freelancer.exe's SwappedMaterial reads them.

inline void PipeSetRs(IRenderPipeline* pipeline, D3DRENDERSTATETYPE state, unsigned long value)
{
    if (pipeline != nullptr)
        pipeline->SetRenderState(state, (int)value);
}

// IRenderPipeline +0xC8 slot 50 — get_texture_format (FUN_06d0e3d9).
inline Genresult PipeGetTextureFormat(IRenderPipeline* pipeline, unsigned long handle,
                                      int* outFormat)
{
    if (pipeline == nullptr || outFormat == nullptr)
        return GR_GENERIC;
    return pipeline->GetTextureFormat((void*)handle, outFormat);
}

static const unsigned long g_PixelFormatAlphaBits[15] = {
    0, 0, 0, 0, 0, 4, 1, 8, 0, 0, 1, 0, 0, 0, 0};
static const unsigned char g_PixelFormatHasAlpha[15] = {0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1};
static const int DXT_FORMAT_INDEX_MIN = TEXTURE_FORMAT_DXT1;
static const int DXT_FORMAT_INDEX_MAX = TEXTURE_FORMAT_DXT5;
static const int PIXEL_FORMAT_FOUR_CC_COUNT = 22;
// DAT_06ed51d8 — FUN_06ed0b50 / FUN_06ed0b80 (ids 9…21).
static const unsigned long g_PixelFormatFourCc[22] = {
    D3DFMT_UNKNOWN, D3DFMT_P8, D3DFMT_R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A4R4G4B4,
    D3DFMT_A1R5G5B5, D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_UNKNOWN, D3DFMT_DXT1, D3DFMT_DXT2,
    D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5, 0x504F4144u, 0x544F4144u, 0x41414144u, 0x4C414144u,
    0x31414144u, 0x34414144u, 0x38414144u};

inline unsigned long PixelFormatAlphaBits(int formatIndex)
{
    if (formatIndex < 0 || formatIndex > TEXTURE_FORMAT_DXT5)
        return g_PixelFormatAlphaBits[0];
    return g_PixelFormatAlphaBits[formatIndex];
}

inline unsigned char PixelFormatHasAlpha(int formatIndex)
{
    if (formatIndex < 0 || formatIndex > TEXTURE_FORMAT_DXT5)
        return g_PixelFormatHasAlpha[0];
    return g_PixelFormatHasAlpha[formatIndex];
}

inline void PipeSetTss(IRenderPipeline* pipeline, unsigned long stage, unsigned long type,
                       unsigned long value)
{
    if (pipeline != nullptr)
        pipeline->SetTextureStageState((int)stage, (int)type,
                                       (int)value);
}

inline void PipeSetTexture(IRenderPipeline* pipeline, unsigned long stage, unsigned long handle)
{
    if (pipeline != nullptr)
        pipeline->SetTextureStageTexture((int)stage,
                                         (void*)handle);
}

// FUN_06eb5940
inline unsigned long FvfPosSize(unsigned long fvf)
{
    const unsigned char bits = (unsigned char)fvf;
    if ((bits & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        return 0x1C;
    if ((bits & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        return 0x10;
    if ((bits & D3DFVF_XYZ) == D3DFVF_XYZ)
        return 0xC;
    return 0;
}

// FUN_06eb5980
inline unsigned long FvfColorSize(unsigned long fvf)
{
    unsigned long size = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        size = 4;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        size += 4;
    return size;
}

// FUN_06eb3310
inline unsigned long FvfTexSize(unsigned long fvf)
{
    unsigned long size = 0;
    unsigned long remaining = (fvf >> 8) & 0xF;
    unsigned char shift = 0x10;
    while (remaining != 0)
    {
        switch ((fvf >> (shift & 0x1F)) & 3)
        {
        case D3DFVF_TEXTUREFORMAT2:
            size += 8;
            break;
        case D3DFVF_TEXTUREFORMAT3:
            size += 0xC;
            break;
        case D3DFVF_TEXTUREFORMAT4:
            size += 0x10;
            break;
        case D3DFVF_TEXTUREFORMAT1:
            size += 4;
            break;
        }
        shift = (unsigned char)(shift + 2);
        remaining -= 1;
    }
    return size;
}

inline unsigned long FvfNormalSize(unsigned long fvf)
{
    if ((fvf & D3DFVF_NORMAL) != 0)
        return 0xC;
    return 0;
}

inline int FileSystemOpenNode(IFileSystem* fileSystem, const char* name)
{
    return fileSystem->OpenNode(name);
}

inline int FileSystemClose(IFileSystem* fileSystem, unsigned long handle)
{
    return (fileSystem != nullptr) ? fileSystem->CloseFile(handle) : 0;
}

inline int FileSystemRead(IFileSystem* fileSystem, unsigned long handle, void* buffer,
                          unsigned long size, unsigned long* bytesRead)
{
    return (fileSystem != nullptr) ? fileSystem->Read(handle, buffer, size, bytesRead, 0) : 0;
}

inline unsigned long FileSystemGetSize(IFileSystem* fileSystem, unsigned long handle)
{
    return (fileSystem != nullptr) ? fileSystem->GetSize(handle, 0) : 0;
}

inline int FileSystemFindFirst(IFileSystem* fileSystem, const char* pattern,
                               WIN32_FIND_DATAA* findData)
{
    if (fileSystem == nullptr)
        return -1;
    return fileSystem->FindFirst(pattern,
                              findData);
}

inline int FileSystemFindNext(IFileSystem* fileSystem, int handle, WIN32_FIND_DATAA* findData)
{
    if (fileSystem == nullptr)
        return 0;
    return fileSystem->FindNext((unsigned long)handle,
                              findData);
}

inline int FileSystemFindClose(IFileSystem* fileSystem, int handle)
{
    return (fileSystem != nullptr) ? fileSystem->FindClose((unsigned long)handle) : 0;
}

inline int FileSystemOpenByDesc(IFileSystem* fileSystem, FileSystemDesc* desc)
{
    if (fileSystem == nullptr)
        return -1;
    return fileSystem->OpenByDesc(desc);
}


// RS/TSS table walk:
// first dword = start state/type; [+4]=value; [+8]=next; stride 8; stop at next==0.
inline void ApplyStateTable(IRenderPipeline* pipeline, const unsigned long* table,
                            bool textureStage,
                            unsigned long stage)
{
    if (pipeline == nullptr || table == nullptr)
        return;
    unsigned long state = table[0];
    unsigned long index = 0;
    if (state == 0)
        return;
    while (true)
    {
        const unsigned long value = table[index + 1];
        if (textureStage)
            PipeSetTss(pipeline, stage, state, value);
        else
            PipeSetRs(pipeline, (D3DRENDERSTATETYPE)state, value);
        const unsigned long next = table[index + 2];
        if (next == 0)
            break;
        state = next;
        index += 2;
    }
}

struct SystemAggDesc
{
    unsigned long size;
    const char* name;
    IDAComponent* outer;
    IDAComponent** innerOut;
    const char* extra;
};

// Shared ReadFile descriptor; Size selects its DOS/UTF prefix.
inline void InitializeShadingFileDesc(FileSystemDesc* desc, const char* path,
                                      const char* componentName = "FileSystem")
{
    std::memset(desc, 0, sizeof(*desc));
    desc->m_Size = offsetof(FileSystemDesc, m_MemBuffer);
    desc->m_ComponentName = componentName;
    desc->m_Path = path;
    desc->m_Access = GENERIC_READ;
    desc->m_ShareMode = FILE_SHARE_READ;
    desc->m_Creation = OPEN_EXISTING;
    desc->m_Flags = FILE_FLAG_SEQUENTIAL_SCAN | FILE_ATTRIBUTE_NORMAL;
    desc->m_FindHandle = 0xFFFFFFFF;
}

inline bool ReadNamedBytes(IFileSystem* fileSystem, const char* name, void* buffer, unsigned long size)
{
    if (fileSystem == nullptr || name == nullptr || buffer == nullptr)
        return false;
    FileSystemDesc desc;
    InitializeShadingFileDesc(&desc, name);
    const int handle = FileSystemOpenByDesc(fileSystem, &desc);
    if (handle == -1)
        return false;
    unsigned long bytesRead = 0;
    const int readOk =
        FileSystemRead(fileSystem, (unsigned long)handle, buffer, size, &bytesRead);
    FileSystemClose(fileSystem, (unsigned long)handle);
    // FUN_06eb3450 treats a zero Read result as failure even when the requested
    // byte count is reported.
    return readOk != 0 && bytesRead == size;
}

inline int FileSystemWrite(IFileSystem* fileSystem, unsigned long handle, const void* buffer,
                           unsigned long size, unsigned long* bytesWritten)
{
    if (fileSystem == nullptr)
        return 0;
    return fileSystem->Write(handle, buffer, size, bytesWritten, nullptr);
}

inline bool WriteNamedBytes(IFileSystem* fileSystem, const char* name, const void* buffer,
                            unsigned long size)
{
    if (fileSystem == nullptr || name == nullptr || buffer == nullptr)
        return false;
    FileSystemDesc desc;
    InitializeShadingFileDesc(&desc, name);
    desc.m_Implementation = "UTF";
    desc.m_Access = GENERIC_READ | GENERIC_WRITE;
    desc.m_Creation = CREATE_ALWAYS;
    const int handle = FileSystemOpenByDesc(fileSystem, &desc);
    if (handle == -1)
        return false;
    unsigned long bytesWritten = 0;
    const int writeOk = FileSystemWrite(fileSystem, (unsigned long)handle, buffer,
                                        size, &bytesWritten);
    FileSystemClose(fileSystem, (unsigned long)handle);
    return writeOk != 0 && bytesWritten == size;
}

struct TexBlock
{
    const char* name;           // +0
    int textureID;              // +4
    unsigned long handle;       // +8  m_TexLib +0x70 writes 5 dwords from here
    float uv0;                  // +C
    float uv1;                  // +10
    float uv2;                  // +14
    float uv3;                  // +18
    unsigned long flags;        // +1C
    unsigned long addressU;     // +20
    unsigned long addressV;     // +24
    unsigned char skipResolve; // +28

    // Run for every element by the vector delete of a material's block array.
    ~TexBlock()
    {
        delete[] name;
        name = nullptr;
    }
};

static_assert(sizeof(TexBlock) == 0x2C, "FTexBlock stride 0x2C");

// Serialized frame first word selects a canonical child, never a GPU handle.
struct TextureFrame
{
    unsigned long childIndex;
    float uv[4];
};
static_assert(sizeof(TextureFrame) == 0x14, "Texture frame file payload");

// Canonical name record: own GPU handle, frame descriptors and child pointers.
// Playback state is independently owned by TexturePlayback in g_TextureLibrary.h.
struct TextureEntry
{
    int m_RefCount;
    unsigned long m_GPUHandle; // retail canonical record+8
    unsigned long m_CRC;
    bool m_HasName; // Distinguish retail null name from an allocated empty string.
    std::string m_FullName;
    char m_Name[128]; // Compatibility name mirror, identity uses m_FullName.
    std::vector<TextureFrame> m_Frames;
    std::vector<TextureEntry*> m_Children;
    float m_TileRate;

    TextureEntry() : m_RefCount(0), m_GPUHandle(0), m_CRC(0), m_HasName(false), m_TileRate(0.0f)
    {
        m_Name[0] = '\0';
    }

    // 06ec0ca4: release the owned name, then child storage, then frames.
    ~TextureEntry()
    {
        std::string().swap(m_FullName);
        std::vector<TextureEntry*>().swap(m_Children);
        std::vector<TextureFrame>().swap(m_Frames);
    }

    const char* GetName() const
    {
        return m_HasName ? m_FullName.c_str() : nullptr;
    }

    void SetName(const char* newName)
    {
        m_HasName = newName != nullptr;
        if (newName == nullptr)
        {
            m_FullName.clear();
            m_Name[0] = '\0';
            return;
        }
        m_FullName.assign(newName);
        std::strncpy(m_Name, newName, sizeof(m_Name) - 1);
        m_Name[sizeof(m_Name) - 1] = '\0';
    }
};

struct MaterialMapRule
{
    int key = MAP_RULE_TYPE;
    bool namePattern = false;
    std::unique_ptr<MaterialRegex> expression;
    std::string pattern;
    std::string type;

    MaterialMapRule() = default;
    // 06ecde20 / 06ece1c0: release program, pattern, then replacement type.
    ~MaterialMapRule()
    {
        expression.reset();
        std::string().swap(pattern);
        std::string().swap(type);
    }
    // 06ecd320: move owning fields, retain the source key.
    MaterialMapRule(MaterialMapRule&& other) noexcept
        : key(other.key), namePattern(other.namePattern),
          expression(std::move(other.expression)), pattern(std::move(other.pattern)),
          type(std::move(other.type))
    {
        other.pattern.clear();
        other.type.clear();
    }

    MaterialMapRule& operator=(MaterialMapRule&& other) noexcept
    {
        key = other.key;
        namePattern = other.namePattern;
        expression = std::move(other.expression);
        pattern = std::move(other.pattern);
        type = std::move(other.type);
        other.pattern.clear();
        other.type.clear();
        return *this;
    }
};

struct MaterialGroup
{
    unsigned long id;
    // Retail duplicates group names into heap storage; keep native ownership
    // dynamic so SetGroupName does not truncate valid long names.
    std::string name;
    bool hasName = false;
    std::vector<unsigned long> members;
};

struct CRCSlot : MaterialLibraryRecord
{
    unsigned long crc;
};

struct BatchRule
{
    unsigned long kind = 0;
    std::string pattern;
    // Destruction is compiled program before original pattern, as in 8f20/9080.
    std::unique_ptr<MaterialRegex> expression;

    BatchRule() = default;
    BatchRule(BatchRule&& other) noexcept = default;
    BatchRule& operator=(BatchRule&& other) noexcept
    {
        // vector erase moves over the removed element: discard its program first.
        expression = std::move(other.expression);
        pattern = std::move(other.pattern);
        kind = other.kind;
        return *this;
    }
};

class CMaterial;
class CMaterialLibrary;
class CMaterialBatcher;
class CTextureLibrary;
class CMaterialAnimation;

void RegisterShadingComponents();

// Shared by Material.cpp and g_BatchedMaterial.cpp.
static CI3DMathEngine* AcquireMathEngine()
{
    // FUN_06ed0b10 creates on every call; each caller owns its lazy global.
    MathDesc desc;
    desc.size = sizeof(desc);
    desc.interfaceName = "3DMathEngine";
    desc.implementation = nullptr;
    void* created;
    ICOManager* manager = DACOM_Acquire();
    manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &created);
    return static_cast<CI3DMathEngine*>(created);
}
