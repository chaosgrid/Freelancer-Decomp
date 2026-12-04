// The [DynamicAsteroids] manager of an asteroid field and the DynamicAsteroid game objects it
// scatters, fades and recycles around the camera.
//
// The classes are declared in CliDynamicAsteroidGameobj.h.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#include "CliDynamicAsteroidGameobj.h"
#include "Common/Asteroid.h"
#include "Common/Projectile.h"

#include "DALib/DALib.h"
#include "CliAsteroidMed.h"       // CliAsteroidSlot1BcBody (LAB_005250f0)
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"          // CliDynamicAsteroidHasParticleEffect / ...ParticleEffect
#include "Space/Effects/Action_Explode.h"       // Action_Explode (FUN_005361e0)
#include "Space/Objects/ClientObjDB.h"           // ClientObjDB_RegisterGameobj (FUN_00540c30)
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"            // random_on_unit_sphere, ICamera, SUBOBJ_ID_NONE
#include "Common/PhySys.h"
#include "Server/Pub.h"
#include "Server/IServer.h"      // IServer::MineAsteroid (slot 62)
#include "Common/Universe.h"        // Archetype::GetDynamicAsteroidID
#include "DACOM/DACOM.h"                  // FDUMP
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"         // IEngine::QueryEngineComponent
#include "Common/Graphics/GameLight.h"           // CGameLight, CGameLight::Release (FUN_00537ad0)
#include "Core/GameOptions.h"           // GetGameOption (FUN_005792b0)
#include "Space/Effects/ParticleEffect.h"        // CParticleEffect, CliCreateEffectOneShot (FUN_00503070)
#include "Space/PlayerBehavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"           // GetPlayerCharacterID / GetPlayerConnectionID
#include "Render/IMaterial.h"
#include "Render/IRenderPipeline.h"
#include "Render/IMesh.h"      // IMesh
#include "RendComp/RendComp.h"        // IRenderableMesh, IRenderer2
#include "Render/Slots.h"          // Render::PipelineState
#include "Network/ServerConnect.h"         // GetLocalServerInterface (DAT_0067ecd0)
#include "SoundManager/SoundManager.h"           // ISoundSource
#include "Space/Cameras/SpaceCamera.h"           // AsCamera
#include "Space/SceneObjDraw.h"   // GameobjEffectList::Sweep (FUN_004fd040)
#include "StarSys.h"               // StarSysGetActiveSystemID (FUN_00554e90)
#include "Common/Graphics/VisEffectArch.h"        // FindEffectArch (FUN_0040f080)
#include "X86Math/X86Math.h"                // CI3DMathEngine::MulTransform, Transform

#include <cstdint>
#include <cstdlib>
#include <float.h>

namespace
{
    // .rdata:005dc47c -- CliAsteroid.cpp's FDUMP file argument.
    char const g_CliAsteroidSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp";

    // DAT_005caeec: 1/32768, the rand() scale.
    constexpr float RAND_SCALE = 3.0517578125e-05f;
    // DAT_005dce9c: 1/16384 (twice the rand() scale).
    constexpr float RAND_SCALE2 = 6.103515625e-05f;
    // DAT_005d3e44: the alpha a dynamic asteroid must exceed to count as visible / be drawn.
    constexpr float VISIBLE_ALPHA = 0.005f;
    // DAT_005d1494: the zone immersion the spawn point must exceed.
    constexpr float SPAWN_IMMERSION = 0.001f;
    // DAT_005d3e6c: the recycle radius factor (1.05) on the squared placement radius.
    constexpr float FAR_FACTOR = 1.05f;
    // DAT_00613858 (.data, 0.35, never written): the fade band on the squared placement
    // radius.
    constexpr float FADE_FACTOR = 0.35f;

    // The render-state table loop FUN_005261b0 inlines over g_RsAsteroidOpaque / g_RsAsteroidBlend
    // (CliAsteroid.h): do-while, so the first state is applied without a zero test.
    void ApplyRsTable(IRenderPipeline* pipe, unsigned const* table)
    {
        unsigned state = table[0];
        do
        {
            pipe->SetRenderState((D3DRENDERSTATETYPE)state, (int)table[1]);
            state = table[2];
            table += 2;
        } while (state != 0);
    }

    IServer* LocalServer()
    {
        return GetLocalServerInterface();
    }
}

// ===========================================================================
// DynamicAsteroid (the gameobj)
// ===========================================================================

