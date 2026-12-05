// The published layouts of thorn.dll: the motion-path, parameter-curve, script-engine and save /
// load parser interfaces, the entity snapshot and light properties, and the event descriptors of
// the Thorn scene format.
//
// Retail: thorn.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

// 8-slot IMotionPath (SplinePath.cpp CSplinePath). T is the path parameter.
struct IMotionPath : IDAComponent
{
    virtual Genresult DACOM_API GetTransformAt(float t, Transform* outXform) = 0;      // 3  RET 0xC, 3x3 + pos
    virtual Genresult DACOM_API GetPositionAt(float t, Vector* outVec3) = 0;        // 4  RET 0xC, LAB_06f343f0
    virtual Genresult DACOM_API GetOrientationAt(float t, Quaternion* outQuat) = 0;     // 5  RET 0xC, quaternion
    virtual Genresult DACOM_API GetTangentAt(float t, Vector* outVec3) = 0;         // 6  RET 0xC, LOOK_AT direction
    // 7  RET 0x8 LAB_06f34670: *OutLength = inner+0x4 (FUN_06f224e0), the
    // un-normalised total arc length accumulated by FUN_06f22630; -1 when the
    // inner spline core has not been created yet.
    virtual Genresult DACOM_API GetPathLength(float* outLength) = 0;
};


// thorn.dll public ABI: IScriptEngine, the THN playback engine other modules drive.
// Source: EXE/Disasm/thorn.dll, docs/re/thorn.md. The rest of the port's
// Thorn internals stay in src/Engine/Thorn/ThornInternal.h.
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

// Entity types (snapshot +0x00). Retail: the per-type entity constructors of the scene
// loader (thorn.dll FUN_06f25xxx switch), thorn_thn_format.md.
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

// Event types (event descriptor +0x00), the switch at thorn.dll 0x06f25953.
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

// FUN_06f27fe0 param_2: 0x24 dwords. Color = _ftol ints; cutoff/theta stored in radians.
// The LIGHT entity's descriptor tail (+0x44) and the light event's target.
struct ThornLightProps
{
    int color[3];
    Vector direction;
    float rangeTemp;
    float cutoffTemp;
    int on;
    int infinite;
    int type;
    float diffuse[4];
    float specular[4];
    float ambient[4];
    int unused17[6];
    float range;
    int unused1e;
    float atten[3];
    float theta;
    float cutoff;
};

static_assert(sizeof(ThornLightProps) == 0x90, "FUN_06f27fe0 lightprops is 0x24 dwords");

// IPersistString facet retained by MOTION_PATH descriptors. RET includes the interface receiver.
struct IPersistString : IDAComponent
{
    virtual Genresult DACOM_API Load(const char* text) = 0;                      // +0x0c RET 8
    virtual Genresult DACOM_API Save(char* buffer, unsigned long size) = 0;      // +0x10 RET 12
    virtual unsigned long DACOM_API EstimateSize() = 0;                          // +0x14 RET 4
};

