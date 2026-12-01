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

#include "DALib.h"
#include "common_exports.h"
#include "common_csys.h"   // Acquire3DMathEngine (FUN_005b73e0, engine_init.cpp)
#include "common_iface.h"  // IObjInspect -- the watched object's thiscall getters
#include "common_misc.h"   // GetFullFilename
#include "dacom.h"
#include "thorn_iface.h"
#include "x86math.h"

#include <new>
#include <stdlib.h>
#include <string.h>

// ScriptCamera ctor 0x0051e100, dtor 0x0051dfc0, setup 0x0051e3b0.

namespace
{
    // A watcher holds the Watchable subobject, eight bytes into the IObjRW.
    const int kWatchableOffset = 8;

    // The name literal at .rdata 0x005dc1e4, returned by slot 0x54.
    const char kScriptCameraClassName[] = "ScriptCamera";

    // The DACOM factory name the camera creates.
    const char kScriptEngineFactory[] = "IScriptEngine";

    // The user property that marks the entity the camera should follow.
    const char kMainObjectProperty[] = "main_object";

    // The source file and line retail names in its load warning.
    const char kScriptCamSource[] = "E:\\FL\\Scratch\\Source\\Client\\space\\scriptcam.cpp";
    const int kScriptCamLoadWarningLine = 0x9a;

    // The script engine's slot 21 state the camera treats as "done".
    const int kScriptStateFinished = 4;

    // The entity type the camera binds its own transform sink to.
    const int kScriptEntityTypeCamera = 4;

    // The code a failed QueryInterface returns (not in dacom.h).
    const GENRESULT kGrInterfaceUnsupported = static_cast<GENRESULT>(0xFFFFFFFD);

    // .rdata 0x005d3f50: the script engine is ticked in whole MILLISECONDS.
    const double kSecondsToMilliseconds = 1000.0;

    // The bars slide over a third of a second either way.
    const float kLetterboxSpeed = 3.0f;

    // DAT_006752c8 -- scriptcam.cpp's own lazily acquired 3DMathEngine (FUN_005b73e0). No null
    // test on the result.
    I3DMathEngine* G_ScriptCameraMathEngine = nullptr;

    I3DMathEngine* ScriptCameraMathEngine()
    {
        if (G_ScriptCameraMathEngine == nullptr)
            G_ScriptCameraMathEngine = Acquire3DMathEngine();
        return G_ScriptCameraMathEngine;
    }

    // A {Orientation[9], Position[3]} pair laid out back to back is exactly x86math's Transform
    // (0x30 bytes); retail hands the engine the address of the orientation.
    Transform const& AsTransform(const Matrix& Orientation9)
    {
        return *reinterpret_cast<Transform const*>(&Orientation9);
    }

    void Transpose3x3(Matrix& Dst, const Matrix& Src)
    {
        Dst.E[0][0] = Src.E[0][0]; Dst.E[0][1] = Src.E[1][0]; Dst.E[0][2] = Src.E[2][0];
        Dst.E[1][0] = Src.E[0][1]; Dst.E[1][1] = Src.E[1][1]; Dst.E[1][2] = Src.E[2][1];
        Dst.E[2][0] = Src.E[0][2]; Dst.E[2][1] = Src.E[1][2]; Dst.E[2][2] = Src.E[2][2];
    }

    void SetIdentity(Matrix& Orientation9, Vector* Position3)
    {
        MatrixSetIdentity(Orientation9);
        Position3->x = 0.0f; Position3->y = 0.0f; Position3->z = 0.0f;
    }

    // The stored Watchable pointer minus eight (retail's inlined `Watchable::get()`).
    IObjRW* WatchedObjectOf(const BaseWatcher& Watcher)
    {
        if (Watcher.target() == nullptr)
            return nullptr;
        return reinterpret_cast<IObjRW*>(
            const_cast<unsigned char*>(
                reinterpret_cast<const unsigned char*>(Watcher.target())) -
            kWatchableOffset);
    }

