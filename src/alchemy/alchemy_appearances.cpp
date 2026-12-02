// The eight appearance leaves: their property sets (set creators, builders and slot tables)
// and the per-leaf update, spawn, bounds and draw slots. Declared in alchemy_appearances.h.
//
// Retail: alchemy.dll.

#include "alchemy_appearances.h"

#include "alchemy_common.h"
#include "alchemy_math.h"
#include "alchemy_ramp.h"
#include "bit_cast.h"
#include "common_misc.h"
#include "render/shading.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    namespace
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

        __declspec(noinline) bool IsNonunitParticleField(const float& value)
        {
            return value <= 1.0f ? value < 1.0f : true;
        }

        // Basic's unrounded scale uses signalling FCOMP before the zero-only return.
        __declspec(noinline) bool IsZeroBasicScale(const double& value)
        {
            return value <= 0.0 ? value >= 0.0 : false;
        }

        // Perp/Rect frame flips convert only one side through x87; UV words may be sNaN/subnormal.
        __declspec(noinline) double LoadAppearanceScalar(const float& value)
        {
            return value;
        }

        // Preserve the cleared deathEffect at the reciprocal's FP exception point.
        __declspec(noinline) void InitializeParticleReciprocal(ParticleAppRecord& record)
        {
            record.deathEffect = nullptr;
            record.base.invDuration = 1.0f / record.base.duration;
        }

        __declspec(noinline) bool IsMeshParticleExpired(const PooledParticle& particle)
        {
            return particle.age > particle.duration;
        }

        // FUN_06206c40 rounds all three velocity products before position additions.
        __declspec(noinline) void MeshParticleStep(const PooledParticle& particle, float dt, float* out)
        {
            const double z = (double)dt * particle.vel.z;
            const double y = (double)dt * particle.vel.y;
            const double x = (double)dt * particle.vel.x;
            out[0] = (float)x;
            out[1] = (float)y;
            out[2] = (float)z;
        }

        // FUN_06225000 merges zero-radius mesh points; retain each x87 float store.
        __declspec(noinline) void MergeMeshBoundsPoint(float* sphere, const float* center)
        {
            const double differenceZ = (double)center[2] - sphere[2];
            const double differenceY = (double)center[1] - sphere[1];
            const double differenceX = (double)center[0] - sphere[0];
            float difference[3];
            difference[0] = (float)differenceX;
            difference[1] = (float)differenceY;
            difference[2] = (float)differenceZ;
            const double squareY = (double)difference[1] * difference[1];
            const double squareZ = (double)difference[2] * difference[2];
            const double sumYz = squareY + squareZ;
            const double squareX = (double)difference[0] * difference[0];
            const float lengthSquared = (float)(sumYz + squareX);
            const std::int32_t lengthBits = BitCast<std::int32_t>(lengthSquared);
            const std::uint32_t guessBits = 0x5f3759df -
                (std::uint32_t)(lengthBits >> 1);
            const float guess = BitCast<float>(guessBits);
            const double guessSquared = (double)guess * guess;
            const double inverseLength = (1.5 - ((guessSquared * lengthSquared) * 0.5)) * guess;
            const double distance = inverseLength * lengthSquared;
            const float roundedDistance = (float)distance;
            // Each test below takes its branch only for an ordered result.
            if (distance + sphere[3] < 0.0)
            {
                std::memcpy(sphere, center, sizeof(float) * 3);
                sphere[3] = 0.0f;
                return;
            }
            if ((double)roundedDistance + 0.0 < sphere[3])
                return;
            const float newRadius = (float)(
                ((0.0 + (double)sphere[3]) + roundedDistance) * 0.5);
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
        enum class PerpRectBoundsDistance
        {
            PERP_UNROUNDED_XYZ,
            RECT_ROUNDED_YZX
        };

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

        // Perp's spawn tail (FUN_06235db0): the squared
        // distance of the spawn velocity from +X, and its Y and Z squares, are each
        // compared against DAT_0624eb68, whose bytes BE 37 86 35 are 0x358637BE,
        // about 1.0e-6.
        float PerpAxisParallelEpsilon()
        {
            return BitCast<float>(0x358637BEu);
        }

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

        // {Pipeline, State, Saved} render-state saver of FUN_06206850 (stack +0x8/+0xc/+0x10):
        // the constructor is inlined there; the destructor is FUN_06208a20, reached both from
        // the normal exit and from the EH unwind.
        struct ScopedRenderState
        {
            IRenderPipeline* pipeline;
            int state;
            int saved;

            ScopedRenderState(IRenderPipeline* inPipeline, int inState)
                : pipeline(inPipeline), state(inState), saved(0)
            {
                CallGetRenderState(pipeline, state, &saved);
            }

            ~ScopedRenderState()
            {
                CallSetRenderState(pipeline, state, saved);
            }

            ScopedRenderState(const ScopedRenderState&) = delete;
            ScopedRenderState& operator=(const ScopedRenderState&) = delete;
        };

        // ---- CFXBasicAppearance fill helpers (FUN_06216550 / FUN_06216f20) ----

        // 0x3d088880 (DAT_0624cdd8, ~1/30): the streak's backward shift per unit of
        // camera-space speed along the screen axis.
        float StreakShiftScale()
        {
            return BitCast<float>(0x3d088880u);
        }

        // 0x3f5db3d7 (DAT_0624cddc) = sqrt(3)/2: the triangle's lower corners.
        float TriangleCornerScale()
        {
            return BitCast<float>(0x3f5db3d7u);
        }

        // Math engine vt+0x28 TransformXform, the call both fills make for a point through the
        // lazily cached engine DAT_06257a28.
        void CameraSpacePoint(const Transform* viewWorld, const float* point, float* out)
        {
            Acquire3DMath()->TransformXform(*reinterpret_cast<Vector*>(out),
                                            *viewWorld,
                                            *reinterpret_cast<const Vector*>(point));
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

        // FUN_06216f20's per-corner UV table: flag 1 selects
        // DAT_06255cc4.. (U 0,0,1  V 1,0,1), otherwise DAT_06255cdc.. (U 0.5,0,1  V 0,1,1).
        void LoadTriangleUVTable(unsigned long flags, float* triU, float* triV)
        {
            if ((flags & 1) != 0)
            {
                triU[0] = 0.0f;
                triU[1] = 0.0f;
                triU[2] = 1.0f;
                triV[0] = 1.0f;
                triV[1] = 0.0f;
                triV[2] = 1.0f;
            }
            else
            {
                triU[0] = 0.5f;
                triU[1] = 0.0f;
                triU[2] = 1.0f;
                triV[0] = 0.0f;
                triV[1] = 1.0f;
                triV[2] = 1.0f;
            }
        }

        // Table into the frame rect.
        void MapTriangleUVTable(const float* frameBlock, float* triU, float* triV,
                                bool initial, bool map = true)
        {
            const volatile double spanU = (double)frameBlock[3] - frameBlock[1];
            const double spanVUnrounded = (double)frameBlock[4] - frameBlock[2];
            // The initial pass stores the V span as float; the per-frame pass keeps it wide.
            const volatile float initialSpanV = initial ? (float)spanVUnrounded : 0.0f;
            const double spanV = initial ?
                (double)initialSpanV : spanVUnrounded;
            if (!map)
                return;
            for (int corner = 0; corner < 3; ++corner)
                triU[corner] = (float)(triU[corner] * spanU + frameBlock[1]);
            for (int corner = 0; corner < 3; ++corner)
            {
                triV[corner] = (float)(
                    (double)triV[corner] * spanV + frameBlock[2]);
            }
        }

        // Every fill writes into its OWN class's draw context (basic DAT_062579dc, rect
        // DAT_06257b40, perp DAT_06257aec, oriented DAT_06257a74, dust DAT_0625797c, beam
        // DAT_0625792c). The beam calls FUN_06208aa0 (AlSubmitVertex; StoreBeamRawVertex
        // here) / FUN_06208b00 / FUN_06208b50 (the index helpers below) with ECX = its context;
        // the other classes inline the same stores against their context's globals.

        // Quad indices as the list classes inline them: (I3,I2,I1) (I1,I2,I0), skipped when
        // IndexCount + 5 > requested; the primitive counter (+0xc) += 2 -- FUN_06208b50 with
        // the order reversed.
        void StoreQuadIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                              unsigned short i2, unsigned short i3)
        {
            AlSubmitQuadIndices(context, i3, i2, i1, i0);
        }

        // Triangle indices: (I2,I1,I0), skipped when IndexCount + 2 > requested; +0xc += 1 --
        // FUN_06208b00 with the order reversed.
        void StoreTriangleIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                                  unsigned short i2)
        {
            AlSubmitTriangleIndices(context, i2, i1, i0);
        }

        // FUN_06208b00 / the beam's inline triangle stores: indices (A, B, C) in that order.
        void StoreBeamTriangle(unsigned short a, unsigned short b, unsigned short c)
        {
            AlSubmitTriangleIndices(g_BeamDrawContext, a, b, c);
        }

        // FUN_06208b50 on the beam context: indices (A, B, C, C, B, D).
        void StoreBeamQuad(unsigned short a, unsigned short b, unsigned short c, unsigned short d)
        {
            AlSubmitQuadIndices(g_BeamDrawContext, a, b, c, d);
        }
    } // namespace

    // ---- The property sets' tables ----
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
        // 0x062555c0, particle 0x06256780, mesh 0x06256298.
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
        const NodePropertyRow g_ParticlePropertyRows[] = {
            {"ParticleApp_LifeName", 0x0EC7A290U, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_DeathName", 0x03B76E6CU, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_UseDynamicRotation", 0xE34C3C55, FX_PROP_BOOL, 0.0f, 0.0f},
            {"ParticleApp_SmoothRotation", 0x049A6DBEU, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_MeshPropertyRows[] = {
            {"MeshApp_MeshId", 0x0B7EE41CU, FX_PROP_INT, 0.0f, 0.0f},
            {"MeshApp_MeshName", 0x18DADCA8U, FX_PROP_NAME, 0.0f, 0.0f},
            {"MeshApp_UseParticleTransform", 0x001FC112U, FX_PROP_BOOL, 0.0f, 0.0f},
            {"MeshApp_ParticleTransform", 0xF0004D58, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };

        template <typename T, unsigned long n>
        constexpr unsigned long CountOf(const T (&)[n])
        {
            return n;
        }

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

        // Particle FUN_06231930 / FUN_06231980 and the names FUN_06231ad0 / FUN_06231b20.
        const unsigned long PARTICLE_USE_DYNAMIC_ROTATION_HASH = 0xE34C3C55;
        const unsigned long PARTICLE_SMOOTH_ROTATION_HASH = 0x049A6DBE;
        const unsigned long PARTICLE_LIFE_NAME_HASH = 0x0EC7A290;
        const unsigned long PARTICLE_DEATH_NAME_HASH = 0x03B76E6C;
        // The billboard sets' shared hashes.
        const unsigned long BILLBOARD_TEX_NAME_HASH = 0x1BA23359;
        const unsigned long BILLBOARD_BLEND_INFO_HASH = 0x1506EB6C;
        const unsigned long BILLBOARD_COLOR_HASH = 0x048767E8;
        // DAT_06255804: the name every texture key and the TexName getter hand out.
        const char g_TexNameUnknown[] = "???";
        // Mesh FUN_06226b80.. (set 0x0624dff0).
        const unsigned long MESH_USE_PARTICLE_TRANSFORM_HASH = 0x001FC112;
        const unsigned long MESH_ID_HASH = 0x0B7EE41C;
        const unsigned long MESH_NAME_HASH = 0x18DADCA8;
        const unsigned long MESH_PARTICLE_TRANSFORM_HASH = 0xF0004D58;
    } // namespace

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

    // Defined with the other descriptor builders further down.
    static void BuildBasicDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    static void BuildRectDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    static void BuildPerpDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    static void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor);
    static void BuildBeamDescriptorRamps(CAppearanceRampDescriptor& descriptor);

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

    CFXBasicAppearance::CFXBasicAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &BASIC_CLASS)
    {
    }

    void CFXBasicAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildBasicDescriptorRamps);
    }

    // LAB_06219520: outer +0xf0 is the node's own live-instance count; four vertices each.
    Genresult DACOM_API CFXBasicAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount << 2;
        return GR_OK;
    }

    // LAB_06219540: six indices per particle.
    Genresult DACOM_API CFXBasicAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * 6;
        return GR_OK;
    }

    // FUN_06215d80: the basic constructor inline, FUN_06244120, then the +0xf0 set cache
    // (Descriptor_ here).
    Genresult DACOM_API CFXBasicAppearance::CloneNode(IDAComponent** out)
    {
        CFXBasicAppearance* const node = new (std::nothrow) CFXBasicAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        // Retail reloads the prototype cache after initialization callbacks.
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    CFXBasicAppearance::~CFXBasicAppearance()
    {
    }

    // Outer +0x14 -> FUN_06216420. Rect, perp, oriented and dust repeat this body with
    // their own draw counters, frame ramp and pool.
    Genresult DACOM_API CFXBasicAppearance::UpdateNode(float dt)
    {
        g_BasicDrawContext.Field_0xA = 0;
        g_BasicDrawContext.primCount = 0;
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        const FXTextureKey key = {"???", m_Descriptor->m_TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.m_Handle == -1)
            m_Texture.Resolve();
        if ((m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) != 0)
        {
            const float position = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_FrameRamp, m_AppearanceOuterTime, m_Age);
            if (m_Texture.m_FrameCount != 1 && m_Texture.m_Handle != -1)
            {
                const std::uint32_t span = m_Texture.m_FrameCount - 1u;
                const std::int64_t frame = (std::int64_t)((double)span * position);
                g_TextureLibrary->GetFrame(m_Texture.m_Handle,
                    (int)frame, reinterpret_cast<unsigned long*>(m_Texture.m_Frame));
            }
        }
        else if (m_Texture.m_FrameCount != 1)
            m_Texture.Advance(dt);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolBasic, dt);
        return GR_OK;
    }

    // FUN_06216090 (outer +0x8C via the FUN_06219320 thunk). The list tail (with its own
    // t) is merged right after the first particle, then the rest in order; the merge uses
    // FUN_06206ad0's rsqrt length. The centre is finally transformed by node+0x4c.
    Genresult DACOM_API CFXBasicAppearance::GetBoundingSphere(float* outSphere)
    {
        const PooledParticle* const head = m_InstanceListHead;
        if (head == nullptr)
            return GR_GENERIC;
        const float scale = (float)ForwardAppearanceSingleEval(
            m_Descriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);
        const float firstInnerTime = (float)((double)head->invDuration * head->age);
        const double firstRadius = ForwardAppearanceSingleEval(
            m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, firstInnerTime) * scale;
        std::memcpy(outSphere, &head->pos.x, sizeof(float) * 2);
        outSphere[3] = (float)firstRadius;
        outSphere[2] = head->pos.z;
        const PooledParticle* const tail = m_InstanceListTail;
        if (head != tail)
        {
            const float tailInnerTime = (float)((double)tail->invDuration * tail->age);
            const double tailRadius = ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, tailInnerTime) * scale;
            float tailSphere[4];
            std::memcpy(tailSphere, &tail->pos.x, sizeof(float) * 2);
            tailSphere[3] = (float)tailRadius;
            tailSphere[2] = tail->pos.z;
            MergePerpRectBoundsSphere(outSphere, tailSphere, tailSphere[3],
                PerpRectBoundsDistance::PERP_UNROUNDED_XYZ);
            const PooledParticle* particle = head->next;
            for (; particle != tail; particle = particle->next)
            {
                const float innerTime = (float)((double)particle->invDuration * particle->age);
                const double radius = ForwardAppearanceSingleEval(
                    m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale;
                float sphere[4];
                std::memcpy(sphere, &particle->pos.x, sizeof(float) * 2);
                sphere[3] = (float)radius;
                sphere[2] = particle->pos.z;
                MergePerpRectBoundsSphere(outSphere, sphere, sphere[3],
                    PerpRectBoundsDistance::PERP_UNROUNDED_XYZ);
            }
        }
        Vector worldCenter;
        TransformPerpBoundsCenter(m_NodeWorldXform,
            worldCenter, *reinterpret_cast<const Vector*>(outSphere));
        float worldSphere[4];
        std::memcpy(worldSphere, &worldCenter, sizeof(worldCenter));
        worldSphere[3] = outSphere[3];
        std::memcpy(outSphere, worldSphere, sizeof(worldSphere));
        return GR_OK;
    }

    // Outer +0xBC -> FUN_06215f40 (thunk LAB_06219640): SpawnListParticle unchanged.
    Genresult DACOM_API CFXBasicAppearance::SpawnParticle(const float* six, float age, float duration)
    {
        SpawnListParticle(&g_PoolBasic, six, age, duration);
        return GR_OK;
    }

    // FUN_06217640 (node vtable 0x0624cb30), always returns 0. With the batcher on
    // (DAT_06257919) the node is queued on batch list 0 (FUN_06201c70) instead of drawn.
    // Counts come from vt+0xd0/+0xd4, the context is DAT_062579dc (FUN_06240f50), and
    // descriptor flag 2 selects FUN_06216550 over FUN_06216f20. The fills produce
    // camera-space vertices, so the modelview is identity.
    Genresult DACOM_API CFXBasicAppearance::DrawOrEnqueue()
    {
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        if (g_Defaults.useMaterialBatcher != 0)
        {
            EnqueueAppearanceToList(0, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!AlDrawContextBegin(g_BasicDrawContext, 4, vertCount, indexCount))
            return GR_OK;

        ++g_DrawCounters[3];
        if ((m_Descriptor->m_Flags & APP_FLAG_QUAD_TEXTURE) != 0)
            FillQuadGeometry();
        else
            FillTriangleGeometry();

        // The rest is the same sequence as the outer +0xA0 body FUN_062193b0.
        EndBatchedDraw();
        return GR_OK;
    }

    // LAB_06217940 (inner) / FUN_06219390 (outer +0x9C).
    Genresult DACOM_API CFXBasicAppearance::BeginBatchedDraw(unsigned long verts,
                                                           unsigned long indices)
    {
        return AlDrawContextBegin(g_BasicDrawContext, 4, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // FUN_062193b0 (outer +0xA0): blend from the set's m_BlendInfo (desc+0x68/+0x6c),
    // texture from node+0xbc, identity modelview, FUN_06241180 draw.
    Genresult DACOM_API CFXBasicAppearance::EndBatchedDraw()
    {
        if (AlDrawContextEnd(g_BasicDrawContext) == 0)
            return GR_OK;
        ++g_DrawCounters[1];

        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->m_BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->m_BlendInfo[1]);

        // node+0xbc: the first dword of the frame block FUN_06244f30 fills (Texture_.Frame[0]).
        void* const frameTexture = BitCast<void*>(m_Texture.m_Frame[0]);
        g_RenderPipeline->SetTextureStageTexture(0, frameTexture);

        const Transform identityXform = {
            Matrix(1.0f, 0.0f, 0.0f,
                   0.0f, 1.0f, 0.0f,
                   0.0f, 0.0f, 1.0f),
            {0.0f, 0.0f, 0.0f},
        };
        g_RenderPipeline->SetModelview(&identityXform);

        AlDrawContextDraw(g_BasicDrawContext);
        return GR_OK;
    }

    // Outer +0xA4 = LAB_062194b0, node body LAB_06217a60: ++DAT_062578f0, then the same
    // flag-2 dispatch as the immediate draw.
    // The batch flush FUN_06201cc0 calls it between its +0x9C begin and +0xA0 draw.
    Genresult DACOM_API CFXBasicAppearance::FillBatchedGeometry()
    {
        ++g_DrawCounters[3];
        if ((m_Descriptor->m_Flags & APP_FLAG_QUAD_TEXTURE) != 0)
            FillQuadGeometry();
        else
            FillTriangleGeometry();
        return GR_OK;
    }

    // FUN_06216550, __thiscall on the node. A Scale of exactly 0 returns (NaN does not).
    // Particles with C.z > 0 (strictly) or an ordered Alpha < 0.01 are skipped.
    //   Streak (flag 4): V = the velocity in camera space; U = (C x V) x C normalized with
    //     one Newton step; the base point is shifted back by (V . U) * 0x3d088880;
    //     corners (B-U-P, C+U-P, B-U+P, C+U+P), UVs (U1,V0) (U1,V1) (U0,V0) (U0,V1).
    //   Plain: corners C+W+H, C+W-H, C-W+H, C-W-H, UVs (U1,V0) (U0,V0) (U1,V1) (U0,V1).
    // The ramps are not null-checked, as in retail: FUN_06215570 builds them all.
    void CFXBasicAppearance::FillQuadGeometry()
    {
        const PooledParticle* particle = m_InstanceListHead;
        const double scaleValue = ForwardAppearanceSingleEval(
            m_Descriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);
        const float scale = static_cast<float>(scaleValue);
        if (IsZeroBasicScale(scaleValue))
            return;
        const bool frameLookup = m_Texture.m_FrameCount != 1 && (m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0;
        const bool streak = (m_Descriptor->m_Flags & APP_FLAG_MOTION_BLUR) != 0;
        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        Transform viewWorld;
        ComposeTransform(&viewWorld, camera->GetViewTransform(), m_NodeWorldXform);
        float frameBlock[5];
        std::memcpy(frameBlock, m_Texture.m_Frame, sizeof(frameBlock));
        FlipBasicAppearanceFrame(m_Descriptor->m_Flags, frameBlock);
        std::int32_t lastFrame = -1;
        for (; particle != nullptr; particle = particle->next)
        {
            Vector c;
            Shared3DMath()->TransformXform(c,
                viewWorld,
                particle->pos);
            if (c.z > 0.0f)
                continue;
            float outerTime;
            outerTime = m_AppearanceOuterTime;
            const float innerTime = static_cast<float>(static_cast<double>(particle->invDuration) * particle->age);
            const float alpha = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->m_SizeRamp, outerTime, innerTime));
            const float size = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale);
            if (alpha < BitCast<float>(0x3c23d70au))
                continue;
            const unsigned long color = ForwardAppearanceColorEval(
                m_Descriptor->m_ColorRamp, m_AppearanceOuterTime, innerTime);
            const std::int64_t alphaInteger = static_cast<std::int64_t>(static_cast<double>(alpha) * 255.0);
            const unsigned long diffuse = color | ((std::uint32_t)alphaInteger << 24);
            const float angle = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, innerTime));
            const float aspect = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->m_CommonTexFrameRamp, m_AppearanceOuterTime, innerTime));
            float trig[2];
            ForwardAppearanceSinCos(angle, trig);
            if (frameLookup)
            {
                const double framePosition = ForwardAppearanceSingleEval(
                    m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, innerTime);
                const std::uint32_t countBits = m_Texture.m_FrameCount - 1u;
                std::int32_t signedCount;
                signedCount = (int)countBits;
                const std::int64_t frameInteger = static_cast<std::int64_t>(framePosition * signedCount);
                const std::int32_t frame = (std::int32_t)frameInteger;
                if (frame != lastFrame)
                {
                    lastFrame = frame;
                    m_Texture.LookupFrame(frame, frameBlock);
                    FlipBasicAppearanceFrame(m_Descriptor->m_Flags, frameBlock);
                }
            }
            float bx = 0.0f;
            float by = 0.0f;
            float ux;
            float uy;
            float px;
            float py;
            if (streak)
            {
                Vector v;
                Shared3DMath()->TransformMatrix(v,
                    viewWorld.rotation,
                    particle->vel);
                const double n0 = static_cast<double>(c.y) * v.z - static_cast<double>(v.y) * c.z;
                const double n1 = static_cast<double>(v.x) * c.z - static_cast<double>(c.x) * v.z;
                const double n2 = static_cast<double>(c.x) * v.y - static_cast<double>(v.x) * c.y;
                const float ua = static_cast<float>(static_cast<double>(c.z) * n1 - static_cast<double>(c.y) * n2);
                const float ub = static_cast<float>(static_cast<double>(c.x) * n2 - static_cast<double>(c.z) * n0);
                const double uc = n0 * c.y - static_cast<double>(c.x) * n1;
                const double squareB = static_cast<double>(ub) * ub;
                const double squareA = static_cast<double>(ua) * ua;
                const double sumBa = squareB + squareA;
                const float lengthSquared = static_cast<float>(sumBa + uc * uc);
                const std::int32_t lengthBits = BitCast<std::int32_t>(lengthSquared);
                const std::uint32_t guessBits = 0x5f3759df - (std::uint32_t)(lengthBits >> 1);
                const float guess = BitCast<float>(guessBits);
                const double inverseLength = (1.5 - (((static_cast<double>(guess) * guess) * lengthSquared) * 0.5)) * guess;
                const float normalX = static_cast<float>(static_cast<double>(ua) * inverseLength);
                const float normalY = static_cast<float>(static_cast<double>(ub) * inverseLength);
                const double normalZ = uc * inverseLength;
                const double dotY = static_cast<double>(v.y) * normalY;
                const double dotX = static_cast<double>(v.x) * normalX;
                const double sumYx = dotY + dotX;
                const double shift = (sumYx + static_cast<double>(v.z) * normalZ) * StreakShiftScale();
                const double shiftX = static_cast<double>(normalX) * shift;
                const float shiftY = static_cast<float>(shift * normalY);
                bx = static_cast<float>(static_cast<double>(c.x) - shiftX);
                by = static_cast<float>(static_cast<double>(c.y) - shiftY);
                ux = static_cast<float>(static_cast<double>(normalX) * size);
                const double unroundedUy = static_cast<double>(normalY) * size;
                uy = static_cast<float>(unroundedUy);
                px = static_cast<float>(-unroundedUy * aspect);
                py = static_cast<float>(static_cast<double>(ux) * aspect);
            }
            else
            {
                const double aspectSize = static_cast<double>(aspect) * size;
                px = static_cast<float>(static_cast<double>(trig[0]) * aspectSize);
                py = static_cast<float>(static_cast<double>(trig[1]) * aspectSize);
                ux = static_cast<float>(static_cast<double>(trig[0]) * size);
                uy = static_cast<float>(static_cast<double>(trig[1]) * size);
            }
            unsigned short indices[4];
            for (unsigned long corner = 0; corner < 4; ++corner)
            {
                const unsigned long uIndex = streak ? (corner < 2 ? 3 : 1) :
                    ((corner == 0 || corner == 2) ? 3 : 1);
                const unsigned long vIndex = streak ? ((corner == 0 || corner == 2) ? 2 : 4) :
                    (corner < 2 ? 2 : 4);
                double v = 0.0;
                if (corner == 0)
                    v = LoadAppearanceScalar(frameBlock[vIndex]);
                const double u = LoadAppearanceScalar(frameBlock[uIndex]);
                const long count = g_BasicDrawContext.vertCount;
                indices[corner] = (unsigned short)g_BasicDrawContext.requestedVerts;
                if (count > (long)g_BasicDrawContext.requestedVerts)
                    continue;
                AlchemyVertex* const vertex = g_BasicDrawContext.lockedVerts;
                double x;
                if (streak)
                    x = corner == 0 ? (static_cast<double>(bx) - ux) - px :
                        corner == 1 ? (static_cast<double>(c.x) + ux) - px :
                        corner == 2 ? (static_cast<double>(bx) - ux) + px :
                                      (static_cast<double>(c.x) + px) + ux;
                else
                    x = corner == 0 ? (static_cast<double>(c.x) + uy) + px :
                        corner == 1 ? (static_cast<double>(c.x) - px) + uy :
                        corner == 2 ? (static_cast<double>(c.x) + px) - uy :
                                      (static_cast<double>(c.x) - px) - uy;
                vertex->diffuse = diffuse;
                if (corner != 0)
                    BitCopy(vertex->v, frameBlock[vIndex]);
                vertex->x = static_cast<float>(x);
                double y;
                if (streak)
                    y = corner == 0 ? (static_cast<double>(by) - uy) - py :
                        corner == 1 ? (static_cast<double>(c.y) + uy) - py :
                        corner == 2 ? (static_cast<double>(by) - uy) + py :
                                      (static_cast<double>(c.y) + py) + uy;
                else
                    y = corner == 0 ? (static_cast<double>(c.y) - py) + ux :
                        corner == 1 ? (static_cast<double>(c.y) + ux) + py :
                        corner == 2 ? (static_cast<double>(c.y) - py) - ux :
                                      (static_cast<double>(c.y) + py) - ux;
                vertex->y = static_cast<float>(y);
                vertex->z = static_cast<float>(LoadAppearanceScalar(c.z));
                vertex->u = static_cast<float>(u);
                if (corner == 0)
                    vertex->v = static_cast<float>(v);
                indices[corner] = (unsigned short)count;
                g_BasicDrawContext.lockedVerts = vertex + 1;
                ++g_BasicDrawContext.vertCount;
            }
            StoreQuadIndices(g_BasicDrawContext, indices[0], indices[1], indices[2], indices[3]);
        }
    }
    // FUN_06216f20, __thiscall on the node. Unlike the quad: no Scale zero test and no
    // depth test. Retail loads a fourth, never-read UV dword (for flag 1 clear, the first
    // bytes of "BasicApp_Rotate"). Retail quirk kept: the third corner is offset by
    // (sin, cos) * Alpha, not by the size, and the stored Size2 * sqrt(3)/2 is overwritten
    // by the trig output before it is used.
    void CFXBasicAppearance::FillTriangleGeometry()
    {
        const PooledParticle* particle = m_InstanceListHead;
        const bool frameLookup = m_Texture.m_FrameCount != 1 && (m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0;
        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        const Transform* const view = camera->GetViewTransform();
        Transform viewTemporary;
        Shared3DMath()->MulTransform(viewTemporary,
            *view,
            m_NodeWorldXform);
        Transform viewWorld;
        viewWorld = viewTemporary;
        float frameBlock[5];
        std::memcpy(frameBlock, m_Texture.m_Frame, sizeof(frameBlock));
        const CAppearanceRampDescriptor* const initialDescriptor = m_Descriptor;
        FlipBasicAppearanceFrame(initialDescriptor->m_Flags, frameBlock);
        float triU[3];
        float triV[3];
        LoadTriangleUVTable(initialDescriptor->m_Flags, triU, triV);
        MapTriangleUVTable(frameBlock, triU, triV, true, !frameLookup);
        const float scale = (float)ForwardAppearanceSingleEval(
            initialDescriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);
        std::int32_t lastFrame = -1;
        for (; particle != nullptr; particle = particle->next)
        {
            const float innerTime = (float)((double)particle->invDuration * particle->age);
            const float alpha = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_SizeRamp, m_AppearanceOuterTime, innerTime);
            const float size = (float)(ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale);
            if (alpha < BitCast<float>(0x3c23d70au))
                continue;
            Vector c;
            Shared3DMath()->TransformXform(c,
                viewWorld,
                particle->pos);
            const unsigned long color = ForwardAppearanceColorEval(
                m_Descriptor->m_ColorRamp, m_AppearanceOuterTime, innerTime);
            const std::int64_t alphaInteger = (std::int64_t)((double)alpha * 255.0);
            const unsigned long diffuse = color | ((std::uint32_t)alphaInteger << 24);
            const double doubledSize = (double)size + size;
            const volatile float size2 = (float)doubledSize;
            // The next trig output overwrites this stored product in retail.
            const volatile float roundedCornerProduct = (float)(doubledSize * TriangleCornerScale());
            const float angle = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, innerTime);
            float trig[2];
            ForwardAppearanceSinCos(angle, trig);
            const float xa = (float)((double)trig[0] * size2);
            const float ya = (float)((double)trig[1] * size2);
            const float xb = (float)((double)trig[0] * size);
            const float yb = (float)((double)trig[1] * size);
            if (frameLookup)
            {
                const double framePosition = ForwardAppearanceSingleEval(
                    m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, innerTime);
                const std::uint32_t countBits = m_Texture.m_FrameCount - 1u;
                std::int32_t signedCount;
                signedCount = (int)countBits;
                const std::int64_t frameInteger = (std::int64_t)(framePosition * signedCount);
                const std::int32_t frame = (std::int32_t)frameInteger;
                if (frame != lastFrame)
                {
                    lastFrame = frame;
                    m_Texture.LookupFrame(frame, frameBlock);
                    const CAppearanceRampDescriptor* const frameDescriptor = m_Descriptor;
                    FlipBasicAppearanceFrame(frameDescriptor->m_Flags, frameBlock);
                    LoadTriangleUVTable(frameDescriptor->m_Flags, triU, triV);
                    MapTriangleUVTable(frameBlock, triU, triV, false);
                }
            }
            unsigned short indices[3];
            for (unsigned long corner = 0; corner < 3; ++corner)
            {
                double thirdY = 0.0;
                if (corner == 2)
                    thirdY = (double)trig[0] * alpha + c.y;
                const long count = g_BasicDrawContext.vertCount;
                indices[corner] = (unsigned short)g_BasicDrawContext.requestedVerts;
                if (count > (long)g_BasicDrawContext.requestedVerts)
                    continue;
                AlchemyVertex* const vertex = g_BasicDrawContext.lockedVerts;
                const double x = corner == 0 ? ((double)c.x + xa) - yb :
                    corner == 1 ? ((double)c.x - xa) - yb :
                                  (double)trig[1] * alpha + c.x;
                const unsigned long uvIndex = 2 - corner;
                vertex->diffuse = diffuse;
                vertex->u = triU[uvIndex];
                vertex->v = triV[uvIndex];
                vertex->x = (float)x;
                if (corner == 2)
                    vertex->y = (float)thirdY;
                else
                    vertex->y = (float)(corner == 0 ?
                        ((double)c.y - ya) - xb :
                        ((double)c.y + ya) - xb);
                vertex->z = (float)LoadAppearanceScalar(c.z);
                indices[corner] = (unsigned short)count;
                g_BasicDrawContext.lockedVerts = vertex + 1;
                ++g_BasicDrawContext.vertCount;
            }
            StoreTriangleIndices(g_BasicDrawContext, indices[0], indices[1], indices[2]);
        }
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
    static void BuildBasicDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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
    static void BuildRectDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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
    static void BuildPerpDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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
    static void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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
    static void BuildBeamDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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

    CFXRectAppearance::CFXRectAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &RECT_CLASS)
    {
    }

    void CFXRectAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildRectDescriptorRamps);
    }

    // LAB_0623b2f0: as basic's (LAB_06219520), four vertices per particle.
    Genresult DACOM_API CFXRectAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount << 2;
        return GR_OK;
    }

    // LAB_0623b310: six indices per particle.
    Genresult DACOM_API CFXRectAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * 6;
        return GR_OK;
    }

    // FUN_06238050: as basic's clone.
    Genresult DACOM_API CFXRectAppearance::CloneNode(IDAComponent** out)
    {
        CFXRectAppearance* const node = new (std::nothrow) CFXRectAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    CFXRectAppearance::~CFXRectAppearance() noexcept(false)
    {
    }

    // Outer +0x14 -> FUN_06238780: the basic update body (CFXBasicAppearance::UpdateNode).
    Genresult DACOM_API CFXRectAppearance::UpdateNode(float dt)
    {
        g_RectDrawContext.Field_0xA = 0;
        g_RectDrawContext.primCount = 0;
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        const FXTextureKey key = {"???", m_Descriptor->m_TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.m_Handle == -1)
            m_Texture.Resolve();
        if ((m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) != 0)
        {
            const float position = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_CommonTexFrameRamp, m_AppearanceOuterTime, m_Age);
            if (m_Texture.m_FrameCount != 1 && m_Texture.m_Handle != -1)
            {
                const int handle = m_Texture.m_Handle;
                const std::uint32_t span = m_Texture.m_FrameCount - 1u;
                ITextureLibrary2* const library = g_TextureLibrary;
                const std::int64_t frame = (std::int64_t)((double)span * position);
                library->GetFrame(handle, (int)frame,
                    reinterpret_cast<unsigned long*>(m_Texture.m_Frame));
            }
        }
        else if (m_Texture.m_FrameCount != 1)
            m_Texture.Advance(dt);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolRect, dt);
        return GR_OK;
    }

    // FUN_06238280: round Primary and B before the next callbacks, but retain C
    // as double for the ordered max and radius. Distance uses a float-stored YZX sum.
    Genresult DACOM_API CFXRectAppearance::GetBoundingSphere(float* outSphere)
    {
        const PooledParticle* head = m_InstanceListHead;
        if (head == nullptr)
            return GR_GENERIC;
        const float scale = (float)ForwardAppearanceSingleEval(
            m_Descriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);
        const float firstInnerTime = (float)((double)head->invDuration * head->age);
        const float firstPrimary = (float)(ForwardAppearanceSingleEval(
            m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, firstInnerTime) * scale);
        const float firstB = (float)ForwardAppearanceSingleEval(
            m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, firstInnerTime);
        const double firstC = ForwardAppearanceSingleEval(
            m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, firstInnerTime);
        const double firstSide = (double)firstB > firstC ? firstB : firstC;
        const double firstRadius = firstSide * firstPrimary;
        std::memcpy(outSphere, &head->pos.x, sizeof(float) * 2);
        outSphere[3] = (float)firstRadius;
        outSphere[2] = head->pos.z;
        const PooledParticle* tail = m_InstanceListTail;
        if (head != tail)
        {
            const float tailInnerTime = (float)((double)head->invDuration * head->age);
            const float tailPrimary = (float)(ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, tailInnerTime) * scale);
            const float tailB = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, tailInnerTime);
            const double tailC = ForwardAppearanceSingleEval(
                m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, tailInnerTime);
            const double tailSide = (double)tailB > tailC ? tailB : tailC;
            const double tailRadius = tailSide * tailPrimary;
            float tailSphere[4];
            std::memcpy(tailSphere, &tail->pos.x, sizeof(float) * 2);
            tailSphere[3] = (float)tailRadius;
            tailSphere[2] = tail->pos.z;
            MergePerpRectBoundsSphere(outSphere, tailSphere, tailSphere[3],
                PerpRectBoundsDistance::RECT_ROUNDED_YZX);
            const PooledParticle* particle = head->next;
            for (; particle != tail; particle = particle->next)
            {
                const float innerTime = (float)((double)particle->invDuration * particle->age);
                const float primary = (float)(ForwardAppearanceSingleEval(
                    m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale);
                const float b = (float)ForwardAppearanceSingleEval(
                    m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, innerTime);
                const double c = ForwardAppearanceSingleEval(
                    m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, innerTime);
                const double side = (double)b > c ? b : c;
                const double radius = side * primary;
                float sphere[4];
                std::memcpy(sphere, &particle->pos.x, sizeof(float) * 2);
                sphere[3] = (float)radius;
                sphere[2] = particle->pos.z;
                MergePerpRectBoundsSphere(outSphere, sphere, sphere[3],
                    PerpRectBoundsDistance::RECT_ROUNDED_YZX);
            }
        }
        Vector worldCenter;
        Shared3DMath()->TransformXform(worldCenter,
            m_NodeWorldXform,
            *reinterpret_cast<const Vector*>(outSphere));
        float worldSphere[4];
        std::memcpy(worldSphere, &worldCenter, sizeof(worldCenter));
        worldSphere[3] = outSphere[3];
        std::memcpy(outSphere, worldSphere, sizeof(worldSphere));
        return GR_OK;
    }

    // Outer +0xBC -> FUN_0623b410 -> FUN_0623a2e0. See
    // CGenericFXObjectBase::SpawnListParticle.
    Genresult DACOM_API CFXRectAppearance::SpawnParticle(const float* six, float age, float duration)
    {
        SpawnListParticle(&g_PoolRect, six, age, duration);
        return GR_OK;
    }

    // FUN_062388b0 (node vtable 0x0624eee8 +0x10; outer +0x18 thunk LAB_0623ac50): the
    // same shape as the basic and perp draws; with the batcher on (DAT_06257919) the node
    // goes on batch list 1. Returns 0 on every path.
    Genresult DACOM_API CFXRectAppearance::DrawOrEnqueue()
    {
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        if (g_Defaults.useMaterialBatcher != 0)
        {
            EnqueueAppearanceToList(1, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!AlDrawContextBegin(g_RectDrawContext, 4, vertCount, indexCount))
            return GR_OK;

        FillGeometry();
        EndBatchedDraw();
        return GR_OK;
    }

    // LAB_0623b140 (outer +0x9C): FUN_06240f50 on context DAT_06257b40 (see
    // CFXPerpAppearance::BeginBatchedDraw on the single context).
    Genresult DACOM_API CFXRectAppearance::BeginBatchedDraw(unsigned long verts,
                                                          unsigned long indices)
    {
        return AlDrawContextBegin(g_RectDrawContext, 4, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // FUN_0623b1a0 (outer +0xA0): the perp body FUN_06235a60 on context DAT_06257b40 (math
    // engine cache DAT_06257b8c).
    Genresult DACOM_API CFXRectAppearance::EndBatchedDraw()
    {
        if (AlDrawContextEnd(g_RectDrawContext) == 0)
            return GR_OK;
        ++g_DrawCounters[1];

        const unsigned long* const blend = m_Descriptor->m_BlendInfo;
        CallSetRenderState(g_RenderPipeline, D3DRS_SRCBLEND, (int)blend[0]);
        CallSetRenderState(g_RenderPipeline, D3DRS_DESTBLEND, (int)blend[1]);

        const unsigned long frameTexture = BitCast<unsigned long>(m_Texture.m_Frame[0]);
        CallRenderPipelineSetTexture(g_RenderPipeline, 0, (int)frameTexture);

        Transform viewWorld;
        ComposeTransform(&viewWorld, GetDrawCameraTransform(), m_NodeWorldXform);
        CallRenderPipelineSetTransform(g_RenderPipeline, &viewWorld);

        AlDrawContextDraw(g_RectDrawContext);
        return GR_OK;
    }

    // FUN_0623b2a0 (outer +0xA4).
    Genresult DACOM_API CFXRectAppearance::FillBatchedGeometry()
    {
        FillGeometry();
        return GR_OK;
    }

    // FUN_06238a70: Rect's independent camera transform and full list/quad walk.
#pragma float_control(except, on, push)
    void CFXRectAppearance::FillGeometry()
    {
        const float tinyLength = BitCast<float>(0x358637bdu);
        const float tinyAlpha = BitCast<float>(0x38d1b717u);
        const float speedStretch = BitCast<float>(0x3d08850au);
        const float facingCull = BitCast<float>(0x3f7c1c5cu);
        const float facingFade = BitCast<float>(0x3f5db3d7u);
        const float facingFadeScale = BitCast<float>(0x4106b33du);
        ++g_DrawCounters[4];
        const PooledParticle* particle = m_InstanceListHead;
        const bool frameLookup = m_Texture.m_FrameCount != 1 && (m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0;
        const bool stretch = (m_Descriptor->m_Flags & APP_FLAG_MOTION_BLUR) != 0;
        const bool centered = (m_Descriptor->m_Flags & 1) != 0;
        const bool viewFade = (m_Descriptor->m_Flags & APP_FLAG_VIEWING_ANGLE_FADE) != 0;
        Transform invNode;
        float inverseW;
        ComputeGeneralInverseTransform(m_NodeWorldXform,
            invNode, inverseW);
        float frameBlock[5];
        std::memcpy(frameBlock, m_Texture.m_Frame, sizeof(frameBlock));
        if ((m_Descriptor->m_Flags & APP_FLAG_FLIP_TEX_U) != 0)
        {
            std::uint32_t previous;
            std::memcpy(&previous, &frameBlock[3], sizeof(previous));
            frameBlock[3] = static_cast<float>(LoadAppearanceScalar(frameBlock[1]));
            std::memcpy(&frameBlock[1], &previous, sizeof(previous));
        }
        if ((m_Descriptor->m_Flags & APP_FLAG_FLIP_TEX_V) != 0)
        {
            std::uint32_t previous;
            std::memcpy(&previous, &frameBlock[4], sizeof(previous));
            frameBlock[4] = static_cast<float>(LoadAppearanceScalar(frameBlock[2]));
            std::memcpy(&frameBlock[2], &previous, sizeof(previous));
        }
        std::int32_t lastFrame = -1;
        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        const float* const cameraPosition = (const float*)camera->GetPosition();
        Vector localCamera;
        Shared3DMath()->TransformXform(localCamera, invNode,
            *reinterpret_cast<const Vector*>(cameraPosition));
        const float scale = static_cast<float>(ForwardAppearanceSingleEval(
            m_Descriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput));
        for (; particle != nullptr; particle = particle->next)
        {
            const float innerTime = static_cast<float>(static_cast<double>(particle->invDuration) * particle->age);
            float alpha = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->m_SizeRamp, m_AppearanceOuterTime, innerTime));
            const float sizeScale = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale);
            const float length = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, innerTime) * sizeScale);
            const float halfWidth = static_cast<float>((ForwardAppearanceSingleEval(
                m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, innerTime) * sizeScale) * 0.5);
            // Only an ordered less-or-equal skips; unordered continues.
            if (length <= tinyLength || halfWidth <= tinyLength || alpha <= tinyAlpha)
                continue;
            Vector position;
            Vector velocity;
            position = particle->pos;
            velocity = particle->vel;
            const double velocitySquared = ((static_cast<double>(velocity.z) * velocity.z) +
                (static_cast<double>(velocity.y) * velocity.y)) + (static_cast<double>(velocity.x) * velocity.x);
            const float velocitySeed = static_cast<float>(velocitySquared);
            const std::int32_t velocityBits = BitCast<std::int32_t>(velocitySeed);
            const std::uint32_t velocityGuessBits = 0x5f3759df - (std::uint32_t)(velocityBits >> 1);
            const float velocityGuess = BitCast<float>(velocityGuessBits);
            const double velocityInverse = (1.5 - (((static_cast<double>(velocityGuess) * velocityGuess) *
                velocitySquared) * 0.5)) * velocityGuess;
            const float speed = static_cast<float>(velocityInverse * velocitySquared);
            // Greater and unordered both normalize.
            if (!(speed <= tinyLength))
            {
                const double inverseSpeed = 1.0 / speed;
                velocity.x = static_cast<float>(static_cast<double>(velocity.x) * inverseSpeed);
                velocity.y = static_cast<float>(static_cast<double>(velocity.y) * inverseSpeed);
                velocity.z = static_cast<float>(inverseSpeed * velocity.z);
            }
            else
            {
                velocity = {0.0f, 1.0f, 0.0f};
            }
            Vector direction;
            direction.z = static_cast<float>(static_cast<double>(position.z) - localCamera.z);
            direction.y = static_cast<float>(static_cast<double>(position.y) - localCamera.y);
            direction.x = static_cast<float>(static_cast<double>(position.x) - localCamera.x);
            if (viewFade)
            {
                const double directionSquared = ((static_cast<double>(direction.z) * direction.z) +
                    (static_cast<double>(direction.x) * direction.x)) + (static_cast<double>(direction.y) * direction.y);
                const float directionSeed = static_cast<float>(directionSquared);
                const std::int32_t directionBits = BitCast<std::int32_t>(directionSeed);
                const std::uint32_t directionGuessBits = 0x5f3759df - (std::uint32_t)(directionBits >> 1);
                const float directionGuess = BitCast<float>(directionGuessBits);
                const double directionInverse = (1.5 - (((static_cast<double>(directionGuess) * directionGuess) *
                    directionSquared) * 0.5)) * directionGuess;
                const double directionLength = directionInverse * directionSquared;
                if (!(directionLength <= tinyLength))
                {
                    const double inverseDirection = 1.0 / directionLength;
                    direction.x = static_cast<float>(static_cast<double>(direction.x) * inverseDirection);
                    direction.y = static_cast<float>(static_cast<double>(direction.y) * inverseDirection);
                    direction.z = static_cast<float>(inverseDirection * direction.z);
                }
                else
                {
                    direction = {0.0f, 1.0f, 0.0f};
                }
                const double unroundedFacing = std::fabs(((static_cast<double>(direction.z) * velocity.z) +
                    (static_cast<double>(velocity.y) * direction.y)) + (static_cast<double>(direction.x) * velocity.x));
                const float facing = static_cast<float>(unroundedFacing);
                // Only an ordered greater skips, tested on the unrounded value.
                if (unroundedFacing > facingCull)
                    continue;
                if (facing > facingFade)
                {
                    const double fade = (static_cast<double>(facingCull) - facing) * facingFadeScale;
                    alpha = static_cast<float>((static_cast<double>(alpha) * fade) * fade);
                }
                if (alpha <= tinyAlpha)
                    continue;
            }
            const unsigned long color = ForwardAppearanceColorEval(
                m_Descriptor->m_ColorRamp, m_AppearanceOuterTime, innerTime);
            const std::int64_t alphaInteger = static_cast<std::int64_t>(static_cast<double>(alpha) * 255.0f);
            const unsigned long diffuse = color | ((std::uint32_t)alphaInteger << 24);
            if (frameLookup)
            {
                const double framePosition = ForwardAppearanceSingleEval(
                    m_Descriptor->m_FrameRamp, m_AppearanceOuterTime, innerTime);
                const std::int32_t span = (std::int32_t)(m_Texture.m_FrameCount - 1u);
                const std::int64_t frameInteger = static_cast<std::int64_t>(framePosition * span);
                const std::int32_t frame = (std::int32_t)frameInteger;
                if (frame != lastFrame)
                {
                    lastFrame = frame;
                    m_Texture.LookupFrame(frame, frameBlock);
                    if ((m_Descriptor->m_Flags & APP_FLAG_FLIP_TEX_U) != 0)
                    {
                        std::uint32_t previous;
                        std::memcpy(&previous, &frameBlock[3], sizeof(previous));
                        frameBlock[3] = static_cast<float>(LoadAppearanceScalar(frameBlock[1]));
                        std::memcpy(&frameBlock[1], &previous, sizeof(previous));
                    }
                    if ((m_Descriptor->m_Flags & APP_FLAG_FLIP_TEX_V) != 0)
                    {
                        std::uint32_t previous;
                        std::memcpy(&previous, &frameBlock[4], sizeof(previous));
                        frameBlock[4] = static_cast<float>(LoadAppearanceScalar(frameBlock[2]));
                        std::memcpy(&frameBlock[2], &previous, sizeof(previous));
                    }
                }
            }
            Vector p0;
            Vector p1;
            if (centered)
            {
                const double half = stretch ? ((static_cast<double>(speed) * speedStretch) + length) * 0.5 :
                    static_cast<double>(length) * 0.5;
                const float extentX = static_cast<float>(static_cast<double>(velocity.x) * half);
                const float extentY = static_cast<float>(static_cast<double>(velocity.y) * half);
                const float extentZ = static_cast<float>(half * velocity.z);
                p0.z = static_cast<float>(static_cast<double>(position.z) - extentZ);
                p0.y = static_cast<float>(static_cast<double>(position.y) - extentY);
                p0.x = static_cast<float>(static_cast<double>(position.x) - extentX);
                p1.x = static_cast<float>(static_cast<double>(extentX) + position.x);
                p1.y = static_cast<float>(static_cast<double>(extentY) + position.y);
                p1.z = static_cast<float>(static_cast<double>(extentZ) + position.z);
            }
            else
            {
                p0 = position;
                if (stretch)
                {
                    const double extent = (static_cast<double>(speed) * speedStretch) + length;
                    const double extentX = static_cast<double>(velocity.x) * extent;
                    const float extentY = static_cast<float>(extent * velocity.y);
                    const float extentZ = static_cast<float>(extent * velocity.z);
                    p1.x = static_cast<float>(extentX + position.x);
                    p1.y = static_cast<float>(static_cast<double>(extentY) + position.y);
                    p1.z = static_cast<float>(static_cast<double>(extentZ) + position.z);
                }
                else
                {
                    const double extentX = static_cast<double>(velocity.x) * length;
                    const double extentY = static_cast<double>(velocity.y) * length;
                    const float extentZ = static_cast<float>(static_cast<double>(velocity.z) * length);
                    p1.x = static_cast<float>(extentX + position.x);
                    p1.y = static_cast<float>(extentY + position.y);
                    p1.z = static_cast<float>(static_cast<double>(extentZ) + position.z);
                }
            }
            const double normalX = (static_cast<double>(direction.z) * velocity.y) -
                (static_cast<double>(velocity.z) * direction.y);
            const float normalY = static_cast<float>((static_cast<double>(velocity.z) * direction.x) -
                (static_cast<double>(direction.z) * velocity.x));
            const double normalZ = (static_cast<double>(direction.y) * velocity.x) -
                (static_cast<double>(direction.x) * velocity.y);
            const double normalSquared = ((normalX * normalX) + (static_cast<double>(normalY) * normalY)) +
                (normalZ * normalZ);
            const float normalSeed = static_cast<float>(normalSquared);
            const std::int32_t normalBits = BitCast<std::int32_t>(normalSeed);
            const std::uint32_t normalGuessBits = 0x5f3759df - (std::uint32_t)(normalBits >> 1);
            const float normalGuess = BitCast<float>(normalGuessBits);
            const double normalInverse = (1.5 - (((static_cast<double>(normalGuess) * normalGuess) *
                normalSquared) * 0.5)) * normalGuess;
            const double normalLength = normalInverse * normalSquared;
            if (normalLength <= tinyLength)
                continue;
            const double widthScale = static_cast<double>(halfWidth) / normalLength;
            const float qx = static_cast<float>(widthScale * normalX);
            const float qy = static_cast<float>(static_cast<double>(normalY) * widthScale);
            const float qz = static_cast<float>(normalZ * widthScale);
            AlDrawContext& context = g_RectDrawContext;
            // Vertex stores are inlined below: skipped capacity paths do no coordinate arithmetic.
            unsigned short indexA;
            const double VA = frameBlock[2];
            const double UA = frameBlock[3];
            if ((long)context.vertCount > (long)context.requestedVerts)
                indexA = (unsigned short)context.requestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.lockedVerts;
                vertex->x = static_cast<float>(static_cast<double>(p1.x) - qx);
                vertex->diffuse = diffuse;
                vertex->y = static_cast<float>(static_cast<double>(p1.y) - qy);
                vertex->z = static_cast<float>(static_cast<double>(p1.z) - qz);
                vertex->u = static_cast<float>(UA);
                vertex->v = static_cast<float>(VA);
                context.lockedVerts = vertex + 1;
                indexA = context.vertCount;
                context.vertCount = (unsigned short)(context.vertCount + 1);
            }
            unsigned short indexB;
            const double VB = frameBlock[2];
            const double UB = frameBlock[1];
            if ((long)context.vertCount > (long)context.requestedVerts)
                indexB = (unsigned short)context.requestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.lockedVerts;
                vertex->x = static_cast<float>(static_cast<double>(qx) + p1.x);
                vertex->diffuse = diffuse;
                vertex->y = static_cast<float>(static_cast<double>(qy) + p1.y);
                vertex->z = static_cast<float>(static_cast<double>(qz) + p1.z);
                vertex->u = static_cast<float>(UB);
                vertex->v = static_cast<float>(VB);
                context.lockedVerts = vertex + 1;
                indexB = context.vertCount;
                context.vertCount = (unsigned short)(context.vertCount + 1);
            }
            unsigned short indexC;
            const double VC = frameBlock[4];
            const double UC = frameBlock[3];
            if ((long)context.vertCount > (long)context.requestedVerts)
                indexC = (unsigned short)context.requestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.lockedVerts;
                vertex->x = static_cast<float>(static_cast<double>(p0.x) - qx);
                vertex->diffuse = diffuse;
                vertex->y = static_cast<float>(static_cast<double>(p0.y) - qy);
                vertex->z = static_cast<float>(static_cast<double>(p0.z) - qz);
                vertex->u = static_cast<float>(UC);
                vertex->v = static_cast<float>(VC);
                context.lockedVerts = vertex + 1;
                indexC = context.vertCount;
                context.vertCount = (unsigned short)(context.vertCount + 1);
            }
            unsigned short indexD;
            const double VD = frameBlock[4];
            const double UD = frameBlock[1];
            if ((long)context.vertCount > (long)context.requestedVerts)
                indexD = (unsigned short)context.requestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.lockedVerts;
                vertex->x = static_cast<float>(static_cast<double>(p0.x) + qx);
                vertex->diffuse = diffuse;
                vertex->y = static_cast<float>(static_cast<double>(p0.y) + qy);
                vertex->z = static_cast<float>(static_cast<double>(p0.z) + qz);
                vertex->u = static_cast<float>(UD);
                vertex->v = static_cast<float>(VD);
                context.lockedVerts = vertex + 1;
                indexD = context.vertCount;
                context.vertCount = (unsigned short)(context.vertCount + 1);
            }
            StoreQuadIndices(context, indexA, indexB, indexC, indexD);
        }
    }


