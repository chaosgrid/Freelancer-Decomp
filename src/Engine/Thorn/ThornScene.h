// Declarations of the Thorn scene: entities, events, the playback clock and the script-engine
// data that a loaded .thn file fills.
//
// ThornScene owns the entity and event lists and the playback state. CThornEntity is one script
// entity and CThornEvent one timed event with its descriptor; both are plain C++ classes, not
// DACOM objects. The layout is described in docs/re/thorn.md and docs/re/thorn_thn_format.md.
// The implementation is in ThornScene.cpp, ThornEvent.cpp, ThornEventPlayback.cpp, ThornEntity.cpp
// and ThornSceneSave.cpp.
//
// Retail: Thorn.dll, the scene, entity and event classes.

#pragma once

#include "ThornInternal.h"
#include "Thorn/Controls.h"
#include <list>
#include <map>
#include <memory>
#include <string>
#include <optional>
#include <set>
#include <vector>

static const int THORN_PLAYBACK_LOADED = 2;
static const int THORN_PLAYBACK_RESET = 3;
static const int THORN_PLAYBACK_DONE = 4;
static const int THORN_PLAYBACK_PAUSED = 5;
static const int THORN_PLAYBACK_PLAY = 6;
static const int THORN_PLAYBACK_LOOP = 7;

// The entity / event type constants, ThornLightProps, ThornMotionPathDesc and
// ThornEntitySnap are in src/include/Thorn/Thorn.h (through ThornInternal.h).

static const int THORN_TARGET_HARDPOINT = 1;
static const int THORN_TARGET_PART = 2;

static const int THORN_FLAG_USE_SCRIPT_DURATION = 1;
static const int THORN_FLAG_POSITION = 2;
static const int THORN_FLAG_ORIENTATION = 4;
static const int THORN_FLAG_LOOK_AT = 8;
static const int THORN_FLAG_QUAT_ORIENT = 0x10;
static const int THORN_FLAG_ENTITY_RELATIVE = 0x20;
static const int THORN_FLAG_PARENT_CHILD = 0x40;
static const int THORN_FLAG_ORIENT_RELATIVE = 0x80;

// Event flags a START_SOUND / START_MOTION event gives bits 2, 4 and 8 (script keywords SPATIAL,
// STREAM, LOOP; START_MOTION's `loop` key sets bit 2).
static const int THORN_FLAG_SOUND_SPATIAL = 2;
static const int THORN_FLAG_SOUND_STREAM = 4;
static const int THORN_FLAG_SOUND_LOOP = 8;
static const int THORN_FLAG_MOTION_LOOP = 2;

static const int THORN_SPATIAL_BIT_POS = 0x1;
static const int THORN_SPATIAL_BIT_ORIENT = 0x2;
static const int THORN_SPATIAL_BIT_AXIS_ROT = 0x4;

// Camera property bits in the loader's key order: fovh/aspect/near/far -> bits 1/2/4/8
// (not the order of the camera control's getters).
static const int THORN_CAM_BIT_FOVH = 0x1;
static const int THORN_CAM_BIT_ASPECT = 0x2;
static const int THORN_CAM_BIT_NEAR = 0x4;
static const int THORN_CAM_BIT_FAR = 0x8;

static const int THORN_LIGHT_BIT_COLOR = 0x1;
static const int THORN_LIGHT_BIT_DIRECTION = 0x2;
static const int THORN_LIGHT_BIT_RANGE = 0x4;
static const int THORN_LIGHT_BIT_CUTOFF = 0x8;
static const int THORN_LIGHT_BIT_ON = 0x10;
static const int THORN_LIGHT_BIT_INFINITE = 0x20;
static const int THORN_LIGHT_BIT_ATTEN = 0x40;
static const int THORN_LIGHT_BIT_THETA = 0x80;
static const int THORN_LIGHT_BIT_TYPE = 0x100;
static const int THORN_LIGHT_BIT_SPECULAR = 0x200;
static const int THORN_LIGHT_BIT_AMBIENT = 0x400;
static const int THORN_LIGHT_BIT_DIFFUSE = 0x800;

// A csys: the 3x3 orientation, then the position; a Transform.
struct ThornCsys : Transform
{
};

struct ThornUserPropLess
{
    bool operator()(const std::string& left, const std::string& right) const;
};

typedef std::map<std::string, std::string, ThornUserPropLess> ThornUserProps;

// The START_IK payload as the Lua parser builds it; the original has no such record.
struct ThornIkEventDesc
{
    int Desc[11];
    int CountToRoot;
    int LookAtUpAxis;
    int LookAtFrontAxis;
    float Damping;
    unsigned char PointAt;
    unsigned char MoveTo;
    float TransitionDuration;
    const char* EndEffector;
    const char* TargetPart;
    int TargetType;
    int IkID;
};

class CThornEntity;

