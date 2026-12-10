// The texture-shape library: named sub-rectangles of a texture (the UV rect plus a centred
// scale and offset) that the FX and UI code multiplies into its quads.
//
// Retail: freelancer.exe, Client\cmn\ShapeDB.cpp and Client\cmn\ShapeDB.h.

#pragma once

// Shapes are kept in ShapeDB objects -- a std::map<FixedString<24>, shape> compared with
// _stricmp, plus a last-found cache -- and there are several of them, each filled by
// ShapeDB::Load from its own INI:
//
//   g_MouseShapeDB         mouse.ini
//   g_HUDShapeDB           [HUD] shapes =
//   g_EffectShapeDB        every [Data] effect_shapes =
//   g_StarSphereShapeDB    solar\StarArch.ini
//   g_UIShapeDB            Interface\UI\UITextures.ini
//   (held elsewhere)       the system's [TexturePanels], Interface\ButtonTextures.ini
//   per object             nebula, TexturePanels, asteroid field, nav map
//
// The INI understands two section types:
//
//   [Texture]                       [Shape]
//   file        = fx\efx.txm        name       = <shape>
//   name        = <texture>         shape_name = <shape>
//   texture_name= <texture>         x / y / w / h = <float>
//   shape_name  = <shape>           upper_left  = u, v
//   tex_shape   = <texture+shape>   lower_right = u, v   (each +1)
//   dim         = x,y,w,h[,ul,lr]   dim = x,y,w,h,ulu,ulv,lru,lrv

#include "Common/FixedString.h"

#include <map>
#include <stddef.h>

class INIReader;
struct IFileSystem;

// A texture reference: the ITextureLibrary2 record FindTextureByCRC hands out plus an
// alpha-probe cache. The copy constructor takes a reference; there is no assignment.
struct TextureRef
{
    void* Texture; // ITextureLibrary2 texture record (FindTextureByCRC's out value)
    int AlphaCache;   // alpha-probe cache (-1 = unprobed; 0/1 = has-alpha)

    TextureRef();
    TextureRef(TextureRef const& other);
    ~TextureRef();
    TextureRef& operator=(TextureRef const& other) = delete;

    // Release the current record, then look name up through FindTextureByCRC with its CRC32;
    // FDUMP an error when it is not defined. Returns whether a record is now held.
    bool Load(char const* name);

    // Swap the record a reference holds: release the old one, store the new one and
    // take a reference on it (CreatePlaybackGroup).
    void SetTexture(void* texture);

    // DALib::g_TextureLib->GetTextureFrame(Texture, frame, out5); returns out5[0], the GPU
    // handle, or null when no record is held.
    void* GetGPUHandle(int frame = 0) const;
};

// The shape record: the texture reference, then what SetRect stores. Its copy is TextureRef's
// copy plus a member-wise copy of the rest.
struct TexShape : TextureRef
{
    float u0;
    float v0;
    float u1;
    float v1;
    int PixelW;    // (int)w
    int PixelH;    // (int)h
    float ScaleU;
    float ScaleV;
    float OffsetU;
    float OffsetV;

    // Recompute the UV rect and the centred scale/offset from a pixel (or
    // normalised) rect plus an optional explicit upper-left / lower-right pair. Negative
    // upper-left / lower-right components mean "derive from the rect".
    void SetRect(float x, float y, float w, float h, float upperLeftU, float upperLeftV,
                 float lowerRightU, float lowerRightV);
};

// The three spellings of the header path the inlined ShapeDB::Find FDUMPs with.
extern char const g_ShapeDBHeaderFull[];
extern char const g_ShapeDBHeaderLower[];
extern char const g_ShapeDBHeader[];

// The map comparator: _stricmp on the key text.
struct ShapeKeyLess
{
    bool operator()(FixedString<24> const& a, FixedString<24> const& b) const;
};

class ShapeDB
{
public:
    typedef std::map<FixedString<24>, TexShape, ShapeKeyLess> ShapeMap;

    ShapeDB();
    ShapeDB(ShapeDB const& other) = delete;
    ShapeDB& operator=(ShapeDB const& other) = delete;

    // Loads one shapes INI (resolved against baseDir when it is given) and returns the number
    // of shapes the DB now holds.
    int Load(char const* path, IFileSystem* baseDir);

    // Release every shape's record, empty the map, reset the last-found cache.
    void Clear();

    // The shape under key, inserted with a null record when it is missing. Does not touch the
    // last-found cache.
    TexShape* FindOrCreate(FixedString<24> const& key);

    // The ShapeDB.h:0xf2 find every caller inlines in the original: the FixedString<24> key, the
    // last-found cache test, else a map lookup that stores the cache; a miss FDUMPs a warning
    // with sourceFile and returns null.
    TexShape* Find(char const* name, char const* sourceFile = g_ShapeDBHeader);

    // The number of shapes in the map.
    unsigned Count() const;

private:
    struct LoadState;

    // The two section readers of Load: the values of one [Texture] or [Shape] section, read up
    // to the next header.
    void ReadTextureSection(INIReader& reader, LoadState& state);
    void ReadShapeSection(INIReader& reader, LoadState& state);

    ShapeMap m_Shapes;
    // The original keeps an iterator whose end() means "no cache"; null plays end() here.
    ShapeMap::value_type* m_LastFound;
};

// The asteroid field (CliAsteroid), whose layout is still a raw byte image with an explicit
// Destruct, keeps the DB in the 0x18 bytes the original gives it and constructs / destroys it in
// place, where the original's own constructor and destructor do.
int const SHAPE_DB_STORAGE_BYTES = 0x18;
ShapeDB* ShapeDBConstructAt(void* storage);
void ShapeDBDestructAt(void* storage);
ShapeDB* ShapeDBAt(void* storage);

// The global ShapeDB instances (see the table at the top).
extern ShapeDB g_MouseShapeDB;
extern ShapeDB g_HUDShapeDB;
extern ShapeDB g_EffectShapeDB;
extern ShapeDB g_StarSphereShapeDB;
extern ShapeDB g_UIShapeDB;

// Queue a `[Data] effect_shapes =` path (Common StringAlloc'd) for the drain.
void AddEffectShapesFile(char const* path);
// Empty that queue (WinMain teardown), strings not freed.
void ClearEffectShapesFiles();
// Load every queued file into g_EffectShapeDB, then create the FLFX mesh factory
// (g_FLFXMeshFactory, FLFXMesh.h) and hand it to IFxRuntime::BindMeshFactory. Returns the last
// Load result.
int WarmUpEffectShapes();
