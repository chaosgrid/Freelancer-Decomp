// ScriptCamera: the in-flight camera a Thorn script drives (cutscenes, tradelane rides, jump
// sequences).
//
// Retail: freelancer.exe, Client\space\scriptcam.cpp (printed by the load-failure warning).

#pragma once

// Vtable 0x005dc164 is identical to CGameCamera's 0x005dbf5c in every slot except five, so
// ScriptCamera derives from CGameCamera directly -- NOT from CHUDCamera. The five overrides:
//
//   0x54  0x0051e070   the class name, "ScriptCamera"
//   0x60  0x0051e810   "is this camera finished?"
//   0x64  0x0051e4c0   activate: build the script and bind its entities
//   0x68  0x0051e660   deactivate: tear the script down again
//   0x6c  0x0051e740   per-frame update
//
// The camera owns two heap objects, and both are DACOM components: their shared slot 0 returns
// the IID "1.11_IGeoTransformControl" (read at 0x0051e830), which is how a Thorn script moves
// something. One drives the camera itself, the other drives the object the script calls
// `main_object`. So a script animates two transforms and the camera reads them back.

#include "Space/Cameras/space_camera_game.h"

#include "Thorn/Controls.h"

#include <stddef.h>

struct IScriptEngine; // thorn_iface.h

// The DACOM plumbing the two sinks share: QueryInterface (LAB_0051e830), AddRef (LAB_0051e8e0)
// and Release (LAB_0041a800), the first three slots of both retail vtables.
struct CScriptCamSink : IGeoTransformControl
{
    //                              // +0x00  vtable
    int            m_RefCount;        // +0x04  1

    CScriptCamSink() : m_RefCount(1) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out);
    unsigned long DACOM_API AddRef();
    unsigned long DACOM_API Release();
};

// The camera's own transform sink -- retail's 0x38-byte heap object with vtable 0x005dc140.
// Its ctor sets only the vtable and the reference count; the Csys is left uninitialised because
// the script writes it before anything reads it.
//
// Position comes first and orientation second (the accessors use this+8 and this+0x14) -- the
// reverse of the nine-then-three layout the camera and the math engine use.
struct CScriptCamTransform : CScriptCamSink
{
    Vector          m_Position;     // +0x08  slot 0x0c writes it, slot 0x14 reads it
    Matrix         m_Orientation;     // +0x14  slot 0x10 writes it, slot 0x18 reads it

    Genresult DACOM_API SetPosition(const Vector* position3);
    Genresult DACOM_API SetOrientation(const Matrix* orientation9);
    Genresult DACOM_API GetPosition(Vector* outPosition3);
    Genresult DACOM_API GetOrientation(Matrix* outOrientation9);
};

// The transform sink for `main_object` -- retail's 0x70-byte heap object with vtable 0x005dc1f8.
// Unlike the camera's, this one is fully initialised by the ctor (two identity Csys) and carries
// a watcher on the object it drives, which is why the destructor has to unhook it.
struct CScriptCamObjectTransform : CScriptCamSink
{
    //                              // +0x00  vtable 0x005dc1f8; same slot 0 as the camera's sink
    BaseWatcher    m_Watched;         // +0x08  BaseWatcher on the driven object
    Matrix         m_OrientationA;    // +0x10  identity
    Vector          m_PositionA;    // +0x34  zero
    Matrix         m_OrientationB;    // +0x40  identity
    Vector          m_PositionB;    // +0x64  zero

    CScriptCamObjectTransform();

    // Both setters are LAB_00451370, a `return 0` stub shared by twenty-one vtable slots across
    // the exe: this sink silently discards everything written to it.
    Genresult DACOM_API SetPosition(const Vector* position3);
    Genresult DACOM_API SetOrientation(const Matrix* orientation9);
    Genresult DACOM_API GetPosition(Vector* outPosition3);
    Genresult DACOM_API GetOrientation(Matrix* outOrientation9);
};

// The longest script name the camera will hold. Retail clamps the copy at 0x103 characters and
// then writes the terminator, so the buffer is 0x104 and the name is always terminated.
enum { SCRIPT_CAMERA_NAME_MAX = 0x103, SCRIPT_CAMERA_NAME_BYTES = 0x104 };

struct CScriptCamera : CGameCamera
{
    // 0x0051dfc0. Releases the two sinks and unhooks both watchers. Retail's destructor does NOT
    // release the script engine (slot 0x68 is expected to have); the port matches that.
    ~CScriptCamera();
    char const* GetName() override;
    bool IsFinished() override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;


    // +0x0f4 (retail +0x0f8)  the live IScriptEngine, or null when no script is loaded. Released through its own
    // slot 8; the two entity handles below are handed back through its slot 0x34 first.
    IScriptEngine*             m_Script;

