// Attachment objects that tie an attached equipment instance to its owner's hierarchy:
// CAttachmentObj, CNonPhysAttachment and CPhysAttachment.
//
// Connect / Disconnect link or release the equipment's engine instance (optionally leaving debris
// behind), and EnableCollisions switches its collisions. Declared in Equip.h; engine
// instances are IEngine void* handles that the attachments keep as long ids, as in the
// original.
//
// Retail: Common.dll.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/Object.h"
#include "Common/EqObj.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/PhySys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <stdlib.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Helpers local to this file.
namespace
{
    // Appends one entry to the owner's PartMap.
    void AppendPartMapEntry(CObject* owner, unsigned partID, long instanceID, bool shieldPart)
    {
        PartMapEntry entry;
        entry.PartID = partID;
        entry.EngineInstanceID = instanceID;
        entry.ShieldPart = shieldPart ? 1 : 0;
        owner->PartMap.push_back(entry);
    }

    // For EnableCollisions(false): the first entry for instanceID is erased and its shield
    // byte handed back; false when there is none. No null check on owner.
    bool RemovePartMapEntryByInstance(CObject* owner, long instanceID, unsigned char& outFlag)
    {
        for (std::vector<PartMapEntry>::iterator it = owner->PartMap.begin(); it != owner->PartMap.end(); ++it)
        {
            if (it->EngineInstanceID == instanceID)
            {
                outFlag = it->ShieldPart;
                owner->PartMap.erase(it);
                return true;
            }
        }
        return false;
    }


    // As in the original, the range is wrapped against 360 (degrees) in steps of 2pi. Kept
    // unrounded (x87), so double here.
    double WrapLimitRange(double range)
    {
        while (range < 0.0)
            range += 6.2831854820251465;
        while (range >= 360.0)
            range -= 6.2831854820251465;
        return range;
    }

    // Connects childInst's childHP to
    // parentInst's parentHP. When both hardpoints are revolute (JOINT_TYPE_REV) it builds a revolute
    // joint (narrower of the two limit ranges, orientation = parent * child, axis = child axis in
    // that frame) through IEngine::CreateJoint; otherwise IHardpoint::ConnectHardpoints. Returns
    // the child's IEngine::GetInstanceRelative block, or null when either archetype or
    // hardpoint lookup fails. Both archetype handles are released, also when they are -1.
    // Retail: 0x062940c0
    EngineJointBlock* ConnectAttachedHardpoints(long parentInst, char const* parentHP, long childInst,
                                                 char const* childHP)
    {
        EngineJointBlock* result = nullptr;
        ArchetypeIndex parentHandle = DALib::g_Engine->GetInstanceArchetype(parentInst);
        if (parentHandle != INVALID_ARCHETYPE_INDEX)
        {
            NameKey parentKey;
            parentKey.Name = parentHP;
            parentKey.CRC = DACOM_CRC::GetCRC32(parentHP);
            HardpointInfo parentData;
            // Only the low byte of the result is tested.
            if ((unsigned char)DALib::g_Hardpoint->GetHardpoint(parentHandle, &parentKey, &parentData) != 0)
            {
                ArchetypeIndex childHandle = DALib::g_Engine->GetInstanceArchetype(childInst);
                if (childHandle != INVALID_ARCHETYPE_INDEX)
                {
                    NameKey childKey;
                    childKey.Name = childHP;
                    childKey.CRC = DACOM_CRC::GetCRC32(childHP);
                    HardpointInfo childData;
                    if ((unsigned char)DALib::g_Hardpoint->GetHardpoint(childHandle, &childKey, &childData) != 0)
                    {
                        if (childData.Type == JOINT_TYPE_REV && parentData.Type == JOINT_TYPE_REV)
                        {
                            EngineJointBlock joint;
                            joint.Type = JOINT_TYPE_REV;
                            joint.Min2 = 0;  // the original leaves them unset (see EngineJointBlock)
                            joint.Max2 = 0;
                            joint.ParentPos = parentData.Position;
                            joint.ChildPos = childData.Position;
                            CI3DMathEngine* math = Acquire3DMathEngine();
                            Matrix combined;
                            math->MulMatrix(combined, parentData.Orient, childData.Orient);
                            joint.Orient = combined;
                            Vector axis;
                            math->TransformMatrix(axis, joint.Orient, childData.Axis);
                            joint.Axis = axis;

                            // A range >= 2pi opens the limits to [-pi, pi]; a NaN range takes
                            // the wrap path.
                            double parentRange = (double)parentData.Maximum - parentData.Minimum;
                            if (parentRange >= 6.2831855f)
                            {
                                parentData.Minimum = -3.1415927f;
                                parentData.Maximum = 3.1415927f;
                            }
                            else
                            {
                                parentRange = WrapLimitRange(parentRange);
                            }
                            double childRange = (double)childData.Maximum - childData.Minimum;
                            if (childRange >= 6.2831855f)
                            {
                                childData.Minimum = -3.1415927f;
                                childData.Maximum = 3.1415927f;
                            }
                            else
                            {
                                childRange = WrapLimitRange(childRange);
                            }
                            // The narrower range's limits (the child's on a tie or NaN).
                            if (parentRange < childRange)
                            {
                                joint.Minimum = parentData.Minimum;
                                joint.Maximum = parentData.Maximum;
                            }
                            else
                            {
                                joint.Minimum = childData.Minimum;
                                joint.Maximum = childData.Maximum;
                            }
                            DALib::g_Engine->CreateJoint(parentInst, childInst,
                                                       reinterpret_cast<unsigned long const*>(&joint));
                        }
                        else
                        {
                            NameKey childConnectKey;
                            childConnectKey.Name = childHP;
                            childConnectKey.CRC = DACOM_CRC::GetCRC32(childHP);
                            NameKey parentConnectKey;
                            parentConnectKey.Name = parentHP;
                            parentConnectKey.CRC = DACOM_CRC::GetCRC32(parentHP);
                            DALib::g_Hardpoint->ConnectHardpoints(parentInst, &parentConnectKey,
                                                                childInst, &childConnectKey);
                        }
                        result = DALib::g_Engine->GetInstanceRelative(childInst);
                    }
                }
                DALib::g_Engine->ReleaseHandle(childHandle);
            }
        }
        DALib::g_Engine->ReleaseHandle(parentHandle);
        return result;
    }
} // namespace

