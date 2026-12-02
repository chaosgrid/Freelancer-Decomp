// The client light object (CEngineLight) and the lights built on it: the D3D light setup and
// the [LightSource] reader, curve-driven attenuation and colour, per-point sampling, the
// registered light list, game lights, and the light animations.
//
// The class is described in engine_light.h.
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#include "Common/Graphics/engine_light.h"

#include "common_csys.h"
#include "common_ini.h"
#include "common_misc.h"
#include "Core/game_options.h"
#include "render/slots.h"          // Render::PipelineState
#include "DALib.h"
#include "dacom.h"
#include "Core/globals.h"
#include "GameFlow/room_camera.h" // LightsCameraMath (DAT_006799bc)
#include "thorn_iface.h"          // ThornLightProps
#include "x86math.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <map>
#include <new>
#include <windows.h>
#include "color_rgb.h"

namespace
{
    char const* const g_EngineLightCpp = "E:\\FL\\Scratch\\Source\\Client\\cmn\\EngineLight.cpp";

    float const PI = 3.1415927f;

    // DAT_00610588 — pipeline state 7, latched once on the first light. -1 means "not asked
    // yet"; retail pre-sets 1 so a failed query leaves the "no hardware lights" answer.
    int g_PipelineLightState = -1;

    void QueryPipelineLightState()
    {
        // No test of the pipeline.
        if (g_PipelineLightState != -1)
            return;
        g_PipelineLightState = 1;
        DALib::g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &g_PipelineLightState);
    }

    // The tail every setter shares: when the pipeline owns hardware lights and this one is
    // already registered (Flags bit 2), push the D3DLIGHT8 through slot 75. Retail tests
    // nothing else.
    void PushLightUpdate(CEngineLight* light)
    {
        if (g_PipelineLightState != 0 || (light->m_Flags & LIGHT_FLAG_REGISTERED) == 0)
            return;
        DALib::g_Pipeline->UpdateLight(&light->m_D3d);
    }

    void StoreType(CEngineLight* light, int lightType, bool alsoD3DType)
    {
        // switchD_00410d14: 1/2/3 also write the D3DLIGHT8 type; -2 keeps itself; the rest
        // collapse to -1.
        switch (lightType)
        {
        case LIGHT_POINT:
        case LIGHT_SPOT:
        case LIGHT_DIRECTIONAL:
            if (alsoD3DType)
                light->m_D3d.type = (unsigned long)lightType;
            light->m_Type = lightType;
            break;
        case LIGHT_AMBIENT:
            light->m_Type = lightType;
            break;
        default:
            light->m_Type = LIGHT_NONE;
            break;
        }
    }

    // DAT_006164e0/e4/e8 — global intrusive list of registered lights (head/tail/count),
    // linked through CEngineLight::m_RegListNext (next) / m_RegListPrev (prev). Insert via
    // LinkIntoRegisteredList (FUN_004104e0 bit4 arm).
    CEngineLight* g_LightListHead = nullptr;
    CEngineLight* g_LightListTail = nullptr;
    int g_LightListCount = 0;

    // DAT_006164ec — soft-light 3DMathEngine cache (FUN_005b73e0).
    CI3DMathEngine* g_SoftLightMath = nullptr;

    CEngineLight* ListNext(CEngineLight const* l) { return reinterpret_cast<CEngineLight*>((uintptr_t)l->m_RegListNext); }
    CEngineLight* ListPrev(CEngineLight const* l) { return reinterpret_cast<CEngineLight*>((uintptr_t)l->m_RegListPrev); }
    void SetListNext(CEngineLight* l, CEngineLight* v) { l->m_RegListNext = (unsigned)reinterpret_cast<uintptr_t>(v); }
    void SetListPrev(CEngineLight* l, CEngineLight* v) { l->m_RegListPrev = (unsigned)reinterpret_cast<uintptr_t>(v); }

    CI3DMathEngine* AcquireSoftLightMath()
    {
        if (g_SoftLightMath == nullptr)
            g_SoftLightMath = Acquire3DMathEngine();
        return g_SoftLightMath;
    }

    void SoftCameraRewriteLight(CEngineLight* light, ICamera* camera, Vector const* dirWorld)
    {
        // FUN_004104e0's soft arm (DAT_00610588 != 0). Nothing is tested but the type; each arm
        // fetches the view transform and then DAT_006164ec.
        // Not directional -> the D3D position is the light position in camera space, z negated.
        if (light->m_Type != LIGHT_DIRECTIONAL)
        {
            Transform const* const view =
                camera->GetViewTransform();
            CI3DMathEngine* const math = AcquireSoftLightMath();
            Vector camSpace;
            math->TransformXform(camSpace, *view,
                                 light->m_Position);
            light->m_D3d.position.x = camSpace.x;
            light->m_D3d.position.y = camSpace.y;
            light->m_D3d.position.z = -camSpace.z;
        }

        // Not a point light -> the D3D direction is the world direction rotated into camera
        // space, z negated.
        if (light->m_Type != LIGHT_POINT)
        {
            Transform const* const view =
                camera->GetViewTransform();
            CI3DMathEngine* const math = AcquireSoftLightMath();
            Vector camDir;
            math->Rotate(camDir, *view, *reinterpret_cast<Vector const*>(dirWorld));
            light->m_D3d.direction.x = camDir.x;
            light->m_D3d.direction.y = camDir.y;
            light->m_D3d.direction.z = -camDir.z;
        }

        DALib::g_Pipeline->SetLight(&light->m_D3d, (const D3DLIGHT8*)&light->m_D3d);
    }

    // Shared by the destructor (FUN_00410ab0/ba0) and CEngineLight::Disable (FUN_00410e20):
    // unlink from the global light list and notify the pipeline (vtable slot 41 — a
    // RemoveLight-shaped call taking the D3DLIGHT8 pointer plus a trailing 0).
    void UnlinkFromList(CEngineLight* light)
    {
        CEngineLight* const next = ListNext(light);
        CEngineLight* const prev = ListPrev(light);
        if (prev == nullptr) g_LightListHead = next; else SetListNext(prev, next);
        if (next == nullptr) g_LightListTail = prev; else SetListPrev(next, prev);
        --g_LightListCount;

        // Unconditional in retail: no pipeline null test.
        DALib::g_Pipeline->SetLightEnable(&light->m_D3d, 0);
    }

    // Shared body of FUN_00410ab0 (base dtor) and FUN_00410ba0 (scalar deleting dtor, which is
    // this plus an optional operator-delete on a flag bit the port doesn't need since callers
    // always go through EngineLightDestroy).
    void DestructLightBody(CEngineLight* light)
    {
        unsigned char const was = light->m_Flags;
        if ((was & LIGHT_FLAG_REGISTERED) != 0) // registered
        {
            if ((was & LIGHT_FLAG_LINKED) != 0) // linked into the global list
            {
                light->m_Flags = (unsigned char)(light->m_Flags & ~LIGHT_FLAG_LINKED);
                UnlinkFromList(light);
            }

            // Slot 74 or slot 39, both with the D3DLIGHT8. No test of the pipeline.
            if (g_PipelineLightState == 0)
                DALib::g_Pipeline->RemoveLight(&light->m_D3d);
            else
                DALib::g_Pipeline->DestroyLight(&light->m_D3d);
            // Clear "registered".
            light->m_Flags = (unsigned char)(light->m_Flags & ~LIGHT_FLAG_REGISTERED);
        }
    }

    void SetColorFromBytes(CEngineLight* light, unsigned char const rgb[3])
    {
        // FUN_004114f0 / FUN_004115b0 — byte-identical bodies in retail.
        light->m_D3d.diffuse[3] = 1.f;
        light->m_Color.r = (float)rgb[0] * (1.f / 255.f);
        light->m_Color.g = (float)rgb[1] * (1.f / 255.f);
        light->m_Color.b = (float)rgb[2] * (1.f / 255.f);
        light->m_D3d.diffuse[0] = light->m_Color.r;
        light->m_D3d.diffuse[1] = light->m_Color.g;
        light->m_D3d.diffuse[2] = light->m_Color.b;
        PushLightUpdate(light);
    }
}

