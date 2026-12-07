// Internal declarations shared by the Shading module: the D3D8-numbered render and texture
// stage state constants, the aggregation descriptors, the texture entry and frame records, the
// [MaterialMap] and [BatchedMaterials] rule records, and forward declarations of the five
// service classes.
//
// Retail: Shading.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "Render/PixelFormat.h"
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
static const D3DRENDERSTATETYPE RS_COLOR_VERTEX = D3DRS_COLORVERTEX;

static const unsigned long TSS_TEX_COORD_INDEX = D3DTSS_TEXCOORDINDEX;
static const unsigned long TSS_ADDRESS_U = D3DTSS_ADDRESSU;
static const unsigned long TSS_ADDRESS_V = D3DTSS_ADDRESSV;

// DAT_06ed4848 dword[4]: NONE stays, CW↔CCW. Indexed by D3DRS_CULLMODE (0x16).
static const unsigned long g_CullFlip[4] = {0, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW};

// ShadingPropertyValue / ShadingPropertyRecord (FUN_06eb28f0, stride 0x4C) live in
// Shading/Shading.h because freelancer.exe's SwappedMaterial reads them.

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

static const int DXT_FORMAT_INDEX_MIN = TEXTURE_FORMAT_DXT1;
static const int DXT_FORMAT_INDEX_MAX = TEXTURE_FORMAT_DXT5;
// The alpha width and the has-alpha byte of a format id's descriptor (Render/PixelFormat.h). Unlike
// PixelFormatGetDesc these also send a negative id to descriptor 0.
inline unsigned long PixelFormatAlphaBits(int formatIndex)
{
    if (formatIndex < 0 || formatIndex > TEXTURE_FORMAT_DXT5)
        return PixelFormatGetDesc(0)->Alpha.Bits;
    return PixelFormatGetDesc(formatIndex)->Alpha.Bits;
}