    // The shared head of the setup (0x0051e3b0) and the deactivate (0x0051e660): hand both
    // entity handles back to the script engine, release it, and forget the name and the driven
    // object.
    void TearDownScript(FScriptCamera* Cam)
    {
        if (Cam->Script == nullptr)
            return;

        IScriptEngine* const Script = Cam->Script;

        // Each handle is returned only if bound, and reset to -1.
        if (Cam->CameraEntity != -1)
        {
            Script->DetachEntity(Cam->CameraEntity);
            Cam->CameraEntity = -1;
        }
        if (Cam->ObjectEntity != -1)
        {
            // Retail re-reads Script from the object here rather than reusing the register.
            Cam->Script->DetachEntity(Cam->ObjectEntity);
            Cam->ObjectEntity = -1;
        }

        Cam->Script->Release();

        Cam->Script = nullptr;
        Cam->NameLength = 0;
        Cam->Name[0] = '\0';

        // Retail tests the watcher's stored pointer, so an empty watcher is left alone. The sink
        // pointer at +0x100 itself is NOT tested.
        if (Cam->ObjectTransform->Watched.target() != nullptr)
            Cam->ObjectTransform->Watched.set(nullptr);
    }
}

// ---------------------------------------------------------------- the two transform sinks

GENRESULT DACOM_API FScriptCamSink::QueryInterface(const char* Iid, void** Out)
{
    // LAB_0051e830. Retail walks a {name, offset} table at .rdata 0x005dc2a8 with exactly one
    // live row (the geo IID at offset zero). Neither Iid nor Out is null-checked.
    if (strcmp(Iid, Iids::GeoTransformControl) == 0)
    {
        AddRef();
        *Out = static_cast<IGeoTransformControl*>(this);
        return GR_OK;
    }

    *Out = nullptr;
    return kGrInterfaceUnsupported;
}

unsigned long DACOM_API FScriptCamSink::AddRef()
{
    // LAB_0051e8e0: returns the NEW value.
    ++RefCount;
    return static_cast<unsigned long>(RefCount);
}

unsigned long DACOM_API FScriptCamSink::Release()
{
    // LAB_0041a800, shared with FRoomBatcherSink::Release (room_control.cpp). An UNSIGNED
    // compare: only an exact zero skips the decrement.
    if (RefCount != 0)
        --RefCount;

    if (RefCount != 0)
        return static_cast<unsigned long>(RefCount);

    // The count is put back to 1 before the free, so a re-entrant release cannot free twice;
    // zero comes back. The port's sinks are malloc'd (see FScriptCamera::Construct).
    RefCount = 1;
    free(this);
    return 0;
}

// ------------------------------------------------------------------ camera sink slots

GENRESULT DACOM_API FScriptCamTransform::SetPosition(const Vector* Position3)
{
    // LAB_0051e080.
    Position = *Position3;
    return GR_OK;
}

GENRESULT DACOM_API FScriptCamTransform::SetOrientation(const Matrix* Orientation9)
{
    // LAB_0051e0a0.
    Orientation = *Orientation9;
    return GR_OK;
}

GENRESULT DACOM_API FScriptCamTransform::GetPosition(Vector* OutPosition3)
{
    // LAB_0051e0c0.
    *OutPosition3 = Position;
    return GR_OK;
}

GENRESULT DACOM_API FScriptCamTransform::GetOrientation(Matrix* OutOrientation9)
{
    // LAB_0051e0e0.
    *OutOrientation9 = Orientation;
    return GR_OK;
}

// ------------------------------------------------------------------ object sink slots

FScriptCamObjectTransform::FScriptCamObjectTransform()
{
    // Unlike the camera's sink, this one IS fully initialised (retail zeroes both watcher
    // dwords; BaseWatcher's default ctor does the same).
    SetIdentity(OrientationA, &PositionA);
    SetIdentity(OrientationB, &PositionB);
}

