// The character-file family: the parser that reads a saved character into the slot's record
// container, the login-scan and post-save wrappers around it, the save wrappers, the serializer
// they end in (SerializeToFile and its helpers), and the record-to-live-slot copy that
// CharacterSelect runs.
//
// Retail: Server.dll, Server\PlayerDB.cpp, class PlayerData.

#include "Common/PubAI.h"
#include "Server/Pub.h"
#include "Common/RemotePhysics.h"
#include "Server/Controller.h"
#include "Server/PlayerData.h"
#include "SaveGame.h"        // FLS1, account paths, last saved path
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Object.h"         // SubObjectID::EquipIdMaker
#include "Common/Loadout.h"           // Loadout::ReadEquipLine / ReadCargoLine
#include "Common/INIReader.h"             // INI_Reader, StringAlloc, RefreshLoadingProgress
#include "Common/CmnMisc.h"            // HexToWide, safe_strcpy
#include "Common/FLIDMaker.h"              // CreateID, MakeLocationID, ID_String
#include "Common/Csys.h"            // EulerMatrix
#include "Common/Reputation.h"      // Reputation::*
#include "Common/NewCharDB.h"         // NewChar::TheDB
#include "Server/IServerTypes.h"    // SCreateCharacterInfo
#include "DACOM/DACOM.h"                  // FDUMP
#include "RPC/IClient.h"            // IClient slots 91 / 92 / 97 / 98
#include "Port/MsvcrtCompat.h"          // MsvcrtAtoi (retail MSVCRT.DLL atoi wraps)
#include "ServerInternal.h"
#include "Space/SrvGameObject.h" // Server_LookupLiveObject, CSrvGameObject (SerializeToFile)
#include "Resources/StringIDs.h"
#include "Common/RichText.h"

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cwchar>
#include <ctime>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The character-file entry points of Server.dll: PlayerData members, declared in
// PlayerData.h. Server-internal, not exported. One port per retail function:
//
//   FUN_06d47120  PlayerData::LoadSaveRecord       the character-file parser
//   FUN_06d48d50  PlayerData::LoadSavedCharacter   login scan: one file -> record
//   FUN_06d4b5a0  PlayerData::ReloadSavedCharacter the post-save reload
//   FUN_06d4c800  PlayerData::SaveGame             named save / "SaveXXXX" search
//   FUN_06d4c600  PlayerData::MissionSave          save + copy to AutoSave.fl
//   FUN_06d4c430  PlayerData::AutoSave             the autosave
//   FUN_06d4c5f0  PlayerData::SkipNextAutosave     the one-shot skip latch
//   FUN_06d4b790  PlayerData::create_new_character   new-character template expansion
//   FUN_06d4a5d0  PlayerData::SelectCharacter      head + MP front (PlayerData.cpp)
//                 PlayerData::LoadSelectedCharacter its tail (.text:06d4aa85 ..)
//                 PlayerData::ApplySavedCharacter  its record -> slot copy
//   FUN_06d4b520  PlayerData::SendVisitedState     IClient +0x170
//   FUN_06d50740  PlayerData::SendMissionLog       IClient +0x184 (+ FUN_06d50850)
//                 (.text:06d4ac77 .. .text:06d4b089)
//
// The writer they all end in is PlayerData::SerializeToFile (retail FUN_06d4ccd0), below,
// after PlayerData::SkipNextAutosave.

// Retail never parses onto the live slot: it parses into the 0x398-byte record in the
// map at PlayerData+0x50 (PlayerData::SavedCharacter), keyed by file name, and
// CharacterSelect copies that record onto the slot later.
//
// FUN_06d4a5d0's head and MP-only front (.text:06d4a652 .. .text:06d4aa85) are
// PlayerData::SelectCharacter (PlayerData.cpp); its tail is
// PlayerData::LoadSelectedCharacter below.
// Helpers local to this file.
namespace {

// .rdata:06d6b280 -- the __FILE__ every FDUMP in this family passes.
char const* const g_PlayerDBSource = "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp";

// ---------------------------------------------------------------------------
// FUN_06d03cf0. Every caller stores the result as a TString length.
// ---------------------------------------------------------------------------
unsigned int CopyBoundedString(char* dst, unsigned int size, char const* src) {
    if (src == nullptr)
        return 0;
    unsigned int length = (unsigned int)strlen(src);
    if (!(length < size))
        length = size - 1;
    memcpy(dst, src, length);
    dst[length] = '\0';
    return length;
}

// CSaveFileBuffer (a SaveGame with a closing destructor) and SaveGame's methods
// (FUN_06d48960 ReadTail, FUN_06d48b60 Encode) are in SaveGame.h/.cpp.

} // namespace

// Types and helpers local to this file.
namespace {

// The {Costume*, CostumeDescriptions const*} pair FUN_06d47120 keeps on its frame for
// each of its two costumes (record+0x2d4, record+0x32c).
struct CostumeTarget {
    Costume* m_Target;
    CostumeDescriptions const* m_Descriptions;

    // FUN_06d48c80.
    unsigned int FindPartID(int typeID, char const* name, char const* file) const;

    // FUN_06d48cd0.
    unsigned int FindAccessoryID(char const* name, char const* file) const;
};

// ---------------------------------------------------------------------------
// FUN_06d48c80 (thiscall on CostumeTarget). A miss or a part whose Id is 0 both
// warn and return 0.
// ---------------------------------------------------------------------------
unsigned int CostumeTarget::FindPartID(int typeID, char const* name, char const* file) const {
    unsigned int id = 0;
    Bodypart const* part = m_Descriptions->FindBodypart(typeID, name);
    if (part != nullptr)
        id = part->m_ID;
    if (id == 0) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid costume part (%s) in (%s)\n",
              g_PlayerDBSource, 0x25a, name, file);
    }
    return id;
}

// ---------------------------------------------------------------------------
// FUN_06d48cd0 (thiscall on CostumeTarget). Same shape over find_accessory.
// ---------------------------------------------------------------------------
unsigned int CostumeTarget::FindAccessoryID(char const* name, char const* file) const {
    unsigned int id = 0;
    Accessory const* accessory = m_Descriptions->FindAccessory(name);
    if (accessory != nullptr)
        id = accessory->m_ID;
    if (id == 0) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid accessory (%s) in character (%s)\n",
              g_PlayerDBSource, 0x263, name, file);
    }
    return id;
}

// ---------------------------------------------------------------------------
// FUN_06d4ca60. One `log` line back into a FmtStr -- the inverse of the writer
// FUN_06d4cc20 ("%u, %u" then ", %u, %u, %u" per Val, recursing for tag 0x21).
// ---------------------------------------------------------------------------
FmtStr ReadMissionLogEntry(INIReader& reader, unsigned int& index) {
    unsigned int const madLibID = (unsigned int)reader.GetValueInt(index++);
    int const count = reader.GetValueInt(index++);

    FmtStr local;
    local.BeginMadLib(madLibID);
    local.EndMadLib();

    for (int i = 0; i < count; ++i) {
        int const data = reader.GetValueInt(index++);
        int const tag = reader.GetValueInt(index++);
        unsigned char const flags = (unsigned char)reader.GetValueInt(index++);
        void* dataPointer = reinterpret_cast<void*>((intptr_t)data);
        if ((short)tag == 0x21) {
            // operator new(0x18); the Val below owns it (FmtStr::Val::~Val deletes a
            // tag-0x21 subtree).
            dataPointer = new FmtStr(ReadMissionLogEntry(reader, index));
        }
        FmtStr::Val* node = new FmtStr::Val((unsigned short)tag, dataPointer, flags);
        local.Append(node);
    }
    return FmtStr(local);
}

// ---------------------------------------------------------------------------
// The Reputation::RepGroupCB FUN_06d47120 builds on its frame for `group` /
// `initial_rep`: +0x04 the record, +0x08 the player's own group id. Execute is
// LAB_06d46f10: a feeling of 1.0 or more (or unordered) is stored as 0.95f.
// ---------------------------------------------------------------------------
struct CRepGroupRelationsCB : public ::Reputation::CRepGroupCB {
private:
    PlayerData::SavedCharacter* m_Record;
    unsigned int m_GroupID;

public:
    void SetRecord(PlayerData::SavedCharacter* value) { m_Record = value; }
    void SetGroupID(unsigned int value) { m_GroupID = value; }

    char Execute(unsigned const* otherGroupID) override {
        float feeling = 0.0f;
        ::Reputation::GetFeelingsTowards(*otherGroupID, m_GroupID, feeling);
        if (!(feeling < 1.0))
            feeling = 0.95f;
        ::Reputation::Relation entry;
        entry.groupID = *otherGroupID;
        entry.feeling = feeling;
        m_Record->relations.push_back(entry);
        return 1;
    }
};

// TString<16> from an INI string, the way every rep-group key builds it.
FixedString<16> MakeGroupName(char const* text) {
    FixedString<16> name;
    name.Clear();
    if (text != nullptr)
        name.length = CopyBoundedString(name.data, 0x10, text);
    return name;
}

// The costume keys, one call per costume (com_ costume on the suffix, base costume on
// the whole name). Retail compares inline with the terminator counted: an exact,
// case-sensitive match, unlike the INI is_value keys. False when nothing matched.
bool LoadCostumeKey(INIReader& reader, CostumeTarget const& holder, char const* suffix,
                    char const* file) {
    if (strcmp(suffix, "body") == 0) {
        holder.m_Target->m_PartIDs[1] =
            holder.FindPartID(0, reader.GetValueString(), file);
        return true;
    }
    if (strcmp(suffix, "head") == 0) {
        holder.m_Target->m_PartIDs[0] =
            holder.FindPartID(1, reader.GetValueString(), file);
        return true;
    }
    if (strcmp(suffix, "lefthand") == 0) {
        holder.m_Target->m_PartIDs[2] =
            holder.FindPartID(2, reader.GetValueString(), file);
        return true;
    }
    if (strcmp(suffix, "righthand") == 0) {
        holder.m_Target->m_PartIDs[3] =
            holder.FindPartID(3, reader.GetValueString(), file);
        return true;
    }
    if (strcmp(suffix, "hair") == 0) {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: hair is no longer a valid bodypart in character (%s)\n",
              g_PlayerDBSource, 0x286, file);
        return true;
    }
    if (strcmp(suffix, "accessory") == 0) {
        unsigned int const id =
            holder.FindAccessoryID(reader.GetValueString(), file);
        holder.m_Target->AddAccessory(id); // FUN_06d48940; an id of 0 (the miss above) is appended too
        return true;
    }
    if (strcmp(suffix, "costume") == 0) {
        holder.m_Descriptions->GetCostume(reader.GetValueString(), *holder.m_Target);
        return true;
    }
    return false;
}

