// PlayerData: the per-player record of Server.dll (equipment, ship, mission log, trade offer,
// group, account, selected character, collision groups, ...).
//
// The offsets in the comments are retail's. PlayerDB, the account classes and the save-game entry
// points are in server_playerdb.h; the character-file loader is
// src/Server/server_characterfile.cpp.
//
// Retail: Server.dll, class PlayerData.

#pragma once

#include "IServerTypes.h"   // CHARACTER_ID (PlayerData::m_SelectedCharacter)
#include "Common/Goods.h"            // EquipDescList (PlayerData::equipment, +0x278)
#include "Common/Archetype.h"        // SubObjectID::EquipIdMaker (+0x3C8), CollisionGroupDesc
#include "Common/Text.h"             // FmtStr (PlayerData::m_MissionLog, +0x390)

#include <cstddef>
#include <list>
#include <map>
#include <string>
#include <vector>

class CPlayerTradeOffer;   // common_tradeoffer.h (PlayerData::m_TradeOffer, +0x3CC)
class Vector;              // common_ini.h (PlayerData::CheckPositionBound)
class CharacterSet;       // server_characterset.h (PlayerData::BuildCharacterSet)
class CPlayerGroup;        // server_pub.h (PlayerData::m_Group)
class CAccount;            // server_playerdb.h (PlayerData::m_Account)

// Why PlayerData::CheckForCheats reports a player. The values index the reason texts of
// PlayerData::ReportCheat (.data:06d8d430).
enum CheatReason {
    CHEAT_REASON_NONE = 0,
    CHEAT_REASON_SHIP_RELATED = 1,              // the equipment is worth more than m_TotalEarned
    CHEAT_REASON_NOT_SOLD_ON_BASE = 2,          // ship or equipment the base does not sell
    CHEAT_REASON_EXCEEDS_SHIP_SPECS = 3,        // equipment the ship cannot mount
    CHEAT_REASON_SHIP_CAPACITY_EXCEEDED = 4,    // cargo over the hold size
};

// ---------------------------------------------------------------------------
// PlayerData — retail's `struct PlayerData` (0x418 bytes, stride of the Server.dll
// `Players` array). This header is the only definition; do not re-declare it in a .cpp.
//
// Retail keeps one player table in Server.dll: the exported `PlayerDB Players`
// (.data:06d90260, ordinal 352) whose first member is a pointer to the heap array that
// PlayerDB::init (0x06d510c0) allocates (count dword, then maxPlayers*0x418 bytes). The
// port's single store lives in PlayerDB (src/Server/server_playerdb.cpp); `PlayerSlot`
// below is a compatibility alias.
//
// Offsets in the comments are retail PlayerData offsets in the two bases Server.dll uses:
//   * `+0xNNN` — from the slot base, as PlayerData methods address `this`.
//   * `-0xNN`  — from the end of the slot, as the array walkers address it
//                (`IMUL EAX,idx,0x418` then `[EAX + Players - 0xNN]`); == +(0x418 - 0xNN).
// The port does not reproduce the retail byte layout: retail embeds VC6 std::string /
// std::list members, and this struct uses modern STL in a port-native order.
// ---------------------------------------------------------------------------
struct PlayerData {
public:
    // Visit tracking: an entry of the pending queue m_VisitedStates (see m_VisitMap).
    struct VisitedState {
        unsigned int systemID;
        unsigned char visitFlags;
    };

    // ------------------------------------------------------------------
    // The saved characters found in this player's account directory: the map at +0x50
    // keyed by CHARACTER_ID (the `.fl` file name). FUN_06d48d50 inserts the key, hands the
    // record to the save-file parser FUN_06d47120 and erases it again when the parse fails.
    // Login does not apply any of this to the live state: FUN_06d48e80 runs the whole scan
    // and then zeroes +0x3E0..+0x3FC.
    //
    // The value is the whole retail record (0x398 bytes; node 0x5a8 = 0xc links + 0x200 key
    // + record), filled by FUN_06d47120 and copied onto the live slot by FUN_06d4a5d0;
    // defaults from the record ctor FUN_06d46ab0. Offsets are record offsets; only order and
    // values are retail's. "(ctor: untouched)" fields are left to the per-[Player] reset.
    // ------------------------------------------------------------------
    struct SavedCharacter {
        char fileName[0x200];                        // +0x000 ctor "" ; FUN_06d48d50 safe_strcpy's the file name here
        std::wstring name;                           // +0x200 `name`, HexToWide'd
        std::wstring description;                    // +0x210 `description`, HexToWide'd
        unsigned int descripStrID;                   // +0x220 `descrip_strid`
        unsigned int timestampLow;                   // +0x224 `tstamp` value 1
        unsigned int timestampHigh;                  // +0x228 `tstamp` value 0
        unsigned int shipArchetype;                  // +0x22c `m_ShipArchetype`
        int money;                                   // +0x230 `money` (ftol of a float)
        int numKills;                                // +0x234
        int numMissionSuccesses;                     // +0x238
        int numMissionFailures;                      // +0x23c
        float hullStatus;                            // +0x240 ctor 1.0f
        // +0x244 / +0x260 are Common.dll EquipDescLists: the record's EH funclets destroy
        // them with the imported EquipDescList::~EquipDescList.
        EquipDescList equipment;                     // +0x244 `equip` + `cargo`
        std::list<CollisionGroupDesc> collisionGroups;     // +0x250
        float baseHullStatus;                        // +0x25c ctor 1.0f
        EquipDescList baseEquipment;                 // +0x260 `base_equip` + `base_cargo`
        std::list<CollisionGroupDesc> baseCollisionGroups; // +0x26c
        unsigned int baseID;                         // +0x278
        unsigned int lastBaseID;                     // +0x27c
        unsigned int locationID;                     // +0x280
        unsigned int systemID;                       // +0x284
        Vector position;                             // +0x288 (ctor: untouched)
        Matrix orientation;                          // +0x294 (ctor: untouched)
        unsigned int startingRing;                   // +0x2b8 an ID_String; ctor ID_String::clear
        unsigned int rank;                           // +0x2bc
        std::vector< ::Reputation::Relation> relations; // +0x2c0 `house` / `group` / `initial_rep`
        unsigned int repGroup;                       // +0x2d0 ctor 0xffffffff
        Costume comCostume;                          // +0x2d4 the `com_*` keys
        FixedString<32> voice;                           // +0x308
        Costume baseCostume;                         // +0x32c the bare costume keys
        SubObjectID::EquipIDMaker equipIDMaker;      // +0x360 ctor 0x21 (Common.dll 0xd4580)
        std::string weaponGroups;                    // +0x364 `wg` lines, verbatim
        std::list<FmtStr> missionLog;                // +0x374 `log`
        unsigned int interfaceValue;                      // +0x380 (ctor: untouched)
        std::map<unsigned int, unsigned char> visits; // +0x384 `visit`

