// The jump gate tunnel: its spline curves, ini loader, per-frame update and draw.
//
// The classes are declared in GateTunnel.h.
//
// Retail: freelancer.exe, Client\Space\GateTunnel.cpp.

#include "GateTunnel.h"

#include "Space/Objects/ClientShipGameobj.h"  // CClientShipGameobj::GetObject
#include "Common/Object.h"  // CObject::beam_object (vt+0x7c)
#include "Common/INIReader.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Common/ClientMath.h"
#include "Space/HUD/HUDTarget.h"      // HUDTransformPoint (FUN_004e7090)
#include "Space/Cameras/SpaceCamera.h"    // AsCamera
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h" // FDUMP
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h" // ITextureLibrary2

#include <cmath>
#include <cstdlib>
#include <new>
#include "Common/ColorRGB.h"
#include "Port/OptionalFixes.h" // FL_FIX_GATE_TUNNEL_BLUE

// Helpers local to this file.
namespace
{
    // .rdata 0x005da560.
    char const* const g_GateTunnelCpp = "E:\\FL\\Scratch\\Source\\Client\\Space\\GateTunnel.cpp";

    // DAT_005da778 -- 1/32767 as a float: rand() onto [0, 1].
    float const RAND_UNIT = 1.0f / 32767.0f;
    // DAT_005caeec -- 1/32768 as a float: the light jitter's rand() onto [0, 1).
    float const RAND_HALF_UNIT = 1.0f / 32768.0f;
    // DAT_005c7f68 -- 1/255 as a float, the loader's byte-to-colour scale.
    float const INV255 = 1.0f / 255.0f;
    // DAT_005da774 -- 2*pi as a float.
    float const TWO_PI = 6.2831855f;
    // DAT_005da738 -- the path step BuildFrame looks ahead by (a double).
    double const FRAME_EPS = 5e-6;

    // DAT_00613254 / DAT_00613258 / DAT_0061325c: .data dwords 3, 3, 1 with no writer in the
    // exe. Update and RebuildColorOffsets add them (+1) into the scroll shift (8); Update
    // subtracts the first and third (+1) from the control-point count for the scroll limit.
    int const SCROLL_HEAD = 3;
    int const SCROLL_TAIL = 3;
    int const SCROLL_PAD = 1;
    // DAT_00613260 -- the light direction's jitter weight (6.0).
    float const LIGHT_DIR_WEIGHT = 6.0f;
    // DAT_00613264 -- a .data byte 1 with no writer: whether Update moves the ship along the path.
    bool const MOVE_ALONG_PATH = true;
    // DAT_00613268 -- how far ahead of the ship Update samples the path for its heading.
    float const SHIP_LOOK_AHEAD = 0.02f;
    // DAT_0061326c -- EmitLayer's per-strip growth of the path step.
    float const STEP_GROWTH = 1.1f;
    // DAT_00613270 -- EmitLayer's alpha ramp bias.
    float const ALPHA_BIAS = 0.05f;

    // DAT_00674fbc -- Draw's call counter (written, never read).
    unsigned g_GateTunnelDrawCount = 0;
    // DAT_00674fb8 -- EmitLayer's ring-step counter (written, never read).
    unsigned g_GateTunnelRingVertCount = 0;
    // DAT_00674fb4 -- EmitLayer's 3DMathEngine, acquired on first use at both Rotate sites.
    CI3DMathEngine* g_GateTunnelMath = nullptr;

    // The draw-side face of the csys transform the tunnel keeps at +0x230 (same 0x30 layout).
    static_assert(sizeof(Transform) == sizeof(Transform), "Transform and Transform share 0x30");
    Transform const* AsFTransform(Transform const* xform)
    {
        return xform;
    }

    // The inlined draw `rand() * DAT_005da778 * (Maximum - Minimum) + Minimum`, rounded to float.
    float RandomInRange(float minimum, float maximum)
    {
        return (float)((double)rand() * RAND_UNIT *
                                      ((double)maximum - minimum) +
                                  minimum);
    }

    // FUN_00410190 -- sqrt((x*x + y*y) + z*z), unrounded.
    double VectorLength(Vector const* v)
    {
        return sqrt((double)v->x * v->x + (double)v->y * v->y +
                    (double)v->z * v->z);
    }

    // EmitLayer's inlined Brightness sample: the curve at T as
    // FUN_00501810 computes it, except that the fraction is rounded to a float and evaluated
    // through FUN_00501c40.
    double SampleWithFloatFraction(GateTunnelCurve const* curve, float t)
    {
        int const count = (int)curve->m_Coeffs.size();
        if (t == 1.0f)
            return curve->m_Samples.data()[count];
        double intPart = 0.0;
        float const frac =
            (float)modf((double)count * (double)t, &intPart);
        return (curve->m_Coeffs.data() + (int)intPart)->Eval(frac);
    }

    // The normalise the light code inlines twice.
    void NormalizeInPlace(Vector* v, double lengthSq)
    {
        double const invLength = 1.0 / sqrt(lengthSq);
        v->x = (float)(invLength * v->x);
        v->y = (float)(invLength * v->y);
        v->z = (float)(invLength * v->z);
    }
} // namespace

GateTunnelList g_GateTunnels;

GateTunnelList::~GateTunnelList()
{
    // FUN_004fe0f0 (atexit, via LAB_004fe0e0): each non-null element deleted, the end re-read
    // after each; the base destructor then frees the storage.
    for (size_t index = 0; index < size(); ++index)
    {
        CGateTunnel* const tunnel = (*this)[index];
        if (tunnel != nullptr)
            delete tunnel;
    }
}

// ---------------------------------------------------------------------------------------------
// The spline

double GateTunnelCoeff::Eval(float t) const
{
    // FUN_00501c40: Horner form, unrounded.
    return (((double)t * m_C3 + m_C2) * t + m_C1) * t + m_C0;
}

