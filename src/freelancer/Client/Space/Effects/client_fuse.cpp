// The client fuse database and fuse actions: reading the fuse ini files and running the actions
// (explosion, camera particles, effect, impulse, ignite fuse) of a burning fuse.
//
// The classes are declared in client_fuse.h.
//
// Retail: freelancer.exe, Client\Space (ClientFuse and its action classes, 0x00529e10-0x0052c7f1).

#include "Space/Effects/client_fuse.h"

#include "Space/Effects/cli_launcher.h" // CliEffectListRemove (FUN_004fcef0), CliEffectCompanionClear
#include "Space/Effects/client_explosion.h" // Action_Explode::Create (FUN_005361e0)
#include "Space/client_gameobj.h"   // CClientGameobj, ExplosionArchAddRef / Release
#include "Space/client_objdb.h"     // ClientObjDB_GetKindHead (FUN_00540fc0)
#include "common_goods.h"     // FindHardpoint_OS / _PS / HardpointToWorld / HardpointInfo
#include "common_physys.h"    // PhySys::LinearImpulse
#include "Space/Effects/particle_effect.h"  // CliCreateEffectOneShot / CliCreateEffectWorldOneShot(On)
#include "Common/Graphics/vis_effect_arch.h"  // FindEffectArch / EffectArch::AddRef / EffectArch::Release
#include "common_ini.h"
#include "DALib.h"
#include "engine/engbase.h"   // IEngine::GetInstanceTransform (vt+0xa0)
#include "x86math.h"          // CI3DMathEngine

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace
{
    // DAT_00675430 -- this file's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_FuseMath = nullptr;

    CI3DMathEngine* FuseMath()
    {
        if (g_FuseMath == nullptr)
            g_FuseMath = Acquire3DMathEngine();
        return g_FuseMath;
    }

    // .rdata:005c77f4 -- pi/180 as a float (0x3c8efa35).
    float const DEG_TO_RAD = 0.01745329238474369f;

    // .rdata:005dbc98 -- double 0.0001: ClientImpulseAction::Trigger's minimum radius / force
    // and its "on top of the point" distance.
    double const IMPULSE_MINIMUM = 0.0001;

    // DAT_00675420 -- StartEffectAction::Trigger's "ROOT" hardpoint name, StringAlloc'd (not
    // temporary) by the static initializer LAB_0052b4f0.
    char* g_FuseRootHardpoint = StringAlloc("ROOT", false);

    // One pass of the row rotation StartEffectAction::Slot08 runs for "ori_offset". The angle is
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
}

// ---------------------------------------------------------------------------
// ClientFuse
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

CClientFuse::~CClientFuse()
{
    // FUN_0052aab0: Fuse::~Fuse, then operator delete when bit 0 of the flag is set.
}

bool CClientFuse::Read(INIReader& reader)
{
    // FUN_00529e10.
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
            // Keyed by trigger time (FUN_0052aae0 multimap insert).
            m_Actions.insert(std::multimap<float, CFuseAction*>::value_type(
                action->GetTriggerTime(), action));
            if (action->ShouldRandomize())
                m_NeedsRandomize = true;
        }

        if (!reader.ReadHeader())
            return true;
    }
}

void CClientFuse::BindHost(CClientGameobj* newHost)
{
    // FUN_0052a4d0: +0x34 = host, then every action's +0x24 = host (walks the action tree).
    m_Host = newHost;
    for (std::multimap<float, CFuseAction*>::iterator it = m_Actions.begin(); it != m_Actions.end(); ++it)
        static_cast<CClientFuseAction*>(it->second)->m_Host = newHost;
}

// ---------------------------------------------------------------------------
// ClientFuseAction
// ---------------------------------------------------------------------------

CClientFuseAction::CClientFuseAction()
    : m_Host(nullptr)
{
}

CClientFuseAction::~CClientFuseAction()
{
}

