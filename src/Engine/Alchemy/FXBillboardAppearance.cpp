// The billboard appearances' common part: the helpers the appearance sources share, the six
// billboard property classes with their tables, CFXBillboardPropertySet, CFXBillboardAppearance
// and the descriptor builders of the billboard sets. Declared in FXBillboardAppearance.h.
//
// Retail: alchemy.dll.

#include "FXBillboardAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Ramp.h"
#include "Port/BitCast.h"

#include <cstdint>
#include <cstring>

namespace AlchemyImpl
{
    // Retail FCOMP raises INVALID for quiet NaNs and still treats unordered as unequal.
    // Plain != lowers to quiet FUCOMPP, so preserve ordered relational comparisons.
    // Release /O2 reverses constant/field operands and x87 condition flags without this scope.
#pragma optimize("", off)
#pragma float_control(except, on, push)
    __declspec(noinline) bool IsNonzeroParticleField(const float& value)
    {
        return value <= 0.0f ? value < 0.0f : true;
    }

    // Perp/Rect frame flips convert only one side through x87; UV words may be sNaN/subnormal.
    __declspec(noinline) double LoadAppearanceScalar(const float& value)
    {
        return value;
    }

    // Perp's distance (FUN_06206ad0) keeps the XYZ sum in double; Rect's inline
    // YZX sum is rounded to float.
    __declspec(noinline) void MergePerpRectBoundsSphere(float* sphere, const float* center,
        const float& radius, PerpRectBoundsDistance distanceKind)
    {
        const double differenceZ = (double)center[2] - sphere[2];
        const double differenceY = (double)center[1] - sphere[1];
        const double differenceX = (double)center[0] - sphere[0];
        float difference[3];
        difference[0] = (float)differenceX;
        difference[1] = (float)differenceY;
        difference[2] = (float)differenceZ;
        double lengthSquared;
        float roundedLengthSquared;
        if (distanceKind == PerpRectBoundsDistance::PERP_UNROUNDED_XYZ)
        {
            const double squareX = (double)difference[0] * difference[0];
            const double squareY = (double)difference[1] * difference[1];
            const double sumXy = squareX + squareY;
            const double squareZ = (double)difference[2] * difference[2];
            lengthSquared = sumXy + squareZ;
            roundedLengthSquared = (float)lengthSquared;
        }
        else
        {
            const double squareY = (double)difference[1] * difference[1];
            const double squareZ = (double)difference[2] * difference[2];
            const double sumYz = squareY + squareZ;
            const double squareX = (double)difference[0] * difference[0];
            roundedLengthSquared = (float)(sumYz + squareX);
            lengthSquared = roundedLengthSquared;
        }
        const std::int32_t lengthBits = BitCast<std::int32_t>(roundedLengthSquared);
        const std::uint32_t guessBits = 0x5f3759df -
            (std::uint32_t)(lengthBits >> 1);
        const float guess = BitCast<float>(guessBits);
        const double guessSquared = (double)guess * guess;
        const double inverseLength = (1.5 - ((guessSquared * lengthSquared) * 0.5)) * guess;
        const double distance = inverseLength * lengthSquared;
        const float roundedDistance = (float)distance;
        // Each test below takes its branch only for an ordered result.
        if (distance + sphere[3] < radius)
        {
            std::memcpy(sphere, center, sizeof(float) * 3);
            sphere[3] = radius;
            return;
        }
        if ((double)radius + roundedDistance < sphere[3])
            return;
        const float newRadius = (float)(
            (((double)radius + sphere[3]) + roundedDistance) * 0.5);
        if (!((double)roundedDistance <= 1e-6))
        {
            const double inverseDistance = 1.0 / roundedDistance;
            difference[0] = (float)(inverseDistance * difference[0]);
            difference[1] = (float)(inverseDistance * difference[1]);
            difference[2] = (float)(inverseDistance * difference[2]);
            const float step = (float)((double)newRadius - sphere[3]);
            const double stepZ = (double)step * difference[2];
            const double stepY = (double)step * difference[1];
            const double stepX = (double)step * difference[0];
            float offset[3];
            offset[0] = (float)stepX;
            offset[1] = (float)stepY;
            offset[2] = (float)stepZ;
            sphere[0] = (float)((double)offset[0] + sphere[0]);
            sphere[1] = (float)((double)offset[1] + sphere[1]);
            sphere[2] = (float)((double)offset[2] + sphere[2]);
        }
        sphere[3] = newRadius;
    }
#pragma float_control(pop)
#pragma optimize("", on)

