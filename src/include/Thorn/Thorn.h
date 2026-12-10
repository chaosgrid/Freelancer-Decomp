// The published layouts of thorn.dll: the motion-path, parameter-curve, script-engine and save /
// load parser interfaces, the entity snapshot and light properties, and the event descriptors of
// the Thorn scene format.
//
// Retail: thorn.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "Render/D3DLight8.h"

// A motion path (SplinePath.cpp CSplinePath). T is the path parameter.
struct IMotionPath : IDAComponent
{
    virtual Genresult DACOM_API GetTransformAt(float t, Transform* outXform) = 0;      // 3x3 + pos
    virtual Genresult DACOM_API GetPositionAt(float t, Vector* outVec3) = 0;
    virtual Genresult DACOM_API GetOrientationAt(float t, Quaternion* outQuat) = 0;     // quaternion
    virtual Genresult DACOM_API GetTangentAt(float t, Vector* outVec3) = 0;         // LOOK_AT direction
    // *outLength = the un-normalised total arc length of the spline; -1 when the inner spline
    // core has not been created yet.
    virtual Genresult DACOM_API GetPathLength(float* outLength) = 0;
};


// thorn.dll public ABI: IScriptEngine, the THN playback engine other modules drive.
// See docs/re/thorn.md. The rest of the Thorn internals stay in
// src/Engine/Thorn/ThornInternal.h.
//
// Every user, thorn.dll's own sources included, reaches this header as "Thorn/Thorn.h". The
// module keeps no header of that name in src/Engine/Thorn, so inside the module the include cannot
// resolve to another file.
//
// Common (RoomData.cpp) and freelancer's Gf script layer (Script.cpp, ScriptSequence.cpp,
// ScriptSpawn.cpp, the CThorn* component classes in Thorn*.cpp and Script{Light,Psys,Sound}.cpp,
// CharacterObject.cpp, ScriptCamera.cpp) both drive this interface (docs/cross_dll_protocol.md).

// ---------------------------------------------------------------------------------------
// Entity and event records the slots below hand out and take in. Declared here once, for
// thorn.dll (src/Engine/Thorn/ThornScene.h) and freelancer's Gf script layer (Script.h,
// Thorn*.h, Script{Light,Psys,Sound}.h); no module may keep a private copy.
// ---------------------------------------------------------------------------------------

// Entity types (ThornEntitySnap::Type), one per entity constructor of the scene loader; see
// thorn_thn_format.md.
static const int THORN_ENTITY_COMPOUND = 1;
static const int THORN_ENTITY_DEFORMABLE = 2;
static const int THORN_ENTITY_CAMERA = 3;
static const int THORN_ENTITY_MONITOR = 4;
static const int THORN_ENTITY_LIGHT = 5;
static const int THORN_ENTITY_SOUND = 6;
static const int THORN_ENTITY_MARKER = 7;
static const int THORN_ENTITY_HARDPOINT = 8;
static const int THORN_ENTITY_SCENE = 9;
static const int THORN_ENTITY_SUB_SCENE = 10;
static const int THORN_ENTITY_MOTION_PATH = 11;
static const int THORN_ENTITY_DELETED = 12; // script keyword DELETED; never a live entity
static const int THORN_ENTITY_PSYS = 13;

