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

// Type 5 load table PTR_DAT_06f5e148: fovh/aspect/near/far -> bits 1/2/4/8
// (not the GET order).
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

// Retail Csys: orient 3x3 at +0, pos at +0x24 (FUN_06f3b970; event +0x4); a Transform.
// Retail size 0x30.
struct ThornCsys : Transform
{
};

struct ThornUserPropLess
{
    bool operator()(const std::string& left, const std::string& right) const;
};

typedef std::map<std::string, std::string, ThornUserPropLess> ThornUserProps;

// START_IK payload as the Lua parser builds it (port-side; no retail layout).
struct ThornIkEventDesc
{
    int desc[11];
    int countToRoot;
    int lookAtUpAxis;
    int lookAtFrontAxis;
    float damping;
    unsigned char pointAt;
    unsigned char moveTo;
    float transitionDuration;
    const char* endEffector;
    const char* targetPart;
    int targetType;
    int ikID;
};

class CThornEntity;

// Circular list of linked monitor entities. Walkers read Next only after each
// callback returns, as FUN_06f41490/06f414d0/06f41540 do.
struct ThornMonitorLinkNode
{
    ThornMonitorLinkNode* next;
    ThornMonitorLinkNode* previous;
    CThornEntity* entity;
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

    ThornMonitorLinkNode* m_Sentinel;
    unsigned int m_Count;
};

// Scene entity (plain C++, not DACOM). Retail has one class per type (vtables
// PTR_FUN_06f5b05c / 06f5b084 / ...); slot 3 (+0x0c) / slot 4 (+0x10) are
// SetPos/SetOrient (FUN_06f40900 / FUN_06f40ab0, CAMERA FUN_06f41490 / ...).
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
    // Entity vtable +0x08 in retail (FUN_06f41c50 / ...; the scene calls it from LAB_06f38bd0):
    // the common descriptor (FUN_06f40380), name and template, then the type's tail through
    // InnerApplyDesc.
    void ApplyDesc(const ThornEntitySnap* snap);
    virtual void InnerApplyDesc(const ThornEntitySnap* snapIn);
    // Refresh m_Snap.pos / m_Snap.orient from the geo control (FUN_06f409a0 / FUN_06f40b30) and
    // return them.
    const Vector* InnerGetPos();
    const Matrix* InnerGetOrient();
    virtual void InnerSetPos(const Vector* pos);
    virtual void InnerSetOrient(const Matrix* orient);
    // Entity vtable +0x14 / +0x18 in retail: the live pose, from the geo control when bound.
    void GetLivePose(Vector* pos, Matrix* orient);

    // FUN_06f423d0: refresh the live audio payload, then copy all eight words out.
    void CaptureAudioProps(float* out8);
    // FUN_06f423a0: copy 8 dwords -> entity+0xf0, SET slot 9.
    void ApplyAudioProps(const float* props8);
    // GETs from the camera control into the runtime words (inline in retail FUN_06f460f0), then
    // copies them out.
    void CaptureCameraProps(float* out4);
    // FUN_06f41540: the camera runtime words, the camera control, then every monitor link.
    void ApplyCameraProps(const float* fovNearFarAspect);
    // FUN_06f43140(mask): IFogControl from packed +0x138.
    void ApplySceneFog(unsigned char mask);
    // GET the packed fog block into live blob word 7 (+0x138).
    void CaptureSceneFog();
    // FUN_06f431d0(blob, mask): copy 15 dwords, mirror words 5/6, light colour on mask bit 1.
    void ApplySceneBlob(const void* blob15, unsigned char mask);
    // SCENE: GET the ambient colour into live blob words 0..2.
    void RefreshSceneAmbient();
    // FUN_06f43560: the runtime particle-system sparam, then the control.
    void ApplyPsysSparam(const float* value);
    // GET the control's sparam into the runtime value.
    void CapturePsysSparam();
    // LIGHT / SCENE light props: GET into the entity's blob and copy out (LAB_06f456e0 /
    // LAB_06f45890).
    void CaptureLightProps(ThornLightProps* out);
    // The LIGHT tick's in-place GET into the entity's light descriptor.
    const ThornLightProps& RefreshLightProps();
    // FUN_06f41b00: copy the 0x24-dword descriptor to +0x160, then the D3D and light controls.
    void ApplyLightProps(const ThornLightProps* props);
    // Port-side normalized light fields from a ThornLightProps.
    void UnpackLightProps(const ThornLightProps* in);
    // FUN_06f409a0: position relative to the parent Csys.
    void GetRetailRelativePosition(Vector* position);
    // FUN_06f40b30: orientation relative to the parent Csys.
    void GetRetailRelativeOrientation(Matrix* orientation);
    // FUN_06f415f0: append Other unless already linked; returns 1 if added.
    unsigned char AddMonitorLink(CThornEntity* other);
    // FUN_06f41660: erase the first link to Other.
    unsigned char RemoveMonitorLink(CThornEntity* other);
    // FUN_06f416b0: remove this entity from every linked entity, then the links.
    unsigned char UnbindMonitorChildren();

    // FUN_06f42210: SOUND defaults (ain/aout = 0x168) before the descriptor
    // payload is applied.
    void InitializeSoundDefaults();

    // FUN_06f41a20: releases the light controls before common entity cleanup.
    void ReleaseLightControls();

    // Type-specific controls, released before the common data and User/Geo.
    void ReleaseDerivedControls();
    // Entity vtable +0x20 in retail (FUN_06f41700 CAMERA, LAB_06f43230 SCENE, FUN_06f43730 PSYS):
    // QI each control of the constructed type from engineObj, then Bound and BindState. Returns 0
    // when any QI succeeded, else -1.
    int InnerBindControls(void* engineObj);
    // Entity vtable +0x24 (unbind); not the destructor's cleanup.
    void InnerUnbindControls();
    // Detach's bookkeeping after the unbind.
    void ResetBindState();
    // The scene's forward frame and axis fields that this entity borrows (not owned).
    void BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink, unsigned int* frontAxisSink);

    // FUN_06f433c0. Leaves ReverbControl held until destruction, as retail does.
    void ReleaseSceneBoundControls();

    // FUN_06f42c60: the motion-path three-control teardown.
    void ReleaseMotionPathControls();

    // FUN_06f427d0: called once by the MOTION_PATH constructor (FUN_06f426f0)
    // after ApplyDesc. Retains the descriptor's path object again (+0xe8) and
    // queries "1.11_IMotionPath" from it into MotionPath (+0xd0).
    // UpdateEntityFromDesc never re-enters this; Attach later rebinds
    // MotionPath from the engine object.
    void BindMotionPathFromDescObject();

    // The user property value text, or null when key is missing.
    char* FindUserProp(const char* key);
    // Assigns the value of an existing key, else inserts the pair.
    void SetUserProp(const char* key, const char* value);

