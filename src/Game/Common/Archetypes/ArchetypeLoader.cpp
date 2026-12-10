// Loaders for the archetype tables: the INI sections for simples, solars, ships, equipment,
// asteroids, explosions and the rest, and the teardown of each map.
//
// Each Load* creates the archetype records through the client companion factory and inserts them
// into the maps declared in Archetype.h (namespace Archetype); Free releases them.
//
// Retail: Common.dll, Common\Archetype.cpp (LoadSimples through Free and the map teardowns;
// LoadExplosion and FreeExplosions).

#include "Common/Archetype.h"
#include "Common/AsteroidArchetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/Explosion.h"
#include "ArchetypeInternal.h"
#include "Common/ICliObjFactory.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"

#include <map>
#include <utility>

// Types and helpers local to this file.
namespace
{
    // LoadEquipment's equipment sections, in the original's IsHeader order. FactoryTypeID is the
    // ICliObjFactory kind of each branch and also the record's GetClassType() value.
    struct EquipmentKind
    {
        char const* Name;
        int FactoryTypeID;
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
            if (reader.IsHeader(g_EquipmentKinds[index].Name))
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

    // The plain value loop of LoadEquipment and LoadSimpleSection: Read() for every key, and on
    // false SinglePlayer() with its result discarded. CEquipmentArchetype::Read handles "inherit"
    // itself and [Simple] has none. Ships, solars and asteroids use their own loops below; the
    // dynamic asteroid loop ignores Read()'s result.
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
        if (record->Companion != nullptr)
            record->Companion->Bind(record);
    }