#pragma float_control(pop)

    CFXPerpAppearance::CFXPerpAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &PERP_CLASS)
    {
    }

    void CFXPerpAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildPerpDescriptorRamps);
    }

    // LAB_06235b90: as basic's (LAB_06219520), four vertices per particle.
    Genresult DACOM_API CFXPerpAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount << 2;
        return GR_OK;
    }

    // LAB_06235bb0: six indices per particle.
    Genresult DACOM_API CFXPerpAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * 6;
        return GR_OK;
    }

    // FUN_06232a00: as basic's clone.
    Genresult DACOM_API CFXPerpAppearance::CloneNode(IDAComponent** out)
    {
        CFXPerpAppearance* const node = new (std::nothrow) CFXPerpAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    CFXPerpAppearance::~CFXPerpAppearance()
    {
    }

    // Outer +0x14 -> FUN_06233040: the basic update body (CFXBasicAppearance::UpdateNode).
    Genresult DACOM_API CFXPerpAppearance::UpdateNode(float dt)
    {
        g_PerpDrawContext.Field_0xA = 0;
        g_PerpDrawContext.primCount = 0;
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        const FXTextureKey key = {"???", m_Descriptor->m_TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.m_Handle == -1)
            m_Texture.Resolve();
        if ((m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) != 0)
        {
            const float position = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, m_Age);
            if (m_Texture.m_FrameCount != 1 && m_Texture.m_Handle != -1)
            {
                const int handle = m_Texture.m_Handle;
                const std::uint32_t span = m_Texture.m_FrameCount - 1u;
                ITextureLibrary2* const library = g_TextureLibrary;
                const std::int64_t frame = (std::int64_t)((double)span * position);
                library->GetFrame(handle, (int)frame,
                    reinterpret_cast<unsigned long*>(m_Texture.m_Frame));
            }
        }
        else if (m_Texture.m_FrameCount != 1)
            m_Texture.Advance(dt);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolPerp, dt);
        return GR_OK;
    }

    // FUN_06232cc0: XYZ distance retains its unrounded squared length; the peeled
    // tail merge re-evaluates the head's age. Tail is captured after the first callback.
    Genresult DACOM_API CFXPerpAppearance::GetBoundingSphere(float* outSphere)
    {
        const PooledParticle* head = m_InstanceListHead;
        if (head == nullptr)
            return GR_GENERIC;
        const float scale = (float)ForwardAppearanceSingleEval(
            m_Descriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);
        const float firstInnerTime = (float)((double)head->invDuration * head->age);
        const double firstRadius = ForwardAppearanceSingleEval(
            m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, firstInnerTime) * scale;
        std::memcpy(outSphere, &head->pos.x, sizeof(float) * 2);
        outSphere[3] = (float)firstRadius;
        outSphere[2] = head->pos.z;
        const PooledParticle* tail = m_InstanceListTail;
        if (head != tail)
        {
            const float tailInnerTime = (float)((double)head->invDuration * head->age);
            const double tailRadius = ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, tailInnerTime) * scale;
            float tailSphere[4];
            std::memcpy(tailSphere, &tail->pos.x, sizeof(float) * 2);
            tailSphere[3] = (float)tailRadius;
            tailSphere[2] = tail->pos.z;
            MergePerpRectBoundsSphere(outSphere, tailSphere, tailSphere[3],
                PerpRectBoundsDistance::PERP_UNROUNDED_XYZ);
            const PooledParticle* particle = head->next;
            for (; particle != tail; particle = particle->next)
            {
                const float innerTime = (float)((double)particle->invDuration * particle->age);
                const double radius = ForwardAppearanceSingleEval(
                    m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale;
                float sphere[4];
                std::memcpy(sphere, &particle->pos.x, sizeof(float) * 2);
                sphere[3] = (float)radius;
                sphere[2] = particle->pos.z;
                MergePerpRectBoundsSphere(outSphere, sphere, sphere[3],
                    PerpRectBoundsDistance::PERP_UNROUNDED_XYZ);
            }
        }
        Vector worldCenter;
        TransformPerpBoundsCenter(m_NodeWorldXform,
            worldCenter, *reinterpret_cast<const Vector*>(outSphere));
        float worldSphere[4];
        std::memcpy(worldSphere, &worldCenter, sizeof(worldCenter));
        worldSphere[3] = outSphere[3];
        std::memcpy(outSphere, worldSphere, sizeof(worldSphere));
        return GR_OK;
    }

    // Outer +0xBC -> FUN_06235db0: FUN_06234ab0 (CGenericFXObjectBase::
    // SpawnListParticle), then seed the new tail's axis at +0x30.
    // A velocity within DAT_0624eb68 (~1.0e-6, per squared component) of +X gets axis
    // (0, 0, 1); any other gets (1, 0, 0).
    Genresult DACOM_API CFXPerpAppearance::SpawnParticle(const float* six, float age, float duration)
    {
        SpawnListParticle(&g_PoolPerp, six, age, duration);
        const float epsilon = PerpAxisParallelEpsilon();
        const double deltaX = (double)six[3] - 1.0f;
        const bool parallel = deltaX * deltaX <= epsilon &&
            (double)six[4] * six[4] <= epsilon &&
            (double)six[5] * six[5] <= epsilon;
        Vector* const axis = &reinterpret_cast<PooledPerpParticle*>(m_InstanceListTail)->axis;
        if (parallel)
        {
            *axis = {0.0f, 0.0f, 1.0f};
        }
        else
        {
            *axis = {1.0f, 0.0f, 0.0f};
        }
        return GR_OK;
    }

    // FUN_06233170 (node vtable 0x0624e8b0 +0x10; outer +0x18 thunk FUN_06235700): the
    // basic draw's shape, batch list 2, context DAT_06257aec, fill FUN_06233330. Returns 0
    // on every path.
    Genresult DACOM_API CFXPerpAppearance::DrawOrEnqueue()
    {
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        if (g_Defaults.useMaterialBatcher != 0)
        {
            EnqueueAppearanceToList(2, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!AlDrawContextBegin(g_PerpDrawContext, 4, vertCount, indexCount))
            return GR_OK;

        FillGeometry();

        // The rest is the same sequence as the outer +0xA0 body FUN_06235a60.
        EndBatchedDraw();
        return GR_OK;
    }

    // FUN_06235a40 (outer +0x9C): FUN_06240f50 on DAT_06257aec.
    Genresult DACOM_API CFXPerpAppearance::BeginBatchedDraw(unsigned long verts,
                                                          unsigned long indices)
    {
        return AlDrawContextBegin(g_PerpDrawContext, 4, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // FUN_06235a60 (outer +0xA0): the fill wrote node-local vertices, so the modelview is
    // camera * node. The immediate draw FUN_06233170 runs the same sequence inline.
    Genresult DACOM_API CFXPerpAppearance::EndBatchedDraw()
    {
        if (AlDrawContextEnd(g_PerpDrawContext) == 0)
            return GR_OK;
        ++g_DrawCounters[1];

        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->m_BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->m_BlendInfo[1]);

        void* const frameTexture = BitCast<void*>(m_Texture.m_Frame[0]);
        g_RenderPipeline->SetTextureStageTexture(0, frameTexture);

        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        const float* const view = (const float*)camera->GetViewTransform();
        Transform viewWorld;
        Shared3DMath()->MulTransform(viewWorld, *reinterpret_cast<const Transform*>(view),
                                   m_NodeWorldXform);
        Transform modelview;
        modelview = viewWorld;
        g_RenderPipeline->SetModelview(&modelview);

        AlDrawContextDraw(g_PerpDrawContext);
        return GR_OK;
    }

    // FUN_06235b40 (outer +0xA4).
    Genresult DACOM_API CFXPerpAppearance::FillBatchedGeometry()
    {
        FillGeometry();
        return GR_OK;
    }

    // FUN_06233330: Perp basis, camera fade, atlas and four-vertex list walk.
#pragma float_control(except, on, push)
    void CFXPerpAppearance::FillGeometry()
    {
        const float tinyLength = BitCast<float>(0x358637bdu);
        const float tinyAxisSquared = BitCast<float>(0x322bcc76u);
        const float facingCull = BitCast<float>(0x3f7c1c5cu);
        const float facingFade = BitCast<float>(0x3f5db3d7u);
        const float facingFadeScale = BitCast<float>(0x4106b33du);

        ++g_DrawCounters[5];
        PooledParticle* particle = m_InstanceListHead;
        const bool frameLookup = m_Texture.m_FrameCount != 1 && (m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0;
        const bool cameraFade = (m_Descriptor->m_Flags & APP_FLAG_VIEWING_ANGLE_FADE) != 0;
        Transform invNode;
        float inverseW;
        ComputeGeneralInverseTransform(m_NodeWorldXform,
                                       invNode, inverseW);
        float frameBlock[5];
        std::memcpy(frameBlock, m_Texture.m_Frame, sizeof(frameBlock));
        if ((m_Descriptor->m_Flags & APP_FLAG_FLIP_TEX_U) != 0)
        {
            std::uint32_t previous;
            std::memcpy(&previous, &frameBlock[3], sizeof(previous));
            frameBlock[3] = (float)LoadAppearanceScalar(frameBlock[1]);
            std::memcpy(&frameBlock[1], &previous, sizeof(previous));
        }
        if ((m_Descriptor->m_Flags & APP_FLAG_FLIP_TEX_V) != 0)
        {
            std::uint32_t previous;
            std::memcpy(&previous, &frameBlock[4], sizeof(previous));
            frameBlock[4] = (float)LoadAppearanceScalar(frameBlock[2]);
            std::memcpy(&frameBlock[2], &previous, sizeof(previous));
        }
        std::int32_t lastFrame = -1;
        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        Vector cameraPosition;
        cameraPosition = *camera->GetPosition();
        const float scale = (float)ForwardAppearanceSingleEval(
            m_Descriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);

        for (; particle != nullptr; particle = particle->next)
        {
            const float innerTime = (float)((double)particle->age * particle->invDuration);
            float alpha = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_SizeRamp, m_AppearanceOuterTime, innerTime);
            const double unroundedHalfSize = (ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale) * 0.5;
            const float halfSize = (float)unroundedHalfSize;
            // Only an ordered less-or-equal skips; unordered continues.
            if (unroundedHalfSize <= tinyLength || alpha <= tinyLength)
                continue;

            Vector* const axis = &reinterpret_cast<PooledPerpParticle*>(particle)->axis;
            Vector velocity;
            velocity = particle->vel;
            Vector previousAxis;
            previousAxis = *axis;
            const double velocitySquared = (((double)velocity.x * velocity.x) +
                ((double)velocity.z * velocity.z)) + ((double)velocity.y * velocity.y);
            const float roundedVelocitySquared = (float)velocitySquared;
            const std::int32_t velocityBits = BitCast<std::int32_t>(roundedVelocitySquared);
            const std::uint32_t velocityGuessBits = 0x5f3759df - (std::uint32_t)(velocityBits >> 1);
            const float velocityGuess = BitCast<float>(velocityGuessBits);
            const double velocityInverse = (1.5 - ((((double)velocityGuess * velocityGuess) *
                velocitySquared) * 0.5)) * velocityGuess;
            const double velocityLength = velocitySquared * velocityInverse;
            if (!(velocityLength <= tinyLength))
            {
                const double inverseLength = 1.0 / velocityLength;
                velocity.x = (float)((double)velocity.x * inverseLength);
                velocity.y = (float)((double)velocity.y * inverseLength);
                velocity.z = (float)((double)velocity.z * inverseLength);
            }
            else
            {
                velocity = {0.0f, 1.0f, 0.0f};
                const double differenceX = -(double)previousAxis.x;
                const double differenceY = 1.0 - previousAxis.y;
                const double differenceZ = -(double)previousAxis.z;
                if (differenceX * differenceX <= tinyAxisSquared &&
                    differenceY * differenceY <= tinyAxisSquared &&
                    differenceZ * differenceZ <= tinyAxisSquared)
                {
                    velocity.x = 1.0f;
                    velocity.y = 0.0f;
                }
            }
            Vector position;
            position = particle->pos;
            if (cameraFade)
            {
                Vector localCamera;
                Shared3DMath()->TransformXform(localCamera, invNode, cameraPosition);
                Vector toCamera;
                toCamera.x = (float)((double)localCamera.x - position.x);
                toCamera.y = (float)((double)localCamera.y - position.y);
                toCamera.z = (float)((double)localCamera.z - position.z);
                const double cameraSquared = (((double)toCamera.x * toCamera.x) +
                    ((double)toCamera.z * toCamera.z)) + ((double)toCamera.y * toCamera.y);
                const float roundedCameraSquared = (float)cameraSquared;
                const std::int32_t cameraBits = BitCast<std::int32_t>(roundedCameraSquared);
                const std::uint32_t cameraGuessBits = 0x5f3759df - (std::uint32_t)(cameraBits >> 1);
                const float cameraGuess = BitCast<float>(cameraGuessBits);
                const double cameraInverse = (1.5 - ((((double)cameraGuess * cameraGuess) *
                    cameraSquared) * 0.5)) * cameraGuess;
                const double cameraLength = cameraSquared * cameraInverse;
                if (!(cameraLength <= tinyLength))
                {
                    const double inverseLength = 1.0 / cameraLength;
                    toCamera.x = (float)((double)toCamera.x * inverseLength);
                    toCamera.y = (float)((double)toCamera.y * inverseLength);
                    toCamera.z = (float)((double)toCamera.z * inverseLength);
                }
                else
                {
                    toCamera = {0.0f, 1.0f, 0.0f};
                }
                const double dot = (((double)toCamera.x * velocity.x) +
                    ((double)toCamera.z * velocity.z)) + ((double)toCamera.y * velocity.y);
                const double unroundedFacing = 1.0 - std::fabs(dot);
                const float facing = (float)unroundedFacing;
                // Only an ordered greater skips, tested on the unrounded value.
                if (unroundedFacing > facingCull)
                    continue;
                if (facing > facingFade)
                {
                    const double fade = ((double)facingCull - facing) * facingFadeScale;
                    alpha = (float)(((double)alpha * fade) * fade);
                }
                if (alpha <= tinyLength)
                    continue;
            }
            const unsigned long packedColor = ForwardAppearanceColorEval(
                m_Descriptor->m_ColorRamp, m_AppearanceOuterTime, innerTime);
            const std::int64_t alphaInteger = (std::int64_t)((double)alpha * 255.0f);
            const unsigned long diffuse = packedColor | ((unsigned long)alphaInteger << 24);
            if (frameLookup)
            {
                const double framePosition = ForwardAppearanceSingleEval(
                    m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, innerTime);
                const std::int32_t frameCountMinusOne = (std::int32_t)(m_Texture.m_FrameCount - 1u);
                const std::int64_t frameInteger = (std::int64_t)(framePosition * frameCountMinusOne);
                const std::int32_t frame = (std::int32_t)frameInteger;
                if (frame != lastFrame)
                {
                    lastFrame = frame;
                    m_Texture.LookupFrame(frame, frameBlock);
                    if ((m_Descriptor->m_Flags & APP_FLAG_FLIP_TEX_U) != 0)
                    {
                        std::uint32_t previous;
                        std::memcpy(&previous, &frameBlock[1], sizeof(previous));
                        frameBlock[1] = (float)LoadAppearanceScalar(frameBlock[3]);
                        std::memcpy(&frameBlock[3], &previous, sizeof(previous));
                    }
                    if ((m_Descriptor->m_Flags & APP_FLAG_FLIP_TEX_V) != 0)
                    {
                        std::uint32_t previous;
                        std::memcpy(&previous, &frameBlock[2], sizeof(previous));
                        frameBlock[2] = (float)LoadAppearanceScalar(frameBlock[4]);
                        std::memcpy(&frameBlock[4], &previous, sizeof(previous));
                    }
                }
            }
            const float normalX = (float)(((double)velocity.z * previousAxis.y) -
                ((double)velocity.y * previousAxis.z));
            const float normalY = (float)(((double)previousAxis.z * velocity.x) -
                ((double)velocity.z * previousAxis.x));
            const float normalZ = (float)(((double)velocity.y * previousAxis.x) -
                ((double)previousAxis.y * velocity.x));
            const float normalSquared = (float)((((double)normalX * normalX) +
                ((double)normalZ * normalZ)) + ((double)normalY * normalY));
            const std::int32_t normalBits = BitCast<std::int32_t>(normalSquared);
            const std::uint32_t normalGuessBits = 0x5f3759df - (std::uint32_t)(normalBits >> 1);
            const float normalGuess = BitCast<float>(normalGuessBits);
            const double normalInverse = (1.5 - ((((double)normalGuess * normalGuess) *
                normalSquared) * 0.5)) * normalGuess;
            const double normalizedX = (double)normalX * normalInverse;
            const float normalizedY = (float)((double)normalY * normalInverse);
            const double unroundedNormalizedZ = (double)normalZ * normalInverse;
            const float normalizedZ = (float)unroundedNormalizedZ;
            Vector newAxis;
            newAxis.x = (float)((unroundedNormalizedZ * velocity.y) -
                ((double)normalizedY * velocity.z));
            newAxis.y = (float)(((double)velocity.z * normalizedX) -
                ((double)normalizedZ * velocity.x));
            newAxis.z = (float)(((double)normalizedY * velocity.x) -
                ((double)velocity.y * normalizedX));
            *axis = newAxis;
            const float scaledNormalX = (float)(normalizedX * halfSize);
            const float scaledNormalY = (float)((double)normalizedY * halfSize);
            const float scaledNormalZ = (float)((double)normalizedZ * halfSize);
            const float scaledAxisX = (float)((double)newAxis.x * halfSize);
            const float scaledAxisY = (float)((double)newAxis.y * halfSize);
            const double unroundedScaledAxisZ = (double)newAxis.z * halfSize;
            const float scaledAxisZ = (float)unroundedScaledAxisZ;
            const float sumX = (float)((double)scaledAxisX + scaledNormalX);
            const float sumY = (float)((double)scaledAxisY + scaledNormalY);
            const float sumZ = (float)(unroundedScaledAxisZ + scaledNormalZ);
            const double differenceX = (double)scaledAxisX - scaledNormalX;
            const double differenceY = (double)scaledAxisY - scaledNormalY;
            const double differenceZ = (double)scaledAxisZ - scaledNormalZ;
            AlDrawContext& context = g_PerpDrawContext;
            const double v0 = frameBlock[2];
            const double u1 = frameBlock[3];
            unsigned short indexA;
            if ((long)context.vertCount > (long)context.requestedVerts)
                indexA = (unsigned short)context.requestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.lockedVerts;
                vertex->diffuse = diffuse;
                vertex->x = (float)(differenceX + position.x);
                vertex->y = (float)(differenceY + position.y);
                vertex->z = (float)(differenceZ + position.z);
                vertex->u = (float)u1;
                vertex->v = (float)v0;
                context.lockedVerts = vertex + 1;
                indexA = context.vertCount;
                context.vertCount = (unsigned short)(context.vertCount + 1);
            }
            const double vertexBY = (double)position.y - sumY;
            const float vertexBZ = (float)((double)position.z - sumZ);
            unsigned short indexB;
            if ((long)context.vertCount > (long)context.requestedVerts)
                indexB = (unsigned short)context.requestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.lockedVerts;
                vertex->z = vertexBZ;
                BitCopy(vertex->u, frameBlock[1]);
                vertex->x = (float)((double)position.x - sumX);
                vertex->diffuse = diffuse;
                BitCopy(vertex->v, frameBlock[2]);
                vertex->y = (float)vertexBY;
                context.lockedVerts = vertex + 1;
                indexB = context.vertCount;
                context.vertCount = (unsigned short)(context.vertCount + 1);
            }
            const double vertexCY = (double)sumY + position.y;
            const float vertexCZ = (float)((double)sumZ + position.z);
            unsigned short indexC;
            if ((long)context.vertCount > (long)context.requestedVerts)
                indexC = (unsigned short)context.requestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.lockedVerts;
                vertex->z = vertexCZ;
                BitCopy(vertex->u, frameBlock[3]);
                vertex->x = (float)((double)sumX + position.x);
                vertex->diffuse = diffuse;
                BitCopy(vertex->v, frameBlock[4]);
                vertex->y = (float)vertexCY;
                context.lockedVerts = vertex + 1;
                indexC = context.vertCount;
                context.vertCount = (unsigned short)(context.vertCount + 1);
            }
            unsigned short indexD;
            if ((long)context.vertCount > (long)context.requestedVerts)
                indexD = (unsigned short)context.requestedVerts;
            else
            {
                AlchemyVertex vertex;
                vertex.v = frameBlock[4];
                vertex.u = frameBlock[1];
                vertex.diffuse = diffuse;
                vertex.z = (float)((double)position.z - differenceZ);
                vertex.y = (float)((double)position.y - differenceY);
                vertex.x = (float)((double)position.x - differenceX);
                AlchemyVertex* const out = context.lockedVerts;
                *out = vertex;
                context.lockedVerts = out + 1;
                indexD = context.vertCount;
                context.vertCount = (unsigned short)(context.vertCount + 1);
            }
            StoreQuadIndices(context, indexA, indexB, indexC, indexD);

        }
    }