// Retail: 0x06292bf0
CAttachmentObj::~CAttachmentObj()
{
}

// GetRootIndex / GetPhysicsOwner / EnableCollisions / Connect / Disconnect are pure virtual and
// have no CAttachmentObj body.

// Retail: 0x062937a0
CNonPhysAttachment::CNonPhysAttachment()
{
    // The original leaves m_CachedShieldFlag unset; here it starts at zero.
    m_EngineInstanceID = -1;
    m_HPCRC = 0;
    m_Collisions = 0;
    m_CachedShieldFlag = 0;
}

// Retail: 0x06292c00
CNonPhysAttachment::CNonPhysAttachment(const CNonPhysAttachment& other)
{
    m_EngineInstanceID = other.m_EngineInstanceID;
    m_HPCRC = other.m_HPCRC;
    m_Collisions = other.m_Collisions;
    m_CachedShieldFlag = other.m_CachedShieldFlag;
}

// Retail: 0x06292c30
CNonPhysAttachment& CNonPhysAttachment::operator=(const CNonPhysAttachment& other)
{
    // No self test.
    m_EngineInstanceID = other.m_EngineInstanceID;
    m_HPCRC = other.m_HPCRC;
    m_Collisions = other.m_Collisions;
    m_CachedShieldFlag = other.m_CachedShieldFlag;
    return *this;
}

// Retail: 0x06292bf0
CNonPhysAttachment::~CNonPhysAttachment()
{
    // The engine instance is not destroyed: on a
    // FATE_STAY disconnect it stays a child of the owner's instance (with its PartMap entry) and
    // goes away with the owner's instance tree.
}

long CNonPhysAttachment::GetRootIndex() const
{
    return m_EngineInstanceID;
}

// Retail: 0x062937c0
CObject* CNonPhysAttachment::GetPhysicsOwner() const
{
    // Only -1 means "no instance".
    if (m_EngineInstanceID == -1)
        return nullptr;
    return static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(m_EngineInstanceID));
}

// Retail: 0x062937e0
void CNonPhysAttachment::EnableCollisions(bool enable)
{
    // Nothing unless the state changes and there is an instance.
    if ((unsigned char)enable == m_Collisions)
        return;
    if (m_EngineInstanceID == -1)
        return;

    CObject* owner = GetPhysicsOwner();
    if (enable)
    {
        // The entry comes back with the cached shield byte.
        AppendPartMapEntry(owner, m_HPCRC, m_EngineInstanceID, m_CachedShieldFlag != 0);
    }
    else
    {
        // With no entry the cache keeps its value.
        unsigned char removedFlag = 0;
        if (RemovePartMapEntryByInstance(owner, m_EngineInstanceID, removedFlag))
            m_CachedShieldFlag = removedFlag;
    }
    m_Collisions = enable ? 1 : 0;
}

