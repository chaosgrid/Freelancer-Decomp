// CEngineLight, the client light object: a D3DLIGHT8 wrapped with a position, an orientation,
// and curves for attenuation and colour, handed to the render pipeline.
//
// Declares the light type, its setters and samplers, the game light that owns a script-driven
// animation, and the registered light list. The code is in engine_light.cpp.
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#pragma once

#include "math3d.h"
#include "color_rgb.h"

// Retail allocates it with `operator new(200)` in FUN_00556fd0 and drives it through
// FUN_00410ca0 (ctor), FUN_00411120 (set the D3DLIGHT8), FUN_00410ef0 (set position),
// FUN_00410f60 (set orientation) and FUN_00410dd0 (hand it to the render pipeline). The
// vtable is PTR_FUN_005c89d4.
//
// The whole object is 0xC8 bytes and its D3DLIGHT8 sits at +0x0C, because both pipeline calls
// — AddLight (slot 73, +0x124) and UpdateLight (slot 75, +0x12C) — are handed `this + 0x0C`
// directly. CEngineLight below keeps those offsets.

// The three curve fields below are GraphLibrary curves (graph_library.h): [LightSource]'s
// ambient_curve / atten_curve / color_curve name them, GraphLibraryFind (FUN_00419760)
// AddRefs the one it returns, and the light Releases (slot 9) the old one before overwriting.
#include "Common/Graphics/graph_library.h"
#include "common_metalist.h"

struct ICamera;
struct ThornLightProps;
class Csys;

// The light types: 1..3 are the D3DLIGHTTYPE values (D3DLight8::Type as well); the names are
// the [LightSource] type strings EngineLightParseType (FUN_00411cd0) maps.
enum EngineLightType : int
{
    LIGHT_AMBIENT = -2,      // "AMBIENT"
    LIGHT_NONE = -1,         // an unknown type
    LIGHT_POINT = 1,         // "POINT"
    LIGHT_SPOT = 2,          // "CONE"
    LIGHT_DIRECTIONAL = 3,   // "DIRECTIONAL"
};

// D3DLIGHT8 as the exe lays it out: 0x68 bytes at light +0x0C.
struct D3DLight8
{
    unsigned long type;   // +0x00 (light +0x0C) 1 point, 2 spot, 3 directional
    float diffuse[4];     // +0x04
    float specular[4];    // +0x14
    float ambient[4];     // +0x24
    Vector position;      // +0x34 (light +0x40)
    Vector direction;   // +0x40 (light +0x4C)
    float range;          // +0x4C (light +0x58)
    float falloff;        // +0x50 (light +0x5C)
    float attenuation0;   // +0x54 (light +0x60)
    float attenuation1;   // +0x58 (light +0x64)
    float attenuation2;   // +0x5C (light +0x68)
    float theta;          // +0x60 (light +0x6C)
    float phi;            // +0x64 (light +0x70)
};

// Flag bits of CEngineLight::Flags (+0xB4).
enum EngineLightFlags
{
    LIGHT_FLAG_DYNAMIC = 0x01,    // CEngineLight::SetType's bDynamic; the nearby-light collect skips it
                                 // unless asked for dynamic lights
    LIGHT_FLAG_HAS_CURVE = 0x02,   // an ambient / zone / colour curve is set
    LIGHT_FLAG_REGISTERED = 0x04, // the D3DLIGHT8 is registered with the pipeline
    LIGHT_FLAG_ENABLED = 0x08,    // lit
    LIGHT_FLAG_LINKED = 0x10,     // linked into the global light list (DAT_006164e0)
    LIGHT_FLAG_HAS_D3D = 0x20      // the D3DLIGHT8 is filled in
};

struct CEngineLight
{
    explicit CEngineLight(int lightType = LIGHT_NONE);
    virtual ~CEngineLight();
    virtual bool Enable();
    virtual void Disable();