// The MOTION_PATH entity's descriptor tail (+0x44). Retail stores a VC6 string plus a
// path-control interface there; the port keeps the observed semantic payload.
struct ThornMotionPathDesc
{
    const char* pathType;
    IPersistString* motionPath;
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

// An entity descriptor: IScriptEngine slots 8 / 9 hand out the one the entity holds, slots
// 35 / 37 take one in. Retail's per-type entity keeps it contiguous (the LIGHT entity's
// slot-7 accessor LAB_06f4a110 is `LEA EAX,[ECX+0x84]`, and its tail is copied in whole by
// the type's ApplyDesc), so the tail that follows the common 0x44 bytes is the one the
// descriptor was loaded with. The tail is read by type:
//   CAMERA / MONITOR  +0x44 fovh, near, far, aspect
//   COMPOUND / DEFORMABLE +0x44 floor height
//   LIGHT             +0x44 ThornLightProps (0x90)
//   SOUND             +0x44 eight audio floats
//   PSYS              +0x44 the sparam
//   SCENE             +0x44 the 15-dword fog/reverb blob (thorn FUN_06f43110)
//   MOTION_PATH       +0x44 ThornMotionPathDesc

// The CAMERA / MONITOR tail of an entity descriptor (ThornEntitySnap::camera, +0x44).
struct ThornCameraProps
{
    float fovh;      // +0x00 (entity +0x44)
    float nearPlane; // +0x04
    float farPlane;  // +0x08
    float aspect;    // +0x0c
};

struct ThornEntitySnap
{
    int type;             // +0x00 kThornEntity*
    int flags;            // +0x04 bit 0: a reference entity (resolved, not created)
    Vector pos;           // +0x08
    Matrix orient;        // +0x14
    char* name;           // +0x38 the entity's name in the script
    char* templateName;   // +0x3c the template (archetype nickname, "PlayerShip", ...)
    unsigned char ltGrp;  // +0x40
    unsigned char srtGrp; // +0x41
    unsigned char usrFlg; // +0x42
    union
    {
        ThornCameraProps camera;
        float floorHeight;
        ThornLightProps light;
        float audio[8];
        float psysSparam;
        unsigned int sceneBlob[15];
        ThornMotionPathDesc motionPath;
        float extra[36]; // the raw tail
    };
};

static_assert(sizeof(void*) != 4 || sizeof(ThornEntitySnap) == 0xd4,
              "the common 0x44 bytes plus the largest tail, the LIGHT props");

// Modern internal output transport: an x87 value, not a retail object layout.
struct ThornExtendedProgress
{
    unsigned char bytes[10];
};
static_assert(sizeof(ThornExtendedProgress) == 10, "x87 extended value storage");

// Canonical modern DACOM interface: 17 original indices plus 2 output methods.
// DACOM_API applies to every interface method; RET comments below describe retail
// reference arities only, not the modern stdcall ABI (which also passes this).
// Two appended methods are modern internal transport contracts, not retail slots.
struct IParamCurve : IDAComponent
{
    virtual float DACOM_API Evaluate(float t) = 0;                               // 3  RET 4, ST(0)
    virtual unsigned char DACOM_API ReplaceKey(int id, float f0, float f1, float f2,
                                               float f3) = 0;                    // 4  RET 0x14
    virtual unsigned char DACOM_API ReadKey(int id, float* out0, float* out1, float* out2,
                                            float* out3) = 0;                    // 5  RET 0x14
    virtual int DACOM_API AddKey(float f0, float f1, float f2, float f3) = 0;     // 6  RET 0x10
    virtual unsigned char DACOM_API DeleteKey(int id) = 0;                       // 7  RET 4
    virtual unsigned int DACOM_API GetKeyCount() = 0;                            // 8 RET 0, LAB_06f2f7b0
    virtual int DACOM_API GetKeyID(int index) = 0;                               // 9  RET 4
    virtual const char* DACOM_API GetClassID() = 0;                              // 10 RET 0
    virtual const char* DACOM_API GetDisplayName() = 0;                          // 11 RET 0
    // 12: Evaluate((Elapsed % Period) / Period), signed IDIV (2f810).
    virtual float DACOM_API WrapEvaluate(int elapsed, int period) = 0;          // 12 RET 8
    virtual void DACOM_API Rebuild() = 0;                                        // 13 RET 0
    virtual void* DACOM_API Slot14Dtor(unsigned char deleteFlag) = 0;            // 14
    virtual int DACOM_API Slot15PersistStub(void* unused) = 0;                   // 15 RET 4 → 0
    virtual int DACOM_API Slot16PersistStub(void* unused) = 0;                   // 16 RET 4 → 0
    virtual void DACOM_API EvaluateToExtended(const float* t, ThornExtendedProgress* output) = 0;
    virtual void DACOM_API WrapEvaluateToExtended(int a, int b, ThornExtendedProgress* output) = 0;
};

// The common eleven-word event descriptor (retail: event object +0x28, copied by
// FUN_06f438c0). IScriptEngine slots 15 / 16 hand out the event's, slot 38 takes one in.
struct ThornEventDesc
{
    int type;           // +0x00 kThornType*
    int startMs;        // +0x04
    int flags;          // +0x08 bit 1 "loop" for START_MOTION
    int eventFlags;     // +0x0c
    int field10;        // +0x10 0 from the Lua event loader (FUN_06f25340), copied by FUN_06f438c0; no consumer reads
                        // it
    int uniqueID;       // +0x14
    int durationMs;     // +0x18
    int primaryIndex;   // +0x1c the entity the event drives
    int secondaryIndex; // +0x20
    IParamCurve* paramCurve; // +0x24 curve, or null
    int paramCurvePeriod;        // +0x28 the pcurve_period key (thorn.dll loader, string 06f5eadc), ftol'd
};

static_assert(sizeof(void*) != 4 || sizeof(ThornEventDesc) == 0x2c,
              "eleven dwords (FUN_06f438c0 copies 0xb)");

// PATH_MOTION: 450a0 copies eight payload words; 4a4b0 exposes their live owner.
struct ThornPathEventDesc
{
    ThornEventDesc common;
    float startPercent;
    float stopPercent;
    float percentDelta;
    Vector offset;
    int lookAtUpAxis;
    int lookAtFrontAxis;
};
static_assert(sizeof(void*) != 4 || sizeof(ThornPathEventDesc) == 0x4c,
              "PATH_MOTION common and eight payload words");

// CAMERA_PROP: 46060 copies mask+0x2c and fovh/aspect/near/far at +0x30.
// 4a510 returns this same live sixteen-word descriptor.
struct ThornCameraEventDesc
{
    ThornEventDesc common;
    int mask;
    float target[4];
};
static_assert(sizeof(void*) != 4 || sizeof(ThornCameraEventDesc) == 0x40,
              "CAMERA_PROP common, mask and four target words");

// USER_EVENT: FUN_06f44bf0 copies descriptor+0x2c as an opaque dword.
// Lua user_event_string is passed separately to the load-time COM hook;
// it does not populate this word (06f25f49 initializes it to zero).
struct ThornUserEventDesc
{
    ThornEventDesc common;
    // Opaque external representation: Thorn copies these bits without interpreting them.
    // Thorn does not own any pointer represented by this word.
    unsigned int externalPayloadWord;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornUserEventDesc) == 0x30,
              "USER_EVENT common descriptor plus opaque payload");