CCliDynamicAsteroidGameobj::CCliDynamicAsteroidGameobj(CliDynamicAsteroid* owner)
    : CClientGameobj(ClientGameobjKind::DYNAMIC_ASTEROID)
{
    SetOwner(owner);
    m_Companion[0] = nullptr;
    m_Companion[1] = nullptr;
    m_Companion[2] = nullptr;
    m_Companion[3] = nullptr;
    m_Active = 0;
    m_Placed = 0;
    m_Object = nullptr;
    m_Nickname.m_ID = 0;
}

CCliDynamicAsteroidGameobj::~CCliDynamicAsteroidGameobj()
{
    // Retail's this is the CBase sub-object, so +0xb4 / +0xb0 / +0xb8 / +0xac there are the
    // gameobj's +0xc0 / +0xbc / +0xc4 / +0xb8.
    if (m_Companion[2] != nullptr)
    {
        static_cast<CParticleEffect*>(m_Companion[2])->Release();
        m_Companion[2] = nullptr;
    }
    if (m_Companion[1] != nullptr)
    {
        static_cast<ISoundSource*>(m_Companion[1])->Release();
        m_Companion[1] = nullptr;
    }
    if (m_Companion[3] != nullptr)
    {
        static_cast<CGameLight*>(m_Companion[3])->Release();
        m_Companion[3] = nullptr;
    }
    m_Companion[0] = nullptr;
}

int CCliDynamicAsteroidGameobj::GetType(Uint& outType) const
{
    outType = OBJ_ASTEROID;
    return 0;
}

void CCliDynamicAsteroidGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_DYNAMIC_ASTEROID, arch);
    m_Object->Open(arch);
    m_Nickname = arch->m_Nickname;
}

bool CCliDynamicAsteroidGameobj::Find(unsigned const& id)
{
    (void)id;
    return false;
}

void CCliDynamicAsteroidGameobj::OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                         void const* d)
{
    // B is not read.
    (void)b;
    // SUBOBJ_ID_NONE's word zero-extended. Unlike GameObject's slot 101 there is no own slot
    // 107 afterwards.
    other->OnSurfaceCollisionHit(a, d, this,
                   reinterpret_cast<void const*>((uintptr_t)SUBOBJ_ID_NONE));

    if (m_Active == 0)
        return;
    CObject* const otherObj = other->GetObject();
    if (otherObj == nullptr || !IsObjectClass(otherObj, CObject::CLASS_PROJECTILE))
        return;

    Explode(&a->point);

    // The shot's owner (+0xe4) must be the player's character (DAT_00673378).
    if (static_cast<CProjectile const*>(otherObj)->m_OwnerID != GetPlayerCharacterID())
        return;
    CliDynamicAsteroid* const owner = GetOwner();
    if (owner == nullptr)
        return;

    // The manager's common field (no null test) at the camera position the draw last stored
    // (+0x28).
    Universe::IZone const* const zone = owner->m_CmnField->GetLootableZone(owner->m_CameraPos);
    if (zone == nullptr)
        return;
    CmnAsteroid::LootableZoneEntry const* const loot =
        static_cast<CmnAsteroid::LootableZoneEntry const*>(zone->GetLootableInfo());
    if (loot == nullptr)
        return;

    // On only while 1 / dynamic_loot_difficulty is strictly greater than the roll (NaN not).
    double const roll = (double)rand() * RAND_SCALE;
    double const chance = 1.0 / (double)loot->dynamicLootDifficulty;
    if (!(chance > roll))
        return;

    // min and max - min are rounded to float first.
    float const minimum = (float)loot->dynamicLootCountMin;
    float const invDetail = owner->m_InvDetailScale;
    float const range = (float)((double)loot->dynamicLootCountMax - minimum);
    double const scaled =
        (double)rand() * invDetail * range * RAND_SCALE + minimum + 0.5f;
    unsigned const quantity = (unsigned)(int)scaled;

    // get_position runs before StarSysGetActiveSystemID, as retail.
    Vector const& pos = GetPosition();
    unsigned const systemID = StarSysGetActiveSystemID();
    LocalServer()->MineAsteroid(systemID, pos, loot->dynamicLootContainerID.m_ID,
                                loot->dynamicLootCommodityID.m_ID, quantity,
                                GetPlayerConnectionID());
}

