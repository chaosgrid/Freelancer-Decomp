// CFXParticleAppearance and its property set: each particle record owns a life and a death
// effect, created through the effect library and posed by the node.
// Declared in FXParticleAppearance.h.
//
// Retail: alchemy.dll.

#include "FXParticleAppearance.h"
#include "FXBillboardAppearance.h"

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
        // The original's compare raises INVALID for quiet NaNs and still treats unordered as
        // unequal. Plain != compiles to a quiet compare, so keep ordered relational
        // comparisons. Release /O2 reverses constant/field operands and x87 condition flags
        // without this scope.
#pragma optimize("", off)
#pragma float_control(except, on, push)
        __declspec(noinline) bool IsNonunitParticleField(const float& value)
        {
            return value <= 1.0f ? value < 1.0f : true;
        }

        // Preserve the cleared DeathEffect at the reciprocal's FP exception point.
        __declspec(noinline) void InitializeParticleReciprocal(ParticleAppRecord& record)
        {
            record.DeathEffect = nullptr;
            record.InvDuration = 1.0f / record.Duration;
        }
#pragma float_control(pop)
#pragma optimize("", on)

        // The class table, walked after the base table.
        const NodePropertyRow g_ParticlePropertyRows[] = {
            {"ParticleApp_LifeName", 0x0EC7A290U, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_DeathName", 0x03B76E6CU, FX_PROP_NAME, 0.0f, 0.0f},
            {"ParticleApp_UseDynamicRotation", 0xE34C3C55, FX_PROP_BOOL, 0.0f, 0.0f},
            {"ParticleApp_SmoothRotation", 0x049A6DBEU, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };

        // The hashes of the bool and name properties.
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

    // Retail: 0x0622f550
    void CFXParticleAppearance::CreatePropertySet()
    {
        AdoptPropertySet(new CFXParticleAppearancePropertySet());
    }

    void CFXParticleAppearance::OnPropertySetChanged()
    {
        m_ParticlePropertySet = static_cast<CFXParticleAppearancePropertySet*>(m_PropertySet);
    }

    // The records draw through their child effects; nothing goes into a
    // batched buffer.
    // Retail: 0x06232170
    Genresult DACOM_API CFXParticleAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // 0, as the vertex count.
    // Retail: 0x06232180
    Genresult DACOM_API CFXParticleAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // As basic's clone, plus the set cache.
    // Retail: 0x0622f480
    Genresult DACOM_API CFXParticleAppearance::CloneNode(IDAComponent** out)
    {
        CFXParticleAppearance* const node = new (std::nothrow) CFXParticleAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        node->m_ParticlePropertySet = m_ParticlePropertySet;
        *out = node;
        return GR_OK;
    }

    // UseDynamicRotation bit 0, SmoothRotation bit 1 of m_Flags.
    // Retail: 0x06231930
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

    // Retail: 0x06231980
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

    // m_LifeName and m_DeathName, else the base getter.
    // Retail: 0x06231ad0
    Genresult DACOM_API CFXParticleAppearancePropertySet::GetPropName(unsigned long hash,
                                                                      const char** out)
    {
        if (hash == PARTICLE_LIFE_NAME_HASH)
        {
            *out = m_LifeName.Buffer;
            return GR_OK;
        }
        if (hash == PARTICLE_DEATH_NAME_HASH)
        {
            *out = m_DeathName.Buffer;
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropName(hash, out);
    }

    // m_LifeName and m_DeathName, else the base setter.
    // Retail: 0x06231b20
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

    // GetPropSingleRampRamp is inherited from CFXAppearancePropertySet.

    // The base table, then the class table unless it returned non-zero.
    // Retail: 0x06231cf0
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
    // m_ParticlePropertySet is the class's own property set (built by CreatePropertySet and
    // copied into every clone): m_LifeName (ParticleApp_LifeName), m_DeathName
    // (ParticleApp_DeathName) and the UseDynamicRotation / SmoothRotation bits. The spawn
    // hashes the name through IAlchemy::HashNodeName and hands the hash to
    // IFxEffectLibrary::CreateEffect.
    // Types and helpers local to this file.
    namespace
    {
        ParticleAppRecord* AsParticleRecord(PooledParticle* record)
        {
            return static_cast<ParticleAppRecord*>(record);
        }

        // Used by SpawnParticle's child and held unwind scopes.
        struct ParticleEffectReference
        {
            ParticleEffectReference() : Value(nullptr), ReleaseOnDestruction(true) {}
            explicit ParticleEffectReference(IFxEffect* effect)
                : Value(effect), ReleaseOnDestruction(true)
            {
                if (Value != nullptr)
                    Value->AddRef();
            }
            ~ParticleEffectReference() noexcept(false)
            {
                if (ReleaseOnDestruction)
                    Reset();
            }
            ParticleEffectReference(const ParticleEffectReference&) = delete;
            ParticleEffectReference& operator=(const ParticleEffectReference&) = delete;

            void Reset()
            {
                // SpawnParticle disarms its unwind state before the normal Release call.
                ReleaseOnDestruction = false;
                if (Value != nullptr)
                {
                    Value->Release();
                    Value = nullptr;
                }
            }

            IFxEffect* Value;
            bool ReleaseOnDestruction;
        };

        CI3DMathEngine* ParticleMath()
        {
            CI3DMathEngine* math = Shared3DMath();
            return math;
        }

        // Preserve aliased inputs until the service returns.
        // Retail: 0x062307f0
        void MultiplyParticleQuaternions(Quaternion& out, const Quaternion& a,
            const Quaternion& b)
        {
            Quaternion product;
            ParticleMath()->MulQuat(product, a, b);
            out = product;
        }

#pragma optimize("", off)
#pragma float_control(except, on, push)
        // The Newton terms retain lengthSquared; only the integer seed sees its float store.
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

        // Retains the complete XYZ sum through its square root.
        // Retail: 0x06230690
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

        // All three Z/Y/X products are calculated before the X/Y/Z stores.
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

        // About -pi/4 (-0.7853981573134661), exactly as the original's double constant holds
        // it; the value is slightly off the true -pi/4.
        double ParticleTwistAngle()
        {
            return BitCast<double>(0xbfe921fb51000000ull);
        }

        // One sphere of GetBoundingSphere's merge, after the first: out grows to hold child.
        // inlineLength selects the death-effect shape (an inline (y*y + z*z) + x*x sum,
        // rounded to float) over the life-effect shape (x*x + y*y + z*z); the arithmetic is
        // otherwise the same.
#pragma optimize("", off)
#pragma float_control(except, on, push)
        __declspec(noinline) void MergeParticleSphere(float* out, const float* child,
                                                       bool inlineLength)
        {
            // Z/Y/X are calculated before the three X/Y/Z float stores.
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

    // Moves the record and poses its life effect (SetTransform, no null test).
    //   UseDynamicRotation: orient along the velocity (fast rsqrt; |N.y| < 0.99f picks the
    //     axis, otherwise a -pi/4 twist about z is applied).
    //   SmoothRotation: speed < 0.5f slerps towards identity by (dt + Blend) + 0.01f,
    //     else by speed * dt, clamped to 1; Blend is zeroed first.
#pragma float_control(except, on, push)
    // Retail: 0x0622ff00
    __declspec(noinline) void CFXParticleAppearance::IntegrateRecord(PooledParticle* record,
                                                                 const float& dt)
    {
        ParticleAppRecord* const r = AsParticleRecord(record);
        const volatile float stepZ = (float)((double)dt * record->Vel.z);
        const volatile float stepY = (float)((double)dt * record->Vel.y);
        const volatile float stepX = (float)((double)dt * record->Vel.x);
        record->Pos.x = (float)((double)stepX + record->Pos.x);
        record->Pos.y = (float)((double)stepY + record->Pos.y);
        record->Pos.z = (float)((double)stepZ + record->Pos.z);

        Transform m;
        FillIdentity3X3(&m.rotation);
        m.translation = record->Pos;

        const unsigned long flags = ParticleProps()->GetFlags();
        if ((flags & PARTICLE_FLAG_USE_DYNAMIC_ROTATION) != 0)
        {
            float n[3];
            std::memcpy(n, &record->Vel.x, sizeof(n));
            const float lenSqA = (float)(
                ((double)n[2] * n[2] + (double)n[0] * n[0]) +
                (double)n[1] * n[1]);
            const double roundedNormalLength = lenSqA;
            const double invLen = ParticleInverseSqrt(roundedNormalLength);
            StoreAlchemyFpuFloat(n[0], (double)n[0] * invLen);
            StoreAlchemyFpuFloat(n[1], (double)n[1] * invLen);
            const double nz = invLen * n[2];
            const volatile double speedZ = record->Vel.z;
            const volatile double speedY = record->Vel.y;
            const volatile double speedX = record->Vel.x;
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
            r->VelQuat = q;
            r->Blend = 0.0f;

            Matrix rotation;
            // The class cache is reloaded after the MulQuat callback, as in the original.
            if ((ParticleProps()->GetFlags() & PARTICLE_FLAG_SMOOTH_ROTATION) != 0)
            {
                // Speed >= 0.5 (or unordered) takes Speed * Dt.
                if (speed < 0.5f)
                {
                    r->VelQuat.w = 1.0f;
                    r->VelQuat.x = 0.0f;
                    r->VelQuat.y = 0.0f;
                    r->VelQuat.z = 0.0f;
                    r->Blend = ((double)dt + r->Blend) +
                        (double)BitCast<float>(0x3c23d70au);
                }
                else
                {
                    r->Blend = (double)speed * dt;
                }
                if (r->Blend > 1.0f)
                    r->Blend = 1.0f;
                // Capture the raw interpolation word before lazy creation.
                float slerpWeight;
                BitCopy(slerpWeight, r->Blend);
                Quaternion slerped;
                // QuatSlerp with the weight passed as a raw dword.
                I3DMathEngineQuatSlerpRaw(ParticleMath(), slerped,
                    r->BlendQuat,
                    r->VelQuat, &slerpWeight);
                r->BlendQuat = slerped;
                ParticleMath()->QuaternionToMatrix(rotation,
                    r->BlendQuat);
            }
            else
            {
                ParticleMath()->QuaternionToMatrix(rotation,
                    r->VelQuat);
            }
            m.rotation = rotation;
        }

        r->LifeEffect->SetTransform(1, &m);
    }
#pragma float_control(pop)

    // Unlinks the record and yields the next one; ReleaseAppearancePoolItem's particle
    // branch tears down LifeEffect and DeathEffect and returns the record to g_PoolParticle.
    // Retail: 0x062306e0
    PooledParticle* CFXParticleAppearance::EraseRecord(PooledParticle* record)
    {
        PooledParticle* const next = record->Next;
        UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, record);
        ReleaseAppearancePoolItem(&g_PoolParticle, record);
        return next;
    }

    // Always returns GR_OK. A full pool evicts the oldest record through its owner. An
    // empty m_LifeName or no g_RuntimeAlchemy spawns nothing; g_RuntimeEffectLibrary is not
    // tested. The record is appended even when the allocation failed. The child gets
    // SetOuterTime / SetLODInput only when m_AppearanceOuterTime != 0 / m_LODInput != 1.
    // Retail: 0x0622f6a0
    Genresult DACOM_API CFXParticleAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        if (g_PoolParticle.FreeCount == 0)
        {
            PooledParticle* const oldest =
                ParticleFromUsedLink(&g_PoolParticle, g_PoolParticle.UsedHead);
            CFXParticleAppearance* const owner = static_cast<CFXParticleAppearance*>(
                oldest->Appearance);
            owner->EraseRecord(oldest);
        }

        const FXHashedName& lifeNameString = ParticleProps()->GetLifeName();
        if (lifeNameString.Length == 0)
            return GR_OK;
        const char* const lifeName = lifeNameString.Buffer;

        ParticleEffectReference child;
        if (g_RuntimeAlchemy == nullptr)
            return GR_OK;

        IAlchemy* const alchemy = g_RuntimeAlchemy;
        IFxEffectLibrary* const library = g_RuntimeEffectLibrary;
        const unsigned long key = alchemy->HashNodeName(lifeName);
        if (library->CreateEffect(static_cast<IGenericFx*>(this),
                                  reinterpret_cast<void*>((std::uintptr_t)key),
                                  &child.Value) == GR_OK)
        {
            ParticleEffectReference held(child.Value);
            const ParticleSpawn captured = *spawn;

            ParticleAppRecord* const record =
                static_cast<ParticleAppRecord*>(g_PoolParticle.AllocItem());
            if (record != nullptr)
            {
                record->Appearance = this;
                record->Pos = captured.Pos;
                record->Vel = captured.Vel;
                record->Duration = duration;
                record->Age = age;
                record->LifeEffect = held.Value;
                if (held.Value != nullptr)
                    held.Value->AddRef();
                InitializeParticleReciprocal(*record);
            }
            AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, record);
            held.Reset();

            ParticleAppRecord* const tail = AsParticleRecord(m_InstanceListTail);
            tail->UnusedSpawnWords_0x30[0] = 0;
            tail->UnusedSpawnWords_0x30[1] = 0x3f800000;
            tail->UnusedSpawnWords_0x30[2] = 0;
            tail->UnusedSpawnWords_0x4c[0] = 0x3f800000;
            tail->UnusedSpawnWords_0x4c[1] = 0;
            tail->UnusedSpawnWords_0x4c[2] = 0;
            tail->BlendQuat.w = 1.0f;
            tail->BlendQuat.z = 0.0f;
            tail->BlendQuat.y = 0.0f;
            tail->BlendQuat.x = 0.0f;
            tail->VelQuat.w = 1.0f;
            tail->VelQuat.z = 0.0f;
            tail->VelQuat.y = 0.0f;
            tail->VelQuat.x = 0.0f;
            tail->Blend = 0.0f;
            IntegrateRecord(m_InstanceListTail, 0.0f);

            if (IsNonzeroParticleField(m_AppearanceOuterTime))
                ForwardEffectFloat(child.Value, &IFxEffect::SetOuterTime, m_AppearanceOuterTime);
            if (IsNonunitParticleField(m_LODInput))
                ForwardEffectFloat(child.Value, &IFxEffect::SetLODInput, m_LODInput);
        }
        return GR_OK;
    }
    // Always returns GR_OK. Fields apply only to records with Age < Duration. A record that
    // just ran out stops its life effect (DestroyNodes(1)) unless IsFinished(7) reports it
    // finished; an expired record is erased only once both its life and death effects
    // report finished.
    // Retail: 0x06230370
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
            if (record->Age <= record->Duration)
            {
                record->Age = dt + record->Age;
                if (!(record->Age > record->Duration))
                    IntegrateRecord(record, dt);
                else if ((unsigned char)(
                             r->LifeEffect->IsFinished(reinterpret_cast<void*>(7))) == 0)
                    r->LifeEffect->DestroyNodes(reinterpret_cast<void*>(1));
                record = record->Next;
                continue;
            }
            if ((unsigned char)r->LifeEffect->IsFinished(reinterpret_cast<void*>(7)) == 0)
            {
                record = record->Next;
                continue;
            }
            if (r->DeathEffect != nullptr &&
                (unsigned char)r->DeathEffect->IsFinished(reinterpret_cast<void*>(7)) == 0)
            {
                record = record->Next;
                continue;
            }
            record = EraseRecord(record);
        }
        return GR_OK;
    }

    // Spawns the death effect of each record strictly past its Duration (ordered) that has
    // none yet, when m_DeathName is set and both g_RuntimeEffectLibrary and
    // g_RuntimeAlchemy are bound; then the shared compose.
    // Retail: 0x0622fcf0
    Genresult DACOM_API CFXParticleAppearance::ComposeNodeTransform(void* unused,
                                                                   const Transform* parent)
    {
        if (ParticleProps()->GetDeathName().Length != 0)
        {
            PooledParticle* record = m_InstanceListHead;
            while (record != nullptr)
            {
                ParticleAppRecord* const r = AsParticleRecord(record);
                if (r->DeathEffect == nullptr && record->Age > record->Duration &&
                    g_RuntimeEffectLibrary != nullptr && g_RuntimeAlchemy != nullptr)
                {
                    IAlchemy* const alchemy = g_RuntimeAlchemy;
                    IFxEffectLibrary* const library =
                        g_RuntimeEffectLibrary;
                    const unsigned long key = alchemy->HashNodeName(ParticleProps()->GetDeathName().Buffer);
                    if (library->CreateEffect(
                            static_cast<IGenericFx*>(this),
                            reinterpret_cast<void*>((std::uintptr_t)key),
                            &r->DeathEffect) == GR_OK)
                    {
                        Transform m = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                       {0.0f, 0.0f, 0.0f}};
                        // Position dwords copied without conversion.
                        m.translation = record->Pos;
                        r->DeathEffect->SetTransform(1, &m);
                        if (IsNonzeroParticleField(m_AppearanceOuterTime))
                            ForwardEffectFloat(r->DeathEffect, &IFxEffect::SetOuterTime,
                                               m_AppearanceOuterTime);
                        if (IsNonunitParticleField(m_LODInput))
                            ForwardEffectFloat(r->DeathEffect, &IFxEffect::SetLODInput, m_LODInput);
                    }
                }
                record = record->Next;
            }
        }
        return CGenericFXObjectBase::ComposeNodeTransform(unused, parent);
    }
    // m_AppearanceOuterTime, then the original argument to each life/death effect
    // (SetOuterTime).
    // Retail: 0x0622f8b0
    Genresult DACOM_API CFXParticleAppearance::SetNodeOuterTime(float outerTime)
    {
        m_AppearanceOuterTime = outerTime;
        ForwardChildFloat(&IFxEffect::SetOuterTime, outerTime);
        return GR_OK;
    }

    // m_LODInput, then SetLODInput on each child with the original argument.
    // Retail: 0x0622f960
    Genresult DACOM_API CFXParticleAppearance::SetNodeLODInput(float lodInput)
    {
        m_LODInput = lodInput;
        ForwardChildFloat(&IFxEffect::SetLODInput, lodInput);
        return GR_OK;
    }

    // Every child effect's sphere (GetBoundingSphere) that answers 0 is
    // merged (MergeParticleSphere); none at all -> -1.
    // Retail: 0x0622fa10
    Genresult DACOM_API CFXParticleAppearance::GetBoundingSphere(float* outSphere)
    {
        unsigned long merged = 0;
        PooledParticle* record = m_InstanceListHead;
        while (record != nullptr)
        {
            ParticleAppRecord* const r = AsParticleRecord(record);
            float child[4];
            if (r->LifeEffect != nullptr && r->LifeEffect->GetBoundingSphere(child) == GR_OK)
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
            if (r->DeathEffect != nullptr && r->DeathEffect->GetBoundingSphere(child) == GR_OK)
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
            record = record->Next;
        }
        return merged == 0 ? GR_GENERIC : GR_OK;
    }

} // namespace AlchemyImpl