void GateTunnelSolveSpline(float const* y, int n, std::vector<GateTunnelCoeff>* out)
{
    // FUN_005018a0: a natural cubic spline through Y[0..N].
    out->clear();

    // Three scratch vectors of N + 1 zeros: the eliminated diagonal, the right-hand side and
    // the tangents.
    std::vector<float> gammaStore((size_t)(n + 1), 0.0f);
    std::vector<float> deltaStore((size_t)(n + 1), 0.0f);
    std::vector<float> tangentStore((size_t)(n + 1), 0.0f);
    float* const gamma = gammaStore.data();
    float* const delta = deltaStore.data();
    float* const d = tangentStore.data();

    gamma[0] = 0.5f;
    for (int index = 1; index < n; ++index)
        gamma[index] = (float)(1.0 / (4.0 - gamma[index - 1]));
    gamma[n] = (float)(1.0 / (2.0 - gamma[n - 1]));

    delta[0] = (float)(((double)y[1] - y[0]) * gamma[0] * 3.0);
    for (int index = 1; index < n; ++index)
    {
        delta[index] = (float)(
            (((double)y[index + 1] - y[index - 1]) * 3.0 - delta[index - 1]) *
            gamma[index]);
    }
    delta[n] = (float)(
        (((double)y[n] - y[n - 1]) * 3.0 - delta[n - 1]) * gamma[n]);

    // Back substitution.
    d[n] = delta[n];
    for (int index = n - 1; index >= 0; --index)
        d[index] = (float)(delta[index] - (double)d[index + 1] * gamma[index]);

    // N segments.
    out->resize((size_t)n);
    GateTunnelCoeff* const coeffs = out->data();
    for (int index = 0; index < n; ++index)
    {
        coeffs[index].m_C0 = y[index];
        coeffs[index].m_C1 = d[index];
        coeffs[index].m_C2 = (float)(
            ((double)y[index + 1] - y[index]) * 3.0 -
            ((double)d[index] + d[index]) - d[index + 1]);
        coeffs[index].m_C3 = (float)(
            ((double)y[index] - y[index + 1]) * 2.0 + d[index] + d[index + 1]);
    }
}

GateTunnelCurve::GateTunnelCurve()
    : m_Minimum(0.0f)
    , m_Maximum(1.0f)
{
    // FUN_00501720 builds the two empty vectors; the tunnel constructor then stores
    // [+0x20] = 0 and [+0x24] = 1.0 on each of the nine curves.
}

double GateTunnelCurve::Sample(float t) const
{
    // FUN_00501810. Exactly T == 1 returns the last control value; anything else, NaN
    // included, evaluates segment int(Count * T) at the fraction.
    int const count = (int)m_Coeffs.size();
    if (t == 1.0f)
        return m_Samples.data()[count];
    double intPart = 0.0;
    double const frac = modf((double)count * (double)t, &intPart);
    GateTunnelCoeff const* const coeff = m_Coeffs.data() + (int)intPart;
    return ((frac * coeff->m_C3 + coeff->m_C2) * frac + coeff->m_C1) * frac + coeff->m_C0;
}

void GateTunnelCurve::Randomize(int count, float newMinimum, float newMaximum, int zeroHead,
                                 int zeroTail)
{
    // FUN_005012e0: a scratch vector of Count zeros, the range, the draws, the zeroed ends,
    // then the control values resized to Count, copied, and splined.
    std::vector<float> valueStore((size_t)count, 0.0f);
    float* const values = valueStore.data();
    m_Minimum = newMinimum;
    m_Maximum = newMaximum;
    for (int index = 0; index < count; ++index)
        values[index] = RandomInRange(m_Minimum, m_Maximum);
    for (int index = 0; index < zeroHead; ++index)
        values[index] = 0.0f;
    for (int index = count - zeroTail; index < count; ++index)
        values[index] = 0.0f;

    m_Samples.resize((size_t)count, 0.0f);
    float* const dest = m_Samples.data();
    for (int index = 0; index < count; ++index)
        dest[index] = values[index];
    GateTunnelSolveSpline(dest, count - 1, &m_Coeffs);
}

double GateTunnelCurve::Scroll(int shift)
{
    // FUN_00501470.
    int const count = (int)m_Samples.size();
    if (shift < 8 || count < 8)
        return 0.0;

    float* const values = m_Samples.data();
    int index = 0;
    for (; index < shift; ++index)
        values[index] = values[count - shift + index];
    for (; index < count; ++index)
        values[index] = RandomInRange(m_Minimum, m_Maximum);
    GateTunnelSolveSpline(values, count - 1, &m_Coeffs);
    // Integer division, negated.
    return (double)(-((count - shift) / (count - 1)));
}

void GateTunnelCurve::SetFromSamples(int count, float const* source, int stride)
{
    // FUN_00501750.
    m_Samples.resize((size_t)count, 0.0f);
    float* const values = m_Samples.data();
    for (int index = 0; index < count; ++index)
        values[index] = source[index * stride];
    GateTunnelSolveSpline(values, count - 1, &m_Coeffs);
}

GateTunnelLayer::GateTunnelLayer()
{
    // LAB_004ff090 is TextureRef's constructor (record null, +4 = -1); the other fields are
    // set only by the loader's [layer] section.
}

// ---------------------------------------------------------------------------------------------
// GateTunnel

CGateTunnel::CGateTunnel()
{
    // FUN_004fee30.
    m_ID.Clear();

    m_Frame.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    m_Frame.translation = {0.0f, 0.0f, 0.0f};
    m_LightDirection = {0.0f, 1.0f, 0.0f};

    m_ID.m_ID = CreateID("default");
    m_MaxRadius = 50.0f;
    m_MinRadius = 50.0f;
    m_MinRGB = {0.0f, 0.0f, 0.0f};
    m_MaxRGB = {0.0f, 0.0f, 0.0f};
    m_WriteDepthBuffer = 1;
    m_NumSplineControlPoints = 11;
    m_ZRange = 0.0f;
    m_YRange = 0.0f;
    m_XRange = 0.0f;
    m_FarRadiusFactor = 1.0f;
    m_MinSpeed = 3.0e-5f;         // 0x37fba882
    m_MaxSpeed = 0.06f;           // 0x3d75c28f
    m_TimeToMaxSpeed = 8.0f;
    m_NumTSteps = 200.0f;
    m_NumSSteps = 12.0f;
    m_MinRotation = -3.14159265f; // 0xc0490fdb
    m_MaxRotation = 3.14159265f;  // 0x40490fdb
    m_LayerCount = 0;
    m_State = GATE_TUNNEL_STATE_IDLE;

    // Slot 1, through the vtable just stored.
    EnterState0();
    m_Light = nullptr;
}

