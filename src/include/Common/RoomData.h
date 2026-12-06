// RoomData, the scene description of one room of a base, with the records it owns: setpoints,
// cameras, character and ship placements, hotspots, lights, props, nozzles, and FlashLightSetInfo.
//
// Implemented in Bases/RoomInfo.cpp, FlashLightSetInfo.cpp and RoomData.cpp.
// See docs/re/common.md (bases, rooms).
//
// Retail: Common.dll, Common\RoomData.cpp and Common\SetpointProperties.cpp.

#pragma once

#include "Common/FLIDMaker.h"

#include "Exports.h"
#include "Csys.h"
#include "Hardpoint.h"
#include "ThornScript.h"
#include "BaseProperties.h" // AmbientScriptInfo

#include <list>
#include <vector>

class INIReader;
struct CObject;

// SetpointProperties::m_CharType: the "pc" / "npc" / "none" / "rpc" token of the setpoint name
// (extract_from_name, combine_to_name).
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
// SetpointProperties — sizeof 0x24. Parsed from setpoint name convention
// "zs/pc/Segment/00/Name/posture" (or "zg/..." for a zone-group setpoint).
// Retail (0x1b190/0x1b1b0 ctor/clear): +0=bValid byte(0), +1=m_ZoneScript byte(0),
// +4=char_type(-1), +8=segment(str*), +0xC=zone(-1), +0x10=name[16], +0x20=posture(-1).
// Confirmed by combine_to_name (0x1b660), the exact reverse of extract_from_name
// (0x1b2b0): builds "Zs|Zg / pc|npc|rpc / Segment / %02d(Zone) / NameBuffer / posture".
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

public:
    unsigned char GetValid() const { return m_Valid; }
    unsigned char GetZoneScript() const { return m_ZoneScript; }
    void SetZoneScript(unsigned char value) { m_ZoneScript = value; }
    int GetCharType() const { return m_CharType; }
    void SetCharType(int value) { m_CharType = value; }
    char const* GetSegment() const { return m_Segment; }
    int GetPosture() const { return m_Posture; }
    void SetPosture(int value) { m_Posture = value; }

private:
    unsigned char m_Valid;       // +0x00  0 or 1 -- name matched zs/zg naming convention
    unsigned char m_ZoneScript;  // +0x01  1="zs/" prefix (zone/solar setpoint), 0="zg/" prefix (zone group)
    int m_CharType;               // +0x04  -1=none, 0=npc, 1=pc, 2=rpc
    char const* m_Segment;        // +0x08  malloc'd string
    int m_Zone;                   // +0x0C  zone number (-1 default)
    char m_NameBuffer[16];        // +0x10  uppercase segment copy
    int m_Posture;                // +0x20  0=stand,1=sitlow,2=sithigh,3=special, -1 default/unset
};

// ---------------------------------------------------------------------------
// Room sub-structures
// ---------------------------------------------------------------------------

// RoomCameraInfo — camera snapshot from Thorn or INI [Camera].
// Clear zeros name, sets identity Csys, fov=35, near=0.25, far=1e6.
// Retail size 0x40.
struct COMMON_API RoomCameraInfo
{
    RoomCameraInfo();
    // Retail exports operator= (0x06273370) but no copy ctor: the copy ctor is the implicit
    // trivial one (a raw member copy, Name shared), which is not exported. RoomData's own
    // copy (0x06261330) uses it for the embedded Camera.
    ~RoomCameraInfo();
    RoomCameraInfo& operator=(RoomCameraInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* m_Name;           // +0x00
    Csys m_Frame;                 // +0x04  pos+orient = 0x30
    float m_Fov;                  // +0x34  default 35.0
    float m_NearPlane;            // +0x38  default 0.25
    float m_FarPlane;             // +0x3C  default 1000000.0
};

// SetpointInfo — named position in a room (from Thorn type 7 or INI).
struct COMMON_API SetpointInfo
{
    SetpointInfo();
    // 0x062612d0: Name copied as a pointer, Frame copied, SetpointProperties copy ctor.
    SetpointInfo(SetpointInfo const& other);
    ~SetpointInfo();
    // Retail exports no operator=; RoomData keeps setpoints as SetpointInfo* (retail +0x164).
    SetpointInfo& operator=(SetpointInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* m_Name;           // +0x00
    Csys m_Frame;                 // +0x04
    SetpointProperties m_Props;   // +0x34
};

// CharPlaceInfo — character placement slot in a room.
struct COMMON_API CharPlaceInfo
{
    CharPlaceInfo();
    // Retail exports neither a copy ctor nor operator=: placements live behind pointers
    // (RoomData::m_CharacterPlacements) and RoomData's own copy only copies those pointers.
    // (The implicit trivial copy ctor is not exported; operator= is deleted so that no
    // implicit copy assignment is exported either.)
    ~CharPlaceInfo();

