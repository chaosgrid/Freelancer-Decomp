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
    // The original's compare raises INVALID for quiet NaNs and still treats unordered as
    // unequal. Plain != compiles to a quiet compare, so keep ordered relational comparisons.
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

    // Perp's distance keeps the XYZ sum in double; Rect's inline YZX sum is rounded to
    // float.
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

    // Pipeline calls CFXPerpAppearance::DrawOrEnqueue makes: SetTextureStageTexture and
    // SetModelview.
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

    // Frame block {texture, U0, V0, U1, V1}: APP_FLAG_FLIP_TEX_U swaps U0/U1,
    // APP_FLAG_FLIP_TEX_V swaps V0/V1 (in both the quad and the triangle fill).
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

    // Every fill writes into its OWN class's draw context (g_BasicDrawContext,
    // g_RectDrawContext, g_PerpDrawContext, g_OrientedDrawContext, g_DustDrawContext,
    // g_BeamDrawContext). The beam goes through its context's vertex, triangle and quad
    // stores (StoreBeamRawVertex, StoreBeamTriangle, StoreBeamQuad in FLBeamAppearance.cpp);
    // the other classes inline the same stores against their context.

    // Quad indices as the list classes inline them: (i3, i2, i1) (i1, i2, i0), skipped when
    // IndexCount + 5 > requested; the primitive counter += 2 -- SubmitQuadIndices with the
    // order reversed.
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

        // Bool tables (GetPropBool and SetPropBool test the same hashes in the same order).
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
        // Hashes 0x03503B61 / 0xE2F60EEB / 0x0ABE0402 share the tail that reads 0 or leaves
        // Flags alone and returns GR_OK.
        const DescriptorFlagBit g_BeamFlags[] = {
            {0x08508C35u, APP_FLAG_BEAM_DISABLE_PLACE_HOLDER}, {0xE8B8CDE7, APP_FLAG_BEAM_DUPE_FIRST_PARTICLE},
            {0x1C65B7B9u, APP_FLAG_BEAM_LINE_APPEARANCE},     {0xF87B5FD5, APP_FLAG_QUAD_TEXTURE},
            {0x03503B61u, 0x0},   {0xE2F60EEB, 0x0},
            {0x0ABE0402u, 0x0},
        };

        // GetPropSingleRampRamp tables.
        const BillboardRampSlot g_BasicSingleRamps[] = {
            {0x04FC9016u, &CSet::SizeRamp},
            {0xF7C2EBA9, &CSet::PrimarySizeRamp},
            {0x05DB630Eu, &CSet::TexFrameRamp},
            {0x015A6F47u, &CSet::AxisOverrideRamp},
            {0xE0E97650, &CSet::CommonTexFrameRamp},
        };
        const BillboardRampSlot g_RectSingleRamps[] = {
            {0x04FC9016u, &CSet::SizeRamp},
            {0xFBA203B8, &CSet::PrimarySizeRamp},
            {0xE48DDAE2, &CSet::TexFrameRamp},
            {0x1266735Fu, &CSet::AxisOverrideRamp},
            {0x015A6F47u, &CSet::FrameRamp},
        };
        const BillboardRampSlot g_PerpSingleRamps[] = {
            {0x04FC9016u, &CSet::SizeRamp},
            {0xF7C2EBA9, &CSet::PrimarySizeRamp},
            {0x015A6F47u, &CSet::TexFrameRamp},
        };
        const BillboardRampSlot g_OrientedSingleRamps[] = {
            {0x04FC9016u, &CSet::SizeRamp},
            {0xFBA203B8, &CSet::PrimarySizeRamp},
            {0xF267B8E1, &CSet::TexFrameRamp},
            {0xFA03992F, &CSet::AxisOverrideRamp},
            {0x015A6F47u, &CSet::FrameRamp},
        };
        const BillboardRampSlot g_BeamSingleRamps[] = {
            {0x04FC9016u, &CSet::SizeRamp},
            {0xFBA203B8, &CSet::PrimarySizeRamp},
            {0xE48DDAE2, &CSet::CommonTexFrameRamp},
            {0x1266735Fu, &CSet::TexFrameRamp},
            {0x015A6F47u, &CSet::FrameRamp},
        };

        // GetPropAnimatedSingleRamp tables: BasicApp_CommonTexFrame in all six, handed out
        // from a field that differs by class.
        const BillboardRampSlot g_BasicAnimatedRamps[] = {{0xF52B8DD5, &CSet::FrameRamp}};
        const BillboardRampSlot g_CommonTexFrameAnimatedRamps[] = {
            {0xF52B8DD5, &CSet::CommonTexFrameRamp}};
        const BillboardRampSlot g_AxisOverrideAnimatedRamps[] = {
            {0xF52B8DD5, &CSet::AxisOverrideRamp}};

        // The class tables, walked after the base table.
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

        // The transform property hashes for which GetPropTransform hands out
        // LocalTransform: the oriented set's MeshApp_ParticleTransform, and the beam set's,
        // whose name is not known.
        const unsigned long ORIENTED_PARTICLE_TRANSFORM_HASH = 0xF0004D58;
        const unsigned long BEAM_TRANSFORM_HASH = 0x0BA0B3BB;
    } // namespace

    // GetPropTransform: basic / rect / perp / dust use the base getter alone; oriented
    // (ORIENTED_PARTICLE_TRANSFORM_HASH) and beam (BEAM_TRANSFORM_HASH) hand out
    // LocalTransform first.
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
        CountOf(g_CommonTexFrameAnimatedRamps), ORIENTED_PARTICLE_TRANSFORM_HASH,
        g_OrientedPropertyRows};
    const BillboardPropertyClass DUST_CLASS = {
        g_DustFlags, CountOf(g_DustFlags), g_PerpSingleRamps, CountOf(g_PerpSingleRamps),
        g_AxisOverrideAnimatedRamps, CountOf(g_AxisOverrideAnimatedRamps), 0,
        g_DustPropertyRows};
    const BillboardPropertyClass BEAM_CLASS = {
        g_BeamFlags, CountOf(g_BeamFlags), g_BeamSingleRamps, CountOf(g_BeamSingleRamps),
        g_AxisOverrideAnimatedRamps, CountOf(g_AxisOverrideAnimatedRamps), BEAM_TRANSFORM_HASH,
        g_BeamPropertyRows};

    // The name every texture key and the TexName getter hand out.
    const char g_TexNameUnknown[] = "???";

    // ---- CFXBillboardPropertySet ----

    CFXBillboardPropertySet::CFXBillboardPropertySet(const BillboardPropertyClass* propertyClass)
        : m_PropertyClass(propertyClass)
    {
    }

    // The first row with the hash wins; the setter tests the value's low byte. A row with
    // mask 0 reads 0 and ignores a set.
    // Retail: 0x06215930
    Genresult DACOM_API CFXBillboardPropertySet::GetPropBool(unsigned long hash, unsigned char* out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->FlagCount; ++index)
        {
            const DescriptorFlagBit& row = m_PropertyClass->Flags[index];
            if (row.Hash != hash)
                continue;
            *out = (Flags & row.Mask) != 0 ? 1 : 0;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x06215a00
    Genresult DACOM_API CFXBillboardPropertySet::SetPropBool(unsigned long hash, unsigned char value)
    {
        for (unsigned long index = 0; index < m_PropertyClass->FlagCount; ++index)
        {
            const DescriptorFlagBit& row = m_PropertyClass->Flags[index];
            if (row.Hash != hash)
                continue;
            if (value != 0)
                Flags |= row.Mask;
            else
                Flags &= ~row.Mask;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x06218b60
    Genresult DACOM_API CFXBillboardPropertySet::GetPropPair(unsigned long hash, unsigned long* out2)
    {
        if (hash != BILLBOARD_BLEND_INFO_HASH)
            return GR_ALE_CREATE_FAIL;
        out2[0] = BlendInfo[0];
        out2[1] = BlendInfo[1];
        return GR_OK;
    }

    // Retail: 0x06218b90
    Genresult DACOM_API CFXBillboardPropertySet::SetPropPair(unsigned long hash,
                                                             const unsigned long* in2)
    {
        if (hash != BILLBOARD_BLEND_INFO_HASH)
            return GR_ALE_CREATE_FAIL;
        BlendInfo[0] = in2[0];
        BlendInfo[1] = in2[1];
        return GR_OK;
    }

    // Only the CRC is kept, so TexName reads back as "???".
    // Retail: 0x06218c60
    Genresult DACOM_API CFXBillboardPropertySet::GetPropName(unsigned long hash, const char** out)
    {
        if (hash == BILLBOARD_TEX_NAME_HASH)
        {
            *out = g_TexNameUnknown;
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropName(hash, out);
    }

    // Retail: 0x06218c90
    Genresult DACOM_API CFXBillboardPropertySet::SetPropName(unsigned long hash, const char* text)
    {
        if (hash == BILLBOARD_TEX_NAME_HASH)
        {
            TextureCRC = DACOM_CRC::GetCRC32(text);
            return GR_OK;
        }
        return CFXNodePropertySet::SetPropName(hash, text);
    }

    // Retail: 0x06218bf0
    Genresult DACOM_API CFXBillboardPropertySet::GetPropColorRampRamp(unsigned long hash,
                                                                      IRampColorRamp** out)
    {
        if (hash != BILLBOARD_COLOR_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = ColorRamp;
        (*out)->AddRef();
        return GR_OK;
    }

    // Past the last case it falls back to the base getter (Appearance_LODCurve).
    // Retail: 0x06215b50
    Genresult DACOM_API CFXBillboardPropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                       INestedSingleRamp** out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->SingleRampCount; ++index)
        {
            const BillboardRampSlot& slot = m_PropertyClass->SingleRamps[index];
            if (slot.Hash != hash)
                continue;
            *out = this->*slot.Field;
            (*out)->AddRef();
            return GR_OK;
        }
        return CFXAppearancePropertySet::GetPropSingleRampRamp(hash, out);
    }

    // Retail: 0x06215900
    Genresult DACOM_API CFXBillboardPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                           INestedSingleRamp** out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->AnimatedRampCount; ++index)
        {
            const BillboardRampSlot& slot = m_PropertyClass->AnimatedRamps[index];
            if (slot.Hash != hash)
                continue;
            *out = this->*slot.Field;
            (*out)->AddRef();
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // LocalTransform first, then the base getter. Only beam and oriented have a copy of
    // their own; the address is beam's.
    // Retail: 0x0620db40
    Genresult DACOM_API CFXBillboardPropertySet::GetPropTransform(unsigned long hash,
                                                                  IAnimatedTransform** out)
    {
        if (m_PropertyClass->LocalTransformHash != 0 && hash == m_PropertyClass->LocalTransformHash)
        {
            *out = LocalTransform;
            (*out)->AddRef();
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropTransform(hash, out);
    }

    // The base table first; a non-zero result is returned, else the class table.
    // Retail: 0x06218cd0
    int DACOM_API CFXBillboardPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                          void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(m_PropertyClass->Rows, callback, context);
    }

    // ---- CFXBillboardAppearance ----

    CFXBillboardAppearance::CFXBillboardAppearance(const char* primaryIID, const char* factoryName,
                                                   const BillboardPropertyClass* propertyClass)
        : CGenericFXObjectBase(primaryIID, factoryName), m_PropertyClass(propertyClass)
    {
    }

    // The draws read the set through m_Descriptor, the creators' cache of the set pointer.
    void CFXBillboardAppearance::OnPropertySetChanged()
    {
        m_Descriptor = static_cast<CAppearanceRampDescriptor*>(m_PropertySet);
    }

    // The six billboard creators' shared body: a new set, the class's builder, then the
    // shared adoption tail (Release the old set, store and AddRef, Release the creation
    // reference).
    void CFXBillboardAppearance::AdoptBillboardSet(void (*build)(CAppearanceRampDescriptor&))
    {
        CFXBillboardPropertySet* const set = new CFXBillboardPropertySet(m_PropertyClass);
        build(*set);
        AdoptPropertySet(set);
    }

    // ---- The six billboard set builders ----
    // Each runs CFXAppearancePropertySet's constructor first (the Appearance_LODCurve
    // ramp), zeroes Flags, TextureCRC and its ramp slots, seeds BlendInfo {5, 2}
    // (CAppearanceRampDescriptor's constructor), then builds ColorRamp (a CRampColorRamp of
    // {0.8, 0.8, 0.8}) and its own list; each step first releases what its slot holds (the
    // set is new: nothing). Nested scalar ramps are one-key CRampSingleRamps unless noted.
    // The colour ramp comes first in all six.
    static void BuildDescriptorHead(CAppearanceRampDescriptor& descriptor)
    {
        const float grey[3] = {0.8f, 0.8f, 0.8f};
        MakeRampColorRamp(grey, &descriptor.ColorRamp);
    }

    // Retail: 0x06215570
    void BuildBasicDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.SizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.PrimarySizeRamp);
        MakeRampSingleRamp(0.0f, &descriptor.TexFrameRamp);
        MakeRampSingleRamp(0.0f, &descriptor.AxisOverrideRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.FrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.CommonTexFrameRamp);
        descriptor.Flags = 0;
    }

    // Also the ramp part of BuildOrientedDescriptorRamps.
    // Retail: 0x06237840
    void BuildRectDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.SizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.PrimarySizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.TexFrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.AxisOverrideRamp);
        MakeRampSingleRamp(0.0f, &descriptor.FrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.CommonTexFrameRamp);
        descriptor.Flags = 0;
    }

    // Perp's builder; the dust builder of the original builds the same set.
    // Retail: 0x062323a0
    void BuildPerpDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.SizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.PrimarySizeRamp);
        MakeRampSingleRamp(0.0f, &descriptor.TexFrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.AxisOverrideRamp);
        descriptor.Flags = 0;
    }

    // The rect list, then a fresh CFXAnimatedTransform stored with an AddRef. The original
    // keeps the construction reference (no Release), so the count ends at 2 and one is never
    // released; here it is released once after the store, as the beam builder does.
    // Retail: 0x0622b3e0
    void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildRectDescriptorRamps(descriptor);
        CFXAnimatedTransform* transform = new CFXAnimatedTransform();
        ReleaseDescriptorSlot(descriptor.LocalTransform);
        descriptor.LocalTransform = transform;
        transform->AddRef();
        transform->Release();
    }

    // Unlike the original's oriented builder, the transform is released once after the
    // store, so the descriptor holds the only reference.
    // Retail: 0x06204670
    void BuildBeamDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.SizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.PrimarySizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.CommonTexFrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.TexFrameRamp);
        MakeRampSingleRamp(0.0f, &descriptor.FrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.AxisOverrideRamp);
        CFXAnimatedTransform* transform = new CFXAnimatedTransform();
        ReleaseDescriptorSlot(descriptor.LocalTransform);
        descriptor.LocalTransform = transform;
        transform->AddRef();
        transform->Release();
        descriptor.Flags = 2;
    }

} // namespace AlchemyImpl
