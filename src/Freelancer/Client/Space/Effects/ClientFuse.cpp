// The client fuse database and fuse actions: reading the fuse ini files and running the actions
// (explosion, camera particles, effect, impulse, ignite fuse) of a burning fuse.
//
// The classes are declared in ClientFuse.h.
//
// Retail: freelancer.exe, Client\Space (ClientFuse and its action classes).

#include "ClientFuse.h"

#include "CliLauncher.h" // EffectCompanion::Clear
#include "Action_Explode.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/PhySys.h"
#include "ParticleEffect.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// Helpers local to this file.
namespace
{
    // This file's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_FuseMath = nullptr;

    CI3DMathEngine* FuseMath()
    {
        if (g_FuseMath == nullptr)
            g_FuseMath = Acquire3DMathEngine();
        return g_FuseMath;
    }

    // pi/180 as a float.
    float const DEG_TO_RAD = 0.01745329238474369f;

    // CClientImpulseAction::Trigger's minimum radius / force and its "on top of the point"
    // distance.
    double const IMPULSE_MINIMUM = 0.0001;

    // CStartEffectAction::Trigger's "ROOT" hardpoint name, StringAlloc'd (not temporary) by a
    // static initializer.
    char* g_FuseRootHardpoint = StringAlloc("ROOT", false);

    // One pass of the row rotation CStartEffectAction::Read runs for "ori_offset". The angle is
    // in double; its cosine is rounded to float, its sine stays double. For each column:
    // A = cos*A - sin*B, B = sin*A + cos*B (both from the old A and B).
    void RotateRowPair(float* rowA, float* rowB, float degrees)
    {
        double const angle = (double)degrees * (double)DEG_TO_RAD;
        float const cosValue = (float)std::cos(angle);
        double const sinValue = std::sin(angle);
        for (int column = 0; column < 3; ++column)
        {
            float const a = rowA[column];
            float const b = rowB[column];
            rowA[column] = (float)((double)cosValue * (double)a -
                                              sinValue * (double)b);
            rowB[column] = (float)(sinValue * (double)a +
                                              (double)cosValue * (double)b);
        }
    }
} // namespace

// ---------------------------------------------------------------------------
// CClientFuse
// ---------------------------------------------------------------------------

CClientFuse::CClientFuse(IDString const& nickname, float lifetime)
    : CFuse(nickname, lifetime)
    , m_Host(nullptr)
{
}

CClientFuse::CClientFuse(CClientFuse const& other)
    : CFuse(other)
    , m_Host(other.m_Host)
{
}

// Retail: 0x0052aab0
CClientFuse::~CClientFuse()
{
}

// Retail: 0x00529e10
bool CClientFuse::Read(INIReader& reader)
{
    if (!ReadFuseValues(reader))
        return false;
    if (!reader.ReadHeader())
        return true;

    for (;;)
    {
        CClientFuseAction* action = nullptr;
        if (reader.IsHeader("start_explosion"))
            action = new CStartExplosionAction();
        else if (reader.IsHeader("start_cam_particles"))
            action = new CStartCameraParticlesAction();
        else if (reader.IsHeader("start_effect"))
            action = new CStartEffectAction();
        else if (reader.IsHeader("impulse"))
            action = new CClientImpulseAction();
        else if (reader.IsHeader("ignite_fuse"))
            action = new CClientIgniteFuseAction();
        else if (reader.IsHeader("fuse"))
            return true; // the next fuse starts here; the caller reads it

        if (action != nullptr)
        {
            // A failed read returns false and leaks the action (retail).
            if (!action->Read(reader))
                return false;
            // Keyed by trigger time.
            m_Actions.insert(std::multimap<float, CFuseAction*>::value_type(
                action->GetTriggerTime(), action));
            if (action->ShouldRandomize())
                m_NeedsRandomize = true;
        }

        if (!reader.ReadHeader())
            return true;
    }
}

// Retail: 0x0052a4d0
void CClientFuse::BindHost(CClientGameobj* newHost)
{
    m_Host = newHost;
    for (std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin(); it != m_Actions.end(); ++it)
        static_cast<CClientFuseAction*>(it->second)->SetHost(newHost);
}

// ---------------------------------------------------------------------------
// CClientFuseAction
// ---------------------------------------------------------------------------

CClientFuseAction::CClientFuseAction()
    : m_Host(nullptr)
{
}

