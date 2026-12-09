// The equipment-visual set: attach, detach and populate the engine instances for the equipment
// on a ship's hardpoints, and run its flash lights.
//
// The class is declared in EquipVisualSet.h.
//
// Retail: freelancer.exe, 0x00457d60..0x004582c0 (class name unknown).

#include "EquipVisualSet.h"

#include "Common/MiscUtil.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Common/Archetype.h"
#include "Common/GoodList.h"
#include "Common/Hardpoint.h"

#include <stdint.h>
#include <string.h>

EquipVisualSet::EquipVisualSet()
    : m_Summary(nullptr), m_Count(0), m_Instances(nullptr), m_ArchIDs(nullptr)
{
    // FUN_00457d60: the vector (+0x10..+0x1c) and FUN_00558180 on +0x20 first, then the four
    // head dwords -- the member order of the initializer list above is only notation.
}

EquipVisualSet::~EquipVisualSet()
{
    // FUN_00457dc0: FUN_00457e30, then FUN_005581b0 on +0x20 and operator delete on the vector
    // buffer -- the member destructors in reverse declaration order.
    Clear();
}

// Retail: 0x00457e20
void EquipVisualSet::ResetFields()
{
    m_Summary = nullptr;
    m_Count = 0;
    m_Instances = nullptr;
    m_ArchIDs = nullptr;
}

// Retail: 0x00457e30
void EquipVisualSet::Clear()
{
    for (size_t index = 0; index < m_MaterialEntries.size(); ++index)
        Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntries[index]);
    m_MaterialEntries.clear();

    for (int index = 0; index < m_Count; ++index)
    {
        if (m_Instances[index] != -1)
        {
            DALib::g_Engine->DestroyInstance(m_Instances[index]);
            m_Instances[index] = -1;
        }
        m_ArchIDs[index] = 0;
    }

    m_FlashLights.Clear();

    operator delete(m_Instances);
    operator delete(m_ArchIDs);
    if (m_Summary != nullptr)
        delete m_Summary;

    m_Summary = nullptr;
    m_Count = 0;
    m_Instances = nullptr;
    m_ArchIDs = nullptr;
}

// Retail: 0x00457f00
long EquipVisualSet::GetInstance(int index) const
{
    return m_Instances[index];
}

void EquipVisualSet::Populate(long rootInstance)
{
    // FUN_00457f10. operator new(0x20); retail tests the allocation and stores 0 on failure,
    // which the port's throwing new never returns.
    m_Summary = new CHardpointSummary();
    m_Summary->AnalyzeInstance(rootInstance);
    m_Count = m_Summary->GetCount();
    m_Instances = static_cast<long*>(operator new((size_t)m_Count * sizeof(long)));
    m_ArchIDs = static_cast<unsigned*>(operator new((size_t)m_Count * sizeof(unsigned)));
    for (int index = 0; index < m_Count; ++index)
    {
        m_Instances[index] = -1;
        m_ArchIDs[index] = 0;
    }
}