void CClientFuseAction::UnTriggerAndSettle(unsigned short subObjID)
{
    // LAB_0052b430.
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
    if (m_TriggeredSubObjs.empty())
        m_Triggered = false;
}

// ---------------------------------------------------------------------------
// StartExplosionAction
// ---------------------------------------------------------------------------

CStartExplosionAction::CStartExplosionAction()
    : m_ExplosionArch(nullptr)
{
    m_Explosion.Clear();
    m_Hardpoint.Clear();
    m_PosOffset = {0.0f, 0.0f, 0.0f};
}

CFuseAction* CStartExplosionAction::Clone() const
{
    // FUN_0052a0f0: new 0x40 object, then its slot 12 copies *this.
    CStartExplosionAction* copy = new CStartExplosionAction();
    copy->CopyArchProperties(*this);
    return copy;
}

bool CStartExplosionAction::Read(INIReader& reader)
{
    // FUN_0052b020.
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("explosion"))
        {
            m_Explosion.m_ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.m_Value = StringAlloc(reader.GetValueString(), false);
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

int CStartExplosionAction::Load()
{
    // FUN_0052b290.
    m_ExplosionArch = Archetype::GetExplosion(m_Explosion);
    if (m_ExplosionArch != nullptr)
        ExplosionArchAddRef(m_ExplosionArch);
    return CFuseAction::Load();
}

int CStartExplosionAction::UnLoad()
{
    // FUN_0052b2c0: the pointer is left as it is after the release.
    if (m_ExplosionArch != nullptr)
        ExplosionArchRelease(m_ExplosionArch);
    return CFuseAction::UnLoad();
}

void CStartExplosionAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    // LAB_0052b150.
    if (!IsTriggered())
    {
        // The explosion is looked up again by name (not +0x3c); only one whose process (+0x14)
        // is 2 starts.
        Archetype::Explosion* const arch = Archetype::GetExplosion(m_Explosion);
        if (arch != nullptr && arch->m_Process == Archetype::Explosion::PROCESS_NONE)
        {
            long hpHandle = 0;
            HardpointInfo info;
            if (FindHardpointOS((long)m_Host->GetIndex(), m_Hardpoint.m_Value, hpHandle,
                                 info))
            {
                // Into world space on the handle it came back with.
                HardpointToWorld(hpHandle, info);

                // pos_offset turned by the hardpoint's orientation, added to its position.
                Vector turned;
                FuseMath()->TransformMatrix(turned, info.orient,
                                            m_PosOffset);
                Vector pos;
                pos.x = turned.x + info.position.x;
                pos.y = turned.y + info.position.y;
                pos.z = turned.z + info.position.z;

                CAction_Explode* const explode = CAction_Explode::Create(arch, m_Host, &pos);
                if (explode != nullptr)
                    m_Host->m_Actions.Add(explode);
            }
        }
    }

    // FuseAction::Trigger's body, inlined in retail.
    CFuseAction::Trigger(sourceID, subObjID);
}

void CStartExplosionAction::UnTrigger(unsigned short subObjID)
{
    UnTriggerAndSettle(subObjID);
}

void CStartExplosionAction::CopyArchProperties(CStartExplosionAction const& other)
{
    // FUN_0052b110. +0x3c (the loaded arch) is not copied.
    CFuseAction::CopyArchProperties(other);
    m_Explosion = other.m_Explosion;
    m_Hardpoint = other.m_Hardpoint;
    m_PosOffset = other.m_PosOffset;
}

// ---------------------------------------------------------------------------
// StartCameraParticlesAction
// ---------------------------------------------------------------------------

CStartCameraParticlesAction::CStartCameraParticlesAction()
    : m_EffectArch(nullptr)
{
    m_Effect.Clear();
}

CFuseAction* CStartCameraParticlesAction::Clone() const
{
    // FUN_0052a1b0.
    CStartCameraParticlesAction* copy = new CStartCameraParticlesAction();
    copy->CopyArchProperties(*this);
    return copy;
}