// Retail: 0x0052a250
CClientFuseAction::~CClientFuseAction()
{
}

// Retail: 0x0052b430
void CClientFuseAction::UnTriggerAndSettle(unsigned short subObjID)
{
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
    if (m_TriggeredSubObjs.empty())
        m_Triggered = false;
}

// ---------------------------------------------------------------------------
// CStartExplosionAction
// ---------------------------------------------------------------------------

CStartExplosionAction::CStartExplosionAction()
    : m_ExplosionArch(nullptr)
{
    m_Explosion.Clear();
    m_Hardpoint.Clear();
    m_PosOffset = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x0052a0f0
CFuseAction* CStartExplosionAction::Clone() const
{
    // A new object, then its CopyArchProperties copies *this.
    CStartExplosionAction* copy = new CStartExplosionAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052b020
bool CStartExplosionAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("explosion"))
        {
            m_Explosion.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("pos_offset"))
        {
            float const x = reader.GetValueFloat(0);
            float const y = reader.GetValueFloat(1);
            float const z = reader.GetValueFloat(2);
            m_PosOffset = {x, y, z};
        }
    }
    return true;
}

// Retail: 0x0052b290
int CStartExplosionAction::Load()
{
    m_ExplosionArch = Archetype::GetExplosion(m_Explosion);
    if (m_ExplosionArch != nullptr)
        ExplosionArchAddRef(m_ExplosionArch);
    return CFuseAction::Load();
}

// Retail: 0x0052b2c0
int CStartExplosionAction::UnLoad()
{
    // The pointer is left as it is after the release.
    if (m_ExplosionArch != nullptr)
        ExplosionArchRelease(m_ExplosionArch);
    return CFuseAction::UnLoad();
}

// Retail: 0x0052b150
void CStartExplosionAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        // The explosion is looked up again by name (not m_ExplosionArch); only one whose
        // process is PROCESS_NONE starts.
        Archetype::Explosion* const arch = Archetype::GetExplosion(m_Explosion);
        if (arch != nullptr && arch->Process == Archetype::Explosion::PROCESS_NONE)
        {
            long hpHandle = 0;
            HardpointInfo info;
            if (FindHardpointOS((long)GetHost()->GetIndex(), m_Hardpoint.Value, hpHandle,
                                 info))
            {
                // Into world space on the handle it came back with.
                HardpointToWorld(hpHandle, info);

                // pos_offset turned by the hardpoint's orientation, added to its position.
                Vector turned;
                FuseMath()->TransformMatrix(turned, info.Orient,
                                            m_PosOffset);
                Vector pos;
                pos.x = turned.x + info.Position.x;
                pos.y = turned.y + info.Position.y;
                pos.z = turned.z + info.Position.z;

                CAction_Explode* const explode = CAction_Explode::Create(arch, GetHost(), &pos);
                if (explode != nullptr)
                    GetHost()->AddAction(explode);
            }
        }
    }

    // The CFuseAction::Trigger tail.
    CFuseAction::Trigger(sourceID, subObjID);
}

// Retail: 0x0052b430
void CStartExplosionAction::UnTrigger(unsigned short subObjID)
{
    UnTriggerAndSettle(subObjID);
}

// Retail: 0x0052b110
void CStartExplosionAction::CopyArchProperties(CStartExplosionAction const& other)
{
    // m_ExplosionArch (the loaded arch) is not copied.
    CFuseAction::CopyArchProperties(other);
    m_Explosion = other.m_Explosion;
    m_Hardpoint = other.m_Hardpoint;
    m_PosOffset = other.m_PosOffset;
}

// ---------------------------------------------------------------------------
// CStartCameraParticlesAction
// ---------------------------------------------------------------------------

CStartCameraParticlesAction::CStartCameraParticlesAction()
    : m_EffectArch(nullptr)
{
    m_Effect.Clear();
}

// Retail: 0x0052a1b0
CFuseAction* CStartCameraParticlesAction::Clone() const
{
    CStartCameraParticlesAction* copy = new CStartCameraParticlesAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052b2e0
bool CStartCameraParticlesAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("effect"))
            m_Effect.ID = CreateID(reader.GetValueString());
    }
    return true;
}

// Retail: 0x0052b4a0
int CStartCameraParticlesAction::Load()
{
    m_EffectArch = FindEffectArch(&m_Effect.ID);
    if (m_EffectArch != nullptr)
        m_EffectArch->AddRef(0);
    return CFuseAction::Load();
}