    unsigned m_RegListNext;     // +0x04 intrusive light-list Next (retail DAT_006164e0 = list head)
    unsigned m_RegListPrev;     // +0x08 intrusive light-list Prev (DAT_006164e4 = tail,
                           // DAT_006164e8 = count). Linked (Flags bit 4) by CEngineLight::ApplyNearby
                           // (FUN_004104e0), unlinked by the dtor / Unregister / ClearList.
    D3DLight8 m_D3d;       // +0x0C
    Matrix m_Orient;        // +0x74 3x3, identity from the ctor
    Vector m_Position;      // +0x98
    ColorRGB m_Color;       // +0xA4 mirror of m_D3d.Diffuse rgb, 1.0 from the ctor
    int m_Type;             // +0xB0 1/2/3 kept, -2 kept, anything else becomes -1
    unsigned char m_Flags;  // +0xB4 bit 0 = dynamic light (CEngineLight::SetType; the nearby-light
                           // collect FUN_00537f40 passes it over unless asked for dynamic lights),
                           // bit 1 = has a curve, bit 2 = registered, bit 3 = enabled,
                           // bit 4 = linked into the global light list, bit 5 = has a D3DLIGHT8
    unsigned char m_PadB5[3];
    IGraph* m_AmbientCurve; // +0xB8 "ambient_curve" (FUN_00411690); an ambient light
                           // (Type -2) scales its colour by it over [0, Range]
    IGraph* m_ZoneCurve;    // +0xBC "atten_curve" (FUN_00411d90): scales the colour over [0, Range]
    IGraph* m_ColorCurve;   // +0xC0 "color_curve" (FUN_00411e90): tints the colour over time
    float m_ColorCurvePeriod; // +0xC4 FUN_00411e90's second argument: the Max of the wrapping
                           // range m_ColorCurve is evaluated with (FUN_00410850)

    // FUN_00411120 — copy a D3DLIGHT8 in. Position and Direction are deliberately not copied:
    // retail skips src[0x0D..0x12], because FUN_00410ef0 / FUN_00410f60 own those.
    void SetLight(D3DLight8 const* source);

    // FUN_00410ef0 — world position. Also writes the D3DLIGHT8 Position with a negated Z for
    // every type but directional.
    void SetPosition(Vector const* pos3);

    // FUN_00410f60 — 3x3 orientation.
    void SetOrientation(float const* orient9);

    // FUN_00410fe0 — combined "set orientation + position" from one {Orient[9], Pos[3]}
    // block, in that order (position first, then orientation) with the pipeline pushed after
    // each half, exactly like calling SetPosition then SetOrientation back to back.
    void SetTransform(float const* orient9, Vector const* pos3);

    // FUN_00410ec0 — the PushLightUpdate tail every setter below already runs inline; retail also
    // calls it out of line (e.g. from the [LightSource] reader FUN_00411690).
    void PushUpdate();

    // FUN_004110c0 — set Flags bit 0 to bDynamic and the light type via the same switch as
    // EngineLightInit/CEngineLight::SetLight (StoreType, always touching m_D3d.Type). Retail callers pass
    // 1 for the lights of effects, explosions, equipment and projectile flashes, 0 for the
    // [LightSource] type key and the scene / HUD / nebula / tunnel lights.
    void SetType(int lightType, bool dynamic);

    // FUN_004112f0 — raw m_D3d.Range write, no attenuation recompute and no pipeline push (unlike
    // CEngineLight::SetRadius below). Retail callers: the nebula directional light (nebula.cpp)
    // and the gate tunnel light (gate_tunnel.cpp), both with 500000.
    void SetRangeRaw(float range);

    // FUN_00411300 — "SetRadius": Range=Radius, attenuation0=1, attenuation1=0,
    // attenuation2=16/Radius^2, then pushes the update.
    void SetRadius(float radius);

    // FUN_00411470 — set the light from a direction vector instead of a full orientation matrix:
    // derives m_D3d.Direction (non-point lights) and back-fills Orient's look column (Orient[2],
    // Orient[5], Orient[8]) from it, then pushes the update.
    void SetDirection(Vector const* dir3);

    // FUN_004114f0 and FUN_004115b0 — byte-triplet colour setters. Retail's two functions have
    // byte-identical bodies (Color + m_D3d.Diffuse.rgb from RGB/255, Diffuse.a=1, then push); kept as
    // two entry points since they're genuinely separate retail symbols/call sites.
    void SetColorBytes(unsigned char const rgb[3]);
    void SetColorBytesAlt(unsigned char const rgb[3]);