#pragma float_control(pop)

    CFXOrientedAppearance::CFXOrientedAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &ORIENTED_CLASS)
    {
    }

    void CFXOrientedAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildOrientedDescriptorRamps);
    }

    // LAB_0622e950: four vertices per node-local particle.
    Genresult DACOM_API CFXOrientedAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount << 2;
        return GR_OK;
    }

    // LAB_0622e970: six indices per node-local particle.
    Genresult DACOM_API CFXOrientedAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * 6;
        return GR_OK;
    }

    // FUN_0622bbc0: as basic's clone.
    Genresult DACOM_API CFXOrientedAppearance::CloneNode(IDAComponent** out)
    {
        CFXOrientedAppearance* const node = new (std::nothrow) CFXOrientedAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        // Retail reloads the prototype cache after initialization callbacks.
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    CFXOrientedAppearance::~CFXOrientedAppearance()
    {
    }

    // Outer +0x14 -> FUN_0622c3d0: the basic update body (CFXBasicAppearance::UpdateNode).
    Genresult DACOM_API CFXOrientedAppearance::UpdateNode(float dt)
    {
        g_OrientedDrawContext.Field_0xA = 0;
        g_OrientedDrawContext.primCount = 0;
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        const FXTextureKey key = {"???", m_Descriptor->m_TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.m_Handle == -1)
            m_Texture.Resolve();
        if ((m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) != 0)
        {
            const float position = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_CommonTexFrameRamp, m_AppearanceOuterTime, m_Age);
            if (m_Texture.m_FrameCount != 1 && m_Texture.m_Handle != -1)
            {
                const std::uint32_t span = m_Texture.m_FrameCount - 1u;
                const std::int64_t frame = (std::int64_t)((double)span * position);
                g_TextureLibrary->GetFrame(m_Texture.m_Handle,
                    (int)frame, reinterpret_cast<unsigned long*>(m_Texture.m_Frame));
            }
        }
        else if (m_Texture.m_FrameCount != 1)
            m_Texture.Advance(dt);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolOriented, dt);
        return GR_OK;
    }

    // Outer +0x8C -> FUN_0622eca0 -> FUN_0622bed0: rect's FUN_06238280 with the oriented
    // max (C > B ? C : B; differs from rect only for NaN), the peeled tail pass at t0 and
    // math engine DAT_06257ac0.
    Genresult DACOM_API CFXOrientedAppearance::GetBoundingSphere(float* outSphere)
    {
        const PooledParticle* const head = m_InstanceListHead;
        if (head == nullptr)
            return GR_GENERIC;
        const float scale = (float)ForwardAppearanceSingleEval(
            m_Descriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);
        float firstOuterTime;
        firstOuterTime = m_AppearanceOuterTime;
        const float firstInnerTime = (float)((double)head->invDuration * head->age);
        const float firstPrimary = (float)(ForwardAppearanceSingleEval(
            m_Descriptor->m_PrimarySizeRamp, firstOuterTime, firstInnerTime) * scale);
        const float firstB = (float)ForwardAppearanceSingleEval(
            m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, firstInnerTime);
        const double firstC = ForwardAppearanceSingleEval(
            m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, firstInnerTime);
        const double firstSide = firstC > (double)firstB ? firstC : firstB;
        const double firstRadius = firstSide * firstPrimary;
        std::memcpy(outSphere, &head->pos.x, sizeof(float) * 2);
        outSphere[3] = (float)firstRadius;
        outSphere[2] = head->pos.z;
        const PooledParticle* const tail = m_InstanceListTail;
        if (head != tail)
        {
            const float tailInnerTime = (float)((double)head->invDuration * head->age);
            const float tailPrimary = (float)(ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, tailInnerTime) * scale);
            const float tailB = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, tailInnerTime);
            const double tailC = ForwardAppearanceSingleEval(
                m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, tailInnerTime);
            const double tailSide = tailC > (double)tailB ? tailC : tailB;
            const double tailRadius = tailSide * tailPrimary;
            float tailSphere[4];
            std::memcpy(tailSphere, &tail->pos.x, sizeof(float) * 2);
            tailSphere[3] = (float)tailRadius;
            tailSphere[2] = tail->pos.z;
            MergePerpRectBoundsSphere(outSphere, tailSphere, tailSphere[3],
                PerpRectBoundsDistance::RECT_ROUNDED_YZX);
            const PooledParticle* particle = head->next;
            for (; particle != tail; particle = particle->next)
            {
                const float innerTime = (float)((double)particle->invDuration * particle->age);
                const float primary = (float)(ForwardAppearanceSingleEval(
                    m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale);
                const float b = (float)ForwardAppearanceSingleEval(
                    m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, innerTime);
                const double c = ForwardAppearanceSingleEval(
                    m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, innerTime);
                const double side = c > (double)b ? c : b;
                const double radius = side * primary;
                float sphere[4];
                std::memcpy(sphere, &particle->pos.x, sizeof(float) * 2);
                sphere[3] = (float)radius;
                sphere[2] = particle->pos.z;
                MergePerpRectBoundsSphere(outSphere, sphere, sphere[3],
                    PerpRectBoundsDistance::RECT_ROUNDED_YZX);
            }
        }
        Vector worldCenter;
        TransformOrientedBoundsCenter(m_NodeWorldXform,
            worldCenter, *reinterpret_cast<const Vector*>(outSphere));
        float worldSphere[4];
        std::memcpy(worldSphere, &worldCenter, sizeof(worldCenter));
        worldSphere[3] = outSphere[3];
        std::memcpy(outSphere, worldSphere, sizeof(worldSphere));
        return GR_OK;
    }

    // Outer +0xBC -> FUN_0622ee90 -> FUN_0622bd80. See
    // CGenericFXObjectBase::SpawnListParticle.
    Genresult DACOM_API CFXOrientedAppearance::SpawnParticle(const float* six, float age, float duration)
    {
        SpawnListParticle(&g_PoolOriented, six, age, duration);
        return GR_OK;
    }

    // FUN_0622c500, __stdcall on the node: the draw and fill in one, with no batcher
    // branch; g_DrawCounters[6] is bumped before the empty test. Particles with Alpha == 0
    // or an ordered size < 1e-11 (0x2d2febff) are skipped. The per-particle frame comes
    // from m_LocalTransform (+0x8c, unchecked as in retail). Camera fade (flag 0x40):
    // F = 1 - |N . D| with N = col0 x col1 of the frame and D the unit vector to the
    // camera (length summed x, z, y; |D| <= 1e-6 gives (0,1,0)); F > 0.98481 skips,
    // F > 0.866025 scales Alpha by ((0.98481 - F) * 8.41883)^2. The last vertex goes
    // through FUN_06208a40.
    #pragma float_control(except, on, push)
    Genresult DACOM_API CFXOrientedAppearance::DrawOrEnqueue()
    {
        const float tinyScale = BitCast<float>(0x2d2febffu);
        const float tinyLength = BitCast<float>(0x358637bdu);
        const float facingCull = BitCast<float>(0x3f7c1c5cu);
        const float facingFade = BitCast<float>(0x3f5db3d7u);
        const float facingFadeScale = BitCast<float>(0x4106b33du);
        ++g_DrawCounters[6];
        const PooledParticle* particle = m_InstanceListHead;
        if (particle == nullptr)
            return GR_OK;
        const bool frameLookup = m_Texture.m_FrameCount != 1 && (m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0;
        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!AlDrawContextBegin(g_OrientedDrawContext, 4, vertCount, indexCount))
            return GR_OK;
        const bool cameraFade = (m_Descriptor->m_Flags & APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE) != 0;
        Transform inverseNode;
        Vector cameraPosition;
        if (cameraFade)
        {
            Transform inverseTemporary;
            float inverseW;
            ComputeGeneralInverseTransform(m_NodeWorldXform,
                inverseTemporary, inverseW);
            inverseNode = inverseTemporary;
            ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
            cameraPosition = *camera->GetPosition();
        }
        float frameBlock[5];
        std::memcpy(frameBlock, m_Texture.m_Frame, sizeof(frameBlock));
        const CAppearanceRampDescriptor* const initialDescriptor = m_Descriptor;
        FlipBasicAppearanceFrame(initialDescriptor->m_Flags, frameBlock);
        const float scale = (float)ForwardAppearanceSingleEval(
            initialDescriptor->m_EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);
        std::int32_t lastFrame = -1;
        for (; particle != nullptr; particle = particle->next)
        {
            const float innerTime = (float)((double)particle->invDuration * particle->age);
            float alpha = (float)ForwardAppearanceSingleEval(
                m_Descriptor->m_SizeRamp, m_AppearanceOuterTime, innerTime);
            const float sizeScale = (float)(ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale);
            const float height = (float)(ForwardAppearanceSingleEval(
                m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, innerTime) * sizeScale);
            const float width = (float)(ForwardAppearanceSingleEval(
                m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, innerTime) * sizeScale);
            if (!IsNonzeroParticleField(alpha))
                continue;
            if (sizeScale < tinyScale)
                continue;
            float position[3];
            std::memcpy(position, &particle->pos.x, sizeof(position));
            Transform m;
            if ((unsigned char)m_Descriptor->m_LocalTransform->IsIdentity() == 0)
            {
                m_Descriptor->m_LocalTransform->Evaluate(m_AppearanceOuterTime, innerTime, &m);
                position[0] = (float)((double)m.translation.x + position[0]);
                position[1] = (float)((double)position[1] + m.translation.y);
                position[2] = (float)((double)position[2] + m.translation.z);
            }
            else
            {
                FillIdentity3X3(&m.rotation);
                m.translation = {0.0f, 0.0f, 0.0f};
            }
            if (cameraFade)
            {
                const double b1 = LoadAppearanceScalar(m.rotation.e[0][1]);
                const double b4 = LoadAppearanceScalar(m.rotation.e[1][1]);
                const double b7 = LoadAppearanceScalar(m.rotation.e[2][1]);
                const float a0 = (float)LoadAppearanceScalar(m.rotation.e[0][0]);
                const float a3 = (float)LoadAppearanceScalar(m.rotation.e[1][0]);
                const double a6 = LoadAppearanceScalar(m.rotation.e[2][0]);
                const float normalX = (float)((double)a3 * b7 - a6 * b4);
                const float normalY = (float)(a6 * b1 - b7 * a0);
                const float normalZ = (float)(b4 * a0 - (double)a3 * b1);
                Vector localCamera;
                TransformOrientedBoundsCenter(inverseNode, localCamera, cameraPosition);
                float direction[3];
                direction[2] = (float)((double)localCamera.z - position[2]);
                direction[1] = (float)((double)localCamera.y - position[1]);
                direction[0] = (float)((double)localCamera.x - position[0]);
                const double squareX = (double)direction[0] * direction[0];
                const double squareZ = (double)direction[2] * direction[2];
                const double sumXz = squareX + squareZ;
                const double squareY = (double)direction[1] * direction[1];
                const double lengthSquared = sumXz + squareY;
                const float seedInput = (float)lengthSquared;
                const std::int32_t lengthBits = BitCast<std::int32_t>(seedInput);
                const std::uint32_t guessBits = 0x5f3759df - (std::uint32_t)(lengthBits >> 1);
                const float guess = BitCast<float>(guessBits);
                const double inverseLength = (1.5 - ((((double)guess * guess) * lengthSquared) * 0.5)) * guess;
                const double length = inverseLength * lengthSquared;
                if (!(length <= tinyLength))
                {
                    const double inverseDistance = 1.0 / length;
                    direction[0] = (float)((double)direction[0] * inverseDistance);
                    direction[1] = (float)((double)direction[1] * inverseDistance);
                    direction[2] = (float)((double)direction[2] * inverseDistance);
                }
                else
                {
                    direction[0] = 0.0f;
                    direction[1] = 1.0f;
                    direction[2] = 0.0f;
                }
                const double dotX = (double)normalX * direction[0];
                const double dotZ = (double)direction[2] * normalZ;
                const double sumXzDot = dotX + dotZ;
                const double dotY = (double)direction[1] * normalY;
                const double facingValue = 1.0 - std::fabs(sumXzDot + dotY);
                const float facing = (float)facingValue;
                if (facingValue > facingCull)
                    continue;
                if (facing > facingFade)
                {
                    const double fade = ((double)facingCull - facing) * facingFadeScale;
                    alpha = (float)(((double)alpha * fade) * fade);
                }
                if (!IsNonzeroParticleField(alpha))
                    continue;
            }
            const unsigned long color = ForwardAppearanceColorEval(
                m_Descriptor->m_ColorRamp, m_AppearanceOuterTime, innerTime);
            const std::int64_t alphaInteger = (std::int64_t)((double)alpha * 255.0);
            const unsigned long diffuse = color | ((std::uint32_t)alphaInteger << 24);
            if (frameLookup)
            {
                const double framePosition = ForwardAppearanceSingleEval(
                    m_Descriptor->m_FrameRamp, m_AppearanceOuterTime, innerTime);
                const std::uint32_t countBits = m_Texture.m_FrameCount - 1u;
                std::int32_t signedCount;
                signedCount = (int)countBits;
                const std::int64_t frameInteger = (std::int64_t)(framePosition * signedCount);
                const std::int32_t frame = (std::int32_t)frameInteger;
                if (frame != lastFrame)
                {
                    lastFrame = frame;
                    m_Texture.LookupFrame(frame, frameBlock);
                    const CAppearanceRampDescriptor* const frameDescriptor = m_Descriptor;
                    if ((frameDescriptor->m_Flags & APP_FLAG_FLIP_TEX_U) != 0)
                    {
                        std::uint32_t previous;
                        std::memcpy(&previous, &frameBlock[1], sizeof(previous));
                        frameBlock[1] = (float)LoadAppearanceScalar(frameBlock[3]);
                        std::memcpy(&frameBlock[3], &previous, sizeof(previous));
                    }
                    if ((frameDescriptor->m_Flags & APP_FLAG_FLIP_TEX_V) != 0)
                    {
                        std::uint32_t previous;
                        std::memcpy(&previous, &frameBlock[2], sizeof(previous));
                        frameBlock[2] = (float)LoadAppearanceScalar(frameBlock[4]);
                        std::memcpy(&frameBlock[4], &previous, sizeof(previous));
                    }
                }
            }
            float a[3];
            float b[3];
            a[2] = (float)((double)m.rotation.e[2][0] * width);
            a[1] = (float)((double)m.rotation.e[1][0] * width);
            a[0] = (float)((double)m.rotation.e[0][0] * width);
            b[2] = (float)((double)m.rotation.e[2][1] * height);
            b[1] = (float)((double)m.rotation.e[1][1] * height);
            b[0] = (float)((double)m.rotation.e[0][1] * height);
            float minusA[3];
            float plusA[3];
            float corners[4][3];
            for (int axis = 2; axis >= 0; --axis)
                minusA[axis] = (float)((double)position[axis] - a[axis]);
            for (int axis = 2; axis >= 0; --axis)
                corners[3][axis] = (float)((double)minusA[axis] - b[axis]);
            for (int axis = 2; axis >= 0; --axis)
                plusA[axis] = (float)((double)a[axis] + position[axis]);
            for (int axis = 2; axis >= 0; --axis)
                corners[2][axis] = (float)((double)plusA[axis] - b[axis]);
            for (int axis = 2; axis >= 0; --axis)
                minusA[axis] = (float)((double)position[axis] - a[axis]);
            for (int axis = 2; axis >= 0; --axis)
                corners[1][axis] = (float)((double)minusA[axis] + b[axis]);
            for (int axis = 2; axis >= 0; --axis)
                plusA[axis] = (float)((double)a[axis] + position[axis]);
            for (int axis = 2; axis >= 0; --axis)
                corners[0][axis] = (float)((double)plusA[axis] + b[axis]);
            unsigned short indices[4];
            for (unsigned long corner = 0; corner < 4; ++corner)
            {
                double y = 0.0;
                double z = 0.0;
                double u = 0.0;
                double v = 0.0;
                if (corner == 0)
                {
                    v = LoadAppearanceScalar(frameBlock[2]);
                    u = LoadAppearanceScalar(frameBlock[3]);
                    z = LoadAppearanceScalar(corners[0][2]);
                    y = LoadAppearanceScalar(corners[0][1]);
                }
                else if (corner != 3)
                    y = LoadAppearanceScalar(corners[corner][1]);
                const long count = g_OrientedDrawContext.vertCount;
                indices[corner] = (unsigned short)g_OrientedDrawContext.requestedVerts;
                if (count > (long)g_OrientedDrawContext.requestedVerts)
                    continue;
                AlchemyVertex* const vertex = g_OrientedDrawContext.lockedVerts;
                if (corner == 0)
                {
                    vertex->x = (float)LoadAppearanceScalar(corners[0][0]);
                    vertex->diffuse = diffuse;
                    vertex->y = (float)y;
                    vertex->z = (float)z;
                    vertex->u = (float)u;
                    vertex->v = (float)v;
                }
                else if (corner != 3)
                {
                    vertex->z = corners[corner][2];
                    vertex->x = (float)LoadAppearanceScalar(corners[corner][0]);
                    BitCopy(vertex->u, frameBlock[corner == 1 ? 1 : 3]);
                    vertex->y = (float)y;
                    vertex->diffuse = diffuse;
                    BitCopy(vertex->v, frameBlock[corner == 1 ? 2 : 4]);
                }
                else
                {
                    float values[5];
                    values[4] = (float)LoadAppearanceScalar(frameBlock[4]);
                    values[3] = (float)LoadAppearanceScalar(frameBlock[1]);
                    values[2] = (float)LoadAppearanceScalar(corners[3][2]);
                    values[1] = (float)LoadAppearanceScalar(corners[3][1]);
                    values[0] = (float)LoadAppearanceScalar(corners[3][0]);
                    vertex->x = values[0];
                    vertex->y = values[1];
                    vertex->z = values[2];
                    vertex->diffuse = diffuse;
                    vertex->u = values[3];
                    vertex->v = values[4];
                }
                indices[corner] = (unsigned short)count;
                g_OrientedDrawContext.lockedVerts = vertex + 1;
                ++g_OrientedDrawContext.vertCount;
            }
            StoreQuadIndices(g_OrientedDrawContext, indices[0], indices[1], indices[2], indices[3]);
        }
        if (AlDrawContextEnd(g_OrientedDrawContext) == 0)
            return GR_OK;
        ++g_DrawCounters[1];
        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->m_BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->m_BlendInfo[1]);
        void* const frameTexture = BitCast<void*>(m_Texture.m_Frame[0]);
        g_RenderPipeline->SetTextureStageTexture(0, frameTexture);
        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        Transform viewWorld;
        ComposeTransform(&viewWorld, camera->GetViewTransform(), m_NodeWorldXform);
        g_RenderPipeline->SetModelview(&viewWorld);
        AlDrawContextDraw(g_OrientedDrawContext);
        return GR_OK;
    }
    #pragma float_control(pop)
    // Node ctor FUN_0620f4e0: +0xec identity (1.0 at +0xec / +0xfc / +0x10c, the rest 0),
    // +0x11c = 0.05 (0x3d4ccccd), +0x120..+0x12c = 0.
    CFLDustAppearance::CFLDustAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &DUST_CLASS),
          m_LastDt(BitCast<float>(0x3d4ccccdu)), m_LastCameraStep(0.0f)
    {
        FillIdentity3X3(&m_ViewXform.rotation);
        m_ViewXform.translation = {0.0f, 0.0f, 0.0f};
        m_LastCameraPos = {0.0f, 0.0f, 0.0f};
    }

    // FUN_0620f6b0: the set FUN_0620ef80 (perp's builder, cached at node+0xe8).
    void CFLDustAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildPerpDescriptorRamps);
    }

    // FUN_062125e0: outer +0xf0 is the node's own live-instance count.
    Genresult DACOM_API CFLDustAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount << 2;
        return GR_OK;
    }

    // FUN_06212600: the same count contributes six indices per dust particle.
    Genresult DACOM_API CFLDustAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * 6;
        return GR_OK;
    }

    // FUN_0620f600: as basic's clone, with the set cache at +0xe8.
    Genresult DACOM_API CFLDustAppearance::CloneNode(IDAComponent** out)
    {
        CFLDustAppearance* const node = new (std::nothrow) CFLDustAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // FUN_0620fb70, reached through outer +0x14 FUN_06212220: the basic update with Dt also
    // stored at node+0x11c; field walk FUN_062114c0, integrate FUN_06211600 (Age <= Duration
    // or NaN keeps a particle).
#pragma float_control(except, on, push)
    Genresult DACOM_API CFLDustAppearance::UpdateNode(float dt)
    {
        // The initial retail FLD precedes both counter stores. A float is exact
        // in double; this native spill keeps the load and later float store apart.
        volatile double pendingDt = (double)dt;
        volatile unsigned short& vertCounter = g_DustDrawContext.Field_0xA;
        volatile unsigned short& indexCounter = g_DustDrawContext.primCount;
        vertCounter = 0;
        indexCounter = 0;
        const double storedDt = pendingDt;
        StoreAlchemyFpuFloat(m_LastDt, storedDt);
        const double nextAge = (double)dt + m_Age;
        StoreAlchemyFpuFloat(m_Age, nextAge);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;

        FXTextureKey key;
        key.name = g_TexNameUnknown;
        key.crc = m_Descriptor->m_TextureCRC;
        m_Texture.SetTexture(&key);
        if (m_Texture.m_Handle == -1)
            m_Texture.Resolve();
        if ((m_Descriptor->m_Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == APP_FLAG_USE_COMMON_TEX_FRAME)
        {
            // Texture callbacks can publish a different live descriptor.
            const double positionValue = ForwardAppearanceSingleEval(
                m_Descriptor->m_AxisOverrideRamp, m_AppearanceOuterTime, m_Age);
            float position;
            StoreAlchemyFpuFloat(position, positionValue);
            const int frameCount = m_Texture.m_FrameCount;
            if (frameCount != 1)
            {
                const int handle = m_Texture.m_Handle;
                if (handle != -1)
                {
                    const unsigned long span = (unsigned long)frameCount - 1;
                    const std::int64_t spanWide = (std::int64_t)span;
                    const double wideSpan = ComputeAlchemyFpuWideInteger(spanWide);
                    ITextureLibrary2* const volatile& librarySlot = g_TextureLibrary;
                    ITextureLibrary2* const library = librarySlot;
                    const std::int64_t frame = ConvertAlchemyFpuInteger(wideSpan * position);
                    library->GetFrame(handle, (int)frame,
                                      reinterpret_cast<unsigned long*>(m_Texture.m_Frame));
                }
            }
        }
        else if (m_Texture.m_FrameCount != 1)
        {
            m_Texture.Advance(dt);
        }
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolDust, dt);
        return GR_OK;
    }
#pragma float_control(pop)

    // FUN_0620f830: the basic bounds body (CFXBasicAppearance::GetBoundingSphere) with no
    // Appearance_LODCurve scale, the radius being the +0x78 ramp alone. As in perp, the
    // peeled tail merge evaluates the head's t (retail).
    Genresult DACOM_API CFLDustAppearance::GetBoundingSphere(float* outSphere)
    {
        const PooledParticle* const head = m_InstanceListHead;
        if (head == nullptr)
            return GR_GENERIC;
        const float firstInnerTime = (float)((double)head->invDuration * head->age);
        const double firstRadius = ForwardAppearanceSingleEval(
            m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, firstInnerTime);
        std::memcpy(outSphere, &head->pos.x, sizeof(float) * 2);
        outSphere[3] = (float)firstRadius;
        outSphere[2] = head->pos.z;
        const PooledParticle* const tail = m_InstanceListTail;
        if (head != tail)
        {
            const float tailInnerTime = (float)((double)head->invDuration * head->age);
            const double tailRadius = ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, tailInnerTime);
            float tailSphere[4];
            std::memcpy(tailSphere, &tail->pos.x, sizeof(float) * 2);
            tailSphere[3] = (float)tailRadius;
            tailSphere[2] = tail->pos.z;
            MergePerpRectBoundsSphere(outSphere, tailSphere, tailSphere[3],
                PerpRectBoundsDistance::PERP_UNROUNDED_XYZ);
            const PooledParticle* particle = head->next;
            for (; particle != tail; particle = particle->next)
            {
                const float innerTime = (float)((double)particle->invDuration * particle->age);
                const double radius = ForwardAppearanceSingleEval(
                    m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime);
                float sphere[4];
                std::memcpy(sphere, &particle->pos.x, sizeof(float) * 2);
                sphere[3] = (float)radius;
                sphere[2] = particle->pos.z;
                MergePerpRectBoundsSphere(outSphere, sphere, sphere[3],
                    PerpRectBoundsDistance::PERP_UNROUNDED_XYZ);
            }
        }
        Vector worldCenter;
        TransformPerpBoundsCenter(m_NodeWorldXform,
            worldCenter, *reinterpret_cast<const Vector*>(outSphere));
        float worldSphere[4];
        std::memcpy(worldSphere, &worldCenter, sizeof(worldCenter));
        worldSphere[3] = outSphere[3];
        std::memcpy(outSphere, worldSphere, sizeof(worldSphere));
        return GR_OK;
    }

    // FUN_06212700: a full pool (DAT_062579b4 == 0) first evicts the oldest particle
    // (FUN_062121d0); then FUN_06211440 spawns, and the tail's +0x30 gets the spawn point
    // in camera space (node+0xec). A failed allocation stores through null in retail and
    // does here too.
    Genresult DACOM_API CFLDustAppearance::SpawnParticle(const float* six, float age, float duration)
    {
        if (g_PoolDust.freeCount == 0)
            EvictOldestListParticle(&g_PoolDust);

        PooledParticle* particle = static_cast<PooledParticle*>(AllocPoolItem(&g_PoolDust));
        if (particle != nullptr)
        {
            particle->pos = {six[0], six[1], six[2]};
            particle->vel = {six[3], six[4], six[5]};
            particle->appearance = this;
            particle->age = age;
            particle->duration = duration;
            particle->invDuration = 1.0f / duration;
            ++m_LiveInstanceCount;
        }
        AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);

        float* lastViewPos = &reinterpret_cast<PooledDustParticle*>(m_InstanceListTail)->lastViewPos.x;
        CameraSpacePoint(&m_ViewXform, six, lastViewPos);
        return GR_OK;
    }

    // FUN_0620fcb0, reached through outer +0x18 FUN_06212240: draw and fill in one; the
    // camera-space ViewWorld is kept at node+0xec. Fade by how far the camera moved since
    // the last draw, per unit of Dt (node+0x11c): v < 100 (ordered) 1 - (1 - v/100)^2,
    // v < 1200 1 - ((v - 100)/1100)^2, else or unordered 0; a change of more than 20
    // against the last step (node+0x12c) fades out by 35 (.data DAT_062559fc / 06255a00 /
    // 06255a04 / 06255a08, read-only). Streaks run from the particle's previous camera
    // position (P+0x30, updated for every particle, drawn or not); DAT_062579cc, a .data
    // byte 0 with one reader, would switch to the camera step. The tail stores the camera
    // position (node+0x120) and step length (node+0x12c) even when nothing was drawn.
    namespace
    {
    }

