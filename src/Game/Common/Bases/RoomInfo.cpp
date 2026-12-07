// The records inside a room description: RoomCameraInfo, SetpointProperties, SetpointInfo,
// CharPlaceInfo, ShipPlaceInfo, RoomButtonInfo, RoomLightInfo, RoomPropInfo and ExhaustNozzleInfo.
//
// RoomData (RoomData.cpp) owns lists of these.
//
// Retail: Common.dll, Common\SetpointProperties.cpp and Common\RoomData.cpp.

#include "Common/RoomData.h"
#include "Common/CmnMisc.h" // malloc_strcpy / malloc_strfree
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------------------
// Room sub-structure implementations
// ---------------------------------------------------------------------------

RoomCameraInfo::RoomCameraInfo()
    : Name(nullptr)
    , Fov(35.0f)
    , NearPlane(0.25f)
    , FarPlane(1000000.0f)
{
    Frame.SetIdentity();
}

RoomCameraInfo::~RoomCameraInfo()
{
    // RVA 0x13300, ICF-shared with destroy().
    Destroy();
}

// 06273370: no self-assignment test, so assigning an object to itself drops its Name and
// resets its Frame, as retail.
RoomCameraInfo& RoomCameraInfo::operator=(RoomCameraInfo const& other)
{
    Destroy();
    MallocStrcpy(const_cast<char**>(&Name), other.Name);
    Frame = other.Frame;
    Fov = other.Fov;
    NearPlane = other.NearPlane;
    FarPlane = other.FarPlane;
    return *this;
}

void RoomCameraInfo::Clear()
{
    Name = nullptr;
    Frame.SetIdentity();
    Fov = 35.0f;
    NearPlane = 0.25f;
    FarPlane = 1000000.0f;
}

void RoomCameraInfo::Destroy()
{
    // RVA 0x13300 (ICF-shared with the dtor).
    MallocStrfree(const_cast<char**>(&Name));
    Clear();
}

// SetpointProperties strings: +0x08 (Segment) is owned through malloc_strcpy /
// malloc_strfree in every retail writer (0627b220, 0627b501, 0627b1d8), never StringAlloc.

// 0627b190. +2/+3 and NameBuffer[1..15] are not written.
SetpointProperties::SetpointProperties()
    : m_Valid(0)
    , m_ZoneScript(0)
    , m_CharType(SETPOINT_CHAR_NONE)
    , m_Segment(nullptr)
    , m_Zone(-1)
    , m_Posture(SETPOINT_POSTURE_UNSET)
{
    m_NameBuffer[0] = '\0';
}

// 0627b1d0 (ICF-shared with destroy()).
SetpointProperties::~SetpointProperties()
{
    Destroy();
}

// 0627b200. Segment is duplicated here (unlike operator=).
SetpointProperties::SetpointProperties(SetpointProperties const& other)
    : m_Valid(other.m_Valid)
    , m_ZoneScript(other.m_ZoneScript)
    , m_CharType(other.m_CharType)
    , m_Segment(nullptr)
{
    MallocStrcpy(const_cast<char**>(&m_Segment), other.m_Segment);
    m_Zone = other.m_Zone;
    strcpy(m_NameBuffer, other.m_NameBuffer);
    m_Posture = other.m_Posture;
}

// 06261270 (??4SetpointProperties, ICF-folded with MissileUseStruct::operator=): a plain
// 9-dword block copy. +0x08 is copied as a pointer, so the two objects share Segment and the
// old one leaks -- retail's own hazard, kept.
SetpointProperties& SetpointProperties::operator=(SetpointProperties const& other)
{
    m_Valid = other.m_Valid;
    m_ZoneScript = other.m_ZoneScript;
    m_CharType = other.m_CharType;
    m_Segment = other.m_Segment;
    m_Zone = other.m_Zone;
    memcpy(m_NameBuffer, other.m_NameBuffer, sizeof(m_NameBuffer));
    m_Posture = other.m_Posture;
    return *this;
}