bool CStartCameraParticlesAction::Read(INIReader& reader)
{
    // FUN_0052b2e0.
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("effect"))
            m_Effect.m_ID = CreateID(reader.GetValueString());
    }
    return true;
}

int CStartCameraParticlesAction::Load()
{
    // FUN_0052b4a0.
    m_EffectArch = FindEffectArch(&m_Effect.m_ID);
    if (m_EffectArch != nullptr)
        m_EffectArch->AddRef(0);
    return CFuseAction::Load();
}

int CStartCameraParticlesAction::UnLoad()
{
    // FUN_0052b4d0: the pointer is not cleared after the release.
    if (m_EffectArch != nullptr)
        m_EffectArch->Release();
    return CFuseAction::UnLoad();
}

void CStartCameraParticlesAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    // LAB_0052b370.
    if (!IsTriggered())
    {
        // get_orientation is folded with get_transform (the object's whole Transform); it is
        // called before the id is tested.
        float const pos3[3] = {0.0f, 0.0f, 0.0f};
        Matrix const& hostOrient = m_Host->GetOrientation();

        // A non-empty +0x28 is looked up again (not +0x2c) and started on DAT_00674c5c with no
        // companion out.
        if (!m_Effect.IsEmpty())
        {
            CLI_EFFECT_FACTORY_CAMERA_PARTICLES.CreateEffectWorldOneShotOn(FindEffectArch(&m_Effect.m_ID),
                                                                         reinterpret_cast<Transform const*>(&hostOrient), pos3,
                                                                         nullptr);
        }
    }

    // FuseAction::Trigger's body, inlined in retail.
    CFuseAction::Trigger(sourceID, subObjID);
}

void CStartCameraParticlesAction::UnTrigger(unsigned short subObjID)
{
    UnTriggerAndSettle(subObjID);
}

void CStartCameraParticlesAction::CopyArchProperties(CStartCameraParticlesAction const& other)
{
    // FUN_0052b350.
    CFuseAction::CopyArchProperties(other);
    m_Effect = other.m_Effect;
}

// ---------------------------------------------------------------------------
// StartEffectAction
// ---------------------------------------------------------------------------

CStartEffectAction::CStartEffectAction()
    : m_Attached(false)
    , m_EffectArch(nullptr)
{
    // The companion via FUN_005154a0(0,0,0,0).
    m_Effect.Clear();
    m_Companion.effectArch = nullptr;
    m_Companion.sound = nullptr;
    m_Companion.effect = nullptr;
    m_Companion.light = nullptr;
}

CStartEffectAction::~CStartEffectAction()
{
    // FUN_0052b510. Retail runs the FUN_00502d90 release twice -- the class body's, then the
    // companion member's destructor, which finds everything null. Then the hardpoint vector and
    // ~FuseAction.
    CliEffectCompanionClear(&m_Companion);
    CliEffectCompanionClear(&m_Companion);
}

CFuseAction* CStartEffectAction::Clone() const
{
    // FUN_0052a280.
    CStartEffectAction* copy = new CStartEffectAction();
    copy->CopyArchProperties(*this);
    return copy;
}