// Event types (ThornEventDesc::Type), the cases of the load parser's event switch.
static const int THORN_EVENT_TYPE_MIN = 1;
static const int THORN_EVENT_TYPE_MAX = 19;
static const int THORN_TYPE_USER_EVENT = 1;
static const int THORN_TYPE_SET_CAMERA = 2;
static const int THORN_TYPE_START_SOUND = 3;
static const int THORN_TYPE_LIGHT_PROP_ANIM = 4;
static const int THORN_TYPE_CAMERA_PROP_ANIM = 5;
static const int THORN_TYPE_PATH_ANIM = 6;
static const int THORN_TYPE_SPATIAL_PROP_ANIM = 7;
static const int THORN_TYPE_ATTACH_ENTITY = 8;
static const int THORN_TYPE_CONNECT_HARDPOINTS = 9;
static const int THORN_TYPE_START_MOTION = 10;
static const int THORN_TYPE_START_IK = 11;
static const int THORN_TYPE_START_SUB_SCENE = 12;
static const int THORN_TYPE_START_PSYS = 13;
static const int THORN_TYPE_PSYS_PROP_ANIM = 14;
static const int THORN_TYPE_AUDIO_PROP_ANIM = 15;
static const int THORN_TYPE_FOG_PROP_ANIM = 16;
static const int THORN_TYPE_REVERB_PROP_ANIM = 17;
static const int THORN_TYPE_FLOOR_HEIGHT_ANIM = 18;
static const int THORN_TYPE_SUBTITLE = 19;
// Script keyword START: a SOUND primary becomes START_SOUND, any other START_MOTION (the load parser).
static const int THORN_TYPE_SCRIPT_START = 23;

// ThornLightProps::Type, the script keywords L_POINT / L_SPOT / L_DIRECT.
enum ThornLightType
{
    THORN_LIGHT_POINT = 1,
    THORN_LIGHT_SPOT = 2,
    THORN_LIGHT_DIRECT = 3,
};

// Light properties, 0x24 words. Color holds truncated integers; cutoff and theta are stored in
// radians. The LIGHT entity's descriptor tail (+0x44) and the light event's target.
struct ThornLightProps
{
    int Color[3];
    Vector Direction;
    float ScriptRange;
    float ScriptCutoff;
    int On;
    int Infinite;
    // The light handed to the light control. Its Position and Direction are not used; Phi
    // holds the cutoff angle.
    D3DLight8 D3d;
};

static_assert(sizeof(ThornLightProps) == 0x90, "FUN_06f27fe0 lightprops is 0x24 dwords");
static_assert(offsetof(ThornLightProps, D3d) == 0x28, "ThornLightProps D3DLIGHT8 at +0x28");

// The text persistence facet that MOTION_PATH descriptors hold.
struct IPersistString : IDAComponent
{
    virtual Genresult DACOM_API Load(const char* text) = 0;
    virtual Genresult DACOM_API Save(char* buffer, unsigned long size) = 0;
    virtual unsigned long DACOM_API EstimateSize() = 0;
};

// The MOTION_PATH entity's descriptor tail: the path type name and the path's persistence
// interface. The original keeps a string object there; here it is a plain pointer.
struct ThornMotionPathDesc
{
    const char* PathType;
    IPersistString* MotionPath;
};

// ThornEntitySnap::Flags bits, the script keywords of an entity's `flags` key. Bits 2, 4 and 8
// mean something different per entity type.
enum ThornEntityFlag
{
    THORN_ENTITY_FLAG_REFERENCE = 0x01,         // REFERENCE
    THORN_ENTITY_FLAG_HIDDEN = 0x10,            // HIDDEN
    THORN_ENTITY_FLAG_LIT_AMBIENT = 0x02,        // LIT_AMBIENT: COMPOUND / DEFORMABLE / PSYS
    THORN_ENTITY_FLAG_LIT_DYNAMIC = 0x04,        // LIT_DYNAMIC: COMPOUND / DEFORMABLE / PSYS
    THORN_ENTITY_FLAG_SOUND_SPATIAL = 0x02,      // SPATIAL: SOUND
    THORN_ENTITY_FLAG_SOUND_STREAM = 0x04,       // STREAM: SOUND
    THORN_ENTITY_FLAG_SOUND_LOOP = 0x08,         // LOOP: SOUND
    THORN_ENTITY_FLAG_FOG_PROPS_REMOVED = 0x20,   // FOG_PROPS_REMOVED: SCENE
};

// Axis ids of a SCENE's up / front and of LOOK_AT / axis-rotation events, the script keywords
// X_AXIS .. NEG_Z_AXIS. 6 in a scene descriptor means "not given" (replaced when the entity is built).
enum ThornAxis
{
    THORN_AXIS_X = 0,
    THORN_AXIS_Y = 1,
    THORN_AXIS_Z = 2,
    THORN_AXIS_NEG_X = 3,
    THORN_AXIS_NEG_Y = 4,
    THORN_AXIS_NEG_Z = 5,
    THORN_AXIS_UNSET = 6,
};