void EngineLightInit(CEngineLight* light, int lightType)
{
    ::new (light) CEngineLight(lightType);
}

CEngineLight::CEngineLight(int lightType)
{
    // FUN_00410ca0 (thiscall, RET 4). No null test, and only the fields below are written:
    // +0x04 / +0x08 (the list links) are left as they are. The stores after the identity are in
    // retail order.
    MatrixSetIdentity(m_Orient);
    m_Position.z = 0.f;
    m_Position.y = 0.f;
    m_Position.x = 0.f;
    m_Flags = 0;
    m_PadB5[0] = 0;
    m_PadB5[1] = 0;
    m_PadB5[2] = 0;
    // Retail quirk: the type switch (types 1..3 also write m_D3d.Type) runs before the D3DLIGHT8
    // is zeroed, so only +0xB0 survives.
    StoreType(this, lightType, true);

    QueryPipelineLightState();

    memset(&m_D3d, 0, sizeof(m_D3d));
    m_Color.r = 1.f;
    m_Color.g = 1.f;
    m_Color.b = 1.f;
    m_D3d.attenuation1 = 1.f;
    m_AmbientCurve = nullptr;
    m_ZoneCurve = nullptr;
    m_ColorCurve = nullptr;
    m_ColorCurvePeriod = 0.f;
}

void CEngineLight::SetLight(D3DLight8 const* source)
{
    // FUN_00411120 (thiscall, RET 4). No null tests.
    unsigned char const was = m_Flags;
    m_Flags = (unsigned char)(was | LIGHT_FLAG_HAS_D3D);
    if ((was & LIGHT_FLAG_REGISTERED) == 0)
    {
        // Not registered yet: the incoming type still gets to set both fields.
        m_Flags = (unsigned char)((was & ~LIGHT_FLAG_DYNAMIC) | LIGHT_FLAG_HAS_D3D);
        StoreType(this, (int)source->type, true);
    }

    memcpy(m_D3d.diffuse, source->diffuse, sizeof(m_D3d.diffuse));
    memcpy(m_D3d.specular, source->specular, sizeof(m_D3d.specular));
    memcpy(m_D3d.ambient, source->ambient, sizeof(m_D3d.ambient));
    // Position / Direction are skipped — FUN_00410ef0 and FUN_00410f60 own them.
    m_D3d.range = source->range;
    m_D3d.falloff = source->falloff;
    m_D3d.attenuation0 = source->attenuation0;
    m_D3d.attenuation1 = source->attenuation1;
    m_D3d.attenuation2 = source->attenuation2;
    m_D3d.theta = source->theta;
    m_D3d.phi = source->phi;

    m_Color.b = m_D3d.diffuse[2];
    m_Color.r = m_D3d.diffuse[0];
    m_Color.g = m_D3d.diffuse[1];

    if (m_D3d.type != LIGHT_DIRECTIONAL)
    {
        // Unordered does not warn.
        if (m_D3d.phi > PI)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_EngineLightCpp, 0x23b,
                  "invalid light detected: phi > pi");
            m_D3d.phi = PI;
        }
        // Retail quirk: the warning fires when all three are <= 0 (ordered), not only when all
        // three are exactly zero.
        if (m_D3d.attenuation0 <= 0.f && m_D3d.attenuation1 <= 0.f &&
            m_D3d.attenuation2 <= 0.f)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_EngineLightCpp, 0x241,
                  "invalid light detected: atten all zero");
            m_D3d.attenuation0 = 0.1f;
        }
    }

    PushLightUpdate(this);
}

void CEngineLight::SetPosition(Vector const* pos3)
{
    // FUN_00410ef0 (thiscall, RET 4). No null tests.
    m_Position = *pos3;

    // A directional light has no position; everything else gets it with Z negated.
    if (m_Type != LIGHT_DIRECTIONAL)
    {
        m_D3d.position.x = m_Position.x;
        m_D3d.position.y = m_Position.y;
        m_D3d.position.z = -m_Position.z;
    }

    PushLightUpdate(this);
}

void CEngineLight::SetOrientation(float const* orient9)
{
    // FUN_00410f60 (thiscall, RET 4): anything but a point light also gets the D3D direction
    // from FUN_00411370, z negated. No null tests.
    memcpy(&m_Orient, orient9, sizeof(float) * 9);

    if (m_Type != LIGHT_POINT)
    {
        Vector dir;
        ComputeDirection(&dir, nullptr, nullptr);
        m_D3d.direction.x = dir.x;
        m_D3d.direction.y = dir.y;
        m_D3d.direction.z = -dir.z;
    }

    PushLightUpdate(this);
}

bool CEngineLight::Enable()
{
    // FUN_00410dd0 (thiscall): bit 3 is set and returned (always 1). No test of the light or
    // the pipeline.
    unsigned char const was = m_Flags;
    if ((was & LIGHT_FLAG_REGISTERED) == 0)
    {
        m_Flags = (unsigned char)(was | LIGHT_FLAG_REGISTERED);
        if (g_PipelineLightState == 0)
            DALib::g_Pipeline->AddLight(&m_D3d);
    }
    m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_ENABLED);
    return ((m_Flags >> 3) & 1) != 0;
}

CEngineLight* EngineLightCreate(Csys const* frame12, D3DLight8 const* source,
                                Vector const* direction)
{
    // The light part of FUN_00556fd0. The ctor always gets -1, never the source type. No test
    // of any argument anywhere below.
    CEngineLight* light = static_cast<CEngineLight*>(::operator new(sizeof(CEngineLight)));
    EngineLightInit(light, LIGHT_NONE);

    // A local copy; a point light has theta and phi forced to pi before FUN_00411120 sees them.
    D3DLight8 local = *source;
    if (local.type == LIGHT_POINT)
    {
        local.theta = PI;
        local.phi = PI;
    }

    light->SetLight(&local);
    light->SetPosition(&frame12->m_Pos);

    // Direction turned by the frame's orientation (the 3x3 after the position), then
    // LookMatrixYup on that vector.
    CI3DMathEngine* const math = LightsCameraMath();
    Vector rotated;
    math->TransformMatrix(rotated, frame12->m_Orient, *direction);
    Vector dir;
    dir = rotated;
    const Matrix look = LookMatrixYup(dir);
    light->SetOrientation(&look.e[0][0]);

    // Vtable slot 1 of the plain EngineLight table, i.e. FUN_00410dd0. This is not a
    // GameLight: it is never on the DAT_00675570 list and has no +0xc8..+0xd0 fields.
    light->Enable();
    return light;
}

// The two address computations FUN_00452fa0 inlines; no test.
D3DLight8 const* ThornLightPropsD3d(ThornLightProps const* props)
{
    return reinterpret_cast<D3DLight8 const*>(&props->type); // +0x28
}

Vector const* ThornLightPropsTarget(ThornLightProps const* props)
{
    return &props->direction; // +0x0C
}

void EngineLightDestroy(CEngineLight* light)
{
    // FUN_00557130 calls vtable slot 0 with 1 (the deleting destructor, FUN_00410ba0); its
    // null test lives in the caller GfLightWrapperDestroy.
    EngineLightDelete(light);
}

void EngineLightDelete(CEngineLight* light)
{
    // FUN_00410ba0 via vtable slot 0, with the scalar-delete flag.
    delete light;
}