// `equip` / `base_equip` / `cargo` / `base_cargo`: the read result is ignored, and the
// id comes from the record's EquipIdMaker (record+0x360).
void LoadEquipKey(INIReader& reader, PlayerData::SavedCharacter& record,
                  EquipDescList& list, bool cargo) {
    list.Add(EquipDesc());
    EquipDesc& item = list.Back();
    if (cargo)
        Loadout::ReadCargoLine(reader, item);
    else
        Loadout::ReadEquipLine(reader, item);
    item.SetID(record.equipIDMaker.CreateEquipID());
}

// `collision_group` / `base_collision_group`.
void LoadCollisionGroupKey(INIReader& reader, PlayerData::SavedCharacter& record,
                           std::list<CollisionGroupDesc>& groups, int lineNotFound,
                           int lineBeforeShip) {
    CacheString name;
    name.m_Value = StringAlloc(reader.GetValueString(0), false);
    if (record.shipArchetype == 0) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: collision_group %s specified BEFORE ship. Skipping.",
              g_PlayerDBSource, lineBeforeShip, name.m_Value);
        return;
    }
    // No null test on GetShip.
    Archetype::CShipArchetype const* ship = Archetype::GetShip(record.shipArchetype);
    Archetype::CollisionGroup const* group = ship->GetGroupByName(name);
    if (group == nullptr) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: collision_group(%s) not found on ship(%s). Skipping.",
              g_PlayerDBSource, lineNotFound, name.m_Value, ship->m_Nickname.GetString());
        return;
    }
    // Only an existing node is updated; no match adds nothing.
    for (std::list<CollisionGroupDesc>::iterator it = groups.begin(); it != groups.end(); ++it) {
        if (it->id == group->id) {
            it->health = (float)reader.GetValueFloat(1);
            return;
        }
    }
}

} // namespace

// The account directory name: FUN_06d46370's "%02x-%08x" hash in MP, the
// narrowed wide account name in SP (wcstombs(out, m_AccountName, 0x104)).
void PlayerData::BuildAccountDirName(char* out) const {
    if (IsMPServer()) {
        Server_AccountDirName(out, m_AccountName);
    } else {
        out[0] = '\0';
        wcstombs(out, m_AccountName, 0x104);
    }
}

// .text:06d4ce2b / .text:06d4b64a / .text:06d4c8f9 -- <accts>\<account dir>.
void PlayerData::BuildAccountDir(char* out) const {
    char accountDirName[0x104];
    BuildAccountDirName(accountDirName);
    _makepath(out, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);
}

// ===========================================================================
// PlayerData::LoadSaveRecord -- retail FUN_06d47120, thiscall on the PlayerData.
// ===========================================================================
bool PlayerData::LoadSaveRecord(char const* path, PlayerData::SavedCharacter& record) {
    (void)*this; // only forwarded as the log reader's unused ECX

    bool sawPlayer = false;
    CSaveFileBuffer buffer;
    INIReader reader;

    buffer.m_File = fopen(path, "rt");
    if (buffer.m_File == nullptr)
        return false;
    char magic[4] = { 0, 0, 0, 0 };
    fread(magic, 1, 4, buffer.m_File);
    if (memcmp(magic, g_Server_FLS1Magic, 4) == 0) {
        // Encrypted: reopen binary, read from offset 4, decode in place.
        fclose(buffer.m_File);
        buffer.m_File = fopen(path, "rb");
        if (buffer.m_File == nullptr)
            return false;
        buffer.ReadTail(4);
        buffer.Encode();
    } else if (memcmp(magic, "FLSG", 4) == 0) {
        // .rdata:06d6b304: refused; ~CSaveFileBuffer closes the file.
        return false;
    } else {
        // Plain text.
        buffer.ReadTail(0);
    }

    reader.OpenMemory(buffer.m_Contents.c_str(),
                       (unsigned int)buffer.m_Contents.size());

    CostumeTarget comCostume = { &record.comCostume, nullptr };
    CostumeTarget baseCostume = { &record.baseCostume, nullptr };

    while (reader.ReadHeader()) {
        RefreshLoadingProgress();
        int commentDepth = 0;
        if (!reader.IsHeader("Player"))
            continue;

        // ---- per-[Player] reset ----------------------------------------------
        record.position = {0.0f, 0.0f, 0.0f};
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                record.orientation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        sawPlayer = true;
        record.systemID = 0;
        record.baseID = 0;
        record.locationID = 0;             // +0x27c (last_base) is NOT reset
        record.description = L"";
        record.descripStrID = 0;
        record.money = 0x7b0;
        record.interfaceValue = 3;
        comCostume.m_Descriptions = GetCostumeDescriptions();
        baseCostume.m_Descriptions = GetCostumeDescriptions();
        record.weaponGroups.clear();
        record.visits.clear();

        while (reader.ReadValue()) {
            // Block comments; the depth test is signed.
            if (reader.IsValue("/*"))
                ++commentDepth;
            else if (reader.IsValue("*/"))
                --commentDepth;
            if (commentDepth > 0)
                continue;

            if (reader.IsValue("name")) {
                wchar_t wide[0x400];
                HexToWide(reader.GetValueString(), wide);
                record.name.assign(wide, wcslen(wide));
                continue;
            }
            if (reader.IsValue("description")) {
                wchar_t wide[0x400];
                HexToWide(reader.GetValueString(), wide);
                record.description.assign(wide, wcslen(wide));
                continue;
            }
            if (reader.IsValue("descrip_strid")) {
                record.descripStrID = (unsigned int)reader.GetValueInt(0);
                continue;
            }
            if (reader.IsValue("tstamp")) {
                if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1)) {
                    record.timestampHigh = 0;
                    record.timestampLow = 0;
                } else {
                    record.timestampHigh = (unsigned int)reader.GetValueInt(0);
                    record.timestampLow = (unsigned int)reader.GetValueInt(1);
                }
                continue;
            }
            if (reader.IsValue("ship_archetype")) {
                // MSVCRT.DLL atoi wraps mod 2^32, so a hash id above INT_MAX
                // round-trips; the UCRT atoi would clamp it to 0x7fffffff.
                record.shipArchetype =
                    (unsigned int)MsvcrtAtoi(reader.GetValueString());
                if (record.shipArchetype == 0) {
                    IDString nickname;
                    nickname.m_ID = CreateID(reader.GetValueString());
                    record.shipArchetype = Archetype::GetShipID(nickname);
                }
                // No null test on GetShip.
                Archetype::CShipArchetype const* ship = Archetype::GetShip(record.shipArchetype);
                ship->GetUndamagedCollisionGroupList(record.collisionGroups);
                ship->GetUndamagedCollisionGroupList(record.baseCollisionGroups);
                continue;
            }
            if (reader.IsValue("system")) {
                record.systemID = Universe::GetSystemID(reader.GetValueString());
                if (record.systemID != 0)
                    continue;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: game (%s) has invalid system name (%s) in player file (%s)\n",
                      g_PlayerDBSource, 0x376, reader.GetFileName(),
                      reader.GetValueString(), path);
                continue;
            }
            if (reader.IsValue("base")) {
                record.baseID = Universe::GetBaseID(reader.GetValueString());
                if (record.baseID != 0)
                    continue;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: game (%s) has invalid base name (%s) in player file (%s)\n",
                      g_PlayerDBSource, 0x37e, reader.GetFileName(),
                      reader.GetValueString(), path);
                continue;
            }
            if (reader.IsValue("last_base")) {
                record.lastBaseID = Universe::GetBaseID(reader.GetValueString());
                if (record.lastBaseID != 0)
                    continue;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: game (%s) has invalid last_base name (%s) in player file (%s)\n",
                      g_PlayerDBSource, 0x386, reader.GetFileName(),
                      reader.GetValueString(), path);
                continue;
            }
            if (reader.IsValue("location")) {
                record.locationID = (unsigned int)reader.GetValueInt(0);
                continue;
            }
            if (reader.IsValue("rank")) {
                record.rank = (unsigned int)reader.GetValueInt(0);
                continue;
            }
            if (reader.IsValue("group") || reader.IsValue("initial_rep")) {
                // Rebuild the relations from every group's feeling towards this one.
                FixedString<16> const groupName = MakeGroupName(reader.GetValueString());
                CRepGroupRelationsCB callback;
                callback.SetRecord(&record);
                callback.SetGroupID(::Reputation::GetID(groupName));
                record.relations.clear();
                ::Reputation::Enumerate(&callback);
                continue;
            }
            if (reader.IsValue("rep_group")) {
                // An empty value resolves "".
                FixedString<16> const groupName = reader.IsValueEmpty(0)
                    ? MakeGroupName("")
                    : MakeGroupName(reader.GetValueString(0));
                record.repGroup = ::Reputation::GetID(groupName);
                continue;
            }
            if (reader.IsValue("house")) {
                float const feeling = (float)reader.GetValueFloat(0);
                FixedString<16> const groupName = MakeGroupName(reader.GetValueString(1));
                ::Reputation::Relation entry;
                entry.groupID = ::Reputation::GetID(groupName);
                entry.feeling = feeling;
                record.relations.push_back(entry);   // FUN_06d58b40
                continue;
            }
            if (reader.IsValue("voice")) {
                char const* voice = reader.GetValueString();
                if (voice == nullptr) {
                    record.voice.Clear();
                } else {
                    record.voice.length = CopyBoundedString(record.voice.data, 0x20, voice);
                }
                continue;
            }

            // The costume keys, on the raw key name.
            {
                char const* const keyName = reader.GetNamePtr();
                char const* const file = reader.GetFileName();
                bool handled = false;
                if (strstr(keyName, "com_") == keyName)
                    handled = LoadCostumeKey(reader, comCostume, keyName + strlen("com_"), file);
                if (!handled) {
                    // Retail fetches name and file again.
                    char const* const bareName = reader.GetNamePtr();
                    handled = LoadCostumeKey(reader, baseCostume, bareName,
                                              reader.GetFileName());
                }
                if (handled)
                    continue;
            }

            // MSVCRT ftol on the unrounded double: 64-bit truncation, low dword stored.
            if (reader.IsValue("money")) {
                record.money = (int)(long long)reader.GetValueFloat(0);
            } else if (reader.IsValue("num_kills")) {
                record.numKills = (int)(long long)reader.GetValueFloat(0);
            } else if (reader.IsValue("num_misn_successes")) {
                record.numMissionSuccesses = (int)(long long)reader.GetValueFloat(0);
            } else if (reader.IsValue("num_misn_failures")) {
                record.numMissionFailures = (int)(long long)reader.GetValueFloat(0);
            } else if (reader.IsValue("pos")) {
                record.position = {(float)reader.GetValueFloat(0), (float)reader.GetValueFloat(1),
                                   (float)reader.GetValueFloat(2)};
            } else if (reader.IsValue("rotate")) {
                Vector angles;
                angles = {(float)reader.GetValueFloat(0), (float)reader.GetValueFloat(1),
                          (float)reader.GetValueFloat(2)};
                Matrix const rotation = EulerMatrix(angles);
                record.orientation = rotation;
            } else if (reader.IsValue("starting_ring")) {
                record.startingRing = CreateID(reader.GetValueString());
            } else if (reader.IsValue("equip")) {
                LoadEquipKey(reader, record, record.equipment, false);
            } else if (reader.IsValue("base_equip")) {
                LoadEquipKey(reader, record, record.baseEquipment, false);
            } else if (reader.IsValue("cargo")) {
                LoadEquipKey(reader, record, record.equipment, true);
            } else if (reader.IsValue("base_cargo")) {
                LoadEquipKey(reader, record, record.baseEquipment, true);
            } else if (reader.IsValue("collision_group")) {
                LoadCollisionGroupKey(reader, record, record.collisionGroups, 0x41f, 0x424);
            } else if (reader.IsValue("base_collision_group")) {
                LoadCollisionGroupKey(reader, record, record.baseCollisionGroups, 0x444, 0x449);
            } else if (reader.IsValue("wg")) {
                // The whole raw line.
                record.weaponGroups.append(reader.GetLinePtr());
                record.weaponGroups.append("\n");
            } else if (reader.IsValue("hull_status")) {
                record.hullStatus = (float)reader.GetValueFloat(0);
            } else if (reader.IsValue("base_hull_status")) {
                record.baseHullStatus = (float)reader.GetValueFloat(0);
            } else if (reader.IsValue("visit")) {
                unsigned int const systemID = (unsigned int)reader.GetValueInt(0);
                unsigned char const flags = (unsigned char)reader.GetValueInt(1);
                record.visits.insert(std::make_pair(systemID, (unsigned char)0))
                    .first->second = flags;
            } else if (reader.IsValue("interface")) {
                record.interfaceValue = (unsigned int)reader.GetValueInt(0);
            } else if (reader.IsValue("log")) {
                unsigned int logIndex = 0;
                record.missionLog.push_back(ReadMissionLogEntry(reader, logIndex));
            } else {
                // `logid` is tested and the result dropped.
                reader.IsValue("logid");
            }
        }
    }

    // "Deck2" folds back to "Deck".
    if (MakeLocationID(record.baseID, "Deck2") == record.locationID)
        record.locationID = MakeLocationID(record.baseID, "Deck");

    // ~CSaveFileBuffer closes the file (retail's inlined FUN_06d48c20).
    return sawPlayer;
}