// ATTACH: FUN_06f477e0; writer2b6f1..2b74b and tick47e13 prove the tail.
struct ThornAttachEventDesc
{
    ThornEventDesc common;
    Vector offset;
    int targetType;
    int upAxis;
    int frontAxis;
    const char* targetPart;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornAttachEventDesc) == 0x48,
              "ATTACH descriptor common eleven words and seven payload words");

// START_SOUND: FUN_06f449b0 copies input+0x2c to event+0x54.
// LAB_06f44a20/GetDesc hand this to the client; LAB_004574d0 computes
// playback offset = SoundStartTime - Common.startMs + TimeMs.
struct ThornSoundEventDesc
{
    ThornEventDesc common;
    int soundStartTime;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornSoundEventDesc) == 0x30,
              "START_SOUND common descriptor plus start_time");

// START_SUB_SCENE: input+0x2c -> event+0x54; getter exposes twelve words.
struct ThornSubSceneEventDesc
{
    ThornEventDesc common;
    float startTime;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornSubSceneEventDesc) == 0x30,
              "START_SUB_SCENE common descriptor plus start_time");

// SUBTITLE: FUN_06f49d00 stores word 11 at event +0x54; getter
// LAB_06f4a730 exposes the complete twelve-word descriptor.
struct ThornSubtitleEventDesc
{
    ThornEventDesc common;
    unsigned int strid;
};

static_assert(sizeof(ThornSubtitleEventDesc) == 0x30,
              "SUBTITLE common descriptor plus string resource id");

