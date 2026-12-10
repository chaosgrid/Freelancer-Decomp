// CRoomObject, the room runtime (CRoomRuntime, "RoomControl") and the ship pads it owns: what
// a base room consists of and how it is drawn.
//
// Retail: freelancer.exe, Client\gf\RoomControl.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Interface/EventHandler.h"
#include "AnimScriptSet.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Math/Math3D.h"
#include <list>
#include <stdint.h>
#include <vector>
#include "Common/ColorRGB.h"

struct ICamera;
class RoomData;
class BaseData;
struct IRenderPipeline;

struct CRoomRuntime;
struct GFLightWrapper;
struct FlashLight;
class CRoomButton;
class CObjectShip;
class CDealerShipObject;

namespace Archetype
{
    struct CliMaterialEntry;
}

// The engine-instance handle a CRoomObject answers with when it has none.
static const InstanceIndex ROOM_OBJECT_NO_INSTANCE = INVALID_INSTANCE_INDEX;

// CRoomObject::RenderMode: how the object is drawn.
enum RoomRenderMode
{
    ROOM_RENDER_MESH = 0,        // the renderer ("envmapbasic" override when EnvMap is set)
    ROOM_RENDER_STARSPHERE = 1,  // IFLAppearance::DrawStarsphere
    ROOM_RENDER_BACKDROP = 2     // IFLAppearance::DrawBackdrop
};

// The base of every object a room draws. The constructor appends it to the room-object list
// and the destructor releases its material entries and takes it out again. CRoomRuntime::Draw
// walks that list three times, once per draw pass, for the objects whose Owner is the room
// being drawn, layer by layer; the gameflow tick calls Update on every object whose NoUpdate
// is clear. Derived: CRoomRuntime, CObjectProp, CCharacterObject, CObjectShip,
// CDealerShipObject.
struct CRoomObject
{
    explicit CRoomObject(CRoomRuntime* inOwner);
    virtual ~CRoomObject();
    // Answers false. Nothing calls it; its purpose is not known.
    virtual bool Slot1();
    virtual bool IsVisible();
    virtual void SetFloorHeight(float value);
    virtual float GetFloorHeight();
    virtual void Update(double deltaSeconds) = 0;
    virtual InstanceIndex GetEngineInstance();
    // The three draw passes of CRoomRuntime::Draw; empty here.
    virtual void DrawOpaque(ICamera* camera);
    virtual void DrawTranslucent(ICamera* camera);
    virtual void DrawEffects(ICamera* camera);
    // The hotspot events CHotspot::SendEvent sends to a hotspot's owner (Hotspot.h) with the
    // hotspot's cookie and the cursor point. Empty here; only CCharacterObject overrides them.
    virtual void OnHotspotEnter(unsigned long cookie, int const* point);
    virtual void OnHotspotLeave(unsigned long cookie, int const* point);
    virtual void OnHotspotClick(unsigned long cookie, int const* point);

    // The ambient colour of AmbientSource (three ints, 0..255 each), or null.
    int const* GetAmbientOverride() const;


    unsigned char NoUpdate;      // the gameflow tick skips Update while it is set
    CRoomRuntime* Owner;          // the room whose Draw draws this object
    // The CThornScene whose ambient colour GetAmbientOverride hands back (three ints). Kept as
    // void*; GetAmbientOverride reads the colour at its byte offset in the scene.
    void* AmbientSource;
    unsigned char Visible;       // 1 -- IsVisible; clear means black ambient
    unsigned char Lit;           // 1 -- LightObject picks lights only when set
    unsigned char Fog;           // 1 -- D3DRS_FOGENABLE when room fog is active
    unsigned char EnvMap;        // 0 -- ROOM_RENDER_MESH with "envmapbasic"
    unsigned char RunningLights; // 0 -- flashlights updated and drawn (RoomPropInfo)
    unsigned char LightGroup;     // 0 -- the light group filter
    unsigned char Layer;          // 0 -- the CRoomRuntime::Draw sort key
    int RenderMode;               // 0 -- a RoomRenderMode