GENRESULT DACOM_API FScriptCamObjectTransform::SetPosition(const Vector* /*Position3*/)
{
    // LAB_00451370, a `return 0` stub shared by both setters: the object sink discards writes.
    return GR_OK;
}

GENRESULT DACOM_API FScriptCamObjectTransform::SetOrientation(const Matrix* /*Orientation9*/)
{
    // LAB_00451370.
    return GR_OK;
}

GENRESULT DACOM_API FScriptCamObjectTransform::GetPosition(Vector* OutPosition3)
{
    // LAB_0051e250.
    IObjRW* const Object = WatchedObjectOf(Watched);
    if (Object != nullptr)
    {
        // Cached in the sink's SECOND position field.
        const Vector& World = Object->get_position();
        PositionB = World;
    }

    // That position in the FIRST transform's frame. The cache is used even with no object, so
    // a sink that lost its object keeps reporting the last place it saw it.
    Vector Local;
    ScriptCameraMathEngine()->InverseTransform(Local, AsTransform(OrientationA),
                                               PositionB);
    *OutPosition3 = Local;
    return GR_OK;
}

GENRESULT DACOM_API FScriptCamObjectTransform::GetOrientation(Matrix* OutOrientation9)
{
    // LAB_0051e2e0.
    IObjRW* const Object = WatchedObjectOf(Watched);
    if (Object != nullptr)
    {
        // get_transform (slot 3, folded with get_orientation); nine floats cached.
        const Transform& World = Object->get_transform();
        OrientationB = World.Rotation;
    }

    // transpose(first orientation) x cached one.
    Matrix Transposed;
    Transpose3x3(Transposed, OrientationA);
    Matrix Product;
    ScriptCameraMathEngine()->MulMatrix(Product, Transposed, OrientationB);
    *OutOrientation9 = Product;
    return GR_OK;
}

// ---------------------------------------------------------------- the ScriptCamera vtable
//
// .rdata 0x005dc164: FGameCamera's 0x005dbf5c with exactly five slots replaced --
//
//   0x54  0x0051e070  (GameCamera 0x0051b3b0)   name
//   0x60  0x0051e810  (GameCamera 0x0044fd00)   finished
//   0x64  0x0051e4c0  (GameCamera 0x0051b450)   activate
//   0x68  0x0051e660  (GameCamera 0x0051b480)   deactivate
//   0x6c  0x0051e740  (GameCamera 0x0051b650)   update

void FScriptCamera::Construct()
{
    // ScriptCamera skips HUDCamera entirely. No null test on `this` (the one caller passes a
    // static).
    FGameCamera::Construct();

    NameLength = 0;
    Name[0] = '\0';

    SetIdentity(Orientation, &Position);

    // Retail installs the ScriptCamera vptr here.

    Script = nullptr;

    // operator new(0x38); retail stores null on failure rather than throwing. Port: malloc +
    // placement new, because Release() frees with free(). Retail leaves the Csys uninitialised
    // (the script writes it before the camera reads it); the port does not zero it either.
    CameraTransform = static_cast<FScriptCamTransform*>(malloc(sizeof(FScriptCamTransform)));
    if (CameraTransform != nullptr)
        new (CameraTransform) FScriptCamTransform();

    // operator new(0x70).
    ObjectTransform =
        static_cast<FScriptCamObjectTransform*>(malloc(sizeof(FScriptCamObjectTransform)));
    if (ObjectTransform != nullptr)
        new (ObjectTransform) FScriptCamObjectTransform();

    CameraEntity = -1;
    ObjectEntity = -1;
}