    // Pipeline calls CFXPerpAppearance::DrawOrEnqueue makes (FUN_06233170): SetTexture at
    // vtable+0x108 and SetTransform at vtable+0x7c.
    void CallRenderPipelineSetTexture(IRenderPipeline* pipeline, int stage, int handle)
    {
        if (pipeline == nullptr)
            return;
        pipeline->SetTextureStageTexture(
            stage, reinterpret_cast<void*>((ptrdiff_t)handle));
    }

    void CallRenderPipelineSetTransform(IRenderPipeline* pipeline, const Transform* xform)
    {
        if (pipeline == nullptr || xform == nullptr)
            return;
        pipeline->SetModelview(xform);
    }

    // Frame block {texture, U0, V0, U1, V1}: descriptor flag 0x1000 swaps U0/U1, 0x2000
    // swaps V0/V1 (in both the quad and the triangle fill).
    void FlipBasicAppearanceFrame(unsigned long flags, float* frameBlock)
    {
        if ((flags & APP_FLAG_FLIP_TEX_U) != 0)
        {
            std::uint32_t previous;
            std::memcpy(&previous, &frameBlock[3], sizeof(previous));
            frameBlock[3] = static_cast<float>(LoadAppearanceScalar(frameBlock[1]));
            std::memcpy(&frameBlock[1], &previous, sizeof(previous));
        }
        if ((flags & APP_FLAG_FLIP_TEX_V) == 0)
            return;

        std::uint32_t previous;
        std::memcpy(&previous, &frameBlock[4], sizeof(previous));
        frameBlock[4] = static_cast<float>(LoadAppearanceScalar(frameBlock[2]));
        std::memcpy(&frameBlock[2], &previous, sizeof(previous));
    }

    // Every fill writes into its OWN class's draw context (basic DAT_062579dc, rect
    // DAT_06257b40, perp DAT_06257aec, oriented DAT_06257a74, dust DAT_0625797c, beam
    // DAT_0625792c). The beam calls FUN_06208aa0 (AlDrawContext::SubmitVertex; StoreBeamRawVertex
    // here) / FUN_06208b00 / FUN_06208b50 (StoreBeamTriangle / StoreBeamQuad in
    // FLBeamAppearance.cpp) with ECX = its context;
    // the other classes inline the same stores against their context's globals.