// 0627b1b0. +0x08 is overwritten with 0 WITHOUT being freed (retail leaks it here; destroy()
// is the freeing variant).
void SetpointProperties::Clear()
{
    m_Valid = 0;
    m_ZoneScript = 0;
    m_CharType = SETPOINT_CHAR_NONE;
    m_Segment = nullptr;
    m_Zone = -1;
    m_NameBuffer[0] = '\0';
    m_Posture = SETPOINT_POSTURE_UNSET;
}

// 0627b1d0
void SetpointProperties::Destroy()
{
    MallocStrfree(const_cast<char**>(&m_Segment));
    Clear();
}

// 0627b250. The unbounded copy is retail's (a source longer than 15 characters runs into
// Posture at +0x20), reproduced as is. toupper through unsigned char gives the C-locale result
// MSVCRT gives the sign-extended char retail passes.
void SetpointProperties::SetSegment(char const* newSegment)
{
    strcpy(m_NameBuffer, newSegment);
    size_t length = strlen(m_NameBuffer);
    size_t index = 0;
    for (index = 0; index < length; ++index)
        m_NameBuffer[index] = (char)toupper((unsigned char)m_NameBuffer[index]);
}

// Helpers local to this file.
namespace
{
    const char g_SetpointSource[] = "E:\\FL\\Scratch\\Source\\Common\\SetpointProperties.cpp";

    // .data:063fbbe0 .. 063fbfe0 -- combine_to_name's result buffer (0x400 bytes).
    char g_SetpointNameBuffer[0x400];
} // namespace

// 0627b2b0. Name convention "zs|zg / pc|npc|none|rpc / <+8> / <zone> / <+0x10> / posture".
// No reset of the object first: fields not reached keep their previous values.
void SetpointProperties::ExtractFromName(char const* fullName)
{
    // A null name crashes in the strlen, as retail. tolower as in set_segment.
    char* work = nullptr;
    MallocStrcpy(&work, fullName);
    size_t length = strlen(work);
    size_t index = 0;
    for (index = 0; index < length; ++index)
        work[index] = (char)tolower((unsigned char)work[index]);

    char* prefixToken = strtok(work, "/");
    char* charTypeToken = strtok(nullptr, "/");
    char* segmentToken = strtok(nullptr, "/");
    char* zoneToken = strtok(nullptr, "/");
    char* nameToken = strtok(nullptr, "/");
    char const* postureToken = strtok(nullptr, "/");

    // Neither "zs" nor "zg": not a setpoint, no dump. A null prefix crashes, as retail.
    if (strcmp(prefixToken, "zs") != 0 && strcmp(prefixToken, "zg") != 0)
    {
        m_Valid = 0;
        MallocStrfree(&work);
        return;
    }

    // A missing token 0..4 is reported and parsing carries on regardless (a null token then
    // crashes below, exactly as retail does).
    if (postureToken == nullptr)
        postureToken = "";
    m_Valid = 1;
    if (prefixToken == nullptr || charTypeToken == nullptr || segmentToken == nullptr ||
        zoneToken == nullptr || nameToken == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: setpoint name %s does not match naming convention\n",
              g_SetpointSource, 0x78, fullName);
    }

    if (strcmp(prefixToken, "zs") == 0)
        m_ZoneScript = 1;
    else if (strcmp(prefixToken, "zg") == 0)
        m_ZoneScript = 0;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: setpoint name prefix %s (of %s) is not zs/ or zg/\n",
              g_SetpointSource, 0x87, prefixToken, fullName);

    if (strcmp(charTypeToken, "pc") == 0)
        m_CharType = SETPOINT_CHAR_PC;
    else if (strcmp(charTypeToken, "npc") == 0)
        m_CharType = SETPOINT_CHAR_NPC;
    else if (strcmp(charTypeToken, "none") == 0)
        m_CharType = SETPOINT_CHAR_NONE;
    else if (strcmp(charTypeToken, "rpc") == 0)
        m_CharType = SETPOINT_CHAR_RPC;
    else
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: setpoint character type %s (of %s) is not pc, npc, none, or rpc\n",
              g_SetpointSource, 0x9e, charTypeToken, fullName);

    // The previous value is not freed.
    MallocStrcpy(const_cast<char**>(&m_Segment), segmentToken);

    char* zoneEnd = nullptr;
    m_Zone = strtol(zoneToken, &zoneEnd, 10);
    if (zoneEnd != nullptr && *zoneEnd != '\0')
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: setpoint zone number %s (of %s) is not a number\n",
              g_SetpointSource, 0xac, zoneToken, fullName);

    SetSegment(nameToken);

    if (strcmp(postureToken, "stand") == 0)
        m_Posture = SETPOINT_POSTURE_STAND;
    else if (strcmp(postureToken, "sitlow") == 0)
        m_Posture = SETPOINT_POSTURE_SIT_LOW;
    else if (strcmp(postureToken, "sithigh") == 0)
        m_Posture = SETPOINT_POSTURE_SIT_HIGH;
    else
    {
        if (m_ZoneScript == 0)
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: invalid posture %s in setpoint marker %s - if this is a special "
                  "relocation marker, mark it with Zs\n",
                  g_SetpointSource, 0xc8, postureToken, fullName);
        m_Posture = SETPOINT_POSTURE_SPECIAL;
    }

    MallocStrfree(&work);
}

