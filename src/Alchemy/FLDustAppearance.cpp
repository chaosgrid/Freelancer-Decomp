// CFLDustAppearance: the camera-space dust streaks, their update, spawn, bounds and draw.
// Declared in FLDustAppearance.h.
//
// Retail: alchemy.dll.

#include "FLDustAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "MathKernels.h"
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
        // Math engine vt+0x28 TransformXform, the call both fills make for a point through the
        // lazily cached engine DAT_06257a28.
        void CameraSpacePoint(const Transform* viewWorld, const float* point, float* out)
        {
            Acquire3DMath()->TransformXform(*reinterpret_cast<Vector*>(out),
                                            *viewWorld,
                                            *reinterpret_cast<const Vector*>(point));
        }
    } // namespace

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
        volatile unsigned short& indexCounter = g_DustDrawContext.m_PrimCount;
        vertCounter = 0;
        indexCounter = 0;
        const double storedDt = pendingDt;
        StoreAlchemyFpuFloat(m_LastDt, storedDt);
        const double nextAge = (double)dt + m_Age;
        StoreAlchemyFpuFloat(m_Age, nextAge);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;

        NameKey key;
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
        if (g_PoolDust.m_FreeCount == 0)
            EvictOldestListParticle(&g_PoolDust);

        PooledParticle* particle = static_cast<PooledParticle*>(g_PoolDust.AllocItem());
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

        float* lastViewPos = &static_cast<PooledDustParticle*>(m_InstanceListTail)->lastViewPos.x;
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

        if (g_DustDrawContext.Begin(4, vertCount, indexCount))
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
                float* lastView = &static_cast<PooledDustParticle*>(particle)->lastViewPos.x;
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
                        unsigned short i0 = (unsigned short)g_DustDrawContext.m_RequestedVerts;
                        if ((long)g_DustDrawContext.m_VertCount <= (long)g_DustDrawContext.m_RequestedVerts)
                        {
                            AlchemyVertex* const vert = g_DustDrawContext.m_LockedVerts;
                            StoreAlchemyFpuFloat(vert->x, (double)c[0] - dx);
                            vert->diffuse = diffuse;
                            StoreAlchemyFpuFloat(vert->y, firstY);
                            StoreAlchemyFpuFloat(vert->z, firstZ);
                            StoreAlchemyFpuFloat(vert->u, LoadAppearanceScalar(u1));
                            StoreAlchemyFpuFloat(vert->v, LoadAppearanceScalar(v0));
                            i0 = g_DustDrawContext.m_VertCount;
                            ++g_DustDrawContext.m_VertCount;
                            g_DustDrawContext.m_LockedVerts = vert + 1;
                        }
                        unsigned short i1 = (unsigned short)g_DustDrawContext.m_RequestedVerts;
                        if ((long)g_DustDrawContext.m_VertCount <= (long)g_DustDrawContext.m_RequestedVerts)
                        {
                            AlchemyVertex* const vert = g_DustDrawContext.m_LockedVerts;
                            StoreAlchemyFpuFloat(vert->x, (double)c[0] + sideX);
                            const double secondY = (double)c[1] + sideY;
                            vert->diffuse = diffuse;
                            StoreAlchemyFpuFloat(vert->y, secondY);
                            StoreAlchemyFpuFloat(vert->z, LoadAppearanceScalar(c[2]));
                            StoreAlchemyFpuFloat(vert->u, LoadAppearanceScalar(u1));
                            StoreAlchemyFpuFloat(vert->v, LoadAppearanceScalar(v1));
                            i1 = g_DustDrawContext.m_VertCount;
                            ++g_DustDrawContext.m_VertCount;
                            g_DustDrawContext.m_LockedVerts = vert + 1;
                        }
                        unsigned short i2 = (unsigned short)g_DustDrawContext.m_RequestedVerts;
                        if ((long)g_DustDrawContext.m_VertCount <= (long)g_DustDrawContext.m_RequestedVerts)
                        {
                            AlchemyVertex* const vert = g_DustDrawContext.m_LockedVerts;
                            StoreAlchemyFpuFloat(vert->x, (double)c[0] - sideX);
                            const double thirdY = (double)c[1] - sideY;
                            vert->diffuse = diffuse;
                            StoreAlchemyFpuFloat(vert->y, thirdY);
                            StoreAlchemyFpuFloat(vert->z, LoadAppearanceScalar(c[2]));
                            StoreAlchemyFpuFloat(vert->u, LoadAppearanceScalar(u0));
                            StoreAlchemyFpuFloat(vert->v, LoadAppearanceScalar(v0));
                            i2 = g_DustDrawContext.m_VertCount;
                            g_DustDrawContext.m_LockedVerts = vert + 1;
                            ++g_DustDrawContext.m_VertCount;
                        }
                        const double lastY = (double)c[1] + by;
                        float lastZ;
                        StoreAlchemyFpuFloat(lastZ, (double)c[2] + bz);
                        unsigned short i3 = (unsigned short)g_DustDrawContext.m_RequestedVerts;
                        if ((long)g_DustDrawContext.m_VertCount <= (long)g_DustDrawContext.m_RequestedVerts)
                        {
                            AlchemyVertex* const vert = g_DustDrawContext.m_LockedVerts;
                            StoreAlchemyFpuFloat(vert->x, (double)c[0] + bx);
                            vert->z = lastZ;
                            vert->diffuse = diffuse;
                            StoreAlchemyFpuFloat(vert->y, lastY);
                            StoreAlchemyFpuFloat(vert->u, LoadAppearanceScalar(u0));
                            StoreAlchemyFpuFloat(vert->v, LoadAppearanceScalar(v1));
                            i3 = g_DustDrawContext.m_VertCount;
                            ++g_DustDrawContext.m_VertCount;
                            g_DustDrawContext.m_LockedVerts = vert + 1;
                        }
                        StoreQuadIndices(g_DustDrawContext, i0, i1, i2, i3);
                    }
                }

                std::memcpy(lastView, c, sizeof(c));
            }

            if (g_DustDrawContext.End() != 0)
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
                g_DustDrawContext.Draw();
            }
        }

        m_LastCameraPos = cameraPos;
        m_LastCameraStep = stepLen;
        return GR_OK;
    }
#pragma function(sqrt)
#pragma float_control(pop)
#pragma optimize("", on)

} // namespace AlchemyImpl