bool CStartEffectAction::Read(INIReader& reader)
{
    // FUN_0052b5f0.
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("effect"))
        {
            m_Effect.m_ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("attached"))
        {
            m_Attached = reader.GetValueBool(0);
        }
        else if (reader.IsValue("hardpoint"))
        {
            // {name, identity matrix, zero offset}, appended (FUN_0052c4d0).
            StartEffectHardpoint entry;
            entry.hardpoint.Clear();
            entry.orientation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            entry.posOffset = {0.0f, 0.0f, 0.0f};
            entry.hardpoint.m_Value = StringAlloc(reader.GetValueString(), false);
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
                last.posOffset = {x, y, z};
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
                Matrix& m = m_Hardpoints.back().orientation;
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

int CStartEffectAction::Load()
{
    // FUN_0052bf40.
    m_EffectArch = FindEffectArch(&m_Effect.m_ID);
    if (m_EffectArch != nullptr)
        m_EffectArch->AddRef(0);
    return CFuseAction::Load();
}

int CStartEffectAction::UnLoad()
{
    // FUN_0052bf70: the pointer is not cleared after the release.
    if (m_EffectArch != nullptr)
        m_EffectArch->Release();
    return CFuseAction::UnLoad();
}

void CStartEffectAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    // LAB_0052bb00.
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
            engineIndex = m_Host->GetIndex();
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
                if (_stricmp(entry.hardpoint.m_Value, g_FuseRootHardpoint) == 0) // DACOM stricmp
                {
                    // "ROOT": the host's own index, the entry's frame as the local transform.
                    engineIndex = m_Host->GetIndex();
                    local.rotation = entry.orientation;
                    local.translation = entry.posOffset;
                    found = true;
                }
                else
                {
                    // The handle FindHardpoint_OS returns becomes the engine index.
                    HardpointInfo info;
                    if (FindHardpointOS(m_Host->GetIndex(), entry.hardpoint.m_Value, engineIndex,
                                         info))
                    {
                        // The offset turned by the hardpoint's orientation, plus its position.
                        Vector turned;
                        FuseMath()->TransformMatrix(turned,
                                                    info.orient,
                                                    entry.posOffset);
                        local.translation.x = turned.x + info.position.x;
                        local.translation.y = turned.y + info.position.y;
                        local.translation.z = turned.z + info.position.z;
                        // Rotation = hardpoint orientation * entry orientation.
                        Matrix rotation;
                        FuseMath()->MulMatrix(rotation,
                                              info.orient,
                                              entry.orientation);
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
            // Attached: a non-empty +0x28 is looked up again (not +0x40) and started on the
            // host's effect list with the companion at +0x44; the result is unused.
            if (!m_Effect.IsEmpty())
            {
                CliCreateEffectOneShot(FindEffectArch(&m_Effect.m_ID), m_Host,
                                       (int)engineIndex, &local, &m_Companion);
            }
        }
        else if (found)
        {
            const float* const instanceRaw = (const float*)DALib::g_Engine->GetInstanceTransform(
                engineIndex);
            Transform world;
            FuseMath()->MulTransform(world, *reinterpret_cast<Transform const*>(instanceRaw),
                                     local);
            // Taken before the id test.
            Vector const velocity = m_Host->GetVelocity();
            // A world one-shot moving with the host, no companion out.
            if (!m_Effect.IsEmpty())
            {
                CliCreateEffectWorldOneShot(FindEffectArch(&m_Effect.m_ID), &world, &velocity.x,
                                            nullptr);
            }
        }
    }

    // FuseAction::Trigger's body, inlined in retail.
    CFuseAction::Trigger(sourceID, subObjID);
}

void CStartEffectAction::UnTrigger(unsigned short subObjID)
{
    // FUN_0052be90.
    std::vector<unsigned short>::iterator it =
        std::find(m_TriggeredSubObjs.begin(), m_TriggeredSubObjs.end(), subObjID);
    if (it != m_TriggeredSubObjs.end())
        m_TriggeredSubObjs.erase(it);
    // Only once the list is empty.
    if (!m_TriggeredSubObjs.empty())
        return;
    // The companion comes off the host's effect list; when it was not on it, it is released
    // right here (the FUN_00502d90 sequence inlined).
    if (!CliEffectListRemove(&m_Host->m_EffectList, &m_Companion))
        CliEffectCompanionClear(&m_Companion);
    m_Triggered = false;
}