// Circular list of linked monitor entities. Walkers read Next only after each
// callback returns, as the original's walkers do.
struct ThornMonitorLinkNode
{
    ThornMonitorLinkNode* Next;
    ThornMonitorLinkNode* Previous;
    CThornEntity* Entity;
};

class ThornMonitorLinks
{
private:
    ThornMonitorLinkNode m_InactiveSentinel;
    std::unique_ptr<ThornMonitorLinkNode> m_OwnedSentinel;

public:
    ThornMonitorLinks();
    ~ThornMonitorLinks();
    void Initialize();
    void Reset();
    void Erase(ThornMonitorLinkNode* node);
    void Clear();
    ThornMonitorLinks(const ThornMonitorLinks&) = delete;
    ThornMonitorLinks& operator=(const ThornMonitorLinks&) = delete;

    ThornMonitorLinkNode* Sentinel;
    unsigned int Count;
};

// A scene entity (plain C++, not DACOM). The original has one class per entity type; this
// class serves them all.
class CThornEntity
{
public:
    CThornEntity();
    CThornEntity(int type, const ThornEntitySnap* desc);
    virtual ~CThornEntity() noexcept(false);
    void ReleaseCommonEntityState();
    char* AssignEntityName(const char* source);
    char* AssignEntityTemplate(const char* source);
    virtual void InnerUnused1();
    // The common descriptor, name and template, then the type's tail through InnerApplyDesc.
    void ApplyDesc(const ThornEntitySnap* snap);
    virtual void InnerApplyDesc(const ThornEntitySnap* snapIn);
    // Refresh m_Snap.Pos / m_Snap.Orient from the geo control (GetRelativePosition /
    // GetRelativeOrientation) and return them.
    const Vector* InnerGetPos();
    const Matrix* InnerGetOrient();
    virtual void InnerSetPos(const Vector* pos);
    virtual void InnerSetOrient(const Matrix* orient);
    // The live pose, from the geo control when bound.
    void GetLivePose(Vector* pos, Matrix* orient);

    // Refresh the live audio payload, then copy all eight words out.
    void CaptureAudioProps(float* out8);
    // Copies the eight words into the entity, then sets them on the sound control.
    void ApplyAudioProps(const float* props8);
    // Reads the camera control into the runtime words (inline in the original's camera event
    // start), then copies them out.
    void CaptureCameraProps(float* out4);
    // The camera runtime words, the camera control, then every monitor link.
    void ApplyCameraProps(const float* fovNearFarAspect);
    // Applies the masked fields of the live fog block to the fog control.
    void ApplySceneFog(unsigned char mask);
    // Reads the fog control into the fog block of the live scene blob (from word 7).
    void CaptureSceneFog();
    // Copies the 15 words, mirrors words 5/6, sets the light colour on mask bit 1.
    void ApplySceneBlob(const void* sceneBlob, unsigned char mask);
    // SCENE: GET the ambient colour into live blob words 0..2.
    void RefreshSceneAmbient();
    // The runtime particle-system sparam, then the control.
    void ApplyPsysSparam(const float* value);
    // GET the control's sparam into the runtime value.
    void CapturePsysSparam();
    // LIGHT / SCENE light props: read into the entity's blob and copy out.
    void CaptureLightProps(ThornLightProps* out);
    // The LIGHT tick's in-place read into the entity's light descriptor.
    const ThornLightProps& RefreshLightProps();
    // Copies the 0x24-word descriptor into m_LightEntityDescriptor, then applies it to the D3D
    // and light controls.
    void ApplyLightProps(const ThornLightProps* props);
    // The normalized light fields, which the original does not keep, from a ThornLightProps.
    void UnpackLightProps(const ThornLightProps* in);
    // Position relative to the parent csys.
    void GetRelativePosition(Vector* position);
    // Orientation relative to the parent csys.
    void GetRelativeOrientation(Matrix* orientation);
    // Append Other unless already linked; returns 1 if added.
    unsigned char AddMonitorLink(CThornEntity* other);
    // Erase the first link to Other.
    unsigned char RemoveMonitorLink(CThornEntity* other);
    // Remove this entity from every linked entity, then the links.
    unsigned char UnbindMonitorChildren();

    // SOUND defaults (ain/aout = 0x168) before the descriptor
    // payload is applied.
    void InitializeSoundDefaults();

    // Releases the light controls before common entity cleanup.
    void ReleaseLightControls();