// ===========================================================================
// PlayerData::LoadSavedCharacter -- retail FUN_06d48d50, thiscall.
// ===========================================================================
bool PlayerData::LoadSavedCharacter(char const* dir, char const* fileName) {
    CharacterID key;
    SafeStrcpy(key.m_Buffer, 0x200, fileName);
    PlayerData::SavedCharacter& record = m_SavedCharacters[key];  // FUN_06d57090

    char path[0x104];
    _makepath(path, nullptr, dir, fileName, nullptr);

    if (LoadSaveRecord(path, record)) {
        SafeStrcpy(record.fileName, 0x200, fileName);
        return true;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to load saved game %s",
          g_PlayerDBSource, 0x4a8, path);
    std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
        m_SavedCharacters.find(key);                               // FUN_06d5a180
    if (it != m_SavedCharacters.end())
        m_SavedCharacters.erase(it);                               // FUN_06d57760
    return false;
}

// ===========================================================================
// PlayerData::ReloadSavedCharacter -- retail FUN_06d4b5a0, thiscall.
// ===========================================================================
void PlayerData::ReloadSavedCharacter(char const* fileName) {
    // No ".fl" extension in MP.
    char keyName[0x104];
    _makepath(keyName, nullptr, nullptr, fileName, IsMPServer() ? nullptr : "fl");

    char accountDir[0x104];
    BuildAccountDir(accountDir);

    char path[0x104];
    _makepath(path, nullptr, accountDir, keyName, nullptr);

    CharacterID key;
    SafeStrcpy(key.m_Buffer, 0x200, keyName);
    PlayerData::SavedCharacter& record = m_SavedCharacters[key];
    if (LoadSaveRecord(path, record)) {
        SafeStrcpy(record.fileName, 0x200, keyName);
        return;
    }
    std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
        m_SavedCharacters.find(key);
    if (it != m_SavedCharacters.end())
        m_SavedCharacters.erase(it);
}

// ===========================================================================
// PlayerData::SaveGame -- retail FUN_06d4c800, thiscall.
// ===========================================================================
bool PlayerData::SaveGame(char const* name, wchar_t const* description, unsigned int descripStrID) {
    std::string fileName;
    if (name[0] != '\0') {
        // A fixed 0x200-byte copy, cut at the first '.'.
        char copy[0x200];
        memcpy(copy, name, sizeof(copy));
        char* dot = strchr(copy, '.');
        if (dot != nullptr)
            *dot = '\0';
        fileName.assign(copy, strlen(copy));
    } else {
        char accountDir[0x104];
        BuildAccountDir(accountDir);

        // Up to 200 probes of <dir>\Save%04x.fl from rand() (extension kept even in
        // MP). A name is free when GetFileAttributesA fails with ERROR_FILE_NOT_FOUND.
        int seed = rand();
        for (int attempt = 1; ; ++attempt) {
            char candidate[0x20];
            sprintf(candidate, "Save%04x", (int)(short)seed); // sign-extended
            char probe[0x104];
            _makepath(probe, nullptr, accountDir, candidate, "fl");
            if (GetFileAttributesA(probe) == INVALID_FILE_ATTRIBUTES &&
                GetLastError() == ERROR_FILE_NOT_FOUND) {
                fileName.assign(candidate, strlen(candidate));
                break;
            }
            ++seed;
            if (!(attempt < 0xc8))
                break;                                                   // name stays ""
        }
    }

    if (SerializeToFile(fileName.c_str(), description, descripStrID)) {
        ReloadSavedCharacter(fileName.c_str());
        return true;
    }
    ++m_SaveFailureCount;
    return false;
}

// ===========================================================================
// PlayerData::MissionSave -- retail FUN_06d4c600, thiscall.
// ===========================================================================
bool PlayerData::MissionSave(unsigned int descripStrID) {
    if (!SaveGame("", nullptr, descripStrID))
        return false;

    // Retail inlines the account-name hash and rebuilds the accounts root into
    // DAT_06d90158, which is what Server_GetAccountsRoot returns.
    char accountDirName[0x104];
    BuildAccountDirName(accountDirName);
    char accountDir[0x104];
    _makepath(accountDir, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);

    // Extension kept even in MP.
    char destination[0x104];
    _makepath(destination, nullptr, accountDir, "AutoSave", "fl");

    // The just-written save is copied to AutoSave.fl.
    return CopyFileA(g_ServerLastSavePath, destination, FALSE) != 0;
}

// ===========================================================================
// PlayerData::AutoSave -- retail FUN_06d4c430.
// ===========================================================================
bool PlayerData::AutoSave() {
    if (IsMPServer()) {
        if (IsMPServer() && !m_SelectedCharacter.IsValid())
            return false;
        if (m_SystemID == 0)                                        // +0x3e0
            return false;
    }

    if (IsMPServer()) {
        // No end() test: CharacterSelect stores +0x64 only after its own find
        // succeeded, so a record always exists.
        std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
            m_SavedCharacters.find(m_SelectedCharacter);

        // "<date> <time>".
        char time[0x10];
        char date[0x10];
        wchar_t description[0x200];
        _tzset();
        _strtime(time);
        _strdate(date);
        swprintf(description, 0x200, L"%S %S", date, time);
        return SerializeToFile(it->second.fileName, description, 0);
    }

    // Single player. Universe::IBase vt+0x54 is the port's IBase::m_AutosaveForbidden.
    bool allowed = true;
    if ((m_CurrentBase & 0x3fffffff) != 0) {
        Universe::IBase const* base = Universe::GetBase(m_CurrentBase);
        if (base->m_AutosaveForbidden)
            allowed = false;
    }
    if (m_SkipNextAutosave == 0 && allowed) {
        char name[0x200];
        SafeStrcpy(name, 0x200, "AutoSave");
        return SaveGame(name, nullptr, IDS_AUTO_SAVE);
    }
    m_SkipNextAutosave = 0;
    return false;
}

// ===========================================================================
// PlayerData::SkipNextAutosave -- retail FUN_06d4c5f0.
// ===========================================================================
void PlayerData::SkipNextAutosave() {
    m_SkipNextAutosave = 1;
}

