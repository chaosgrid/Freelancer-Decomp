// The damage indicator element: four edge sprites that flash on the side of the screen a hit
// came from.
//
// The class is declared in hud_damage_indicator.h.
//
// Retail: freelancer.exe, Client\Space\HUD_DamageIndicator.cpp.

#include "Space/HUD/hud_damage_indicator.h"

#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Core/game_options.h"
#include "Core/globals.h"
#include "Common/mouse.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Space/player_behavior.h"
#include "Interface/win3d.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

static_assert(sizeof(HUDDamageIndicatorPart) == 0x2c, "retail damage-indicator part is 0x2c");
static_assert(sizeof(CHUD_DamageIndicator) == 0x414, "retail CHUD_DamageIndicator is 0x414 bytes");

namespace
{
    // DAT_00674a10 -- the live indicator.
    CHUD_DamageIndicator* g_HUDDamageIndicator = nullptr;

    // DAT_00674a0c -- this TU's 3DMathEngine, FUN_005b73e0 on first use (retail repeats the
    // test at every use site).
    CI3DMathEngine* g_DamageIndicatorMath = nullptr;

    CI3DMathEngine* DamageIndicatorMath()
    {
        if (g_DamageIndicatorMath == nullptr)
        {
            g_DamageIndicatorMath = Acquire3DMathEngine();
        }
        return g_DamageIndicatorMath;
    }

    char const g_DamageIndicatorCpp[] =
        "E:\\FL\\Scratch\\Source\\Client\\Space\\HUD_DamageIndicator.cpp"; // .rdata 0x005d8198
    char const g_DamageBottomMesh[] = "interface\\hud\\HUD_damagebottom.3db"; // .rdata 0x005d8130

    float const FLASH_SECONDS = 0.7f;   // DAT_005d800c -- the hit amount and Draw's divisor
    float const FLASH_AHEAD = 0.35f;    // DAT_005d8008 -- FlashTowards' straight-ahead bonus
    float const FLASH_MAX = 1.0f;       // DAT_005d8004
    float const ALPHA_MAX = 0.8f;       // DAT_005d8010
    double const QUADRANT_TURN = 0.39269909262657166; // DAT_005d8158, pi/8
    double const INV255 = 0.00392156862745098;      // DAT_005c89c8
    double const BYTE_SCALE = 255.0;                 // DAT_005c89c0

    // FUN_004104c0 (cdecl) -- clamp to 0..255.
    int ClampByte(int value)
    {
        if (value < 0)
        {
            return 0;
        }
        if (value > 0xff)
        {
            return 0xff;
        }
        return value;
    }

    // The unrounded sum is compared; below 1.0 it is kept, anything else (NaN included)
    // stores 1.0.
    void AddFlash(float& flash, float amount)
    {
        double const sum = (double)amount + (double)flash;
        flash = sum < (double)FLASH_MAX ? (float)sum : FLASH_MAX;
    }

    // The fade step of FUN_004d6af0 / FUN_004d6be0: above zero it loses the frame time,
    // otherwise (NaN included) it is set to 0.
    void FadeFlash(float& flash, double frameTime)
    {
        if (flash > 0.0f)
        {
            flash = (float)((double)flash - frameTime);
        }
        else
        {
            flash = 0.0f;
        }
    }

    // The rotation of QUADRANT_TURN about Z both FlashFromPosition and FlashTowards build on
    // the stack.
    Matrix QuadrantMatrix()
    {
        float const cosValue = (float)cos(QUADRANT_TURN);
        float const sinValue = (float)sin(QUADRANT_TURN);
        Matrix m;
        m.e[0][0] = cosValue;
        m.e[0][1] = -sinValue;
        m.e[0][2] = 0.0f;
        m.e[1][0] = sinValue;
        m.e[1][1] = cosValue;
        m.e[1][2] = 0.0f;
        m.e[2][0] = 0.0f;
        m.e[2][1] = 0.0f;
        m.e[2][2] = 1.0f;
        return m;
    }

    // Draw's alpha for one arrow: Flash / 0.7 when above zero, capped at 0.8. False when the
    // arrow is not drawn (zero, negative or NaN).
    bool FlashAlpha(float flash, float* outAlpha)
    {
        double const ratio = (double)flash / (double)FLASH_SECONDS;
        if (!(ratio > 0.0))
        {
            return false;
        }
        *outAlpha = ratio < (double)ALPHA_MAX ? (float)ratio : ALPHA_MAX;
        return true;
    }