    // Logs a section the insert refused for its missing nickname: it has no live record to
    // redefine and is left out.
    void LogSectionWithoutNickname(INIReader& reader, char const* sectionName)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: [%s] has no nickname; the section is left out\n",
              Archetype::g_ArchetypeSource, __LINE__, reader.GetFileName(), sectionName);
    }

    // Duplicate tail: the live record with the same nickname is redefined from the new one. A
    // section without a nickname, which the insert refused, has no live record.
    template <typename T>
    void RedefineLiveRecord(INIReader& reader, Archetype::ArchDB<T>& db, T* record,
                            char const* sectionName)
    {
        T* live = db.Find(record->Nickname.ID);
        if (live == nullptr)
        {
            LogSectionWithoutNickname(reader, sectionName);
            return;
        }
        live->Redefine(*record);
    }

    // [Motor] in LoadEquipment: Read() results ignored, then the insert into g_MotorDB. Not
    // inserted: there is no reload test -- the live motor is redefined and the new one freed.
    void LoadMotorSection(INIReader& reader)
    {
        Archetype::MotorData* record = new Archetype::MotorData();
        while (reader.ReadValue())
            record->Read(reader);

        if (Archetype::g_MotorDB.Insert(record, record->Nickname, "Motor"))
            return;

        RedefineLiveRecord(reader, Archetype::g_MotorDB, record, "Motor");
        delete record;
    }

    // The [Simple] section shared by LoadSimples and LoadShips: companion kind 0, insert into
    // g_SimpleDB. Not inserted: reload redefines the live record and answers true, otherwise a
    // warning and false; the new record is deleted either way.
    // Retail: 0x062f0dc0
    bool LoadSimpleSection(INIReader& reader, bool reload, Archetype::ICliObjFactory* factory)
    {
        Archetype::ICliObj* companion = nullptr;
        if (factory != nullptr)
            factory->Create(0, &companion);
        Archetype::CRootArchetype* record = new Archetype::CRootArchetype(companion);

        ReadRootValues(reader, record);

        if (Archetype::g_SimpleDB.Insert(record, record->Nickname, "Simple"))
        {
            BindInsertedRecord(record);
            return true;
        }

        bool result = false;
        if (reload)
        {
            RedefineLiveRecord(reader, Archetype::g_SimpleDB, record, "Simple");
            result = true;
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: [Simple] nickname = %s value is not unique. Aborted second version.",
                  Archetype::g_ArchetypeSource, 0x364, record->Nickname.GetString());
        }
        delete record;
        return result;
    }

    // Archetype::Free's per-record teardown for every map of CRootArchetype records: release
    // while still loaded, counting the turns; a non-zero count is dumped with the nickname; then
    // delete.
    void FreeRootRecord(Archetype::CRootArchetype* record, char const* format, int line)
    {
        if (record == nullptr)
            return;

        int dangling = 0;
        if (record->EngineIndex != -1)
        {
            do
            {
                record->Release();
                ++dangling;
            } while (record->EngineIndex != -1);

            if (dangling != 0)
                g_Fdump(FDUMP_WARNING, format, Archetype::g_ArchetypeSource, line, record->Nickname.GetString(), dangling);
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
        // The format has %x for the nickname string (and no newline), as in the original.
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

    // Retail: 0x062fabb0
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

    // Every non-null MotorData is released with plain operator delete (MotorData
    // has a trivial destructor), then the map is emptied.
    // Retail: 0x062facf0
    void FreeMotorRecord(Archetype::MotorData* entry)
    {
        delete entry;
    }

    // The "inherit =" donor copy is inline in the [Ship], [Solar] and [Asteroid] value loops.
    // Each loop tests "inherit" before handing the line to Read(), so Read() (and the
    // companion's Read) never sees that key.
    //
    // Shape of the copy, the same in all three loops (companion is the factory-filled local,
    // also the record's Companion):
    //   - Companion, when non-null: AddRef, then Inherit with the donor's companion (the Solar
    //     loop skips Inherit when the donor's companion is null).
    //   - Save the nickname.
    //   - Build a stack temp from the donor, copy the leaf fields into it, then run the base
    //     operator= from the temp into the record; the temp's destruction releases the
    //     companion it took from the donor.
    //   - Release the record's (donor) companion, then restore Companion and the nickname.
    // Here the base operator= runs straight from the donor: the original's temp has an
    // uninitialised companion that CRootArchetype::operator= releases. The donor's companion
    // nets to +0 references either way.

    // LoadShips' value loop. The donor lookup is ArchDB::Get(unsigned); no donor -> the
    // 'inherit' warning. Any other key goes to CShipArchetype::Read, and on false to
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
            donorID.ID = CreateID(reader.GetValueString());
            Archetype::CShipArchetype* donor = Archetype::g_ShipDB.Get(donorID.ID);
            if (donor == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: 'inherit' failed. couldn't find %s",
                      Archetype::g_ArchetypeSource, 0x649, donorID.GetString());
                continue;
            }

            IDString const savedNickname = record->Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                companion->Inherit(donor->Companion);
            }

            record->CEqObjArchetype::operator=(*donor);
            record->SetMsgIDPrefix(donor->GetStoredMsgIDPrefix().Data);
            record->BayDoorAnim = donor->BayDoorAnim;
            record->HPBaySurface = donor->HPBaySurface;
            record->HPBayExternal = donor->HPBayExternal;
            record->HPTractorSource = donor->HPTractorSource;
            record->IDsInfo1 = donor->IDsInfo1;
            record->IDsInfo2 = donor->IDsInfo2;
            record->IDsInfo3 = donor->IDsInfo3;
            record->ShipClass = donor->ShipClass;
            record->NumExhaustNozzles = donor->NumExhaustNozzles;
            record->HoldSize = donor->HoldSize;
            record->LinearDrag = donor->LinearDrag;
            record->AngularDragX = donor->AngularDragX;
            record->AngularDragY = donor->AngularDragY;
            record->AngularDragZ = donor->AngularDragZ;
            record->SteeringTorqueX = donor->SteeringTorqueX;
            record->SteeringTorqueY = donor->SteeringTorqueY;
            record->SteeringTorqueZ = donor->SteeringTorqueZ;
            record->NudgeForce = donor->NudgeForce;
            record->StrafeForce = donor->StrafeForce;
            record->StrafePowerUsage = donor->StrafePowerUsage;
            record->MaxBankAngle = donor->MaxBankAngle;
            // The original copies LegalHps through the temp.
            record->LegalHps = donor->LegalHps;
            record->NanobotLimit = donor->NanobotLimit;
            record->ShieldBatteryLimit = donor->ShieldBatteryLimit;

            if (record->Companion != nullptr)
                record->Companion->Release();
            record->Companion = companion;
            record->Nickname = savedNickname;
        }
    }

    // LoadSolar's value loop. The lookup is ArchDB::Get(IDString const&); no warning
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
            donorID.ID = CreateID(reader.GetValueString());
            Archetype::CSolarArchetype* donor = Archetype::g_SolarDB.Get(donorID);
            if (donor == nullptr)
                continue;

            IDString const savedNickname = record->Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                if (donor->Companion != nullptr)
                    companion->Inherit(donor->Companion);
            }

            record->CEqObjArchetype::operator=(*donor);
            record->Destructible = donor->Destructible;
            record->SolarRadius = donor->SolarRadius;
            record->Toughness = donor->Toughness;
            record->OpenAnim = donor->OpenAnim;
            record->JumpOutHP = donor->JumpOutHP;
            record->Loadout = donor->Loadout;

            if (record->Companion != nullptr)
                record->Companion->Release();
            record->Nickname = savedNickname;
            record->Companion = companion;
        }
    }

    // LoadAsteroids' [Asteroid] / [AsteroidMine] value loop. Lookup and miss as LoadShips. Any
    // other key goes to CAsteroidArchetype::Read with the result ignored (no SinglePlayer).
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
            donorID.ID = CreateID(reader.GetValueString());
            Archetype::CAsteroidArchetype* donor = Archetype::g_AsteroidDB.Get(donorID.ID);
            if (donor == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: 'inherit' failed. couldn't find %s",
                      Archetype::g_ArchetypeSource, 0x125b, donorID.GetString());
                continue;
            }

            IDString const savedNickname = record->Nickname;
            if (companion != nullptr)
            {
                companion->AddRef();
                companion->Inherit(donor->Companion);
            }

            record->CRootArchetype::operator=(*donor);
            record->DetectRadius = donor->DetectRadius;
            record->ExplosionOffset = donor->ExplosionOffset;
            record->RechargeTime = donor->RechargeTime;

            if (record->Companion != nullptr)
                record->Companion->Release();
            record->Nickname = savedNickname;
            record->Companion = companion;
        }
    }

    // [LOD] in every loader: the last inserted record's companion gets ReadLODSection(reader).
    void ApplyLODHeader(INIReader& reader, Archetype::CRootArchetype* current)
    {
        if (current == nullptr || current->Companion == nullptr)
            return;
        current->Companion->ReadLODSection(&reader);
    }
} // namespace