    CharPlaceInfo& operator=(CharPlaceInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    bool IsNamed(char const* name) const;  // retail: is_named

    char const* m_Name;           // +0x00
    // Retail also carries a Csys Frame (+0x04..+0x33, identity by default) and three
    // fields sourced from the matching Setpoint's SetpointProperties (+0x34 m_CharType,
    // +0x38 Posture, +0x3c m_ZoneScript) here, ahead of StartScript at +0x40.
    // read_CharacterPlacement_block (INI [CharacterPlacement]) only ever supplies
    // Name/StartScript, leaving these three at their defaults; RoomData::read_set_script's
    // post-loop over Setpoints (0x06278e20, after the main Thorn entity loop) populates them
    // for every Setpoint whose Props.bValid is set (its name matched the zs/zg convention).
    Csys m_Frame;                 // +0x04, identity by default
    int m_CharType;                // +0x34, default -1 -- copy of SetpointProperties::m_CharType
    int m_Posture;                 // +0x38, default -1 -- copy of SetpointProperties::Posture
    unsigned char m_ZoneScript;   // +0x3c, default 0 -- copy of SetpointProperties::m_ZoneScript
    char const* m_StartScript;    // +0x40
};

// ShipPlaceInfo — ship placement in a room (PlayerShipPlacement / ForSaleShipPlacement).
// Retail size 0x40.
struct COMMON_API ShipPlaceInfo
{
    ShipPlaceInfo();
    // Retail exports neither a copy ctor nor operator= (see CharPlaceInfo).
    ~ShipPlaceInfo();

    ShipPlaceInfo& operator=(ShipPlaceInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* m_Nickname;        // +0x00  copied from the matched Setpoint's Name on "name="
    Csys m_Frame;                  // +0x04  copied from the matched Setpoint's Frame on "name="
    bool m_IsPlayerShip;          // +0x34  true for [PlayerShipPlacement], false for [ForSaleShipPlacement]
    bool m_IsForSale;             // +0x35  false for [PlayerShipPlacement], true for [ForSaleShipPlacement]
    char const* m_LandingScript;   // +0x38  [PlayerShipPlacement] "landing_script" only
    char const* m_LaunchingScript; // +0x3c  [PlayerShipPlacement] "launching_script" only
};

// RoomButtonInfo::Behavior: the "behavior=" option table RoomData::read_Hotspot_block reads
// (.data:063eabc8, names as in the table; no match gives -1). The client's NavBar keeps the
// same value as a service tab's type.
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
// Retail size 0x2c.
struct COMMON_API RoomButtonInfo
{
    RoomButtonInfo();
    // Retail exports neither a copy ctor nor operator=: RoomData keeps its hotspots as
    // RoomButtonInfo* (vector at retail +0x194, filled by read_Hotspot_block through the
    // allocate-and-append helper FUN_06279400).
    ~RoomButtonInfo();

    RoomButtonInfo& operator=(RoomButtonInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* m_Name;               // +0x00
    char const* m_RoomSwitch;         // +0x04  "room_switch="
    char const* m_VirtualRoom;        // +0x08  "virtual_room="
    char const* m_SetVirtualRoom;     // +0x0c  "set_virtual_room="
    int m_Behavior;                   // +0x10  "behavior=", HotspotBehavior, -1 if unset
    unsigned int m_StateSend;         // +0x14  "state_send=" bitmask
    unsigned int m_StateRead;         // +0x18  "state_read=" bitmask
    char const* m_StateTransition[4]; // +0x1c/0x20/0x24/0x28  "state_transition=", up to 4 entries
};

// RoomLightInfo — light entity from Thorn type 5.
struct COMMON_API RoomLightInfo
{
    RoomLightInfo();
    ~RoomLightInfo();

