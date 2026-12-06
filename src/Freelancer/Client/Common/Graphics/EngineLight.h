// CEngineLight, the client light object: a D3DLIGHT8 wrapped with a position, an orientation,
// and curves for attenuation and colour, handed to the render pipeline.
//
// Declares the light type, its setters and samplers, and the registered light list. The code
// is in EngineLight.cpp; the game light (CGameLight) is in GameLight.h.
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#pragma once

#include "Math/Math3D.h"
#include "Common/ColorRGB.h"

// Retail allocates it with `operator new(200)` in FUN_00556fd0 and drives it through
// FUN_00410ca0 (ctor), FUN_00411120 (set the D3DLIGHT8), FUN_00410ef0 (set position),
// FUN_00410f60 (set orientation) and FUN_00410dd0 (hand it to the render pipeline). The
// vtable is PTR_FUN_005c89d4.
//
// The whole object is 0xC8 bytes and its D3DLIGHT8 sits at +0x0C, because both pipeline calls
// — AddLight (slot 73, +0x124) and UpdateLight (slot 75, +0x12C) — are handed `this + 0x0C`
// directly. CEngineLight below keeps those offsets.

// The three curve fields below are GraphLibrary curves (GraphLibrary.h): [LightSource]'s
// ambient_curve / atten_curve / color_curve name them, GraphLibraryFind (FUN_00419760)
// AddRefs the one it returns, and the light Releases (slot 9) the old one before overwriting.
#include "GraphLibrary.h"
#include "Common/MetaList.h"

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

    D3DLight8 const& GetD3d() const { return m_D3d; }
    Vector const& GetPosition() const { return m_Position; }
    int GetType() const { return m_Type; }
    unsigned char GetFlags() const { return m_Flags; }

    // FUN_004101e0 — walk DAT_006164e0, SetLightEnable(m_D3d,0), clear Flags bit4, zero head/tail/count.
    static void ClearRegisteredList();

private:
    CEngineLight* m_RegListNext; // +0x04 intrusive light-list Next (retail DAT_006164e0 = list head)
    CEngineLight* m_RegListPrev; // +0x08 intrusive light-list Prev (DAT_006164e4 = tail,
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
    IGraph* m_AmbientCurve; // +0xB8 "ambient_curve" (FUN_00411690); an ambient light
                           // (Type -2) scales its colour by it over [0, Range]
    IGraph* m_ZoneCurve;    // +0xBC "atten_curve" (FUN_00411d90): scales the colour over [0, Range]
    IGraph* m_ColorCurve;   // +0xC0 "color_curve" (FUN_00411e90): tints the colour over time
    float m_ColorCurvePeriod; // +0xC4 FUN_00411e90's second argument: the Max of the wrapping
                           // range m_ColorCurve is evaluated with (FUN_00410850)

    struct LayoutCheck;

public:
    // FUN_00411120 — copy a D3DLIGHT8 in. Position and Direction are deliberately not copied:
    // retail skips src[0x0D..0x12], because FUN_00410ef0 / FUN_00410f60 own those.
    void SetLight(D3DLight8 const* source);

    // FUN_00410ef0 — world position. Also writes the D3DLIGHT8 Position with a negated Z for
    // every type but directional.
    void SetPosition(Vector const* pos3);

    // FUN_00410f60 — 3x3 orientation.
    void SetOrientation(Matrix const* orient);

    // FUN_00410fe0 — combined "set orientation + position" from one {Orient[9], Pos[3]}
    // block, in that order (position first, then orientation) with the pipeline pushed after
    // each half, exactly like calling SetPosition then SetOrientation back to back.
    void SetTransform(Matrix const* orient, Vector const* pos3);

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
    // and the gate tunnel light (GateTunnel.cpp), both with 500000.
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
    // SpaceTerrainRenderComp's billboard lighting FUN_0054e130 (AsteroidBillboardBatch.cpp).
    bool Sample(float const* point, float* outDir3, float* inOutAmbient3, float* outColor3);

    // FUN_004104e0 — per-object dynamic light for the nearby-collect path. Camera is used
    // when DAT_00610588 != 0 (soft path: camera slot +0x40 → TransformXform/Rotate via
    // Acquire3DMathEngine / DAT_006164ec, then SetLight). HW path (state 0) skips that arm.
    // Returns whether the light stayed lit.
    bool ApplyNearby(ICamera* camera, float const* pos3, ColorRGB* inOutAmbient);

