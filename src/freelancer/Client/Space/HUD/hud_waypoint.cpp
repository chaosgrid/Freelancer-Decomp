// The waypoint element: spawns, targets, spins and replaces the waypoint solar the player flies
// to.
//
// The class and its vftables are declared in hud_waypoint.h.
//
// Retail: freelancer.exe, class HUD_Waypoint.

#include "Space/HUD/hud_waypoint.h"

#include "NeuroNet/Missions/best_path.h"
#include "Core/player_state.h" // GetPlayerStarSystemIDRetail (FUN_004c4830)
#include "Space/client_gameobj.h"         // CClientGameobj, CClientSolarGameobj (FUN_005475b0)
#include "Space/client_objdb.h"           // ClientObjDB_RegisterGameobj (FUN_00540c30)
#include "Core/game_options.h"           // GetGameOption (FUN_005792b0)
#include "Interface/event_handler.h"   // SpaceCommand, SpaceSendCommand (FUN_0054bcb0)
#include "Common/mouse.h"          // GetClientMouseCursorDrawFlag (FUN_0041dd90)
#include "NeuroNet/nn_messaging.h"           // NNVoiceEnqueue (FUN_00489e80)
#include "Space/player_behavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/player_spawn.h"           // the player waypoint list, GetPlayerConnectionID
#include "Space/Environment/star_sphere.h"            // Win3DIdentityRotation3X3 (FUN_004215b0)

#include "common_archetype.h"
#include "common_cobject.h"
#include "common_iface.h"
#include "common_id.h"              // CreateID
#include "common_misc.h"            // SUBOBJ_ID_NONE
#include "common_reputation.h"      // Reputation::Vibe
#include "common_text.h"            // FmtStr
#include "common_universe.h"        // Archetype::GetSolarID

#include "dacom.h"                  // FDUMP

#include <math.h>
#include <stdio.h>
#include <string.h>

static_assert(sizeof(CHUD_Waypoint) == 0x390, "retail CHUD_Waypoint is 0x390 bytes");

namespace
{
    // DAT_00674bc8.
    CHUD_Waypoint* g_HUDWaypoint = nullptr;

    // LAB_004f3aa0 (static initializer): DAT_00674bb4 = CreateID("objective_reached").
    unsigned const VOICE_OBJECTIVE_REACHED = CreateID("objective_reached");

    // DAT_005d97b8 15.0f, DAT_005ca230 100.0f, DAT_005c99c8 0.01f, DAT_005d97b4 150.0f,
    // DAT_005c8a60 16.0f, DAT_005d7e80 300.0f, DAT_005d97b0 250.0f, DAT_005c77f4 pi / 180
    // (float), DAT_005ca228 2.0 (double).
    float const SCALE_ZERO_DISTANCE = 15.0f;
    float const SCALE_FULL_DISTANCE = 100.0f;
    float const SCALE_PER_METER = 0.01f;
    float const REACHED_DISTANCE = 150.0f;
    float const BEST_PATH_MATCH_SQ = 16.0f;
    float const USER_PICK_DISTANCE = 300.0f;
    float const SPIN_DEG_PER_SECOND = 250.0f;
    float const DEG_TO_RAD = 0.0174532924f;
    double const SAME_SPOT_AXIS = 2.0;

    // FUN_00489e80(Id, 0) -- the NN voice queue (nn_messaging.cpp).
    void QueueWaypointVoice(unsigned voiceID)
    {
        NNVoiceEnqueue(voiceID, 0);
    }

    IObjRW* WatchedObjRw(BaseWatcher const& watcher)
    {
        return WatchedObject(watcher);
    }