    // Type-specific controls, released before the common data and User/Geo.
    void ReleaseDerivedControls();
    // Queries each control of the constructed type from engineObj, then sets m_Bound and
    // m_BindState. Returns 0 when any query succeeded, else -1.
    int InnerBindControls(void* engineObj);
    // Unbinds the controls; not the destructor's cleanup.
    void InnerUnbindControls();
    // Detach's bookkeeping after the unbind.
    void ResetBindState();
    // The scene's forward frame and axis fields that this entity borrows (not owned).
    void BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink, unsigned int* frontAxisSink);

    // Leaves m_ReverbControl held until destruction, as the original does.
    void ReleaseSceneBoundControls();

    // The motion-path three-control teardown.
    void ReleaseMotionPathControls();

    // Called once by the MOTION_PATH constructor after ApplyDesc. Retains the descriptor's path
    // object again (m_MotionPathBoundObject) and queries "1.11_IMotionPath" from it into
    // m_MotionPath. UpdateEntityFromDesc never re-enters this; Attach later rebinds
    // m_MotionPath from the engine object.
    void BindMotionPathFromDescObject();

    // The user property value text, or null when key is missing.
    char* FindUserProp(const char* key);
    // Assigns the value of an existing key, else inserts the pair.
    void SetUserProp(const char* key, const char* value);

private:
    // Owns the path type string; the original uses a reference-counted string object.
    const char* AssignMotionPathType(const char* source, bool constructionCopy);
    // MOTION_PATH descriptor tail: the path type text and the retained path object.
    void ApplyMotionPathDesc(const ThornMotionPathDesc* desc);
    // The light defaults into m_LightEntityDescriptor and the normalized light fields.
    void InitializeLightEntityPortState();
    // Normalized light fields (or a SCENE's ambient) into a ThornLightProps.
    void PackLightProps(ThornLightProps* out) const;

public:
    // The descriptor's type.
    int GetType() const { return m_Snap.Type; }
    const ThornEntitySnap& GetSnap() const { return m_Snap; }
    // IScriptEngine::GetEntityDescInOrder / GetEntityDesc hand the descriptor out by pointer.
    ThornEntitySnap& GetMutableSnap() { return m_Snap; }
    const ThornUserProps& GetUserProps() const { return *m_UserProps; }
    const Vector& GetLoadPos() const { return m_LoadPos; }
    const Matrix& GetLoadOrient() const { return m_LoadOrient; }
    ThornCsys* GetParentCsys() const { return m_ParentCsys; }
    int GetDescriptorOwnerType() const { return m_DescriptorOwnerType; }
    IGeoTransformControl* GetGeoControl() const { return m_GeoControl; }
    ICompoundControl* GetCompoundControl() const { return m_CompoundControl; }
    IIKControl* GetIkControl() const { return m_IkControl; }
    ISoundControl* GetSoundControl() const { return m_SoundControl; }
    IUserEventControl* GetUserEventControl() const { return m_UserEventControl; }
    ISubtitleControl* GetSubtitleControl() const { return m_SubtitleControl; }
    IReverbControl* GetReverbControl() const { return m_ReverbControl; }
    IPSysControl* GetPsysControl() const { return m_PsysControl; }
    IMotionPath* GetMotionPath() const { return m_MotionPath; }
    IScriptControl* GetScriptControl() const { return m_ScriptControl; }
    // Fov, near, far, aspect.
    const float* GetCameraRuntimeProps() const { return m_CameraRuntimeProps; }
    float GetFloorHeight() const { return m_FloorHeight; }
    // The original takes a const float*.
    void SetFloorHeight(float height) { m_FloorHeight = height; }
    const ThornLightProps& GetLightEntityDescriptor() const { return m_LightEntityDescriptor; }
    // Eight words.
    const float* GetAudio() const { return m_Audio; }
    float GetPsysRuntimeSparam() const { return m_PsysRuntimeSparam; }
    // Fifteen words.
    const unsigned int* GetLiveSceneBlob() const { return m_LiveSceneBlob; }