void CStartEffectAction::CopyArchProperties(CStartEffectAction const& other)
{
    // FUN_0052b8c0. The vector copy is skipped for self-assignment; elements are copied bitwise
    // (FUN_0052c7d0).
    CFuseAction::CopyArchProperties(other);
    m_Effect = other.m_Effect;
    m_Attached = other.m_Attached;
    if (&m_Hardpoints != &other.m_Hardpoints)
        m_Hardpoints = other.m_Hardpoints;
}

// ---------------------------------------------------------------------------
// ClientImpulseAction
// ---------------------------------------------------------------------------

CClientImpulseAction::CClientImpulseAction()
    : m_Force(0.0f)
    , m_Radius(0.0f)
{
    m_Hardpoint.Clear();
    m_PosOffset = {0.0f, 0.0f, 0.0f};
}

CFuseAction* CClientImpulseAction::Clone() const
{
    // FUN_0052a360.
    CClientImpulseAction* copy = new CClientImpulseAction();
    copy->CopyArchProperties(*this);
    return copy;
}

bool CClientImpulseAction::Read(INIReader& reader)
{
    // FUN_0052bf90.
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.m_Value = StringAlloc(reader.GetValueString(), false);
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

void CClientImpulseAction::Trigger(unsigned sourceID, unsigned short subObjID)
{
    // LAB_0052c0c0.
    if (!IsTriggered())
    {
        // FindHardpoint_PS here, not _OS.
        long hpHandle = -1;
        HardpointInfo info;
        if (FindHardpointPS(m_Host->GetIndex(), m_Hardpoint.m_Value, hpHandle, info))
        {
            // Into world space on the host's index (not the handle).
            HardpointToWorld(m_Host->GetIndex(), info);

            // pos_offset through the TRANSPOSED hardpoint orientation, plus its position.
            Vector turned;
            FuseMath()->TransposeTransform(turned, info.orient,
                                           m_PosOffset);
            Vector pos;
            pos.x = turned.x + info.position.x;
            pos.y = turned.y + info.position.y;
            pos.z = turned.z + info.position.z;

            // Radius and force must both be strictly above 1e-4 (NaN fails).
            if ((double)m_Radius > IMPULSE_MINIMUM &&
                (double)m_Force > IMPULSE_MINIMUM)
            {
                // The ObjDB kind-10 bucket.
                int kind = (int)ClientGameobjKind::DEBRIS;
                CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
                while (go != nullptr)
                {
                    // Null unless its class has bit 0 set -- and read without a null test
                    // (retail).
                    CObject* obj = go->m_Object;
                    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_OBJECT))
                        obj = nullptr;

                    // The offset from the impulse point in floats; its length summed in double,
                    // rounded to float.
                    float const dz = obj->m_WorldPosition.z - pos.z;
                    float const dy = obj->m_WorldPosition.y - pos.y;
                    float const dx = obj->m_WorldPosition.x - pos.x;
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
                        // Only an object with a physics body (+0x54).
                        if (obj->m_BodyPtr != nullptr)
                            PhySys::LinearImpulse(obj, impulse, 1.0f);
                    }

                    go = go->m_ListNext;
                }
            }
        }
    }

    // FuseAction::Trigger's body, inlined in retail.
    CFuseAction::Trigger(sourceID, subObjID);
}

void CClientImpulseAction::CopyArchProperties(CClientImpulseAction const& other)
{
    // FUN_0052c080. The hardpoint at +0x28 is NOT copied, so a clone keeps the cleared
    // CacheString of its constructor (retail).
    CFuseAction::CopyArchProperties(other);
    m_Force = other.m_Force;
    m_Radius = other.m_Radius;
    m_PosOffset = other.m_PosOffset;
}

// ---------------------------------------------------------------------------
// ClientIgniteFuseAction
// ---------------------------------------------------------------------------

CClientIgniteFuseAction::CClientIgniteFuseAction()
    : m_FuseLoaded(false)
{
    m_FuseID.Clear();
}