CGateTunnel::~CGateTunnel()
{
    // FUN_004ff0d0: each loaded layer's texture record goes back to the library (vt+0x38)
    // and is cleared.
    for (int index = 0; index < m_LayerCount; ++index)
    {
        GateTunnelLayer* const layer = &m_Layers[index];
        if (layer->texture.m_Texture != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(layer->texture.m_Texture);
            layer->texture.m_Texture = nullptr;
        }
    }

    // The tunnel light, disabled when enabled, then released.
    if (m_Light == nullptr)
        return;

    if ((m_Light->m_Flags & LIGHT_FLAG_ENABLED) != 0)
        GameLightVirtualDisable(m_Light);
    m_Light->Release();
    m_Light = nullptr;
    // The nine curves and the two layers' TextureRef destructors (FUN_00426de0) follow as
    // member destruction.
}

void CGateTunnel::EnterState0()
{
    // FUN_00501080.
    m_State = GATE_TUNNEL_STATE_IDLE;
    m_SegmentIndex = 0;
    m_Phase = 0.0f;
    m_SpeedClock = 0.0f;
    m_Ship = nullptr;
}

void CGateTunnel::EnterState1()
{
    // LAB_005010b0: every curve rebuilt from scratch.
    m_SpeedClock = 0.0f;
    RebuildPath(0);
    m_Radius.Randomize(m_NumSplineControlPoints, m_MinRadius, m_MaxRadius, 0, 0);
    m_Rotation.Randomize(m_NumSplineControlPoints, m_MinRotation, m_MaxRotation, 3, 0);
    RebuildColorOffsets(0);
    m_Brightness.Randomize(m_NumSplineControlPoints, 0.5f, 1.0f, 0, 0);

    // A GameLight; the pointer is used below without a test.
    void* const memory = GameLightHeapAlloc(0x12c);
    m_Light = memory != nullptr ? GameLightConstruct(static_cast<CGameLight*>(memory)) : nullptr;

    // Directional, at the origin, white, range 500000.
    m_Light->SetType(LIGHT_DIRECTIONAL, false);
    Vector const origin = {0.0f, 0.0f, 0.0f};
    m_Light->SetPosition(&origin);
    unsigned char const white[3] = {0xff, 0xff, 0xff};
    m_Light->SetColorBytesAlt(white);
    m_Light->SetRangeRaw(500000.0f);

    // The first rand() is kept as a double for z; the second becomes x.
    double const randZ = (double)rand() * RAND_HALF_UNIT;
    m_LightDirection.y = -5.0f;
    m_LightDirection.x = (float)((double)rand() * RAND_HALF_UNIT * 2.0 - 1.0);
    m_LightDirection.z = (float)(randZ * 2.0 - 1.0);
    NormalizeInPlace(&m_LightDirection,
                     (double)m_LightDirection.y * m_LightDirection.y +
                         (double)m_LightDirection.z * m_LightDirection.z +
                         (double)m_LightDirection.x * m_LightDirection.x);
    m_Light->SetDirection(&m_LightDirection);

    // A refused enable releases it; an accepted light is switched off again until Draw needs it.
    if (!m_Light->Enable())
    {
        m_Light->Release();
        m_Light = nullptr;
        return;
    }
    if ((m_Light->m_Flags & LIGHT_FLAG_ENABLED) != 0)
        GameLightVirtualDisable(m_Light);
}

void CGateTunnel::EnterState2()
{
    // LAB_00501290.
    m_SpeedClock = 0.0f;
}

void CGateTunnel::EnterState3()
{
    // FUN_005012a0.
    if (m_Light == nullptr)
        return;

    if ((m_Light->m_Flags & LIGHT_FLAG_ENABLED) != 0)
        GameLightVirtualDisable(m_Light);
    m_Light->Release();
    m_Light = nullptr;
}

void CGateTunnel::SetState(GateTunnelState newState)
{
    // FUN_004ff360: the state is stored first; 0..3 (unsigned) dispatch slot 1 + state.
    m_State = newState;
    switch (newState)
    {
    case GATE_TUNNEL_STATE_IDLE:
        EnterState0();
        break;
    case GATE_TUNNEL_STATE_JUMP_OUT:
        EnterState1();
        break;
    case GATE_TUNNEL_STATE_IN_TUNNEL:
        EnterState2();
        break;
    case GATE_TUNNEL_STATE_JUMP_IN:
        EnterState3();
        break;
    default:
        break;
    }
}

void CGateTunnel::RebuildPath(int shift)
{
    // FUN_00500a80.
    if (shift > 0)
    {
        // FUN_00501470's body inlined on X and Y (the return value is not computed); Z is not
        // scrolled.
        m_PathX.Scroll(shift);
        m_PathY.Scroll(shift);
        return;
    }

    int const count = m_NumSplineControlPoints;

    // X drawn from [-m_XRange/2, m_XRange/2], the first three values zeroed (unconditionally).
    std::vector<float> xStore;
    xStore.resize((size_t)count, 0.0f);
    float* const xValues = xStore.data();
    m_PathX.m_Minimum = (float)((double)m_XRange * -0.5);
    m_PathX.m_Maximum = (float)((double)m_XRange * 0.5);
    for (int index = 0; index < count; ++index)
        xValues[index] = RandomInRange(m_PathX.m_Minimum, m_PathX.m_Maximum);
    for (int index = 0; index < 3; ++index)
        xValues[index] = 0.0f;
    m_PathX.SetFromSamples(count, xValues, 1);

    m_PathY.Randomize(m_NumSplineControlPoints, (float)((double)m_YRange * -0.5),
                    (float)((double)m_YRange * 0.5), 3, 0);

    // Z falls away linearly.
    int const zCount = m_NumSplineControlPoints;
    std::vector<float> zStore;
    zStore.resize((size_t)zCount, 0.0f);
    float* const zValues = zStore.data();
    for (int index = 0; index < m_NumSplineControlPoints; ++index)
    {
        zValues[index] = (float)(
            -((double)index * m_ZRange / m_NumSplineControlPoints) - 5.0);
    }
    m_PathZ.SetFromSamples(m_NumSplineControlPoints, zValues, 1);
}

