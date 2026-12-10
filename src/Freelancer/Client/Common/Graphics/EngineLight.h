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
#include "Render/D3DLight8.h"

// The three curve fields below are GraphLibrary curves (GraphLibrary.h): [LightSource]'s
// ambient_curve / atten_curve / color_curve name them, GraphLibraryFind AddRefs the one it
// returns, and the light Releases the old one before overwriting.
#include "GraphLibrary.h"
#include "Common/MetaList.h"

struct ICamera;
struct ThornLightProps;
class Csys;

// The light types: 1..3 are the D3DLIGHTTYPE values (D3DLight8::Type as well); the names are
// the [LightSource] type strings EngineLightParseType maps.
enum EngineLightType : int
{
    LIGHT_AMBIENT = -2,      // "AMBIENT"
    LIGHT_NONE = -1,         // an unknown type
    LIGHT_POINT = 1,         // "POINT"
    LIGHT_SPOT = 2,          // "CONE"
    LIGHT_DIRECTIONAL = 3,   // "DIRECTIONAL"
};

// Flag bits of CEngineLight::m_Flags.
enum EngineLightFlags
{
    // CEngineLight::SetType's dynamic; the nearby-light collect skips it unless asked for
    // dynamic lights.
    LIGHT_FLAG_DYNAMIC = 0x01,
    LIGHT_FLAG_HAS_CURVE = 0x02,   // an ambient / zone / colour curve is set
    LIGHT_FLAG_REGISTERED = 0x04, // the D3DLIGHT8 is registered with the pipeline
    LIGHT_FLAG_ENABLED = 0x08,    // lit
    LIGHT_FLAG_LINKED = 0x10,     // linked into the global light list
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

    // Walks the registered list: SetLightEnable(m_D3d, 0) and LIGHT_FLAG_LINKED cleared on each
    // light, then head, tail and count zeroed.
    static void ClearRegisteredList();

private:
    // Links of the global registered light list. Linked (LIGHT_FLAG_LINKED) by ApplyNearby,
    // unlinked by the destructor, Disable and ClearRegisteredList.
    CEngineLight* m_RegListNext; // +0x04
    CEngineLight* m_RegListPrev; // +0x08
    D3DLight8 m_D3d;       // +0x0C
    Matrix m_Orient;        // +0x74 3x3, identity from the ctor
    Vector m_Position;      // +0x98
    ColorRGB m_Color;       // +0xA4 mirror of m_D3d.Diffuse rgb, 1.0 from the ctor
    int m_Type;             // +0xB0 1/2/3 kept, -2 kept, anything else becomes -1
    // EngineLightFlags. The nearby-light collect passes a LIGHT_FLAG_DYNAMIC light over unless
    // asked for dynamic lights.
    unsigned char m_Flags;  // +0xB4
    // "ambient_curve"; an ambient light (LIGHT_AMBIENT) scales its colour by it over [0, Range].
    IGraph* m_AmbientCurve; // +0xB8
    IGraph* m_ZoneCurve;    // +0xBC "atten_curve": scales the colour over [0, Range]
    IGraph* m_ColorCurve;   // +0xC0 "color_curve": tints the colour over time
    // SetColorCurve's period: the Max of the wrapping range m_ColorCurve is evaluated with
    // (GetEffectiveColor).
    float m_ColorCurvePeriod; // +0xC4

    struct LayoutCheck;

public:
    // Copies a D3DLIGHT8 in. Position and Direction are not copied; SetPosition and
    // SetOrientation own those.
    void SetLight(D3DLight8 const* source);

    // World position. Also writes the D3DLIGHT8 Position with a negated Z for
    // every type but directional.
    void SetPosition(Vector const* pos3);

    // 3x3 orientation.
    void SetOrientation(Matrix const* orient);

    // Combined "set orientation + position" from one {Orient[9], Pos[3]}
    // block, in that order (position first, then orientation) with the pipeline pushed after
    // each half, exactly like calling SetPosition then SetOrientation back to back.
    void SetTransform(Matrix const* orient, Vector const* pos3);

    // The PushLightUpdate tail every setter below already runs inline, callable on its own
    // (e.g. from ApplyNearby).
    void PushUpdate();

    // Set LIGHT_FLAG_DYNAMIC to dynamic and the light type via the same switch as
    // EngineLightInit/CEngineLight::SetLight (StoreType, always touching m_D3d.Type). Callers pass
    // true for the lights of effects, explosions, equipment and projectile flashes, false for the
    // [LightSource] type key and the scene / HUD / nebula / tunnel lights.
    void SetType(int lightType, bool dynamic);