    CScriptCamTransform*       m_CameraTransform; // +0x0f8 (retail +0x0fc)  operator new(0x38)
    CScriptCamObjectTransform* m_ObjectTransform; // +0xfc (retail +0x100)  operator new(0x70)

    int                        m_CameraEntity;    // +0x100 (retail +0x104)  script entity handle, -1 when unbound
    int                        m_ObjectEntity;    // +0x104 (retail +0x108)  script entity handle, -1 when unbound

    unsigned                   m_NameLength;      // +0x108 (retail +0x10c)
    char                       m_Name[SCRIPT_CAMERA_NAME_BYTES];   // +0x10c .. +0x210 (retail +0x110 .. +0x214)

    // +0x210 (retail +0x214)  the transform the script starts from: a 3x3 orientation followed by a position,
    // copied in as one run of twelve floats.
    Matrix                     m_Orientation;
    Vector                      m_Position;     // +0x234 .. +0x240 (retail +0x238 .. +0x244)

    // 0x0051e100. Runs the CGameCamera ctor, then allocates the two transform sinks. Either
    // allocation may fail and retail simply stores the null -- so may this.
    void Construct();

    // 0x0051e3b0. Points the camera at an object, under a script name, from a starting transform.
    // Every argument is optional:
    //
    //   * a script already loaded is torn down first (both entity handles returned, engine released,
    //     name cleared, object watcher unhooked) -- so this doubles as the reset;
    //   * a null Object unbinds the watcher;
    //   * a null ScriptName clears the name;
    //   * a null Transform12 leaves the stored transform alone.
    //
    // Transform12 is twelve floats: nine of orientation then three of position.
    void Setup(const char* scriptName, IObjRW* object, const float* transform12);
};

// Offsets from the ctor (0x0051e100), dtor (0x0051dfc0) and setup (0x0051e3b0); sizes from
// retail's operator new calls.
static_assert(sizeof(CScriptCamTransform) == 0x38, "the camera transform sink is 0x38");
static_assert(offsetof(CScriptCamTransform, m_RefCount) == 0x04, "SCT +0x04");
static_assert(offsetof(CScriptCamTransform, m_Position) == 0x08, "SCT +0x08");
static_assert(offsetof(CScriptCamTransform, m_Orientation) == 0x14, "SCT +0x14");

static_assert(sizeof(CScriptCamObjectTransform) == 0x70, "the object transform sink is 0x70");
static_assert(offsetof(CScriptCamObjectTransform, m_RefCount) == 0x04, "SCOT +0x04");
static_assert(offsetof(CScriptCamObjectTransform, m_Watched) == 0x08, "SCOT +0x08");
static_assert(offsetof(CScriptCamObjectTransform, m_OrientationA) == 0x10, "SCOT +0x10");
static_assert(offsetof(CScriptCamObjectTransform, m_PositionA) == 0x34, "SCOT +0x34");
static_assert(offsetof(CScriptCamObjectTransform, m_OrientationB) == 0x40, "SCOT +0x40");
static_assert(offsetof(CScriptCamObjectTransform, m_PositionB) == 0x64, "SCOT +0x64");

static_assert(offsetof(CScriptCamera, m_Script) == 0x0f4, "SC +0x0f4");
static_assert(offsetof(CScriptCamera, m_CameraTransform) == 0x0f8, "SC +0x0f8");
static_assert(offsetof(CScriptCamera, m_ObjectTransform) == 0xfc, "SC +0xfc");
static_assert(offsetof(CScriptCamera, m_CameraEntity) == 0x100, "SC +0x100");
static_assert(offsetof(CScriptCamera, m_ObjectEntity) == 0x104, "SC +0x104");
static_assert(offsetof(CScriptCamera, m_NameLength) == 0x108, "SC +0x108");
static_assert(offsetof(CScriptCamera, m_Name) == 0x10c, "SC +0x10c");

// The name buffer runs right up against the transform: 0x10c + 0x104 == 0x210.
static_assert(offsetof(CScriptCamera, m_Orientation) == 0x210, "SC +0x210");
static_assert(offsetof(CScriptCamera, m_Position) == 0x234, "SC +0x234");
static_assert(sizeof(CScriptCamera) == 0x240, "ScriptCamera is 0x240 (retail 0x244)");


// Slot 0x54 (0x0051e070): the literal "ScriptCamera".
const char* ScriptCameraName();

// Both sinks implement the seven slots of DACOM IGeoTransformControl:
//
//   0x00  QueryInterface -- shared, LAB_0051e830; answers only "1.11_IGeoTransformControl"
//   0x04  AddRef         -- shared, LAB_0051e8e0
//   0x08  Release        -- shared, LAB_0041a800; frees the object when the count hits zero
//   0x0c  SetPosition
//   0x10  SetOrientation
//   0x14  GetPosition
//   0x18  GetOrientation
//
// The OBJECT sink is READ-ONLY (both setters are the LAB_00451370 stub): a script can ask where
// `main_object` is but cannot move it.