    // FUN_00411670 — "SetConeAngleDegrees": Falloff=1, Phi=degrees in radians, Theta=Phi/2. Notably
    // does NOT push the update (retail has no pipeline call here, unlike every other setter).
    void SetConeAngle(float degreesFullAngle);

    // FUN_00411d90 — "atten_curve": an ambient light (Type -2) takes the graph as m_AmbientCurve,
    // any other light as m_ZoneCurve (FDUMP "Invalid dynamic light type" unless the type is 1..3).
    // Releases the previous curve first; MessageBox "Error: unknown graph name" when the graph is
    // missing.
    void SetAttenCurve(char const* graphName);

    // FUN_00411e90 — "color_curve": m_ColorCurve = the graph, m_ColorCurvePeriod = Period.
    void SetColorCurve(char const* graphName, float period);

    // FUN_00411690 — one [LightSource] key: pos, range, color, type, attenuation, direction,
    // ambient_curve, atten_curve, color_curve. Returns false for any other key.
    bool ReadValue(char const* name, char const* value);

    // FUN_00410a40 — light range/distance test ("does this light reach that point"). A
    // directional light (Type 3) without flag bit 0x2 always affects every point; everything
    // else is a plain squared-distance check against m_D3d.Range padded by ExtraRadius. Requires
    // the enabled bit (Flags & 8); returns false otherwise.
    bool AffectsPoint(float const* point3, float extraRadius) const;

    // FUN_00410850 (__thiscall, RET 8) — effective RGB colour: starts from Color, then optionally
    // modulates it through two GraphLibrary curves: m_ColorCurve (+0xC0, slot 7, at the client
    // elapsed time over the wrapping range [0, m_ColorCurvePeriod], packed 0x00RRGGBB) and m_ZoneCurve
    // (+0xBC, slot 6, at Dist over the clamped range [0, m_D3d.Range], a scalar that dims all three
    // channels). Dist is passed by value -- both retail callers push the distance FUN_00411370
    // wrote. Returns true if either modifier applied.
    bool GetEffectiveColor(float dist, float* outColor3);

    // FUN_00411370 — unit direction toward Point (point/spot with flag bit1), else −Orient col2.
    // Optional OutDist receives |Point − Position| when Point != null.
    Vector* ComputeDirection(Vector* outDir3, float const* point, float* outDist);

    // FUN_00410960 (__thiscall, RET 0x10) -- sample the light at Point. False, with nothing written,
    // when the light is not enabled (Flags bit 3). Otherwise OutDir3 = the FUN_00411370 direction,
    // OutColor3 = the FUN_00410850 colour at the distance FUN_00411370 wrote, and for an ambient
    // light (Type -2) InOutAmbient3 += Scale * OutColor3, Scale being the m_AmbientCurve at that
    // distance over {clamp, 0, m_D3d.Range}, or 1.0 without a curve. Returns true. Caller:
    // SpaceTerrainRenderComp's billboard lighting FUN_0054e130 (asteroid_billboard.cpp).
    bool Sample(float const* point, float* outDir3, float* inOutAmbient3, float* outColor3);

    // FUN_004104e0 — per-object dynamic light for the nearby-collect path. Camera is used
    // when DAT_00610588 != 0 (soft path: camera slot +0x40 → TransformXform/Rotate via
    // Acquire3DMathEngine / DAT_006164ec, then SetLight). HW path (state 0) skips that arm.
    // Returns whether the light stayed lit.
    bool ApplyNearby(ICamera* camera, float const* pos3, ColorRGB* inOutAmbient);
};

#include <stddef.h>

static_assert(sizeof(D3DLight8) == 0x68, "D3DLIGHT8 is 0x68 bytes");
static_assert(offsetof(D3DLight8, position) == 0x34, "D3DLIGHT8 Position at +0x34");
static_assert(offsetof(D3DLight8, phi) == 0x64, "D3DLIGHT8 Phi at +0x64");
static_assert(offsetof(CEngineLight, m_D3d) == 0x0C, "light D3DLIGHT8 at +0x0C");
static_assert(offsetof(CEngineLight, m_Orient) == 0x74, "light orientation at +0x74");
static_assert(offsetof(CEngineLight, m_Position) == 0x98, "light position at +0x98");
static_assert(offsetof(CEngineLight, m_Color) == 0xA4, "light colour at +0xA4");
static_assert(offsetof(CEngineLight, m_Type) == 0xB0, "light type at +0xB0");
static_assert(offsetof(CEngineLight, m_Flags) == 0xB4, "light flags at +0xB4");
static_assert(sizeof(CEngineLight) == 0xC8, "retail operator new(200)");