    // Raw m_D3d.Range write, no attenuation recompute and no pipeline push (unlike
    // CEngineLight::SetRadius below). Callers: the nebula directional light (nebula.cpp)
    // and the gate tunnel light (GateTunnel.cpp), both with 500000.
    void SetRangeRaw(float range);

    // "SetRadius": Range=Radius, attenuation0=1, attenuation1=0,
    // attenuation2=16/Radius^2, then pushes the update.
    void SetRadius(float radius);

    // Set the light from a direction vector instead of a full orientation matrix:
    // derives m_D3d.Direction (non-point lights) and back-fills Orient's look column (Orient[2],
    // Orient[5], Orient[8]) from it, then pushes the update.
    void SetDirection(Vector const* dir3);

    // Byte-triplet colour setters with the same body (m_Color + m_D3d.Diffuse rgb from RGB/255,
    // Diffuse alpha 1, then push); the original has two separate functions with their own
    // callers.
    void SetColorBytes(unsigned char const rgb[3]);
    void SetColorBytesAlt(unsigned char const rgb[3]);

    // "SetConeAngleDegrees": Falloff=1, Phi=degrees in radians, Theta=Phi/2. Does not push
    // the update, as in the original (unlike every other setter).
    void SetConeAngle(float degreesFullAngle);

    // "atten_curve": an ambient light (LIGHT_AMBIENT) takes the graph as m_AmbientCurve,
    // any other light as m_ZoneCurve (FDUMP "Invalid dynamic light type" unless the type is
    // LIGHT_POINT, LIGHT_SPOT or LIGHT_DIRECTIONAL). Releases the previous curve first;
    // MessageBox "Error: unknown graph name" when the graph is missing.
    void SetAttenCurve(char const* graphName);

    // "color_curve": m_ColorCurve = the graph, m_ColorCurvePeriod = period.
    void SetColorCurve(char const* graphName, float period);

    // One [LightSource] key: pos, range, color, type, attenuation, direction,
    // ambient_curve, atten_curve, color_curve. Returns false for any other key.
    bool ReadValue(char const* name, char const* value);

    // Light range/distance test ("does this light reach that point"). A
    // directional light (LIGHT_DIRECTIONAL) without LIGHT_FLAG_HAS_CURVE always affects every
    // point; everything else is a plain squared-distance check against m_D3d.Range padded by
    // extraRadius. Requires LIGHT_FLAG_ENABLED; returns false otherwise.
    bool AffectsPoint(float const* point3, float extraRadius) const;

    // Effective RGB colour: starts from m_Color, then optionally modulates it through two
    // GraphLibrary curves: m_ColorCurve (at the client elapsed time over the wrapping range
    // [0, m_ColorCurvePeriod], packed 0x00RRGGBB) and m_ZoneCurve (at dist over the clamped
    // range [0, m_D3d.Range], a scalar that dims all three channels). dist is passed by value;
    // both callers pass the distance ComputeDirection wrote. Returns true if either modifier
    // applied.
    bool GetEffectiveColor(float dist, float* outColor3);

    // Unit direction toward point (a point light, or a spot or directional light with
    // LIGHT_FLAG_HAS_CURVE), else minus m_Orient's column 2. outDist, when not null, receives
    // |point - m_Position| when point is not null.
    Vector* ComputeDirection(Vector* outDir3, float const* point, float* outDist);

    // Samples the light at point. False, with nothing written, when the light is not enabled
    // (LIGHT_FLAG_ENABLED). Otherwise outDir3 = the ComputeDirection direction, outColor3 =
    // the GetEffectiveColor colour at the distance ComputeDirection wrote, and for an ambient
    // light (LIGHT_AMBIENT) inOutAmbient3 += scale * outColor3, scale being m_AmbientCurve at
    // that distance over {clamp, 0, m_D3d.Range}, or 1.0 without a curve. Returns true.
    // Caller: the asteroid billboard lighting (AsteroidBillboardBatch.cpp).
    bool Sample(float const* point, float* outDir3, float* inOutAmbient3, float* outColor3);

