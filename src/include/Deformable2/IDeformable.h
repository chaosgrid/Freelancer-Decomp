// IDeformable, the DACOM contract of Deformable2.dll, with its aim, level-of-detail and part
// records.
//
// Retail: Deformable2.dll.

#pragma once

#include "EngBase/EngBase.h"

// DeformAimDesc::Flags, which become FIkEvent::AimFlags (bit 0 and the axis bits steer
// IkLookAt, 0x20 / 0x40 / 0x80 the solver).
enum IkAimFlag
{
    IK_AIM_TARGET_IS_POINT = 0x1,      // TargetA is a point (else a direction)
    IK_AIM_AXIS_X = 0x4,              // the aim direction becomes column 0 of the look matrix
    IK_AIM_AXIS_Y = 0x8,              // ... column 1
    IK_AIM_AXIS_Z = 0x10,             // ... column 2
    IK_AIM_POSITION_TARGET = 0x20,    // position target
    IK_AIM_ORIENTATION_TARGET = 0x40, // orientation target (TargetB is a matrix)
    IK_AIM_NO_CLAMP = 0x80,           // no rest pull and no joint-limit clamp
};

// Aim event parameters; target pointers are borrowed. IDeformable::StartAim takes it as raw
// bytes; the receiver (Deformable2 FUN_065f5400) does not read Name and reads LockCount int
// joint ids behind the struct at +0x20 (freelancer passes 0).
struct DeformAimDesc
{
    char const* name;    // +0x00
    long rootPart;       // +0x04 the chain's root (end effector's count_to_root-th ancestor)
    long endPart;        // +0x08 the end effector
    unsigned long flags; // +0x0c
    Vector* targetPos;   // +0x10 the point or direction the aim follows
    Matrix* targetOrient; // +0x14 the orientation target
    float damping;       // +0x18
    int lockCount;       // +0x1c number of locked joint ids that follow at +0x20 (freelancer passes 0)
};

// The part table IDeformable::Create / CreateAlias read (Deformable2 FUN_065f36c0):
// Parts[0] = entry count, Parts[1] = DeformPartDesc* (stride 0x18). Read and written by
// 065f3749..065f3bf3.
struct DeformLODDesc
{
    // 065f3773..3779: used only when the entry's Path is null -- the part file is then
    // Name opened through FileSystem (DACOM_Acquire() when FileSystem is null too).
    IComponentFactory* fileSystem; // +0x00
    char const* name;              // +0x04
    float fraction;                // +0x08 written back: the "Fractions" value of each LOD loaded
};

struct DeformPartDesc
{
    int lodCount;           // +0x00 in: the most LODs to load; out: how many were loaded
    DeformLODDesc* lods;   // +0x04
    int field08;            // +0x08 not read by 065f36c0 (Create / CreateAlias)
    char const* path;       // +0x0C the part file, opened through DACOM_Acquire()
    unsigned long flags;    // +0x10 bit 1 (2): skip LOD 0; bit 0 (1): stop after LOD 0
    unsigned long lodLimit; // +0x14 a mesh whose LOD index is below this (unsigned) gets
                            //       mesh+0x70 = 1 (065f3b3a SETC)
};

// What the Parts argument of IDeformable::Create / CreateAlias points at (FUN_065f36c0 reads
// the count, then the entries; the client builds it at the head of FEngineCharacterBodyDesc).
struct DeformPartTable
{
    int count;                 // +0x00
    DeformPartDesc* entries;  // +0x04 Count entries
};
static_assert(offsetof(DeformPartTable, entries) == 4, "FDeformPartTable::Entries");
static_assert(sizeof(DeformPartTable) == 8, "FDeformPartTable is two dwords");

