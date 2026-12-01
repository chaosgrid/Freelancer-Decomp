// The jump gate tunnel: its spline curves, ini loader, per-frame update and draw.
//
// The classes are declared in gate_tunnel.h.
//
// Retail: freelancer.exe, Client\Space\GateTunnel.cpp.

#include "Space/Effects/gate_tunnel.h"

#include "Space/client_gameobj.h"  // FClientShipGameobj::GetObject
#include "common_cobject.h"  // CObject::beam_object (vt+0x7c)
#include "common_ini.h"
#include "Common/Graphics/engine_light.h"
#include "Space/HUD/hud_target.h"      // HudTransformPoint (FUN_004e7090)
#include "Space/Cameras/space_camera.h"    // AsCamera
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"    // Win3DApplyCamera (FUN_00422950)

#include "DALib.h"
#include "dacom.h" // FDUMP
#include "render/IRenderPipeline.h"
#include "render/shading.h" // ITextureLibrary2

#include <cmath>
#include <cstdlib>
#include <new>
#include "color_rgb.h"
#include "optional_fixes.h" // FL_FIX_GATE_TUNNEL_BLUE

namespace
{
    // .rdata 0x005da560.
    char const* const kGateTunnelCpp = "E:\\FL\\Scratch\\Source\\Client\\Space\\GateTunnel.cpp";

    // DAT_005da778 -- 1/32767 as a float: rand() onto [0, 1].
    float const kRandUnit = 1.0f / 32767.0f;
    // DAT_005caeec -- 1/32768 as a float: the light jitter's rand() onto [0, 1).
    float const kRandHalfUnit = 1.0f / 32768.0f;
    // DAT_005c7f68 -- 1/255 as a float, the loader's byte-to-colour scale.
    float const kInv255 = 1.0f / 255.0f;
    // DAT_005da774 -- 2*pi as a float.
    float const kTwoPi = 6.2831855f;
    // DAT_005da738 -- the path step BuildFrame looks ahead by (a double).
    double const kFrameEps = 5e-6;

    // DAT_00613254 / DAT_00613258 / DAT_0061325c: .data dwords 3, 3, 1 with no writer in the
    // exe. Update and RebuildColorOffsets add them (+1) into the scroll shift (8); Update
    // subtracts the first and third (+1) from the control-point count for the scroll limit.
    int const kScrollHead = 3;
    int const kScrollTail = 3;
    int const kScrollPad = 1;
    // DAT_00613260 -- the light direction's jitter weight (6.0).
    float const kLightDirWeight = 6.0f;
    // DAT_00613264 -- a .data byte 1 with no writer: whether Update moves the ship along the path.
    bool const bMoveAlongPath = true;
    // DAT_00613268 -- how far ahead of the ship Update samples the path for its heading.
    float const kShipLookAhead = 0.02f;
    // DAT_0061326c -- EmitLayer's per-strip growth of the path step.
    float const kStepGrowth = 1.1f;
    // DAT_00613270 -- EmitLayer's alpha ramp bias.
    float const kAlphaBias = 0.05f;

    // DAT_00674fbc -- Draw's call counter (written, never read).
    unsigned G_GateTunnelDrawCount = 0;
    // DAT_00674fb8 -- EmitLayer's ring-step counter (written, never read).
    unsigned G_GateTunnelRingVertCount = 0;
    // DAT_00674fb4 -- EmitLayer's 3DMathEngine, acquired on first use at both Rotate sites.
    I3DMathEngine* G_GateTunnelMath = nullptr;

    // The draw-side face of the csys transform the tunnel keeps at +0x230 (same 0x30 layout).
    static_assert(sizeof(Transform) == sizeof(Transform), "Transform and Transform share 0x30");
    Transform const* AsFTransform(Transform const* Xform)
    {
        return Xform;
    }

    // The inlined draw `rand() * DAT_005da778 * (Maximum - Minimum) + Minimum`, rounded to float.
    float RandomInRange(float Minimum, float Maximum)
    {
        return static_cast<float>(static_cast<double>(rand()) * kRandUnit *
                                      (static_cast<double>(Maximum) - Minimum) +
                                  Minimum);
    }

    // FUN_00410190 -- sqrt((x*x + y*y) + z*z), unrounded.
    double VectorLength(Vector const* V)
    {
        return sqrt(static_cast<double>(V->x) * V->x + static_cast<double>(V->y) * V->y +
                    static_cast<double>(V->z) * V->z);
    }

    // EmitLayer's inlined Brightness sample: the curve at T as
    // FUN_00501810 computes it, except that the fraction is rounded to a float and evaluated
    // through FUN_00501c40.
    double SampleWithFloatFraction(FGateTunnelCurve const* Curve, float T)
    {
        int const Count = static_cast<int>(Curve->Coeffs.size());
        if (T == 1.0f)
            return Curve->Samples.data()[Count];
        double IntPart = 0.0;
        float const Frac =
            static_cast<float>(modf(static_cast<double>(Count) * static_cast<double>(T), &IntPart));
        return (Curve->Coeffs.data() + static_cast<int>(IntPart))->Eval(Frac);
    }

    // The normalise the light code inlines twice.
    void NormalizeInPlace(Vector* V, double LengthSq)
    {
        double const InvLength = 1.0 / sqrt(LengthSq);
        V->x = static_cast<float>(InvLength * V->x);
        V->y = static_cast<float>(InvLength * V->y);
        V->z = static_cast<float>(InvLength * V->z);
    }
}

FGateTunnelList G_GateTunnels;

FGateTunnelList::~FGateTunnelList()
{
    // FUN_004fe0f0 (atexit, via LAB_004fe0e0): each non-null element deleted, the end re-read
    // after each; the base destructor then frees the storage.
    for (size_t Index = 0; Index < size(); ++Index)
    {
        FGateTunnel* const Tunnel = (*this)[Index];
        if (Tunnel != nullptr)
            delete Tunnel;
    }
}

// ---------------------------------------------------------------------------------------------
// The spline

double FGateTunnelCoeff::Eval(float T) const
{
    // FUN_00501c40: Horner form, unrounded.
    return ((static_cast<double>(T) * C3 + C2) * T + C1) * T + C0;
}

