// RoomData, the scene description of one room of a base, with the records it owns: setpoints,
// cameras, character and ship placements, hotspots, lights, props, nozzles, and FlashLightSetInfo.
//
// Implemented in Bases/RoomInfo.cpp, FlashLightSetInfo.cpp and RoomData.cpp.
// See docs/re/common.md (bases, rooms).
//
// Retail: Common.dll, Common\RoomData.cpp and Common\SetpointProperties.cpp.

#pragma once

#include "Common/FLIDMaker.h"
#include "Render/D3DLight8.h"

#include "Exports.h"
#include "Csys.h"
#include "Hardpoint.h"
#include "ThornScript.h"
#include "BaseProperties.h"

#include <list>
#include <vector>

class INIReader;
struct CObject;

// SetpointProperties::CharType: the "pc" / "npc" / "none" / "rpc" token of the setpoint name
// (ExtractFromName, CombineToName).
enum SetpointCharType
{
    SETPOINT_CHAR_NONE = -1,
    SETPOINT_CHAR_NPC = 0,
    SETPOINT_CHAR_PC = 1,
    SETPOINT_CHAR_RPC = 2,
};

// SetpointProperties::Posture: the "stand" / "sitlow" / "sithigh" token of the setpoint name;
// any other token is SETPOINT_POSTURE_SPECIAL (a relocation marker). -1 is the unset default.
enum SetpointPosture
{
    SETPOINT_POSTURE_UNSET = -1,
    SETPOINT_POSTURE_STAND = 0,
    SETPOINT_POSTURE_SIT_LOW = 1,
    SETPOINT_POSTURE_SIT_HIGH = 2,
    SETPOINT_POSTURE_SPECIAL = 3,
};

// ---------------------------------------------------------------------------
// SetpointProperties — the parts of a setpoint name that follows the convention
// "zs/pc/Segment/00/Name/posture" (or "zg/..." for a zone-group setpoint). ExtractFromName
// splits a name; CombineToName builds "Zs|Zg / pc|npc|rpc / Segment / %02d(Zone) / NameBuffer /
// posture" back from the fields.
// ---------------------------------------------------------------------------
struct COMMON_API SetpointProperties
{
    SetpointProperties();
    ~SetpointProperties();
    SetpointProperties(SetpointProperties const& other);
    SetpointProperties& operator=(SetpointProperties const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void SetSegment(char const* segment);  // retail: set_segment
    void ExtractFromName(char const* name);  // retail: extract_from_name
    char const* CombineToName() const;  // retail: combine_to_name

    unsigned char Valid;       // 0 or 1 -- name matched zs/zg naming convention
    unsigned char ZoneScript;  // 1="zs/" prefix (zone/solar setpoint), 0="zg/" prefix (zone group)
    int CharType;               // SetpointCharType, default SETPOINT_CHAR_NONE
    char const* Segment;        // malloc'd string
    int Zone;                   // zone number (-1 default)
    char NameBuffer[16];        // the name token, uppercased by SetSegment
    int Posture;                // SetpointPosture, default SETPOINT_POSTURE_UNSET
};

// ---------------------------------------------------------------------------
// Room sub-structures
// ---------------------------------------------------------------------------

// RoomCameraInfo — camera snapshot from Thorn or INI [Camera].
// Clear zeros name, sets identity Csys, fov=35, near=0.25, far=1e6.
struct COMMON_API RoomCameraInfo
{
    RoomCameraInfo();
    // The original exports operator= but no copy constructor: the copy constructor is the
    // implicit trivial one (a raw member copy, Name shared), which is not exported. RoomData's
    // own copy uses it for the embedded Camera.
    ~RoomCameraInfo();
    RoomCameraInfo& operator=(RoomCameraInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* Name;
    Csys Frame;                 // position and orientation
    float Fov;                  // default 35.0
    float NearPlane;            // default 0.25
    float FarPlane;             // default 1000000.0
};

// SetpointInfo — named position in a room (a set script marker or camera).
struct COMMON_API SetpointInfo
{
    SetpointInfo();
    // Name copied as a pointer, Frame copied, SetpointProperties copy constructor.
    SetpointInfo(SetpointInfo const& other);
    ~SetpointInfo();
    // The original exports no operator=; RoomData keeps setpoints as SetpointInfo*.
    SetpointInfo& operator=(SetpointInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* Name;
    Csys Frame;
    SetpointProperties Props;
};

// CharPlaceInfo — character placement slot in a room.
struct COMMON_API CharPlaceInfo
{
    CharPlaceInfo();
    // Retail exports neither a copy ctor nor operator=: placements live behind pointers
    // (RoomData::CharacterPlacements) and RoomData's own copy only copies those pointers.
    // (The implicit trivial copy ctor is not exported; operator= is deleted so that no
    // implicit copy assignment is exported either.)
    ~CharPlaceInfo();