// IDeformable — 39 slots (docs/re/deformable2.md). Facet at object+0.
struct IDeformable : IDAComponent
{
    virtual Genresult DACOM_API Create(void** outInstance, DeformPartTable* parts, void* arg3,
                                       void* arg4, void* arg5) = 0;                      // 3
    virtual Genresult DACOM_API CreateUnused(void* a, void* b, void* c, void* d, void* e,
                                              void* f, void* g) = 0;                     // 4 always -1
    virtual Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable* parts,
                                            void* arg3, void* arg4, void* arg5) = 0;     // 5
    virtual Genresult DACOM_API Destroy(void* instance) = 0;                              // 6
    virtual Genresult DACOM_API Play(void* instance, int* out, void* name, void* extra, void* argC,
                                      void* argD, void* argE, void* argF, void* argG, void* argH,
                                      void* script) = 0;                                 // 7
    virtual Genresult DACOM_API PlayAlt(void* instance, int* out, void* name, void* extra,
                                          void* argC, void* argD, void* argE, void* argF,
                                          void* argG, void* argH, InstanceIndex joint) = 0;    // 8
    virtual Genresult DACOM_API DestroyAll(void* instance) = 0;                          // 9
    virtual Genresult DACOM_API DestroyHandle(void* instance, int handle) = 0;         // 10
    virtual Genresult DACOM_API StartAim(void* instance, void** out, unsigned char* aimDesc,
                                          void* arg3) = 0;                              // 11
    virtual Genresult DACOM_API StopAim(void* instance, void* node) = 0;                // 12
    virtual Genresult DACOM_API Unused13(void* a) = 0;                                  // 13
    virtual Genresult DACOM_API Unused14(void* a) = 0;                                  // 14
    // Dt precedes the per-part LOD array.
    virtual Genresult DACOM_API SetLOD(void* instance, float dt, int* lodIDs) = 0;     // 15
    virtual Genresult DACOM_API Draw(void* instance, void* camera, void* unusedB, void* renderArg,
                                       int* outLOD, unsigned int flags) = 0;            // 16
    virtual Genresult DACOM_API Unused17(void* a, void* b, void* c, void* d) = 0;         // 17
    virtual Genresult DACOM_API GetFirstBone(void* instance, int* out) = 0;             // 18
    virtual Genresult DACOM_API SetPosePos(void* instance, const Vector* pos) = 0;     // 19
    virtual Genresult DACOM_API SetPoseOri(void* instance, const Matrix* ori) = 0;       // 20
    virtual Genresult DACOM_API Unused21(void* a, void* b) = 0;                        // 21
    virtual Genresult DACOM_API Unused22(void* a, void* b) = 0;                        // 22
    virtual Genresult DACOM_API Unused23(void* a, void* b) = 0;                        // 23
    virtual Genresult DACOM_API SetHeight(void* instance, float height) = 0;             // 24
    virtual Genresult DACOM_API Unused25(void* a, void* b, void* c, void* d) = 0;      // 25
    virtual Genresult DACOM_API GetListCount(void* instance, int* out) = 0;             // 26
    virtual Genresult DACOM_API CopyList(void* instance, int* out) = 0;                   // 27
    virtual Genresult DACOM_API Unused28(void* a, void* b) = 0;                        // 28
    virtual Genresult DACOM_API Unused29(void* a, void* b, void* c, void* d, void* e, void* f,
                                          void* g, void* h, void* i) = 0;                // 29
    virtual Genresult DACOM_API Unused30(void* a, void* b) = 0;                        // 30
    virtual Genresult DACOM_API Unused31(void* a, void* b) = 0;                        // 31
    virtual Genresult DACOM_API Unused32(void* a, void* b) = 0;                        // 32
    virtual Genresult DACOM_API Unused33(void* a, void* b, void* c) = 0;               // 33
    virtual Genresult DACOM_API Unused34(void* a, void* b, void* c, void* d) = 0;      // 34
    virtual Genresult DACOM_API GetOffset(void* instance, float* out) = 0;            // 35
    virtual Genresult DACOM_API WalkHardpoints(void* instance, void* userFn,
                                               void* userData) = 0;                    // 36
    virtual Genresult DACOM_API GetMeshStats(void* instance, unsigned int* out) = 0;      // 37
    virtual Genresult DACOM_API GetBoundSphere(void* instance, float* outRadius,
                                                 Vector* outCenter) = 0;                // 38
};