namespace GlobalReputation = ::Reputation;

// ===========================================================================
// The save-file writer: retail FUN_06d46930, FUN_06d4cc20 and FUN_06d4ccd0. Key names,
// format strings and source fields are taken from the listing at the address in each comment.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // Server_WriteCostume -- retail FUN_06d46930, cdecl (writer, prefix, costume). Writes one
    // "<prefix><part>" key per body part via find_bodypart + get_name; a zero part id, a
    // missed part or a null name skips the line. Note the body/head slot swap below. The
    // prefix is "" for the worn costume and "com_" (.rdata:06d6b12c) for the comm costume;
    // Server.dll has no literal "com_body". The writer is SaveGame_Writer (WriteString is
    // vtable +0x14).
    void Server_WriteCostume(ISave& save, char const* prefix, Costume const& cost) {
        CostumeDescriptions const* descriptions = GetCostumeDescriptions();
        if (descriptions == nullptr)
            return;

        struct CostumePart {
            int typeID;
            int partSlot;
            char const* format;
        };
        static const CostumePart parts[4] = {
            { 0, 1, "%sbody" },
            { 1, 0, "%shead" },
            { 2, 2, "%slefthand" },
            { 3, 3, "%srighthand" },
        };

        for (int i = 0; i < 4; ++i) {
            unsigned int const partID = cost.m_PartIDs[parts[i].partSlot];
            if (partID == 0)
                continue;
            char const* partName = descriptions->GetPartName(parts[i].typeID, partID);
            if (partName == nullptr)
                continue;
            char key[128];
            sprintf_s(key, parts[i].format, prefix);
            save.WriteString(key, partName);
        }
    }

    // Server_FormatMissionLogEntry -- retail FUN_06d4cc20, the recursive formatter for one
    // FmtStr `log =` line: "id, count" then ", data, tag, flags" per Val. Retail also passes
    // an ECX that is only handed to the recursive call, never read; the port drops it.
    // The output was checked against saved character files: a nested FmtStr (tag 0x21)
    // follows a bare ',' with no space (`..., 33, 0,327682, 2, ...`).
    // The destination is FUN_06d4ccd0's 0x1000-byte stack buffer. Retail checks neither
    // its size, nor a null subtree on a 0x21 node, nor the chain against the count taken
    // first; the port does the same.
    void Server_FormatMissionLogEntry(char* out, FmtStr const& entry) {
        int count = 0;
        for (FmtStr::Val const* node = entry.m_Head; node != nullptr; node = node->m_Next)
            ++count;

        sprintf(out, "%u, %u", entry.m_MadLibID, count);

        // Runs Count times, following Val::Next unchecked.
        FmtStr::Val const* node = entry.m_Head;
        for (int remaining = count; remaining > 0; --remaining) {
            sprintf(out + strlen(out), ", %u, %u, %u",
                    node->value,   // the raw payload dword, whatever the tag
                    (unsigned int)node->m_TypeTag,
                    (unsigned int)node->m_Flags);

            // TAG_FMT_STR = nested FmtStr (FmtStr.h): bare ',' then recurse after it.
            if (node->m_TypeTag == FmtStr::TAG_FMT_STR) {
                char* const tail = out + strlen(out);
                *tail = ',';
                Server_FormatMissionLogEntry(tail + 1, *node->subtree);
            }
            node = node->m_Next;
        }
    }

    // Server_CopyCostumeCounted -- the Costume copy the MP record refresh in FUN_06d4ccd0
    // inlines twice (.text:06d4e63c, .text:06d4e6f6): only `count` accessory ids, under a
    // signed loop. Slots past the count keep what the destination held.
    void Server_CopyCostumeCounted(Costume& dst, Costume const& src) {
        dst.m_PartIDs[0] = src.m_PartIDs[0];
        dst.m_PartIDs[1] = src.m_PartIDs[1];
        dst.m_PartIDs[2] = src.m_PartIDs[2];
        dst.m_PartIDs[3] = src.m_PartIDs[3];
        dst.m_AccessoryCount = src.m_AccessoryCount;
        int const count = (int)src.m_AccessoryCount;
        for (int i = 0; i < count; ++i)
            dst.m_AccessoryIDs[i] = src.m_AccessoryIDs[i];
    }
} // namespace

