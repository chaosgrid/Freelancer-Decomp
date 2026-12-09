// Thorn_Sound, Thorn_PlayerEngineSound and Thorn_SoundReference: the objects SOUND entities are
// bound to (voice lines, room music and ambience, the player ship's engine sound). The classes
// are declared in ScriptSound.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptSound.cpp.

#include "ScriptSound.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "GameFlow/CharacterObject.h"
#include "GameFlow/ObjectShip.h"
#include "Script.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Audio/ISound.h"
#include "Common/Audio/SoundConfig.h"
#include "SoundManager/SoundManager.h"
#include "Common/Audio/Voice.h"


#include <cstdint>
#include <cstdlib>
#include <cstring>

// Helpers local to this file.
namespace
{
    char const* const g_ScriptSoundFile = "E:\\FL\\Scratch\\Source\\Client\\Gf\\ScriptSound.cpp";

    void CopyDword(void* dst, void const* src)
    {
        memcpy(dst, src, sizeof(float));
    }
} // namespace

// ---------------------------------------------------------------------------------------
// Thorn_Sound
// ---------------------------------------------------------------------------------------

// Retail: 0x00456d80
CThornSound::CThornSound(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Template(nullptr),
      m_Speaker(nullptr),
      m_Voice(0),
      m_Spatial(0),
      m_Ambient(0),
      m_Music(0),
      m_HoldScript(0),
      m_Arch(nullptr),
      m_Handle(nullptr),
      m_UseScriptFade(0),
      m_Attenuation(0.0f),
      m_Pan(0.0f),
      m_MinDistance(1e9f),
      m_MaxDistance(1e9f),
      m_ConeInsideAngle(0x168),
      m_ConeOutsideAngle(0x168),
      m_ConeOutsideAttenuation(0.0f),
      m_ReverbMix(0.0f)
{
    m_Local.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_Local.Orient);
}

// A background sound only releases the source it borrowed.
// Retail: 0x00456ee0
CThornSound::~CThornSound()
{
    MallocStrfree(&m_Template);
    MallocStrfree(&m_Speaker);
    if (m_Music == 0 && m_Ambient == 0)
    {
        GetOwner()->RemoveSoundEvent(m_Handle);
        if (m_Handle != nullptr)
        {
            m_Handle->Stop();
            m_Handle->Release();
            m_Handle = nullptr;
        }
    }
    if ((m_Music != 0 || m_Ambient != 0) && m_Handle != nullptr)
    {
        m_Handle->Release();
        m_Handle = nullptr;
    }
}

// FUN_00456ff0. BindClientBackgroundAmbient / Music are FUN_00428bc0 / FUN_00428ba0,
// LookupClientSoundArch FUN_0042ae40. The archetype is not Acquired here.
void CThornSound::BindTemplate(char const* inTemplate, unsigned char inVoice)
{
    MallocStrcpy(&m_Template, inTemplate);
    m_Voice = inVoice;
    if (_stricmp(inTemplate, "BackgroundAmbient") == 0)
    {
        m_Ambient = 1;
        BindClientBackgroundAmbient(&m_Handle);
        return;
    }
    if (_stricmp(inTemplate, "BackgroundMusic") == 0)
    {
        m_Music = 1;
        BindClientBackgroundMusic(&m_Handle);
        return;
    }
    if (m_Voice == 0 && m_Template != nullptr && m_Template[0] != '\0')
    {
        IDString templateID;
        templateID.ID = CreateID(m_Template);
        m_Arch = LookupClientSoundArch(&templateID);
    }
}

// Retail: 0x004572b0
void CThornSound::SetSpeaker(char const* inSpeaker)
{
    if (inSpeaker != nullptr)
        MallocStrcpy(&m_Speaker, inSpeaker);
}

// Retail: 0x004572d0
void CThornSound::SetSpatial(unsigned char inSpatial)
{
    m_Spatial = inSpatial;
}

// ISoundSource slot 29 (+0x74).
// Retail: 0x00457380
bool CThornSound::IsHoldingScript() const
{
    if (m_Handle == nullptr || m_HoldScript == 0)
        return false;
    return m_Handle->IsFinished() != 0;
}

