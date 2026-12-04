// An OpenGL immediate-mode emulator on top of the D3D8-shaped IRenderPipeline. The layer the
// client draws all its flat geometry through (the fade quad and anything else that would have
// been a glBegin / glVertex / glEnd block), and the helpers around it: the glClear translation,
// the camera apply and the modelview bind.
//
// Retail: freelancer.exe, Client\cmn\OpenGL.cpp.

#pragma once

#include "Math/Math3D.h"
#include "Common/ColorRGB.h"

// This is the layer the client draws all its flat geometry through: the fade quad, and anything
// else that would have been a glBegin/glVertex/glEnd block. Vertices are accumulated into two
// static buffers and handed to the pipeline in one draw call at glEnd.
//
// The vertex format is settled by the FVF retail passes, 0x142 = XYZ | DIFFUSE | TEX1, which is
// twelve bytes of position, four of packed colour and eight of texture coordinate -- 24 bytes,
// exactly the stride the accumulator walks (0x18).
//
// Buffer sizes are retail's: 0x3000 vertices and 0x3000 indices.

struct CSpaceCamera;

// The primitive modes glBegin takes. These are Win3D's own numbering, NOT OpenGL's -- glEnd
// maps them onto D3D primitive types, and two of them are emulated rather than mapped:
// LineLoop becomes a line strip plus one closing line, and Quads is turned into a triangle list
// through a generated index buffer.
enum Win3DPrimitive
{
    WIN3D_POINTS        = 1,
    WIN3D_LINES         = 2,
    WIN3D_LINE_STRIP     = 3,
    WIN3D_TRIANGLES     = 4,
    WIN3D_TRIANGLE_STRIP = 5,
    WIN3D_TRIANGLE_FAN   = 6,
    WIN3D_LINE_LOOP      = 7,
    WIN3D_QUADS         = 8,
    WIN3D_POLYGON       = 9
};

// FUN_00421670. Starts a primitive. Note the vertex counter is reset only when the buffer is
// not locked -- retail's DAT_006168ac -- so a locked buffer accumulates across begins.
void Win3DBegin(int primitiveMode);

// FUN_00421cc0. Adds a vertex at the current colour and texture coordinate. Silently drops the
// vertex when either buffer is full, and warns once a second while it is dropping them.
void Win3DVertex3f(float x, float y, float z);

// FUN_00421bd0. Sets the current colour from four floats in 0..1. Each component is scaled,
// converted with ftol and CLAMPED to 0..255 -- retail clamps after the conversion, not before,
// so an out-of-range float saturates rather than wrapping.
void Win3DColor4f(float r, float g, float b, float a);

// FUN_00421ad0. The three-float form, clamped like Win3DColor4f; the alpha byte is 0xff.
void Win3DColor3f(float r, float g, float b);

// FUN_00421a70. The three-byte form; the alpha byte is left as 0xff.
void Win3DColor3Ub(unsigned char r, unsigned char g, unsigned char b);

// FUN_00421aa0. The pointer form of Win3DColor3Ub: Rgb[0..2], alpha 0xff.
void Win3DColor3Ubv(const unsigned char* rgb);

// FUN_00421b70. The four-byte form: R, G, B, A packed straight into ARGB with no scale and no
// clamp -- the bytes are already in 0..255.
void Win3DColor4Ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a);

// FUN_00421ba0. The pointer form of Win3DColor4Ub: Rgba[0]=R, Rgba[1]=G, Rgba[2]=B, Rgba[3]=A.
void Win3DColor4Ubv(const unsigned char* rgba);

// FUN_00421ca0. Sets the current texture coordinate that subsequent Win3DVertex3f calls stamp
// onto the vertex, the same way Win3DColor4f/3ub set the current colour.
void Win3DTexCoord2f(float u, float v);

// FUN_004214d0. Packs four 0..1 floats into a D3DCOLOR the same way Win3DColor4f does and sets
// it as pipeline state 8 -- the clear colour, not the current vertex colour.
void Win3DSetPipelineClearColor(float r, float g, float b, float a);

