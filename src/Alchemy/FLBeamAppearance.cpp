// CFLBeamAppearance: the ribbon through the particle list, its update, spawn, bounds, draw
// state and batch slots.
// Declared in FLBeamAppearance.h.
//
// Retail: alchemy.dll.

#include "FLBeamAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "MathKernels.h"
#include "Port/BitCast.h"
#include "Render/ICamera.h"

#include <cstdint>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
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

        // FUN_06208b00 / the beam's inline triangle stores: indices (A, B, C) in that order.
        void StoreBeamTriangle(unsigned short a, unsigned short b, unsigned short c)
        {
            g_BeamDrawContext.SubmitTriangleIndices(a, b, c);
        }

        // FUN_06208b50 on the beam context: indices (A, B, C, C, B, D).
        void StoreBeamQuad(unsigned short a, unsigned short b, unsigned short c, unsigned short d)
        {
            g_BeamDrawContext.SubmitQuadIndices(a, b, c, d);
        }
    } // namespace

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
        if (g_PoolBeam.m_FreeCount == 0)
            EvictOldestListParticle(&g_PoolBeam);

        PooledParticle* const particle =
            static_cast<PooledParticle*>(g_PoolBeam.AllocItem());
        if (particle != nullptr)
        {
            particle->pos = {six[0], six[1], six[2]};
            particle->vel = {six[3], six[4], six[5]};
            particle->appearance = this;
            particle->age = age;
            particle->duration = duration;
            particle->invDuration = 1.0f / duration;
            static_cast<PooledBeamParticle*>(particle)->Field_0x30 = nullptr;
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
        g_BeamDrawContext.m_PrimCount = 0;
        m_Age = (float)(delta + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        NameKey key;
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
        if (!g_BeamDrawContext.Begin(4, vertCount, indexCount))
            return GR_OK;

        FillRibbon();

        if (g_BeamDrawContext.End() == 0)
            return GR_OK;
        ++g_DrawCounters[1];
        ApplyDrawState();
        g_BeamDrawContext.Draw();
        return GR_OK;
    }

    // LAB_062069c0 (node vtable +0x4c, outer +0x9C): FUN_06240f50 on DAT_0625792c.
    Genresult DACOM_API CFLBeamAppearance::BeginBatchedDraw(unsigned long verts,
                                                           unsigned long indices)
    {
        return g_BeamDrawContext.Begin(4, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // LAB_062069e0 (node vtable +0x50, outer +0xA0).
    Genresult DACOM_API CFLBeamAppearance::EndBatchedDraw()
    {
        if (g_BeamDrawContext.End() == 0)
            return GR_OK;
        ++g_DrawCounters[1];
        ApplyDrawState();
        g_BeamDrawContext.Draw();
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
            const long count = g_BeamDrawContext.m_VertCount;
            if (count > (long)g_BeamDrawContext.m_RequestedVerts)
                return (unsigned short)g_BeamDrawContext.m_RequestedVerts;
            AlchemyVertex* const vertex = g_BeamDrawContext.m_LockedVerts;
            std::memcpy(&vertex->x, pos, 3 * sizeof(float));
            vertex->diffuse = diffuse;
            BitCopy(vertex->u, u);
            BitCopy(vertex->v, v);
            g_BeamDrawContext.m_LockedVerts = vertex + 1;
            g_BeamDrawContext.m_VertCount = (unsigned short)(count + 1);
            return (unsigned short)count;
        }
        __declspec(noinline) unsigned short StoreBeamConvertedVertex(const float* pos,
            unsigned long diffuse, const float& u, const float& v)
        {
            const long count = g_BeamDrawContext.m_VertCount;
            if (count > (long)g_BeamDrawContext.m_RequestedVerts)
                return (unsigned short)g_BeamDrawContext.m_RequestedVerts;
            AlchemyVertex words;
            words.v = (float)LoadAppearanceScalar(v);
            words.u = (float)LoadAppearanceScalar(u);
            const double z = LoadAppearanceScalar(pos[2]);
            AlchemyVertex* const vertex = g_BeamDrawContext.m_LockedVerts;
            words.z = (float)z;
            words.y = (float)LoadAppearanceScalar(pos[1]);
            words.x = (float)LoadAppearanceScalar(pos[0]);
            words.diffuse = diffuse;
            *vertex = words;
            g_BeamDrawContext.m_LockedVerts = vertex + 1;
            g_BeamDrawContext.m_VertCount = (unsigned short)(count + 1);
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

} // namespace AlchemyImpl