// FUN_004570a0. The six "$BGCS_*" context tokens go through the speaking character
// (FUN_00445720), and a "$BGCS_Trent_<name>_<n>" template gets a random index 0..n-1 written
// over its last underscore and loses the leading "$B". A missing profile or message is an FDUMP
// and +0x7c keeps its value.
//
// The receiver of FUN_00445720 is Actor as it came back from the spawn table's FindActor (only
// Thorn_Deformable answers with one: its CharacterObject); with no actor retail calls it on a
// null receiver, and so does the port -- no guard.
void CThornSound::ResolveVoice(void* voiceID, CCharacterObject* actor)
{
    if (m_Voice != 1 || m_Template == nullptr || m_Template[0] == '\0')
        return;

    CCharacterObject const* const talker = actor;
    char const* messageName = m_Template;
    if (_stricmp(m_Template, "$BGCS_Base_Name") == 0 || _stricmp(m_Template, "$BGCS_Base_Run_By") == 0 ||
        _stricmp(m_Template, "$BGCS_My_Faction_ML") == 0 ||
        _stricmp(m_Template, "$BGCS_My_Faction_FM") == 0)
    {
        messageName = talker->ResolveBgcsContextToken(m_Template);
        m_HoldScript = 0;
    }
    if (_stricmp(m_Template, "$BGCS_Faction_Rebuff_ML") == 0 ||
        _stricmp(m_Template, "$BGCS_Faction_Rebuff_FM") == 0)
    {
        messageName = talker->ResolveBgcsContextToken(m_Template);
        m_HoldScript = 1;
    }

    // The local is 0x100 bytes; the copy is unbounded, as retail's.
    char scratch[0x100];
    if (_strnicmp(m_Template, "$BGCS_Trent_", strlen("$BGCS_Trent_")) == 0)
    {
        strcpy(scratch, m_Template);
        char* const underscore = strrchr(scratch, '_');
        int const count = MsvcrtAtoi(underscore + 1);
        int const product = rand() * count;
        int const pick = (product + ((product >> 31) & 0x7fff)) >> 15;
        _ltoa(pick, underscore, 10);
        messageName = scratch + 2;
        m_HoldScript = 0;
    }

    unsigned int const messageID = CreateID(messageName);
    unsigned int const voice = (unsigned int)reinterpret_cast<uintptr_t>(voiceID);
    CVoiceProfile* const profile = LookupClientVoice(voice);
    if (profile == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Voice profile %u does not exist\n", g_ScriptSoundFile,
              0xe8, voice);
        return;
    }
    CVoiceMsg* const message = profile->FindMessage(messageID);
    if (message != nullptr)
    {
        m_Arch = message;
        return;
    }
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Voice profile %s (%x) does not support message %s",
          g_ScriptSoundFile, 0xe3, profile->GetName(), voice, messageName);
}

// Retail: 0x00457400
Genresult DACOM_API CThornSound::SetTransform(const Transform* transform12)
{
    m_Local.Pos = transform12->translation;
    m_Local.Orient = transform12->rotation;
    RefreshSound();
    return GR_OK;
}

// Retail: 0x00457490
Genresult DACOM_API CThornSound::GetTransform(Transform* outTransform12)
{
    outTransform12->translation = m_Local.Pos;
    outTransform12->rotation = m_Local.Orient;
    return GR_OK;
}

// LAB_004574d0. StopSound first, through the facet's vtable; nothing more while the owning
// script is paused. A streamer is started by the script's event list (FUN_0044f610), anything
// else through FUN_00428680. RefreshSound runs with or without an archetype.
Genresult DACOM_API CThornSound::StartSound(void* desc, int timeMs)
{
    static_cast<ISoundControl*>(this)->StopSound(desc);
    if (GetOwner()->IsPaused())
        return GR_OK;

    ThornSoundEventDesc const* const event = static_cast<ThornSoundEventDesc const*>(desc);
    int const offset = event->SoundStartTime - event->StartMs + timeMs;
    unsigned char const loop = (event->Flags & 8) != 0 ? 1 : 0;

    if (m_Arch != nullptr)
    {
        Archetype::ISound* const soundArch = m_Arch;
        if (soundArch->IsStreamer() != 0)
        {
            m_Handle = GetOwner()->PlayStreamedSoundEvent(event->UniqueID, offset);
        }
        else
        {
            // FUN_00428680 reads bit 3 of the flag byte too (into the source's flag bit 1,
            // 0x00428705..0x00428714). Retail builds the key on the stack and clears only bits
            // 0..2 (0x00457531 `and al,0xf8`), so its bit 3 is whatever the stack held; here
            // the key is zeroed and bit 3 is 0. Position and attenuation stay 0.
            SoundPlayKey key = {};
            unsigned char const streamer = soundArch->IsStreamer();
            key.Flags = MakeSoundKeyFlags(streamer, m_Spatial, loop);
            key.Offset = (unsigned)offset;
            PlayClientSoundArch(m_Arch, &key, &m_Handle, 0);
        }
    }
    RefreshSound();
    return GR_OK;
}