// PlayerData::SerializeToFile -- retail FUN_06d4ccd0 (.text:06d4ccd0 .. .text:06d4ea4f).
//
// Signature: thiscall with three dword stack arguments (every exit is `RET 0xc`),
// returning AL. FileName is a base file name
// (_makepath's `fname`), Description a wchar_t* (WideToHex'd into `description`),
// DescripStrId is printed as `descrip_strid`. The autosave call site agrees.
//
// The cheat gate and the writer are one function: the save is refused when the cheat
// check fires.
//
// The "FLS1" container is written on every path, single player included: fopen "wb",
// the four bytes "FLS1", then the text ciphered with
// out[i] ^= (("Gene"[i & 3] + (unsigned char)i) | 0x80) (key at .rdata:06d6b318).
// Multiplayer-only is the destination: outside single player the text goes to
// `<accts>\temp.fl`, then the real path is unlinked and the temp renamed onto it.
//
// The MP base-record copy (.text:06d4d4dd) and the base_* keys read SavedCharacter's
// baseHullStatus (+0x25c), baseEquipment (+0x260), baseCollisionGroups (+0x26c); the
// listing's +0x468/+0x46c/+0x478 are node offsets (record at node + 0x20c). The map key
// is +0x64 alone (FUN_06d57da0 pairs it with a default record from FUN_06d46ab0).
bool PlayerData::SerializeToFile(char const* fileName, wchar_t const* description,
                                   unsigned int descripStrID) {
    // No null test on FileName, as retail.

    // The cheat gate (.text:06d4cd01), returning 0 (save refused) from inside it.
    // PlayerData::CheckForCheats (PlayerData.cpp) includes the already-reported
    // latch at +0x34C.
    if (CheckForCheats())
        return false;

    // A dead MP ship is put back to the last-base loadout before it is written. Retail
    // compares the hull (+0x268) with 0.0 (DAT_06d65538) so the call runs for hull <= 0
    // only; an unordered (NaN) hull skips it.
    if (!SinglePlayer() && m_RelativeHealth <= 0.0f)
        ReloadShipData();

    // The pending-visit flush (queue at +0x3B8 into FUN_06d508a0 with flags | 8). The
    // `visit` key reads the committed map at +0x3A0, so the flush must come first or
    // the newest systems are lost.
    FlushPendingVisits();

    // The destination, built by retail itself (.text:06d4ce2b): account dir from the wide
    // account name at PlayerData+0x00, then FileName with extension "fl" (.rdata:06d6aea4)
    // in SP only -- in MP FileName carries its own extension.
    char accountDirName[260];                                               // Stack[0x1f4], no pre-init
    if (IsMPServer()) {
        Server_AccountDirName(accountDirName, m_AccountName);
    } else {
        // No return-value test and no explicit terminator. Retail UB kept: a 260+
        // character name, or one that does not convert, leaves the buffer unterminated.
        wcstombs(accountDirName, m_AccountName, 0x104);
    }

    char accountDir[260];
    _makepath(accountDir, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);

    char savePath[260];
    _makepath(savePath, nullptr, accountDir, fileName, IsMPServer() ? nullptr : "fl");

    char tempPath[260];
    sprintf_s(tempPath, "%s\\temp.fl", Server_GetAccountsRoot());

    char const* const writePath = SinglePlayer() ? savePath : tempPath;

    // The writer object lives on retail's stack (base vtable 06d6b5c0, concrete 06d6b5a0).
    // Open mode is "w+t" (.rdata:DAT_06d6b598 = 77 2b 74 00; the listing shows only "w"):
    // "+" lets Close() read the file back for encoding, "t" makes saves LF-only.
    CSaveGameWriter writer;
    if (!writer.Open(writePath)) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to open %s for writing",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xad4, writePath);
        return false;
    }

    // Retail keeps the path being written in DAT_06d902f8; PlayerData::MissionSave
    // (FUN_06d4c600) copies that file to AutoSave.fl afterwards.
    SafeStrcpy(g_ServerLastSavePath, 0x104, writePath);

    // Retail writes most keys straight to the FILE* (writer+0x04); only the costume
    // blocks and the single-player hook go through the writer's vtable.
    FILE* const out = writer.m_File;

    fprintf(out, "\n[%s]\n", "Player");

    if (description != nullptr) {
        char hexBuf[2048];
        WideToHex(description, hexBuf);
        fprintf(out, "%s = %s\n", "description", hexBuf);
    }

    if (descripStrID != 0)
        fprintf(out, "%s = %u\n", "descrip_strid", descripStrID);

    fprintf(out, "\n");

    // `tstamp`: the high FILETIME half is printed first, no space after the comma.
    {
        SYSTEMTIME sysTime;
        FILETIME fileTime;
        GetLocalTime(&sysTime);
        SystemTimeToFileTime(&sysTime, &fileTime);
        char tstampBuf[64];
        sprintf_s(tstampBuf, "%u,%u", fileTime.dwHighDateTime, fileTime.dwLowDateTime);
        fprintf(out, "%s = %s\n", "tstamp", tstampBuf);
    }

    // The reputation block: one Reputation::Vibe::Get on PlayerData::m_RepVibe (+0x318) and
    // four keys off its out-parameters. `name` is the vibe's display name (not the
    // character name); `rank` is overridden in SP from m_RankLevel (+0x284); `house` is the
    // per-group line; `rep_group` is written once, only for a valid affiliation.
    // The Relation array (group_count() * 8) and the rank/count live at function scope:
    // the MP record refresh at the end reads them again before retail frees the array.
    // Vibe::Get is called unconditionally, as retail.
    unsigned int const groupCount = GlobalReputation::GroupCount();
    GlobalReputation::Relation* const relations = static_cast<GlobalReputation::Relation*>(
        operator new(groupCount * sizeof(GlobalReputation::Relation)));
    unsigned int affiliation = NO_AFFILIATION;
    unsigned int rank = 0;
    unsigned char relationCount = 0;
    FmtStr name1;
    FmtStr name2;
    {
        wchar_t const* displayName = nullptr;

        GlobalReputation::Vibe::Get(m_RepVibe, affiliation, rank, relationCount,
                                    relations, name1, name2, displayName);

        // `name`, unconditionally. Retail UB kept as a path: Vibe::Get writes its
        // out-parameters only on a hit, so on a miss retail hands an uninitialised stack
        // word to WideToHex; the port passes nullptr, which faults the same way. Retail
        // also leaves Affiliation, Rank and the count uninitialised on a miss; the port
        // starts them at 0xffffffff, 0, 0.
        {
            char hexBuf[2048];
            WideToHex(displayName, hexBuf);
            fprintf(out, "%s = %s\n", "name", hexBuf);
        }

        if (SinglePlayer())
            rank = m_RankLevel;
        fprintf(out, "%s = %u\n", "rank", rank);

        // The bound is the byte counter Vibe::Get filled.
        for (unsigned int i = 0; i < (unsigned int)relationCount; ++i) {
            FixedString<16> groupNick;
            groupNick.Clear();
            GlobalReputation::GetNickname(groupNick, relations[i].groupID);
            char houseBuf[256];
            sprintf_s(houseBuf, "%g, %s", (double)relations[i].feeling,
                      groupNick.data);
            fprintf(out, "%s = %s\n", "house", houseBuf);
        }

        if (affiliation != NO_AFFILIATION) {
            FixedString<16> affilNick;
            affilNick.Clear();
            GlobalReputation::GetNickname(affilNick, affiliation);
            fprintf(out, "%s = %s\n", "rep_group", affilNick.data);
        }
    }

    // Retail order: money first. Offsets +0x31c, +0x334, +0x338, +0x33c.
    fprintf(out, "%s = %d\n", "money", m_Cash);
    fprintf(out, "%s = %d\n", "num_kills", m_NumKills);
    fprintf(out, "%s = %d\n", "num_misn_successes", m_NumMissionSuccesses);
    fprintf(out, "%s = %d\n", "num_misn_failures", m_NumMissionFailures);

    fprintf(out, "\n");

    // The inline buffer at +0x2C4.
    fprintf(out, "%s = %s\n", "voice", m_Voice);

    Server_WriteCostume(writer, "com_", m_ComCostume);
    Server_WriteCostume(writer, "", m_Costume);

    fprintf(out, "\n");

    // `system` of PlayerData+0x3E0. Retail does not null-check get_system; the nickname
    // is ISystem+0x50 (SYSTEM vtable slot 2).
    {
        Universe::ISystem const* sys = Universe::GetSystem(m_SystemID);
        fprintf(out, "%s = %s\n", "system", sys->m_Nickname);
    }

    // The base / position branch (.text:06d4d46a). With no live ship and no object bits in
    // m_CurrentBase (+0x3ec), m_CurrentBase is refilled from m_LastBaseID (+0x3f0) first.
    //
    // SavedPos/SavedOrient are written only by the `pos`/`rotate` arm, but the MP record
    // refresh at the end reads them whether or not it ran. Retail zeroes the position
    // unconditionally before `system`, so {0,0,0} is retail. Retail UB not reproduced:
    // nothing initialises the orientation outside the `rotate` arm, so retail copies nine
    // uninitialised stack dwords into the record; the port copies zeros.
    Vector savedPos = { 0.0f, 0.0f, 0.0f };
    Matrix savedOrient(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    {
        if (m_ShipObjectID == 0 && (m_CurrentBase & 0x3fffffff) == 0)
            m_CurrentBase = m_LastBaseID;

        Universe::IBase* base = Universe::GetBase(m_CurrentBase);
        if (base != nullptr) {
            // IBase+0x8 nickname (BASE vtable slot 1); retail does not null-test it.
            fprintf(out, "%s = %s\n", "base", base->m_Nickname);
            fprintf(out, "\n");
            // Outside SP the docked state goes into the selected character's record
            // (+0x50): unique insert keyed on +0x64 (an existing record is kept), then
            // m_RelativeHealth, collision groups and equipment are copied into it.
            if (!SinglePlayer()) {
                // insert(pair(key, default)).first == operator[] (find or
                // default-insert, never overwrite).
                PlayerData::SavedCharacter& baseRecord =
                    m_SavedCharacters[m_SelectedCharacter];
                baseRecord.baseHullStatus = m_RelativeHealth;
                baseRecord.baseCollisionGroups = m_CollisionGroups;
                baseRecord.baseEquipment = m_Equipment;
            }
        } else {
            // No base: `pos` and `rotate`, skipped (with the newline) when
            // Server_LookupLiveObject (FUN_06d00670, lookup + is_destroyed reject) fails.
            // Angles: FUN_06d4ea60/ea80/eaa0 extract the matrix columns; H =
            // sqrt(E00*E00 + E10*E10) is stored to float and compared with DAT_06d6b6a0
            // (1.9073486e-06f):
            //   H > eps : A = atan2(E21, E22), B = atan2(-E20, H), C = atan2(E10, E00)
            //   else    : A = atan2(-E12, E11), B = atan2(-E20, H), C = 0
            // each times DAT_06d6b69c (57.2957763671875f), printed as degrees in order
            // A, B, C; the loader feeds them to EulerMatrix, which takes degrees.
            CSrvGameObject* const liveObj = Server_LookupLiveObject(m_ShipObjectID);
            if (liveObj != nullptr) {
                // Position source: SP -> get_position. MP -> the CShip's
                // CRemotePhysicsController (__RTDynamicCast of the controller at ship+0x60):
                // latest sample (+0xe0) when the sample count (+0x388) is non-zero, else
                // get_position; a cast miss leaves the zeros.
                // Retail UB reproduced as a path: a null or non-CShip cobject() makes
                // retail read address 0x60 and fault; so does the port.
                if (SinglePlayer()) {
                    Vector const& livePos = liveObj->GetPosition();
                    savedPos = livePos;
                } else {
                    CObject const* const cobj = liveObj->Cobject();
                    CObject const* const ship =
                        (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_SHIP))
                            ? cobj
                            : nullptr;
                    IVP_Controller* const rc =
                        static_cast<IVP_Controller*>(ship->GetGolemController());
                    CRemotePhysicsController* const remote =
                        dynamic_cast<CRemotePhysicsController*>(rc);
                    if (remote != nullptr) {
                        if (remote->GetSampleCount() != 0) {
                            Vector const latest = remote->GetLatestUpdate();
                            savedPos = latest;
                        } else {
                            Vector const& livePos = liveObj->GetPosition();
                            savedPos = livePos;
                        }
                    }
                }
                char posBuf[128];
                sprintf(posBuf, "%g,%g,%g", (double)savedPos.x,
                        (double)savedPos.y,
                        (double)savedPos.z);
                fprintf(out, "%s = %s\n", "pos", posBuf);

                Matrix const& liveOrient = liveObj->GetTransform().rotation;
                for (int i = 0; i < 9; ++i)
                    savedOrient.e[i / 3][i % 3] = liveOrient.e[i / 3][i % 3];

                Matrix const& m = savedOrient;
                double const degPerRad = (double)57.2957763671875f;
                double const hypotExact = sqrt((double)m.e[0][0] * m.e[0][0] +
                                               (double)m.e[1][0] * m.e[1][0]);
                float const hypot = (float)hypotExact;      // FST: compare uses the double
                double angleA = 0.0;
                double angleB = 0.0;
                float angleC = 0.0f;
                if (hypotExact > (double)(1.9073486328125e-06f)) {
                    angleA = atan2((double)m.e[2][1], (double)m.e[2][2]);
                    angleB = atan2(-(double)m.e[2][0], (double)hypot);
                    angleC = (float)atan2((double)m.e[1][0],
                                                      (double)m.e[0][0]);
                } else {
                    angleA = atan2(-(double)m.e[1][2], (double)m.e[1][1]);
                    angleB = atan2(-(double)m.e[2][0], (double)hypot);
                    angleC = 0.0f;
                }
                float const degA = (float)(angleA * degPerRad); // retail stores A as float
                double const degB = angleB * degPerRad;
                double const degC = (double)angleC * degPerRad;

                char rotBuf[128];
                sprintf(rotBuf, "%g,%g,%g", (double)degA, degB, degC);
                fprintf(out, "%s = %s\n", "rotate", rotBuf);
                fprintf(out, "\n");
            }
        }
    }

    // +0x3F8, only when non-zero.
    if (m_CurrentLocation != 0)
        fprintf(out, "%s = %u\n", "location", m_CurrentLocation);

    // m_ShipArchetype / hull_status / collision_group, all gated on the archetype resolving.
    if (m_ShipArchetype != 0) {
        Archetype::CShipArchetype* shipArch = Archetype::GetShip(m_ShipArchetype);
        if (shipArch != nullptr) {
            // The resolved archetype's Root::Nickname id (+0x8).
            char archBuf[32];
            sprintf_s(archBuf, "%u", shipArch->GetID());
            fprintf(out, "%s = %s\n", "ship_archetype", archBuf);

            if (m_RelativeHealth < 1.0f) {
                fprintf(out, "%s = %g\n", "hull_status",
                        (double)m_RelativeHealth);
            }

            // The player's own list at +0x26C.
            for (std::list<CollisionGroupDesc>::const_iterator it =
                     m_CollisionGroups.begin();
                 it != m_CollisionGroups.end(); ++it) {
                if (!(it->health < 1.0f))
                    continue;
                Archetype::CollisionGroup const* group = shipArch->GetGroupByID(it->id);
                if (group == nullptr)
                    continue;
                char groupBuf[256];
                sprintf_s(groupBuf, "%s, %g", group->objName, (double)it->health);
                fprintf(out, "%s = %s\n", "collision_group", groupBuf);
            }
        }
    }

    // Written on the join point of both archetype skips.
    fprintf(out, "\n");

    // The equipment list: `cargo` and `equip`.
    for (std::list<EquipDesc>::const_iterator ci = m_Equipment.begin();
         ci != m_Equipment.end(); ++ci) {
        EquipDesc const& item = *ci;

        if (!::SinglePlayer() && item.m_Mission)
            continue;

        Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(item.m_ArchID);
        if (equip == nullptr) continue;
        unsigned int const nicknameID = equip->m_Nickname.m_ID;

        char line[512];
        if (!item.m_Equipped) {
            if (item.m_Health == 1.0f) {
                sprintf(line, "%u, %d, , , %d", nicknameID, item.m_Count, item.m_Mission ? 1 : 0);
            } else {
                sprintf(line, "%u, %d, , %g, %d", nicknameID, item.m_Count,
                        (double)item.m_Health, item.m_Mission ? 1 : 0);
            }
            fprintf(out, "%s = %s\n", "cargo", line);
        } else {
            if (item.IsInternal()) {
                sprintf(line, "%u, , %g", nicknameID, (double)item.m_Health);
            } else {
                sprintf(line, "%u, %s, %g", nicknameID, item.m_Hardpoint,
                        (double)item.m_Health);
            }
            fprintf(out, "%s = %s\n", "equip", line);
        }
    }

    fprintf(out, "\n");

    // `last_base` and the base_* keys, MP only and only when a second base resolves from
    // m_LastBaseID (+0x3F0) -- not the base written above. The base_* keys read the
    // selected character's record (+0x50), looked up before `last_base` is written.
    if (!SinglePlayer()) {
        Universe::IBase* lastBase = Universe::GetBase(m_LastBaseID);
        if (lastBase != nullptr) {
            PlayerData::SavedCharacter const& baseRecord =
                m_SavedCharacters[m_SelectedCharacter];

            fprintf(out, "%s = %s\n", "last_base", lastBase->m_Nickname);
            fprintf(out, "\n");

            // Unconditional (no `< 1` test, unlike hull_status).
            fprintf(out, "%s = %g\n", "base_hull_status",
                    (double)baseRecord.baseHullStatus);

            // GetShip(+0x264) without a null test; every group, no health filter.
            Archetype::CShipArchetype* baseShip = Archetype::GetShip(m_ShipArchetype);
            for (std::list<CollisionGroupDesc>::const_iterator it =
                     baseRecord.baseCollisionGroups.begin();
                 it != baseRecord.baseCollisionGroups.end(); ++it) {
                Archetype::CollisionGroup const* group = baseShip->GetGroupByID(it->id);
                if (group == nullptr)
                    continue;
                char groupBuf[256];
                sprintf(groupBuf, "%s, %g", group->objName, (double)it->health);
                fprintf(out, "%s = %s\n", "base_collision_group", groupBuf);
            }
            fprintf(out, "\n");

            // Mission items are skipped in every mode here.
            for (std::list<EquipDesc>::const_iterator it =
                     baseRecord.baseEquipment.begin();
                 it != baseRecord.baseEquipment.end(); ++it) {
                EquipDesc const& item = *it;
                if (item.m_Mission)
                    continue;
                Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(item.m_ArchID);
                if (equip == nullptr)
                    continue;
                unsigned int const nicknameID = equip->m_Nickname.m_ID;

                char line[512];
                if (!item.m_Equipped) {
                    if (item.m_Health == 1.0f) {
                        sprintf(line, "%u, %d, , , %d", nicknameID, item.m_Count,
                                item.m_Mission ? 1 : 0);
                    } else {
                        sprintf(line, "%u, %d, , %g, %d", nicknameID, item.m_Count,
                                (double)item.m_Health, item.m_Mission ? 1 : 0);
                    }
                    fprintf(out, "%s = %s\n", "base_cargo", line);
                } else {
                    if (item.IsInternal()) {
                        sprintf(line, "%u, , %g", nicknameID, (double)item.m_Health);
                    } else {
                        sprintf(line, "%u, %s, %g", nicknameID, item.m_Hardpoint,
                                (double)item.m_Health);
                    }
                    fprintf(out, "%s = %s\n", "base_equip", line);
                }
            }
            fprintf(out, "\n");
        }
    }

    // The weapon-group block: a pre-rendered block of ini lines (std::string data at
    // +0x384). Retail (06d4ddbb) passes it as fprintf's format string; the port writes it
    // with "%s" (the same bytes for text without '%').
    fprintf(out, "%s", m_WeaponGroupName.c_str());

    fprintf(out, "\n");

    // `visit`: one line per entry of the committed map at +0x3A0.
    for (std::map<unsigned int, unsigned char>::const_iterator vi = m_VisitMap.begin();
         vi != m_VisitMap.end(); ++vi) {
        char visitBuf[64];
        sprintf_s(visitBuf, "%u, %u", vi->first, (unsigned int)vi->second);
        fprintf(out, "%s = %s\n", "visit", visitBuf);
    }

    fprintf(out, "\n");

    // `log`: one line per m_MissionLog FmtStr (list at +0x390).
    for (std::list<FmtStr>::const_iterator li = m_MissionLog.begin();
         li != m_MissionLog.end(); ++li) {
        // FUN_06d4ccd0's 0x1000-byte stack scratch.
        char logText[0x1000];
        Server_FormatMissionLogEntry(logText, *li);
        fprintf(out, "%s = %s\n", "log", logText);
    }

    fprintf(out, "\n");

    // +0x39C.
    fprintf(out, "%s = %u\n", "interface", m_InterfaceState);

    fprintf(out, "\n");

    // Controller event 4 (FUN_06d43650) with m_ClientID (+0x348) and the open save file (the
    // writer's +0x04).
    pub::Controller::PlayerSaveMessage saveEvent;
    saveEvent.playerID = m_ClientID;
    saveEvent.file = out;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_SAVE, &saveEvent);

    // Single player: the [Time] section, the feelings and event 0x41, still in the same
    // file before the error latch and the encode.
    if (SinglePlayer())
        Server_SaveSinglePlayerState(&writer);

    // The write-error latch (an inlined ferror). On error retail still runs the whole
    // encode below and then unlinks what it just wrote, so a broken file is never
    // loaded back.
    bool const writeFailed = writer.HadWriteError();
    if (writeFailed) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Error writing %s\n",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xc6d, writePath);
    }

    // The "FLS1" container (.text:06d4e0cf), in every mode; Close() is FUN_06d4eb00.
    writer.Close();

    if (writeFailed) {
        _unlink(writePath);
        // Retail leaks the relation array on this path (only the success path reaches
        // its free at .text:06d4e92a); so does the port.
        return false;
    }

    // The MP swap: the finished temp.fl replaces the real file, so a crash mid-write
    // leaves the previous character file intact.
    if (!SinglePlayer()) {
        _unlink(savePath);
        rename(tempPath, savePath);
    }

    // The MP record refresh (.text:06d4e18c): the selected character's record (+0x50) is
    // brought up to what was just written, so it reflects the last save, not the last
    // load. Record lookup is insert(pair(+0x64, default)).first, i.e. operator[]; node
    // offsets below are record + 0x20c.
    //   node+0x44c  hullStatus      = +0x268
    //   node+0x450  Equipment       = +0x278 (list operator=)
    //   node+0x56c  EquipIdMaker    = +0x3c8 (a WORD)
    //   node+0x45c  CollisionGroups = +0x26c (list operator=)
    //   node+0x43c..0x448  Money / numKills / numMissionSuccesses /
    //               numMissionFailures = +0x31c/+0x334/+0x338/+0x33c
    //   node+0x4c8  Rank            = Vibe::Get's rank
    //   node+0x590  Visits          = +0x3a0 (map operator=, FUN_06d57540 / FUN_06d59e10)
    //   node+0x570  weaponGroups    = +0x380 (string assign)
    //   node+0x484 / 0x488  BaseId / lastBaseID = +0x3ec / +0x3f0
    //   node+0x494  Position        = the `pos` locals
    //   node+0x4a0  Orientation     = the nine matrix dwords
    //   node+0x438 / 0x48c / 0x490  ShipArchetype / LocationId / SystemId =
    //               +0x264 / +0x3f8 / +0x3e0
    //   node+0x580  missionLog      = +0x390 (FUN_06d58e10 erase, FUN_06d57420 insert)
    //   node+0x4c4  startingRing    = +0x414
    //   node+0x4e0  comCostume      = +0x28c (counted copy)
    //   node+0x514  Voice           = +0x2c4 (capped at 0x1f)
    //   node+0x538  BaseCostume     = +0x2e4 (counted copy)
    //   node+0x58c  Interface       = +0x39c
    //   node+0x4cc  Relations: cleared, then one push_back per Vibe::Get relation
    // The relation array is then freed on both the SP and the MP path.
    if (!SinglePlayer()) {
        PlayerData::SavedCharacter& record =
            m_SavedCharacters[m_SelectedCharacter];
        record.hullStatus = m_RelativeHealth;
        record.equipment = m_Equipment;
        record.equipIDMaker = m_EquipIDMaker;
        record.collisionGroups = m_CollisionGroups;
        record.money = m_Cash;
        record.numKills = m_NumKills;
        record.numMissionSuccesses = m_NumMissionSuccesses;
        record.numMissionFailures = m_NumMissionFailures;
        record.rank = rank;
        record.visits = m_VisitMap;
        record.weaponGroups = m_WeaponGroupName;
        record.baseID = m_CurrentBase;
        record.lastBaseID = m_LastBaseID;
        record.position.x = savedPos.x;
        record.position.y = savedPos.y;
        record.position.z = savedPos.z;
        for (int i = 0; i < 9; ++i)
            record.orientation.e[i / 3][i % 3] = savedOrient.e[i / 3][i % 3];
        record.shipArchetype = m_ShipArchetype;
        record.locationID = m_CurrentLocation;
        record.systemID = m_SystemID;
        record.missionLog = m_MissionLog;
        record.startingRing = m_StartingRing.m_ID;

        Server_CopyCostumeCounted(record.comCostume, m_ComCostume);
        {
            // TString<32>::operator=(char const*) inlined; its null arm cannot fire
            // (the source is an inline buffer).
            size_t voiceLen = strlen(m_Voice);
            if (voiceLen >= 0x20)
                voiceLen = 0x1f;
            memcpy(record.voice.data, m_Voice, voiceLen);
            record.voice.data[voiceLen] = '\0';
            record.voice.length = (unsigned)voiceLen;
        }
        Server_CopyCostumeCounted(record.baseCostume, m_Costume);
        record.interfaceValue = m_InterfaceState;

        record.relations.clear();
        for (unsigned int i = 0; i < (unsigned int)relationCount; ++i)
            record.relations.push_back(relations[i]);
    }

    operator delete(relations);                                            // .text:06d4e92a
    return true;
}