    float FloorHeight;            // 0 -- Set/GetFloorHeight; the shadow plane (DrawShadow)
    // The MaterialLib entries of the object's mesh, filled when the object loads its mesh;
    // the destructor releases every entry.
    std::vector<Archetype::CliMaterialEntry*> MaterialEntries;
};

// The list every CRoomObject is appended to.
std::list<CRoomObject*>& GetRoomObjectList();

// The deleting destructor; the CRoomObject part unlinks the runtime from the room-object list.
void DestroyRoomRuntime(CRoomRuntime* runtime);

// The room camera; null until CRoomRuntime::Create applied a camera.
ICamera* GetRoomRuntimeCamera(CRoomRuntime* runtime);

// The same camera as the concrete room camera (RoomCamera.h), for a Thorn camera that takes a
// pool slot.
class CRoomCamera;
CRoomCamera* GetRoomRuntimeRoomCamera(CRoomRuntime* runtime);

// One element of the room's character placements (CRoomRuntime::m_Placements, built from the
// RoomData character placements): the placement and the character standing on it (null while
// free).
class CharacterProperties;
struct CharPlaceInfo;
struct CCharacterObject;
struct RoomCharPlacement
{
    CharPlaceInfo* Info;
    CCharacterObject* Character;
};

class CObjectProp;

// The room camera move (the m_Camera* members of CRoomRuntime):
//   SnapCamera -- snap the room camera to the named RoomData camera (any move stopped
//                 first); false when no camera has that name.
//   TrackCamera -- with no move running and a camera of that name, a 2-second cosine-eased
//                  move to it (m_CameraMoving and g_NNKeepPanelOpen set), dropped at once
//                  when the camera is already there; answers m_CameraMoving. Done(a, b, 0)
//                  when the move ends.
//   UpdateCameraMove -- the per-frame step, from the room update.
//   TrackScriptCamera -- a step (the low byte of stepForward: forward / backward) along the
//                  room's "Camera_Track_%d" cameras, m_TrackCameraIndex the current number;
//                  with repeatIfThere a camera already standing there repeats the step
//                  (IsCameraAt). Answers TrackCamera's result.
typedef void(__cdecl* RoomCameraDoneCallback)(void* a, void* b, unsigned char arg);

// The player's ship lands in the next room that starts its scenes (read by
// RoomShipPadTable::PlayLanding only). Callers: EnterGameflowBase with !m_FromIntro;
// CRoomRuntime::StartScenes clears it.
void RoomControlSetLandingPending(unsigned char value);

// Free every node of the room-object list and zero its size; the objects themselves are left
// alone. Caller: ShutdownGameflow.
void ClearRoomObjectList();

// ---------------------------------------------------------------------------
// RoomControl subobjects
// ---------------------------------------------------------------------------

// CRoomRuntime::m_Scripts is the named-script table AnimScriptSet (AnimScriptSet.h).

// CRoomRuntime::m_Placements is the character placement vector (RoomCharPlacement), filled by
// BuildCharacterPlacements at the room load.

// One ship pad of the room: a RoomData ship placement (both [PlayerShipPlacement] and
// [ForSaleShipPlacement]) and the ship standing on it.
struct RoomShipPad
{
    // Each ship deleted and cleared.
    void Clear();
    // The player's ship (a CObjectShip) on this pad: the pad's frame, shadow on, the pad's y,
    // its launching script, the player's ship archetype and equipment list.
    void CreatePlayerShip();
    // A CDealerShipObject of the ship package goodID on this pad: its hull's ship archetype
    // and the package's addon list.
    void CreateForSaleShip(unsigned goodID);

    CRoomRuntime* Room;
    ShipPlaceInfo* Place;
    CObjectShip* Ship;
    CDealerShipObject* ForSale;
};

// The room's ship-pad table: the pads, the placement count and the player pad. Built by Build
// at the room load.
struct RoomShipPadTable
{
    RoomShipPadTable();
    // Every pad cleared, the vector freed. The runtime's destructor runs it as the member
    // destructor.
    ~RoomShipPadTable();