private:
    // Distinct from the published descriptor pointers; the constructor's
    // tail memset skips these.
    std::optional<std::string> m_NameStorage;
    std::optional<std::string> m_TemplateStorage;
    ThornMonitorLinks m_MonitorLinks;
    std::optional<ThornUserProps> m_UserProps;
    ThornEntitySnap m_Snap;
    // The pose loaded by the last ApplyDesc, in the parent csys when there is one.
    // InnerSetPos / InnerSetOrient and the pose refresh update m_Snap only;
    // IScriptEngine::GetEntityPosition / GetEntityOrientation, and so the serializer, read these.
    Vector m_LoadPos;
    Matrix m_LoadOrient;
    ThornCsys* m_ParentCsys;
    int m_BindState;
    unsigned char m_Bound;
    // Type whose controls are currently bound; the descriptor type may have
    // changed since Attach.
    int m_BoundControlType;
    IGeoTransformControl* m_GeoControl;
    ICameraControl* m_CameraControl;
    ICompoundControl* m_CompoundControl;
    IIKControl* m_IkControl;
    ILightControl* m_LightControl;
    ID3DLightControl* m_D3DLightControl;
    ISoundControl* m_SoundControl;
    IUserEventControl* m_UserEventControl;
    ISubtitleControl* m_SubtitleControl;
    IFogControl* m_FogControl;
    IReverbControl* m_ReverbControl;
    IPSysControl* m_PsysControl;
    IMotionPath* m_MotionPath;
    // Parse-time reference only; the owning pointer is m_Snap.MotionPath.MotionPath.
    IPersistString* m_ParsedMotionPathDescObject;
    // MOTION_PATH: the path object retained at construction, separate from
    // m_Snap.MotionPath.MotionPath; the motion path teardown releases both before m_PathType and
    // m_MotionPath.
    IPersistString* m_MotionPathBoundObject;
    // Set when constructed as MOTION_PATH (not by the Lua staging path).
    bool m_MotionPathDescriptorOwner;
    // Before this is set, destruction undoes only the string, the runtime
    // interface and the common base.
    bool m_MotionPathConstructionComplete;
    IScriptControl* m_ScriptControl;


    // Type the entity was constructed as; m_Snap.Type can change on updates.
    int m_DescriptorOwnerType;
    // The runtime camera words, separate from the descriptor's m_Snap.Camera.
    float m_CameraRuntimeProps[4];

    // Type-specific data of the saver and the loader; not part of the common snapshot.
    float m_FloorHeight;
    int m_LightMask;
    int m_LightOn;
    int m_LightInfinite;
    int m_LightType;
    float m_LightColor[3];
    float m_LightDiffuse[3];
    float m_LightSpecular[3];
    float m_LightAmbient[3];
    Vector m_LightDirection;
    float m_LightRange;
    float m_LightCutoff;
    float m_LightTheta;
    float m_LightAtten[3];
    // Two light runtime words that the light setup clears.
    int m_LightRuntimeState[2];
    // The light payload is initialized in the constructor, not on each update.
    unsigned char m_LightStateInitialized;
    // ApplyLightProps copies the 0x24-word descriptor here.
    ThornLightProps m_LightEntityDescriptor;
    float m_Audio[8];
    int m_AudioMask;
    float m_PsysRuntimeSparam; // The retained input is m_Snap.PsysSparam.
    char* m_PathType;
    std::size_t m_PathTypeCapacity;
    const char* m_MotionPathBoundType; // The constructor's cache of m_PathType.
    char* m_PathData;
    int m_SceneAmbient[3];
    // The live 15-word scene blob (ambient 0..2, up/front axes 5/6, the 8-word fog block from
    // word 7); m_Snap.SceneBlob is the descriptor's copy.
    unsigned int m_LiveSceneBlob[15];
    // ApplySceneBlob mirrors blob words 5/6 (the up/front axes) through these; the scene binds
    // them to its own axis fields.
    unsigned int* m_UpAxisSink;
    unsigned int* m_FrontAxisSink;
};

class ThornScene;

// Lua 3.2 object handle, as lua32/include/lua.h declares it; the script loader's members of
// CThornEvent take it.
typedef unsigned int lua_Object;

// Owned event string (a string object in the original); the published descriptor
// pointers are separate.
struct ThornConnectString
{
    std::unique_ptr<char[]> Data;
    size_t Length = 0;
    size_t Capacity = 0;
    ThornConnectString() = default;
    ThornConnectString(const ThornConnectString&) = delete;
    ThornConnectString& operator=(const ThornConnectString&) = delete;
    bool Assign(const char* source);
    char* GetPublishedData();
    void Reset();
};

// A timed script event (plain C++, not DACOM). GetDesc hands out the descriptor of the event's
// type.
class CThornEvent
{
public:
    explicit CThornEvent(int descriptorStorageType); // storage selection only; no descriptor callbacks
    CThornEvent(int type, const void* desc);
    virtual ~CThornEvent() noexcept(false);
    virtual void ApplyDesc(const void* desc);
    void ApplyCommonDesc(const void* desc);
    void FinalizeDesc();
    void ApplySetCameraDesc(const void* desc);
    void ApplyCameraPropAnimDesc(const void* desc);
    void ApplyStartSoundDesc(const void* desc);
    void ApplyFloorHeightDesc(const void* desc);
    void ApplyStartPsysDesc(const void* desc);
    void ApplyAudioPropAnimDesc(const void* desc);
    void ApplyPsysPropAnimDesc(const void* desc);
    void ApplyUserEventDesc(const void* desc);
    virtual void* GetDesc();
    virtual unsigned char Start(ThornScene* scene, int timeMs);
    void DispatchSubtitleControl(ThornScene* scene, bool show);
    virtual unsigned char Stop(ThornScene* scene);
    virtual unsigned char StillRunning(int timeMs, ThornScene* scene);

    // The deleting destructor the scene calls.
    static void DestroyNative(CThornEvent*& event);

    // Subtitle descriptor; a type mismatch keeps the old strid.
    void ApplySubtitleDesc(const void* desc);

