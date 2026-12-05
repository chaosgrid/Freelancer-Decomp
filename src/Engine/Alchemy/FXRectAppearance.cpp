// CFXRectAppearance: the node-local rectangle per particle, its update, spawn, bounds, draw
// and batch slots.
// Declared in FXRectAppearance.h.
//
// Retail: alchemy.dll.

#include "FXRectAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Port/BitCast.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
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
        g_RectDrawContext.m_PrimCount = 0;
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
        if (!g_RectDrawContext.Begin(4, vertCount, indexCount))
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
        return g_RectDrawContext.Begin(4, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // FUN_0623b1a0 (outer +0xA0): the perp body FUN_06235a60 on context DAT_06257b40 (math
    // engine cache DAT_06257b8c).
    Genresult DACOM_API CFXRectAppearance::EndBatchedDraw()
    {
        if (g_RectDrawContext.End() == 0)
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

        g_RectDrawContext.Draw();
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
            if ((long)context.m_VertCount > (long)context.m_RequestedVerts)
                indexA = (unsigned short)context.m_RequestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.m_LockedVerts;
                vertex->x = static_cast<float>(static_cast<double>(p1.x) - qx);
                vertex->diffuse = diffuse;
                vertex->y = static_cast<float>(static_cast<double>(p1.y) - qy);
                vertex->z = static_cast<float>(static_cast<double>(p1.z) - qz);
                vertex->u = static_cast<float>(UA);
                vertex->v = static_cast<float>(VA);
                context.m_LockedVerts = vertex + 1;
                indexA = context.m_VertCount;
                context.m_VertCount = (unsigned short)(context.m_VertCount + 1);
            }
            unsigned short indexB;
            const double VB = frameBlock[2];
            const double UB = frameBlock[1];
            if ((long)context.m_VertCount > (long)context.m_RequestedVerts)
                indexB = (unsigned short)context.m_RequestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.m_LockedVerts;
                vertex->x = static_cast<float>(static_cast<double>(qx) + p1.x);
                vertex->diffuse = diffuse;
                vertex->y = static_cast<float>(static_cast<double>(qy) + p1.y);
                vertex->z = static_cast<float>(static_cast<double>(qz) + p1.z);
                vertex->u = static_cast<float>(UB);
                vertex->v = static_cast<float>(VB);
                context.m_LockedVerts = vertex + 1;
                indexB = context.m_VertCount;
                context.m_VertCount = (unsigned short)(context.m_VertCount + 1);
            }
            unsigned short indexC;
            const double VC = frameBlock[4];
            const double UC = frameBlock[3];
            if ((long)context.m_VertCount > (long)context.m_RequestedVerts)
                indexC = (unsigned short)context.m_RequestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.m_LockedVerts;
                vertex->x = static_cast<float>(static_cast<double>(p0.x) - qx);
                vertex->diffuse = diffuse;
                vertex->y = static_cast<float>(static_cast<double>(p0.y) - qy);
                vertex->z = static_cast<float>(static_cast<double>(p0.z) - qz);
                vertex->u = static_cast<float>(UC);
                vertex->v = static_cast<float>(VC);
                context.m_LockedVerts = vertex + 1;
                indexC = context.m_VertCount;
                context.m_VertCount = (unsigned short)(context.m_VertCount + 1);
            }
            unsigned short indexD;
            const double VD = frameBlock[4];
            const double UD = frameBlock[1];
            if ((long)context.m_VertCount > (long)context.m_RequestedVerts)
                indexD = (unsigned short)context.m_RequestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.m_LockedVerts;
                vertex->x = static_cast<float>(static_cast<double>(p0.x) + qx);
                vertex->diffuse = diffuse;
                vertex->y = static_cast<float>(static_cast<double>(p0.y) + qy);
                vertex->z = static_cast<float>(static_cast<double>(p0.z) + qz);
                vertex->u = static_cast<float>(UD);
                vertex->v = static_cast<float>(VD);
                context.m_LockedVerts = vertex + 1;
                indexD = context.m_VertCount;
                context.m_VertCount = (unsigned short)(context.m_VertCount + 1);
            }
            StoreQuadIndices(context, indexA, indexB, indexC, indexD);
        }
    }

#pragma float_control(pop)

} // namespace AlchemyImpl