void CCliDynamicAsteroidGameobj::Explode(Vector const* pos)
{
    m_Active = 0;
    if (m_Object != nullptr)
        PhySys::SetCollisionState(m_Object, false);
    m_EffectList.Remove(reinterpret_cast<EffectCompanion*>(m_Companion));
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    Vector const copy = *where;

    if (m_ExplosionArch == nullptr)
        return;
    if (m_ExplosionArch->m_Process != Archetype::Explosion::PROCESS_NONE)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x84c,
              "Explosion process for dynamic asteroid should be set to NONE");
        return;
    }
    m_Actions.Add(CAction_Explode::Create(m_ExplosionArch, this, &copy));
}

unsigned short* CCliDynamicAsteroidGameobj::Slot1bc(unsigned short* out, unsigned a, unsigned b,
                                                   unsigned c, unsigned d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return CliAsteroidSlot1BcBody(out);
}

void CCliDynamicAsteroidGameobj::Place(Vector const* pos, float maxVelocity,
                                       float maxAngularVelocity)
{
    // _control87(0, 0) only reads the control word, as retail.
    Matrix const identity(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    _control87(0, 0);
    // No null test of Object.
    PhySys::BeamR(m_Object, *pos, identity, true);

    // Each stored as a float.
    float const x = (float)rand() * RAND_SCALE2 - 1.0f;
    float const y = (float)rand() * RAND_SCALE2 - 1.0f;
    float const z = (float)rand() * RAND_SCALE2 - 1.0f;
    // Each squared, the square negated unless the value is above 0 (NaN negates).
    float signedX = x * x;
    if (!(x > 0.0f))
        signedX = -signedX;
    float signedY = y * y;
    if (!(y > 0.0f))
        signedY = -signedY;
    float signedZ = z * z;
    if (!(z > 0.0f))
        signedZ = -signedZ;

    Vector target;
    target.x = signedX * maxVelocity;
    target.y = signedY * maxVelocity;
    target.z = signedZ * maxVelocity;
    Vector const current = PhySys::GetVelocity(m_Object);
    Vector delta;
    delta.x = target.x - current.x;
    delta.y = target.y - current.y;
    delta.z = target.z - current.z;
    PhySys::AddToVelocity(m_Object, delta);

    // r1 is drawn first (used for y) and kept as a float; r2 goes to x.
    Vector const angCurrent = PhySys::GetAngularVelocityOS(m_Object);
    float const r1 = (float)rand() * RAND_SCALE;
    float const r2Scaled = (float)rand() * RAND_SCALE * maxAngularVelocity;
    float const angX = (r2Scaled + r2Scaled) - maxAngularVelocity;
    float const r1Scaled = r1 * maxAngularVelocity;
    float const angY = (r1Scaled + r1Scaled) - maxAngularVelocity;
    float const angZ =
        (float)rand() * maxAngularVelocity * RAND_SCALE2 - maxAngularVelocity;
    Vector angDelta;
    angDelta.x = angX - angCurrent.x;
    angDelta.y = angY - angCurrent.y;
    angDelta.z = angZ - angCurrent.z;
    PhySys::AddToAngularVelocityOS(m_Object, angDelta);
    // Retail calls GetAngularVelocityOS once more and drops the result.
    (void)PhySys::GetAngularVelocityOS(m_Object);

    if (m_Companion[2] != nullptr)
        static_cast<CParticleEffect*>(m_Companion[2])->SetIntensity(0.0f);
}

CliDynamicAsteroid* CCliDynamicAsteroidGameobj::GetOwner() const
{
    return m_DynamicAsteroidOwner;
}

void CCliDynamicAsteroidGameobj::SetOwner(CliDynamicAsteroid* owner)
{
    static_assert(sizeof(CliDynamicAsteroid*) == 4, "the +0xa8 owner is one dword");
    m_DynamicAsteroidOwner = owner;
}

// ===========================================================================
// The [DynamicAsteroids] manager
// ===========================================================================

CliDynamicAsteroid* CliDynamicAsteroid::Construct(CmnAsteroid::AsteroidField* cmnField)
{
    // In retail store order. m_SlotCount (+0x14), m_CameraPos (+0x28), m_MeshDesc (+0x38),
    // PrimitiveType (+0xac), the two totals (+0xb4 / +0xb8) and m_InvDetailScale (+0xe4) are not
    // written; FCliAsteroid::LoadFieldINI sets m_InvDetailScale right after.
    this->m_CmnField = cmnField;
    m_TintedDiffuse0 = 1.0f;
    m_TintedDiffuse1 = 1.0f;
    m_TintedDiffuse2 = 1.0f;
    m_TintedAmbient0 = 1.0f;
    m_TintedAmbient1 = 1.0f;
    m_TintedAmbient2 = 1.0f;
    m_ColorShift0 = 1.0f;
    m_ColorShift1 = 1.0f;
    m_ColorShift2 = 1.0f;
    m_DetailScale = 1.0f;
    m_MaxVelocity = 50.0f;
    m_MaxAngularVelocity = 5.0f;
    m_CountINI = 10;
    m_PlacementRadius = 150.0f;
    m_PlacementRadiusInner = 75.0f;
    m_Arch = nullptr;
    m_SlotPtrs = nullptr;
    m_SpawnAllowed = 0;
    m_AnyVisible = 0;
    m_Zone = nullptr;
    m_Material = nullptr;
    m_Mesh = nullptr;
    if (this->m_CmnField == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_CliAsteroidSourceFile, 0x8ab,
              "NULL common field passed to dynamic asteroid manager");
    }
    return this;
}