    // The tint and draw tail shared by all four arrows: FUN_004a1af0 with the byte quad, then
    // IRenderer2 slot 7 (&DAT_0067dbf8, instance, 1.0f, 0, 0, 0).
    void DrawPart(HUDDamageIndicatorPart& part, unsigned char const* colour)
    {
        part.holder.SetColor(colour);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), part.holder.m_EngineInstance, 1.0f, 0, nullptr,
                               nullptr);
    }

    // The colour the first two arrows build inline: from DAT_00679ba8's bytes 0, 2, 1 and the
    // alpha. Bytes 1 and 2 are rounded to float before the x255; byte 0 stays on the FPU stack,
    // so its /255*255 round trip is taken at the FPU's precision (under 53-bit precision it
    // lands one below for 24 byte values -- the same truncation the double arithmetic gives).
    void InlineColour(float alpha, unsigned char* outColour)
    {
        unsigned long const palette = g_NNPaletteRed;
        int const byte0 = (int)(palette & 0xff);
        int const byte1 = (int)((palette >> 8) & 0xff);
        int const byte2 = (int)((palette >> 16) & 0xff);
        float const byte1F = (float)((double)byte1 * INV255);
        float const byte2F = (float)((double)byte2 * INV255);
        outColour[0] = 0;
        outColour[1] = 0;
        outColour[2] = 0;
        outColour[3] = 0;
        outColour[0] = (unsigned char)(
            ClampByte((int)((double)byte0 * INV255 * BYTE_SCALE)));
        outColour[1] = (unsigned char)(
            ClampByte((int)((double)byte2F * BYTE_SCALE)));
        outColour[2] = (unsigned char)(
            ClampByte((int)((double)byte1F * BYTE_SCALE)));
        outColour[3] = (unsigned char)(
            ClampByte((int)((double)alpha * BYTE_SCALE)));
    }

    // FUN_004d6a40 (thiscall on a byte quad) -- each float x255.0, ftol, clamped to 0..255
    // (inline, not through FUN_004104c0), into bytes 0..3.
    void ColourFromFloats(unsigned char* outColour, float r, float g, float b, float a)
    {
        outColour[0] = (unsigned char)(
            ClampByte((int)((double)r * BYTE_SCALE)));
        outColour[1] = (unsigned char)(
            ClampByte((int)((double)g * BYTE_SCALE)));
        outColour[2] = (unsigned char)(
            ClampByte((int)((double)b * BYTE_SCALE)));
        outColour[3] = (unsigned char)(
            ClampByte((int)((double)a * BYTE_SCALE)));
    }

    // The colour the last two arrows build through FUN_004d6a40: the same bytes 0, 2, 1, each
    // rounded to a float first.
    void CalledColour(float alpha, unsigned char* outColour)
    {
        unsigned long const palette = g_NNPaletteRed;
        int const byte0 = (int)(palette & 0xff);
        int const byte1 = (int)((palette >> 8) & 0xff);
        int const byte2 = (int)((palette >> 16) & 0xff);
        ColourFromFloats(outColour, (float)((double)byte0 * INV255),
                         (float)((double)byte2 * INV255),
                         (float)((double)byte1 * INV255), alpha);
    }
}

CHUD_DamageIndicator* GetHUDDamageIndicator()
{
    return g_HUDDamageIndicator;
}

// ============================================================================================
// HUDDamageIndicatorPart
// ============================================================================================

HUDDamageIndicatorPart::HUDDamageIndicatorPart(char const* path, float degrees)
    : flash(0.0f)
{
    // FUN_004d72a0.
    ClientMeshHolderConstruct(&holder);
    holder.m_UserFloats[3] = 1.0f;          // +0x20
    holder.m_UserFloats[2] = 1.0f;          // +0x1c
    holder.m_UserFloats[1] = 1.0f;          // +0x18
    holder.m_UserFloats[0] = 1.0f;          // +0x14
    holder.m_UserFloats[4] = 1.0f;          // +0x24
    holder.m_AnimOrArchIndex = -1;          // +0x10
    holder.LoadFromPath(path, 0, true); // FUN_0059ec80
    if (!holder.HasInstance())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: HUD_DamageIndicator is missing: %s.",
              g_DamageIndicatorCpp, 0xf7, path);
    }

    // The sine takes the angle rounded to float; the cosine takes the unrounded product.
    double const angle = (double)degrees * (double)0.017453292f;
    float const angleF = (float)angle;
    float const cosValue = (float)cos(angle);
    float const sinValue = (float)sin((double)angleF);
    Transform xform;
    xform.rotation.e[0][0] = cosValue;
    xform.rotation.e[0][1] = -sinValue;
    xform.rotation.e[0][2] = 0.0f;
    xform.rotation.e[1][0] = sinValue;
    xform.rotation.e[1][1] = cosValue;
    xform.rotation.e[1][2] = 0.0f;
    xform.rotation.e[2][0] = 0.0f;
    xform.rotation.e[2][1] = 0.0f;
    xform.rotation.e[2][2] = 1.0f;
    xform.translation = {0.0f, 0.0f, -1.0f};
    // The instance is used as it is, -1 included, as in retail.
    DALib::g_Engine->SetInstanceMatrix(holder.m_EngineInstance, &xform);   // +0x9c
    DALib::g_Engine->UpdateInstance(holder.m_EngineInstance, 0, nullptr);  // +0x6c
}

