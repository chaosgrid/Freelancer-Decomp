// The full-screen fade: its setters and queries and the per-frame tick that moves the level
// toward the target.
//
// The state and the meaning of each global are described in FadeToBlack.h.
//
// Retail: freelancer.exe, Client\cmn\FadeToBlack.cpp (00412010..004122a0, tick 00412360).

#include "FadeToBlack.h"

#include "Core/RenderMgr.h"
#include "Space/Cameras/SpaceCamera.h"
#include "OpenGL.h"

// Helpers local to this file.
namespace
{
    // .data:006105a8 = 1.0f. The client boots with the screen covered.
    float g_FadeLevel = 1.0f;

    // .data:006105ac = 1. With the level at 1.0 and the target at 0 the client boots already
    // animating, so the first ticks fade the covered screen in on their own. 0x00616510 /
    // 0x00616514 are zero.
    bool  g_FadeAnimating = true;
    float g_FadeTarget = 0.0f;
    // 0x00616508: static initializer LAB_00411fa0 (right after LAB_00411f90) stores 1.0 /
    // duration.
    float g_FadeSpeed = 1.0f;
    // 0x0061650c: static initializer LAB_00411f90 copies .rdata 0x005c8b64 = 1.0f into it.
    float g_FadeDuration = 1.0f;
    bool  g_FadeSkipStep = false;

    // 0x006164f0 the live colour, 0x006164fc the default. Nothing in the exe ever writes the
    // default, so it stays the black it is in .data -- but the setters still copy it every time,
    // which is what clears a colour a previous FadeInColoured left behind.
    ColorRGB g_FadeColour = {0.0f, 0.0f, 0.0f};
    const ColorRGB FADE_DEFAULT_COLOUR = {0.0f, 0.0f, 0.0f};

    // The per-tick clamp is compared as the double 0.1 (.rdata 0x005c7720) and stored as the
    // float 0.1f.
    const double MAX_FADE_STEP_COMPARE = 0.1;
    const float MAX_FADE_STEP_SECONDS = 0.1f;

    // IsFadeOpaque's threshold is the double 0.999 (.rdata 0x005c8b68); DrawFade's blend test
    // compares against the float 0.999f (0x005c8b70).
    const double FADE_OPAQUE_COMPARE = 0.999;
    const float FADE_OPAQUE_THRESHOLD = 0.999f;