// Retail: 0x0052b4d0
int CStartCameraParticlesAction::UnLoad()
{
    // The pointer is not cleared after the release.
    if (m_EffectArch != nullptr)
        m_EffectArch->Release();
    return CFuseAction::UnLoad();
}

// Retail: 0x0052b370
void CStartCameraParticlesAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        // The host's transform is read before the id is tested.
        Vector const velocity = {0.0f, 0.0f, 0.0f};
        Transform const& hostXform = GetHost()->GetTransform();

        // A non-empty m_Effect is looked up again (not m_EffectArch) and started on the camera
        // particles factory with no companion out.
        if (!m_Effect.IsEmpty())
        {
            CLI_EFFECT_FACTORY_CAMERA_PARTICLES.CreateEffectWorldOneShotOn(FindEffectArch(&m_Effect.ID),
                                                                         &hostXform, &velocity,
                                                                         nullptr);
        }
    }

    // The CFuseAction::Trigger tail.
    CFuseAction::Trigger(sourceID, subObjID);
}

// Retail: 0x0052b430
void CStartCameraParticlesAction::UnTrigger(unsigned short subObjID)
{
    UnTriggerAndSettle(subObjID);
}

// Retail: 0x0052b350
void CStartCameraParticlesAction::CopyArchProperties(CStartCameraParticlesAction const& other)
{
    CFuseAction::CopyArchProperties(other);
    m_Effect = other.m_Effect;
}

// ---------------------------------------------------------------------------
// CStartEffectAction
// ---------------------------------------------------------------------------

CStartEffectAction::CStartEffectAction()
    : m_Attached(false)
    , m_EffectArch(nullptr)
{
    m_Effect.Clear();
    m_Companion.EffectArchetype = nullptr;
    m_Companion.Sound = nullptr;
    m_Companion.Effect = nullptr;
    m_Companion.Light = nullptr;
}

// Retail: 0x0052b510
CStartEffectAction::~CStartEffectAction()
{
    // The original runs the companion release twice -- the class body's, then the companion
    // member's destructor, which finds everything null. Then the hardpoint vector and
    // ~CFuseAction.
    m_Companion.Clear();
    m_Companion.Clear();
}

// Retail: 0x0052a280
CFuseAction* CStartEffectAction::Clone() const
{
    CStartEffectAction* copy = new CStartEffectAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052b5f0
bool CStartEffectAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("effect"))
        {
            m_Effect.ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("attached"))
        {
            m_Attached = reader.GetValueBool(0);
        }
        else if (reader.IsValue("hardpoint"))
        {
            // {name, identity matrix, zero offset}, appended.
            StartEffectHardpoint entry;
            entry.Hardpoint.Clear();
            entry.Orientation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            entry.PosOffset = {0.0f, 0.0f, 0.0f};
            entry.Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
            m_Hardpoints.insert(m_Hardpoints.end(), 1, entry);
        }
        else if (reader.IsValue("pos_offset"))
        {
            if (m_Hardpoints.empty())
            {
                reader.LogLink("StartEffectAction::Read() pos_offset precedes any hardpoint.  Ignored.");
            }
            else
            {
                float const x = reader.GetValueFloat(0);
                float const y = reader.GetValueFloat(1);
                float const z = reader.GetValueFloat(2);
                StartEffectHardpoint& last = m_Hardpoints.back();
                last.PosOffset = {x, y, z};
            }
        }
        else if (reader.IsValue("ori_offset"))
        {
            if (m_Hardpoints.empty())
            {
                reader.LogLink("StartEffectAction::Read() ori_offset precedes any hardpoint.  Ignored.");
            }
            else
            {
                // Value 2 builds a rotation about Y; value 0 then rotates rows 1/2, value 1
                // rows 0/1. The Y angle's cosine comes from the unrounded product, its sine from
                // the product rounded to float.
                float const rotRows12 = reader.GetValueFloat(0);
                float const rotRows01 = reader.GetValueFloat(1);
                double const angleY =
                    (double)reader.GetValueFloat(2) * (double)DEG_TO_RAD;
                float const angleYStored = (float)angleY;
                Matrix& m = m_Hardpoints.back().Orientation;
                double const cosY = std::cos(angleY);
                m.e[0][1] = 0.0f;
                m.e[1][1] = 1.0f;
                m.e[1][2] = 0.0f;
                m.e[2][1] = 0.0f;
                m.e[1][0] = 0.0f;
                double const sinY = std::sin((double)angleYStored);
                m.e[0][0] = (float)cosY;
                m.e[0][2] = (float)sinY;
                m.e[2][0] = (float)(-sinY);
                m.e[2][2] = (float)cosY;
                RotateRowPair(m.e[1], m.e[2], rotRows12);
                RotateRowPair(m.e[0], m.e[1], rotRows01);
            }
        }
    }
    return true;
}

