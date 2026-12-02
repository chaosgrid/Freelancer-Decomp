// Implementation of the texture-shape library: the texture reference, the shape record, the
// ShapeDB parser for [Texture] and [Shape] sections, and the effect-shapes warm-up.
//
// The library, its ini format and the databases it serves are described in texture_shapes.h.
//
// Retail: freelancer.exe, Client\cmn\ShapeDB.cpp.

#include "Common/Graphics/texture_shapes.h"

#include "Common/Graphics/fl_fx_mesh.h"      // FLFXMeshFactoryCreate (FUN_004f67e0), DAT_00674cdc

#include "Alchemy/Alchemy.h"         // IFxRuntime::BindMeshFactory
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "Core/globals.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"

#include <windows.h>

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

char const g_ShapeDBHeaderFull[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\ShapeDB.h";
char const g_ShapeDBHeaderLower[] = "cmn\\shapedb.h";
char const g_ShapeDBHeader[] = "cmn\\ShapeDB.h";

namespace
{
    // .rdata 005c999c -- every FDUMP in FUN_004255c0 and FUN_00425b30 names this file.
    char const g_ShapeDBCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\ShapeDB.cpp";

    // DAT_005c865c, the empty string retail passes both to INI_Reader::log_link and as the
    // "%s" context argument of the loader's messages.
    char const g_Empty[] = "";

    // FUN_004256c0 constants.
    float const ZERO = 0.0f;     // DAT_005c7474
    float const ONE = 1.0f;      // DAT_005c75dc
    float const HALF = 0.5f;     // DAT_005c75e0 (and an immediate 0x3f000000)
    float const UV_INSET = 0.01f; // DAT_005c99c8

    // The {name, CRC32} query TextureLib slot +0x30 (Slot12) reads.
    struct TexCRCQuery
    {
        char const* name;  // +0
        unsigned long crc; // +4
    };

    // The `[Data] effect_shapes =` queue, a VC6 vector<CacheString> at DAT_00674f14..20.
    // CacheString is one pointer; FUN_004f7230 overwrites it with the StringAlloc result, so the
    // element is exactly that pointer.
    std::vector<char const*> g_EffectShapeFiles;
}

ShapeDB g_MouseShapeDB;
ShapeDB g_HUDShapeDB;
ShapeDB g_EffectShapeDB;
ShapeDB g_StarSphereShapeDB;
ShapeDB g_UIShapeDB;

// ---------------------------------------------------------------- texture reference

// LAB_004cc950 (the static initializer of the HUD's DAT_00673570): m_AlphaCache = -1, Texture = 0.
TextureRef::TextureRef() : m_Texture(nullptr), m_AlphaCache(-1)
{
}

// FUN_00426f80
TextureRef::TextureRef(TextureRef const& other)
{
    m_Texture = nullptr;
    m_Texture = other.m_Texture;
    if (m_Texture != nullptr)
        DALib::g_TextureLib->CreatePlaybackGroup(m_Texture, nullptr);
    m_AlphaCache = other.m_AlphaCache;
}

// FUN_00426de0 (also inlined as LAB_004cc970 and into the node destructor FUN_00420cb0).
TextureRef::~TextureRef()
{
    if (m_Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(m_Texture);
        m_Texture = nullptr;
    }
}

// -------------------------------------------------------------------- FUN_004255c0

bool TextureRef::Load(char const* name)
{
    if (m_Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(m_Texture);
        m_Texture = nullptr;
    }

    TexCRCQuery query;
    query.name = name;
    query.crc = DACOM_CRC::GetCRC32(name);
    if (DALib::g_TextureLib->FindTextureByCRC(&query, &m_Texture) != GR_OK)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: texture (%s) is not defined", g_ShapeDBCpp, 0x24,
              name);
    }
    return m_Texture != nullptr;
}

// -------------------------------------------------------------------- FUN_00425640

void* TextureRef::GetGPUHandle(int frame) const
{
    if (m_Texture == nullptr)
        return nullptr;

    unsigned long frameInfo[5];
    DALib::g_TextureLib->GetTextureFrame(m_Texture, frame, frameInfo);
    return reinterpret_cast<void*>(frameInfo[0]);
}

