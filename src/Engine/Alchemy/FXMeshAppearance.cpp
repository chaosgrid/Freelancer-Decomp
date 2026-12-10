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
        // The original's compare raises INVALID for quiet NaNs and still treats unordered as
        // unequal. Plain != compiles to a quiet compare, so keep ordered relational
        // comparisons. Release /O2 reverses constant/field operands and x87 condition flags
        // without this scope.
#pragma optimize("", off)
#pragma float_control(except, on, push)
        __declspec(noinline) bool IsMeshParticleExpired(const PooledParticle& particle)
        {
            return particle.Age > particle.Duration;
        }

        // All three velocity products are rounded before the position additions.
        __declspec(noinline) void MeshParticleStep(const PooledParticle& particle, float dt, float* out)
        {
            const double z = (double)dt * particle.Vel.z;
            const double y = (double)dt * particle.Vel.y;
            const double x = (double)dt * particle.Vel.x;
            out[0] = (float)x;
            out[1] = (float)y;
            out[2] = (float)z;
        }

        // GetBoundingSphere merges zero-radius mesh points; each x87 float store is kept.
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

        // The class table, walked after the base table.
        const NodePropertyRow g_MeshPropertyRows[] = {
            {"MeshApp_MeshId", 0x0B7EE41CU, FX_PROP_INT, 0.0f, 0.0f},
            {"MeshApp_MeshName", 0x18DADCA8U, FX_PROP_NAME, 0.0f, 0.0f},
            {"MeshApp_UseParticleTransform", 0x001FC112U, FX_PROP_BOOL, 0.0f, 0.0f},
            {"MeshApp_ParticleTransform", 0xF0004D58, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };

        // The mesh set's property hashes.
        const unsigned long MESH_USE_PARTICLE_TRANSFORM_HASH = 0x001FC112;
        const unsigned long MESH_ID_HASH = 0x0B7EE41C;
        const unsigned long MESH_NAME_HASH = 0x18DADCA8;
        const unsigned long MESH_PARTICLE_TRANSFORM_HASH = 0xF0004D58;
    } // namespace

    // Retail: 0x06224a40
    CFXMeshAppearance::CFXMeshAppearance(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName), m_MeshPropertySet(nullptr)
    {
    }

    CFXMeshAppearance::~CFXMeshAppearance()
    {
    }

    // Retail: 0x06224b60
    void CFXMeshAppearance::CreatePropertySet()
    {
        CFXMeshAppearancePropertySet* const set = new CFXMeshAppearancePropertySet();
        AdoptPropertySet(set);
        m_MeshPropertySet = set;
    }

    // The meshes draw themselves; nothing goes into a batched buffer.
    // Retail: 0x06227230
    Genresult DACOM_API CFXMeshAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // 0, as the vertex count.
    // Retail: 0x06227240
    Genresult DACOM_API CFXMeshAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // As basic's clone, plus the set cache.
    // Retail: 0x06224a90
    Genresult DACOM_API CFXMeshAppearance::CloneNode(IDAComponent** out)
    {
        CFXMeshAppearance* const node = new CFXMeshAppearance(m_PrimaryIID, m_FactoryName);
        node->InitAppearanceFromArchetype(this);
        node->m_MeshPropertySet = m_MeshPropertySet;
        *out = node;
        return GR_OK;
    }

    // List order, point spheres, then the node transform even if empty.
    // Retail: 0x06225000
    Genresult DACOM_API CFXMeshAppearance::GetBoundingSphere(float* outSphere)
    {
        unsigned long count = 0;
        PooledParticle* particle = m_InstanceListHead;
        while (particle != nullptr)
        {
            if (count == 0)
            {
                // The radius is written before the Z word is read.
                outSphere[0] = particle->Pos.x;
                outSphere[1] = particle->Pos.y;
                outSphere[3] = 0.0f;
                outSphere[2] = particle->Pos.z;
            }
            else
            {
                float center[3];
                std::memcpy(center, &particle->Pos.x, sizeof(center));
                MergeMeshBoundsPoint(outSphere, center);
            }
            particle = particle->Next;
            ++count;
        }
        if (g_G3DMath == nullptr)
            g_G3DMath = Create3DMathEngine();
        const Vector localCenter = {outSphere[0], outSphere[1], outSphere[2]};
        Vector worldCenter;
        g_G3DMath->TransformXform(worldCenter, m_NodeWorldXform, localCenter);
        std::memcpy(outSphere, &worldCenter, sizeof(worldCenter));
        return count == 0 ? GR_GENERIC : GR_OK;
    }

    // ---- CFXMeshAppearancePropertySet's getters (GetPropSingleRampRamp is inherited from
    // CFXAppearancePropertySet) ----

    // The byte as stored.
    // Retail: 0x06226b80
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropBool(unsigned long hash,
                                                                  unsigned char* out)
    {
        if (hash != MESH_USE_PARTICLE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = UseParticleTransform;
        return GR_OK;
    }

    // Stored as passed (not normalised to 0/1).
    // Retail: 0x06226bb0
    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropBool(unsigned long hash,
                                                                  unsigned char value)
    {
        if (hash != MESH_USE_PARTICLE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        UseParticleTransform = value;
        return GR_OK;
    }

    // MeshID.
    // Retail: 0x06226be0
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropInt(unsigned long hash,
                                                                 unsigned long* out)
    {
        if (hash != MESH_ID_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = MeshID;
        return GR_OK;
    }

    // Retail: 0x06226c10
    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropInt(unsigned long hash,
                                                                 unsigned long value)
    {
        if (hash != MESH_ID_HASH)
            return GR_ALE_CREATE_FAIL;
        MeshID = value;
        return GR_OK;
    }

    // MeshName, else the base getter.
    // Retail: 0x06226cf0
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropName(unsigned long hash,
                                                                  const char** out)
    {
        if (hash != MESH_NAME_HASH)
            return CFXNodePropertySet::GetPropName(hash, out);
        *out = MeshName.Buffer;
        return GR_OK;
    }

    // MeshName, else the base setter.
    // Retail: 0x06226d20
    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropName(unsigned long hash,
                                                                  const char* text)
    {
        if (hash != MESH_NAME_HASH)
            return CFXNodePropertySet::SetPropName(hash, text);
        MeshName.Assign(text);
        return GR_OK;
    }

    // ParticleTransform, else the base getter.
    // Retail: 0x06226b40
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropTransform(unsigned long hash,
                                                                       IAnimatedTransform** out)
    {
        if (hash != MESH_PARTICLE_TRANSFORM_HASH)
            return CFXNodePropertySet::GetPropTransform(hash, out);
        *out = ParticleTransform;
        (*out)->AddRef();
        return GR_OK;
    }

    // The base table, then the class table unless it returned non-zero.
    // Retail: 0x06226e10
    int DACOM_API CFXMeshAppearancePropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                               void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_MeshPropertyRows, callback, context);
    }

    // Always returns GR_OK. SpawnParticle forwards here.
    // Retail: 0x06224c20
    Genresult DACOM_API CFXMeshAppearance::EmitOne(const ParticleSpawn* spawn, float age,
                                                  float duration)
    {
        // A full mesh pool first gives up its oldest particle through its owner (the mesh
        // cleanup is ReleaseAppearancePoolItem's mesh branch).
        if (g_PoolMesh.FreeCount == 0)
        {
            PooledParticle* const oldest = ParticleFromUsedLink(&g_PoolMesh, g_PoolMesh.UsedHead);
            CFXMeshAppearance* const owner = static_cast<CFXMeshAppearance*>(
                oldest->Appearance);
            UnlinkParticleNode(&owner->m_InstanceListHead, &owner->m_InstanceListTail, oldest);
            if (owner->m_LiveInstanceCount != 0)
                --owner->m_LiveInstanceCount;
            ReleaseAppearancePoolItem(&g_PoolMesh, oldest);
        }

        // The factory's out-param, released on every exit.
        IFxMesh* mesh = nullptr;

        // No bound factory: nothing emitted.
        if (g_FXMeshFactory == nullptr)
            return GR_OK;

        Transform* world12 = nullptr;
        GetNodeTransform(0, &world12);

        // Both halves of spawn are transformed as points -- the velocity picks up the
        // translation too, as in the original.
        CI3DMathEngine* const math = Acquire3DMath();
        ParticleSpawn worldSpawn;
        math->TransformXform(worldSpawn.Pos,
                             *world12,
                             spawn->Pos);
        math->TransformXform(worldSpawn.Vel,
                             *world12,
                             spawn->Vel);

        // CreateMesh with the set's MeshID and MeshName buffer (never null: assigned "" at
        // construction). The only implementation, in freelancer.exe, reads neither argument.
        CFXMeshAppearancePropertySet* const set = MeshProps();
        void* const meshIDArg = reinterpret_cast<void*>((std::uintptr_t)set->MeshID);
        void* const meshNameArg = set->MeshName.Buffer;
        IFxMeshFactory* const factory = g_FXMeshFactory;
        if (factory->CreateMesh(meshIDArg, meshNameArg, &worldSpawn.Pos, &mesh) != 0)
        {
            if (mesh != nullptr)
                mesh->Release();
            return GR_OK;
        }

        // MeshApp_UseParticleTransform: World * (the caller's LOCAL position) * the
        // animated transform at age / duration, into SetTransform. The transform is always
        // present (built by the set's constructor, filled in place by the .ale reader), so
        // only the byte is tested, as in the original.
        if (set->UseParticleTransform != 0)
        {
            Transform anim = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                               { 0.0f, 0.0f, 0.0f } };
            {
                const float phase = age / duration;
                set->ParticleTransform->Evaluate(m_AppearanceOuterTime, phase, &anim);
            }
            const Transform t = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                  spawn->Pos };
            Transform a;
            math->MulTransform(a,
                               *world12,
                               t);
            Transform b;
            math->MulTransform(b,
                               a,
                               anim);
            mesh->SetTransform(&b);
        }

        // A counted local copy, released below.
        IFxMesh* const localMesh = mesh;
        if (localMesh != nullptr)
            localMesh->AddRef();

        PooledParticle* const particle = static_cast<PooledParticle*>(g_PoolMesh.AllocItem());
        if (particle != nullptr)
        {
            // The caller's spawn values (not the transformed copy); the mesh through
            // AssignComPtr (AddRef, no Release of the old).
            particle->Pos = spawn->Pos;
            particle->Vel = spawn->Vel;
            particle->Appearance = this;
            particle->Duration = duration;
            particle->Age = age;
            PooledMeshParticle* const meshParticle = static_cast<PooledMeshParticle*>(particle);
            AssignComPtr(reinterpret_cast<IDAComponent**>(&meshParticle->Mesh), localMesh);
            particle->InvDuration = 1.0f / particle->Duration;
        }

        // The item is appended to the list -- a null item included, which faults on its
        // first store, as in the original. The original keeps no m_LiveInstanceCount here.
        AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        ++m_LiveInstanceCount;

        if (localMesh != nullptr)
            localMesh->Release();

        if (mesh != nullptr)
            mesh->Release();
        return GR_OK;
    }

    // Dead fields are erased from the array. Live particles (Age <= Duration or unordered)
    // move and tick their IFxMesh (Update, dt); dead ones are unlinked and released. The
    // original keeps no count on this list; m_LiveInstanceCount is added here. Last, the
    // bounds are computed into an unused local, kept for their math-engine side effects.
    // Retail: 0x06225470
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
                AsFXNode(*field)->ApplyFieldToVel(&fieldParticle->Pos.x, &fieldParticle->Age);
                fieldParticle = fieldParticle->Next;
            }
            AsFXNode(*field)->EndField();
            ++field;
        }

        const unsigned long dtBits = BitCast<unsigned long>(dt);
        PooledParticle* particle = m_InstanceListHead;
        while (particle != nullptr)
        {
            particle->Age += dt;
            if (!IsMeshParticleExpired(*particle))
            {
                float step[3];
                MeshParticleStep(*particle, dt, step);
                particle->Pos.x += step[0];
                particle->Pos.y += step[1];
                particle->Pos.z += step[2];
                IFxMesh* const particleMesh = static_cast<PooledMeshParticle*>(particle)->Mesh;
                particleMesh->Update(reinterpret_cast<void*>((std::uintptr_t)dtBits));
                particle = particle->Next;
            }
            else
            {
                PooledParticle* const next = particle->Next;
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

    // The shared compose first; then per instance with a mesh: with
    // MeshApp_UseParticleTransform the spawn's World * T * Anim, else the mesh's own
    // transform (GetTransform) with the translation replaced by the world position; both
    // into SetTransform.
    // Retail: 0x06225240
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
            IFxMesh* const mesh = static_cast<PooledMeshParticle*>(item)->Mesh;
            if (mesh != nullptr)
            {
                CI3DMathEngine* const math = Acquire3DMath();
                CFXMeshAppearancePropertySet* const set = MeshProps();
                if (set->UseParticleTransform != 0)
                {
                    Transform anim = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                       { 0.0f, 0.0f, 0.0f } };
                    {
                        const float phase = item->Age / item->Duration;
                        set->ParticleTransform->Evaluate(m_AppearanceOuterTime, phase, &anim);
                    }
                    const Transform t = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                          { item->Pos.x, item->Pos.y, item->Pos.z } };
                    Transform x;
                    math->MulTransform(x,
                                       *world,
                                       t);
                    Transform y;
                    math->MulTransform(y,
                                       x,
                                       anim);
                    mesh->SetTransform(&y);
                }
                else
                {
                    Transform m;
                    m = *mesh->GetTransform();
                    Vector worldPos;
                    math->TransformXform(worldPos,
                                         *world,
                                         item->Pos);
                    m.translation = worldPos;
                    mesh->SetTransform(&m);
                }
            }
            item = item->Next;
        }
        return result;
    }

    // Render per instance with g_DrawCookie, the draw walk's camera cookie; no null check
    // on the mesh (an item is linked only after the factory handed one out).
    // Retail: 0x062256a0
    Genresult DACOM_API CFXMeshAppearance::DrawOrEnqueue()
    {
        PooledParticle* item = m_InstanceListHead;
        while (item != nullptr)
        {
            IFxMesh* const mesh = static_cast<PooledMeshParticle*>(item)->Mesh;
            mesh->Render(g_DrawCookie);
            item = item->Next;
        }
        return GR_OK;
    }

} // namespace AlchemyImpl
