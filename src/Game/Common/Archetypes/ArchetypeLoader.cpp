// Loaders for the archetype tables: the INI sections for simples, solars, ships, equipment,
// asteroids, explosions and the rest, and the teardown of each map.
//
// Each Load* creates the archetype records through the client companion factory and inserts them
// into the maps declared in Archetype.h (namespace Archetype); Free releases them.
//
// Retail: Common.dll, Common\Archetype.cpp (LoadSimples through Free and the map teardowns,
// 062f1000..062fbe10; LoadExplosion and FreeExplosions, 0630bd60..0630c080).

#include "Common/Archetype.h"
#include "Common/AsteroidArchetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/Explosion.h"
#include "ArchetypeInternal.h" // g_ArchetypeSource
#include "Common/ICliObjFactory.h" // Archetype::ICliObjFactory
#include "Common/FLIDMaker.h"     // ID_String, CreateID
#include "Common/INIReader.h"    // INI_Reader
#include "Common/CmnMisc.h"   // SinglePlayer, SUBOBJ_ID_NONE
#include "DACOM/DACOM.h"         // FDUMP

#include <map>
#include <utility>

// Types and helpers local to this file.
namespace
{
    // LoadEquipment's equipment sections, in retail's is_header order. FactoryTypeId is the
    // ICliObjFactory kind of each branch and also the record's get_class_type value.
    struct EquipmentKind
    {
        char const* name;
        int factoryTypeID;
    };

    EquipmentKind const g_EquipmentKinds[] = {
        { "LootCrate", Archetype::A_CLASS_LOOT_CRATE },
        { "Commodity", Archetype::A_CLASS_COMMODITY },
        { "Power", Archetype::A_CLASS_POWER },
        { "Engine", Archetype::A_CLASS_ENGINE },
        { "Armor", Archetype::A_CLASS_ARMOR },
        { "Shield", Archetype::A_CLASS_SHIELD },
        { "ShieldGenerator", Archetype::A_CLASS_SHIELD_GENERATOR },
        { "Thruster", Archetype::A_CLASS_THRUSTER },
        { "Gun", Archetype::A_CLASS_GUN },
        { "MineDropper", Archetype::A_CLASS_MINE_DROPPER },
        { "CounterMeasureDropper", Archetype::A_CLASS_COUNTER_MEASURE_DROPPER },
        { "Scanner", Archetype::A_CLASS_SCANNER },
        { "Light", Archetype::A_CLASS_LIGHT },
        { "Tractor", Archetype::A_CLASS_TRACTOR },
        { "CargoPod", Archetype::A_CLASS_CARGO_POD },
        { "AttachedFX", Archetype::A_CLASS_ATTACHED_FX },
        { "InternalFX", Archetype::A_CLASS_INTERNAL_FX },
        { "TradeLane", Archetype::A_CLASS_TRADE_LANE },
        { "RepairDroid", Archetype::A_CLASS_REPAIR_DROID },
        { "RepairKit", Archetype::A_CLASS_REPAIR_KIT },
        { "ShieldBattery", Archetype::A_CLASS_SHIELD_BATTERY },
        { "CloakingDevice", Archetype::A_CLASS_CLOAKING_DEVICE },
        { "Munition", Archetype::A_CLASS_MUNITION },
        { "Mine", Archetype::A_CLASS_MINE },
        { "CounterMeasure", Archetype::A_CLASS_COUNTER_MEASURE },
    };

    EquipmentKind const* MatchEquipmentKind(INIReader& reader)
    {
        unsigned count = sizeof(g_EquipmentKinds) / sizeof(g_EquipmentKinds[0]);
        for (unsigned index = 0; index < count; ++index)
        {
            if (reader.IsHeader(g_EquipmentKinds[index].name))
                return &g_EquipmentKinds[index];
        }
        return nullptr;
    }