    CharPlaceInfo& operator=(CharPlaceInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    bool IsNamed(char const* name) const;  // retail: is_named

    char const* Name;
    // Frame and the three fields after it come from the matching setpoint.
    // ReadCharacterPlacementBlock (INI [CharacterPlacement]) only ever supplies Name and
    // StartScript; RoomData::ReadSetScript's pass over Setpoints, after the main Thorn entity
    // loop, creates one placement for every setpoint whose Props.Valid is set (its name
    // matched the zs/zg convention) and fills them.
    Csys Frame;                 // identity by default
    int CharType;                // default SETPOINT_CHAR_NONE -- copy of SetpointProperties::CharType
    int Posture;                 // default SETPOINT_POSTURE_UNSET -- copy of SetpointProperties::Posture
    unsigned char ZoneScript;   // default 0 -- copy of SetpointProperties::ZoneScript
    char const* StartScript;
};

// ShipPlaceInfo — ship placement in a room (PlayerShipPlacement / ForSaleShipPlacement).
struct COMMON_API ShipPlaceInfo
{
    ShipPlaceInfo();
    // Retail exports neither a copy ctor nor operator= (see CharPlaceInfo).
    ~ShipPlaceInfo();

    ShipPlaceInfo& operator=(ShipPlaceInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* Nickname;        // copied from the matched Setpoint's Name on "name="
    Csys Frame;                  // copied from the matched Setpoint's Frame on "name="
    bool IsPlayerShip;          // true for [PlayerShipPlacement], false for [ForSaleShipPlacement]
    bool IsForSale;             // false for [PlayerShipPlacement], true for [ForSaleShipPlacement]
    char const* LandingScript;   // [PlayerShipPlacement] "landing_script" only
    char const* LaunchingScript; // [PlayerShipPlacement] "launching_script" only
};

// RoomButtonInfo::Behavior: the "behavior=" option table RoomData::ReadHotspotBlock reads
// (names as in the table; no match gives -1). The client's NavBar keeps the same value as a
// service tab's type.
enum HotspotBehavior : int
{
    HOTSPOT_EXIT_DOOR = 1,
    HOTSPOT_NEWS_VENDOR = 2,
    HOTSPOT_MISSION_VENDOR = 3,
    HOTSPOT_LAUNCH = 4,
    HOTSPOT_START_DEALER = 5,
    HOTSPOT_FRONT_DESK = 6,
    HOTSPOT_START_SHIP_DEALER = 7,
    HOTSPOT_START_EQUIP_DEALER = 8,
    HOTSPOT_MOVE_RIGHT = 9,
    HOTSPOT_MOVE_LEFT = 0xa,
    HOTSPOT_VIRTUAL_ROOM = 0xb,
    HOTSPOT_REPAIR = 0xc,
};

// RoomButtonInfo — button/hotspot in a room.
struct COMMON_API RoomButtonInfo
{
    RoomButtonInfo();
    // The original exports neither a copy constructor nor operator=: RoomData keeps its
    // hotspots as RoomButtonInfo*, appended by ReadHotspotBlock.
    ~RoomButtonInfo();

