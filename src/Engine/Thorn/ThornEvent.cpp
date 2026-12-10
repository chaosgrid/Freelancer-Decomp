// The Thorn event class, descriptor side: construction and teardown, the connect-string
// storage, the descriptor appliers (ApplyDesc and the per-type Apply*Desc), the releases of
// the per-type owned state, GetDesc and the Pack*Desc writers. Playback (progress, Start, Stop,
// Tick and StillRunning) is in ThornEventPlayback.cpp.
//
// CThornEvent and ThornConnectString are declared in ThornScene.h. The animation, csys and light
// helpers the event code shares with the entity and scene code are in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the event class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"

// Helpers local to this file.
namespace
{
    unsigned int g_NextEventID = 0; // Module lifetime, wrapping counter.

    // The audio target defaults: inner and outer cone angles (degrees) and the minimum and
    // maximum distances.
    const int AUDIO_DEFAULT_CONE_ANGLE = 360;
    const float AUDIO_DEFAULT_DMIN = 50.0f;
    const float AUDIO_DEFAULT_DMAX = 1000.0f;

    void IdentityQuat4(Quaternion& output)
    {
        output.w = 1.0f;
        output.x = 0.0f;
        output.y = 0.0f;
        output.z = 0.0f;
    }
} // namespace

bool ThornConnectString::Assign(const char* source)
{
    const size_t sourceLength = std::strlen(source);
    // The original's inline length limit check. Allocation is plain new[], not
    // a reference-counted string buffer.
    if (sourceLength > 0xfffffffd)
        throw std::length_error("Thorn descriptor string too long");
    if (sourceLength == 0)
    {
        Reset();
        return false;
    }

    if (Capacity > 31 || Capacity < sourceLength)
    {
        // The original frees the old buffer before growing, leaving an aliased
        // source dangling; here it stays alive until copied.
        std::unique_ptr<char[]> aliasedData;
        const UINT_PTR sourceAddress = reinterpret_cast<UINT_PTR>(source);
        const UINT_PTR dataAddress = reinterpret_cast<UINT_PTR>(Data.get());
        if (Data && sourceAddress >= dataAddress && sourceAddress - dataAddress <= Length)
            aliasedData = std::move(Data);
        Reset();
        size_t newCapacity = sourceLength | 31;
        if (newCapacity > 0xfffffffd)
            newCapacity = sourceLength;
        try
        {
            Data.reset(new char[newCapacity + 1]);
        }
        catch (const std::bad_alloc&)
        {
            // The CRT's _Copy retries with the exact length. Its new-handler/COW
            // exception behaviour is not reproduced.
            newCapacity = sourceLength;
            Data.reset(new char[newCapacity + 1]);
        }
        Capacity = newCapacity;
        std::memcpy(Data.get(), source, sourceLength);
    }
    else
    {
        // Own-buffer substrings move toward the start, like the original's
        // forward copy.
        std::memmove(Data.get(), source, sourceLength);
    }
    Length = sourceLength;
    Data[Length] = '\0';
    return true;
}

char* ThornConnectString::GetPublishedData()
{
    // Owner data, or a static empty string (the original uses the CRT's shared empty byte).
    static char empty[1] = {'\0'};
    return Data ? Data.get() : empty;
}

void ThornConnectString::Reset()
{
    Data.reset();
    Length = 0;
    Capacity = 0;
}

void CThornEvent::AdoptConnectStringStorage()
{
    // Strings arrive only through the setters, so nothing is adopted; the flag
    // only routes cleanup.
    m_ConnectStorageActive = true;
}

void CThornEvent::ReleaseConnectStringStorage()
{
    AdoptConnectStringStorage();
    // Parent hardpoint first, then hardpoint; the common base releases no curve.
    m_ConnectParentHardpointStorage.Reset();
    m_ConnectHardpointStorage.Reset();
}

void CThornEvent::SetConnectHardpoint(const char* name)
{
    AdoptConnectStringStorage();
    m_Hardpoint = nullptr;
    if (name != nullptr)
    {
        m_ConnectHardpointStorage.Assign(name);
        m_Hardpoint = m_ConnectHardpointStorage.GetPublishedData();
    }
}

void CThornEvent::SetConnectParentHardpoint(const char* name)
{
    AdoptConnectStringStorage();
    m_ParentHardpoint = nullptr;
    if (name != nullptr)
    {
        m_ConnectParentHardpointStorage.Assign(name);
        m_ParentHardpoint = m_ConnectParentHardpointStorage.GetPublishedData();
    }
}

void CThornEvent::AdoptSpatialStringStorage()
{
    m_SpatialStorageActive = true;
}

void CThornEvent::AdoptFloorStringStorage()
{
    m_FloorStorageActive = true;
}

void CThornEvent::SetFloorTargetPart(const char* name)
{
    AdoptFloorStringStorage();
    m_TargetPart = nullptr;
    // Null skips the assignment: the owner survives while the descriptor
    // pointer stays null.
    if (name != nullptr)
    {
        m_FloorTargetPartStorage.Assign(name);
        m_TargetPart = m_FloorTargetPartStorage.GetPublishedData();
    }
}

// Retail: 0x06f49570
void CThornEvent::ApplyFloorHeightDesc(const void* descIn)
{
    AdoptFloorStringStorage();
    ApplyCommonDesc(descIn);
    // Common descriptor, forced type, cleared target, then the incoming type
    // is reread.
    m_Desc.Type = THORN_TYPE_FLOOR_HEIGHT_ANIM;
    m_TargetPart = nullptr;
    m_TargetType = 0;
    const ThornFloorEventDesc* const in = static_cast<const ThornFloorEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_FLOOR_HEIGHT_ANIM)
    {
        m_FloorTarget = in->FloorHeight;
        SetFloorTargetPart(in->TargetPart);
        m_TargetType = in->TargetType;
    }
    // Common timing/endpoints are mirrored after the payload.
    FinalizeDesc();
}

void CThornEvent::ReleaseFloorOwnedState()
{
    AdoptFloorStringStorage();
    try
    {
        if (m_ParamCurve != nullptr)
        {
            m_ParamCurve->Release();
        }
    }
    catch (...)
    {
        // As in the original, the string is also freed if the curve Release throws.
        m_FloorTargetPartStorage.Reset();
        throw;
    }
    m_FloorTargetPartStorage.Reset();
}