void CGateTunnel::RebuildColorOffsets(int shift)
{
    // FUN_00500de0.
    if (shift > 0)
    {
        // FUN_00501470's body inlined three times with the constant shift, not the argument.
        int const scrollShift = SCROLL_HEAD + SCROLL_PAD + SCROLL_TAIL + 1;
        m_ColorOffsetR.Scroll(scrollShift);
        m_ColorOffsetG.Scroll(scrollShift);
        m_ColorOffsetB.Scroll(scrollShift);
        return;
    }
    m_ColorOffsetR.Randomize(m_NumSplineControlPoints, m_MinRGB.x, m_MaxRGB.x, 0, 0);
    m_ColorOffsetG.Randomize(m_NumSplineControlPoints, m_MinRGB.y, m_MaxRGB.y, 0, 0);
    m_ColorOffsetB.Randomize(m_NumSplineControlPoints, m_MinRGB.z, m_MaxRGB.z, 0, 0);
}

void CGateTunnel::Update(float dt)
{
    // FUN_004ff3c0.
    if (m_State == GATE_TUNNEL_STATE_IDLE)
        return;

    if (m_State == GATE_TUNNEL_STATE_IN_TUNNEL || m_State == GATE_TUNNEL_STATE_JUMP_IN)
    {
        // The speed ramp, capped at 1 (NaN kept); the divide uses the unrounded clock.
        double const clock = (double)dt + m_SpeedClock;
        m_SpeedClock = (float)clock;
        double ratio = clock / m_TimeToMaxSpeed;
        if (1.0 < ratio)
            ratio = 1.0;

        if (MOVE_ALONG_PATH)
        {
            // The segment index truncates the unrounded
            // phase times (Count - 1).
            double const newPhase =
                (ratio * ((double)m_MaxSpeed - m_MinSpeed) + m_MinSpeed) * dt + m_Phase;
            m_Phase = (float)newPhase;
            m_SegmentIndex =
                (int)((double)(m_NumSplineControlPoints - 1) * newPhase);
        }

        // Near the end of the path everything scrolls and the ship moves back three segments.
        int const limit = m_NumSplineControlPoints - SCROLL_PAD - SCROLL_HEAD - 1;
        if (m_SegmentIndex >= limit)
        {
            int const scrollShift = SCROLL_TAIL + SCROLL_PAD + SCROLL_HEAD + 1;
            RebuildPath(scrollShift);
            if (scrollShift > 0)
                m_Rotation.Scroll(scrollShift);
            else
                m_Rotation.Randomize(m_NumSplineControlPoints, m_MinRotation, m_MaxRotation, 3, 0);
            if (scrollShift > 0)
                m_Radius.Scroll(scrollShift);
            else
                m_Radius.Randomize(m_NumSplineControlPoints, m_MinRadius, m_MaxRadius, 0, 0);
            RebuildColorOffsets(scrollShift);
            if (scrollShift > 0)
                m_Brightness.Scroll(scrollShift);
            else
                m_Brightness.Randomize(m_NumSplineControlPoints, 0.5f, 1.0f, 0, 0);

            double const segments = (double)(m_NumSplineControlPoints - 1);
            m_SegmentIndex = 3;
            m_Phase = (float)(m_Phase - (double)limit / segments +
                                       3.0 / segments);
        }

        if (MOVE_ALONG_PATH)
        {
            Transform const* const world = AsFTransform(&m_Frame);

            // The ship's point on the path (sampled Z, Y, X).
            float const ahead = (float)((double)SHIP_LOOK_AHEAD + m_Phase);
            float const here = m_Phase;
            Vector local;
            local.z = (float)m_PathZ.Sample(here);
            local.y = (float)m_PathY.Sample(here);
            local.x = (float)m_PathX.Sample(here);
            Vector point;
            HUDTransformPoint(world, &point, &local);
            m_ShipPosition = point;

            local.z = (float)m_PathZ.Sample(ahead);
            local.y = (float)m_PathY.Sample(ahead);
            local.x = (float)m_PathX.Sample(ahead);
            Vector aheadPoint;
            HUDTransformPoint(world, &aheadPoint, &local);

            Vector dir;
            dir.x = aheadPoint.x - m_ShipPosition.x;
            dir.y = aheadPoint.y - m_ShipPosition.y;
            dir.z = aheadPoint.z - m_ShipPosition.z;
            double const invDirLength = 1.0 / VectorLength(&dir);
            dir.x = (float)(dir.x * invDirLength);
            dir.y = (float)(dir.y * invDirLength);
            dir.z = (float)(dir.z * invDirLength);

            // FUN_00411350: the back axis N = -Dir.
            Vector back;
            back.x = -dir.x;
            back.y = -dir.y;
            back.z = -dir.z;

            // N x (0, 1, 0), negated -- the right axis (retail multiplies by the zeros).
            Vector cross;
            cross.x = (float)((double)back.y * 0.0 - back.z);
            cross.y = (float)((double)back.z * 0.0 -
                                         (double)back.x * 0.0);
            cross.z = (float)(back.x - (double)back.y * 0.0);
            Vector right;
            right.x = -cross.x;
            right.y = -cross.y;
            right.z = -cross.z;

            // up = N x R.
            Vector up;
            up.x = (float)((double)right.z * back.y -
                                      (double)right.y * back.z);
            up.y = (float)((double)back.z * right.x -
                                      (double)right.z * back.x);
            up.z = (float)((double)right.y * back.x -
                                      (double)back.y * right.x);

            // The columns of +0x280, each normalised.
            double const invRight = 1.0 / VectorLength(&right);
            m_ShipOrientation.e[0][0] = (float)(right.x * invRight);
            m_ShipOrientation.e[1][0] = (float)(right.y * invRight);
            m_ShipOrientation.e[2][0] = (float)(right.z * invRight);
            double const invUp = 1.0 / VectorLength(&up);
            m_ShipOrientation.e[0][1] = (float)(up.x * invUp);
            m_ShipOrientation.e[1][1] = (float)(up.y * invUp);
            m_ShipOrientation.e[2][1] = (float)(up.z * invUp);
            double const invBack = 1.0 / VectorLength(&back);
            m_ShipOrientation.e[0][2] = (float)(back.x * invBack);
            m_ShipOrientation.e[1][2] = (float)(back.y * invBack);
            m_ShipOrientation.e[2][2] = (float)(back.z * invBack);

            // The ship's CObject narrowed by 0x503 (null otherwise, and then called anyway) is
            // beamed there.
            if (m_Ship != nullptr)
            {
                CObject* obj = m_Ship->GetObject();
                if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SHIP))
                    obj = nullptr;
                obj->BeamObject(m_ShipPosition, m_ShipOrientation, false);
            }
        }
    }

    // An enabled tunnel light flickers in colour and direction.
    if (m_Light != nullptr && (m_Light->m_Flags & LIGHT_FLAG_ENABLED) != 0)
    {
        ColorRGB colour = {0.8f, 0.8f, 1.0f};
        float const randA = (float)((double)rand() * RAND_HALF_UNIT);
        double const dim =
            1.0 - (double)rand() * randA * (double)RAND_HALF_UNIT;
        colour.r = (float)(colour.r * dim);
        colour.g = (float)(colour.g * dim);
        colour.b = (float)(colour.b * dim);

        // Truncated and clamped to [0, 255], packed with alpha 0xff.
        ColorRGB scaled;
        ScaleVec3(&scaled.r, &colour.r, 255.0f);
        int blue = (int)scaled.b;
        if (blue < 0)
            blue = 0;
        else if (blue > 0xff)
            blue = 0xff;
        int green = (int)scaled.g;
        if (green < 0)
            green = 0;
        else if (green > 0xff)
            green = 0xff;
        int red = (int)scaled.r;
        if (red < 0)
            red = 0;
        else if (red > 0xff)
            red = 0xff;
        unsigned char const packed[4] = {(unsigned char)red,
                                         (unsigned char)green,
                                         (unsigned char)blue, 0xff};
        m_Light->SetColorBytes(packed);

        // Direction weighted by LIGHT_DIR_WEIGHT plus three fresh
        // [-1, 1) draws (the first goes to z, rounded to a float, the second to y, the third
        // to x), normalised as (x*x + y*y) + z*z.
        m_LightDirection.x = (float)((double)LIGHT_DIR_WEIGHT * m_LightDirection.x);
        m_LightDirection.y = (float)((double)LIGHT_DIR_WEIGHT * m_LightDirection.y);
        m_LightDirection.z = (float)((double)LIGHT_DIR_WEIGHT * m_LightDirection.z);
        double const randZ = (double)rand() * RAND_HALF_UNIT;
        double const randY = (double)rand() * RAND_HALF_UNIT;
        double const jitterX = (double)rand() * RAND_HALF_UNIT * 2.0 - 1.0;
        double const jitterY = randY * 2.0 - 1.0;
        float const jitterZ = (float)(randZ * 2.0 - 1.0);
        m_LightDirection.x = (float)(jitterX + m_LightDirection.x);
        m_LightDirection.y = (float)(jitterY + m_LightDirection.y);
        m_LightDirection.z = (float)((double)jitterZ + m_LightDirection.z);
        NormalizeInPlace(&m_LightDirection,
                         (double)m_LightDirection.x * m_LightDirection.x +
                             (double)m_LightDirection.y * m_LightDirection.y +
                             (double)m_LightDirection.z * m_LightDirection.z);
        m_Light->SetDirection(&m_LightDirection);
    }

    // Every layer's texture scrolls.
    for (int index = 0; index < m_LayerCount; ++index)
    {
        GateTunnelLayer* const layer = &m_Layers[index];
        layer->uOffset = (float)((double)dt * layer->du + layer->uOffset);
        layer->vOffset = (float)((double)dt * layer->dv + layer->vOffset);
    }
}

