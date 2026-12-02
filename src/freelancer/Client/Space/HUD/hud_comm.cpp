// The comm window: two voice channels with a talking head and caption, fed from the comm inbox.
//
// The class is declared in hud_comm.h. The talking head and voice lines go through the character
// info script database and the sound archetypes.
//
// Retail: freelancer.exe, Client\Space\HUD_Comm.cpp.

#include "Space/HUD/hud_comm.h"

#include "GameFlow/character_info.h"   // GetCharacterInfoDB (FUN_004356c0), AcquireScriptByName (FUN_00434e90)
#include "Space/client_gameobj.h"   // CClientGameobj : IObjInspectImpl
#include "Space/client_objdb.h"     // ClientObjDB_FindObject (FUN_005416c0)
#include "Common/Graphics/engine_character.h" // g_EngineCharacterCache (DAT_006735b4), EngineCharacterBody
#include "Common/Graphics/engine_light.h"
#include "Common/Fonts/font_string.h"      // FontString
#include "Core/game_options.h"     // GetGameOption (FUN_005792b0)
#include "Core/globals.h"          // GetClientFrameTimeCapped, ShouldSkipLocalServerTick
#include "Space/HUD/hud_target.h"       // GetShipPilotName, GetObjectIDsName, HUDProjectScreenRect
#include "Common/Fonts/ids_strings.h"      // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Network/login_mgr.h"        // g_Server (DAT_0067ecd0)
#include "Common/Audio/sound_arch.h"
#include "Interface/ui_sounds.h"     // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_text_scratch.h"  // g_NNTextScratchB (DAT_0066fc60)
#include "NeuroNet/Controls/nn_ui_pulse.h"      // g_HUDChromeColorRGBA (DAT_00679bb4), g_NNPaletteCyan
#include "Core/perf_options.h"     // GetPerfOptionSlot (FUN_005b3510)
#include "Space/player_behavior.h"  // GetPlayerObjRW (FUN_0054baf0)
#include "Common/Audio/sound_config.h"     // the [CFG] comm ducking / dialogue pan values
#include "Space/Cameras/space_camera.h"     // AsCamera, CSpaceCamera::SetHalfFovX, CSpaceCamera::SetViewportEx
#include "Space/space_letterbox.h"  // IsLetterboxVisible (FUN_0041a3e0)
#include "Space/Environment/star_sphere.h"      // Win3DBindModelview (FUN_00422690), Win3DIdentityRotation3X3
#include "Common/Audio/voice_profiles.h"   // LookupClientVoice (FUN_00430ab0), CVoiceProfile, CVoiceMsg
#include "Interface/win_factory.h"      // WinFactoryCreate (FUN_0059db20)
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"     // Win3DApplyCamera (FUN_00422950)

#include "common_cobject.h"   // CObject, CSimple, CShip
#include "common_csys.h"      // EulerMatrix, Matrix
#include "common_goods.h"     // COMM_* / WALLA_* / CHATTER_*, BaseWatcher, CBase
#include "common_id.h"        // CreateID
#include "common_iface.h"     // IObjRW, IObjInspectImpl, ObjRwFromWatchable
#include "common_ini.h"       // INI_Reader, Vector
#include "common_misc.h"      // ICamera
#include "server_pub.h"    // IServer (g_Server, CommComplete)
#include "soundmanager.h"     // ISoundSource

#include "DALib.h"
#include "dacom.h"
#include "engine/engbase.h"
#include "render/IRenderPipeline.h"
#include "render/shading.h"
#include "bit_cast.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <list>
#include <string>

// CommWindow has no port-only members, so its layout is retail's.
static_assert(offsetof(CommWindow, m_Rect) == 0x04, "comm window +0x04 rect");
static_assert(offsetof(CommWindow, m_WinPos) == 0x24, "comm window +0x24 win_pos");
static_assert(offsetof(CommWindow, m_BtnPos) == 0x30, "comm window +0x30 btn_pos");
static_assert(offsetof(CommWindow, m_WinSizeX) == 0x3c, "comm window +0x3c win_size");
static_assert(offsetof(CommWindow, m_OpenFraction) == 0x44, "comm window +0x44 open fraction");
static_assert(offsetof(CommWindow, m_FlyTime) == 0x48, "comm window +0x48 fly_time");
static_assert(offsetof(CommWindow, m_OpenRequest) == 0x4c, "comm window +0x4c open request");
static_assert(offsetof(CommWindow, m_Static) == 0x4e, "comm window +0x4e static");
static_assert(offsetof(CommWindow, m_Corner) == 0x50, "comm window +0x50 corner holder");
static_assert(offsetof(CommWindow, m_CornerXform) == 0x78, "comm window +0x78 corner transforms");
static_assert(sizeof(CommWindow) == 0x138, "retail comm window is 0x138 bytes");
static_assert(sizeof(CommSlot) == 0x10, "retail comm slot is 0x10 bytes");
static_assert(sizeof(CommInbox) == 0x984, "retail comm inbox is 0x984 bytes");
// CommVoice / CommChannel / HUD_Receiver carry a std::vector where retail has VC6's
// four-dword vector plus an iterator (no retail ABI, AGENTS.md), so their sizes are the port's.

CommInbox g_CommInboxPlayer; // DAT_00673f48 (XC LAB_004c9820)
CommInbox g_CommInboxOther;  // DAT_006735c0 (XC LAB_004c9860)
CommDuck g_CommDuck = {0.0f, 0.0f, -1.0f, 0}; // DAT_006735a4..DAT_006735b0 (XC LAB_004ca640)

namespace
{
    // DAT_006748f8.
    CHUD_Receiver* g_HUDCommInstance = nullptr;

    // The static initializer LAB_004cc850: DAT_00673578, UHUD_Receiver::HUDFACTORY ("Receiver").
    CHudfactory<CHUD_Receiver> g_HUDReceiverFactory("Receiver");

    char const g_HUDCommCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\HUD_Comm.cpp"; // 0x005d7220
    char const g_RadioH[] = "E:\\FL\\Scratch\\Source\\Client\\space\\radio.h";          // 0x005decec

    unsigned const COMM_INBOX_CAPACITY = 16;

    // Retail keeps the permutation in a 16-int stack array and writes it without a bound; more
    // than 16 numbers run into the next locals. A 0x100-wchar
    // resource string holds at most 128 numbers, so the port's array holds that many: every
    // input retail survives behaves the same, and the overflow has nothing to corrupt.
    int const COMM_PERMUTATION_SLOTS = 0x80;

    float const LINE_RETRY_SECONDS = 3.0f;  // immediate
    float const ADVANCE_STEP = 0.2f;       // DAT_005d043c
    float const APPEARANCE_WARM_UP = 0.1f;  // immediate
    float const CORNER_OPEN_RATE = 2.5f;    // DAT_005d74c8
    float const HALF = 0.5f;              // DAT_005c75e0
    float const FRAME_INSET = 0.105f;      // DAT_005d2b1c
    float const FRAME_SIZE = 0.207f;       // DAT_005d747c
    float const PORTRAIT_U1 = 1.0f;        // DAT_00612368 (read only)
    float const PORTRAIT_V1 = 1.0f;        // DAT_0061236c (read only)
    float const PORTRAIT_Z = -30.0f;       // DAT_00612370 (read only)
    float const PORTRAIT_HALF = 3.0f;      // immediate (+/-)
    unsigned char const STATIC_BRIGHTNESS = 0xff; // DAT_00612378 (read only)
    float const STATIC_UV_STEP = 0.00390625f;       // DAT_005d748c
    float const PAN_PITCH_LIMIT = 0.1745329350233078f; // DAT_005d7478
    double const PAN_MIN_DISTANCE = 0.1;               // DAT_005c7720
    double const PAN_RANGE_SCALE = 0.005555555555555556; // DAT_005d7470 (1 / 180)
    double const PAN_FLOOR_SCALE = 0.01;               // DAT_005d5138
    double const PAN_SCALE = 100.0;                   // DAT_005ca320

    // FUN_0054baf0 slot 8 (get_id) against an id -- the body of FUN_004ce460 (against the
    // message's Sender) and FUN_004ce490 (its Receiver). Not player_spawn.h's IsPlayerShipID
    // (FUN_00548eb0, DAT_00679774): a different test, hence a different name.
    bool IsPlayerObjRwID(unsigned objectID)
    {
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
        {
            return false;
        }
        return player->GetID() == objectID;
    }