CThornEvent::CThornEvent(int descriptorStorageType)
    : m_ParentCsys(nullptr), m_OwnsParentCsys(0), m_SceneUpAxis(nullptr), m_SceneFrontAxis(nullptr), m_StartTimeMs(0), m_UniqueID((int)g_NextEventID++), m_Type(0), m_PrimaryIndex(-1), m_SecondaryIndex(-1),
      m_EndTimeMs(-1), m_Unused20(0), m_FloorEventOwner(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM), m_NativeEventType(descriptorStorageType), m_UserEventDesc{}, m_FogDesc{}, m_PsysPropDesc{}, m_AudioPropDesc{}, m_LightDesc{}, m_ReverbDesc{}, m_CameraDesc{}, m_MonitorCameraDesc{}, m_FloorDesc{}, m_PathDesc{},
      m_ParamCurve(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? m_FogDesc.ParamCurve : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? m_PsysPropDesc.ParamCurve : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? m_AudioPropDesc.ParamCurve : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? m_LightDesc.ParamCurve : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? m_ReverbDesc.ParamCurve : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? m_CameraDesc.ParamCurve : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_MonitorCameraDesc.ParamCurve : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? m_FloorDesc.ParamCurve : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? m_PathDesc.ParamCurve : m_UserEventDesc.ParamCurve),
      m_Desc(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? static_cast<ThornEventDesc&>(m_FogDesc) : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? static_cast<ThornEventDesc&>(m_PsysPropDesc) : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? static_cast<ThornEventDesc&>(m_AudioPropDesc) : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? static_cast<ThornEventDesc&>(m_LightDesc) : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? static_cast<ThornEventDesc&>(m_ReverbDesc) : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? static_cast<ThornEventDesc&>(m_CameraDesc) : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_MonitorCameraDesc : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? static_cast<ThornEventDesc&>(m_FloorDesc) : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? static_cast<ThornEventDesc&>(m_PathDesc) : static_cast<ThornEventDesc&>(m_UserEventDesc)),
      m_PcurvePeriod(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? m_FogDesc.ParamCurvePeriod : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? m_PsysPropDesc.ParamCurvePeriod : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? m_AudioPropDesc.ParamCurvePeriod : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? m_LightDesc.ParamCurvePeriod : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? m_ReverbDesc.ParamCurvePeriod : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? m_CameraDesc.ParamCurvePeriod : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_MonitorCameraDesc.ParamCurvePeriod : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? m_FloorDesc.ParamCurvePeriod : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? m_PathDesc.ParamCurvePeriod : m_UserEventDesc.ParamCurvePeriod), m_SpatialMask(0),
      m_AxisRotAngle(0.0f), m_AxisRotAxis(THORN_AXIS_Y), m_AxisRotApplied(0.0f), m_SpatialWrapLast(0.0f),
      m_HasTargetPos(false),
      m_HasTargetOrient(false), m_Captured(false), m_UserEventString(nullptr), m_CamMask(m_CameraDesc.Mask), m_CamTarget(m_CameraDesc.Target), m_LightMask(m_LightDesc.Mask), m_LightTarget(m_LightDesc.Target),
      m_StartPercent(m_PathDesc.StartPercent), m_StopPercent(m_PathDesc.StopPercent),
      m_PercentDelta(m_PathDesc.PercentDelta), m_PathOffset(m_PathDesc.Offset), m_Animation(nullptr),
      m_LockedBone(nullptr), m_TransTime(0.0f), m_TimeScale(1.0f), m_Weight(1.0f), m_Heading(0.0f),
      m_TransScale(1.0f), m_MotionStartTime(0.0f), Field_0x40(0), Field_0x50(0), m_SubSceneStartTime(0.0f), m_Hardpoint(nullptr),
      m_ParentHardpoint(nullptr), m_EndEffector(nullptr), m_LegacyTargetPart(nullptr),
      m_TargetPart(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM ? m_FloorDesc.TargetPart : m_LegacyTargetPart),
      m_LegacyTargetType(0), m_TargetType(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM ? m_FloorDesc.TargetType : m_LegacyTargetType),
      m_LookAtUpAxis(m_PathDesc.LookAtUpAxis), m_LookAtFrontAxis(m_PathDesc.LookAtFrontAxis),
      m_PointAtFlag(0), m_MoveTo(0), m_IkID(0),
      m_CountToRoot(0),
      m_Damping(descriptorStorageType == THORN_TYPE_START_IK ? 1.0f : 0.0f),
      m_TransitionDuration(descriptorStorageType == THORN_TYPE_START_IK ? 1.0f : 0.0f), m_SparamTarget(m_PsysPropDesc.Sparam), m_SparamCapture(0.0f), m_PsysMask(m_PsysPropDesc.Mask),
      m_AudioMask(m_AudioPropDesc.Mask), m_AudioTarget(m_AudioPropDesc.Target), m_AudioCapture{}, m_FogMask(m_FogDesc.Mask), m_FogTarget(m_FogDesc.Target), m_FogCaptureOn(0), m_FogCaptureStart(0.0f), m_FogCaptureEnd(0.0f),
      m_FogCaptureDensity(0.0f), m_ReverbMask(m_ReverbDesc.Mask), m_ReverbTarget(m_ReverbDesc.Target), m_FloorTarget(m_FloorDesc.FloorHeight), m_FloorCapture(0.0f),
      m_FloorWrapLast(0.0f), m_Strid(0),
      m_SoundStartTime(0)
{
    m_IkStorageActive = m_NativeEventType == THORN_TYPE_START_IK;
    m_UserEventDesc.ExternalPayloadWord = 0;
    std::memset(&m_Desc, 0, sizeof(m_Desc));
    m_Desc.UniqueID = -1;
    m_Desc.PrimaryIndex = -1;
    m_Desc.SecondaryIndex = -1;
    m_Desc.ParamCurvePeriod = -1;
    m_StartPercent = 0.0f;
    m_StopPercent = 1.0f;
    m_PercentDelta = 1.0f;
    m_LookAtUpAxis = THORN_AXIS_Y;
    m_LookAtFrontAxis = THORN_AXIS_NEG_Z;
    std::memset(&m_TargetPos, 0, sizeof(m_TargetPos));
    MatrixSetIdentity(m_TargetOrient);
    std::memset(&m_CapturePos, 0, sizeof(m_CapturePos));
    MatrixSetIdentity(m_CaptureOrient);
    IdentityQuat4(m_TargetQuat);
    IdentityQuat4(m_CaptureQuat);
    std::memset(m_CamTarget, 0, sizeof(m_CamTarget));
    std::memset(m_CamCapture, 0, sizeof(m_CamCapture));
    std::memset(&m_LightTarget, 0, sizeof(m_LightTarget));
    std::memset(&m_LightCapture, 0, sizeof(m_LightCapture));
    std::memset(&m_PathOffset, 0, sizeof(m_PathOffset));
    std::memset(m_PointAt, 0, sizeof(m_PointAt));
    TransformSetIdentity(m_AttachXform);
    // Audio defaults, written into the descriptor packet.
    m_AudioTarget.Dmin = AUDIO_DEFAULT_DMIN;
    m_AudioTarget.Dmax = AUDIO_DEFAULT_DMAX;
    m_AudioTarget.Ain = AUDIO_DEFAULT_CONE_ANGLE;
    m_AudioTarget.Aout = AUDIO_DEFAULT_CONE_ANGLE;
    std::memset(&m_FogTarget, 0, sizeof(m_FogTarget));
    std::memset(m_FogCaptureColor, 0, sizeof(m_FogCaptureColor));
    std::memset(&m_FogCapturePacked, 0, sizeof(m_FogCapturePacked));
    // The four reverb capture words; StartReverbPropAnim writes them before any read.
    std::memset(m_ReverbCapture, 0, sizeof(m_ReverbCapture));
}