void CEngineLight::Disable()
{
    // FUN_00410e20 (thiscall). Retail's relink arm after the unlink is dead (the bit was just
    // cleared). No null test.
    unsigned char const was = m_Flags;
    m_Flags = (unsigned char)(was & ~LIGHT_FLAG_ENABLED); // clear "enabled"
    if ((was & LIGHT_FLAG_LINKED) != 0)
    {
        m_Flags = (unsigned char)(m_Flags & ~LIGHT_FLAG_LINKED);
        UnlinkFromList(this);
    }
}

void CEngineLight::PushUpdate()
{
    // FUN_00410ec0 (thiscall). No null test.
    PushLightUpdate(this);
}

void EngineLightSetTransform(CEngineLight* light, float const* orient9, Vector const* pos3)
{
    // FUN_00410fe0 (thiscall, RET 4) on one {Orient[9], Pos[3]} block: FUN_00410ef0's body,
    // then FUN_00410f60's, inlined. Same order, same two pushes. No null tests.
    light->SetPosition(pos3);
    light->SetOrientation(orient9);
}

void CEngineLight::SetType(int lightType, bool dynamic)
{
    // FUN_004110c0 (thiscall, RET 8): the argument's bit 0 into Flags bit 0, then the type
    // switch. No null test.
    m_Flags = (unsigned char)((m_Flags & ~LIGHT_FLAG_DYNAMIC) |
                                              (dynamic ? LIGHT_FLAG_DYNAMIC : 0u));
    StoreType(this, lightType, true);
}

void CEngineLight::SetRangeRaw(float range)
{
    m_D3d.range = range; // FUN_004112f0. No push, no null test.
}

void CEngineLight::SetRadius(float radius)
{
    // FUN_00411300 (thiscall, RET 4). r*r stays on the x87 stack (double here), one float
    // store at the end. No null test.
    m_D3d.range = radius;
    m_D3d.attenuation0 = 1.f;
    m_D3d.attenuation1 = 0.f;
    double const radiusSq = (double)radius * (double)radius;
    m_D3d.attenuation2 = (float)(16.0 / radiusSq);
    PushLightUpdate(this);
}

void CEngineLight::SetDirection(Vector const* dir3)
{
    // FUN_00411470 (thiscall, RET 4). No null test.
    if (m_Type != LIGHT_POINT)
    {
        m_D3d.direction.x = dir3->x;
        m_D3d.direction.y = dir3->y;
        m_D3d.direction.z = -dir3->z;
    }
    m_Orient.e[0][2] = -dir3->x;
    m_Orient.e[1][2] = -dir3->y;
    m_Orient.e[2][2] = -dir3->z;

    PushLightUpdate(this);
}

void CEngineLight::SetColorBytes(unsigned char const rgb[3])
{
    // FUN_004114f0 (thiscall, RET 4): no test of the light or the byte pointer.
    SetColorFromBytes(this, rgb);
}

void CEngineLight::SetColorBytesAlt(unsigned char const rgb[3])
{
    // FUN_004115b0 (thiscall, RET 4): the same body; no tests.
    SetColorFromBytes(this, rgb);
}

void CEngineLight::SetConeAngle(float degreesFullAngle)
{
    // FUN_00411670 (thiscall, RET 4) — no test of the light, and deliberately no
    // PushLightUpdate call, matching retail. Theta = Phi * 0.5 is exact either way.
    m_D3d.falloff = 1.f;
    m_D3d.phi = degreesFullAngle * (PI / 180.f);
    m_D3d.theta = m_D3d.phi * 0.5f;
}

double Vec3Length(Vector const* v)
{
    // FUN_00410190: the result stays on the x87 stack (returned as double).
    return sqrt(((double)v->x * v->x + (double)v->y * v->y) +
                (double)v->z * v->z);
}

void Vec3Negate(Vector* out, Vector const* in)
{
    // FUN_00411350 (thiscall on In): all loads happen before the stores; no null tests.
    out->x = -in->x;
    out->y = -in->y;
    out->z = -in->z;
}

void ScaleVec3(float* out, float const* v, float scalar)
{
    // FUN_00411d60, no null test. Out may alias V, as texture_panels.cpp's second call does.
    out[0] = scalar * v[0];
    out[1] = scalar * v[1];
    out[2] = scalar * v[2];
}

void PackNibbleByte(unsigned int* out, int hi, unsigned int lo)
{
    // FUN_00411c50 (thiscall on Out, RET 8): (Lo & 0xf) | (Hi << 4). No null test.
    unsigned int const shifted = (unsigned int)hi << 4;
    *out = ((shifted ^ lo) & 0xf) ^ shifted;
}

unsigned char* EngineLightPackColorBytes(unsigned char* out4, ColorRGB const* rgb3)
{
    // FUN_00411bc0 — __thiscall on the 4-byte output, RET 4. Each channel is _ftol'd and clamped
    // to [0, 0xFF]; retail converts index 2, then 1, then 0, and stores them back in place, so
    // Out4[i] comes from Rgb3[i]. Alpha is 0xFF.
    int blue = (int)rgb3->b;
    if (blue < 0)
        blue = 0;
    else if (blue > 0xff)
        blue = 0xff;
    int green = (int)rgb3->g;
    if (green < 0)
        green = 0;
    else if (green > 0xff)
        green = 0xff;
    int red = (int)rgb3->r;
    if (red < 0)
        red = 0;
    else if (red > 0xff)
        red = 0xff;
    out4[0] = (unsigned char)red;
    out4[2] = (unsigned char)blue;
    out4[1] = (unsigned char)green;
    out4[3] = 0xff;
    return out4;
}

float* EngineLightUnpackColorBytes(unsigned char const* bytes3, float* outRGB3)
{
    // FUN_00411c80 — __thiscall on the bytes, RET 4.
    outRGB3[0] = (float)bytes3[0] * (1.f / 255.f);
    outRGB3[1] = (float)bytes3[1] * (1.f / 255.f);
    outRGB3[2] = (float)bytes3[2] * (1.f / 255.f);
    return outRGB3;
}

int EngineLightParseType(char const* text)
{
    // FUN_00411cd0.
    if (_stricmp(text, "AMBIENT") == 0)
        return LIGHT_AMBIENT;
    if (_stricmp(text, "POINT") == 0)
        return LIGHT_POINT;
    if (_stricmp(text, "CONE") == 0)
        return LIGHT_SPOT;
    if (_stricmp(text, "DIRECTIONAL") == 0)
        return LIGHT_DIRECTIONAL;

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: invalid [LightSource] type = '%s'", g_EngineLightCpp, 0x2ec,
          text);
    return LIGHT_NONE;
}

void MatrixSetColumn2(Matrix* matrix9, Vector const* vec3)
{
    // FUN_00411f70 — __thiscall on the 3x3, RET 4.
    matrix9->e[0][2] = vec3->x;
    matrix9->e[1][2] = vec3->y;
    matrix9->e[2][2] = vec3->z;
}

FLightCurveName* FLightCurveName::Init(char const* source)
{
    // FUN_00411f00 — __thiscall, RET 4.
    this->m_Len = 0;
    m_Text[0] = '\0';
    if (source == nullptr)
    {
        this->m_Len = 0;
        m_Text[0] = '\0';
        return this;
    }
    unsigned len = (unsigned)strlen(source);
    if (len >= 0x80)
        len = 0x7f;
    memcpy(m_Text, source, len);
    m_Text[len] = '\0';
    this->m_Len = len;
    return this;
}

