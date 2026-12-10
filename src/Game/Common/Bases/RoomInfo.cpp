// The records inside a room description: RoomCameraInfo, SetpointProperties, SetpointInfo,
// CharPlaceInfo, ShipPlaceInfo, RoomButtonInfo, RoomLightInfo, RoomPropInfo and ExhaustNozzleInfo.
//
// RoomData (RoomData.cpp) owns lists of these.
//
// Retail: Common.dll, Common\SetpointProperties.cpp and Common\RoomData.cpp.

#include "Common/RoomData.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------------------
// Room sub-structure implementations
// ---------------------------------------------------------------------------

// Retail: 0x06273230
RoomCameraInfo::RoomCameraInfo()
    : Name(nullptr)
    , Fov(35.0f)
    , NearPlane(0.25f)
    , FarPlane(1000000.0f)
{
    Frame.SetIdentity();
}

// The same body as Destroy().
// Retail: 0x06273300
RoomCameraInfo::~RoomCameraInfo()
{
    Destroy();
}

// No self-assignment test, so assigning an object to itself drops its Name and
// resets its Frame, as in the original.
// Retail: 0x06273370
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

// Retail: 0x062732a0
void RoomCameraInfo::Clear()
{
    Name = nullptr;
    Frame.SetIdentity();
    Fov = 35.0f;
    NearPlane = 0.25f;
    FarPlane = 1000000.0f;
}

// Retail: 0x06273300
void RoomCameraInfo::Destroy()
{
    MallocStrfree(const_cast<char**>(&Name));
    Clear();
}

// SetpointProperties strings: Segment is owned through MallocStrcpy / MallocStrfree in every
// writer, never StringAlloc.

// NameBuffer[1..15] is not written.
// Retail: 0x0627b190
SetpointProperties::SetpointProperties()
    : Valid(0)
    , ZoneScript(0)
    , CharType(SETPOINT_CHAR_NONE)
    , Segment(nullptr)
    , Zone(-1)
    , Posture(SETPOINT_POSTURE_UNSET)
{
    NameBuffer[0] = '\0';
}

// The same body as Destroy().
// Retail: 0x0627b1d0
SetpointProperties::~SetpointProperties()
{
    Destroy();
}

// Segment is duplicated here (unlike operator=).
// Retail: 0x0627b200
SetpointProperties::SetpointProperties(SetpointProperties const& other)
    : Valid(other.Valid)
    , ZoneScript(other.ZoneScript)
    , CharType(other.CharType)
    , Segment(nullptr)
{
    MallocStrcpy(const_cast<char**>(&Segment), other.Segment);
    Zone = other.Zone;
    strcpy(NameBuffer, other.NameBuffer);
    Posture = other.Posture;
}

// A plain member copy. Segment is copied as a pointer, so the two objects share it and the
// old one leaks, as in the original.
// Retail: 0x06261270
SetpointProperties& SetpointProperties::operator=(SetpointProperties const& other)
{
    Valid = other.Valid;
    ZoneScript = other.ZoneScript;
    CharType = other.CharType;
    Segment = other.Segment;
    Zone = other.Zone;
    memcpy(NameBuffer, other.NameBuffer, sizeof(NameBuffer));
    Posture = other.Posture;
    return *this;
}

// Segment is overwritten with null without being freed (it leaks here, as in the original;
// Destroy() is the freeing variant).
// Retail: 0x0627b1b0
void SetpointProperties::Clear()
{
    Valid = 0;
    ZoneScript = 0;
    CharType = SETPOINT_CHAR_NONE;
    Segment = nullptr;
    Zone = -1;
    NameBuffer[0] = '\0';
    Posture = SETPOINT_POSTURE_UNSET;
}

// Retail: 0x0627b1d0
void SetpointProperties::Destroy()
{
    MallocStrfree(const_cast<char**>(&Segment));
    Clear();
}

// The unbounded copy is the original's (a source longer than 15 characters runs into
// Posture), kept as is. toupper through unsigned char gives the C-locale result MSVCRT gives
// for the sign-extended char the original passes.
// Retail: 0x0627b250
void SetpointProperties::SetSegment(char const* newSegment)
{
    strcpy(NameBuffer, newSegment);
    size_t length = strlen(NameBuffer);
    size_t index = 0;
    for (index = 0; index < length; ++index)
        NameBuffer[index] = (char)toupper((unsigned char)NameBuffer[index]);
}

// Helpers local to this file.
namespace
{
    const char g_SetpointSource[] = "E:\\FL\\Scratch\\Source\\Common\\SetpointProperties.cpp";

    // CombineToName's result buffer.
    char g_SetpointNameBuffer[0x400];
} // namespace