// FUN_004215e0 -- the glClear translation. Retail only looks at bits 0x4000 (colour) and 0x0100
// (depth); every other bit is ignored. They map to D3DCLEAR_TARGET (1) and D3DCLEAR_ZBUFFER (2).
enum Win3DClearBits
{
    WIN3D_CLEAR_COLOUR = 0x4000,
    WIN3D_CLEAR_DEPTH  = 0x0100
};

void ClearWin3DBuffers(unsigned int bits);

// FUN_00564f90 (cdecl, R,G,B,A bytes) -- sets the clear colour (each byte times 1/255), then
// clears both the colour and depth buffers.
void ClearWin3DBuffersToColor(unsigned char const* rgba);

// FUN_00421690. Ends the primitive and issues the draw.
void Win3DEnd();

// The GL capability names glEnable/glDisable understand: five for glEnable, and GL_FOG as a
// sixth for glDisable only. Anything else warns and does nothing.
enum Win3DCapability
{
    WIN3D_CULL_FACE  = 0xb44,
    WIN3D_LIGHTING_CAP = 0xb50,
    WIN3D_FOG       = 0xb60,   // glDisable only; glEnable warns on it
    WIN3D_DEPTH_TEST = 0xb71,
    WIN3D_BLEND     = 0xbe2,
    WIN3D_TEXTURE2D = 0xde1
};

// D3DBLEND factors, for the blend-func setter below. Five and six are the pair the fade uses.
enum Win3DBlendFactor
{
    WIN3D_BLEND_ONE         = 2,
    WIN3D_BLEND_SRC_ALPHA    = 5,
    WIN3D_BLEND_INV_SRC_ALPHA = 6
};

// FUN_00421dd0 / FUN_00421ed0. Note both always write ALL THREE depth states when handed
// GL_DEPTH_TEST, not just the enable -- which is why the depth cache lives in this module and
// the two setters below re-apply from it.
void Win3DEnable(int capability);
void Win3DDisable(int capability);

// FUN_004220a0. Binds a texture handle for the next glEnd's texture-stage apply and marks a
// texture as bound -- the counterpart of Win3DEnable(WIN3D_TEXTURE2D), which only raises the
// flag. Retail's glBindTexture.
void Win3DBindTexture(void* textureHandle);

// FUN_004223d0 / FUN_00422410. Texture stage 0's D3DTSS_MAGFILTER/MINFILTER, linear or point.
// FUN_004223d0 is retail's __fastcall form that hands its single argument straight back --
// kept so a caller can chain it inline the way retail's call sites do.
void* Win3DSetTextureFilterLinear(void* passThrough);
void Win3DSetTextureFilterPoint();

// FUN_00422120. The depth compare function (a D3DCMPFUNC), plus the same re-apply.
void Win3DSetDepthFunc(int compareFunc);
// FUN_004220c0. D3DRS_SRCBLEND / D3DRS_DESTBLEND, and re-applies D3DRS_ALPHABLENDENABLE from
// the cached flag. The arguments are D3D blend factors: 5 is SRCALPHA and 6 is INVSRCALPHA,
// which is the pair the fade uses.
void Win3DSetBlendFunc(int sourceFactor, int destFactor);

// FUN_00422190. D3DRS_ZWRITEENABLE, plus a re-apply of the cached ZFUNC and ZENABLE.
void Win3DSetDepthWrite(int enabled);

// FUN_00422610. Sets the pipeline viewport from a camera's ViewRect, or to the whole surface
// when Cam is null. The file and line are retail's own diagnostic arguments.
struct ICamera;
void Win3DSetViewport(ICamera* cam, const char* sourceFile, int sourceLine);

// FUN_00422390. Answers GL_VIEWPORT (0xba2) out of the state Win3DSetViewport last installed;
// any other query id is ignored. Out4[1] is the flipped Y origin, not Top itself, as retail.
void Win3DGetViewport(int query, int* out4);