// FUN_00410ca0 — construct in place. LightType 1/2/3 and -2 are kept, anything else is -1.
void EngineLightInit(CEngineLight* light, int lightType);

// FUN_00411350 — generic 3-float negate. Lives in EngineLight.cpp in retail (most callers are
// outside this subsystem).
void Vec3Negate(Vector* out, Vector const* in);
// FUN_00410190 (thiscall on a 3-float vector) — sqrt((x*x + y*y) + z*z), left on the FPU
// (so returned as double).
double Vec3Length(Vector const* v);
// FUN_00411d60 — generic Out = Scalar * V.
void ScaleVec3(float* out, float const* v, float scalar);
// FUN_00411c50 — pack two nibbles into a byte-ish uint: *Out = (Lo & 0xF) | (Hi << 4). Purpose
// beyond the raw bit-op not recovered.
void PackNibbleByte(unsigned int* out, int hi, unsigned int lo);
// FUN_00411bc0 — _ftol each of Rgb3 (0..255 scale), clamp to [0, 0xFF], store in the same
// order (Out4[i] from Rgb3[i]) and set Out4[3] = 0xFF. Returns Out4.
unsigned char* EngineLightPackColorBytes(unsigned char* out4, ColorRGB const* rgb3);
// FUN_00411c80 — Bytes3[i] / 255 into OutRgb3[i]. Returns OutRgb3.
float* EngineLightUnpackColorBytes(unsigned char const* bytes3, float* outRGB3);
// FUN_00411cd0 — parse a [LightSource] type string. "AMBIENT"->-2, "POINT"->1, "CONE"->2,
// "DIRECTIONAL"->3, anything else logs an FDUMP error and returns -1.
int EngineLightParseType(char const* text);
// FUN_00411f70 — write column 2 of a row-major 3x3 (elements 2, 5, 8). Also called from outside
// the light code.
void MatrixSetColumn2(Matrix* matrix9, Vector const* vec3);

// The {length, text} buffer FUN_00411f00 fills from a C string (at most 0x7F characters).
struct FLightCurveName
{
    unsigned m_Len;
    char m_Text[0x80];

    // FUN_00411f00.
    FLightCurveName* Init(char const* source);
};

// FUN_00556fd0(Csys const* Frame, D3DLIGHT8 const* Src, Vector const* Direction, byte Group),
// the light part. Frame12 is a position followed by a 3x3 orientation (a Csys: RoomLightInfo
// +0x00, or the snap's Pos/Orient pair). Allocates the 0xC8 light, constructs it with type -1
// (retail passes -1, not the source type — FUN_00411120 sets the real one), copies the source,
// forces theta/phi to pi for a point light, sets the position, then the orientation
// LookMatrixYup(Orient * Direction3) through DAT_006799bc, then registers it (slot 1).
CEngineLight* EngineLightCreate(Csys const* frame12, D3DLight8 const* source,
                                Vector const* direction);

// The Thorn light-props block: 0x90 bytes at snap+0x44. Offsets recovered from the two
// FUN_00556fd0 call sites: +0x0C is the light's local direction (turned
// by the entity orientation in FUN_00556fd0) and +0x28 is the D3DLIGHT8 itself, which fills the
// block exactly (0x28 + 0x68 = 0x90).
D3DLight8 const* ThornLightPropsD3d(ThornLightProps const* props);
Vector const* ThornLightPropsTarget(ThornLightProps const* props);
// FUN_00557130 — release slot 0 and free.
void EngineLightDestroy(CEngineLight* light);
// FUN_00410ba0 — vtable slot 0 itself, called with 1: the FUN_00410ab0 body (inlined in retail)
// and operator delete. For a light from operator new(200) + EngineLightInit, e.g.
// ShipViewControl's three.
void EngineLightDelete(CEngineLight* light);

