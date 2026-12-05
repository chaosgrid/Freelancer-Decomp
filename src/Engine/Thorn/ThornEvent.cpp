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
#include "Port/BitCast.h"

// Helpers local to this file.
namespace
{
    unsigned int g_NextEventID = 0; // DAT_06f61e24: module lifetime, wrapping counter.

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
    // Retail's inline max_size/_Xlen check. Allocation is plain new[], not
    // the VC6 reference-counted std::string buffer.
    if (sourceLength > 0xfffffffd)
        throw std::length_error("Thorn descriptor string too long");
    if (sourceLength == 0)
    {
        Reset();
        return false;
    }

    if (m_Capacity > 31 || m_Capacity < sourceLength)
    {
        // Retail frees the old buffer before growing (trim=true), leaving an
        // aliased source dangling; here it stays alive until copied.
        std::unique_ptr<char[]> aliasedData;
        const UINT_PTR sourceAddress = reinterpret_cast<UINT_PTR>(source);
        const UINT_PTR dataAddress = reinterpret_cast<UINT_PTR>(m_Data.get());
        if (m_Data && sourceAddress >= dataAddress && sourceAddress - dataAddress <= m_Length)
            aliasedData = std::move(m_Data);
        Reset();
        size_t newCapacity = sourceLength | 31;
        if (newCapacity > 0xfffffffd)
            newCapacity = sourceLength;
        try
        {
            m_Data.reset(new char[newCapacity + 1]);
        }
        catch (const std::bad_alloc&)
        {
            // The CRT's _Copy retries with the exact length. Its new-handler/COW
            // exception behaviour is not reproduced.
            newCapacity = sourceLength;
            m_Data.reset(new char[newCapacity + 1]);
        }
        m_Capacity = newCapacity;
        std::memcpy(m_Data.get(), source, sourceLength);
    }
    else
    {
        // Own-buffer substrings move toward the start, like retail's forward
        // REP copy.
        std::memmove(m_Data.get(), source, sourceLength);
    }
    m_Length = sourceLength;
    m_Data[m_Length] = '\0';
    return true;
}

char* ThornConnectString::GetPublishedData()
{
    // Owner data, or a static empty string (retail: the CRT's shared empty byte).
    static char empty[1] = {'\0'};
    return m_Data ? m_Data.get() : empty;
}

void ThornConnectString::Reset()
{
    m_Data.reset();
    m_Length = 0;
    m_Capacity = 0;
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

void CThornEvent::ApplyFloorHeightDesc(const void* descIn)
{
    AdoptFloorStringStorage();
    ApplyCommonDesc(descIn);
    // Common descriptor, forced type, cleared target, then the incoming type
    // is reread.
    m_Desc.type = THORN_TYPE_FLOOR_HEIGHT_ANIM;
    m_TargetPart = nullptr;
    m_TargetType = 0;
    const ThornFloorEventDesc* const in = static_cast<const ThornFloorEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_FLOOR_HEIGHT_ANIM)
    {
        m_FloorTarget = in->floorHeight;
        SetFloorTargetPart(in->targetPart);
        m_TargetType = in->targetType;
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
        // Retail's unwind also frees the string if the curve Release throws.
        m_FloorTargetPartStorage.Reset();
        throw;
    }
    m_FloorTargetPartStorage.Reset();
}