private:
    // Port-side string owner; retail used a VC6 std::string with a shared-buffer header.
    const char* AssignMotionPathType(const char* source, bool constructionCopy);
    // MOTION_PATH descriptor tail: the path type text and the retained path object.
    void ApplyMotionPathDesc(const ThornMotionPathDesc* desc);
    // FUN_06f41840 defaults into the +0x160 blob and the normalized light fields.
    void InitializeLightEntityPortState();
    // Normalized light fields (or a SCENE's ambient) into a ThornLightProps.
    void PackLightProps(ThornLightProps* out) const;

public:
    // Entity vtable +0x04 in retail: the descriptor's type.
    int GetType() const { return m_Snap.type; }
    const ThornEntitySnap& GetSnap() const { return m_Snap; }
    // IScriptEngine slots 8 / 9 hand the descriptor out by pointer; retail entity vtable +0x1c.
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
    // FUN_06f40f90 in retail takes const float*.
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
    // Entity +0x38 / +0x44 (FUN_06f40c40 / FUN_06f40c60): the pose loaded by
    // the last ApplyDesc, in the parent Csys when there is one. SetPos/
    // SetOrient and the slot-5 refresh update Snap only; IScriptEngine slots
    // 10/11 (LAB_06f38950 / LAB_06f38a80), and so the serializer, read these.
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
    // Parse-time reference only; the owning +0xcc is Snap.MotionPath.MotionPath.
    IPersistString* m_ParsedMotionPathDescObject;
    // MOTION_PATH +0xe8: the path object retained at construction, separate
    // from +0xcc; FUN_06f42cb0 releases both before PathType and +0xd0.
    IPersistString* m_MotionPathBoundObject;
    // Set when constructed as MOTION_PATH (not by the Lua staging path).
    bool m_MotionPathDescriptorOwner;
    // Before this is set, destruction undoes only the string, the runtime
    // interface and the common base.
    bool m_MotionPathConstructionComplete;
    IScriptControl* m_ScriptControl;


    // Type the entity was constructed as; Snap.Type can change on updates.
    int m_DescriptorOwnerType;
    // FUN_06f41540 / 06f460f0: runtime +0xec..+0xf8, separate from Snap +0xd4..+0xe0.
    float m_CameraRuntimeProps[4];

    // Type-specific save/load (FUN_06f2aa10 / FUN_06f28a60); not in the 0x54 common snapshot.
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
    // FUN_06f41960 clears the two light-entity runtime words at retail +0x158/+0x15c.
    int m_LightRuntimeState[2];
    // The light payload is initialized in the constructor, not on each update.
    unsigned char m_LightStateInitialized;
    // FUN_06f41b00 copies the 0x24-dword descriptor to retail this+0x160.
    ThornLightProps m_LightEntityDescriptor;
    float m_Audio[8];
    int m_AudioMask;
    float m_PsysRuntimeSparam; // Retail +0xd0; retained input lives in Snap.psysSparam.
    char* m_PathType;
    std::size_t m_PathTypeCapacity;
    const char* m_MotionPathBoundType; // Retail +0xe4: constructor cache of PathType.
    char* m_PathData;
    int m_SceneAmbient[3];
    // Entity +0x11c: the live 15-dword scene blob (ambient 0..2, up/front axes
    // 5/6, the 8-dword fog block at [7] = +0x138); Snap.sceneBlob is the
    // descriptor's copy.
    unsigned int m_LiveSceneBlob[15];
    // FUN_06f431d0 mirrors blob words 5/6 (+0x130/+0x134, the up/front axes)
    // through these; the scene binds them to its own axis fields.
    unsigned int* m_UpAxisSink;
    unsigned int* m_FrontAxisSink;
};

