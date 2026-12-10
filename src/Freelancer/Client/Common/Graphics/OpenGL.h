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
// The vertex format is XYZ | DIFFUSE | TEX1: twelve bytes of position, four of packed colour
// and eight of texture coordinate, 24 bytes per vertex.
//
// Buffer sizes are retail's: 0x3000 vertices and 0x3000 indices.

struct CSpaceCamera;

// The primitive modes glBegin takes. These are Win3D's own numbering, NOT OpenGL's -- glEnd
// maps them onto D3D primitive types, and two of them are emulated rather than mapped:
// WIN3D_LINE_LOOP becomes a line strip plus one closing line, and WIN3D_QUADS is turned into a
// triangle list through a generated index buffer.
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

// Starts a primitive. The vertex counter is reset only when the buffer is not locked, so a
// locked buffer accumulates across begins.
void Win3DBegin(int primitiveMode);

// Adds a vertex at the current colour and texture coordinate. Silently drops the
// vertex when either buffer is full, and warns once a second while it is dropping them.
void Win3DVertex3f(float x, float y, float z);

// Sets the current colour from four floats in 0..1. Each component is scaled, truncated to an
// integer and then clamped to 0..255, so an out-of-range float saturates rather than wrapping.
void Win3DColor4f(float r, float g, float b, float a);

// The three-float form, clamped like Win3DColor4f; the alpha byte is 0xff.
void Win3DColor3f(float r, float g, float b);

// The three-byte form; the alpha byte is left as 0xff.
void Win3DColor3Ub(unsigned char r, unsigned char g, unsigned char b);

// The pointer form of Win3DColor3Ub: Rgb[0..2], alpha 0xff.
void Win3DColor3Ubv(const unsigned char* rgb);

// The four-byte form: R, G, B, A packed straight into ARGB with no scale and no
// clamp -- the bytes are already in 0..255.
void Win3DColor4Ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a);

// The pointer form of Win3DColor4Ub: Rgba[0]=R, Rgba[1]=G, Rgba[2]=B, Rgba[3]=A.
void Win3DColor4Ubv(const unsigned char* rgba);

// Sets the current texture coordinate that subsequent Win3DVertex3f calls stamp
// onto the vertex, the same way Win3DColor4f/3ub set the current colour.
void Win3DTexCoord2f(float u, float v);

// Packs four 0..1 floats into a D3DCOLOR the same way Win3DColor4f does and sets
// it as Render::PIPELINE_STATE_CLEAR_COLOR -- the clear colour, not the current vertex colour.
void Win3DSetPipelineClearColor(float r, float g, float b, float a);

// The glClear translation. Only WIN3D_CLEAR_COLOUR and WIN3D_CLEAR_DEPTH are looked at; every
// other bit is ignored. They map to D3DCLEAR_TARGET and D3DCLEAR_ZBUFFER.
enum Win3DClearBits
{
    WIN3D_CLEAR_COLOUR = 0x4000,
    WIN3D_CLEAR_DEPTH  = 0x0100
};

void ClearWin3DBuffers(unsigned int bits);

// Sets the clear colour from R, G, B, A bytes (each byte times 1/255), then clears both the
// colour and depth buffers.
void ClearWin3DBuffersToColor(unsigned char const* rgba);

// Ends the primitive and issues the draw.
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

// D3DBLEND factors, for the blend-func setter below. WIN3D_BLEND_SRC_ALPHA and
// WIN3D_BLEND_INV_SRC_ALPHA are the pair the fade uses.
enum Win3DBlendFactor
{
    WIN3D_BLEND_ONE         = 2,
    WIN3D_BLEND_SRC_ALPHA    = 5,
    WIN3D_BLEND_INV_SRC_ALPHA = 6
};

// Both always write ALL THREE depth states when handed WIN3D_DEPTH_TEST, not just the enable
// -- which is why the depth cache lives in this module and the two setters below re-apply
// from it.
void Win3DEnable(int capability);
void Win3DDisable(int capability);

// Binds a texture handle for the next glEnd's texture-stage apply and marks a
// texture as bound -- the counterpart of Win3DEnable(WIN3D_TEXTURE2D), which only raises the
// flag. Retail's glBindTexture.
void Win3DBindTexture(void* textureHandle);