#pragma optimize("", off)
#pragma float_control(except, on, push)
#pragma intrinsic(sqrt)
    Genresult DACOM_API CFLDustAppearance::DrawOrEnqueue()
    {
        const float FADE_NEAR = BitCast<float>(0x42c80000u);    // 100
        const float FADE_FAR = BitCast<float>(0x44960000u);     // 1200
        const float JERK_LOW = BitCast<float>(0x41a00000u);     // 20
        const float JERK_HIGH = BitCast<float>(0x420c0000u);    // 35
        const float STREAK_SCALE = BitCast<float>(0x3d0f5c29u); // 0.035
        const float STREAK_MAX = BitCast<float>(0x42c80000u);   // 100
        const float TAIL_SCALE = BitCast<float>(0x3f266666u);   // 0.65
        const float HEAD_SCALE = BitCast<float>(0x3fc4ec4fu);   // 1.53846
        const float MIN_ALPHA = BitCast<float>(0x3c23d70au);    // 0.01

        ++g_DrawCounters[8];
        PooledParticle* particle = m_InstanceListHead;
        if (particle == nullptr)
            return GR_OK;

        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        const Transform* cameraView = camera->GetViewTransform();
        ComposeTransform(&m_ViewXform, cameraView, m_NodeWorldXform);

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);

        Vector cameraPos;
        ICamera* const positionCamera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        cameraPos = *positionCamera->GetPosition();
        Vector cameraDelta;
        StoreAlchemyFpuFloat(cameraDelta.x, (double)cameraPos.x - m_LastCameraPos.x);
        StoreAlchemyFpuFloat(cameraDelta.y, (double)cameraPos.y - m_LastCameraPos.y);
        StoreAlchemyFpuFloat(cameraDelta.z, (double)cameraPos.z - m_LastCameraPos.z);
        Vector step;
        Shared3DMath()->TransformMatrix(step,
            cameraView->rotation,
            cameraDelta);
        const double squareX = (double)step.x * step.x;
        const double squareY = (double)step.y * step.y;
        const double sumXy = squareX + squareY;
        const double squareZ = (double)step.z * step.z;
        const double lengthSquared = sumXy + squareZ;
        const double length = ComputeAlchemyFpuSquareRoot(lengthSquared);
        float stepLen;
        StoreAlchemyFpuFloat(stepLen, (length));
        // Kept on the FPU stack in retail (the length is stored, the quotient never
        // spilled), hence double here.
        const double speed = length / m_LastDt;
        float fade = 0.0f;
        if (speed < FADE_NEAR)
        {
            const double rise = 1.0 - speed / FADE_NEAR;
            StoreAlchemyFpuFloat(fade, (1.0 - rise * rise));
        }
        else if (speed < FADE_FAR)
        {
            const double fall = (speed - FADE_NEAR) / (FADE_FAR - FADE_NEAR);
            StoreAlchemyFpuFloat(fade, (1.0f - fall * fall));
        }
        else
        {
            fade = 0.0f;
        }
        const double jerkValue = std::fabs((double)m_LastCameraStep - stepLen);
        float jerk;
        StoreAlchemyFpuFloat(jerk, (jerkValue));
        if (jerkValue > JERK_LOW)
        {
            if (!(jerk < JERK_HIGH))
                fade = 0.0f;
            else
                StoreAlchemyFpuFloat(fade, ((1.0 - ((double)jerk - JERK_LOW) /
                    ((double)JERK_HIGH - JERK_LOW)) * fade));
        }

        if (AlDrawContextBegin(g_DustDrawContext, 4, vertCount, indexCount))
        {
            float frameBlock[5];
            std::memcpy(frameBlock, m_Texture.m_Frame, sizeof(frameBlock));
            const unsigned long flags = m_Descriptor->m_Flags;
            if ((flags & APP_FLAG_FLIP_TEX_U) != 0)
            {
                const double swap = LoadAppearanceScalar(frameBlock[1]);
                BitCopy(frameBlock[1], frameBlock[3]);
                StoreAlchemyFpuFloat(frameBlock[3], (swap));
            }
            if ((flags & APP_FLAG_FLIP_TEX_V) != 0)
            {
                const double swap = LoadAppearanceScalar(frameBlock[2]);
                BitCopy(frameBlock[2], frameBlock[4]);
                StoreAlchemyFpuFloat(frameBlock[4], (swap));
            }
            const float& u0 = frameBlock[1];
            const float& v0 = frameBlock[2];
            const float& u1 = frameBlock[3];
            const float& v1 = frameBlock[4];
            for (; particle != nullptr; particle = particle->next)
            {
                float* lastView = &reinterpret_cast<PooledDustParticle*>(particle)->lastViewPos.x;
                float c[3];
                Shared3DMath()->TransformXform(*reinterpret_cast<Vector*>(c),
                    m_ViewXform,
                    particle->pos);

                if (!(c[2] > -1.0f) && !(lastView[2] > -1.0f))
                {
                    float innerTime;
                    StoreAlchemyFpuFloat(innerTime, (
                        (double)particle->invDuration * particle->age));
                    float alpha;
                    StoreAlchemyFpuFloat(alpha, (ForwardAppearanceSingleEval(
                            m_Descriptor->m_SizeRamp, m_AppearanceOuterTime, innerTime) * fade));
                    float halfSize;
                    StoreAlchemyFpuFloat(halfSize, (
                        ForwardAppearanceSingleEval(
                            m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * 0.5));

                    float mz;
                    StoreAlchemyFpuFloat(mz, ((double)c[2] - lastView[2]));
                    float my;
                    StoreAlchemyFpuFloat(my, ((double)c[1] - lastView[1]));
                    float mx;
                    StoreAlchemyFpuFloat(mx, ((double)c[0] - lastView[0]));
                    const double nx = (double)c[1] * mz - (double)c[2] * my;
                    const double ny = (double)c[2] * mx - (double)c[0] * mz;
                    const double nz = (double)c[0] * my - (double)c[1] * mx;
                    float ux;
                    StoreAlchemyFpuFloat(ux, ((double)c[2] * ny - (double)c[1] * nz));
                    float uy;
                    StoreAlchemyFpuFloat(uy, ((double)c[0] * nz - (double)c[2] * nx));
                    const double unroundedUz = nx * c[1] - (double)c[0] * ny;
                    float lenSq;
                    StoreAlchemyFpuFloat(lenSq, (((double)uy * uy +
                        (double)ux * ux) + unroundedUz * unroundedUz));
                    const std::int32_t lengthBits = BitCast<std::int32_t>(lenSq);
                    const std::uint32_t guessBits = 0x5f3759df - (std::uint32_t)(lengthBits >> 1);
                    const float guess = BitCast<float>(guessBits);
                    const double guessSquared = (double)guess * guess;
                    const double invLen = (1.5 - ((guessSquared * lenSq) * 0.5)) * guess;
                    StoreAlchemyFpuFloat(ux, ((double)ux * invLen));
                    StoreAlchemyFpuFloat(uy, ((double)uy * invLen));
                    float uz;
                    StoreAlchemyFpuFloat(uz, (unroundedUz * invLen));

                    float scaledMz;
                    StoreAlchemyFpuFloat(scaledMz, ((double)mz * STREAK_SCALE));
                    float scaledMy;
                    StoreAlchemyFpuFloat(scaledMy, ((double)my * STREAK_SCALE));
                    float scaledMx;
                    StoreAlchemyFpuFloat(scaledMx, ((double)mx * STREAK_SCALE));
                    const double invDt = 1.0 / m_LastDt;
                    float wz;
                    StoreAlchemyFpuFloat(wz, (scaledMz * invDt));
                    float wy;
                    StoreAlchemyFpuFloat(wy, (scaledMy * invDt));
                    float wx;
                    StoreAlchemyFpuFloat(wx, (scaledMx * invDt));
                    double proj = (((double)wy * uy + (double)wx * ux) +
                        (double)wz * uz) * 0.5;
                    if (proj < 0.025)
                    {
                        ux = 0.0f;
                        uy = 1.0f;
                        uz = 0.0f;
                    }
                    if (proj > STREAK_MAX)
                        proj = STREAK_MAX;
                    const double reach = proj + halfSize;
                    float az;
                    StoreAlchemyFpuFloat(az, (uz * reach));
                    float ay;
                    StoreAlchemyFpuFloat(ay, (uy * reach));
                    float ax;
                    StoreAlchemyFpuFloat(ax, (reach * ux));
                    float bz;
                    StoreAlchemyFpuFloat(bz, ((double)az * TAIL_SCALE));
                    float by;
                    StoreAlchemyFpuFloat(by, ((double)ay * TAIL_SCALE));
                    float bx;
                    StoreAlchemyFpuFloat(bx, ((double)ax * TAIL_SCALE));
                    float dz;
                    StoreAlchemyFpuFloat(dz, ((double)az * HEAD_SCALE));
                    float dy;
                    StoreAlchemyFpuFloat(dy, ((double)ay * HEAD_SCALE));
                    float dx;
                    StoreAlchemyFpuFloat(dx, ((double)ax * HEAD_SCALE));
                    float sideX;
                    StoreAlchemyFpuFloat(sideX, (-(double)uy * halfSize));
                    float sideY;
                    StoreAlchemyFpuFloat(sideY, ((double)ux * halfSize));

                    if (alpha > MIN_ALPHA)
                    {
                        const unsigned long color = ForwardAppearanceColorEval(
                            m_Descriptor->m_ColorRamp, m_AppearanceOuterTime, innerTime);
                        const std::int64_t alphaInteger = ConvertAlchemyFpuInteger((double)alpha * 255.0f);
                        const unsigned long diffuse = color | ((unsigned long)alphaInteger << 24);
                        const double firstZ = (double)c[2] - dz;
                        const double firstY = (double)c[1] - dy;
                        unsigned short i0 = (unsigned short)g_DustDrawContext.requestedVerts;
                        if ((long)g_DustDrawContext.vertCount <= (long)g_DustDrawContext.requestedVerts)
                        {
                            AlchemyVertex* const vert = g_DustDrawContext.lockedVerts;
                            StoreAlchemyFpuFloat(vert->x, (double)c[0] - dx);
                            vert->diffuse = diffuse;
                            StoreAlchemyFpuFloat(vert->y, firstY);
                            StoreAlchemyFpuFloat(vert->z, firstZ);
                            StoreAlchemyFpuFloat(vert->u, LoadAppearanceScalar(u1));
                            StoreAlchemyFpuFloat(vert->v, LoadAppearanceScalar(v0));
                            i0 = g_DustDrawContext.vertCount;
                            ++g_DustDrawContext.vertCount;
                            g_DustDrawContext.lockedVerts = vert + 1;
                        }
                        unsigned short i1 = (unsigned short)g_DustDrawContext.requestedVerts;
                        if ((long)g_DustDrawContext.vertCount <= (long)g_DustDrawContext.requestedVerts)
                        {
                            AlchemyVertex* const vert = g_DustDrawContext.lockedVerts;
                            StoreAlchemyFpuFloat(vert->x, (double)c[0] + sideX);
                            const double secondY = (double)c[1] + sideY;
                            vert->diffuse = diffuse;
                            StoreAlchemyFpuFloat(vert->y, secondY);
                            StoreAlchemyFpuFloat(vert->z, LoadAppearanceScalar(c[2]));
                            StoreAlchemyFpuFloat(vert->u, LoadAppearanceScalar(u1));
                            StoreAlchemyFpuFloat(vert->v, LoadAppearanceScalar(v1));
                            i1 = g_DustDrawContext.vertCount;
                            ++g_DustDrawContext.vertCount;
                            g_DustDrawContext.lockedVerts = vert + 1;
                        }
                        unsigned short i2 = (unsigned short)g_DustDrawContext.requestedVerts;
                        if ((long)g_DustDrawContext.vertCount <= (long)g_DustDrawContext.requestedVerts)
                        {
                            AlchemyVertex* const vert = g_DustDrawContext.lockedVerts;
                            StoreAlchemyFpuFloat(vert->x, (double)c[0] - sideX);
                            const double thirdY = (double)c[1] - sideY;
                            vert->diffuse = diffuse;
                            StoreAlchemyFpuFloat(vert->y, thirdY);
                            StoreAlchemyFpuFloat(vert->z, LoadAppearanceScalar(c[2]));
                            StoreAlchemyFpuFloat(vert->u, LoadAppearanceScalar(u0));
                            StoreAlchemyFpuFloat(vert->v, LoadAppearanceScalar(v0));
                            i2 = g_DustDrawContext.vertCount;
                            g_DustDrawContext.lockedVerts = vert + 1;
                            ++g_DustDrawContext.vertCount;
                        }
                        const double lastY = (double)c[1] + by;
                        float lastZ;
                        StoreAlchemyFpuFloat(lastZ, (double)c[2] + bz);
                        unsigned short i3 = (unsigned short)g_DustDrawContext.requestedVerts;
                        if ((long)g_DustDrawContext.vertCount <= (long)g_DustDrawContext.requestedVerts)
                        {
                            AlchemyVertex* const vert = g_DustDrawContext.lockedVerts;
                            StoreAlchemyFpuFloat(vert->x, (double)c[0] + bx);
                            vert->z = lastZ;
                            vert->diffuse = diffuse;
                            StoreAlchemyFpuFloat(vert->y, lastY);
                            StoreAlchemyFpuFloat(vert->u, LoadAppearanceScalar(u0));
                            StoreAlchemyFpuFloat(vert->v, LoadAppearanceScalar(v1));
                            i3 = g_DustDrawContext.vertCount;
                            ++g_DustDrawContext.vertCount;
                            g_DustDrawContext.lockedVerts = vert + 1;
                        }
                        StoreQuadIndices(g_DustDrawContext, i0, i1, i2, i3);
                    }
                }

                std::memcpy(lastView, c, sizeof(c));
            }

            if (AlDrawContextEnd(g_DustDrawContext) != 0)
            {
                ++g_DrawCounters[1];
                CallSetRenderState(g_RenderPipeline, D3DRS_SRCBLEND, (int)m_Descriptor->m_BlendInfo[0]);
                CallSetRenderState(g_RenderPipeline, D3DRS_DESTBLEND, (int)m_Descriptor->m_BlendInfo[1]);
                const unsigned long frameTexture = BitCast<unsigned long>(m_Texture.m_Frame[0]);
                CallRenderPipelineSetTexture(g_RenderPipeline, 0, (int)frameTexture);
                Transform identity;
                FillIdentity3X3(&identity.rotation);
                identity.translation = {0.0f, 0.0f, 0.0f};
                CallRenderPipelineSetTransform(g_RenderPipeline, &identity);
                AlDrawContextDraw(g_DustDrawContext);
            }
        }

        m_LastCameraPos = cameraPos;
        m_LastCameraStep = stepLen;
        return GR_OK;
    }