    RoomLightInfo& operator=(RoomLightInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    Csys m_Frame;         // +0x00, 0x30 bytes
    // +0x30 -- RoomData::add_set_script_light (0x15960) copies this from
    // ThornLightProperties+0xC/+0x10/+0x14. A direction, not a colour: read_set_script's
    // "LtShadowSource"/"LtGlareSource" branch (06274ec9) rotates it by the entity's orientation
    // and normalizes it into RoomData's Shadow/m_GlareLightDirection; the ctor/clear default is
    // (0, 0, -1.0f).
    Vector m_Direction;
    // +0x3C -- ThornLightProperties+0x28. Retail's named-light branch compares exactly this
    // dword against 3 (06274eb1 `CMP [ESP+0xd4],EBX` with EBX=3, set at 06274dd3) and takes
    // the rotate-the-direction path when it matches, versus copying the entity's own position
    // for every other value. So 3 selects directional-light semantics; the meaning of the
    // other values is not established by any call site in this module, hence the neutral name.
    int m_Mode;
    // +0x40 -- ThornLightProperties+0x2C/+0x30/+0x34. The RGB colour: the same
    // named-light branch stores this triple verbatim into RoomData::m_ShadowLightColor /
    // m_GlareLightColor (06274f9d / 062750cb) on both the mode==3 and mode!=3 paths, i.e. it is
    // the one field that survives unchanged regardless of the geometry interpretation.
    float m_Color[3];
    // +0x4C, 0x58 bytes -- the undecoded tail of ThornLightProperties (+0x38..+0x90); nothing
    // in Common.dll reads past +0x34. Left uninitialized by the ctor/clear() (0x13410 /
    // 0x13490 skip from +0x38 to +0xa4). Its layout is not decoded.
    unsigned char m_Opaque4C[0x58];
    // +0xA4 -- add_set_script_light's 4th parameter; read_set_script passes the Thorn
    // entity's +0x40 byte (0627510a). The ctor/clear() zero it; no reader in common.dll.
    unsigned char m_Type;
    // +0xA5..+0xA7: trailing compiler alignment padding, not addressed by any retail code path.
};

static_assert(sizeof(RoomLightInfo) == 0xA8, "RoomLightInfo sizeof 0xA8");
static_assert(offsetof(RoomLightInfo, m_Direction) == 0x30, "RoomLightInfo+0x30 direction");
static_assert(offsetof(RoomLightInfo, m_Mode) == 0x3C, "RoomLightInfo+0x3C mode");
static_assert(offsetof(RoomLightInfo, m_Color) == 0x40, "RoomLightInfo+0x40 colour");
static_assert(offsetof(RoomLightInfo, m_Opaque4C) == 0x4C, "RoomLightInfo+0x4C opaque tail");
static_assert(offsetof(RoomLightInfo, m_Type) == 0xA4, "RoomLightInfo+0xA4 type byte");

// RoomPropInfo — furniture/prop from Thorn type 1 (COMPOUND).
// Retail size 0x54.
struct COMMON_API RoomPropInfo
{
    RoomPropInfo();
    // Retail exports operator= (0x062612b0, a 0x15-dword block copy) but no copy ctor (the
    // implicit trivial one is not exported).
    ~RoomPropInfo();