// Descriptor callbacks run inside construction, before the event joins MASTER.
// If they throw, C++ unwinds the delegated constructor and the storage; the
// original's per-type constructor unwind paths are not reproduced exactly.
CThornEvent::CThornEvent(int type, const void* desc)
    : CThornEvent(type)
{
    CThornEvent* event = this;
    struct ConstructorUnwindStage
    {
        CThornEvent* Event;
        bool ClearCurveOnFailure;
        bool Completed;

        ~ConstructorUnwindStage()
        {
            // The original's typed constructor unwind destroys only the common base.
            // This runs before the delegated destructor.
            if (!Completed && ClearCurveOnFailure)
                Event->m_ParamCurve = nullptr;
        }
    };
    const bool clearCurveOnFailure =
        type == THORN_TYPE_LIGHT_PROP_ANIM ||
        type == THORN_TYPE_REVERB_PROP_ANIM ||
        type == THORN_TYPE_PSYS_PROP_ANIM ||
        type == THORN_TYPE_FOG_PROP_ANIM ||
        type == THORN_TYPE_AUDIO_PROP_ANIM ||
        type == THORN_TYPE_CAMERA_PROP_ANIM ||
        type == THORN_TYPE_SUBTITLE ||
        type == THORN_TYPE_PATH_ANIM ||
        type == THORN_TYPE_FLOOR_HEIGHT_ANIM ||
        type == THORN_TYPE_SPATIAL_PROP_ANIM ||
        type == THORN_TYPE_ATTACH_ENTITY;
    ConstructorUnwindStage constructorUnwind = {event, clearCurveOnFailure, false};
    // Each typed constructor overwrites the descriptor's ID with the event's
    // own only after its setter callbacks.
    if (type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        event->ApplyLightEventDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_REVERB_PROP_ANIM)
    {
        event->ApplyReverbPropAnimDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        event->ApplyPsysPropAnimDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_FOG_PROP_ANIM)
    {
        event->ApplyFogPropAnimDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        event->ApplyAudioPropAnimDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SET_CAMERA)
    {
        event->ApplySetCameraDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_CAMERA_PROP_ANIM)
    {
        event->ApplyCameraPropAnimDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_SUB_SCENE)
    {
        const float startTimeValue = static_cast<const ThornSubSceneEventDesc*>(desc)->StartTime;
        event->ApplySubSceneDesc(desc, startTimeValue);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SUBTITLE)
    {
        event->ApplySubtitleDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_USER_EVENT)
    {
        event->m_UserDescriptorOwner = true;
        event->ApplyUserEventDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_ATTACH_ENTITY)
    {
        event->ApplyAttachDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_CONNECT_HARDPOINTS)
        event->InitializeConnectDesc(desc);
    else if (type == THORN_TYPE_PATH_ANIM)
    {
        event->ApplyPathAnimDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        event->ApplySpatialPropAnimDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_MOTION)
    {
        event->ApplyMotionDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_IK)
    {
        event->ApplyStartIkDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_PSYS)
    {
        event->ApplyStartPsysDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_SOUND)
    {
        event->ApplyStartSoundDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_FLOOR_HEIGHT_ANIM)
    {
        event->ApplyFloorHeightDesc(desc);
        event->m_Desc.UniqueID = event->m_UniqueID;
    }
    else
        event->ApplyDesc(desc);

    constructorUnwind.Completed = true;
}

void CThornEvent::DestroyNative(CThornEvent*& event)
{
    if (event == nullptr)
        return;
    // The original's per-type deleting destructors map to the one destructor,
    // which picks the type-specific string cleanup.
    delete event;
    event = nullptr;
}