    // Event progress (FLOOR_HEIGHT_ANIM uses it too).
    float EvaluateProgress(int timeMs) const;

    // REVERB never takes the period branch and always rounds
    // its ratio before the curve call or return.
    float EvaluateProgressNoPeriodWrap(int timeMs) const;
    void EvaluateProgressExtended(int timeMs, ThornExtendedProgress* result,
                                  bool noPeriodWrap) const;

    // The constant type name ("MOTION", "IK", ... "SUBTITLE"); the original's 19 per-type
    // getters collapse into this switch.
    const char* TypeName() const;

    // Resolve both endpoints, link the monitor, copy camera
    // properties, then the source's live pose.
    unsigned char StartSetCamera(ThornScene* scene);
    unsigned char StartCameraPropAnim(ThornScene* scene);
    unsigned char StartFogPropAnim(ThornScene* scene);
    unsigned char StartPsysPropAnim(ThornScene* scene);
    unsigned char StartReverbPropAnim(ThornScene* scene);
    unsigned char TickReverbPropAnim(int timeMs, ThornScene* scene);
    unsigned char StartAudioPropAnim(ThornScene* scene);
    unsigned char TickAudioPropAnim(int timeMs, ThornScene* scene);
    unsigned char TickFogPropAnim(int timeMs, ThornScene* scene);
    unsigned char StartAttachEntity(ThornScene* scene);
    unsigned char StartSpatialPropAnim(ThornScene* scene);
    unsigned char TickCameraPropAnim(int timeMs, ThornScene* scene);
    unsigned char TickPsysPropAnim(int timeMs, ThornScene* scene);
    unsigned char TickLightPropAnim(int timeMs, ThornScene* scene);
    unsigned char TickSpatialPropAnim(int timeMs, ThornScene* scene);
    unsigned char TickAttachEntity(int timeMs, ThornScene* scene);
    unsigned char TickPathAnim(int timeMs, ThornScene* scene);
    unsigned char StartFloorHeightAnim(ThornScene* scene);
    unsigned char TickFloorHeightAnim(int timeMs, ThornScene* scene);

    void ApplyStartIkDesc(const void* desc);

    // START_SUB_SCENE, one descriptor word after the common eleven.
    void ApplySubSceneDesc(const void* desc, float startTimeValue);

    // ATTACH_ENTITY, six words after the common eleven
    // (offset xyz, TargetType, LookAtUpAxis, LookAtFrontAxis) plus a
    // ref-counted target-part string. A type mismatch resets the six words
    // to the constructor defaults.
    void ApplyAttachDesc(const void* desc);
    void ApplyConnectDesc(const void* desc);
    // The setter runs twice, then the event ID is written.
    void InitializeConnectDesc(const void* desc);
    void SetConnectHardpoint(const char* name);
    void SetConnectParentHardpoint(const char* name);

    // PATH_ANIM, eight words after the common
    // eleven (StartPercent, StopPercent, PercentDelta, m_PathOffset xyz,
    // LookAtUpAxis, LookAtFrontAxis). A type mismatch resets them to the
    // constructor defaults.
    void ApplyPathAnimDesc(const void* desc);

    // Audio event cleanup: releases the curve (m_ParamCurve).
    void ReleaseAudioOwnedState();

    // Releases only the curve before common cleanup.
    void ReleaseCameraOwnedState();

    // Releases the curve and the ref-counted target-part
    // string before common cleanup.
    void ReleaseSpatialOwnedState();

    // Attach subclass cleanup: curve and target-part string.
    void ReleaseAttachOwnedState();

    // Releases the two IK strings.
    void ReleaseIkOwnedState();

    // Releases the two motion strings.
    void ReleaseMotionOwnedState();

    // PATH_ANIM progress: curve * scale + StartPercent.
    float EvaluateControlBackedCurve(float scale, int timeMs);

    // LIGHT_PROP_ANIM descriptor.
    void ApplyLightEventDesc(const void* desc);

    // SPATIAL_PROP_ANIM. After the common eleven: mask,
    // target orientation/position, optional quaternion (only with
    // THORN_FLAG_QUAT_ORIENT, else derived from the matrix), axis-rotation
    // angle/axis, target part/type.
    void ApplySpatialPropAnimDesc(const void* desc);

    // START_MOTION descriptor.
    void ApplyMotionDesc(const void* desc);

    // FOG_PROP_ANIM / REVERB_PROP_ANIM: mask plus eight / four words after the common eleven.
    void ApplyFogPropAnimDesc(const void* descIn);
    void ApplyReverbPropAnimDesc(const void* descIn);