    RoomPropInfo& operator=(RoomPropInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    // Field meanings from the one producer, RoomData::read_set_script's COMPOUND branch
    // (FUN_062788b0 then .text:06274d4e..06274dcb), and the one consumer, freelancer.exe
    // FUN_0044a030, which copies each into a Gf::ObjectProp (0x0044a0b7..0x0044a27f).
    char const* m_Template;       // +0x00 entity +0x3c (the archetype / PetalDB nickname)
    char const* m_Name;           // +0x04 entity +0x38
    int m_Category;               // +0x08 PetalInterfaceDatabase::get_category("category")
    Csys m_Frame;                 // +0x0C entity +0x08 position, +0x14 orientation
    bool m_Visible;              // +0x3C entity flags bit 1 -> RoomObject +0x10
    bool m_Lit;                  // +0x3D entity flags bit 2 -> RoomObject +0x11
    bool m_Fog;                  // +0x3E no "nofog" user property -> RoomObject +0x12
    bool m_RoomMain;             // +0x3F "hardpoint" user property, or category 0 -> prop +0x49
    unsigned char m_LightGroup;   // +0x40 entity +0x40 byte -> RoomObject +0x15
    unsigned char m_Layer;        // +0x41 entity +0x41 byte -> RoomObject +0x16
    unsigned m_RenderType;        // +0x44 ThornGetRenderType(entity, 0) -> RoomObject +0x18
    char const* m_Loadout;        // +0x48 "loadout" user property, or ""
    unsigned m_PriorityID;        // +0x4C CreateID("priority"), 0 without one; RtcSlider gate
    bool m_RunningLights;        // +0x50 "running_lights" user property -> RoomObject +0x14
};

// operator= (0x062612b0) block-copies 0x15 dwords.

// ExhaustNozzleInfo — engine exhaust nozzle offset.
// Retail size 0x3c.
struct COMMON_API ExhaustNozzleInfo
{
    ExhaustNozzleInfo();
    ExhaustNozzleInfo& operator=(ExhaustNozzleInfo const& other);

    bool GetHardpointOffsetNS(Transform& out) const;  // retail: GetHardpointOffset_NS

    // Fields as CEEngine's ctor fills each appended element (.text:06295d73-06295dad).
    unsigned short m_SubObjID;     // +0x00  SUBOBJ_ID_NONE (0, .rdata:063a4aa4) = no hardpoint bound
    int m_Index;                   // +0x04  N of "HpEngine0<N>" (.text:06295d7a)
    long m_ParentInstance;         // +0x08  FindHardpoint_OS out handle (.text:06295d81)
    Transform m_Offset;            // +0x0C  hardpoint Orient then Position
};

class RoomData;

// FlashLightSetInfo::Mode, stamped by read_FlashLightSet_block / read_FlashLightLine_block and
// tested by FlashLightSetInfo::fixup; 0 is the cleared state.
enum FlashLightMode
{
    FLASH_LIGHT_MODE_SET = 1,     // the m_LightFrames are used verbatim
    FLASH_LIGHT_MODE_LINE = 2,    // m_NumLineLights frames interpolated between m_LightFrames[0] and [1]
};
// FlashLightSetInfo -- ctor 0x06273bb0 / dtor 0x06273bf0 / clear 0x06273c30 /
// add_light_csys 0x06273d70 / unfixup 0x06274120. Per-object runtime table of resolved
// flashlight-hardpoint frames (unrelated to RoomLightInfo, 0x06273410).
//
// clear()/dtor reset the two 64-slot Csys banks (m_LightFrames/m_FinalFrames) with
// Csys::set_identity() (0x06261170) inlined per slot.
struct COMMON_API FlashLightSetInfo
{
public:
    FlashLightSetInfo();
    ~FlashLightSetInfo();

    void Clear();  // retail: clear
    // .text:06273bf0: the exported ?destroy@FlashLightSetInfo@@QAEXXZ and the destructor are
    // one ICF-folded body (free both string banks, then tail-jump into clear()).
    void Destroy();  // retail: destroy
    void Unfixup();  // retail: unfixup