    // The source file and line retail hands the viewport call.
    const char g_FadeSource[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\FadeToBlack.cpp";
    const int FADE_DRAW_LINE = 0xb4;

    void ResetColourToDefault()
    {
        g_FadeColour.r = FADE_DEFAULT_COLOUR.r;
        g_FadeColour.g = FADE_DEFAULT_COLOUR.g;
        g_FadeColour.b = FADE_DEFAULT_COLOUR.b;
    }

    // Both coloured fades read the three floats with no null test.
    void CopyColour(const float* colour3)
    {
        g_FadeColour.r = colour3[0];
        g_FadeColour.g = colour3[1];
        g_FadeColour.b = colour3[2];
    }
} // namespace

bool IsFadeOpaque()
{
    // FUN_00412010: unordered answers false.
    return static_cast<double>(g_FadeLevel) >= FADE_OPAQUE_COMPARE;
}

float GetFadeLevel()
{
    return g_FadeLevel;                             // FUN_00412030
}

float GetFadeTarget()
{
    return g_FadeTarget;                            // FUN_00412040
}

float GetFadeDuration()
{
    return g_FadeDuration;
}

const float* GetFadeColour()
{
    return &g_FadeColour.r;
}

void SetFadeTarget(float target, float speed)
{
    // FUN_00412050. Note it does NOT touch the level or the colour -- it only redirects a fade
    // that is already in whatever state it is in.
    g_FadeTarget = target;
    g_FadeAnimating = true;
    g_FadeSpeed = speed;
    g_FadeSkipStep = true;
}

void SetFadeImmediate(float level)
{
    // FUN_00412070. The hard cut: level and target both land on the argument and the animation
    // is switched off, so the next tick has nothing to do.
    g_FadeTarget = level;
    g_FadeLevel = level;
    g_FadeDuration = 1.0f;
    g_FadeAnimating = false;
    ResetColourToDefault();
    g_FadeSpeed = 1.0f;
}

void FadeIn(bool startOpaque)
{
    // FUN_004120d0. The flag is the only conditional part; everything below it runs either way.
    if (startOpaque)
        g_FadeLevel = 1.0f;

    g_FadeDuration = 1.0f;
    ResetColourToDefault();
    g_FadeTarget = 0.0f;
    g_FadeAnimating = true;
    g_FadeSkipStep = true;
    g_FadeSpeed = 1.0f;
}

void FadeOut()
{
    // FUN_00412170. Unlike FadeIn this one always forces the starting level, because fading out
    // from a partly covered screen would shorten the fade.
    g_FadeDuration = 1.0f;
    ResetColourToDefault();
    g_FadeLevel = 0.0f;
    g_FadeTarget = 1.0f;
    g_FadeAnimating = true;
    g_FadeSkipStep = true;
    g_FadeSpeed = 1.0f;
}

void FadeInColoured(const float* colour3, float duration, bool startOpaque)
{
    // FUN_004121d0. The duration default is applied INSIDE the flag test, so a call with
    // bStartOpaque false and a non-positive duration keeps whatever duration was last used --
    // including a zero one, which then divides by zero below. Retail does not guard it.
    if (startOpaque)
    {
        g_FadeDuration = 1.0f;
        g_FadeLevel = 1.0f;
    }

    CopyColour(colour3);

    if (duration > 0.0f)
        g_FadeDuration = duration;

    g_FadeTarget = 0.0f;
    g_FadeAnimating = true;
    g_FadeSkipStep = true;
    g_FadeSpeed = static_cast<float>(1.0 / static_cast<double>(g_FadeDuration));
}

void FadeOutColoured(const float* colour3, float duration)
{
    // FUN_004122a0. This one always seeds the duration, so it has no such hole.
    g_FadeDuration = 1.0f;
    g_FadeLevel = 0.0f;

    CopyColour(colour3);

    if (duration > 0.0f)
        g_FadeDuration = duration;

    g_FadeTarget = 1.0f;
    g_FadeAnimating = true;
    g_FadeSkipStep = true;
    g_FadeSpeed = static_cast<float>(1.0 / static_cast<double>(g_FadeDuration));
}

void UpdateFade(float deltaSeconds)
{
    // FUN_00412360.
    //
    // The frame a fade is started on advances it by nothing at all, which stops a long load
    // frame from swallowing the whole fade.
    if (g_FadeSkipStep)
    {
        g_FadeSkipStep = false;
        deltaSeconds = 0.0f;
    }
    else if ((double)deltaSeconds > MAX_FADE_STEP_COMPARE)
    {
        deltaSeconds = MAX_FADE_STEP_SECONDS;
    }

    if (!g_FadeAnimating)
        return;

    // Unordered compares take the falling branch.
    if (g_FadeLevel < g_FadeTarget)
    {
        // One rounding at the store (x87).
        g_FadeLevel = (float)((double)g_FadeSpeed * deltaSeconds +
                                         (double)g_FadeLevel);
        if (!(g_FadeLevel >= g_FadeTarget))
            return;
        g_FadeLevel = g_FadeTarget;
        g_FadeAnimating = false;
        return;
    }

    // Equal or unordered stops the animation with the level left as it is.
    if (!(g_FadeLevel > g_FadeTarget))
    {
        g_FadeAnimating = false;
        return;
    }

    // One rounding at the store (x87).
    g_FadeLevel = (float)((double)g_FadeLevel -
                                     (double)g_FadeSpeed * deltaSeconds);
    if (!(g_FadeLevel <= g_FadeTarget))
        return;
    g_FadeLevel = g_FadeTarget;
    g_FadeAnimating = false;
}

void DrawFade(ICamera* cam)
{
    // FUN_00412430. A NaN level draws nothing.
    const float level = g_FadeLevel;
    if (!(level > 0.0f))
        return;

    Win3DSetOrtho2D();
    Win3DSetViewport(nullptr, g_FadeSource, FADE_DRAW_LINE);

    // Blending goes on only while the fade is see-through.
    if (level < FADE_OPAQUE_THRESHOLD)
    {
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    }
    else
    {
        Win3DDisable(WIN3D_BLEND);
    }

    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(0);

    // A null camera covers the surface RenderMgr last laid out (DAT_00610850 / DAT_00610854)
    // -- not the options object's requested mode.
    int left = 0;
    int top = 0;
    int right = (int)g_RenderSurfaceWidth;
    int bottom = (int)g_RenderSurfaceHeight;
    if (cam != nullptr)
    {
        // The space camera from LAB_0054b000, the room camera (FUN_00438c90) from FUN_00558c10.
        const int* const rect = cam->GetViewport();
        left = rect[0];
        top = rect[1];
        right = rect[2];
        bottom = rect[3];
    }

    Win3DColor4f(g_FadeColour.r, g_FadeColour.g, g_FadeColour.b, level);

    // Each corner pushed half a pixel outward.
    Win3DBegin(WIN3D_QUADS);
    Win3DVertex3f((float)left - 0.5f, (float)top - 0.5f, 0.0f);
    Win3DVertex3f((float)right + 0.5f, (float)top - 0.5f, 0.0f);
    Win3DVertex3f((float)right + 0.5f, (float)bottom + 0.5f, 0.0f);
    Win3DVertex3f((float)left - 0.5f, (float)bottom + 0.5f, 0.0f);
    Win3DEnd();

    // Depth test and write go back on; culling and blending are NOT restored, as in retail.
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(1);
}