// A background sound is left alone.
// Retail: 0x004575e0
Genresult DACOM_API CThornSound::StopSound(void*)
{
    if (m_Music != 0 || m_Ambient != 0)
        return GR_OK;

    GetOwner()->RemoveSoundEvent(m_Handle);
    if (m_Handle != nullptr)
    {
        m_Handle->Stop();
        m_Handle->Release();
        m_Handle = nullptr;
    }
    return GR_OK;
}

// LAB_004576c0. The ambience also snaps the Gf fade to it (FUN_004569b0 on DAT_0066d2d0).
Genresult DACOM_API CThornSound::SetAttenuation(float value)
{
    m_Attenuation = value;
    if (m_Ambient != 0)
        SnapClientAudioFade(value);
    RefreshSound();
    return GR_OK;
}

// Retail: 0x00457720
Genresult DACOM_API CThornSound::SetPan(float value)
{
    m_Pan = value;
    RefreshSound();
    return GR_OK;
}

// Retail: 0x00457700
Genresult DACOM_API CThornSound::GetAttenuation(float* outAttenuation)
{
    *outAttenuation = m_Attenuation;
    return GR_OK;
}

// Retail: 0x00457740
Genresult DACOM_API CThornSound::GetPan(float* outPan)
{
    *outPan = m_Pan;
    return GR_OK;
}

// Mask bit i copies Props[i] into the i-th dword from +0x88.
// Retail: 0x00457760
Genresult DACOM_API CThornSound::SetAudioProps(float const* props8, int mask)
{
    if ((mask & THORN_AUDIO_ATTENUATION) != 0)
    {
        float const value = props8[0];
        m_Attenuation = value;
        if (m_Ambient != 0)
            SnapClientAudioFade(value);
    }
    if ((mask & THORN_AUDIO_PAN) != 0)
        CopyDword(&m_Pan, &props8[1]);
    if ((mask & THORN_AUDIO_MIN_DISTANCE) != 0)
        CopyDword(&m_MinDistance, &props8[2]);
    if ((mask & THORN_AUDIO_MAX_DISTANCE) != 0)
        CopyDword(&m_MaxDistance, &props8[3]);
    if ((mask & THORN_AUDIO_CONE_INSIDE_ANGLE) != 0)
        CopyDword(&m_ConeInsideAngle, &props8[4]);
    if ((mask & THORN_AUDIO_CONE_OUTSIDE_ANGLE) != 0)
        CopyDword(&m_ConeOutsideAngle, &props8[5]);
    if ((mask & THORN_AUDIO_CONE_OUTSIDE_ATTENUATION) != 0)
        CopyDword(&m_ConeOutsideAttenuation, &props8[6]);
    if ((mask & THORN_AUDIO_REVERB_MIX) != 0)
        CopyDword(&m_ReverbMix, &props8[7]);
    RefreshSound();
    return GR_OK;
}