// -------------------------------------------------------------------- FUN_00425680

void TextureRef::SetTexture(void* texture)
{
    if (this->m_Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(this->m_Texture);
        this->m_Texture = nullptr;
    }
    this->m_Texture = texture;
    if (texture != nullptr)
        DALib::g_TextureLib->CreatePlaybackGroup(texture, nullptr);
}

// -------------------------------------------------------------------- FUN_004256c0

void TexShape::SetRect(float x, float y, float w, float h, float upperLeftU, float upperLeftV,
                        float lowerRightU, float lowerRightV)
{
    // No check of either the record or the result. Deviation: retail leaves the out block
    // uninitialised; the port zeroes it so a failed call reads 0.
    unsigned long frame[5] = {0, 0, 0, 0, 0};
    DALib::g_TextureLib->GetTextureFrame(m_Texture, 0, frame);

    // The result is not checked.
    unsigned int texW = 0;
    unsigned int texH = 0;
    int levels = 0;
    DALib::g_Pipeline
        ->GetTextureDim(reinterpret_cast<void*>(frame[0]), &texW, &texH, &levels);

    // The sizes are read unsigned.
    float const fTexW = (float)texW;
    float const fTexH = (float)texH;

    // A rect given in 0..1 is normalised, so scale it up to pixels (only when both are <= 1).
    if (x <= ONE && y <= ONE)
    {
        x = fTexW * x;
        y = fTexH * y;
    }

    // A zero extent means "the whole texture"; a fractional one is normalised.
    if (w == ZERO || h == ZERO)
    {
        w = fTexW;
        h = fTexH;
    }
    else if (w <= ONE && h <= ONE)
    {
        w = fTexW * w;
        h = fTexH * h;
    }

    // The UV rect, inset by 0.01 of a pixel on every edge so neighbouring shapes in an atlas
    // never bleed into each other.
    float const right = x + w;
    float const bottom = y + h;
    m_U0 = (x + UV_INSET) / fTexW;
    m_V0 = (y + UV_INSET) / fTexH;
    m_U1 = (right - UV_INSET) / fTexW;
    m_V1 = (bottom - UV_INSET) / fTexH;
    m_PixelW = (int)w;
    m_PixelH = (int)h;

    // A negative corner means "take it from the rect".
    if (upperLeftU < ZERO)
        upperLeftU = x;
    if (upperLeftV < ZERO)
        upperLeftV = y;
    if (lowerRightU < ZERO)
        lowerRightU = right;
    if (lowerRightV < ZERO)
        lowerRightV = bottom;

    // An odd pixel width puts the centre on a half-pixel. Retail applies the correction to U
    // only -- V gets no matching term.
    float const spanU = lowerRightU - upperLeftU;
    float const spanV = lowerRightV - upperLeftV;
    int oddSpan = (int)spanU & (int)0x80000001;
    if (oddSpan < 0)
        oddSpan = ((oddSpan - 1) | (int)0xfffffffe) + 1;
    float const halfPixelU = (oddSpan == 1) ? HALF : ZERO;

    // The divisors fall back to 1 so a degenerate rect cannot divide by zero.
    float const divW = (w == ZERO) ? ONE : w;
    float const divH = (h == ZERO) ? ONE : h;
    float const halfW = divW * HALF;
    float const halfH = divH * HALF;
    float const invHalfW = ONE / halfW;
    float const invHalfH = ONE / halfH;

    float const centerX = x + halfW;
    float const centerY = y + halfH;
    float const midU = upperLeftU + spanU * HALF + halfPixelU;
    float const midV = upperLeftV + spanV * HALF;

    m_ScaleU = invHalfW * spanU * HALF;
    m_ScaleV = invHalfH * spanV * HALF;
    m_OffsetU = (midU - centerX) * invHalfW;
    m_OffsetV = (midV - centerY) * invHalfH;
}

// ------------------------------------------------------------------------ ShapeDB