    RoomButtonInfo& operator=(RoomButtonInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* Name;
    char const* RoomSwitch;         // "room_switch="
    char const* VirtualRoom;        // "virtual_room="
    char const* SetVirtualRoom;     // "set_virtual_room="
    int Behavior;                   // "behavior=", HotspotBehavior, -1 if unset
    unsigned int StateSend;         // "state_send=" bitmask
    unsigned int StateRead;         // "state_read=" bitmask
    char const* StateTransition[4]; // "state_transition=", up to 4 entries
};

// RoomLightInfo — light entity from Thorn type 5.
struct COMMON_API RoomLightInfo
{
    RoomLightInfo();
    ~RoomLightInfo();

    RoomLightInfo& operator=(RoomLightInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    Csys Frame;         // +0x00, 0x30 bytes
    // +0x30 -- RoomData::AddSetScriptLight copies this from ThornLightProperties::Direction.
    // It is a direction: for the "LtShadowSource" / "LtGlareSource" lights ReadSetScript turns
    // the same value by the entity's orientation and normalizes it into RoomData's
    // ShadowLightDirection / GlareLightDirection. The constructor and Clear() set (0, 0, -1.0f).
    Vector Direction;
    // +0x3C -- the Thorn light's D3DLIGHT8 (ThornLightProperties::D3d), which the client
    // hands to its light wrapper. Left uninitialized by the ctor and Clear().
    D3DLight8 D3d;
    // +0xA4 -- AddSetScriptLight's type parameter; ReadSetScript passes the Thorn entity's
    // light group. The constructor and Clear() zero it; nothing in Common.dll reads it.
    unsigned char Type;
    // +0xA5..+0xA7: trailing alignment padding.
};

static_assert(sizeof(RoomLightInfo) == 0xA8, "RoomLightInfo sizeof 0xA8");
static_assert(offsetof(RoomLightInfo, Direction) == 0x30, "RoomLightInfo+0x30 direction");
static_assert(offsetof(RoomLightInfo, D3d) == 0x3C, "RoomLightInfo+0x3C D3DLIGHT8");
static_assert(offsetof(RoomLightInfo, Type) == 0xA4, "RoomLightInfo+0xA4 type byte");

// RoomPropInfo — furniture/prop from a THORN_ENTITY_COMPOUND entity.
struct COMMON_API RoomPropInfo
{
    RoomPropInfo();
    // The original exports operator= (a plain copy) but no copy constructor (the implicit
    // trivial one is not exported).
    ~RoomPropInfo();

    RoomPropInfo& operator=(RoomPropInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    // Field meanings from the one producer, RoomData::ReadSetScript's THORN_ENTITY_COMPOUND
    // branch, and the one consumer in freelancer.exe, which copies each into a Gf::ObjectProp.
    char const* TemplateName;       // the entity's TemplateName (the archetype / PetalDB nickname)
    char const* Name;           // the entity's Name
    int Category;               // PetalInterfaceDatabase::GetCategory("category")
    Csys Frame;                 // the entity's position and orientation
    bool Visible;              // entity flags bit 1
    bool Lit;                  // entity flags bit 2
    bool Fog;                  // no "nofog" user property
    bool RoomMain;             // "hardpoint" user property, or category 0
    unsigned char LightGroup;   // the entity's light group
    unsigned char Layer;        // the entity's sort group
    unsigned RenderType;        // ThornGetRenderType of the entity
    char const* Loadout;        // "loadout" user property, or ""
    unsigned PriorityID;        // CreateID("priority"), 0 without one; RtcSlider gate
    bool RunningLights;        // "running_lights" user property
};

// ExhaustNozzleInfo — engine exhaust nozzle offset.
struct COMMON_API ExhaustNozzleInfo
{
    ExhaustNozzleInfo();
    ExhaustNozzleInfo& operator=(ExhaustNozzleInfo const& other);