// START_MOTION's descriptor (retail object 0x9c, FUN_06f439b0; the descriptor at +0x28 is
// filled by FUN_06f43af0 and by the loader's Lua reads 0x06f25b5c..0x06f25e5f). This is what
// ICompoundControl slots 3 / 4 receive for a motion event and what slots 15 / 16 hand out.
struct ThornMotionEventDesc
{
    ThornEventDesc common;       // +0x00 Type == THORN_TYPE_START_MOTION
    float startTime;              // +0x2c "start_time"
    float transTime;              // +0x30 "trans_time"
    float timeScale;              // +0x34 "time_scale"
    float weight;                 // +0x38 "weight"
    char const* animation;        // +0x3c "animation" (the script name CharacterInfo knows)
    unsigned char field40;        // +0x40 not set by the Lua loader; FUN_06f43af0 copies it; StartMotion (FUN_004513b0,
                                  // LAB_00452240) ignores it
    float heading;                // +0x44 "heading"
    char const* lockedBone;       // +0x48 "locked_bone"
    float transScale;             // +0x4c "trans_scale"
    int field50;                  // +0x50 not set by the Lua loader; FUN_06f43af0 copies it; StartMotion (FUN_004513b0,
                                  // LAB_00452240) ignores it
};

static_assert(sizeof(void*) != 4 || sizeof(ThornMotionEventDesc) == 0x54,
              "FUN_06f43af0 reads the descriptor up to +0x50");

// START_IK's descriptor as the event hands it out (retail: event +0x28, filled by FUN_06f43f40
// from the loader's input, whose Lua reads are 0x06f2a5ca..0x06f2a8d6). This is what IIKControl
// slots 3 / 4 / 5 receive and what IScriptEngine slots 15 / 16 hand out for an IK event. It is
// NOT the loader's input record (ThornScene.h FThornIkEventDesc): FUN_06f43f40 drops the input's
// "ik_id" (+0x2c) and puts the event object's own address there, 0x06f43f73
// `MOV [EBP+0x54],EBP` -- the key freelancer's Thorn_Deformable matches a stop or an update
// against (LAB_004523a0 is the motion twin; FUN_00452a30 / LAB_00452680 read +0x2c).
// Defaults when Type is not START_IK (0x06f440e4..0x06f44108): count 0, up 1, front 5,
// damping 1.0, both bytes 0, transition 1.0, target type 0, both names null.
struct ThornStartIkDesc
{
    ThornEventDesc common;       // +0x00 Type == THORN_TYPE_START_IK
    void const* key;              // +0x2c the event object itself
    int countToRoot;              // +0x30 "count_to_root"
    int lookAtUpAxis;             // +0x34 "up"
    int lookAtFrontAxis;          // +0x38 "front"
    float damping;                // +0x3c "damping"
    unsigned char pointAt;       // +0x40 "point_at"
    unsigned char moveTo;        // +0x41 "move_to"
    float transitionDuration;     // +0x44 "transition_duration"
    char const* endEffector;      // +0x48 "end_effector" (c_str of the event's copy)
    char const* targetPart;       // +0x4c "target_part"
    int targetType;               // +0x50 "target_type"
};

static_assert(sizeof(void*) != 4 || sizeof(ThornStartIkDesc) == 0x54,
              "FUN_06f43f40 writes the descriptor up to +0x50 (event +0x78)");

// CONNECT_HARDPOINTS' descriptor, as ICompoundControl slots 7 / 8 receive it (ThornScene
// PackConnectDesc). freelancer reads exactly these four fields: Thorn_Compound FUN_00451e50 /
// FUN_00451e90 hand (PrimaryIndex, Hardpoint, SecondaryIndex, ParentHardpoint) to
// FUN_0044fdd0 / FUN_0044ff30; Thorn_Deformable LAB_00452d70 / LAB_00452db0 swap the pairs.
struct ThornConnectEventDesc
{
    ThornEventDesc common;       // +0x00 Type == THORN_TYPE_CONNECT_HARDPOINTS
    char const* hardpoint;        // +0x2c on the primary entity
    char const* parentHardpoint;  // +0x30 on the secondary entity
};

static_assert(sizeof(void*) != 4 || sizeof(ThornConnectEventDesc) == 0x34,
              "FUN_00451e50 reads the descriptor up to +0x30");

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

// Event+0x58 / capture+0x78 / entity+0x138: 8 dword fog record (FUN_06f27c50 / FUN_06f48de0).
struct ThornFog8
{
    unsigned char on;
    unsigned char table;
    unsigned char pad[2];
    int color[3];
    unsigned int mode;
    float start;
    float end;
    float density;
};