// FUN_00410280 (cdecl) -- D3DRS_AMBIENT (0x8b) read back into OutRgb: [0] = bits 16..23,
// [1] = bits 8..15, [2] = bits 0..7. Nothing when OutRgb is null.
void EngineLightGetAmbientRGBBytes(unsigned char* outRGB);

// FUN_004101e0 — walk DAT_006164e0, SetLightEnable(m_D3d,0), clear Flags bit4, zero head/tail/count.
void EngineLightClearRegisteredList();

// FUN_004102c0 (cdecl) — apply a selected light set. LIGHTING option (0x18) off: disable and
// unlink every registered light, D3DRS_LIGHTING (0x89) = 0. On: read D3DRS_AMBIENT (0x8b) back
// as three floats, disable and unlink every registered light, run FUN_004104e0 on each of the
// Count lights (which re-links the lit ones and adds ambient-type lights into the floats), then
// write the floats back to D3DRS_AMBIENT as 0xFFRRGGBB. Pos3 may be null (FUN_005572b0 passes 0).
void EngineLightApplyList(CEngineLight* const* lights, unsigned count, ICamera* camera,
                          float const* pos3);

// DAT_00675570 — gamelit enable list head (FUN_00537690 links, FUN_005376f0 unlinks), chained
// through CGameLight::ListNext (+0xC8). LightGridRebuild (FUN_00537c30) walks Head → Next.
// Only GameLights (0x12C, or the 0x130 CliEquipLight light) are ever on it.
CEngineLight* EngineLightGameListHead();
CEngineLight* EngineLightGameListNext(CEngineLight* light);

// FUN_00410240 — pack RGB bytes to D3DCOLOR-ish dword and Pipeline SetRenderState(0x8b, packed).
// Memory order: R at [0], G at [1], B at [2].
void EngineLightSetAmbientRGBBytes(unsigned char const rgb[3]);

// ---------------------------------------------------------------------------
// GameLight (gamelit.cpp) — extends EngineLight to 300 bytes (0x12C).
// Retail Heap DAT_006789a4 block size is 300 (FUN_00537a90).
// ---------------------------------------------------------------------------

// Layout beyond CEngineLight (0xC8):
//   +0xC8 / +0xCC  DAT_00675570 gamelit list Next/Prev (FUN_00537690 / FUN_005376f0)
//   +0xD0          refcount (FUN_00537ac0 / FUN_00537ad0)
//   +0xD4..+0xE8   GameLightAnimSlot (FUN_005388e0 this)
//   +0xEC          engine instance (-1 = none)
//   … through +0x128
// fx\lightanim.ini -- [m_LightAnim] sections, loaded by LightAnimationLoad (FUN_00538b20) into the
// global OwnerList<Light::AnimationArch> DAT_00675558 (static constructor LAB_00538a40, atexit
// FUN_00539000). Names are retail's (RTTI .?AUAnimationArch@Light@@, .?AUAnimFrame@Light@@,
// .?AV?$MetaList@X@@ for the key-buffer list).
namespace Light
{
    // One "frame = time, r, g, b, intensity" line: operator new(0x10) in FUN_00538b20.
    struct AnimFrame
    {
        float time;              // +0x00 get_value_float(0); scaled by the bind's time scale
        unsigned char rgb[3];    // +0x04 ftol(get_value_float(1..3))
        unsigned char Pad07;     // +0x07 never written
        float intensity;         // +0x08 get_value_float(4); <= 0 becomes 0.01; scaled at bind
        int endMarker;           // +0x0C 0; -1 on the last frame of a section (one-shot)
    };

    static_assert(sizeof(AnimFrame) == 0x10, "Light::AnimFrame is 0x10 bytes");

    // operator new(0x4C). vtable PTR_FUN_005de730 { FUN_00538690 deleting dtor }.
    struct CAnimationArch : public COwnerList<AnimFrame>  // retail: AnimationArch
    {
        // Inlined in FUN_00538b20: OwnerList<AnimFrame>(false) (FUN_00538ed0), empty name,
        // m_KeyBuffers(true) (FUN_00538fe0).
        CAnimationArch();
        // FUN_00538560: free() every spare key buffer, then ~MetaList<void>, then
        // ~OwnerList<AnimFrame>.
        virtual ~CAnimationArch();

