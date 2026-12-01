// The equipment-visual set: attach, detach and populate the engine instances for the equipment
// on a ship's hardpoints, and run its flash lights.
//
// The class is declared in equip_visual_set.h.
//
// Retail: freelancer.exe, 0x00457d60..0x004582c0 (class name unknown).

#include "Space/Effects/equip_visual_set.h"

#include "Common/misc_util.h"        // MiscUtilLoadEngineInstance (FUN_0041c540)

#include "DALib.h"
#include "dacom.h"
#include "engine/engbase.h"
#include "common_archetype.h"
#include "common_goods.h"

#include <stdint.h>
#include <string.h>

FEquipVisualSet::FEquipVisualSet()
    : Summary(nullptr), Count(0), Instances(nullptr), ArchIds(nullptr)
{
    // FUN_00457d60: the vector (+0x10..+0x1c) and FUN_00558180 on +0x20 first, then the four
    // head dwords -- the member order of the initializer list above is only notation.
}

FEquipVisualSet::~FEquipVisualSet()
{
    // FUN_00457dc0: FUN_00457e30, then FUN_005581b0 on +0x20 and operator delete on the vector
    // buffer -- the member destructors in reverse declaration order.
    Clear();
}

void FEquipVisualSet::ResetFields()
{
    // FUN_00457e20.
    Summary = nullptr;
    Count = 0;
    Instances = nullptr;
    ArchIds = nullptr;
}

void FEquipVisualSet::Clear()
{
    // FUN_00457e30.
    for (size_t Index = 0; Index < MaterialEntries.size(); ++Index)
        Archetype::ReleaseMaterialEntrySlot(&MaterialEntries[Index]);
    MaterialEntries.clear();

    for (int Index = 0; Index < Count; ++Index)
    {
        if (Instances[Index] != -1)
        {
            DALib::g_Engine->DestroyInstance(Instances[Index]);
            Instances[Index] = -1;
        }
        ArchIds[Index] = 0;
    }

    FlashLights.Clear();

    operator delete(Instances);
    operator delete(ArchIds);
    if (Summary != nullptr)
        delete Summary;

    Summary = nullptr;
    Count = 0;
    Instances = nullptr;
    ArchIds = nullptr;
}

long FEquipVisualSet::GetInstance(int Index) const
{
    // FUN_00457f00.
    return Instances[Index];
}

void FEquipVisualSet::Populate(long RootInstance)
{
    // FUN_00457f10. operator new(0x20); retail tests the allocation and stores 0 on failure,
    // which the port's throwing new never returns.
    Summary = new HardpointSummary();
    Summary->analyze_instance(RootInstance);
    Count = Summary->get_count();
    Instances = static_cast<long*>(operator new(static_cast<size_t>(Count) * sizeof(long)));
    ArchIds = static_cast<unsigned*>(operator new(static_cast<size_t>(Count) * sizeof(unsigned)));
    for (int Index = 0; Index < Count; ++Index)
    {
        Instances[Index] = -1;
        ArchIds[Index] = 0;
    }
}