    // The inlined lookup every speaker site repeats: the gameobj's CObject, kept only when the
    // class has all of 0x103.
    CObject* CommObjectOf(unsigned objectID)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(objectID, 0);
        if (gameobj == nullptr)
        {
            return nullptr;
        }
        CBase const* const base = static_cast<IObjInspectImpl*>(gameobj);
        CObject* const object = base->m_Object;
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return nullptr;
        }
        return object;
    }

    // The watcher-to-object step (watchable - 0x9c, null-tested).
    CSimple* SimpleOfWatchable(CWatchable const* watched)
    {
        if (watched == nullptr)
        {
            return nullptr;
        }
        return reinterpret_cast<CSimple*>(
            const_cast<char*>(reinterpret_cast<char const*>(watched)) - offsetof(CSimple, m_SelfWatchable));
    }

    CWatchable const* WatchableOf(CObject* object)
    {
        if (object == nullptr)
        {
            return nullptr;
        }
        return &static_cast<CSimple*>(object)->m_SelfWatchable;
    }

    // The dword at +0x40 + TextCount * 4: the last text id (the caption ids when there are
    // none). Read as retail does, byte offset from the record.
    unsigned LastTextID(CommMessage const* msg)
    {
        unsigned value = 0;
        memcpy(&value, reinterpret_cast<char const*>(msg) + offsetof(CommMessage, m_CaptionIDs) +
                           (ptrdiff_t)msg->m_TextCount * 4,
               sizeof(value));
        return value;
    }

    // FUN_00428680 on a VoiceMsg archetype: retail passes the VoiceMsg itself (an
    // Archetype::ISound) as the sound archetype, with the alternate-start byte 0.
    unsigned char PlayVoiceMsgArch(CVoiceMsg* msg, unsigned* playKey, ISoundSource** outSource)
    {
        ISoundSource* handle = nullptr;
        unsigned char const ok = PlayClientSoundArch(msg, playKey, &handle, 0);
        *outSource = handle;
        return ok;
    }

    // The ducking push Play inlines.
    void PushCommDuck()
    {
        PushClientSoundDucking(); // FUN_00428db0
        if (g_CommDuck.m_RefCount == 0)
        {
            g_CommDuck.m_TargetDB = GetClientCommDuckDownBy();        // DAT_006108f0
            g_CommDuck.m_FadeRemaining = GetClientCommDuckDownTime(); // DAT_006108f4
        }
        ++g_CommDuck.m_RefCount;
    }

    // The CObject of a watcher-derived CSimple, as Appearance's caption needs it.
    CObject* ObjectOfSimple(CSimple* simple)
    {
        return simple;
    }
}

// ============================================================================================
// Radio inbox
// ============================================================================================

CommMessage::CommMessage()
    : m_Sender(0),
      m_Receiver(0),
      m_VoiceID(0),
      m_CaptionIDs(0),
      m_TextCount(1),
      m_PermutationIDs(0),
      m_Attenuation(0.0f),
      m_Linger(0.0f),
      m_Result(CommResult::SUCCESS)
{
    // FUN_004cdc30: parts and accessory count 0, TextCount 1, +0x88 / +0x90 zero. The rest is
    // zeroed by the port (retail leaves whatever was there).
    memset(&m_SenderCostume, 0, sizeof(m_SenderCostume));
    memset(m_TextIDs, 0, sizeof(m_TextIDs));
}

CommInbox::CommInbox() : m_Count(0)
{
}

void CommCopyCostume(Costume* to, Costume const* from)
{
    // FUN_0053c250.
    to->m_PartIDs[0] = from->m_PartIDs[0];
    to->m_PartIDs[1] = from->m_PartIDs[1];
    to->m_PartIDs[2] = from->m_PartIDs[2];
    to->m_PartIDs[3] = from->m_PartIDs[3];
    to->m_AccessoryCount = from->m_AccessoryCount;
    // A signed loop against the count just stored, with no bound.
    for (int index = 0; index < (int)to->m_AccessoryCount; ++index)
    {
        to->m_AccessoryIDs[index] = from->m_AccessoryIDs[index];
    }
}

void CommMessage::CopyFrom(CommMessage const* from)
{
    // FUN_004ce810.
    m_Sender = from->m_Sender;
    m_Receiver = from->m_Receiver;
    CommCopyCostume(&m_SenderCostume, &from->m_SenderCostume);
    m_VoiceID = from->m_VoiceID;
    m_CaptionIDs = from->m_CaptionIDs;
    for (int index = 0; index < 16; ++index)
    {
        m_TextIDs[index] = from->m_TextIDs[index];
    }
    m_TextCount = from->m_TextCount;
    m_PermutationIDs = from->m_PermutationIDs;
    m_Attenuation = from->m_Attenuation;
    m_Linger = from->m_Linger;
    m_Result = from->m_Result;
}

bool CommInbox::Peek(CommMessage* out) const
{
    // FUN_004cde50.
    if (m_Count == 0)
    {
        return false;
    }
    out->CopyFrom(&m_Records[0]);
    return true;
}

bool CommInbox::Pop(CommMessage* out)
{
    // FUN_004cdc60.
    if (m_Count == 0)
    {
        return false;
    }
    out->CopyFrom(&m_Records[0]);
    for (unsigned index = 1; index < m_Count; ++index)
    {
        m_Records[index - 1].CopyFrom(&m_Records[index]);
    }
    --m_Count;
    return true;
}

void ClientSendComm(unsigned playerID, unsigned sender, unsigned receiver, unsigned voiceID,
                    Costume const& senderCostume, unsigned captionIDs, unsigned const* textIDs,
                    int textCount, unsigned permutationIDs, float linger, bool unused)
{
    // LAB_0053bfb0. The record is built in the frame first.
    (void)playerID;
    (void)unused;
    CommMessage record;
    record.m_Sender = sender;
    record.m_Receiver = receiver;
    record.m_SenderCostume.m_PartIDs[0] = senderCostume.m_PartIDs[0];
    record.m_SenderCostume.m_PartIDs[1] = senderCostume.m_PartIDs[1];
    record.m_SenderCostume.m_PartIDs[2] = senderCostume.m_PartIDs[2];
    record.m_SenderCostume.m_PartIDs[3] = senderCostume.m_PartIDs[3];
    record.m_VoiceID = voiceID;
    record.m_SenderCostume.m_AccessoryCount = senderCostume.m_AccessoryCount;
    for (int index = 0; index < (int)record.m_SenderCostume.m_AccessoryCount; ++index)
    {
        record.m_SenderCostume.m_AccessoryIDs[index] = senderCostume.m_AccessoryIDs[index];
    }
    record.m_CaptionIDs = captionIDs;
    if (textCount > 0)
    {
        memcpy(record.m_TextIDs, textIDs, (size_t)textCount * sizeof(unsigned));
    }
    record.m_TextCount = textCount;
    record.m_PermutationIDs = permutationIDs;
    record.m_Linger = linger;
    // +0x8c and +0x94 are never written here: retail queues whatever its frame held there. The
    // port's record carries 0 (attenuation 0 dB, result SUCCESS). Dispatch overwrites +0x8c
    // before any read; +0x94 reaches the server unchanged when Dispatch cancels the message
    // (FUN_004cdfc0).

    // The player's inbox when the player's ship sends or receives it.
    CommInbox* inbox = &g_CommInboxOther;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr && (player->GetID() == sender ||
                              player->GetID() == receiver))
    {
        inbox = &g_CommInboxPlayer;
    }

    if (inbox->m_Count >= COMM_INBOX_CAPACITY)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RadioH, 0x7c,
              "inbox overflow - too many comm messages");
        return;
    }
    CommMessage* const slot = &inbox->m_Records[inbox->m_Count];
    ++inbox->m_Count;
    slot->m_Sender = record.m_Sender;
    slot->m_Receiver = record.m_Receiver;
    CommCopyCostume(&slot->m_SenderCostume, &record.m_SenderCostume); // FUN_0053c250
    slot->m_VoiceID = record.m_VoiceID;
    slot->m_CaptionIDs = record.m_CaptionIDs;
    for (int index = 0; index < 16; ++index)
    {
        slot->m_TextIDs[index] = record.m_TextIDs[index];
    }
    slot->m_TextCount = record.m_TextCount;
    slot->m_PermutationIDs = record.m_PermutationIDs;
    slot->m_Attenuation = record.m_Attenuation;
    slot->m_Linger = record.m_Linger;
    slot->m_Result = record.m_Result;
}

// ============================================================================================
// Ducking
// ============================================================================================

void CommDuck::Release()
{
    // FUN_004ca670.
    --m_RefCount;
    if (m_RefCount == 0)
    {
        m_TargetDB = 0.0f;
        m_FadeRemaining = GetClientCommDuckUpTime(); // DAT_006108f8
    }
}

// ============================================================================================
// CommVoice
// ============================================================================================

CommVoice::CommVoice() : m_Cursor(0)
{
    // The voice half of FUN_004ca690. Retail leaves +0x34 (the iterator) unset.
    m_Speaker.Set(nullptr);
    Pad09[0] = Pad09[1] = Pad09[2] = 0;
    Pad16[0] = Pad16[1] = 0;
    Pad21[0] = Pad21[1] = Pad21[2] = 0;
    m_Static = nullptr;
    ResetState();
}

CommVoice::~CommVoice()
{
    // FUN_004ca800.
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
    // The vector's buffer and the watcher go with the members.
}

void CommVoice::ResetState()
{
    // FUN_004ca910.
    if (m_Speaker.Target() != nullptr)
    {
        m_Speaker.Set(nullptr); // BaseWatcher::set_pointer(0)
    }
    m_Static = nullptr;
    m_Timer = 0.0f;
    m_Ducking = 0;
    m_KeyBit2 = 0;
    m_Attenuation = 0.0f;
    m_DuckDB = 0.0f;
    m_WatchSpeaker = 1;
    m_Positional = 1;
}

void CommVoice::StopStatic()
{
    if (m_Static != nullptr)
    {
        m_Static->Stop();
        m_Static->Release();
        m_Static = nullptr;
    }
}

void CommVoice::StopLines()
{
    // FUN_004caae0.
    for (size_t index = 0; index < m_Lines.size(); ++index)
    {
        CommLine& line = m_Lines[index];
        if (line.msg != nullptr && line.acquired == 1)
        {
            line.msg->Release();
            line.acquired = 0;
        }
        if (line.source != nullptr)
        {
            line.source->Stop();
            line.source->Release();
            line.source = nullptr;
        }
    }
    m_Lines.clear();
}

void CommVoice::DropDucking()
{
    if (m_Ducking != 0)
    {
        PopClientSoundDucking(); // FUN_00428de0
        g_CommDuck.Release();
        m_Ducking = 0;
    }
}

void CommVoice::StopVoice()
{
    // FUN_004cbb40. The cursor keeps its value.
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
}