    // operator new + the inlined constructor of each LoadEquipment branch, keyed by the factory
    // kind (unique per section).
    Archetype::CEquipmentArchetype* MakeEquipmentRecord(int factoryTypeID, Archetype::ICliObj* companion)
    {
        switch (factoryTypeID)
        {
        case Archetype::A_CLASS_LOOT_CRATE: return new Archetype::CLootCrateArchetype(companion);
        case Archetype::A_CLASS_COMMODITY: return new Archetype::CCommodityArchetype(companion);
        case Archetype::A_CLASS_POWER: return new Archetype::CPowerArchetype(companion);
        case Archetype::A_CLASS_ENGINE: return new Archetype::CEngineArchetype(companion);
        case Archetype::A_CLASS_ARMOR: return new Archetype::CArmorArchetype(companion);
        case Archetype::A_CLASS_SHIELD: return new Archetype::CShieldArchetype(companion);
        case Archetype::A_CLASS_SHIELD_GENERATOR: return new Archetype::CShieldGeneratorArchetype(companion);
        case Archetype::A_CLASS_THRUSTER: return new Archetype::CThrusterArchetype(companion);
        case Archetype::A_CLASS_GUN: return new Archetype::CGunArchetype(companion);
        case Archetype::A_CLASS_MINE_DROPPER: return new Archetype::CMineDropperArchetype(companion);
        case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER: return new Archetype::CCounterMeasureDropperArchetype(companion);
        case Archetype::A_CLASS_SCANNER: return new Archetype::CScannerArchetype(companion);
        case Archetype::A_CLASS_LIGHT: return new Archetype::CLightArchetype(companion);
        case Archetype::A_CLASS_TRACTOR: return new Archetype::CTractorArchetype(companion);
        case Archetype::A_CLASS_CARGO_POD: return new Archetype::CCargoPodArchetype(companion);
        case Archetype::A_CLASS_ATTACHED_FX: return new Archetype::CAttachedFXEquipArchetype(companion);
        case Archetype::A_CLASS_INTERNAL_FX: return new Archetype::CInternalFXEquipArchetype(companion);
        case Archetype::A_CLASS_TRADE_LANE: return new Archetype::CTradeLaneEquipArchetype(companion);
        case Archetype::A_CLASS_REPAIR_DROID: return new Archetype::CRepairDroidArchetype(companion);
        case Archetype::A_CLASS_REPAIR_KIT: return new Archetype::CRepairKitArchetype(companion);
        case Archetype::A_CLASS_SHIELD_BATTERY: return new Archetype::CShieldBatteryArchetype(companion);
        case Archetype::A_CLASS_CLOAKING_DEVICE: return new Archetype::CCloakingDeviceArchetype(companion);
        case Archetype::A_CLASS_MUNITION: return new Archetype::CMunitionArchetype(companion);
        case Archetype::A_CLASS_MINE: return new Archetype::CMineArchetype(companion);
        case Archetype::A_CLASS_COUNTER_MEASURE:
        default:   return new Archetype::CCounterMeasureArchetype(companion); // the table holds no other id
        }
    }

    // The plain value loop of LoadEquipment and FUN_062f0dc0: read() for every key, and on false
    // SinglePlayer() with its result discarded. Equipment::read handles "inherit" itself and
    // [Simple] has none. Ships, Solars and Asteroids use their own loops below;
    // DynamicAsteroid's loop ignores read()'s result.
    void ReadRootValues(INIReader& reader, Archetype::CRootArchetype* record)
    {
        while (reader.ReadValue())
        {
            if (!record->Read(reader))
                SinglePlayer();
        }
    }

    // Insert success tail shared by the loaders: the companion is bound to the record.
    void BindInsertedRecord(Archetype::CRootArchetype* record)
    {
        if (record->m_Companion != nullptr)
            record->m_Companion->Bind(record);
    }

    // Duplicate tail: the live record is fetched the way ArchDB::Get does (dump at line 0x49 on
    // a miss) and redefined from the new one. On a miss -- a section without a nickname, which
    // the insert rejected -- retail dumps and then calls through a null pointer; the port makes
    // the same call, no null test.
    template <typename T>
    void RedefineLiveRecord(Archetype::ArchDB<T>& db, T* record)
    {
        T* live = db.Get(record->m_Nickname);
        live->Redefine(*record);
    }

