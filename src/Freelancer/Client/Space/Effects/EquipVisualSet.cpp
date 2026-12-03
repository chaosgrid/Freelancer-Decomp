// The equipment-visual set: attach, detach and populate the engine instances for the equipment
// on a ship's hardpoints, and run its flash lights.
//
// The class is declared in EquipVisualSet.h.
//
// Retail: freelancer.exe, 0x00457d60..0x004582c0 (class name unknown).

#include "EquipVisualSet.h"

#include "Common/MiscUtil.h"        // MiscUtilLoadEngineInstance (FUN_0041c540)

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

void EquipVisualSet::ResetFields()
{
    // FUN_00457e20.
    m_Summary = nullptr;
    m_Count = 0;
    m_Instances = nullptr;
    m_ArchIDs = nullptr;
}

void EquipVisualSet::Clear()
{
    // FUN_00457e30.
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

long EquipVisualSet::GetInstance(int index) const
{
    // FUN_00457f00.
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

bool EquipVisualSet::Attach(int hpIndex, Archetype::CEquipmentArchetype const* equip)
{
    // FUN_00457fe0.
    if (m_Instances[hpIndex] != -1)
        return false;

    // Retail reads the archetype with no test (00457ff9); the port mounts nothing for an
    // archetype the client does not have, as for a good without a visual.
    if (equip == nullptr)
        return false;

    // The archetype id is recorded before the good is even looked up.
    unsigned const archID = equip->m_Nickname.m_ID;
    m_ArchIDs[hpIndex] = archID;
    Archetype::ICliObj* const companion = equip->m_Companion;

    CGoodInfo const* const good = GoodList::FindByArchetype(archID);
    if (good == nullptr)
        return false;
    if (!good->HasVisualAttachment())
        return false;

    // FUN_0041c540.
    m_Instances[hpIndex] = MiscUtilLoadEngineInstance(
        good->m_AttachmentArchetype.m_Value, DALib::g_Data, nullptr, nullptr,
        Archetype::CliObjMaterialPaths(companion), &m_MaterialEntries, nullptr);

    char const* const hpChild = good->m_HPChild.m_Value;
    if (hpChild != nullptr)
    {
        // The attachment's HpChild hardpoint is connected to the ship's hardpoint.
        HardpointKey childKey;
        childKey.name = hpChild;
        childKey.crc = DACOM_CRC::GetCRC32(hpChild);
        HardpointKey parentKey;
        parentKey.name = m_Summary->GetName(hpIndex);
        parentKey.crc = DACOM_CRC::GetCRC32(parentKey.name);
        const InstanceIndex child = m_Instances[hpIndex];
        const InstanceIndex parent = m_Summary->GetInstance(hpIndex);
        DALib::g_Hardpoint->ConnectHardpoints(parent, &parentKey, child, &childKey);
        return true;
    }

    // A fixed joint (type 0) at the hardpoint's position and orientation. The payload is
    // retail's full 0x5C-byte joint block (EngBase FUN_0661ec90 copies all 0x17 dwords); retail
    // writes only [0], [4..6] and [7..15]. Deviation: the port zeroes dwords 1..3 and 16..22,
    // which retail leaves as stack garbage.
    unsigned long payload[ENGINE_JOINT_PAYLOAD_DWORDS];
    memset(payload, 0, sizeof(payload));
    HardpointInfo const& posInfo = m_Summary->GetInfo(hpIndex);
    memcpy(&payload[4], &posInfo.position, 3 * sizeof(float));
    HardpointInfo const& orientInfo = m_Summary->GetInfo(hpIndex);
    memcpy(&payload[7], &orientInfo.orient, 9 * sizeof(float));
    const InstanceIndex child = m_Instances[hpIndex];
    const InstanceIndex parent = m_Summary->GetInstance(hpIndex);
    DALib::g_Engine->CreateJoint(parent, child, payload);
    return true;
}

void EquipVisualSet::Detach(int hpIndex)
{
    // FUN_00458160.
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
    for (std::list<EquipDesc>::const_iterator it = list->m_Items.begin(); it != list->m_Items.end(); ++it)
    {
        EquipDesc const& desc = *it;
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(desc.m_ArchID);
        if (desc.IsInternal())
            continue;
        int const hpIndex = m_Summary->FindName(desc.m_Hardpoint);
        if (hpIndex == -1)
            continue;
        Attach(hpIndex, equip);
    }
}

void EquipVisualSet::AddFlashLights(EquipDescList const* list)
{
    // FUN_00458220.
    for (std::list<EquipDesc>::const_iterator it = list->m_Items.begin(); it != list->m_Items.end(); ++it)
    {
        EquipDesc const& desc = *it;
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(desc.m_ArchID);
        if (desc.IsInternal())
            continue;
        int const hpIndex = m_Summary->FindName(desc.m_Hardpoint);
        if (hpIndex == -1)
            continue;
        // Always-on lights only (class type 0x15).
        // Retail reads the archetype with no test (00458276); the port skips one it does not
        // have.
        if (equip == nullptr)
            continue;
        Archetype::ICliObj* const companion = equip->m_Companion;
        if (equip->GetClassType() != Archetype::A_CLASS_LIGHT)
            continue;
        if (!static_cast<Archetype::CLightArchetype const*>(static_cast<Archetype::CRootArchetype const*>(equip))
                 ->m_AlwaysOn)
            continue;
        m_FlashLights.Add(companion, hpIndex);
    }
}

void EquipVisualSet::DrawFlashLights(ICamera* camera)
{
    // FUN_004582b0.
    m_FlashLights.Draw(camera);
}

void EquipVisualSet::UpdateFlashLights(float delta)
{
    // FUN_004582c0.
    m_FlashLights.Update(m_Summary, delta);
}