    // 0x06273db0 ?fixup@FlashLightSetInfo@@QAEXJPBVHardpointSummary@@PBVRoomData@@@Z.
    // Resolves m_HardpointNames[]/m_SetpointNames[] (hardpoints of the room's compound instance,
    // then room setpoints) into m_LightFrames[0..m_NumLights), then appends to m_FinalFrames:
    // Mode 1 copies m_LightFrames verbatim (add_light_csys inlined), Mode 2 interpolates
    // m_NumLineLights steps between m_LightFrames[0] and m_LightFrames[1]. Called by
    // RoomData::fixup_FlashLight_list (0x06277000) and RoomData::fixup (0x06277ce5). The
    // Instance argument is not read.
    // retail: fixup
    void Fixup(long instance, CHardpointSummary const* hpSum, RoomData const* room);

private:
    // Private in retail (?add_light_csys@FlashLightSetInfo@@AAEXABVCsys@@@Z). fixup() inlines
    // the same append rather than calling it.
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
    // clear() (0x06273c30): 7 floats + a mode, defaulting to 1.0f, 1.0f, 1.0f, 2.0f, 0.1f,
    // 0.2f, 1.0f, 0. The floats are the [FlashlightSet] / [FlashlightLine] keys color (or
    // icolor / 255), scale, gap, blink, endpause (read_FlashLightSet_block 0x06276c00); only
    // Mode is read by fixup(), the rest by the client's room flashlights (freelancer 0044a3a0).
    float m_ColorR;   // +0x00  0x3f800000 = 1.0f
    float m_ColorG;   // +0x04  0x3f800000 = 1.0f
    float m_ColorB;   // +0x08  0x3f800000 = 1.0f
    float m_Scale;    // +0x0C  0x40000000 = 2.0f
    float m_Gap;      // +0x10  0x3dcccccd = 0.1f
    float m_Blink;    // +0x14  0x3e4ccccd = 0.2f
    float m_EndPause; // +0x18  0x3f800000 = 1.0f
    long  m_Mode;     // +0x1C  0 -- fixup() branches on this: 1 = copy m_LightFrames verbatim,
                    // 2 = interpolate m_LightFrames[0]/[1] over m_NumLineLights steps

    // +0x020/+0x120: 64 parallel malloc'd string slots. m_HardpointNames[i]/m_SetpointNames[i]
    // form a pair per light slot (fixup() resolves m_HardpointNames[i] against a
    // HardpointSummary, then overrides that Csys from a room setpoint lookup when
    // m_SetpointNames[i] is also set). Freed with malloc_strfree, same as the rest of the
    // port's malloc'd char* fields.
    char const* m_HardpointNames[64];  // +0x020
    char const* m_SetpointNames[64];   // +0x120

    // +0x220: bank of 64 Csys, default-identity (see class comment). Populated by
    // fixup() from m_HardpointNames/m_SetpointNames; left at identity until that exists.
    Csys m_LightFrames[64];            // +0x220

    long m_NumLights;      // +0xE20 -- count of valid m_HardpointNames/m_LightFrames slots
    long m_NumLineLights;  // +0xE24 -- "numlights" ([FlashlightLine] only); fixup() reads it when Mode == 2
    long m_Cursor;         // +0xE28 -- write index into m_FinalFrames; reset to 0 by unfixup()

    // +0xE2C: second bank of 64 Csys, also default-identity. add_light_csys() appends to
    // m_FinalFrames[Cursor++].
    Csys m_FinalFrames[64];            // +0xE2C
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
// RoomData -- one room of a base (E:\FL\Scratch\Source\Common\RoomData.cpp). Retail
// sizeof 0x208; every field below is at its retail offset in retail order (the vectors are
// 0x10 bytes in VC6, the port's std::vector differs in size, so the offsets after +0x134
// are documentation, not layout). Records are owned through pointers in the vectors;
// destroy() deletes them, clear() only drops them.
//   ctor 06274150, dtor 06274300, copy ctor 06261330 and operator= 06261780 (both the
//   compiler-generated memberwise copies: strings and record pointers are SHARED), clear
//   06274540, destroy 062748d0.
// freelancer.exe and Server.dll read the fields directly.
// ---------------------------------------------------------------------------
class COMMON_API RoomData
{
public:
    RoomData();
    // 0x06261330 / 0x06261780: memberwise. Strings and record pointers are copied as
    // pointers (the copy shares them with Other), Animations by a 0x20-dword block copy, the
    // camera by RoomCameraInfo's implicit copy (06261762 REP MOVSD 0x10) in the copy ctor
    // and by RoomCameraInfo::operator= (06261d59) in the assignment.
    RoomData(RoomData const& other) = default;
    ~RoomData();
    RoomData& operator=(RoomData const& other) = default;

