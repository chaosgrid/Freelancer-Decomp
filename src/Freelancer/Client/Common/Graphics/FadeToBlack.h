// The full-screen fade the client runs over every transition (fade to black and back).
//
// It is a plain global state machine, no object: a current level, a target, a speed and a
// colour. The letterbox reads the level to decide whether a change can be applied instantly,
// and the space HUD dims against it. The tick is in FadeToBlack.cpp.
//
// Retail: freelancer.exe, Client\cmn\FadeToBlack.cpp.

#pragma once

// The globals (in FadeToBlack.cpp):
//
//   g_FadeLevel          the live 0..1 opacity. It starts at 1.0, so the client starts fully
//                        faded out and the first fade-in is what reveals it.
//   g_FadeAnimating      whether the level is still moving toward the target; it starts true,
//                        so the boot fade-in (1.0 -> target 0) runs without any setter call
//   g_FadeTarget         where the level is heading
//   g_FadeSpeed          level units per second: 1 / duration
//   g_FadeDuration       the duration the speed was derived from; 1.0f at startup
//   g_FadeSkipStep       set by every setter; makes the next tick advance by zero seconds
//   g_FadeColour         the colour faded to, as three floats
//   FADE_DEFAULT_COLOUR  the colour the setters reset to -- all zero, and nothing ever writes
//                        it, so "fade to black" is literal

// True once the fade is (near enough) fully opaque -- the threshold is 0.999, not 1.0, so a fade that has all but finished already counts as covering the
// screen. This is what lets the letterbox snap instead of animating: nobody can see the change.
bool IsFadeOpaque();

float GetFadeLevel();
float GetFadeTarget();

// The duration the current speed was derived from. The docking camera compares
// its remaining time against this to decide when to start fading out.
float GetFadeDuration();

// Aim at a new level at the given speed, leaving the colour alone.
void SetFadeTarget(float target, float speed);

// Put the level AND the target at level immediately, stop animating, and reset the
// colour to the default. This is the hard cut every scene change uses -- and every one of its
// nine call sites passes 1.0f, i.e. "cut to a covered screen".
void SetFadeImmediate(float level);

// Fade IN (target 0) over one second, resetting the colour. startOpaque forces
// the level to 1.0 first, so the fade starts from a covered screen rather than wherever it was.
void FadeIn(bool startOpaque);

// Fade OUT (target 1) over one second from a clear screen, resetting the colour.
void FadeOut();

// The same two fades with a colour and a duration. A duration that is not strictly positive
// is ignored and the previous one kept -- the guard is `duration > 0`, so zero and negatives
// both fall through to the old value.
void FadeInColoured(const float* colour3, float duration, bool startOpaque);
void FadeOutColoured(const float* colour3, float duration);

// Advances the level. Two quirks worth knowing, both reproduced:
//   * the first tick after any setter advances by ZERO seconds (g_FadeSkipStep), so a fade
//     never eats the frame it was started on;
//   * every other tick is clamped to 0.1 seconds, so a long stall cannot jump the fade.
void UpdateFade(float deltaSeconds);

// The colour currently being faded to, three floats. Read-only view of g_FadeColour.
const float* GetFadeColour();

// Draws the fade: one screen-covering quad at the current colour and level, through the
// Win3D immediate-mode layer. cam supplies the rectangle (GetViewport); a null cam covers the
// whole surface.
//
// The quad is pushed out by HALF A PIXEL on every edge (the usual D3D texel-centre correction).
// Blending is enabled only while the level is UNDER 0.999: a fully covered screen draws opaque.
//
// Draws nothing at all when the level is not strictly positive. Callers: the space frame
// (the active space camera, through AsCamera) and the room frame (the room camera).
struct ICamera;
void DrawFade(ICamera* cam);