CThornEvent::~CThornEvent() noexcept(false)
{
    struct CommonCleanupStage
    {
        CThornEvent* Event;
        ~CommonCleanupStage() { Event->m_ParentCsys = nullptr; }
    } commonCleanup{this};
    const int cleanupType = m_NativeEventType != 0 ? m_NativeEventType : m_Type;
    if (m_NativeEventType == THORN_TYPE_CONNECT_HARDPOINTS || m_ConnectStorageActive)
    {
        ReleaseConnectStringStorage();
        return;
    }
    if (m_NativeEventType == THORN_TYPE_START_MOTION || m_MotionStorageActive)
    {
        ReleaseMotionOwnedState();
        return;
    }
    if (cleanupType == THORN_TYPE_START_SOUND || cleanupType == THORN_TYPE_START_SUB_SCENE ||
        cleanupType == THORN_TYPE_START_PSYS)
        return;

    if (m_NativeEventType == THORN_TYPE_START_IK || m_IkStorageActive)
    {
        // Target string, end-effector string, then common base.
        // The IK class never releases the copied curve.
        ReleaseIkOwnedState();
        m_ParentCsys = nullptr;
        return;
    }
    if (&m_Desc == &m_FloorDesc)
    {
        // Curve Release, string teardown, then parent clear.
        ReleaseFloorOwnedState();
        m_ParentCsys = nullptr;
        return;
    }
    if (&m_Desc == &m_MonitorCameraDesc)
    {
        // Clears the borrowed parent; no curve Release.
        m_ParentCsys = nullptr;
        m_ParamCurve = nullptr;
        return;
    }
    if (m_UserDescriptorOwner)
    {
        // Clears the borrowed parent. USER_EVENT never releases its copied
        // curve, even on constructor failure.
        m_ParentCsys = nullptr;
        m_ParamCurve = nullptr;
        return;
    }
    if (cleanupType == THORN_TYPE_CONNECT_HARDPOINTS || m_ConnectStorageActive)
        ReleaseConnectStringStorage();
    if (m_FloorStorageActive || cleanupType == THORN_TYPE_FLOOR_HEIGHT_ANIM)
        ReleaseFloorOwnedState();
    else if (m_SpatialStorageActive)
        ReleaseSpatialOwnedState();
    else if (&m_Desc == &m_CameraDesc || cleanupType == THORN_TYPE_CAMERA_PROP_ANIM)
        ReleaseCameraOwnedState();
    else if (cleanupType == THORN_TYPE_AUDIO_PROP_ANIM)
        ReleaseAudioOwnedState();
    else if (cleanupType == THORN_TYPE_SPATIAL_PROP_ANIM)
        ReleaseSpatialOwnedState();
    else if (m_AttachStorageActive || cleanupType == THORN_TYPE_ATTACH_ENTITY)
        ReleaseAttachOwnedState();
    else if (m_ParamCurve != nullptr)
    {
        m_ParamCurve->Release();
        m_ParamCurve = nullptr;
    }
    delete[] m_UserEventString;
    m_UserEventString = nullptr;
    delete[] m_Animation;
    m_Animation = nullptr;
    delete[] m_LockedBone;
    m_LockedBone = nullptr;
    if (!m_ConnectStorageActive)
        delete[] m_Hardpoint;
    m_Hardpoint = nullptr;
    if (!m_ConnectStorageActive)
        delete[] m_ParentHardpoint;
    m_ParentHardpoint = nullptr;
    if (cleanupType == THORN_TYPE_START_MOTION)
        ReleaseMotionOwnedState();
    if (!m_SpatialStorageActive && cleanupType == THORN_TYPE_START_IK)
        ReleaseIkOwnedState();
    else
    {
        delete[] m_EndEffector;
        m_EndEffector = nullptr;
    }
    if (!m_FloorStorageActive && !m_SpatialStorageActive && !m_AttachStorageActive && cleanupType != THORN_TYPE_START_IK && cleanupType != THORN_TYPE_SPATIAL_PROP_ANIM &&
        cleanupType != THORN_TYPE_ATTACH_ENTITY)
    {
        delete[] m_TargetPart;
        m_TargetPart = nullptr;
    }
    if (m_OwnsParentCsys)
        delete m_ParentCsys;
    m_ParentCsys = nullptr;
    m_OwnsParentCsys = 0;
}

void CThornEvent::ApplyDesc(const void* descIn)
{
    if (&m_Desc == &m_FloorDesc)
    {
        ApplyFloorHeightDesc(descIn);
        return;
    }
    if (&m_Desc == &m_MonitorCameraDesc)
    {
        ApplySetCameraDesc(descIn);
        return;
    }
    if (&m_Desc == &m_ReverbDesc)
    {
        ApplyReverbPropAnimDesc(descIn);
        return;
    }
    if (&m_Desc == &m_LightDesc)
    {
        ApplyLightEventDesc(descIn);
        return;
    }
    if (&m_Desc == &m_AudioPropDesc)
    {
        ApplyAudioPropAnimDesc(descIn);
        return;
    }
    // Fallback for types without a typed setter: common record only.
    ApplyCommonDesc(descIn);
    FinalizeDesc();
}

// Retail: 0x06f438c0
void CThornEvent::ApplyCommonDesc(const void* descIn)
{
    // The original snapshots the common record before any callback.
    ThornEventDesc incoming;
    std::memcpy(&incoming, descIn, sizeof(incoming));
    m_Desc.Type = incoming.Type;
    m_Desc.StartMs = incoming.StartMs;
    m_Desc.Flags = incoming.Flags;
    m_Desc.EventFlags = incoming.EventFlags;
    m_Desc.Field10 = incoming.Field10;
    m_Desc.UniqueID = incoming.UniqueID;
    m_Desc.DurationMs = incoming.DurationMs;
    m_Desc.PrimaryIndex = incoming.PrimaryIndex;
    m_Desc.SecondaryIndex = incoming.SecondaryIndex;
    if (m_ParamCurve != nullptr)
        m_ParamCurve->Release();
    m_ParamCurve = incoming.ParamCurve;
    if (m_ParamCurve != nullptr)
        m_ParamCurve->AddRef();
    m_PcurvePeriod = incoming.ParamCurvePeriod;
}

void CThornEvent::FinalizeDesc()
{
    // The per-type ApplyDesc tail that follows ApplyCommonDesc.
    m_Type = m_Desc.Type;
    m_StartTimeMs = m_Desc.StartMs;
    m_PrimaryIndex = m_Desc.PrimaryIndex;
    m_SecondaryIndex = m_Desc.SecondaryIndex;
    // Every per-type tail in the original sets m_EndTimeMs = DurationMs +
    // StartMs unconditionally. THORN_FLAG_USE_SCRIPT_DURATION -> -1 is the
    // Start prologue's job (ApplyEndTime), which THORN_TYPE_START_PSYS alone lacks.
    const unsigned int endBits = (unsigned int)m_StartTimeMs +
                                 (unsigned int)m_Desc.DurationMs;
    m_EndTimeMs = (int)endBits;
}

// Retail: 0x06f44bf0
void CThornEvent::ApplyUserEventDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_USER_EVENT;
    const ThornUserEventDesc* const in = static_cast<const ThornUserEventDesc*>(descIn);
    m_UserEventDesc.ExternalPayloadWord = in->Type == THORN_TYPE_USER_EVENT
        ? in->ExternalPayloadWord : 0;
    FinalizeDesc();
}

// Retail: 0x06f49d00
void CThornEvent::ApplySubtitleDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_SUBTITLE;
    // A mismatched descriptor keeps the existing subtitle id.
    const ThornSubtitleEventDesc* const in = static_cast<const ThornSubtitleEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_SUBTITLE)
        m_Strid = (int)in->Strid;
    FinalizeDesc();
}

// Retail: 0x06f484e0
void CThornEvent::ApplySubSceneDesc(const void* descIn, float startTimeValue)
{
    (void)startTimeValue;
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_START_SUB_SCENE;
    const ThornSubSceneEventDesc* const in = static_cast<const ThornSubSceneEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_START_SUB_SCENE)
        m_SubSceneStartTime = in->StartTime;
    else
        m_SubSceneStartTime = 0.0f;
    FinalizeDesc();
}