    // Per-object dynamic light for the nearby-collect path. The camera is used when the
    // pipeline has no hardware lights (soft path: SoftCameraRewriteLight moves the D3DLIGHT8
    // into camera space and sets it); the hardware path skips that arm. Returns whether the
    // light stayed lit.
    bool ApplyNearby(ICamera* camera, float const* pos3, ColorRGB* inOutAmbient);

private:
    // The tail every setter shares: the D3DLIGHT8 pushed through the pipeline's UpdateLight
    // when the pipeline owns hardware lights and this light is registered.
    void PushLightUpdate();
    // The type switch of the ctor and SetLight: 1/2/3 also write the D3DLIGHT8 type when
    // alsoD3DType, -2 is kept, the rest become -1.
    void StoreType(int lightType, bool alsoD3DType);
    // ApplyNearby's soft arm: the D3DLIGHT8 position and direction in camera space.
    void SoftCameraRewriteLight(ICamera* camera, Vector const* dirWorld);
    // ApplyNearby's list-insert arm: append at the tail of the registered list.
    void LinkIntoRegisteredList();
    // Unlink from the registered list and disable the D3DLIGHT8 in the pipeline.
    void UnlinkFromList();
    // The destructor body.
    void DestructLightBody();
    // The byte-triplet colour setters' shared body.
    void SetColorFromBytes(unsigned char const rgb[3]);
};

#include <stddef.h>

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

// Construct in place. lightType 1/2/3 and -2 are kept, anything else is -1.
void EngineLightInit(CEngineLight* light, int lightType);

// Truncate each of rgb3 (0..255 scale), clamp to [0, 0xFF], store in the same
// order (out4[i] from rgb3[i]) and set out4[3] = 0xFF. Returns out4.
unsigned char* EngineLightPackColorBytes(unsigned char* out4, ColorRGB const* rgb3);
// rgbBytes[i] / 255 into outRGB3[i]. Returns outRGB3.
float* EngineLightUnpackColorBytes(unsigned char const* rgbBytes, float* outRGB3);
// Parse a [LightSource] type string. "AMBIENT"->-2, "POINT"->1, "CONE"->2,
// "DIRECTIONAL"->3, anything else logs an FDUMP error and returns -1.
int EngineLightParseType(char const* text);

// The {length, text} buffer Init fills from a C string (at most 0x7F characters).
struct FLightCurveName
{
    unsigned Len;
    char Text[0x80];

    FLightCurveName* Init(char const* source);
};

// The light part of the Thorn light creation. frame12 is a position followed by a 3x3
// orientation (a Csys: RoomLightInfo's, or the snap's Pos/Orient pair). Allocates the light,
// constructs it with LIGHT_NONE, not the source type (SetLight sets the real one), copies the
// source, forces theta/phi to pi for a point light, sets the position, then the orientation
// LookMatrixYup(Orient * direction), then enables it.
CEngineLight* EngineLightCreate(Csys const* frame12, D3DLight8 const* source,
                                Vector const* direction);

// The two parts of a Thorn light-props block EngineLightCreate takes: the D3DLIGHT8 and the
// light's local direction (turned by the entity orientation).
D3DLight8 const* ThornLightPropsD3d(ThornLightProps const* props);
Vector const* ThornLightPropsTarget(ThornLightProps const* props);
// Destroys and frees the light.
void EngineLightDestroy(CEngineLight* light);
// The deleting destructor: the destructor body and operator delete. For a light from
// operator new + EngineLightInit, e.g. ShipViewControl's three.
void EngineLightDelete(CEngineLight* light);

// D3DRS_AMBIENT read back into outRGB: [0] = bits 16..23,
// [1] = bits 8..15, [2] = bits 0..7. Nothing when outRGB is null.
void EngineLightGetAmbientRGBBytes(unsigned char* outRGB);

// Applies a selected light set. GAME_OPT_LIGHTING off: disable and unlink every registered
// light, D3DRS_LIGHTING = 0. On: read D3DRS_AMBIENT back as three floats, disable and unlink
// every registered light, run ApplyNearby on each of the count lights (which re-links the lit
// ones and adds ambient-type lights into the floats), then write the floats back to
// D3DRS_AMBIENT as 0xFFRRGGBB. pos3 may be null (one caller passes 0).
void EngineLightApplyList(CEngineLight* const* lights, unsigned count, ICamera* camera,
                          float const* pos3);

// Pack RGB bytes to a D3DCOLOR-like dword and SetRenderState(D3DRS_AMBIENT, packed).
// Memory order: R at [0], G at [1], B at [2].
void EngineLightSetAmbientRGBBytes(unsigned char const rgb[3]);