void CommVoice::Play(CommMessage const* msg, bool staticSound, bool duck, bool positionalArg,
                      unsigned* outSender, unsigned* outReceiver, unsigned* outLastMsgID)
{
    // FUN_004cae10.
    m_KeyBit2 = 0;
    *outSender = 0;
    *outReceiver = 0;
    *outLastMsgID = 0;
    m_Attenuation = msg->m_Attenuation;
    m_Positional = positionalArg ? 1 : 0;
    // No null test on the profile: every caller has already looked it up.
    CVoiceProfile* const profile = LookupClientVoice(msg->m_VoiceID);
    StopLines();

    // The play order.
    int permutation[COMM_PERMUTATION_SLOTS];
    int permutationCount = 0;
    if (msg->m_PermutationIDs != 0)
    {
        wchar_t orderText[0x100];
        if (GetIDsStringWWithRawFallback(msg->m_PermutationIDs, orderText, 0x100) == 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error loading resource string %d\n", g_HUDCommCpp,
                  0x2e8, msg->m_PermutationIDs);
        }
        else
        {
            wchar_t* scan = orderText;
            for (;;)
            {
                while (*scan == L' ' || *scan == L'\t' || *scan == L',')
                {
                    ++scan;
                }
                wchar_t* end = nullptr;
                long const value = wcstol(scan, &end, 10);
                // Stop when nothing was consumed.
                if (!(end > scan))
                {
                    break;
                }
                permutation[permutationCount] = (int)value;
                ++permutationCount;
                scan = end;
            }
        }
    }
    else
    {
        if (msg->m_TextCount > 1)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: No permutation for comm, playing %d messages in order\n",
                  g_HUDCommCpp, 0x2f3, msg->m_TextCount);
        }
        for (int index = 0; index < msg->m_TextCount; ++index)
        {
            permutation[index] = index;
        }
        permutationCount = msg->m_TextCount;
    }

    // Queue the lines.
    unsigned lastMsgID = 0;
    for (int index = 0; index < msg->m_TextCount; ++index)
    {
        if (index >= permutationCount)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Comm message index %d is >= permutation size %d, "
                  "skipping message part\n",
                  g_HUDCommCpp, 0x305, index, permutationCount);
            continue;
        }
        int const part = permutation[index];
        // Signed: a negative number from the resource string passes and indexes
        // below TextIds, as in retail.
        if (part >= msg->m_TextCount)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Ignoring comm sequence permutation index %d which is >= "
                  "message count %d\n",
                  g_HUDCommCpp, 0x30f, part, msg->m_TextCount);
            continue;
        }
        unsigned const msgID = msg->m_TextIDs[part];
        CVoiceMsg* const voiceMsg = profile->FindMessage(msgID);
        if (voiceMsg == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid MSG id (%u) for voice profile (%s)\n",
                  g_HUDCommCpp, 0x318, msgID, profile->GetName());
            continue;
        }
        CommLine line;
        line.msgID = msgID;
        line.msg = voiceMsg;
        line.acquired = 0;
        line.source = nullptr;
        m_Lines.push_back(line); // FUN_00501c60
        lastMsgID = msgID;
    }

    if (m_Lines.empty())
    {
        return;
    }

    *outSender = msg->m_Sender;
    *outReceiver = msg->m_Receiver;
    *outLastMsgID = lastMsgID;

    // Watch the sender.
    if (msg->m_Sender != 0)
    {
        CWatchable const* const watch = WatchableOf(CommObjectOf(msg->m_Sender));
        if (watch != m_Speaker.Target())
        {
            m_Speaker.Set(watch); // set_pointer
        }
        m_WatchSpeaker = 1;
    }
    else
    {
        if (m_Speaker.Target() != nullptr)
        {
            m_Speaker.Set(nullptr);
        }
        m_WatchSpeaker = 0;
    }

    // The first line (FUN_004cbfc0's body inlined).
    m_Timer = 0.0f;
    m_Cursor = 0;
    PlayLine(&m_Lines[0]);

    if (duck)
    {
        PushCommDuck();
        m_Ducking = 1;
    }

    if (!staticSound)
        return;

    IDString staticID;
    staticID.m_ID = CreateID("comm_static_1");
    Archetype::ISound* const staticArch = LookupClientSoundArch(&staticID);
    ISoundSource* handle = nullptr;
    unsigned char const started = PlayClientSoundArch(staticArch, nullptr, &handle, 0);
    m_Static = handle;
    if (started != 0)
    {
        SetClientSoundSourceType(m_Static, SOUND_SOURCE_VOICE);
    }
}

bool CommVoice::PlayLine(CommLine* line)
{
    // FUN_004cbfc0. The play key: +0 = 0, +4 flags with bits 0/1 cleared and bit 2 from +0x15
    // (retail keeps whatever its frame held in bits 3..31; the port has 0 there), +8/+0xc/+0x10
    // = 0, +0x14 = the attenuation.
    unsigned playKey[6] = {};
    playKey[1] = (unsigned)((m_KeyBit2 << 2) & 4);
    float const keyAttenuation = (float)((double)m_Attenuation + m_DuckDB);
    playKey[5] = BitCast<unsigned>(keyAttenuation);
    if (PlayVoiceMsgArch(line->msg, playKey, &line->source) != 0)
    {
        SetClientSoundSourceType(line->source, SOUND_SOURCE_VOICE);
        line->source->SetAttenuation(
            (float)((double)m_Attenuation + m_DuckDB));
        return true;
    }
    m_Timer = LINE_RETRY_SECONDS;
    return true;
}

float CommVoice::Pan(float x, float y, float z)
{
    // FUN_004cc060.
    double const planarLength = sqrt((double)x * x + (double)y * y);
    float const distance = (float)planarLength;
    // On unless the pitch term is strictly larger.
    if (fabs((double)z * PAN_PITCH_LIMIT) > planarLength)
    {
        return 0.0f;
    }
    // On when above 0.1 (or NaN).
    if ((double)distance <= PAN_MIN_DISTANCE)
    {
        return 0.0f;
    }
    double const inverse = 1.0 / (double)distance;
    float const normalX = (float)((double)x * inverse);
    double normalY = (double)y * inverse;
    if (normalY < 0.0)
    {
        normalY = -normalY;
    }
    double const angle = atan2(-(double)normalX, normalY) *
                         ((double)GetClientDialoguePanRange() * PAN_RANGE_SCALE);
    float const factor = GetClientDialoguePanFactor(); // DAT_00610900
    float const negSin = (float)(-sin(angle));
    double cosine = cos(angle);
    float const floor = (float)((double)factor * PAN_FLOOR_SCALE);
    if (cosine < (double)floor)
    {
        cosine = floor;
    }
    return (float)((double)factor * negSin * PAN_SCALE / cosine);
}

// ============================================================================================
// CommWindow
// ============================================================================================

CommWindow::CommWindow()
    : m_Open(0),
      m_OpenFraction(0.0f),
      m_FlyTime(0.5f),
      m_OpenRequest(0),
      m_CloseRequest(0),
      m_Static(1),
      Pad4f(0)
{
    // The window half of FUN_004ca690.
    Pad01[0] = Pad01[1] = Pad01[2] = 0;
    m_Rect[0] = 0;
    m_Rect[1] = 0;
    m_Rect[2] = 1;
    m_Rect[3] = 1;
    memset(m_Unknown14, 0, sizeof(m_Unknown14)); // port-only: retail never writes +0x14..+0x23
    m_WinPos = {0.3f, 0.3f, -1.0f};
    m_BtnPos = {0.0f, 0.0f, -2.0f};
    m_WinSizeX = 0.2f;
    m_WinSizeY = 0.2f;
    // FUN_0048e600 on +0x50 is the holder's own member initialisation.
    for (int index = 0; index < 4; ++index)
    {
        // FUN_004b5150: identity rotation, zero translation.
        TransformSetIdentity(m_CornerXform[index]);
    }
}

CommWindow::~CommWindow()
{
    // FUN_004cab70.
    if (m_Corner.HasInstance())
    {
        m_Corner.ReleaseWithAnim(); // FUN_0059eee0
    }
    // Then the holder's own dtor FUN_0059ef20 -- ~CClientMeshHolder.
}

bool CommWindow::ReadINI(INIReader& reader)
{
    // FUN_004ccbd0.
    if (reader.IsValue("corner"))
    {
        m_Corner.LoadFromPath(reader.GetValueString(), 0, false); // FUN_0059ec80(p, 0, 0)
        // The palette colour DAT_00679bb0 (FUN_004a1af0's body inlined).
        unsigned long const palette = g_NNPaletteCyan;
        unsigned char colour[4];
        memcpy(colour, &palette, sizeof(colour));
        m_Corner.SetColor(colour);
        return true;
    }
    if (reader.IsValue("btn_pos"))
    {
        // Retail reads value 1 first, then 0, then 2.
        float const y = reader.GetValueFloat(1);
        float const x = reader.GetValueFloat(0);
        float const z = reader.GetValueFloat(2);
        m_BtnPos = {x, y, z};
        return true;
    }
    if (reader.IsValue("win_pos"))
    {
        float const y = reader.GetValueFloat(1);
        float const x = reader.GetValueFloat(0);
        float const z = reader.GetValueFloat(2);
        m_WinPos = {x, y, z};
        return true;
    }
    if (reader.IsValue("win_size"))
    {
        m_WinSizeX = reader.GetValueFloat(0);
        m_WinSizeY = reader.GetValueFloat(1);
        return true;
    }
    if (reader.IsValue("fly_time"))
    {
        m_FlyTime = reader.GetValueFloat(0);
        return true;
    }
    if (reader.IsValue("static"))
    {
        // 0 only when equal to zero (NaN sets it).
        m_Static = (reader.GetValueFloat(0) != 0.0f) ? 1 : 0;
        return true;
    }
    return false;
}