bool ShapeKeyLess::operator()(FixedString<24> const& a, FixedString<24> const& b) const
{
    return _stricmp(a.data, b.data) < 0;
}

ShapeDB::ShapeDB() : m_LastFound(nullptr)
{
}

unsigned ShapeDB::Count() const
{
    return (unsigned)m_Shapes.size();
}

// -------------------------------------------------------------------- FUN_00426e20

TexShape* ShapeDB::FindOrCreate(FixedString<24> const& key)
{
    // Inserted through FUN_00427250. Deviation: retail's value is a stack local with only the
    // record cleared; the port's is TexShape() -- m_AlphaCache -1, the rest zero.
    ShapeMap::value_type entry(key, TexShape());
    std::pair<ShapeMap::iterator, bool> const result = m_Shapes.insert(entry);
    return &result.first->second;
}

TexShape* ShapeDB::Find(char const* name, char const* sourceFile)
{
    FixedString<24> key;
    key = name;

    ShapeMap::value_type* hit = nullptr;
    if (m_LastFound != nullptr && _stricmp(m_LastFound->first.data, key.data) == 0)
    {
        hit = m_LastFound;
    }
    else
    {
        ShapeMap::iterator const it = m_Shapes.find(key);
        hit = (it == m_Shapes.end()) ? nullptr : &*it;
        m_LastFound = hit;
    }

    if (hit == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ShapeDB: unable to find shape '%s'", sourceFile,
              0xf2, name);
        return nullptr;
    }
    return &hit->second;
}

// -------------------------------------------------------------------- FUN_00425a20

void ShapeDB::Clear()
{
    for (ShapeMap::iterator it = m_Shapes.begin(); it != m_Shapes.end(); ++it)
    {
        if (it->second.m_Texture != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(it->second.m_Texture);
            it->second.m_Texture = nullptr;
        }
    }
    m_Shapes.clear();
    m_LastFound = nullptr;
}

// -------------------------------------------------------------------- FUN_00425b30

