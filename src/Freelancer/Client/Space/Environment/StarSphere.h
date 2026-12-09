// CStarSphere, the SunEffect: the glow, corona, lens flare and spines of a star, drawn for a
// star solar.
//
// Layout from the FUN_00510d10 ctor and the LAB_00511020 Load stores. The child at +0x14 is
// 0x30c (FUN_0050d300); the glow descriptors at +0x10 / +0x0c are 0x50 (star_glow /
// star_center). Distinct from TexturePanels (PTR_LAB_005db1b4) and from the skybox "star_sphere"
// perf option.
//
// Retail: freelancer.exe, SunEffect / StarSphere (PTR_FUN_005db658, 7 slots); source path
// embedded: Client\space\StarSphere.h.

#pragma once

#include <cstddef>
#include "Common/ColorRGB.h"

#include "Math/Math3D.h"

struct ICamera;

struct TexShape;
struct CStarSphere;

// Star-glow CacheString-ish record (0x50). Shape name: length@+0, chars@+4 (0x20).
struct StarGlowDesc
{
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    unsigned ShapeLen;      // +0x00  FUN_00417c50 return length
    char ShapeName[0x20];    // +0x04
    float Scale;             // +0x24
    ColorRGB InnerColor;     // +0x28
    ColorRGB OuterColor;     // +0x34
    float Alpha;             // +0x40
    // The original has a dword here (+0x44) that the constructor and the load's initialisation
    // zero; nothing reads it.
    TexShape const* Shape; // +0x48  resolved from ShapeName on first use (LAB_00511690)
    unsigned char ShapeAlpha; // +0x4c the shape's texture has alpha

    // FUN_0050c950 — parse [star_glow] nickname into Desc from IniPath. Returns 0 on ok.
    int LoadFromINI(char const* iniPath, char const* nickname);

    // FUN_00420750. Defined in StarSphere.cpp.
    void InitDefaults(unsigned char ownerTag);

    // FUN_0050cd50 -- the camera-basis oriented glow triangle fan (world vertices).
    void DrawBillboard(Vector const* pos, float scale, Vector const* right, Vector const* up,
                       float alpha);
};

// One corona sample of the lens glow (0x18): a screen offset around the sun, its UV, and the
// visibility alpha the occlusion pass (FUN_0050da20) approaches.
// Retail size 0x18.
struct SunCoronaSlot
{
    float x;                 // +0x00
    float y;                 // +0x04
    float u;                 // +0x08
    float v;                 // +0x0c
    float Alpha;             // +0x10
    unsigned char Touched;  // +0x14 set by the pass that updated Alpha this frame

    // FUN_00512460 -- the alpha approaches (1 - param1) * param4, clamped to [0, 1].
    void ApproachAlpha(float param1, float stepUp, float stepDown, float param4);
    // FUN_0050f230 -- one corona vertex at the slot's offset and UV.
    void EmitVertex(float sx, float sy, float scale, ColorRGB const* rgb, float intensityMul) const;
};