void GateTunnelSolveSpline(float const* Y, int N, std::vector<FGateTunnelCoeff>* Out)
{
    // FUN_005018a0: a natural cubic spline through Y[0..N].
    Out->clear();

    // Three scratch vectors of N + 1 zeros: the eliminated diagonal, the right-hand side and
    // the tangents.
    std::vector<float> GammaStore(static_cast<size_t>(N + 1), 0.0f);
    std::vector<float> DeltaStore(static_cast<size_t>(N + 1), 0.0f);
    std::vector<float> TangentStore(static_cast<size_t>(N + 1), 0.0f);
    float* const Gamma = GammaStore.data();
    float* const Delta = DeltaStore.data();
    float* const D = TangentStore.data();

    Gamma[0] = 0.5f;
    for (int Index = 1; Index < N; ++Index)
        Gamma[Index] = static_cast<float>(1.0 / (4.0 - Gamma[Index - 1]));
    Gamma[N] = static_cast<float>(1.0 / (2.0 - Gamma[N - 1]));

    Delta[0] = static_cast<float>((static_cast<double>(Y[1]) - Y[0]) * Gamma[0] * 3.0);
    for (int Index = 1; Index < N; ++Index)
    {
        Delta[Index] = static_cast<float>(
            ((static_cast<double>(Y[Index + 1]) - Y[Index - 1]) * 3.0 - Delta[Index - 1]) *
            Gamma[Index]);
    }
    Delta[N] = static_cast<float>(
        ((static_cast<double>(Y[N]) - Y[N - 1]) * 3.0 - Delta[N - 1]) * Gamma[N]);

    // Back substitution.
    D[N] = Delta[N];
    for (int Index = N - 1; Index >= 0; --Index)
        D[Index] = static_cast<float>(Delta[Index] - static_cast<double>(D[Index + 1]) * Gamma[Index]);

    // N segments.
    Out->resize(static_cast<size_t>(N));
    FGateTunnelCoeff* const Coeffs = Out->data();
    for (int Index = 0; Index < N; ++Index)
    {
        Coeffs[Index].C0 = Y[Index];
        Coeffs[Index].C1 = D[Index];
        Coeffs[Index].C2 = static_cast<float>(
            (static_cast<double>(Y[Index + 1]) - Y[Index]) * 3.0 -
            (static_cast<double>(D[Index]) + D[Index]) - D[Index + 1]);
        Coeffs[Index].C3 = static_cast<float>(
            (static_cast<double>(Y[Index]) - Y[Index + 1]) * 2.0 + D[Index] + D[Index + 1]);
    }
}

FGateTunnelCurve::FGateTunnelCurve()
    : Minimum(0.0f)
    , Maximum(1.0f)
{
    // FUN_00501720 builds the two empty vectors; the tunnel constructor then stores
    // [+0x20] = 0 and [+0x24] = 1.0 on each of the nine curves.
}

double FGateTunnelCurve::Sample(float T) const
{
    // FUN_00501810. Exactly T == 1 returns the last control value; anything else, NaN
    // included, evaluates segment int(Count * T) at the fraction.
    int const Count = static_cast<int>(Coeffs.size());
    if (T == 1.0f)
        return Samples.data()[Count];
    double IntPart = 0.0;
    double const Frac = modf(static_cast<double>(Count) * static_cast<double>(T), &IntPart);
    FGateTunnelCoeff const* const Coeff = Coeffs.data() + static_cast<int>(IntPart);
    return ((Frac * Coeff->C3 + Coeff->C2) * Frac + Coeff->C1) * Frac + Coeff->C0;
}

void FGateTunnelCurve::Randomize(int Count, float NewMinimum, float NewMaximum, int ZeroHead,
                                 int ZeroTail)
{
    // FUN_005012e0: a scratch vector of Count zeros, the range, the draws, the zeroed ends,
    // then the control values resized to Count, copied, and splined.
    std::vector<float> ValueStore(static_cast<size_t>(Count), 0.0f);
    float* const Values = ValueStore.data();
    Minimum = NewMinimum;
    Maximum = NewMaximum;
    for (int Index = 0; Index < Count; ++Index)
        Values[Index] = RandomInRange(Minimum, Maximum);
    for (int Index = 0; Index < ZeroHead; ++Index)
        Values[Index] = 0.0f;
    for (int Index = Count - ZeroTail; Index < Count; ++Index)
        Values[Index] = 0.0f;

    Samples.resize(static_cast<size_t>(Count), 0.0f);
    float* const Dest = Samples.data();
    for (int Index = 0; Index < Count; ++Index)
        Dest[Index] = Values[Index];
    GateTunnelSolveSpline(Dest, Count - 1, &Coeffs);
}

double FGateTunnelCurve::Scroll(int Shift)
{
    // FUN_00501470.
    int const Count = static_cast<int>(Samples.size());
    if (Shift < 8 || Count < 8)
        return 0.0;

    float* const Values = Samples.data();
    int Index = 0;
    for (; Index < Shift; ++Index)
        Values[Index] = Values[Count - Shift + Index];
    for (; Index < Count; ++Index)
        Values[Index] = RandomInRange(Minimum, Maximum);
    GateTunnelSolveSpline(Values, Count - 1, &Coeffs);
    // Integer division, negated.
    return static_cast<double>(-((Count - Shift) / (Count - 1)));
}

void FGateTunnelCurve::SetFromSamples(int Count, float const* Source, int Stride)
{
    // FUN_00501750.
    Samples.resize(static_cast<size_t>(Count), 0.0f);
    float* const Values = Samples.data();
    for (int Index = 0; Index < Count; ++Index)
        Values[Index] = Source[Index * Stride];
    GateTunnelSolveSpline(Values, Count - 1, &Coeffs);
}

FGateTunnelLayer::FGateTunnelLayer()
{
    // LAB_004ff090 is FTextureRef's constructor (record null, +4 = -1); the other fields are
    // set only by the loader's [layer] section.
}

// ---------------------------------------------------------------------------------------------
// GateTunnel

FGateTunnel::FGateTunnel()
{
    // FUN_004fee30.
    Id.clear();

    Frame.Rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    Frame.Translation.x = 0.0f;
    Frame.Translation.y = 0.0f;
    Frame.Translation.z = 0.0f;
    LightDirection.x = 0.0f;
    LightDirection.y = 1.0f;
    LightDirection.z = 0.0f;

    Id.Id = CreateID("default");
    MaxRadius = 50.0f;
    MinRadius = 50.0f;
    MinRgb.x = 0.0f;
    MinRgb.y = 0.0f;
    MinRgb.z = 0.0f;
    MaxRgb.x = 0.0f;
    MaxRgb.y = 0.0f;
    MaxRgb.z = 0.0f;
    bWriteDepthBuffer = 1;
    NumSplineControlPoints = 11;
    ZRange = 0.0f;
    YRange = 0.0f;
    XRange = 0.0f;
    FarRadiusFactor = 1.0f;
    MinSpeed = 3.0e-5f;         // 0x37fba882
    MaxSpeed = 0.06f;           // 0x3d75c28f
    TimeToMaxSpeed = 8.0f;
    NumTSteps = 200.0f;
    NumSSteps = 12.0f;
    MinRotation = -3.14159265f; // 0xc0490fdb
    MaxRotation = 3.14159265f;  // 0x40490fdb
    LayerCount = 0;
    State = 0;

    // Slot 1, through the vtable just stored.
    EnterState0();
    Light = nullptr;
}

