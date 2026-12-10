// ScriptCamera: the in-flight camera a Thorn script drives (cutscenes, tradelane rides, jump
// sequences).
//
// Retail: freelancer.exe, Client\space\scriptcam.cpp (printed by the load-failure warning).

#pragma once

// ScriptCamera matches CGameCamera in every method except five, so it derives from CGameCamera
// directly -- NOT from CHUDCamera. The five overrides:
//
//   GetName()     the class name, "ScriptCamera"
//   IsFinished()  "is this camera finished?"
//   Activate()    build the script and bind its entities
//   Deactivate()  tear the script down again
//   Update()      per-frame update
//
// The camera owns two heap objects, and both are DACOM components: their shared QueryInterface
// answers the IID "1.11_IGeoTransformControl", which is how a Thorn script moves something. One drives the camera itself, the other drives the object the script calls
// `main_object`. So a script animates two transforms and the camera reads them back.

#include "GameCam.h"
#include "Thorn/Thorn.h"

#include "Thorn/Controls.h"

#include <stddef.h>

struct IScriptEngine; // Thorn.h

// The DACOM plumbing the two sinks share: QueryInterface, AddRef and Release.
struct CScriptCamSink : IGeoTransformControl
{
private:
    int            m_RefCount;

public:
    CScriptCamSink() : m_RefCount(1) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out);
    unsigned long DACOM_API AddRef();
    unsigned long DACOM_API Release();
};

// The camera's own transform sink. Its constructor sets only the reference count; the position
// and orientation are left uninitialised because the script writes them before anything reads
// them.
//
// Position comes first and orientation second -- the reverse of the nine-then-three order the
// camera and the math engine use.
struct CScriptCamTransform : CScriptCamSink
{
private:
    Vector          m_Position;     // SetPosition() writes it, GetPosition() reads it
    Matrix         m_Orientation;     // SetOrientation() writes it, GetOrientation() reads it

public:
    Genresult DACOM_API SetPosition(const Vector* position3);
    Genresult DACOM_API SetOrientation(const Matrix* orientation9);
    Genresult DACOM_API GetPosition(Vector* outPosition3);
    Genresult DACOM_API GetOrientation(Matrix* outOrientation9);
};

// The transform sink for `main_object`. Unlike the camera's, this one is fully initialised by
// the constructor (two identity transforms) and carries a watcher on the object it drives,
// which is why the destructor has to unhook it.
struct CScriptCamObjectTransform : CScriptCamSink
{
private:
    BaseWatcher    m_Watched;             // BaseWatcher on the driven object
    Transform      m_ReferenceFrame;      // the frame Get* report in; identity
    Matrix         m_ObjectOrientation;   // the object's last orientation; identity
    Vector         m_ObjectPosition;      // the object's last position; zero

public:
    CScriptCamObjectTransform();

    BaseWatcher const& GetWatched() const { return m_Watched; }
    BaseWatcher& GetWatched() { return m_Watched; }
    void SetReferenceOrientation(Matrix const& value) { m_ReferenceFrame.rotation = value; }
    void SetReferencePosition(Vector const& value) { m_ReferenceFrame.translation = value; }

    // Both setters are a `return 0` stub: this sink silently discards everything written to it.
    Genresult DACOM_API SetPosition(const Vector* position3);
    Genresult DACOM_API SetOrientation(const Matrix* orientation9);
    Genresult DACOM_API GetPosition(Vector* outPosition3);
    Genresult DACOM_API GetOrientation(Matrix* outOrientation9);
};

// The longest script name the camera will hold. The copy is clamped at 0x103 characters and
// then the terminator written, so the buffer is 0x104 and the name is always terminated.
enum { SCRIPT_CAMERA_NAME_MAX = 0x103, SCRIPT_CAMERA_NAME_BYTES = 0x104 };

struct CScriptCamera : CGameCamera
{
    // Releases the two sinks and unhooks both watchers. As in the original, the destructor does
    // NOT release the script engine (Deactivate() is expected to have).
    ~CScriptCamera();
    char const* GetName() override;
    bool IsFinished() override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;


private:
    // The live IScriptEngine, or null when no script is loaded. Released through Release(); the
    // two entity handles below are handed back through DetachEntity() first.
    IScriptEngine*             m_Script;

    CScriptCamTransform*       m_CameraTransform; // the camera's transform sink
    CScriptCamObjectTransform* m_ObjectTransform; // the `main_object` transform sink

    int                        m_CameraEntity;    // script entity handle, -1 when unbound
    int                        m_ObjectEntity;    // script entity handle, -1 when unbound

    unsigned                   m_NameLength;
    char                       m_Name[SCRIPT_CAMERA_NAME_BYTES];

    // The transform the script starts from.
    Transform                  m_StartTransform;

public:
    // Runs the CGameCamera constructor, then allocates the two transform sinks. Either
    // allocation may fail and the null is simply stored, as in the original.
    void Construct();

    // Points the camera at an object, under a script name, from a starting transform.
    // Every argument is optional:
    //
    //   * a script already loaded is torn down first (both entity handles returned, engine released,
    //     name cleared, object watcher unhooked) -- so this doubles as the reset;
    //   * a null `object` unbinds the watcher;
    //   * a null `scriptName` clears the name;
    //   * a null `transform` leaves the stored transform alone.
    void Setup(const char* scriptName, IObjRW* object, const Transform* transform);

private:
    // The shared head of the setup and the deactivate: hand both entity handles back to the
    // script engine, release it, and forget the name and the driven object.
    void TearDownScript();
};


// The literal "ScriptCamera".
const char* ScriptCameraName();

// Both sinks implement the seven methods of DACOM IGeoTransformControl:
//
//   QueryInterface -- shared; answers only "1.11_IGeoTransformControl"
//   AddRef         -- shared
//   Release        -- shared; frees the object when the count hits zero
//   SetPosition
//   SetOrientation
//   GetPosition
//   GetOrientation
//
// The OBJECT sink is READ-ONLY (both setters are a stub): a script can ask where `main_object`
// is but cannot move it.
