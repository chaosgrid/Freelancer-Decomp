// The equipment-visual set: the engine instances that show the equipment mounted on a ship's
// hardpoints (guns, thrusters, lights), plus the blinking lights of the light items.
//
// The original class name is not known; the name here is descriptive. ShipViewControl and
// two other owners create one.
//
// Retail: freelancer.exe (class name unknown).

#pragma once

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
    // The four head fields zeroed, the vector and the flashlight set empty.
    EquipVisualSet();
    // Clear(), then the flashlight set and the vector buffer.
    ~EquipVisualSet();

    // Zero the four head fields and nothing else (no release).
    void ResetFields();
    // Release every material entry and empty the vector, destroy every item
    // instance, empty the flashlight set, free both arrays and delete the summary.
    void Clear();
    // m_Instances[index], no range check.
    long GetInstance(int index) const;
    // A new CHardpointSummary analysed on rootInstance, and both
    // per-hardpoint arrays sized to its count (-1 / 0).
    void Populate(long rootInstance);
    // The equipment archetype of archID; null, logged once per id, when there is none.
    // hardpoint names the item's hardpoint in the log line.
    static Archetype::CEquipmentArchetype* FindEquipment(unsigned archID, char const* hardpoint);
    // Put equip's visual attachment on hardpoint hpIndex: either connect the attachment's
    // HPChild hardpoint to it (DALib::g_Hardpoint's ConnectHardpoints) or join it to the
    // hardpoint's frame (IEngine::CreateJoint). False when equip is null, the hardpoint is
    // taken, the good is unknown or has no visual attachment.
    bool Attach(int hpIndex, Archetype::CEquipmentArchetype const* equip);
    // Destroy the instance on hpIndex (when there is one) and clear
    // its archetype id.
    void Detach(int hpIndex);
    // Attach every non-internal item of list whose hardpoint the
    // summary knows.
    void AttachAll(EquipDescList const* list);
    // A flashlight for every non-internal always-on light item of list
    // whose hardpoint the summary knows.
    void AddFlashLights(EquipDescList const* list);
    // FlashLightSet::Draw on the flash lights.
    void DrawFlashLights(ICamera* camera);
    // FlashLightSet::Update on the flash lights with the summary.
    void UpdateFlashLights(float delta);

    CHardpointSummary* GetSummary() const { return m_Summary; }
    int GetCount() const { return m_Count; }

private:
    CHardpointSummary* m_Summary;
    int m_Count;                 // hardpoint count
    long* m_Instances;           // engine instance of the item on each hardpoint, -1 when empty
    unsigned* m_ArchIDs;         // archetype id of that item, 0 when empty
    // The material-library entries loaded for the attached meshes.
    std::vector<Archetype::CliMaterialEntry*> m_MaterialEntries;
    FlashLightSet m_FlashLights;

private:
    EquipVisualSet(EquipVisualSet const&) = delete;
    EquipVisualSet& operator=(EquipVisualSet const&) = delete;
};