// Retail: 0x062f7c50
int __cdecl Archetype::LoadEquipment(char const* path, bool reload, ICliObjFactory* factory)
{
    // Returns the (motors + equipment) growth; the BEAM_ARCH handle is created at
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
                        factory->Create(kind->FactoryTypeID, &companion);

                    CEquipmentArchetype* record = MakeEquipmentRecord(kind->FactoryTypeID, companion);
                    ReadRootValues(reader, record);

                    // The kind name "Equipment" for every section.
                    if (g_EquipmentDB.Insert(record, record->Nickname, "Equipment"))
                    {
                        BindInsertedRecord(record);
                        current = record;
                    }
                    else
                    {
                        // Only a reload redefines; no warning on a duplicate.
                        if (reload)
                            RedefineLiveRecord(reader, g_EquipmentDB, record, kind->Name);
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

// Retail: 0x062f35b0
int __cdecl Archetype::LoadSolar(char const* path, bool reload, ICliObjFactory* factory)
{
    // Returns the Solar map growth (0 when the file does not open). Header order:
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

            CSolarArchetype* record = new CSolarArchetype(companion);              // inlined in the original
            groupIDs.Reset();
            ReadSolarValues(reader, record, companion);
            if (g_SolarDB.Insert(record, record->Nickname, "Solar"))
            {
                BindInsertedRecord(record);
                current = record;
            }
            else
            {
                // No reload test and no warning: a duplicate always redefines.
                RedefineLiveRecord(reader, g_SolarDB, record, "Solar");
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

// Retail: 0x062f29d0
int __cdecl Archetype::LoadShips(char const* path, bool reload, ICliObjFactory* factory)
{
    // Returns the Ship map growth (0 when the file does not open). Header order:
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
            if (g_ShipDB.Insert(record, record->Nickname, "Ship"))
            {
                BindInsertedRecord(record);
                current = record;
            }
            else
            {
                if (reload)
                    RedefineLiveRecord(reader, g_ShipDB, record, "Ship");
                else
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: [Ship] nickname = %s value is not unique. Aborted second version.",
                          Archetype::g_ArchetypeSource, 0x66b, record->Nickname.GetString());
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
                          Archetype::g_ArchetypeSource, 0x67d, current->Nickname.GetString());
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

// Retail: 0x062fa0d0
int __cdecl Archetype::LoadAsteroids(char const* path, ICliObjFactory* factory)
{
    unsigned savedAsteroids = g_AsteroidDB.Size();
    unsigned savedDynamic = g_DynamicAsteroidDB.Size();

    INIReader reader;
    if (!reader.Open(path, false))
        return 0;

    // Any other header is skipped. A record not inserted is deleted, nothing else.
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Asteroid") || reader.IsHeader("AsteroidMine"))
        {
            ICliObj* companion = nullptr;
            if (factory != nullptr)
                factory->Create(4, &companion);

            CAsteroidArchetype* record = new CAsteroidArchetype(companion);        // inlined in the original
            ReadAsteroidValues(reader, record, companion);
            // "Asteroid" for both headers.
            if (g_AsteroidDB.Insert(record, record->Nickname, "Asteroid"))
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
            if (g_DynamicAsteroidDB.Insert(record, record->Nickname, "DynamicAsteroid"))
                BindInsertedRecord(record);
            else
                delete record;
        }
    }

    return (int)((g_AsteroidDB.Size() - savedAsteroids) +
                 (g_DynamicAsteroidDB.Size() - savedDynamic));
}

// Retail: 0x062f1000
int __cdecl Archetype::LoadSimples(char const* path, bool reload, ICliObjFactory* factory)
{
    // Returns the Simple map growth; anything but [Simple] / [Explosion] is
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

// Retail: 0x0630bd60
bool __cdecl Archetype::LoadExplosion(INIReader& reader, bool reload)
{
    // Only the first "nickname" counts (no zero test on the id); the record is the map's value
    // whether or not the key was new. An existing key under reload is reset. Every other key,
    // once a record is held, goes to Explosion::Read (result ignored).
    Explosion* live = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("nickname"))
        {
            if (live != nullptr)
                continue;

            IDString recordNickname;
            recordNickname.ID = CreateID(reader.GetValueString());
            std::pair<std::map<unsigned, Explosion>::iterator, bool> inserted =
                g_ExplosionDB.insert(std::pair<unsigned const, Explosion>(
                    recordNickname.ID, Explosion(recordNickname)));
            live = &inserted.first->second;

            if (!inserted.second && reload)
            {
                live->Reset();
                live->Nickname = recordNickname;
            }
        }
        else if (live != nullptr)
        {
            live->Read(reader);
        }
    }

    return live != nullptr;
}

// Retail: 0x062fa980
void __cdecl Archetype::Free()
{
    // The explosion map is left to FreeExplosions.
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

// Retail: 0x0630c080
void __cdecl Archetype::FreeExplosions()
{
    g_ExplosionDB.clear();
}