// 0627b660: unchecked appends into the shared buffer.
char const* SetpointProperties::CombineToName() const
{
    if (m_Valid == 0)
        return nullptr;

    g_SetpointNameBuffer[0] = '\0';
    strcat(g_SetpointNameBuffer, m_ZoneScript != 0 ? "Zs/" : "Zg/");

    if (m_CharType == SETPOINT_CHAR_PC)
        strcat(g_SetpointNameBuffer, "pc/");
    else if (m_CharType == SETPOINT_CHAR_RPC)
        strcat(g_SetpointNameBuffer, "rpc/");
    else if (m_CharType == SETPOINT_CHAR_NPC)
        strcat(g_SetpointNameBuffer, "npc/");
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_SetpointSource, 0xfe,
              "Invalid occupancy value for setpoint\n");

    // No null test: a null Segment faults, as retail.
    strcat(g_SetpointNameBuffer, m_Segment);
    strcat(g_SetpointNameBuffer, "/");

    char zoneText[0x40];
    sprintf(zoneText, "%02d/", m_Zone);
    strcat(g_SetpointNameBuffer, zoneText);

    strcat(g_SetpointNameBuffer, m_NameBuffer);
    strcat(g_SetpointNameBuffer, "/");

    if (m_Posture == SETPOINT_POSTURE_STAND)
        strcat(g_SetpointNameBuffer, "stand");
    else if (m_Posture == SETPOINT_POSTURE_SIT_LOW)
        strcat(g_SetpointNameBuffer, "sitlow");
    else if (m_Posture == SETPOINT_POSTURE_SIT_HIGH)
        strcat(g_SetpointNameBuffer, "sithigh");
    else if (m_Posture == SETPOINT_POSTURE_SPECIAL)
        strcat(g_SetpointNameBuffer, "special");
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_SetpointSource, 0x127,
              "Invalid posture value for setpoint\n");

    return g_SetpointNameBuffer;
}

SetpointInfo::SetpointInfo()
    : Name(nullptr)
{
    Frame.SetIdentity();
}

SetpointInfo::SetpointInfo(SetpointInfo const& other)
    : Name(other.Name)
    , Frame(other.Frame)
    , Props(other.Props)
{
    // 0x062612d0. Name is copied as a pointer: the copy shares it with Other, as in retail.
}

SetpointInfo::~SetpointInfo()
{
    Destroy();
}

void SetpointInfo::Clear()
{
    Name = nullptr;
    Frame.SetIdentity();
    Props.Clear();
}

// 062737c0
void SetpointInfo::Destroy()
{
    MallocStrfree(const_cast<char**>(&Name));
    Props.Destroy();
    Clear();
}