// An entity descriptor: IScriptEngine::GetEntityDescInOrder / GetEntityDesc hand out the one
// the entity holds, AddEntity / UpdateEntity take one in. Each entity keeps it contiguous and
// its ApplyDesc copies the tail in whole, so the tail that follows the common 0x44 bytes is the
// one the descriptor was loaded with. The tail is read by type:
//   CAMERA / MONITOR  +0x44 fovh, near, far, aspect
//   COMPOUND / DEFORMABLE +0x44 floor height
//   LIGHT             +0x44 ThornLightProps (0x90)
//   SOUND             +0x44 eight audio floats
//   PSYS              +0x44 the sparam
//   SCENE             +0x44 the 15-word fog/reverb blob
//   MOTION_PATH       +0x44 ThornMotionPathDesc

// The CAMERA / MONITOR tail of an entity descriptor (ThornEntitySnap::Camera).
struct ThornCameraProps
{
    float Fovh;
    float NearPlane;
    float FarPlane;
    float Aspect;
};

struct ThornEntitySnap
{
    int Type;             // +0x00 THORN_ENTITY_*
    int Flags;            // +0x04 bit 0: a reference entity (resolved, not created)
    Vector Pos;           // +0x08
    Matrix Orient;        // +0x14
    char* Name;           // +0x38 the entity's name in the script
    char* TemplateName;   // +0x3c the template (archetype nickname, "PlayerShip", ...)
    unsigned char LtGrp;  // +0x40
    unsigned char SrtGrp; // +0x41
    unsigned char UsrFlg; // +0x42
    union
    {
        ThornCameraProps Camera;
        float FloorHeight;
        ThornLightProps Light;
        float Audio[8];
        float PsysSparam;
        unsigned int SceneBlob[15];
        ThornMotionPathDesc MotionPath;
        float Extra[36]; // the raw tail
    };
};

static_assert(sizeof(void*) != 4 || sizeof(ThornEntitySnap) == 0xd4,
              "the common 0x44 bytes plus the largest tail, the LIGHT props");

// The 80-bit x87 result of a curve evaluation, passed out as raw bytes.
struct ThornExtendedProgress
{
    unsigned char Bytes[10];
};

// A parametric curve: maps a time in [0,1] to a value through keys. The last two methods are
// port additions that hand out the extended-precision result.
struct IParamCurve : IDAComponent
{
    virtual float DACOM_API Evaluate(float t) = 0;
    virtual unsigned char DACOM_API ReplaceKey(int id, float f0, float f1, float f2,
                                               float f3) = 0;
    virtual unsigned char DACOM_API ReadKey(int id, float* out0, float* out1, float* out2,
                                            float* out3) = 0;
    virtual int DACOM_API AddKey(float f0, float f1, float f2, float f3) = 0;
    virtual unsigned char DACOM_API DeleteKey(int id) = 0;
    virtual unsigned int DACOM_API GetKeyCount() = 0;
    virtual int DACOM_API GetKeyID(int index) = 0;
    virtual const char* DACOM_API GetClassID() = 0;
    virtual const char* DACOM_API GetDisplayName() = 0;
    // Evaluate((elapsed % period) / period), with a signed remainder.
    virtual float DACOM_API WrapEvaluate(int elapsed, int period) = 0;
    virtual void DACOM_API Rebuild() = 0;
    virtual ~IParamCurve() {}
    virtual int DACOM_API Slot15PersistStub(void* unused) = 0;
    virtual int DACOM_API Slot16PersistStub(void* unused) = 0;
    virtual void DACOM_API EvaluateToExtended(const float* t, ThornExtendedProgress* output) = 0;
    virtual void DACOM_API WrapEvaluateToExtended(int a, int b, ThornExtendedProgress* output) = 0;
};