static_assert(sizeof(ThornFog8) == 32, "fog 8-dword record");
static_assert(offsetof(ThornFog8, color) == 0x04, "FThornFog8 colour +0x04");
static_assert(offsetof(ThornFog8, mode) == 0x10, "FThornFog8 mode +0x10");
static_assert(offsetof(ThornFog8, start) == 0x14, "FThornFog8 start +0x14");
static_assert(offsetof(ThornFog8, density) == 0x1c, "FThornFog8 density +0x1c");

// SPATIAL_PROP_ANIM: 465f0 stores orientation/position, quaternion and
// axis/target data; table 5b2cc getter 4a570 exposes all thirty-two words.
struct ThornSpatialEventDesc
{
    ThornEventDesc common;
    int mask;
    Matrix orient;
    Vector position;
    ::Quaternion quaternion;
    float axisRotAngle;
    int axisRotAxis;
    const char* targetPart;
    int targetType;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornSpatialEventDesc) == 0x80,
              "SPATIAL descriptor thirty-two words");

// LIGHT_PROP_ANIM: 45660 copies mask + 36 raw target words;
// 4a4e0 returns the live 48-word descriptor at event +0x28.
struct ThornLightEventDesc
{
    ThornEventDesc common;
    int mask;
    ThornLightProps target;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornLightEventDesc) == 0xc0,
              "LIGHT descriptor forty-eight words");

// Reverb property bits of a SCENE's reverb keys and of START_REVERB_PROP_ANIM masks.
enum ThornReverbBit
{
    THORN_REVERB_BIT_ENVIRONMENT = 0x1, // env
    THORN_REVERB_BIT_VOLUME = 0x2,      // vol
    THORN_REVERB_BIT_DECAY = 0x4,       // decay
    THORN_REVERB_BIT_DAMPING = 0x8,     // damping
};

// REVERB_PROP_ANIM: 49150 copies mask plus four raw words; 4a6d0
// in table 5b3cc exposes environment integer bits and three floats.
struct ThornReverb4
{
    unsigned int environment;
    float volume;
    float decay;
    float damping;
};

static_assert(sizeof(ThornReverb4) == 0x10, "REVERB four raw words");

struct ThornReverbEventDesc
{
    ThornEventDesc common;
    int mask;
    ThornReverb4 target;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornReverbEventDesc) == 0x40,
              "REVERB descriptor sixteen words");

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

// AUDIO_PROP_ANIM: 47280 copies mask and eight raw target words;
// 4a540 returns the complete twenty-word descriptor. ain/aout retain integer bits.
struct ThornAudio8
{
    float attenuation;
    float pan;
    float dmin;
    float dmax;
    int ain;
    int aout;
    float atout;
    float rmix;
};

static_assert(sizeof(ThornAudio8) == 0x20, "AUDIO six floats and two integer cones");

struct ThornAudioPropEventDesc
{
    ThornEventDesc common;
    int mask;
    ThornAudio8 target;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornAudioPropEventDesc) == 0x50,
              "AUDIO_PROP descriptor common + mask + eight raw words");

// START_PSYS_PROP_ANIM mask bit: the `psysprops` key sparam.
enum ThornPsysBit
{
    THORN_PSYS_BIT_SPARAM = 0x1,
};

// PSYS_PROP_ANIM: 48920 stores mask and sparam; the 4a670 getter
// in table 5b38c exposes both after the common eleven words.
struct ThornPsysPropEventDesc
{
    ThornEventDesc common;
    int mask;
    float sparam;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornPsysPropEventDesc) == 0x34,
              "PSYS_PROP descriptor common + mask + sparam");

// FOG_PROP_ANIM: 48cc0 copies mask and eight payload words; table 5b3ac
// slot 2 (4a6a0) exposes the contiguous twenty-word descriptor.
struct ThornFogEventDesc
{
    ThornEventDesc common;
    int mask;
    ThornFog8 target;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornFogEventDesc) == 0x50,
              "FOG descriptor common + mask + eight payload words");