CharPlaceInfo::CharPlaceInfo()
    : Name(nullptr)
    , CharType(SETPOINT_CHAR_NONE)
    , Posture(SETPOINT_POSTURE_UNSET)
    , ZoneScript(0)
    , StartScript(nullptr)
{
    Frame.SetIdentity();
}

CharPlaceInfo::~CharPlaceInfo()
{
    Destroy();
}

void CharPlaceInfo::Clear()
{
    Name = nullptr;
    Frame.SetIdentity();
    CharType = SETPOINT_CHAR_NONE;
    Posture = SETPOINT_POSTURE_UNSET;
    ZoneScript = 0;
    StartScript = nullptr;
}

// 062738f0 (ICF-shared with the dtor)
void CharPlaceInfo::Destroy()
{
    MallocStrfree(const_cast<char**>(&Name));
    MallocStrfree(const_cast<char**>(&StartScript));
    Clear();
}

// 06273960
bool CharPlaceInfo::IsNamed(char const* testName) const
{
    if (Name == nullptr)
        return false;
    return CallDacomStricmp(Name, testName) == 0;
}

ShipPlaceInfo::ShipPlaceInfo()
    : Nickname(nullptr)
    , IsPlayerShip(false)
    , IsForSale(false)
    , LandingScript(nullptr)
    , LaunchingScript(nullptr)
{
    Frame.SetIdentity();
}

ShipPlaceInfo::~ShipPlaceInfo()
{
    Destroy();
}

void ShipPlaceInfo::Clear()
{
    Nickname = nullptr;
    Frame.SetIdentity();
    IsPlayerShip = false;
    IsForSale = false;
    LandingScript = nullptr;
    LaunchingScript = nullptr;
}

void ShipPlaceInfo::Destroy()
{
    // 06273a50 (ICF-shared with the dtor)
    MallocStrfree(const_cast<char**>(&Nickname));
    MallocStrfree(const_cast<char**>(&LandingScript));
    MallocStrfree(const_cast<char**>(&LaunchingScript));
    Clear();
}

RoomButtonInfo::RoomButtonInfo()
    : Name(nullptr)
    , RoomSwitch(nullptr)
    , VirtualRoom(nullptr)
    , SetVirtualRoom(nullptr)
    , Behavior(-1)
    , StateSend(0)
    , StateRead(0)
    , StateTransition{nullptr, nullptr, nullptr, nullptr}
{
}

RoomButtonInfo::~RoomButtonInfo()
{
    Destroy();
}

void RoomButtonInfo::Clear()
{
    Name = nullptr;
    RoomSwitch = nullptr;
    VirtualRoom = nullptr;
    SetVirtualRoom = nullptr;
    Behavior = -1;
    StateSend = 0;
    StateRead = 0;
    StateTransition[0] = nullptr;
    StateTransition[1] = nullptr;
    StateTransition[2] = nullptr;
    StateTransition[3] = nullptr;
}

void RoomButtonInfo::Destroy()
{
    // 06273b30 (ICF-shared with the dtor)
    MallocStrfree(const_cast<char**>(&Name));
    MallocStrfree(const_cast<char**>(&RoomSwitch));
    MallocStrfree(const_cast<char**>(&VirtualRoom));
    MallocStrfree(const_cast<char**>(&SetVirtualRoom));
    int transitionIndex = 0;
    for (transitionIndex = 0; transitionIndex < 4; ++transitionIndex)
        MallocStrfree(const_cast<char**>(&StateTransition[transitionIndex]));
    Clear();
}

RoomLightInfo::RoomLightInfo()
    : Type(0)
{
    // RVA 0x13410. Direction (+0x30) is the ThornLightProperties +0xC triple read_set_script
    // rotates and normalises.
    Frame.SetIdentity();
    Direction.x = 0.0f;
    Direction.y = 0.0f;
    Direction.z = -1.0f;
    // Retail leaves +0x3C..+0xA3 (Mode, Color, opaque4C) uninitialized; not zero-filled on
    // purpose. add_set_script_light overwrites the whole range before use.
}