// Retail: 0x00457810
Genresult DACOM_API CThornSound::GetAudioProps(float* props8, int mask)
{
    if ((mask & THORN_AUDIO_ATTENUATION) != 0)
        CopyDword(&props8[0], &m_Attenuation);
    if ((mask & THORN_AUDIO_PAN) != 0)
        CopyDword(&props8[1], &m_Pan);
    if ((mask & THORN_AUDIO_MIN_DISTANCE) != 0)
        CopyDword(&props8[2], &m_MinDistance);
    if ((mask & THORN_AUDIO_MAX_DISTANCE) != 0)
        CopyDword(&props8[3], &m_MaxDistance);
    if ((mask & THORN_AUDIO_CONE_INSIDE_ANGLE) != 0)
        CopyDword(&props8[4], &m_ConeInsideAngle);
    if ((mask & THORN_AUDIO_CONE_OUTSIDE_ANGLE) != 0)
        CopyDword(&props8[5], &m_ConeOutsideAngle);
    if ((mask & THORN_AUDIO_CONE_OUTSIDE_ATTENUATION) != 0)
        CopyDword(&props8[6], &m_ConeOutsideAttenuation);
    if ((mask & THORN_AUDIO_REVERB_MIX) != 0)
        CopyDword(&props8[7], &m_ReverbMix);
    return GR_OK;
}

// Retail: 0x004573b0
Genresult DACOM_API CThornSound::SetPosition(const Vector* position)
{
    m_Local.Pos = *position;
    RefreshSound();
    return GR_OK;
}

// No RefreshSound here.
// Retail: 0x004573e0
Genresult DACOM_API CThornSound::SetOrientation(const Matrix* orient9)
{
    m_Local.Orient = *orient9;
    return GR_OK;
}

// Retail: 0x00457440
Genresult DACOM_API CThornSound::GetPosition(Vector* outPosition)
{
    *outPosition = m_Local.Pos;
    return GR_OK;
}

// Retail: 0x00457470
Genresult DACOM_API CThornSound::GetOrientation(Matrix* outOrient9)
{
    *outOrient9 = m_Local.Orient;
    return GR_OK;
}

// LAB_004572e0. FUN_004570a0 runs even on a miss, with the two outs still null.
void CThornSound::SetSpawnTable(CThornComponent** table, int count)
{
    if (m_Voice != 1)
        return;
    void* voiceID = nullptr;
    CCharacterObject* actor = nullptr;
    bool found = false;
    int index = 0;
    for (index = 0; index < count; ++index)
    {
        CThornComponent* const entity = table[index];
        if (entity != nullptr && entity->FindActor(m_Speaker, &voiceID, &actor))
        {
            found = true;
            break;
        }
    }
    if (!found)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Speaker name %s for sound %s in script %s does not match any "
              "entity names, sound cannot play",
              g_ScriptSoundFile, 0x123, m_Speaker, m_Template, GetOwner()->GetScriptFile());
    }
    ResolveVoice(voiceID, actor);
}

// Retail: 0x00450870
InstanceIndex CThornSound::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// LAB_00457630. GetClientAudioFade is FUN_0042adf0 (DAT_0066d2d0 +0x10); 100.0 is the double
// DAT_005ca320.
void CThornSound::RefreshSound()
{
    float fade = GetClientAudioFade();
    if (m_Music != 0 || m_Ambient != 0 || m_UseScriptFade == 0)
        fade = 0.0f;
    if (m_Handle == nullptr)
        return;
    m_Handle->SetAttenuation(fade + m_Attenuation);
    m_Handle->SetPan((float)((double)m_Pan * 100.0));
    m_Handle->SetPosition(&m_Local.Pos);
}

// Retail: 0x00456ea0
bool CThornSound::IsBackgroundSound()
{
    return m_Music != 0 || m_Ambient != 0;
}

// ---------------------------------------------------------------------------------------
// Thorn_PlayerEngineSound
// ---------------------------------------------------------------------------------------

// Retail: 0x004578a0
CThornPlayerEngineSound::CThornPlayerEngineSound(Csys const& scriptFrame, GFScript* inOwner,
                                                 ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Attenuation(0.0f)
{
}

// LAB_004579a0. StartEngineSound is FUN_00447f90.
Genresult DACOM_API CThornPlayerEngineSound::StartSound(void*, int)
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StartEngineSound();
    return GR_OK;
}

// LAB_004579c0. StopEngineSound is FUN_004481b0.
Genresult DACOM_API CThornPlayerEngineSound::StopSound(void*)
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StopEngineSound();
    return GR_OK;
}

