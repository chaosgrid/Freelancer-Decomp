// Thorn_Compound: the object a COMPOUND entity is bound to. One engine instance (a room prop's
// or the player's ship) with motions played through DALib::g_Anim, hardpoint connections and a
// transform relative to the script frame with a fixed offset. RTTI .?AVThorn_Compound@@.
//
// Retail: freelancer.exe, Client\Gf\ScriptCompound.cpp.

#pragma once

// operator new(0x190) in FUN_0044dd80; identity vtable 0x005ccf6c.
//
// Built by GFScript::SpawnCompound (FUN_0044dd80 -> FUN_0044e430, ScriptSpawn.cpp).

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "Common/Hardpoint.h"
#include "ThornComponent.h"

struct CRoomObject;

struct CThornCompound : CThornComponent
{
    // FUN_004510f0 (thiscall, RET 0x10).
    CThornCompound(Csys const& scriptFrame, Csys const& inOffset, GFScript* inOwner,
                   ThornEntitySnap const* desc);
    // FUN_00451240 (FUN_00451220 is the scalar deleting destructor).
    ~CThornCompound() override;

    // ICompoundControl
    Genresult DACOM_API StartMotion(void* desc) override;                // 3  FUN_004513b0
    Genresult DACOM_API StopMotion(void* desc) override;                 // 4  FUN_00451450
    Genresult DACOM_API ConnectHardpoints(void* desc) override;          // 7  FUN_00451e50
    Genresult DACOM_API DisconnectHardpoints(void* desc) override;       // 8  FUN_00451e90
    Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                          Transform* outXform) override; // 9  LAB_00451b90
    Genresult DACOM_API SetTransform(const Transform* transform12) override; // 11 LAB_00451660
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;    // 12 LAB_00451a00

    // IGeoTransformControl (0x005ccf0c..0x005ccf18)
    Genresult DACOM_API SetPosition(const Vector* position) override;           // 3  LAB_004514f0
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;         // 4  LAB_004515b0
    Genresult DACOM_API GetPosition(Vector* outPosition) override;        // 5  LAB_004517b0
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;      // 6  LAB_00451930

    // identity tail
    void Stop() override;                                                // 14 FUN_00451290
    InstanceIndex GetEngineInstance() override;                                  // 17 LAB_00451360
    void SetScene(void* scene) override;                                 // 19 LAB_00451ed0
    void SetFlags(unsigned char visible, unsigned char lit, unsigned char fog,
                  unsigned char runningLights) override;                // 20 LAB_00451ef0

    // FUN_00451330 (thiscall, RET 4) -- the instance, and its hardpoints re-analyzed. The spawn
    // FUN_0044dd80 calls it.
    void SetInstance(long inInstance);

    // FUN_00451380 -- every motion slot back to {-1, -1, 0}.
    void ResetMotionSlots();

    static const int MOTION_SLOTS = 16;

    void SetObject(CRoomObject* value) { m_Object = value; }
    void SetAnimScript(void* value) { m_AnimScript = value; }
    void SetCategory(int value) { m_Category = value; }
    void SetUseScene(unsigned char value) { m_UseScene = value; }

private:
    // The script-frame view of the instance: position and orientation through Offset.
    void LocalFromInstance(Vector& outPos, Matrix& outOrient) const;
    // Local.Orient * Offset.Pos + Local.Pos.
    Vector InstancePosFromLocal() const;
    // Local.Orient * Offset.Orient.
    Matrix InstanceOrientFromLocal() const;


    CRoomObject* m_Object;               // +0x6c the room object owning Instance, or null
    long m_Instance;                     // +0x70 -1
    void* m_AnimScript;                  // +0x74 IAnimation2 script, -1 = none
    int m_Category;                      // +0x78 -1; the spawn's Petal category (get_category of the
                                       //       "category" property, 6 for a prop)
    unsigned char m_UseScene;           // +0x7c not written by the ctor (the spawn sets it)
    Csys m_Offset;                       // +0x80 the entity's offset from its instance
    Csys m_Local;                        // +0xb0 identity; the last frame the script set
    unsigned long m_Playback[MOTION_SLOTS]; // +0xe0 IAnimation2 playback ids, -1
    int m_EventID[MOTION_SLOTS];         // +0x120 the START_MOTION's unique id, -1
    unsigned char m_Playing[MOTION_SLOTS]; // +0x160
    CHardpointSummary m_Hardpoints;       // +0x170 of Instance
};
