// The character-file family: the parser that reads a saved character into the slot's record
// container, the login-scan and post-save wrappers around it, the save wrappers that end in the
// serializer, and the record-to-live-slot copy that CharacterSelect runs.
//
// Retail: Server.dll, class PlayerData.

#include "../include/common_pubai.h"
#include "../include/server_pub.h"          // Players (PlayerDB::operator[])
#include "../include/server_playerdata.h"
#include "../include/server_savefile.h"        // FLS1, account paths, last saved path
#include "../include/common_net.h"             // IsMPServer
#include "../include/common_universe.h"
#include "../include/common_archetype.h"
#include "../include/common_cobject.h"         // SubObjectID::EquipIdMaker
#include "../include/common_goods.h"           // Loadout::ReadEquipLine / ReadCargoLine
#include "../include/common_ini.h"             // INI_Reader, StringAlloc, RefreshLoadingProgress
#include "../include/common_misc.h"            // HexToWide, safe_strcpy
#include "../include/common_id.h"              // CreateID, MakeLocationID, ID_String
#include "../include/common_csys.h"            // EulerMatrix
#include "../include/common_reputation.h"      // Reputation::*, CostumeDescriptions
#include "../include/common_text.h"            // FmtStr
#include "../include/common_newchar.h"         // NewChar::TheDB
#include "../include/server_types.h"    // SCreateCharacterInfo
#include "../include/dacom.h"                  // FDUMP
#include "../include/rpc_iclient.h"            // IClient slots 91 / 92 / 97 / 98
#include "../include/msvcrt_compat.h"          // MsvcrtAtoi (retail MSVCRT.DLL atoi wraps)
#include "server_internal.h"
#include "../include/string_ids.h"

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cwchar>
#include <ctime>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The character-file entry points of Server.dll: PlayerData members, declared in
// server_playerdata.h. Server-internal, not exported. One port per retail function:
//
//   FUN_06d47120  PlayerData::LoadSaveRecord       the character-file parser
//   FUN_06d48d50  PlayerData::LoadSavedCharacter   login scan: one file -> record
//   FUN_06d4b5a0  PlayerData::ReloadSavedCharacter the post-save reload
//   FUN_06d4c800  PlayerData::SaveGame             named save / "SaveXXXX" search
//   FUN_06d4c600  PlayerData::MissionSave          save + copy to AutoSave.fl
//   FUN_06d4c430  PlayerData::AutoSave             the autosave
//   FUN_06d4c5f0  PlayerData::SkipNextAutosave     the one-shot skip latch
//   FUN_06d4b790  PlayerData::create_new_character   new-character template expansion
//   FUN_06d4a5d0  PlayerData::SelectCharacter      head + MP front (server_playerdb.cpp)
//                 PlayerData::LoadSelectedCharacter its tail (.text:06d4aa85 ..)
//                 PlayerData::ApplySavedCharacter  its record -> slot copy
//   FUN_06d4b520  PlayerData::SendVisitedState     IClient +0x170
//   FUN_06d50740  PlayerData::SendMissionLog       IClient +0x184 (+ FUN_06d50850)
//                 (.text:06d4ac77 .. .text:06d4b089)
//
// The writer they all end in is PlayerData::SerializeToFile (retail FUN_06d4ccd0,
// server_playerdb.cpp).

// Retail never parses onto the live slot: it parses into the 0x398-byte record in the
// map at PlayerData+0x50 (PlayerData::SavedCharacter), keyed by file name, and
// CharacterSelect copies that record onto the slot later.
//
// FUN_06d4a5d0's head and MP-only front (.text:06d4a652 .. .text:06d4aa85) are
// PlayerData::SelectCharacter (server_playerdb.cpp); its tail is
// PlayerData::LoadSelectedCharacter below.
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
// (FUN_06d48960 ReadTail, FUN_06d48b60 Encode) are in server_savefile.h/.cpp.

} // namespace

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
    PlayerData::SavedCharacter* m_Record;
    unsigned int m_GroupID;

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
    name.length = 0;
    name.data[0] = '\0';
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
    list.m_Items.insert(list.m_Items.end(), EquipDesc());
    EquipDesc& item = list.m_Items.back();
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
                callback.m_Record = &record;
                callback.m_GroupID = ::Reputation::GetID(groupName);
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
                    record.voice.length = 0;
                    record.voice.data[0] = '\0';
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
    m_Equipment.m_Items = record.equipment.m_Items;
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
    m_StartingRing = record.startingRing;                           // +0x414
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
    struct CharacterLoadedEvent {
        unsigned int sessionID;
        INIReader* reader;
    };
    CharacterLoadedEvent event;
    event.sessionID = sessionID;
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
    // [Faction], [Package], [Pilot] and every faction `base`); common_newchar.h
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
