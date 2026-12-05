// CFXMeshAppearance and its property set: one IFxMesh per particle, posed in the node's
// compose and drawn by the mesh itself.
// Declared in FXMeshAppearance.h.
//
// Retail: alchemy.dll.

#include "FXMeshAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Port/BitCast.h"

#include <cstdint>
#include <cstring>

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
#pragma float_control(pop)
#pragma optimize("", on)

        // The class table (+0x54, after the base table) at 0x06256298.
        const NodePropertyRow g_MeshPropertyRows[] = {
            {"MeshApp_MeshId", 0x0B7EE41CU, FX_PROP_INT, 0.0f, 0.0f},
            {"MeshApp_MeshName", 0x18DADCA8U, FX_PROP_NAME, 0.0f, 0.0f},
            {"MeshApp_UseParticleTransform", 0x001FC112U, FX_PROP_BOOL, 0.0f, 0.0f},
            {"MeshApp_ParticleTransform", 0xF0004D58, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };

        // Mesh FUN_06226b80.. (set 0x0624dff0).
        const unsigned long MESH_USE_PARTICLE_TRANSFORM_HASH = 0x001FC112;
        const unsigned long MESH_ID_HASH = 0x0B7EE41C;
        const unsigned long MESH_NAME_HASH = 0x18DADCA8;
        const unsigned long MESH_PARTICLE_TRANSFORM_HASH = 0xF0004D58;
    } // namespace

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
            g_G3DMath = Create3DMathEngine(); // FUN_0623e830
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
        // its owner (FUN_06224fd0 -> FUN_062257f0; the mesh cleanup is ReleaseAppearancePoolItem's mesh
        // branch).
        if (g_PoolMesh.m_FreeCount == 0)
        {
            PooledParticle* const oldest = ParticleFromUsedLink(&g_PoolMesh, g_PoolMesh.m_UsedHead);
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

        PooledParticle* const particle = static_cast<PooledParticle*>(g_PoolMesh.AllocItem());
        if (particle != nullptr)
        {
            // The caller's Six (not the transformed copy); the mesh through FUN_062257b0
            // (AddRef, no Release of the old).
            particle->pos = {six[0], six[1], six[2]};
            particle->vel = {six[3], six[4], six[5]};
            particle->appearance = this;
            particle->duration = duration;
            particle->age = age;
            PooledMeshParticle* const meshParticle = static_cast<PooledMeshParticle*>(particle);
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
                IFxMesh* const particleMesh = static_cast<PooledMeshParticle*>(particle)->mesh;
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
            IFxMesh* const mesh = static_cast<PooledMeshParticle*>(item)->mesh;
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
            IFxMesh* const mesh = static_cast<PooledMeshParticle*>(item)->mesh;
            mesh->Render(reinterpret_cast<void*>((std::uintptr_t)g_DrawCookie));
            item = item->next;
        }
        return GR_OK;
    }

} // namespace AlchemyImpl