void CEngineLight::SetAttenCurve(char const* graphName)
{
    // FUN_00411d90 — __thiscall, RET 4.
    if (m_Type == LIGHT_AMBIENT)
    {
        // An ambient light takes the graph as its ambient curve instead.
        if (m_AmbientCurve != nullptr)
        {
            m_AmbientCurve->Release();
            m_AmbientCurve = nullptr;
        }
        IGraph* const graph = GraphLibraryFind(graphName);
        if (graph != nullptr)
        {
            m_AmbientCurve = graph;
            m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_HAS_CURVE);
            return;
        }
        MessageBoxA(nullptr, graphName, "Error: unknown graph name", 0);
        return;
    }

    if (m_ZoneCurve != nullptr)
    {
        m_ZoneCurve->Release();
        m_ZoneCurve = nullptr;
    }
    IGraph* const graph = GraphLibraryFind(graphName);
    if (graph == nullptr)
    {
        MessageBoxA(nullptr, graphName, "Error: unknown graph name", 0);
        return;
    }
    if (m_Type != LIGHT_POINT && m_Type != LIGHT_SPOT && m_Type != LIGHT_DIRECTIONAL)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid dynamic light type (%s)", g_EngineLightCpp,
              0x360, graphName);
    }
    m_ZoneCurve = graph;
    m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_HAS_CURVE);
}

void CEngineLight::SetColorCurve(char const* graphName, float period)
{
    // FUN_00411e90 — __thiscall, RET 8.
    if (m_ColorCurve != nullptr)
    {
        m_ColorCurve->Release();
        m_ColorCurve = nullptr;
    }
    IGraph* const graph = GraphLibraryFind(graphName);
    if (graph == nullptr)
    {
        MessageBoxA(nullptr, graphName, "Error: unknown graph name", 0);
        return;
    }
    m_ColorCurve = graph;
    m_ColorCurvePeriod = period;
    m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_HAS_CURVE);
}

bool CEngineLight::ReadValue(char const* name, char const* value)
{
    // FUN_00411690 — __thiscall, RET 8. Every recognised key returns true; ValueNum fields are
    // read highest index first, as retail does.
    if (_stricmp(name, "pos") == 0)
    {
        Vector pos;
        pos.z = (float)ValueNum(value, 2);
        pos.y = (float)ValueNum(value, 1);
        pos.x = (float)ValueNum(value, 0);
        m_Position = pos;
        if (m_Type != LIGHT_DIRECTIONAL)
        {
            m_D3d.position.x = m_Position.x;
            m_D3d.position.y = m_Position.y;
            m_D3d.position.z = -m_Position.z;
        }
        PushLightUpdate(this); // FUN_00410ec0
        return true;
    }

    if (_stricmp(name, "range") == 0)
    {
        m_D3d.range = (float)ValueNum(value, 0);
        return true;
    }

    if (_stricmp(name, "color") == 0)
    {
        ColorRGB rgb;
        rgb.b = (float)ValueNum(value, 2);
        rgb.g = (float)ValueNum(value, 1);
        rgb.r = (float)ValueNum(value, 0);
        // Through a clamped byte quad and back, so the colour is quantised to 1/255 steps.
        unsigned char packed[4];
        EngineLightPackColorBytes(packed, &rgb);
        float color[3];
        float const* const unpacked = EngineLightUnpackColorBytes(packed, color);
        this->m_Color.r = unpacked[0];
        this->m_Color.g = unpacked[1];
        this->m_Color.b = unpacked[2];
        m_D3d.diffuse[0] = this->m_Color.r;
        m_D3d.diffuse[1] = this->m_Color.g;
        m_D3d.diffuse[2] = this->m_Color.b;
        m_D3d.diffuse[3] = 1.0f;
        PushLightUpdate(this);
        return true;
    }

    if (_stricmp(name, "type") == 0)
    {
        // FUN_00411cd0 and FUN_004110c0(type, false) inlined; the FDUMP flag word there comes
        // out of FUN_00411c50(0x10000, 1) = 0x100001, the same constant.
        SetType(EngineLightParseType(value), false);
        return true;
    }

    if (_stricmp(name, "attenuation") == 0)
    {
        float const atten2 = (float)ValueNum(value, 2);
        float const atten1 = (float)ValueNum(value, 1);
        m_D3d.attenuation0 = (float)ValueNum(value, 0);
        m_D3d.attenuation1 = atten1;
        m_D3d.attenuation2 = atten2;
        return true;
    }

    if (_stricmp(name, "direction") == 0)
    {
        Vector dir;
        dir.z = (float)ValueNum(value, 2);
        dir.y = (float)ValueNum(value, 1);
        dir.x = (float)ValueNum(value, 0);
        // FUN_00410190's length, unrounded; no zero test.
        double const length = sqrt((double)dir.x * dir.x +
                                   (double)dir.y * dir.y +
                                   (double)dir.z * dir.z);
        double const invLength = 1.0 / length;
        dir.x = (float)(dir.x * invLength);
        dir.y = (float)(dir.y * invLength);
        dir.z = (float)(dir.z * invLength);
        if (m_Type != LIGHT_POINT)
        {
            m_D3d.direction.x = dir.x;
            m_D3d.direction.y = dir.y;
            m_D3d.direction.z = -dir.z;
        }
        Vector negated;
        Vec3Negate(&negated, &dir);                  // FUN_00411350
        MatrixSetColumn2(&m_Orient, &negated);  // FUN_00411f70 on light +0x74
        PushLightUpdate(this);
        return true;
    }

    if (_stricmp(name, "ambient_curve") == 0)
    {
        if (m_AmbientCurve != nullptr)
        {
            m_AmbientCurve->Release();
            m_AmbientCurve = nullptr;
        }
        IGraph* const graph = GraphLibraryFind(value);
        if (graph != nullptr)
        {
            m_AmbientCurve = graph;
            m_Flags = (unsigned char)(m_Flags | LIGHT_FLAG_HAS_CURVE);
            return true;
        }
        MessageBoxA(nullptr, value, "Error: unknown graph name", 0);
        return true;
    }

    if (_stricmp(name, "atten_curve") == 0)
    {
        // "atten_curve = graph[, type]": an optional light type first, then the graph.
        char const* const typeName = StringIndex(value, 1);
        if (typeName != nullptr && typeName[0] != '\0')
            SetType(EngineLightParseType(typeName), false);
        SetAttenCurve(StringIndex(value, 0));
        return true;
    }

    if (_stricmp(name, "color_curve") != 0)
        return false;

    FLightCurveName curveName;
    curveName.Init(StringIndex(value, 0));
    float const period = (float)ValueNum(value, 1);
    SetColorCurve(curveName.m_Text, period);
    return true;
}

bool CEngineLight::AffectsPoint(float const* point3, float extraRadius) const
{
    // FUN_00410a40 (thiscall, RET 8). No null test.
    if ((m_Flags & LIGHT_FLAG_ENABLED) == 0)
        return false;

    if (m_Type == LIGHT_DIRECTIONAL && (m_Flags & LIGHT_FLAG_HAS_CURVE) == 0)
        return true;

    // Kept on the x87 stack (double here); true only when strictly greater (ordered).
    double const dx = (double)point3[0] - m_Position.x;
    double const dy = (double)point3[1] - m_Position.y;
    double const dz = (double)point3[2] - m_Position.z;
    double const reach = (double)m_D3d.range + extraRadius;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    return reach * reach > distSq;
}