FScriptCamera::~FScriptCamera()
{
    // FUN_0051dfc0. No null test on `this` (every caller passes a static camera).

    // The camera's own sink: its inlined dtor only rewrites its vptr, then operator delete; the
    // port's sinks are malloc'd, so free(). The member is not cleared afterwards.
    if (this->CameraTransform != nullptr)
        free(this->CameraTransform);

    // The object sink: its watcher is unhooked first, THEN the object is deleted.
    if (this->ObjectTransform != nullptr)
    {
        if (this->ObjectTransform->Watched.target() != nullptr)
            this->ObjectTransform->Watched.set(nullptr);
        free(this->ObjectTransform);
    }

    // The inlined FGameCamera and FSpaceCamera dtors only unhook the +0xc0 watcher and store
    // dead vptrs.

    // Retail's destructor (0x0051dfc0) never releases Script -- it relies on the deactivation
    // slot 0x68 having run. The port matches that: releasing here would change the timing of
    // IsFinished and the release order.
}

void FScriptCamera::Setup(const char* ScriptName, IObjRW* Object, const float* Transform12)
{
    // FUN_0051e3b0. No null test on `this` or on the +0x100 sink.

    // An already-loaded script is torn down first, so this doubles as the reset.
    TearDownScript(this);

    // The object sink watches the new object (same short-circuit as FGameCamera::Attach).
    // The Watchable subobject sits kWatchableOffset bytes into the IObjRW; the offset is added
    // by hand because `static_cast<Watchable const*>(Object)` changes how this function is
    // inlined into IClientImpl::SendServerRequestSpaceScript (a larger frame), which the
    // retail code does not have.
    Watchable const* const Target =
        (Object != nullptr)
            ? reinterpret_cast<Watchable const*>(reinterpret_cast<unsigned char*>(Object) +
                                                 kWatchableOffset)
            : nullptr;

    if (Target != ObjectTransform->Watched.target())
        ObjectTransform->Watched.set(Target);

    if (ScriptName == nullptr)
    {
        NameLength = 0;
        Name[0] = '\0';
    }
    else
    {
        // An over-long name is truncated to 0x103, never rejected.
        size_t Length = strlen(ScriptName);
        if (Length > static_cast<size_t>(kScriptCameraNameMax))
            Length = static_cast<size_t>(kScriptCameraNameMax);

        memcpy(Name, ScriptName, Length);
        Name[Length] = '\0';
        NameLength = static_cast<unsigned>(Length);
    }

    // Nine floats of orientation then three of position; null leaves the transform untouched.
    if (Transform12 != nullptr)
    {
        Orientation = *reinterpret_cast<const Matrix*>(Transform12);
        memcpy(&Position, Transform12 + 9, 3 * sizeof(float));
    }
}

const char* ScriptCameraName()
{
    return kScriptCameraClassName;
}

bool FScriptCamera::IsFinished()
{
    // 0x0051e810. No script counts as finished.
    if (Script == nullptr)
        return true;

    // Lets the camera controller take the view back when a cutscene ends.
    const GENRESULT State = Script->GetPlayState();
    return State == kScriptStateFinished;
}