FGateTunnel::~FGateTunnel()
{
    // FUN_004ff0d0: each loaded layer's texture record goes back to the library (vt+0x38)
    // and is cleared.
    for (int Index = 0; Index < LayerCount; ++Index)
    {
        FGateTunnelLayer* const Layer = &Layers[Index];
        if (Layer->Texture.Texture != nullptr)
        {
            DALib::g_TextureLib->ReleaseTextureRecord(Layer->Texture.Texture);
            Layer->Texture.Texture = nullptr;
        }
    }

    // The tunnel light, disabled when enabled, then released.
    if (Light == nullptr)
        return;

    if ((Light->Flags & kLightFlagEnabled) != 0)
        GameLightVirtualDisable(Light);
    Light->Release();
    Light = nullptr;
    // The nine curves and the two layers' FTextureRef destructors (FUN_00426de0) follow as
    // member destruction.
}

void FGateTunnel::EnterState0()
{
    // FUN_00501080.
    State = 0;
    SegmentIndex = 0;
    Phase = 0.0f;
    SpeedClock = 0.0f;
    Ship = nullptr;
}

void FGateTunnel::EnterState1()
{
    // LAB_005010b0: every curve rebuilt from scratch.
    SpeedClock = 0.0f;
    RebuildPath(0);
    Radius.Randomize(NumSplineControlPoints, MinRadius, MaxRadius, 0, 0);
    Rotation.Randomize(NumSplineControlPoints, MinRotation, MaxRotation, 3, 0);
    RebuildColorOffsets(0);
    Brightness.Randomize(NumSplineControlPoints, 0.5f, 1.0f, 0, 0);

    // A GameLight; the pointer is used below without a test.
    void* const Memory = GameLightHeapAlloc(0x12c);
    Light = Memory != nullptr ? GameLightConstruct(static_cast<FGameLight*>(Memory)) : nullptr;

    // Directional, at the origin, white, range 500000.
    Light->SetType(kLightDirectional, false);
    Vector const Origin = {0.0f, 0.0f, 0.0f};
    Light->SetPosition(&Origin);
    unsigned char const White[3] = {0xff, 0xff, 0xff};
    Light->SetColorBytesAlt(White);
    Light->SetRangeRaw(500000.0f);

    // The first rand() is kept as a double for z; the second becomes x.
    double const RandZ = static_cast<double>(rand()) * kRandHalfUnit;
    LightDirection.y = -5.0f;
    LightDirection.x = static_cast<float>(static_cast<double>(rand()) * kRandHalfUnit * 2.0 - 1.0);
    LightDirection.z = static_cast<float>(RandZ * 2.0 - 1.0);
    NormalizeInPlace(&LightDirection,
                     static_cast<double>(LightDirection.y) * LightDirection.y +
                         static_cast<double>(LightDirection.z) * LightDirection.z +
                         static_cast<double>(LightDirection.x) * LightDirection.x);
    Light->SetDirection(&LightDirection);

    // A refused enable releases it; an accepted light is switched off again until Draw needs it.
    if (!Light->FGameLight::Enable())
    {
        Light->Release();
        Light = nullptr;
        return;
    }
    if ((Light->Flags & kLightFlagEnabled) != 0)
        GameLightVirtualDisable(Light);
}

void FGateTunnel::EnterState2()
{
    // LAB_00501290.
    SpeedClock = 0.0f;
}

void FGateTunnel::EnterState3()
{
    // FUN_005012a0.
    if (Light == nullptr)
        return;

    if ((Light->Flags & kLightFlagEnabled) != 0)
        GameLightVirtualDisable(Light);
    Light->Release();
    Light = nullptr;
}

void FGateTunnel::SetState(int NewState)
{
    // FUN_004ff360: the state is stored first; 0..3 (unsigned) dispatch slot 1 + state.
    State = NewState;
    switch (NewState)
    {
    case 0:
        EnterState0();
        break;
    case 1:
        EnterState1();
        break;
    case 2:
        EnterState2();
        break;
    case 3:
        EnterState3();
        break;
    default:
        break;
    }
}

void FGateTunnel::RebuildPath(int Shift)
{
    // FUN_00500a80.
    if (Shift > 0)
    {
        // FUN_00501470's body inlined on X and Y (the return value is not computed); Z is not
        // scrolled.
        PathX.Scroll(Shift);
        PathY.Scroll(Shift);
        return;
    }

    int const Count = NumSplineControlPoints;

    // X drawn from [-XRange/2, XRange/2], the first three values zeroed (unconditionally).
    std::vector<float> XStore;
    XStore.resize(static_cast<size_t>(Count), 0.0f);
    float* const XValues = XStore.data();
    PathX.Minimum = static_cast<float>(static_cast<double>(XRange) * -0.5);
    PathX.Maximum = static_cast<float>(static_cast<double>(XRange) * 0.5);
    for (int Index = 0; Index < Count; ++Index)
        XValues[Index] = RandomInRange(PathX.Minimum, PathX.Maximum);
    for (int Index = 0; Index < 3; ++Index)
        XValues[Index] = 0.0f;
    PathX.SetFromSamples(Count, XValues, 1);

    PathY.Randomize(NumSplineControlPoints, static_cast<float>(static_cast<double>(YRange) * -0.5),
                    static_cast<float>(static_cast<double>(YRange) * 0.5), 3, 0);

    // Z falls away linearly.
    int const ZCount = NumSplineControlPoints;
    std::vector<float> ZStore;
    ZStore.resize(static_cast<size_t>(ZCount), 0.0f);
    float* const ZValues = ZStore.data();
    for (int Index = 0; Index < NumSplineControlPoints; ++Index)
    {
        ZValues[Index] = static_cast<float>(
            -(static_cast<double>(Index) * ZRange / NumSplineControlPoints) - 5.0);
    }
    PathZ.SetFromSamples(NumSplineControlPoints, ZValues, 1);
}

