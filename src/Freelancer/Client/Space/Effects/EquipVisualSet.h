// The equipment-visual set: the engine instances that show the equipment mounted on a ship's
// hardpoints (guns, thrusters, lights), plus the blinking lights of the light items.
//
// No vtable and no RTTI, so the retail class name is unknown; the name here is descriptive.
// operator new(0x2c) in ShipViewControl (0x00585173) and in two other owners.
//
// Retail: freelancer.exe, 0x00457d60..0x004582c0 (class name unknown).

#pragma once

// Layout (ctor FUN_00457d60):
//   +0x00 HardpointSummary* (operator new(0x20) in FUN_00457f10; the exe's own copy of the
//         HardpointSummary vftable 0x005cbd68, whose slot 0 FUN_004468d0 is the plain
//         ~HardpointSummary + operator delete)
//   +0x04 hardpoint count
//   +0x08 long[count]      engine instance of the item on each hardpoint (-1 when empty)
//   +0x0c unsigned[count]  archetype id of that item (0 when empty)
//   +0x10 VC6 std::vector<CliMaterialEntry*> (allocator byte, begin +0x14, end +0x18, cap +0x1c)
//         -- the material-library entries FUN_0041c540 hands over for the attached meshes
//   +0x20 FlashLightSet (FUN_00558180)

#include "FlashLight.h"
#include "Common/CliArch.h"
#include "Common/EquipmentArchetype.h"

#include <vector>

class EquipDescList;
class CHardpointSummary;
struct ICamera;

namespace Archetype
{
    struct CEquipmentArchetype;
}

struct EquipVisualSet
{
    // FUN_00457d60 -- the four head fields zeroed, the vector and the flashlight set empty.
    EquipVisualSet();
    // FUN_00457dc0 -- Clear(), then the flashlight set and the vector buffer.
    ~EquipVisualSet();

    // FUN_00457e20 -- zero the four head fields and nothing else (no release).
    void ResetFields();
    // FUN_00457e30 -- release every material entry and empty the vector, destroy every item
    // instance, empty the flashlight set, free both arrays and delete the summary.
    void Clear();
    // FUN_00457f00 -- Instances[Index], no range check.
    long GetInstance(int index) const;
    // FUN_00457f10 -- a new HardpointSummary analysed on RootInstance, and both
    // per-hardpoint arrays sized to its count (-1 / 0).
    void Populate(long rootInstance);
    // FUN_00457fe0 -- put Equip's visual attachment on hardpoint HpIndex: either
    // connect the attachment's m_HPChild hardpoint to it (DALib::g_Hardpoint slot 6) or join it to
    // the hardpoint's frame (IEngine::CreateJoint). False when the hardpoint is taken, the good
    // is unknown or has no visual attachment.
    bool Attach(int hpIndex, Archetype::CEquipmentArchetype const* equip);
    // FUN_00458160 -- destroy the instance on HpIndex (when there is one) and clear
    // its archetype id.
    void Detach(int hpIndex);
    // FUN_004581b0 -- Attach every non-internal item of List whose hardpoint the
    // summary knows.
    void AttachAll(EquipDescList const* list);
    // FUN_00458220 -- a flashlight for every non-internal always-on light item of List
    // whose hardpoint the summary knows.
    void AddFlashLights(EquipDescList const* list);
    // FUN_004582b0 -- FUN_00558580 on +0x20.
    void DrawFlashLights(ICamera* camera);
    // FUN_004582c0 -- FUN_00558470 on +0x20 with the summary.
    void UpdateFlashLights(float delta);

    CHardpointSummary* GetSummary() const { return m_Summary; }
    int GetCount() const { return m_Count; }

private:
    CHardpointSummary* m_Summary;                                  // +0x00
    int m_Count;                                                  // +0x04
    long* m_Instances;                                            // +0x08
    unsigned* m_ArchIDs;                                          // +0x0c
    std::vector<Archetype::CliMaterialEntry*> m_MaterialEntries; // +0x10
    FlashLightSet m_FlashLights;                                 // +0x20

private:
    EquipVisualSet(EquipVisualSet const&) = delete;
    EquipVisualSet& operator=(EquipVisualSet const&) = delete;
};