void CliDynamicAsteroid::ReleaseSlots()
{
    if (m_SlotPtrs == nullptr)
        return;
    for (int index = 0; index < m_SlotCount; ++index)
    {
        if (m_SlotPtrs[index] == nullptr)
            continue;
        m_SlotPtrs[index]->MarkForRemoval(true);
        m_SlotPtrs[index] = nullptr;
    }
}

void CliDynamicAsteroid::Destroy()
{
    // Arch (+8) is left as it is after the release.
    if (m_Arch != nullptr)
        m_Arch->Release();
    // Retail inlines the slot loop.
    ReleaseSlots();
    ::operator delete(m_SlotPtrs);
    m_SlotPtrs = nullptr;
    if (m_Material != nullptr)
    {
        m_Material->Release();
        m_Material = nullptr;
    }
    // Mesh (+0xb0) is not cleared, as retail.
    CliDynamicAsteroidMesh* const mesh = this->m_Mesh;
    if (mesh == nullptr)
        return;

    ::operator delete(mesh->verts);
    mesh->verts = nullptr;
    mesh->vertCount = 0;
    ::operator delete(mesh->indices);
    mesh->indices = nullptr;
    mesh->indexCount = 0;
    ::operator delete(mesh);
}

void CliDynamicAsteroid::ParseINI(INIReader& reader)
{
    if (reader.ReadValue())
    {
        do
        {
            if (reader.IsValue("asteroid"))
            {
                char const* const name = reader.GetValueString(0);
                IDString id;
                id.m_ID = CreateID(name);
                m_Arch = Archetype::GetDynamicAsteroid(Archetype::GetDynamicAsteroidID(id));
                if (m_Arch == nullptr)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: dynamic asteroid archetype (%s) not found",
                          g_CliAsteroidSourceFile, 0x8cb, name);
                }
                if (m_Arch != nullptr)
                {
                    m_Arch->Load();
                    if (m_Arch->m_Companion != nullptr)
                        m_Arch->m_Companion->Load(0);
                }
            }
            else if (reader.IsValue("count"))
            {
                m_CountINI = (int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("placement_radius"))
            {
                // 0.7 is a double (DAT_005cf0f8).
                float const radius = reader.GetValueFloat(0);
                m_PlacementRadius = radius;
                m_PlacementRadiusInner = (float)(radius * 0.7);
            }
            else if (reader.IsValue("max_velocity"))
            {
                m_MaxVelocity = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("max_angular_velocity"))
            {
                m_MaxAngularVelocity = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("color_shift"))
            {
                // All three read, then stored.
                float const r = reader.GetValueFloat(0);
                float const g = reader.GetValueFloat(1);
                float const b = reader.GetValueFloat(2);
                m_ColorShift0 = r;
                m_ColorShift1 = g;
                m_ColorShift2 = b;
            }
        } while (reader.ReadValue());
    }

    ReleaseSlots();
    ::operator delete(m_SlotPtrs);
    m_SlotPtrs = nullptr;
    m_SlotCount = (int)(
        (double)m_CountINI * m_DetailScale + 0.5f);
    m_SlotPtrs = static_cast<CCliDynamicAsteroidGameobj**>(::operator new(
        (unsigned)m_SlotCount * sizeof(CCliDynamicAsteroidGameobj*)));
    for (int index = 0; index < m_SlotCount; ++index)
        m_SlotPtrs[index] = nullptr;

    if (m_Material != nullptr)
    {
        m_Material->Release();
        m_Material = nullptr;
    }
    m_MeshVertTotal = 0;
    m_MeshIndexTotal = 0;

    if (m_Arch != nullptr)
    {
        IMesh* mesh = nullptr;
        IRenderableMesh* rMesh = nullptr;
        int const engineIndex = (int)m_Arch->m_EngineIndex;
        if (DALib::g_Engine->QueryEngineComponent(engineIndex, Iids::g_Mesh,
                                                reinterpret_cast<void**>(&mesh)) < 0)
        {
            // No mesh block and no vertex source descriptor.
            this->m_Mesh = nullptr;
            if (rMesh != nullptr)
                rMesh->Release();
            if (mesh != nullptr)
                mesh->Release();
            return;
        }
        mesh->OpenFaceGroup(0, MESH_OPEN_READ);
        if (m_Material == nullptr)
            mesh->GetFaceGroupMaterial(&m_Material);
        mesh->GetFaceGroupPrimitiveType(&m_PrimitiveType);
        mesh->CloseFaceGroup();
        DALib::g_Renderer->SetArchetypeLOD((intptr_t)engineIndex, 0);
        // The result is not tested, as retail.
        DALib::g_Engine->QueryEngineComponent(engineIndex,
                                            Iids::g_RenderableMesh,
                                            reinterpret_cast<void**>(&rMesh));
        CliDynamicAsteroidMesh* const block =
            static_cast<CliDynamicAsteroidMesh*>(::operator new(sizeof(CliDynamicAsteroidMesh)));
        block->verts = nullptr;
        block->indices = nullptr;
        block->indexCount = 0;
        block->vertCount = 0;
        this->m_Mesh = block;
        // Retail's per-vertex texcoord constructors (FUN_0043d950) write nothing.
        rMesh->GetVertexCount(&block->vertCount);
        block->verts = static_cast<unsigned char*>(
            ::operator new((unsigned)block->vertCount * 0x2c));
        m_MeshVertTotal += (unsigned)block->vertCount;
        rMesh->CopyVertexData(block->verts, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2,
                     0, block->vertCount);
        rMesh->GetIndexCount(&block->indexCount);
        block->indices = static_cast<unsigned short*>(
            ::operator new((unsigned)block->indexCount * 2));
        rMesh->CopyIndices(&block->indices, block->indexCount);
        m_MeshIndexTotal += (unsigned)block->indexCount;
        if (rMesh != nullptr)
            rMesh->Release();
        if (mesh != nullptr)
            mesh->Release();
    }

    // With no archetype too, through whatever +0xb0 holds (no null test, as retail).
    CliAsteroidFillVertexSource(&m_MeshDesc, this->m_Mesh->verts,
                                (unsigned short)m_MeshVertTotal);
}