void FGateTunnel::RebuildColorOffsets(int Shift)
{
    // FUN_00500de0.
    if (Shift > 0)
    {
        // FUN_00501470's body inlined three times with the constant shift, not the argument.
        int const ScrollShift = kScrollHead + kScrollPad + kScrollTail + 1;
        ColorOffsetR.Scroll(ScrollShift);
        ColorOffsetG.Scroll(ScrollShift);
        ColorOffsetB.Scroll(ScrollShift);
        return;
    }
    ColorOffsetR.Randomize(NumSplineControlPoints, MinRgb.x, MaxRgb.x, 0, 0);
    ColorOffsetG.Randomize(NumSplineControlPoints, MinRgb.y, MaxRgb.y, 0, 0);
    ColorOffsetB.Randomize(NumSplineControlPoints, MinRgb.z, MaxRgb.z, 0, 0);
}

void FGateTunnel::Update(float Dt)
{
    // FUN_004ff3c0.
    if (State == 0)
        return;

    if (State == 2 || State == 3)
    {
        // The speed ramp, capped at 1 (NaN kept); the divide uses the unrounded clock.
        double const Clock = static_cast<double>(Dt) + SpeedClock;
        SpeedClock = static_cast<float>(Clock);
        double Ratio = Clock / TimeToMaxSpeed;
        if (1.0 < Ratio)
            Ratio = 1.0;

        if (bMoveAlongPath)
        {
            // The segment index truncates the unrounded
            // phase times (Count - 1).
            double const NewPhase =
                (Ratio * (static_cast<double>(MaxSpeed) - MinSpeed) + MinSpeed) * Dt + Phase;
            Phase = static_cast<float>(NewPhase);
            SegmentIndex =
                static_cast<int>(static_cast<double>(NumSplineControlPoints - 1) * NewPhase);
        }

        // Near the end of the path everything scrolls and the ship moves back three segments.
        int const Limit = NumSplineControlPoints - kScrollPad - kScrollHead - 1;
        if (SegmentIndex >= Limit)
        {
            int const ScrollShift = kScrollTail + kScrollPad + kScrollHead + 1;
            RebuildPath(ScrollShift);
            if (ScrollShift > 0)
                Rotation.Scroll(ScrollShift);
            else
                Rotation.Randomize(NumSplineControlPoints, MinRotation, MaxRotation, 3, 0);
            if (ScrollShift > 0)
                Radius.Scroll(ScrollShift);
            else
                Radius.Randomize(NumSplineControlPoints, MinRadius, MaxRadius, 0, 0);
            RebuildColorOffsets(ScrollShift);
            if (ScrollShift > 0)
                Brightness.Scroll(ScrollShift);
            else
                Brightness.Randomize(NumSplineControlPoints, 0.5f, 1.0f, 0, 0);

            double const Segments = static_cast<double>(NumSplineControlPoints - 1);
            SegmentIndex = 3;
            Phase = static_cast<float>(Phase - static_cast<double>(Limit) / Segments +
                                       3.0 / Segments);
        }

        if (bMoveAlongPath)
        {
            Transform const* const World = AsFTransform(&Frame);

            // The ship's point on the path (sampled Z, Y, X).
            float const Ahead = static_cast<float>(static_cast<double>(kShipLookAhead) + Phase);
            float const Here = Phase;
            Vector Local;
            Local.z = static_cast<float>(PathZ.Sample(Here));
            Local.y = static_cast<float>(PathY.Sample(Here));
            Local.x = static_cast<float>(PathX.Sample(Here));
            Vector Point;
            HudTransformPoint(World, &Point, &Local);
            ShipPosition.x = Point.x;
            ShipPosition.y = Point.y;
            ShipPosition.z = Point.z;

            Local.z = static_cast<float>(PathZ.Sample(Ahead));
            Local.y = static_cast<float>(PathY.Sample(Ahead));
            Local.x = static_cast<float>(PathX.Sample(Ahead));
            Vector AheadPoint;
            HudTransformPoint(World, &AheadPoint, &Local);

            Vector Dir;
            Dir.x = AheadPoint.x - ShipPosition.x;
            Dir.y = AheadPoint.y - ShipPosition.y;
            Dir.z = AheadPoint.z - ShipPosition.z;
            double const InvDirLength = 1.0 / VectorLength(&Dir);
            Dir.x = static_cast<float>(Dir.x * InvDirLength);
            Dir.y = static_cast<float>(Dir.y * InvDirLength);
            Dir.z = static_cast<float>(Dir.z * InvDirLength);

            // FUN_00411350: the back axis N = -Dir.
            Vector Back;
            Back.x = -Dir.x;
            Back.y = -Dir.y;
            Back.z = -Dir.z;

            // N x (0, 1, 0), negated -- the right axis (retail multiplies by the zeros).
            Vector Cross;
            Cross.x = static_cast<float>(static_cast<double>(Back.y) * 0.0 - Back.z);
            Cross.y = static_cast<float>(static_cast<double>(Back.z) * 0.0 -
                                         static_cast<double>(Back.x) * 0.0);
            Cross.z = static_cast<float>(Back.x - static_cast<double>(Back.y) * 0.0);
            Vector Right;
            Right.x = -Cross.x;
            Right.y = -Cross.y;
            Right.z = -Cross.z;

            // up = N x R.
            Vector Up;
            Up.x = static_cast<float>(static_cast<double>(Right.z) * Back.y -
                                      static_cast<double>(Right.y) * Back.z);
            Up.y = static_cast<float>(static_cast<double>(Back.z) * Right.x -
                                      static_cast<double>(Right.z) * Back.x);
            Up.z = static_cast<float>(static_cast<double>(Right.y) * Back.x -
                                      static_cast<double>(Back.y) * Right.x);

            // The columns of +0x280, each normalised.
            double const InvRight = 1.0 / VectorLength(&Right);
            ShipOrientation.E[0][0] = static_cast<float>(Right.x * InvRight);
            ShipOrientation.E[1][0] = static_cast<float>(Right.y * InvRight);
            ShipOrientation.E[2][0] = static_cast<float>(Right.z * InvRight);
            double const InvUp = 1.0 / VectorLength(&Up);
            ShipOrientation.E[0][1] = static_cast<float>(Up.x * InvUp);
            ShipOrientation.E[1][1] = static_cast<float>(Up.y * InvUp);
            ShipOrientation.E[2][1] = static_cast<float>(Up.z * InvUp);
            double const InvBack = 1.0 / VectorLength(&Back);
            ShipOrientation.E[0][2] = static_cast<float>(Back.x * InvBack);
            ShipOrientation.E[1][2] = static_cast<float>(Back.y * InvBack);
            ShipOrientation.E[2][2] = static_cast<float>(Back.z * InvBack);

            // The ship's CObject narrowed by 0x503 (null otherwise, and then called anyway) is
            // beamed there.
            if (Ship != nullptr)
            {
                CObject* Obj = Ship->GetObject();
                if (Obj == nullptr || (static_cast<unsigned>(Obj->ObjectClass) & CObject::ClassShip) != CObject::ClassShip)
                    Obj = nullptr;
                Obj->beam_object(ShipPosition, ShipOrientation, false);
            }
        }
    }

    // An enabled tunnel light flickers in colour and direction.
    if (Light != nullptr && (Light->Flags & kLightFlagEnabled) != 0)
    {
        FColorRGB Colour = {0.8f, 0.8f, 1.0f};
        float const RandA = static_cast<float>(static_cast<double>(rand()) * kRandHalfUnit);
        double const Dim =
            1.0 - static_cast<double>(rand()) * RandA * static_cast<double>(kRandHalfUnit);
        Colour.r = static_cast<float>(Colour.r * Dim);
        Colour.g = static_cast<float>(Colour.g * Dim);
        Colour.b = static_cast<float>(Colour.b * Dim);

        // Truncated and clamped to [0, 255], packed with alpha 0xff.
        FColorRGB Scaled;
        ScaleVec3(&Scaled.r, &Colour.r, 255.0f);
        int Blue = static_cast<int>(Scaled.b);
        if (Blue < 0)
            Blue = 0;
        else if (Blue > 0xff)
            Blue = 0xff;
        int Green = static_cast<int>(Scaled.g);
        if (Green < 0)
            Green = 0;
        else if (Green > 0xff)
            Green = 0xff;
        int Red = static_cast<int>(Scaled.r);
        if (Red < 0)
            Red = 0;
        else if (Red > 0xff)
            Red = 0xff;
        unsigned char const Packed[4] = {static_cast<unsigned char>(Red),
                                         static_cast<unsigned char>(Green),
                                         static_cast<unsigned char>(Blue), 0xff};
        Light->SetColorBytes(Packed);

        // Direction weighted by kLightDirWeight plus three fresh
        // [-1, 1) draws (the first goes to z, rounded to a float, the second to y, the third
        // to x), normalised as (x*x + y*y) + z*z.
        LightDirection.x = static_cast<float>(static_cast<double>(kLightDirWeight) * LightDirection.x);
        LightDirection.y = static_cast<float>(static_cast<double>(kLightDirWeight) * LightDirection.y);
        LightDirection.z = static_cast<float>(static_cast<double>(kLightDirWeight) * LightDirection.z);
        double const RandZ = static_cast<double>(rand()) * kRandHalfUnit;
        double const RandY = static_cast<double>(rand()) * kRandHalfUnit;
        double const JitterX = static_cast<double>(rand()) * kRandHalfUnit * 2.0 - 1.0;
        double const JitterY = RandY * 2.0 - 1.0;
        float const JitterZ = static_cast<float>(RandZ * 2.0 - 1.0);
        LightDirection.x = static_cast<float>(JitterX + LightDirection.x);
        LightDirection.y = static_cast<float>(JitterY + LightDirection.y);
        LightDirection.z = static_cast<float>(static_cast<double>(JitterZ) + LightDirection.z);
        NormalizeInPlace(&LightDirection,
                         static_cast<double>(LightDirection.x) * LightDirection.x +
                             static_cast<double>(LightDirection.y) * LightDirection.y +
                             static_cast<double>(LightDirection.z) * LightDirection.z);
        Light->SetDirection(&LightDirection);
    }

    // Every layer's texture scrolls.
    for (int Index = 0; Index < LayerCount; ++Index)
    {
        FGateTunnelLayer* const Layer = &Layers[Index];
        Layer->UOffset = static_cast<float>(static_cast<double>(Dt) * Layer->Du + Layer->UOffset);
        Layer->VOffset = static_cast<float>(static_cast<double>(Dt) * Layer->Dv + Layer->VOffset);
    }
}