        unsigned m_NameLen;          // +0x14 FUN_00417c50's return
        char m_Name[0x20];           // +0x18 "name"; FUN_00538e80 stricmps it
        // +0x38 malloc'd copies of the frame list that bound lights have handed back
        // (FUN_005388e0 / FUN_005379b0 / FUN_005375d0 append, FUN_005388e0 reuses the head).
        CMetaList<void> m_KeyBuffers;
    };
}

// OwnerList<Light::AnimationArch>::free (FUN_00538ab0) and its destructor (FUN_00539000) release
// each element through its virtual deleting destructor, not a bare operator delete.
template <>
inline void OwnerListDeleteData<Light::CAnimationArch>(Light::CAnimationArch* data)
{
    delete data;
}

static_assert(offsetof(Light::CAnimationArch, m_NameLen) == 0x14, "CAnimationArch NameLen +0x14");
static_assert(offsetof(Light::CAnimationArch, m_Name) == 0x18, "CAnimationArch Name +0x18");

// FUN_00538b20 -- __cdecl, called from FUN_0054aa80 with GetFileSysPath("fx\lightanim.ini").
// Appends one AnimationArch per [m_LightAnim] section.
void LightAnimationLoad(char const* path);
// FUN_00538ab0 -- OwnerList<Light::AnimationArch>::free on the global list; retail calls it
// from the space teardown FUN_0054aec0.
void LightAnimationFreeAll();

struct CGameLight;

struct GameLightAnimSlot
{
    Light::AnimFrame* m_Keys;      // +0x00 / Light+0xD4 private copy of Def's frames
    int m_KeyCount;                // +0x04 / +0xD8
    Light::CAnimationArch* m_Def;   // +0x08 / +0xDC
    int m_CurrentIndex;            // +0x0C / +0xE0  (-1 = past end)
    float m_Elapsed;               // +0x10 / +0xE4
    float m_RangeScale;            // +0x14 / +0xE8  light Range at bind

    // FUN_005388e0 — __thiscall on Anim slot at Light+0xD4, RET 0x14
    //   Anim, RangeScale, IntensityScale, TimeScale, StartTime
    // Hands any previous key copy back to its AnimationArch, then takes Anim's first spare
    // m_KeyBuffers entry (or mallocs count * 0x10), copies the frames in with Time *= TimeScale and
    // Intensity *= IntensityScale, and seeds m_CurrentIndex from StartTime.
    void BindAnimKeys(Light::CAnimationArch* anim, float rangeScale, float intensityScale,
                      float timeScale, float startTime);

    // FUN_005386d0 — advance Slot by Dt and push colour/radius onto Light.
    void TickAnim(float dt, CGameLight* light);
};

static_assert(sizeof(GameLightAnimSlot) == 0x18, "anim slot 0x18");

class INIReader;

struct CGameLight : CEngineLight
{
    CGameLight();
    ~CGameLight() override;
    bool Enable() override;
    void Disable() override;
    virtual void Tick(float dt);
    static void operator delete(void* memory);

    CGameLight* m_ListNext;       // +0xC8 DAT_00675570 list
    CGameLight* m_ListPrev;       // +0xCC
    int m_RefCount;               // +0xD0
    GameLightAnimSlot m_Anim;    // +0xD4
    unsigned m_EngineIndex;       // +0xEC  -1 none
    Transform m_LocalXform;       // +0xF0
    float m_VelocityX;             // +0x120 free-motion velocity: FUN_005377a0 sets it,
                                 // CGameLight::Tick adds Dt * it while EngineIndex is -1
    float m_VelocityY;             // +0x124
    float m_VelocityZ;             // +0x128

    // FUN_00537960 — __thiscall on GameLight, RET 0x10
    // GameLightAnimSlot::BindAnimKeys(slot, Anim, Light->m_D3d.Range, IntensityScale, TimeScale, StartTime);
    // then RefCount++ and true when the slot holds keys.
    bool AttachAnim(Light::CAnimationArch* anim, float intensityScale, float timeScale,
                    float startTime);