        // FUN_06d46ab0. What retail leaves uninitialised (Position, Orientation,
        // Interface, accessory slots past the count) is zeroed here.
        SavedCharacter()
            : name(), description(), descripStrID(0), timestampLow(0), timestampHigh(0),
              shipArchetype(0), money(0), numKills(0), numMissionSuccesses(0),
              numMissionFailures(0), hullStatus(1.0f), equipment(), collisionGroups(),
              baseHullStatus(1.0f), baseEquipment(), baseCollisionGroups(), baseID(0),
              lastBaseID(0), locationID(0), systemID(0), startingRing(0), rank(0),
              relations(), repGroup(0xffffffff), equipIDMaker(), weaponGroups(),
              missionLog(), interfaceValue(0), visits() {
            fileName[0] = '\0';
            position = {0.0f, 0.0f, 0.0f};
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 3; ++col)
                    orientation.e[row][col] = 0.0f;
            comCostume = Costume();
            baseCostume = Costume();
            voice.length = 0;
            voice.data[0] = '\0';
        }
    };

    // FUN_06d494f0 -- the element constructor PlayerDB::init runs over every slot.
    // Defined in src/Server/server_playerdb.cpp.
    PlayerData();
    // FUN_06d50e90 -- the element destructor PlayerDB::free runs. Its first act is the
    // slot teardown FUN_06d49230 (teardown); the member destructors follow.
    ~PlayerData();

    // ---------------------------------------------------------------------------
    // Member functions. Retail has these as thiscall members of PlayerData; none of them
    // is exported, so the names are the port's, in the style of Server.dll's exported ones.
    // ---------------------------------------------------------------------------

    // FUN_06d4efc0. Appends one EquipDesc to the slot's list and returns the sub-object id it
    // was given (SUBOBJ_ID_NONE when the MP gate refuses).
    //   bMission -- stored in EquipDesc::bMission (+0x18). When clear and
    //     arch_is_combinable(ArchId), reuses the Id of an existing stack found with
    //     find_matching_cargo(ArchId, 0, 1.0f); otherwise mints a fresh id from
    //     m_EquipIDMaker. Retail then reuses that stack slot for the combinable flag it
    //     passes to add_equipment_item (1 on the combining path, 0 otherwise).
    //   bNotify -- fires IClient slot 26 (+0x68) with (m_ClientID, add_equipment_item's
    //     return, &Desc).
    unsigned short AddEquipment(unsigned int archID, CacheString const& hardpoint, int count,
                                 float health, unsigned char equipped, bool mission,
                                 bool notify);

    // FUN_06d4f100. remove_equipment_item(Id, Count); IClient slot 27 (+0x6c) with
    // (m_ClientID, result, Id, Count) when bNotify.
    void RemoveEquipment(unsigned short id, int count, bool notify);

    // FUN_06d4f260. find_matching_cargo(ArchId, Count, Health), FDUMP on a miss, else
    // PlayerData::RemoveEquipment(hit->Id, Count, bNotify).
    void RemoveCargo(unsigned int archID, int count, float health, bool notify);

    // FUN_06d4f170. find_equipment_item(Id) then set_hardpoint/set_count/set_status/
    // set_equipped; FDUMPs when the id is absent.
    void ModifyEquipment(unsigned short id, CacheString const& hardpoint, int count, float health,
                          unsigned char equipped);

    // FUN_06d4fc30. No MP gate.
    void SnapshotEquipment();

    // FUN_06d4f560, FUN_06d4f460, FUN_06d4f480, FUN_06d4f4e0: +0x320 = total equipment
    // value; cash read with the [0, 999999999] clamp; cash set / adjusted with the MP gate,
    // the clamp, IClient SETCASH (slot 77) and controller message 0.
    void ResetTotalEarned();
    int GetCash() const;
    void SetCash(int cash);
    void AdjustCash(int amount, bool countEarned);

    // FUN_06d498f0: the MP position bound SPObjUpdate applies. Retail takes three stack
    // arguments but reads only the position. Returns false after destroying the ship when the
    // position is out of bounds.
    bool CheckPositionBound(Vector const* position);

    // FUN_06d4a200, PlayerData::ReloadShipData by its FDUMP text. Puts the ship back to the
    // selected character's last-base loadout; the save serializer calls it for a dead MP ship.
    void ReloadShipData();

    // FUN_06d4f430. Sets Health on the collision group GroupId in the list at +0x26C;
    // silently does nothing when the id is absent. Only caller: StarSystem::DamageObject.
    void SetCollisionGroupHealth(unsigned short groupID, float health);

    // FUN_06d4ed10. Stores the relative hull health at +0x268 and, when bNotify, fires
    // IClient slot 22 (+0x58) with (m_ClientID, the same dword). No MP gate.
    void SetRelativeHealth(float relativeHealth, bool notify);

    // FUN_06d50af0. With a live trade offer at +0x3CC, calls
    // IServerImpl::TerminateTrade(m_ClientID, 0) on the `Server` singleton.
    void TerminateTrade();

    // FUN_06d50a40 (one stack argument). Cancels this session's outbound trade request:
    // notifies the partner through IClient slot 108 (+0x1b0), optionally removes this session
    // from the partner's inbound list, and clears +0x3D0.
    void CancelTradeRequest(bool dropPartnerEntry);

    // FUN_06d50920. Cancels any outbound request (FUN_06d50a40 with the bool set, inlined),
    // then -- only when the target's client id is non-zero -- adds this session to the
    // target's inbound list, sets +0x3D0 = TargetId and notifies the target through IClient
    // slot 107 (+0x1ac).
    void SetTradeRequest(unsigned int targetID);

    // FUN_06d4f320. Replaces the list at +0x26C wholesale and reports it with IClient
    // slot 23 (+0x5c). No gate of its own.
    void SetCollisionGroups(std::list<CollisionGroupDesc> const& groups);

    // FUN_06d4ec10. Validates the archetype and, when it differs from the current one,
    // refills +0x26c with the hull's undamaged collision groups.
    void SetShipArch(unsigned int shipArch);

    // FUN_06d4eeb0. Replaces the slot's whole equipment list with NewList, minting a fresh
    // EquipIdMaker id for every element that carries SUBOBJ_ID_NONE.
    void LoadEquipment(EquipDescList const& newList);

    // The prologue of FUN_06d4ccd0. True when a cheat was detected, in which case retail's
    // save refuses to run.
    bool CheckForCheats();

    // The four detectors CheckForCheats runs, in its order (server_playerdb.cpp).
    // FUN_06d50120: an equipped shield or gun outranks the hull's best special hardpoint.
    bool EquipmentExceedsShipSpecs() const;
    // FUN_06d4fd20: ship or equipment the current base does not sell.
    bool EquipmentNotSoldOnBase() const;
    // FUN_06d4faf0: cash plus the equipment and 0.8 of the hull priced at the current base,
    // saturating at 999999999; 0 when not on a base.
    int TotalEquipmentValue() const;
    // FUN_06d4faa0: cargo over the hull's hold size.
    bool HoldOverCapacity() const;

    // FUN_06d4b450. Drains the pending-visit queue (+0x3B8) into the committed map (+0x3A0),
    // ORing 8 into every entry's flags. FUN_06d4ccd0 inlines the same drain before
    // serializing the map.
    void FlushPendingVisits();

    // FUN_06d4b200. Folds the committed byte for Key into Flags and answers false only when
    // both 0x10 and 0x08 are then set.
    bool ShouldQueueVisit(unsigned int key, unsigned char flags) const;

    // FUN_06d4b270. Appends {Key, Flags} to the pending-visit vector.
    void QueueVisit(unsigned int key, unsigned char flags);

    // FUN_06d4ccd0 (server_playerdb.cpp). FileName is a base file name, not a path: the function
    // builds the destination from GetUserDataPath, "Accts" / "Accts\MultiPlayer" and the
    // account directory, and appends ".fl" in single player. False when the cheat gate fires
    // or the file cannot be opened.
    bool SerializeToFile(char const* fileName, wchar_t const* description,
                           unsigned int descripStrID);

    // Retail FUN_06d47120 (thiscall on the PlayerData, `RET 8`). Parses the
    // character file at Path into Record. Returns true when a [Player] section was
    // seen (the byte set at .text:06d472ea).
    bool LoadSaveRecord(char const* path, SavedCharacter& record);

    // Retail FUN_06d48d50 (thiscall, `RET 8`): parse <Dir>\<FileName> into
    // m_SavedCharacters[FileName]; on failure warn and erase the entry.
    bool LoadSavedCharacter(char const* dir, char const* fileName);

    // Retail FUN_06d4b5a0 (thiscall, `RET 4`): re-read a file the slot has just
    // written into its own record container.
    void ReloadSavedCharacter(char const* fileName);

    // Retail FUN_06d4c800 (thiscall, `RET 0xc`). Name "" picks a free "Save%04x".
    bool SaveGame(char const* name, wchar_t const* description, unsigned int descripStrID);

    // Retail FUN_06d4c600 (thiscall, `RET 4`). Returns CopyFileA's result, or false
    // when the save itself failed.
    bool MissionSave(unsigned int descripStrID);

    // Retail FUN_06d4c430 (thiscall, `RET`).
    bool AutoSave();

    // Retail FUN_06d4c5f0: `MOV byte ptr [ECX + 0x340],0x1 / RET`.
    void SkipNextAutosave();

    // The record -> live slot copy of retail FUN_06d4a5d0 (.text:06d4ac77 ..
    // .text:06d4b089), including the rep-vibe rebuild. SessionId is the worker's
    // own stack argument (.text:06d4acef `MOV ECX,[ESP + 0x192c]`).
    void ApplySavedCharacter(SavedCharacter const& record, unsigned int sessionID);

    // Retail FUN_06d4b520 (thiscall, `RET 4`): the visit map packed as {count,
    // {u32 id, u8 flags}...} into an operator-new block sent by IClient +0x170.
    void SendVisitedState(unsigned int sessionID);

    // Retail FUN_06d50740 (thiscall, `RET 4`): the mission log flattened by
    // AppendMissionLogData into an operator-new block sent by IClient +0x184.
    void SendMissionLog(unsigned int sessionID);

    // The tail of retail FUN_06d4a5d0 (.text:06d4aa85 .. .text:06d4b1fa), which the
    // SP and MP paths share: re-open the record's file, the SP [Time] / feelings
    // load (FUN_06d44810), the record copy, the visited / weapon-group / mission-log
    // / interface packets and controller event 5. Returns true (.text:06d4b1e2).
    bool LoadSelectedCharacter(SavedCharacter const& record, unsigned int sessionID);

    // Retail FUN_06d4b790 (thiscall, `RET 4`), called only by
    // PlayerDB::create_new_character (.text:06d541a0): expands the exe-side
    // NewCharacter.fl / MPNewCharacter.fl template into
    // <account dir>\<FUN_06d46370(Info.Name)>.fl, FLS1-encodes it, and on success
    // reloads it into m_SavedCharacters through FUN_06d4b5a0.
    bool CreateNewCharacter(CreateCharacterInfo const& info);

    // Retail FUN_06d4a4a0 (thiscall, `RET 4`) -- MP only: leave the world
    // (system, base, trade, events 0x3a / 8 / 7, group logout, player-list
    // removal) and clear +0x64. Defined in server_playerdb.cpp, next to logout.
    void DeselectCharacter(unsigned int sessionID);

    // Retail FUN_06d4a5d0 (thiscall, `RET 8`), IServerImpl::CharacterSelect's worker:
    // find the record (miss -> false); in MP leave the world if a character is
    // selected, drop from the player lists when the id changes, assign +0x64,
    // IClient +0x1c0 and the reputation / player-list exchange with every session;
    // then the shared tail PlayerData::LoadSelectedCharacter. Defined in
    // server_playerdb.cpp, next to PlayerData::DeselectCharacter.
    bool SelectCharacter(CharacterID const& id, unsigned int sessionID);

    // Retail FUN_06d499c0 (thiscall, `RET 4`), IServerImpl::CharacterInfoReq's
    // worker (.text:06d452aa): in MP with a selected character, autosave and leave
    // the world; then one CharacterSet::CharacterInfo per saved character, sorted
    // Restart.fl first, AutoSave.fl next, then newest first; the failed-save
    // counter moves into Out.SaveFailureCount. Defined in server_playerdb.cpp.
    void BuildCharacterSet(CharacterSet& out);

    // Retail FUN_06d49f60 (thiscall, `RET 8`), IServerImpl::DestroyCharacter's
    // worker: deselect if selected, find the record, refuse Restart.fl, drop the
    // character from Players' id map and its account, unlink the file, erase the
    // record, FDUMP in MP. Defined in server_playerdb.cpp.
    bool DestroyCharacter(CharacterID const& id, unsigned int sessionID);

    // FUN_06d48d20: outside single player, IClient::PushToClient(m_ClientID, a null packet).
    // Defined in server_playerdb.cpp.
    void SendClientNullPacket();

    // FUN_06d4eda0: the character's name from its reputation vibe, or the ">>>BAD   NAME<<<"
    // fallback. Defined in server_chat.cpp.
    const wchar_t* GetCharacterName() const;

    // FUN_06d4a1e0: true in single player, otherwise whether a character is selected. Defined
    // in server_chat.cpp.
    bool HasSelectedCharacter() const;

    // The gate four of the equipment functions open with: single player, or a selected
    // character. Inlined in retail.
    bool EquipGateOpen() const;

    // FUN_06d48e80; only caller PlayerDB::load_user_data. Defined in server_playerdb.cpp.
    unsigned char LoginAccount(const char* accountDir, const LoginInfo& info,
                                unsigned int sessionID);

    // m_EquipIDMaker.CreateEquipID(); inlined in retail.
    unsigned short NextEquipID();

    // FUN_06d4f570; its only caller is the cheat gate of the save. Defined in
    // server_playerdb.cpp.
    void ReportCheat(CheatReason reason);

    // FUN_06d49230: the slot teardown the destructor runs first. Defined in server_playerdb.cpp.
    void Teardown();

    // FUN_06d508a0 (thiscall, RET 8): ORs visitFlags into the committed byte for systemID
    // (+0x3A0), inserting the key when absent. Defined in server_playerdb.cpp.
    void MergeVisitFlags(unsigned int systemID, unsigned char visitFlags);

    // FUN_06d505a0 (thiscall, RET 8), IServerImpl::SetMissionLog's worker: op 0 clears the
    // log, op 1 pushes a signed count of entries to its front. Defined in
    // server_characterfile.cpp.
    void ApplyMissionLogUpdate(unsigned char* data, int dataLen);

    // ---------------------------------------------------------------------------
    // Accessors.
    // ---------------------------------------------------------------------------

    // Location and ship.
    unsigned int GetCurrentLocation() const { return m_CurrentLocation; }
    void SetCurrentLocation(unsigned int value) { m_CurrentLocation = value; }
    unsigned int GetCurrentBase() const { return m_CurrentBase; }
    void SetCurrentBase(unsigned int value) { m_CurrentBase = value; }
    unsigned int GetSystemID() const { return m_SystemID; }
    void SetSystemID(unsigned int value) { m_SystemID = value; }
    unsigned int GetEnteredBaseID() const { return m_EnteredBaseID; }
    void SetEnteredBaseID(unsigned int value) { m_EnteredBaseID = value; }
    void SetLastBaseID(unsigned int value) { m_LastBaseID = value; }
    unsigned int GetExitedBaseID() const { return m_ExitedBaseID; }
    void SetExitedBaseID(unsigned int value) { m_ExitedBaseID = value; }
    unsigned int GetShipObjectID() const { return m_ShipObjectID; }
    void SetShipObjectID(unsigned int value) { m_ShipObjectID = value; }
    unsigned int GetCreatedShipID() const { return m_CreatedShipID; }
    void SetCreatedShipID(unsigned int value) { m_CreatedShipID = value; }
    // Retail keeps an ID_String at +0x414; the member is its one dword (see m_StartingRing).
    IDString const& GetStartingRing() const { return reinterpret_cast<IDString const&>(m_StartingRing); }
    Vector const& GetInitialPos() const { return m_InitialPos; }        // FUN_06d4ebe0
    void SetInitialPos(Vector const& value) { m_InitialPos = value; }
    Matrix const& GetInitialOrnt() const { return m_InitialOrnt; }      // FUN_06d4ebf0
    void SetInitialOrnt(Matrix const& value) { m_InitialOrnt = value; }

    // Ship, equipment and appearance.
    unsigned int GetShipArchetype() const { return m_ShipArchetype; }   // FUN_06d4ed90
    float GetRelativeHealth() const { return m_RelativeHealth; }        // FUN_06d4ed00
    EquipDescList const& GetEquipment() const { return m_Equipment; }   // FUN_06d4efb0
    std::list<CollisionGroupDesc> const& GetCollisionGroups() const { return m_CollisionGroups; }  // FUN_06d4f420
    Costume const& GetCostume() const { return m_Costume; }
    // pub::Player::SetMonkey / SetRobot write single part ids.
    void SetCostumePart(unsigned int index, unsigned int partID) { m_Costume.m_PartIDs[index] = partID; }
    // For CostumeDescriptions::GetCostume, which fills the costume in place (pub::Player::SetTrent).
    Costume& GetMutableCostume() { return m_Costume; }
    Costume const& GetComCostume() const { return m_ComCostume; }
    char const* GetVoice() const { return m_Voice; }

    // Rank, statistics, reputation.
    unsigned int GetRankLevel() const { return m_RankLevel; }           // FUN_06d4ec00
    void SetRankLevel(unsigned int value) { m_RankLevel = value; }
    int GetMoneyNeededToNextRank() const { return m_MoneyNeededToNextRank; }
    void SetMoneyNeededToNextRank(int value) { m_MoneyNeededToNextRank = value; }
    float GetDifficultyScale() const { return m_DifficultyScale; }
    void SetDifficultyScale(float value) { m_DifficultyScale = value; }
    int GetNumKills() const { return m_NumKills; }
    void SetNumKills(int value) { m_NumKills = value; }
    int GetNumMissionSuccesses() const { return m_NumMissionSuccesses; }
    void SetNumMissionSuccesses(int value) { m_NumMissionSuccesses = value; }
    int GetNumMissionFailures() const { return m_NumMissionFailures; }
    void SetNumMissionFailures(int value) { m_NumMissionFailures = value; }
    int GetRepVibe() const { return m_RepVibe; }

    // Group.
    CPlayerGroup* GetGroup() const { return m_Group; }
    void SetGroup(CPlayerGroup* value) { m_Group = value; }
    unsigned int GetGroupMissionID() const { return m_GroupMissionID; }
    unsigned int GetGroupMissionSetBy() const { return m_GroupMissionSetBy; }
    // The group mission pair (+0x408 / +0x40C), mission first. Retail has no such function.
    // Defined in server_playerdb.cpp.
    void SetGroupMission(unsigned int missionID, unsigned int setBy);

    // Session, account and character.
    unsigned int GetClientID() const { return m_ClientID; }
    CAccount* GetAccount() const { return m_Account; }
    wchar_t const* GetAccountName() const { return m_AccountName; }
    CharacterID const& GetSelectedCharacter() const { return m_SelectedCharacter; }
    unsigned int GetCharacterID() const { return m_CharacterID; }
    // FUN_06d504f0: the std::string assign at +0x380.
    void SetWeaponGroupName(char const* text) { m_WeaponGroupName = text; }
    // FUN_06d50730 (retail takes the packet block and its length and stores its first dword).
    void SetInterfaceState(unsigned int value) { m_InterfaceState = value; }

    // Trade.
    CPlayerTradeOffer* GetTradeOffer() const { return m_TradeOffer; }
    void SetTradeOffer(CPlayerTradeOffer* value) { m_TradeOffer = value; }
    unsigned int GetTradeRequestPartner() const { return m_TradeRequestPartner; }