// The common eleven-word event descriptor, which the event holds and copies in whole.
// IScriptEngine::GetEventByIndex / GetEventByID hand out the event's, AddEvent takes one in.
struct ThornEventDesc
{
    int Type;           // +0x00 THORN_TYPE_*
    int StartMs;        // +0x04
    int Flags;          // +0x08 bit 1 "loop" for START_MOTION
    int EventFlags;     // +0x0c
    // +0x10: 0 from the Lua event loader and copied with the descriptor; nothing reads it.
    int Field10;
    int UniqueID;       // +0x14
    int DurationMs;     // +0x18
    int PrimaryIndex;   // +0x1c the entity the event drives
    int SecondaryIndex; // +0x20
    IParamCurve* ParamCurve; // +0x24 curve, or null
    int ParamCurvePeriod;        // +0x28 the pcurve_period key, truncated to an integer
};

static_assert(sizeof(void*) != 4 || sizeof(ThornEventDesc) == 0x2c,
              "eleven dwords (FUN_06f438c0 copies 0xb)");

// PATH_MOTION: the event copies the eight payload words; its getter hands out the live
// descriptor.
struct ThornPathEventDesc : ThornEventDesc
{
    float StartPercent;
    float StopPercent;
    float PercentDelta;
    Vector Offset;
    int LookAtUpAxis;
    int LookAtFrontAxis;
};

// CAMERA_PROP: the event copies the mask and fovh/aspect/near/far; its getter returns this same
// live sixteen-word descriptor.
struct ThornCameraEventDesc : ThornEventDesc
{
    int Mask;
    float Target[4];
};

// USER_EVENT: the event copies the payload as an opaque word.
// The Lua user_event_string is passed separately to the load-time COM context;
// it does not fill this word, which the loader sets to zero.
struct ThornUserEventDesc : ThornEventDesc
{
    // Opaque external representation: Thorn copies these bits without interpreting them.
    // Thorn does not own any pointer represented by this word.
    unsigned int ExternalPayloadWord;
};

// ATTACH_ENTITY: the tail the loader writes and the event's tick reads.
struct ThornAttachEventDesc : ThornEventDesc
{
    Vector Offset;
    int TargetType;
    int UpAxis;
    int FrontAxis;
    const char* TargetPart;
};

// START_SOUND: the event copies SoundStartTime and its getter hands the descriptor to the
// client, which computes the playback offset = SoundStartTime - StartMs + TimeMs.
struct ThornSoundEventDesc : ThornEventDesc
{
    int SoundStartTime;
};

// START_SUB_SCENE: the event copies StartTime; its getter hands out all twelve words.
struct ThornSubSceneEventDesc : ThornEventDesc
{
    float StartTime;
};

// SUBTITLE: the event stores Strid; its getter hands out the complete twelve-word descriptor.
struct ThornSubtitleEventDesc : ThornEventDesc
{
    unsigned int Strid;
};

// START_MOTION's descriptor, filled by the loader's Lua reads and copied by the event. This is
// what ICompoundControl's motion methods receive for a motion event and what
// IScriptEngine::GetEventByIndex / GetEventByID hand out.
struct ThornMotionEventDesc : ThornEventDesc
{
    float StartTime;              // "start_time"
    float TransTime;              // "trans_time"
    float TimeScale;              // "time_scale"
    float Weight;                 // "weight"
    char const* Animation;        // "animation" (the script name CharacterInfo knows)
    // Not set by the Lua loader; the event copies it; the client's StartMotion ignores it.
    unsigned char Field40;
    float Heading;                // "heading"
    char const* LockedBone;       // "locked_bone"
    float TransScale;             // "trans_scale"
    // Not set by the Lua loader; the event copies it; the client's StartMotion ignores it.
    int Field50;
};