bool CEngineLight::GetEffectiveColor(float dist, float* outColor3)
{
    // DAT_005c89c8, a double.
    double const INV255 = 1.0 / 255.0;

    outColor3[0] = m_Color.r;
    outColor3[1] = m_Color.g;
    outColor3[2] = m_Color.b;

    bool modified = false;
    if (m_ColorCurve != nullptr)
    {
        // Range {wrap, 0, m_ColorCurvePeriod}; retail writes only the flag byte of m_Clamp's dword.
        GraphRange period;
        period.m_Clamp = 0;
        period.m_Min = 0.0f;
        period.m_Max = m_ColorCurvePeriod;
        float const now = (float)GetClientElapsedTime(); // FUN_0042d660
        unsigned const packed = m_ColorCurve->EvaluateColor(now, &period);
        // Double-precision products, one float store each.
        outColor3[0] = (float)(((packed >> 0x10) & 0xff) * INV255 * outColor3[0]);
        outColor3[1] = (float)(((packed >> 8) & 0xff) * INV255 * outColor3[1]);
        outColor3[2] = (float)((packed & 0xff) * INV255 * outColor3[2]);
        modified = true;
    }

    if (m_ZoneCurve == nullptr)
        return modified;

    GraphRange reach;
    reach.m_Clamp = 1;
    reach.m_Min = 0.0f;
    reach.m_Max = m_D3d.range;
    // The unrounded result multiplies each channel.
    double const scale = m_ZoneCurve->Evaluate(dist, &reach);
    outColor3[0] = (float)(scale * outColor3[0]);
    outColor3[1] = (float)(scale * outColor3[1]);
    outColor3[2] = (float)(scale * outColor3[2]);
    modified = true;

    return modified;
}

Vector* CEngineLight::ComputeDirection(Vector* outDir3, float const* point, float* outDist)
{
    // FUN_00411370 (thiscall, RET 0xc). No null tests.
    int const type = this->m_Type;
    bool const towardPoint =
        (type == LIGHT_POINT) ||
        (((m_Flags & LIGHT_FLAG_HAS_CURVE) != 0) && (type == LIGHT_DIRECTIONAL || type == LIGHT_SPOT));

    if (point != nullptr && (towardPoint || outDist != nullptr))
    {
        // x87 precision: dx and dz stay on the stack, dy is rounded to a float.
        double const dx = static_cast<double>(point[0]) - m_Position.x;
        float const dy = point[1] - m_Position.y;
        double const dz = static_cast<double>(point[2]) - m_Position.z;
        double const len = sqrt((dz * dz + dx * dx) + static_cast<double>(dy) * dy);
        if (outDist != nullptr)
            *outDist = static_cast<float>(len);
        if (towardPoint)
        {
            // No zero test.
            double const inv = 1.0 / len;
            outDir3->x = static_cast<float>(dx * inv);
            outDir3->y = static_cast<float>(static_cast<double>(dy) * inv);
            outDir3->z = static_cast<float>(dz * inv);
            return outDir3;
        }
    }

    // Default: negate Orient column 2.
    outDir3->x = -m_Orient.e[0][2];
    outDir3->y = -m_Orient.e[1][2];
    outDir3->z = -m_Orient.e[2][2];
    return outDir3;
}

bool CEngineLight::Sample(float const* point, float* outDir3, float* inOutAmbient3,
                          float* outColor3)
{
    // FUN_00410960.
    if ((m_Flags & LIGHT_FLAG_ENABLED) == 0)
        return false;

    // Retail reuses the Point argument slot for the distance.
    Vector dir;
    float dist;
    Vector const* const result = ComputeDirection(&dir, point, &dist);
    outDir3[0] = result->x;
    outDir3[1] = result->y;
    outDir3[2] = result->z;

    // The return value is not read.
    GetEffectiveColor(dist, outColor3);

    if (m_Type != LIGHT_AMBIENT)
        return true;

    // The unrounded curve result is kept on the x87 stack.
    double scale = 1.0;
    if (m_AmbientCurve != nullptr)
    {
        GraphRange reach;
        reach.m_Clamp = 1;
        reach.m_Min = 0.0f;
        reach.m_Max = m_D3d.range;
        scale = m_AmbientCurve->Evaluate(dist, &reach);
    }
    // Each product rounded to a float before the add.
    float const addR = static_cast<float>(scale * outColor3[0]);
    float const addG = static_cast<float>(scale * outColor3[1]);
    float const addB = static_cast<float>(scale * outColor3[2]);
    inOutAmbient3[0] = addR + inOutAmbient3[0];
    inOutAmbient3[1] = addG + inOutAmbient3[1];
    inOutAmbient3[2] = addB + inOutAmbient3[2];
    return true;
}

void EngineLightGetAmbientRGBBytes(unsigned char* outRGB)
{
    // FUN_00410280.
    if (outRGB == nullptr)
        return;
    int packed;
    DALib::g_Pipeline->GetRenderState(D3DRS_AMBIENT, &packed);
    unsigned const bits = (unsigned)packed;
    outRGB[0] = (unsigned char)(bits >> 0x10);
    outRGB[1] = (unsigned char)(bits >> 8);
    outRGB[2] = (unsigned char)bits;
}

namespace
{
    void LinkIntoRegisteredList(CEngineLight* light)
    {
        // FUN_004104e0's list-insert arm: append at tail.
        CEngineLight* const oldTail = g_LightListTail;
        if (oldTail != nullptr)
            SetListNext(oldTail, light);
        else
            g_LightListHead = light;
        g_LightListTail = light;
        SetListPrev(light, oldTail);
        SetListNext(light, nullptr);
        ++g_LightListCount;

        // Unconditional in retail.
        DALib::g_Pipeline->SetLightEnable(&light->m_D3d, 1);
    }
}

bool CEngineLight::ApplyNearby(ICamera* camera, float const* pos3, ColorRGB* inOutAmbient)
{
    // FUN_004104e0 (thiscall, RET 0xc). No argument is tested.
    bool lit = false;
    Vector dir = {};
    if ((m_Flags & LIGHT_FLAG_ENABLED) != 0)
    {
        if ((m_Flags & LIGHT_FLAG_HAS_D3D) != 0)
        {
            ComputeDirection(&dir, nullptr, nullptr);
            lit = true;
        }
        else
        {
            float dist = -1.0f;
            ComputeDirection(&dir, pos3, &dist);

            if ((m_Flags & LIGHT_FLAG_HAS_CURVE) != 0 &&
                (m_Type == LIGHT_DIRECTIONAL || m_Type == LIGHT_SPOT))
            {
                if (m_Type != LIGHT_POINT)
                {
                    m_D3d.direction.x = dir.x;
                    m_D3d.direction.y = dir.y;
                    m_D3d.direction.z = -dir.z;
                }
                Vector neg;
                Vec3Negate(&neg, &dir);
                m_Orient.e[0][2] = neg.x;
                m_Orient.e[1][2] = neg.y;
                m_Orient.e[2][2] = neg.z;
                PushUpdate();
            }

            // FUN_00410850 always writes the colour; a modified one becomes the diffuse.
            float color[3];
            bool const colorMod = GetEffectiveColor(dist, color);
            if (colorMod)
            {
                m_D3d.diffuse[0] = color[0];
                m_D3d.diffuse[1] = color[1];
                m_D3d.diffuse[2] = color[2];
                m_D3d.diffuse[3] = 1.0f;
                PushLightUpdate(this);
            }

            // An ambient light adds its colour, scaled by its ambient curve at Dist when it has
            // one, to the accumulator.
            if (m_Type == LIGHT_AMBIENT)
            {
                float scale = 1.0f;
                if (m_AmbientCurve != nullptr)
                {
                    GraphRange reach;
                    reach.m_Clamp = 1;
                    reach.m_Min = 0.0f;
                    reach.m_Max = m_D3d.range;
                    scale = (float)m_AmbientCurve->Evaluate(dist, &reach);
                }
                ColorRGB scaled;
                ScaleVec3(&scaled.r, color, scale);
                inOutAmbient->r += scaled.r;
                inOutAmbient->g += scaled.g;
                inOutAmbient->b += scaled.b;
            }

            // Only an ordered "less" is unlit; unordered is lit.
            double const sum = ((double)color[2] + color[1]) + color[0];
            lit = !(sum < (double)(1.0f / 255.0f));
        }

        // DAT_00610588 as it is (no query here) -- non-zero goes soft.
        if (g_PipelineLightState != 0)
            SoftCameraRewriteLight(this, camera, &dir);
    }

    // Bit 4 (list link) follows bLit.
    unsigned char const oldFlags = m_Flags;
    bool const wasLinked = (oldFlags & LIGHT_FLAG_LINKED) != 0;
    if (wasLinked == lit)
        return lit;

    unsigned char const newFlags = (unsigned char)(
        ((((unsigned)lit << 4) ^ oldFlags) & LIGHT_FLAG_LINKED) ^ oldFlags);
    m_Flags = newFlags;
    if ((newFlags & LIGHT_FLAG_LINKED) != 0)
    {
        LinkIntoRegisteredList(this);
        return lit;
    }
    UnlinkFromList(this);
    return lit;
}