    bool GetHardpointOffsetNS(Transform& out) const;  // retail: GetHardpointOffset_NS

    // Fields as CEEngine's constructor fills each appended element.
    unsigned short SubObjID;     // SUBOBJ_ID_NONE = no hardpoint bound
    int Index;                   // N of "HpEngine0<N>"
    long ParentInstance;         // FindHardpointOS out handle
    Transform Offset;            // hardpoint Orient then Position
};

class RoomData;

// FlashLightSetInfo::m_Mode, stamped by ReadFlashLightSetBlock / ReadFlashLightLineBlock and
// tested by FlashLightSetInfo::Fixup; 0 is the cleared state.
enum FlashLightMode
{
    FLASH_LIGHT_MODE_SET = 1,     // the m_LightFrames are used verbatim
    FLASH_LIGHT_MODE_LINE = 2,    // m_NumLineLights frames interpolated between m_LightFrames[0] and [1]
};
// FlashLightSetInfo -- per-object runtime table of resolved flashlight-hardpoint frames
// (unrelated to RoomLightInfo).
//
// Clear() and the destructor reset the two 64-slot Csys banks (m_LightFrames/m_FinalFrames)
// to identity.
struct COMMON_API FlashLightSetInfo
{
public:
    // The number of light slots of each bank.
    enum : int { LIGHT_SLOTS = 64 };

    FlashLightSetInfo();
    ~FlashLightSetInfo();

    void Clear();  // retail: clear
    // Frees both string banks, then runs Clear(); the destructor has the same body.
    void Destroy();  // retail: destroy
    void Unfixup();  // retail: unfixup

    // Resolves m_HardpointNames[]/m_SetpointNames[] (hardpoints of the room's compound instance,
    // then room setpoints) into m_LightFrames[0..m_NumLights), then appends to m_FinalFrames:
    // FLASH_LIGHT_MODE_SET copies m_LightFrames verbatim (AddLightCsys inlined),
    // FLASH_LIGHT_MODE_LINE interpolates m_NumLineLights steps between m_LightFrames[0] and
    // m_LightFrames[1]. Called by RoomData::FixupFlashLightList. The instance argument is not
    // read.
    // retail: fixup
    void Fixup(long instance, CHardpointSummary const* hpSum, RoomData const* room);

private:
    // Private in the original. Fixup() inlines the same append rather than calling it.
    void AddLightCsys(Csys const& lightFrame);  // retail: add_light_csys

public:
    // The [FlashlightSet] / [FlashlightLine] keys of one block (RoomData's two block readers).
    void ReadFlashLightKeys(INIReader& reader, bool acceptNumLights);

    // The three colour floats read as one Vector.
    Vector const* GetColor() const { return reinterpret_cast<Vector const*>(&m_ColorR); }
    float GetScale() const { return m_Scale; }
    float GetGap() const { return m_Gap; }
    float GetBlink() const { return m_Blink; }
    float GetEndPause() const { return m_EndPause; }
    void SetMode(long value) { m_Mode = value; }
    long GetCursor() const { return m_Cursor; }
    Csys const* GetFinalFrames() const { return m_FinalFrames; }

private:
    // Clear(): 7 floats + a mode, defaulting to 1.0f, 1.0f, 1.0f, 2.0f, 0.1f, 0.2f, 1.0f, 0.
    // The floats are the [FlashlightSet] / [FlashlightLine] keys color (or icolor / 255),
    // scale, gap, blink, endpause (ReadFlashLightKeys); only m_Mode is read by Fixup(), the
    // rest by the client's room flashlights.
    float m_ColorR;   // +0x00  1.0f
    float m_ColorG;   // +0x04  1.0f
    float m_ColorB;   // +0x08  1.0f
    float m_Scale;    // +0x0C  2.0f
    float m_Gap;      // +0x10  0.1f
    float m_Blink;    // +0x14  0.2f
    float m_EndPause; // +0x18  1.0f
    // Fixup() branches on this: FLASH_LIGHT_MODE_SET copies m_LightFrames verbatim,
    // FLASH_LIGHT_MODE_LINE interpolates m_LightFrames[0]/[1] over m_NumLineLights steps.
    long  m_Mode;     // +0x1C  0

