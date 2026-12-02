// ScriptCamera: the camera a Thorn script drives, its setup and the two transform sinks the
// script animates.
//
// The class is declared in space_camera_script.h. The two transform sinks and their shared
// DACOM plumbing (query-interface, AddRef, Release) are here too.
//
// Retail: freelancer.exe, Client\space\scriptcam.cpp.

#include "Space/Cameras/space_camera_script.h"

#include "Space/Cameras/space_camera.h"
#include "Space/space_letterbox.h"

#include "DALib/DALib.h"
#include "Common/Exports.h"
#include "Common/Csys.h"   // Acquire3DMathEngine (FUN_005b73e0, engine_init.cpp)
#include "Common/IObjInspectImpl.h"  // IObjInspect -- the watched object's thiscall getters
#include "Common/CmnMisc.h"   // GetFullFilename
#include "DACOM/DACOM.h"
#include "Thorn/Thorn.h"
#include "X86Math/X86Math.h"

#include <new>
#include <stdlib.h>
#include <string.h>

// ScriptCamera ctor 0x0051e100, dtor 0x0051dfc0, setup 0x0051e3b0.

namespace
{
    // A watcher holds the Watchable subobject, eight bytes into the IObjRW.
    const int WATCHABLE_OFFSET = 8;

    // The name literal at .rdata 0x005dc1e4, returned by slot 0x54.
    const char g_ScriptCameraClassName[] = "ScriptCamera";

    // The DACOM factory name the camera creates.
    const char g_ScriptEngineFactory[] = "IScriptEngine";

    // The user property that marks the entity the camera should follow.
    const char g_MainObjectProperty[] = "main_object";

    // The source file and line retail names in its load warning.
    const char g_ScriptCamSource[] = "E:\\FL\\Scratch\\Source\\Client\\space\\scriptcam.cpp";
    const int SCRIPT_CAM_LOAD_WARNING_LINE = 0x9a;

    // The script engine's slot 21 state the camera treats as "done".
    const int SCRIPT_STATE_FINISHED = 4;

    // The entity type the camera binds its own transform sink to.
    const int SCRIPT_ENTITY_TYPE_CAMERA = 4;

    // The code a failed QueryInterface returns (not in dacom.h).
    const Genresult FL_GR_INTERFACE_UNSUPPORTED = (Genresult)0xFFFFFFFD;

    // .rdata 0x005d3f50: the script engine is ticked in whole MILLISECONDS.
    const double SECONDS_TO_MILLISECONDS = 1000.0;

    // The bars slide over a third of a second either way.
    const float LETTERBOX_SPEED = 3.0f;

    // DAT_006752c8 -- scriptcam.cpp's own lazily acquired 3DMathEngine (FUN_005b73e0). No null
    // test on the result.
    CI3DMathEngine* g_ScriptCameraMathEngine = nullptr;

    CI3DMathEngine* ScriptCameraMathEngine()
    {
        if (g_ScriptCameraMathEngine == nullptr)
            g_ScriptCameraMathEngine = Acquire3DMathEngine();
        return g_ScriptCameraMathEngine;
    }

    // A {Orientation[9], Position[3]} pair laid out back to back is exactly x86math's Transform
    // (0x30 bytes); retail hands the engine the address of the orientation.
    Transform const& AsTransform(const Matrix& orientation9)
    {
        return *reinterpret_cast<Transform const*>(&orientation9);
    }

    void Transpose3X3(Matrix& dst, const Matrix& src)
    {
        dst.e[0][0] = src.e[0][0]; dst.e[0][1] = src.e[1][0]; dst.e[0][2] = src.e[2][0];
        dst.e[1][0] = src.e[0][1]; dst.e[1][1] = src.e[1][1]; dst.e[1][2] = src.e[2][1];
        dst.e[2][0] = src.e[0][2]; dst.e[2][1] = src.e[1][2]; dst.e[2][2] = src.e[2][2];
    }

    void SetIdentity(Matrix& orientation9, Vector* position3)
    {
        MatrixSetIdentity(orientation9);
        position3->x = 0.0f; position3->y = 0.0f; position3->z = 0.0f;
    }