// Retail: 0x06f48050
void CThornEvent::InitializeConnectDesc(const void* descIn)
{
    // Applies the descriptor twice, both times from the original
    // input (callbacks from the first call may change it). Only the exposed
    // pointers are cleared in between; the string owners survive.
    ApplyConnectDesc(descIn);
    m_Hardpoint = nullptr;
    m_ParentHardpoint = nullptr;
    ApplyConnectDesc(descIn);
    m_Desc.UniqueID = m_UniqueID;
}

// Retail: 0x06f48190
void CThornEvent::ApplyConnectDesc(const void* descIn)
{
    // Common eleven words, force THORN_TYPE_CONNECT_HARDPOINTS, two owned strings.
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_CONNECT_HARDPOINTS;
    AdoptConnectStringStorage();
    // Clears the exposed pointers without destroying either owner.
    m_Hardpoint = nullptr;
    m_ParentHardpoint = nullptr;
    const ThornConnectEventDesc* const in = static_cast<const ThornConnectEventDesc*>(descIn);
    const bool matchingType = in->Type == THORN_TYPE_CONNECT_HARDPOINTS;
    if (matchingType)
    {
        const char* hardpointName = in->Hardpoint;
        if (hardpointName != nullptr)
            SetConnectHardpoint(hardpointName);
        // The second name is read after the first string operation.
        const char* parentHardpointName = in->ParentHardpoint;
        if (parentHardpointName != nullptr)
            SetConnectParentHardpoint(parentHardpointName);
    }
    FinalizeDesc();
}

// Retail: 0x06f477e0
void CThornEvent::ApplyAttachDesc(const void* descIn)
{
    m_AttachStorageActive = true;
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_ATTACH_ENTITY;
    m_TargetPart = nullptr;
    const ThornAttachEventDesc* const in = static_cast<const ThornAttachEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_ATTACH_ENTITY)
    {
        m_PathOffset = in->Offset;
        m_TargetType = in->TargetType;
        m_LookAtUpAxis = in->UpAxis;
        m_LookAtFrontAxis = in->FrontAxis;
        const char* targetPartName = in->TargetPart;
        if (targetPartName != nullptr)
        {
            m_AttachTargetPartStorage.Assign(targetPartName);
            m_TargetPart = m_AttachTargetPartStorage.GetPublishedData();
        }
    }
    else
    {
        std::memset(&m_PathOffset, 0, sizeof(m_PathOffset));
        m_TargetType = 0;
        m_LookAtUpAxis = THORN_AXIS_Y;
        m_LookAtFrontAxis = THORN_AXIS_NEG_Z;
    }
    FinalizeDesc();
}

// Retail: 0x06f450a0
void CThornEvent::ApplyPathAnimDesc(const void* descIn)
{
    // Common eleven words, force THORN_TYPE_PATH_ANIM, then the path payload or, on a
    // mismatch, the constructor defaults.
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_PATH_ANIM;
    const ThornPathEventDesc* const in = static_cast<const ThornPathEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_PATH_ANIM)
    {
        m_StartPercent = in->StartPercent;
        m_StopPercent = in->StopPercent;
        m_PercentDelta = in->PercentDelta;
        m_PathOffset = in->Offset;
        m_LookAtUpAxis = in->LookAtUpAxis;
        m_LookAtFrontAxis = in->LookAtFrontAxis;
    }
    else
    {
        m_StartPercent = 0.0f;
        m_StopPercent = 1.0f;
        m_PercentDelta = 1.0f;
        m_PathOffset = {0.0f, 0.0f, 0.0f};
        m_LookAtUpAxis = THORN_AXIS_Y;
        m_LookAtFrontAxis = THORN_AXIS_NEG_Z;
    }
    FinalizeDesc();
}

// Retail: 0x06f45660
void CThornEvent::ApplyLightEventDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    // The type is forced before the input is reread.
    m_Desc.Type = THORN_TYPE_LIGHT_PROP_ANIM;
    const ThornLightEventDesc* const in = static_cast<const ThornLightEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        m_LightMask = in->Mask;
        // Forward word copy; stays defined if the input aliases the
        // destination.
        unsigned char* destination = reinterpret_cast<unsigned char*>(&m_LightTarget);
        const unsigned char* source = reinterpret_cast<const unsigned char*>(&in->Target);
        for (int index = 0; index < 0x24; ++index)
        {
            unsigned int word;
            std::memcpy(&word, source + index * sizeof(word), sizeof(word));
            std::memcpy(destination + index * sizeof(word), &word, sizeof(word));
        }
    }
    else
    {
        // Only the mask is cleared; the previous target survives.
        m_LightMask = 0;
    }
    FinalizeDesc();
}

// Retail: 0x06f43af0
void CThornEvent::ApplyMotionDesc(const void* descIn)
{
    m_MotionStorageActive = true;
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_START_MOTION;
    m_Animation = nullptr;
    m_LockedBone = nullptr;
    const ThornMotionEventDesc* const in = static_cast<const ThornMotionEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_START_MOTION)
    {
        // Every scalar is stored before either string operation.
        m_Heading = in->Heading;
        Field_0x40 = in->Field40;
        m_MotionStartTime = in->StartTime;
        m_TimeScale = in->TimeScale;
        Field_0x50 = in->Field50;
        m_TransTime = in->TransTime;
        m_TransScale = in->TransScale;
        m_Weight = in->Weight;
        const char* animationName = in->Animation;
        if (animationName != nullptr)
        {
            m_MotionAnimationStorage.Assign(animationName);
            m_Animation = m_MotionAnimationStorage.GetPublishedData();
        }
        const char* boneName = in->LockedBone;
        if (boneName != nullptr)
        {
            m_MotionLockedBoneStorage.Assign(boneName);
            m_LockedBone = m_MotionLockedBoneStorage.GetPublishedData();
        }
    }
    else
    {
        m_MotionStartTime = 0.0f;
        m_TransTime = 0.0f;
        m_TimeScale = 1.0f;
        m_Weight = 1.0f;
        Field_0x40 = 0;
        m_Heading = -1.0f;
        m_TransScale = 1.0f;
        Field_0x50 = 0;
    }
    FinalizeDesc();
}