    // +0x020/+0x120: LIGHT_SLOTS parallel malloc'd string slots. m_HardpointNames[i]/m_SetpointNames[i]
    // form a pair per light slot (Fixup() resolves m_HardpointNames[i] against a
    // CHardpointSummary, then overrides that Csys from a room setpoint lookup when
    // m_SetpointNames[i] is also set). Freed with MallocStrfree.
    char const* m_HardpointNames[LIGHT_SLOTS];  // +0x020
    char const* m_SetpointNames[LIGHT_SLOTS];   // +0x120

    // +0x220: bank of LIGHT_SLOTS Csys, identity by default. Filled by Fixup() from
    // m_HardpointNames/m_SetpointNames.
    Csys m_LightFrames[LIGHT_SLOTS];            // +0x220

    long m_NumLights;      // +0xE20 -- count of valid m_HardpointNames/m_LightFrames slots
    // +0xE24 -- "numlights" ([FlashlightLine] only); Fixup() reads it in FLASH_LIGHT_MODE_LINE.
    long m_NumLineLights;
    long m_Cursor;         // +0xE28 -- write index into m_FinalFrames; reset to 0 by Unfixup()

    // +0xE2C: second bank of LIGHT_SLOTS Csys, also identity by default. AddLightCsys() appends
    // to m_FinalFrames[m_Cursor++].
    Csys m_FinalFrames[LIGHT_SLOTS];            // +0xE2C
    struct LayoutCheck;
};

struct FlashLightSetInfo::LayoutCheck
{
    static_assert(offsetof(FlashLightSetInfo, m_Mode) == 0x1C, "FlashLightSetInfo Mode at +0x1C");
    static_assert(offsetof(FlashLightSetInfo, m_HardpointNames) == 0x20, "FlashLightSetInfo HardpointNames at +0x20");
    static_assert(offsetof(FlashLightSetInfo, m_SetpointNames) == 0x120, "FlashLightSetInfo SetpointNames at +0x120");
    static_assert(offsetof(FlashLightSetInfo, m_LightFrames) == 0x220, "FlashLightSetInfo LightFrames at +0x220");
    static_assert(offsetof(FlashLightSetInfo, m_NumLights) == 0xE20, "FlashLightSetInfo NumLights at +0xE20");
    static_assert(offsetof(FlashLightSetInfo, m_Cursor) == 0xE28, "FlashLightSetInfo Cursor at +0xE28");
    static_assert(offsetof(FlashLightSetInfo, m_FinalFrames) == 0xE2C, "FlashLightSetInfo FinalFrames at +0xE2C");
};
static_assert(sizeof(FlashLightSetInfo) == 0x1A2C, "FlashLightSetInfo sizeof 0x1A2C");

// ---------------------------------------------------------------------------
// RoomData -- one room of a base, with the fields in the original's order. Records are owned
// through pointers in the vectors; Destroy() deletes them, Clear() only drops them.
// freelancer.exe and Server.dll read the fields directly.
// ---------------------------------------------------------------------------
class COMMON_API RoomData
{
public:
    RoomData();
    // Memberwise. Strings and record pointers are copied as pointers (the copy shares them
    // with other); the camera goes through RoomCameraInfo's implicit copy in the copy
    // constructor and through RoomCameraInfo::operator= in the assignment.
    RoomData(RoomData const& other) = default;
    ~RoomData();
    RoomData& operator=(RoomData const& other) = default;