    // The stored Watchable pointer minus eight (retail's inlined `Watchable::get()`).
    IObjRW* WatchedObjectOf(const BaseWatcher& watcher)
    {
        if (watcher.Target() == nullptr)
            return nullptr;
        return reinterpret_cast<IObjRW*>(
            const_cast<unsigned char*>(
                reinterpret_cast<const unsigned char*>(watcher.Target())) -
            WATCHABLE_OFFSET);
    }

    // The shared head of the setup (0x0051e3b0) and the deactivate (0x0051e660): hand both
    // entity handles back to the script engine, release it, and forget the name and the driven
    // object.
    void TearDownScript(CScriptCamera* cam)
    {
        if (cam->m_Script == nullptr)
            return;

        IScriptEngine* const script = cam->m_Script;

        // Each handle is returned only if bound, and reset to -1.
        if (cam->m_CameraEntity != -1)
        {
            script->DetachEntity(cam->m_CameraEntity);
            cam->m_CameraEntity = -1;
        }
        if (cam->m_ObjectEntity != -1)
        {
            // Retail re-reads Script from the object here rather than reusing the register.
            cam->m_Script->DetachEntity(cam->m_ObjectEntity);
            cam->m_ObjectEntity = -1;
        }

        cam->m_Script->Release();

        cam->m_Script = nullptr;
        cam->m_NameLength = 0;
        cam->m_Name[0] = '\0';

        // Retail tests the watcher's stored pointer, so an empty watcher is left alone. The sink
        // pointer at retail +0x100 itself is NOT tested.
        if (cam->m_ObjectTransform->m_Watched.Target() != nullptr)
            cam->m_ObjectTransform->m_Watched.Set(nullptr);
    }
}

// ---------------------------------------------------------------- the two transform sinks