inline unsigned char PixelFormatHasAlpha(int formatIndex)
{
    if (formatIndex < 0 || formatIndex > TEXTURE_FORMAT_DXT5)
        return (unsigned char)PixelFormatGetDesc(0)->HasAlpha;
    return (unsigned char)PixelFormatGetDesc(formatIndex)->HasAlpha;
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

inline bool ReadNamedBytes(IFileSystem* fileSystem, const char* name, void* buffer, unsigned long size)
{
    if (fileSystem == nullptr || name == nullptr || buffer == nullptr)
        return false;
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    const int handle = fileSystem->OpenByDesc(&desc);
    if (handle == -1)
        return false;
    unsigned long bytesRead = 0;
    const int readOk =
        fileSystem->Read((unsigned long)handle, buffer, size, &bytesRead, 0);
    fileSystem->CloseFile((unsigned long)handle);
    // FUN_06eb3450 treats a zero Read result as failure even when the requested
    // byte count is reported.
    return readOk != 0 && bytesRead == size;
}

inline bool WriteNamedBytes(IFileSystem* fileSystem, const char* name, const void* buffer,
                            unsigned long size)
{
    if (fileSystem == nullptr || name == nullptr || buffer == nullptr)
        return false;
    FileSystemDesc desc;
    desc.Init(name, "FileSystem");
    desc.Implementation = "UTF";
    desc.Access = GENERIC_READ | GENERIC_WRITE;
    desc.Creation = CREATE_ALWAYS;
    const int handle = fileSystem->OpenByDesc(&desc);
    if (handle == -1)
        return false;
    unsigned long bytesWritten = 0;
    const int writeOk = fileSystem->Write((unsigned long)handle, buffer, size, &bytesWritten, nullptr);
    fileSystem->CloseFile((unsigned long)handle);
    return writeOk != 0 && bytesWritten == size;
}

struct TexBlock
{
    const char* Name;           // +0
    int TextureID;              // +4
    unsigned long Handle;       // +8  m_TexLib +0x70 writes 5 dwords from here
    float UV0;                  // +C
    float UV1;                  // +10
    float UV2;                  // +14
    float UV3;                  // +18
    unsigned long Flags;        // +1C
    unsigned long AddressU;     // +20
    unsigned long AddressV;     // +24
    unsigned char SkipResolve; // +28

    // Run for every element by the vector delete of a material's block array.
    ~TexBlock()
    {
        delete[] Name;
        Name = nullptr;
    }
};

static_assert(sizeof(TexBlock) == 0x2C, "FTexBlock stride 0x2C");

// Serialized frame first word selects a canonical child, never a GPU handle.
struct TextureFrame
{
    unsigned long ChildIndex;
    float UV[4];
};
static_assert(sizeof(TextureFrame) == 0x14, "Texture frame file payload");

// Canonical name record: own GPU handle, frame descriptors and child pointers.
// Playback state is independently owned by TexturePlayback in TextureLibrary.h.
struct TextureEntry
{
    int RefCount;
    unsigned long GPUHandle; // retail canonical record+8
    unsigned long CRC;
    bool HasName; // Distinguish retail null name from an allocated empty string.
    std::string FullName;
    char Name[128]; // Compatibility name mirror, identity uses fullName.
    std::vector<TextureFrame> Frames;
    std::vector<TextureEntry*> Children;
    float TileRate;

    TextureEntry() : RefCount(0), GPUHandle(0), CRC(0), HasName(false), TileRate(0.0f)
    {
        Name[0] = '\0';
    }

    // 06ec0ca4: release the owned name, then child storage, then frames.
    ~TextureEntry()
    {
        std::string().swap(FullName);
        std::vector<TextureEntry*>().swap(Children);
        std::vector<TextureFrame>().swap(Frames);
    }

    const char* GetName() const
    {
        return HasName ? FullName.c_str() : nullptr;
    }

    void SetName(const char* newName)
    {
        HasName = newName != nullptr;
        if (newName == nullptr)
        {
            FullName.clear();
            Name[0] = '\0';
            return;
        }
        FullName.assign(newName);
        std::strncpy(Name, newName, sizeof(Name) - 1);
        Name[sizeof(Name) - 1] = '\0';
    }
};

struct MaterialMapRule
{
    int Key = MAP_RULE_TYPE;
    bool NamePattern = false;
    std::unique_ptr<MaterialRegex> Expression;
    std::string Pattern;
    std::string Type;

    MaterialMapRule() = default;
    // 06ecde20 / 06ece1c0: release program, pattern, then replacement type.
    ~MaterialMapRule()
    {
        Expression.reset();
        std::string().swap(Pattern);
        std::string().swap(Type);
    }
    // 06ecd320: move owning fields, retain the source key.
    MaterialMapRule(MaterialMapRule&& other) noexcept
        : Key(other.Key), NamePattern(other.NamePattern),
          Expression(std::move(other.Expression)), Pattern(std::move(other.Pattern)),
          Type(std::move(other.Type))
    {
        other.Pattern.clear();
        other.Type.clear();
    }

    MaterialMapRule& operator=(MaterialMapRule&& other) noexcept
    {
        Key = other.Key;
        NamePattern = other.NamePattern;
        Expression = std::move(other.Expression);
        Pattern = std::move(other.Pattern);
        Type = std::move(other.Type);
        other.Pattern.clear();
        other.Type.clear();
        return *this;
    }
};

struct MaterialGroup
{
    unsigned long ID;
    // Retail duplicates group names into heap storage; keep native ownership
    // dynamic so SetGroupName does not truncate valid long names.
    std::string Name;
    bool HasName = false;
    std::vector<unsigned long> Members;
};

struct CRCSlot : MaterialLibraryRecord
{
    unsigned long CRC;
};

struct BatchRule
{
    unsigned long Kind = 0;
    std::string Pattern;
    // Destruction is compiled program before original pattern, as in 8f20/9080.
    std::unique_ptr<MaterialRegex> Expression;

    BatchRule() = default;
    BatchRule(BatchRule&& other) noexcept = default;
    BatchRule& operator=(BatchRule&& other) noexcept
    {
        // vector erase moves over the removed element: discard its program first.
        Expression = std::move(other.Expression);
        Pattern = std::move(other.Pattern);
        Kind = other.Kind;
        return *this;
    }
};

class CMaterial;
class CMaterialLibrary;
class CMaterialBatcher;
class CTextureLibrary;
class CMaterialAnimation;

void RegisterShadingComponents();