CThornEvent::CThornEvent(int descriptorStorageType)
    : m_ParentCsys(nullptr), m_OwnsParentCsys(0), m_SceneUpAxis(nullptr), m_SceneFrontAxis(nullptr), m_StartTimeMs(0), m_UniqueID((int)g_NextEventID++), m_Type(0), m_PrimaryIndex(-1), m_SecondaryIndex(-1),
      m_EndTimeMs(-1), m_Unused20(0), m_FloorEventOwner(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM), m_NativeEventType(descriptorStorageType), m_UserEventDesc{}, m_FogDesc{}, m_PsysPropDesc{}, m_AudioPropDesc{}, m_LightDesc{}, m_ReverbDesc{}, m_CameraDesc{}, m_SetCameraDesc{}, m_FloorDesc{}, m_PathDesc{},
      m_ParamCurve(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? m_FogDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? m_PsysPropDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? m_AudioPropDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? m_LightDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? m_ReverbDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? m_CameraDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_SetCameraDesc.paramCurve : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? m_FloorDesc.common.paramCurve : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? m_PathDesc.common.paramCurve : m_UserEventDesc.common.paramCurve),
      m_Desc(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? m_FogDesc.common : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? m_PsysPropDesc.common : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? m_AudioPropDesc.common : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? m_LightDesc.common : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? m_ReverbDesc.common : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? m_CameraDesc.common : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_SetCameraDesc : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? m_FloorDesc.common : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? m_PathDesc.common : m_UserEventDesc.common),
      m_PcurvePeriod(descriptorStorageType == THORN_TYPE_FOG_PROP_ANIM
          ? m_FogDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_PSYS_PROP_ANIM
              ? m_PsysPropDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_AUDIO_PROP_ANIM
                  ? m_AudioPropDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_LIGHT_PROP_ANIM
                      ? m_LightDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_REVERB_PROP_ANIM
                          ? m_ReverbDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_CAMERA_PROP_ANIM
                              ? m_CameraDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_SET_CAMERA
                                  ? m_SetCameraDesc.paramCurvePeriod : descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM
                                      ? m_FloorDesc.common.paramCurvePeriod : descriptorStorageType == THORN_TYPE_PATH_ANIM
                                          ? m_PathDesc.common.paramCurvePeriod : m_UserEventDesc.common.paramCurvePeriod), m_SpatialMask(0),
      m_AxisRotAngle(0.0f), m_AxisRotAxis(THORN_AXIS_Y), m_AxisRotApplied(0.0f), m_SpatialWrapLast(0.0f),
      m_HasTargetPos(false),
      m_HasTargetOrient(false), m_Captured(false), m_UserEventString(nullptr), m_CamMask(m_CameraDesc.mask), m_CamTarget(m_CameraDesc.target), m_LightMask(m_LightDesc.mask), m_LightTarget(m_LightDesc.target),
      m_StartPercent(m_PathDesc.startPercent), m_StopPercent(m_PathDesc.stopPercent),
      m_PercentDelta(m_PathDesc.percentDelta), m_PathOffset(m_PathDesc.offset), m_Animation(nullptr),
      m_LockedBone(nullptr), m_TransTime(0.0f), m_TimeScale(1.0f), m_Weight(1.0f), m_Heading(0.0f),
      m_TransScale(1.0f), m_MotionStartTime(0.0f), Field_0x40(0), Field_0x50(0), m_SubSceneStartTime(0.0f), m_Hardpoint(nullptr),
      m_ParentHardpoint(nullptr), m_EndEffector(nullptr), m_LegacyTargetPart(nullptr),
      m_TargetPart(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM ? m_FloorDesc.targetPart : m_LegacyTargetPart),
      m_LegacyTargetType(0), m_TargetType(descriptorStorageType == THORN_TYPE_FLOOR_HEIGHT_ANIM ? m_FloorDesc.targetType : m_LegacyTargetType),
      m_LookAtUpAxis(m_PathDesc.lookAtUpAxis), m_LookAtFrontAxis(m_PathDesc.lookAtFrontAxis),
      m_PointAtFlag(0), m_MoveTo(0), m_IkID(0),
      m_CountToRoot(0),
      m_Damping(descriptorStorageType == THORN_TYPE_START_IK ? 1.0f : 0.0f),
      m_TransitionDuration(descriptorStorageType == THORN_TYPE_START_IK ? 1.0f : 0.0f), m_SparamTarget(m_PsysPropDesc.sparam), m_SparamCapture(0.0f), m_PsysMask(m_PsysPropDesc.mask),
      m_AudioMask(m_AudioPropDesc.mask), m_AudioTarget(m_AudioPropDesc.target), m_AudioCapture{}, m_FogMask(m_FogDesc.mask), m_FogTarget(m_FogDesc.target), m_FogCaptureOn(0), m_FogCaptureStart(0.0f), m_FogCaptureEnd(0.0f),
      m_FogCaptureDensity(0.0f), m_ReverbMask(m_ReverbDesc.mask), m_ReverbTarget(m_ReverbDesc.target), m_FloorTarget(m_FloorDesc.floorHeight), m_FloorCapture(0.0f),
      m_FloorWrapLast(0.0f), m_Strid(0),
      m_SoundStartTime(0)
{
    m_IkStorageActive = m_NativeEventType == THORN_TYPE_START_IK;
    m_UserEventDesc.externalPayloadWord = 0;
    std::memset(&m_Desc, 0, sizeof(m_Desc));
    m_Desc.uniqueID = -1;
    m_Desc.primaryIndex = -1;
    m_Desc.secondaryIndex = -1;
    m_Desc.paramCurvePeriod = -1;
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
    // Retail audio defaults, written into the descriptor packet.
    m_AudioTarget.dmin = 50.0f;
    m_AudioTarget.dmax = 1000.0f;
    m_AudioTarget.ain = 0x168;
    m_AudioTarget.aout = 0x168;
    std::memset(&m_FogTarget, 0, sizeof(m_FogTarget));
    std::memset(m_FogCaptureColor, 0, sizeof(m_FogCaptureColor));
    std::memset(&m_FogCapturePacked, 0, sizeof(m_FogCapturePacked));
    // Deviation: retail (FUN_06f49070) leaves the four reverb target words
    // unwritten on a type mismatch; here they are zeroed.
    std::memset(m_ReverbCapture, 0, sizeof(m_ReverbCapture));
}