// Texture stage 0's D3DTSS_MAGFILTER/MINFILTER, linear or point. The linear form hands its
// single argument straight back, so a caller can chain it inline the way the original call
// sites do.
void* Win3DSetTextureFilterLinear(void* passThrough);
void Win3DSetTextureFilterPoint();

// The depth compare function (a D3DCMPFUNC), plus the same re-apply.
void Win3DSetDepthFunc(int compareFunc);
// D3DRS_SRCBLEND / D3DRS_DESTBLEND, and re-applies D3DRS_ALPHABLENDENABLE from
// the cached flag. The arguments are D3D blend factors (Win3DBlendFactor).
void Win3DSetBlendFunc(int sourceFactor, int destFactor);

// D3DRS_ZWRITEENABLE, plus a re-apply of the cached ZFUNC and ZENABLE.
void Win3DSetDepthWrite(int enabled);

// Sets the pipeline viewport from a camera's viewport rect, or to the whole surface when cam
// is null. The file and line are the original's own diagnostic arguments.
struct ICamera;
void Win3DSetViewport(ICamera* cam, const char* sourceFile, int sourceLine);

// The query ids Win3DGetViewport answers: GL_VIEWPORT only.
enum Win3DQuery
{
    WIN3D_QUERY_VIEWPORT = 0xba2
};

// Answers WIN3D_QUERY_VIEWPORT out of the state Win3DSetViewport last installed; any other query
// id is ignored. out4[1] is the flipped Y origin, not the top itself, as retail.
void Win3DGetViewport(int query, int* out4);

// The original's glViewport: stores the four values where Win3DGetViewport reads them and
// hands the pipeline the rectangle with y flipped back, (x, surfaceHeight - y - height, width,
// height). y is the flipped origin a
// GL_VIEWPORT query returned, so a query / set pair restores a viewport exactly (the
// ShipViewControl draw does that).
void Win3DSetViewportRect(int x, int y, int width, int height, const char* sourceFile,
                          int sourceLine);

// Win3DSetOrtho2D's shape, but the box comes from the camera's own viewport rect
// instead of the display size.
void Win3DSetOrtho2DForCamera(CSpaceCamera* cam);

// Sets the projection, and resets the modelview to the identity on the way.
//
// The six arguments are glOrtho's, in glOrtho's order. The modelview reset happens BEFORE the
// cache test, so it runs on every call; the cache store is unconditional.
void Win3DSetProjection(float left, float right, float bottom, float top, float nearPlane,
                        float farPlane);

// The 2D projection every flat overlay draws through: an orthographic box from
// (0, 0) at the top left to (Width, Height) at the bottom right, with near -1 and far 1. Top and
// bottom are the way round they are because screen Y runs downward.
void Win3DSetOrtho2D();

// Perspective's sibling to Win3DSetProjection: same change-cache, sharing the same
// backing store (only the first four of its six slots), under cache "kind" 1 instead of ortho's
// kind 2. Unlike the ortho setter it does NOT touch the modelview.
void Win3DSetPerspective(float fovDeg, float aspect, float nearPlane, float farPlane);

// Win3DSetPerspective from the camera's getters, called in the
// order far, near, aspect, fov. SceneObjDraw.cpp keeps a private copy (with null guards
// retail lacks).
void Win3DApplyCameraPerspective(ICamera* camera);

// The camera's perspective, then its view copied into g_Win3DModelview;
// Render::PIPELINE_STATE_VIEWSPACE_LIGHTS is READ: non-zero sends the copy through
// SetModelview, zero sets an identity view and the camera's view as the world.
void Win3DApplyCamera(ICamera* camera);

// Save and restore the whole projection -- cache included when the
// cache is on (kind + the four or six cached params, replayed through Win3DSetPerspective or
// Win3DSetProjection on pop) or the raw 4x4 matrix via the pipeline's own Get/SetProjection when
// the cache is off. Retail's glPushAttrib(GL_TRANSFORM_BIT) / glPopAttrib pair for this emulator.
void Win3DPushProjection();
void Win3DPopProjection();