    // The client gameobj behind a watched IObjRW (retail calls its extension slots straight
    // through the IObjRW vftable).
    CClientGameobj* AsGameobj(IObjRW* obj)
    {
        return static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(obj));
    }

    // The release sequence retail inlines three times: with a watched waypoint, its slot 87
    // (MarkForRemoval) with 1, then the watcher dropped.
    void ReleaseWaypointObject(BaseWatcher& watcher)
    {
        IObjRW* const obj = WatchedObjRw(watcher);
        if (obj == nullptr)
            return;
        AsGameobj(obj)->MarkForRemoval(true);
        watcher.Set(nullptr);
    }

    // Command 0x1c (target) on object ObjectId, through FUN_0054bcb0.
    void SendTargetCommand(unsigned objectID)
    {
        SpaceCommand command = {};
        command.id = USER_SET_TARGET;
        command.objectID = objectID;
        command.subObjectID = SUBOBJ_ID_NONE;
        command.byte26 = 1;
        SpaceSendCommand(&command);
    }

    // Retail's summation order: sqrt(dz*dz + dy*dy + dx*dx).
    double Distance(Vector const& a, Vector const& b)
    {
        double const dx = static_cast<double>(a.x) - static_cast<double>(b.x);
        double const dy = static_cast<double>(a.y) - static_cast<double>(b.y);
        double const dz = static_cast<double>(a.z) - static_cast<double>(b.z);
        return sqrt(dz * dz + dy * dy + dx * dx);
    }

    // SetWaypoint's summation order: sqrt(dx*dx + dy*dy + dz*dz).
    double DistanceXFirst(Vector const& a, Vector const& b)
    {
        double const dx = static_cast<double>(a.x) - static_cast<double>(b.x);
        double const dy = static_cast<double>(a.y) - static_cast<double>(b.y);
        double const dz = static_cast<double>(a.z) - static_cast<double>(b.z);
        return sqrt(dx * dx + dy * dy + dz * dz);
    }
}

CHUD_Waypoint* GetHUDWaypoint()
{
    return g_HUDWaypoint;
}

CHUD_Waypoint::CHUD_Waypoint(INIReader& /*Reader*/)
    : m_SpawnCounter(0)
    , m_SpinAngle(0.0f)
    , m_User(0)
    , m_Index(0)
    , m_Scale(1.0f)
    , m_Reached(0)
    , m_ID(-1)
    , m_Field388(0)
    , m_Active(0)
{
    // FUN_004f3af0: Create's body is inlined here (Win3D::Create called directly);
    // m_SpawnCounter is written twice, as in retail. Index (+0x378) is not written in retail
    // (operator new memory); the port starts it at 0.
    g_HUDWaypoint = this;
    CHUDItem::m_Name = "Waypoint";
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);
    CWin3D::Create(nullptr, nullptr);
    m_SpawnCounter = 0;
    m_SpinAngle = 0.0f;
    CWin3D::SetName("HUD_Waypoint");
    m_SpawnCounter = -1;
    m_ID = -1;
    m_ClassName = "HUD_Waypoint";
}

CHUD_Waypoint::~CHUD_Waypoint()
{
    // FUN_004f3cd0: then the member and base destructors.
    g_HUDWaypoint = nullptr;
}

bool CHUD_Waypoint::Create(CWin3D* newParent, void* data)
{
    // LAB_004f3d70 (this = the WinControl face).
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);
    return CWin3D::Create(newParent, data);
}

void CHUD_Waypoint::Update()
{
    // LAB_004f4c50 (this = the WinControl face).
    if (GetClientMouseCursorDrawFlag() != 0
        && GetGameOption(GAME_OPT_INTERFACE_GROUP) != 0
        && GetGameOption(GAME_OPT_HUD) != 0
        && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
        CWin3D::Update();
        return;
    }
    SetHiddenWithChildren(true);
}