// Descriptor callbacks run inside construction, before the event joins MASTER.
// If they throw, C++ unwinds the delegated constructor and the storage; retail's
// per-type constructor unwind paths are not reproduced exactly.
CThornEvent::CThornEvent(int type, const void* desc)
    : CThornEvent(type)
{
    CThornEvent* event = this;
    struct ConstructorUnwindStage
    {
        CThornEvent* event;
        bool clearCurveOnFailure;
        bool completed;

        ~ConstructorUnwindStage()
        {
            // Retail's typed constructor unwind destroys only the common base.
            // This runs before the delegated destructor.
            if (!completed && clearCurveOnFailure)
                event->m_ParamCurve = nullptr;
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
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_REVERB_PROP_ANIM)
    {
        event->ApplyReverbPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        event->ApplyPsysPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_FOG_PROP_ANIM)
    {
        event->ApplyFogPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        event->ApplyAudioPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SET_CAMERA)
    {
        event->ApplySetCameraDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_CAMERA_PROP_ANIM)
    {
        event->ApplyCameraPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_SUB_SCENE)
    {
        const float startTimeValue = static_cast<const ThornSubSceneEventDesc*>(desc)->startTime;
        event->ApplySubSceneDesc(desc, startTimeValue);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SUBTITLE)
    {
        event->ApplySubtitleDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_USER_EVENT)
    {
        event->m_UserDescriptorOwner = true;
        event->ApplyUserEventDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_ATTACH_ENTITY)
    {
        event->ApplyAttachDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_CONNECT_HARDPOINTS)
        event->InitializeConnectDesc(desc);
    else if (type == THORN_TYPE_PATH_ANIM)
    {
        event->ApplyPathAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        event->ApplySpatialPropAnimDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_MOTION)
    {
        event->ApplyMotionDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_IK)
    {
        event->ApplyStartIkDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_PSYS)
    {
        event->ApplyStartPsysDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_START_SOUND)
    {
        event->ApplyStartSoundDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else if (type == THORN_TYPE_FLOOR_HEIGHT_ANIM)
    {
        event->ApplyFloorHeightDesc(desc);
        event->m_Desc.uniqueID = event->m_UniqueID;
    }
    else
        event->ApplyDesc(desc);

    constructorUnwind.completed = true;
}

void CThornEvent::DestroyNative(CThornEvent*& event)
{
    if (event == nullptr)
        return;
    // Retail's typed deleting destructors (FUN_06f43a50/FUN_06f43ea0, ...) map
    // to the one destructor, which picks the type-specific string cleanup.
    delete event;
    event = nullptr;
}

CThornEvent::~CThornEvent() noexcept(false)
{
    struct CommonCleanupStage
    {
        CThornEvent* event;
        ~CommonCleanupStage() { event->m_ParentCsys = nullptr; }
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
        // FUN_06f43ec0: target string, end-effector string, then common base.
        // The IK class never releases the copied curve.
        ReleaseIkOwnedState();
        m_ParentCsys = nullptr;
        return;
    }
    if (&m_Desc == &m_FloorDesc.common)
    {
        // FUN_06f494e0: curve Release, string teardown, then parent clear.
        ReleaseFloorOwnedState();
        m_ParentCsys = nullptr;
        return;
    }
    if (&m_Desc == &m_SetCameraDesc)
    {
        // FUN_06f44e30 -> 06f44e50 -> 06f439a0: clears the borrowed parent; no
        // curve Release.
        m_ParentCsys = nullptr;
        m_ParamCurve = nullptr;
        return;
    }
    if (m_UserDescriptorOwner)
    {
        // FUN_06f44be0 -> 06f439a0: clears the borrowed parent. USER never
        // releases its copied curve, even on constructor failure.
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
    else if (&m_Desc == &m_CameraDesc.common || cleanupType == THORN_TYPE_CAMERA_PROP_ANIM)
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
    if (&m_Desc == &m_FloorDesc.common)
    {
        ApplyFloorHeightDesc(descIn);
        return;
    }
    if (&m_Desc == &m_SetCameraDesc)
    {
        ApplySetCameraDesc(descIn);
        return;
    }
    if (&m_Desc == &m_ReverbDesc.common)
    {
        ApplyReverbPropAnimDesc(descIn);
        return;
    }
    if (&m_Desc == &m_LightDesc.common)
    {
        ApplyLightEventDesc(descIn);
        return;
    }
    if (&m_Desc == &m_AudioPropDesc.common)
    {
        ApplyAudioPropAnimDesc(descIn);
        return;
    }
    // Fallback for types without a typed setter: common record only.
    ApplyCommonDesc(descIn);
    FinalizeDesc();
}

void CThornEvent::ApplyCommonDesc(const void* descIn)
{
    // FUN_06f438c0. Retail snapshots the common record before any callback.
    ThornEventDesc incoming;
    std::memcpy(&incoming, descIn, sizeof(incoming));
    m_Desc.type = incoming.type;
    m_Desc.startMs = incoming.startMs;
    m_Desc.flags = incoming.flags;
    m_Desc.eventFlags = incoming.eventFlags;
    m_Desc.field10 = incoming.field10;
    m_Desc.uniqueID = incoming.uniqueID;
    m_Desc.durationMs = incoming.durationMs;
    m_Desc.primaryIndex = incoming.primaryIndex;
    m_Desc.secondaryIndex = incoming.secondaryIndex;
    if (m_ParamCurve != nullptr)
        m_ParamCurve->Release();
    m_ParamCurve = incoming.paramCurve;
    if (m_ParamCurve != nullptr)
        m_ParamCurve->AddRef();
    m_PcurvePeriod = incoming.paramCurvePeriod;
}

void CThornEvent::FinalizeDesc()
{
    // The per-type ApplyDesc tail that follows FUN_06f438c0.
    m_Type = m_Desc.type;
    m_StartTimeMs = m_Desc.startMs;
    m_PrimaryIndex = m_Desc.primaryIndex;
    m_SecondaryIndex = m_Desc.secondaryIndex;
    // Every retail tail (FUN_06f465f0, FUN_06f48700, ...) sets +0x1c =
    // DurationMs + startMs unconditionally. USE_SCRIPT_DURATION -> -1 is the
    // Start prologue's job (ApplyEndTime), which START_PSYS alone lacks.
    const unsigned int endBits = (unsigned int)m_StartTimeMs +
                                 (unsigned int)m_Desc.durationMs;
    m_EndTimeMs = (int)endBits;
}

void CThornEvent::ApplyUserEventDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_USER_EVENT;
    const ThornUserEventDesc* const in = static_cast<const ThornUserEventDesc*>(descIn);
    m_UserEventDesc.externalPayloadWord = in->common.type == THORN_TYPE_USER_EVENT
        ? in->externalPayloadWord : 0;
    FinalizeDesc();
}

void CThornEvent::ApplySubtitleDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_SUBTITLE;
    // FUN_06f49d00: a mismatched descriptor keeps the existing subtitle id.
    const ThornSubtitleEventDesc* const in = static_cast<const ThornSubtitleEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_SUBTITLE)
        m_Strid = (int)in->strid;
    FinalizeDesc();
}

