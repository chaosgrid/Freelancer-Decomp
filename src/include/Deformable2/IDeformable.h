// IDeformable, the DACOM contract of Deformable2.dll, with its aim, level-of-detail and part
// records.
//
// Retail: Deformable2.dll.

#pragma once

#include "EngBase/EngBase.h"

// DeformAimDesc::Flags, which become CIkEvent::m_AimFlags (bit 0 and the axis bits steer
// IkLookAt, 0x20 / 0x40 / 0x80 the solver).
enum IkAimFlag
{
    IK_AIM_TARGET_IS_POINT = 0x1,      // TargetPos is a point (else a direction)
    IK_AIM_AXIS_X = 0x4,              // the aim direction becomes column 0 of the look matrix
    IK_AIM_AXIS_Y = 0x8,              // ... column 1
    IK_AIM_AXIS_Z = 0x10,             // ... column 2
    IK_AIM_POSITION_TARGET = 0x20,    // position target
    IK_AIM_ORIENTATION_TARGET = 0x40, // orientation target (TargetOrient is a matrix)
    IK_AIM_NO_CLAMP = 0x80,           // no rest pull and no joint-limit clamp
};

// Aim event parameters; target pointers are borrowed. IDeformable::StartAim takes it as raw
// bytes; the receiver does not read Name and reads LockCount int joint ids that follow the
// struct (freelancer passes 0).
struct DeformAimDesc
{
    char const* Name;
    long RootPart;       // the chain's root (end effector's count_to_root-th ancestor)
    long EndPart;        // the end effector
    unsigned long Flags;
    Vector* TargetPos;   // the point or direction the aim follows
    Matrix* TargetOrient; // the orientation target
    float Damping;
    int LockCount;       // number of locked joint ids that follow the struct (freelancer passes 0)
};

// One level of detail of a DeformPartDesc; IDeformable::Create / CreateAlias read it and write
// Fraction back.
struct DeformLODDesc
{
    // Used only when the entry's Path is null: the part file is then Name opened through
    // FileSystem (DACOM_Acquire() when FileSystem is null too).
    IComponentFactory* FileSystem;
    char const* Name;
    float Fraction;                // written back: the "Fractions" value of each LOD loaded
};

struct DeformPartDesc
{
    int LODCount;           // in: the most LODs to load; out: how many were loaded
    DeformLODDesc* LODs;
    int Field08;            // not read by Create / CreateAlias
    char const* Path;       // the part file, opened through DACOM_Acquire()
    unsigned long Flags;    // bit 1 (2): skip LOD 0; bit 0 (1): stop after LOD 0
    // A LOD whose index is below this (unsigned compare) has its bones skinned; the others keep
    // identity bones.
    unsigned long LODLimit;
};

// What the Parts argument of IDeformable::Create / CreateAlias points at (Create reads the
// count, then the entries; the client builds it at the head of EngineCharacterBodyDesc).
struct DeformPartTable
{
    int Count;
    DeformPartDesc* Entries;  // Count entries
};

// IDeformable, the interface of Deformable2.dll's deformable meshes (docs/re/deformable2.md).
struct IDeformable : IDAComponent
{
    virtual Genresult DACOM_API Create(void** outInstance, DeformPartTable* parts, void* forwardSink,
                                       void* defaultScript, void* arg5) = 0;
    // Always returns -1.
    virtual Genresult DACOM_API CreateUnused(void* a, void* b, void* c, void* d, void* e,
                                              void* f, void* g) = 0;
    virtual Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable* parts,
                                            void* forwardSink, void* defaultScript, void* arg5) = 0;
    virtual Genresult DACOM_API Destroy(void* instance) = 0;
    virtual Genresult DACOM_API Play(void* instance, int* out, void* name, void* extra, void* argC,
                                      void* argD, void* argE, void* argF, void* argG, void* argH,
                                      void* script) = 0;
    virtual Genresult DACOM_API PlayAlt(void* instance, int* out, void* name, void* extra,
                                          void* argC, void* argD, void* argE, void* argF,
                                          void* argG, void* argH, InstanceIndex joint) = 0;
    virtual Genresult DACOM_API DestroyAll(void* instance) = 0;
    virtual Genresult DACOM_API DestroyHandle(void* instance, int handle) = 0;
    virtual Genresult DACOM_API StartAim(void* instance, void** out, unsigned char* aimDesc,
                                          void* blendDuration) = 0;
    virtual Genresult DACOM_API StopAim(void* instance, void* node) = 0;
    virtual Genresult DACOM_API Unused13(void* a) = 0;
    virtual Genresult DACOM_API Unused14(void* a) = 0;
    // Dt precedes the per-part LOD array.
    virtual Genresult DACOM_API SetLOD(void* instance, float dt, int* lodIDs) = 0;
    virtual Genresult DACOM_API Draw(void* instance, void* camera, void* unusedB, void* renderArg,
                                       int* outLOD, unsigned int flags) = 0;
    virtual Genresult DACOM_API Unused17(void* a, void* b, void* c, void* d) = 0;
    virtual Genresult DACOM_API GetFirstBone(void* instance, int* out) = 0;
    virtual Genresult DACOM_API SetPosePos(void* instance, const Vector* pos) = 0;
    virtual Genresult DACOM_API SetPoseOri(void* instance, const Matrix* ori) = 0;
    virtual Genresult DACOM_API Unused21(void* a, void* b) = 0;
    virtual Genresult DACOM_API Unused22(void* a, void* b) = 0;
    virtual Genresult DACOM_API Unused23(void* a, void* b) = 0;
    virtual Genresult DACOM_API SetHeight(void* instance, float height) = 0;
    virtual Genresult DACOM_API Unused25(void* a, void* b, void* c, void* d) = 0;
    virtual Genresult DACOM_API GetListCount(void* instance, int* out) = 0;
    virtual Genresult DACOM_API CopyList(void* instance, int* out) = 0;
    virtual Genresult DACOM_API Unused28(void* a, void* b) = 0;
    virtual Genresult DACOM_API Unused29(void* a, void* b, void* c, void* d, void* e, void* f,
                                          void* g, void* h, void* i) = 0;
    virtual Genresult DACOM_API Unused30(void* a, void* b) = 0;
    virtual Genresult DACOM_API Unused31(void* a, void* b) = 0;
    virtual Genresult DACOM_API Unused32(void* a, void* b) = 0;
    virtual Genresult DACOM_API Unused33(void* a, void* b, void* c) = 0;
    virtual Genresult DACOM_API Unused34(void* a, void* b, void* c, void* d) = 0;
    virtual Genresult DACOM_API GetOffset(void* instance, float* out) = 0;
    virtual Genresult DACOM_API WalkHardpoints(void* instance, void* userFn,
                                               void* userData) = 0;
    virtual Genresult DACOM_API GetMeshStats(void* instance, unsigned int* out) = 0;
    virtual Genresult DACOM_API GetBoundSphere(void* instance, float* outRadius,
                                                 Vector* outCenter) = 0;
};