Genresult DACOM_API CScriptCamSink::QueryInterface(const char* iid, void** out)
{
    // LAB_0051e830. Retail walks a {name, offset} table at .rdata 0x005dc2a8 with exactly one
    // live row (the geo IID at offset zero). Neither Iid nor Out is null-checked.
    if (strcmp(iid, Iids::g_GeoTransformControl) == 0)
    {
        AddRef();
        *out = static_cast<IGeoTransformControl*>(this);
        return GR_OK;
    }

    *out = nullptr;
    return FL_GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CScriptCamSink::AddRef()
{
    // LAB_0051e8e0: returns the NEW value.
    ++m_RefCount;
    return (unsigned long)m_RefCount;
}

unsigned long DACOM_API CScriptCamSink::Release()
{
    // LAB_0041a800, shared with FRoomBatcherSink::Release (room_control.cpp). An UNSIGNED
    // compare: only an exact zero skips the decrement.
    if (m_RefCount != 0)
        --m_RefCount;

    if (m_RefCount != 0)
        return (unsigned long)m_RefCount;

    // The count is put back to 1 before the free, so a re-entrant release cannot free twice;
    // zero comes back. The port's sinks are malloc'd (see CScriptCamera::Construct).
    m_RefCount = 1;
    free(this);
    return 0;
}

// ------------------------------------------------------------------ camera sink slots

Genresult DACOM_API CScriptCamTransform::SetPosition(const Vector* position3)
{
    // LAB_0051e080.
    m_Position = *position3;
    return GR_OK;
}

Genresult DACOM_API CScriptCamTransform::SetOrientation(const Matrix* orientation9)
{
    // LAB_0051e0a0.
    m_Orientation = *orientation9;
    return GR_OK;
}

Genresult DACOM_API CScriptCamTransform::GetPosition(Vector* outPosition3)
{
    // LAB_0051e0c0.
    *outPosition3 = m_Position;
    return GR_OK;
}

Genresult DACOM_API CScriptCamTransform::GetOrientation(Matrix* outOrientation9)
{
    // LAB_0051e0e0.
    *outOrientation9 = m_Orientation;
    return GR_OK;
}

// ------------------------------------------------------------------ object sink slots

CScriptCamObjectTransform::CScriptCamObjectTransform()
{
    // Unlike the camera's sink, this one IS fully initialised (retail zeroes both watcher
    // dwords; BaseWatcher's default ctor does the same).
    SetIdentity(m_OrientationA, &m_PositionA);
    SetIdentity(m_OrientationB, &m_PositionB);
}

Genresult DACOM_API CScriptCamObjectTransform::SetPosition(const Vector* /*Position3*/)
{
    // LAB_00451370, a `return 0` stub shared by both setters: the object sink discards writes.
    return GR_OK;
}

Genresult DACOM_API CScriptCamObjectTransform::SetOrientation(const Matrix* /*Orientation9*/)
{
    // LAB_00451370.
    return GR_OK;
}

Genresult DACOM_API CScriptCamObjectTransform::GetPosition(Vector* outPosition3)
{
    // LAB_0051e250.
    IObjRW* const object = WatchedObjectOf(m_Watched);
    if (object != nullptr)
    {
        // Cached in the sink's SECOND position field.
        const Vector& world = object->GetPosition();
        m_PositionB = world;
    }

    // That position in the FIRST transform's frame. The cache is used even with no object, so
    // a sink that lost its object keeps reporting the last place it saw it.
    Vector local;
    ScriptCameraMathEngine()->InverseTransform(local, AsTransform(m_OrientationA),
                                               m_PositionB);
    *outPosition3 = local;
    return GR_OK;
}

Genresult DACOM_API CScriptCamObjectTransform::GetOrientation(Matrix* outOrientation9)
{
    // LAB_0051e2e0.
    IObjRW* const object = WatchedObjectOf(m_Watched);
    if (object != nullptr)
    {
        // get_transform (slot 3, folded with get_orientation); nine floats cached.
        const Transform& world = object->GetTransform();
        m_OrientationB = world.rotation;
    }

    // transpose(first orientation) x cached one.
    Matrix transposed;
    Transpose3X3(transposed, m_OrientationA);
    Matrix product;
    ScriptCameraMathEngine()->MulMatrix(product, transposed, m_OrientationB);
    *outOrientation9 = product;
    return GR_OK;
}

// ---------------------------------------------------------------- the ScriptCamera vtable
//
// .rdata 0x005dc164: CGameCamera's 0x005dbf5c with exactly five slots replaced --
//
//   0x54  0x0051e070  (GameCamera 0x0051b3b0)   name
//   0x60  0x0051e810  (GameCamera 0x0044fd00)   finished
//   0x64  0x0051e4c0  (GameCamera 0x0051b450)   activate
//   0x68  0x0051e660  (GameCamera 0x0051b480)   deactivate
//   0x6c  0x0051e740  (GameCamera 0x0051b650)   update

void CScriptCamera::Construct()
{
    // ScriptCamera skips HUDCamera entirely. No null test on `this` (the one caller passes a
    // static).
    CGameCamera::Construct();

    m_NameLength = 0;
    m_Name[0] = '\0';

    SetIdentity(m_Orientation, &m_Position);

    // Retail installs the ScriptCamera vptr here.

    m_Script = nullptr;

    // operator new(0x38); retail stores null on failure rather than throwing. Port: malloc +
    // placement new, because Release() frees with free(). Retail leaves the Csys uninitialised
    // (the script writes it before the camera reads it); the port does not zero it either.
    m_CameraTransform = static_cast<CScriptCamTransform*>(malloc(sizeof(CScriptCamTransform)));
    if (m_CameraTransform != nullptr)
        new (m_CameraTransform) CScriptCamTransform();

    // operator new(0x70).
    m_ObjectTransform =
        static_cast<CScriptCamObjectTransform*>(malloc(sizeof(CScriptCamObjectTransform)));
    if (m_ObjectTransform != nullptr)
        new (m_ObjectTransform) CScriptCamObjectTransform();

    m_CameraEntity = -1;
    m_ObjectEntity = -1;
}

CScriptCamera::~CScriptCamera()
{
    // FUN_0051dfc0. No null test on `this` (every caller passes a static camera).

    // The camera's own sink: its inlined dtor only rewrites its vptr, then operator delete; the
    // port's sinks are malloc'd, so free(). The member is not cleared afterwards.
    if (m_CameraTransform != nullptr)
        free(m_CameraTransform);

    // The object sink: its watcher is unhooked first, THEN the object is deleted.
    if (m_ObjectTransform != nullptr)
    {
        if (m_ObjectTransform->m_Watched.Target() != nullptr)
            m_ObjectTransform->m_Watched.Set(nullptr);
        free(m_ObjectTransform);
    }

    // The inlined CGameCamera and CSpaceCamera dtors only unhook the +0xc0 watcher and store
    // dead vptrs.

    // Retail's destructor (0x0051dfc0) never releases Script -- it relies on the deactivation
    // slot 0x68 having run. The port matches that: releasing here would change the timing of
    // IsFinished and the release order.
}

void CScriptCamera::Setup(const char* scriptName, IObjRW* object, const float* transform12)
{
    // FUN_0051e3b0. No null test on `this` or on the retail +0x100 sink.

    // An already-loaded script is torn down first, so this doubles as the reset.
    TearDownScript(this);

    // The object sink watches the new object (same short-circuit as CGameCamera::Attach).
    // The Watchable subobject sits WATCHABLE_OFFSET bytes into the IObjRW; the offset is added
    // by hand because `static_cast<Watchable const*>(Object)` changes how this function is
    // inlined into IClientImpl::SendServerRequestSpaceScript (a larger frame), which the
    // retail code does not have.
    CWatchable const* const target =
        (object != nullptr)
            ? reinterpret_cast<CWatchable const*>(reinterpret_cast<unsigned char*>(object) +
                                                 WATCHABLE_OFFSET)
            : nullptr;

    if (target != m_ObjectTransform->m_Watched.Target())
        m_ObjectTransform->m_Watched.Set(target);

    if (scriptName == nullptr)
    {
        m_NameLength = 0;
        m_Name[0] = '\0';
    }
    else
    {
        // An over-long name is truncated to 0x103, never rejected.
        size_t length = strlen(scriptName);
        if (length > (size_t)SCRIPT_CAMERA_NAME_MAX)
            length = (size_t)SCRIPT_CAMERA_NAME_MAX;

        memcpy(m_Name, scriptName, length);
        m_Name[length] = '\0';
        m_NameLength = (unsigned)length;
    }

    // Nine floats of orientation then three of position; null leaves the transform untouched.
    if (transform12 != nullptr)
    {
        m_Orientation = *reinterpret_cast<const Matrix*>(transform12);
        memcpy(&m_Position, transform12 + 9, 3 * sizeof(float));
    }
}

const char* ScriptCameraName()
{
    return g_ScriptCameraClassName;
}

bool CScriptCamera::IsFinished()
{
    // 0x0051e810. No script counts as finished.
    if (m_Script == nullptr)
        return true;

    // Lets the camera controller take the view back when a cutscene ends.
    const Genresult state = m_Script->GetPlayState();
    return state == SCRIPT_STATE_FINISHED;
}

bool CScriptCamera::Activate(int const* viewRect4)
{
    // 0x0051e4c0. Retail's descriptor is 0x14 bytes, not the 8-byte AGGDESC head: dacom.h's
    // Faggdesc14 (the same shape ThornScriptLoad uses).
    static_assert(sizeof(Faggdesc14) == 0x14, "retail descriptor is 0x14 bytes");

    // No null test on DALib::g_Dacom.
    ICOManager* const manager = DALib::g_Dacom;

    Faggdesc14 desc;
    desc.size = 0x14;
    desc.nameAt4 = g_ScriptEngineFactory;
    desc.outerUnknown = nullptr;
    desc.innerUnknown = nullptr;
    desc.Reserved10 = 0;

    // Neither the instance nor any result is tested.
    void* instance = nullptr;
    manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &instance);

    IDAComponent* const component = reinterpret_cast<IDAComponent*>(instance);
    component->QueryInterface(Iids::g_ScriptEngine, reinterpret_cast<void**>(&m_Script));

    // Only the queried interface is kept.
    component->Release();

    // The starting transform goes into the OBJECT sink's first Csys before the script loads, so
    // the script sees the frame `main_object` is placed relative to. Sink pointer not tested.
    m_ObjectTransform->m_OrientationA = m_Orientation;
    m_ObjectTransform->m_PositionA = m_Position;

    // The stored name is a DATA-relative path.
    const char* const fullPath = GetFullFilename(m_Name);

    const Genresult loadResult = m_Script->LoadFromPath(fullPath);
    if (loadResult != GR_OK)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: ScriptCamera load failed: %s\n",
              g_ScriptCamSource, SCRIPT_CAM_LOAD_WARNING_LINE, fullPath);
        // Retail's failed-load path (0x0051e575 FDUMP without a pointer check, 0x0051e57d
        // XOR AL,AL) returns false the same way: the engine is NOT released and Script is NOT
        // cleared; only the deactivate slot cleans up. The port matches it.
        return false;
    }

    // Walk every entity once and bind the two sinks.
    const unsigned long entityCount = m_Script->GetEntityCount();

    for (int index = 0; index < (int)entityCount; ++index)
    {
        // The FIRST dword is the entity type; dereferenced without a test.
        const int* const entity =
            static_cast<const int*>(m_Script->GetEntityDescInOrder(index));

        if (*entity == SCRIPT_ENTITY_TYPE_CAMERA)
        {
            m_Script->AttachEntity(index, m_CameraTransform);
            m_CameraEntity = index;
        }

        // INDEPENDENTLY of the type (no `else`), an entity carrying `main_object` drives the
        // object sink; the last matching index wins in each case.
        const char* const mainObject = ThornGetUserString(m_Script, index, g_MainObjectProperty);
        if (mainObject != nullptr)
        {
            m_Script->AttachEntity(index, m_ObjectTransform);
            m_ObjectEntity = index;
        }
    }

    // The script starts at time zero.
    m_Script->StartPlayback(0);

    // CGameCamera's activate (FUN_0051b450), which also runs the slot-0x5c viewport reset.
    const bool baseResult = CGameCamera::Activate(viewRect4);

    SetLetterboxTarget(1.0f, LETTERBOX_SPEED);

    // The ship and the server are told the view has gone cinematic.
    NotifyCinematicView(true);

    return baseResult;
}