void CThornEvent::ApplySubSceneDesc(const void* descIn, float startTimeValue)
{
    (void)startTimeValue;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_START_SUB_SCENE;
    const ThornSubSceneEventDesc* const in = static_cast<const ThornSubSceneEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_START_SUB_SCENE)
        m_SubSceneStartTime = in->startTime;
    else
        m_SubSceneStartTime = 0.0f;
    FinalizeDesc();
}

void CThornEvent::InitializeConnectDesc(const void* descIn)
{
    // FUN_06f48050 applies the descriptor twice, both times from the original
    // input (callbacks from the first call may change it). Only the exposed
    // pointers are cleared in between; the string owners survive.
    ApplyConnectDesc(descIn);
    m_Hardpoint = nullptr;
    m_ParentHardpoint = nullptr;
    ApplyConnectDesc(descIn);
    m_Desc.uniqueID = m_UniqueID;
}

void CThornEvent::ApplyConnectDesc(const void* descIn)
{
    // FUN_06f48190: common eleven words, force CONNECT, two owned strings.
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_CONNECT_HARDPOINTS;
    AdoptConnectStringStorage();
    // Clears the exposed pointers without destroying either owner.
    m_Hardpoint = nullptr;
    m_ParentHardpoint = nullptr;
    const ThornConnectEventDesc* const in = static_cast<const ThornConnectEventDesc*>(descIn);
    const bool matchingType = in->common.type == THORN_TYPE_CONNECT_HARDPOINTS;
    if (matchingType)
    {
        const char* hardpointName = in->hardpoint;
        if (hardpointName != nullptr)
            SetConnectHardpoint(hardpointName);
        // The second name is read after the first string operation.
        const char* parentHardpointName = in->parentHardpoint;
        if (parentHardpointName != nullptr)
            SetConnectParentHardpoint(parentHardpointName);
    }
    FinalizeDesc();
}