// Name convention "zs|zg / pc|npc|none|rpc / <Segment> / <Zone> / <NameBuffer> / posture".
// No reset of the object first: fields not reached keep their previous values.
// Retail: 0x0627b2b0
void SetpointProperties::ExtractFromName(char const* fullName)
{
    // A null name crashes in the strlen, as in the original. tolower as in SetSegment.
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

    // Neither "zs" nor "zg": not a setpoint, no dump. A null prefix crashes, as in the original.
    if (strcmp(prefixToken, "zs") != 0 && strcmp(prefixToken, "zg") != 0)
    {
        Valid = 0;
        MallocStrfree(&work);
        return;
    }

    // A missing token 0..4 is reported and parsing carries on regardless (a null token then
    // crashes below, as in the original).
    if (postureToken == nullptr)
        postureToken = "";
    Valid = 1;
    if (prefixToken == nullptr || charTypeToken == nullptr || segmentToken == nullptr ||
        zoneToken == nullptr || nameToken == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: setpoint name %s does not match naming convention\n",
              g_SetpointSource, 0x78, fullName);
    }

    if (strcmp(prefixToken, "zs") == 0)
        ZoneScript = 1;
    else if (strcmp(prefixToken, "zg") == 0)
        ZoneScript = 0;
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: setpoint name prefix %s (of %s) is not zs/ or zg/\n",
              g_SetpointSource, 0x87, prefixToken, fullName);

    if (strcmp(charTypeToken, "pc") == 0)
        CharType = SETPOINT_CHAR_PC;
    else if (strcmp(charTypeToken, "npc") == 0)
        CharType = SETPOINT_CHAR_NPC;
    else if (strcmp(charTypeToken, "none") == 0)
        CharType = SETPOINT_CHAR_NONE;
    else if (strcmp(charTypeToken, "rpc") == 0)
        CharType = SETPOINT_CHAR_RPC;
    else
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: setpoint character type %s (of %s) is not pc, npc, none, or rpc\n",
              g_SetpointSource, 0x9e, charTypeToken, fullName);

    // The previous value is not freed.
    MallocStrcpy(const_cast<char**>(&Segment), segmentToken);

    char* zoneEnd = nullptr;
    Zone = strtol(zoneToken, &zoneEnd, 10);
    if (zoneEnd != nullptr && *zoneEnd != '\0')
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: setpoint zone number %s (of %s) is not a number\n",
              g_SetpointSource, 0xac, zoneToken, fullName);

    SetSegment(nameToken);

    if (strcmp(postureToken, "stand") == 0)
        Posture = SETPOINT_POSTURE_STAND;
    else if (strcmp(postureToken, "sitlow") == 0)
        Posture = SETPOINT_POSTURE_SIT_LOW;
    else if (strcmp(postureToken, "sithigh") == 0)
        Posture = SETPOINT_POSTURE_SIT_HIGH;
    else
    {
        if (ZoneScript == 0)
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: invalid posture %s in setpoint marker %s - if this is a special "
                  "relocation marker, mark it with Zs\n",
                  g_SetpointSource, 0xc8, postureToken, fullName);
        Posture = SETPOINT_POSTURE_SPECIAL;
    }

    MallocStrfree(&work);
}

// Unchecked appends into the shared buffer.
// Retail: 0x0627b660
char const* SetpointProperties::CombineToName() const
{
    if (Valid == 0)
        return nullptr;

    g_SetpointNameBuffer[0] = '\0';
    strcat(g_SetpointNameBuffer, ZoneScript != 0 ? "Zs/" : "Zg/");

    if (CharType == SETPOINT_CHAR_PC)
        strcat(g_SetpointNameBuffer, "pc/");
    else if (CharType == SETPOINT_CHAR_RPC)
        strcat(g_SetpointNameBuffer, "rpc/");
    else if (CharType == SETPOINT_CHAR_NPC)
        strcat(g_SetpointNameBuffer, "npc/");
    else
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_SetpointSource, 0xfe,
              "Invalid occupancy value for setpoint\n");

    // No null test: a null Segment faults, as in the original.
    strcat(g_SetpointNameBuffer, Segment);
    strcat(g_SetpointNameBuffer, "/");

    char zoneText[0x40];
    sprintf(zoneText, "%02d/", Zone);
    strcat(g_SetpointNameBuffer, zoneText);

    strcat(g_SetpointNameBuffer, NameBuffer);
    strcat(g_SetpointNameBuffer, "/");

    if (Posture == SETPOINT_POSTURE_STAND)
        strcat(g_SetpointNameBuffer, "stand");
    else if (Posture == SETPOINT_POSTURE_SIT_LOW)
        strcat(g_SetpointNameBuffer, "sitlow");
    else if (Posture == SETPOINT_POSTURE_SIT_HIGH)
        strcat(g_SetpointNameBuffer, "sithigh");
    else if (Posture == SETPOINT_POSTURE_SPECIAL)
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