class ThornScene;

// Owned event string (retail: VC6 basic_string); the published descriptor
// pointers are separate.
struct ThornConnectString
{
    std::unique_ptr<char[]> m_Data;
    size_t m_Length = 0;
    size_t m_Capacity = 0;
    ThornConnectString() = default;
    ThornConnectString(const ThornConnectString&) = delete;
    ThornConnectString& operator=(const ThornConnectString&) = delete;
    bool Assign(const char* source);
    char* GetPublishedData();
    void Reset();
};

// C++ event vtable (not DACOM). Slot 2 = GetDesc → this+0x28 (LAB_06f4a470).
// Member order matches FUN_06f43940 + desc copy @ +0x28.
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

    // Retail's deleting destructor, called from the scene.
    static void DestroyNative(CThornEvent*& event);

    // FUN_06f49d00: subtitle descriptor; a type mismatch keeps the old strid.
    void ApplySubtitleDesc(const void* desc);

    // LAB_06f49b90: event progress (also the type-18 vtable's).
    float EvaluateProgress(int timeMs) const;

    // LAB_06f493e0: REVERB never takes the period branch and always rounds
    // its ratio before the curve call or return.
    float EvaluateProgressNoPeriodWrap(int timeMs) const;
    void EvaluateProgressExtended(int timeMs, ThornExtendedProgress* result,
                                  bool noPeriodWrap) const;

    // Event vtable slot 7 (+0x1c): constant type name ("MOTION", "IK", ...
    // "SUBTITLE"); the 19 per-type retail getters collapse into this switch.
    const char* TypeName() const;

    // LAB_06f44ec0: resolve both endpoints, link the monitor, copy camera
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

    // FUN_06f484e0: type 12, one descriptor word after the common eleven.
    void ApplySubSceneDesc(const void* desc, float startTimeValue);

    // FUN_06f477e0: type 8 (attach), six words after the common eleven
    // (offset xyz, TargetType, LookAtUpAxis, LookAtFrontAxis) plus a
    // ref-counted target-part string. A type mismatch resets the six words
    // to the constructor defaults.
    void ApplyAttachDesc(const void* desc);
    void ApplyConnectDesc(const void* desc);
    // FUN_06f48050: the setter runs twice, then the event ID is written.
    void InitializeConnectDesc(const void* desc);
    void SetConnectHardpoint(const char* name);
    void SetConnectParentHardpoint(const char* name);

    // FUN_06f450a0: type 6 (path animation), eight words after the common
    // eleven (StartPercent, StopPercent, PercentDelta, m_PathOffset xyz,
    // LookAtUpAxis, LookAtFrontAxis). A type mismatch resets them to the
    // constructor defaults.
    void ApplyPathAnimDesc(const void* desc);

    // Audio subclass cleanup: releases the +0x4c curve (ParamCurve).
    void ReleaseAudioOwnedState();

    // FUN_06f46010: releases only the curve before common cleanup.
    void ReleaseCameraOwnedState();

    // FUN_06f46550: releases the curve and the ref-counted target-part
    // string before common cleanup.
    void ReleaseSpatialOwnedState();

    // Attach subclass cleanup: curve and target-part string.
    void ReleaseAttachOwnedState();

    // FUN_06f43ec0: releases the two IK strings.
    void ReleaseIkOwnedState();

    // FUN_06f43a70: releases the two motion strings.
    void ReleaseMotionOwnedState();

    // PATH progress (FUN_06f454f0): curve * Scale + StartPercent.
    float EvaluateControlBackedCurve(float scale, int timeMs);

    // FUN_06f45660: type 4 (light prop anim) descriptor.
    void ApplyLightEventDesc(const void* desc);

    // FUN_06f465f0: type 7 (SPATIAL PROP ANIM). After the common eleven: mask,
    // target orientation/position, optional quaternion (only with
    // THORN_FLAG_QUAT_ORIENT, else derived from the matrix), axis-rotation
    // angle/axis, target part/type.
    void ApplySpatialPropAnimDesc(const void* desc);

    // FUN_06f43af0: START_MOTION descriptor.
    void ApplyMotionDesc(const void* desc);

    // FUN_06f48cc0 / FUN_06f49150: types 16 / 17, mask plus eight / four words
    // after the common eleven.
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
    int& GetMutableStartTimeMs() { return m_StartTimeMs; }
    int GetUniqueID() const { return m_UniqueID; }
    int GetType() const { return m_Type; }
    int GetPrimaryIndex() const { return m_PrimaryIndex; }
    int GetSecondaryIndex() const { return m_SecondaryIndex; }
    int GetEndTimeMs() const { return m_EndTimeMs; }
    const ThornEventDesc& GetSetCameraDesc() const { return m_SetCameraDesc; }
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

    // The script loader fills these through pointers.
    ThornUserEventDesc& GetMutableUserEventDesc() { return m_UserEventDesc; }
    ThornFogEventDesc& GetMutableFogDesc() { return m_FogDesc; }
    ThornPsysPropEventDesc& GetMutablePsysPropDesc() { return m_PsysPropDesc; }
    ThornAudioPropEventDesc& GetMutableAudioPropDesc() { return m_AudioPropDesc; }
    ThornLightEventDesc& GetMutableLightDesc() { return m_LightDesc; }
    ThornReverbEventDesc& GetMutableReverbDesc() { return m_ReverbDesc; }
    ThornCameraEventDesc& GetMutableCameraDesc() { return m_CameraDesc; }
    ThornEventDesc& GetMutableSetCameraDesc() { return m_SetCameraDesc; }
    ThornFloorEventDesc& GetMutableFloorDesc() { return m_FloorDesc; }
    float* GetMutableCamTarget() { return m_CamTarget; }
    int& GetMutableLightMask() { return m_LightMask; }
    ThornLightProps& GetMutableLightTarget() { return m_LightTarget; }
    float& GetMutableSparamTarget() { return m_SparamTarget; }
    ThornAudio8& GetMutableAudioTarget() { return m_AudioTarget; }
    int& GetMutableFogMask() { return m_FogMask; }
    ThornFog8& GetMutableFogTarget() { return m_FogTarget; }
    int& GetMutableReverbMask() { return m_ReverbMask; }
    ThornReverb4& GetMutableReverbTarget() { return m_ReverbTarget; }
    float& GetMutableFloorTarget() { return m_FloorTarget; }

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
    // Per-type descriptor storage; Desc/ParamCurve/... below reference the
    // one selected at construction.
    ThornUserEventDesc m_UserEventDesc;
    ThornFogEventDesc m_FogDesc;
    ThornPsysPropEventDesc m_PsysPropDesc;
    ThornAudioPropEventDesc m_AudioPropDesc;
    ThornLightEventDesc m_LightDesc;
    ThornReverbEventDesc m_ReverbDesc;
    ThornCameraEventDesc m_CameraDesc;
    ThornEventDesc m_SetCameraDesc; // Type 2, common words only (FUN_06f44e60).
    ThornFloorEventDesc m_FloorDesc; // Type 18, 56 bytes (FUN_06f49570).
    ThornPathEventDesc m_PathDesc; // Type 6, 76 bytes (FUN_06f450a0).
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
    // +0x58: fovh/aspect/near/far. The Start capture (+0x68) GETs slots
    // 8/11/12/10: fovh/near/far/aspect.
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
    unsigned char Field_0x40; // +0x40 of the motion descriptor, copied through (FUN_06f43af0); never set by the loader
                              // nor read by a control
    int Field_0x50; // +0x50 of the motion descriptor, copied through (FUN_06f43af0); never set by the loader nor read
                    // by a control
    float m_SubSceneStartTime;
    char* m_Hardpoint;
    char* m_ParentHardpoint;
    ThornConnectString m_ConnectHardpointStorage;
    ThornConnectString m_ConnectParentHardpointStorage;
    bool m_ConnectStorageActive = false;