void CThornEvent::ApplyAttachDesc(const void* descIn)
{
    m_AttachStorageActive = true;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_ATTACH_ENTITY;
    m_TargetPart = nullptr;
    const ThornAttachEventDesc* const in = static_cast<const ThornAttachEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_ATTACH_ENTITY)
    {
        m_PathOffset = in->offset;
        m_TargetType = in->targetType;
        m_LookAtUpAxis = in->upAxis;
        m_LookAtFrontAxis = in->frontAxis;
        const char* targetPartName = in->targetPart;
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

void CThornEvent::ApplyPathAnimDesc(const void* descIn)
{
    // FUN_06f450a0: common eleven words, force type 6, then dwords 11..18
    // (floats copied as raw bits) or, on a mismatch, the constructor defaults.
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_PATH_ANIM;
    const ThornPathEventDesc* const in = static_cast<const ThornPathEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_PATH_ANIM)
    {
        m_StartPercent = in->startPercent;
        m_StopPercent = in->stopPercent;
        m_PercentDelta = in->percentDelta;
        m_PathOffset = in->offset;
        m_LookAtUpAxis = in->lookAtUpAxis;
        m_LookAtFrontAxis = in->lookAtFrontAxis;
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

void CThornEvent::ApplyLightEventDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    // The type is forced before the input is reread.
    m_Desc.type = THORN_TYPE_LIGHT_PROP_ANIM;
    const ThornLightEventDesc* const in = static_cast<const ThornLightEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_LIGHT_PROP_ANIM)
    {
        m_LightMask = in->mask;
        // Forward DWORD copy (REP MOVSD); stays defined if the input aliases
        // the destination.
        unsigned char* destination = reinterpret_cast<unsigned char*>(&m_LightTarget);
        const unsigned char* source = reinterpret_cast<const unsigned char*>(&in->target);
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

void CThornEvent::ApplyMotionDesc(const void* descIn)
{
    // FUN_06f43af0.
    m_MotionStorageActive = true;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_START_MOTION;
    m_Animation = nullptr;
    m_LockedBone = nullptr;
    const ThornMotionEventDesc* const in = static_cast<const ThornMotionEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_START_MOTION)
    {
        // Every scalar is stored before either string operation.
        m_Heading = in->heading;
        Field_0x40 = in->field40;
        m_MotionStartTime = in->startTime;
        m_TimeScale = in->timeScale;
        Field_0x50 = in->field50;
        m_TransTime = in->transTime;
        m_TransScale = in->transScale;
        m_Weight = in->weight;
        const char* animationName = in->animation;
        if (animationName != nullptr)
        {
            m_MotionAnimationStorage.Assign(animationName);
            m_Animation = m_MotionAnimationStorage.GetPublishedData();
        }
        const char* boneName = in->lockedBone;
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

void CThornEvent::ApplySpatialPropAnimDesc(const void* descIn)
{
    // FUN_06f465f0. Pre-reset: +0x98 axis-rot angle = 0, +0x9c axis id = 1,
    // +0x104 applied rotation = 0; common eleven words; forced type 7; +0x54
    // mask, +0xa0 target-part c_str and +0xa4 target type cleared. Only an
    // input type 7 carries the payload: Desc[11] mask, Desc[12..20] target
    // orientation (+0x58), Desc[21..23] target position (+0x7c), Desc[24..27]
    // quaternion (+0x88) when THORN_FLAG_QUAT_ORIENT is set (else derived from
    // the orientation through math +0x50), Desc[28] angle, Desc[29] axis,
    // Desc[30] target part (VC6 basic_string at +0xa8), Desc[31] target type.
    // The Lua loader (FUN_06f25340 case 7) writes the same slots.
    m_AxisRotAngle = 0.0f;
    m_AxisRotApplied = 0.0f;
    m_AxisRotAxis = THORN_AXIS_Y;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_SPATIAL_PROP_ANIM;
    m_SpatialMask = 0;
    AdoptSpatialStringStorage();
    m_TargetPart = nullptr; // Clears the pointer, not the owner.
    m_TargetType = 0;
    const ThornSpatialEventDesc* const in = static_cast<const ThornSpatialEventDesc*>(descIn);
    if (in->common.type != THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        FinalizeDesc();
        return;
    }
    m_SpatialMask = in->mask;
    const bool quaternionOrientation = (m_Desc.flags & THORN_FLAG_QUAT_ORIENT) != 0;
    m_TargetOrient = in->orient;
    m_TargetPos = in->position;
    if (quaternionOrientation)
    {
        m_TargetQuat = in->quaternion;
    }
    else
    {
        // Converts the descriptor's matrix, read after the engine is acquired,
        // not the TargetOrient copy.
        SpatialMatrixToQuaternion(MathEngineCached(g_SceneEventMathEngine), m_TargetQuat,
            &in->orient);
    }
    const char* targetPartName = in->targetPart;
    // TargetPart was cleared before the math callback; a null name skips the
    // assignment entirely.
    if (targetPartName != nullptr)
    {
        m_SpatialTargetPartStorage.Assign(targetPartName);
        m_TargetPart = m_SpatialTargetPartStorage.GetPublishedData();
    }
    // Read only after the string call, as retail does.
    m_TargetType = in->targetType;
    m_AxisRotAngle = in->axisRotAngle;
    m_AxisRotAxis = in->axisRotAxis;
    FinalizeDesc();
}

void CThornEvent::ApplyStartSoundDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_START_SOUND;
    // The input is reread after the common callbacks and the forced type.
    const ThornSoundEventDesc* const in = static_cast<const ThornSoundEventDesc*>(descIn);
    m_SoundStartTime = in->common.type == THORN_TYPE_START_SOUND ? in->soundStartTime : 0;
    FinalizeDesc();
}

void CThornEvent::ApplySetCameraDesc(const void* descIn)
{
    // FUN_06f44e60: common record, force type 2, common tail.
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_SET_CAMERA;
    FinalizeDesc();
}

void CThornEvent::ApplyCameraPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_CAMERA_PROP_ANIM;
    // The input type is read after the common curve callbacks.
    const ThornCameraEventDesc* const in = static_cast<const ThornCameraEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_CAMERA_PROP_ANIM)
    {
        m_CamMask = in->mask;
        for (int index = 0; index < 4; ++index)
            m_CamTarget[index] = in->target[index];
    }
    else
        m_CamMask = 0; // The four target words are kept on a mismatch.
    FinalizeDesc();
}