    // Count = 0, PlayerPad = -1.
    void Init();
    // One pad per RoomData ship placement; the first free
    // player pad gets the player's ship (with a ship archetype and "player_ship" enabled); each
    // ship package the market sells (category 3) goes on the next free for-sale pad.
    void Build(CRoomRuntime* runtime, ClientMarket* market);
    // The player pad has a landing script.
    bool HasLandingScript() const;
    // With the landing flag (RoomControlSetLandingPending), a player pad, a landing script and
    // a ship there: the ship plays the landing script; true then.
    bool PlayLanding();

    std::vector<RoomShipPad> Pads;
    int Count;                      // the placement count
    int PlayerPad;                  // the pad of the player's ship, -1 = none

private:
    RoomShipPadTable(RoomShipPadTable const&) = delete;
    RoomShipPadTable& operator=(RoomShipPadTable const&) = delete;
};

// CRoomRuntime::m_SceneFlags.
enum RoomSceneFlag
{
    // The room characters' start script was looked for (PlayScenes, Update); it is not looked
    // for again.
    ROOM_START_SCRIPT_CHECKED = 0,
    // StartScenes started a landing, goods-cart or character start-script sequence; the start
    // script then waits for the request below.
    ROOM_ENTRY_SCRIPT_STARTED = 1,
    // The start script requested (RequestCharacterScripts, from the script sequence stop).
    ROOM_START_SCRIPT_REQUESTED = 2,
    // A room character's start script ran (read by EnterGameflowBase).
    ROOM_START_SCRIPT_RAN = 3,
};

// The runtime of one base room (retail: RoomControl). It registers itself as a CRoomObject
// with a null owner, so no room's draw ever visits it; as a CEventHandler it listens for
// USER_CANCEL.
struct CRoomRuntime : public CRoomObject, public CEventHandler
{
    CRoomRuntime();
    ~CRoomRuntime() override;

    // The per-frame step: camera move, requested start script, flashlights, buttons.
    void Update(double deltaSeconds) override;

    // USER_CANCEL finishes a running camera move at once.
    bool OnEvent(unsigned msgID) override;

    // Allocates and constructs the runtime, then loads the room.
    static CRoomRuntime* Create(RoomData* room);