int ShapeDB::Load(char const* path, IFileSystem* baseDir)
{
    // A function-local static vector of the texture groups this call loaded (guard
    // DAT_00667a1c, storage DAT_00667a0c..18, freed at exit by LAB_00426e00).
    static std::vector<int> loadedGroups;

    INIReader reader;
    ITextureLibrary2* const library = DALib::g_TextureLib;

    // Generic slot 4 is saved, cleared for the load and restored at the end.
    unsigned long savedSlot4 = 0;
    library->GetGenericSlot(4, &savedSlot4);
    library->SetGenericSlot(4, 0);

    char fullPath[0x104];
    if (baseDir != nullptr)
    {
        char baseDirPath[0x104];
        baseDir->GetFileSysPath(baseDirPath, 0x104);
        _makepath(fullPath, nullptr, baseDirPath, path, nullptr);
    }
    else
    {
        strcpy(fullPath, path);
    }

    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unable to load ShapeDB file '%s'", g_ShapeDBCpp,
              0x1eb, path);
    }
    else
    {
        FixedString<260> currentFile;
        currentFile.length = 0;
        currentFile.data[0] = '\0';
        void* currentTexture = nullptr;
        TexShape* currentShape = nullptr;
        // Set by `file`, `shape_name` and [Shape]; cleared by `name`/`texture_name`, which
        // complain when it is already clear.
        bool expectTexture = true;

        while (reader.ReadHeader())
        {
            currentShape = nullptr; // on every header

            if (reader.IsHeader("Texture"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                    {
                        currentTexture = nullptr;
                        expectTexture = true;
                        currentShape = nullptr;

                        FixedString<260> value; // FUN_004271f0
                        value.length = 0;
                        value.data[0] = '\0';
                        value = reader.GetValueString(0);
                        if (value.length == 0 || _stricmp(currentFile.data, value.data) == 0)
                            continue;

                        currentFile.length = CopyBoundedString(currentFile.data, 0x104, value.data);

                        // A "FileSystem" for the archive, created under DALib::g_Data.
                        IFileSystem* archive = nullptr;
                        FileSystemDesc desc;
                        memset(&desc, 0, sizeof(desc));
                        desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
                        desc.m_ComponentName = "FileSystem";
                        desc.m_Path = currentFile.data;
                        desc.m_Access = GENERIC_READ;
                        desc.m_ShareMode = FILE_SHARE_READ;
                        desc.m_Creation = OPEN_EXISTING;
                        desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
                        desc.m_FindHandle = 0xffffffff;
                        if (DALib::g_Data->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                                        reinterpret_cast<void**>(&archive)) == GR_OK)
                        {
                            // The group is queued whatever the result. Deviation: retail's group
                            // local is uninitialised; the port starts it at -1.
                            int group = -1;
                            library->LoadTextureGroup(archive, &group);
                            loadedGroups.push_back(group);
                        }
                        else
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nfile not found (%s)",
                                  g_ShapeDBCpp, 0x14c, g_Empty, currentFile.data);
                        }
                        if (archive != nullptr)
                        {
                            archive->Release();
                            archive = nullptr;
                        }
                    }
                    else if (reader.IsValue("name") || reader.IsValue("texture_name"))
                    {
                        if (!expectTexture)
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_ERROR,
                                  "%s(%d) : *** ERROR: %s\nshape definition never followed texture",
                                  g_ShapeDBCpp, 0x155, g_Empty);
                        }
                        currentShape = nullptr;
                        expectTexture = false;

                        FixedString<260> name;
                        name.length = 0;
                        name.data[0] = '\0';
                        char const* const value = reader.GetValueString(0);
                        if (value != nullptr)
                            name.length = CopyBoundedString(name.data, 0x104, value);

                        void* texture = nullptr;
                        TexCRCQuery query;
                        query.name = name.data;
                        query.crc = DACOM_CRC::GetCRC32(name.data);
                        if (library->FindTextureByCRC(&query, &texture) != GR_OK)
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: '%s'\n\nmissing texture (%s)",
                                  g_ShapeDBCpp, 0x110, g_Empty, name.data);
                        }
                        else
                        {
                            // The lookup's reference is dropped at once; shapes take their own.
                            library->ReleaseTextureRecord(texture);
                        }
                        currentTexture = texture;
                    }
                    else if (reader.IsValue("shape_name"))
                    {
                        expectTexture = true;
                        if (currentTexture == nullptr)
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_ERROR,
                                  "%s(%d) : *** ERROR: %s\n'shape_name' field must be preceeded by "
                                  "valid 'texture_name' field",
                                  g_ShapeDBCpp, 0x164, g_Empty);
                        }

                        FixedString<260> shapeName;
                        shapeName.length = 0;
                        shapeName.data[0] = '\0';
                        char const* const value = reader.GetValueString(0);
                        if (value != nullptr)
                            shapeName.length = CopyBoundedString(shapeName.data, 0x104, value);

                        FixedString<24> key; // FUN_004205c0
                        key = shapeName.data;
                        TexShape* const shape = FindOrCreate(key);
                        if (shape->m_Texture != nullptr)
                        {
                            currentShape = nullptr;
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                                  g_ShapeDBCpp, 0x16b, g_Empty, shapeName.data);
                        }
                        else
                        {
                            shape->SetTexture(currentTexture);
                            if (shape->m_Texture != nullptr)
                                shape->SetRect(0.f, 0.f, 0.f, 0.f, -1.f, -1.f, -1.f, -1.f);
                            currentShape = shape;
                        }
                    }
                    else if (reader.IsValue("tex_shape"))
                    {
                        currentShape = nullptr;
                        currentTexture = nullptr;
                        if (!expectTexture)
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_ERROR,
                                  "%s(%d) : *** ERROR: %s\nshape definition never followed texture",
                                  g_ShapeDBCpp, 0x175, g_Empty);
                        }

                        char const* const value = reader.GetValueString(0);
                        void* texture = nullptr;
                        TexCRCQuery query;
                        query.name = value;
                        query.crc = DACOM_CRC::GetCRC32(value);
                        if (library->FindTextureByCRC(&query, &texture) != GR_OK)
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: '%s'\n\nmissing texture (%s)",
                                  g_ShapeDBCpp, 0x110, g_Empty, value);
                        }
                        else
                        {
                            library->ReleaseTextureRecord(texture);
                        }
                        if (texture == nullptr)
                            continue;

                        FixedString<24> key;
                        key = value;
                        TexShape* const shape = FindOrCreate(key);
                        if (shape->m_Texture == nullptr)
                        {
                            shape->SetTexture(texture);
                            if (shape->m_Texture != nullptr)
                                shape->SetRect(0.f, 0.f, 0.f, 0.f, -1.f, -1.f, -1.f, -1.f);
                        }
                        else
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                                  g_ShapeDBCpp, 0x17f, g_Empty, value);
                        }
                    }
                    else if (reader.IsValue("dim"))
                    {
                        if (currentTexture == nullptr)
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_ERROR,
                                  "%s(%d) : *** ERROR: %s\n'dim' field must be preceeded by "
                                  "'texture_name' field",
                                  g_ShapeDBCpp, 0x186, g_Empty);
                        }
                        else if (currentShape == nullptr)
                        {
                            reader.LogLink(g_Empty);
                            g_Fdump(FDUMP_ERROR,
                                  "%s(%d) : *** ERROR: %s\n'dim' field must be preceeded by "
                                  "'shape_name' field",
                                  g_ShapeDBCpp, 0x18b, g_Empty);
                        }
                        else
                        {
                            // The last four read 0.0 (DAT_005c8ba8) when empty.
                            float values[8];
                            for (unsigned index = 0; index < 4; ++index)
                                values[index] = reader.GetValueFloat(index);
                            for (unsigned index = 4; index < 8; ++index)
                            {
                                values[index] =
                                    reader.IsValueEmpty(index) ? 0.f : reader.GetValueFloat(index);
                            }
                            currentShape->SetRect(values[0], values[1], values[2], values[3],
                                                  values[4], values[5], values[6], values[7]);
                            currentShape = nullptr;
                        }
                    }
                    else
                    {
                        // The message says [Shape] even inside [Texture].
                        char message[0x200];
                        sprintf(message, "unknown [Shape] parameter %s", reader.GetNamePtr());
                        reader.LogLink(message);
                        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_ShapeDBCpp, 0x1a2, message);
                    }
                }
            }
            else if (reader.IsHeader("Shape"))
            {
                expectTexture = true;
                FixedString<260> shapeName;
                shapeName.length = 0;
                shapeName.data[0] = '\0';
                float x = 0.f;
                float y = 0.f;
                float w = 0.f;
                float h = 0.f;
                float upperLeftU = -1.f;
                float upperLeftV = -1.f;
                float lowerRightU = -1.f;
                float lowerRightV = -1.f;

                while (reader.ReadValue())
                {
                    if (reader.IsValue("name") || reader.IsValue("shape_name"))
                    {
                        char const* const value = reader.GetValueString(0);
                        if (value == nullptr)
                        {
                            shapeName.length = 0;
                            shapeName.data[0] = '\0';
                        }
                        else
                        {
                            shapeName.length = CopyBoundedString(shapeName.data, 0x104, value);
                        }
                    }
                    else if (reader.IsValue("x"))
                    {
                        x = reader.GetValueFloat(0);
                    }
                    else if (reader.IsValue("y"))
                    {
                        y = reader.GetValueFloat(0);
                    }
                    else if (reader.IsValue("w"))
                    {
                        w = reader.GetValueFloat(0);
                    }
                    else if (reader.IsValue("h"))
                    {
                        h = reader.GetValueFloat(0);
                    }
                    else if (reader.IsValue("upper_left"))
                    {
                        upperLeftU = reader.GetValueFloat(0);
                        upperLeftV = reader.GetValueFloat(1);
                    }
                    else if (reader.IsValue("lower_right"))
                    {
                        // Both components + 1.0 (DAT_005c89b8).
                        lowerRightU = reader.GetValueFloat(0) + 1.f;
                        lowerRightV = reader.GetValueFloat(1) + 1.f;
                    }
                    else if (reader.IsValue("dim"))
                    {
                        x = reader.GetValueFloat(0);
                        y = reader.GetValueFloat(1);
                        w = reader.GetValueFloat(2);
                        h = reader.GetValueFloat(3);
                        upperLeftU = reader.GetValueFloat(4);
                        upperLeftV = reader.GetValueFloat(5);
                        lowerRightU = reader.GetValueFloat(6);
                        lowerRightV = reader.GetValueFloat(7);
                    }
                    else
                    {
                        reader.LogLink(g_Empty);
                        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s\nunknown shape parameter",
                              g_ShapeDBCpp, 0x1cf, g_Empty);
                    }
                }

                if (shapeName.data[0] == '\0')
                {
                    reader.LogLink(g_Empty);
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nno shape name was specified",
                          g_ShapeDBCpp, 0x1d4, g_Empty);
                }
                else if (currentTexture == nullptr)
                {
                    reader.LogLink(g_Empty);
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ShapeDBCpp, 0x1da, "bad texture id");
                }
                else
                {
                    // The same find-or-insert as FUN_00426e20, inlined.
                    FixedString<24> key;
                    key = shapeName.data;
                    TexShape* const shape = FindOrCreate(key);
                    if (shape->m_Texture != nullptr)
                    {
                        reader.LogLink(g_Empty);
                        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s\nshape name (%s) already found",
                              g_ShapeDBCpp, 0x1e0, g_Empty, shapeName.data);
                    }
                    else
                    {
                        // A full-texture rect first, then the section's own rect.
                        shape->m_Texture = currentTexture;
                        library->CreatePlaybackGroup(currentTexture, nullptr);
                        if (shape->m_Texture != nullptr)
                            shape->SetRect(0.f, 0.f, 0.f, 0.f, -1.f, -1.f, -1.f, -1.f);
                        shape->SetRect(x, y, w, h, upperLeftU, upperLeftV, lowerRightU,
                                       lowerRightV);
                    }
                }
            }
        }
    }

    // The result is the map size.
    for (std::vector<int>::iterator it = loadedGroups.begin(); it != loadedGroups.end(); ++it)
        library->GarbageCollect(*it);
    loadedGroups.clear();
    library->SetGenericSlot(4, savedSlot4);
    return (int)Count();
}

