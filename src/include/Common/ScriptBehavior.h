// ScriptBehavior, the serializable description of a scripted character behavior, and its input
// record CharacterBehaviorDescription.
//
// Implemented in Bases/ScriptBehavior.cpp.
//
// Retail: Common.dll, class ScriptBehavior.

#pragma once

#include "Exports.h"
#include "IObjInspectImpl.h"

#include <cstddef>

// ============================================================================
// ScriptBehavior — serializable behavior description
// ============================================================================

// The values of DialogType (CharacterBehaviorDescription / ScriptBehavior); the client picks the
// cursor `talk_<name>` of the same name (CCharacterObject::UpdateCursor).
enum CharacterDialogType
{
    DIALOG_BLOWOFF = 0,
    DIALOG_BRIBE = 1,
    DIALOG_RUMOR = 2,
    DIALOG_MISSION = 3,
    DIALOG_INFO = 4,
    DIALOG_STORY = 5,
};

// The value paired with each script of a behavior (ScriptKinds): Content's bar and generic
// scripts give it, and the client's GFScriptSequence plays the entry by it (Entry::m_Kind).
enum ScriptEntryKind
{
    SCRIPT_ENTRY_PLAIN = 0,       // played, then the next entry
    SCRIPT_ENTRY_OFFER = 1,       // the decision: opens the offer dialog
    SCRIPT_ENTRY_ACCEPT = 2,      // the Accept branch
    SCRIPT_ENTRY_DECLINE = 3,     // the Decline branch
    SCRIPT_ENTRY_INFO = 4,        // opens the info box; continues as the Accept branch
    SCRIPT_ENTRY_TRAFFIC = 5,     // client only: a room's traffic scene, repeated
    SCRIPT_ENTRY_OFFER_TAKEN = 6, // a multiplayer group offer another player accepted
};

// CharacterBehaviorDescription — input to ScriptBehavior::Init. The original does not export
// it.
struct CharacterBehaviorDescription
{
    // Used by Content's bar scene creator and generic-script behavior builder. After the two
    // FmtStr zeroing constructors the original runs FmtStr::Destroy on both and zeroes them
    // again, a no-op on a freshly constructed FmtStr. IDArray and StringArray are not
    // written.
    CharacterBehaviorDescription()
        : LocationID(0), ApplySpatial(1), Autoplay(0), GenericScript(1), RelocateLocationID(0), StartRoomLocationID(0), BindSingleCharacter(1),
          IDArrayCount(0), ScriptCount(0), DialogType(0), OfferID(0), OfferKind(0),
          RtcID(0), Filter(0)
    {
        for (int index = 0; index < 32; ++index)
        {
            ScriptFiles[index] = nullptr;
            ScriptKinds[index] = 0;
        }
    }
    // FmtStr::Destroy on NameFmtStr then DescFmtStr, then the members' own ~FmtStr.
    ~CharacterBehaviorDescription()
    {
        NameFmtStr.Destroy();
        DescFmtStr.Destroy();
    }

    int LocationID;
    unsigned char ApplySpatial;
    unsigned char Autoplay;
    unsigned char GenericScript;
    unsigned RelocateLocationID;
    unsigned StartRoomLocationID;
    unsigned char BindSingleCharacter;
    unsigned IDArray[32];
    char const* StringArray[32];
    int IDArrayCount;
    char const* ScriptFiles[32];
    unsigned ScriptKinds[32];
    int ScriptCount;
    unsigned DialogType;
    unsigned OfferID;             // echoed by the client in IServer::MissionResponse
    unsigned OfferKind;           // pub::Controller::MissionOfferKind
    FmtStr NameFmtStr;
    FmtStr DescFmtStr;
    unsigned RtcID;               // copied into ScriptBehavior::RTCID
    // pub::GF::CharacterBehaviorCreate passes it on as the behaviour record's session filter.
    // ScriptBehavior::Init does not read it.
    unsigned Filter;

    // Content's GenericScripts.cpp: text is appended to ScriptFiles, with value in
    // ScriptKinds, when it is non-null and non-empty. No bound check (32 slots), as in the
    // original.
    void AppendText(char const* text, unsigned int value);
};

// ScriptBehavior -- one character behavior record, sent over the network through Marshal /
// Unmarshal. Server.dll's CBehaviorRecord embeds one and freelancer.exe's room bucket
// allocates them. The default constructor zero-constructs both FmtStr members and then calls
// Clear().
class COMMON_API ScriptBehavior
{
public:
    ScriptBehavior();
    ScriptBehavior(ScriptBehavior const& other);
    ~ScriptBehavior();
    ScriptBehavior& operator=(ScriptBehavior const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    unsigned long GetKey() const;  // retail: get_key
    void Init(CharacterBehaviorDescription const& desc);  // retail: init
    void Marshal(MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(MarshalBuffer* buf);  // retail: unmarshal

    int BehaviorID;               // default -1
    unsigned LocationID;
    unsigned char ApplySpatial;  // default 1
    unsigned char Autoplay;
    unsigned char GenericScript; // default 1
    unsigned RelocateLocationID;
    unsigned StartRoomLocationID;
    unsigned char BindSingleCharacter; // default 1
    // Two parallel arrays of 32 entries each, ids and strings; IDArrayCount entries are used.
    unsigned IDArray[32];
    char* StringArray[32];
    int IDArrayCount;
    // Second pair of parallel arrays: the script files and the ScriptEntryKind paired with
    // each; ScriptCount entries are used. Marshal and Unmarshal carry both.
    char* ScriptFiles[32];
    unsigned ScriptKinds[32];
    int ScriptCount;
    unsigned DialogType;
    unsigned OfferID;
    unsigned OfferKind;
    FmtStr NameFmtStr;
    FmtStr DescFmtStr;
    unsigned RTCID;                // from CharacterBehaviorDescription::RtcID
};