    // Effector pose of an IK event from the primary's hardpoint and the secondary's position.
    void BuildIkPose(CThornEntity* primary, CThornEntity** secondaryEntry, Vector* pos, Matrix* orient);
    void ApplyEndTime();
    void FloorWrapScale(const ThornExtendedProgress* progress, float* scaleOutput);
    void EvaluateAnimT(int timeMs, ThornExtendedProgress* result);
    static ThornPathEventDesc* GetPathEventDesc(CThornEvent* event);
    template <typename FDescriptorType>
    void ApplyIkPayload(const FDescriptorType* descriptor);

    void BindSceneAxes(ThornCsys* parentCsys, const unsigned int* upAxis, const unsigned int* frontAxis);
    int GetStartTimeMs() const { return m_StartTimeMs; }
    int GetUniqueID() const { return m_UniqueID; }
    int GetType() const { return m_Type; }
    int GetPrimaryIndex() const { return m_PrimaryIndex; }
    int GetSecondaryIndex() const { return m_SecondaryIndex; }
    int GetEndTimeMs() const { return m_EndTimeMs; }
    const ThornEventDesc& GetMonitorCameraDesc() const { return m_MonitorCameraDesc; }
    void SetTargetType(int value) { m_TargetType = value; }
    void AddPsysMaskBits(int bits) { m_PsysMask |= bits; }
    void AddAudioMaskBits(int bits) { m_AudioMask |= bits; }
    void AddCamMaskBits(int bits) { m_CamMask |= bits; }

    // Each assigns the event-owned string and returns its published pointer.
    char* PublishSpatialTargetPart(const char* source);
    char* PublishAttachTargetPart(const char* source);
    char* PublishIkEndEffector(const char* source);
    char* PublishIkTargetPart(const char* source);
    char* PublishMotionAnimation(const char* source);
    char* PublishMotionLockedBone(const char* source);
    // Assigns the floor target-part string and points TargetPart at it.
    void PublishFloorTargetPart(const char* name);

    // The script loader (ThornLuaLoadParser.cpp): each builds a temporary event of its type from
    // the common words and the props table, registers its descriptor and destroys it.
    static void ParseUserEvent(lua_Object props, ThornEventDesc& common);
    static void ParsePsysPropEvent(lua_Object props, ThornEventDesc& common);
    static void ParseAudioPropEvent(lua_Object props, ThornEventDesc& common);
    static void ParseFogPropEvent(lua_Object props, ThornEventDesc& common);
    static void ParseLightPropEvent(lua_Object props, ThornEventDesc& common);
    static void ParseSetCameraEvent(lua_Object props, ThornEventDesc& common);
    static void ParseCameraPropEvent(lua_Object props, ThornEventDesc& common);
    static void ParseFloorHeightEvent(lua_Object props, ThornEventDesc& common);
    static void ParseReverbPropEvent(lua_Object props, ThornEventDesc& common);

    void AdoptConnectStringStorage();
    void ReleaseConnectStringStorage();
    void AdoptSpatialStringStorage();
    void AdoptFloorStringStorage();
    void SetFloorTargetPart(const char* name);
    void ReleaseFloorOwnedState();
    void PackAttachDesc();
    void PackSoundDesc();
    void PackMotionDesc();
    void PackIkDesc();
    void PackConnectDesc();

private:
    ThornCsys* m_ParentCsys;
    unsigned char m_OwnsParentCsys;
    const unsigned int* m_SceneUpAxis;
    const unsigned int* m_SceneFrontAxis;
    int m_StartTimeMs;
    int m_UniqueID;
    int m_Type;
    int m_PrimaryIndex;
    int m_SecondaryIndex;
    int m_EndTimeMs;
    int m_Unused20;
    const bool m_FloorEventOwner;
    // Type the event was constructed as; Type may change later.
    const int m_NativeEventType;
    // Per-type descriptor storage; m_Desc/m_ParamCurve/... below reference the
    // one selected at construction.
    ThornUserEventDesc m_UserEventDesc;
    ThornFogEventDesc m_FogDesc;
    ThornPsysPropEventDesc m_PsysPropDesc;
    ThornAudioPropEventDesc m_AudioPropDesc;
    ThornLightEventDesc m_LightDesc;
    ThornReverbEventDesc m_ReverbDesc;
    ThornCameraEventDesc m_CameraDesc;
    // SET_CAMERA (the secondary camera feeds the primary monitor), common words only.
    ThornEventDesc m_MonitorCameraDesc;
    ThornFloorEventDesc m_FloorDesc; // FLOOR_HEIGHT_ANIM.
    ThornPathEventDesc m_PathDesc; // PATH_ANIM.
    IParamCurve*& m_ParamCurve;
    ThornEventDesc& m_Desc;
    int& m_PcurvePeriod;
    Vector m_TargetPos;
    Matrix m_TargetOrient;
    Vector m_CapturePos;
    Matrix m_CaptureOrient;
    Quaternion m_TargetQuat;
    Quaternion m_CaptureQuat;
    int m_SpatialMask;
    ThornSpatialEventDesc m_SpatialDesc;
    float m_AxisRotAngle;
    int m_AxisRotAxis;
    float m_AxisRotApplied;
    float m_SpatialWrapLast;
    bool m_HasTargetPos;
    bool m_HasTargetOrient;
    bool m_Captured;