// Retail: 0x062938c0
bool CNonPhysAttachment::Connect(CAttachedEquip* equip)
{
    Archetype::CAttachedEquipmentArchetype* arch = static_cast<Archetype::CAttachedEquipmentArchetype*>(equip->GetArch());
    m_EngineInstanceID = arch->CreateInstance(nullptr);
    DALib::g_Engine->UpdateInstance(m_EngineInstanceID, 0, nullptr);
    if (m_EngineInstanceID == -1)
        return false;

    char const* childHP = arch->HPChild.Value;
    if (ConnectAttachedHardpoints(equip->GetParentConnector(false),
                                  equip->GetParentHPName().Value,
                                  m_EngineInstanceID, childHP) == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: CAttachedEquip: Failed to connect %s on %s to %s (Ignorable)",
              g_CAttachedEquipSource, 0x1d0, arch->HPChild.Value, arch->DAArchetype.Value,
              equip->GetParentHPName().Value);
        return false;
    }

    m_HPCRC = DACOM_CRC::GetCRC32(equip->GetParentHPName().Value);
    void* parentUser = DALib::g_Engine->GetInstanceUserData(equip->GetParentConnector(false));
    DALib::g_Engine->SetInstanceUserData(m_EngineInstanceID, parentUser);

    AppendPartMapEntry(static_cast<CObject*>(parentUser), m_HPCRC, m_EngineInstanceID, false);

    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(m_EngineInstanceID, 0, -1);
    while (child != INVALID_INSTANCE_INDEX)
    {
        DALib::g_Engine->SetInstanceUserData(child, parentUser);
        child = DALib::g_Engine->GetRelatedInstance(m_EngineInstanceID, 0, child);
    }
    m_Collisions = 1;
    return true;
}

// Retail: 0x06293a60
CObject* CNonPhysAttachment::Disconnect(CAttachedEquip* equip, bool makeDebris)
{
    CObject* debris = nullptr;
    if (makeDebris)
    {
        InstanceIndex inst = m_EngineInstanceID;
        CObject* parentObj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(inst));
        if (parentObj != nullptr)
        {
            // Erase the first PartMap entry whose PartID (hardpoint CRC) is m_HPCRC.
            for (std::vector<PartMapEntry>::iterator it = parentObj->PartMap.begin();
                 it != parentObj->PartMap.end(); ++it)
            {
                if (it->PartID == m_HPCRC)
                {
                    parentObj->PartMap.erase(it);
                    break;
                }
            }
        }

        InstanceIndex parentInst = DALib::g_Engine->GetInstanceParent(inst);
        DALib::g_Engine->DestroyJoint(parentInst, inst);
        debris = CObject::Alloc(CObject::CLASS_EQUIPMENT_OBJ);
        debris->Open(equip->GetArch());
        IEngineInstance* const debrisInstance = debris;
        DALib::g_Engine->SetInstanceTransform(inst, debrisInstance);

        // The defaults with ZERO linear and angular damping, radix 0x18 for the name.
        PhySys::CreateParms parms;
        parms.Mass = equip->EquipArch()->Mass;
        parms.LinearDamping = 0.0f;
        parms.AngularDamping.x = 0.0f;
        parms.AngularDamping.y = 0.0f;
        parms.AngularDamping.z = 0.0f;
        parms.SystemID = parentObj->PhysicsSystemID;
        _itoa((int)equip->GetOwner()->GetID(), parms.Name, 0x18);
        if (equip->EquipArch()->HasRotationInertia)
        {
            parms.HasInertia = 1;
            parms.Inertia.x = equip->EquipArch()->RotationInertiaX;
            parms.Inertia.y = equip->EquipArch()->RotationInertiaY;
            parms.Inertia.z = equip->EquipArch()->RotationInertiaZ;
        }
        PhySys::BuildIVPReal(debris, parms);

        if (debris->BodyPtr != nullptr)
        {
            Vector parentVel = PhySys::GetVelocity(parentObj);
            PhySys::AddToVelocity(debris, parentVel);
        }
        else
        {
            Archetype::CEquipmentArchetype* arch = equip->GetArch();
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: CAttachedEquip: Failed to create physics for [%s]: %s (Ignorable)",
                  g_CAttachedEquipSource, 0x224, arch->Nickname.GetString(), arch->DAArchetype.Value);
            debris->Release();
            debris = nullptr;
        }
    }
    else
    {
        DetachInstanceInPlace(GetRootIndex());
    }

    m_EngineInstanceID = -1;
    m_HPCRC = 0;
    m_Collisions = 0;
    return debris;
}

CPhysAttachment::CPhysAttachment()
{
    m_EquipObject = nullptr;
}