void EngineLightClearRegisteredList()
{
    // FUN_004101e0.
    CEngineLight* light = g_LightListHead;
    while (light != nullptr)
    {
        // Unconditional in retail.
        DALib::g_Pipeline->SetLightEnable(&light->m_D3d, 0);
        light->m_Flags = (unsigned char)(light->m_Flags & ~LIGHT_FLAG_LINKED);
        light = ListNext(light);
    }
    g_LightListHead = nullptr;
    g_LightListTail = nullptr;
    g_LightListCount = 0;
}

namespace
{
    // FUN_004104c0 (cdecl): clamp an int to [0, 0xff].
    int ClampColorByte(int value)
    {
        if (value < 0)
            return 0;
        if (value > 0xff)
            return 0xff;
        return value;
    }
}

void EngineLightApplyList(CEngineLight* const* lights, unsigned count, ICamera* camera,
                          float const* pos3)
{
    // FUN_004102c0.
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
    {
        // FUN_004101e0's walk, inlined in retail.
        EngineLightClearRegisteredList();
        DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
        return;
    }

    int packed = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_AMBIENT, &packed);
    const float INV255 = 1.0f / 255.0f;
    ColorRGB ambient;
    ambient.r = (float)(((unsigned)packed >> 16) & 0xff) * INV255;
    ambient.g = (float)(((unsigned)packed >> 8) & 0xff) * INV255;
    ambient.b = (float)((unsigned)packed & 0xff) * INV255;

    EngineLightClearRegisteredList();

    unsigned index = 0;
    for (index = 0; index < count; ++index)
        lights[index]->ApplyNearby(camera, pos3, &ambient);

    // Each float * 255.0 in double, truncated and clamped (G and B through FUN_004104c0).
    int const r = ClampColorByte((int)((double)ambient.r * 255.0));
    int const g = ClampColorByte((int)((double)ambient.g * 255.0));
    int const b = ClampColorByte((int)((double)ambient.b * 255.0));
    unsigned out = (unsigned)r | 0xffffff00;
    out = (out << 8) | (unsigned)g;
    out = (out << 8) | (unsigned)b;
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, (int)out);
}

namespace
{
    // DAT_0067556c / DAT_00675570 / DAT_00675574 -- the gamelit enable list: count, head, tail,
    // chained through CGameLight::ListNext (+0xc8) / ListPrev (+0xcc).
    int g_GameLightCount = 0;
    CGameLight* g_GameLightHead = nullptr;
    CGameLight* g_GameLightTail = nullptr;

    // GameLight vtable slots 0 / 1 / 2, as retail dispatches them.

    void GameLightCallDestroy(CGameLight* light)
    {
        delete light;
    }

    bool GameLightCallEnable(CGameLight* light)
    {
        return light->Enable();
    }

    void GameLightCallDisable(CGameLight* light)
    {
        light->Disable();
    }
}

// The GameLight base subobject is at +0; null remains null.
CEngineLight* EngineLightGameListHead()
{
    return g_GameLightHead;
}

CEngineLight* EngineLightGameListNext(CEngineLight* light)
{
    // +0xc8 of the GameLight containing this EngineLight base.
    return static_cast<CGameLight*>(light)->m_ListNext;
}

// FUN_00537690, thiscall on a GameLight.
bool CGameLight::Enable()
{
    if (((m_Flags >> 3) & 1) != 0)
        return true;
    if (!CEngineLight::Enable())
        return false;
    // Append at the tail, count and reference.
    m_ListPrev = g_GameLightTail;
    if (g_GameLightTail != nullptr)
        g_GameLightTail->m_ListNext = this;
    else
        g_GameLightHead = this;
    g_GameLightTail = this;
    m_ListNext = nullptr;
    ++g_GameLightCount;
    ++m_RefCount;
    return true;
}

// FUN_005376f0, thiscall on a GameLight.
void CGameLight::Disable()
{
    if ((m_Flags & LIGHT_FLAG_ENABLED) == 0)
        return;
    CEngineLight::Disable();
    CGameLight* const prev = m_ListPrev;
    if (prev == nullptr)
    {
        g_GameLightHead = m_ListNext;
        if (g_GameLightHead != nullptr)
            g_GameLightHead->m_ListPrev = nullptr;
        else
            g_GameLightTail = nullptr;
    }
    else if (m_ListNext == nullptr)
    {
        g_GameLightTail = prev;
        prev->m_ListNext = nullptr;
    }
    else
    {
        prev->m_ListNext = m_ListNext;
        m_ListNext->m_ListPrev = m_ListPrev;
    }
    // Clear the links, count and reference; slot 0 (1) at <= 0.
    m_ListPrev = nullptr;
    m_ListNext = nullptr;
    --g_GameLightCount;
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        GameLightCallDestroy(this);
}

void EngineLightSetAmbientRGBBytes(unsigned char const rgb[3])
{
    // FUN_00410240. Retail does not test Rgb or DALib::g_Pipeline for null.
    unsigned packed = (unsigned)rgb[0] | 0xffffff00;
    packed = (packed << 8) | (unsigned)rgb[1];
    packed = (packed << 8) | (unsigned)rgb[2];
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, (int)packed);
}

namespace
{
    // DAT_00675558. LAB_00538a40 constructs it (FUN_00538a70) and registers FUN_00539000 with
    // atexit -- this object's static constructor and destructor.
    COwnerList<Light::CAnimationArch> g_LightAnimations;

    // DAT_006789a4 -- the GameLight block pool {m_ElementSize 0x12C, FreeList 0, m_MaxFreeCount -1,
    // m_CurrentFreeCount 0}, stored by the static initializer LAB_005374b0. FUN_00537a90 and
    // FUN_00537af0 allocate from it, FUN_005375a0 returns every deleted GameLight to it, and
    // FUN_00537ab0 shrinks it.
    Heap g_GameLightHeap(0x12c, -1);

}

CGameLight* GameLightConstruct(CGameLight* light)
{
    return ::new (light) CGameLight;
}

CGameLight::CGameLight() : CEngineLight(LIGHT_NONE)
{
    // FUN_005374e0 (thiscall). No null test; the list links +0xc8 / +0xcc are not written
    // (CGameLight::Enable sets them).
    m_RefCount = 1;
    memset(&m_Anim, 0, sizeof(m_Anim));
    m_Anim.m_CurrentIndex = -1;
    m_Anim.m_Elapsed = -1.0f;
    m_EngineIndex = 0xffffffff;
    TransformSetIdentity(m_LocalXform);
    m_VelocityX = 0.0f;
    m_VelocityY = 0.0f;
    m_VelocityZ = 0.0f;
}