    char* m_UserEventString;
    int& m_CamMask;
    // fovh/aspect/near/far. The Start capture reads fovh/near/far/aspect into m_CamCapture.
    float (&m_CamTarget)[4];
    float m_CamCapture[4];
    int& m_LightMask;
    ThornLightProps& m_LightTarget;
    ThornLightProps m_LightCapture;
    float& m_StartPercent;
    float& m_StopPercent;
    float& m_PercentDelta;
    Vector& m_PathOffset;
    char* m_Animation;
    char* m_LockedBone;
    float m_TransTime;
    float m_TimeScale;
    float m_Weight;
    float m_Heading;
    float m_TransScale;
    float m_MotionStartTime;
    // The motion descriptor's Field40, copied through; never set by the loader nor read by a
    // control.
    unsigned char Field_0x40;
    // The motion descriptor's Field50, copied through; never set by the loader nor read by a
    // control.
    int Field_0x50;
    float m_SubSceneStartTime;
    char* m_Hardpoint;
    char* m_ParentHardpoint;
    ThornConnectString m_ConnectHardpointStorage;
    ThornConnectString m_ConnectParentHardpointStorage;
    bool m_ConnectStorageActive = false;
    char* m_EndEffector;
    const char* m_LegacyTargetPart;
    const char*& m_TargetPart;
    ThornConnectString m_IkEndEffectorStorage;
    ThornConnectString m_IkTargetPartStorage;
    bool m_IkStorageActive = false;
    ThornConnectString m_MotionAnimationStorage;
    ThornConnectString m_MotionLockedBoneStorage;
    bool m_MotionStorageActive = false;
    ThornConnectString m_AttachTargetPartStorage;
    bool m_AttachStorageActive = false;
    ThornConnectString m_SpatialTargetPartStorage;
    bool m_SpatialStorageActive = false;
    ThornConnectString m_FloorTargetPartStorage;
    bool m_FloorStorageActive = false;
    int m_LegacyTargetType;
    int& m_TargetType;
    int& m_LookAtUpAxis;
    int& m_LookAtFrontAxis;
    float m_PointAt[3];
    unsigned char m_PointAtFlag;
    unsigned char m_MoveTo;
    Transform m_AttachXform;
    // Written by the primary hardpoint callback; kept between IK ticks.
    Transform m_IkEffectorXform;
    int m_IkID;
    int m_CountToRoot;
    float m_Damping;
    float m_TransitionDuration;
    float& m_SparamTarget;
    float m_SparamCapture;
    int& m_PsysMask;
    int& m_AudioMask;
    ThornAudio8& m_AudioTarget;
    ThornAudio8 m_AudioCapture;
    int& m_FogMask;
    ThornFog8& m_FogTarget;
    int m_FogCaptureOn;
    float m_FogCaptureColor[3];
    float m_FogCaptureStart;
    float m_FogCaptureEnd;
    float m_FogCaptureDensity;
    ThornFog8 m_FogCapturePacked;
    int& m_ReverbMask;
    ThornReverb4& m_ReverbTarget;
    ThornReverb4 m_ReverbCapture;
    float& m_FloorTarget;
    float m_FloorCapture;
    float m_FloorWrapLast;
    int m_Strid;
    ThornSubtitleEventDesc m_SubtitleDesc;
    ThornAttachEventDesc m_AttachDesc;
    bool m_UserDescriptorOwner = false; // USER_EVENT: its cleanup releases no curve.
    int m_SoundStartTime;
    ThornSubSceneEventDesc m_SubSceneDesc;
    ThornSoundEventDesc m_SoundDesc;

    // START_MOTION's published descriptor (Thorn.h ThornMotionEventDesc): the common words and
    // the motion fields in one record, handed to ICompoundControl's motion methods and to
    // IScriptEngine::GetEventByIndex / GetEventByID. PackMotionDesc refreshes it before each use.
    ThornMotionEventDesc m_MotionDesc;

    // START_IK's published descriptor (Thorn.h ThornStartIkDesc), the IK twin of
    // m_MotionDesc: the IK fields after the common words, with the event's own address in Key;
    // IIKControl and IScriptEngine::GetEventByIndex / GetEventByID receive it. Refreshed by
    // PackIkDesc before each use.
    ThornStartIkDesc m_IkDesc;

    // CONNECT_HARDPOINTS' published descriptor (Thorn.h ThornConnectEventDesc): the common
    // words and the two hardpoint name pointers in one record, handed to ICompoundControl's
    // connect methods. Refreshed by PackConnectDesc before each use.
    ThornConnectEventDesc m_ConnectDesc;
};