// START_IK's descriptor as the event hands it out, filled from the loader's input. This is what
// IIKControl receives and what IScriptEngine::GetEventByIndex / GetEventByID hand out for an IK
// event. It is NOT the loader's input record (ThornScene.h ThornIkEventDesc): the event drops
// the input's "ik_id" and puts its own address in Key -- the key freelancer's Thorn_Deformable
// matches a stop or an update against.
// Defaults when Type is not START_IK: count 0, up 1, front 5, damping 1.0, both bytes 0,
// transition 1.0, target type 0, both names null.
struct ThornStartIkDesc : ThornEventDesc
{
    void const* Key;              // the event object itself
    int CountToRoot;              // "count_to_root"
    int LookAtUpAxis;             // "up"
    int LookAtFrontAxis;          // "front"
    float Damping;                // "damping"
    unsigned char PointAt;       // "point_at"
    unsigned char MoveTo;        // "move_to"
    float TransitionDuration;     // "transition_duration"
    char const* EndEffector;      // "end_effector" (c_str of the event's copy)
    char const* TargetPart;       // "target_part"
    int TargetType;               // "target_type"
};

// CONNECT_HARDPOINTS' descriptor, as ICompoundControl's connect methods receive it
// (CThornEvent::PackConnectDesc). freelancer reads exactly these four fields: Thorn_Compound
// hands (PrimaryIndex, Hardpoint, SecondaryIndex, ParentHardpoint) on; Thorn_Deformable swaps
// the pairs.
struct ThornConnectEventDesc : ThornEventDesc
{
    char const* Hardpoint;       // on the primary entity
    char const* ParentHardpoint;  // on the secondary entity
};

// ThornFog8::Mode, the script keywords F_NONE / F_EXP / F_EXP2 / F_LINEAR.
enum ThornFogMode
{
    THORN_FOG_NONE = 0,
    THORN_FOG_EXP = 1,
    THORN_FOG_EXP2 = 2,
    THORN_FOG_LINEAR = 3,
};

// Fog property bits of a SCENE's fog keys and of START_FOG_PROP_ANIM masks.
enum ThornFogBit
{
    THORN_FOG_BIT_ON = 0x01,      // fogon
    THORN_FOG_BIT_TABLE = 0x02,   // fogtable
    THORN_FOG_BIT_COLOR = 0x04,   // fogcolor
    THORN_FOG_BIT_MODE = 0x08,    // fogmode
    THORN_FOG_BIT_START = 0x10,   // fogstart
    THORN_FOG_BIT_END = 0x20,     // fogend
    THORN_FOG_BIT_DENSITY = 0x40, // fogdensity
};

// The eight-word fog record of fog events, their captures and SCENE entities.
struct ThornFog8
{
    unsigned char On;
    unsigned char Table;
    unsigned char Pad[2];
    int Color[3];
    unsigned int Mode;
    float Start;
    float End;
    float Density;
};

static_assert(sizeof(ThornFog8) == 32, "fog 8-dword record");
static_assert(offsetof(ThornFog8, Color) == 0x04, "FThornFog8 colour +0x04");
static_assert(offsetof(ThornFog8, Mode) == 0x10, "FThornFog8 mode +0x10");
static_assert(offsetof(ThornFog8, Start) == 0x14, "FThornFog8 start +0x14");
static_assert(offsetof(ThornFog8, Density) == 0x1c, "FThornFog8 density +0x1c");

// SPATIAL_PROP_ANIM: the event stores orientation/position, quaternion and axis/target data;
// its getter hands out all thirty-two words.
struct ThornSpatialEventDesc : ThornEventDesc
{
    int Mask;
    Matrix Orient;
    Vector Position;
    ::Quaternion Rotation;
    float AxisRotAngle;
    int AxisRotAxis;
    const char* TargetPart;
    int TargetType;
};

// LIGHT_PROP_ANIM: the event copies the mask and 36 raw target words; its getter returns the
// live 48-word descriptor.
struct ThornLightEventDesc : ThornEventDesc
{
    int Mask;
    ThornLightProps Target;
};

// Reverb property bits of a SCENE's reverb keys and of START_REVERB_PROP_ANIM masks.
enum ThornReverbBit
{
    THORN_REVERB_BIT_ENVIRONMENT = 0x1, // env
    THORN_REVERB_BIT_VOLUME = 0x2,      // vol
    THORN_REVERB_BIT_DECAY = 0x4,       // decay
    THORN_REVERB_BIT_DAMPING = 0x8,     // damping
};