// ===========================================================================
// PlayerData::ApplySavedCharacter -- the record -> slot copy of retail
// FUN_06d4a5d0, .text:06d4ac77 .. .text:06d4b089.
// ===========================================================================
void PlayerData::ApplySavedCharacter(PlayerData::SavedCharacter const& record,
                                       unsigned int sessionID) {
    m_CurrentBase = record.baseID;                                  // +0x3ec
    m_LastBaseID = record.lastBaseID;                              // +0x3f0
    m_CurrentLocation = record.locationID;                          // +0x3f8
    if ((record.baseID & 0x3fffffff) != 0) {
        m_LastBaseID = record.baseID;
        // IBase vt+0x10 is the port's IBase::SystemId.
        m_SystemID = Universe::GetBase(record.baseID)->m_SystemID;
    } else {
        m_SystemID = record.systemID;
    }

    // The rep vibe is rebuilt.
    if (m_RepVibe != -1) {
        ::Reputation::Vibe::Free(m_RepVibe);
        m_RepVibe = -1;
    }
    Server_VibeID_Alloc(reinterpret_cast<unsigned int*>(&m_RepVibe)); // FUN_06d45b60
    ::Reputation::Vibe::Alloc(m_RepVibe);
    ::Reputation::Vibe::SetClientID(m_RepVibe, sessionID);
    FmtStr const emptyName;
    ::Reputation::Vibe::Set(m_RepVibe, record.repGroup, record.rank,
                            (unsigned char)record.relations.size(),
                            record.relations.empty() ? nullptr : &record.relations[0],
                            emptyName, emptyName, record.name.c_str());

    // The com_ costume: four parts, the count, then only `count` accessory ids.
    for (int part = 0; part < 4; ++part)
        m_ComCostume.m_PartIDs[part] = record.comCostume.m_PartIDs[part];
    m_ComCostume.m_AccessoryCount = record.comCostume.m_AccessoryCount;
    for (int i = 0; i < (int)m_ComCostume.m_AccessoryCount; ++i)
        m_ComCostume.m_AccessoryIDs[i] = record.comCostume.m_AccessoryIDs[i];

    // slot+0x2c4 from record+0x30c.
    m_VoiceLength = CopyBoundedString(m_Voice, 0x20, record.voice.data);

    // The base costume, same shape.
    for (int part = 0; part < 4; ++part)
        m_Costume.m_PartIDs[part] = record.baseCostume.m_PartIDs[part];
    m_Costume.m_AccessoryCount = record.baseCostume.m_AccessoryCount;
    for (int i = 0; i < (int)m_Costume.m_AccessoryCount; ++i)
        m_Costume.m_AccessoryIDs[i] = record.baseCostume.m_AccessoryIDs[i];

    m_InitialPos = record.position;
    m_InitialOrnt = record.orientation;

    m_ShipArchetype = record.shipArchetype;                         // +0x264
    m_RelativeHealth = record.hullStatus;                           // +0x268
    m_Equipment = record.equipment;
    m_CollisionGroups = record.collisionGroups;                     // +0x26c

    m_Cash = record.money;                                           // +0x31c
    m_EquipIDMaker = record.equipIDMaker;                          // +0x3c8
    m_NumKills = record.numKills;                                   // +0x334
    m_NumMissionSuccesses = record.numMissionSuccesses;            // +0x338
    m_NumMissionFailures = record.numMissionFailures;              // +0x33c
    m_SaveFailureCount = 0;                                        // +0x344
    m_CurrentLocation = 0;                                          // +0x3f8, after the copy above
    m_CharacterID = 0;
    m_ShipObjectID = 0;                                            // +0x3e4
    m_CreatedShipID = 0;                                           // +0x3e8
    m_ExitedBaseID = 0;                                            // +0x410
    m_SkipNextAutosave = 0;                                        // +0x340
    m_StartingRing.m_ID = record.startingRing;                           // +0x414
    m_RankLevel = record.rank;                                      // +0x284

    m_WeaponGroupName = record.weaponGroups;                       // +0x380
    m_VisitMap = record.visits;                                     // +0x3a0
    m_MissionLog = record.missionLog;                               // +0x390
    m_InterfaceState = record.interfaceValue;                            // +0x39c
}