// Retail: 0x06f465f0
void CThornEvent::ApplySpatialPropAnimDesc(const void* descIn)
{
    // Pre-reset: axis-rotation angle 0, axis THORN_AXIS_Y, applied rotation 0;
    // common eleven words; forced THORN_TYPE_SPATIAL_PROP_ANIM; mask, target part
    // and target type cleared. Only an input of that type carries the payload:
    // mask, target orientation, target position, quaternion when
    // THORN_FLAG_QUAT_ORIENT is set (else derived from the orientation through the
    // math engine), angle, axis, target part and target type. The Lua loader
    // writes the same fields.
    m_AxisRotAngle = 0.0f;
    m_AxisRotApplied = 0.0f;
    m_AxisRotAxis = THORN_AXIS_Y;
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_SPATIAL_PROP_ANIM;
    m_SpatialMask = 0;
    AdoptSpatialStringStorage();
    m_TargetPart = nullptr; // Clears the pointer, not the owner.
    m_TargetType = 0;
    const ThornSpatialEventDesc* const in = static_cast<const ThornSpatialEventDesc*>(descIn);
    if (in->Type != THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        FinalizeDesc();
        return;
    }
    m_SpatialMask = in->Mask;
    const bool quaternionOrientation = (m_Desc.Flags & THORN_FLAG_QUAT_ORIENT) != 0;
    m_TargetOrient = in->Orient;
    m_TargetPos = in->Position;
    if (quaternionOrientation)
    {
        m_TargetQuat = in->Rotation;
    }
    else
    {
        // Converts the descriptor's matrix, read after the engine is acquired,
        // not the TargetOrient copy.
        SpatialMatrixToQuaternion(MathEngineCached(g_SceneEventMathEngine), m_TargetQuat,
            &in->Orient);
    }
    const char* targetPartName = in->TargetPart;
    // TargetPart was cleared before the math callback; a null name skips the
    // assignment entirely.
    if (targetPartName != nullptr)
    {
        m_SpatialTargetPartStorage.Assign(targetPartName);
        m_TargetPart = m_SpatialTargetPartStorage.GetPublishedData();
    }
    // Read only after the string call, as in the original.
    m_TargetType = in->TargetType;
    m_AxisRotAngle = in->AxisRotAngle;
    m_AxisRotAxis = in->AxisRotAxis;
    FinalizeDesc();
}

// Retail: 0x06f449b0
void CThornEvent::ApplyStartSoundDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_START_SOUND;
    // The input is reread after the common callbacks and the forced type.
    const ThornSoundEventDesc* const in = static_cast<const ThornSoundEventDesc*>(descIn);
    m_SoundStartTime = in->Type == THORN_TYPE_START_SOUND ? in->SoundStartTime : 0;
    FinalizeDesc();
}

// Retail: 0x06f44e60
void CThornEvent::ApplySetCameraDesc(const void* descIn)
{
    // Common record, force THORN_TYPE_SET_CAMERA, common tail.
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_SET_CAMERA;
    FinalizeDesc();
}

// Retail: 0x06f46060
void CThornEvent::ApplyCameraPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_CAMERA_PROP_ANIM;
    // The input type is read after the common curve callbacks.
    const ThornCameraEventDesc* const in = static_cast<const ThornCameraEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_CAMERA_PROP_ANIM)
    {
        m_CamMask = in->Mask;
        for (int index = 0; index < 4; ++index)
            m_CamTarget[index] = in->Target[index];
    }
    else
        m_CamMask = 0; // The four target words are kept on a mismatch.
    FinalizeDesc();
}

void CThornEvent::ApplyStartPsysDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_START_PSYS;
    FinalizeDesc();
}

// Retail: 0x06f48920
void CThornEvent::ApplyPsysPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_PSYS_PROP_ANIM;
    // The input is reread after the common callbacks and the forced type.
    const ThornPsysPropEventDesc* const in = static_cast<const ThornPsysPropEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        m_PsysMask = in->Mask;
        // A raw word move, as in the original.
        BitCopy(m_SparamTarget, in->Sparam);
    }
    else
    {
        m_PsysMask = 0;
        m_SparamTarget = 0.0f;
    }
    FinalizeDesc();
}

// Retail: 0x06f48cc0
void CThornEvent::ApplyFogPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_FOG_PROP_ANIM;
    // The input type is read after the common curve callbacks.
    const ThornFogEventDesc* const in = static_cast<const ThornFogEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_FOG_PROP_ANIM)
    {
        m_FogMask = in->Mask;
        // Forward DWORD copy, flag bytes and padding included.
        for (int index = 0; index < 8; ++index)
        {
            unsigned int word;
            std::memcpy(&word, reinterpret_cast<const unsigned char*>(&in->Target) + index * 4, sizeof(word));
            std::memcpy(reinterpret_cast<unsigned char*>(&m_FogTarget) + index * 4, &word, sizeof(word));
        }
    }
    else
        m_FogMask = 0;
    FinalizeDesc();
}

// Retail: 0x06f49150
void CThornEvent::ApplyReverbPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_REVERB_PROP_ANIM;
    // Type reread after the callbacks; the four target words are copied raw.
    const ThornReverbEventDesc* const in = static_cast<const ThornReverbEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_REVERB_PROP_ANIM)
    {
        m_ReverbMask = in->Mask;
        m_ReverbTarget = in->Target;
    }
    else
        m_ReverbMask = 0;
    FinalizeDesc();
}

// Retail: 0x06f47280
void CThornEvent::ApplyAudioPropAnimDesc(const void* descIn)
{
    // Defaults, written before the common curve callbacks.
    m_AudioTarget.Ain = AUDIO_DEFAULT_CONE_ANGLE;
    m_AudioTarget.Aout = AUDIO_DEFAULT_CONE_ANGLE;
    m_AudioTarget.Attenuation = 0.0f;
    m_AudioTarget.Pan = 0.0f;
    m_AudioTarget.Dmin = AUDIO_DEFAULT_DMIN;
    m_AudioTarget.Dmax = AUDIO_DEFAULT_DMAX;
    m_AudioTarget.Atout = 0.0f;
    m_AudioTarget.Rmix = 0.0f;
    ApplyCommonDesc(descIn);
    m_Desc.Type = THORN_TYPE_AUDIO_PROP_ANIM;
    // Type reread after the callbacks; a mismatch clears only the mask.
    const ThornAudioPropEventDesc* const in = static_cast<const ThornAudioPropEventDesc*>(descIn);
    if (in->Type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        m_AudioMask = in->Mask;
        // Forward DWORD copy; defined for overlapping input.
        for (int index = 0; index < 8; ++index)
        {
            unsigned int word;
            std::memcpy(&word, reinterpret_cast<const unsigned char*>(&in->Target) + index * 4, sizeof(word));
            std::memcpy(reinterpret_cast<unsigned char*>(&m_AudioTarget) + index * 4, &word, sizeof(word));
        }
    }
    else
        m_AudioMask = 0;
    FinalizeDesc();
}

// Retail: 0x06f47230
void CThornEvent::ReleaseAudioOwnedState()
{
    // Releases m_ParamCurve before the common event cleanup.
    if (m_ParamCurve != nullptr)
    {
        m_ParamCurve->Release();
        m_ParamCurve = nullptr;
    }
}