class ThornScene
{
public:
    ThornScene();
    ~ThornScene();

    void Clear();
    void BindEntitySceneAxes(CThornEntity* entity);
    void RegisterFrameEntity(CThornEntity* entity);
    void BindEventSceneAxes(CThornEvent* event);
    ThornCsys& ForwardCsys() { return m_SceneForwardCsys; }
    void BuildInverseCsys(Transform* out) const;
    void MarkLoaded() { m_PlaybackState = THORN_PLAYBACK_LOADED; }
    void FinalizeLoad(int durationMs);

    CThornEntity** FindEntityEntry(int index);
    CThornEntity* EntityAt(int index);
    const CThornEntity* EntityAt(int index) const;

    unsigned long EntityCount() const;
    unsigned long LiveEntityCount() const;
    void* EntityHandle(int index);
    ThornEntitySnap* EntitySnap(int index);
    ThornEntitySnap* EntitySnapInorder(int index);
    unsigned long UserPropCount(int index) const;
    const char* UserPropKey(int index, int n) const;
    Genresult GetEntityPos(int index, Vector* outVec3);
    Genresult GetEntityOrient(int index, Matrix* outMat9);
    Genresult Attach(int index, void* engineObj);
    Genresult Detach(int index);
    void PushBoundGeoFromScene(const Transform& oldInverse, bool orient);
    Genresult UserProp(void* handle, const char* key, char** out);
    Genresult SetUserProp(int index, const char* key, const char* value);
    Genresult AddEntityFromDesc(void* desc, int* outIndex);
    Genresult RemoveEntityAt(int index);
    Genresult UpdateEntityFromDesc(int index, void* desc);
    Genresult AddEventFromDesc(const void* desc, int* outID);
    Genresult RemoveEventByID(int id);
    Genresult SaveToFileSystem(IFileSystem* fileSystem, IThornComContext* comContext,
                               unsigned int savedDurationMs);

    unsigned long EventCount() const { return (unsigned long)m_MasterCount; }
    void* EventDescByIndex(int index);
    void* EventDescByID(int id);
    bool HasEventType(int type) const;

    int DurationMs() const { return m_DurationMs; }
    void SetDuration(int ms) { m_DurationMs = ms; }
    int ClockMs() const { return m_ClockMs; }
    int PlaybackState() const { return m_PlaybackState; }
    // Stores the raw byte, not normalized to 0/1.
    void SetLoop(unsigned char value) { m_Loop = value; }

    Genresult StartPlayback(int arg);
    Genresult StopPlayback();
    Genresult PausePlayback();
    Genresult Tick(int dtMs);

private:
    void RebuildPending();
    void StopAll();
    void DispatchWindow(int oldTime, int newTime);
    struct ActiveGroup
    {
        std::vector<CThornEvent*> Events;
        bool Visited = false;
    };
    void RebuildActiveGroups();
    void EmitActiveGroup(std::map<int, ActiveGroup>& groups,
                         std::map<int, ActiveGroup>::iterator group);
    void AppendActiveGroupEvent(CThornEvent* event);
    void FrameUpdateEntities(int timeMs);
    void UpdateActive(int timeMs);
    void DestroyEntity(CThornEntity* entity);
    bool EntityExists(int index) const;
    void CompactPendingFrom(CThornEvent** selectedBegin, CThornEvent** selectedEnd);
    // Run UpdateActive for each stop time before the event's start and record it in
    // updatedTimes, erasing the stops.
    void DrainTimedStops(const CThornEvent* event, std::set<int>* updatedTimes);
    // Run UpdateActive for each stop time before timeMs, erasing the stops.
    void DrainTimedStops(int timeMs);
    CThornEvent** EraseMasterEventAt(CThornEvent** slot);
    static bool EventAllowsMissingSecondary(int type);

    std::map<int, CThornEntity*> m_Entities;
    int m_EntityCount;
    CThornEvent** m_Master;
    int m_MasterCount;
    int m_MasterCap;

    CThornEvent** m_Pending;
    int m_PendingCount;
    int m_PendingCap;
    int m_PendingBegin;

    CThornEvent** m_Active;
    int m_ActiveCount;
    int m_ActiveCap;

    std::optional<std::list<float>> m_StopTimes;
    // Destroyed before m_StopTimes.
    std::optional<std::list<CThornEntity*>> m_FrameEntities;

    int m_DurationMs;
    int m_ClockMs;
    int m_ClockAfterDt;
    int m_PlaybackState;
    unsigned char m_Loop;
    int m_LoopCarryMs;
    unsigned int m_SceneUpAxis;
    unsigned int m_SceneFrontAxis;
    ThornCsys m_SceneForwardCsys;
};

// The light defaults and the compact-record conversion.
void ThornInitLightEntityDefaults(ThornLightProps* props);
void ThornConvertCompactLight(ThornLightProps* blob);