    // [Motor] in LoadEquipment: read() results ignored, then the inline insert into DAT_063fca70
    // (same shape as FUN_062fbeb0). Not inserted: there is no reload test -- the live motor is
    // redefined and the new one freed. On a miss (nickname 0) retail calls through a null
    // pointer; the port makes the same call, no null test.
    void LoadMotorSection(INIReader& reader)
    {
        Archetype::MotorData* record = new Archetype::MotorData();
        while (reader.ReadValue())
            record->Read(reader);

        if (Archetype::g_MotorDB.Insert(record, record->m_Nickname, "Motor"))
            return;

        Archetype::MotorData* live = Archetype::g_MotorDB.Get(record->m_Nickname);
        live->Redefine(*record);
        delete record;
    }

    // FUN_062f0dc0, the [Simple] section shared by LoadSimples and LoadShips: companion kind 0,
    // inline insert into DAT_063fcae8. Not inserted: reload redefines the live record and
    // answers true, otherwise a warning and false; the new record is deleted either way.
    bool LoadSimpleSection(INIReader& reader, bool reload, Archetype::ICliObjFactory* factory)
    {
        Archetype::ICliObj* companion = nullptr;
        if (factory != nullptr)
            factory->Create(0, &companion);
        Archetype::CRootArchetype* record = new Archetype::CRootArchetype(companion);

        ReadRootValues(reader, record);

        if (Archetype::g_SimpleDB.Insert(record, record->m_Nickname, "Simple"))
        {
            BindInsertedRecord(record);
            return true;
        }

        bool result = false;
        if (reload)
        {
            RedefineLiveRecord(Archetype::g_SimpleDB, record);
            result = true;
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: [Simple] nickname = %s value is not unique. Aborted second version.",
                  Archetype::g_ArchetypeSource, 0x364, record->m_Nickname.GetString());
        }
        delete record;
        return result;
    }

    // Archetype::Free's per-record teardown, inlined for every Root map (also FUN_062fabb0 /
    // FUN_062fae00): release while still loaded, counting the turns; a non-zero count is
    // dumped with the nickname; then the scalar deleting dtor.
    void FreeRootRecord(Archetype::CRootArchetype* record, char const* format, int line)
    {
        if (record == nullptr)
            return;

        int dangling = 0;
        if (record->m_EngineIndex != -1)
        {
            do
            {
                record->Release();
                ++dangling;
            } while (record->m_EngineIndex != -1);

            if (dangling != 0)
                g_Fdump(FDUMP_WARNING, format, Archetype::g_ArchetypeSource, line, record->m_Nickname.GetString(), dangling);
        }
        delete record;
    }

    void FreeSolarRecord(Archetype::CSolarArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::Solar %s has %d dangling references.\n",
                       0x7ce);
    }

    void FreeShipRecord(Archetype::CShipArchetype* entry)
    {
        // Retail format really has %x for the nickname string (and no newline); reproduced.
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::Ship %x has %d dangling references.",
                       0x6d8);
    }

    void FreeEquipmentRecord(Archetype::CEquipmentArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::Equipment %s has %d dangling references.\n",
                       0x112a);
    }

    void FreeSimpleRecord(Archetype::CRootArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::SimpleDB %s has %d dangling references.\n",
                       0x3c4);
    }

    void FreeAsteroidRecord(Archetype::CAsteroidArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::Asteroid %s has %d dangling references.",
                       0x12a8);
    }

    void FreeDynamicAsteroidRecord(Archetype::CDynamicAsteroidArchetype* entry)
    {
        FreeRootRecord(entry,
                       "%s(%d) : *** WARNING: Archetype::DynamicAsteroid %s has %d dangling references.",
                       0x12bc);
    }

    // FUN_062facf0: every non-null MotorData is released with plain operator delete (MotorData
    // has a trivial destructor), then the map is emptied.
    void FreeMotorRecord(Archetype::MotorData* entry)
    {
        delete entry;
    }

    // The "inherit =" donor copy is inline in the [Ship], [Solar] and [Asteroid] value loops.
    // Each loop tests "inherit" before handing the line to read(), so read() (and the
    // companion's ReadUnknown) never sees that key.
    //
    // Shape of the copy, the same in all three loops (Companion is the factory-filled local,
    // also the record's +0x04):
    //   - Companion, when non-null: AddRef, then Inherit with the donor's companion (the Solar
    //     loop skips Inherit when the donor's companion is null).
    //   - Save the nickname.
    //   - Build a stack temp from the donor, copy the leaf fields into it, then run the base
    //     operator= from the temp into the record; the temp's destruction releases the
    //     companion it took from the donor.
    //   - Release the record's (donor) companion, then restore Companion and the nickname.
    // Deviation: the port runs the base operator= straight from the donor. That drops retail UB
    // (the temp's +0x04 is never initialised before Root::operator= releases it); the donor's
    // companion nets to +0 references either way.

    // LoadShips' value loop (062f2ae0). The donor lookup is ArchDB::Get(unsigned) inlined; no
    // donor -> the 'inherit' warning. Any other key goes to Ship::read, and on false to
    // SinglePlayer() with the result discarded.
    void ReadShipValues(INIReader& reader, Archetype::CShipArchetype* record, Archetype::ICliObj* companion)
    {
        while (reader.ReadValue())
        {
            if (!reader.IsValue("inherit"))
            {
                if (!record->Read(reader))
                    SinglePlayer();
                continue;
            }

            IDString donorID;
            donorID.m_ID = CreateID(reader.GetValueString());
            Archetype::CShipArchetype* donor = Archetype::g_ShipDB.Get(donorID.m_ID);
            if (donor == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: 'inherit' failed. couldn't find %s",
                      Archetype::g_ArchetypeSource, 0x649, donorID.GetString());
                continue;
            }

            IDString const savedNickname = record->m_Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                companion->Inherit(donor->m_Companion);
            }

            record->CEqObjArchetype::operator=(*donor);
            record->SetMsgIDPrefix(donor->GetStoredMsgIDPrefix().data);       // FUN_062fb910
            record->m_BayDoorAnim = donor->m_BayDoorAnim;              // +0xdc..+0x12c
            record->m_HPBaySurface = donor->m_HPBaySurface;
            record->m_HPBayExternal = donor->m_HPBayExternal;
            record->m_HPTractorSource = donor->m_HPTractorSource;
            record->m_IDsInfo1 = donor->m_IDsInfo1;
            record->m_IDsInfo2 = donor->m_IDsInfo2;
            record->m_IDsInfo3 = donor->m_IDsInfo3;
            record->m_ShipClass = donor->m_ShipClass;
            record->m_NumExhaustNozzles = donor->m_NumExhaustNozzles;
            record->m_HoldSize = donor->m_HoldSize;
            record->m_LinearDrag = donor->m_LinearDrag;
            record->m_AngularDragX = donor->m_AngularDragX;
            record->m_AngularDragY = donor->m_AngularDragY;
            record->m_AngularDragZ = donor->m_AngularDragZ;
            record->m_SteeringTorqueX = donor->m_SteeringTorqueX;
            record->m_SteeringTorqueY = donor->m_SteeringTorqueY;
            record->m_SteeringTorqueZ = donor->m_SteeringTorqueZ;
            record->m_NudgeForce = donor->m_NudgeForce;
            record->m_StrafeForce = donor->m_StrafeForce;
            record->m_StrafePowerUsage = donor->m_StrafePowerUsage;
            record->m_MaxBankAngle = donor->m_MaxBankAngle;
            // +0x130: retail copies through the temp (FUN_062fb1e0 / FUN_062fb2a0).
            record->m_LegalHps = donor->m_LegalHps;
            record->m_NanobotLimit = donor->m_NanobotLimit;
            record->m_ShieldBatteryLimit = donor->m_ShieldBatteryLimit;

            if (record->m_Companion != nullptr)
                record->m_Companion->Release();
            record->m_Companion = companion;
            record->m_Nickname = savedNickname;
        }
    }

    // LoadSolar's value loop (062f3705). The lookup is ArchDB::Get(ID_String) inlined; no warning
    // follows its miss dump.
    void ReadSolarValues(INIReader& reader, Archetype::CSolarArchetype* record, Archetype::ICliObj* companion)
    {
        while (reader.ReadValue())
        {
            if (!reader.IsValue("inherit"))
            {
                if (!record->Read(reader))
                    SinglePlayer();
                continue;
            }

            IDString donorID;
            donorID.m_ID = CreateID(reader.GetValueString());
            Archetype::CSolarArchetype* donor = Archetype::g_SolarDB.Get(donorID);
            if (donor == nullptr)
                continue;

            IDString const savedNickname = record->m_Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                if (donor->m_Companion != nullptr)
                    companion->Inherit(donor->m_Companion);
            }

            record->CEqObjArchetype::operator=(*donor);
            record->m_Destructible = donor->m_Destructible;          // +0x94..+0xa8
            record->m_SolarRadius = donor->m_SolarRadius;
            record->m_Toughness = donor->m_Toughness;
            record->m_OpenAnim = donor->m_OpenAnim;
            record->m_JumpOutHP = donor->m_JumpOutHP;
            record->m_Loadout = donor->m_Loadout;

            if (record->m_Companion != nullptr)
                record->m_Companion->Release();
            record->m_Nickname = savedNickname;
            record->m_Companion = companion;
        }
    }

    // LoadAsteroids' [Asteroid] / [AsteroidMine] value loop (062fa2c0). Lookup and miss as
    // LoadShips. Any other key goes to Asteroid::read with the result ignored (no SinglePlayer).
    void ReadAsteroidValues(INIReader& reader, Archetype::CAsteroidArchetype* record, Archetype::ICliObj* companion)
    {
        while (reader.ReadValue())
        {
            if (!reader.IsValue("inherit"))
            {
                record->Read(reader);
                continue;
            }

            IDString donorID;
            donorID.m_ID = CreateID(reader.GetValueString());
            Archetype::CAsteroidArchetype* donor = Archetype::g_AsteroidDB.Get(donorID.m_ID);
            if (donor == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: 'inherit' failed. couldn't find %s",
                      Archetype::g_ArchetypeSource, 0x125b, donorID.GetString());
                continue;
            }

            IDString const savedNickname = record->m_Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                companion->Inherit(donor->m_Companion);
            }

            record->CRootArchetype::operator=(*donor);
            record->m_DetectRadius = donor->m_DetectRadius;            // +0x5c..+0x64
            record->m_ExplosionOffset = donor->m_ExplosionOffset;
            record->m_RechargeTime = donor->m_RechargeTime;

            if (record->m_Companion != nullptr)
                record->m_Companion->Release();
            record->m_Nickname = savedNickname;
            record->m_Companion = companion;
        }
    }

    // [LOD] in every loader: the last inserted record's companion gets Lod(reader).
    void ApplyLODHeader(INIReader& reader, Archetype::CRootArchetype* current)
    {
        if (current == nullptr || current->m_Companion == nullptr)
            return;
        current->m_Companion->LOD(&reader);
    }
} // namespace