void CommWindow::Layout(ICamera* cam)
{
    // FUN_004ccde0.
    float grow = static_cast<float>(static_cast<double>(m_OpenFraction) * CORNER_OPEN_RATE);
    if (grow < 0.0f)
    {
        grow = 0.0f;
    }
    else if (grow > 1.0f)
    {
        grow = 1.0f;
    }
    float size = m_OpenFraction;
    if (size < 0.0f)
    {
        size = 0.0f;
    }
    else if (size > 1.0f)
    {
        size = 1.0f;
    }

    // P = m_BtnPos + (m_WinPos - m_BtnPos) * Grow.
    Vector delta;
    delta.x = m_WinPos.x - m_BtnPos.x;
    delta.y = m_WinPos.y - m_BtnPos.y;
    delta.z = m_WinPos.z - m_BtnPos.z;
    Vector scaled;
    scaled.x = static_cast<float>(static_cast<double>(delta.x) * grow);
    scaled.y = static_cast<float>(static_cast<double>(delta.y) * grow);
    scaled.z = static_cast<float>(static_cast<double>(delta.z) * grow);
    Vector centre;
    centre.x = m_BtnPos.x + scaled.x;
    centre.y = m_BtnPos.y + scaled.y;
    centre.z = m_BtnPos.z + scaled.z;
    float const halfW = static_cast<float>(static_cast<double>(size) * m_WinSizeX * HALF);
    float const halfH = static_cast<float>(static_cast<double>(size) * m_WinSizeY * HALF);

    // Corner 0: identity, upper left.
    Win3DIdentityRotation3X3(&m_CornerXform[0].rotation);
    m_CornerXform[0].translation.x = centre.x + -halfW;
    m_CornerXform[0].translation.y = centre.y + halfH;
    m_CornerXform[0].translation.z = centre.z + 0.0f;

    Vector angles;
    Matrix rotation;

    // Corner 1: turned 180 about Y, upper right.
    angles = {0.0f, 180.0f, 0.0f};
    rotation = EulerMatrix(angles);
    m_CornerXform[1].rotation = rotation;
    m_CornerXform[1].translation.x = static_cast<float>(static_cast<double>(centre.x) + halfW);
    m_CornerXform[1].translation.y = static_cast<float>(static_cast<double>(centre.y) + halfH);
    m_CornerXform[1].translation.z = centre.z;

    // Corner 2: turned 180 about X, lower left.
    angles = {180.0f, 0.0f, 0.0f};
    rotation = EulerMatrix(angles);
    m_CornerXform[2].rotation = rotation;
    m_CornerXform[2].translation.x = static_cast<float>(static_cast<double>(-halfW) + centre.x);
    m_CornerXform[2].translation.y = static_cast<float>(static_cast<double>(-halfH) + centre.y);
    m_CornerXform[2].translation.z = centre.z;

    // Corner 3: turned 180 about X and Y, lower right.
    angles = {180.0f, 180.0f, 0.0f};
    rotation = EulerMatrix(angles);
    m_CornerXform[3].rotation = rotation;
    m_CornerXform[3].translation.x = static_cast<float>(static_cast<double>(centre.x) + halfW);
    m_CornerXform[3].translation.y = static_cast<float>(static_cast<double>(-halfH) + centre.y);
    m_CornerXform[3].translation.z = centre.z;

    // Corners 0 and 3 projected, truncated.
    Vector projected0;
    Vector projected3;
    cam->ProjectVec(&projected0, &m_CornerXform[0].translation);
    cam->ProjectVec(&projected3, &m_CornerXform[3].translation);
    m_Rect[0] = static_cast<int>(projected0.x);
    m_Rect[1] = static_cast<int>(projected0.y);
    m_Rect[2] = static_cast<int>(projected3.x);
    m_Rect[3] = static_cast<int>(projected3.y);
}

void CommWindow::DrawCorners()
{
    // FUN_004cd160.
    EngineLightClearRegisteredList(); // FUN_004101e0
    unsigned char const white[3] = {0xff, 0xff, 0xff};
    EngineLightSetAmbientRGBBytes(white); // FUN_00410240
    if (!m_Corner.HasInstance())
    {
        return;
    }
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    for (int index = 0; index < 4; ++index)
    {
        m_Corner.SetMatrix(&m_CornerXform[index]); // FUN_00421050
        m_Corner.Render(Win3DGetCamera(), 0x100); // FUN_00421120
    }
}

// ============================================================================================
// CommChannel
// ============================================================================================

CommChannel::CommChannel()
    : m_Body(nullptr),
      m_NoPortrait(0),
      m_NameIDs(0),
      m_Linger(0.0f),
      m_CommText(nullptr),
      m_WasBusy(0),
      m_CompleteSender(0),
      m_CompleteReceiver(0),
      m_CompleteMsgID(0)
{
    // The channel half of FUN_004ca690. m_SpeakerRotate and the two offsets are left alone by
    // retail until HUD_Receiver's ctor copies its own in; the port zeroes them.
    Pad175[0] = Pad175[1] = Pad175[2] = 0;
    memset(&m_SpeakerRotate, 0, sizeof(m_SpeakerRotate));
    memset(&m_MaleOffset, 0, sizeof(m_MaleOffset));
    memset(&m_FemaleOffset, 0, sizeof(m_FemaleOffset));
}

CommChannel::~CommChannel()
{
    // FUN_004ca940; the window's and the voice's destructors follow.
    if (m_CommText != nullptr)
    {
        Win3DDeleteTree(m_CommText); // FUN_0043d2a0, inlined
        m_CommText = nullptr;
    }
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
    m_Body = nullptr;
    m_NoPortrait = 0;
    m_WasBusy = 0;
    m_CompleteSender = 0;
    m_CompleteReceiver = 0;
    m_CompleteMsgID = 0;
}

void CommChannel::Reset()
{
    // FUN_004cabd0. Retail clears the watcher through BaseWatcher::set(0) here and through
    // `if (watched) set_pointer(0)` in FUN_004ca910; both leave it empty.
    if (m_CommText != nullptr)
    {
        Win3DDeleteTree(m_CommText);
        m_CommText = nullptr;
    }
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
    m_Body = nullptr;
    m_NoPortrait = 0;
    m_WasBusy = 0;
    m_CompleteSender = 0;
    m_CompleteReceiver = 0;
    m_CompleteMsgID = 0;
}

void CommChannel::PlayNoPortrait(CommMessage const* msg, bool positionalArg)
{
    // FUN_004cad10.
    if (m_CommText != nullptr)
    {
        Win3DDeleteTree(m_CommText);
        m_CommText = nullptr;
    }
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
    m_Body = nullptr;
    m_CompleteSender = 0;
    m_CompleteReceiver = 0;
    m_NoPortrait = 0;
    m_WasBusy = 0;
    m_CompleteMsgID = 0;
    Play(msg, false, false, positionalArg, &m_CompleteSender, &m_CompleteReceiver, &m_CompleteMsgID);
    m_Linger = msg->m_Linger;
}

