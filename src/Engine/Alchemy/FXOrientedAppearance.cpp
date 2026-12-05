// CFXOrientedAppearance: the quad in the node's local frame per particle, its update, spawn,
// bounds and draw.
// Declared in FXOrientedAppearance.h.
//
// Retail: alchemy.dll.

#include "FXOrientedAppearance.h"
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
        g_OrientedDrawContext.m_PrimCount = 0;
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
        if (!g_OrientedDrawContext.Begin(4, vertCount, indexCount))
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
                const long count = g_OrientedDrawContext.m_VertCount;
                indices[corner] = (unsigned short)g_OrientedDrawContext.m_RequestedVerts;
                if (count > (long)g_OrientedDrawContext.m_RequestedVerts)
                    continue;
                AlchemyVertex* const vertex = g_OrientedDrawContext.m_LockedVerts;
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
                g_OrientedDrawContext.m_LockedVerts = vertex + 1;
                ++g_OrientedDrawContext.m_VertCount;
            }
            StoreQuadIndices(g_OrientedDrawContext, indices[0], indices[1], indices[2], indices[3]);
        }
        if (g_OrientedDrawContext.End() == 0)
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
        g_OrientedDrawContext.Draw();
        return GR_OK;
    }
    #pragma float_control(pop)

} // namespace AlchemyImpl