// ===========================================================================
// PlayerData::SendVisitedState -- retail FUN_06d4b520, thiscall on the slot.
// Block: dword count, then {dword system id, byte flags} per visit (5-byte stride).
// Sent through IClient +0x170 (slot 92); rpclocal's sender (0x06d8b540, ch1 op 0x13)
// keeps and frees the block.
// ===========================================================================
void PlayerData::SendVisitedState(unsigned int sessionID) {
    unsigned int const count = (unsigned int)m_VisitMap.size();
    unsigned int const size = count * 5 + 4;
    unsigned char* const block = static_cast<unsigned char*>(::operator new(size));
    memcpy(block, &count, sizeof(count));
    unsigned char* cursor = block + 4;
    for (std::map<unsigned int, unsigned char>::const_iterator it = m_VisitMap.begin();
         it != m_VisitMap.end(); ++it) {
        memcpy(cursor, &it->first, sizeof(it->first));
        cursor[4] = it->second;
        cursor += 5;
    }
    g_ClientInterface->SendCommonSetVisitedState(sessionID, block, size);
}

// FUN_06d50850: the serialized size of one log entry. FUN_06d50740 inlines the same loop.
int FmtStr::MissionLogEntrySize() const {
    int size = 6;
    for (FmtStr::Val const* node = m_Head; node != nullptr; node = node->m_Next) {
        int const tag = node->m_TypeTag;
        if (tag == FmtStr::TAG_FMT_STR)
            size += node->subtree->MissionLogEntrySize() + 3;
        else
            size += (tag == FmtStr::TAG_NAV_MARKER) ? 0x17 : 7;
    }
    return size;
}

// FUN_06d505a0 (thiscall, RET 8), IServerImpl::SetMissionLog's worker. Op 0 clears the log;
// op 1 reads a signed count of entries and inserts each before begin() (push_front); any other
// op does nothing. The caller has checked the block.
void PlayerData::ApplyMissionLogUpdate(unsigned char* data, int dataLen) {
    int* const ops = reinterpret_cast<int*>(data);
    if (ops[0] == 0) {
        m_MissionLog.clear();
    } else if (ops[0] == 1) {
        dataLen -= 8;
        int count = ops[1];
        unsigned char* cursor = data + 8;
        for (; count > 0; --count) {
            FmtStr entry;
            ExtractMissionLogData(&entry, cursor, dataLen);
            m_MissionLog.push_front(entry);
        }
    }
}

// ===========================================================================
// PlayerData::SendMissionLog -- retail FUN_06d50740, thiscall on the slot.
// Header {1, entry count (+0x398)}, then the entries. IClient +0x184 (slot 97) gets
// the running offset, not `Size`; rpclocal keeps and frees the block (sender
// 0x06d8b7f0).
// ===========================================================================
void PlayerData::SendMissionLog(unsigned int sessionID) {
    int size = 8;
    for (std::list<FmtStr>::const_iterator it = m_MissionLog.begin();
         it != m_MissionLog.end(); ++it)
        size += it->MissionLogEntrySize();

    unsigned char* const block = static_cast<unsigned char*>(::operator new((size_t)size));
    unsigned int const header[2] = { 1u, (unsigned int)m_MissionLog.size() };
    memcpy(block, header, sizeof(header));
    unsigned char* cursor = block + 8;
    int offset = 8;
    for (std::list<FmtStr>::const_iterator it = m_MissionLog.begin();
         it != m_MissionLog.end(); ++it)
        AppendMissionLogData(&*it, cursor, offset, size);
    g_ClientInterface->SendCommonSetMissionLog(sessionID, block, (unsigned int)offset);
}

// ===========================================================================
// PlayerData::LoadSelectedCharacter -- the second half of retail FUN_06d4a5d0,
// .text:06d4aa85 .. .text:06d4b1fa, where the SP and MP paths join. The record is
// the found map node + 0x20c.
// ===========================================================================
bool PlayerData::LoadSelectedCharacter(PlayerData::SavedCharacter const& record,
                                         unsigned int sessionID) {
    // <accts>\<account dir>\<record file name>.
    char accountDir[0x104];
    BuildAccountDir(accountDir);
    char path[0x104];
    _makepath(path, nullptr, accountDir, record.fileName, nullptr);

    // The file is read again with the same FLS1 / FLSG / plain three-way as
    // FUN_06d47120. open_memory runs on every path, over an empty buffer when fopen
    // failed or the file is FLSG.
    CSaveFileBuffer buffer;
    INIReader reader;
    buffer.m_File = fopen(path, "rt");
    if (buffer.m_File != nullptr) {
        char magic[4] = { 0, 0, 0, 0 };
        fread(magic, 1, 4, buffer.m_File);
        if (memcmp(magic, g_Server_FLS1Magic, 4) == 0) {
            fclose(buffer.m_File);
            buffer.m_File = fopen(path, "rb");
            if (buffer.m_File != nullptr) {
                buffer.ReadTail(4);
                buffer.Encode();
            }
        } else if (memcmp(magic, "FLSG", 4) != 0) {
            buffer.ReadTail(0);
        }
    }
    reader.OpenMemory(buffer.m_Contents.c_str(),
                       (unsigned int)buffer.m_Contents.size());

    // Single player only: [Time], feelings, controller event 0x40 (FUN_06d44810).
    if (SinglePlayer())
        Server_LoadSinglePlayerState(reader);

    ApplySavedCharacter(record, sessionID);

    SendVisitedState(sessionID);

    // IClient +0x16c (slot 91). rpclocal's sender leaves the not-owned flag clear
    // (payload+0x08 = 0), so the string's own buffer goes out as is.
    char const* const weaponGroups = m_WeaponGroupName.c_str();
    g_ClientInterface->SendCommonSetWeaponGroup(sessionID,
                                                 reinterpret_cast<const unsigned char*>(weaponGroups),
                                                 (unsigned int)strlen(weaponGroups));

    SendMissionLog(sessionID);

    // A 4-byte block holding +0x39c, IClient +0x188 (slot 98); the packet takes it over.
    unsigned int* const interfaceBlock = static_cast<unsigned int*>(::operator new(4));
    *interfaceBlock = m_InterfaceState;
    g_ClientInterface->SendCommonSetInterfaceState(sessionID,
                                                    reinterpret_cast<unsigned char*>(interfaceBlock), 4);

    // FUN_06d43650(5, ...): the character-loaded broadcast hands the controllers the
    // open reader.
    pub::Controller::PlayerLoadMessage event;
    event.playerID = sessionID;
    event.reader = &reader;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOAD, &event);

    if (buffer.m_File != nullptr) {
        fclose(buffer.m_File);
        buffer.m_File = nullptr;
    }
    return true;
}