    // 06277c50: read_from_ini(File) unless m_Loaded, then m_Loaded = true.
    void Load();  // retail: load
    void Unload();  // retail: unload
    // Retail 0x06277c10 stores param_1 at +0x00 and param_2 at +0x04, and its only caller
    // (BaseData::read_Room_block, .text:0626504f..06265058) passes (BaseData+0 = base id,
    // CreateID("%X_%s") = room id, nickname, file).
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
    // Everything below is private in retail (`AAE` / `CAX` in the mangled names, e.g.
    // ?read_from_ini@RoomData@@AAEXPBD@Z, ?make_setpoint_name_generic@RoomData@@CAXPBDPAD@Z).
    // FlashLightSetInfo::fixup (0x06273db0) calls apply_setpoint, so it is a friend.
    friend struct FlashLightSetInfo;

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
    // The parameters in RoomPropInfo field order (+0x00 .. +0x50).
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

    // 06275bb0, called from fixup() only.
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
    unsigned GetBaseID() const { return m_BaseID; }
    void SetBaseID(unsigned value) { m_BaseID = value; }
    unsigned GetRoomID() const { return m_RoomID; }
    void SetRoomID(unsigned value) { m_RoomID = value; }
    bool IsLoaded() const { return m_Loaded; }
    char* GetNickname() const { return m_Nickname; }
    char* const* GetAnimations() const { return m_Animations; }
    const bool* GetAnimationLoop() const { return m_AnimationLoop; }
    int GetAnimationCount() const { return m_AnimationCount; }
    char* GetGoodscartScript() const { return m_GoodscartScript; }
    unsigned GetGoodscartPriorityID() const { return m_GoodscartPriorityID; }
    const IDString& GetMusic() const { return m_Music; }
    const IDString& GetAmbient() const { return m_Ambient; }
    bool IsMusicLoop() const { return m_MusicLoop; }
    bool IsAmbientLoop() const { return m_AmbientLoop; }
    const Vector& GetAmbientColor() const { return m_AmbientColor; }
    bool HasShadowLight() const { return m_ShadowLight; }
    bool HasGlareLight() const { return m_GlareLight; }
    bool IsGlareLightWorldSpaceDir() const { return m_GlareLightWorldSpaceDir; }
    const Vector& GetGlareLightPosition() const { return m_GlareLightPosition; }
    const Vector& GetGlareLightDirection() const { return m_GlareLightDirection; }
    const Vector& GetGlareLightColor() const { return m_GlareLightColor; }
    const std::vector<RoomCameraInfo*>& GetCameras() const { return m_Cameras; }
    const std::vector<RoomLightInfo*>& GetLights() const { return m_Lights; }
    const std::vector<RoomPropInfo*>& GetProps() const { return m_Props; }
    const std::vector<SetpointInfo*>& GetSetpoints() const { return m_Setpoints; }
    const std::vector<CharPlaceInfo*>& GetCharacterPlacements() const { return m_CharacterPlacements; }
    const std::vector<ShipPlaceInfo*>& GetShipPlacements() const { return m_ShipPlacements; }
    const std::vector<RoomButtonInfo*>& GetHotspots() const { return m_Hotspots; }
    const std::vector<FlashLightSetInfo*>& GetFlashLightSets() const { return m_FlashLightSets; }
    const std::vector<AmbientScriptInfo*>& GetAmbientScripts() const { return m_AmbientScripts; }
    const RoomCameraInfo& GetCamera() const { return m_Camera; }

private:
    // Retail field map, in retail order. init (06277c10) writes +0x00..+0x10, read_RoomInfo_block
    // (06275490) +0x14..+0xc8, read_Sound_block (06275860) +0xcc..+0xd5, read_set_script
    // (06274b40) +0xd8..+0x130 and the record vectors, read_Camera_block (06275aa0) +0x1c4,
    // setup_Camera (06275bb0) +0x1c8.
    unsigned m_BaseID;                    // +0x00
    unsigned m_RoomID;                    // +0x04
    // +0x08: set by init (0) and load (1). Neither the ctor nor clear() writes it (06274150,
    // 06274540): it stays uninitialised until init, its only creator (BaseData::read_Room_block)
    // calling init right after the ctor.
    bool m_Loaded;
    char* m_Nickname;                     // +0x0c  malloc_strcpy (init)
    char* m_File;                         // +0x10  malloc_strcpy (init)
    // +0x14 "animation" / "animation_oneshot" names, +0x94 their loop flags (1 / 0), +0xb4 the
    // count. read_RoomInfo_block indexes both arrays by the count with no bound check.
    char* m_Animations[0x20];             // +0x14
    bool m_AnimationLoop[0x20];           // +0x94
    int m_AnimationCount;                 // +0xb4
    char* m_GoodscartScript;              // +0xb8  "goodscart_script" value 0
    unsigned m_GoodscartPriorityID;       // +0xbc  CreateID(value 1), 0 without one; RtcSlider gate
    bool m_CutoffShadowZFlag;                // +0xc0
    float m_CutoffShadowZ;                // +0xc4
    float m_ExtraShadowHeightOffset;      // +0xc8
    IDString m_Music;                    // +0xcc  [Sound] music = id [, oneshot]
    IDString m_Ambient;                  // +0xd0  [Sound] ambient = id [, oneshot]
    bool m_MusicLoop;                    // +0xd4  1 unless "oneshot"
    bool m_AmbientLoop;                  // +0xd5  1 unless "oneshot"
    // +0xd8: the set_script's ambient entity (Thorn type 9): three ints / 255.0. clear (1,1,1).
    Vector m_AmbientColor;
    // +0xe4..+0x108: the set_script light named "LtShadowSource"; +0x10c..+0x130 the one named
    // "LtGlareSource". The flag at +0xe5 / +0x10d is 1 when the light is directional (D3D light
    // type 3 in the light blob): then the direction (+0xf4 / +0x11c) is the blob's direction
    // turned by the entity's orientation (3DMathEngine slot 11) and normalized; for any other
    // light type only the position (+0xe8 / +0x110, the entity's own) is written.
    bool m_ShadowLight;                  // +0xe4
    bool m_ShadowLightWorldSpaceDir;     // +0xe5  clear: 1
    Vector m_ShadowLightPosition;         // +0xe8
    Vector m_ShadowLightDirection;        // +0xf4  clear: (0, 1, 0)
    Vector m_ShadowLightColor;            // +0x100 the blob's diffuse colour
    bool m_GlareLight;                   // +0x10c
    bool m_GlareLightWorldSpaceDir;      // +0x10d clear: 1
    Vector m_GlareLightPosition;          // +0x110
    Vector m_GlareLightDirection;         // +0x11c clear: (0, 1, 0)
    Vector m_GlareLightColor;             // +0x128
    // The owned record vectors. destroy() deletes every element; clear() only empties them.
    std::vector<RoomCameraInfo*> m_Cameras;           // +0x134 set_script cameras (type 3)
    std::vector<RoomLightInfo*> m_Lights;             // +0x144 set_script lights (type 5, on)
    std::vector<RoomPropInfo*> m_Props;               // +0x154 set_script compounds (type 1)
    std::vector<SetpointInfo*> m_Setpoints;           // +0x164 set_script setpoints (types 3, 7)
    std::vector<CharPlaceInfo*> m_CharacterPlacements; // +0x174 one per zs/zg setpoint
    // +0x184: [PlayerShipPlacement] and [ForSaleShipPlacement] in file order; the bytes +0x34 /
    // +0x35 of the record tell them apart. freelancer.exe FUN_00448a60 indexes it directly.
    std::vector<ShipPlaceInfo*> m_ShipPlacements;
    std::vector<RoomButtonInfo*> m_Hotspots;          // +0x194 [Hotspot]
    std::vector<FlashLightSetInfo*> m_FlashLightSets; // +0x1a4 [FlashlightSet] / [FlashlightLine]
    std::vector<AmbientScriptInfo*> m_AmbientScripts; // +0x1b4 [Room] scene =
    char* m_CameraName;                   // +0x1c4 [Camera] name
    RoomCameraInfo m_Camera;              // +0x1c8 the camera setup_Camera resolved
};