    // ReadFromINI(FilePath) unless Loaded, then Loaded = true.
    void Load();  // retail: load
    void Unload();  // retail: unload
    // The only caller, BaseData::ReadRoomBlock, passes the base id, the room id (CreateID of
    // "%X_%s"), the nickname and the file.
    // retail: init
    void Init(unsigned newBaseID, unsigned newRoomID, char const* newNickname, char const* newFile);
    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Fixup(long instance);  // retail: fixup
    void Unfixup();  // retail: unfixup

    // retail: find_camera
    RoomCameraInfo const* FindCamera(char const* name, char const* scriptName) const;
    // retail: find_camera_generic
    RoomCameraInfo const* FindCameraGeneric(char const* pattern, char const* scriptName) const;
    // retail: find_setpoint
    SetpointInfo const* FindSetpoint(char const* name, char const* scriptName) const;
    // retail: find_setpoint_generic
    SetpointInfo const* FindSetpointGeneric(char const* pattern, char const* scriptName) const;

    // retail: enumerate_CharacterPlacement_ini
    void EnumerateCharacterPlacementINI(void(__cdecl* callback)(int, INIReader*, void*),
                                          void* context) const;

    RoomCameraInfo const* GetCameraInfo() const;  // retail: get_camera_info

private:
    // Everything below is private in the original.
    void Warn(INIReader* reader, bool error);  // retail: warn

    void ReadFromINI(char const* relPath);  // retail: read_from_ini
    void ReadSetScript(char const* relPath);  // retail: read_set_script
    void ReadAmbientScript(INIReader* reader);  // retail: read_ambient_script
    void ReadRoomInfoBlock(INIReader* reader);  // retail: read_RoomInfo_block
    void ReadCameraBlock(INIReader* reader);  // retail: read_Camera_block
    void ReadSoundBlock(INIReader* reader);  // retail: read_Sound_block
    void ReadCharacterPlacementBlock(INIReader* reader);  // retail: read_CharacterPlacement_block
    void ReadPlayerShipPlacementBlock(INIReader* reader);  // retail: read_PlayerShipPlacement_block
    // retail: read_ForSaleShipPlacement_block
    void ReadForSaleShipPlacementBlock(INIReader* reader);
    void ReadHotspotBlock(INIReader* reader);  // retail: read_Hotspot_block
    void ReadFlashLightSetBlock(INIReader* reader);  // retail: read_FlashLightSet_block
    void ReadFlashLightLineBlock(INIReader* reader);  // retail: read_FlashLightLine_block

    // retail: add_set_script_light
    void AddSetScriptLight(unsigned long id, Csys const& frame,
                              ThornLightProperties const* props, unsigned char type);
    // The parameters in RoomPropInfo field order.
    // retail: add_set_script_Prop
    void AddSetScriptProp(char const* templateObject, char const* name, int category,
                             Csys const& frame, bool visible, bool lit, bool fog,
                             bool roomMain, unsigned char lightGroup, signed char layer,
                             unsigned long renderType, char const* loadout,
                             unsigned long priorityID, bool runningLights);
    // retail: add_set_script_Camera
    void AddSetScriptCamera(unsigned long id, Csys const& frame, char const* name,
                               ThornCameraProperties const* props);
    // retail: add_set_script_Setpoint
    void AddSetScriptSetpoint(unsigned long id, Csys const& frame, char const* name,
                                 ThornEntity const* entity);

    // Called from Fixup() and Unfixup() only.
    void SetupCamera();  // retail: setup_Camera
    void UnsetupCamera();  // retail: unsetup_Camera

    CharPlaceInfo* FindCharacterPlacement(char const* name);  // retail: find_CharacterPlacement
    // retail: apply_setpoint
    SetpointInfo const* ApplySetpoint(char const* name, char** outName, Csys* outFrame,
                                       char const* scriptName);
    // retail: make_setpoint_name_generic
    static void __cdecl MakeSetpointNameGeneric(char const* name, char* outGeneric);