void CGateTunnel::Draw(CSpaceCamera* camera)
{
    // FUN_004ffab0.
    ++g_GateTunnelDrawCount;
    if (m_State == GATE_TUNNEL_STATE_IDLE)
        return;

    // A light that is off is switched on for the draw.
    if (m_Light != nullptr && (m_Light->m_Flags & LIGHT_FLAG_ENABLED) == 0)
        m_Light->Enable();

    Win3DApplyCamera(AsCamera(camera));
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(m_WriteDepthBuffer);
    Win3DEnable(WIN3D_BLEND);
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);

    // Each layer from 0.1 behind to 0.01 ahead of the ship, with the
    // step count negated around the call (the strips run backwards along the path).
    for (int index = 0; index < m_LayerCount; ++index)
    {
        m_NumTSteps = -m_NumTSteps;
        EmitLayer(0.1f, -0.01f, &m_Layers[index], index);
        m_NumTSteps = -m_NumTSteps;
    }

    Win3DEnable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(1);
    Win3DDisable(WIN3D_BLEND);
}

void CGateTunnel::BuildFrame(Transform* out, float t) const
{
    // FUN_004ffbb0. The look-ahead parameter steps back when stepping forward passes 1 (tested
    // on the unrounded sum; NaN keeps it).
    double const aheadSum = (double)t + FRAME_EPS;
    float ahead = (float)aheadSum;
    if (aheadSum > 1.0)
        ahead = (float)((double)t - FRAME_EPS);

    Transform const* const world = AsFTransform(&m_Frame);

    // The point at T (sampled Z, Y, X), then at the look-ahead.
    Vector local;
    local.z = (float)m_PathZ.Sample(t);
    local.y = (float)m_PathY.Sample(t);
    local.x = (float)m_PathX.Sample(t);
    Vector point;
    HUDTransformPoint(world, &point, &local);

    local.z = (float)m_PathZ.Sample(ahead);
    local.y = (float)m_PathY.Sample(ahead);
    local.x = (float)m_PathX.Sample(ahead);
    Vector aheadPoint;
    HUDTransformPoint(world, &aheadPoint, &local);

    // forward = -(Ahead - Point) / |Ahead - Point|.
    Vector delta;
    delta.x = aheadPoint.x - point.x;
    delta.y = aheadPoint.y - point.y;
    delta.z = aheadPoint.z - point.z;
    double const invLength = 1.0 / VectorLength(&delta);
    Vector forward;
    forward.x = (float)(-(delta.x * invLength));
    forward.y = (float)(-(delta.y * invLength));
    forward.z = (float)(-(delta.z * invLength));

    // F x (0, 1, 0), negated -- the left axis (not normalised).
    Vector cross;
    cross.x = (float)((double)forward.y * 0.0 - forward.z);
    cross.y = (float)((double)forward.z * 0.0 -
                                 (double)forward.x * 0.0);
    cross.z = (float)(forward.x - (double)forward.y * 0.0);
    Vector left;
    left.x = -cross.x;
    left.y = -cross.y;
    left.z = -cross.z;

    // up = F x L.
    Vector up;
    up.x = (float)((double)left.z * forward.y -
                              (double)left.y * forward.z);
    up.y = (float)((double)forward.z * left.x -
                              (double)left.z * forward.x);
    up.z = (float)((double)left.y * forward.x -
                              (double)forward.y * left.x);

    // Columns (left, up, forward), the point as translation.
    out->rotation.e[0][0] = left.x;
    out->rotation.e[0][1] = up.x;
    out->rotation.e[0][2] = forward.x;
    out->rotation.e[1][0] = left.y;
    out->rotation.e[1][1] = up.y;
    out->rotation.e[1][2] = forward.y;
    out->rotation.e[2][0] = left.z;
    out->rotation.e[2][1] = up.z;
    out->rotation.e[2][2] = forward.z;
    out->translation = point;
}