// Retail: 0x06f46010
void CThornEvent::ReleaseCameraOwnedState()
{
    // Releases m_ParamCurve, then runs the common event cleanup.
    if (m_ParamCurve != nullptr)
    {
        m_ParamCurve->Release();
        m_ParamCurve = nullptr;
    }
}

// Retail: 0x06f46550
void CThornEvent::ReleaseSpatialOwnedState()
{
    // Releases m_ParamCurve, then frees the target-part string and clears its
    // storage.
    AdoptSpatialStringStorage();
    try
    {
        if (m_ParamCurve != nullptr)
        {
            m_ParamCurve->Release();
        }
    }
    catch (...)
    {
        // As in the original, the string is also freed if the curve Release throws.
        m_SpatialTargetPartStorage.Reset();
        throw;
    }
    m_SpatialTargetPartStorage.Reset();
    // As in the original, m_TargetPart is left stale; nothing reads it afterwards.
}

void CThornEvent::ReleaseAttachOwnedState()
{
    try
    {
        if (m_ParamCurve != nullptr)
            m_ParamCurve->Release();
    }
    catch (...)
    {
        // As in the original, the string is also freed if the curve Release throws.
        m_AttachTargetPartStorage.Reset();
        throw;
    }
    m_AttachTargetPartStorage.Reset();
}

// Retail: 0x06f43ec0
void CThornEvent::ReleaseIkOwnedState()
{
    // Leaves the exposed descriptor pointers set.
    m_IkTargetPartStorage.Reset();
    m_IkEndEffectorStorage.Reset();
}

// Retail: 0x06f43a70
void CThornEvent::ReleaseMotionOwnedState()
{
    // Locked bone, animation, then common base; no curve Release.
    m_MotionLockedBoneStorage.Reset();
    m_MotionAnimationStorage.Reset();
}

// Helpers local to this file.
namespace
{
    int GetIkDescriptorType(const ThornStartIkDesc* descriptor)
    {
        return descriptor->Type;
    }
} // namespace

template <typename FDescriptorType>
void CThornEvent::ApplyIkPayload(const FDescriptorType* descriptor)
{
    m_Desc.Type = THORN_TYPE_START_IK;
    m_IkStorageActive = true;
    // Cleared before the type gate and either string assignment.
    m_EndEffector = nullptr;
    m_TargetPart = nullptr;
    if (GetIkDescriptorType(descriptor) == THORN_TYPE_START_IK)
    {
        m_CountToRoot = descriptor->CountToRoot;
        m_LookAtUpAxis = descriptor->LookAtUpAxis;
        m_LookAtFrontAxis = descriptor->LookAtFrontAxis;
        CopyPoseWordsForward(&m_Damping, &descriptor->Damping, 1);
        m_PointAtFlag = descriptor->PointAt;
        m_MoveTo = descriptor->MoveTo;
        CopyPoseWordsForward(&m_TransitionDuration, &descriptor->TransitionDuration, 1);
        if (descriptor->EndEffector != nullptr)
        {
            m_IkEndEffectorStorage.Assign(descriptor->EndEffector);
            m_EndEffector = m_IkEndEffectorStorage.GetPublishedData();
        }
        if (descriptor->TargetPart != nullptr)
        {
            m_IkTargetPartStorage.Assign(descriptor->TargetPart);
            m_TargetPart = m_IkTargetPartStorage.GetPublishedData();
        }
        m_TargetType = descriptor->TargetType;
    }
    else
    {
        m_CountToRoot = 0;
        m_LookAtUpAxis = THORN_AXIS_Y;
        m_LookAtFrontAxis = THORN_AXIS_NEG_Z;
        m_Damping = 1.0f;
        m_PointAtFlag = 0;
        m_MoveTo = 0;
        m_TransitionDuration = 1.0f;
        m_TargetType = 0;
    }
    FinalizeDesc();
}

// Retail: 0x06f43f40
void CThornEvent::ApplyStartIkDesc(const void* descIn)
{
    // ThornStartIkDesc has Key before CountToRoot; ThornIkEventDesc (the Lua
    // parser's) has none. The payload is read after the common callback.
    const ThornStartIkDesc* descriptor = static_cast<const ThornStartIkDesc*>(descIn);
    ApplyCommonDesc(descriptor);
    ApplyIkPayload(descriptor);
}

// Retail: 0x06f4a4b0
ThornPathEventDesc* CThornEvent::GetPathEventDesc(CThornEvent* event)
{
    // The live PATH descriptor.
    return event != nullptr ? &event->m_PathDesc : nullptr;
}

// m_SceneUpAxis and m_SceneFrontAxis point at the scene's axis fields; the parent frame is borrowed.
void CThornEvent::BindSceneAxes(ThornCsys* parentCsys, const unsigned int* upAxis, const unsigned int* frontAxis)
{
    m_ParentCsys = parentCsys;
    m_OwnsParentCsys = 0;
    m_SceneUpAxis = upAxis;
    m_SceneFrontAxis = frontAxis;
}

char* CThornEvent::PublishSpatialTargetPart(const char* source)
{
    m_SpatialTargetPartStorage.Assign(source);
    return m_SpatialTargetPartStorage.GetPublishedData();
}

char* CThornEvent::PublishAttachTargetPart(const char* source)
{
    m_AttachTargetPartStorage.Assign(source);
    return m_AttachTargetPartStorage.GetPublishedData();
}

char* CThornEvent::PublishIkEndEffector(const char* source)
{
    m_IkEndEffectorStorage.Assign(source);
    return m_IkEndEffectorStorage.GetPublishedData();
}

char* CThornEvent::PublishIkTargetPart(const char* source)
{
    m_IkTargetPartStorage.Assign(source);
    return m_IkTargetPartStorage.GetPublishedData();
}

char* CThornEvent::PublishMotionAnimation(const char* source)
{
    m_MotionAnimationStorage.Assign(source);
    return m_MotionAnimationStorage.GetPublishedData();
}

char* CThornEvent::PublishMotionLockedBone(const char* source)
{
    m_MotionLockedBoneStorage.Assign(source);
    return m_MotionLockedBoneStorage.GetPublishedData();
}

void CThornEvent::PublishFloorTargetPart(const char* name)
{
    m_FloorTargetPartStorage.Assign(name);
    m_TargetPart = m_FloorTargetPartStorage.GetPublishedData();
}