CFuseAction* CClientIgniteFuseAction::Clone() const
{
    // FUN_0052a430.
    CClientIgniteFuseAction* copy = new CClientIgniteFuseAction();
    copy->CopyArchProperties(*this);
    return copy;
}

bool CClientIgniteFuseAction::Read(INIReader& reader)
{
    // FUN_0052c340.
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("fuse"))
            m_FuseID.m_ID = CreateID(reader.GetValueString());
    }
    return true;
}

int CClientIgniteFuseAction::Load()
{
    // LAB_0052c3b0: first time only, Fuse::Load on the target fuse in the exe database; always
    // FuseAction::Load, whose result is returned.
    if (!m_FuseLoaded)
    {
        m_FuseLoaded = true;
        CClientFuse* target = ClientFuseDB::Find(m_FuseID.m_ID);
        if (target != nullptr)
            target->Load();
    }
    return CFuseAction::Load();
}

int CClientIgniteFuseAction::UnLoad()
{
    // LAB_0052c420: mirror of Load.
    if (m_FuseLoaded)
    {
        m_FuseLoaded = false;
        CClientFuse* target = ClientFuseDB::Find(m_FuseID.m_ID);
        if (target != nullptr)
            target->UnLoad();
    }
    return CFuseAction::UnLoad();
}

void CClientIgniteFuseAction::CopyArchProperties(CClientIgniteFuseAction const& other)
{
    // FUN_0052b350 (the same body as StartCameraParticlesAction's). m_FuseLoaded is not copied.
    CFuseAction::CopyArchProperties(other);
    m_FuseID = other.m_FuseID;
}

// ---------------------------------------------------------------------------
// ClientFuseDB
// ---------------------------------------------------------------------------

// DAT_00675400. Its dynamic initializer (LAB_0052a510 -> FUN_0052a610 tree ctor, atexit
// LAB_0052a530 tree dtor) is the std::map's own construction/destruction.
std::map<unsigned, CClientFuse*> ClientFuseDB::s_Fuses;

std::map<unsigned, CClientFuse*>& ClientFuseDB::Get()
{
    // FUN_0052a680.
    return s_Fuses;
}

CClientFuse* ClientFuseDB::Find(unsigned fuseID)
{
    std::map<unsigned, CClientFuse*>::iterator it = s_Fuses.find(fuseID);
    if (it == s_Fuses.end())
        return nullptr;
    return it->second;
}

void ClientFuseDB::Clear()
{
    // FUN_0052a690: virtual-delete every non-null prototype, then erase all nodes.
    for (std::map<unsigned, CClientFuse*>::iterator it = s_Fuses.begin(); it != s_Fuses.end(); ++it)
    {
        if (it->second != nullptr)
            delete it->second;
    }
    s_Fuses.clear();
}

void ClientFuseDB::LoadAll()
{
    // FUN_0052a7a0: one FUN_0052a7d0 per path in FuseDB::m_FuseINIFiles (node+0xc = the
    // TString's characters).
    for (std::list<FixedString<260>>::iterator it = s_FuseINIFiles.begin(); it != s_FuseINIFiles.end(); ++it)
        LoadFile(it->data);
}

void ClientFuseDB::LoadFile(char const* path)
{
    // FUN_0052a7d0.
    INIReader reader;
    if (!reader.Open(path, false))
        return;
    reader.ReadHeader(); // result unused
    while (!reader.IsEnd())
    {
        if (reader.IsHeader("fuse"))
        {
            CClientFuse* newFuse = new CClientFuse(IDString{CreateID("")}, -1.0f);
            // A failed Read, or a nickname already in the map, leaks NewFuse (retail).
            if (newFuse->Read(reader))
                s_Fuses.insert(std::map<unsigned, CClientFuse*>::value_type(newFuse->Name().m_ID, newFuse));
        }
        else
        {
            reader.ReadHeader();
        }
    }
}
