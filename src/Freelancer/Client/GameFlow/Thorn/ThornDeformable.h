// Thorn_Deformable: the object a DEFORMABLE entity is bound to, a CharacterObject whose
// animations (CharacterInfo scripts through DALib::g_Deform) and IK aims the script drives.
// RTTI .?AVThorn_Deformable@@.
//
// Retail: freelancer.exe, Client\Gf\ScriptDeformable.cpp.

#pragma once

// operator new(0x9f8) in FUN_0044ded0; identity vtable 0x005cd1ec.
//
// Built by GFScript::SpawnDeformable (FUN_0044ded0 -> FUN_0044e870, ScriptSpawn.cpp) with
// the room's character (FUN_00449cd0 / FUN_00449d50), the sequence's, or a new one from the
// character factory FUN_00435b80 (CharacterObject.h).

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "ThornComponent.h"
#include "Common/CmnMisc.h"

struct CCharacterObject;

struct CThornDeformable : CThornComponent
{
    // FUN_00451fd0 (thiscall, RET 0xc).
    CThornDeformable(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);
    // FUN_004520c0 (FUN_004520a0 is the scalar deleting destructor).
    ~CThornDeformable() override;

    // ICompoundControl (0x005cd1f8..0x005cd21c)
    Genresult DACOM_API StartMotion(void* desc) override;                // 3  LAB_00452240
    Genresult DACOM_API StopMotion(void* desc) override;                 // 4  LAB_004523a0
    Genresult DACOM_API SetFloorHeight(float height) override;
    Genresult DACOM_API AdvanceTime(int deltaMs) override;               // 6  LAB_00452210
    Genresult DACOM_API ConnectHardpoints(void* desc) override;
    Genresult DACOM_API DisconnectHardpoints(void* desc) override;
    Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                          Transform* outXform) override;
    Genresult DACOM_API GetFloorHeight(float* outHeight) override;
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IIKControl (0x005cd1a8..0x005cd1b0)
    Genresult DACOM_API StartIk(void* desc, Vector* position, Matrix* orientation) override;  // LAB_00452460
    Genresult DACOM_API StopIk(void* desc) override;                                        // FUN_00452a30
    Genresult DACOM_API UpdateIk(void* desc, Vector* position, Matrix* orientation) override;

    // IGeoTransformControl (0x005cd188..0x005cd194)
    Genresult DACOM_API SetPosition(const Vector* position) override;           // LAB_00452ab0
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // identity tail
    void Stop() override;                                                // 14 FUN_00452130
    bool FindActor(char const* inActorName, void** outActorField,
                   CCharacterObject** outActor) override;
    InstanceIndex GetEngineInstance() override;
    void SetScene(void* scene) override;
    void SetFlags(unsigned char visible, unsigned char lit, unsigned char fog,
                  unsigned char runningLights) override;

    // FUN_00452e40 (thiscall, RET 4) -- the character instance's frame (world). Caller: the
    // spawn FUN_0044ded0.
    Csys GetCharacterCsys() const;
    // FUN_00452eb0 -- the character's deformable instance. Caller: FUN_0044ded0.
    void* GetDeformInstance() const;

    // One motion (retail slot ctor LAB_00451f50).
    // Retail size 0x10.
    struct MotionSlot
    {
        MotionSlot();

        int Handle;           // +0x00 -1; IDeformable slot 7's out handle
        unsigned ScriptID;     // +0x04 0; CreateID of the animation name
        int EventID;
        unsigned char Active;
    };

    // One IK aim (retail slot ctor LAB_00451f70).
    // Retail size 0x3c.
    struct AimSlot
    {
        AimSlot(); // Zeros, Target identity

        void* Handle;          // +0x00 0; IDeformable slot 11's out handle
        void const* Key;        // +0x04 0; ThornStartIkDesc::Key
        Csys Target;            // +0x08 identity; the script-frame target the aim follows
        unsigned char Active;
        unsigned char Started; // +0x39 0; start_aim succeeded
    };

    static const int MOTION_SLOTS = 32;
    static const int AIM_SLOTS = 32;

    void SetCharacter(CCharacterObject* value) { m_Character = value; }
    // m_ActorName becomes a malloc'd copy of Name.
    void SetActorName(char const* name) { MallocStrcpy(&m_ActorName, name); }

private:
    CCharacterObject* m_Character;       // +0x6c 0 (written by the spawn)
    char* m_ActorName;                   // +0x70 0 (malloc'd by the spawn)
    float m_FloorHeight;
    MotionSlot m_Motions[MOTION_SLOTS];
    AimSlot m_Aims[AIM_SLOTS];
};