    // Quad indices as the list classes inline them: (I3,I2,I1) (I1,I2,I0), skipped when
    // IndexCount + 5 > requested; the primitive counter (+0xc) += 2 -- FUN_06208b50 with
    // the order reversed.
    void StoreQuadIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                          unsigned short i2, unsigned short i3)
    {
        context.SubmitQuadIndices(i3, i2, i1, i0);
    }

    // ---- The property sets' tables ----
    // Types and helpers local to this file.
    namespace
    {
        typedef CAppearanceRampDescriptor CSet;

        // Bool tables (+0x04 / +0x08, the getter and the setter test the same hashes in the
        // same order): basic FUN_06215930 / FUN_06215a00, rect FUN_06237c00 / FUN_06237cd0,
        // perp FUN_06235320 / FUN_06232730, oriented FUN_0622e680 / FUN_0622b8a0, dust
        // FUN_06211e10 / FUN_06211e70, beam FUN_06204af0 / FUN_06204ba0.
        const DescriptorFlagBit g_BasicFlags[] = {
            {0xF863872E, APP_FLAG_TRI_TEXTURE},         {0xF87B5FD5, APP_FLAG_QUAD_TEXTURE},
            {0xE91467F1, APP_FLAG_MOTION_BLUR},         {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},           {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit g_RectFlags[] = {
            {0xFB7958C1, APP_FLAG_CENTER_ON_POS},        {0xE91467F1, APP_FLAG_MOTION_BLUR},
            {0xF9FEBF0D, APP_FLAG_VIEWING_ANGLE_FADE},   {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},           {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit g_PerpFlags[] = {
            {0xF9FEBF0D, APP_FLAG_VIEWING_ANGLE_FADE},
            {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},
            {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit g_OrientedFlags[] = {
            {0xF9FEBF0D, APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE},
            {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},
            {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit g_DustFlags[] = {
            {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},
            {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        // 0x03503B61 / 0xE2F60EEB / 0x0ABE0402 share the tail that reads 0 or leaves Flags
        // alone and returns 0.
        const DescriptorFlagBit g_BeamFlags[] = {
            {0x08508C35u, APP_FLAG_BEAM_DISABLE_PLACE_HOLDER}, {0xE8B8CDE7, APP_FLAG_BEAM_DUPE_FIRST_PARTICLE},
            {0x1C65B7B9u, APP_FLAG_BEAM_LINE_APPEARANCE},     {0xF87B5FD5, APP_FLAG_QUAD_TEXTURE},
            {0x03503B61u, 0x0},   {0xE2F60EEB, 0x0},
            {0x0ABE0402u, 0x0},
        };

        // Kind 0x200 getters (+0x3c; outer offsets of the fields in the comments): basic
        // FUN_06215b50, rect FUN_06237e20, perp FUN_062354d0, oriented FUN_0622b990, dust
        // FUN_06212010, beam FUN_06204cb0.
        const BillboardRampSlot g_BasicSingleRamps[] = {
            {0x04FC9016u, &CSet::m_SizeRamp},           // +0x70
            {0xF7C2EBA9, &CSet::m_PrimarySizeRamp},    // +0x78
            {0x05DB630Eu, &CSet::m_TexFrameRamp},       // +0x7c
            {0x015A6F47u, &CSet::m_AxisOverrideRamp},   // +0x80
            {0xE0E97650, &CSet::m_CommonTexFrameRamp}, // +0x88
        };
        const BillboardRampSlot g_RectSingleRamps[] = {
            {0x04FC9016u, &CSet::m_SizeRamp},         // +0x70
            {0xFBA203B8, &CSet::m_PrimarySizeRamp},  // +0x78
            {0xE48DDAE2, &CSet::m_TexFrameRamp},     // +0x7c
            {0x1266735Fu, &CSet::m_AxisOverrideRamp}, // +0x80
            {0x015A6F47u, &CSet::m_FrameRamp},        // +0x84
        };
        const BillboardRampSlot g_PerpSingleRamps[] = {
            {0x04FC9016u, &CSet::m_SizeRamp},        // +0x70
            {0xF7C2EBA9, &CSet::m_PrimarySizeRamp}, // +0x78
            {0x015A6F47u, &CSet::m_TexFrameRamp},    // +0x7c
        };
        const BillboardRampSlot g_OrientedSingleRamps[] = {
            {0x04FC9016u, &CSet::m_SizeRamp},         // +0x70
            {0xFBA203B8, &CSet::m_PrimarySizeRamp},  // +0x78
            {0xF267B8E1, &CSet::m_TexFrameRamp},     // +0x7c
            {0xFA03992F, &CSet::m_AxisOverrideRamp}, // +0x80
            {0x015A6F47u, &CSet::m_FrameRamp},        // +0x84
        };
        const BillboardRampSlot g_BeamSingleRamps[] = {
            {0x04FC9016u, &CSet::m_SizeRamp},           // +0x70
            {0xFBA203B8, &CSet::m_PrimarySizeRamp},    // +0x78
            {0xE48DDAE2, &CSet::m_CommonTexFrameRamp}, // +0x88
            {0x1266735Fu, &CSet::m_TexFrameRamp},       // +0x7c
            {0x015A6F47u, &CSet::m_FrameRamp},          // +0x84
        };

        // Kind 0x202 getters (+0x40), BasicApp_CommonTexFrame 0xF52B8DD5 in all six: basic
        // FUN_06215900 (+0x84), rect / oriented (+0x88), perp / dust / beam (+0x80).
        const BillboardRampSlot g_BasicAnimatedRamps[] = {{0xF52B8DD5, &CSet::m_FrameRamp}};
        const BillboardRampSlot g_CommonTexFrameAnimatedRamps[] = {
            {0xF52B8DD5, &CSet::m_CommonTexFrameRamp}};
        const BillboardRampSlot g_AxisOverrideAnimatedRamps[] = {
            {0xF52B8DD5, &CSet::m_AxisOverrideRamp}};

        // The class tables (+0x54, after the base table): basic 0x06255b70, rect
        // 0x06256aa0, perp 0x06256890, oriented 0x062565b8, dust 0x06255918, beam
        // 0x062555c0.
        const NodePropertyRow g_BasicPropertyRows[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_TriTexture", 0xF863872E, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_QuadTexture", 0xF87B5FD5, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_MotionBlur", 0xE91467F1, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", 0xF7C2EBA9, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_HToVAspect", 0xE0E97650, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_Rotate", 0x05DB630EU, FX_PROP_SINGLE_RAMP_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow g_RectPropertyRows[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_MotionBlur", 0xE91467F1, FX_PROP_BOOL, 0.0f, 0.0f},
            {"RectApp_CenterOnPos", 0xFB7958C1, FX_PROP_BOOL, 0.0f, 0.0f},
            {"RectApp_ViewingAngleFade", 0xF9FEBF0D, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", 0xFBA203B8, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"RectApp_Length", 0xE48DDAE2, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"RectApp_Width", 0x1266735FU, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow g_PerpPropertyRows[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"RectApp_ViewingAngleFade", 0xF9FEBF0D, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", 0xF7C2EBA9, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow g_OrientedPropertyRows[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"RectApp_ViewingAngleFade", 0xF9FEBF0D, FX_PROP_BOOL, 0.0f, 0.0f},
            {"MeshApp_ParticleTransform", 0xF0004D58, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", 0xFBA203B8, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"OrientedApp_Height", 0xF267B8E1, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"OrientedApp_Width", 0xFA03992F, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow g_DustPropertyRows[] = {
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", 0xF7C2EBA9, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow g_BeamPropertyRows[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", 0xFBA203B8, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1000.0f},
            {"RectApp_Width", 0x1266735FU, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1001.0f},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_QuadTexture", 0xF87B5FD5, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_DisablePlaceHolder", 0x08508C35U, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_DupeFirstParticle", 0xE8B8CDE7, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_LineAppearance", 0x1C65B7B9U, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };

        template <typename T, unsigned long n>
        constexpr unsigned long CountOf(const T (&)[n])
        {
            return n;
        }

        // The billboard sets' shared hashes.
        const unsigned long BILLBOARD_TEX_NAME_HASH = 0x1BA23359;
        const unsigned long BILLBOARD_BLEND_INFO_HASH = 0x1506EB6C;
        const unsigned long BILLBOARD_COLOR_HASH = 0x048767E8;
    } // namespace

    // +0x50: basic / rect / perp / dust are FUN_0623fb50 itself; oriented FUN_0622e640
    // (0xF0004D58) and beam FUN_0620db40 (0x0BA0B3BB) hand out m_LocalTransform first.
    const BillboardPropertyClass BASIC_CLASS = {
        g_BasicFlags, CountOf(g_BasicFlags), g_BasicSingleRamps, CountOf(g_BasicSingleRamps),
        g_BasicAnimatedRamps, CountOf(g_BasicAnimatedRamps), 0, g_BasicPropertyRows};
    const BillboardPropertyClass RECT_CLASS = {
        g_RectFlags, CountOf(g_RectFlags), g_RectSingleRamps, CountOf(g_RectSingleRamps),
        g_CommonTexFrameAnimatedRamps, CountOf(g_CommonTexFrameAnimatedRamps), 0,
        g_RectPropertyRows};
    const BillboardPropertyClass PERP_CLASS = {
        g_PerpFlags, CountOf(g_PerpFlags), g_PerpSingleRamps, CountOf(g_PerpSingleRamps),
        g_AxisOverrideAnimatedRamps, CountOf(g_AxisOverrideAnimatedRamps), 0,
        g_PerpPropertyRows};
    const BillboardPropertyClass ORIENTED_CLASS = {
        g_OrientedFlags, CountOf(g_OrientedFlags), g_OrientedSingleRamps,
        CountOf(g_OrientedSingleRamps), g_CommonTexFrameAnimatedRamps,
        CountOf(g_CommonTexFrameAnimatedRamps), 0xF0004D58, g_OrientedPropertyRows};
    const BillboardPropertyClass DUST_CLASS = {
        g_DustFlags, CountOf(g_DustFlags), g_PerpSingleRamps, CountOf(g_PerpSingleRamps),
        g_AxisOverrideAnimatedRamps, CountOf(g_AxisOverrideAnimatedRamps), 0,
        g_DustPropertyRows};
    const BillboardPropertyClass BEAM_CLASS = {
        g_BeamFlags, CountOf(g_BeamFlags), g_BeamSingleRamps, CountOf(g_BeamSingleRamps),
        g_AxisOverrideAnimatedRamps, CountOf(g_AxisOverrideAnimatedRamps), 0x0BA0B3BBu,
        g_BeamPropertyRows};

    // DAT_06255804: the name every texture key and the TexName getter hand out.
    const char g_TexNameUnknown[] = "???";

    // ---- CFXBillboardPropertySet ----

    CFXBillboardPropertySet::CFXBillboardPropertySet(const BillboardPropertyClass* propertyClass)
        : m_PropertyClass(propertyClass)
    {
    }

    // Bool get / set (basic FUN_06215930 / FUN_06215a00, beam FUN_06204af0 / FUN_06204ba0,
    // dust 06211e10 / 06211e70, oriented 0622e680 / 0622b8a0, perp 06235320 / 06232730,
    // rect 06237c00 / 06237cd0): the first row with the hash wins; the setter tests the
    // value's low byte. A row with mask 0 reads 0 and ignores a set.
    Genresult DACOM_API CFXBillboardPropertySet::GetPropBool(unsigned long hash, unsigned char* out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->flagCount; ++index)
        {
            const DescriptorFlagBit& row = m_PropertyClass->flags[index];
            if (row.hash != hash)
                continue;
            *out = (m_Flags & row.mask) != 0 ? 1 : 0;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    Genresult DACOM_API CFXBillboardPropertySet::SetPropBool(unsigned long hash, unsigned char value)
    {
        for (unsigned long index = 0; index < m_PropertyClass->flagCount; ++index)
        {
            const DescriptorFlagBit& row = m_PropertyClass->flags[index];
            if (row.hash != hash)
                continue;
            if (value != 0)
                m_Flags |= row.mask;
            else
                m_Flags &= ~row.mask;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // Basic FUN_06218b60 / FUN_06218b90 (beam 0620dc00 / 0620dc30, dust 06211f50 /
    // 06211f80, oriented 0622e770 / 0622e7a0, perp 06235410 / 06235440, rect 0623a9d0 /
    // 0623aa00).
    Genresult DACOM_API CFXBillboardPropertySet::GetPropPair(unsigned long hash, unsigned long* out2)
    {
        if (hash != BILLBOARD_BLEND_INFO_HASH)
            return GR_ALE_CREATE_FAIL;
        out2[0] = m_BlendInfo[0];
        out2[1] = m_BlendInfo[1];
        return GR_OK;
    }

    Genresult DACOM_API CFXBillboardPropertySet::SetPropPair(unsigned long hash,
                                                             const unsigned long* in2)
    {
        if (hash != BILLBOARD_BLEND_INFO_HASH)
            return GR_ALE_CREATE_FAIL;
        m_BlendInfo[0] = in2[0];
        m_BlendInfo[1] = in2[1];
        return GR_OK;
    }

    // Basic FUN_06218c60 (beam 0620dd00, dust 062120c0, oriented 0622e870, perp 06235580,
    // rect 0623aad0): only the CRC is kept, so TexName reads back as "???".
    Genresult DACOM_API CFXBillboardPropertySet::GetPropName(unsigned long hash, const char** out)
    {
        if (hash == BILLBOARD_TEX_NAME_HASH)
        {
            *out = g_TexNameUnknown;
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropName(hash, out);
    }

    // Basic FUN_06218c90 and its five twins.
    Genresult DACOM_API CFXBillboardPropertySet::SetPropName(unsigned long hash, const char* text)
    {
        if (hash == BILLBOARD_TEX_NAME_HASH)
        {
            m_TextureCRC = DACOM_CRC::GetCRC32(text);
            return GR_OK;
        }
        return CFXNodePropertySet::SetPropName(hash, text);
    }

    // Basic FUN_06218bf0 (beam 0620dc90, dust 06211fe0, oriented 0622e800, perp 062354a0,
    // rect 0623aa60).
    Genresult DACOM_API CFXBillboardPropertySet::GetPropColorRampRamp(unsigned long hash,
                                                                      IRampColorRamp** out)
    {
        if (hash != BILLBOARD_COLOR_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_ColorRamp;
        (*out)->AddRef();
        return GR_OK;
    }

    // The class's 0x200 getter; past the last case it jumps to FUN_06244330.
    Genresult DACOM_API CFXBillboardPropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                       INestedSingleRamp** out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->singleRampCount; ++index)
        {
            const BillboardRampSlot& slot = m_PropertyClass->singleRamps[index];
            if (slot.hash != hash)
                continue;
            *out = this->*slot.field;
            (*out)->AddRef();
            return GR_OK;
        }
        return CFXAppearancePropertySet::GetPropSingleRampRamp(hash, out);
    }

    // The class's 0x202 getter (basic FUN_06215900).
    Genresult DACOM_API CFXBillboardPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                           INestedSingleRamp** out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->animatedRampCount; ++index)
        {
            const BillboardRampSlot& slot = m_PropertyClass->animatedRamps[index];
            if (slot.hash != hash)
                continue;
            *out = this->*slot.field;
            (*out)->AddRef();
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // Beam FUN_0620db40 (oriented FUN_0622e640): m_LocalTransform (inner +0x88) first, then
    // FUN_0623fb50.
    Genresult DACOM_API CFXBillboardPropertySet::GetPropTransform(unsigned long hash,
                                                                  IAnimatedTransform** out)
    {
        if (m_PropertyClass->localTransformHash != 0 && hash == m_PropertyClass->localTransformHash)
        {
            *out = m_LocalTransform;
            (*out)->AddRef();
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropTransform(hash, out);
    }

    // Basic FUN_062158d0 / FUN_06218cd0 (beam FUN_0620dd70, dust FUN_06212130, oriented
    // FUN_0622e8e0, perp FUN_062355f0, rect FUN_0623ab40): FUN_06244320 (the base table);
    // a non-zero result is returned, else the class table (FUN_0623f920).
    int DACOM_API CFXBillboardPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                          void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(m_PropertyClass->rows, callback, context);
    }

    // ---- CFXBillboardAppearance ----

    CFXBillboardAppearance::CFXBillboardAppearance(const char* primaryIID, const char* factoryName,
                                                   const BillboardPropertyClass* propertyClass)
        : CGenericFXObjectBase(primaryIID, factoryName), m_PropertyClass(propertyClass)
    {
    }

    // Retail's draws read the set through node+0xf0 (dust +0xe8), the creators' cache of
    // the set pointer.
    void CFXBillboardAppearance::OnPropertySetChanged()
    {
        m_Descriptor = static_cast<CAppearanceRampDescriptor*>(m_PropertySet);
    }

    // The six billboard creators (basic FUN_06215e80, rect FUN_06238150, perp FUN_06232b00,
    // oriented FUN_0622bcc0, dust FUN_0620f6b0, beam FUN_06205000): operator_new, the
    // class's builder, the outer vtable and count 1, then the shared adoption tail (Release
    // the old +0x7c, store and AddRef, Release the creation reference; basic caches the set
    // at +0xf0 and its inner at +0xa8 and +0x80).
    void CFXBillboardAppearance::AdoptBillboardSet(void (*build)(CAppearanceRampDescriptor&))
    {
        CFXBillboardPropertySet* const set = new CFXBillboardPropertySet(m_PropertyClass);
        build(*set);
        AdoptPropertySet(set);
    }

    // ---- The six billboard set builders ----
    // Each runs FUN_06243ff0 first (CFXAppearancePropertySet's constructor: the
    // Appearance_LODCurve ramp at +0x58), zeroes Flags, m_TextureCRC and its ramp slots,
    // seeds m_BlendInfo {5, 2} (CAppearanceRampDescriptor's constructor), then builds the
    // m_ColorRamp (FxRampColorRamp{FUN_06209240({0.8, 0.8, 0.8})}) and its own list; each
    // step first releases what its slot holds (the set is new: nothing). Nested scalar
    // ramps are one-key FxRampSingleRamps unless noted. The colour ramp comes first in all
    // six.
    static void BuildDescriptorHead(CAppearanceRampDescriptor& descriptor)
    {
        const float grey[3] = {0.8f, 0.8f, 0.8f};
        MakeRampColorRamp(grey, &descriptor.m_ColorRamp);
    }

    // FUN_06215570.
    void BuildBasicDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.m_SizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_PrimarySizeRamp);
        MakeRampSingleRamp(0.0f, &descriptor.m_TexFrameRamp);
        MakeRampSingleRamp(0.0f, &descriptor.m_AxisOverrideRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.m_FrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_CommonTexFrameRamp);
        descriptor.m_Flags = 0;
    }

    // FUN_06237840, and the ramp part of FUN_0622b3e0.
    void BuildRectDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.m_SizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_PrimarySizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_TexFrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_AxisOverrideRamp);
        MakeRampSingleRamp(0.0f, &descriptor.m_FrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.m_CommonTexFrameRamp);
        descriptor.m_Flags = 0;
    }

    // FUN_062323a0 (perp) and FUN_0620ef80 (dust), which build the same set.
    void BuildPerpDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.m_SizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_PrimarySizeRamp);
        MakeRampSingleRamp(0.0f, &descriptor.m_TexFrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.m_AxisOverrideRamp);
        descriptor.m_Flags = 0;
    }

    // FUN_0622b3e0: the rect list, then a fresh FxAnimatedTransform stored through
    // FUN_062084f0 (AddRef). Retail keeps the construction reference (0622b75f, no Release), so
    // the count ends at 2 and one is never released; the port releases it once after the store,
    // as the beam builder does (FUN_06204670, 06204a40).
    void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildRectDescriptorRamps(descriptor);
        CFXAnimatedTransform* transform = new CFXAnimatedTransform();
        ReleaseDescriptorSlot(descriptor.m_LocalTransform);
        descriptor.m_LocalTransform = transform;
        transform->AddRef();
        transform->Release();
    }

    // FUN_06204670. Unlike oriented, the transform (FUN_06208620) is released once after
    // the store, so the descriptor holds the only reference.
    void BuildBeamDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.m_SizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_PrimarySizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_CommonTexFrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.m_TexFrameRamp);
        MakeRampSingleRamp(0.0f, &descriptor.m_FrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.m_AxisOverrideRamp);
        CFXAnimatedTransform* transform = new CFXAnimatedTransform();
        ReleaseDescriptorSlot(descriptor.m_LocalTransform);
        descriptor.m_LocalTransform = transform;
        transform->AddRef();
        transform->Release();
        descriptor.m_Flags = 2;
    }

} // namespace AlchemyImpl