int __cdecl Archetype::LoadEquipment(char const* path, bool reload, ICliObjFactory* factory)
{
    // FUN_062f7c50. Returns the (motors + equipment) growth; the BEAM_ARCH handle is created at
    // the end even when the file did not open.
    unsigned saved = g_EquipmentDB.Size() + g_MotorDB.Size();

    INIReader reader;
    if (reader.Open(path, false))
    {
        CRootArchetype* current = nullptr;
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Motor"))
            {
                current = nullptr;
                LoadMotorSection(reader);
            }
            else if (reader.IsHeader("Explosion"))
            {
                current = nullptr;
                LoadExplosion(reader, reload);
            }
            else
            {
                EquipmentKind const* kind = MatchEquipmentKind(reader);
                if (kind != nullptr)
                {
                    ICliObj* companion = nullptr;
                    if (factory != nullptr)
                        factory->Create(kind->factoryTypeID, &companion);

                    CEquipmentArchetype* record = MakeEquipmentRecord(kind->factoryTypeID, companion);
                    ReadRootValues(reader, record);

                    // FUN_062fbbe0 with the literal "Equipment" for every section.
                    if (g_EquipmentDB.Insert(record, record->m_Nickname, "Equipment"))
                    {
                        BindInsertedRecord(record);
                        current = record;
                    }
                    else
                    {
                        // Only a reload redefines; no warning on a duplicate.
                        if (reload)
                            RedefineLiveRecord(g_EquipmentDB, record);
                        delete record;
                        current = nullptr;
                    }
                }
                else if (reader.IsHeader("LOD"))
                {
                    ApplyLODHeader(reader, current);
                }
            }
        }
    }

    CMunitionArchetype::LoadBeamArchIdx();
    return (int)(g_EquipmentDB.Size() + g_MotorDB.Size() - saved);
}