// REVERB_PROP_ANIM: the event copies the mask plus four raw words; its getter hands out the
// environment as integer bits and three floats.
struct ThornReverb4
{
    unsigned int Environment;
    float Volume;
    float Decay;
    float Damping;
};

struct ThornReverbEventDesc : ThornEventDesc
{
    int Mask;
    ThornReverb4 Target;
};

// Audio property bits of START_AUDIO_PROP_ANIM masks (the `audioprops` keys).
enum ThornAudioBit
{
    THORN_AUDIO_BIT_ATTENUATION = 0x01, // attenuation
    THORN_AUDIO_BIT_PAN = 0x02,         // pan
    THORN_AUDIO_BIT_DMIN = 0x04,        // dmin
    THORN_AUDIO_BIT_DMAX = 0x08,        // dmax
    THORN_AUDIO_BIT_AIN = 0x10,         // ain
    THORN_AUDIO_BIT_AOUT = 0x20,        // aout
    THORN_AUDIO_BIT_ATOUT = 0x40,       // atout
    THORN_AUDIO_BIT_RMIX = 0x80,        // rmix
};

// AUDIO_PROP_ANIM: the event copies the mask and eight raw target words; its getter returns the
// complete twenty-word descriptor. ain/aout keep their integer bits.
struct ThornAudio8
{
    float Attenuation;
    float Pan;
    float Dmin;
    float Dmax;
    int Ain;
    int Aout;
    float Atout;
    float Rmix;
};

struct ThornAudioPropEventDesc : ThornEventDesc
{
    int Mask;
    ThornAudio8 Target;
};

// START_PSYS_PROP_ANIM mask bit: the `psysprops` key sparam.
enum ThornPsysBit
{
    THORN_PSYS_BIT_SPARAM = 0x1,
};

// PSYS_PROP_ANIM: the event stores the mask and sparam; its getter hands out both after the
// common eleven words.
struct ThornPsysPropEventDesc : ThornEventDesc
{
    int Mask;
    float Sparam;
};

// FOG_PROP_ANIM: the event copies the mask and eight payload words; its getter hands out the
// contiguous twenty-word descriptor.
struct ThornFogEventDesc : ThornEventDesc
{
    int Mask;
    ThornFog8 Target;
};

// FLOOR_HEIGHT_ANIM: the event copies the height, the target name and type; its getter hands
// out all fourteen words.
struct ThornFloorEventDesc : ThornEventDesc
{
    float FloorHeight;
    const char* TargetPart;
    int TargetType;
};

// The context a caller hands to IScriptEngine::SetComContext, stored directly (no
// QueryInterface). Its IID and provider are not known. This is distinct from
// IUserEventControl. descriptor is the complete event packet, including the type-specific
// trailing words.
struct IThornComContext : IDAComponent
{
    // The loader ignores the result.
    virtual Genresult DACOM_API SetUserEventString(ThornUserEventDesc* descriptor, const char* string) = 0;
    virtual Genresult DACOM_API GetUserEventString(ThornUserEventDesc* descriptor, char* buffer, unsigned int size) = 0;
    virtual unsigned int DACOM_API GetUserEventStringLength(ThornUserEventDesc* descriptor) = 0;
};

// A borrowed load parser. Destroy is used only for the temporary default parser.
struct IScriptEngine;
struct IFileSystem;
struct IThornLoadParser
{
    virtual void* DACOM_API Destroy(unsigned int flags) = 0;
    virtual unsigned int DACOM_API GetEntityCount() = 0;
    virtual unsigned int DACOM_API GetEventCount() = 0;
    virtual unsigned int DACOM_API GetDuration() = 0;
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API Build(IFileSystem* fileSystem, IScriptEngine* engine,
                                      IThornComContext* comContext) = 0;
};

// A borrowed save parser.
struct IScriptEngine;
struct IFileSystem;
struct IThornSaveParser
{
    virtual void DACOM_API SetEntityCount(unsigned int count) = 0;
    virtual void DACOM_API SetEventCount(unsigned int count) = 0;
    virtual void DACOM_API SetDuration(unsigned int ms) = 0;
    virtual Genresult DACOM_API Save(IFileSystem* fileSystem, IScriptEngine* engine,
                                     IThornComContext* comContext) = 0;
};