void CommChannel::Appearance(CObject* speakerObject, CObject* receiverUnused,
                              Costume speakerCostume, unsigned inNameIDs,
                              CVoiceProfile* profile, CWin3D* parent)
{
    // FUN_004cb250.
    (void)receiverUnused;
    if (m_CommText != nullptr)
    {
        Win3DDeleteTree(m_CommText);
        m_CommText = nullptr;
    }
    StopVoice(); // FUN_004cbb40
    m_Body = nullptr;
    m_NoPortrait = 0;
    m_WasBusy = 0;
    m_CompleteSender = 0;
    m_CompleteReceiver = 0;
    m_CompleteMsgID = 0;
    CWatchable const* const watch = WatchableOf(speakerObject);
    if (watch != m_Speaker.Target())
    {
        m_Speaker.Set(watch); // set_pointer
    }
    m_NameIDs = inNameIDs;
    m_Window.m_OpenRequest = 1;
    m_Window.m_CloseRequest = 0;
    m_Window.m_Open = 1;

    // The head only above detail level 0 (NaN included goes without).
    if ((double)GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0)
    {
        m_Body = g_EngineCharacterCache.FindOrCreate(speakerCostume); // FUN_004c9a80
        m_NoPortrait = 0;
        if (m_Body != nullptr)
        {
            int const gender = GetCostumeDescriptions()->GetCostumeGender(speakerCostume);
            Transform pose;
            Win3DIdentityRotation3X3(&pose.rotation); // FUN_004215b0, then overwritten
            pose.translation = {0.0f, 0.0f, 0.0f};
            pose.rotation = m_SpeakerRotate;
            if (gender == GENDER_MALE)
            {
                pose.translation = m_MaleOffset;
            }
            else if (gender == GENDER_FEMALE)
            {
                pose.translation = m_FemaleOffset;
            }
            else
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_HUDCommCpp, 0x523,
                      "Invalid gender for comm appearance\n");
                pose.translation = m_MaleOffset;
            }
            // IDeformable slots 24 (only with an instance), 19 and 20 (always).
            if (m_Body->m_Deformable != nullptr)
            {
                DALib::g_Deform->SetHeight(m_Body->m_Deformable, pose.translation.y);
            }
            DALib::g_Deform->SetPosePos(m_Body->m_Deformable, &pose.translation);
            DALib::g_Deform->SetPoseOri(m_Body->m_Deformable, &pose.rotation);

            // One pass over the voice's scripts.
            std::list<std::string>& scripts = profile->GetScripts();
            for (std::list<std::string>::iterator it = scripts.begin(); it != scripts.end(); ++it)
            {
                char const* const scriptName = it->c_str();
                Transform root;
                m_Body->GetRootTransform(&root); // inlined: slot 18, IEngine slot 40
                m_Body->m_RootTransform = root;
                if (scriptName[0] == 0)
                    continue;

                int playbackSlot = -1;
                for (int index = 0; index < 4; ++index)
                {
                    if (m_Body->m_AnimIDs[index] == -1)
                    {
                        playbackSlot = index;
                        break;
                    }
                }
                // Retail (FUN_004cb250, the inlined body of FUN_00560ab0) goes on with slot
                // -1 when all four are in use and writes the name in front of m_AnimNames[0];
                // the port skips this script then (no name, no Play, no warning).
                if (playbackSlot == -1)
                    continue;
                m_Body->m_AnimNames[playbackSlot] = scriptName; // FUN_004cec20
                // The script from gf\CharacterInfo.cpp's database (FUN_004356c0,
                // FUN_00434e90 on the stored name).
                void* const animScript =
                    GetCharacterInfoDB()->AcquireScriptByName(m_Body->m_AnimNames[playbackSlot].data);
                // IDeformable::Play takes every trailing argument as a dword; a float goes through
                // as its bit pattern.
                if (DALib::g_Deform->Play(m_Body->m_Deformable, &m_Body->m_AnimIDs[playbackSlot], animScript,
                                        const_cast<char*>(scriptName), nullptr, nullptr,
                                        BitCast<void*>(1.0f), BitCast<void*>(1.0f), nullptr,
                                        BitCast<void*>(-1.0f), nullptr) == 0)
                    continue;

                unsigned int flags = 0;
                PackNibbleByte(&flags, 0x10000, 2);
                g_Fdump(flags, "%s(%d) : *** WARNING: failed to play character animation '%s'\n",
                      "cmn\\EngineCharacter.h", 0x1f7, scriptName);
            }

            // Settle the pose.
            float remaining = APPEARANCE_WARM_UP;
            double remainingExact = 0.0;
            do
            {
                float const step = remaining < ADVANCE_STEP ? remaining : ADVANCE_STEP;
                m_Body->Advance(step); // FUN_004cba60
                remainingExact = (double)remaining - step;
                remaining = (float)remainingExact;
            } while (remainingExact > 0.0);

            m_Body->StopAnimations(); // FUN_004c9a30, inlined

            // The second pass.
            for (std::list<std::string>::iterator it = scripts.begin(); it != scripts.end(); ++it)
            {
                char const* const scriptName = it->c_str();
                Transform root;
                m_Body->GetRootTransform(&root); // FUN_004cba10
                m_Body->m_RootTransform = root;
                if (scriptName[0] == 0)
                    continue;

                int playbackSlot = -1;
                for (int index = 0; index < 4; ++index)
                {
                    if (m_Body->m_AnimIDs[index] == -1)
                    {
                        playbackSlot = index;
                        break;
                    }
                }
                // As in the first pass.
                if (playbackSlot == -1)
                    continue;
                m_Body->m_AnimNames[playbackSlot] = scriptName;
                void* const animScript =
                    GetCharacterInfoDB()->AcquireScriptByName(m_Body->m_AnimNames[playbackSlot].data);
                if (DALib::g_Deform->Play(m_Body->m_Deformable, &m_Body->m_AnimIDs[playbackSlot], animScript,
                                        const_cast<char*>(scriptName), nullptr,
                                        BitCast<void*>(0.3f), BitCast<void*>(1.0f),
                                        BitCast<void*>(1.0f),
                                        reinterpret_cast<void*>(2),
                                        BitCast<void*>(-1.0f), nullptr) != 0)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: failed to play character animation '%s'\n",
                          "cmn\\EngineCharacter.h", 0x1f7, scriptName);
                }
            }
        }
    }
    else
    {
        m_Body = nullptr;
        m_NoPortrait = 1;
    }

    // The caption control.
    if (m_CommText == nullptr)
    {
        // "TextControl" is the WINFACTORY<CNNTextControl> static (nn_text_control.cpp),
        // registered before WinMain as in retail.
        m_CommText = static_cast<CNNTextControl*>(WinFactoryCreate("CommText", "TextControl", parent,
                                                                nullptr));
    }
    if (m_CommText == nullptr)
    {
        return;
    }
    m_CommText->m_Flags = (unsigned char)(m_CommText->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    Vector const textPos = {-0.51f, 0.229f, -1.0f};
    m_CommText->Init("Normal", &textPos, nullptr, 0.129f, 0.06f, 1.0f, 0, 1, 0, 1); // FUN_0058a110
    FontString* const font = m_CommText->GetFontString();
    if (font->m_MultiLine != 1)
    {
        font->m_MultiLine = 1;
        font->m_LayoutGen = 0;
    }
    m_CommText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(g_HUDChromeColorRGBA), 1);

    // Pilot name, group name or object name, then NameIds.
    wchar_t idsText[0x100];
    g_NNTextScratchB[0] = 0;
    int lineCount = 0;
    CSimple* const watched = SimpleOfWatchable(m_Speaker.Target());
    if (watched != nullptr)
    {
        CObject* const object = ObjectOfSimple(watched);
        HUDWideText pilot = {nullptr, 0};
        if (GetShipPilotName(object, &pilot) != 0) // FUN_005472d0
        {
            wcscat(g_NNTextScratchB, pilot.m_Text);
            lineCount = 1;
        }
        CSimple* const again = SimpleOfWatchable(m_Speaker.Target());
        if (again != nullptr &&
            IsObjectClass(again, CObject::CLASS_SHIP))
        {
            unsigned const groupIDs = static_cast<CShip const*>(ObjectOfSimple(again))->GetGroupName();
            if (groupIDs != 0)
            {
                if (GetIDsStringWWithRawFallback(groupIDs, idsText, 0x100) == 0)
                {
                    idsText[0] = 0;
                }
                if (lineCount > 0)
                {
                    wcscat(g_NNTextScratchB, L"\n");
                }
                wcscat(g_NNTextScratchB, idsText);
                ++lineCount;
            }
        }
        if (lineCount == 0)
        {
            unsigned const nameIDsOfObject =
                GetObjectIDsName(ObjectOfSimple(SimpleOfWatchable(m_Speaker.Target()))); // FUN_005472a0
            if (nameIDsOfObject != 0)
            {
                if (GetIDsStringWWithRawFallback(nameIDsOfObject, idsText, 0x100) == 0)
                {
                    idsText[0] = 0;
                }
                wcscat(g_NNTextScratchB, idsText);
                lineCount = 1;
            }
        }
        if (pilot.m_Text != nullptr)
        {
            free(pilot.m_Text);
        }
    }
    if (m_NameIDs != 0 && lineCount < 2)
    {
        if (lineCount > 0)
        {
            wcscat(g_NNTextScratchB, L"\n");
        }
        if (GetIDsStringWWithRawFallback(m_NameIDs, idsText, 0x100) == 0)
        {
            idsText[0] = 0;
        }
        wcscat(g_NNTextScratchB, idsText);
        ++lineCount;
    }
    if (lineCount > 0)
    {
        m_CommText->SetText(g_NNTextScratchB); // FUN_0058a530
    }
}

bool CommChannel::TickVoice(float dt)
{
    // FUN_004cbc40.
    bool const noLines = m_Lines.empty(); // FUN_004cecd0
    if ((m_WatchSpeaker != 0 && SimpleOfWatchable(m_Speaker.Target()) == nullptr) || noLines)
    {
        StopVoice();
    }
    else
    {
        CommLine* const current = &m_Lines[m_Cursor];
        float panValue = 0.0f;
        if (!GetSpaceScriptCameraLatch() && m_Positional == 1)
        {
            ICamera* const listener = GetClientSoundListenerObject(); // FUN_0040f130
            CSimple const* const speakerSimple = SimpleOfWatchable(m_Speaker.Target());
            if (speakerSimple != nullptr && listener != nullptr)
            {
                // The speaker in the listener's frame (nine rotation floats, then the position).
                Vector const speakerPos = speakerSimple->m_WorldPosition;
                Transform view;
                memcpy(&view, listener->GetOrientation(), sizeof(view));
                float const deltaX = speakerPos.x - view.translation.x;
                float const deltaY = speakerPos.y - view.translation.y;
                float const deltaZ = speakerPos.z - view.translation.z;
                // FUN_004cbf60 / FUN_004cbf80 / FUN_004cbfa0 take the columns, FUN_004cbf40 is
                // z*z' + y*y' + x*x'.
                float const x = (float)((double)deltaZ * view.rotation.e[2][0] +
                                                   (double)deltaY * view.rotation.e[1][0] +
                                                   (double)deltaX * view.rotation.e[0][0]);
                float const y = (float)(-((double)deltaZ * view.rotation.e[2][1] +
                                                     (double)deltaY * view.rotation.e[1][1] +
                                                     (double)deltaX * view.rotation.e[0][1]));
                float const z = (float)((double)deltaZ * view.rotation.e[2][2] +
                                                   (double)deltaY * view.rotation.e[1][2] +
                                                   (double)deltaX * view.rotation.e[0][2]);
                panValue = Pan(x, y, z);
            }
        }
        if (current->source != nullptr)
        {
            current->source->SetPan(panValue);
            current->source->SetAttenuation(
                (float)((double)m_DuckDB + m_Attenuation));
        }
        if (current->source != nullptr && current->source->IsFinished() != 0)
        {
            ++m_Cursor;
            if (m_Cursor == m_Lines.size())
            {
                StopVoice();
            }
            else
            {
                PlayLine(&m_Lines[m_Cursor]);
            }
        }
        else if (m_Timer > 0.0f)
        {
            m_Timer = (float)((double)m_Timer - dt);
            if (m_Timer < 0.0f)
            {
                StopVoice();
            }
        }
    }

    bool busy = m_Window.m_Open != 0 && m_Window.m_CloseRequest == 0;
    if (m_WatchSpeaker == 0 || SimpleOfWatchable(m_Speaker.Target()) != nullptr)
    {
        busy = true;
    }
    else if (!busy)
    {
        if (m_Linger > 0.0f)
        {
            m_Linger = (float)((double)m_Linger - dt);
        }
        busy = m_Linger > 0.0f;
    }
    bool const finished = !busy;
    if (m_WasBusy == 1)
    {
        if (!busy)
        {
            m_WasBusy = 0;
            if (SinglePlayer())
            {
                g_Server->CommComplete(m_CompleteSender, m_CompleteReceiver, m_CompleteMsgID,
                                       CommResult::SUCCESS);
            }
        }
    }
    else if (busy)
    {
        m_WasBusy = 1;
    }
    return finished;
}