// Name is copied as a pointer: the copy shares it with other, as in the original.
// Retail: 0x062612d0
SetpointInfo::SetpointInfo(SetpointInfo const& other)
    : Name(other.Name)
    , Frame(other.Frame)
    , Props(other.Props)
{
}

// Retail: 0x062736c0
SetpointInfo::~SetpointInfo()
{
    Destroy();
}

// Retail: 0x06273760
void SetpointInfo::Clear()
{
    Name = nullptr;
    Frame.SetIdentity();
    Props.Clear();
}

// Retail: 0x062737c0
void SetpointInfo::Destroy()
{
    MallocStrfree(const_cast<char**>(&Name));
    Props.Destroy();
    Clear();
}

// Retail: 0x06273830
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

// Retail: 0x06273890
void CharPlaceInfo::Clear()
{
    Name = nullptr;
    Frame.SetIdentity();
    CharType = SETPOINT_CHAR_NONE;
    Posture = SETPOINT_POSTURE_UNSET;
    ZoneScript = 0;
    StartScript = nullptr;
}

// The destructor has the same body.
// Retail: 0x062738f0
void CharPlaceInfo::Destroy()
{
    MallocStrfree(const_cast<char**>(&Name));
    MallocStrfree(const_cast<char**>(&StartScript));
    Clear();
}

// Retail: 0x06273960
bool CharPlaceInfo::IsNamed(char const* testName) const
{
    if (Name == nullptr)
        return false;
    return CallDacomStricmp(Name, testName) == 0;
}

// Retail: 0x06273990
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

// Retail: 0x062739f0
void ShipPlaceInfo::Clear()
{
    Nickname = nullptr;
    Frame.SetIdentity();
    IsPlayerShip = false;
    IsForSale = false;
    LandingScript = nullptr;
    LaunchingScript = nullptr;
}

// The destructor has the same body.
// Retail: 0x06273a50
void ShipPlaceInfo::Destroy()
{
    MallocStrfree(const_cast<char**>(&Nickname));
    MallocStrfree(const_cast<char**>(&LandingScript));
    MallocStrfree(const_cast<char**>(&LaunchingScript));
    Clear();
}

// Retail: 0x06273ad0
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

// Retail: 0x06273b00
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

// The destructor has the same body.
// Retail: 0x06273b30
void RoomButtonInfo::Destroy()
{
    MallocStrfree(const_cast<char**>(&Name));
    MallocStrfree(const_cast<char**>(&RoomSwitch));
    MallocStrfree(const_cast<char**>(&VirtualRoom));
    MallocStrfree(const_cast<char**>(&SetVirtualRoom));
    int transitionIndex = 0;
    for (transitionIndex = 0; transitionIndex < 4; ++transitionIndex)
        MallocStrfree(const_cast<char**>(&StateTransition[transitionIndex]));
    Clear();
}

// Retail: 0x06273410
RoomLightInfo::RoomLightInfo()
    : Type(0)
{
    // Direction is the ThornLightProperties direction (see the header).
    Frame.SetIdentity();
    Direction.x = 0.0f;
    Direction.y = 0.0f;
    Direction.z = -1.0f;
    // D3d stays uninitialized, as in the original; AddSetScriptLight overwrites it before use.
}

RoomLightInfo::~RoomLightInfo()
{
    Destroy();
}

// Retail: 0x06273490
void RoomLightInfo::Clear()
{
    // As the constructor, leaving D3d untouched.
    Frame.SetIdentity();
    Direction.x = 0.0f;
    Direction.y = 0.0f;
    Direction.z = -1.0f;
    Type = 0;
}

// Retail: 0x06261290
RoomLightInfo& RoomLightInfo::operator=(RoomLightInfo const& other)
{
    // A plain copy, no self-assignment check.
    Frame = other.Frame;
    Direction.x = other.Direction.x;
    Direction.y = other.Direction.y;
    Direction.z = other.Direction.z;
    D3d = other.D3d;
    Type = other.Type;
    return *this;
}

// Nothing to free.
// Retail: 0x062a8920
void RoomLightInfo::Destroy()
{
}

// Retail: 0x06273510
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
    Frame.SetIdentity();
}

RoomPropInfo::~RoomPropInfo()
{
    Destroy();
}

// Retail: 0x062612b0
RoomPropInfo& RoomPropInfo::operator=(RoomPropInfo const& other)
{
    // A plain copy, strings as raw pointers (shared); the old strings are not freed.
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

// Retail: 0x062735b0
void RoomPropInfo::Clear()
{
    // The strings are dropped, not freed (Destroy() frees them).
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

// The destructor has the same body.
// Retail: 0x06273590
void RoomPropInfo::Destroy()
{
    // No Clear(): the other fields keep their values.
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

// Retail: 0x06295bf0
bool ExhaustNozzleInfo::GetHardpointOffsetNS(Transform& out) const
{
    if (SubObjID == SUBOBJ_ID_NONE)
    {
        return false;
    }
    out = Offset;
    return true;
}