#pragma function(sqrt)
#pragma float_control(pop)
#pragma optimize("", on)

    CFLBeamAppearance::CFLBeamAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &BEAM_CLASS), m_RibbonParity(false)
    {
    }

    void CFLBeamAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildBeamDescriptorRamps);
    }

    // FUN_06204ef0: as basic's clone.
    Genresult DACOM_API CFLBeamAppearance::CloneNode(IDAComponent** out)
    {
        CFLBeamAppearance* const node = new (std::nothrow) CFLBeamAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // LAB_0620e080 (outer +0x64) is the shared CGenericFXObjectBase::SetNodeAge.

    // FUN_0620e430 (outer +0xBC; node-vtable twin LAB_062055a0): a full pool
    // (DAT_06257964 == 0) evicts its oldest item (FUN_0620dde0); FUN_0620be90 then PREPENDS
    // the new item (unlike the billboards) with +0x30 = node+0xdc (zero from the node
    // ctors), and node+0xe1 toggles. The prepend is unconditional in retail even when the
    // allocation failed.
    Genresult DACOM_API CFLBeamAppearance::SpawnParticle(const float* six, float age, float duration)
    {
        if (g_PoolBeam.freeCount == 0)
            EvictOldestListParticle(&g_PoolBeam);

        PooledParticle* const particle =
            static_cast<PooledParticle*>(AllocPoolItem(&g_PoolBeam));
        if (particle != nullptr)
        {
            particle->pos = {six[0], six[1], six[2]};
            particle->vel = {six[3], six[4], six[5]};
            particle->appearance = this;
            particle->age = age;
            particle->duration = duration;
            particle->invDuration = 1.0f / duration;
            reinterpret_cast<PooledBeamParticle*>(particle)->Field_0x30 = nullptr;
            ++m_LiveInstanceCount;
        }
        PrependParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        m_RibbonParity = !m_RibbonParity;
        return GR_OK;
    }

    // FUN_0620de30 (outer +0x14 of PTR_FUN_0624b7d0; node twin LAB_062054d0), the beam's
    // per-node update, reached from IAlchemy's update walk FUN_06201810 like every other
    // node's: the basic update without a frame step; fields FUN_0620bc30, integrate
    // FUN_0620bda0. Dt is not clamped here.
    #pragma float_control(except, on, push)
    Genresult DACOM_API CFLBeamAppearance::UpdateNode(float dt)
    {
        const double delta = LoadAppearanceScalar(dt);
        g_BeamDrawContext.Field_0xA = 0;
        g_BeamDrawContext.primCount = 0;
        m_Age = (float)(delta + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        FXTextureKey key;
        key.name = "???"; // DAT_06255804
        key.crc = m_Descriptor->m_TextureCRC;
        m_Texture.SetTexture(&key);
        if (m_Texture.m_Handle == -1)
            m_Texture.Resolve();
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolBeam, dt);
        return GR_OK;
    }
    #pragma float_control(pop)

    namespace
    {
        // The peeled pass loads Z/Y/X before any FUN_06206ad0 products; the loop rounds
        // the inline YZ + X squared distance before FUN_06206b30.
        #pragma optimize("", off)
        #pragma float_control(except, on, push)
        __declspec(noinline) void StoreBeamBoundsSphere(float* sphere,
            const PooledParticle* particle, const double& frame, const float& primary)
        {
            const double product = frame * primary;
            sphere[0] = particle->pos.x;
            sphere[1] = particle->pos.y;
            const double radius = product * 0.5;
            sphere[2] = particle->pos.z;
            StoreAlchemyFpuFloat(sphere[3], radius);
        }

        __declspec(noinline) void MergeBeamBoundsSphere(float* sphere, const float* center,
            const float& radius, PerpRectBoundsDistance distanceKind)
        {
            const double differenceZ = (double)center[2] - sphere[2];
            const double differenceY = (double)center[1] - sphere[1];
            const double differenceX = (double)center[0] - sphere[0];
            float difference[3];
            StoreAlchemyFpuFloat(difference[0], differenceX);
            StoreAlchemyFpuFloat(difference[1], differenceY);
            StoreAlchemyFpuFloat(difference[2], differenceZ);
            double lengthSquared;
            float roundedLengthSquared;
            if (distanceKind == PerpRectBoundsDistance::PERP_UNROUNDED_XYZ)
            {
                const double z = LoadAppearanceScalar(difference[2]);
                const double y = LoadAppearanceScalar(difference[1]);
                const double x = LoadAppearanceScalar(difference[0]);
                const double squareX = x * x;
                const double squareY = y * y;
                const double sumXy = squareX + squareY;
                const double squareZ = z * z;
                lengthSquared = sumXy + squareZ;
                StoreAlchemyFpuFloat(roundedLengthSquared, lengthSquared);
            }
            else
            {
                const double squareY = (double)difference[1] * difference[1];
                const double squareZ = (double)difference[2] * difference[2];
                const double sumYz = squareY + squareZ;
                const double squareX = (double)difference[0] * difference[0];
                StoreAlchemyFpuFloat(roundedLengthSquared, sumYz + squareX);
                lengthSquared = roundedLengthSquared;
            }
            const std::int32_t lengthBits = BitCast<std::int32_t>(roundedLengthSquared);
            const std::uint32_t guessBits = 0x5f3759df -
                (std::uint32_t)(lengthBits >> 1);
            const float guess = BitCast<float>(guessBits);
            const double guessSquared = (double)guess * guess;
            const double inverseLength = (1.5 - ((guessSquared * lengthSquared) * 0.5)) * guess;
            const double distance = inverseLength * lengthSquared;
            float roundedDistance;
            StoreAlchemyFpuFloat(roundedDistance, distance);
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
                StoreAlchemyFpuFloat(difference[0], inverseDistance * difference[0]);
                StoreAlchemyFpuFloat(difference[1], inverseDistance * difference[1]);
                StoreAlchemyFpuFloat(difference[2], inverseDistance * difference[2]);
                const float step = (float)((double)newRadius - sphere[3]);
                const double stepZ = (double)step * difference[2];
                const double stepY = (double)step * difference[1];
                const double stepX = (double)step * difference[0];
                float offset[3];
                StoreAlchemyFpuFloat(offset[0], stepX);
                StoreAlchemyFpuFloat(offset[1], stepY);
                StoreAlchemyFpuFloat(offset[2], stepZ);
                StoreAlchemyFpuFloat(sphere[0], (double)offset[0] + sphere[0]);
                StoreAlchemyFpuFloat(sphere[1], (double)offset[1] + sphere[1]);
                StoreAlchemyFpuFloat(sphere[2], (double)offset[2] + sphere[2]);
            }
            sphere[3] = newRadius;
        }
        #pragma float_control(pop)
        #pragma optimize("", on)
    }

    // FUN_062050c0 (outer +0x8C through FUN_0620e1b0): the billboard bounds walk (see
    // CFXBasicAppearance::GetBoundingSphere) over node+0xe4 with the beam radius, the peeled tail pass at the
    // first particle's t, and math engine DAT_06257978.
    #pragma float_control(except, on, push)
    Genresult DACOM_API CFLBeamAppearance::GetBoundingSphere(float* outSphere)
    {
        const PooledParticle* const head = m_InstanceListHead;
        if (head == nullptr)
            return GR_GENERIC;
        const double firstAge = LoadAppearanceScalar(head->age);
        const float firstTime = static_cast<float>(firstAge * head->invDuration);
        const float primary = static_cast<float>(ForwardAppearanceSingleEval(
            m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, firstTime));
        const double frame = ForwardAppearanceSingleEval(
            m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, firstTime);
        StoreBeamBoundsSphere(outSphere, head, frame, primary);
        const PooledParticle* const tail = m_InstanceListTail;
        if (head != tail)
        {
            // The peeled tail deliberately uses the head's current time again.
            const double tailAge = LoadAppearanceScalar(head->age);
            const float tailTime = static_cast<float>(tailAge * head->invDuration);
            const float tailPrimary = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, tailTime));
            const double tailFrame = ForwardAppearanceSingleEval(
                m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, tailTime);
            float tailSphere[4];
            StoreBeamBoundsSphere(tailSphere, tail, tailFrame, tailPrimary);
            MergeBeamBoundsSphere(outSphere, tailSphere, tailSphere[3],
                PerpRectBoundsDistance::PERP_UNROUNDED_XYZ);
            const PooledParticle* particle = head->next;
            for (; particle != tail; particle = particle->next)
            {
                const float time = static_cast<float>(static_cast<double>(particle->invDuration) * particle->age);
                const float particlePrimary = static_cast<float>(ForwardAppearanceSingleEval(
                    m_Descriptor->m_PrimarySizeRamp, m_AppearanceOuterTime, time));
                const double particleFrame = ForwardAppearanceSingleEval(
                    m_Descriptor->m_TexFrameRamp, m_AppearanceOuterTime, time);
                float sphere[4];
                StoreBeamBoundsSphere(sphere, particle, particleFrame, particlePrimary);
                MergeBeamBoundsSphere(outSphere, sphere, sphere[3],
                    PerpRectBoundsDistance::RECT_ROUNDED_YZX);
            }
        }
        Vector worldCenter;
        TransformPerpBoundsCenter(m_NodeWorldXform,
            worldCenter, *reinterpret_cast<const Vector*>(outSphere));
        float worldSphere[4];
        std::memcpy(worldSphere, &worldCenter, sizeof(worldCenter));
        worldSphere[3] = outSphere[3];
        std::memcpy(outSphere, worldSphere, sizeof(worldSphere));
        return GR_OK;
    }
    #pragma float_control(pop)

    // FUN_06205620, __stdcall on the node: the basic draw's shape, batch list 3, context
    // DAT_0625792c, fill FUN_06205720; the tail is the same sequence as LAB_062069e0.
    Genresult DACOM_API CFLBeamAppearance::DrawOrEnqueue()
    {
        if (GetFirstInstanceParticle() == nullptr)
            return GR_OK;

        if (g_Defaults.useMaterialBatcher != 0)
        {
            EnqueueAppearanceToList(3, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!AlDrawContextBegin(g_BeamDrawContext, 4, vertCount, indexCount))
            return GR_OK;

        FillRibbon();

        if (AlDrawContextEnd(g_BeamDrawContext) == 0)
            return GR_OK;
        ++g_DrawCounters[1];
        ApplyDrawState();
        AlDrawContextDraw(g_BeamDrawContext);
        return GR_OK;
    }

    // LAB_062069c0 (node vtable +0x4c, outer +0x9C): FUN_06240f50 on DAT_0625792c.
    Genresult DACOM_API CFLBeamAppearance::BeginBatchedDraw(unsigned long verts,
                                                           unsigned long indices)
    {
        return AlDrawContextBegin(g_BeamDrawContext, 4, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // LAB_062069e0 (node vtable +0x50, outer +0xA0).
    Genresult DACOM_API CFLBeamAppearance::EndBatchedDraw()
    {
        if (AlDrawContextEnd(g_BeamDrawContext) == 0)
            return GR_OK;
        ++g_DrawCounters[1];
        ApplyDrawState();
        AlDrawContextDraw(g_BeamDrawContext);
        return GR_OK;
    }

    // LAB_06206a20 (node vtable +0x54, outer +0xA4).
    Genresult DACOM_API CFLBeamAppearance::FillBatchedGeometry()
    {
        FillRibbon();
        return GR_OK;
    }

    // LAB_06206a30 (node vtable +0x7c, outer +0xD0): 5 per particle plus 5 for the cap
    // (flag 0x100). No null check on Out.
    Genresult DACOM_API CFLBeamAppearance::GetQueuedVertCount(unsigned long* out)
    {
        unsigned long count = ResolveLiveInstanceCount() * 5;
        *out = count;
        if ((GetAppearanceRampDescriptor()->m_Flags & APP_FLAG_BEAM_DUPE_FIRST_PARTICLE) == APP_FLAG_BEAM_DUPE_FIRST_PARTICLE)
            *out = count + 5;
        return GR_OK;
    }

    // LAB_06206a70 (node vtable +0x80, outer +0xD4): 0x18 per particle plus 0x18 for the
    // cap.
    Genresult DACOM_API CFLBeamAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        unsigned long count = ResolveLiveInstanceCount() * 0x18;
        *out = count;
        if ((GetAppearanceRampDescriptor()->m_Flags & APP_FLAG_BEAM_DUPE_FIRST_PARTICLE) == APP_FLAG_BEAM_DUPE_FIRST_PARTICLE)
            *out = count + 0x18;
        return GR_OK;
    }

    // FUN_06206850, __thiscall on the node: flag 0x400 (line appearance) draws untextured
    // in wireframe (fill mode 2), else textured solid (3). Retail quirk kept: the fill-mode
    // saver is destroyed at the end of this function, so the fill mode is restored before
    // the caller's Draw. The beam's frame block sits 4 bytes later (node+0xc0) than on the
    // other kinds.
    void CFLBeamAppearance::ApplyDrawState()
    {
        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->m_BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->m_BlendInfo[1]);

        int fillMode = 0;
        unsigned long texture = 0;
        if ((GetAppearanceRampDescriptor()->m_Flags & APP_FLAG_BEAM_LINE_APPEARANCE) == APP_FLAG_BEAM_LINE_APPEARANCE)
        {
            fillMode = 2;
            texture = 0;
        }
        else
        {
            texture = BitCast<unsigned long>(m_Texture.m_Frame[0]);
            fillMode = 3;
        }
        g_RenderPipeline->SetTextureStageTexture(0, reinterpret_cast<void*>(texture));

        // Retail arms the unwind only after both GetRenderState and SetRenderState.
        struct BeamFillModeState
        {
            IRenderPipeline* pipeline;
            int saved;
            BeamFillModeState(IRenderPipeline* inPipeline, int inFillMode)
                : pipeline(inPipeline)
            {
                pipeline->GetRenderState(D3DRS_FILLMODE, &saved);
                pipeline->SetRenderState(D3DRS_FILLMODE, inFillMode);
            }
            ~BeamFillModeState() noexcept(false)
            {
                pipeline->SetRenderState(D3DRS_FILLMODE, saved);
            }
        } savedFillMode(g_RenderPipeline, fillMode);

        Transform viewWorld;
        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        ComposeTransform(&viewWorld, camera->GetViewTransform(), m_NodeWorldXform);
        g_RenderPipeline->SetModelview(&viewWorld);
    }

    // FUN_06205720, __thiscall on the node: the beam ribbon.
    //   Tip: the first associated field whose factory name is "CFLBeamField" pins the tip
    //     (its transform applied to minus node+0x4c's translation) when it is more than
    //     0.1 (ordered, squared 0.01) from the head; otherwise, with two or more particles
    //     and flag 0x200 clear, the tip is extrapolated back from the first segment by
    //     Head.Age / (Next.Age - Head.Age).
    //   Flag 0x100 draws a cap ring at the tip; without it the tip replaces the lead
    //     position.
    //   Rings follow every particle further than 0.1 from the last ring (length summed
    //     x, z, y). Retail quirk kept: Lead supplies the ramp time and Lag the position,
    //     one particle apart after an uncapped tip.
    // DAT_0625580c / DAT_06255808 (rail A / rail B switches) are .data bytes = 1 with no
    // writer, so both rails are always built. The UVs are Texture_.Frame[1..4], read
    // without the 0x1000 / 0x2000 flips. Retail leaves three ring indices and prevPos
    // uninitialised; the port zeroes them.
    namespace
    {
        // Beam's vector helpers keep Z/Y/X calculations before X/Y/Z float stores.
        #pragma optimize("", off)
        #pragma float_control(except, on, push)
        __declspec(noinline) void BeamSubtract(float* out, const float* a, const float* b)
        {
            const double z = (double)a[2] - b[2];
            const double y = (double)a[1] - b[1];
            const double x = (double)a[0] - b[0];
            StoreAlchemyFpuFloat(out[0], x);
            StoreAlchemyFpuFloat(out[1], y);
            StoreAlchemyFpuFloat(out[2], z);
        }
        __declspec(noinline) void BeamAdd(float* out, const float* a, const float* b)
        {
            const double z = (double)a[2] + b[2];
            const double y = (double)a[1] + b[1];
            const double x = (double)a[0] + b[0];
            StoreAlchemyFpuFloat(out[0], x);
            StoreAlchemyFpuFloat(out[1], y);
            StoreAlchemyFpuFloat(out[2], z);
        }
        __declspec(noinline) void BeamScale(float* out, const float* value, const float& scale)
        {
            const double z = (double)scale * value[2];
            const double y = (double)scale * value[1];
            const double x = (double)scale * value[0];
            StoreAlchemyFpuFloat(out[0], x);
            StoreAlchemyFpuFloat(out[1], y);
            StoreAlchemyFpuFloat(out[2], z);
        }
        __declspec(noinline) void BeamBasis(float* out, const float* matrix, int column)
        {
            const double z = LoadAppearanceScalar(matrix[column + 6]);
            const double y = LoadAppearanceScalar(matrix[column + 3]);
            const double x = LoadAppearanceScalar(matrix[column]);
            StoreAlchemyFpuFloat(out[0], x);
            StoreAlchemyFpuFloat(out[1], y);
            StoreAlchemyFpuFloat(out[2], z);
        }
        __declspec(noinline) bool BeamLongSegmentXyz(const float* value)
        {
            const double x = (double)value[0] * value[0];
            const double y = (double)value[1] * value[1];
            const double xy = x + y;
            const double z = (double)value[2] * value[2];
            return xy + z > 0.01f;
        }
        __declspec(noinline) void BeamNegate(float* out, const float* value)
        {
            const double z = -(double)value[2];
            const double y = -(double)value[1];
            const double x = -(double)value[0];
            StoreAlchemyFpuFloat(out[0], x);
            StoreAlchemyFpuFloat(out[1], y);
            StoreAlchemyFpuFloat(out[2], z);
        }
        __declspec(noinline) double BeamExtrapolation(const float& nextAge, const float& headAge)
        {
            const double denominator = (double)nextAge - headAge;
            return (double)headAge / denominator;
        }
        __declspec(noinline) bool BeamLongSegmentXzy(const float* value)
        {
            const double x = (double)value[0] * value[0];
            const double z = (double)value[2] * value[2];
            const double xz = x + z;
            const double y = (double)value[1] * value[1];
            return xz + y > 0.01f;
        }
        // FUN_06208aa0's cap arguments are raw words. FUN_06206020's inline writer converts
        // them through x87 only after its capacity gate (V, U, Z, Y, X, in that order).
        __declspec(noinline) unsigned short StoreBeamRawVertex(const float* pos,
            unsigned long diffuse, const float& u, const float& v)
        {
            const long count = g_BeamDrawContext.vertCount;
            if (count > (long)g_BeamDrawContext.requestedVerts)
                return (unsigned short)g_BeamDrawContext.requestedVerts;
            AlchemyVertex* const vertex = g_BeamDrawContext.lockedVerts;
            std::memcpy(&vertex->x, pos, 3 * sizeof(float));
            vertex->diffuse = diffuse;
            BitCopy(vertex->u, u);
            BitCopy(vertex->v, v);
            g_BeamDrawContext.lockedVerts = vertex + 1;
            g_BeamDrawContext.vertCount = (unsigned short)(count + 1);
            return (unsigned short)count;
        }
        __declspec(noinline) unsigned short StoreBeamConvertedVertex(const float* pos,
            unsigned long diffuse, const float& u, const float& v)
        {
            const long count = g_BeamDrawContext.vertCount;
            if (count > (long)g_BeamDrawContext.requestedVerts)
                return (unsigned short)g_BeamDrawContext.requestedVerts;
            AlchemyVertex words;
            words.v = (float)LoadAppearanceScalar(v);
            words.u = (float)LoadAppearanceScalar(u);
            const double z = LoadAppearanceScalar(pos[2]);
            AlchemyVertex* const vertex = g_BeamDrawContext.lockedVerts;
            words.z = (float)z;
            words.y = (float)LoadAppearanceScalar(pos[1]);
            words.x = (float)LoadAppearanceScalar(pos[0]);
            words.diffuse = diffuse;
            *vertex = words;
            g_BeamDrawContext.lockedVerts = vertex + 1;
            g_BeamDrawContext.vertCount = (unsigned short)(count + 1);
            return (unsigned short)count;
        }
        #pragma float_control(pop)
        #pragma optimize("", on)
    }

    #pragma float_control(except, on, push)
    void CFLBeamAppearance::FillRibbon()
    {
        static const char BEAM_FIELD_NAME[12] = "FLBeamField";
        PooledParticle* head = m_InstanceListHead;
        ++g_DrawCounters[7];

        float tip[3] = {0.0f, 0.0f, 0.0f};
        bool haveTip = false;
        bool fieldTip = false;
        const long fieldTotal = (long)m_FieldCount;
        for (long fieldIndex = 0; fieldIndex < fieldTotal; ++fieldIndex)
        {
            IGenericFx* field = AsFXNode(m_AssociatedFields[fieldIndex]);
            const char* name = field->GetFXFactoryName();
            bool match = true;
            for (int byte = 0; byte < 12; ++byte)
            {
                if (name[byte] != BEAM_FIELD_NAME[byte])
                {
                    match = false;
                    break;
                }
            }
            if (!match)
            {
                continue;
            }

            Transform* fieldWorld = nullptr;
            field->GetNodeTransform(0, &fieldWorld);
            float negNodePos[3];
            BeamNegate(negNodePos, &m_NodeWorldXform.translation.x);
            TransformPerpBoundsCenter(*fieldWorld,
                *reinterpret_cast<Vector*>(tip),
                *reinterpret_cast<const Vector*>(negNodePos));
            float difference[3];
            BeamSubtract(difference, &head->pos.x, tip);
            if (BeamLongSegmentXyz(difference))
            {
                haveTip = true;
                fieldTip = true;
            }
            break;
        }

        if (!fieldTip)
        {
            if ((long)m_LiveInstanceCount < 2)
                return;
            const PooledParticle* next = head->next;
            if ((m_Descriptor->m_Flags & APP_FLAG_BEAM_DISABLE_PLACE_HOLDER) != APP_FLAG_BEAM_DISABLE_PLACE_HOLDER)
            {
                float difference[3];
                BeamSubtract(difference, &next->pos.x, &head->pos.x);
                if (BeamLongSegmentXyz(difference))
                {
                    const float k = (float)BeamExtrapolation(next->age, head->age);
                    BeamScale(difference, difference, k);
                    BeamSubtract(tip, &head->pos.x, difference);
                    haveTip = true;
                }
            }
        }

        BeamRingState state;
        state.idx[0] = 0xffff;
        state.idx[1] = 0;
        state.idx[2] = 0;
        state.idx[3] = 0;
        state.counter = 0;
        state.node = this;
        FillIdentity3X3(&state.xform.rotation);
        state.xform.translation = {0.0f, 0.0f, 0.0f};
        state.prevPos[0] = 0.0f;
        state.prevPos[1] = 0.0f;
        state.prevPos[2] = 0.0f;
        Transform basis;
        ICamera* const camera = reinterpret_cast<ICamera*>((std::uintptr_t)g_DrawCookie);
        ComposeTransform(&basis, reinterpret_cast<const Transform*>(camera->GetOrientation()), m_NodeWorldXform);
        state.xform = basis;

        const float* leadPos = &head->pos.x;
        bool tipNoCap = false;
        if (haveTip)
        {
            if ((m_Descriptor->m_Flags & APP_FLAG_BEAM_DUPE_FIRST_PARTICLE) == APP_FLAG_BEAM_DUPE_FIRST_PARTICLE)
            {
                float halfWidth = 0.0f;
                float rgba[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                float v = 0.0f;
                EvalRingParams(state, head, &halfWidth, rgba, &v);
                const unsigned long diffuse = PackRingColor(rgba);
                unsigned short newIdx[4];
                float basisColumn[3];
                float side[3];
                float vertexPos[3];
                BeamBasis(basisColumn, &state.xform.rotation.e[0][0], 0);
                const float widthA = (float)LoadAppearanceScalar(halfWidth);
                BeamScale(side, basisColumn, widthA);
                BeamSubtract(vertexPos, tip, side);
                newIdx[0] = StoreBeamRawVertex(vertexPos, diffuse, state.node->m_Texture.m_Frame[1], v);
                BeamAdd(vertexPos, tip, side);
                newIdx[1] = StoreBeamRawVertex(vertexPos, diffuse, state.node->m_Texture.m_Frame[3], v);
                BeamBasis(basisColumn, &state.xform.rotation.e[0][0], 1);
                const float widthB = (float)LoadAppearanceScalar(halfWidth);
                BeamScale(side, basisColumn, widthB);
                BeamSubtract(vertexPos, tip, side);
                newIdx[2] = StoreBeamRawVertex(vertexPos, diffuse, state.node->m_Texture.m_Frame[1], v);
                BeamAdd(vertexPos, tip, side);
                newIdx[3] = StoreBeamRawVertex(vertexPos, diffuse, state.node->m_Texture.m_Frame[3], v);

                if (state.idx[0] != 0xffff)
                    JoinRing(state, tip, diffuse, newIdx);

                std::memcpy(state.prevPos, tip, sizeof(state.prevPos));
                state.idx[0] = newIdx[0];
                state.idx[1] = newIdx[1];
                state.idx[2] = newIdx[2];
                state.idx[3] = newIdx[3];
                ++state.counter;
            }
            else
            {
                tipNoCap = true;
                leadPos = tip;
            }
        }

        EmitRing(state, head, leadPos);

        const PooledParticle* lead = head->next;
        const PooledParticle* lag = tipNoCap ? m_InstanceListHead : lead;
        const float* last = leadPos;
        while (lead != nullptr)
        {
            float difference[3];
            BeamSubtract(difference, &lag->pos.x, last);
            if (BeamLongSegmentXzy(difference))
            {
                EmitRing(state, lead, &lag->pos.x);
                last = &lag->pos.x;
            }
            lead = lead->next;
            lag = lag->next;
        }
    }
    #pragma float_control(pop)

    // FUN_06205f00, __thiscall on the ring state: half width, colour and V for one ring
    // (V alternates by ring parity against node+0xe1). FUN_06206020 opens with the same
    // sequence inline.
    #pragma float_control(except, on, push)
    void CFLBeamAppearance::EvalRingParams(const BeamRingState& state, const PooledParticle* p,
                                          float* outHalfWidth, float* outRGBA, float* outV)
    {
        const float t = p->invDuration * p->age;
        const float scale = (float)ForwardAppearanceSingleEval(
            state.node->m_Descriptor->m_EffectScaleRamp, state.node->m_AppearanceOuterTime,
            state.node->m_LODInput);
        const float sizeScale = (float)(ForwardAppearanceSingleEval(
            state.node->m_Descriptor->m_PrimarySizeRamp, state.node->m_AppearanceOuterTime, t) * scale);
        *outHalfWidth = (float)((ForwardAppearanceSingleEval(
            state.node->m_Descriptor->m_TexFrameRamp, state.node->m_AppearanceOuterTime, t) * sizeScale) * 0.5);
        const float alpha = (float)ForwardAppearanceSingleEval(
            state.node->m_Descriptor->m_SizeRamp, state.node->m_AppearanceOuterTime, t);
        float rgb[3];
        ForwardAppearanceRGBEval(state.node->m_Descriptor->m_ColorRamp, rgb,
            state.node->m_AppearanceOuterTime, t);
        // Only red goes through LoadAppearanceScalar; green and blue are raw word copies, as
        // retail; alpha is the computed float.
        const double red = LoadAppearanceScalar(rgb[0]);
        BitCopy(outRGBA[1], rgb[1]);
        BitCopy(outRGBA[2], rgb[2]);
        outRGBA[0] = (float)red;
        outRGBA[3] = alpha;
        const CFLBeamAppearance* const node = state.node;
        const long parity = node->m_RibbonParity ? 1 : 0;
        const float* const v = ((state.counter & 1) == parity)
            ? &node->m_Texture.m_Frame[2] : &node->m_Texture.m_Frame[4];
        BitCopy(*outV, *v);
    }
    #pragma float_control(pop)

    // The callers' packing of FUN_06205f00's {R, G, B, A} (also inline in FUN_06206020).
    // Alpha is not masked; its high bits shift out.
    #pragma optimize("", off)
    #pragma float_control(except, on, push)
    __declspec(noinline) unsigned long CFLBeamAppearance::PackRingColor(const float* rgba)
    {
        unsigned long packed = (unsigned long)ConvertAlchemyFpuInteger((double)rgba[3] * 255.0f);
        packed = (packed << 8) |
                 ((unsigned long)ConvertAlchemyFpuInteger((double)rgba[0] * 255.0f) & 0xff);
        packed = (packed << 8) |
                 ((unsigned long)ConvertAlchemyFpuInteger((double)rgba[1] * 255.0f) & 0xff);
        packed = (packed << 8) |
                 ((unsigned long)ConvertAlchemyFpuInteger((double)rgba[2] * 255.0f) & 0xff);
        return packed;
    }
    #pragma float_control(pop)
    #pragma optimize("", on)

    // FUN_06206020, __thiscall on the ring state: one ring of two rails (rail A along the
    // view's first column, rail B along its second), joined to the previous ring by two
    // quads, or with flag 2 by eight triangles around a centre vertex.
    #pragma float_control(except, on, push)
    void CFLBeamAppearance::EmitRing(BeamRingState& state, const PooledParticle* p,
                                    const float* pos)
    {
        const float t = p->invDuration * p->age;
        const float scale = (float)ForwardAppearanceSingleEval(
            state.node->m_Descriptor->m_EffectScaleRamp, state.node->m_AppearanceOuterTime,
            state.node->m_LODInput);
        const float sizeScale = (float)(ForwardAppearanceSingleEval(
            state.node->m_Descriptor->m_PrimarySizeRamp, state.node->m_AppearanceOuterTime, t) * scale);
        const float halfWidth = (float)((ForwardAppearanceSingleEval(
            state.node->m_Descriptor->m_TexFrameRamp, state.node->m_AppearanceOuterTime, t) * sizeScale) * 0.5f);
        const float alpha = (float)ForwardAppearanceSingleEval(
            state.node->m_Descriptor->m_SizeRamp, state.node->m_AppearanceOuterTime, t);
        float rgba[4];
        ForwardAppearanceRGBEval(state.node->m_Descriptor->m_ColorRamp, rgba,
            state.node->m_AppearanceOuterTime, t);
        rgba[3] = alpha;
        float v;
        const CFLBeamAppearance* const node = state.node;
        const float* const vWord = ((state.counter & 1) == (node->m_RibbonParity ? 1 : 0))
            ? &node->m_Texture.m_Frame[2] : &node->m_Texture.m_Frame[4];
        BitCopy(v, *vWord);
        const unsigned long diffuse = PackRingColor(rgba);

        unsigned short newIdx[4];
        float basisColumn[3];
        float side[3];
        float vertexPos[3];
        // The inline rail-A extraction loads/stores X, Y, Z successively.
        basisColumn[0] = (float)LoadAppearanceScalar(state.xform.rotation.e[0][0]);
        basisColumn[1] = (float)LoadAppearanceScalar(state.xform.rotation.e[1][0]);
        basisColumn[2] = (float)LoadAppearanceScalar(state.xform.rotation.e[2][0]);
        const float widthA = (float)LoadAppearanceScalar(halfWidth);
        BeamScale(side, basisColumn, widthA);
        BeamSubtract(vertexPos, pos, side);
        newIdx[0] = StoreBeamConvertedVertex(vertexPos, diffuse, state.node->m_Texture.m_Frame[1], v);
        BeamAdd(vertexPos, pos, side);
        newIdx[1] = StoreBeamConvertedVertex(vertexPos, diffuse, state.node->m_Texture.m_Frame[3], v);
        // Unlike rail A, rail B multiplies the loaded X/Y/Z values before storing.
        const double bx = LoadAppearanceScalar(state.xform.rotation.e[0][1]);
        const double by = LoadAppearanceScalar(state.xform.rotation.e[1][1]);
        const double bz = LoadAppearanceScalar(state.xform.rotation.e[2][1]);
        StoreAlchemyFpuFloat(side[2], bz * halfWidth);
        StoreAlchemyFpuFloat(side[1], by * halfWidth);
        StoreAlchemyFpuFloat(side[0], bx * halfWidth);
        BeamSubtract(vertexPos, pos, side);
        newIdx[2] = StoreBeamConvertedVertex(vertexPos, diffuse, state.node->m_Texture.m_Frame[1], v);
        BeamAdd(vertexPos, pos, side);
        newIdx[3] = StoreBeamConvertedVertex(vertexPos, diffuse, state.node->m_Texture.m_Frame[3], v);

        if (state.idx[0] != 0xffff)
            JoinRing(state, pos, diffuse, newIdx);

        state.idx[0] = newIdx[0];
        state.idx[1] = newIdx[1];
        state.idx[2] = newIdx[2];
        state.idx[3] = newIdx[3];
        std::memcpy(state.prevPos, pos, sizeof(state.prevPos));
        ++state.counter;
    }
    #pragma float_control(pop)

    // Inline in FUN_06205720 and FUN_06206020, identical in both: flag 2 -> centre vertex
    // ((Pos + prevPos) * 0.5, colour, U = V = 0.5) and eight triangles; else two quads.
    #pragma float_control(except, on, push)
    void CFLBeamAppearance::JoinRing(const BeamRingState& state, const float* pos,
                                    unsigned long diffuse, const unsigned short* newIdx)
    {
        if ((state.node->m_Descriptor->m_Flags & APP_FLAG_QUAD_TEXTURE) == APP_FLAG_QUAD_TEXTURE)
        {
            float middle[3];
            BeamAdd(middle, pos, state.prevPos);
            const float half = 0.5f;
            const double z = (double)middle[2] * half;
            StoreAlchemyFpuFloat(middle[2], z);
            const double y = (double)middle[1] * half;
            StoreAlchemyFpuFloat(middle[1], y);
            const double x = (double)middle[0] * half;
            StoreAlchemyFpuFloat(middle[0], x);
            const unsigned short mid = StoreBeamConvertedVertex(middle, diffuse, half, half);
            StoreBeamTriangle(state.idx[0], state.idx[1], mid);
            StoreBeamTriangle(state.idx[1], newIdx[1], mid);
            StoreBeamTriangle(newIdx[1], newIdx[0], mid);
            StoreBeamTriangle(newIdx[0], state.idx[0], mid);
            StoreBeamTriangle(state.idx[2], state.idx[3], mid);
            StoreBeamTriangle(state.idx[3], newIdx[3], mid);
            StoreBeamTriangle(newIdx[3], newIdx[2], mid);
            StoreBeamTriangle(newIdx[2], state.idx[2], mid);
        }
        else
        {
            StoreBeamQuad(state.idx[0], state.idx[1], newIdx[0], newIdx[1]);
            StoreBeamQuad(state.idx[2], state.idx[3], newIdx[2], newIdx[3]);
        }
    }
    #pragma float_control(pop)

    CFXMeshAppearance::CFXMeshAppearance(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_MeshPropertySet(nullptr)
    {
    }

    CFXMeshAppearance::~CFXMeshAppearance()
    {
    }

    // FUN_06224b60: operator_new(0x90), outer vtable 0x0624df90 (cached at node+0xc0 in
    // retail; the port reads it through m_MeshPropertySet).
    void CFXMeshAppearance::CreatePropertySet()
    {
        CFXMeshAppearancePropertySet* const set = new CFXMeshAppearancePropertySet();
        AdoptPropertySet(set);
        m_MeshPropertySet = set;
    }

    // LAB_06227230: the meshes draw themselves; nothing goes into a batched buffer.
    Genresult DACOM_API CFXMeshAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // LAB_06227240: 0, as the vertex count.
    Genresult DACOM_API CFXMeshAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // FUN_06224a90: as basic's clone, with the set cache at +0xc0.
    Genresult DACOM_API CFXMeshAppearance::CloneNode(IDAComponent** out)
    {
        CFXMeshAppearance* const node = new CFXMeshAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        node->m_MeshPropertySet = m_MeshPropertySet;
        *out = node;
        return GR_OK;
    }

    // FUN_06225000: list order, point spheres, then the node transform even if empty.
    Genresult DACOM_API CFXMeshAppearance::GetBoundingSphere(float* outSphere)
    {
        unsigned long count = 0;
        PooledParticle* particle = m_InstanceListHead;
        while (particle != nullptr)
        {
            if (count == 0)
            {
                // The radius is written before the Z word is read.
                outSphere[0] = particle->pos.x;
                outSphere[1] = particle->pos.y;
                outSphere[3] = 0.0f;
                outSphere[2] = particle->pos.z;
            }
            else
            {
                float center[3];
                std::memcpy(center, &particle->pos.x, sizeof(center));
                MergeMeshBoundsPoint(outSphere, center);
            }
            particle = particle->next;
            ++count;
        }
        if (g_G3DMath == nullptr)
            g_G3DMath = Create3DMath();
        Vector worldCenter;
        g_G3DMath->TransformXform(worldCenter, m_NodeWorldXform,
                                *reinterpret_cast<const Vector*>(outSphere));
        std::memcpy(outSphere, &worldCenter, sizeof(worldCenter));
        return count == 0 ? GR_GENERIC : GR_OK;
    }

    // ---- CFXMeshAppearancePropertySet's slots (inner 0x0624dff0; +0x3c is FUN_06244330
    // itself, inherited from CFXAppearancePropertySet) ----

    // FUN_06226b80: the byte as stored.
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropBool(unsigned long hash,
                                                                  unsigned char* out)
    {
        if (hash != MESH_USE_PARTICLE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_UseParticleTransform;
        return GR_OK;
    }

    // FUN_06226bb0: stored as passed (not normalised to 0/1).
    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropBool(unsigned long hash,
                                                                  unsigned char value)
    {
        if (hash != MESH_USE_PARTICLE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        m_UseParticleTransform = value;
        return GR_OK;
    }

    // FUN_06226be0 / FUN_06226c10: m_MeshID.
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropInt(unsigned long hash,
                                                                 unsigned long* out)
    {
        if (hash != MESH_ID_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_MeshID;
        return GR_OK;
    }

    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropInt(unsigned long hash,
                                                                 unsigned long value)
    {
        if (hash != MESH_ID_HASH)
            return GR_ALE_CREATE_FAIL;
        m_MeshID = value;
        return GR_OK;
    }

    // FUN_06226cf0; else FUN_0623f9a0.
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropName(unsigned long hash,
                                                                  const char** out)
    {
        if (hash != MESH_NAME_HASH)
            return CFXNodePropertySet::GetPropName(hash, out);
        *out = m_MeshName.m_Buffer;
        return GR_OK;
    }

    // FUN_06226d20; else FUN_0623f9e0.
    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropName(unsigned long hash,
                                                                  const char* text)
    {
        if (hash != MESH_NAME_HASH)
            return CFXNodePropertySet::SetPropName(hash, text);
        m_MeshName.Assign(text);
        return GR_OK;
    }

    // FUN_06226b40; else FUN_0623fb50.
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropTransform(unsigned long hash,
                                                                       IAnimatedTransform** out)
    {
        if (hash != MESH_PARTICLE_TRANSFORM_HASH)
            return CFXNodePropertySet::GetPropTransform(hash, out);
        *out = m_ParticleTransform;
        (*out)->AddRef();
        return GR_OK;
    }

    // FUN_06226e10: FUN_06244320, then the table 0x06256298 unless it returned non-zero.
    int DACOM_API CFXMeshAppearancePropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                               void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_MeshPropertyRows, callback, context);
    }

    // FUN_06224c20: (this, Six, Age, Duration),
    // always returns 0. Reached through vtable 0x0624dd90 +0x68 and the this+0xc adjustor
    // thunk FUN_06227330.
    Genresult DACOM_API CFXMeshAppearance::EmitOne(const float* six, float age,
                                                  float duration)
    {
        // A full mesh pool (DAT_06257a58 == 0) first gives up its oldest particle through
        // its owner (FUN_06224fd0 -> FUN_062257f0; the mesh cleanup is FreePoolItem's mesh
        // branch).
        if (g_PoolMesh.freeCount == 0)
        {
            PooledParticle* const oldest = ParticleFromUsedLink(&g_PoolMesh, g_PoolMesh.usedHead);
            CFXMeshAppearance* const owner = static_cast<CFXMeshAppearance*>(
                oldest->appearance);
            UnlinkParticleNode(&owner->m_InstanceListHead, &owner->m_InstanceListTail, oldest);
            if (owner->m_LiveInstanceCount != 0)
                --owner->m_LiveInstanceCount;
            ReleaseAppearancePoolItem(&g_PoolMesh, oldest);
        }

        // The factory's out-param, released on every exit.
        IFxMesh* mesh = nullptr;

        // No bound factory (DAT_06257b9c): nothing emitted.
        if (g_FXMeshFactory == nullptr)
            return GR_OK;

        Transform* world12 = nullptr;
        GetNodeTransform(0, &world12);

        // Both halves of Six are transformed as points (math engine DAT_06257a6c) -- the
        // velocity picks up the translation too, as in retail.
        CI3DMathEngine* const math = Acquire3DMath();
        float worldSix[6];
        math->TransformXform(*reinterpret_cast<Vector*>(&worldSix[0]),
                             *world12,
                             *reinterpret_cast<const Vector*>(&six[0])); // +0x28
        math->TransformXform(*reinterpret_cast<Vector*>(&worldSix[3]),
                             *world12,
                             *reinterpret_cast<const Vector*>(&six[3])); // +0x28

        // IFxMeshFactory slot 3 with the set's m_MeshID (+0x60) and m_MeshName buffer (+0x74,
        // never null: assigned "" at construction). The only callee, freelancer.exe
        // FUN_004f6810, reads neither argument.
        CFXMeshAppearancePropertySet* const set = MeshProps();
        void* const meshIDArg = reinterpret_cast<void*>((std::uintptr_t)set->m_MeshID);
        void* const meshNameArg = set->m_MeshName.m_Buffer;
        IFxMeshFactory* const factory = g_FXMeshFactory;
        if (factory->CreateMesh(meshIDArg, meshNameArg, worldSix, &mesh) != 0)
        {
            if (mesh != nullptr)
                mesh->Release();
            return GR_OK;
        }

        // MeshApp_UseParticleTransform: World * (the caller's LOCAL position) * the
        // animated transform at Age / Duration, into IFxMesh slot 3. The transform is always
        // present (built by FUN_06224710, filled in place by the .ale reader), so retail
        // tests only the byte.
        if (set->m_UseParticleTransform != 0)
        {
            Transform anim = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                               { 0.0f, 0.0f, 0.0f } };
            {
                const float phase = age / duration;
                set->m_ParticleTransform->Evaluate(m_AppearanceOuterTime, phase, &anim);
            }
            const Transform t = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                  { six[0], six[1], six[2] } };
            Transform a;
            math->MulTransform(a,
                               *world12,
                               t); // +0x1C
            Transform b;
            math->MulTransform(b,
                               a,
                               anim); // +0x1C
            mesh->SetTransform(&b);
        }

        // A counted local copy, released by FUN_06225940.
        IFxMesh* const localMesh = mesh;
        if (localMesh != nullptr)
            localMesh->AddRef();

        PooledParticle* const particle = static_cast<PooledParticle*>(AllocPoolItem(&g_PoolMesh));
        if (particle != nullptr)
        {
            // The caller's Six (not the transformed copy); the mesh through FUN_062257b0
            // (AddRef, no Release of the old).
            particle->pos = {six[0], six[1], six[2]};
            particle->vel = {six[3], six[4], six[5]};
            particle->appearance = this;
            particle->duration = duration;
            particle->age = age;
            PooledMeshParticle* const meshParticle = reinterpret_cast<PooledMeshParticle*>(particle);
            AssignComPtr(reinterpret_cast<IDAComponent**>(&meshParticle->mesh), localMesh);
            particle->invDuration = 1.0f / particle->duration;
        }

        // FUN_06226690 appends the item to this+0xb4 -- a null item included, which faults
        // on its first store as retail does. m_LiveInstanceCount is the port's count.
        AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        ++m_LiveInstanceCount;

        if (localMesh != nullptr)
            localMesh->Release();

        if (mesh != nullptr)
            mesh->Release();
        return GR_OK;
    }

    // FUN_06225470 (mesh node vtable 0x0624dd90 +0xC; outer +0x14). Dead fields are erased
    // from the array (FUN_06226600). Live particles (Age <= Life or unordered) move and
    // tick their IFxMesh (slot 5, Dt); dead ones go through FUN_062257f0. Retail keeps no
    // count on this list; m_LiveInstanceCount is the port's. Last, the bounds (FUN_06225000)
    // are computed into an unused local, kept for their math-engine side effects.
    Genresult DACOM_API CFXMeshAppearance::UpdateNode(float dt)
    {
        m_Age += dt;
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        IDAComponent** field = m_AssociatedFields;
        IDAComponent** fieldEnd = m_AssociatedFields + m_FieldCount;
        while (field != fieldEnd)
        {
            if ((unsigned char)AsFXNode(*field)->IsNodeDead() != 0)
            {
                field = EraseAssociatedField(field);
                fieldEnd = m_AssociatedFields + m_FieldCount;
                continue;
            }
            AsFXNode(*field)->BeginField(static_cast<IGenericFx*>(this));
            PooledParticle* fieldParticle = m_InstanceListHead;
            while (fieldParticle != nullptr)
            {
                AsFXNode(*field)->ApplyFieldToVel(&fieldParticle->pos.x, &fieldParticle->age);
                fieldParticle = fieldParticle->next;
            }
            AsFXNode(*field)->EndField();
            ++field;
        }

        const unsigned long dtBits = BitCast<unsigned long>(dt);
        PooledParticle* particle = m_InstanceListHead;
        while (particle != nullptr)
        {
            particle->age += dt;
            if (!IsMeshParticleExpired(*particle))
            {
                float step[3];
                MeshParticleStep(*particle, dt, step);
                particle->pos.x += step[0];
                particle->pos.y += step[1];
                particle->pos.z += step[2];
                IFxMesh* const particleMesh = reinterpret_cast<PooledMeshParticle*>(particle)->mesh;
                particleMesh->Update(reinterpret_cast<void*>((std::uintptr_t)dtBits));
                particle = particle->next;
            }
            else
            {
                PooledParticle* const next = particle->next;
                UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
                --m_LiveInstanceCount;
                ReleaseAppearancePoolItem(&g_PoolMesh, particle);
                particle = next;
            }
        }
        float bounds[4];
        GetBoundingSphere(bounds);
        return GR_OK;
    }

    // FUN_06225240. Reached from the outer
    // +0x10 thunk FUN_06226e60 (this+0xc, both stack arguments passed through).
    //   The shared compose FUN_062401a0 first; then per instance with a mesh: with
    //   MeshApp_UseParticleTransform the spawn's World * T * Anim, else the mesh's own
    //   transform (slot 4) with the translation replaced by the world position; both into
    //   mesh slot 3.
    Genresult DACOM_API CFXMeshAppearance::ComposeNodeTransform(void* unused, const Transform* parent)
    {
        const Genresult result = CGenericFXObjectBase::ComposeNodeTransform(unused, parent);
        if (result != GR_OK)
            return result;

        Transform* world = nullptr;
        GetNodeTransform(0, &world);

        PooledParticle* item = m_InstanceListHead;
        while (item != nullptr)
        {
            IFxMesh* const mesh = reinterpret_cast<PooledMeshParticle*>(item)->mesh;
            if (mesh != nullptr)
            {
                CI3DMathEngine* const math = Acquire3DMath();
                CFXMeshAppearancePropertySet* const set = MeshProps();
                if (set->m_UseParticleTransform != 0)
                {
                    Transform anim = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                       { 0.0f, 0.0f, 0.0f } };
                    {
                        const float phase = item->age / item->duration;
                        set->m_ParticleTransform->Evaluate(m_AppearanceOuterTime, phase, &anim);
                    }
                    const Transform t = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                          { item->pos.x, item->pos.y, item->pos.z } };
                    Transform x;
                    math->MulTransform(x,
                                       *world,
                                       t); // +0x1C
                    Transform y;
                    math->MulTransform(y,
                                       x,
                                       anim); // +0x1C
                    mesh->SetTransform(&y);
                }
                else
                {
                    Transform m;
                    m = *mesh->GetTransform();
                    Vector worldPos;
                    math->TransformXform(worldPos,
                                         *world,
                                         item->pos); // +0x28
                    m.translation = worldPos;
                    mesh->SetTransform(&m);
                }
            }
            item = item->next;
        }
        return result;
    }

    // FUN_062256a0, reached through the outer +0x18
    // thunk FUN_06226ea0: IFxMesh slot 6 per instance with DAT_06257908, the draw walk's
    // camera cookie; no null check on the mesh (an item is linked only after the factory
    // handed one out).
    Genresult DACOM_API CFXMeshAppearance::DrawOrEnqueue()
    {
        PooledParticle* item = m_InstanceListHead;
        while (item != nullptr)
        {
            IFxMesh* const mesh = reinterpret_cast<PooledMeshParticle*>(item)->mesh;
            mesh->Render(reinterpret_cast<void*>((std::uintptr_t)g_DrawCookie));
            item = item->next;
        }
        return GR_OK;
    }

    CFXParticleAppearance::CFXParticleAppearance(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_ParticlePropertySet(nullptr)
    {
    }

    CFXParticleAppearance::~CFXParticleAppearance()
    {
    }

    // FUN_0622f550: operator_new(0xa8) (cached at node+0xc0).
    void CFXParticleAppearance::CreatePropertySet()
    {
        AdoptPropertySet(new CFXParticleAppearancePropertySet());
    }

    void CFXParticleAppearance::OnPropertySetChanged()
    {
        m_ParticlePropertySet = static_cast<CFXParticleAppearancePropertySet*>(m_PropertySet);
    }

    // LAB_06232170: the records draw through their child effects; nothing goes into a
    // batched buffer.
    Genresult DACOM_API CFXParticleAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // LAB_06232180: 0, as the vertex count.
    Genresult DACOM_API CFXParticleAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // FUN_0622f480: as basic's clone, with the set cache at +0xc0.
    Genresult DACOM_API CFXParticleAppearance::CloneNode(IDAComponent** out)
    {
        CFXParticleAppearance* const node = new (std::nothrow) CFXParticleAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        node->m_ParticlePropertySet = m_ParticlePropertySet;
        *out = node;
        return GR_OK;
    }

    // FUN_06231930: UseDynamicRotation bit 0, SmoothRotation bit 1 of +0xa0.
    Genresult DACOM_API CFXParticleAppearancePropertySet::GetPropBool(unsigned long hash,
                                                                      unsigned char* out)
    {
        if (hash == PARTICLE_USE_DYNAMIC_ROTATION_HASH)
        {
            *out = (unsigned char)(m_Flags & PARTICLE_FLAG_USE_DYNAMIC_ROTATION);
            return GR_OK;
        }
        if (hash == PARTICLE_SMOOTH_ROTATION_HASH)
        {
            *out = (unsigned char)((m_Flags >> 1) & 1);
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // FUN_06231980.
    Genresult DACOM_API CFXParticleAppearancePropertySet::SetPropBool(unsigned long hash,
                                                                      unsigned char value)
    {
        unsigned long mask = 0;
        if (hash == PARTICLE_USE_DYNAMIC_ROTATION_HASH)
            mask = PARTICLE_FLAG_USE_DYNAMIC_ROTATION;
        else if (hash == PARTICLE_SMOOTH_ROTATION_HASH)
            mask = PARTICLE_FLAG_SMOOTH_ROTATION;
        else
            return GR_ALE_CREATE_FAIL;
        if (value != 0)
            m_Flags |= mask;
        else
            m_Flags &= ~mask;
        return GR_OK;
    }

    // FUN_06231ad0; else FUN_0623f9a0.
    Genresult DACOM_API CFXParticleAppearancePropertySet::GetPropName(unsigned long hash,
                                                                      const char** out)
    {
        if (hash == PARTICLE_LIFE_NAME_HASH)
        {
            *out = m_LifeName.m_Buffer;
            return GR_OK;
        }
        if (hash == PARTICLE_DEATH_NAME_HASH)
        {
            *out = m_DeathName.m_Buffer;
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropName(hash, out);
    }

    // FUN_06231b20; else FUN_0623f9e0.
    Genresult DACOM_API CFXParticleAppearancePropertySet::SetPropName(unsigned long hash,
                                                                      const char* text)
    {
        if (hash == PARTICLE_LIFE_NAME_HASH)
        {
            m_LifeName.Assign(text);
            return GR_OK;
        }
        if (hash == PARTICLE_DEATH_NAME_HASH)
        {
            m_DeathName.Assign(text);
            return GR_OK;
        }
        return CFXNodePropertySet::SetPropName(hash, text);
    }

    // +0x3c is FUN_06244330 itself (CFXAppearancePropertySet's).

    // FUN_06231cf0: FUN_06244320, then the table 0x06256780 unless it returned non-zero.
    int DACOM_API CFXParticleAppearancePropertySet::EnumerateProps(
        NodePropertyRowCallback callback, void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_ParticlePropertyRows, callback, context);
    }

    // ---- CFXParticleAppearance ----
    //
    // [node+0xc0] is the class's own property set (the 0xa8 object FUN_0622f550 builds and
    // FUN_0622f480 copies into every clone): +0x70/+0x74 the ParticleApp_LifeName
    // buffer/length (hash 0x0ec7a290, setter LAB_0622f270 / FUN_06231b20), +0x90/+0x94
    // ParticleApp_DeathName (0x03b76e6c), +0xa0 the UseDynamicRotation / SmoothRotation
    // bits. In the spawn two calls interleave: &child is pushed first, then
    // IAlchemy::HashNodeName(name) leaves the hash on the stack for
    // IFxEffectLibrary::CreateEffect([node+0x18], hash, &child).
    namespace
    {
        ParticleAppRecord* AsParticleRecord(PooledParticle* record)
        {
            return reinterpret_cast<ParticleAppRecord*>(record);
        }

        // FUN_062306c0, used by SpawnParticle's Child and Held unwind scopes.
        struct ParticleEffectReference
        {
            ParticleEffectReference() : m_Value(nullptr), m_ReleaseOnDestruction(true) {}
            explicit ParticleEffectReference(IFxEffect* effect)
                : m_Value(effect), m_ReleaseOnDestruction(true)
            {
                if (m_Value != nullptr)
                    m_Value->AddRef();
            }
            ~ParticleEffectReference() noexcept(false)
            {
                if (m_ReleaseOnDestruction)
                    Reset();
            }
            ParticleEffectReference(const ParticleEffectReference&) = delete;
            ParticleEffectReference& operator=(const ParticleEffectReference&) = delete;

            void Reset()
            {
                // SpawnParticle disarms its unwind state before the normal Release call.
                m_ReleaseOnDestruction = false;
                if (m_Value != nullptr)
                {
                    m_Value->Release();
                    m_Value = nullptr;
                }
            }

            IFxEffect* m_Value;
            bool m_ReleaseOnDestruction;
        };

        CI3DMathEngine* ParticleMath()
        {
            CI3DMathEngine* math = Shared3DMath();
            return math;
        }

        // FUN_062307f0: preserve aliased inputs until the service returns.
        void MultiplyParticleQuaternions(Quaternion& out, const Quaternion& a,
            const Quaternion& b)
        {
            Quaternion product;
            ParticleMath()->MulQuat(product, a, b);
            out = product;
        }

#pragma optimize("", off)
#pragma float_control(except, on, push)
        // The Newton terms retain LengthSquared; only the integer seed sees its float store.
        __declspec(noinline) double ParticleInverseSqrt(const double& lengthSquared)
        {
            const float roundedLengthSquared = (float)lengthSquared;
            const std::int32_t lengthBits = BitCast<std::int32_t>(roundedLengthSquared);
            const std::uint32_t guessBits = 0x5f3759df -
                (std::uint32_t)(lengthBits >> 1);
            const float guess = BitCast<float>(guessBits);
            const double guessSquared = (double)guess * guess;
            return (1.5 - ((guessSquared * lengthSquared) * 0.5)) * guess;
        }

        // FUN_06230690 retains the complete XYZ sum through its square root.
        __declspec(noinline) double ParticleAxisLength(const float* axis)
        {
            const double z = axis[2];
            const double y = axis[1];
            const double x = axis[0];
            const double squareX = x * x;
            const double squareY = y * y;
            const double sumXy = squareX + squareY;
            const double squareZ = z * z;
            const double lengthSquared = sumXy + squareZ;
            return ComputeAlchemyFpuSquareRoot(lengthSquared);
        }

        // FUN_06206c40 calculates all three Z/Y/X products before X/Y/Z stores.
        __declspec(noinline) void ScaleParticleQuaternionVector(Quaternion& out,
            const float* axis, const float& scale)
        {
            const double z = (double)scale * axis[2];
            const double y = (double)scale * axis[1];
            const double x = (double)scale * axis[0];
            StoreAlchemyFpuFloat(out.x, x);
            StoreAlchemyFpuFloat(out.y, y);
            StoreAlchemyFpuFloat(out.z, z);
        }
#pragma float_control(pop)
#pragma optimize("", on)

        // About -pi/4, exactly as retail's double DAT_0624e7f0 holds it
        // (0xbfe921fb51000000 = -0.7853981573134661, read from the PE bytes).
        double ParticleTwistAngle()
        {
            return BitCast<double>(0xbfe921fb51000000ull);
        }

        // One sphere of FUN_0622fa10's merge, after the first: Out grows to hold Child.
        // bInlineLength selects the second child's shape (inline (y*y + z*z) + x*x,
        // FUN_06206b30 * LenSq, FUN_06206b80 add) over the first's (FUN_06206ad0 length,
        // component adds); the arithmetic is otherwise the same.
#pragma optimize("", off)
#pragma float_control(except, on, push)
        __declspec(noinline) void MergeParticleSphere(float* out, const float* child,
                                                       bool inlineLength)
        {
            // FUN_06206c10 calculates Z/Y/X before the three X/Y/Z float stores.
            const double differenceZ = (double)child[2] - out[2];
            const double differenceY = (double)child[1] - out[1];
            const double differenceX = (double)child[0] - out[0];
            float d[3];
            StoreAlchemyFpuFloat(d[0], differenceX);
            StoreAlchemyFpuFloat(d[1], differenceY);
            StoreAlchemyFpuFloat(d[2], differenceZ);
            double lenSq;
            if (inlineLength)
            {
                const double squareY = (double)d[1] * d[1];
                const double squareZ = (double)d[2] * d[2];
                const double sumYz = squareY + squareZ;
                const double squareX = (double)d[0] * d[0];
                const float roundedLength = (float)(sumYz + squareX);
                lenSq = roundedLength;
            }
            else
            {
                const double z = d[2];
                const double y = d[1];
                const double x = d[0];
                const double squareX = x * x;
                const double squareY = y * y;
                const double sumXy = squareX + squareY;
                const double squareZ = z * z;
                lenSq = sumXy + squareZ;
            }
            const double dist = ParticleInverseSqrt(lenSq) * lenSq;
            const volatile float roundedDist = (float)dist;
            // Containment only for an ordered less on the unrounded sum.
            if (dist + out[3] < child[3])
            {
                std::memcpy(out, child, 4 * sizeof(float));
                return;
            }
            // Returns only for an ordered less, using the stored distance.
            if ((double)child[3] + roundedDist < out[3])
                return;
            const float newRadius = (float)(
                (((double)child[3] + roundedDist) + out[3]) * 0.5);
            // An ordered less-or-equal skips the shift; unordered shifts.
            if (!((double)roundedDist <= 1e-06))
            {
                const double inv = 1.0 / roundedDist;
                StoreAlchemyFpuFloat(d[0], inv * d[0]);
                StoreAlchemyFpuFloat(d[1], inv * d[1]);
                StoreAlchemyFpuFloat(d[2], inv * d[2]);
                const float step = (float)((double)newRadius - out[3]);
                const double productZ = (double)step * d[2];
                const double productY = (double)step * d[1];
                const double productX = (double)step * d[0];
                float offset[3];
                StoreAlchemyFpuFloat(offset[0], productX);
                StoreAlchemyFpuFloat(offset[1], productY);
                StoreAlchemyFpuFloat(offset[2], productZ);
                StoreAlchemyFpuFloat(out[0], (double)offset[0] + out[0]);
                StoreAlchemyFpuFloat(out[1], (double)offset[1] + out[1]);
                StoreAlchemyFpuFloat(out[2], (double)offset[2] + out[2]);
            }
            out[3] = newRadius;
        }
#pragma float_control(pop)
#pragma optimize("", on)
    } // namespace

    // FUN_0622ff00: moves the record and poses its life effect (+0x6c, IFxEffect slot 3,
    // no null test).
    //   UseDynamicRotation: orient along the velocity (fast rsqrt; |N.y| < 0.99f,
    //     DAT_0624e7f8, picks the axis, otherwise a -pi/4 twist about z is applied).
    //   SmoothRotation: Speed < 0.5f slerps towards identity by (Dt + [+0x68]) + 0.01f,
    //     else by Speed * Dt, clamped to 1; +0x68 is zeroed first.
#pragma float_control(except, on, push)
    __declspec(noinline) void CFXParticleAppearance::IntegrateRecord(PooledParticle* record,
                                                                 const float& dt)
    {
        ParticleAppRecord* const r = AsParticleRecord(record);
        const volatile float stepZ = (float)((double)dt * record->vel.z);
        const volatile float stepY = (float)((double)dt * record->vel.y);
        const volatile float stepX = (float)((double)dt * record->vel.x);
        record->pos.x = (float)((double)stepX + record->pos.x);
        record->pos.y = (float)((double)stepY + record->pos.y);
        record->pos.z = (float)((double)stepZ + record->pos.z);

        Transform m;
        FillIdentity3X3(&m.rotation);
        m.translation = record->pos;

        const unsigned long flags = ParticleProps()->m_Flags; // [[node+0xc0]+0xa0]
        if ((flags & PARTICLE_FLAG_USE_DYNAMIC_ROTATION) != 0)
        {
            float n[3];
            std::memcpy(n, &record->vel.x, sizeof(n));
            const float lenSqA = (float)(
                ((double)n[2] * n[2] + (double)n[0] * n[0]) +
                (double)n[1] * n[1]);
            const double roundedNormalLength = lenSqA;
            const double invLen = ParticleInverseSqrt(roundedNormalLength);
            StoreAlchemyFpuFloat(n[0], (double)n[0] * invLen);
            StoreAlchemyFpuFloat(n[1], (double)n[1] * invLen);
            const double nz = invLen * n[2];
            const volatile double speedZ = record->vel.z;
            const volatile double speedY = record->vel.y;
            const volatile double speedX = record->vel.x;
            const double squareX = speedX * speedX;
            const double squareY = speedY * speedY;
            const double sumXy = squareX + squareY;
            const double squareZ = speedZ * speedZ;
            const double lenSqB = sumXy + squareZ;
            const float speed = (float)(ParticleInverseSqrt(lenSqB) * lenSqB);

            Quaternion q;
            // >= 0.99 or unordered takes the other axis.
            if (std::fabs((double)n[1]) < 0.9900000095367432)
            {
                const float axis[3] = {(float)nz, 0.0f, -n[0]};
                const double half = std::acos((double)n[1]) * 0.5;
                const volatile float storedHalf = (float)half;
                const float sine = (float)ComputeAlchemyFpuSine(half);
                const float scale = (float)((double)sine / ParticleAxisLength(axis));
                const double roundedHalf = storedHalf;
                const float cosine = (float)ComputeAlchemyFpuCosine(roundedHalf);
                q.w = cosine;
                ScaleParticleQuaternionVector(q, axis, scale);
            }
            else
            {
                const float axis[3] = {0.0f, (float)(-nz), n[1]};
                const double half = std::acos((double)n[0]) * 0.5;
                const volatile float storedHalf = (float)half;
                const float sine = (float)ComputeAlchemyFpuSine(half);
                const float scale = (float)((double)sine / ParticleAxisLength(axis));
                Quaternion q1;
                const double roundedHalf = storedHalf;
                const float cosine = (float)ComputeAlchemyFpuCosine(roundedHalf);
                q1.w = cosine;
                ScaleParticleQuaternionVector(q1, axis, scale);
                const float twistAxis[3] = {0.0f, 0.0f, 1.0f};
                const double twist = ParticleTwistAngle();
                const float twistSine = (float)ComputeAlchemyFpuSine(twist);
                const float twistScale = (float)(
                    (double)twistSine / ParticleAxisLength(twistAxis));
                Quaternion q2;
                const float twistCosine = (float)ComputeAlchemyFpuCosine(twist);
                q2.w = twistCosine;
                ScaleParticleQuaternionVector(q2, twistAxis, twistScale);
                MultiplyParticleQuaternions(q, q1, q2);
            }
            r->velQuat = q;
            r->blend = 0.0f;

            Matrix rotation;
            // Retail reloads the class cache after the MulQuat callback.
            if ((ParticleProps()->m_Flags & PARTICLE_FLAG_SMOOTH_ROTATION) != 0)
            {
                // Speed >= 0.5 (or unordered) takes Speed * Dt.
                if (speed < 0.5f)
                {
                    r->velQuat.w = 1.0f;
                    r->velQuat.x = 0.0f;
                    r->velQuat.y = 0.0f;
                    r->velQuat.z = 0.0f;
                    r->blend = ((double)dt + r->blend) +
                        (double)BitCast<float>(0x3c23d70au); // DAT_0624c350
                }
                else
                {
                    r->blend = (double)speed * dt;
                }
                if (r->blend > 1.0f)
                    r->blend = 1.0f;
                // Capture the raw interpolation word before lazy creation.
                float slerpWeight;
                BitCopy(slerpWeight, r->blend);
                Quaternion slerped;
                // QuatSlerp (+0x58) with the weight pushed as a raw dword.
                I3DMathEngineQuatSlerpRaw(ParticleMath(), slerped,
                    r->blendQuat,
                    r->velQuat, &slerpWeight);
                r->blendQuat = slerped;
                ParticleMath()->QuaternionToMatrix(rotation,
                    r->blendQuat); // +0x54
            }
            else
            {
                ParticleMath()->QuaternionToMatrix(rotation,
                    r->velQuat); // +0x54
            }
            m.rotation = rotation;
        }

        r->lifeEffect->SetTransform(1, &m);
    }
#pragma float_control(pop)

    // FUN_062306e0 (the list, &next, record): FUN_062308c0 unlinks and yields the next
    // record, FUN_06230600's teardown runs on +0x6c/+0x70 (FreePoolItem's particle branch)
    // and FUN_0623ecf0 returns the record to [list+8] = g_PoolParticle.
    PooledParticle* CFXParticleAppearance::EraseRecord(PooledParticle* record)
    {
        PooledParticle* const next = record->next;
        UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, record);
        ReleaseAppearancePoolItem(&g_PoolParticle, record);
        return next;
    }

    // FUN_0622f6a0, always returns 0. A full pool (DAT_06257ad4 == 0) evicts the oldest
    // record through its owner (FUN_0622f880 -> FUN_062306e0). An empty LifeName or no
    // IAlchemy (DAT_06257b98) spawns nothing; DAT_06257b90 (the effect library) is not
    // tested. FUN_06231470 appends the record even when the allocation failed. The child
    // gets slot 6 / slot 14 only when node+0x8c != 0 / node+0x90 != 1.
    Genresult DACOM_API CFXParticleAppearance::SpawnParticle(const float* six, float age, float duration)
    {
        if (g_PoolParticle.freeCount == 0)
        {
            PooledParticle* const oldest =
                ParticleFromUsedLink(&g_PoolParticle, g_PoolParticle.usedHead);
            CFXParticleAppearance* const owner = static_cast<CFXParticleAppearance*>(
                oldest->appearance);
            owner->EraseRecord(oldest);
        }

        const FXHashedName& lifeNameString = ParticleProps()->m_LifeName;
        if (lifeNameString.m_Length == 0)
            return GR_OK;
        const char* const lifeName = lifeNameString.m_Buffer;

        ParticleEffectReference child;
        if (g_RuntimeAlchemy == nullptr)
            return GR_OK;

        IAlchemy* const alchemy = g_RuntimeAlchemy;
        IFxEffectLibrary* const library = g_RuntimeEffectLibrary;
        const unsigned long key = alchemy->HashNodeName(lifeName);
        if (library->CreateEffect(static_cast<IGenericFx*>(this),
                                  reinterpret_cast<void*>((std::uintptr_t)key),
                                  &child.m_Value) == GR_OK)
        {
            ParticleEffectReference held(child.m_Value);
            float capturedSix[6];
            std::memcpy(capturedSix, six, sizeof(capturedSix));

            ParticleAppRecord* const record =
                static_cast<ParticleAppRecord*>(AllocPoolItem(&g_PoolParticle));
            if (record != nullptr)
            {
                // FUN_06231d30.
                record->base.appearance = this;
                std::memcpy(&record->base.pos.x, capturedSix, sizeof(capturedSix));
                record->base.duration = duration;
                record->base.age = age;
                record->lifeEffect = held.m_Value;
                if (held.m_Value != nullptr)
                    held.m_Value->AddRef();
                InitializeParticleReciprocal(*record);
            }
            AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail,
                               record != nullptr ? &record->base : nullptr);
            held.Reset();

            ParticleAppRecord* const tail = AsParticleRecord(m_InstanceListTail);
            tail->UnusedSpawnWords_0x30[0] = 0;
            tail->UnusedSpawnWords_0x30[1] = 0x3f800000;
            tail->UnusedSpawnWords_0x30[2] = 0;
            tail->UnusedSpawnWords_0x4c[0] = 0x3f800000;
            tail->UnusedSpawnWords_0x4c[1] = 0;
            tail->UnusedSpawnWords_0x4c[2] = 0;
            tail->blendQuat.w = 1.0f;
            tail->blendQuat.z = 0.0f;
            tail->blendQuat.y = 0.0f;
            tail->blendQuat.x = 0.0f;
            tail->velQuat.w = 1.0f;
            tail->velQuat.z = 0.0f;
            tail->velQuat.y = 0.0f;
            tail->velQuat.x = 0.0f;
            tail->blend = 0.0f;
            IntegrateRecord(m_InstanceListTail, 0.0f);

            if (IsNonzeroParticleField(m_AppearanceOuterTime))
                ForwardEffectFloat(child.m_Value, &IFxEffect::SetOuterTime, m_AppearanceOuterTime);
            if (IsNonunitParticleField(m_LODInput))
                ForwardEffectFloat(child.m_Value, &IFxEffect::SetLODInput, m_LODInput);
        }
        return GR_OK;
    }
    // FUN_06230370, always returns 0. Fields apply only to records with Age < Duration.
    // A record that just ran out stops its life effect (slot 13(1)) unless slot 11(7)
    // reports it finished; an expired record is erased (FUN_062306e0) only once both its
    // life and death effects report finished.
    Genresult DACOM_API CFXParticleAppearance::UpdateNode(float dt)
    {
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        ApplyFieldsToPool(this, true);

        PooledParticle* record = m_InstanceListHead;
        while (record != nullptr)
        {
            ParticleAppRecord* const r = AsParticleRecord(record);
            if (record->age <= record->duration)
            {
                record->age = dt + record->age;
                if (!(record->age > record->duration))
                    IntegrateRecord(record, dt);
                else if ((unsigned char)(
                             r->lifeEffect->IsFinished(reinterpret_cast<void*>(7))) == 0)
                    r->lifeEffect->DestroyNodes(reinterpret_cast<void*>(1));
                record = record->next;
                continue;
            }
            if ((unsigned char)r->lifeEffect->IsFinished(reinterpret_cast<void*>(7)) == 0)
            {
                record = record->next;
                continue;
            }
            if (r->deathEffect != nullptr &&
                (unsigned char)r->deathEffect->IsFinished(reinterpret_cast<void*>(7)) == 0)
            {
                record = record->next;
                continue;
            }
            record = EraseRecord(record);
        }
        return GR_OK;
    }

    // FUN_0622fcf0: spawns the death effect (+0x70) of each record strictly past its
    // Duration (ordered) that has none yet, when m_DeathName is set and both DAT_06257b90 and
    // DAT_06257b98 are bound; then the shared compose FUN_062401a0.
    Genresult DACOM_API CFXParticleAppearance::ComposeNodeTransform(void* unused,
                                                                   const Transform* parent)
    {
        if (ParticleProps()->m_DeathName.m_Length != 0)
        {
            PooledParticle* record = m_InstanceListHead;
            while (record != nullptr)
            {
                ParticleAppRecord* const r = AsParticleRecord(record);
                if (r->deathEffect == nullptr && record->age > record->duration &&
                    g_RuntimeEffectLibrary != nullptr && g_RuntimeAlchemy != nullptr)
                {
                    IAlchemy* const alchemy = g_RuntimeAlchemy;
                    IFxEffectLibrary* const library =
                        g_RuntimeEffectLibrary;
                    const unsigned long key = alchemy->HashNodeName(ParticleProps()->m_DeathName.m_Buffer);
                    if (library->CreateEffect(
                            static_cast<IGenericFx*>(this),
                            reinterpret_cast<void*>((std::uintptr_t)key),
                            &r->deathEffect) == GR_OK)
                    {
                        Transform m = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                       {0.0f, 0.0f, 0.0f}};
                        // Position dwords copied without conversion.
                        m.translation = record->pos;
                        r->deathEffect->SetTransform(1, &m);
                        if (IsNonzeroParticleField(m_AppearanceOuterTime))
                            ForwardEffectFloat(r->deathEffect, &IFxEffect::SetOuterTime,
                                               m_AppearanceOuterTime);
                        if (IsNonunitParticleField(m_LODInput))
                            ForwardEffectFloat(r->deathEffect, &IFxEffect::SetLODInput, m_LODInput);
                    }
                }
                record = record->next;
            }
        }
        return CGenericFXObjectBase::ComposeNodeTransform(unused, parent);
    }
    // FUN_0622f8b0: node+0x8c, then the original argument to each life/death effect
    // (IFxEffect slot 6).
    Genresult DACOM_API CFXParticleAppearance::SetNodeOuterTime(float outerTime)
    {
        m_AppearanceOuterTime = outerTime;
        ForwardChildFloat(&IFxEffect::SetOuterTime, outerTime);
        return GR_OK;
    }

    // FUN_0622f960: node+0x90, then slot 14 on each child with the original argument.
    Genresult DACOM_API CFXParticleAppearance::SetNodeLODInput(float lodInput)
    {
        m_LODInput = lodInput;
        ForwardChildFloat(&IFxEffect::SetLODInput, lodInput);
        return GR_OK;
    }

    // FUN_0622fa10: every child effect's sphere (IFxEffect slot 15) that answers 0 is
    // merged (MergeParticleSphere); none at all -> -1.
    Genresult DACOM_API CFXParticleAppearance::GetBoundingSphere(float* outSphere)
    {
        unsigned long merged = 0;
        PooledParticle* record = m_InstanceListHead;
        while (record != nullptr)
        {
            ParticleAppRecord* const r = AsParticleRecord(record);
            float child[4];
            if (r->lifeEffect != nullptr && r->lifeEffect->GetBoundingSphere(child) == GR_OK)
            {
                if (merged == 0)
                {
                    std::memcpy(outSphere, child, sizeof(child));
                }
                else
                {
                    MergeParticleSphere(outSphere, child, false);
                }
                ++merged;
            }
            if (r->deathEffect != nullptr && r->deathEffect->GetBoundingSphere(child) == GR_OK)
            {
                if (merged == 0)
                {
                    std::memcpy(outSphere, child, sizeof(child));
                }
                else
                {
                    MergeParticleSphere(outSphere, child, true);
                }
                ++merged;
            }
            record = record->next;
        }
        return merged == 0 ? GR_GENERIC : GR_OK;
    }

} // namespace AlchemyImpl