void CThornEvent::ApplyStartPsysDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_START_PSYS;
    FinalizeDesc();
}

void CThornEvent::ApplyPsysPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_PSYS_PROP_ANIM;
    // The input is reread after the common callbacks and the forced type.
    const ThornPsysPropEventDesc* const in = static_cast<const ThornPsysPropEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        m_PsysMask = in->mask;
        // A raw dword move, as retail.
        BitCopy(m_SparamTarget, in->sparam);
    }
    else
    {
        m_PsysMask = 0;
        m_SparamTarget = 0.0f;
    }
    FinalizeDesc();
}

void CThornEvent::ApplyFogPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_FOG_PROP_ANIM;
    // The input type is read after the common curve callbacks.
    const ThornFogEventDesc* const in = static_cast<const ThornFogEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_FOG_PROP_ANIM)
    {
        m_FogMask = in->mask;
        // Forward DWORD copy, flag bytes and padding included.
        for (int index = 0; index < 8; ++index)
        {
            unsigned int word;
            std::memcpy(&word, reinterpret_cast<const unsigned char*>(&in->target) + index * 4, sizeof(word));
            std::memcpy(reinterpret_cast<unsigned char*>(&m_FogTarget) + index * 4, &word, sizeof(word));
        }
    }
    else
        m_FogMask = 0;
    FinalizeDesc();
}

void CThornEvent::ApplyReverbPropAnimDesc(const void* descIn)
{
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_REVERB_PROP_ANIM;
    // Type reread after the callbacks; the four target words are copied raw.
    const ThornReverbEventDesc* const in = static_cast<const ThornReverbEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_REVERB_PROP_ANIM)
    {
        m_ReverbMask = in->mask;
        m_ReverbTarget = in->target;
    }
    else
        m_ReverbMask = 0;
    FinalizeDesc();
}

void CThornEvent::ApplyAudioPropAnimDesc(const void* descIn)
{
    // Defaults, written before the common curve callbacks.
    m_AudioTarget.ain = 0x168;
    m_AudioTarget.aout = 0x168;
    m_AudioTarget.attenuation = 0.0f;
    m_AudioTarget.pan = 0.0f;
    m_AudioTarget.dmin = BitCast<float>(0x42480000u);
    m_AudioTarget.dmax = BitCast<float>(0x447a0000u);
    m_AudioTarget.atout = 0.0f;
    m_AudioTarget.rmix = 0.0f;
    ApplyCommonDesc(descIn);
    m_Desc.type = THORN_TYPE_AUDIO_PROP_ANIM;
    // Type reread after the callbacks; a mismatch clears only the mask.
    const ThornAudioPropEventDesc* const in = static_cast<const ThornAudioPropEventDesc*>(descIn);
    if (in->common.type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        m_AudioMask = in->mask;
        // Forward DWORD copy; defined for overlapping input.
        for (int index = 0; index < 8; ++index)
        {
            unsigned int word;
            std::memcpy(&word, reinterpret_cast<const unsigned char*>(&in->target) + index * 4, sizeof(word));
            std::memcpy(reinterpret_cast<unsigned char*>(&m_AudioTarget) + index * 4, &word, sizeof(word));
        }
    }
    else
        m_AudioMask = 0;
    FinalizeDesc();
}

void CThornEvent::ReleaseAudioOwnedState()
{
    // FUN_06f47230: releases the +0x4c curve (ParamCurve) before the common
    // event cleanup.
    if (m_ParamCurve != nullptr)
    {
        m_ParamCurve->Release();
        m_ParamCurve = nullptr;
    }
}

void CThornEvent::ReleaseCameraOwnedState()
{
    // FUN_06f46010: releases the +0x4c curve (ParamCurve), then FUN_06f439a0.
    if (m_ParamCurve != nullptr)
    {
        m_ParamCurve->Release();
        m_ParamCurve = nullptr;
    }
}

void CThornEvent::ReleaseSpatialOwnedState()
{
    // FUN_06f46550: releases the +0x4c curve, then frees the ref-counted
    // target-part string at +0xac and clears its three words.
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
        // Retail's unwind also frees the string if the curve Release throws.
        m_SpatialTargetPartStorage.Reset();
        throw;
    }
    m_SpatialTargetPartStorage.Reset();
    // As in retail, TargetPart is left stale; nothing reads it afterwards.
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
        // Retail's unwind also frees the string if the curve Release throws.
        m_AttachTargetPartStorage.Reset();
        throw;
    }
    m_AttachTargetPartStorage.Reset();
}