// ===========================================================================
// PlayerData::create_new_character -- retail FUN_06d4b790, thiscall on the PlayerData.
// Only caller: PlayerDB::create_new_character, .text:06d541a0. Writes
// <account dir>\<name hash>.fl from (MP)NewCharacter.fl with the %%...%% placeholders
// substituted from NewChar::TheDB.
// ===========================================================================
// Helpers local to this file.
namespace {

// FUN_06d464f0: <accounts root>\<account dir> for an account name (the FUN_06d46370
// hash inlined in MP, wcstombs in SP).
void BuildAccountDirForName(char* out, wchar_t const* accountName) {
    char accountDirName[0x104];
    if (IsMPServer())
        Server_AccountDirName(accountDirName, accountName);
    else
        wcstombs(accountDirName, accountName, 0x104);
    _makepath(out, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);
}

} // namespace

bool PlayerData::CreateNewCharacter(CreateCharacterInfo const& info) {
    // Retail's `this == NULL` arm (empty directory) is unreachable: the only caller
    // passes &m_PlayerArray[SessionId - 1].
    char accountDir[0x104];
    BuildAccountDirForName(accountDir, m_AccountName);

    // The file name is the FUN_06d46370 hash of the new character's name, in SP too.
    char hashName[0x104];
    Server_AccountDirName(hashName, info.name);
    std::string fileName(hashName);
    fileName.append(".");
    fileName.append("fl");

    // Retail uses one buffer as both directory and destination.
    char path[0x104];
    _makepath(path, nullptr, accountDir, hashName, "fl");
    _strlwr(hashName);

    // NewChar::TheDB find slots 0, 1, 3, 2 (Common.dll's Load, .text:063149d0, fills
    // [Faction], [Package], [Pilot] and every faction `base`); NewCharDB.h
    // declares them in slot order.
    NewChar::IDatabase const* database = NewChar::g_TheDB;
    NewCharFaction const* faction = database->FindFaction(info.factionID);
    NewCharPackage const* package = database->FindPackage(info.packageID);
    NewCharExtra const* homeBase = database->FindExtra(info.baseID);
    NewCharPilot const* pilot = database->FindPilot(info.pilotID);

    // Only all four missing returns early with no file.
    if (faction == nullptr && package == nullptr && homeBase == nullptr && pilot == nullptr)
        return false;

    bool result = false;
    {
        CSaveGameWriter writer;
        if (writer.Open(path)) {
            // The template beside the exe.
            char modulePath[0x104];
            GetModuleFileNameA(nullptr, modulePath, 0x104);
            char drive[_MAX_DRIVE];
            char dir[0x104];
            _splitpath(modulePath, drive, dir, nullptr, nullptr);
            char templatePath[0x104];
            _makepath(templatePath, drive, dir,
                      SinglePlayer() ? "NewCharacter.fl" : "MPNewCharacter.fl", nullptr);

            CSaveFileBuffer templateObject;
            INIReader reader;

            // The same FLS1 / FLSG / plain three-way FUN_06d47120 uses.
            bool opened = false;
            templateObject.m_File = fopen(templatePath, "rt");
            if (templateObject.m_File != nullptr) {
                char magic[4] = { 0, 0, 0, 0 };
                fread(magic, 1, 4, templateObject.m_File);
                if (memcmp(magic, g_Server_FLS1Magic, 4) == 0) {
                    fclose(templateObject.m_File);
                    templateObject.m_File = fopen(templatePath, "rb");
                    if (templateObject.m_File != nullptr) {
                        templateObject.ReadTail(4);
                        templateObject.Encode();
                        opened = true;
                    }
                } else if (memcmp(magic, "FLSG", 4) != 0) {
                    // Plain text. "FLSG" skips to the finalize, the file left open
                    // until teardown.
                    templateObject.ReadTail(0);
                    opened = true;
                }
            }

            if (opened) {
                reader.OpenMemory(templateObject.m_Contents.c_str(),
                                   (unsigned int)templateObject.m_Contents.size());
                // Any one missing: result stays false, but the (empty) output is
                // still finalized below.
                if (faction != nullptr && package != nullptr && homeBase != nullptr &&
                    pilot != nullptr) {
                    FILE* const out = writer.m_File;
                    // Retail never clears this between keys: a key with no values
                    // prints whatever the previous key joined. Its first contents are
                    // stack garbage in retail; "" is the only defined choice.
                    char joined[0x400];
                    joined[0] = '\0';
                    while (reader.ReadHeader()) {
                        fprintf(out, "\n[%s]\n", reader.GetHeaderPtr());
                        while (reader.ReadValue()) {
                            char const* const key = reader.GetNamePtr();
                            if (_stricmp(key, "%%Package%%") == 0) {
                                // Ship, then the loadout (package +0x10 / +0x20).
                                fprintf(out, "%s = %s\n", "ship_archetype", package->ship.c_str());
                                // No null test on Loadout::Get.
                                Loadout::Map const* map =
                                    Loadout::Get(Loadout::GetID(package->loadout.c_str()));
                                for (std::vector<EquipDesc>::const_iterator it = map->items.begin();
                                     it != map->items.end(); ++it) {
                                    // An unknown archetype is skipped.
                                    Archetype::CEquipmentArchetype const* equipment =
                                        Archetype::GetEquipment(it->m_ArchID);
                                    if (equipment == nullptr)
                                        continue;
                                    char line[0x100];
                                    if (it->m_Equipped) {
                                        sprintf(line, "%u, %s", equipment->m_Nickname.m_ID, it->m_Hardpoint);
                                        fprintf(out, "%s = %s\n", "equip", line);
                                    } else {
                                        sprintf(line, "%u, %d", equipment->m_Nickname.m_ID, it->m_Count);
                                        fprintf(out, "%s = %s\n", "cargo", line);
                                    }
                                }
                                continue;
                            }

                            // Every value, substituted, joined with ", ".
                            int const count = (int)reader.GetNumParameters();
                            for (int index = 0; index < count; ++index) {
                                if (index == 0)
                                    joined[0] = '\0';
                                else
                                    strcat(joined, ", ");
                                char const* value = reader.GetValueString((unsigned int)index);
                                char scratch[0x400];
                                if (value[0] == '%') {
                                    if (_stricmp(value, "%%Name%%") == 0) {
                                        WideToHex(info.name, scratch);
                                        value = scratch;
                                    } else if (_stricmp(value, "%%Faction%%") == 0) {
                                        value = faction->repGroup.c_str();        // faction +0x08
                                    } else if (_stricmp(value, "%%Money%%") == 0) {
                                        sprintf(scratch, "%u", (unsigned int)package->money); // package +0x2c
                                        value = scratch;
                                    } else if (_stricmp(value, "%%Base_Costume%%") == 0) {
                                        value = pilot->body.c_str();              // pilot +0x08
                                    } else if (_stricmp(value, "%%Comm_Costume%%") == 0) {
                                        value = pilot->comm.c_str();              // pilot +0x28
                                    } else if (_stricmp(value, "%%Voice%%") == 0) {
                                        value = pilot->voice.c_str();             // pilot +0x48
                                    } else if (_stricmp(value, "%%Home_System%%") == 0) {
                                        // A missing base or system keeps the literal
                                        // placeholder.
                                        Universe::IBase const* base = Universe::GetBase(info.baseID);
                                        if (base != nullptr) {
                                            // IBase vt+0x10 / ISystem vt+0x08 are the
                                            // port's SystemId / Nickname fields.
                                            Universe::ISystem const* system =
                                                Universe::GetSystem(base->m_SystemID);
                                            if (system != nullptr)
                                                value = system->m_Nickname;
                                        }
                                    } else if (_stricmp(value, "%%Home_Base%%") == 0) {
                                        // Home-base record +0x08.
                                        value = homeBase->value.c_str();
                                    }
                                }
                                strcat(joined, value);
                            }
                            fprintf(out, "%s = %s\n", key, joined);
                        }
                        fprintf(out, "\n");
                    }
                    result = true;
                }
                reader.Close();
            }

            // Encode-and-rewrite on every path that opened the output.
            writer.Close();

            if (templateObject.m_File != nullptr) {
                fclose(templateObject.m_File);
                templateObject.m_File = nullptr;
            }
        }

        if (result) {
            ReloadSavedCharacter(fileName.c_str());
            if (!SinglePlayer()) {
                g_Fdump(FDUMP_NOTICE, "LOG: Create character on account %S (\"%s\")\n",
                      m_AccountName, path);
            }
        }
        // The writer's destructor finds its FILE* already null.
    }
    return result;
}