CGameLight* GameLightCreatePoint(Vector const* pos3, unsigned char const rgb[3], float range)
{
    // FUN_00537af0 — __cdecl. The block comes straight from the pool (not through
    // FUN_00537a90).
    void* const mem = g_GameLightHeap.Malloc();
    // Retail (00537afe..00537b0b) skips only the constructor on a null block and then calls the
    // setters and Enable on null. The port returns null at once, as it does when the light
    // cannot be enabled; the caller (CLauncher muzzle flash, cli_launcher.cpp) tests for null.
    if (mem == nullptr)
        return nullptr;
    CGameLight* const light = GameLightConstruct(static_cast<CGameLight*>(mem));
    light->SetType(LIGHT_POINT, true);           // FUN_004110c0(1, 1)
    light->SetPosition(pos3);          // FUN_00410ef0
    light->SetColorBytesAlt(rgb);      // FUN_004115b0
    light->SetRadius(range);           // FUN_00411300
    if (light->Enable()) // vtable slot 1
        return light;

    int const remaining = --light->m_RefCount;
    if (remaining <= 0)
    {
        delete light;
    }
    // Retail (00537b62..00537b69) pushes the range as a double for this %d; the port passes it
    // as an int (truncated). Not reached: Enable always succeeds (CEngineLight::Enable).
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Could not load light of range %d",
          "E:\\FL\\Scratch\\Source\\Client\\space\\gamelit.cpp", 0x203,
          (int)range);
    return nullptr;
}

Light::CAnimationArch::CAnimationArch()
    : COwnerList<AnimFrame>(), m_NameLen(0), m_KeyBuffers(true)
{
    m_Name[0] = '\0';
}

Light::CAnimationArch::~CAnimationArch()
{
    // FUN_00538560: free() each spare copy and clear the slot; the member's and base's
    // destructors then run as in retail.
    for (MetaNode<void>* node = m_KeyBuffers.GetHead(); node != nullptr; node = node->next)
    {
        ::free(node->data);
        node->data = nullptr;
    }
}

void LightAnimationLoad(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
        return;

    do
    {
        if (!reader.IsHeader("LightAnim"))
            continue;

        Light::CAnimationArch* const anim = new Light::CAnimationArch();
        Light::AnimFrame* lastFrame = nullptr; // cleared per section
        if (reader.ReadValue())
        {
            do
            {
                if (reader.IsValue("name"))
                {
                    char const* const value = reader.GetValueString();
                    if (value == nullptr)
                    {
                        anim->m_NameLen = 0;
                        anim->m_Name[0] = '\0';
                    }
                    else
                    {
                        anim->m_NameLen = CopyBoundedString(anim->m_Name, 0x20, value);
                    }
                }
                else if (reader.IsValue("frame"))
                {
                    lastFrame = new Light::AnimFrame;
                    lastFrame->time = reader.GetValueFloat(0);
                    lastFrame->rgb[0] = (unsigned char)(
                        (int)reader.GetValueFloat(1));
                    lastFrame->rgb[1] = (unsigned char)(
                        (int)reader.GetValueFloat(2));
                    lastFrame->rgb[2] = (unsigned char)(
                        (int)reader.GetValueFloat(3));
                    lastFrame->intensity = reader.GetValueFloat(4);
                    // Only a positive (or unordered) intensity is kept.
                    if (lastFrame->intensity <= 0.0f)
                        lastFrame->intensity = 0.01f;
                    lastFrame->endMarker = 0;
                    anim->Append(lastFrame);
                }
            } while (reader.ReadValue());
        }

        if (lastFrame != nullptr)
            lastFrame->endMarker = -1;
        g_LightAnimations.Append(anim);
    } while (reader.ReadHeader());
}

void LightAnimationFreeAll()
{
    // FUN_00538ab0.
    g_LightAnimations.Free();
}

Light::CAnimationArch* GameLightFindAnimByName(char const* name)
{
    // FUN_00538e80.
    for (MetaNode<Light::CAnimationArch>* node = g_LightAnimations.GetHead(); node != nullptr;
         node = node->next)
    {
        if (_stricmp(node->data->m_Name, name) == 0)
            return node->data;
    }
    return nullptr;
}

void GameLightAnimSlot::BindAnimKeys(Light::CAnimationArch* anim, float rangeScale,
                                      float intensityScale, float timeScale, float startTime)
{
    // FUN_005388e0 — thiscall on the slot, RET 0x14.
    if (m_Def != nullptr)
    {
        m_Def->m_KeyBuffers.Append(static_cast<void*>(this->m_Keys));
        this->m_Keys = nullptr;
        m_Def = nullptr;
    }

    m_Def = anim;
    MetaNode<void>* spare = anim->m_KeyBuffers.GetHead();
    Light::AnimFrame* buffer;
    if (spare != nullptr)
        buffer = static_cast<Light::AnimFrame*>(spare->data);
    else
        buffer = static_cast<Light::AnimFrame*>(malloc(anim->Count() * sizeof(Light::AnimFrame)));
    anim->m_KeyBuffers.Remove(spare); // FUN_0043cf80; a null node is a no-op
    this->m_Keys = buffer;
    m_KeyCount = (int)m_Def->Count();

    int index = 0;
    for (MetaNode<Light::AnimFrame>* node = m_Def->GetHead(); node != nullptr;
         node = node->next)
    {
        this->m_Keys[index] = *node->data;
        this->m_Keys[index].time *= timeScale;
        this->m_Keys[index].intensity *= intensityScale;
        ++index;
    }

    m_Elapsed = startTime;
    this->m_RangeScale = rangeScale;
    m_CurrentIndex = 0;

    int const count = m_KeyCount;
    Light::AnimFrame const* const keys = this->m_Keys;
    // A last key at or before the start time (ordered) ends it here.
    if (keys[count - 1].time <= startTime)
    {
        m_CurrentIndex = -1;
        return;
    }
    for (int key = 0; key < count; ++key)
    {
        // Keys at or after the start time (and unordered ones) are skipped.
        if (keys[key].time < startTime)
            m_CurrentIndex = key;
    }
}

bool CGameLight::AttachAnim(Light::CAnimationArch* anim, float intensityScale, float timeScale,
                            float startTime)
{
    // FUN_00537960.
    this->m_Anim.BindAnimKeys(anim, m_D3d.range, intensityScale, timeScale,
                            startTime);
    bool const bound = this->m_Anim.m_Keys != nullptr;
    if (bound)
        ++m_RefCount;
    return bound;
}

void GameLightAnimSlot::TickAnim(float dt, CGameLight* light)
{
    // FUN_005386d0 — thiscall on the slot, RET 8.
    Light::AnimFrame* const keys = this->m_Keys;
    if (keys == nullptr)
        return;
    if (m_CurrentIndex < 0)
        return;

    int const count = m_KeyCount;
    Light::AnimFrame const* const last = &keys[count - 1];
    // The sum stays unrounded on the x87 stack for the compares.
    double const elapsed = (double)dt + this->m_Elapsed;
    this->m_Elapsed = (float)elapsed;

    // Before the last key (or unordered) scans forward.
    if (!(elapsed >= last->time))
    {
        for (int index = m_CurrentIndex; index < count; ++index)
        {
            // Only a key strictly before Elapsed moves the index.
            if (elapsed > keys[index].time)
                m_CurrentIndex = index;
        }
    }
    else
    {
        m_CurrentIndex = -1;
    }

    int const current = m_CurrentIndex;
    if (current != -1)
    {
        Light::AnimFrame const& from = keys[current];
        Light::AnimFrame const& to = keys[current + 1];
        // The blend is rounded to float before use.
        float const blend = (float)((elapsed - from.time) /
                                               ((double)to.time - from.time));

        // Per channel in double, truncated, low byte kept.
        unsigned char rgb[3];
        for (int channel = 0; channel < 3; ++channel)
        {
            int const delta =
                (int)to.rgb[channel] - (int)from.rgb[channel];
            rgb[channel] = (unsigned char)(
                (int)(delta * (double)blend + from.rgb[channel]));
        }
        light->SetColorBytesAlt(rgb); // FUN_004115b0

        double const intensity =
            ((double)to.intensity - from.intensity) * blend + from.intensity;
        light->SetRadius((float)(intensity * m_RangeScale));
        return;
    }

    if (last->endMarker == -1)
    {
        // FUN_005379b0, inlined in retail.
        light->AnimDetach();
        return;
    }

    light->SetColorBytesAlt(last->rgb);
    light->SetRadius(last->intensity * m_RangeScale);
}

