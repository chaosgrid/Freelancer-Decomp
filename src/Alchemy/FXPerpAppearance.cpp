// CFXPerpAppearance: the quad perpendicular to each particle's velocity, its update, spawn,
// bounds, draw and batch slots.
// Declared in FXPerpAppearance.h.
//
// Retail: alchemy.dll.

#include "FXPerpAppearance.h"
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
    // Helpers local to this file.
    namespace
    {
        // Perp's spawn tail (FUN_06235db0): the squared
        // distance of the spawn velocity from +X, and its Y and Z squares, are each
        // compared against DAT_0624eb68, whose bytes BE 37 86 35 are 0x358637BE,
        // about 1.0e-6.
        float PerpAxisParallelEpsilon()
        {
            return BitCast<float>(0x358637BEu);
        }
    } // namespace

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
        g_PerpDrawContext.m_PrimCount = 0;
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
        Vector* const axis = &static_cast<PooledPerpParticle*>(m_InstanceListTail)->axis;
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
        if (!g_PerpDrawContext.Begin(4, vertCount, indexCount))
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
        return g_PerpDrawContext.Begin(4, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // FUN_06235a60 (outer +0xA0): the fill wrote node-local vertices, so the modelview is
    // camera * node. The immediate draw FUN_06233170 runs the same sequence inline.
    Genresult DACOM_API CFXPerpAppearance::EndBatchedDraw()
    {
        if (g_PerpDrawContext.End() == 0)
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

        g_PerpDrawContext.Draw();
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

            Vector* const axis = &static_cast<PooledPerpParticle*>(particle)->axis;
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
            if ((long)context.m_VertCount > (long)context.m_RequestedVerts)
                indexA = (unsigned short)context.m_RequestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.m_LockedVerts;
                vertex->diffuse = diffuse;
                vertex->x = (float)(differenceX + position.x);
                vertex->y = (float)(differenceY + position.y);
                vertex->z = (float)(differenceZ + position.z);
                vertex->u = (float)u1;
                vertex->v = (float)v0;
                context.m_LockedVerts = vertex + 1;
                indexA = context.m_VertCount;
                context.m_VertCount = (unsigned short)(context.m_VertCount + 1);
            }
            const double vertexBY = (double)position.y - sumY;
            const float vertexBZ = (float)((double)position.z - sumZ);
            unsigned short indexB;
            if ((long)context.m_VertCount > (long)context.m_RequestedVerts)
                indexB = (unsigned short)context.m_RequestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.m_LockedVerts;
                vertex->z = vertexBZ;
                BitCopy(vertex->u, frameBlock[1]);
                vertex->x = (float)((double)position.x - sumX);
                vertex->diffuse = diffuse;
                BitCopy(vertex->v, frameBlock[2]);
                vertex->y = (float)vertexBY;
                context.m_LockedVerts = vertex + 1;
                indexB = context.m_VertCount;
                context.m_VertCount = (unsigned short)(context.m_VertCount + 1);
            }
            const double vertexCY = (double)sumY + position.y;
            const float vertexCZ = (float)((double)sumZ + position.z);
            unsigned short indexC;
            if ((long)context.m_VertCount > (long)context.m_RequestedVerts)
                indexC = (unsigned short)context.m_RequestedVerts;
            else
            {
                AlchemyVertex* const vertex = context.m_LockedVerts;
                vertex->z = vertexCZ;
                BitCopy(vertex->u, frameBlock[3]);
                vertex->x = (float)((double)sumX + position.x);
                vertex->diffuse = diffuse;
                BitCopy(vertex->v, frameBlock[4]);
                vertex->y = (float)vertexCY;
                context.m_LockedVerts = vertex + 1;
                indexC = context.m_VertCount;
                context.m_VertCount = (unsigned short)(context.m_VertCount + 1);
            }
            unsigned short indexD;
            if ((long)context.m_VertCount > (long)context.m_RequestedVerts)
                indexD = (unsigned short)context.m_RequestedVerts;
            else
            {
                AlchemyVertex vertex;
                vertex.v = frameBlock[4];
                vertex.u = frameBlock[1];
                vertex.diffuse = diffuse;
                vertex.z = (float)((double)position.z - differenceZ);
                vertex.y = (float)((double)position.y - differenceY);
                vertex.x = (float)((double)position.x - differenceX);
                AlchemyVertex* const out = context.m_LockedVerts;
                *out = vertex;
                context.m_LockedVerts = out + 1;
                indexD = context.m_VertCount;
                context.m_VertCount = (unsigned short)(context.m_VertCount + 1);
            }
            StoreQuadIndices(context, indexA, indexB, indexC, indexD);

        }
    }
#pragma float_control(pop)

} // namespace AlchemyImpl