// Retail: 0x0052bf40
int CStartEffectAction::Load()
{
    m_EffectArch = FindEffectArch(&m_Effect.ID);
    if (m_EffectArch != nullptr)
        m_EffectArch->AddRef(0);
    return CFuseAction::Load();
}

// Retail: 0x0052bf70
int CStartEffectAction::UnLoad()
{
    // The pointer is not cleared after the release.
    if (m_EffectArch != nullptr)
        m_EffectArch->Release();
    return CFuseAction::UnLoad();
}

// Retail: 0x0052bb00
void CStartEffectAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        long engineIndex = -1;
        Transform local;
        local.rotation =
            Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        local.translation = {0.0f, 0.0f, 0.0f};
        bool found = false;

        // No hardpoints -> the host's root.
        int const count = (int)m_Hardpoints.size();
        if (count == 0)
        {
            engineIndex = GetHost()->GetIndex();
            found = true;
        }
        else
        {
            // A random start, rand() * count / 32768 (signed division rounding toward zero).
            int const start = (std::rand() * count) / 32768;
            int index = start;
            for (;;)
            {
                StartEffectHardpoint const& entry = m_Hardpoints[index];
                if (_stricmp(entry.Hardpoint.Value, g_FuseRootHardpoint) == 0)
                {
                    // "ROOT": the host's own index, the entry's frame as the local transform.
                    engineIndex = GetHost()->GetIndex();
                    local.rotation = entry.Orientation;
                    local.translation = entry.PosOffset;
                    found = true;
                }
                else
                {
                    // The handle FindHardpointOS returns becomes the engine index.
                    HardpointInfo info;
                    if (FindHardpointOS(GetHost()->GetIndex(), entry.Hardpoint.Value, engineIndex,
                                         info))
                    {
                        // The offset turned by the hardpoint's orientation, plus its position.
                        Vector turned;
                        FuseMath()->TransformMatrix(turned,
                                                    info.Orient,
                                                    entry.PosOffset);
                        local.translation.x = turned.x + info.Position.x;
                        local.translation.y = turned.y + info.Position.y;
                        local.translation.z = turned.z + info.Position.z;
                        // Rotation = hardpoint orientation * entry orientation.
                        Matrix rotation;
                        FuseMath()->MulMatrix(rotation,
                                              info.Orient,
                                              entry.Orientation);
                        local.rotation = rotation;
                        found = true;
                    }
                }

                // Back at the start with nothing found goes straight to the tail; otherwise a
                // found entry ends the search.
                ++index;
                if (index == count)
                    index = 0;
                if (index == start)
                {
                    if (!found)
                    {
                        CFuseAction::Trigger(sourceID, subObjID);
                        return;
                    }
                    break;
                }
                if (found)
                    break;
            }
        }

        if (m_Attached && engineIndex != -1)
        {
            // Attached: a non-empty m_Effect is looked up again (not m_EffectArch) and started
            // on the host's effect list with m_Companion; the result is unused.
            if (!m_Effect.IsEmpty())
            {
                CliCreateEffectOneShot(FindEffectArch(&m_Effect.ID), GetHost(),
                                       (int)engineIndex, &local, &m_Companion);
            }
        }
        else if (found)
        {
            Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
                engineIndex);
            Transform world;
            FuseMath()->MulTransform(world, *instanceXform, local);
            // Taken before the id test.
            Vector const velocity = GetHost()->GetVelocity();
            // A world one-shot moving with the host, no companion out.
            if (!m_Effect.IsEmpty())
            {
                CliCreateEffectWorldOneShot(FindEffectArch(&m_Effect.ID), &world, &velocity,
                                            nullptr);
            }
        }
    }

    // The CFuseAction::Trigger tail.
    CFuseAction::Trigger(sourceID, subObjID);
}

