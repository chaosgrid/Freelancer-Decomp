// The cinematic letterbox: setting the target, per-frame update for a space camera and for the
// room camera, and the queries.
//
// The globals and the mechanism are described in space_letterbox.h.
//
// Retail: freelancer.exe, the letterbox functions at 0x0041a0f0..0x0041a420.

#include "Space/space_letterbox.h"

#include "Common/Graphics/fade_to_black.h"
#include "Core/globals.h"
#include "GameFlow/room_camera.h"
#include "Space/Cameras/space_camera.h"
#include "Core/widescreen.h"   // port-only (Hor+)

#include "common_text.h"

#include <math.h>

namespace
{
    // All zero in the image except the speed (0x00610690), which holds 3.0f -- the same speed
    // every retail caller passes.
    float       G_LetterboxAmount = 0.0f;
    float       G_LetterboxTarget = 0.0f;
    float       G_LetterboxSpeed = 3.0f;
    bool        G_bLetterboxAnimating = false;
    // DAT_006166b8 -- ONE slot shared by both updates: the space camera (FUN_0041a420) and the
    // room camera (FUN_0041a140) store and compare the same dword, so switching between the two
    // kinds of camera also counts as a camera change.
    void const* G_LetterboxLastCamera = nullptr;

    // .rdata 0x005c9020. The cinema aspect the bars converge on.
    const float kCinemaAspect = 1.85f;

    // .rdata 0x005c901c (float) and 0x005c8928 (double): pi/360 and 180/pi, the two constants
    // FUN_0041a140 turns the half-angle into a tangent and back with.
    const float kPiOver360 = 0.008726646192371845f;
    const double kRadToDeg = 57.29577791868205;

    // DAT_00610850 / DAT_00610854, read with FILD dword (signed) -- the surface size
    // ApplyGameWindowLayout (FUN_00424870) records, not the requested display mode.
    void GetSurfaceSize(int* OutWidth, int* OutHeight)
    {
        *OutWidth = (int)G_RenderSurfaceWidth;
        *OutHeight = (int)G_RenderSurfaceHeight;
    }

    // The head both updates share, inlined identically in FUN_0041a420 and FUN_0041a140.
    // Returns true whenever the amount was animating on entry, whether or not it has now
    // arrived. Arriving is NOT a return -- every path falls through to the camera part, which
    // is what re-applies the viewport on every tick of the slide.
    //
    // x87: the sum/difference stays on the FPU after the store, so the arrival test compares
    // the UNROUNDED value with the target.
    bool StepLetterboxAmount(float DeltaSeconds)
    {
        if (!G_bLetterboxAnimating)
            return false;

        if (G_LetterboxAmount < G_LetterboxTarget)
        {
            const double Sum = (double)G_LetterboxSpeed * DeltaSeconds +
                               (double)G_LetterboxAmount;
            G_LetterboxAmount = (float)Sum;
            // Still less, or unordered, keeps the animation going.
            if (!(Sum >= (double)G_LetterboxTarget))
                return true;
            G_LetterboxAmount = G_LetterboxTarget;
        }
        else if (G_LetterboxAmount > G_LetterboxTarget)
        {
            const double Difference = (double)G_LetterboxAmount -
                                      (double)G_LetterboxSpeed * DeltaSeconds;
            G_LetterboxAmount = (float)Difference;
            // Still greater, or unordered, keeps the animation going.
            if (!(Difference <= (double)G_LetterboxTarget))
                return true;
            G_LetterboxAmount = G_LetterboxTarget;
        }
        // else: equal, or unordered -- the flag is simply dropped.

        G_bLetterboxAnimating = false;
        return true;
    }
}

void SetLetterboxTarget(float Target, float Speed)
{
    // FUN_0041a0f0. The fade test comes FIRST and assigns the TARGET to the amount, not the
    // other way round -- so a covered screen gets the finished bars immediately.
    if (IsFadeOpaque())
        G_LetterboxAmount = Target;

    G_LetterboxTarget = Target;
    G_LetterboxSpeed = Speed;
    G_bLetterboxAnimating = true;

    // The camera is forgotten, so the very next update reapplies the viewport even when the
    // amount landed on its target above and nothing is left to animate.
    G_LetterboxLastCamera = nullptr;
}

void ForgetLetterboxCamera()
{
    G_LetterboxLastCamera = nullptr;                // FUN_0041a3d0
}

bool IsLetterboxVisible()
{
    // FUN_0041a3e0: strictly positive.
    return G_LetterboxAmount > 0.0f;
}

float GetLetterboxAmount()
{
    return G_LetterboxAmount;                       // FUN_0041a400
}

float GetLetterboxTarget()
{
    return G_LetterboxTarget;                       // FUN_0041a410
}