public:
    void AdoptConnectStringStorage();
    void ReleaseConnectStringStorage();

private:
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

public:
    void AdoptSpatialStringStorage();

private:
    ThornConnectString m_FloorTargetPartStorage;
    bool m_FloorStorageActive = false;

public:
    void AdoptFloorStringStorage();
    void SetFloorTargetPart(const char* name);
    void ReleaseFloorOwnedState();

private:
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
    float m_ReverbCapture[4];
    float& m_FloorTarget;
    float m_FloorCapture;
    float m_FloorWrapLast;
    int m_Strid;
    ThornSubtitleEventDesc m_SubtitleDesc;
    ThornAttachEventDesc m_AttachDesc;

public:
    void PackAttachDesc();

private:
    bool m_UserDescriptorOwner = false; // USER_EVENT: FUN_06f44be0 releases no curve.
    int m_SoundStartTime;
    ThornSubSceneEventDesc m_SubSceneDesc;
    ThornSoundEventDesc m_SoundDesc;

public:
    void PackSoundDesc();

private:

    // START_MOTION's published descriptor (Thorn.h ThornMotionEventDesc): retail keeps
    // the common words and motion fields contiguous at event +0x28 and hands that to
    // ICompoundControl slots 3 / 4 and IScriptEngine slots 15 / 16. PackMotionDesc refreshes
    // it before each use.
    ThornMotionEventDesc m_MotionDesc;