// FLOOR_HEIGHT_ANIM: 495b7 copies a float, 495bd/49671 copy name/type;
// table 5b3ec slot 2 (4a700) exposes all fourteen words.
struct ThornFloorEventDesc
{
    ThornEventDesc common;
    float floorHeight;
    const char* targetPart;
    int targetType;
};

static_assert(sizeof(void*) != 4 || sizeof(ThornFloorEventDesc) == 0x38,
              "FLOOR descriptor common + float + name + type");

// Supplied g_ScriptEngine context facet, stored directly by 06f3a380 (no QI).
// No recovered IID/provider identity. This is distinct from IUserEventControl.
// Descriptor is the complete event packet, including type-specific trailing words.
struct IThornComContext : IDAComponent
{
    virtual Genresult DACOM_API SetUserEventString(ThornUserEventDesc* descriptor, const char* string) = 0; // +0x0c, 25fe4; return ignored
    virtual Genresult DACOM_API GetUserEventString(ThornUserEventDesc* descriptor, char* buffer, unsigned int size) = 0; // +0x10, 2b509
    virtual unsigned int DACOM_API GetUserEventStringLength(ThornUserEventDesc* descriptor) = 0; // +0x14, 2b4e1
};

// Six-slot borrowed load parser, retail vtable 06f5a1ec. The explicit
// destroy slot is used only for the temporary default parser.
struct IScriptEngine;
struct IFileSystem;
struct IThornLoadParser
{
    virtual void* DACOM_API Destroy(unsigned int flags) = 0; // 0, retail 06f250a0
    virtual unsigned int DACOM_API GetEntityCount() = 0;     // 1, retail 06f2d4d0
    virtual unsigned int DACOM_API GetEventCount() = 0;      // 2, retail 06f2d4e0
    virtual unsigned int DACOM_API GetDuration() = 0;        // 3, retail 06f2d4f0
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;               // 4, 06f250e0
    virtual Genresult DACOM_API Build(IFileSystem* fileSystem, IScriptEngine* engine,
                                      IThornComContext* comContext) = 0; // 5, 06f2a910
};

// Four-slot borrowed save parser. Retail vtable 06f5aef4; all methods
// use the modern DACOM calling convention across our DLL boundary.
struct IScriptEngine;
struct IFileSystem;
struct IThornSaveParser
{
    virtual void DACOM_API SetEntityCount(unsigned int count) = 0; // 0, retail 06f2a9e0
    virtual void DACOM_API SetEventCount(unsigned int count) = 0;  // 1, retail 06f2a9f0
    virtual void DACOM_API SetDuration(unsigned int ms) = 0;       // 2, retail 06f2aa00
    virtual Genresult DACOM_API Save(IFileSystem* fileSystem, IScriptEngine* engine,
                                     IThornComContext* comContext) = 0; // 3, retail 06f2aa10
};