int __cdecl Archetype::LoadSolar(char const* path, bool reload, ICliObjFactory* factory)
{
    // FUN_062f35b0. Returns the Solar map growth (0 when the file does not open). Header order:
    // Solar, CollisionGroup, Explosion, LOD.
    unsigned saved = g_SolarDB.Size();

    INIReader reader;
    if (!reader.Open(path, false))
        return 0;

    SubObjectID::CollGroupIDMaker groupIDs;
    CSolarArchetype* current = nullptr;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Solar"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(2, &companion);

            CSolarArchetype* record = new CSolarArchetype(companion);              // inline ctor in retail
            groupIDs.Reset();
            ReadSolarValues(reader, record, companion);
            if (g_SolarDB.Insert(record, record->m_Nickname, "Solar"))
            {
                BindInsertedRecord(record);
                current = record;
            }
            else
            {
                // No reload test and no warning: a duplicate always redefines.
                RedefineLiveRecord(g_SolarDB, record);
                delete record;
                current = nullptr;
            }
        }
        else if (reader.IsHeader("CollisionGroup"))
        {
            // No SUBOBJ_ID_NONE test on the group id here, unlike Ships.
            if (current == nullptr)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", Archetype::g_ArchetypeSource, 0x780,
                      "Attempt to load a solar group into a solar that wasn't loaded.\n");
            }
            else
            {
                unsigned short const groupID = groupIDs.CreateGroupID();
                ReadCollisionGroup(reader, current, groupID);
            }
        }
        else if (reader.IsHeader("Explosion"))
        {
            LoadExplosion(reader, reload);
        }
        else if (reader.IsHeader("LOD"))
        {
            ApplyLODHeader(reader, current);
        }
    }

    return (int)(g_SolarDB.Size() - saved);
}