CCliDynamicAsteroidGameobj* CliDynamicAsteroid::Spawn()
{
    CCliDynamicAsteroidGameobj* const go = new CCliDynamicAsteroidGameobj(this);
    go->Create(m_Arch);
    // The object narrowed by class & 0x4001 (null otherwise, not tested).
    CObject* const obj = go->GetObject();
    CDynamicAsteroid* const dynamic =
        ObjectCast<CDynamicAsteroid>(obj, CObject::CLASS_DYNAMIC_ASTEROID);
    CDynamicAsteroid::CreateParms parms;
    parms.systemID = 0;
    parms.velocity = {0.0f, 0.0f, 0.0f};
    parms.angularVelocity = {0.0f, 0.0f, 0.0f};
    parms.systemID = StarSysGetActiveSystemID();
    dynamic->Init(parms);
    // Collisions off while it waits to be placed.
    if (go->GetObject() != nullptr)
        PhySys::SetCollisionState(go->GetObject(), false);
    go->PostCreateInit();
    ClientObjDB_RegisterGameobj(go, false);
    go->m_Active = 0;
    go->m_Placed = 0;
    return go;
}

void CliDynamicAsteroid::Update(CSpaceCamera* cam, float dt,
                                 Exclusion::CAsteroidExclusionZoneMgr* exclusionMgr)
{
    // Dt is not read.
    (void)dt;

    if (GetGameOption(GAME_OPT_DYN_ASTEROIDS) == 0)
    {
        if (m_SlotPtrs == nullptr)
            return;
        for (int index = 0; index < m_SlotCount; ++index)
        {
            if (m_SlotPtrs[index] == nullptr)
                continue;
            m_SlotPtrs[index]->MarkForRemoval(true);
            m_SlotPtrs[index] = nullptr;
        }
        ::operator delete(m_SlotPtrs);
        m_SlotPtrs = nullptr;
        return;
    }

    if (m_SlotPtrs == nullptr)
    {
        m_SlotCount = (int)(
            (double)m_CountINI * m_DetailScale + 0.5f);
        m_SlotPtrs = static_cast<CCliDynamicAsteroidGameobj**>(::operator new(
            (unsigned)m_SlotCount * sizeof(CCliDynamicAsteroidGameobj*)));
        for (int index = 0; index < m_SlotCount; ++index)
            m_SlotPtrs[index] = nullptr;
    }

    // The spawn centre: the camera position plus the view axis (the orientation's third
    // column) times -m_PlacementRadiusInner.
    ICamera* const camera = AsCamera(cam);
    const Matrix* const orient = camera->GetOrientation();
    float const negInner = -m_PlacementRadiusInner;
    float const offsetX = orient->e[0][2] * negInner;
    float const offsetY = orient->e[1][2] * negInner;
    float const offsetZ = orient->e[2][2] * negInner;
    const Vector* const camPos = camera->GetPosition();
    Vector centre;
    centre.x = offsetX + camPos->x;
    centre.y = offsetY + camPos->y;
    centre.z = offsetZ + camPos->z;

    // No spawning while the player's ship (class & 0x503) is in a tradelane; otherwise only
    // when there is no zone or its immersion at the centre is above 0.001 (NaN blocks).
    CClientGameobj* const playerGo =
        static_cast<CClientGameobj*>(GetPlayerObjRW());
    CObject* const playerObj = (playerGo != nullptr) ? playerGo->GetObject() : nullptr;
    if (playerObj != nullptr &&
        IsObjectClass(playerObj, CObject::CLASS_SHIP) &&
        static_cast<CShip*>(playerObj)->IsUsingTradelane())
    {
        m_SpawnAllowed = 0;
    }
    else if (m_Zone != nullptr && !(m_Zone->GetImmersion(centre) > SPAWN_IMMERSION))
    {
        m_SpawnAllowed = 0;
    }
    else
    {
        m_SpawnAllowed = 1;
    }
    // An excluded centre blocks it too.
    if (m_SpawnAllowed != 0 && exclusionMgr != nullptr)
    {
        m_SpawnAllowed =
            exclusionMgr->IsExcluded(centre, Exclusion::EOT_DYNAMIC_ASTEROID, nullptr) ? 0 : 1;
    }

    // The recycle distance and the fade band are kept as doubles.
    float const radius = m_PlacementRadius;
    double const radiusSq = (double)radius * radius;
    double const farSq = FAR_FACTOR * radiusSq;
    double const fadeSq = radiusSq * FADE_FACTOR;
    double const bandStart = farSq - fadeSq;
    m_AnyVisible = 0;

    for (int index = 0; index < m_SlotCount; ++index)
    {
        CCliDynamicAsteroidGameobj* go = m_SlotPtrs[index];
        float distSq = 0.0f;
        bool fade = false;
        if (go != nullptr && go->m_Placed != 0)
        {
            // Summed z, y, then x, stored as a float; inside the recycle distance -> the fade.
            Vector const& pos = go->GetPosition();
            float const dx = pos.x - centre.x;
            float const dy = pos.y - centre.y;
            float const dz = pos.z - centre.z;
            distSq = (dz * dz + dy * dy) + dx * dx;
            if (!(distSq > farSq))
                fade = true;
            else
                go->m_Placed = 0;
        }

        if (fade)
        {
            if (m_SlotPtrs[index]->m_Active == 0)
                continue;
            double alpha = 1.0;
            if (distSq > bandStart)
                alpha = (farSq - distSq) / fadeSq;
            m_SlotPtrs[index]->m_Alpha = (float)alpha;
            if (alpha > VISIBLE_ALPHA)
                m_AnyVisible = 1;
            continue;
        }

        if (m_SpawnAllowed == 0)
        {
            // Out of range with spawning blocked -- released.
            if (m_SlotPtrs[index] != nullptr)
            {
                m_SlotPtrs[index]->MarkForRemoval(true);
                m_SlotPtrs[index] = nullptr;
            }
            continue;
        }

        // Both conditions below only warn.
        if (m_SlotPtrs[index] == nullptr)
            m_SlotPtrs[index] = Spawn();
        if (m_SlotPtrs[index] == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x986,
                  "dynamic asteroid not created");
        }
        if (m_SlotPtrs[index]->m_Placed != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x988,
                  "dynamic asteroid should be flagged as !valid_pos");
        }

        float const placeRadius = m_PlacementRadius;
        Vector const unit = RandomOnUnitSphere();
        Vector place;
        place.x = placeRadius * unit.x + centre.x;
        place.y = placeRadius * unit.y + centre.y;
        place.z = placeRadius * unit.z + centre.z;

        go = m_SlotPtrs[index];
        go->m_EffectList.Remove(reinterpret_cast<EffectCompanion*>(go->m_Companion));
        if (m_SlotPtrs[index]->GetObject() != nullptr)
            PhySys::SetCollisionState(m_SlotPtrs[index]->GetObject(), false);
        m_SlotPtrs[index]->Place(&place, m_MaxVelocity, m_MaxAngularVelocity);
        if (m_SlotPtrs[index]->GetObject() != nullptr)
            PhySys::SetCollisionState(m_SlotPtrs[index]->GetObject(), true);

        // An effect that is still alive (the keep tests of GameobjEffectList::Sweep) warns
        // and is dropped.
        go = m_SlotPtrs[index];
        Archetype::CDynamicAsteroidArchetype* const arch = this->m_Arch;
        CParticleEffect* const particle = static_cast<CParticleEffect*>(go->m_Companion[2]);
        ISoundSource* const sound = static_cast<ISoundSource*>(go->m_Companion[1]);
        CGameLight* const light = static_cast<CGameLight*>(go->m_Companion[3]);
        bool live = false;
        if (particle != nullptr && (particle->m_EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
            live = true;
        else if (sound != nullptr && sound->IsActive() != 0)
            live = true;
        else if (light != nullptr && light->m_Anim.m_Keys == nullptr)
            live = true;
        if (live)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x87c,
                  "dynamic asteroid effect already created");
            go->m_EffectList.Remove(reinterpret_cast<EffectCompanion*>(go->m_Companion));
        }

        // The archetype companion's particle_effect as a one-shot on the gameobj (DAT_00674c60)
        // with an identity frame.
        Archetype::ICliObj* const cliComp = arch->m_Companion;
        if (cliComp != nullptr && Archetype::CliDynamicAsteroidHasParticleEffect(cliComp))
        {
            Transform frame;
            TransformSetIdentity(frame);
            int const engineIndex = (int)go->GetIndex();
            IDString const* const effectID = Archetype::CliDynamicAsteroidParticleEffect(cliComp);
            if (!effectID->IsEmpty())
            {
                CliCreateEffectOneShot(FindEffectArch(&effectID->m_ID), go, engineIndex, &frame,
                                       reinterpret_cast<EffectCompanion*>(go->m_Companion));
            }
        }

        m_SlotPtrs[index]->m_Placed = 1;
        m_SlotPtrs[index]->m_Active = 1;
        m_AnyVisible = 1;
    }
}