// SunEffect body at StarSphere+0x14 (operator_new 0x30c, FUN_0050d300); the [lens_glow] keys
// of FUN_0050d420.
struct SunEffectBody
{
private:
    SunCoronaSlot m_Slots[13];          // +0x000 the centre (0) and the rim ring (1..12)
    SunCoronaSlot m_InteriorSlots[12];  // +0x138 between the centre and the rim, interior_tween
    int m_EdgeFlags[12];                 // +0x258 diagonal choice per interior quad (LOD >= 3)
    ColorRGB m_InnerColor;               // +0x288 inner_color
    ColorRGB m_InteriorColor;            // +0x294 inner / outer lerp by interior_tween
    ColorRGB m_OuterColor;               // +0x2a0 outer_color
    float m_RadiusScale;                 // +0x2ac radius_scale
    int m_LOD;                           // +0x2b0 0..m_MaxLOD, from the pixel size
    int m_MaxLOD;                        // +0x2b4 max_LOD
    int m_LODReduction;                  // +0x2b8 from the SunEffect perf option (LAB_00510bf0)
    unsigned m_ShapeLen;                 // +0x2bc
    char m_ShapeName[0x20];              // +0x2c0 shape
    TexShape const* m_Shape;            // +0x2e0 resolved on first draw
    unsigned char m_ShapeAlpha;         // +0x2e4
    float m_GlowFadeIn;                  // +0x2e8 glow_fade_in_seconds
    float m_GlowFadeOut;                 // +0x2ec glow_fade_out_seconds
    float m_InteriorTween;               // +0x2f0 interior_tween
    float m_InteriorRayTween;            // +0x2f4 interior_ray_tween
    int m_LODPixelThresholds[5];         // +0x2f8 8, 15, 25, 40, 60

public:
    SunCoronaSlot const& GetSlot(int index) const { return m_Slots[index]; }
    SunCoronaSlot const& GetInteriorSlot(int index) const { return m_InteriorSlots[index]; }
    float GetRadiusScale() const { return m_RadiusScale; }
    int GetLOD() const { return m_LOD; }
    int GetMaxLOD() const { return m_MaxLOD; }
    void SetLODReduction(int lodReduction) { m_LODReduction = lodReduction; }
    float GetGlowFadeIn() const { return m_GlowFadeIn; }
    float GetGlowFadeOut() const { return m_GlowFadeOut; }
    float GetInteriorTween() const { return m_InteriorTween; }

    // ApproachAlpha(1.0f, stepUp, stepDown, 1.0f) on every rim slot, then every interior slot.
    void ApproachSlotAlphas(float stepUp, float stepDown);
    // Every rim and interior slot's alpha fades toward 0 with the two steps.
    void FadeSlotsToZero(double stepUp, double stepDown);

    // FUN_0050d420 — parse [lens_glow] into m_SunBody. Returns 0 on ok.
    int LensGlowLoadFromINI(char const* iniPath, char const* nickname);

    // FUN_0050d930 — bake corona ring positions/UVs after lens_glow load.
    int BakeCorona();

    // FUN_0050d300
    SunEffectBody* Init();

    // FUN_0050f2a0 -- the weighted corona alpha; the Draw stores 1 - it at m_CoronaOcclusion.
    float ComputeCoronaFactor();
    // FUN_0050da20 -- per-frame occlusion of the corona samples.
    void UpdateOcclusion(ICamera* cam, CStarSphere* sphere, float dt);
    // FUN_0050e6f0 -- the corona / glow in Win3D.
    void DrawCorona(CStarSphere* sphere, float intensityMul);
};

// One element of the spines vector (stride 0x2c; FUN_005126f0 is its insert). FUN_0050fba0
// reads the nine values of a "spine" line into +0x08..+0x28 and then sets the direction from
// the element's index; the draw FUN_00510160 reads them in this order.
struct StarSpine
{
    float Cos;               // +0x00 direction, cos(index * 2pi / count)
    float Sin;               // +0x04 direction, sin(...)
    float Length;            // +0x08 times radius_scale at load
    float Width;             // +0x0c times radius_scale at load
    ColorRGB InnerColor;     // +0x10 the colour at the base
    ColorRGB OuterColor;     // +0x1c the colour at the tip
    float Alpha;             // +0x28
};
static_assert(offsetof(StarSpine, Length) == 0x08, "spine length +0x08");
static_assert(offsetof(StarSpine, InnerColor) == 0x10, "spine inner colour +0x10");
static_assert(offsetof(StarSpine, OuterColor) == 0x1c, "spine outer colour +0x1c");
static_assert(offsetof(StarSpine, Alpha) == 0x28, "spine alpha +0x28");
static_assert(sizeof(StarSpine) == 0x2c, "spine element 0x2c");