int __cdecl Archetype::LoadShips(char const* path, bool reload, ICliObjFactory* factory)
{
    // FUN_062f29d0. Returns the Ship map growth (0 when the file does not open). Header order:
    // Ship, CollisionGroup, LOD, Simple, Explosion.
    unsigned saved = g_ShipDB.Size();

    INIReader reader;
    if (!reader.Open(path, false))
        return 0;

    SubObjectID::CollGroupIDMaker groupIDs;
    CShipArchetype* current = nullptr;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Ship"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(3, &companion);

            CShipArchetype* record = new CShipArchetype(companion);
            groupIDs.Reset();
            ReadShipValues(reader, record, companion);
            if (g_ShipDB.Insert(record, record->m_Nickname, "Ship"))
            {
                BindInsertedRecord(record);
                current = record;
            }
            else
            {
                if (reload)
                    RedefineLiveRecord(g_ShipDB, record);
                else
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: [Ship] nickname = %s value is not unique. Aborted second version.",
                          Archetype::g_ArchetypeSource, 0x66b, record->m_Nickname.GetString());
                delete record;
                current = nullptr;
            }
        }
        else if (reader.IsHeader("CollisionGroup"))
        {
            // Skipped without a current ship; SUBOBJ_ID_NONE (the 16-bit counter wrapped) warns
            // instead of making a group.
            if (current != nullptr)
            {
                unsigned short const groupID = groupIDs.CreateGroupID();
                if (groupID == SUBOBJ_ID_NONE)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: [Ship] nickname = %s: Exceeds maximum collision group",
                          Archetype::g_ArchetypeSource, 0x67d, current->m_Nickname.GetString());
                }
                else
                    ReadCollisionGroup(reader, current, groupID);
            }
        }
        else if (reader.IsHeader("LOD"))
        {
            ApplyLODHeader(reader, current);
        }
        else if (reader.IsHeader("Simple"))
        {
            LoadSimpleSection(reader, reload, factory);
        }
        else if (reader.IsHeader("Explosion"))
        {
            LoadExplosion(reader, reload);
        }
    }

    return (int)(g_ShipDB.Size() - saved);
}