void FGateTunnel::Draw(FSpaceCamera* Camera)
{
    // FUN_004ffab0.
    ++G_GateTunnelDrawCount;
    if (State == 0)
        return;

    // A light that is off is switched on for the draw.
    if (Light != nullptr && (Light->Flags & kLightFlagEnabled) == 0)
        Light->FGameLight::Enable();

    Win3DApplyCamera(AsCamera(Camera));
    Win3DDisable(kWin3DCullFace);
    Win3DSetDepthWrite(bWriteDepthBuffer);
    Win3DEnable(kWin3DBlend);
    IRenderPipeline* const Pipe = DALib::g_Pipeline;
    Pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    Pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);

    // Each layer from 0.1 behind to 0.01 ahead of the ship, with the
    // step count negated around the call (the strips run backwards along the path).
    for (int Index = 0; Index < LayerCount; ++Index)
    {
        NumTSteps = -NumTSteps;
        EmitLayer(0.1f, -0.01f, &Layers[Index], Index);
        NumTSteps = -NumTSteps;
    }

    Win3DEnable(kWin3DCullFace);
    Win3DSetDepthWrite(1);
    Win3DDisable(kWin3DBlend);
}

void FGateTunnel::BuildFrame(Transform* Out, float T) const
{
    // FUN_004ffbb0. The look-ahead parameter steps back when stepping forward passes 1 (tested
    // on the unrounded sum; NaN keeps it).
    double const AheadSum = static_cast<double>(T) + kFrameEps;
    float Ahead = static_cast<float>(AheadSum);
    if (AheadSum > 1.0)
        Ahead = static_cast<float>(static_cast<double>(T) - kFrameEps);

    Transform const* const World = AsFTransform(&Frame);

    // The point at T (sampled Z, Y, X), then at the look-ahead.
    Vector Local;
    Local.z = static_cast<float>(PathZ.Sample(T));
    Local.y = static_cast<float>(PathY.Sample(T));
    Local.x = static_cast<float>(PathX.Sample(T));
    Vector Point;
    HudTransformPoint(World, &Point, &Local);

    Local.z = static_cast<float>(PathZ.Sample(Ahead));
    Local.y = static_cast<float>(PathY.Sample(Ahead));
    Local.x = static_cast<float>(PathX.Sample(Ahead));
    Vector AheadPoint;
    HudTransformPoint(World, &AheadPoint, &Local);

    // forward = -(Ahead - Point) / |Ahead - Point|.
    Vector Delta;
    Delta.x = AheadPoint.x - Point.x;
    Delta.y = AheadPoint.y - Point.y;
    Delta.z = AheadPoint.z - Point.z;
    double const InvLength = 1.0 / VectorLength(&Delta);
    Vector Forward;
    Forward.x = static_cast<float>(-(Delta.x * InvLength));
    Forward.y = static_cast<float>(-(Delta.y * InvLength));
    Forward.z = static_cast<float>(-(Delta.z * InvLength));

    // F x (0, 1, 0), negated -- the left axis (not normalised).
    Vector Cross;
    Cross.x = static_cast<float>(static_cast<double>(Forward.y) * 0.0 - Forward.z);
    Cross.y = static_cast<float>(static_cast<double>(Forward.z) * 0.0 -
                                 static_cast<double>(Forward.x) * 0.0);
    Cross.z = static_cast<float>(Forward.x - static_cast<double>(Forward.y) * 0.0);
    Vector Left;
    Left.x = -Cross.x;
    Left.y = -Cross.y;
    Left.z = -Cross.z;

    // up = F x L.
    Vector Up;
    Up.x = static_cast<float>(static_cast<double>(Left.z) * Forward.y -
                              static_cast<double>(Left.y) * Forward.z);
    Up.y = static_cast<float>(static_cast<double>(Forward.z) * Left.x -
                              static_cast<double>(Left.z) * Forward.x);
    Up.z = static_cast<float>(static_cast<double>(Left.y) * Forward.x -
                              static_cast<double>(Forward.y) * Left.x);

    // Columns (left, up, forward), the point as translation.
    Out->Rotation.E[0][0] = Left.x;
    Out->Rotation.E[0][1] = Up.x;
    Out->Rotation.E[0][2] = Forward.x;
    Out->Rotation.E[1][0] = Left.y;
    Out->Rotation.E[1][1] = Up.y;
    Out->Rotation.E[1][2] = Forward.y;
    Out->Rotation.E[2][0] = Left.z;
    Out->Rotation.E[2][1] = Up.z;
    Out->Rotation.E[2][2] = Forward.z;
    Out->Translation = Point;
}

