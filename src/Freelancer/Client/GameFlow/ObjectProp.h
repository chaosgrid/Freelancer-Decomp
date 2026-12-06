// Gf::ObjectProp: a room prop. One engine instance loaded from a PetalDB archetype, optionally
// with the ship loadout's equipment attached and its lights blinking. Built by RoomControl per
// room prop record and by the Thorn spawn per COMPOUND entity. sizeof 0x80.
//
// Retail: freelancer.exe, Client\Gf\ObjectProp.cpp.

#pragma once

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "AnimScriptSet.h"
#include "Common/Csys.h"
#include "Space/Effects/FlashLight.h"
#include "RoomControl.h"

#include <list>
#include <string>

// Vtable 0x005cbc0c, operator new(0x80) in FUN_0044a030 and FUN_0044e430.

class CHardpointSummary;

// The prop description FUN_0044a030 / FUN_0044e430 fill on the stack and FUN_004464f0 reads
// (sizeof 0x64; three VC6 strings at +0x00 / +0x10 / +0x54).
struct PropData
{
    // FUN_00445e20 -- empty strings, Type -1, Pos 0, Orient identity.
    PropData();
    // FUN_00445ea0 -- the three strings, last to first.

    std::string templateObject;   // +0x00 the archetype / PetalDB nickname (or a "$..." indirection)
    std::string name;       // +0x10 the entity name (FUN_0044a2f0 finds props by it)
    int type;               // +0x20 PetalCategory (Fuse.h): 0/5/6 PetalDB, 1..4 archetypes
    Vector pos;             // +0x24
    Matrix orient;          // +0x30
    std::string loadout;    // +0x54 only read for Type 1
};

class CObjectProp : public CRoomObject
{
public:
    // FUN_00445f40 (thiscall, RET 8).
    CObjectProp(CRoomRuntime* inOwner, PropData const& data);
    // FUN_00446020 (FUN_00446000 is the scalar deleting destructor).
    ~CObjectProp() override;

    void Update(double deltaSeconds) override;      // 5  FUN_00446a60
    InstanceIndex GetEngineInstance() override;             // 6  LAB_00443870: +0x30
    void DrawOpaque(ICamera* camera) override;      // 7  FUN_00446ac0
    void DrawTranslucent(ICamera* camera) override; // 8  FUN_00446b40

    // RoomControl's reads (FUN_0044a030 / FUN_0044e430 read +0x58, the script table's +0x0c;
    // FUN_00449420 tests +0x49).
    unsigned long GetMainScript() const { return m_Scripts.m_Script; }
    char const* GetName() const { return m_Name.c_str(); }
    void SetDetached(unsigned char value) { m_Detached = value; }
    unsigned char IsRoomMain() const { return m_RoomMain; }
    void SetRoomMain(unsigned char value) { m_RoomMain = value; }

private:
    InstanceIndex m_Instance;                        // +0x30 -1 until a mesh loaded
    int m_Type;                                      // +0x34 PropData::Type
    std::string m_Name;                              // +0x38 PropData::Name
    unsigned char m_Detached;                       // +0x48 0; gates the draws and the release
    unsigned char m_RoomMain;                       // +0x49 RoomPropInfo+0x3f (FUN_0044a030)
    AnimScriptSet m_Scripts;                        // +0x4c FUN_00555a40 / FUN_00555a70
    CHardpointSummary* m_Hardpoints;                  // +0x64 FUN_004467e0, when a loadout loaded
    std::list<InstanceIndex> m_Attached;             // +0x68 loadout equipment instances
    FlashLightSet m_Flashlights;                    // +0x74 FUN_00558180

    // FUN_004464f0 (thiscall, RET 4) -- load the mesh the description names, place it.
    void Load(PropData const& data);
    // FUN_00446160 (thiscall, RET 8) -- load a PetalDB record's mesh with its extra materials.
    void LoadPetal(void const* record, char const* templateObject);
    // FUN_00446280 (thiscall, RET 4) -- the nickname id of Template; "$..." names one of the
    // current base's ship / terrain nicknames.
    unsigned ResolveTemplate(char const* templateObject);
    // FUN_004467e0 (thiscall, RET 4) -- attach a ship loadout's equipment.
    void LoadLoadout(char const* loadoutName);
    // FUN_004468f0 (thiscall, RET 8) -- attach one loadout item.
    void AttachEquipment(void const* item, CHardpointSummary* summary);
};
