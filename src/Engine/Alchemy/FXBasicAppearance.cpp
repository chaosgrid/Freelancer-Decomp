// CFXBasicAppearance: the camera-facing quad or triangle per particle, its update, spawn,
// bounds, draw and batch slots.
// Declared in FXBasicAppearance.h.
//
// Retail: alchemy.dll.

#include "FXBasicAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Port/BitCast.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cstdint>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
        // Retail FCOMP raises INVALID for quiet NaNs and still treats unordered as unequal.
        // Plain != lowers to quiet FUCOMPP, so preserve ordered relational comparisons.
        // Release /O2 reverses constant/field operands and x87 condition flags without this scope.
#pragma optimize("", off)
#pragma float_control(except, on, push)
        // Basic's unrounded scale uses signalling FCOMP before the zero-only return.
        __declspec(noinline) bool IsZeroBasicScale(const double& value)
        {
            return value <= 0.0 ? value >= 0.0 : false;
        }
#pragma float_control(pop)
#pragma optimize("", on)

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

        // Triangle indices: (I2,I1,I0), skipped when IndexCount + 2 > requested; +0xc += 1 --
        // FUN_06208b00 with the order reversed.
        void StoreTriangleIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                                  unsigned short i2)
        {
            context.SubmitTriangleIndices(i2, i1, i0);
        }
    } // namespace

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
        g_BasicDrawContext.m_PrimCount = 0;
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        const NameKey key = {"???", m_Descriptor->m_TextureCRC};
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
        if (!g_BasicDrawContext.Begin(4, vertCount, indexCount))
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
        return g_BasicDrawContext.Begin(4, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // FUN_062193b0 (outer +0xA0): blend from the set's m_BlendInfo (desc+0x68/+0x6c),
    // texture from node+0xbc, identity modelview, FUN_06241180 draw.
    Genresult DACOM_API CFXBasicAppearance::EndBatchedDraw()
    {
        if (g_BasicDrawContext.End() == 0)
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

        g_BasicDrawContext.Draw();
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
                const long count = g_BasicDrawContext.m_VertCount;
                indices[corner] = (unsigned short)g_BasicDrawContext.m_RequestedVerts;
                if (count > (long)g_BasicDrawContext.m_RequestedVerts)
                    continue;
                AlchemyVertex* const vertex = g_BasicDrawContext.m_LockedVerts;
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
                g_BasicDrawContext.m_LockedVerts = vertex + 1;
                ++g_BasicDrawContext.m_VertCount;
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
                const long count = g_BasicDrawContext.m_VertCount;
                indices[corner] = (unsigned short)g_BasicDrawContext.m_RequestedVerts;
                if (count > (long)g_BasicDrawContext.m_RequestedVerts)
                    continue;
                AlchemyVertex* const vertex = g_BasicDrawContext.m_LockedVerts;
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
                g_BasicDrawContext.m_LockedVerts = vertex + 1;
                ++g_BasicDrawContext.m_VertCount;
            }
            StoreTriangleIndices(g_BasicDrawContext, indices[0], indices[1], indices[2]);
        }
    }

} // namespace AlchemyImpl