    // retail: fixup_FlashLight_list
    void FixupFlashLightList(long instance, CHardpointSummary const* hpSum);
    void UnfixupFlashLightList();  // retail: unfixup_FlashLight_list

public:

    // Init writes the ids, names and Loaded; ReadRoomInfoBlock the animation, goods cart and
    // shadow fields; ReadSoundBlock music and ambient sound; ReadSetScript the ambient colour,
    // the shadow and glare lights and the record vectors; ReadCameraBlock CameraName;
    // SetupCamera Camera.
    unsigned BaseID;
    unsigned RoomID;
    // Set by Init (false) and Load (true). Neither the constructor nor Clear() writes it: it
    // stays uninitialised until Init, which its only creator, BaseData::ReadRoomBlock, calls
    // right after the constructor.
    bool Loaded;
    char* Nickname;                     // MallocStrcpy (Init)
    char* FilePath;                         // MallocStrcpy (Init)
    // The "animation" / "animation_oneshot" names, their loop flags (true / false) and the
    // count. ReadRoomInfoBlock indexes both arrays by the count with no bound check.
    enum : int { ANIMATION_SLOTS = 0x20 };
    char* Animations[ANIMATION_SLOTS];
    bool AnimationLoop[ANIMATION_SLOTS];
    int AnimationCount;
    char* GoodscartScript;              // "goodscart_script" value 0
    unsigned GoodscartPriorityID;       // CreateID(value 1), 0 without one; RtcSlider gate
    bool CutoffShadowZFlag;
    float CutoffShadowZ;
    float ExtraShadowHeightOffset;
    IDString Music;                    // [Sound] music = id [, oneshot]
    IDString Ambient;                  // [Sound] ambient = id [, oneshot]
    bool MusicLoop;                    // true unless "oneshot"
    bool AmbientLoop;                  // true unless "oneshot"
    // The set script's THORN_ENTITY_SCENE entity: three ints / 255.0. Clear() sets (1, 1, 1).
    Vector AmbientColor;
    // The set script light named "LtShadowSource", then the one named "LtGlareSource". The
    // WorldSpaceDir flag is true when the light is directional (D3DLIGHT_DIRECTIONAL in the
    // light blob): then the direction is the blob's direction turned by the entity's
    // orientation and normalized; for any other light type only the position (the entity's
    // own) is written.
    bool ShadowLight;
    bool ShadowLightWorldSpaceDir;     // Clear(): true
    Vector ShadowLightPosition;
    Vector ShadowLightDirection;        // Clear(): (0, 1, 0)
    Vector ShadowLightColor;            // the blob's diffuse colour
    bool GlareLight;
    bool GlareLightWorldSpaceDir;      // Clear(): true
    Vector GlareLightPosition;
    Vector GlareLightDirection;         // Clear(): (0, 1, 0)
    Vector GlareLightColor;
    // The owned record vectors. Destroy() deletes every element; Clear() only empties them.
    std::vector<RoomCameraInfo*> Cameras;           // set script cameras
    std::vector<RoomLightInfo*> Lights;             // set script lights that are on
    std::vector<RoomPropInfo*> Props;               // set script compounds
    std::vector<SetpointInfo*> Setpoints;           // set script markers and cameras
    std::vector<CharPlaceInfo*> CharacterPlacements; // one per zs/zg setpoint
    // [PlayerShipPlacement] and [ForSaleShipPlacement] in file order; IsPlayerShip / IsForSale
    // tell them apart. freelancer.exe indexes it directly.
    std::vector<ShipPlaceInfo*> ShipPlacements;
    std::vector<RoomButtonInfo*> Hotspots;
    std::vector<FlashLightSetInfo*> FlashLightSets;
    std::vector<AmbientScriptInfo*> AmbientScripts; // [Room] scene =
    char* CameraName;                   // [Camera] name
    RoomCameraInfo Camera;              // the camera SetupCamera resolved
};