// The render-state defaults RenderMgrCreateBuffers installs after the device is
// made: blend 2/2, depth test/write on, depth func 4, no alpha blend / texture / lighting, an
// empty accumulator, identity modelview, no cached projection.
void Win3DResetState();

// Called just before SwapBuffers: zeroes the projection set/skip counters and turns the
// projection cache on unless the game option GAME_OPT_LIKE_PETAL is set.
void Win3DOnPresentFrame();

// The modelview the emulator hands to the pipeline at Win3DEnd.
// Exposed because the projection setter is what writes it and glEnd is what reads it.
extern Transform g_Win3DModelview;

// Write identity 3x3 into *out (nine floats, no translation).
void Win3DIdentityRotation3X3(Matrix* out);

// g_Win3DModelview = objectOrNull ? view * xform : xform;
// Render::PIPELINE_STATE_VIEWSPACE_LIGHTS set -> SetModelview, else SetView(view or identity)
// + SetWorld(xform). objectOrNull is a camera (TexturePanelsDrawPiece) or null (DrawClouds, the
// UI tables).
void Win3DBindModelview(ICamera* objectOrNull, Transform const* xform);

// A GLU-style sphere helper from the same retail source file. Fills outPoints
// (Cols*Rows*3 floats) with a UV-sphere point grid: Rows rings from pole to pole (phi 0..pi) of
// Cols points each (theta 0..2pi), at Radius.
//
// Retail builds the per-column cosine/sine table into two 256-float stack arrays indexed 1..Cols
// (index 0 unused) and reads table[Cols] for the last column rather than wrapping back to
// table[0] -- so the last column is not bit-identical to the first even though both are at
// theta==0 mod 2pi. The port keeps that quirk and the same 256-column ceiling.
void Win3DBuildSpherePoints(float* outPoints, float radius, int cols, int rows);

// Draws the grid Win3DBuildSpherePoints produces: every interior latitude ring
// (all rows except the first and last) as a closed line loop, then every longitude line (all
// rows, one column) as a line strip. Disables WIN3D_TEXTURE2D first.
void Win3DDrawSphereGrid(const float* points, int cols, int rows);

// A wireframe sphere: the points into a static buffer of 0x400 points, the modelview from
// camera and xform, then Win3DDrawSphereGrid. Caller: the HUD's target view (16 x 16).
void Win3DDrawWireSphere(ICamera* camera, Transform const* xform, float radius, int cols, int rows);

// out = a + b / out = a - b, each component rounded to float. out may alias an input (all
// loads precede the stores).
void Win3DVec3Add(Vector* out, Vector const* a, Vector const* b);
void Win3DVec3Sub(Vector* out, Vector const* a, Vector const* b);

// The argument of the fuzzy-line drawers. The original has no name for it; the only builder
// is the tractor beam draw.
struct Win3DFuzzyLine
{
    unsigned char Curved;   // 0 = a straight line, else the arc
    // ITextureLibrary2 record (a shape's TextureRef::Texture); null = an untextured line strip.
    void* Texture;
    Vector Start;
    // The straight line's end; the arc ends at Control + (End - Control) rescaled to
    // |Start - Control|.
    Vector End;
    Vector Control;        // the arc's centre (read only when curved)
    Vector EyePos;         // the camera position the textured quads turn towards
    ColorRGB Color;          // Win3DColor3f
    float Width;             // segment length, and the arc's chord for the step angle
    float JitterScale;       // RandomVector radius = JitterScale * Width
    float SideScale;         // straight line only: the quad's side-vector scale
};

// A jittered line from Start to End in segments of about Width: a line strip when Texture is
// null, otherwise one camera-facing textured quad per segment (additive blend, ONE / ONE).
// Hands the whole record to Win3DDrawFuzzyArc when Curved is set.
void Win3DDrawFuzzyLine(Win3DFuzzyLine const* line);

// The curved sibling: the arc about Control from Start through the
// angle to End, stepped by quaternion rotations of (Start - Control), jittered the same way.
void Win3DDrawFuzzyArc(Win3DFuzzyLine const* line);

// TransformMatrix through the lazily acquired math engine, into a local that is then copied to
// out.
void Win3DTransformByMatrix(Vector& out, Matrix const& mat, Vector const& source);