int __cdecl Archetype::LoadAsteroids(char const* path, ICliObjFactory* factory)
{
    unsigned savedAsteroids = g_AsteroidDB.Size();
    unsigned savedDynamic = g_DynamicAsteroidDB.Size();

    INIReader reader;
    if (!reader.Open(path, false))
        return 0;

    // FUN_062fa0d0. Any other header is skipped. A record not inserted is deleted, nothing else.
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Asteroid") || reader.IsHeader("AsteroidMine"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(4, &companion);

            CAsteroidArchetype* record = new CAsteroidArchetype(companion);        // inline ctor in retail
            ReadAsteroidValues(reader, record, companion);
            // "Asteroid" for both headers.
            if (g_AsteroidDB.Insert(record, record->m_Nickname, "Asteroid"))
                BindInsertedRecord(record);
            else
                delete record;
        }
        else if (reader.IsHeader("DynamicAsteroid"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(5, &companion);

            CDynamicAsteroidArchetype* record = new CDynamicAsteroidArchetype(companion);
            while (reader.ReadValue())                        // result ignored
                record->Read(reader);
            if (g_DynamicAsteroidDB.Insert(record, record->m_Nickname, "DynamicAsteroid"))
                BindInsertedRecord(record);
            else
                delete record;
        }
    }

    return (int)((g_AsteroidDB.Size() - savedAsteroids) +
                 (g_DynamicAsteroidDB.Size() - savedDynamic));
}

int __cdecl Archetype::LoadSimples(char const* path, bool reload, ICliObjFactory* factory)
{
    // FUN_062f1000. Returns the Simple map growth; anything but [Simple] / [Explosion] is
    // skipped.
    unsigned saved = g_SimpleDB.Size();

    INIReader reader;
    if (reader.Open(path, false))
    {
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Simple"))
                LoadSimpleSection(reader, reload, factory);
            else if (reader.IsHeader("Explosion"))
                LoadExplosion(reader, reload);
        }
    }

    return (int)(g_SimpleDB.Size() - saved);
}

bool __cdecl Archetype::LoadExplosion(INIReader& reader, bool reload)
{
    // FUN_0630bd60. Only the first "nickname" counts (no zero test on the id); the record is
    // the map node's value whether or not the key was new. An existing key under reload is
    // reset. Every other key, once a record is held, goes to Explosion::read (result ignored).
    Explosion* live = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("nickname"))
        {
            if (live != nullptr)
                continue;

            IDString recordNickname;
            recordNickname.m_ID = CreateID(reader.GetValueString());
            std::pair<std::map<unsigned, Explosion>::iterator, bool> inserted =
                g_ExplosionDB.insert(std::pair<unsigned const, Explosion>(
                    recordNickname.m_ID, Explosion(recordNickname)));
            live = &inserted.first->second;

            if (!inserted.second && reload)
            {
                live->Reset();
                live->m_Nickname = recordNickname;
            }
        }
        else if (live != nullptr)
        {
            live->Read(reader);
        }
    }

    return live != nullptr;
}

void __cdecl Archetype::Free()
{
    // FUN_062fa980, then FUN_062facf0, FUN_062fabb0 and FUN_062fae00. The explosion map is left
    // to FreeExplosions.
    g_SolarDB.ForEach(FreeSolarRecord);
    g_SolarDB.Clear();
    g_ShipDB.ForEach(FreeShipRecord);
    g_ShipDB.Clear();
    g_EquipmentDB.ForEach(FreeEquipmentRecord);
    g_EquipmentDB.Clear();
    g_MotorDB.ForEach(FreeMotorRecord);
    g_MotorDB.Clear();
    CMunitionArchetype::FreeBeamArchIdx();
    g_SimpleDB.ForEach(FreeSimpleRecord);
    g_SimpleDB.Clear();
    g_AsteroidDB.ForEach(FreeAsteroidRecord);
    g_DynamicAsteroidDB.ForEach(FreeDynamicAsteroidRecord);
    g_AsteroidDB.Clear();
    g_DynamicAsteroidDB.Clear();
}

void __cdecl Archetype::FreeExplosions()
{
    // FUN_0630c080 (DAT_063fcf3c).
    g_ExplosionDB.clear();
}