void CGateTunnel::EmitLayer(float t0, float t1, GateTunnelLayer* layer, int layerIndex)
{
    // FUN_004ffe50.
    float step = (float)(1.0 / m_NumTSteps);
    float const ringStep = (float)(1.0 / m_NumSSteps);

    // Layer 0 blends by alpha, layer 1 additively.
    if (layerIndex == 0)
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    else if (layerIndex == 1)
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_INV_SRC_ALPHA);
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_GateTunnelCpp, 0x21e,
              "Only two render layers in the jumpgate supported");
        return;
    }

    unsigned long textureFrame[5];
    DALib::g_TextureLib->GetTextureFrame(layer->texture.m_Texture, 0, textureFrame);

    // The window [T0, T1] around the ship, clamped to [0, 1] (NaN
    // kept); the span is measured against the unrounded start.
    double startSum = (double)t0 + m_Phase;
    if (1.0 < startSum)
        startSum = 1.0;
    else if (0.0 > startSum)
        startSum = 0.0;
    float const start = (float)startSum;
    double endSum = (double)t1 + m_Phase;
    if (1.0 < endSum)
        endSum = 1.0;
    else if (0.0 > endSum)
        endSum = 0.0;
    float const end = (float)endSum;
    float const span = (float)fabs((double)end - startSum);

    float t = start;
    for (;;)
    {
        // Forward steps run while T < End, backward ones while T > End.
        if (step > 0.0f)
        {
            if (!(t < end))
                break;
        }
        else if (!(t > end))
            break;

        // The step grows by STEP_GROWTH; the next T is clamped to 0 below
        // and to End in the step's direction.
        double const grownStep = (double)STEP_GROWTH * step;
        step = (float)grownStep;
        float const unclamped = (float)((double)t + grownStep);
        float next = unclamped;
        if (0.0f > unclamped)
            next = 0.0f;
        if (grownStep > 0.0)
        {
            if (end < next)
                next = end;
        }
        else if (end > next)
            next = end;

        // How far each end is from the ship, as a [0, 1] fraction.
        double nearFraction = fabs((double)t - m_Phase) / span;
        if (0.0 > nearFraction)
            nearFraction = 0.0;
        else if (nearFraction > 1.0)
            nearFraction = 1.0;
        float const fraction0 = (float)nearFraction;
        double farFraction = fabs((double)next - m_Phase) / span;
        if (0.0 > farFraction)
            farFraction = 0.0;
        else if (farFraction > 1.0)
            farFraction = 1.0;
        float const fraction1 = (float)farFraction;

        // The ring radius, blended toward m_FarRadiusFactor with distance.
        double const radius0 = m_Radius.Sample(t) * layer->radiusFactor;
        float const size0 =
            (float)((radius0 * m_FarRadiusFactor - radius0) * fraction0 + radius0);
        double const radius1 = m_Radius.Sample(next) * layer->radiusFactor;
        float const size1 =
            (float)((radius1 * m_FarRadiusFactor - radius1) * fraction1 + radius1);

        Transform frame0;
        BuildFrame(&frame0, t);
        Transform frame1;
        BuildFrame(&frame1, next);

        // Alpha from near to far (swapped for a backward step), cubed.
        float fromAlpha = layer->nearAlpha;
        float toAlpha = layer->farAlpha;
        if (step < 0.0f)
        {
            float const swap = fromAlpha;
            fromAlpha = toAlpha;
            toAlpha = swap;
        }
        double progress0 = fabs((double)t - start) / span + ALPHA_BIAS;
        if (!(progress0 < 1.0))
            progress0 = 1.0;
        double progress1 = fabs((double)next - start) / span + ALPHA_BIAS;
        if (!(progress1 < 1.0))
            progress1 = 1.0;
        double const alphaRange = (double)toAlpha - fromAlpha;
        float const alphaRangeStored = (float)alphaRange;
        float const alphaBase0 = (float)(alphaRange * progress0 + fromAlpha);
        float const alpha0 =
            (float)((double)alphaBase0 * alphaBase0 * alphaBase0);
        double const alphaBase1 = progress1 * alphaRangeStored + fromAlpha;
        float const alpha1 = (float)(alphaBase1 * alphaBase1 * alphaBase1);

#if FL_FIX_GATE_TUNNEL_BLUE
        // The colour offsets; the last sample stays unrounded. Retail samples the red curve
        // (+0x1b8) for blue as well (0x00500515 / 0x005005a0) and never reads the blue curve
        // (+0x208), so min_rgb / max_rgb blue had no effect; the port samples the blue curve.
        float const OffsetR0 = static_cast<float>(ColorOffsetR.Sample(T));
        float const OffsetR1 = static_cast<float>(ColorOffsetR.Sample(Next));
        float const OffsetG0 = static_cast<float>(ColorOffsetG.Sample(T));
        float const OffsetG1 = static_cast<float>(ColorOffsetG.Sample(Next));
        float const OffsetB0 = static_cast<float>(ColorOffsetB.Sample(T));
        double const OffsetB1 = ColorOffsetB.Sample(Next);
#else
        // The colour offsets. Retail quirk kept: blue reads the RED curve at +0x1b8 (the blue
        // one at +0x208 is built but never sampled); the last sample stays unrounded.
        float const offsetR0 = (float)m_ColorOffsetR.Sample(t);
        float const offsetR1 = (float)m_ColorOffsetR.Sample(next);
        float const offsetG0 = (float)m_ColorOffsetG.Sample(t);
        float const offsetG1 = (float)m_ColorOffsetG.Sample(next);
        float const offsetB0 = (float)m_ColorOffsetR.Sample(t);
        double const offsetB1 = m_ColorOffsetR.Sample(next);
#endif
        ColorRGB colour0;
        ColorRGB colour1;
        colour0.r = (float)((double)layer->color.x + offsetR0);
        colour0.g = (float)((double)layer->color.y + offsetG0);
        colour0.b = (float)((double)layer->color.z + offsetB0);
        colour1.r = (float)((double)layer->color.x + offsetR1);
        colour1.g = (float)((double)layer->color.y + offsetG1);
        colour1.b = (float)((double)layer->color.z + offsetB1);

        // Scaled by the brightness curve.
        double const brightness0 = SampleWithFloatFraction(&m_Brightness, t);
        colour0.r = (float)(colour0.r * brightness0);
        colour0.g = (float)(colour0.g * brightness0);
        colour0.b = (float)(brightness0 * colour0.b);
        double const brightness1 = SampleWithFloatFraction(&m_Brightness, next);
        colour1.r = (float)(colour1.r * brightness1);
        colour1.g = (float)(colour1.g * brightness1);
        colour1.b = (float)(brightness1 * colour1.b);

        Win3DBindTexture(reinterpret_cast<void*>(textureFrame[0]));
        Win3DBegin(WIN3D_TRIANGLE_STRIP);

        // One strip around the ring, while the (unrounded) angle stays <= 1 (NaN stops).
        float angle = 0.0f;
        for (;;)
        {
            double const radians = (double)angle * TWO_PI;
            double const cosA = cos(radians);
            double const sinA = sin(radians);
            Vector ring0;
            ring0.x = (float)(size0 * cosA);
            ring0.y = (float)(size0 * sinA);
            ring0.z = 0.0f;
            Vector ring1;
            ring1.x = (float)(size1 * cosA);
            ring1.y = (float)(size1 * sinA);
            ring1.z = 0.0f;

            // Each site acquires the engine when null.
            if (g_GateTunnelMath == nullptr)
                g_GateTunnelMath = Acquire3DMathEngine();
            Vector rotated0;
            g_GateTunnelMath->Rotate(rotated0, frame0, ring0);
            if (g_GateTunnelMath == nullptr)
                g_GateTunnelMath = Acquire3DMathEngine();
            Vector rotated1;
            g_GateTunnelMath->Rotate(rotated1, frame1, ring1);

            Win3DTexCoord2f((float)((double)angle + layer->uOffset),
                            (float)((double)t * layer->vScale +
                                               layer->vOffset));
            Win3DColor4f(colour0.r, colour0.g, colour0.b, alpha0);
            Win3DVertex3f((float)((double)frame0.translation.x + rotated0.x),
                          (float)((double)frame0.translation.y + rotated0.y),
                          (float)((double)frame0.translation.z + rotated0.z));

            Win3DTexCoord2f((float)((double)angle + layer->uOffset),
                            (float)((double)next * layer->vScale +
                                               layer->vOffset));
            Win3DColor4f(colour1.r, colour1.g, colour1.b, alpha1);
            Win3DVertex3f((float)((double)frame1.translation.x + rotated1.x),
                          (float)((double)frame1.translation.y + rotated1.y),
                          (float)((double)frame1.translation.z + rotated1.z));

            double const angleSum = (double)angle + ringStep;
            ++g_GateTunnelRingVertCount;
            angle = (float)angleSum;
            if (!(angleSum <= 1.0))
                break;
        }
        Win3DEnd();

        // The next strip starts at the unclamped step end.
        t = unclamped;
    }
}