void FGateTunnel::EmitLayer(float T0, float T1, FGateTunnelLayer* Layer, int LayerIndex)
{
    // FUN_004ffe50.
    float Step = static_cast<float>(1.0 / NumTSteps);
    float const RingStep = static_cast<float>(1.0 / NumSSteps);

    // Layer 0 blends by alpha, layer 1 additively.
    if (LayerIndex == 0)
        Win3DSetBlendFunc(kWin3DBlendSrcAlpha, kWin3DBlendInvSrcAlpha);
    else if (LayerIndex == 1)
        Win3DSetBlendFunc(kWin3DBlendOne, kWin3DBlendInvSrcAlpha);
    else
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: %s", kGateTunnelCpp, 0x21e,
              "Only two render layers in the jumpgate supported");
        return;
    }

    unsigned long TextureFrame[5];
    DALib::g_TextureLib->GetTextureFrame(Layer->Texture.Texture, 0, TextureFrame);

    // The window [T0, T1] around the ship, clamped to [0, 1] (NaN
    // kept); the span is measured against the unrounded start.
    double StartSum = static_cast<double>(T0) + Phase;
    if (1.0 < StartSum)
        StartSum = 1.0;
    else if (0.0 > StartSum)
        StartSum = 0.0;
    float const Start = static_cast<float>(StartSum);
    double EndSum = static_cast<double>(T1) + Phase;
    if (1.0 < EndSum)
        EndSum = 1.0;
    else if (0.0 > EndSum)
        EndSum = 0.0;
    float const End = static_cast<float>(EndSum);
    float const Span = static_cast<float>(fabs(static_cast<double>(End) - StartSum));

    float T = Start;
    for (;;)
    {
        // Forward steps run while T < End, backward ones while T > End.
        if (Step > 0.0f)
        {
            if (!(T < End))
                break;
        }
        else if (!(T > End))
            break;

        // The step grows by kStepGrowth; the next T is clamped to 0 below
        // and to End in the step's direction.
        double const GrownStep = static_cast<double>(kStepGrowth) * Step;
        Step = static_cast<float>(GrownStep);
        float const Unclamped = static_cast<float>(static_cast<double>(T) + GrownStep);
        float Next = Unclamped;
        if (0.0f > Unclamped)
            Next = 0.0f;
        if (GrownStep > 0.0)
        {
            if (End < Next)
                Next = End;
        }
        else if (End > Next)
            Next = End;

        // How far each end is from the ship, as a [0, 1] fraction.
        double NearFraction = fabs(static_cast<double>(T) - Phase) / Span;
        if (0.0 > NearFraction)
            NearFraction = 0.0;
        else if (NearFraction > 1.0)
            NearFraction = 1.0;
        float const Fraction0 = static_cast<float>(NearFraction);
        double FarFraction = fabs(static_cast<double>(Next) - Phase) / Span;
        if (0.0 > FarFraction)
            FarFraction = 0.0;
        else if (FarFraction > 1.0)
            FarFraction = 1.0;
        float const Fraction1 = static_cast<float>(FarFraction);

        // The ring radius, blended toward FarRadiusFactor with distance.
        double const Radius0 = Radius.Sample(T) * Layer->RadiusFactor;
        float const Size0 =
            static_cast<float>((Radius0 * FarRadiusFactor - Radius0) * Fraction0 + Radius0);
        double const Radius1 = Radius.Sample(Next) * Layer->RadiusFactor;
        float const Size1 =
            static_cast<float>((Radius1 * FarRadiusFactor - Radius1) * Fraction1 + Radius1);

        Transform Frame0;
        BuildFrame(&Frame0, T);
        Transform Frame1;
        BuildFrame(&Frame1, Next);

        // Alpha from near to far (swapped for a backward step), cubed.
        float FromAlpha = Layer->NearAlpha;
        float ToAlpha = Layer->FarAlpha;
        if (Step < 0.0f)
        {
            float const Swap = FromAlpha;
            FromAlpha = ToAlpha;
            ToAlpha = Swap;
        }
        double Progress0 = fabs(static_cast<double>(T) - Start) / Span + kAlphaBias;
        if (!(Progress0 < 1.0))
            Progress0 = 1.0;
        double Progress1 = fabs(static_cast<double>(Next) - Start) / Span + kAlphaBias;
        if (!(Progress1 < 1.0))
            Progress1 = 1.0;
        double const AlphaRange = static_cast<double>(ToAlpha) - FromAlpha;
        float const AlphaRangeStored = static_cast<float>(AlphaRange);
        float const AlphaBase0 = static_cast<float>(AlphaRange * Progress0 + FromAlpha);
        float const Alpha0 =
            static_cast<float>(static_cast<double>(AlphaBase0) * AlphaBase0 * AlphaBase0);
        double const AlphaBase1 = Progress1 * AlphaRangeStored + FromAlpha;
        float const Alpha1 = static_cast<float>(AlphaBase1 * AlphaBase1 * AlphaBase1);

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
        float const OffsetR0 = static_cast<float>(ColorOffsetR.Sample(T));
        float const OffsetR1 = static_cast<float>(ColorOffsetR.Sample(Next));
        float const OffsetG0 = static_cast<float>(ColorOffsetG.Sample(T));
        float const OffsetG1 = static_cast<float>(ColorOffsetG.Sample(Next));
        float const OffsetB0 = static_cast<float>(ColorOffsetR.Sample(T));
        double const OffsetB1 = ColorOffsetR.Sample(Next);
#endif
        FColorRGB Colour0;
        FColorRGB Colour1;
        Colour0.r = static_cast<float>(static_cast<double>(Layer->Color.x) + OffsetR0);
        Colour0.g = static_cast<float>(static_cast<double>(Layer->Color.y) + OffsetG0);
        Colour0.b = static_cast<float>(static_cast<double>(Layer->Color.z) + OffsetB0);
        Colour1.r = static_cast<float>(static_cast<double>(Layer->Color.x) + OffsetR1);
        Colour1.g = static_cast<float>(static_cast<double>(Layer->Color.y) + OffsetG1);
        Colour1.b = static_cast<float>(static_cast<double>(Layer->Color.z) + OffsetB1);

        // Scaled by the brightness curve.
        double const Brightness0 = SampleWithFloatFraction(&Brightness, T);
        Colour0.r = static_cast<float>(Colour0.r * Brightness0);
        Colour0.g = static_cast<float>(Colour0.g * Brightness0);
        Colour0.b = static_cast<float>(Brightness0 * Colour0.b);
        double const Brightness1 = SampleWithFloatFraction(&Brightness, Next);
        Colour1.r = static_cast<float>(Colour1.r * Brightness1);
        Colour1.g = static_cast<float>(Colour1.g * Brightness1);
        Colour1.b = static_cast<float>(Brightness1 * Colour1.b);

        Win3DBindTexture(reinterpret_cast<void*>(TextureFrame[0]));
        Win3DBegin(kWin3DTriangleStrip);

        // One strip around the ring, while the (unrounded) angle stays <= 1 (NaN stops).
        float Angle = 0.0f;
        for (;;)
        {
            double const Radians = static_cast<double>(Angle) * kTwoPi;
            double const CosA = cos(Radians);
            double const SinA = sin(Radians);
            Vector Ring0;
            Ring0.x = static_cast<float>(Size0 * CosA);
            Ring0.y = static_cast<float>(Size0 * SinA);
            Ring0.z = 0.0f;
            Vector Ring1;
            Ring1.x = static_cast<float>(Size1 * CosA);
            Ring1.y = static_cast<float>(Size1 * SinA);
            Ring1.z = 0.0f;

            // Each site acquires the engine when null.
            if (G_GateTunnelMath == nullptr)
                G_GateTunnelMath = Acquire3DMathEngine();
            Vector Rotated0;
            G_GateTunnelMath->Rotate(Rotated0, Frame0, Ring0);
            if (G_GateTunnelMath == nullptr)
                G_GateTunnelMath = Acquire3DMathEngine();
            Vector Rotated1;
            G_GateTunnelMath->Rotate(Rotated1, Frame1, Ring1);

            Win3DTexCoord2f(static_cast<float>(static_cast<double>(Angle) + Layer->UOffset),
                            static_cast<float>(static_cast<double>(T) * Layer->VScale +
                                               Layer->VOffset));
            Win3DColor4f(Colour0.r, Colour0.g, Colour0.b, Alpha0);
            Win3DVertex3f(static_cast<float>(static_cast<double>(Frame0.Translation.x) + Rotated0.x),
                          static_cast<float>(static_cast<double>(Frame0.Translation.y) + Rotated0.y),
                          static_cast<float>(static_cast<double>(Frame0.Translation.z) + Rotated0.z));

            Win3DTexCoord2f(static_cast<float>(static_cast<double>(Angle) + Layer->UOffset),
                            static_cast<float>(static_cast<double>(Next) * Layer->VScale +
                                               Layer->VOffset));
            Win3DColor4f(Colour1.r, Colour1.g, Colour1.b, Alpha1);
            Win3DVertex3f(static_cast<float>(static_cast<double>(Frame1.Translation.x) + Rotated1.x),
                          static_cast<float>(static_cast<double>(Frame1.Translation.y) + Rotated1.y),
                          static_cast<float>(static_cast<double>(Frame1.Translation.z) + Rotated1.z));

            double const AngleSum = static_cast<double>(Angle) + RingStep;
            ++G_GateTunnelRingVertCount;
            Angle = static_cast<float>(AngleSum);
            if (!(AngleSum <= 1.0))
                break;
        }
        Win3DEnd();

        // The next strip starts at the unclamped step end.
        T = Unclamped;
    }
}