public:
    void PackMotionDesc();

private:

    // START_IK's published descriptor (Thorn.h ThornStartIkDesc), the IK twin of
    // m_MotionDesc: retail FUN_06f43f40 lays the IK fields out after the common words at event
    // +0x28, with the event's own address at +0x2c, and IIKControl slots 3 / 4 / 5 and
    // IScriptEngine slots 15 / 16 receive that. Refreshed by PackIkDesc before each use.
    ThornStartIkDesc m_IkDesc;

public:
    void PackIkDesc();

private:

    // CONNECT_HARDPOINTS' published descriptor (Thorn.h ThornConnectEventDesc): retail
    // keeps the common words and the two hardpoint name pointers contiguous at event +0x28
    // (+0x54 / +0x58 = desc +0x2c / +0x30) and hands event +0x28 to ICompoundControl slot 7
    // (LAB_06f48340) and slot 8 (LAB_06f483c0). Refreshed by PackConnectDesc before each use.
    ThornConnectEventDesc m_ConnectDesc;

public:
    void PackConnectDesc();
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
    // LAB_06f39430: stores the raw byte at +0x30, not normalized to 0/1.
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
        std::vector<CThornEvent*> events;
        bool visited = false;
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
    void DrainTimedStops(const int* timeMs, bool beforeStartTime, std::set<int>* updatedTimes);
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
    // Retail +0xf8/+0xfc; destroyed before m_StopTimes.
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

// FUN_06f41840 light defaults; FUN_06f2eb20 compact-record conversion.
void ThornInitLightEntityDefaults(ThornLightProps* props);
void ThornConvertCompactLight(ThornLightProps* blob);