void CHUD_Waypoint::UpdateInactive()
{
    // FUN_004d6140 (this = the WinControl face; the body HUD_CruiseProgress shares).
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

void CHUD_Waypoint::Render(CSpaceCamera* /*Camera*/, float deltaSeconds)
{
    // LAB_004f3de0.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    m_Scale = 1.0f;

    if (WatchedObjRw(m_Waypoint) != nullptr && m_Active != 0)
    {
        // The player must still target the waypoint Solar.
        IObjRW* target = nullptr;
        player->GetTarget(target);
        if (target == nullptr)
        {
            m_Active = 0;
        }
        else if (target->GetID() != WatchedObjRw(m_Waypoint)->GetID())
        {
            m_Active = 0;
        }
        else
        {
            bool found = false;
            if (m_User != 0)
            {
                // The entry with our id is still in the player's list.
                int const count = GetPlayerWaypointCountRetail();
                for (int i = 0; i < count; ++i)
                {
                    if (GetPlayerWaypointRetail(i)->autoID == m_ID)   // no null test
                    {
                        found = true;
                        break;
                    }
                }
            }
            else
            {
                // A best-path record in the player's system lies within 4 m (squared 16) of the
                // waypoint Solar.
                int const count = BestPathGetWaypointCount();
                Vector const waypointPos = WatchedObjRw(m_Waypoint)->GetPosition();
                for (int i = 0; i < count; ++i)
                {
                    BestPathWaypoint* const record = BestPathGetWaypoint(i);
                    Vector recordPos;
                    unsigned recordSystem = 0;
                    if (!record->ResolvePosition(&recordPos, &recordSystem))
                        continue;
                    if (GetPlayerStarSystemIDRetail() != recordSystem)
                        continue;
                    // Float differences (FUN_00422b80), then dy^2 + dz^2 + dx^2 strictly below
                    // 16.
                    float const dx = recordPos.x - waypointPos.x;
                    float const dy = recordPos.y - waypointPos.y;
                    float const dz = recordPos.z - waypointPos.z;
                    double const sq = static_cast<double>(dy) * dy + static_cast<double>(dz) * dz +
                                      static_cast<double>(dx) * dx;
                    if (sq < BEST_PATH_MATCH_SQ)
                    {
                        found = true;
                        break;
                    }
                }
            }

            if (!found)
            {
                // Drop the waypoint; a best-path one moves on to the route's first point.
                ReleaseWaypointObject(m_Waypoint);
                if (m_User != 0)
                    return;
                HUDWaypointSelectBestPath(0);
                return;
            }

            // The distance from the waypoint to the player sets the scale -- 0 inside 15 m,
            // dist * 0.01 below 100 m (NaN keeps 1).
            double const dist = Distance(player->GetPosition(), target->GetPosition());
            if (dist < SCALE_ZERO_DISTANCE)
            {
                m_Scale = 0.0f;
            }
            else if (dist < SCALE_FULL_DISTANCE)
            {
                m_Scale = static_cast<float>(static_cast<double>(SCALE_PER_METER) * dist);
            }

            // First time within 150 m -- reached.
            if (m_Reached == 0 && dist < REACHED_DISTANCE)
            {
                m_Reached = 1;
                QueueWaypointVoice(VOICE_OBJECTIVE_REACHED);
                if (m_User != 0)
                {
                    // Index + 1 removals of entry Index, i.e. this entry and every one before it.
                    if (m_Index >= 0)
                    {
                        for (int left = m_Index + 1; left != 0; --left)
                            RemovePlayerWaypointRetail(m_Index);
                    }
                    ReleaseWaypointObject(m_Waypoint);
                    // The entry now at Index becomes the waypoint.
                    PlayerWaypointRecord* const next = GetPlayerWaypointRetail(m_Index);
                    if (next != nullptr)
                        SetWaypoint(&next->pos, true, m_Index, next->autoID);
                }
            }
        }
    }
    else
    {
        // No live waypoint -- the first player waypoint within 300 m counts as reached, and it
        // and every entry before it are removed.
        int const count = GetPlayerWaypointCountRetail();
        for (int i = 0; i < count; ++i)
        {
            PlayerWaypointRecord* const record = GetPlayerWaypointRetail(i);
            if (record == nullptr)
                continue;
            if (!(Distance(player->GetPosition(), record->pos) < USER_PICK_DISTANCE))
                continue;

            QueueWaypointVoice(VOICE_OBJECTIVE_REACHED);
            for (int remove = i; remove >= 0; --remove)
                RemovePlayerWaypointRetail(remove);
            break;
        }
    }

    // Spin the waypoint Solar about its Y axis.
    if (WatchedObjRw(m_Waypoint) == nullptr)
        return;
    // The sum stays unrounded for the radians; the cosine takes the unrounded angle, the sine
    // the angle rounded to float.
    double const sum = static_cast<double>(deltaSeconds) * SPIN_DEG_PER_SECOND +
                       static_cast<double>(m_SpinAngle);
    m_SpinAngle = static_cast<float>(sum);
    double const radians = sum * static_cast<double>(DEG_TO_RAD);
    float const radiansF = static_cast<float>(radians);
    float const cosValue = static_cast<float>(cos(radians));
    float const sinValue = static_cast<float>(sin(static_cast<double>(radiansF)));
    Matrix rotation(cosValue, 0.0f, sinValue, 0.0f, 1.0f, 0.0f, -sinValue, 0.0f, cosValue);
    HUDMatrixRotateRows12(&rotation, 0.0f);
    HUDMatrixRotateRows01(&rotation, 0.0f);

    // Into the CObject's orientation when it is a CSimple.
    IObjRW* const obj = WatchedObjRw(m_Waypoint);
    if (obj == nullptr)
        return;
    CObject* const object = static_cast<CBase*>(static_cast<IObjInspectImpl*>(obj))->m_Object;
    if (object == nullptr)
        return;
    if (!IsObjectClass(object, CObject::CLASS_SIMPLE))
        return;
    object->m_Orientation = rotation;
}

void CHUD_Waypoint::SetWaypoint(Vector const* pos, bool newUser, int newIndex, int newID)
{
    // FUN_004f42e0.
    //
    // The same entry, and its Solar strictly within 2 m on every axis -- just target it again.
    // dx stays unrounded, dy / dz are rounded to float.
    IObjRW* const current = WatchedObjRw(m_Waypoint);
    if (current != nullptr && (unsigned char)newUser == m_User && newIndex == m_Index &&
        newID == m_ID)
    {
        Vector const waypointPos = current->GetPosition();
        double const dx = static_cast<double>(waypointPos.x) - static_cast<double>(pos->x);
        float const dy = waypointPos.y - pos->y;
        float const dz = waypointPos.z - pos->z;
        if (fabs(dx) < SAME_SPOT_AXIS && fabs(static_cast<double>(dy)) < SAME_SPOT_AXIS &&
            fabs(static_cast<double>(dz)) < SAME_SPOT_AXIS)
        {
            m_Active = 1;
            SendTargetCommand(WatchedObjRw(m_Waypoint)->GetID());
            return;
        }
    }

    // Drop the old Solar, remember the entry.
    ReleaseWaypointObject(m_Waypoint);
    m_User = (unsigned char)newUser;
    m_Index = newIndex;
    m_ID = newID;

    // The "waypoint" solar archetype, loaded, and its companion's Load(0). Retail tests
    // neither for null.
    IDString archName;
    archName.m_ID = CreateID("waypoint");
    Archetype::CSolarArchetype* const arch = Archetype::GetSolar(Archetype::GetSolarID(archName));
    arch->Load();
    arch->m_Companion->Load(0);

    // CSolar::CreateParms on the stack: the CEqObj part through FUN_004f4930, then the CSolar
    // part cleared.
    CSolar::CreateParms parms;
    EqObjCreateParmsDefaults(parms);
    parms.nicknameSrc.Clear();
    parms.visitValue = 0;
    parms.parentNicknameID = 0;                                     // ID_String::clear
    parms.destructible = 0;
    parms.dynamic = 0;
    parms.destSystem = 0;
    parms.destGateID = 0;                                           // ID_String::clear
    parms.prevRing = 0;
    parms.nextRing = 0;
    parms.tradelaneSpaceNameID = 0;
    parms.atmosphereRange = 0.0f;
    parms.dockWithBaseID = 0;

    // Nickname "waypoint_target<old counter>", the counter incremented; the id goes into Id,
    // the nickname and the reputation group, which gets an entry and affiliation -1.
    char nickname[0x80];
    int const suffix = m_SpawnCounter;
    // PTR_DAT_00613ed0 -> CreateParms+0x04.
    parms.objDB = GetClientObjDB();
    m_SpawnCounter = suffix + 1;
    sprintf(nickname, "waypoint_target%d", suffix);
    unsigned const newObjectID = CreateID(nickname);
    parms.nicknameSrc.m_ID = newObjectID;
    parms.id = newObjectID;
    parms.vibeID = newObjectID;
    int const& repGroup = reinterpret_cast<int const&>(parms.vibeID);
    Reputation::Vibe::Alloc(repGroup);
    Reputation::Vibe::SetAffiliation(repGroup, NO_AFFILIATION, false);

    // The name is mad-lib ids 0x442 with no values, the second name empty; no infocard.
    FmtStr name;
    FmtStr name2;
    name.BeginMadLib(0x442);
    name.EndMadLib();
    Reputation::Vibe::SetName(repGroup, name, name2, nullptr);
    Reputation::Vibe::SetInfocard(repGroup, 0);

    parms.pos = *pos;

    // A client Solar (FUN_005475b0), created, CSolar::init on its CObject when that is a solar
    // (retail calls init on whatever that yields, null included), then registered.
    CClientSolarGameobj* const solar = new CClientSolarGameobj();
    solar->Create(arch);
    CObject* const solarObject = static_cast<CBase*>(solar)->m_Object;
    CSolar* solarCObject = nullptr;
    if (solarObject != nullptr && IsObjectClass(solarObject, CObject::CLASS_SOLAR))
        solarCObject = static_cast<CSolar*>(solarObject);
    solarCObject->Init(parms);
    solar->PostCreateInit();
    ClientObjDB_RegisterGameobj(solar, false);

    arch->Release();
    solarCObject->EnableCollisionsR(false);

    SendTargetCommand(solar->GetID());

    // Watch it; live, not reached yet.
    m_Waypoint.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(solar)));
    m_Active = 1;
    m_Reached = 0;

    // Already within 100 m (at most 100) counts as reached.
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        Vector const& waypointPos = WatchedObjRw(m_Waypoint)->GetPosition();
        if (DistanceXFirst(player->GetPosition(), waypointPos) <= SCALE_FULL_DISTANCE)
            m_Reached = 1;
    }
}