    // The base the room was loaded for (CObjectProp's "$..." template indirections read it
    // through the prop's owner).
    unsigned GetBaseID() const { return m_BaseID; }
    // The room's id. CCharacterObject reads it through its owner and
    // StartCharacterBehaviorScript through its room argument for the room state's buckets.
    unsigned GetRoomID() const { return m_RoomID; }
    // The room's RoomData. The Gf script spawn reads it directly for the FindCamera /
    // FindSetpoint lookups.
    RoomData* GetRoom() const { return m_Room; }
    CRoomCamera* GetCamera() const { return m_Camera; }
    // The skip latch may end the camera move. CNavBar::ActivateButton sets it to 1 or 0 right
    // before a camera track starts.
    void SetCameraMoveSkippable(unsigned char value) { m_CameraMoveSkippable = value; }
    // Set when a room character's start script ran. EnterGameflowBase reads it and skips the
    // arrival text while it is set.
    unsigned char HasStartScriptRan() const { return m_SceneFlags[ROOM_START_SCRIPT_RAN]; }

private:
    unsigned m_BaseID;                   // the room load's base argument
    unsigned m_RoomID;                    // the room load's room argument
    BaseData* m_LocationBase;             // the BaseData of m_BaseID
    RoomData* m_Room;
    // -1 from the room load, then LoadProps takes them from the prop marked as the room's main
    // prop: its engine instance and its main script.
    InstanceIndex m_MainInstance;         // RoomData::Fixup argument
    unsigned long m_MainScript;           // loaded into m_Scripts when not -1
    AnimScriptSet m_Scripts;
    // The playback of each room animation (StartAnimations), -1 when it has none.
    unsigned long m_AnimationPlaybacks[0x20]; // all -1 at first
    // One light wrapper per RoomData light (Create).
    GFLightWrapper* m_RoomLights[0x80];
    int m_RoomLightCount;
    // The per-frame light list CollectLights builds (at most 0x80).
    GFLightWrapper* m_FrameLights[0x80];
    int m_FrameLightCount;
    ColorRGB m_FrameAmbient;              // the RoomData ambient colour, or 0 in single-light mode
    int m_SingleLightIndex;               // index into m_RoomLights for single-light mode
    unsigned char m_SingleLight;
    CRoomCamera* m_Camera;
    std::vector<RoomCharPlacement> m_Placements;
    // Indexed by RoomSceneFlag.
    unsigned char m_SceneFlags[4];
    CCharacterObject* m_Characters[0x40];    // the room's characters (UpdateCharacter)
    // The room's props: LoadProps appends one CObjectProp per enabled RoomData prop record,
    // AddProp appends one more, FindProp finds one by name.
    CObjectProp* m_Props[0x80];
    int m_PropCount;
    // The room's FlashLight objects (LoadFlashlights fills them from the RoomData
    // FlashLightSet records); Draw hands them to DrawFlashlightFlares.
    FlashLight* m_Flashlights[0x200];
    int m_FlashlightCount;
    RoomShipPadTable m_ShipPads;
    // The room's "scene =" scripts StartScenes collects by type (ambient, traffic, once),
    // malloc'd paths, each with a flag byte (1 for the room's own records) and a count.
    char* m_SceneAmbient[0x10];
    unsigned char m_SceneAmbientFlag[0x10];
    int m_SceneAmbientCount;
    char* m_SceneTraffic[0x10];
    unsigned char m_SceneTrafficFlag[0x10];
    int m_SceneTrafficCount;
    char* m_SceneOnce[0x10];
    unsigned char m_SceneOnceFlag[0x10];
    int m_SceneOnceCount;
    // The room buttons BuildButtons builds from the RoomData hotspots (one per hotspot whose
    // behavior is HOTSPOT_EXIT_DOOR .. HOTSPOT_FRONT_DESK) and their count
    // (RoomControlHotspot.h).
    CRoomButton* m_Controllers[0x80];
    int m_ControllerCount;
    // The room camera move (TrackCamera starts it, UpdateCameraMove runs it, SnapCamera /
    // ClearCameraMoving stop it). To* is where the camera goes (from a RoomData camera), From*
    // where it was when the move started.
    unsigned char m_CameraMoving;
    float m_CameraMoveDuration;
    // CNavBar stores it before a move (1, or 0 for the scripted track); UpdateCameraMove ends a
    // move at once when it and the skip latch are set.
    unsigned char m_CameraMoveSkippable;
    float m_CameraMoveElapsed;
    Quaternion m_CameraToQuat;
    Vector m_CameraToPos;
    float m_CameraToHalfFovX;
    float m_CameraToZNear;
    float m_CameraToZFar;
    Quaternion m_CameraFromQuat;
    Vector m_CameraFromPos;
    float m_CameraFromHalfFovX;
    float m_CameraFromZNear;
    float m_CameraFromZFar;
    RoomCameraDoneCallback m_CameraDone;
    void* m_CameraDoneContext;
    void* m_CameraDoneB;
    // The "Camera_Track_%d" step of TrackScriptCamera.
    int m_TrackCameraIndex;
    // ClearButtons and BuildButtons zero it; nothing reads it. Its purpose is not known.
    int Field_0x13a8;

public:
    // Draw one object: LightObject (lights, fog and ambient); the "shadow_glare" glare light
    // into the instance's appearance; then by render mode the renderer (ROOM_RENDER_MESH,
    // optionally "envmapbasic") or IFLAppearance::DrawStarsphere / DrawBackdrop.
    void DrawObject(CRoomObject* object);

    // With the SHADOWS option, "shadow_glare" and the room's shadow light on:
    // IFLAppearance::DrawFixedShadows (flag set) or DrawFadingShadows with the camera and the
    // dword pair {a, the bits of b (the floor height)}.
    void DrawShadow(unsigned long a, float b, unsigned char flag);

    // Fog enable, scene ambient and the lights for object. CCharacterObject's draw calls it
    // directly.
    void LightObject(CRoomObject* object);

    // The character whose record key is key, or null. Caller: StartCharacterBehaviorScript.
    CCharacterObject* FindCharacterByKey(unsigned key);

    // The first character on a placement of char type SETPOINT_CHAR_PC, or null. Callers
    // include the Gf script spawn.
    CCharacterObject* PlayerCharacter();

    // The first character of role, or null. Caller: CNavBar's SetProperty.
    CCharacterObject* FindCharacterByRole(int role);

