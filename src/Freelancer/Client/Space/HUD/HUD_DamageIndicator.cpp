// The damage indicator element: four edge sprites that flash on the side of the screen a hit
// came from.
//
// The class is declared in HUD_DamageIndicator.h.
//
// Retail: freelancer.exe, Client\Space\HUD_DamageIndicator.cpp.

#include "HUD_DamageIndicator.h"

#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Interface/Win3D.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The live indicator.
    CHUD_DamageIndicator* g_HUDDamageIndicator = nullptr;

    // This file's 3DMathEngine, acquired on first use.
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
        "E:\\FL\\Scratch\\Source\\Client\\Space\\HUD_DamageIndicator.cpp";
    char const g_DamageBottomMesh[] = "interface\\hud\\HUD_damagebottom.3db";

    float const FLASH_SECONDS = 0.7f;   // the hit amount and Draw()'s divisor
    float const FLASH_AHEAD = 0.35f;    // FlashTowards()' straight-ahead bonus
    float const FLASH_MAX = 1.0f;
    float const ALPHA_MAX = 0.8f;
    double const QUADRANT_TURN = 0.39269909262657166; // pi/8
    double const INV255 = 0.00392156862745098;
    double const BYTE_SCALE = 255.0;

    // Clamp to 0..255.
    // Retail: 0x004104c0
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

    // The fade step of Update() / UpdateInactive(): above zero it loses the frame time,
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

    // The tint and draw tail shared by all four arrows: the byte quad into the holder, then the
    // instance drawn with the Win3D camera.
    void DrawPart(HUDDamageIndicatorPart& part, unsigned char const* colour)
    {
        part.Holder.SetColor(colour);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), part.Holder.EngineInstance, 1.0f, 0, nullptr,
                               nullptr);
    }

    // The colour the first two arrows build: from g_NNPaletteRed's bytes 0, 2, 1 and the alpha.
    // Bytes 1 and 2 are rounded to float before the x255; byte 0's /255*255 round trip stays in
    // double (it lands one below for 24 byte values).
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

    // Each float x255, truncated, clamped to 0..255, into bytes 0..3.
    // Retail: 0x004d6a40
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

    // The colour the last two arrows build through ColourFromFloats(): the same bytes 0, 2, 1,
    // each rounded to a float first.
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
} // namespace

CHUD_DamageIndicator* GetHUDDamageIndicator()
{
    return g_HUDDamageIndicator;
}

// ============================================================================================
// HUDDamageIndicatorPart
// ============================================================================================

// Retail: 0x004d72a0
HUDDamageIndicatorPart::HUDDamageIndicatorPart(char const* path, float degrees)
    : Flash(0.0f)
{
    Holder.Construct();
    Holder.SetUserFloat(3, 1.0f);
    Holder.SetUserFloat(2, 1.0f);
    Holder.SetUserFloat(1, 1.0f);
    Holder.SetUserFloat(0, 1.0f);
    Holder.SetUserFloat(4, 1.0f);
    Holder.SetAnimOrArchIndex(-1);
    Holder.LoadFromPath(path, 0, true);
    if (!Holder.HasInstance())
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
    // The instance is used as it is, -1 included, as in the original.
    DALib::g_Engine->SetInstanceMatrix(Holder.EngineInstance, &xform);
    DALib::g_Engine->UpdateInstance(Holder.EngineInstance, 0, nullptr);
}

// Retail: 0x004d7400
HUDDamageIndicatorPart::~HUDDamageIndicatorPart()
{
    // Release with an instance bound; the holder's own destructor then runs the same release
    // again and finds nothing.
    if (Holder.HasInstance())
    {
        Holder.ReleaseWithAnim();
    }
}

// ============================================================================================
// CHUD_DamageIndicator
// ============================================================================================

// Retail: 0x004d62d0
CHUD_DamageIndicator::CHUD_DamageIndicator(INIReader& /*Reader*/)
    : m_PartDeg180(g_DamageBottomMesh, 180.0f)
    , m_PartDeg0(g_DamageBottomMesh, 0.0f)
    , m_PartDegMinus90(g_DamageBottomMesh, -90.0f)
    , m_PartDeg90(g_DamageBottomMesh, 90.0f)
{
    // Create()'s body is repeated here (CWin3D::Create() called directly). Flags are not
    // touched.
    g_HUDDamageIndicator = this;
    CHUDItem::m_Name = "DamageIndicator";
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    CWin3D::Create(nullptr, nullptr);
    CWin3D::SetName("HUD_DamageIndicator");
    ClassName = "HUD_DamageIndicator";
}