// Retail: 0x0052be90
void CStartEffectAction::UnTrigger(unsigned short subObjID)
{
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
    // Only once the list is empty.
    if (!m_TriggeredSubObjs.empty())
        return;
    // The companion comes off the host's effect list; when it was not on it, it is released
    // right here.
    if (!GetHost()->RemoveEffect(&m_Companion))
        m_Companion.Clear();
    m_Triggered = false;
}

// Retail: 0x0052b8c0
void CStartEffectAction::CopyArchProperties(CStartEffectAction const& other)
{
    // The vector copy is skipped for self-assignment; elements are copied bitwise.
    CFuseAction::CopyArchProperties(other);
    m_Effect = other.m_Effect;
    m_Attached = other.m_Attached;
    if (&m_Hardpoints != &other.m_Hardpoints)
        m_Hardpoints = other.m_Hardpoints;
}

// ---------------------------------------------------------------------------
// CClientImpulseAction
// ---------------------------------------------------------------------------

CClientImpulseAction::CClientImpulseAction()
    : m_Force(0.0f)
    , m_Radius(0.0f)
{
    m_Hardpoint.Clear();
    m_PosOffset = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x0052a360
CFuseAction* CClientImpulseAction::Clone() const
{
    CClientImpulseAction* copy = new CClientImpulseAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052bf90
bool CClientImpulseAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("force"))
        {
            m_Force = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("radius"))
        {
            m_Radius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("pos_offset"))
        {
            // Values read in the order 2, 1, 0.
            float const z = reader.GetValueFloat(2);
            float const y = reader.GetValueFloat(1);
            float const x = reader.GetValueFloat(0);
            m_PosOffset = {x, y, z};
        }
    }
    return true;
}

// Retail: 0x0052c0c0
void CClientImpulseAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        // FindHardpointPS here, not FindHardpointOS.
        long hpHandle = -1;
        HardpointInfo info;
        if (FindHardpointPS(GetHost()->GetIndex(), m_Hardpoint.Value, hpHandle, info))
        {
            // Into world space on the host's index (not the handle).
            HardpointToWorld(GetHost()->GetIndex(), info);

            // pos_offset through the TRANSPOSED hardpoint orientation, plus its position.
            Vector turned;
            FuseMath()->TransposeTransform(turned, info.Orient,
                                           m_PosOffset);
            Vector pos;
            pos.x = turned.x + info.Position.x;
            pos.y = turned.y + info.Position.y;
            pos.z = turned.z + info.Position.z;

            // Radius and force must both be strictly above 1e-4 (NaN fails).
            if ((double)m_Radius > IMPULSE_MINIMUM &&
                (double)m_Force > IMPULSE_MINIMUM)
            {
                // The Debris bucket.
                int kind = (int)ClientGameobjKind::DEBRIS;
                CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
                while (go != nullptr)
                {
                    // Null unless its class has CObject::CLASS_OBJECT -- and read without a
                    // null test, as in the original.
                    CObject* obj = go->GetObject();
                    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_OBJECT))
                        obj = nullptr;

                    // The offset from the impulse point in floats; its length summed in double,
                    // rounded to float.
                    float const dz = obj->GetPosition().z - pos.z;
                    float const dy = obj->GetPosition().y - pos.y;
                    float const dx = obj->GetPosition().x - pos.x;
                    Vector impulse;
                    impulse = {dx, dy, dz};
                    float const distance = (float)(
                        std::sqrt((double)dx * (double)dx +
                                  (double)dy * (double)dy +
                                  (double)dz * (double)dz));

                    if (m_Force > 0.0f && distance < m_Radius)
                    {
                        // A distance below 1e-4 pushes straight up by the force.
                        if ((double)distance < IMPULSE_MINIMUM)
                        {
                            impulse = {0.0f, m_Force, 0.0f};
                        }
                        else
                        {
                            // (1 - d / radius) * force / d, kept double.
                            double const scale =
                                (1.0 - (double)distance / (double)m_Radius) *
                                (double)m_Force / (double)distance;
                            impulse.x = (float)((double)dx * scale);
                            impulse.y = (float)((double)dy * scale);
                            impulse.z = (float)((double)dz * scale);
                        }
                        // Only an object with a physics body.
                        if (obj->BodyPtr != nullptr)
                            PhySys::LinearImpulse(obj, impulse, 1.0f);
                    }

                    go = go->GetListNext();
                }
            }
        }
    }

    // The CFuseAction::Trigger tail.
    CFuseAction::Trigger(sourceID, subObjID);
}