bool FScriptCamera::Activate(int const* ViewRect4)
{
    // 0x0051e4c0. Retail's descriptor is 0x14 bytes, not the 8-byte AGGDESC head: dacom.h's
    // FAGGDESC14 (the same shape ThornScriptLoad uses).
    static_assert(sizeof(FAGGDESC14) == 0x14, "retail descriptor is 0x14 bytes");

    // No null test on DALib::g_Dacom.
    ICOManager* const Manager = DALib::g_Dacom;

    FAGGDESC14 Desc;
    Desc.Size = 0x14;
    Desc.NameAt4 = kScriptEngineFactory;
    Desc.OuterUnknown = nullptr;
    Desc.InnerUnknown = nullptr;
    Desc.Reserved10 = 0;

    // Neither the instance nor any result is tested.
    void* Instance = nullptr;
    Manager->CreateInstance(reinterpret_cast<AGGDESC*>(&Desc), &Instance);

    IDAComponent* const Component = reinterpret_cast<IDAComponent*>(Instance);
    Component->QueryInterface(Iids::ScriptEngine, reinterpret_cast<void**>(&Script));

    // Only the queried interface is kept.
    Component->Release();

    // The starting transform goes into the OBJECT sink's first Csys before the script loads, so
    // the script sees the frame `main_object` is placed relative to. Sink pointer not tested.
    ObjectTransform->OrientationA = Orientation;
    ObjectTransform->PositionA = Position;

    // The stored name is a DATA-relative path.
    const char* const FullPath = GetFullFilename(this->Name);

    const GENRESULT LoadResult = Script->LoadFromPath(FullPath);
    if (LoadResult != GR_OK)
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: ScriptCamera load failed: %s\n",
              kScriptCamSource, kScriptCamLoadWarningLine, FullPath);
        // Retail's failed-load path (0x0051e575 FDUMP without a pointer check, 0x0051e57d
        // XOR AL,AL) returns false the same way: the engine is NOT released and Script is NOT
        // cleared; only the deactivate slot cleans up. The port matches it.
        return false;
    }

    // Walk every entity once and bind the two sinks.
    const unsigned long EntityCount = Script->GetEntityCount();

    for (int Index = 0; Index < static_cast<int>(EntityCount); ++Index)
    {
        // The FIRST dword is the entity type; dereferenced without a test.
        const int* const Entity =
            static_cast<const int*>(Script->GetEntityDescInOrder(Index));

        if (*Entity == kScriptEntityTypeCamera)
        {
            Script->AttachEntity(Index, CameraTransform);
            CameraEntity = Index;
        }

        // INDEPENDENTLY of the type (no `else`), an entity carrying `main_object` drives the
        // object sink; the last matching index wins in each case.
        const char* const MainObject = ThornGetUserString(Script, Index, kMainObjectProperty);
        if (MainObject != nullptr)
        {
            Script->AttachEntity(Index, ObjectTransform);
            ObjectEntity = Index;
        }
    }

    // The script starts at time zero.
    Script->StartPlayback(0);

    // FGameCamera's activate (FUN_0051b450), which also runs the slot-0x5c viewport reset.
    const bool bBaseResult = FGameCamera::Activate(ViewRect4);

    SetLetterboxTarget(1.0f, kLetterboxSpeed);

    // The ship and the server are told the view has gone cinematic.
    NotifyCinematicView(true);

    return bBaseResult;
}

void FScriptCamera::Deactivate()
{
    // 0x0051e660. The rest runs whether or not there was a script.
    TearDownScript(this);

    // The base deactivate is the empty IDPMsgHandler::OnDisconnect.

    NotifyCinematicView(false);

    SetLetterboxTarget(0.0f, kLetterboxSpeed);
}

void FScriptCamera::Update(float DeltaSeconds)
{
    // 0x0051e740. No script: the camera keeps its last world transform.
    if (Script == nullptr)
        return;

    // Whole milliseconds, truncated.
    const int DeltaMs = static_cast<int>(static_cast<double>(DeltaSeconds) * kSecondsToMilliseconds);
    Script->TickPlayback(DeltaMs);

    // The camera sink (+0xfc, no null test) is read back through its slots, not off the fields.
    Vector LocalPosition;
    Matrix LocalOrientation;
    CameraTransform->GetPosition(&LocalPosition);        // 0x14
    CameraTransform->GetOrientation(&LocalOrientation);  // 0x18

    // The script's transform is composed ONTO the stored starting one, so a script written
    // around the origin lands wherever the setup put the camera.
    Transform Local;
    Local.Rotation = LocalOrientation;
    Local.Translation = LocalPosition;
    Transform World;
    ScriptCameraMathEngine()->MulTransform(World, AsTransform(Orientation), Local);

    FSpaceCamera* const Base = this;
    Base->World = World.Rotation;
    Base->WorldPos = World.Translation;
    Base->bViewDirty = 1;
}

char const* FScriptCamera::GetName()
{
    // 0x0051e070.
    return ScriptCameraName();
}