CI3DMathEngine* g_GameLightMath = nullptr; // DAT_006789c0

void CGameLight::Tick(float dt)
{
    // FUN_00537860 (thiscall, RET 4). No null test on the light: both callers (the list walk
    // FUN_00538390 through vtable slot 3 and the equip light's tick) hand a live one.
    if ((m_Flags & LIGHT_FLAG_ENABLED) == 0)
        return;
    if (m_EngineIndex == 0xffffffff)
    {
        // x87 precision: the z product is rounded to a float before its add; x and y are
        // rounded once, after theirs.
        double const xv = (double)dt * (double)m_VelocityX;
        double const yv = (double)dt * (double)m_VelocityY;
        float const zv = (float)((double)dt * (double)m_VelocityZ);
        Vector pos;
        pos.x = (float)(xv + (double)m_Position.x);
        pos.y = (float)(yv + (double)m_Position.y);
        pos.z = (float)((double)zv + (double)m_Position.z);
        this->SetPosition(&pos);
    }
    else
    {
        // No null test on the engine or the result.
        const float* const instRaw = (const float*)DALib::g_Engine->GetInstanceTransform(
            m_EngineIndex);
        if (g_GameLightMath == nullptr)
            g_GameLightMath = Acquire3DMathEngine();
        Transform world;
        g_GameLightMath->MulTransform(world, *reinterpret_cast<Transform const*>(instRaw),
                                      m_LocalXform);
        Transform const copy = world;
        EngineLightSetTransform(this, &copy.rotation.e[0][0], &copy.translation);
    }
    if (m_Anim.m_Keys != nullptr)
        m_Anim.TickAnim(dt, this);
}

void GameLightTickAll(float dt)
{
    // FUN_00538390: each light's next is read before its vtable slot 3 runs.
    CGameLight* light = g_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        light->Tick(dt);
        light = next;
    }
}

void GameLightLeaveSystem()
{
    // FUN_005383c0.
    CGameLight* localHead = nullptr;
    CGameLight* localTail = nullptr;
    int localCount = 0;              // never read
    CGameLight* light = g_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        ++light->m_RefCount;
        // FUN_005379b0, inlined in retail.
        if (light->m_Anim.m_Keys != nullptr)
        {
            if (light->m_Anim.m_Def != nullptr)
            {
                // FUN_005ae700 on Def+0x38 with Keys.
                light->m_Anim.m_Def->m_KeyBuffers.Append(static_cast<void*>(light->m_Anim.m_Keys));
                light->m_Anim.m_Keys = nullptr;
                light->m_Anim.m_Def = nullptr;
            }
            GameLightCallDisable(light);
            int const afterDetach = --light->m_RefCount;
            if (afterDetach <= 0)
            {
                GameLightCallDestroy(light);
                // Retail (0x00538441) goes on with the destroyed light: it disables it again,
                // releases it a second time and may relink and re-enable it. The port moves on
                // to the next light.
                light = next;
                continue;
            }
        }
        GameLightCallDisable(light);
        int const remaining = --light->m_RefCount;
        if (remaining <= 0)
        {
            GameLightCallDestroy(light);
            // Retail (0x0053846d) skips the relink only for exactly 0 and relinks a light whose
            // count went negative after destroying it. The port relinks no destroyed light.
            light = next;
            continue;
        }
        light->m_ListPrev = localTail;
        if (localTail != nullptr)
            localTail->m_ListNext = light;
        else
            localHead = light;
        ++localCount;
        localTail = light;
        light->m_ListNext = nullptr;
        light = next;
    }
    (void)localCount;

    // Each local entry unlinked from its neighbours, its links cleared, then re-enabled.
    light = localHead;
    while (light != nullptr)
    {
        CGameLight* const prev = light->m_ListPrev;
        CGameLight* const next = light->m_ListNext;
        if (prev == nullptr)
        {
            if (next != nullptr)
                next->m_ListPrev = nullptr;
        }
        else if (next == nullptr)
        {
            prev->m_ListNext = nullptr;
        }
        else
        {
            prev->m_ListNext = next;
            next->m_ListPrev = light->m_ListPrev;
        }
        light->m_ListPrev = nullptr;
        light->m_ListNext = nullptr;
        GameLightCallEnable(light);
        light = next;
    }
}

void GameLightReleaseAll()
{
    // FUN_00538520. The list itself is not touched.
    CGameLight* light = g_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        int const remaining = --light->m_RefCount;
        if (remaining <= 0)
            GameLightCallDestroy(light);
        light = next;
    }
}

void* GameLightHeapAlloc(size_t size)
{
    // FUN_00537a90 — GameLight::operator new.
    if (size != 0x12c)
        return malloc(size);
    return g_GameLightHeap.Malloc();
}

void GameLightHeapShrink()
{
    // FUN_00537ab0.
    g_GameLightHeap.Shrink();
}

void CGameLight::AddRef()
{
    // FUN_00537ac0 (thiscall). No null test (every caller tests or dereferences the light
    // first).
    m_RefCount = m_RefCount + 1;
}

int CGameLight::Release()
{
    // FUN_00537ad0 (thiscall): at <= 0 the deleting destructor (vtable slot 0); the new count
    // returned. No null test.
    int const next = m_RefCount - 1;
    m_RefCount = next;
    if (next <= 0)
    {
        delete this;
    }
    return next;
}

void CGameLight::AnimDetach()
{
    // FUN_005379b0.
    if (m_Anim.m_Keys == nullptr)
        return;
    if (m_Anim.m_Def != nullptr)
    {
        m_Anim.m_Def->m_KeyBuffers.Append(static_cast<void*>(m_Anim.m_Keys));
        m_Anim.m_Keys = nullptr;
        m_Anim.m_Def = nullptr;
    }

    Disable(); // vtable slot 2
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        delete this; // vtable slot 0
}

void CGameLight::Load(INIReader* reader)
{
    // FUN_00537a40 — __thiscall, RET 4: every value of the [LightSource] section goes to
    // FUN_00411690 (value string fetched before the key name, as retail does), then vtable
    // slot 1 (enable).
    while (reader->ReadValue())
    {
        char const* const value = reader->GetValueString();
        char const* const name = reader->GetNamePtr();
        this->ReadValue(name, value);
    }
    Enable(); // vtable slot 1
}

CEngineLight::~CEngineLight()
{
    DestructLightBody(this);
}

CGameLight::~CGameLight()
{
    Light::CAnimationArch* const def = m_Anim.m_Def;
    if (def != nullptr)
    {
        def->m_KeyBuffers.Append(static_cast<void*>(m_Anim.m_Keys));
        m_Anim.m_Keys = nullptr;
        m_Anim.m_Def = nullptr;
    }
}

void CGameLight::operator delete(void* memory)
{
    g_GameLightHeap.Free(memory);
}