// Retail: 0x0052c080
void CClientImpulseAction::CopyArchProperties(CClientImpulseAction const& other)
{
    // m_Hardpoint is NOT copied, so a clone keeps the cleared CacheString of its constructor,
    // as in the original.
    CFuseAction::CopyArchProperties(other);
    m_Force = other.m_Force;
    m_Radius = other.m_Radius;
    m_PosOffset = other.m_PosOffset;
}

// ---------------------------------------------------------------------------
// CClientIgniteFuseAction
// ---------------------------------------------------------------------------

CClientIgniteFuseAction::CClientIgniteFuseAction()
    : m_FuseLoaded(false)
{
    m_FuseID.Clear();
}

// Retail: 0x0052a430
CFuseAction* CClientIgniteFuseAction::Clone() const
{
    CClientIgniteFuseAction* copy = new CClientIgniteFuseAction();
    copy->CopyArchProperties(*this);
    return copy;
}

// Retail: 0x0052c340
bool CClientIgniteFuseAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("fuse"))
            m_FuseID.ID = CreateID(reader.GetValueString());
    }
    return true;
}

// Retail: 0x0052c3b0
int CClientIgniteFuseAction::Load()
{
    // First time only, CFuse::Load on the target fuse in the exe database; always
    // CFuseAction::Load, whose result is returned.
    if (!m_FuseLoaded)
    {
        m_FuseLoaded = true;
        CClientFuse* target = ClientFuseDB::Find(m_FuseID.ID);
        if (target != nullptr)
            target->Load();
    }
    return CFuseAction::Load();
}

// Retail: 0x0052c420
int CClientIgniteFuseAction::UnLoad()
{
    // Mirror of Load.
    if (m_FuseLoaded)
    {
        m_FuseLoaded = false;
        CClientFuse* target = ClientFuseDB::Find(m_FuseID.ID);
        if (target != nullptr)
            target->UnLoad();
    }
    return CFuseAction::UnLoad();
}

// Retail: 0x0052b350
void CClientIgniteFuseAction::CopyArchProperties(CClientIgniteFuseAction const& other)
{
    // The same body as CStartCameraParticlesAction's. m_FuseLoaded is not copied.
    CFuseAction::CopyArchProperties(other);
    m_FuseID = other.m_FuseID;
}

// ---------------------------------------------------------------------------
// ClientFuseDB
// ---------------------------------------------------------------------------

std::map<unsigned, CClientFuse*> ClientFuseDB::s_Fuses;

// Retail: 0x0052a680
std::map<unsigned, CClientFuse*>& ClientFuseDB::Get()
{
    return s_Fuses;
}

CClientFuse* ClientFuseDB::Find(unsigned fuseID)
{
    std::map<unsigned, CClientFuse*>::iterator it = s_Fuses.find(fuseID);
    if (it == s_Fuses.end())
        return nullptr;
    return it->second;
}

// Retail: 0x0052a690
void ClientFuseDB::Clear()
{
    // Virtual-delete every non-null prototype, then erase all nodes.
    for (std::map<unsigned, CClientFuse*>::iterator it = s_Fuses.begin(); it != s_Fuses.end(); ++it)
    {
        if (it->second != nullptr)
            delete it->second;
    }
    s_Fuses.clear();
}

// Retail: 0x0052a7a0
void ClientFuseDB::LoadAll()
{
    // One LoadFile per path in FuseDB::s_FuseINIFiles.
    for (std::list<FixedString<260>>::iterator it = s_FuseINIFiles.begin(); it != s_FuseINIFiles.end(); ++it)
        LoadFile(it->Data);
}

// Retail: 0x0052a7d0
void ClientFuseDB::LoadFile(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
        return;
    reader.ReadHeader(); // result unused
    while (!reader.IsEnd())
    {
        if (reader.IsHeader("fuse"))
        {
            CClientFuse* newFuse = new CClientFuse(IDString{CreateID("")}, -1.0f);
            // A failed Read, or a nickname already in the map, leaks newFuse, as in the
            // original.
            if (newFuse->Read(reader))
                s_Fuses.insert(std::map<unsigned, CClientFuse*>::value_type(newFuse->Name().ID, newFuse));
        }
        else
        {
            reader.ReadHeader();
        }
    }
}