bool CHUD_Waypoint::GetWaypointEntry(unsigned char* outUser, int* outIndex)
{
    // FUN_004f42a0.
    if (WatchedObjRw(m_Waypoint) == nullptr || m_Active == 0)
        return false;
    *outUser = m_User;
    *outIndex = m_Index;
    return true;
}

bool CHUD_Waypoint::IsWaypointAt(Vector const* pos)
{
    // FUN_004f4b90: SetWaypoint's same-spot test.
    if (WatchedObjRw(m_Waypoint) == nullptr || m_Active == 0)
        return false;
    Vector const waypointPos = WatchedObjRw(m_Waypoint)->GetPosition();
    double const dx = (double)waypointPos.x - (double)pos->x;
    float const dy = waypointPos.y - pos->y;
    float const dz = waypointPos.z - pos->z;
    if (!(fabs(dx) < SAME_SPOT_AXIS))
        return false;
    if (!(fabs((double)dy) < SAME_SPOT_AXIS))
        return false;
    if (!(fabs((double)dz) < SAME_SPOT_AXIS))
        return false;
    return true;
}

float CHUD_Waypoint::GetScale() const
{
    // FUN_004f4ca0.
    return m_Scale;
}

IObjRW* CHUD_Waypoint::GetWaypointObject() const
{
    // FUN_004f4cb0.
    return WatchedObjRw(m_Waypoint);
}