// The THN script engine, implemented by thorn's CScriptEngine (ScriptEngine.cpp). Names come
// from what the original methods do; Slot3, Slot25Start and Slot27..Slot30 are stubs or an
// alias whose purpose is not known and keep placeholder names.
struct IScriptEngine : IDAComponent
{
    virtual Genresult DACOM_API Slot3(void* a, void* b) = 0;                          // returns 0
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API Save(IFileSystem* fileSystem) = 0;
    virtual unsigned long DACOM_API GetEntityCount() = 0;
    virtual void* DACOM_API GetEntityHandle(int order) = 0;                           // in-order walk
    virtual void* DACOM_API GetEntityDescInOrder(int order) = 0;                      // same walk
    virtual void* DACOM_API GetEntityDesc(int index) = 0;
    virtual Genresult DACOM_API GetEntityPosition(int index, Vector* outVec3) = 0;
    virtual Genresult DACOM_API GetEntityOrientation(int index, Matrix* outMat9) = 0;
    virtual Genresult DACOM_API AttachEntity(int index, void* engineObj) = 0;
    virtual Genresult DACOM_API DetachEntity(int index) = 0;
    virtual unsigned long DACOM_API GetEventCount() = 0;
    virtual void* DACOM_API GetEventByIndex(int index) = 0;
    virtual void* DACOM_API GetEventByID(int id) = 0;
    virtual int DACOM_API GetScriptDuration() = 0;
    virtual Genresult DACOM_API SetScriptDuration(int ms) = 0;
    virtual int DACOM_API GetClockMs() = 0;
    // Stores the loop flag and returns 0. Not DACOM_API: the original takes this one as a
    // member call.
    virtual Genresult __thiscall SetLooping(unsigned char value) = 0;
    virtual Genresult DACOM_API GetPlayState() = 0;
    virtual Genresult DACOM_API StartPlayback(int arg) = 0;
    virtual Genresult DACOM_API StopPlayback() = 0;
    // A playing or looping script becomes paused.
    virtual Genresult DACOM_API PausePlayback() = 0;
    virtual Genresult DACOM_API Slot25Start(int arg) = 0;                             // calls StartPlayback
    virtual Genresult DACOM_API TickPlayback(int dtMs) = 0;
    virtual Genresult DACOM_API Slot27(void* a) = 0;                                  // returns 0
    virtual Genresult DACOM_API Slot28(void* a, void* b) = 0;                         // returns 0
    virtual Genresult DACOM_API Slot29(void* a, void* b, void* c) = 0;                // returns -1
    virtual Genresult DACOM_API Slot30(void* a, void* b, void* c) = 0;                // returns -1
    virtual unsigned long DACOM_API GetUserPropCount(int index) = 0;
    virtual const char* DACOM_API GetUserPropKey(int index, int n) = 0;               // n-th key
    virtual Genresult DACOM_API GetUserProp(void* handle, const char* key,
                                            char** out) = 0;
    virtual Genresult DACOM_API SetUserProp(int index, const char* key,
                                            const char* value) = 0;
    virtual Genresult DACOM_API AddEntity(void* desc, int* outIndex) = 0;
    virtual Genresult DACOM_API RemoveEntity(int index) = 0;
    virtual Genresult DACOM_API UpdateEntity(int index, void* desc) = 0;
    virtual Genresult DACOM_API AddEvent(const void* desc, int* outID) = 0;
    virtual Genresult DACOM_API RemoveEvent(int id) = 0;
    virtual Genresult DACOM_API SetComContext(IThornComContext* com) = 0;
    virtual Genresult DACOM_API SetLoadParser(IThornLoadParser* parser) = 0;
    virtual Genresult DACOM_API SetSaveParser(IThornSaveParser* parser) = 0;
    virtual Genresult DACOM_API LoadFromPath(const char* path) = 0;
    virtual Genresult DACOM_API SaveToPath(const char* path) = 0;
};
