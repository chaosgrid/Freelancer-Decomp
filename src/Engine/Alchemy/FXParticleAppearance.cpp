// CFXParticleAppearance and its property set: each particle record owns a life and a death
// effect, created through the effect library and posed by the node.
// Declared in FXParticleAppearance.h.
//
// Retail: alchemy.dll.

#include "FXParticleAppearance.h"
#include "FXBillboardAppearance.h" // IsNonzeroParticleField

#include "Shared.h"
#include "MathKernels.h"
#include "Port/BitCast.h"

#include <cmath>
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
        __declspec(noinline) bool IsNonunitParticleField(const float& value)
        {
            return value <= 1.0f ? value < 1.0f : true;
        }

        // Preserve the cleared deathEffect at the reciprocal's FP exception point.
        __declspec(noinline) void InitializeParticleReciprocal(ParticleAppRecord& record)
        {
            record.deathEffect = nullptr;
            record.base.invDuration = 1.0f / record.base.duration;
        }
#pragma float_control(pop)
#pragma optimize("", on)

        // The class table (+0x54, after the base table) at 0x06256780.
        const NodePropertyRow g_ParticlePropertyRows[] = {
            {"ParticleApp_LifeName", 0x0EC7A290U, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_DeathName", 0x03B76E6CU, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_UseDynamicRotation", 0xE34C3C55, FX_PROP_BOOL, 0.0f, 0.0f},
            {"ParticleApp_SmoothRotation", 0x049A6DBEU, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };

        // Particle FUN_06231930 / FUN_06231980 and the names FUN_06231ad0 / FUN_06231b20.
        const unsigned long PARTICLE_USE_DYNAMIC_ROTATION_HASH = 0xE34C3C55;
        const unsigned long PARTICLE_SMOOTH_ROTATION_HASH = 0x049A6DBE;
        const unsigned long PARTICLE_LIFE_NAME_HASH = 0x0EC7A290;
        const unsigned long PARTICLE_DEATH_NAME_HASH = 0x03B76E6C;
    } // namespace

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
    // Types and helpers local to this file.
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
    // record, FUN_06230600's teardown runs on +0x6c/+0x70 (ReleaseAppearancePoolItem's particle branch)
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
        if (g_PoolParticle.m_FreeCount == 0)
        {
            PooledParticle* const oldest =
                ParticleFromUsedLink(&g_PoolParticle, g_PoolParticle.m_UsedHead);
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
                static_cast<ParticleAppRecord*>(g_PoolParticle.AllocItem());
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