void CThornEvent::ReleaseIkOwnedState()
{
    // FUN_06f43ec0 leaves the exposed descriptor pointers set.
    m_IkTargetPartStorage.Reset();
    m_IkEndEffectorStorage.Reset();
}

void CThornEvent::ReleaseMotionOwnedState()
{
    // FUN_06f43a70: locked bone, animation, then common base; no curve Release.
    m_MotionLockedBoneStorage.Reset();
    m_MotionAnimationStorage.Reset();
}

// Helpers local to this file.
namespace
{
    int GetIkDescriptorType(const ThornStartIkDesc* descriptor)
    {
        return descriptor->common.type;
    }
} // namespace

template <typename FDescriptorType>
void CThornEvent::ApplyIkPayload(const FDescriptorType* descriptor)
{
    m_Desc.type = THORN_TYPE_START_IK;
    m_IkStorageActive = true;
    // Cleared before the type gate and either string assignment.
    m_EndEffector = nullptr;
    m_TargetPart = nullptr;
    if (GetIkDescriptorType(descriptor) == THORN_TYPE_START_IK)
    {
        m_CountToRoot = descriptor->countToRoot;
        m_LookAtUpAxis = descriptor->lookAtUpAxis;
        m_LookAtFrontAxis = descriptor->lookAtFrontAxis;
        CopyPoseWordsForward(&m_Damping, &descriptor->damping, 1);
        m_PointAtFlag = descriptor->pointAt;
        m_MoveTo = descriptor->moveTo;
        CopyPoseWordsForward(&m_TransitionDuration, &descriptor->transitionDuration, 1);
        if (descriptor->endEffector != nullptr)
        {
            m_IkEndEffectorStorage.Assign(descriptor->endEffector);
            m_EndEffector = m_IkEndEffectorStorage.GetPublishedData();
        }
        if (descriptor->targetPart != nullptr)
        {
            m_IkTargetPartStorage.Assign(descriptor->targetPart);
            m_TargetPart = m_IkTargetPartStorage.GetPublishedData();
        }
        m_TargetType = descriptor->targetType;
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

void CThornEvent::ApplyStartIkDesc(const void* descIn)
{
    // ThornStartIkDesc has Key before CountToRoot; ThornIkEventDesc (the Lua
    // parser's) has none. The payload is read after the common callback.
    const ThornStartIkDesc* descriptor = static_cast<const ThornStartIkDesc*>(descIn);
    ApplyCommonDesc(&descriptor->common);
    ApplyIkPayload(descriptor);
}

ThornPathEventDesc* CThornEvent::GetPathEventDesc(CThornEvent* event)
{
    // LAB_06f4a4b0: the live PATH descriptor.
    return event != nullptr ? &event->m_PathDesc : nullptr;
}

// Event +0x20 up / +0x24 front point at the scene's axis fields; the parent frame is borrowed.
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

void* CThornEvent::GetDesc()
{
    if (&m_Desc == &m_PathDesc.common)
        return GetPathEventDesc(this);
    if (&m_Desc == &m_FloorDesc.common)
        return &m_FloorDesc.common;
    if (&m_Desc == &m_SetCameraDesc)
        return &m_SetCameraDesc;
    // Live descriptor, even if Type has changed since (LAB_06f4a6d0).
    if (&m_Desc == &m_CameraDesc.common)
        return &m_CameraDesc.common;
    if (&m_Desc == &m_ReverbDesc.common)
        return &m_ReverbDesc.common;
    if (&m_Desc == &m_LightDesc.common)
        return &m_LightDesc.common;
    if (&m_Desc == &m_AudioPropDesc.common)
        return &m_AudioPropDesc.common;
    if (m_Type == THORN_TYPE_START_SUB_SCENE)
    {
        m_SubSceneDesc.common = m_Desc;
        m_SubSceneDesc.startTime = m_SubSceneStartTime;
        return &m_SubSceneDesc.common;
    }
    if (m_Type == THORN_TYPE_ATTACH_ENTITY)
    {
        PackAttachDesc();
        return &m_AttachDesc.common;
    }
    if (m_Type == THORN_TYPE_USER_EVENT)
    {
        return &m_UserEventDesc.common;
    }
    if (m_Type == THORN_TYPE_START_SOUND)
    {
        PackSoundDesc();
        return &m_SoundDesc.common;
    }
    // LAB_06f4a470: event +0x28. For START_MOTION the retail descriptor continues past the
    // common eleven words (FUN_06f43af0 layout); hand out the packed copy.
    if (m_Type == THORN_TYPE_START_MOTION)
    {
        PackMotionDesc();
        return &m_MotionDesc.common;
    }
    // START_IK's descriptor continues the same way (FUN_06f43f40 layout).
    if (m_Type == THORN_TYPE_START_IK)
    {
        PackIkDesc();
        return &m_IkDesc.common;
    }
    // CONNECT_HARDPOINTS' descriptor continues with the two hardpoint names.
    if (m_Type == THORN_TYPE_CONNECT_HARDPOINTS)
    {
        PackConnectDesc();
        return &m_ConnectDesc.common;
    }
    if (m_Type == THORN_TYPE_SPATIAL_PROP_ANIM)
    {
        m_SpatialDesc.common = m_Desc;
        m_SpatialDesc.mask = m_SpatialMask;
        m_SpatialDesc.orient = m_TargetOrient;
        m_SpatialDesc.position = m_TargetPos;
        m_SpatialDesc.quaternion = m_TargetQuat;
        m_SpatialDesc.axisRotAngle = m_AxisRotAngle;
        m_SpatialDesc.axisRotAxis = m_AxisRotAxis;
        m_SpatialDesc.targetPart = m_TargetPart;
        m_SpatialDesc.targetType = m_TargetType;
        return &m_SpatialDesc.common;
    }
    if (m_Type == THORN_TYPE_REVERB_PROP_ANIM)
        return &m_ReverbDesc.common;
    if (m_Type == THORN_TYPE_AUDIO_PROP_ANIM)
    {
        return &m_AudioPropDesc.common;
    }
    if (m_Type == THORN_TYPE_PSYS_PROP_ANIM)
    {
        // The live 13-word packet, not repacked (LAB_06f4a670).
        return &m_PsysPropDesc.common;
    }
    if (m_Type == THORN_TYPE_FOG_PROP_ANIM)
    {
        return &m_FogDesc.common;
    }
    if (m_Type == THORN_TYPE_SUBTITLE)
    {
        m_SubtitleDesc.common = m_Desc;
        m_SubtitleDesc.strid = (unsigned int)m_Strid;
        return &m_SubtitleDesc.common;
    }
    return &m_Desc;
}

void CThornEvent::PackAttachDesc()
{
    m_AttachDesc.common = m_Desc;
    m_AttachDesc.offset = m_PathOffset;
    m_AttachDesc.targetType = m_TargetType;
    m_AttachDesc.upAxis = m_LookAtUpAxis;
    m_AttachDesc.frontAxis = m_LookAtFrontAxis;
    m_AttachDesc.targetPart = m_TargetPart;
}

void CThornEvent::PackSoundDesc()
{
    m_SoundDesc.common = m_Desc;
    m_SoundDesc.soundStartTime = m_SoundStartTime;
}

void CThornEvent::PackConnectDesc()
{
    // Event +0x28: the common words, then hardpoint (+0x54 = desc +0x2c) and parent_hardpoint
    // (+0x58 = desc +0x30), the name pointers themselves (not copies).
    m_ConnectDesc.common = m_Desc;
    m_ConnectDesc.hardpoint = m_Hardpoint;
    m_ConnectDesc.parentHardpoint = m_ParentHardpoint;
}

void CThornEvent::PackIkDesc()
{
    // FUN_06f43f40 (Thorn.h ThornStartIkDesc): the common words, then the event's own
    // address at +0x2c, count_to_root +0x30, up +0x34, front +0x38, damping +0x3c,
    // point_at +0x40, move_to +0x41, transition_duration +0x44, the two name strings' c_str at
    // +0x48 / +0x4c (null without a name) and target_type +0x50.
    m_IkDesc.common = m_Desc;
    m_IkDesc.key = this;
    m_IkDesc.countToRoot = m_CountToRoot;
    m_IkDesc.lookAtUpAxis = m_LookAtUpAxis;
    m_IkDesc.lookAtFrontAxis = m_LookAtFrontAxis;
    m_IkDesc.damping = m_Damping;
    m_IkDesc.pointAt = m_PointAtFlag;
    m_IkDesc.moveTo = m_MoveTo;
    m_IkDesc.transitionDuration = m_TransitionDuration;
    m_IkDesc.endEffector = m_EndEffector;
    m_IkDesc.targetPart = m_TargetPart;
    m_IkDesc.targetType = m_TargetType;
}

void CThornEvent::PackMotionDesc()
{
    // FUN_06f43af0's layout (Thorn.h ThornMotionEventDesc): the common words, then
    // start_time +0x2c, trans_time +0x30, time_scale +0x34, weight +0x38, animation +0x3c,
    // the byte +0x40, heading +0x44, locked_bone +0x48, trans_scale +0x4c, +0x50.
    m_MotionDesc.common = m_Desc;
    m_MotionDesc.startTime = m_MotionStartTime;
    m_MotionDesc.transTime = m_TransTime;
    m_MotionDesc.timeScale = m_TimeScale;
    m_MotionDesc.weight = m_Weight;
    m_MotionDesc.animation = m_Animation;
    // field40/Field50: meaning unknown, copied through.
    m_MotionDesc.field40 = Field_0x40;
    m_MotionDesc.heading = m_Heading;
    m_MotionDesc.lockedBone = m_LockedBone;
    m_MotionDesc.transScale = m_TransScale;
    m_MotionDesc.field50 = Field_0x50;
}