// FUN_00421620 (cdecl X, Y, Width, Height, SourceFile, SourceLine) -- retail's glViewport:
// stores the four values where Win3DGetViewport reads them and hands the pipeline the rectangle
// with Y flipped back, (X, SurfaceHeight - Y - Height, Width, Height). Y is the flipped origin a
// GL_VIEWPORT query returned, so a query / set pair restores a viewport exactly (the
// ShipViewControl draw does that).
void Win3DSetViewportRect(int x, int y, int width, int height, const char* sourceFile,
                          int sourceLine);

// FUN_004227d0. Win3DSetOrtho2D's shape, but the box comes from the camera's own viewport rect
// instead of the display size.
void Win3DSetOrtho2DForCamera(CSpaceCamera* cam);

// FUN_004221f0. Sets the projection, and resets the modelview to the identity on the way.
//
// The six arguments are glOrtho's, in glOrtho's order. The modelview reset happens BEFORE the
// cache test, so it runs on every call; the cache store is unconditional.
void Win3DSetProjection(float left, float right, float bottom, float top, float nearPlane,
                        float farPlane);

// FUN_004225e0. The 2D projection every flat overlay draws through: an orthographic box from
// (0, 0) at the top left to (Width, Height) at the bottom right, with near -1 and far 1. Top and
// bottom are the way round they are because screen Y runs downward.
void Win3DSetOrtho2D();

// FUN_00422820. Perspective's sibling to Win3DSetProjection: same change-cache, sharing the same
// backing store (only the first four of its six slots), under cache "kind" 1 instead of ortho's
// kind 2. Unlike the ortho setter it does NOT touch the modelview.
void Win3DSetPerspective(float fovDeg, float aspect, float nearPlane, float farPlane);

// FUN_00422910 (cdecl Camera) -- Win3DSetPerspective from the camera's getters, called in the
// order far, near, aspect, fov. SceneObjDraw.cpp keeps a private copy (with null guards
// retail lacks).
void Win3DApplyCameraPerspective(ICamera* camera);

// FUN_00422950 (cdecl) -- the camera's perspective, then its view copied into DAT_006648dc;
// pipeline state 7 is READ: non-zero sends the copy through SetModelview, zero sets an identity
// view and the camera's view as the world.
void Win3DApplyCamera(ICamera* camera);

// FUN_00422a70 / FUN_00422ab0. Save and restore the whole projection -- cache included when the
// cache is on (kind + the four or six cached params, replayed through Win3DSetPerspective or
// Win3DSetProjection on pop) or the raw 4x4 matrix via the pipeline's own Get/SetProjection when
// the cache is off. Retail's glPushAttrib(GL_TRANSFORM_BIT) / glPopAttrib pair for this emulator.
void Win3DPushProjection();
void Win3DPopProjection();

// FUN_004213d0 -- the render-state defaults RenderMgrCreateBuffers installs after the device is
// made: blend 2/2, depth test/write on, depth func 4, no alpha blend / texture / lighting, an
// empty accumulator, identity modelview, no cached projection.
void Win3DResetState();

// FUN_004214a0 — called just before SwapBuffers: zeroes the projection set/skip counters and
// latches DAT_00610844 from game option LIKE_PETAL (0x3e).
void Win3DOnPresentFrame();

// The modelview the emulator hands to the pipeline at glEnd (retail's .data 0x006648dc).
// Exposed because the projection setter is what writes it and glEnd is what reads it.
extern Transform g_Win3DModelview;

// FUN_004215b0 -- write identity 3x3 into *Out (nine floats, no translation).
void Win3DIdentityRotation3X3(Matrix* out);

// FUN_00422690 — g_Win3DModelview = ObjectOrNull ? view(vt+0x40) * Xform : Xform;
// pipeline state 7 set -> SetModelview, else SetView(view or identity) + SetWorld(Xform).
// ObjectOrNull is a camera (TexturePanelsDrawPiece) or null (DrawClouds, the UI tables).
void Win3DBindModelview(ICamera* objectOrNull, Transform const* xform);