bool CHUD_Waypoint::IsActive() const
{
    // FUN_004f4d20.
    return m_Active != 0;
}

void HUDWaypointOnPlayerWaypointsCleared()
{
    // FUN_004f4cd0.
    if (g_HUDWaypoint == nullptr)
        return;
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    if (WatchedObjRw(g_HUDWaypoint->m_Waypoint) == nullptr)
        return;
    if (g_HUDWaypoint->m_Active == 0)
        return;
    static_cast<IObjAffect*>(player)->SetTarget(nullptr, SUBOBJ_ID_NONE,
                                                 (int)GetPlayerConnectionID());
}

int HUDWaypointGetObjectCount()
{
    // FUN_004c83c0 (no null test of DAT_00674bc8).
    return g_HUDWaypoint->GetWaypointObject() != nullptr ? 1 : 0;
}

IObjRW* HUDWaypointGetObject(int objectIndex)
{
    // FUN_004c83e0.
    if (objectIndex != 0)
        return nullptr;
    return g_HUDWaypoint->GetWaypointObject();
}

void EqObjCreateParmsDefaults(CEqObj::CreateParms& parms)
{
    // FUN_004f4930, in retail's store order.
    parms.hitPts = -1.0f;                                           // +0xc
    parms.id = 0;                                                   // +0x0
    parms.objDB = nullptr;                                          // +0x4
    parms.ownerPlayer = 0;                                          // +0x8
    parms.pos.x = 0.0f;                                             // +0x10..+0x18
    parms.pos.y = 0.0f;
    parms.pos.z = 0.0f;
    parms.velocity.x = 0.0f;                                        // +0x40..+0x54
    parms.velocity.y = 0.0f;
    parms.velocity.z = 0.0f;
    parms.angularVelocity = {0.0f, 0.0f, 0.0f};
    parms.Pad58 = 0;                                                // +0x58
    Win3DIdentityRotation3X3(&parms.orient); // FUN_004215b0 on +0x1c
    parms.dockingBaseID = 0;                                        // +0x5c
    parms.vibeID = 0xffffffff;                                     // +0x60
    parms.spaceCostume.m_PartIDs[0] = 0;                              // +0x64..+0x70
    parms.spaceCostume.m_PartIDs[1] = 0;
    parms.spaceCostume.m_PartIDs[2] = 0;
    parms.spaceCostume.m_PartIDs[3] = 0;
    parms.spaceCostume.m_AccessoryCount = 0;                          // +0x94
    parms.voiceID = 0;                                              // +0x98
    // Equipment (+0x9c) and archGroupDescs (+0xac) are already empty from their std
    // constructors. +0x74..+0x90 (m_AccessoryIDs) are not written.
}