// Retail: 0x06f4a470
void* CThornEvent::GetDesc()
{
    if (&m_Desc == &m_PathDesc)
        return GetPathEventDesc(this);
    if (&m_Desc == &m_FloorDesc)
        return &m_FloorDesc;
    if (&m_Desc == &m_MonitorCameraDesc)
        return &m_MonitorCameraDesc;
    // Live descriptor, even if Type has changed since.
    if (&m_Desc == &m_CameraDesc)
        return &m_CameraDesc;
    if (&m_Desc == &m_ReverbDesc)
        return &m_ReverbDesc;
    if (&m_Desc == &m_LightDesc)
        return &m_LightDesc;
    if (&m_Desc == &m_AudioPropDesc)
        return &m_AudioPropDesc;
    if (m_Type == THORN_TYPE_START_SUB_SCENE)
    {
        static_cast<ThornEventDesc&>(m_SubSceneDesc) = m_Desc;
        m_SubSceneDesc.StartTime = m_SubSceneStartTime;
        return &m_SubSceneDesc;
    }
    if (m_Type == THORN_TYPE_ATTACH_ENTITY)
    {
        PackAttachDesc();
        return &m_AttachDesc;
    }
    if (m_Type == THORN_TYPE_USER_EVENT)
    {
        return &m_UserEventDesc;
    }
    if (m_Type == THORN_TYPE_START_SOUND)
    {
        PackSoundDesc();
        return &m_SoundDesc;
    }
    // For START_MOTION the original's descriptor continues past the common eleven words
    // (the ApplyMotionDesc layout); hand out the packed copy.
    if (m_Type == THORN_TYPE_START_MOTION)
    {
        PackMotionDesc();
        return &m_MotionDesc;
    }
    // START_IK's descriptor continues the same way (the ApplyStartIkDesc layout).
    if (m_Type == THORN_TYPE_START_IK)
    {
        PackIkDesc();
        return &m_IkDesc;
    }
    // CONNECT_HARDPOINTS' descriptor continues with the two hardpoint names.
    if (m_Type == THORN_TYPE_CONNECT_HARDPOINTS)
    {
        PackConnectDesc();
        return &m_ConnectDesc;
    }
    if (m_Type == THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        static_cast<ThornEventDesc&>(m_SpatialDesc) = m_Desc;
        m_SpatialDesc.Mask = m_SpatialMask;
        m_SpatialDesc.Orient = m_TargetOrient;
        m_SpatialDesc.Position = m_TargetPos;
        m_SpatialDesc.Rotation = m_TargetQuat;
        m_SpatialDesc.AxisRotAngle = m_AxisRotAngle;
        m_SpatialDesc.AxisRotAxis = m_AxisRotAxis;
        m_SpatialDesc.TargetPart = m_TargetPart;
        m_SpatialDesc.TargetType = m_TargetType;
        return &m_SpatialDesc;
    }
    if (m_Type == THORN_TYPE_REVERB_PROP_ANIM)
        return &m_ReverbDesc;
    if (m_Type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        return &m_AudioPropDesc;
    }
    if (m_Type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        // The live 13-word packet, not repacked.
        return &m_PsysPropDesc;
    }
    if (m_Type == THORN_TYPE_FOG_PROP_ANIM)
    {
        return &m_FogDesc;
    }
    if (m_Type == THORN_TYPE_SUBTITLE)
    {
        static_cast<ThornEventDesc&>(m_SubtitleDesc) = m_Desc;
        m_SubtitleDesc.Strid = (unsigned int)m_Strid;
        return &m_SubtitleDesc;
    }
    return &m_Desc;
}

void CThornEvent::PackAttachDesc()
{
    static_cast<ThornEventDesc&>(m_AttachDesc) = m_Desc;
    m_AttachDesc.Offset = m_PathOffset;
    m_AttachDesc.TargetType = m_TargetType;
    m_AttachDesc.UpAxis = m_LookAtUpAxis;
    m_AttachDesc.FrontAxis = m_LookAtFrontAxis;
    m_AttachDesc.TargetPart = m_TargetPart;
}

void CThornEvent::PackSoundDesc()
{
    static_cast<ThornEventDesc&>(m_SoundDesc) = m_Desc;
    m_SoundDesc.SoundStartTime = m_SoundStartTime;
}

void CThornEvent::PackConnectDesc()
{
    // The common words, then the hardpoint and parent hardpoint name pointers themselves
    // (not copies).
    static_cast<ThornEventDesc&>(m_ConnectDesc) = m_Desc;
    m_ConnectDesc.Hardpoint = m_Hardpoint;
    m_ConnectDesc.ParentHardpoint = m_ParentHardpoint;
}

void CThornEvent::PackIkDesc()
{
    // The ApplyStartIkDesc layout (ThornStartIkDesc): the common words, then the event's own
    // address as Key, count to root, up and front axes, damping, point-at, move-to,
    // transition duration, the two name strings (null without a name) and the target type.
    static_cast<ThornEventDesc&>(m_IkDesc) = m_Desc;
    m_IkDesc.Key = this;
    m_IkDesc.CountToRoot = m_CountToRoot;
    m_IkDesc.LookAtUpAxis = m_LookAtUpAxis;
    m_IkDesc.LookAtFrontAxis = m_LookAtFrontAxis;
    m_IkDesc.Damping = m_Damping;
    m_IkDesc.PointAt = m_PointAtFlag;
    m_IkDesc.MoveTo = m_MoveTo;
    m_IkDesc.TransitionDuration = m_TransitionDuration;
    m_IkDesc.EndEffector = m_EndEffector;
    m_IkDesc.TargetPart = m_TargetPart;
    m_IkDesc.TargetType = m_TargetType;
}

void CThornEvent::PackMotionDesc()
{
    // The ApplyMotionDesc layout (ThornMotionEventDesc): the common words, then start time,
    // trans time, time scale, weight, animation, Field40, heading, locked bone, trans scale
    // and Field50.
    static_cast<ThornEventDesc&>(m_MotionDesc) = m_Desc;
    m_MotionDesc.StartTime = m_MotionStartTime;
    m_MotionDesc.TransTime = m_TransTime;
    m_MotionDesc.TimeScale = m_TimeScale;
    m_MotionDesc.Weight = m_Weight;
    m_MotionDesc.Animation = m_Animation;
    // Field40 and Field50: meaning unknown, copied through.
    m_MotionDesc.Field40 = Field_0x40;
    m_MotionDesc.Heading = m_Heading;
    m_MotionDesc.LockedBone = m_LockedBone;
    m_MotionDesc.TransScale = m_TransScale;
    m_MotionDesc.Field50 = Field_0x50;
}