HUDDamageIndicatorPart::~HUDDamageIndicatorPart()
{
    // FUN_004d7400: release with an instance bound; the holder's own destructor FUN_0059ef20
    // then runs the same release again and finds nothing.
    if (holder.HasInstance())
    {
        holder.ReleaseWithAnim();
    }
}

// ============================================================================================
// HUD_DamageIndicator
// ============================================================================================

CHUD_DamageIndicator::CHUD_DamageIndicator(INIReader& /*Reader*/)
    : m_PartDeg180(g_DamageBottomMesh, 180.0f)
    , m_PartDeg0(g_DamageBottomMesh, 0.0f)
    , m_PartDegMinus90(g_DamageBottomMesh, -90.0f)
    , m_PartDeg90(g_DamageBottomMesh, 90.0f)
{
    // FUN_004d62d0: Create's body is inlined here (Win3D::Create called directly). Flags are
    // not touched.
    g_HUDDamageIndicator = this;
    CHUDItem::m_Name = "DamageIndicator";
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);
    CWin3D::Create(nullptr, nullptr);
    CWin3D::SetName("HUD_DamageIndicator");
    m_ClassName = "HUD_DamageIndicator";
}

CHUD_DamageIndicator::~CHUD_DamageIndicator()
{
    // FUN_004d64c0: then the member and base destructors.
    g_HUDDamageIndicator = nullptr;
}

bool CHUD_DamageIndicator::Create(CWin3D* newParent, void* data)
{
    // LAB_004f3d70 (this = the WinControl face).
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);
    return CWin3D::Create(newParent, data);
}

void CHUD_DamageIndicator::Update()
{
    // FUN_004d6af0 (this = the WinControl face).
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
        SetFlags(WIN3D_ACTIVE);
    }
    else
    {
        SetHiddenWithChildren(true);
    }
    double const frameTime = GetClientFrameTimeCapped();
    FadeFlash(m_PartDeg0.flash, frameTime);
    FadeFlash(m_PartDeg180.flash, frameTime);
    FadeFlash(m_PartDegMinus90.flash, frameTime);
    FadeFlash(m_PartDeg90.flash, frameTime);
    CWin3D::Update();
}

void CHUD_DamageIndicator::UpdateInactive()
{
    // FUN_004d6be0 (this = the WinControl face).
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    double const frameTime = GetClientFrameTimeCapped();
    FadeFlash(m_PartDeg0.flash, frameTime);
    FadeFlash(m_PartDeg180.flash, frameTime);
    FadeFlash(m_PartDegMinus90.flash, frameTime);
    FadeFlash(m_PartDeg90.flash, frameTime);
    CWin3D::UpdateInactive();
}

void CHUD_DamageIndicator::Draw()
{
    // LAB_004d65f0 (this = the WinControl face).
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_HUD) == 0)
    {
        return;
    }
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }

    unsigned char colour[4];
    float alpha = 0.0f;
    if (FlashAlpha(m_PartDeg0.flash, &alpha))
    {
        InlineColour(alpha, colour);
        DrawPart(m_PartDeg0, colour);
    }
    if (FlashAlpha(m_PartDeg180.flash, &alpha))
    {
        InlineColour(alpha, colour);
        DrawPart(m_PartDeg180, colour);
    }
    if (FlashAlpha(m_PartDegMinus90.flash, &alpha))
    {
        CalledColour(alpha, colour);
        DrawPart(m_PartDegMinus90, colour);
    }
    if (!FlashAlpha(m_PartDeg90.flash, &alpha))
        return;

    // FUN_004b5140 zeroes the quad before FUN_004d6a40 fills it.
    memset(colour, 0, sizeof(colour));
    CalledColour(alpha, colour);
    DrawPart(m_PartDeg90, colour);
}