    // FUN_00537ac0 — RefCount++ at +0xD0.
    void AddRef();

    // FUN_00537ad0 — drop one ref; destroy at 0.
    int Release();

    // FUN_00537a40 — __thiscall(INI_Reader*): feed every value of the current section to
    // CEngineLight::ReadValue, then vtable slot 1 (enable). Retail caller: the [LightSource] branch of
    // the system loader.
    void Load(INIReader* reader);

    // FUN_005379b0 — if Anim.Keys is set: hand the keys back to Def->m_KeyBuffers (when Def is set),
    // then vtable slot 2 (disable), RefCount--, and the deleting destructor (slot 0) at <= 0.
    void AnimDetach();

    // FUN_005377a0 — copy velocity/offset float[3] into GameLight+0x120.
    void SetFreeMotionOffset(float const* offset3);

    // FUN_005377c0 -- bind to EngineIndex with LocalXform as the local frame, place the light
    // at the instance's world transform times it, zero the free-motion velocity. No null
    // test: every caller tests the light first.
    void AttachLocalXform(int engineIndex, Transform const* localXform);
};

static_assert(offsetof(CGameLight, m_RefCount) == 0xD0, "GameLight RefCount +0xD0");
static_assert(offsetof(CGameLight, m_Anim) == 0xD4, "GameLight Anim +0xD4");
static_assert(offsetof(CGameLight, m_Anim.m_Def) == 0xDC, "Anim.Def +0xDC");
static_assert(sizeof(CGameLight) == 0x12C, "GameLight 300 bytes");

// A GameLight's vtable slot 2 (+8), the shape of every retail disable site (none calls
// FUN_005376f0 directly).
inline void GameLightVirtualDisable(CGameLight* light)
{
    light->Disable();
}

// DAT_006789c0 -- the game light unit's lazily filled CI3DMathEngine (FUN_005b73e0 on first
// use). Its only readers are FUN_005377c0 (CGameLight::AttachLocalXform) and FUN_00537860
// (CGameLight::Tick).
struct CI3DMathEngine;
extern CI3DMathEngine* g_GameLightMath;

// FUN_005374e0 — construct GameLight in place (EngineLightInit(-1) + GameLight fields).
CGameLight* GameLightConstruct(CGameLight* light);

// FUN_00537af0 — __cdecl
CGameLight* GameLightCreatePoint(Vector const* pos3, unsigned char const rgb[3], float range);

// FUN_00538e80 — __cdecl; the first AnimationArch whose Name stricmps equal, else null.
Light::CAnimationArch* GameLightFindAnimByName(char const* name);


// FUN_00538390 — walk DAT_00675570, vtable+0xc(Dt) = CGameLight::Tick. Retail call site
// LAB_0054b000 (space ClientObj Update) immediately before LightGridRebuild, gated by
// GetGameOption(LIGHTING=0x18).
void GameLightTickAll(float dt);

// FUN_005383c0 (cdecl, caller StarSysLeave): every GameLight on DAT_00675570 gets
// ++RefCount, its animation detached (the inlined FUN_005379b0), vtable slot 2 (disable) and
// --RefCount with slot 0 (1) at <= 0; the ones still referenced are chained on a local list
// and, in a second pass, unlinked from it and re-enabled through vtable slot 1.
void GameLightLeaveSystem();

// FUN_00538520 (cdecl, caller the space teardown): --RefCount on every GameLight of
// DAT_00675570 (next read first), vtable slot 0 (1) at <= 0. The list itself is left as is.
void GameLightReleaseAll();

// FUN_00537a90 — GameLight::operator new: size==0x12c → Heap::Malloc on the GameLight pool
// (DAT_006789a4); any other size → malloc. Every GameLight goes back through FUN_005375a0's
// Heap::Free, whichever way it was allocated.
void* GameLightHeapAlloc(size_t size);

// FUN_00537ab0 — Heap::Shrink on the GameLight pool. Retail calls it from the space teardown
// FUN_0054aec0 (SpaceApp::Destroy), right before FUN_00538ab0.
void GameLightHeapShrink();