// Retail: 0x00457fe0
bool EquipVisualSet::Attach(int hpIndex, Archetype::CEquipmentArchetype const* equip)
{
    if (m_Instances[hpIndex] != -1)
        return false;

    // Retail reads the archetype with no test (00457ff9); the port mounts nothing for an
    // archetype the client does not have, as for a good without a visual.
    if (equip == nullptr)
        return false;

    // The archetype id is recorded before the good is even looked up.
    unsigned const archID = equip->Nickname.ID;
    m_ArchIDs[hpIndex] = archID;
    Archetype::ICliObj* const companion = equip->Companion;

    CGoodInfo const* const good = GoodList::FindByArchetype(archID);
    if (good == nullptr)
        return false;
    if (!good->HasVisualAttachment())
        return false;

    m_Instances[hpIndex] = MiscUtilLoadEngineInstance(
        good->AttachmentArchetype.Value, DALib::g_DataFileSystem, nullptr, nullptr,
        Archetype::CliObjMaterialPaths(companion), &m_MaterialEntries, nullptr);

    char const* const hpChild = good->HPChild.Value;
    if (hpChild != nullptr)
    {
        // The attachment's HpChild hardpoint is connected to the ship's hardpoint.
        NameKey childKey;
        childKey.Name = hpChild;
        childKey.CRC = DACOM_CRC::GetCRC32(hpChild);
        NameKey parentKey;
        parentKey.Name = m_Summary->GetName(hpIndex);
        parentKey.CRC = DACOM_CRC::GetCRC32(parentKey.Name);
        const InstanceIndex child = m_Instances[hpIndex];
        const InstanceIndex parent = m_Summary->GetInstance(hpIndex);
        DALib::g_Hardpoint->ConnectHardpoints(parent, &parentKey, child, &childKey);
        return true;
    }

    // A fixed joint (type 0) at the hardpoint's position and orientation. The payload is
    // retail's full joint block (EngBase FUN_0661ec90 copies all of it); retail writes only the
    // type, the child position and the orientation. Deviation: the port zeroes the parent
    // position and the tail, which retail leaves as stack garbage.
    EngineJointBlock joint;
    memset(&joint, 0, sizeof(joint));
    HardpointInfo const& posInfo = m_Summary->GetInfo(hpIndex);
    joint.ChildPos = posInfo.Position;
    HardpointInfo const& orientInfo = m_Summary->GetInfo(hpIndex);
    joint.Orient = orientInfo.Orient;
    const InstanceIndex child = m_Instances[hpIndex];
    const InstanceIndex parent = m_Summary->GetInstance(hpIndex);
    DALib::g_Engine->CreateJoint(parent, child, reinterpret_cast<const unsigned long*>(&joint));
    return true;
}

// Retail: 0x00458160
void EquipVisualSet::Detach(int hpIndex)
{
    if (m_Instances[hpIndex] != -1)
    {
        DALib::g_Engine->DestroyInstance(m_Instances[hpIndex]);
        m_Instances[hpIndex] = -1;
    }
    m_ArchIDs[hpIndex] = 0;
}

void EquipVisualSet::AttachAll(EquipDescList const* list)
{
    // FUN_004581b0: the list in its own order (node +0x08 is the EquipDesc).
    for (std::list<EquipDesc>::const_iterator it = list->begin(); it != list->end(); ++it)
    {
        EquipDesc const& desc = *it;
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(desc.ArchID);
        if (desc.IsInternal())
            continue;
        int const hpIndex = m_Summary->FindName(desc.Hardpoint.Value);
        if (hpIndex == -1)
            continue;
        Attach(hpIndex, equip);
    }
}

// Retail: 0x00458220
void EquipVisualSet::AddFlashLights(EquipDescList const* list)
{
    for (std::list<EquipDesc>::const_iterator it = list->begin(); it != list->end(); ++it)
    {
        EquipDesc const& desc = *it;
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(desc.ArchID);
        if (desc.IsInternal())
            continue;
        int const hpIndex = m_Summary->FindName(desc.Hardpoint.Value);
        if (hpIndex == -1)
            continue;
        // Always-on lights only (class type 0x15).
        // Retail reads the archetype with no test (00458276); the port skips one it does not
        // have.
        if (equip == nullptr)
            continue;
        Archetype::ICliObj* const companion = equip->Companion;
        if (equip->GetClassType() != Archetype::A_CLASS_LIGHT)
            continue;
        if (!static_cast<Archetype::CLightArchetype const*>(static_cast<Archetype::CRootArchetype const*>(equip))
                 ->AlwaysOn)
            continue;
        m_FlashLights.Add(companion, hpIndex);
    }
}

// Retail: 0x004582b0
void EquipVisualSet::DrawFlashLights(ICamera* camera)
{
    m_FlashLights.Draw(camera);
}

// Retail: 0x004582c0
void EquipVisualSet::UpdateFlashLights(float delta)
{
    m_FlashLights.Update(m_Summary, delta);
}