void CommChannel::CloseWindow()
{
    m_Window.m_OpenRequest = 0;
    m_Window.m_CloseRequest = 1;
    m_Body = nullptr;
    if (m_CommText != nullptr)
    {
        m_CommText->m_Flags = (unsigned char)(m_CommText->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }
}

void CommChannel::WindowTick(float dt, CGameCamera* cam)
{
    // FUN_004cc140.
    if (m_Window.m_Open == 0)
    {
        return;
    }
    if (m_Window.m_OpenRequest != 0)
    {
        m_Window.m_OpenFraction = 1.0f;
        m_Window.m_OpenRequest = 0;
        m_Window.m_Open = 1;
    }
    else if (m_Window.m_CloseRequest != 0)
    {
        m_Window.m_OpenFraction = 0.0f;
        m_Window.m_CloseRequest = 0;
        m_Window.m_Open = 0;
    }
    m_Window.Layout(AsCamera(Win3DGetCamera())); // &DAT_0067dbf8

    // Cam's viewport is the screen rect of corners 0 and 3.
    Vector const upper = m_Window.m_CornerXform[0].translation;
    Vector const lower = m_Window.m_CornerXform[3].translation;
    int projected[4];
    int const* const screen = HUDProjectScreenRect(projected, &upper, &lower); // FUN_004c71b0
    int viewRect[4] = {screen[0], screen[1], screen[2], screen[3]};
    cam->SetViewportEx(viewRect, 1); // FUN_0040fb80

    if (m_Window.m_Open == 0)
    {
        return;
    }
    if (m_Body != nullptr && dt > 0.0f)
    {
        float remaining = dt;
        double remainingExact = 0.0;
        do
        {
            float const step = remaining < ADVANCE_STEP ? remaining : ADVANCE_STEP;
            m_Body->Advance(step);
            remainingExact = (double)remaining - step;
            remaining = (float)remainingExact;
        } while (remainingExact > 0.0);
    }
    if (m_WatchSpeaker != 0 && SimpleOfWatchable(m_Speaker.Target()) == nullptr && m_Window.m_Open != 0 &&
        m_Window.m_CloseRequest == 0)
    {
        CloseWindow();
    }
}

void CommChannel::Cancel()
{
    // FUN_004cc2c0.
    if (m_Window.m_Open != 0 && m_Window.m_CloseRequest == 0)
    {
        CloseWindow();
    }
    if (SinglePlayer())
    {
        g_Server->CommComplete(m_CompleteSender, m_CompleteReceiver, m_CompleteMsgID,
                               CommResult::CANCELLED);
    }
    StopVoice(); // inlined
}

void CommChannel::DrawFrame()
{
    // FUN_004cc440.
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG);
    ICamera* const cam = AsCamera(Win3DGetCamera());
    Win3DSetViewport(cam, g_HUDCommCpp, 0x660);
    Win3DApplyCamera(cam);
    EngineLightClearRegisteredList();
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

    float const winX = m_Window.m_WinPos.x;
    float const winY = m_Window.m_WinPos.y;
    float const winZ = m_Window.m_WinPos.z;
    Transform model;
    TransformSetIdentity(model);
    Win3DBindModelview(nullptr, &model); // FUN_00422690

    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, D3DBLEND_ZERO);
    Win3DBegin(WIN3D_LINES);
    Win3DColor4Ubv(g_HUDChromeColorRGBA);

    // FUN_00422b80: the top-left corner.
    float const left = winX - FRAME_INSET;
    float const top = winY + FRAME_INSET;
    float const right = left + FRAME_SIZE;
    float const bottom = top - FRAME_SIZE;
    Win3DVertex3f(left, top, winZ);
    Win3DVertex3f(right, top, winZ);
    Win3DVertex3f(right, top, winZ);
    Win3DVertex3f(right, bottom, winZ);
    Win3DVertex3f(right, bottom, winZ);
    Win3DVertex3f(left, bottom, winZ);
    Win3DVertex3f(left, bottom, winZ);
    Win3DVertex3f(left, top, winZ);
    Win3DEnd(); // tail jump FUN_00421690
}

void CommChannel::DrawPortrait(CGameCamera* cam, CEngineLight* light, void* backdropTexture)
{
    // FUN_004cc660.
    ICamera* const camIface = AsCamera(cam);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_BLEND);
    Win3DApplyCamera(camIface);
    Win3DSetViewport(camIface, g_HUDCommCpp, 0x6a1);
    Win3DDisable(WIN3D_BLEND);
    Win3DBindTexture(backdropTexture);
    Win3DColor3Ub(0x80, 0x80, 0xc8);
    Win3DBegin(WIN3D_QUADS);
    Win3DTexCoord2f(0.0f, 0.0f);
    Win3DVertex3f(-PORTRAIT_HALF, PORTRAIT_HALF, PORTRAIT_Z);
    Win3DTexCoord2f(PORTRAIT_U1, 0.0f);
    Win3DVertex3f(PORTRAIT_HALF, PORTRAIT_HALF, PORTRAIT_Z);
    Win3DTexCoord2f(PORTRAIT_U1, PORTRAIT_V1);
    Win3DVertex3f(PORTRAIT_HALF, -PORTRAIT_HALF, PORTRAIT_Z);
    Win3DTexCoord2f(0.0f, PORTRAIT_V1);
    Win3DVertex3f(-PORTRAIT_HALF, -PORTRAIT_HALF, PORTRAIT_Z);
    Win3DEnd();

    unsigned char const dim[3] = {0x14, 0x14, 0x14};
    EngineLightSetAmbientRGBBytes(dim);
    CEngineLight* const lights[1] = {light};
    EngineLightApplyList(lights, 1, camIface, nullptr); // FUN_004102c0
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
    {
        unsigned char const full[3] = {0xff, 0xff, 0xff};
        EngineLightSetAmbientRGBBytes(full);
    }
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthFunc(D3DCMP_LESSEQUAL);
    Win3DSetDepthWrite(1);

    if (m_Body != nullptr && m_Body->m_Deformable != nullptr)
    {
        int zeros[5] = {0, 0, 0, 0, 0};
        int outLOD = 0;
        DALib::g_Deform->SetLOD(m_Body->m_Deformable, 0.0f, zeros);                  // slot 15
        DALib::g_Deform->Draw(m_Body->m_Deformable, cam, zeros, nullptr, &outLOD, 0); // slot 16
        DALib::g_MaterialBatcher->FlushAll(1);                                   // slot 10
    }
    EngineLightClearRegisteredList();
}

void CommDrawStatic(int const* rect)
{
    // FUN_004cc9a0.
    TextureRef* const staticTexture = GetHUDStaticTexture(); // DAT_00673570
    if (staticTexture->m_Texture == nullptr)
    {
        staticTexture->Load("static");
    }
    Win3DSetOrtho2D(); // FUN_004225e0
    Win3DBindTexture(staticTexture->GetGPUHandle(0));
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DColor3Ub(STATIC_BRIGHTNESS, STATIC_BRIGHTNESS, STATIC_BRIGHTNESS);
    switch (GetHUDStaticBlend()) // DAT_00612374
    {
    case 1:
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case 2:
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_ONE);
        break;
    case 3:
        Win3DSetBlendFunc(D3DBLEND_SRCCOLOR, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case 4:
        Win3DSetBlendFunc(D3DBLEND_SRCCOLOR, WIN3D_BLEND_ONE);
        break;
    case 5:
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case 6:
        Win3DColor3Ub(0x80, 0x80, 0x80);
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
        break;
    case 7:
        Win3DDisable(WIN3D_BLEND);
        Win3DSetBlendFunc(D3DBLEND_SRCCOLOR, D3DBLEND_INVSRCCOLOR);
        break;
    default:
        return;
    }
    int const random = rand();
    float const u = (float)((double)(random & 0xff) * STATIC_UV_STEP);
    float const v = (float)((double)((random >> 4) & 0xfc) * STATIC_UV_STEP);
    Win3DBegin(WIN3D_QUADS);
    Win3DTexCoord2f(u, v);
    Win3DVertex3f((float)rect[0], (float)rect[1], 0.0f);
    float const u1 = u + 1.0f;
    Win3DTexCoord2f(u1, v);
    Win3DVertex3f((float)rect[2], (float)rect[1], 0.0f);
    float const v1 = v + 1.0f;
    Win3DTexCoord2f(u1, v1);
    Win3DVertex3f((float)rect[2], (float)rect[3], 0.0f);
    Win3DTexCoord2f(u, v1);
    Win3DVertex3f((float)rect[0], (float)rect[3], 0.0f);
    Win3DEnd();
}