bool FEquipVisualSet::Attach(int HpIndex, Archetype::Equipment const* Equip)
{
    // FUN_00457fe0.
    if (Instances[HpIndex] != -1)
        return false;

    // Retail reads the archetype with no test (00457ff9); the port mounts nothing for an
    // archetype the client does not have, as for a good without a visual.
    if (Equip == nullptr)
        return false;

    // The archetype id is recorded before the good is even looked up.
    unsigned const ArchId = Equip->Nickname.Id;
    ArchIds[HpIndex] = ArchId;
    Archetype::ICliObj* const Companion = Equip->Companion;

    GoodInfo const* const Good = GoodList::find_by_archetype(ArchId);
    if (Good == nullptr)
        return false;
    if (!Good->has_visual_attachment())
        return false;

    // FUN_0041c540.
    Instances[HpIndex] = MiscUtilLoadEngineInstance(
        Good->AttachmentArchetype.Value, DALib::g_Data, nullptr, nullptr,
        Archetype::CliObjMaterialPaths(Companion), &MaterialEntries, nullptr);

    char const* const HpChild = Good->HpChild.Value;
    if (HpChild != nullptr)
    {
        // The attachment's HpChild hardpoint is connected to the ship's hardpoint.
        FHardpointKey ChildKey;
        ChildKey.Name = HpChild;
        ChildKey.Crc = DACOM_CRC::GetCRC32(HpChild);
        FHardpointKey ParentKey;
        ParentKey.Name = Summary->get_name(HpIndex);
        ParentKey.Crc = DACOM_CRC::GetCRC32(ParentKey.Name);
        const InstanceIndex Child = Instances[HpIndex];
        const InstanceIndex Parent = Summary->get_instance(HpIndex);
        DALib::g_Hardpoint->ConnectHardpoints(Parent, &ParentKey, Child, &ChildKey);
        return true;
    }

    // A fixed joint (type 0) at the hardpoint's position and orientation. The payload is
    // retail's full 0x5C-byte joint block (EngBase FUN_0661ec90 copies all 0x17 dwords); retail
    // writes only [0], [4..6] and [7..15]. Deviation: the port zeroes dwords 1..3 and 16..22,
    // which retail leaves as stack garbage.
    unsigned long Payload[G_EngineJointPayloadDwords];
    memset(Payload, 0, sizeof(Payload));
    HardpointInfo const& PosInfo = Summary->get_info(HpIndex);
    memcpy(&Payload[4], &PosInfo.Position, 3 * sizeof(float));
    HardpointInfo const& OrientInfo = Summary->get_info(HpIndex);
    memcpy(&Payload[7], &OrientInfo.Orient, 9 * sizeof(float));
    const InstanceIndex Child = Instances[HpIndex];
    const InstanceIndex Parent = Summary->get_instance(HpIndex);
    DALib::g_Engine->CreateJoint(Parent, Child, Payload);
    return true;
}

void FEquipVisualSet::Detach(int HpIndex)
{
    // FUN_00458160.
    if (Instances[HpIndex] != -1)
    {
        DALib::g_Engine->DestroyInstance(Instances[HpIndex]);
        Instances[HpIndex] = -1;
    }
    ArchIds[HpIndex] = 0;
}

void FEquipVisualSet::AttachAll(EquipDescList const* List)
{
    // FUN_004581b0: the list in its own order (node +0x08 is the EquipDesc).
    for (std::list<EquipDesc>::const_iterator It = List->Items.begin(); It != List->Items.end(); ++It)
    {
        EquipDesc const& Desc = *It;
        Archetype::Equipment* const Equip = Archetype::GetEquipment(Desc.ArchId);
        if (Desc.is_internal())
            continue;
        int const HpIndex = Summary->find_name(Desc.Hardpoint);
        if (HpIndex == -1)
            continue;
        Attach(HpIndex, Equip);
    }
}

void FEquipVisualSet::AddFlashLights(EquipDescList const* List)
{
    // FUN_00458220.
    for (std::list<EquipDesc>::const_iterator It = List->Items.begin(); It != List->Items.end(); ++It)
    {
        EquipDesc const& Desc = *It;
        Archetype::Equipment* const Equip = Archetype::GetEquipment(Desc.ArchId);
        if (Desc.is_internal())
            continue;
        int const HpIndex = Summary->find_name(Desc.Hardpoint);
        if (HpIndex == -1)
            continue;
        // Always-on lights only (class type 0x15).
        // Retail reads the archetype with no test (00458276); the port skips one it does not
        // have.
        if (Equip == nullptr)
            continue;
        Archetype::ICliObj* const Companion = Equip->Companion;
        if (Equip->get_class_type() != Archetype::AClassLight)
            continue;
        if (!static_cast<Archetype::Light const*>(static_cast<Archetype::Root const*>(Equip))
                 ->bAlwaysOn)
            continue;
        FlashLights.Add(Companion, HpIndex);
    }
}

void FEquipVisualSet::DrawFlashLights(ICamera* Camera)
{
    // FUN_004582b0.
    FlashLights.Draw(Camera);
}

void FEquipVisualSet::UpdateFlashLights(float Delta)
{
    // FUN_004582c0.
    FlashLights.Update(Summary, Delta);
}