void CScriptCamera::Deactivate()
{
    // 0x0051e660. The rest runs whether or not there was a script.
    TearDownScript(this);

    // The base deactivate is the empty IDPMsgHandler::OnDisconnect.

    NotifyCinematicView(false);

    SetLetterboxTarget(0.0f, LETTERBOX_SPEED);
}

void CScriptCamera::Update(float deltaSeconds)
{
    // 0x0051e740. No script: the camera keeps its last world transform.
    if (m_Script == nullptr)
        return;

    // Whole milliseconds, truncated.
    const int deltaMs = (int)((double)deltaSeconds * SECONDS_TO_MILLISECONDS);
    m_Script->TickPlayback(deltaMs);

    // The camera sink (retail +0xfc, no null test) is read back through its slots, not off the fields.
    Vector localPosition;
    Matrix localOrientation;
    m_CameraTransform->GetPosition(&localPosition);        // 0x14
    m_CameraTransform->GetOrientation(&localOrientation);  // 0x18

    // The script's transform is composed ONTO the stored starting one, so a script written
    // around the origin lands wherever the setup put the camera.
    Transform local;
    local.rotation = localOrientation;
    local.translation = localPosition;
    Transform world;
    ScriptCameraMathEngine()->MulTransform(world, AsTransform(m_Orientation), local);

    CSpaceCamera* const base = this;
    base->m_World = world.rotation;
    base->m_WorldPos = world.translation;
    base->m_ViewDirty = 1;
}

char const* CScriptCamera::GetName()
{
    // 0x0051e070.
    return ScriptCameraName();
}