RoomLightInfo::~RoomLightInfo()
{
    Destroy();
}

void RoomLightInfo::Clear()
{
    // RVA 0x13490: as the constructor, leaving Mode/Color/opaque4C untouched.
    Frame.SetIdentity();
    Direction.x = 0.0f;
    Direction.y = 0.0f;
    Direction.z = -1.0f;
    Type = 0;
}

RoomLightInfo& RoomLightInfo::operator=(RoomLightInfo const& other)
{
    // RVA 0x1290: a plain 0xA8-byte copy, no self-assignment check.
    Frame = other.Frame;
    Direction.x = other.Direction.x;
    Direction.y = other.Direction.y;
    Direction.z = other.Direction.z;
    Mode = other.Mode;
    Color[0] = other.Color[0];
    Color[1] = other.Color[1];
    Color[2] = other.Color[2];
    memcpy(Opaque4C, other.Opaque4C, sizeof(Opaque4C));
    Type = other.Type;
    return *this;
}

void RoomLightInfo::Destroy()
{
    // RVA 0x48920 (ICF-folded empty body).
}

RoomPropInfo::RoomPropInfo()
    : TemplateName(nullptr)
    , Name(nullptr)
    , Category(-1)
    , Visible(true)
    , Lit(true)
    , Fog(true)
    , RoomMain(false)
    , LightGroup(0)
    , Layer(0)
    , RenderType(0)
    , Loadout(nullptr)
    , PriorityID(0)
    , RunningLights(false)
{
    // RVA 0x13510. m_Fog is +0x3e.
    Frame.SetIdentity();
}

RoomPropInfo::~RoomPropInfo()
{
    Destroy();
}

RoomPropInfo& RoomPropInfo::operator=(RoomPropInfo const& other)
{
    // 0x062612b0: a 0x54-byte block copy, strings as raw pointers (shared); the old strings
    // are not freed.
    TemplateName = other.TemplateName;
    Name = other.Name;
    Category = other.Category;
    Frame = other.Frame;
    Visible = other.Visible;
    Lit = other.Lit;
    Fog = other.Fog;
    RoomMain = other.RoomMain;
    LightGroup = other.LightGroup;
    Layer = other.Layer;
    RenderType = other.RenderType;
    Loadout = other.Loadout;
    PriorityID = other.PriorityID;
    RunningLights = other.RunningLights;
    return *this;
}

void RoomPropInfo::Clear()
{
    // RVA 0x135b0. The strings are dropped, not freed (destroy() frees them).
    TemplateName = nullptr;
    Name = nullptr;
    Category = -1;
    Frame.SetIdentity();
    Visible = true;
    Lit = true;
    Fog = true;
    RoomMain = false;
    LightGroup = 0;
    Layer = 0;
    RenderType = 0;
    Loadout = nullptr;
    PriorityID = 0;
    RunningLights = false;
}

void RoomPropInfo::Destroy()
{
    // 06273590 (ICF-shared with the dtor). No clear(): the other fields keep their values.
    MallocStrfree(const_cast<char**>(&TemplateName));
    MallocStrfree(const_cast<char**>(&Name));
    MallocStrfree(const_cast<char**>(&Loadout));
}

ExhaustNozzleInfo::ExhaustNozzleInfo()
    : SubObjID(SUBOBJ_ID_NONE)
    , Index(0)
    , ParentInstance(0)
{
    memset(&Offset, 0, sizeof(Offset));
}

ExhaustNozzleInfo& ExhaustNozzleInfo::operator=(ExhaustNozzleInfo const& other)
{
    SubObjID = other.SubObjID;
    Index = other.Index;
    ParentInstance = other.ParentInstance;
    Offset = other.Offset;
    return *this;
}

bool ExhaustNozzleInfo::GetHardpointOffsetNS(Transform& out) const
{
    // RVA 0x35bf0. SUBOBJ_ID_NONE is read from .rdata:063a4aa4, not an immediate.
    if (SubObjID == SUBOBJ_ID_NONE)
    {
        return false;
    }
    out = Offset;
    return true;
}
