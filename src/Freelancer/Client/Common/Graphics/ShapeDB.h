// The texture-shape library: named sub-rectangles of a texture (the UV rect plus a centred
// scale and offset) that the FX and UI code multiplies into its quads.
//
// Retail: freelancer.exe, Client\cmn\ShapeDB.cpp and Client\cmn\ShapeDB.h.

#pragma once

// Retail keeps shapes in ShapeDB objects -- a std::map<TString<24>, shape> compared with
// _stricmp, plus a last-found cache -- and there are several of them, each filled by
// FUN_00425b30 from its own INI:
//
//   DAT_00616728  mouse.ini                        (FUN_0041e5c0; cleared 0041e727)
//   DAT_00673520  [HUD] shapes =                   (FUN_004c73d0; cleared by FUN_004c77a0)
//   DAT_00674f24  every [Data] effect_shapes =     (FUN_004f70d0; cleared by FUN_004f7140)
//   DAT_006750a0  solar\StarArch.ini               (FUN_00510f90; cleared 00511010)
//   DAT_006798ac  the system's [TexturePanels]     (00553e49; cleared 00554c63)
//   DAT_00679a2c  Interface\ButtonTextures.ini     (00559df6; cleared 00559d9c)
//   DAT_0067d9c8  Interface\UI\UITextures.ini      (FUN_00595420; cleared by LAB_00595400)
//   nebula +0x04, TexturePanels +0x04, asteroid field +0xe0, nav map +0x880 (per object)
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

// Retail's texture reference, 8 bytes: the ITextureLibrary2 record Slot12 hands out plus the
// alpha-probe cache FUN_00552420 fills. Default constructor: the static initializer
// LAB_004cc950; destructor FUN_00426de0 / LAB_004cc970; copy constructor FUN_00426f80 (takes a
// reference). Retail declares no assignment.
struct TextureRef
{
    void* m_Texture; // +0x00 ITextureLibrary2 texture record* (Slot12 OutTex)
    int m_AlphaCache;   // +0x04 FUN_00552420 cache (-1 = unprobed; 0/1 = has-alpha)

    TextureRef();
    TextureRef(TextureRef const& other);
    ~TextureRef();
    TextureRef& operator=(TextureRef const& other) = delete;

    // FUN_004255c0 -- release the current record, then look Name up through Slot12 with its CRC32;
    // FDUMP an error when it is not defined. Returns whether a record is now held.
    bool Load(char const* name);

    // FUN_00425680 -- swap the record a reference holds: release the old one, store the new one and
    // take a reference on it (slot +0x34).
    void SetTexture(void* texture);

    // FUN_00425640 -- TextureLib Slot22(Ref->Texture, Frame, out5); returns out5[0], the GPU
    // handle, or null when no record is held.
    void* GetGPUHandle(int frame = 0) const;
};

// The shape record, 0x30 bytes: the texture reference at +0, then what FUN_004256c0 stores. Its
// copy is TextureRef's copy plus a member-wise copy of the rest.
struct TexShape : TextureRef
{
    float m_U0;      // +0x08
    float m_V0;      // +0x0c
    float m_U1;      // +0x10
    float m_V1;      // +0x14
    int m_PixelW;    // +0x18 ftol(w)
    int m_PixelH;    // +0x1c ftol(h)
    float m_ScaleU;  // +0x20
    float m_ScaleV;  // +0x24
    float m_OffsetU; // +0x28
    float m_OffsetV; // +0x2c

    // FUN_004256c0 -- recompute the UV rect and the centred scale/offset from a pixel (or
    // normalised) rect plus an optional explicit upper-left / lower-right pair. Negative
    // upper-left / lower-right components mean "derive from the rect".
    void SetRect(float x, float y, float w, float h, float upperLeftU, float upperLeftV,
                 float lowerRightU, float lowerRightV);
};