// FUN_00422fe0. A GLU-style sphere helper from the same retail source file. Fills OutPoints
// (Cols*Rows*3 floats) with a UV-sphere point grid: Rows rings from pole to pole (phi 0..pi) of
// Cols points each (theta 0..2pi), at Radius.
//
// Retail builds the per-column cosine/sine table into two 256-float stack arrays indexed 1..Cols
// (index 0 unused) and reads table[Cols] for the last column rather than wrapping back to
// table[0] -- so the last column is not bit-identical to the first even though both are at
// theta==0 mod 2pi. The port keeps that quirk and the same 256-column ceiling.
void Win3DBuildSpherePoints(float* outPoints, float radius, int cols, int rows);

// FUN_004230c0. Draws the grid Win3DBuildSpherePoints produces: every interior latitude ring
// (all rows except the first and last) as a closed line loop, then every longitude line (all
// rows, one column) as a line strip. Disables WIN3D_TEXTURE2D first.
void Win3DDrawSphereGrid(const float* points, int cols, int rows);

// FUN_00423180 (cdecl) -- a wireframe sphere: the points into the static 0x3000-byte buffer
// DAT_006649c8, the modelview from Camera and Xform, then Win3DDrawSphereGrid. Caller:
// HUD_Target's target view (16 x 16).
void Win3DDrawWireSphere(ICamera* camera, Transform const* xform, float radius, int cols, int rows);

// FUN_00423b30 / FUN_00423b60 (cdecl Out, A, B): Out = A + B / Out = A - B, each component
// rounded to float. Out may alias an input (all loads precede the stores).
void Win3DVec3Add(Vector* out, Vector const* a, Vector const* b);
void Win3DVec3Sub(Vector* out, Vector const* a, Vector const* b);

// The argument of the fuzzy-line drawers, 0x50 bytes. Retail has no name for it; the only
// builder is the tractor beam draw (LAB_00512da0).
struct Win3DFuzzyLine
{
    unsigned char curved;   // +0x00 0 = a straight line, else the arc
    void* texture;           // +0x04 ITextureLibrary2 record (a shape's TextureRef::Texture); null
                             //       = an untextured line strip
    Vector start;          // +0x08
    Vector end;            // +0x14 the straight line's end; the arc ends at Control + (End -
                             //       Control) rescaled to |Start - Control|
    Vector control;        // +0x20 the arc's centre (read only when curved)
    Vector eyePos;         // +0x2c the camera position the textured quads turn towards
    ColorRGB color;          // +0x38 Win3DColor3f
    float width;             // +0x44 segment length, and the arc's chord for the step angle
    float jitterScale;       // +0x48 RandomVector radius = jitterScale * Width
    float sideScale;         // +0x4c straight line only: the quad's side-vector scale
};
static_assert(sizeof(Win3DFuzzyLine) == 0x50, "FUN_00423be0 argument is 0x50 bytes");

// FUN_00423be0 (cdecl Line). A jittered line from Start to End in segments of about Width: a
// line strip when Texture is null, otherwise one camera-facing textured quad per segment
// (additive blend 2/2). Hands the whole record to Win3DDrawFuzzyArc when curved is set.
void Win3DDrawFuzzyLine(Win3DFuzzyLine const* line);

// FUN_004231f0 (cdecl Line). The curved sibling: the arc about Control from Start through the
// angle to End, stepped by quaternion rotations of (Start - Control), jittered the same way.
void Win3DDrawFuzzyArc(Win3DFuzzyLine const* line);

// FUN_00423b90 (cdecl Out, Matrix, Source) -- TransformMatrix through the engine cached in
// DAT_006679d8, into a local that is then copied to Out.
void Win3DTransformByMatrix(Vector& out, Matrix const& mat, Vector const& source);
