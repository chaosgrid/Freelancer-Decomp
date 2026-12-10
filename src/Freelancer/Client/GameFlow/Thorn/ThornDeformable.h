// CThornDeformable: the object a DEFORMABLE entity is bound to, a CCharacterObject whose
// animations (CharacterInfo scripts through DALib::g_Deform) and IK aims the script drives.
//
// Retail: freelancer.exe, Client\Gf\ScriptDeformable.cpp.

#pragma once

// Built by GFScript::SpawnDeformable (through ResolveCharacter, ScriptSpawn.cpp) with the
// room's character, the sequence's, or a new one from the character factory
// CreateCharacterObject (CharacterObject.h).

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"
#include "Common/CmnMisc.h"

struct CCharacterObject;

struct CThornDeformable : CThornComponent
{
    CThornDeformable(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);
    ~CThornDeformable() override;

    // ICompoundControl
    Genresult DACOM_API StartMotion(void* desc) override;
    Genresult DACOM_API StopMotion(void* desc) override;
    Genresult DACOM_API SetFloorHeight(float height) override;
    Genresult DACOM_API AdvanceTime(int deltaMs) override;
    Genresult DACOM_API ConnectHardpoints(void* desc) override;
    Genresult DACOM_API DisconnectHardpoints(void* desc) override;
    Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                          Transform* outXform) override;
    Genresult DACOM_API GetFloorHeight(float* outHeight) override;
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IIKControl
    Genresult DACOM_API StartIk(void* desc, Vector* position, Matrix* orientation) override;
    Genresult DACOM_API StopIk(void* desc) override;
    Genresult DACOM_API UpdateIk(void* desc, Vector* position, Matrix* orientation) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // CThornComponent
    void Stop() override;
    bool FindActor(char const* inActorName, void** outActorField,
                   CCharacterObject** outActor) override;
    InstanceIndex GetEngineInstance() override;
    void SetScene(CThornScene* scene) override;
    void SetFlags(unsigned char visible, unsigned char lit, unsigned char fog,
                  unsigned char runningLights) override;

    // The character instance's frame (world). Caller: GFScript::SpawnDeformable.
    Csys GetCharacterCsys() const;
    // The character's deformable instance. Caller: GFScript::SpawnDeformable.
    void* GetDeformInstance() const;

    // One motion.
    struct MotionSlot
    {
        MotionSlot();

        int Handle;           // -1; IDeformable::Play's out handle
        unsigned ScriptID;     // 0; CreateID of the animation name
        int EventID;
        unsigned char Active;
    };

    // One IK aim.
    struct AimSlot
    {
        AimSlot(); // Zeros, Target identity

        void* Handle;          // 0; IDeformable::StartAim's out handle
        void const* Key;        // 0; ThornStartIkDesc::Key
        Csys Target;            // identity; the world target the aim follows
        unsigned char Active;
        unsigned char Started; // 0; StartAim succeeded
    };

    static const int MOTION_SLOTS = 32;
    static const int AIM_SLOTS = 32;

    void SetCharacter(CCharacterObject* value) { m_Character = value; }
    // m_ActorName becomes a malloc'd copy of name.
    void SetActorName(char const* name) { MallocStrcpy(&m_ActorName, name); }

private:
    CCharacterObject* m_Character;       // 0 (written by the spawn)
    char* m_ActorName;                   // 0 (malloc'd by the spawn)
    float m_FloorHeight;
    MotionSlot m_Motions[MOTION_SLOTS];
    AimSlot m_Aims[AIM_SLOTS];
};