static_assert(sizeof(TextureRef) == 0x08, "retail texture reference is 8 bytes");
static_assert(offsetof(TexShape, m_U0) == 0x08, "shape U0 at +0x08");
static_assert(offsetof(TexShape, m_PixelW) == 0x18, "shape pixel width at +0x18");
static_assert(offsetof(TexShape, m_ScaleU) == 0x20, "shape scale at +0x20");
static_assert(sizeof(TexShape) == 0x30, "retail shape record is 0x30 bytes");

// The three spellings of the header path the inlined ShapeDB::Find FDUMPs with.
extern char const g_ShapeDBHeaderFull[];  // s_E:\FL\...\cmn\ShapeDB.h (005c95c8)
extern char const g_ShapeDBHeaderLower[]; // s_cmn\shapedb.h (005d3c00)
extern char const g_ShapeDBHeader[];      // s_cmn\ShapeDB.h (005da4a0)

// The map comparator: retail's lower_bound (FUN_004206c0) and key test (FUN_00420690) both call
// MSVCRT _stricmp on the key text.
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

    // FUN_00425b30 -- __thiscall, RET 8. Loads one shapes INI (resolved against BaseDir when it
    // is given) and returns the number of shapes the DB now holds.
    int Load(char const* path, IFileSystem* baseDir);

    // FUN_00425a20 -- release every shape's record, empty the map, reset the last-found cache.
    void Clear();

    // FUN_00426e20 -- the shape under Key, inserted with a null record when it is missing.
    // Does not touch the last-found cache.
    TexShape* FindOrCreate(FixedString<24> const& key);

    // The ShapeDB.h:0xf2 find every caller inlines: TString<24> key (FUN_004205c0), cache test
    // (FUN_00420690), else lower_bound (FUN_004206c0) and store the cache; a miss FDUMPs a
    // warning with SourceFile and returns null.
    TexShape* Find(char const* name, char const* sourceFile = g_ShapeDBHeader);

    // Retail reads `[this + 0x10]`, the map size.
    unsigned Count() const;

private:
    struct LoadState;

    // The two section readers of Load: the values of one [Texture] or [Shape] section, read up
    // to the next header.
    void ReadTextureSection(INIReader& reader, LoadState& state);
    void ReadShapeSection(INIReader& reader, LoadState& state);

    ShapeMap m_Shapes;
    // Retail +0x14, an iterator whose end() means "no cache"; null plays end() here.
    ShapeMap::value_type* m_LastFound;
};

// Owners whose layout is still a raw byte image keep the DB in the bytes retail gives it
// (nebula +0x04, TexturePanels +0x04, asteroid field +0xe0; retail's ShapeDB is 0x18 bytes) and
// construct / destroy it in place, where retail's own constructor and destructor do.
int const SHAPE_DB_STORAGE_BYTES = 0x18;
ShapeDB* ShapeDBConstructAt(void* storage);
void ShapeDBDestructAt(void* storage);
ShapeDB* ShapeDBAt(void* storage);

// The global ShapeDB instances (see the table at the top).
extern ShapeDB g_MouseShapeDB;      // DAT_00616728
extern ShapeDB g_HUDShapeDB;        // DAT_00673520
extern ShapeDB g_EffectShapeDB;     // DAT_00674f24
extern ShapeDB g_StarSphereShapeDB; // DAT_006750a0
extern ShapeDB g_UIShapeDB;         // DAT_0067d9c8

// FUN_004f7230 -- queue a `[Data] effect_shapes =` path (Common StringAlloc'd) for the drain.
void AddEffectShapesFile(char const* path);
// FUN_004f73b0 -- empty that queue (WinMain teardown), strings not freed.
void ClearEffectShapesFiles();
// FUN_004f70d0 -- load every queued file into g_EffectShapeDB, then create the FLFxMeshFactory
// (FLFXMesh.h, DAT_00674cdc) and hand it to IFxRuntime::BindMeshFactory. Returns the last
// Load result.
int WarmUpEffectShapes();