// Retail: 0x004d64c0
CHUD_DamageIndicator::~CHUD_DamageIndicator()
{
    // Then the member and base destructors.
    g_HUDDamageIndicator = nullptr;
}

// Retail: 0x004f3d70
bool CHUD_DamageIndicator::Create(CWin3D* newParent, void* data)
{
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004d6af0
void CHUD_DamageIndicator::Update()
{
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
        Flags |= WIN3D_ACTIVE;
    }
    else
    {
        SetHiddenWithChildren(true);
    }
    double const frameTime = GetClientFrameTimeCapped();
    FadeFlash(m_PartDeg0.Flash, frameTime);
    FadeFlash(m_PartDeg180.Flash, frameTime);
    FadeFlash(m_PartDegMinus90.Flash, frameTime);
    FadeFlash(m_PartDeg90.Flash, frameTime);
    CWin3D::Update();
}

// Retail: 0x004d6be0
void CHUD_DamageIndicator::UpdateInactive()
{
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    double const frameTime = GetClientFrameTimeCapped();
    FadeFlash(m_PartDeg0.Flash, frameTime);
    FadeFlash(m_PartDeg180.Flash, frameTime);
    FadeFlash(m_PartDegMinus90.Flash, frameTime);
    FadeFlash(m_PartDeg90.Flash, frameTime);
    CWin3D::UpdateInactive();
}

// Retail: 0x004d65f0
void CHUD_DamageIndicator::Draw()
{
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
    if (FlashAlpha(m_PartDeg0.Flash, &alpha))
    {
        InlineColour(alpha, colour);
        DrawPart(m_PartDeg0, colour);
    }
    if (FlashAlpha(m_PartDeg180.Flash, &alpha))
    {
        InlineColour(alpha, colour);
        DrawPart(m_PartDeg180, colour);
    }
    if (FlashAlpha(m_PartDegMinus90.Flash, &alpha))
    {
        CalledColour(alpha, colour);
        DrawPart(m_PartDegMinus90, colour);
    }
    if (!FlashAlpha(m_PartDeg90.Flash, &alpha))
        return;

    // The quad is zeroed before CalledColour() fills it.
    memset(colour, 0, sizeof(colour));
    CalledColour(alpha, colour);
    DrawPart(m_PartDeg90, colour);
}

// Retail: 0x004d6d40
void CHUD_DamageIndicator::FlashFromPosition(Vector const* worldPos)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    // The ship's whole transform, which the math engine reads.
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
            AddFlash(m_PartDeg180.Flash, FLASH_SECONDS);
        }
        else
        {
            AddFlash(m_PartDegMinus90.Flash, FLASH_SECONDS);
        }
    }
    else
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg90.Flash, FLASH_SECONDS);
        }
        else
        {
            AddFlash(m_PartDeg0.Flash, FLASH_SECONDS);
        }
    }
}

// Retail: 0x004d6cd0
void CHUD_DamageIndicator::FlashAlongRay(Vector const* origin, Vector const* direction)
{
    // Each direction component x -1000.0f, plus origin's. The z product is rounded to a float
    // local before its add; x and y stay unrounded.
    float const k = -1000.0f;
    float const zScaled = (float)((double)direction->z * k);
    Vector point;
    point.x = (float)((double)direction->x * k + origin->x);
    point.y = (float)((double)direction->y * k + origin->y);
    point.z = (float)((double)zScaled + origin->z);
    FlashTowards(&point);
}

// Retail: 0x004d6f00
void CHUD_DamageIndicator::FlashTowardsPoint(Vector const* point, float /*Unused*/)
{
    FlashTowards(point);
}

// Retail: 0x004d6f10
void CHUD_DamageIndicator::FlashTowards(Vector const* point)
{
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
        AddFlash(m_PartDeg180.Flash, FLASH_AHEAD);
        AddFlash(m_PartDeg0.Flash, FLASH_AHEAD);
        AddFlash(m_PartDegMinus90.Flash, FLASH_AHEAD);
        AddFlash(m_PartDeg90.Flash, FLASH_AHEAD);
    }

    // The same quadrant pick as FlashFromPosition().
    Matrix const turn = QuadrantMatrix();
    Vector turned;
    DamageIndicatorMath()->TransposeTransform(turned, turn, source);
    if (turned.y > 0.0f)
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg180.Flash, FLASH_SECONDS);
        }
        else
        {
            AddFlash(m_PartDegMinus90.Flash, FLASH_SECONDS);
        }
    }
    else
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg90.Flash, FLASH_SECONDS);
        }
        else
        {
            AddFlash(m_PartDeg0.Flash, FLASH_SECONDS);
        }
    }
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_DamageIndicator> g_HUDDamageIndicatorFactory("DamageIndicator");
} // namespace