// Lens-flare / spines child shell (0x40). Load parsers FUN_0050f3a0 / 0050fba0 fill
// the element ranges; draw (FUN_0050f850 / 00510160) walks [Begin, End). The lens flare keeps
// a vector of float[6] bead pointers {along, size, r, g, b, alpha}, the spines a vector of
// StarSpine records.
struct StarFXChild40
{
private:
    unsigned char m_AllocatorByte; // +0x00
    union                        // +0x04 vector begin
    {
        float** m_BeadBegin;       // lens flare: float[6] bead pointers
        StarSpine* m_SpineBegin;   // spines
    };
    union                        // +0x08 vector end
    {
        float** m_BeadEnd;
        StarSpine* m_SpineEnd;
    };
    union                        // +0x0c vector capacity end
    {
        float** m_BeadCapacity;
        StarSpine* m_SpineCapacity;
    };
    unsigned m_ShapeLen;           // +0x10
    char m_ShapeName[0x20];        // +0x14 shape
    TexShape const* m_Shape;      // +0x34 resolved on first draw
    float m_MinRadius;             // +0x38 min_radius (the pixel scale's floor)
    float m_MaxRadius;             // +0x3c max_radius (its ceiling)

public:
    // FUN_0050f3a0 — parse [lens_flare] into child at StarSphere+0x18. Returns 0 on ok.
    int LensFlareLoadFromINI(char const* iniPath, char const* nickname);

    // FUN_0050fba0 — parse [spines] into child at StarSphere+0x1c. Returns 0 on ok.
    int SpinesLoadFromINI(char const* iniPath, char const* nickname);

    // FUN_0050f340. Defined in StarSphere.cpp.
    void LensFlareFree();

    // FUN_0050fb50. Defined in StarSphere.cpp.
    void SpinesFree();

    // FUN_0050f850 -- the lens-flare quads (this = the lens-flare child).
    void LensFlareDraw(ICamera* cam, CStarSphere* sphere, float intensityMul);

    // FUN_00510160 -- the spine strips (this = the spines child; the camera is never read).
    void SpinesDraw(void* cam, CStarSphere* sphere, float intensityMul);

    StarSpine* GetSpineBegin() const { return m_SpineBegin; }
    StarSpine* GetSpineEnd() const { return m_SpineEnd; }

    // The lens-flare / spines 0x40 shell, inlined twice in the StarSphere ctor. The allocator
    // byte +0x00 is a stack byte in retail; +0x10 and the name byte +0x14 are written twice. The
    // rest of the inline name (+0x15..+0x33) is not written.
    static StarFXChild40* Create(float minRadius, float maxRadius);

private:
    // FUN_00537260 -- push a float[6] bead into the [+4, +8) pointer vector.
    void PushBead(float const values[6]);
    // FUN_005126f0 -- append one StarSpine record.
    void PushSpine(float const elem[11]);
};


struct IObjInspect;
struct CSpaceCamera;
struct CStarSphere;

// StarEffects::Star — seven thiscall virtual methods.
struct CStarSphere
{
    explicit CStarSphere(IObjInspect* inOwner); // FUN_00510d10
    virtual ~CStarSphere();                     // +0x00 FUN_00510ef0 / FUN_00510f10
    virtual int Load(char const* iniPath, char const* nickname); // +0x04
    virtual void UpdateIntensity(float dt);                     // +0x08
    virtual void DrawSimple(CSpaceCamera* camera);                      // +0x0c
    virtual void Draw(CSpaceCamera* camera, float dt);                   // +0x10
    virtual void DrawFlare(CSpaceCamera* camera, float dt);              // +0x14
    virtual void DrawBillboard(CSpaceCamera* camera, float a, float b);   // +0x18

private:
    // Member offsets in the comments are the original's (size 0x8c); the port leaves out the unused members noted below.
    IObjInspect* m_Owner;              // +0x04 borrowed solar IObjRW primary base
    float m_Radius;                    // +0x08  default 1000
    StarGlowDesc* m_StarCenter;       // +0x0c
    StarGlowDesc* m_StarGlow;         // +0x10
    SunEffectBody* m_SunBody;         // +0x14  lens_glow target
    StarFXChild40* m_LensFlare;       // +0x18
    StarFXChild40* m_Spines;          // +0x1c
    float m_IntensityFadeIn;           // +0x20  default 1
    float m_IntensityFadeOut;          // +0x24  default 1
    float m_ZoneOcclusionFadeIn;       // +0x28  default 2
    float m_ZoneOcclusionFadeOut;      // +0x2c  default 2
    // The original has a float here (+0x30) that the constructor sets to pi; nothing reads it.
    float m_ZoneOcclusion;             // +0x34  approaches FUN_00511b90
    float m_CoronaOcclusion;           // +0x38  1 − FUN_0050f2a0(m_SunBody), the hidden corona share
    // The original has 0x24 bytes here (+0x3c..+0x5f) that nothing writes or reads.
    float m_Dt;                       // +0x60  UpdateIntensity stores Dt
    float m_Intensity;                 // +0x64  default 1
    Vector m_WorldPos;               // +0x68 .. +0x70  owner position in VIEW space (Draw)
    // The original has a dword here (+0x74) that nothing writes or reads.
    float m_ScreenDepth;               // +0x78  Project OutZ
    float m_ScreenX;                   // +0x7c  Project OutX
    float m_ScreenY;                   // +0x80  Project OutY
    float m_ScreenZFlat;               // +0x84  forced 0 for 2D corona
    float m_PixelScale;                // +0x88  znear·xscale / depth

public:
    IObjInspect* GetOwner() const { return m_Owner; }
    SunEffectBody* GetSunBody() const { return m_SunBody; }
    void SetZoneOcclusion(float zoneOcclusion) { m_ZoneOcclusion = zoneOcclusion; }
    float GetIntensity() const { return m_Intensity; }
    float GetScreenX() const { return m_ScreenX; }
    float GetScreenY() const { return m_ScreenY; }
    float GetScreenZFlat() const { return m_ScreenZFlat; }
    float GetPixelScale() const { return m_PixelScale; }