// 45-slot IScriptEngine (PTR_LAB_06f5af50), implemented by thorn's CScriptEngine
// (ScriptEngine.cpp). Slot = offset/4. Names come from what the retail bodies do; slots 3, 25
// and 27..30 are stubs or an alias with no recovered purpose and keep placeholders.
struct IScriptEngine : IDAComponent
{
    virtual Genresult DACOM_API Slot3(void* a, void* b) = 0;                          // 3  RET 0xC, returns 0
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;                      // 4  RET 0x8
    virtual Genresult DACOM_API Save(IFileSystem* fileSystem) = 0;                      // 5  RET 0x8, FUN_06f2aa10
    virtual unsigned long DACOM_API GetEntityCount() = 0;                             // 6  RET 0x4
    virtual void* DACOM_API GetEntityHandle(int order) = 0;                           // 7  RET 0x8, in-order walk
    virtual void* DACOM_API GetEntityDescInOrder(int order) = 0;                      // 8  RET 0x8, same walk
    virtual void* DACOM_API GetEntityDesc(int index) = 0;                             // 9  RET 0x8
    virtual Genresult DACOM_API GetEntityPosition(int index, Vector* outVec3) = 0;     // 10 RET 0xC
    virtual Genresult DACOM_API GetEntityOrientation(int index, Matrix* outMat9) = 0;  // 11 RET 0xC
    virtual Genresult DACOM_API AttachEntity(int index, void* engineObj) = 0;         // 12 RET 0xC
    virtual Genresult DACOM_API DetachEntity(int index) = 0;                          // 13 RET 0x8
    virtual unsigned long DACOM_API GetEventCount() = 0;                              // 14 RET 0x4
    virtual void* DACOM_API GetEventByIndex(int index) = 0;                           // 15 RET 0x8
    virtual void* DACOM_API GetEventByID(int id) = 0;                                 // 16 RET 0x8
    virtual int DACOM_API GetScriptDuration() = 0;                                    // 17 RET 0x4
    virtual Genresult DACOM_API SetScriptDuration(int ms) = 0;                        // 18 RET 0x8, this+0x20
    virtual int DACOM_API GetClockMs() = 0;                                           // 19 RET 0x4
    // LAB_06f39430: this in ECX, byte on stack -> this+0x30, XOR EAX,EAX, RET 4.
    virtual Genresult __thiscall SetLooping(unsigned char value) = 0;                 // 20 thiscall
    virtual Genresult DACOM_API GetPlayState() = 0;                                   // 21 RET 0x4, this+0x2c
    virtual Genresult DACOM_API StartPlayback(int arg) = 0;                           // 22 RET 0x8
    virtual Genresult DACOM_API StopPlayback() = 0;                                   // 23 RET 0x4
    virtual Genresult DACOM_API PausePlayback() = 0;                                  // 24 RET 0x4, LAB_06f397f0 6|7 -> 5
    virtual Genresult DACOM_API Slot25Start(int arg) = 0;                             // 25 JMP vtbl+0x58 = 22
    virtual Genresult DACOM_API TickPlayback(int dtMs) = 0;                           // 26 RET 0x8
    virtual Genresult DACOM_API Slot27(void* a) = 0;                                  // 27 RET 0x8, returns 0
    virtual Genresult DACOM_API Slot28(void* a, void* b) = 0;                         // 28 RET 0xC, returns 0
    virtual Genresult DACOM_API Slot29(void* a, void* b, void* c) = 0;                // 29 RET 0x10, returns -1
    virtual Genresult DACOM_API Slot30(void* a, void* b, void* c) = 0;                // 30 RET 0x10, returns -1
    virtual unsigned long DACOM_API GetUserPropCount(int index) = 0;                  // 31 RET 0x8
    virtual const char* DACOM_API GetUserPropKey(int index, int n) = 0;               // 32 RET 0xC, N-th key
    virtual Genresult DACOM_API GetUserProp(void* handle, const char* key,
                                            char** out) = 0;                          // 33 RET 0x10
    virtual Genresult DACOM_API SetUserProp(int index, const char* key,
                                            const char* value) = 0;                   // 34 RET 0x10
    virtual Genresult DACOM_API AddEntity(void* desc, int* outIndex) = 0;             // 35 RET 0xC
    virtual Genresult DACOM_API RemoveEntity(int index) = 0;                          // 36 RET 0x8
    virtual Genresult DACOM_API UpdateEntity(int index, void* desc) = 0;              // 37 RET 0xC
    virtual Genresult DACOM_API AddEvent(const void* desc, int* outID) = 0;           // 38 RET 0xC
    virtual Genresult DACOM_API RemoveEvent(int id) = 0;                              // 39 RET 0x8
    virtual Genresult DACOM_API SetComContext(IThornComContext* com) = 0;             // 40 RET 0x8, this+0x1c
    virtual Genresult DACOM_API SetLoadParser(IThornLoadParser* parser) = 0;          // 41 RET 0x8, this+0x100
    virtual Genresult DACOM_API SetSaveParser(IThornSaveParser* parser) = 0;          // 42 RET 0x8, this+0x104
    virtual Genresult DACOM_API LoadFromPath(const char* path) = 0;                   // 43 RET 0x8 -> slot 4
    virtual Genresult DACOM_API SaveToPath(const char* path) = 0;                     // 44 RET 0x8 -> slot 5
};