private:
    // The tail every setter shares: the D3DLIGHT8 pushed through pipeline slot 75 when the
    // pipeline owns hardware lights and this light is registered.
    void PushLightUpdate();
    // The type switch of the ctor and SetLight: 1/2/3 also write the D3DLIGHT8 type when
    // alsoD3DType, -2 is kept, the rest become -1.
    void StoreType(int lightType, bool alsoD3DType);
    // FUN_004104e0's soft arm: the D3DLIGHT8 position and direction in camera space.
    void SoftCameraRewriteLight(ICamera* camera, Vector const* dirWorld);
    // FUN_004104e0's list-insert arm: append at the tail of the registered list.
    void LinkIntoRegisteredList();
    // Unlink from the registered list and disable the D3DLIGHT8 in the pipeline.
    void UnlinkFromList();
    // The destructor body shared by FUN_00410ab0 and FUN_00410ba0.
    void DestructLightBody();
    // The byte-triplet colour setters' shared body.
    void SetColorFromBytes(unsigned char const rgb[3]);
};

#include <stddef.h>

static_assert(sizeof(D3DLight8) == 0x68, "D3DLIGHT8 is 0x68 bytes");
static_assert(offsetof(D3DLight8, position) == 0x34, "D3DLIGHT8 Position at +0x34");
static_assert(offsetof(D3DLight8, phi) == 0x64, "D3DLIGHT8 Phi at +0x64");
struct CEngineLight::LayoutCheck
{
    static_assert(offsetof(CEngineLight, m_D3d) == 0x0C, "light D3DLIGHT8 at +0x0C");
    static_assert(offsetof(CEngineLight, m_Orient) == 0x74, "light orientation at +0x74");
    static_assert(offsetof(CEngineLight, m_Position) == 0x98, "light position at +0x98");
    static_assert(offsetof(CEngineLight, m_Color) == 0xA4, "light colour at +0xA4");
    static_assert(offsetof(CEngineLight, m_Type) == 0xB0, "light type at +0xB0");
    static_assert(offsetof(CEngineLight, m_Flags) == 0xB4, "light flags at +0xB4");
};
static_assert(sizeof(CEngineLight) == 0xC8, "retail operator new(200)");

// FUN_00410ca0 — construct in place. LightType 1/2/3 and -2 are kept, anything else is -1.
void EngineLightInit(CEngineLight* light, int lightType);

// FUN_00411bc0 — _ftol each of Rgb3 (0..255 scale), clamp to [0, 0xFF], store in the same
// order (Out4[i] from Rgb3[i]) and set Out4[3] = 0xFF. Returns Out4.
unsigned char* EngineLightPackColorBytes(unsigned char* out4, ColorRGB const* rgb3);
// FUN_00411c80 — Bytes3[i] / 255 into OutRgb3[i]. Returns OutRgb3.
float* EngineLightUnpackColorBytes(unsigned char const* bytes3, float* outRGB3);
// FUN_00411cd0 — parse a [LightSource] type string. "AMBIENT"->-2, "POINT"->1, "CONE"->2,
// "DIRECTIONAL"->3, anything else logs an FDUMP error and returns -1.
int EngineLightParseType(char const* text);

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

// FUN_004102c0 (cdecl) — apply a selected light set. LIGHTING option (0x18) off: disable and
// unlink every registered light, D3DRS_LIGHTING (0x89) = 0. On: read D3DRS_AMBIENT (0x8b) back
// as three floats, disable and unlink every registered light, run FUN_004104e0 on each of the
// Count lights (which re-links the lit ones and adds ambient-type lights into the floats), then
// write the floats back to D3DRS_AMBIENT as 0xFFRRGGBB. Pos3 may be null (FUN_005572b0 passes 0).
void EngineLightApplyList(CEngineLight* const* lights, unsigned count, ICamera* camera,
                          float const* pos3);

// FUN_00410240 — pack RGB bytes to D3DCOLOR-ish dword and Pipeline SetRenderState(0x8b, packed).
// Memory order: R at [0], G at [1], B at [2].
void EngineLightSetAmbientRGBBytes(unsigned char const rgb[3]);