// ---------------------------------------------------------------------------------------------
// The tunnel list

CGateTunnel* GateTunnelFind(IDString const* id)
{
    // FUN_004fedd0 (list DAT_00674f9c..DAT_00674fa0). The id is read once. No test of Id or of an
    // element.
    unsigned const wanted = id->m_ID;
    for (size_t index = 0; index < g_GateTunnels.size(); ++index)
    {
        CGateTunnel* const tunnel = g_GateTunnels[index];
        if (tunnel->m_ID.m_ID == wanted)
            return tunnel;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GateTunnel %s not found", g_GateTunnelCpp, 0xfc,
          id->GetString());
    return nullptr;
}

void CGateTunnel::SetShip(CClientShipGameobj* ship)
{
    // FUN_004ff3b0.
    this->m_Ship = ship;
}

void GateTunnelsClear()
{
    // FUN_004fe180: every non-null entry deleted, the bounds re-read after each.
    for (size_t index = 0; index < g_GateTunnels.size(); ++index)
    {
        CGateTunnel* const tunnel = g_GateTunnels[index];
        if (tunnel != nullptr)
            delete tunnel;
    }
    g_GateTunnels.clear();
}

void GateTunnelINILoad(char const* path)
{
    // FUN_004fe1c0.
    INIReader reader;
    if (!reader.Open(path, false))
        return;

    CGateTunnel* tunnel = nullptr;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("gate_tunnel"))
        {
            // operator new(0x2b8), null on failure; the keys below write through it unchecked.
            tunnel = new (std::nothrow) CGateTunnel();
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                    tunnel->m_ID.m_ID = CreateID(reader.GetValueString());
                else if (reader.IsValue("write_depth_buffer"))
                {
                    // Only an exact 0 clears it (NaN sets it).
                    tunnel->m_WriteDepthBuffer = reader.GetValueFloat(0) != 0.0f ? 1 : 0;
                }
                else if (reader.IsValue("num_spline_control_points"))
                    tunnel->m_NumSplineControlPoints = (int)reader.GetValueFloat(0);
                else if (reader.IsValue("x_range"))
                    tunnel->m_XRange = reader.GetValueFloat(0);
                else if (reader.IsValue("y_range"))
                    tunnel->m_YRange = reader.GetValueFloat(0);
                else if (reader.IsValue("z_range"))
                    tunnel->m_ZRange = reader.GetValueFloat(0);
                else if (reader.IsValue("min_radius"))
                    tunnel->m_MinRadius = reader.GetValueFloat(0);
                else if (reader.IsValue("max_radius"))
                    tunnel->m_MaxRadius = reader.GetValueFloat(0);
                else if (reader.IsValue("far_radius_factor"))
                    tunnel->m_FarRadiusFactor = reader.GetValueFloat(0);
                else if (reader.IsValue("min_speed"))
                    tunnel->m_MinSpeed = reader.GetValueFloat(0);
                else if (reader.IsValue("max_speed"))
                    tunnel->m_MaxSpeed = reader.GetValueFloat(0);
                else if (reader.IsValue("time_to_max_speed"))
                    tunnel->m_TimeToMaxSpeed = reader.GetValueFloat(0);
                else if (reader.IsValue("num_t_steps"))
                    tunnel->m_NumTSteps = reader.GetValueFloat(0);
                else if (reader.IsValue("num_s_steps"))
                    tunnel->m_NumSSteps = reader.GetValueFloat(0);
                else if (reader.IsValue("min_rotation"))
                    tunnel->m_MinRotation = reader.GetValueFloat(0);
                else if (reader.IsValue("max_rotation"))
                    tunnel->m_MaxRotation = reader.GetValueFloat(0);
                else if (reader.IsValue("min_rgb"))
                {
                    // Three byte values, read index 2, 1, 0, each times 1/255.
                    float const blue = (float)(
                        (double)reader.GetValueInt(2) * INV255);
                    float const green = (float)(
                        (double)reader.GetValueInt(1) * INV255);
                    float const red = (float)(
                        (double)reader.GetValueInt(0) * INV255);
                    tunnel->m_MinRGB = {red, green, blue};
                }
                else if (reader.IsValue("max_rgb"))
                {
                    float const blue = (float)(
                        (double)reader.GetValueInt(2) * INV255);
                    float const green = (float)(
                        (double)reader.GetValueInt(1) * INV255);
                    float const red = (float)(
                        (double)reader.GetValueInt(0) * INV255);
                    tunnel->m_MaxRGB = {red, green, blue};
                }
                // Any other key is ignored.
            }

            // With control points, every curve is built now.
            if (tunnel->m_NumSplineControlPoints > 0)
            {
                tunnel->RebuildPath(0);
                tunnel->m_Radius.Randomize(tunnel->m_NumSplineControlPoints, tunnel->m_MinRadius,
                                         tunnel->m_MaxRadius, 0, 0);
                tunnel->m_Rotation.Randomize(tunnel->m_NumSplineControlPoints, tunnel->m_MinRotation,
                                           tunnel->m_MaxRotation, 3, 0);
                tunnel->RebuildColorOffsets(0);
                tunnel->m_Brightness.Randomize(tunnel->m_NumSplineControlPoints, 0.5f, 1.0f, 0, 0);
            }

            g_GateTunnels.push_back(tunnel);
        }
        else if (reader.IsHeader("layer"))
        {
            // A third layer is refused.
            if (tunnel->m_LayerCount >= 2)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: more than two layers specified in gate tunnel %s",
                      g_GateTunnelCpp, 0xe9, tunnel->m_ID.GetString());
                continue;
            }

            // The next layer, with its defaults.
            GateTunnelLayer* const layer = &tunnel->m_Layers[tunnel->m_LayerCount];
            ++tunnel->m_LayerCount;
            layer->color = {0.5f, 0.5f, 0.5f};
            layer->nearAlpha = 1.0f;
            layer->radiusFactor = 1.0f;
            layer->farAlpha = 0.0f;
            layer->uOffset = 0.0f;
            layer->vOffset = 0.0f;
            layer->du = 0.09f; // 0x3db851ec
            layer->dv = 0.07f; // 0x3d8f5c29
            layer->vScale = 10.0f;

            while (reader.ReadValue())
            {
                // "color" is its own test, not part of the else-if chain (retail).
                if (reader.IsValue("color"))
                {
                    float const blue = (float)(
                        (double)reader.GetValueInt(2) * INV255);
                    float const green = (float)(
                        (double)reader.GetValueInt(1) * INV255);
                    float const red = (float)(
                        (double)reader.GetValueInt(0) * INV255);
                    layer->color = {red, green, blue};
                }
                if (reader.IsValue("near_alpha"))
                    layer->nearAlpha = reader.GetValueFloat(0);
                else if (reader.IsValue("far_alpha"))
                    layer->farAlpha = reader.GetValueFloat(0);
                else if (reader.IsValue("radius_factor"))
                    layer->radiusFactor = reader.GetValueFloat(0);
                else if (reader.IsValue("u_offset"))
                    layer->uOffset = reader.GetValueFloat(0);
                else if (reader.IsValue("v_offset"))
                    layer->vOffset = reader.GetValueFloat(0);
                else if (reader.IsValue("du"))
                    layer->du = reader.GetValueFloat(0);
                else if (reader.IsValue("dv"))
                    layer->dv = reader.GetValueFloat(0);
                else if (reader.IsValue("v_scale"))
                    layer->vScale = reader.GetValueFloat(0);
                else if (reader.IsValue("texture"))
                {
                    // The ShapeDB lookup warns on a miss itself, and this file warns too.
                    TexShape* const shape = g_EffectShapeDB.Find(reader.GetValueString());
                    if (shape != nullptr)
                        layer->texture.SetTexture(shape->m_Texture);
                    else
                    {
                        g_Fdump(FDUMP_WARNING,
                              "%s(%d) : *** WARNING: Couldn't find Effect shape %s for the Gate Tunnel",
                              g_GateTunnelCpp, 0xe3, reader.GetValueString());
                    }
                }
            }
        }
    }
}