private:
    struct LayoutCheck;

    // .text:06d4ce2b / .text:06d4b64a / .text:06d4c8f9 inline these in retail. Defined in
    // server_characterfile.cpp.
    void BuildAccountDirName(char* out) const;
    void BuildAccountDir(char* out) const;

    // Retail has no "active" flag or in-room / in-base flags: occupancy is m_ClientID
    // (+0x348) != 0 (PlayerDB::is_valid 0x06ce1a00) and the room / base tests are the
    // masked ids themselves (`TEST [slot-0x20],0x3fffffff`).
    unsigned int m_CurrentLocation;     // -0x20 (+0x3F8): location ID
    unsigned int m_CurrentBase;         // -0x2c (+0x3EC): base ID

    // Ship/character state.
    // Cash is an int: PlayerData::AdjustCash (0x06d4f4e0) adds plain dwords and clamps
    // against 999999999.
    int m_Cash;                          // -0xfc (+0x31c): cash, clamped [0, 999999999]
    unsigned int m_SystemID;            // -0x38 (+0x3E0): current system
    unsigned int m_ShipArchetype;       // -0x1b4 (+0x264): ship archetype ID

    // +0x3F4: the base the session entered through IServerImpl::BaseEnter.
    //   Written: BaseEnter (= base id), BaseExit, the internal-login clear FUN_06d48e80,
    //     the slot teardown and the slot ctor (= 0). CharacterSelect and PlayerDB::cleanup's
    //     undock (FUN_06d18880) leave it alone.
    //   Read: BaseEnter (`& 0x3fffffff` must be 0), BaseExit (!= 0, then == base), and the
    //     MP gate of ReqShipArch, ReqHullStatus, ReqCollisionGroups, ReqEquipment,
    //     ReqAddItem, ReqRemoveItem, ReqModifyItem, ReqSetCash and ReqChangeCash:
    //     `SinglePlayer() || dword != 0` (unmasked test).
    unsigned int m_EnteredBaseID;      // +0x3F4 (-0x24): base entered via BaseEnter, 0 = none

    // The ship FLID is m_ShipObjectID (+0x3E4).

    // Initial spawn position/orientation (SetInitialPos/SetInitialOrnt). The ctor and the
    // teardown store a zero Vector and a 3x3 identity.
    Vector m_InitialPos;                // -0xc8 (+0x350): initial position vector
    Matrix m_InitialOrnt;               // -0xbc (+0x35C): initial orientation matrix (3x3)

    // ------------------------------------------------------------------
    // +0x278: the session's EquipDescList -- mounted equipment and cargo alike. Server.dll
    // calls Common's EquipDescList members on [slot-0x1a0] (get_cargo_space_occupied,
    // find_matching_cargo, add/remove/find_equipment_item) and the slot reset runs its
    // ctor. Only the internal list node layout differs from retail (VC6 node = {_Next,
    // _Prev, value}); nothing outside Common.dll touches it. VC6 node-to-field mapping:
    //   node+0x0a -> EquipDesc::Id        node+0x0c -> EquipDesc::ArchId
    //   node+0x10 -> EquipDesc::Hardpoint node+0x14 -> EquipDesc::bEquipped
    //   node+0x18 -> EquipDesc::Health    node+0x1c -> EquipDesc::Count
    // ------------------------------------------------------------------
    EquipDescList m_Equipment;           // +0x278

    // ------------------------------------------------------------------
    // +0x26C: the hull's undamaged collision groups, a VC6 std::list. Only writer:
    // PlayerData::SetShipArch (.text:06d4ec10), which clears it and refills it through
    // EqObj::get_undamaged_collision_group_list(std::list<CollisionGroupDesc>&).
    // ------------------------------------------------------------------
    std::list<CollisionGroupDesc> m_CollisionGroups;   // +0x26C

    // +0x324 / +0x328: the "what the player had when they last landed" snapshot, written by
    // FUN_06d4fc30 (PlayerData::SnapshotEquipment): m_ShipArchetype, then a list assignment
    // from +0x278.
    unsigned int m_EquipSnapshotArch;  // +0x324: m_ShipArchetype at snapshot time
    EquipDescList m_EquipSnapshot;      // +0x328: equipment at snapshot time

    // +0x2E4: the session Costume. pub::Player::SetMonkey / SetRobot write m_PartIDs
    // through SetCostumePart; SetTrent passes the same address to
    // CostumeDescriptions::get_costume.
    Costume m_Costume;                   // +0x2E4

    // +0x28C: the second Costume, saved under the "com_" key prefix (com_body, com_head,
    // ...); the save serializer calls the costume writer FUN_06d46930 for +0x28C with
    // "com_" and for +0x2E4 with "".
    Costume m_ComCostume;               // +0x28C

    // +0x2C4: the `voice` nickname the save file records, an inline char buffer (retail
    // passes its address to the "%s = %s\n" fprintf); 0x20 bytes up to +0x2E4.
    char m_Voice[0x20];                  // +0x2C4

    // +0x2C0: the Length half of the TString<32> whose Data is `voice`; CharacterSelect's
    // record copy stores it.
    unsigned int m_VoiceLength;         // +0x2C0

    // Rank & difficulty (retail offsets +0x284, +0x3C4)
    unsigned int m_RankLevel;           // -0x194: player rank level
    int m_MoneyNeededToNextRank;     // -0x190: cash needed for next rank
    float m_DifficultyScale;            // +0x3C4: clamped [0.0, 2.0]

    // Stats
    int m_NumKills;                     // -0xe4: kill count
    int m_NumMissionSuccesses;         // -0xe0: mission success count
    int m_NumMissionFailures;          // -0xdc: mission failure count

    // Reputation
    int m_RepVibe;                      // -0x100: reputation vibe handle

    // Health. The ctor and the teardown store 0 here, not 1.0f.
    float m_RelativeHealth;             // -0x1b0 (+0x268): normalized hull health (0..1)

    // The player's group, nullptr when none.
    CPlayerGroup* m_Group;              // -0x14 (+0x404)

    // Group mission state. Retail keeps it PER PLAYER, not on CPlayerGroup:
    // CPlayerGroup::GetMissionID (0x06d5c330) walks its member set and returns
    // the first non-zero [PlayerData+0x408]; GetMissionSetBy (0x06d5c3b0) does
    // the same with +0x40c; SetMissionID (0x06d5c430) writes both on every
    // member and then fires IClient slot 114 (+0x1c8).
    unsigned int m_GroupMissionID;     // -0x10 (+0x408): mission id shared by the group
    unsigned int m_GroupMissionSetBy; // -0x0c (+0x40c): who set it

    // Running total of cash awarded. PlayerData::AdjustCash (FUN_06d4f4e0) adds the delta
    // here first when its bool argument is true, then clamps cash to [0, 999999999].
    int m_TotalEarned;                  // +0x320

    // Retail's slot-occupied gate: a client id (not an IClient*; the IClient is the global
    // DAT_06d8fb14), passed by address to IClient methods and tested for zero by
    // PlayerDB::is_valid (0x06ce1a00).
    unsigned int m_ClientID;            // -0xd0 (+0x348): client id, 0 = slot free

    // +0x34C: "a cheat has already been reported for this session" latch; the cheat report
    // path bails out when set and sets it after PlayerData::ReportCheat.
    unsigned char m_CheatReported;      // -0xcc (+0x34C)

    // +0x340: one-shot "skip the next autosave" byte. Set by FUN_06d4c5f0 and by
    // pub::Player::DisplayMissionMessage for a type-0 message; the autosave FUN_06d4c430
    // clears it instead of saving when set (or when the base forbids autosaving);
    // CharacterSelect clears it.
    unsigned char m_SkipNextAutosave;   // +0x340

    // +0x344: failed-save counter, incremented by FUN_06d4c800 when FUN_06d4ccd0 fails;
    // CharacterSelect zeroes it.
    unsigned int m_SaveFailureCount;   // +0x344

    // +0x414: the save record's `m_StartingRing` (record+0x2b8), copied by CharacterSelect: the
    // ring solar's nickname id. Retail treats it as an ID_String (Server_GetLaunchPosition calls
    // ID_String::IsEmpty on it; the slot reset stores CreateID("NO WHERE")); held as its one dword.
    unsigned int m_StartingRing;        // +0x414  ID_String

    // +0x64: the CHARACTER_ID this session has selected (CharacterSelect worker FUN_06d4a5d0
    // assigns it with CHARACTER_ID::operator=; slot init/reset and deselect store "").
    // The gates `!IsMPServer() || m_SelectedCharacter[0] != 0` read it as "single player,
    // or a character has been picked" (e.g. PlayerDB::GetActiveCharacterName 0x06d54684).
    CharacterID m_SelectedCharacter;   // +0x64: "" = none selected

    // Weapon group (retail offset +0x380)
    std::string m_WeaponGroupName;     // +0x380: weapon group assignment string

    // Interface state (retail offset +0x39C)
    unsigned int m_InterfaceState;      // +0x39C: UI/interface state flag

    // -----------------------------------------------------------------------
    // Mission log: a VC6 std::list at +0x390 (head node +0x394, size +0x398) of FmtStr.
    // The save writer FUN_06d4cc20 emits each entry as
    //   MadLibId, ValCount, { Data, TypeTag, Flags } x ValCount
    // recursing into a nested record for TypeTag 0x21; the loader FUN_06d4ca60 rebuilds it
    // with FmtStr::begin_mad_lib / append / end_mad_lib.
    // -----------------------------------------------------------------------
    std::list<FmtStr> m_MissionLog;     // +0x390

    // Visit tracking, two containers:
    //   +0x3A0  std::map<unsigned int, unsigned char>  -- the persistent table
    //   +0x3B8  std::vector<pair<unsigned int, unsigned char>> -- the pending queue
    // The flush FUN_06d4b450 (PlayerData::FlushPendingVisits) ORs `entry.flags | 8` into the
    // map's byte for each pending key (inserting when absent) and empties the vector; bit 3
    // marks "committed". FUN_06d4b520 packs the map (dword key + byte flags per entry, after
    // a dword count) and hands it to IClient vtable +0x170.
    std::map<unsigned int, unsigned char> m_VisitMap;  // +0x3A0: committed visit flags
    std::vector<VisitedState> m_VisitedStates;        // +0x3B8: pending, flushed by FUN_06d4b450

    // +0x3C8: the per-player counter that hands out sub-object ids for the equipment on
    // this player's ship; the slot teardown calls EquipIdMaker::Reset on logout.
    SubObjectID::EquipIDMaker m_EquipIDMaker; // +0x3C8

    // Trade state
    // +0x3CC: the live trade offer (common_tradeoffer.h). IServerImpl::InitiateTrade
    // allocates one per side; TerminateTrade deletes them through vtable[0](1).
    CPlayerTradeOffer* m_TradeOffer;
    unsigned int m_TradeRequestPartner; // +0x3D0: pending OUTBOUND trade request, partner session id
    // +0x3D4: retail std::list of session ids with an outstanding trade request pointed at
    // this player. The slot teardown clears each requester's +0x3D0, notifies it through
    // IClient slot 108 and erases the list.
    std::vector<unsigned int> m_InboundTradeRequests; // +0x3D4
    unsigned int m_ShipObjectID;       // +0x3E4 (-0x34): current ship FLID, 0 when docked

    // +0x3F0: the base the save file records as `last_base`, distinct from m_CurrentBase.
    // BaseEnter stores the entered base here. The save serializer refills m_CurrentBase
    // from it when the ship id is 0 and m_CurrentBase has no object bits, and resolves
    // `last_base` from it.
    unsigned int m_LastBaseID;         // +0x3F0: the base `last_base` names

    // The account of this player.
    CAccount* m_Account;                // -0x18 (+0x400)

    // +0x00: the login account name; the internal-login helper FUN_06d48e80 wcscpy's it into
    // the slot base. 0x50 bytes (40 wide characters): +0x50 is the saved-characters map,
    // and the slot reset fills exactly 0x14 dwords here with 0xcdcdcdcd.
    wchar_t m_AccountName[40];           // +0x00: login account name (0x50 bytes)

    // The saved characters of the account directory (SavedCharacter above), keyed by
    // CHARACTER_ID, i.e. ordered by Common.dll's operator< (stricmp,
    // Common.dll 0xce740) -- which is why retail never lowercases the key.
    std::map<CharacterID, SavedCharacter> m_SavedCharacters; // +0x50

    // +0x3E8: the ship id IServerImpl::RequestCreateShip reserved for the session (the
    // masked CFLIDMaker id; RequestCreateShip answers with it when already set);
    // PlayerLaunch requires it non-zero and equal to its argument. Zeroed by the login
    // clear, the slot teardown, the initializer and CharacterSelect.
    unsigned int m_CreatedShipID;      // +0x3E8: ship id reserved by RequestCreateShip
    // +0x3FC: what pub::Player::GetCharacter (0x74c70) reads; every Server.dll write stores
    // zero, so its meaning is unrecovered.
    unsigned int m_CharacterID;         // +0x3FC: returned by pub::Player::GetCharacter (FLSDK: characterId)

    // +0x410: the base the session last left. BaseExit copies m_CurrentBase here before
    // clearing it; BaseEnter treats a non-zero value that differs from the entered base as
    // a system change (events 0x3a / 0x3b); PlayerLaunch puts it in event 6's payload.
    // Reset by the internal-login clear, the slot teardown and CharacterSelect.
    unsigned int m_ExitedBaseID;       // +0x410: base left by the last BaseExit
};

// Compatibility alias used by many call sites. The real type name is PlayerData, which
// retail's mangled names carry (`??APlayerDB@@QAEAAUPlayerData@@ABI@Z`), so the alias must
// never become the real type name.
typedef PlayerData PlayerSlot;

// The layout is not retail's (see the struct comment), so only the cash width is pinned.
struct PlayerData::LayoutCheck {
    static_assert(sizeof(static_cast<PlayerData*>(nullptr)->m_Cash) == 4, "PlayerData::cash must stay a 4-byte int");
};

// Common.dll exports for Server.dll (C++ linkage to match COMMON_API)
#ifdef COMMON_EXPORTS
#define PLAYERDB_API __declspec(dllexport)
#else
#define PLAYERDB_API __declspec(dllimport)
#endif

// Port-only Server.dll-internal forwarder onto the single `Players` object (retail call
// sites inline `Players.operator[]`). Defined in src/Server/server_account.cpp.
PlayerSlot* __cdecl PlayerDB_GetPlayer(unsigned int sessionID);

unsigned int __cdecl PlayerDB_GetMaxPlayers();