// ---------------------------------------------------------------------------------------------
// The tunnel list

FGateTunnel* GateTunnelFind(ID_String const* Id)
{
    // FUN_004fedd0 (list DAT_00674f9c..DAT_00674fa0). The id is read once. No test of Id or of an
    // element.
    unsigned const Wanted = Id->Id;
    for (size_t Index = 0; Index < G_GateTunnels.size(); ++Index)
    {
        FGateTunnel* const Tunnel = G_GateTunnels[Index];
        if (Tunnel->Id.Id == Wanted)
            return Tunnel;
    }
    FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: GateTunnel %s not found", kGateTunnelCpp, 0xfc,
          Id->get_string());
    return nullptr;
}

void FGateTunnel::SetShip(FClientShipGameobj* Ship)
{
    // FUN_004ff3b0.
    this->Ship = Ship;
}

void GateTunnelsClear()
{
    // FUN_004fe180: every non-null entry deleted, the bounds re-read after each.
    for (size_t Index = 0; Index < G_GateTunnels.size(); ++Index)
    {
        FGateTunnel* const Tunnel = G_GateTunnels[Index];
        if (Tunnel != nullptr)
            delete Tunnel;
    }
    G_GateTunnels.clear();
}

void GateTunnelIniLoad(char const* Path)
{
    // FUN_004fe1c0.
    INI_Reader Reader;
    if (!Reader.open(Path, false))
        return;

    FGateTunnel* Tunnel = nullptr;
    while (Reader.read_header())
    {
        if (Reader.is_header("gate_tunnel"))
        {
            // operator new(0x2b8), null on failure; the keys below write through it unchecked.
            Tunnel = new (std::nothrow) FGateTunnel();
            while (Reader.read_value())
            {
                if (Reader.is_value("nickname"))
                    Tunnel->Id.Id = CreateID(Reader.get_value_string());
                else if (Reader.is_value("write_depth_buffer"))
                {
                    // Only an exact 0 clears it (NaN sets it).
                    Tunnel->bWriteDepthBuffer = Reader.get_value_float(0) != 0.0f ? 1 : 0;
                }
                else if (Reader.is_value("num_spline_control_points"))
                    Tunnel->NumSplineControlPoints = static_cast<int>(Reader.get_value_float(0));
                else if (Reader.is_value("x_range"))
                    Tunnel->XRange = Reader.get_value_float(0);
                else if (Reader.is_value("y_range"))
                    Tunnel->YRange = Reader.get_value_float(0);
                else if (Reader.is_value("z_range"))
                    Tunnel->ZRange = Reader.get_value_float(0);
                else if (Reader.is_value("min_radius"))
                    Tunnel->MinRadius = Reader.get_value_float(0);
                else if (Reader.is_value("max_radius"))
                    Tunnel->MaxRadius = Reader.get_value_float(0);
                else if (Reader.is_value("far_radius_factor"))
                    Tunnel->FarRadiusFactor = Reader.get_value_float(0);
                else if (Reader.is_value("min_speed"))
                    Tunnel->MinSpeed = Reader.get_value_float(0);
                else if (Reader.is_value("max_speed"))
                    Tunnel->MaxSpeed = Reader.get_value_float(0);
                else if (Reader.is_value("time_to_max_speed"))
                    Tunnel->TimeToMaxSpeed = Reader.get_value_float(0);
                else if (Reader.is_value("num_t_steps"))
                    Tunnel->NumTSteps = Reader.get_value_float(0);
                else if (Reader.is_value("num_s_steps"))
                    Tunnel->NumSSteps = Reader.get_value_float(0);
                else if (Reader.is_value("min_rotation"))
                    Tunnel->MinRotation = Reader.get_value_float(0);
                else if (Reader.is_value("max_rotation"))
                    Tunnel->MaxRotation = Reader.get_value_float(0);
                else if (Reader.is_value("min_rgb"))
                {
                    // Three byte values, read index 2, 1, 0, each times 1/255.
                    float const Blue = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(2)) * kInv255);
                    float const Green = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(1)) * kInv255);
                    float const Red = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(0)) * kInv255);
                    Tunnel->MinRgb.x = Red;
                    Tunnel->MinRgb.y = Green;
                    Tunnel->MinRgb.z = Blue;
                }
                else if (Reader.is_value("max_rgb"))
                {
                    float const Blue = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(2)) * kInv255);
                    float const Green = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(1)) * kInv255);
                    float const Red = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(0)) * kInv255);
                    Tunnel->MaxRgb.x = Red;
                    Tunnel->MaxRgb.y = Green;
                    Tunnel->MaxRgb.z = Blue;
                }
                // Any other key is ignored.
            }

            // With control points, every curve is built now.
            if (Tunnel->NumSplineControlPoints > 0)
            {
                Tunnel->RebuildPath(0);
                Tunnel->Radius.Randomize(Tunnel->NumSplineControlPoints, Tunnel->MinRadius,
                                         Tunnel->MaxRadius, 0, 0);
                Tunnel->Rotation.Randomize(Tunnel->NumSplineControlPoints, Tunnel->MinRotation,
                                           Tunnel->MaxRotation, 3, 0);
                Tunnel->RebuildColorOffsets(0);
                Tunnel->Brightness.Randomize(Tunnel->NumSplineControlPoints, 0.5f, 1.0f, 0, 0);
            }

            G_GateTunnels.push_back(Tunnel);
        }
        else if (Reader.is_header("layer"))
        {
            // A third layer is refused.
            if (Tunnel->LayerCount >= 2)
            {
                FDUMP(kFdumpWarning,
                      "%s(%d) : *** WARNING: more than two layers specified in gate tunnel %s",
                      kGateTunnelCpp, 0xe9, Tunnel->Id.get_string());
                continue;
            }

            // The next layer, with its defaults.
            FGateTunnelLayer* const Layer = &Tunnel->Layers[Tunnel->LayerCount];
            ++Tunnel->LayerCount;
            Layer->Color.x = 0.5f;
            Layer->Color.y = 0.5f;
            Layer->Color.z = 0.5f;
            Layer->NearAlpha = 1.0f;
            Layer->RadiusFactor = 1.0f;
            Layer->FarAlpha = 0.0f;
            Layer->UOffset = 0.0f;
            Layer->VOffset = 0.0f;
            Layer->Du = 0.09f; // 0x3db851ec
            Layer->Dv = 0.07f; // 0x3d8f5c29
            Layer->VScale = 10.0f;

            while (Reader.read_value())
            {
                // "color" is its own test, not part of the else-if chain (retail).
                if (Reader.is_value("color"))
                {
                    float const Blue = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(2)) * kInv255);
                    float const Green = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(1)) * kInv255);
                    float const Red = static_cast<float>(
                        static_cast<double>(Reader.get_value_int(0)) * kInv255);
                    Layer->Color.x = Red;
                    Layer->Color.y = Green;
                    Layer->Color.z = Blue;
                }
                if (Reader.is_value("near_alpha"))
                    Layer->NearAlpha = Reader.get_value_float(0);
                else if (Reader.is_value("far_alpha"))
                    Layer->FarAlpha = Reader.get_value_float(0);
                else if (Reader.is_value("radius_factor"))
                    Layer->RadiusFactor = Reader.get_value_float(0);
                else if (Reader.is_value("u_offset"))
                    Layer->UOffset = Reader.get_value_float(0);
                else if (Reader.is_value("v_offset"))
                    Layer->VOffset = Reader.get_value_float(0);
                else if (Reader.is_value("du"))
                    Layer->Du = Reader.get_value_float(0);
                else if (Reader.is_value("dv"))
                    Layer->Dv = Reader.get_value_float(0);
                else if (Reader.is_value("v_scale"))
                    Layer->VScale = Reader.get_value_float(0);
                else if (Reader.is_value("texture"))
                {
                    // The ShapeDB lookup warns on a miss itself, and this file warns too.
                    FTexShape* const Shape = G_EffectShapeDB.Find(Reader.get_value_string());
                    if (Shape != nullptr)
                        Layer->Texture.SetTexture(Shape->Texture);
                    else
                    {
                        FDUMP(kFdumpWarning,
                              "%s(%d) : *** WARNING: Couldn't find Effect shape %s for the Gate Tunnel",
                              kGateTunnelCpp, 0xe3, Reader.get_value_string());
                    }
                }
            }
        }
    }
}