    Vector* GetOwnerPosition(Vector* out) const;

    // FUN_00512620 -- max(glow scale, centre scale or 0) * Radius; the glow is read with no test.
    // Caller: the Solar radius slot FUN_00548110.
    float MaxGlowScale() const;

private:
    // FUN_00511b90 -- the zone occlusion factor Draw approaches, 0 or 1.
    float ZoneOcclusionFactor(void* cam);
};

// DAT_0067509c — SunEffect perf quality (LAB_00510bf0). Draw/DrawFlare gate on > 0.
extern float g_SunEffectQuality;

// FUN_00510f90 — solar\\StarArch.ini path + Pipeline block + shapes load.
void LoadSolarStarArchINI();
// FUN_00511010 — clear the StarArch ShapeDB (DAT_006750a0); called by the space teardown
// FUN_0054aec0 (SpaceApp::Destroy).
void ClearSolarStarArchShapes();


// The live star list, a std::list<CStarSphere*> at DAT_0067517c: allocator byte, head (the
// sentinel, DAT_00675180), size (DAT_00675184). Its static initializer FUN_0050c580 allocates the
// self-linked sentinel and registers LAB_0050c5c0, which frees every node and the sentinel.
// Retail size 0xc.
struct StarSphereListNode
{
    StarSphereListNode* Next; // +0x00
    StarSphereListNode* Prev; // +0x04
    CStarSphere* Sphere;       // +0x08
};
struct StarSphereList
{
    unsigned char AllocatorByte;   // +0x00 DAT_0067517c
    StarSphereListNode* Sentinel; // +0x04 DAT_00675180
    int Count;                     // +0x08 DAT_00675184
};

// FUN_0050c620 -- &DAT_0067517c. Walked by the cockpit env-fx passes (FUN_0051c970 / 0051c9e0)
// and the field draw (SceneObjDraw.cpp), and by the SunEffect perf apply LAB_00510bf0.
StarSphereList* GetStarSphereList();
// FUN_0050c630 -- new CStarSphere (0x8c, FUN_00510d10 with Owner), appended to the list;
// returns the list's last element. Caller: the solar ini reader FUN_005485c0 ("star").
CStarSphere* StarSphereCreateListed(IObjInspect* owner);
// FUN_0050c6e0 -- slot 0 (deleting destructor, flag 1) on every non-null element, then every
// node erased. Caller: StarSys leave FUN_00554ab0.
void StarSphereDestroyAll();
// FUN_005125f0 -- the owner's (+4) IObjInspect slot 0 get_position copied into *Out; returns
// Out. No tests. Callers: the Ship draw LAB_00546050 and the Solar radius slot FUN_00548110.
class Vector;