// LAB_004579e0. SetEngineSoundAttenuation is FUN_00448210.
Genresult DACOM_API CThornPlayerEngineSound::SetAttenuation(float value)
{
    m_Attenuation = value;
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->SetEngineSoundAttenuation(value);
    return GR_OK;
}

// Retail: 0x00457a10
Genresult DACOM_API CThornPlayerEngineSound::GetAttenuation(float* outAttenuation)
{
    *outAttenuation = m_Attenuation;
    return GR_OK;
}

// Mask bit 0 only.
// Retail: 0x00457a30
Genresult DACOM_API CThornPlayerEngineSound::SetAudioProps(float const* props8, int mask)
{
    if ((mask & 1) == 0)
        return GR_OK;
    CopyDword(&m_Attenuation, &props8[0]);
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->SetEngineSoundAttenuation(m_Attenuation);
    return GR_OK;
}

// Mask bit 0 only.
// Retail: 0x00457a60
Genresult DACOM_API CThornPlayerEngineSound::GetAudioProps(float* props8, int mask)
{
    if ((mask & 1) != 0)
        CopyDword(&props8[0], &m_Attenuation);
    return GR_OK;
}

// Retail: 0x00457980
void CThornPlayerEngineSound::Stop()
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StopEngineSound();
}

// Retail: 0x00450870
InstanceIndex CThornPlayerEngineSound::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// ---------------------------------------------------------------------------------------
// Thorn_SoundReference
// ---------------------------------------------------------------------------------------

// Retail: 0x00457a80
CThornSoundReference::CThornSoundReference(Csys const& scriptFrame, GFScript* inOwner,
                                           ThornEntitySnap const* desc)
    : CThornReference(scriptFrame, inOwner, desc)
{
    SetTarget(g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_SOUND, desc->Name));
    if (GetTarget() == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid sound reference to name %s",
              g_ScriptSoundFile, 0x2f2, desc->Name);
    }
}

// Retail: 0x00457b70
CThornSoundReference::~CThornSoundReference()
{
    SetTarget(nullptr);
}

// A reference never starts its target.
// Retail: 0x00457c40
Genresult DACOM_API CThornSoundReference::StartSound(void*, int)
{
    return GR_OK;
}

// Retail: 0x00451370
Genresult DACOM_API CThornSoundReference::StopSound(void*)
{
    return GR_OK;
}

// The target's sound facet slot 5, or -1.
// Retail: 0x00457c50
Genresult DACOM_API CThornSoundReference::SetAttenuation(float value)
{
    if (GetTarget() == nullptr)
        return (Genresult)(-1);
    return static_cast<ISoundControl*>(GetTarget())->SetAttenuation(value);
}

// Slot 6, or -1.
// Retail: 0x00457ca0
Genresult DACOM_API CThornSoundReference::SetPan(float value)
{
    if (GetTarget() == nullptr)
        return (Genresult)(-1);
    return static_cast<ISoundControl*>(GetTarget())->SetPan(value);
}

// Slot 7, or -1.
// Retail: 0x00457c80
Genresult DACOM_API CThornSoundReference::GetAttenuation(float* outAttenuation)
{
    if (GetTarget() == nullptr)
        return (Genresult)(-1);
    return static_cast<ISoundControl*>(GetTarget())->GetAttenuation(outAttenuation);
}

// Slot 8, or -1.
// Retail: 0x00457cd0
Genresult DACOM_API CThornSoundReference::GetPan(float* outPan)
{
    if (GetTarget() == nullptr)
        return (Genresult)(-1);
    return static_cast<ISoundControl*>(GetTarget())->GetPan(outPan);
}

// Slot 9, or -1.
// Retail: 0x00457cf0
Genresult DACOM_API CThornSoundReference::SetAudioProps(float const* props8, int mask)
{
    if (GetTarget() == nullptr)
        return (Genresult)(-1);
    return static_cast<ISoundControl*>(GetTarget())->SetAudioProps(props8, mask);
}

// Slot 10, or -1.
// Retail: 0x00457d10
Genresult DACOM_API CThornSoundReference::GetAudioProps(float* props8, int mask)
{
    if (GetTarget() == nullptr)
        return (Genresult)(-1);
    return static_cast<ISoundControl*>(GetTarget())->GetAudioProps(props8, mask);
}