// ---------------------------------------------------------------- in-place storage

static_assert(sizeof(ShapeDB) <= SHAPE_DB_STORAGE_BYTES,
              "FShapeDB must fit the 0x18 bytes retail's owners reserve for it");

ShapeDB* ShapeDBConstructAt(void* storage)
{
    return new (storage) ShapeDB();
}

void ShapeDBDestructAt(void* storage)
{
    static_cast<ShapeDB*>(storage)->~ShapeDB();
}

ShapeDB* ShapeDBAt(void* storage)
{
    return static_cast<ShapeDB*>(storage);
}

// -------------------------------------------------------------------- FUN_004f7230

void AddEffectShapesFile(char const* path)
{
    g_EffectShapeFiles.push_back(StringAlloc(path, true));
}

// -------------------------------------------------------------------- FUN_004f73b0

void ClearEffectShapesFiles()
{
    // The queued StringAlloc'd paths are not freed, and the capacity stays.
    g_EffectShapeFiles.clear();
}

// -------------------------------------------------------------------- FUN_004f70d0

int WarmUpEffectShapes()
{
    int result = 0;
    for (std::vector<char const*>::iterator it = g_EffectShapeFiles.begin();
         it != g_EffectShapeFiles.end(); ++it)
    {
        result = g_EffectShapeDB.Load(*it, nullptr);
    }

    // The factory pointer is bound even when its allocation failed (null).
    if (DALib::g_FxRuntime != nullptr && g_FLFXMeshFactory == nullptr &&
        FLFXMeshFactoryCreate(&g_FLFXMeshFactory))
    {
        DALib::g_FxRuntime->BindMeshFactory(g_FLFXMeshFactory);
    }
    return result;
}
