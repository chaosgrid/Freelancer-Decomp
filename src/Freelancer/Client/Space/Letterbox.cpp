// The cinematic letterbox: setting the target, per-frame update for a space camera and for the
// room camera, and the queries.
//
// The globals and the mechanism are described in Letterbox.h.
//
// Retail: freelancer.exe, the letterbox functions.

#include "Letterbox.h"

#include "Common/Graphics/FadeToBlack.h"
#include "Core/RenderMgr.h"
#include "GameFlow/RoomCamera.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Core/Widescreen.h"

#include "Common/RichText.h"

#include <math.h>

// Helpers local to this file.
namespace
{
    // All zero at start except the speed, which holds 3.0f -- the same speed every caller
    // passes.
    float       g_LetterboxAmount = 0.0f;
    float       g_LetterboxTarget = 0.0f;
    float       g_LetterboxSpeed = 3.0f;
    bool        g_LetterboxAnimating = false;
    // ONE slot shared by both updates: the space camera update and the room camera update
    // store and compare the same pointer, so switching between the two kinds of camera also
    // counts as a camera change.
    void const* g_LetterboxLastCamera = nullptr;

    // The cinema aspect the bars converge on.
    const float CINEMA_ASPECT = 1.85f;

    // pi/360 (float) and 180/pi (double), the two constants the room camera update turns the
    // half-angle into a tangent and back with.
    const float PI_OVER360 = 0.008726646192371845f;
    const double RAD_TO_DEG = 57.29577791868205;

    // Read as signed ints: the surface size ApplyGameWindowLayout records, not the requested
    // display mode.
    void GetSurfaceSize(int* outWidth, int* outHeight)
    {
        *outWidth = (int)g_RenderSurfaceWidth;
        *outHeight = (int)g_RenderSurfaceHeight;
    }

    // The head both updates share.
    // Returns true whenever the amount was animating on entry, whether or not it has now
    // arrived. Arriving is NOT a return -- every path falls through to the camera part, which
    // is what re-applies the viewport on every tick of the slide.
    //
    // x87: the sum/difference stays on the FPU after the store, so the arrival test compares
    // the UNROUNDED value with the target.
    bool StepLetterboxAmount(float deltaSeconds)
    {
        if (!g_LetterboxAnimating)
            return false;

        if (g_LetterboxAmount < g_LetterboxTarget)
        {
            const double sum = (double)g_LetterboxSpeed * deltaSeconds +
                               (double)g_LetterboxAmount;
            g_LetterboxAmount = (float)sum;
            // Still less, or unordered, keeps the animation going.
            if (!(sum >= (double)g_LetterboxTarget))
                return true;
            g_LetterboxAmount = g_LetterboxTarget;
        }
        else if (g_LetterboxAmount > g_LetterboxTarget)
        {
            const double difference = (double)g_LetterboxAmount -
                                      (double)g_LetterboxSpeed * deltaSeconds;
            g_LetterboxAmount = (float)difference;
            // Still greater, or unordered, keeps the animation going.
            if (!(difference <= (double)g_LetterboxTarget))
                return true;
            g_LetterboxAmount = g_LetterboxTarget;
        }
        // else: equal, or unordered -- the flag is simply dropped.

        g_LetterboxAnimating = false;
        return true;
    }
} // namespace

// Retail: 0x0041a0f0
void SetLetterboxTarget(float target, float speed)
{
    // The fade test comes FIRST and assigns the TARGET to the amount, not the
    // other way round -- so a covered screen gets the finished bars immediately.
    if (IsFadeOpaque())
        g_LetterboxAmount = target;

    g_LetterboxTarget = target;
    g_LetterboxSpeed = speed;
    g_LetterboxAnimating = true;

    // The camera is forgotten, so the very next update reapplies the viewport even when the
    // amount landed on its target above and nothing is left to animate.
    g_LetterboxLastCamera = nullptr;
}

// Retail: 0x0041a3d0
void ForgetLetterboxCamera()
{
    g_LetterboxLastCamera = nullptr;
}

// Retail: 0x0041a3e0
bool IsLetterboxVisible()
{
    // Strictly positive.
    return g_LetterboxAmount > 0.0f;
}

// Retail: 0x0041a400
float GetLetterboxAmount()
{
    return g_LetterboxAmount;
}

// Retail: 0x0041a410
float GetLetterboxTarget()
{
    return g_LetterboxTarget;
}

int GetLetterboxBarHeight(float amount)
{
    int width = 0;
    int height = 0;
    GetSurfaceSize(&width, &height);

    // Every intermediate stays on the x87 stack, so nothing is rounded to float on the way.
    const double surfaceAspect = (double)width / (double)height;
    const double divisor =
        ((double)CINEMA_ASPECT - surfaceAspect) * amount + surfaceAspect;
    const double bars =
        ((double)height - (double)width / divisor) * 0.5 + 0.5;

    // floor then conversion to int, so the +0.5 above makes it round-half-up rather than a
    // truncation. On a surface wider than 1.85 the formula goes negative and the "bars" would
    // grow the viewport past the surface; such a surface gets no bars (the original never sees
    // one and returns floor(bars) as it is).
    const int barHeight = (int)floor(bars);
    return barHeight > 0 ? barHeight : 0;
}