void CHUD_DamageIndicator::FlashFromPosition(Vector const* worldPos)
{
    // FUN_004d6d40.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    // Slot 4's body is slot 3's (0x5F1F0 in Common, ICF), so the pointer is the whole
    // transform the math engine reads.
    Transform const& shipXform = player->GetTransform();
    Vector local;
    DamageIndicatorMath()->InverseTransform(local, shipXform,
                                            *worldPos);
    Vector const source = local;
    Matrix const turn = QuadrantMatrix();
    Vector turned;
    DamageIndicatorMath()->TransposeTransform(turned, turn, source);

    // y, then x: <= 0 and NaN go the "no" way.
    if (turned.y > 0.0f)
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg180.flash, FLASH_SECONDS);     // +0x38c
        }
        else
        {
            AddFlash(m_PartDegMinus90.flash, FLASH_SECONDS); // +0x3e4
        }
    }
    else
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg90.flash, FLASH_SECONDS);      // +0x410
        }
        else
        {
            AddFlash(m_PartDeg0.flash, FLASH_SECONDS);       // +0x3b8
        }
    }
}

void CHUD_DamageIndicator::FlashAlongRay(Vector const* origin, Vector const* direction)
{
    // FUN_004d6cd0: each Direction component x -1000.0f (DAT_005d8154), plus Origin's. The z
    // product is rounded to a float local before its add; x and y stay on the FPU.
    float const k = -1000.0f;
    float const zScaled = (float)((double)direction->z * k);
    Vector point;
    point.x = (float)((double)direction->x * k + origin->x);
    point.y = (float)((double)direction->y * k + origin->y);
    point.z = (float)((double)zScaled + origin->z);
    FlashTowards(&point);
}

void CHUD_DamageIndicator::FlashTowardsPoint(Vector const* point, float /*Unused*/)
{
    // FUN_004d6f00.
    FlashTowards(point);
}

void CHUD_DamageIndicator::FlashTowards(Vector const* point)
{
    // FUN_004d6f10.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    float radius = 0.0f;
    Vector center;
    player->GetPhysicalRadius(radius, center);
    Transform const& shipXform = player->GetTransform();

    // The ship's rotation at its physical centre, pushed back by (0, 0, -Radius).
    Transform frame;
    frame.rotation = shipXform.rotation;
    frame.translation = center;
    Vector back;
    back = {0.0f, 0.0f, -radius};
    Vector rotated;
    DamageIndicatorMath()->Rotate(rotated, frame, back);
    // FUN_004d7270 (Vector::operator+=).
    frame.translation.x = rotated.x + frame.translation.x;
    frame.translation.y = rotated.y + frame.translation.y;
    frame.translation.z = rotated.z + frame.translation.z;

    Vector local;
    DamageIndicatorMath()->InverseTransform(local, frame,
                                            *point);
    Vector const source = local;

    // A hit from straight ahead -- |z| above |x| and above |y| (NaN fails both) and z not below
    // zero -- adds 0.35 to all four arrows; z below zero leaves without touching anything.
    float const absX = fabsf(local.x);
    float const absY = fabsf(local.y);
    float const absZ = fabsf(local.z);
    if (absZ > absX && absZ > absY)
    {
        if (local.z < 0.0f)
        {
            return;
        }
        AddFlash(m_PartDeg180.flash, FLASH_AHEAD);
        AddFlash(m_PartDeg0.flash, FLASH_AHEAD);
        AddFlash(m_PartDegMinus90.flash, FLASH_AHEAD);
        AddFlash(m_PartDeg90.flash, FLASH_AHEAD);
    }

    // The same quadrant pick as FlashFromPosition.
    Matrix const turn = QuadrantMatrix();
    Vector turned;
    DamageIndicatorMath()->TransposeTransform(turned, turn, source);
    if (turned.y > 0.0f)
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg180.flash, FLASH_SECONDS);
        }
        else
        {
            AddFlash(m_PartDegMinus90.flash, FLASH_SECONDS);
        }
    }
    else
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg90.flash, FLASH_SECONDS);
        }
        else
        {
            AddFlash(m_PartDeg0.flash, FLASH_SECONDS);
        }
    }
}

namespace
{
    // DAT_006749d4; see the header for the factory's retail functions.
    CHudfactory<CHUD_DamageIndicator> g_HUDDamageIndicatorFactory("DamageIndicator");
}