// ============================================================================================
// HUD_Receiver
// ============================================================================================

CHUD_Receiver::CHUD_Receiver(INIReader& reader) : m_Light(nullptr), m_LowEndCommButton(nullptr)
{
    // FUN_004cd350.
    m_SlotA.inbox = nullptr;
    m_SlotA.channel = nullptr;
    m_SlotA.priority = 0;
    m_SlotA.active = 0;
    m_SlotA.deferred = 0;
    m_SlotA.Pad0e[0] = m_SlotA.Pad0e[1] = 0;
    m_SlotB = m_SlotA;
    // Retail leaves these until the ini sets them; the port zeroes them.
    memset(&m_SpeakerRotate, 0, sizeof(m_SpeakerRotate));
    memset(&m_MaleOffset, 0, sizeof(m_MaleOffset));
    memset(&m_FemaleOffset, 0, sizeof(m_FemaleOffset));
    m_Camera.Construct(); // FUN_0051b2f0

    Win3DReparent(this, nullptr); // FUN_0059dd00
    Win3DRegister(this);          // FUN_0059dbf0
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    CHUDItem::m_Name = "RadioReceiver"; // FUN_00417c50(+0x84, 0x20, ...)
    m_Light = nullptr;
    // FUN_0040fb60: the two stores, nothing else.
    m_Camera.m_ZNear = 1.4f;
    m_Camera.m_ZFar = 50.0f;

    while (reader.ReadValue())
    {
        if (m_ChannelA.m_Window.ReadINI(reader))
        {
            continue;
        }
        if (reader.IsValue("speaker_offset"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: speaker_offset is obsolete in hud ini file %s, use "
                  "male_speaker_offset or female_speaker_offset instead\n",
                  g_HUDCommCpp, 0x7e7, reader.GetFileName());
        }
        else if (reader.IsValue("male_speaker_offset"))
        {
            float const x = reader.GetValueFloat(0);
            float const y = reader.GetValueFloat(1);
            float const z = reader.GetValueFloat(2);
            m_MaleOffset = {x, y, z};
        }
        else if (reader.IsValue("female_speaker_offset"))
        {
            float const x = reader.GetValueFloat(0);
            float const y = reader.GetValueFloat(1);
            float const z = reader.GetValueFloat(2);
            m_FemaleOffset = {x, y, z};
        }
        else if (reader.IsValue("speaker_rotate"))
        {
            Vector angles;
            angles.x = reader.GetValueFloat(0);
            angles.y = reader.GetValueFloat(1);
            angles.z = reader.GetValueFloat(2);
            Matrix const rotation = EulerMatrix(angles);
            m_SpeakerRotate = rotation;
        }
        else if (reader.IsValue("video_fovx"))
        {
            m_Camera.SetHalfFovX(reader.GetValueFloat(0)); // FUN_0040f8c0
        }
        else if (reader.IsValue("backdrop"))
        {
            m_Backdrop.Load(reader.GetValueString());
        }
    }

    // The portrait key light.
    CEngineLight* const newLight = static_cast<CEngineLight*>(operator new(sizeof(CEngineLight)));
    EngineLightInit(newLight, LIGHT_NONE);          // FUN_00410ca0
    newLight->SetType(LIGHT_POINT, false); // FUN_004110c0
    Vector const lightPos = {0.23f, 0.31f, -0.92f};
    newLight->SetPosition(&lightPos); // FUN_00410ef0
    unsigned char const lightColour[3] = {0x80, 0x80, 0x80};
    newLight->SetColorBytesAlt(lightColour); // FUN_004115b0
    newLight->SetRadius(1.0e9f);             // FUN_00411300
    if (newLight->CEngineLight::Enable())
    {
        m_Light = newLight;
    }
    else
    {
        EngineLightDelete(newLight);
        m_Light = nullptr;
    }

    // Channel A takes the receiver's pose, and its window a fixed spot.
    m_ChannelA.m_SpeakerRotate = m_SpeakerRotate;
    m_ChannelA.m_MaleOffset = m_MaleOffset;
    m_ChannelA.m_FemaleOffset = m_FemaleOffset;
    m_ChannelA.m_Window.m_WinPos = {-1.068f, 0.65f, -2.392f};

    m_SlotA.channel = &m_ChannelA;
    m_SlotA.inbox = &g_CommInboxPlayer;
    m_SlotB.inbox = &g_CommInboxOther;
    m_SlotB.channel = &m_ChannelB;
    g_CommDuck.m_TargetDB = 0.0f;
    g_CommDuck.m_CurrentDB = 0.0f;
    g_CommDuck.m_FadeRemaining = -1.0f;
    g_CommDuck.m_RefCount = 0;
    SetHUDCommInstance(this);

    // The low-detail comm button.
    m_LowEndCommButton = WinFactoryCreate("LowEndCommButton", "ButtonControl", this, nullptr);
    if (m_LowEndCommButton == nullptr)
        return;

    // ButtonControl::Init FUN_0055ac30.
    Vector const commButtonOffset = {-0.1617f, 0.0986f, -0.362f};
    Vector const commButtonHalfExtents = {0.0f, 0.0f, 0.0f};
    static_cast<CNNButtonControl*>(m_LowEndCommButton)
        ->Init("interface\\HUD\\HUD_genericcomm.3db", nullptr, nullptr, nullptr,
               &commButtonOffset, nullptr, &commButtonHalfExtents, 0, 0, 0, 0, 0, 0, 0);
    m_LowEndCommButton->m_Flags = (unsigned char)(m_LowEndCommButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
}

CHUD_Receiver::~CHUD_Receiver()
{
    // FUN_004ce8f0.
    Win3DDeleteTree(m_LowEndCommButton);
    if (m_Backdrop.m_Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(m_Backdrop.m_Texture); // slot +0x38
        m_Backdrop.m_Texture = nullptr;
    }
    if (m_Light != nullptr)
    {
        EngineLightDelete(m_Light);
    }
    m_Light = nullptr;
    g_EngineCharacterCache.DeleteAll();
    SetHUDCommInstance(nullptr);
    m_Camera.m_Watched.Set(nullptr);        // FUN_004ceb50, inlined
    // The members follow: Backdrop (nothing left to release), channel B (FUN_004cabd0,
    // FUN_004cab70, FUN_004cbb40, the vector, the watcher), channel A, then HUDItem's watcher and
    // Win3D's destructor.
}

bool CHUD_Receiver::Init()
{
    // FUN_004cdf30.
    g_CommInboxPlayer.m_Count = 0;
    g_CommInboxOther.m_Count = 0;
    return true;
}

void CHUD_Receiver::UpdateInactive()
{
    // FUN_00406d10: a tail call of Update.
    Update();
}

void CHUD_Receiver::Update()
{
    // FUN_004cd9d0. No null test on the button.
    if (m_ChannelA.m_Window.m_Open != 0 &&
        (!((double)GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0) || m_ChannelA.m_NoPortrait == 1))
    {
        m_LowEndCommButton->m_Flags = (unsigned char)(m_LowEndCommButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    }
    else
    {
        m_LowEndCommButton->m_Flags = (unsigned char)(m_LowEndCommButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }
    if (ShouldSkipLocalServerTick()) // FUN_0042d740
    {
        return;
    }
    // Win3D's child walk, the next sibling read first.
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        if ((child->m_Flags & WIN3D_ACTIVE) != 0)
        {
            child->Update();
        }
        else
        {
            child->UpdateInactive();
        }
        child = next;
    }

    float const dt = (float)GetClientFrameTimeCapped(); // FUN_0042d680
    // Slot A is FUN_004ce4c0 inlined, with FUN_004cdf40 called for the
    // head's priority where the out-of-line copy inlines it; the two bodies are the same.
    UpdateSlot(&m_SlotA, dt);
    UpdateSlot(&m_SlotB, dt);
    ClientSoundFadeDB(g_CommDuck.m_CurrentDB, g_CommDuck.m_TargetDB, dt, &g_CommDuck.m_FadeRemaining,
                      &g_CommDuck.m_CurrentDB); // FUN_00427940
    if (m_SlotB.channel != nullptr)
    {
        m_SlotB.channel->m_DuckDB = g_CommDuck.m_CurrentDB;
    }
    m_ChannelA.WindowTick(dt, &m_Camera);
}

void CHUD_Receiver::Draw()
{
    // FUN_004cd8a0.
    if (IsLetterboxVisible())
    {
        return;
    }
    if (IsNeuroNetNavMapOpen())
    {
        return;
    }
    if (Win3DFindByName("NN_Trade") != nullptr) // FUN_0059da10
    {
        return;
    }
    void* const backdropTexture = m_Backdrop.GetGPUHandle(0);
    CEngineLight* const portraitLight = m_Light;
    if (m_ChannelA.m_Window.m_Open != 0)
    {
        m_ChannelA.DrawFrame();
        if ((double)GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0)
        {
            ICamera* const win3DCam = AsCamera(Win3DGetCamera());
            if (m_ChannelA.m_Body != nullptr && m_ChannelA.m_Body->m_Deformable != nullptr)
            {
                m_ChannelA.DrawPortrait(&m_Camera, portraitLight, backdropTexture);
                Win3DSetViewport(win3DCam, g_HUDCommCpp, 0x6ee);
            }
            Win3DSetViewport(win3DCam, g_HUDCommCpp, 0xbd8);
            m_ChannelA.m_Window.DrawCorners();
            Win3DSetOrtho2D();
            Win3DDisable(WIN3D_CULL_FACE);
            if (m_ChannelA.m_Window.m_Static != 0)
            {
                CommDrawStatic(m_ChannelA.m_Window.m_Rect);
            }
        }
        ICamera* const win3DCam = AsCamera(Win3DGetCamera());
        Win3DSetViewport(win3DCam, g_HUDCommCpp, 0x6f5);
        Win3DApplyCamera(win3DCam);
    }
    DrawChildren(); // tail jump FUN_0059e5c0
}

int CHUD_Receiver::MaxVoicePriority(CommMessage const* msg)
{
    // FUN_004cdf40.
    int best = -100;
    CVoiceProfile* const profile = LookupClientVoice(msg->m_VoiceID);
    if (profile == nullptr)
    {
        return -100;
    }
    for (int index = 0; index < msg->m_TextCount; ++index)
    {
        CVoiceMsg* const voiceMsg = profile->FindMessage(msg->m_TextIDs[index]);
        if (voiceMsg == nullptr)
            continue;

        int const priority = voiceMsg->GetPriority();
        if (priority > best)
        {
            best = priority;
        }
    }
    return best;
}

void CHUD_Receiver::CommCancelled(CommMessage const* msg)
{
    // FUN_004cdfc0.
    if (SinglePlayer())
    {
        g_Server->CommComplete(msg->m_Sender, msg->m_Receiver, LastTextID(msg), msg->m_Result);
    }
}

void CHUD_Receiver::UpdateSlot(CommSlot* slot, float dt)
{
    // FUN_004ce4c0.
    bool const finished = slot->channel->TickVoice(dt);
    if (finished)
    {
        slot->priority = 0;
        slot->active = 0;
    }
    CommMessage head;
    if (!slot->inbox->Peek(&head)) // inlined
    {
        return;
    }
    int const best = MaxVoicePriority(&head); // inlined

    // A negative-priority head drops itself when something higher is
    // playing.
    bool droppedFlag = false;
    if (best < 0 && slot->active != 0 && best < slot->priority)
    {
        CommMessage dropped;
        slot->inbox->Pop(&dropped); // inlined
        droppedFlag = true;
        dropped.m_Result = CommResult::CANCELLED;
        CommCancelled(&dropped); // inlined
    }
    // A negative-priority message playing is cut by anything above it.
    if (slot->active != 0 && slot->priority < 0 && best > slot->priority)
    {
        slot->channel->Cancel(); // inlined, FUN_004cbb40 at the end
    }
    if (droppedFlag)
    {
        return;
    }
    if (finished)
    {
        slot->inbox->Pop(&head); // inlined, into the peek record
        Dispatch(slot, &head);
        slot->deferred = 0;
    }
    else if (best > g_CommConflictPriorityCutoff)
    {
        if (slot->deferred == 0)
        {
            slot->deferred = 1;
        }
    }
    else
    {
        CommMessage dropped;
        slot->inbox->Pop(&dropped); // FUN_004cdc60
        dropped.m_Result = CommResult::CANCELLED;
        CommCancelled(&dropped); // FUN_004cdfc0
    }
}

void CHUD_Receiver::Dispatch(CommSlot* slot, CommMessage* msg)
{
    // FUN_004ce000.
    CVoiceProfile* const profile = LookupClientVoice(msg->m_VoiceID);
    if (profile == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid VOICE id (%u) attempted to speak\n",
              g_HUDCommCpp, 0x934, msg->m_VoiceID);
        return;
    }
    msg->m_Attenuation = 0.0f;

    // The distance attenuation against the HUD's target (the player).
    CWatchable const* const targetWatch = CHUDItem::m_Target.Target();
    IObjRW* const targetRw = ObjRwFromWatchable(targetWatch);
    if (targetWatch != nullptr && targetRw != nullptr && msg->m_Sender != 0)
    {
        CObject* const senderObject = CommObjectOf(msg->m_Sender);
        if (senderObject == nullptr)
        {
            CommCancelled(msg);
            return;
        }
        if (!IsPlayerObjRwID(msg->m_Sender)) // FUN_004ce460
        {
            Vector const objectPos = senderObject->m_WorldPosition;
            Vector const targetPos = targetRw->GetPosition(); // slot 0
            float const deltaX = objectPos.x - targetPos.x;
            float const deltaY = objectPos.y - targetPos.y;
            float const deltaZ = objectPos.z - targetPos.z;
            double const length = sqrt((double)deltaX * deltaX +
                                       (double)deltaY * deltaY +
                                       (double)deltaZ * deltaZ); // FUN_00410190
            float const distance = (float)(length - senderObject->m_Radius);
            if (IsPlayerObjRwID(msg->m_Receiver)) // FUN_004ce490
            {
                // At or beyond FAR_DIST (NaN included).
                if (!(g_CommPlayerFarDist > distance))
                {
                    msg->m_Attenuation = g_CommPlayerFarDistAtten;
                }
                else
                {
                    msg->m_Attenuation = 0.0f;
                }
            }
            else
            {
                float maxAtten = 0.0f;
                float startAtten = 0.0f;
                float maxDist = 0.0f;
                if (MaxVoicePriority(msg) > g_WallaPriorityCutoff)
                {
                    maxDist = g_ChatterMaxDist;
                    startAtten = g_ChatterStartAtten;
                    maxAtten = g_ChatterMaxDistAtten;
                }
                else
                {
                    maxDist = g_WallaMaxDist;
                    startAtten = g_WallaStartAtten;
                    maxAtten = g_WallaMaxDistAtten;
                }
                if ((double)distance <= 0.0)
                {
                    msg->m_Attenuation = startAtten;
                }
                else if (distance > maxDist)
                {
                    CommCancelled(msg);
                    return;
                }
                else
                {
                    msg->m_Attenuation = (float)(
                        ((double)maxAtten - startAtten) *
                            ((double)distance / maxDist) +
                        startAtten);
                }
            }
        }
    }

    // The priority of what is about to play.
    slot->priority = MaxVoicePriority(msg); // inlined
    slot->active = 1;

    if (!IsPlayerObjRwID(msg->m_Receiver) && !IsPlayerObjRwID(msg->m_Sender))
    {
        // Someone else's chatter, positional, no window.
        CommChannel* const channel = slot->channel;
        channel->Reset();
        channel->Play(msg, false, false, true, &channel->m_CompleteSender, &channel->m_CompleteReceiver,
                      &channel->m_CompleteMsgID);
        channel->m_Linger = msg->m_Linger;
        return;
    }

    bool const toPlayer = IsPlayerObjRwID(msg->m_Receiver);
    bool const fromPlayer = IsPlayerObjRwID(msg->m_Sender);
    bool const noCostume = msg->m_SenderCostume.m_PartIDs[0] == 0 &&
                            msg->m_SenderCostume.m_PartIDs[1] == 0 &&
                            msg->m_SenderCostume.m_PartIDs[2] == 0 &&
                            msg->m_SenderCostume.m_PartIDs[3] == 0 &&
                            msg->m_SenderCostume.m_AccessoryCount == 0;
    bool const letterbox = IsLetterboxVisible();
    if (toPlayer && !fromPlayer && !noCostume && !letterbox)
    {
        // The talking head.
        CommChannel* const channel = slot->channel;
        channel->Reset();
        PlayOrRewindUISoundSlot(UI_SOUND_HUD_COMM_WINDOW); // FUN_005645c0
        CObject* const senderObject = CommObjectOf(msg->m_Sender);
        CObject* const receiverObject = CommObjectOf(msg->m_Receiver);
        channel->Appearance(senderObject, receiverObject, msg->m_SenderCostume, msg->m_CaptionIDs,
                            profile, this);
        channel->Play(msg, false, true, false, &channel->m_CompleteSender, &channel->m_CompleteReceiver,
                      &channel->m_CompleteMsgID);
        channel->m_Linger = msg->m_Linger;
        return;
    }
    slot->channel->PlayNoPortrait(msg, !letterbox); // FUN_004cad10
}

// ============================================================================================
// Free functions
// ============================================================================================

void SetHUDCommInstance(CHUD_Receiver* instance)
{
    g_HUDCommInstance = instance;
}

bool HUDCommIsWatchedObjectID(unsigned objectID)
{
    // FUN_004cc880.
    CHUD_Receiver const* const instance = g_HUDCommInstance;
    if (instance == nullptr)
    {
        return false;
    }

    // The watcher at +0x284 first.
    CSimple const* const first = SimpleOfWatchable(instance->m_ChannelB.m_Speaker.Target());
    if (first != nullptr && first->m_ID == objectID)
    {
        return true;
    }

    // Then the watcher at +0xb4.
    CSimple const* const second = SimpleOfWatchable(instance->m_ChannelA.m_Speaker.Target());
    if (second != nullptr && second->m_ID == objectID)
    {
        return true;
    }
    return false;
}

bool HUDCommIsWindowOpen()
{
    // FUN_004cc8d0: the window byte masked by !FUN_0041a3e0().
    CHUD_Receiver const* const instance = g_HUDCommInstance;
    if (instance == nullptr)
    {
        return false;
    }
    unsigned char const open = instance->m_ChannelA.m_Window.m_Open;
    return !IsLetterboxVisible() && open != 0;
}

void HUDCommPreloadCostume(Costume const* speakerCostume)
{
    // FUN_004cc900.
    if (g_HUDCommInstance == nullptr)
    {
        return;
    }
    if (g_EngineCharacterCache.FindOrCreate(*speakerCostume) == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to load costume %d/%d\n", g_HUDCommCpp, 0x119,
              speakerCostume->m_PartIDs[1], speakerCostume->m_PartIDs[0]);
    }
}

bool IsNeuroNetNavMapOpen()
{
    // FUN_004a2c50.
    return Win3DFindByName("NeuroNetNavMap") != nullptr;
}