void HUDWaypointSelectBestPath(int pointIndex)
{
    // FUN_004cef30 (cdecl).
    if (pointIndex >= BestPathGetWaypointCount())                  // signed
        return;
    BestPathWaypoint* const record = BestPathGetWaypoint(pointIndex);

    // A record that names an object -- target it.
    IObjRW* const obj = record->ResolveObject();
    if (obj != nullptr)
    {
        SendTargetCommand(obj->GetID());
        return;
    }

    // Otherwise its position becomes the waypoint (the system is not read; DAT_00674bc8 is not
    // tested).
    Vector pos;
    unsigned system = 0;
    if (record->ResolvePosition(&pos, &system))
        g_HUDWaypoint->SetWaypoint(&pos, false, pointIndex, pointIndex);
}

void HUDWaypointSelectPlayerWaypoint(int index)
{
    // FUN_004ceeb0 (cdecl).
    if (index >= GetPlayerWaypointCountRetail())                   // signed
        return;
    PlayerWaypointRecord* const record = GetPlayerWaypointRetail(index);

    // A waypoint on an object -- target it.
    if (record->objectID != 0)
    {
        SendTargetCommand(record->objectID);
        return;
    }

    // Otherwise its position becomes the waypoint (DAT_00674bc8 is not tested).
    g_HUDWaypoint->SetWaypoint(&record->pos, true, index, record->autoID);
}

namespace
{
    // DAT_00674b88; see the header for the factory's retail functions.
    CHudfactory<CHUD_Waypoint> g_HUDWaypointFactory("Waypoint");
}