void CliDynamicAsteroid::Draw(CSpaceCamera* cam, unsigned char* ambientDone, CliAsteroid* field)
{
    if (GetGameOption(GAME_OPT_DYN_ASTEROIDS) == 0)
        return;
    if (m_SlotPtrs == nullptr)
        return;
    if (cam == nullptr)
        return;

    // The camera position into +0x28 (read by the loot roll).
    ICamera* const camera = AsCamera(cam);
    const Vector* const camPos = camera->GetPosition();
    m_CameraPos = *camPos;
    if (m_AnyVisible == 0)
        return;

    IVertexBufferManager* const vbMgr = DALib::g_VertexBuffer;
    VertexMemoryLock lock;
    if (vbMgr->LockVertexMemory((unsigned int)m_MeshDesc.srcFvf,
                                (unsigned int)m_MeshDesc.srcCount, &lock) < 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x9bd,
              "could not lock the vertex buffer for dynamic asteroids");
        return;
    }
    vbMgr->CopyVertexData(lock.vertices, lock.listing.fvf, &m_MeshDesc, 0, m_MeshDesc.srcCount);
    vbMgr->UnlockVertexMemory(&lock);

    if (m_Material != nullptr)
        m_Material->Bind(nullptr);

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    ApplyRsTable(pipe, g_RsAsteroidOpaque);
    int savedAlphaBlend = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &savedAlphaBlend);
    pipe->SetRenderState(D3DRS_ALPHAREF, 5);

    // The 0x44-byte material block; without LIGHTING the ambient is the diffuse (and its
    // alpha).
    unsigned char blending = 0;
    float materialBlock[0x11] = {};
    int const lighting = GetGameOption(GAME_OPT_LIGHTING);
    materialBlock[0] = m_TintedDiffuse0;
    materialBlock[1] = m_TintedDiffuse1;
    materialBlock[2] = m_TintedDiffuse2;
    if (lighting != 0)
    {
        materialBlock[4] = m_TintedAmbient0;
        materialBlock[5] = m_TintedAmbient1;
        materialBlock[6] = m_TintedAmbient2;
    }
    else
    {
        materialBlock[4] = materialBlock[0];
        materialBlock[7] = materialBlock[3];
        materialBlock[5] = materialBlock[1];
        materialBlock[6] = materialBlock[2];
    }

    Transform view;
    view = *camera->GetViewTransform();

    for (int index = 0; index < m_SlotCount; ++index)
    {
        CCliDynamicAsteroidGameobj* const go = m_SlotPtrs[index];
        if (go == nullptr || go->m_Active == 0)
            continue;
        if (go->m_Alpha <= VISIBLE_ALPHA)
            continue;

        // The field's ambient pass once per frame.
        if (*ambientDone == 0)
        {
            field->LightAround(cam, 100.0f);
            *ambientDone = 1;
        }

        // Pipeline state 7 set -> the combined modelview; otherwise world and view apart.
        Transform world;
        world = m_SlotPtrs[index]->GetTransform();
        int modelviewFlag = 1;
        pipe->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &modelviewFlag);
        if (modelviewFlag != 0)
        {
            Transform combined;
            CliAsteroidMathEngine()->MulTransform(combined, view, world);
            Transform modelview = combined;
            pipe->SetModelview(&modelview);
        }
        else
        {
            pipe->SetWorld(&world);
            pipe->SetView(&view);
        }

        // Not below 1.0 (NaN included) -> the opaque states every time; below 1.0 -> the blend
        // states, once until an opaque slot resets the flag.
        materialBlock[3] = m_SlotPtrs[index]->m_Alpha;
        if (!(materialBlock[3] < 1.0f))
        {
            ApplyRsTable(pipe, g_RsAsteroidOpaque);
            pipe->SetRenderState(D3DRS_ALPHAREF, 0x7f);
            blending = 0;
        }
        else if (blending == 0)
        {
            ApplyRsTable(pipe, g_RsAsteroidBlend);
            pipe->SetRenderState(D3DRS_ALPHAREF, 5);
            blending = 1;
        }

        pipe->SetMaterial((const D3DMATERIAL8*)materialBlock);
        pipe->DrawIndexedPrimitiveVB(m_PrimitiveType, lock.listing.vertexBuffer,
                                     (unsigned int)lock.listing.baseVertex,
                                     (unsigned int)m_MeshDesc.srcCount,
                                     m_Mesh->indices,
                                     (unsigned int)m_Mesh->indexCount, 0);

        // The particle's intensity follows the alpha.
        if (m_SlotPtrs[index]->m_Companion[2] != nullptr)
        {
            static_cast<CParticleEffect*>(m_SlotPtrs[index]->m_Companion[2])
                ->SetIntensity(materialBlock[3]);
        }
        m_SlotPtrs[index]->m_EffectList.Sweep();
    }

    pipe->SetRenderState(D3DRS_ALPHAREF, savedAlphaBlend);
    ApplyRsTable(pipe, g_RsAsteroidOpaque);
}

// Inlined in FUN_00520850: a new manager's tints from the field's -- diffuse (+0xbc) =
// color_shift * the field's diffuse (+0xb4), ambient (+0xc8) = color_shift * the field's
// ambient (+0xc0), both clamped to 1.0 from above only.
void CliDynamicAsteroid::ApplyParentTints(CliAsteroid* parent)
{
    ColorRGB diffuse;
    diffuse.r = parent->m_DiffuseColor0 * m_ColorShift0;
    diffuse.g = m_ColorShift1 * parent->m_DiffuseColor1;
    diffuse.b = m_ColorShift2 * parent->m_DiffuseColor2;
    m_TintedDiffuse0 = diffuse.r;
    m_TintedDiffuse1 = diffuse.g;
    m_TintedDiffuse2 = diffuse.b;

    ColorRGB ambient;
    CliAsteroidMulColor(&ambient, &m_ColorShift0, &parent->m_AmbientColor0);
    m_TintedAmbient0 = ambient.r;
    m_TintedAmbient1 = ambient.g;
    m_TintedAmbient2 = ambient.b;

    CliAsteroidClampColorToOne(&m_TintedDiffuse0);
    CliAsteroidClampColorToOne(&m_TintedAmbient0);
}
