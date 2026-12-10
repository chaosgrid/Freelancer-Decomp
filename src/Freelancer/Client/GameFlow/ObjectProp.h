// CObjectProp: a room prop. One engine instance loaded from a PetalDB archetype, optionally
// with the ship loadout's equipment attached and its lights blinking. Built by RoomControl per
// room prop record and by the Thorn spawn per COMPOUND entity.
//
// Retail: freelancer.exe, Client\Gf\ObjectProp.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "AnimScriptSet.h"
#include "Common/Csys.h"
#include "Space/Effects/FlashLight.h"
#include "RoomControl.h"

#include <list>
#include <string>

class CHardpointSummary;

// The prop description the room's prop loaders fill and CObjectProp::Load reads.
struct PropData
{
    // Empty strings, Type -1, Pos 0, Orient identity.
    PropData();

    std::string TemplateObject;   // the archetype / PetalDB nickname (or a "$..." indirection)
    std::string Name;       // the entity name (the room finds props by it)
    // PetalCategory (Fuse.h): PETAL_CATEGORY_ROOM, PETAL_CATEGORY_EQUIPMENT_CART and
    // PETAL_CATEGORY_PROP from PetalDB, the others archetypes.
    int Type;
    Vector Pos;
    Matrix Orient;
    std::string Loadout;    // only read for PETAL_CATEGORY_SPACESHIP
};

class CObjectProp : public CRoomObject
{
public:
    CObjectProp(CRoomRuntime* inOwner, PropData const& data);
    ~CObjectProp() override;

    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() override;
    void DrawOpaque(ICamera* camera) override;
    void DrawTranslucent(ICamera* camera) override;

    // Read by the room's prop loaders.
    unsigned long GetMainScript() const { return m_Scripts.Script; }
    char const* GetName() const { return m_Name.c_str(); }
    void SetDetached(unsigned char value) { m_Detached = value; }

private:
    InstanceIndex m_Instance;                        // -1 until a mesh loaded
    int m_Type;                                      // PropData::Type
    std::string m_Name;                              // PropData::Name
    unsigned char m_Detached;                       // gates the draws and the release
public:
    unsigned char RoomMain;                       // RoomPropInfo::RoomMain
private:
    AnimScriptSet m_Scripts;
    CHardpointSummary* m_Hardpoints;                  // LoadLoadout's, when a loadout loaded
    std::list<InstanceIndex> m_Attached;             // loadout equipment instances
    FlashLightSet m_Flashlights;

    // Load the mesh the description names, place it.
    void Load(PropData const& data);
    // Load a PetalDB record's mesh with its extra materials.
    void LoadPetal(void const* record, char const* templateObject);
    // The nickname id of templateObject; "$..." names one of the
    // current base's ship / terrain nicknames.
    unsigned ResolveTemplate(char const* templateObject);
    // Attach a ship loadout's equipment.
    void LoadLoadout(char const* loadoutName);
    // Attach one loadout item.
    void AttachEquipment(void const* item, CHardpointSummary* summary);
};