// Retail: 0x0041a420
void UpdateLetterbox(CSpaceCamera* cam, float deltaSeconds)
{
    // Merely BEING animated counts as a change, so the bars are applied on every
    // tick of the slide.
    const bool stepped = StepLetterboxAmount(deltaSeconds);

    // A null camera is not an error -- the amount has been advanced and that is all this call
    // can do.
    if (cam == nullptr)
        return;

    // The camera is compared and stored before the change test.
    const bool cameraChanged = (g_LetterboxLastCamera != cam);
    g_LetterboxLastCamera = cam;
    if (!stepped && !cameraChanged)
        return;

    int width = 0;
    int height = 0;
    GetSurfaceSize(&width, &height);

    const int bars = GetLetterboxBarHeight(g_LetterboxAmount);

    // Built as extents and converted to inclusive edges before it reaches the camera.
    Rect bounds;
    bounds.Left = 0;
    bounds.Top = bars;
    bounds.RectWidth = width;
    bounds.RectHeight = height - bars * 2;

    const ViewRect view = RectToViewRect(bounds);

    // The flag argument is dead.
    cam->SetViewportEx(&view.Left, 0);
}

// Retail: 0x0041a140
void CRoomCamera::UpdateLetterbox(CRoomCamera* cam, float deltaSeconds)
{
    // The room camera has no two-argument viewport setter, so the viewport and
    // the projection fields are rebuilt inline.
    const bool stepped = StepLetterboxAmount(deltaSeconds);

    if (cam == nullptr)
        return;

    const bool cameraChanged = (g_LetterboxLastCamera != cam);
    g_LetterboxLastCamera = cam;
    if (!stepped && !cameraChanged)
        return;

    int width = 0;
    int height = 0;
    GetSurfaceSize(&width, &height);

    const int bars = GetLetterboxBarHeight(g_LetterboxAmount);

    Rect bounds;
    bounds.Left = 0;
    bounds.Top = bars;
    bounds.RectWidth = width;
    bounds.RectHeight = height - bars * 2;

    const ViewRect view = RectToViewRect(bounds);

    // Read BEFORE the viewport is stored.
    const float halfFovXDeg = cam->GetHalfFovXDeg();

    cam->m_Viewport[0] = view.Left;
    cam->m_Viewport[1] = view.Top;
    cam->m_Viewport[2] = view.Right;
    cam->m_Viewport[3] = view.Bottom;

    // Half extents from the edges, NO +1.
    cam->m_HalfWidth = (float)(cam->m_Viewport[2] - cam->m_Viewport[0]) * 0.5f;
    cam->m_HalfHeight = (float)(cam->m_Viewport[3] - cam->m_Viewport[1]) * 0.5f;

    // Both scales against the tangents the camera had BEFORE this call. Both are overwritten
    // below and nothing reads them in between; as in the original, the stores are still made.
    cam->m_XScale = cam->m_HalfWidth / cam->m_TanHalfFovX;
    cam->m_YScale = -(cam->m_HalfHeight / cam->m_TanHalfFovY);

    // The X side plane is normalised through RoomVec3Normalize.
    const double tanX =
        tan(((double)halfFovXDeg + (double)halfFovXDeg) * PI_OVER360);
    // Hor+ widescreen, as in RoomCamera.cpp: m_HalfFovXDeg keeps the 4:3 angle; the full-width
    // rectangle widens m_TanHalfFovX and the X plane, so the bars only crop height (the
    // original uses tanX itself).
    const double tanXWide = tanX * WidescreenHorPlusScale(bounds.RectWidth);
    cam->m_TanHalfFovX = (float)tanXWide;
    cam->m_HalfFovXDeg = (float)(atan2(tanX, 1.0) * RAD_TO_DEG);
    cam->m_PlaneX = {1.0f, 0.0f, (float)tanXWide};
    RoomVec3Normalize(&cam->m_PlaneX);

    cam->m_XScale = cam->m_HalfWidth / cam->m_TanHalfFovX;

    // The aspect is the RECTANGLE's, not the edges'; it stays unrounded for the division below.
    const double aspect = (double)bounds.RectWidth / (double)bounds.RectHeight;
    cam->m_Aspect = (float)aspect;

    // tanY from the stored tanX.
    const double tanY = (double)cam->m_TanHalfFovX / aspect;
    cam->m_TanHalfFovY = (float)tanY;
    cam->m_HalfFovYDeg = (float)(atan2(tanY, 1.0) * RAD_TO_DEG);
    cam->m_PlaneY = {0.0f, 1.0f, (float)tanY};
    RoomVec3Normalize(&cam->m_PlaneY);

    cam->m_YScale = -(cam->m_HalfHeight / cam->m_TanHalfFovY);
}