// Retail: 0x06292cc0
CPhysAttachment::CPhysAttachment(const CPhysAttachment& other)
{
    // A shallow pointer copy, no AddRef.
    m_EquipObject = other.m_EquipObject;
}

// Retail: 0x06293d00
CPhysAttachment::~CPhysAttachment()
{
    if (m_EquipObject != nullptr)
    {
        m_EquipObject->Release();
        m_EquipObject = nullptr;
    }
}

// Retail: 0x06293d50
long CPhysAttachment::GetRootIndex() const
{
    if (m_EquipObject == nullptr)
        return -1;
    return m_EquipObject->GetIndex();
}

CObject* CPhysAttachment::GetPhysicsOwner() const
{
    return m_EquipObject;
}

// Retail: 0x06293d60
void CPhysAttachment::EnableCollisions(bool enable)
{
    // Only on a change of the physics collision state.
    if (m_EquipObject == nullptr)
        return;
    if (PhySys::GetCollisionState(m_EquipObject) != enable)
        PhySys::SetCollisionState(m_EquipObject, enable);
}

// Retail: 0x06293d90
bool CPhysAttachment::Connect(CAttachedEquip* equip)
{
    CEqObj* parentObj = equip->GetOwner();
    Archetype::CAttachedEquipmentArchetype* arch = static_cast<Archetype::CAttachedEquipmentArchetype*>(equip->GetArch());

    // CreateInstance writes the instance through IEngineInstance; the returned id is not stored.
    m_EquipObject = CObject::Alloc(CObject::CLASS_EQUIPMENT_OBJ);
    m_EquipObject->Open(arch);
    arch->CreateInstance(m_EquipObject);
    DALib::g_Engine->UpdateInstance(m_EquipObject->GetIndex(), 0, nullptr);

    if (m_EquipObject == nullptr)
    {
        // Unreachable (m_EquipObject was dereferenced above). As in the original, Release is
        // then called on the null pointer.
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: CAttachedEquip: Object (%s) failed to create attachment instance (Ignorable)\n",
              g_CAttachedEquipSource, 0x2ab, parentObj->GetArchetype()->Nickname.GetString());
        m_EquipObject->Release();
        m_EquipObject = nullptr;
        return false;
    }

    // Evaluated in the original's order.
    char const* childHP = arch->HPChild.Value;
    long const inst = m_EquipObject->GetIndex();
    char const* parentHP = equip->GetParentHPName().Value;
    long const parentInst = equip->GetParentConnector(false);
    if (ConnectAttachedHardpoints(parentInst, parentHP, inst, childHP) == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: CAttachedEquip: Failed to connect %s on %s to %s (Ignorable)",
              g_CAttachedEquipSource, 0x2a5, arch->HPChild.Value, arch->DAArchetype.Value,
              equip->GetParentHPName().Value);
        m_EquipObject->Release();
        m_EquipObject = nullptr;
        return false;
    }

    // Collisions start off (enabled after Attach below).
    PhySys::CreateParms parms;
    parms.SystemID = parentObj->PhysicsSystemID;
    parms.EnableCollisions = 0;
    _itoa((int)parentObj->GetID(), parms.Name, 0x18);
    PhySys::BuildIVPReal(m_EquipObject, parms);

    if (m_EquipObject->BodyPtr != nullptr)
    {
        PhySys::Attach(parentObj, m_EquipObject);
        m_EquipObject->EnableCollisionsR(true);
        m_EquipObject->AddRef();
        return true;
    }

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: CAttachedEquip: Failed to create physics for [%s]: %s (Ignorable)",
          g_CAttachedEquipSource, 0x29d, arch->Nickname.GetString(), arch->DAArchetype.Value);
    m_EquipObject->Release();
    m_EquipObject = nullptr;
    return false;
}

// Retail: 0x06293fd0
CObject* CPhysAttachment::Disconnect(CAttachedEquip* equip, bool makeDebris)
{
    CObject* debris = nullptr;
    if (makeDebris)
    {
        Archetype::CEquipmentArchetype* arch = equip->GetArch();
        PhySys::DetachParms parms;
        parms.Mass = arch->Mass;
        if (arch->HasRotationInertia)
        {
            parms.HasInertia = 1;
            parms.Inertia.x = arch->RotationInertiaX;
            parms.Inertia.y = arch->RotationInertiaY;
            parms.Inertia.z = arch->RotationInertiaZ;
        }
        debris = DetachInstance(GetRootIndex(), parms);
    }
    else
    {
        DetachInstanceInPlace(GetRootIndex());
    }

    m_EquipObject->Release();
    m_EquipObject = nullptr;
    return debris;
}