    // The first character whose placement's setpoint segment is name (DACOM stricmp), or
    // null. Caller: the Gf script spawn.
    CCharacterObject* FindCharacterByName(char const* name);

    // A character record of this room with a costume: the character of its key updated in
    // place (record, hotspot, idle script), or a new one on a free placement. Caller: the
    // LocationController's character upsert.
    void UpdateCharacter(CharacterProperties const& props);

    // The first prop in m_Props named name, or null.
    CObjectProp* FindProp(char const* name);

    // Append prop to m_Props (no bound check).
    void AddProp(CObjectProp* prop);

    // m_CameraMoving: a room camera move is running. Callers: the NavBar and the gameflow
    // tick, which restores the software cursor only while it is clear.
    unsigned char IsCameraMoving();

    // m_CameraMoving and g_NNKeepPanelOpen (NNMainButton.h) cleared. Callers: the NavBar
    // (NavBar.cpp).
    void ClearCameraMoving();

    // With c != -1 and b == 3, Activate on every room button whose location or behavior
    // equals c. a is not read. Callers: the NavBar.
    void NotifyControllers(int a, int b, int c);
    bool SnapCamera(char const* cameraName);
    bool TrackCamera(char const* cameraName, RoomCameraDoneCallback done, void* a, void* b);
    void UpdateCameraMove(float delta);
    bool TrackScriptCamera(int stepForward, RoomCameraDoneCallback done, void* a, void* b,
                           unsigned char repeatIfThere);

    // Sets ROOM_START_SCRIPT_REQUESTED: the room update runs the room characters' start script
    // again. Caller: the Gf script sequence stop.
    void RequestCharacterScripts();

    // The room's scene scripts started (StartScenes) as Gf script sequences, then the character
    // start script latch. Caller: the room load.
    void PlayScenes();

    // The room draw: viewport and camera, depth / cull / blend, the frame light list
    // (CollectLights), the room fog, then the objects this room owns, layer by layer in
    // ascending order: DrawOpaque inside the material-batcher sink, DrawTranslucent, the
    // flashlight flares, full-white ambient, the lights unlinked, and DrawEffects plus the
    // script effects (CGFScriptManager::DrawEffects) inside Alchemy BeginDraw / EndDraw with
    // dithering off.
    void Draw();

    // Defined in RoomControl.cpp.
    void ClearButtons();

    // Defined in RoomControl.cpp.
    void DeleteButtons();

    // Defined in RoomControl.cpp.
    void LoadProps();

    // Defined in RoomControl.cpp.
    void DeleteCharacter(int slot);

    // Defined in RoomControl.cpp.
    bool FindStartScript(int* outCharacterKey, int* outBehaviorKey);

    // Defined in RoomControl.cpp.
    void StartScenes();

    // Defined in RoomControl.cpp.
    void UpdateButtons(float delta);

    // Defined in RoomControl.cpp.
    void StartAnimations();

    // Defined in RoomControlHotspot.cpp.
    void BuildButtons();

    // Defined in RoomControl.cpp.
    void LoadFlashlights();

    // Defined in RoomControl.cpp.
    void CollectLights(ICamera* /*Camera*/);

    // RoomShipPadTable::HasLandingScript on m_ShipPads: the room has a player ship pad and its
    // ShipPlaceInfo has a landing script. Caller: EnterGameflowBase.
    bool HasLandingScript();

private:
    // A RoomData camera of that name exists and m_Camera already stands on it.
    bool IsCameraAt(char const* cameraName);

    // The RoomData camera of that name, or null.
    RoomCameraInfo const* FindRoomDataCamera(char const* cameraName);
    // The move's destination from the RoomData camera and its start from m_Camera; returns
    // the start's far plane.
    float SetCameraMoveEnds(RoomCameraInfo const* info);
    // m_Camera set to the frame, half fov and planes.
    void ApplyRoomCameraFrame(Matrix const& orient, Vector const* pos, float halfFovX,
                              float zNear, float zFar);
    // The start script of the live character with that key run; sets the "start script ran"
    // flag.
    void RunStartScript(int characterKey, int behaviorKey);
};