int GetLetterboxBarHeight(float Amount)
{
    int Width = 0;
    int Height = 0;
    GetSurfaceSize(&Width, &Height);

    // Every intermediate stays on the x87 stack, so nothing is rounded to float on the way
    // (0.5 is the double 0x005c75e8).
    const double SurfaceAspect = (double)Width / (double)Height;
    const double Divisor =
        ((double)kCinemaAspect - SurfaceAspect) * Amount + SurfaceAspect;
    const double Bars =
        ((double)Height - (double)Width / Divisor) * 0.5 + 0.5;

    // floor then ftol, so the +0.5 above makes it round-half-up rather than a truncation.
    // Port-only: retail never sees a surface wider than 1.85, where the formula goes negative
    // and the "bars" would grow the viewport past the surface. Such a surface gets none (retail
    // returns floor(Bars) as it is).
    const int BarHeight = (int)floor(Bars);
    return BarHeight > 0 ? BarHeight : 0;
}

void UpdateLetterbox(FSpaceCamera* Cam, float DeltaSeconds)
{
    // FUN_0041a420. Merely BEING animated counts as a change, so the bars are applied on every
    // tick of the slide.
    const bool bStepped = StepLetterboxAmount(DeltaSeconds);

    // A null camera is not an error -- the amount has been advanced and that is all this call
    // can do.
    if (Cam == nullptr)
        return;

    // The camera is compared and stored before the change test.
    const bool bCameraChanged = (G_LetterboxLastCamera != Cam);
    G_LetterboxLastCamera = Cam;
    if (!bStepped && !bCameraChanged)
        return;

    int Width = 0;
    int Height = 0;
    GetSurfaceSize(&Width, &Height);

    const int Bars = GetLetterboxBarHeight(G_LetterboxAmount);

    // Built as extents and converted to inclusive edges before it reaches the camera.
    Rect Bounds;
    Bounds.Left = 0;
    Bounds.Top = Bars;
    Bounds.Width = Width;
    Bounds.Height = Height - Bars * 2;

    const ViewRect View = Rect_to_ViewRect(Bounds);

    // The flag argument is dead.
    Cam->SetViewportEx(&View.Left, 0);
}

void UpdateRoomLetterbox(FRoomCamera* Cam, float DeltaSeconds)
{
    // FUN_0041a140. The room camera has no two-argument viewport setter, so the viewport and
    // the projection fields are rebuilt inline.
    const bool bStepped = StepLetterboxAmount(DeltaSeconds);

    if (Cam == nullptr)
        return;

    const bool bCameraChanged = (G_LetterboxLastCamera != Cam);
    G_LetterboxLastCamera = Cam;
    if (!bStepped && !bCameraChanged)
        return;

    int Width = 0;
    int Height = 0;
    GetSurfaceSize(&Width, &Height);

    const int Bars = GetLetterboxBarHeight(G_LetterboxAmount);

    Rect Bounds;
    Bounds.Left = 0;
    Bounds.Top = Bars;
    Bounds.Width = Width;
    Bounds.Height = Height - Bars * 2;

    const ViewRect View = Rect_to_ViewRect(Bounds);

    // ICamera slot 6 -- read BEFORE the viewport is stored.
    const float HalfFovXDeg = Cam->GetHalfFovXDeg();

    Cam->Viewport[0] = View.Left;
    Cam->Viewport[1] = View.Top;
    Cam->Viewport[2] = View.Right;
    Cam->Viewport[3] = View.Bottom;

    // Half extents from the edges, NO +1; 0.5f is .rdata 0x005c75e0.
    Cam->HalfWidth = (float)(Cam->Viewport[2] - Cam->Viewport[0]) * 0.5f;
    Cam->HalfHeight = (float)(Cam->Viewport[3] - Cam->Viewport[1]) * 0.5f;

    // Both scales against the tangents the camera had BEFORE this call. Both are overwritten
    // below and nothing reads them in between; retail still makes the stores.
    Cam->XScale = Cam->HalfWidth / Cam->TanHalfFovX;
    Cam->YScale = -(Cam->HalfHeight / Cam->TanHalfFovY);

    // The X side plane is normalised through FUN_0041a390.
    const double TanX =
        tan(((double)HalfFovXDeg + (double)HalfFovXDeg) * kPiOver360);
    // Port-only Hor+ (room_camera.cpp): +0x14 keeps the 4:3 angle; the full-width rectangle
    // widens +0x24 and the X plane, so the bars only crop height (retail: TanX itself).
    const double TanXWide = TanX * WidescreenHorPlusScale(Bounds.Width);
    Cam->TanHalfFovX = (float)TanXWide;
    Cam->HalfFovXDeg = (float)(atan2(TanX, 1.0) * kRadToDeg);
    Cam->PlaneX = {1.0f, 0.0f, (float)TanXWide};
    RoomVec3Normalize(&Cam->PlaneX);

    Cam->XScale = Cam->HalfWidth / Cam->TanHalfFovX;

    // The aspect is the RECTANGLE's, not the edges'; it stays unrounded for the division below.
    const double Aspect = (double)Bounds.Width / (double)Bounds.Height;
    Cam->Aspect = (float)Aspect;

    // tanY from the stored tanX.
    const double TanY = (double)Cam->TanHalfFovX / Aspect;
    Cam->TanHalfFovY = (float)TanY;
    Cam->HalfFovYDeg = (float)(atan2(TanY, 1.0) * kRadToDeg);
    Cam->PlaneY = {0.0f, 1.0f, (float)TanY};
    RoomVec3Normalize(&Cam->PlaneY);

    Cam->YScale = -(Cam->HalfHeight / Cam->TanHalfFovY);
}
