// The comm window: two voice channels with a talking head and caption, fed from the comm inbox.
//
// The class is declared in HUDComm.h. The talking head and voice lines go through the character
// info script database and the sound archetypes.
//
// Retail: freelancer.exe, Client\Space\HUD_Comm.cpp and Client\space\radio.h.

#include "HUDComm.h"

#include "GameFlow/CharacterInfoDB.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Graphics/EngineCharacter.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/ClientMath.h"
#include "Common/Fonts/FontString.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "HUDTarget.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Core/PerfOptions.h"
#include "Space/PlayerBehavior.h"
#include "Common/Audio/SoundConfig.h"     // the [CFG] comm ducking / dialogue pan values
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Common/Audio/Voice.h"
#include "Interface/WinFactory.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Constants.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "SoundManager/SoundManager.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Port/BitCast.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <list>
#include <string>

CommInbox g_CommInboxPlayer;
CommInbox g_CommInboxOther;
CommDuck g_CommDuck = {0.0f, 0.0f, -1.0f, 0};

// Helpers local to this file.
namespace
{
    CHUD_Receiver* g_HUDCommInstance = nullptr;

    CHudfactory<CHUD_Receiver> g_HUDReceiverFactory("Receiver");

    char const g_HUDCommCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\HUD_Comm.cpp";
    char const g_RadioH[] = "E:\\FL\\Scratch\\Source\\Client\\space\\radio.h";

    unsigned const COMM_INBOX_CAPACITY = 16;

    // The original keeps the permutation in a 16-int array and writes it without a bound; more
    // than 16 numbers overrun it. A 0x100-wchar resource string holds at most 128 numbers, so
    // this array holds that many: every input the original survives behaves the same, and
    // nothing can overrun.
    int const COMM_PERMUTATION_SLOTS = 0x80;

    float const LINE_RETRY_SECONDS = 3.0f;
    float const ADVANCE_STEP = 0.2f;
    float const APPEARANCE_WARM_UP = 0.1f;
    float const CORNER_OPEN_RATE = 2.5f;
    float const HALF = 0.5f;
    float const FRAME_INSET = 0.105f;
    float const FRAME_SIZE = 0.207f;
    float const PORTRAIT_U1 = 1.0f;
    float const PORTRAIT_V1 = 1.0f;
    float const PORTRAIT_Z = -30.0f;
    float const PORTRAIT_HALF = 3.0f;      // +/-
    unsigned char const STATIC_BRIGHTNESS = 0xff;
    float const STATIC_UV_STEP = 0.00390625f;
    float const PAN_PITCH_LIMIT = 0.1745329350233078f;
    double const PAN_MIN_DISTANCE = 0.1;
    double const PAN_RANGE_SCALE = 0.005555555555555556;
    double const PAN_FLOOR_SCALE = 0.01;
    double const PAN_SCALE = 100.0;

    // The player's IObjRW id against an id (a message's Sender or Receiver). Not
    // PlayerSpawn.h's IsPlayerShipID: a different test, hence a different name.
    bool IsPlayerObjRwID(unsigned objectID)
    {
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
        {
            return false;
        }
        return player->GetID() == objectID;
    }

    // The lookup every speaker site repeats: the gameobj's CObject, kept only when it is a
    // CLASS_EQ_OBJ.
    CObject* CommObjectOf(unsigned objectID)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(objectID, 0);
        if (gameobj == nullptr)
        {
            return nullptr;
        }
        CBase const* const base = static_cast<IObjInspectImpl*>(gameobj);
        CObject* const object = base->Cobject();
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return nullptr;
        }
        return object;
    }

    // The watcher-to-object step, null-tested.
    CSimple* SimpleOfWatchable(CWatchable const* watched)
    {
        if (watched == nullptr)
        {
            return nullptr;
        }
        return CSimple::FromSelfWatchable(watched);
    }

    CWatchable const* WatchableOf(CObject* object)
    {
        if (object == nullptr)
        {
            return nullptr;
        }
        return &static_cast<CSimple*>(object)->GetSelfWatchable();
    }

    // The last text id, or the caption ids when there are none. A count above 16 answers the
    // last entry of the array; the original reads past the array there.
    unsigned LastTextID(CommMessage const* msg)
    {
        if (msg->TextCount == 0)
            return msg->CaptionIDs;
        int const slots = (int)(sizeof(msg->TextIDs) / sizeof(msg->TextIDs[0]));
        int const last = (msg->TextCount < slots) ? msg->TextCount - 1 : slots - 1;
        return msg->TextIDs[last];
    }

    // PlayClientSoundArch on a voice message: the CVoiceMsg itself (an Archetype::ISound) is
    // the sound archetype, with the alternate-start byte 0.
    unsigned char PlayVoiceMsgArch(CVoiceMsg* msg, SoundPlayKey const* playKey, ISoundSource** outSource)
    {
        ISoundSource* handle = nullptr;
        unsigned char const ok = PlayClientSoundArch(msg, playKey, &handle, 0);
        *outSource = handle;
        return ok;
    }

    // Play's ducking push.
    void PushCommDuck()
    {
        PushClientSoundDucking();
        if (g_CommDuck.RefCount == 0)
        {
            g_CommDuck.TargetDB = GetClientCommDuckDownBy();
            g_CommDuck.FadeRemaining = GetClientCommDuckDownTime();
        }
        ++g_CommDuck.RefCount;
    }

    // The CObject of a watcher-derived CSimple, as Appearance's caption needs it.
    CObject* ObjectOfSimple(CSimple* simple)
    {
        return simple;
    }
} // namespace

// ============================================================================================
// Radio inbox
// ============================================================================================

// Retail: 0x004cdc30
CommMessage::CommMessage()
    : Sender(0),
      Receiver(0),
      VoiceID(0),
      CaptionIDs(0),
      TextCount(1),
      PermutationIDs(0),
      Attenuation(0.0f),
      Linger(0.0f),
      Result(CommResult::SUCCESS)
{
    // The original sets only the costume parts and accessory count, TextCount, PermutationIDs
    // and Linger; here every other field starts at zero too.
    memset(&SenderCostume, 0, sizeof(SenderCostume));
    memset(TextIDs, 0, sizeof(TextIDs));
}

CommInbox::CommInbox() : Count(0)
{
}

// Retail: 0x004ce810
void CommMessage::CopyFrom(CommMessage const* from)
{
    Sender = from->Sender;
    Receiver = from->Receiver;
    SenderCostume.CopyFrom(&from->SenderCostume);
    VoiceID = from->VoiceID;
    CaptionIDs = from->CaptionIDs;
    for (int index = 0; index < 16; ++index)
    {
        TextIDs[index] = from->TextIDs[index];
    }
    TextCount = from->TextCount;
    PermutationIDs = from->PermutationIDs;
    Attenuation = from->Attenuation;
    Linger = from->Linger;
    Result = from->Result;
}

// Retail: 0x004cde50
bool CommInbox::Peek(CommMessage* out) const
{
    if (Count == 0)
    {
        return false;
    }
    out->CopyFrom(&Records[0]);
    return true;
}

// Retail: 0x004cdc60
bool CommInbox::Pop(CommMessage* out)
{
    if (Count == 0)
    {
        return false;
    }
    out->CopyFrom(&Records[0]);
    for (unsigned index = 1; index < Count; ++index)
    {
        Records[index - 1].CopyFrom(&Records[index]);
    }
    --Count;
    return true;
}

// Retail: 0x0053bfb0
void ClientSendComm(unsigned playerID, unsigned sender, unsigned receiver, unsigned voiceID,
                    Costume const& senderCostume, unsigned captionIDs, unsigned const* textIDs,
                    int textCount, unsigned permutationIDs, float linger, bool unused)
{
    // The record is built locally first.
    (void)playerID;
    (void)unused;
    CommMessage record;
    record.Sender = sender;
    record.Receiver = receiver;
    record.SenderCostume.PartIDs[0] = senderCostume.PartIDs[0];
    record.SenderCostume.PartIDs[1] = senderCostume.PartIDs[1];
    record.SenderCostume.PartIDs[2] = senderCostume.PartIDs[2];
    record.SenderCostume.PartIDs[3] = senderCostume.PartIDs[3];
    record.VoiceID = voiceID;
    record.SenderCostume.AccessoryCount = senderCostume.AccessoryCount;
    for (int index = 0; index < (int)record.SenderCostume.AccessoryCount; ++index)
    {
        record.SenderCostume.AccessoryIDs[index] = senderCostume.AccessoryIDs[index];
    }
    record.CaptionIDs = captionIDs;
    if (textCount > 0)
    {
        memcpy(record.TextIDs, textIDs, (size_t)textCount * sizeof(unsigned));
    }
    record.TextCount = textCount;
    record.PermutationIDs = permutationIDs;
    record.Linger = linger;
    // Attenuation and Result are never written here: the original queues whatever its stack
    // held there; here the record carries 0 dB and SUCCESS. Dispatch overwrites Attenuation
    // before any read; Result reaches the server unchanged when Dispatch cancels the message
    // (CommCancelled).

    // The player's inbox when the player's ship sends or receives it.
    CommInbox* inbox = &g_CommInboxOther;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr && (player->GetID() == sender ||
                              player->GetID() == receiver))
    {
        inbox = &g_CommInboxPlayer;
    }

    if (inbox->Count >= COMM_INBOX_CAPACITY)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RadioH, 0x7c,
              "inbox overflow - too many comm messages");
        return;
    }
    CommMessage* const slot = &inbox->Records[inbox->Count];
    ++inbox->Count;
    slot->Sender = record.Sender;
    slot->Receiver = record.Receiver;
    slot->SenderCostume.CopyFrom(&record.SenderCostume);
    slot->VoiceID = record.VoiceID;
    slot->CaptionIDs = record.CaptionIDs;
    for (int index = 0; index < 16; ++index)
    {
        slot->TextIDs[index] = record.TextIDs[index];
    }
    slot->TextCount = record.TextCount;
    slot->PermutationIDs = record.PermutationIDs;
    slot->Attenuation = record.Attenuation;
    slot->Linger = record.Linger;
    slot->Result = record.Result;
}

// ============================================================================================
// Ducking
// ============================================================================================

// Retail: 0x004ca670
void CommDuck::Release()
{
    --RefCount;
    if (RefCount == 0)
    {
        TargetDB = 0.0f;
        FadeRemaining = GetClientCommDuckUpTime();
    }
}

// ============================================================================================
// CommVoice
// ============================================================================================

CommVoice::CommVoice() : m_Cursor(0)
{
    // The original leaves the line cursor unset; here it starts at 0.
    m_Speaker.Set(nullptr);
    m_Static = nullptr;
    ResetState();
}

// Retail: 0x004ca800
CommVoice::~CommVoice()
{
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
    // The vector's buffer and the watcher go with the members.
}

// Retail: 0x004ca910
void CommVoice::ResetState()
{
    if (m_Speaker.Target() != nullptr)
    {
        m_Speaker.Set(nullptr);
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

// Retail: 0x004caae0
void CommVoice::StopLines()
{
    for (size_t index = 0; index < m_Lines.size(); ++index)
    {
        CommLine& line = m_Lines[index];
        if (line.Msg != nullptr && line.Acquired == 1)
        {
            line.Msg->Release();
            line.Acquired = 0;
        }
        if (line.Source != nullptr)
        {
            line.Source->Stop();
            line.Source->Release();
            line.Source = nullptr;
        }
    }
    m_Lines.clear();
}

void CommVoice::DropDucking()
{
    if (m_Ducking != 0)
    {
        PopClientSoundDucking();
        g_CommDuck.Release();
        m_Ducking = 0;
    }
}

// Retail: 0x004cbb40
void CommVoice::StopVoice()
{
    // The cursor keeps its value.
    StopStatic();
    StopLines();
    DropDucking();
    ResetState();
}

// Retail: 0x004cae10
void CommVoice::Play(CommMessage const* msg, bool staticSound, bool duck, bool positionalArg,
                      unsigned* outSender, unsigned* outReceiver, unsigned* outLastMsgID)
{
    m_KeyBit2 = 0;
    *outSender = 0;
    *outReceiver = 0;
    *outLastMsgID = 0;
    m_Attenuation = msg->Attenuation;
    m_Positional = positionalArg ? 1 : 0;
    // No null test on the profile: every caller has already looked it up.
    CVoiceProfile* const profile = LookupClientVoice(msg->VoiceID);
    StopLines();

    // The play order.
    int permutation[COMM_PERMUTATION_SLOTS];
    int permutationCount = 0;
    if (msg->PermutationIDs != 0)
    {
        wchar_t orderText[0x100];
        if (GetIDsStringWWithRawFallback(msg->PermutationIDs, orderText, 0x100) == 0)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error loading resource string %d\n", g_HUDCommCpp,
                  0x2e8, msg->PermutationIDs);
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
        if (msg->TextCount > 1)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: No permutation for comm, playing %d messages in order\n",
                  g_HUDCommCpp, 0x2f3, msg->TextCount);
        }
        for (int index = 0; index < msg->TextCount; ++index)
        {
            permutation[index] = index;
        }
        permutationCount = msg->TextCount;
    }

    // Queue the lines.
    unsigned lastMsgID = 0;
    for (int index = 0; index < msg->TextCount; ++index)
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
        // below TextIDs, as in the original.
        if (part >= msg->TextCount)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Ignoring comm sequence permutation index %d which is >= "
                  "message count %d\n",
                  g_HUDCommCpp, 0x30f, part, msg->TextCount);
            continue;
        }
        unsigned const msgID = msg->TextIDs[part];
        CVoiceMsg* const voiceMsg = profile->FindMessage(msgID);
        if (voiceMsg == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid MSG id (%u) for voice profile (%s)\n",
                  g_HUDCommCpp, 0x318, msgID, profile->GetName());
            continue;
        }
        CommLine line;
        line.MsgID = msgID;
        line.Msg = voiceMsg;
        line.Acquired = 0;
        line.Source = nullptr;
        m_Lines.push_back(line);
        lastMsgID = msgID;
    }

    if (m_Lines.empty())
    {
        return;
    }

    *outSender = msg->Sender;
    *outReceiver = msg->Receiver;
    *outLastMsgID = lastMsgID;

    // Watch the sender.
    if (msg->Sender != 0)
    {
        CWatchable const* const watch = WatchableOf(CommObjectOf(msg->Sender));
        if (watch != m_Speaker.Target())
        {
            m_Speaker.Set(watch);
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

    // The first line.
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
    staticID.ID = CreateID("comm_static_1");
    Archetype::ISound* const staticArch = LookupClientSoundArch(&staticID);
    ISoundSource* handle = nullptr;
    unsigned char const started = PlayClientSoundArch(staticArch, nullptr, &handle, 0);
    m_Static = handle;
    if (started != 0)
    {
        SetClientSoundSourceType(m_Static, SOUND_SOURCE_VOICE);
    }
}

// Retail: 0x004cbfc0
bool CommVoice::PlayLine(CommLine* line)
{
    // The play key: flags with bits 0/1 cleared and bit 2 from m_KeyBit2, the attenuation,
    // everything else 0. The original leaves flag bits 3..31 as its stack held them; here they
    // are 0.
    SoundPlayKey playKey = {};
    playKey.Flags = (unsigned)((m_KeyBit2 << 2) & 4);
    playKey.AttenuationDB = (float)((double)m_Attenuation + m_DuckDB);
    if (PlayVoiceMsgArch(line->Msg, &playKey, &line->Source) != 0)
    {
        SetClientSoundSourceType(line->Source, SOUND_SOURCE_VOICE);
        line->Source->SetAttenuation(
            (float)((double)m_Attenuation + m_DuckDB));
        return true;
    }
    m_Timer = LINE_RETRY_SECONDS;
    return true;
}

// Retail: 0x004cc060
float CommVoice::Pan(float x, float y, float z)
{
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
    float const factor = GetClientDialoguePanFactor();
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
    : Open(0),
      OpenFraction(0.0f),
      FlyTime(0.5f),
      OpenRequest(0),
      CloseRequest(0),
      StaticFlag(1)
{
    Rect[0] = 0;
    Rect[1] = 0;
    Rect[2] = 1;
    Rect[3] = 1;
    WinPos = {0.3f, 0.3f, -1.0f};
    BtnPos = {0.0f, 0.0f, -2.0f};
    WinSizeX = 0.2f;
    WinSizeY = 0.2f;
    for (int index = 0; index < 4; ++index)
    {
        // Identity rotation, zero translation.
        TransformSetIdentity(CornerXform[index]);
    }
}

// Retail: 0x004cab70
CommWindow::~CommWindow()
{
    if (Corner.HasInstance())
    {
        Corner.ReleaseWithAnim();
    }
    // Then ~CClientMeshHolder.
}

// Retail: 0x004ccbd0
bool CommWindow::ReadINI(INIReader& reader)
{
    if (reader.IsValue("corner"))
    {
        Corner.LoadFromPath(reader.GetValueString(), 0, false);
        // The palette colour g_NNPaletteCyan.
        unsigned long const palette = g_NNPaletteCyan;
        unsigned char colour[4];
        memcpy(colour, &palette, sizeof(colour));
        Corner.SetColor(colour);
        return true;
    }
    if (reader.IsValue("btn_pos"))
    {
        // Value 1 is read first, then 0, then 2, as in the original.
        float const y = reader.GetValueFloat(1);
        float const x = reader.GetValueFloat(0);
        float const z = reader.GetValueFloat(2);
        BtnPos = {x, y, z};
        return true;
    }
    if (reader.IsValue("win_pos"))
    {
        float const y = reader.GetValueFloat(1);
        float const x = reader.GetValueFloat(0);
        float const z = reader.GetValueFloat(2);
        WinPos = {x, y, z};
        return true;
    }
    if (reader.IsValue("win_size"))
    {
        WinSizeX = reader.GetValueFloat(0);
        WinSizeY = reader.GetValueFloat(1);
        return true;
    }
    if (reader.IsValue("fly_time"))
    {
        FlyTime = reader.GetValueFloat(0);
        return true;
    }
    if (reader.IsValue("static"))
    {
        // 0 only when equal to zero (NaN sets it).
        StaticFlag = (reader.GetValueFloat(0) != 0.0f) ? 1 : 0;
        return true;
    }
    return false;
}

// Retail: 0x004ccde0
void CommWindow::Layout(ICamera* cam)
{
    float grow = static_cast<float>(static_cast<double>(OpenFraction) * CORNER_OPEN_RATE);
    if (grow < 0.0f)
    {
        grow = 0.0f;
    }
    else if (grow > 1.0f)
    {
        grow = 1.0f;
    }
    float size = OpenFraction;
    if (size < 0.0f)
    {
        size = 0.0f;
    }
    else if (size > 1.0f)
    {
        size = 1.0f;
    }

    // P = btnPos + (winPos - btnPos) * Grow.
    Vector delta;
    delta.x = WinPos.x - BtnPos.x;
    delta.y = WinPos.y - BtnPos.y;
    delta.z = WinPos.z - BtnPos.z;
    Vector scaled;
    scaled.x = static_cast<float>(static_cast<double>(delta.x) * grow);
    scaled.y = static_cast<float>(static_cast<double>(delta.y) * grow);
    scaled.z = static_cast<float>(static_cast<double>(delta.z) * grow);
    Vector centre;
    centre.x = BtnPos.x + scaled.x;
    centre.y = BtnPos.y + scaled.y;
    centre.z = BtnPos.z + scaled.z;
    float const halfW = static_cast<float>(static_cast<double>(size) * WinSizeX * HALF);
    float const halfH = static_cast<float>(static_cast<double>(size) * WinSizeY * HALF);

    // Corner 0: identity, upper left.
    Win3DIdentityRotation3X3(&CornerXform[0].rotation);
    CornerXform[0].translation.x = centre.x + -halfW;
    CornerXform[0].translation.y = centre.y + halfH;
    CornerXform[0].translation.z = centre.z + 0.0f;

    Vector angles;
    Matrix rotation;

    // Corner 1: turned 180 about Y, upper right.
    angles = {0.0f, 180.0f, 0.0f};
    rotation = EulerMatrix(angles);
    CornerXform[1].rotation = rotation;
    CornerXform[1].translation.x = static_cast<float>(static_cast<double>(centre.x) + halfW);
    CornerXform[1].translation.y = static_cast<float>(static_cast<double>(centre.y) + halfH);
    CornerXform[1].translation.z = centre.z;

    // Corner 2: turned 180 about X, lower left.
    angles = {180.0f, 0.0f, 0.0f};
    rotation = EulerMatrix(angles);
    CornerXform[2].rotation = rotation;
    CornerXform[2].translation.x = static_cast<float>(static_cast<double>(-halfW) + centre.x);
    CornerXform[2].translation.y = static_cast<float>(static_cast<double>(-halfH) + centre.y);
    CornerXform[2].translation.z = centre.z;

    // Corner 3: turned 180 about X and Y, lower right.
    angles = {180.0f, 180.0f, 0.0f};
    rotation = EulerMatrix(angles);
    CornerXform[3].rotation = rotation;
    CornerXform[3].translation.x = static_cast<float>(static_cast<double>(centre.x) + halfW);
    CornerXform[3].translation.y = static_cast<float>(static_cast<double>(-halfH) + centre.y);
    CornerXform[3].translation.z = centre.z;

    // Corners 0 and 3 projected, truncated.
    Vector projected0;
    Vector projected3;
    cam->ProjectVec(&projected0, &CornerXform[0].translation);
    cam->ProjectVec(&projected3, &CornerXform[3].translation);
    Rect[0] = static_cast<int>(projected0.x);
    Rect[1] = static_cast<int>(projected0.y);
    Rect[2] = static_cast<int>(projected3.x);
    Rect[3] = static_cast<int>(projected3.y);
}

// Retail: 0x004cd160
void CommWindow::DrawCorners()
{
    CEngineLight::ClearRegisteredList();
    unsigned char const white[3] = {0xff, 0xff, 0xff};
    EngineLightSetAmbientRGBBytes(white);
    if (!Corner.HasInstance())
    {
        return;
    }
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    for (int index = 0; index < 4; ++index)
    {
        Corner.SetMatrix(&CornerXform[index]);
        Corner.Render(Win3DGetCamera(), 0x100);
    }
}

// ============================================================================================
// CommChannel
// ============================================================================================

// Retail: 0x004ca690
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
    // The original leaves m_SpeakerRotate and the two offsets unset until CHUD_Receiver's
    // constructor copies its own in; here they start at zero.
    memset(&m_SpeakerRotate, 0, sizeof(m_SpeakerRotate));
    memset(&m_MaleOffset, 0, sizeof(m_MaleOffset));
    memset(&m_FemaleOffset, 0, sizeof(m_FemaleOffset));
}

// Retail: 0x004ca940
CommChannel::~CommChannel()
{
    // The window's and the voice's destructors follow.
    if (m_CommText != nullptr)
    {
        CWin3D::DeleteTree(m_CommText);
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

// Retail: 0x004cabd0
void CommChannel::Reset()
{
    if (m_CommText != nullptr)
    {
        CWin3D::DeleteTree(m_CommText);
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

// Retail: 0x004cad10
void CommChannel::PlayNoPortrait(CommMessage const* msg, bool positionalArg)
{
    if (m_CommText != nullptr)
    {
        CWin3D::DeleteTree(m_CommText);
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
    m_Linger = msg->Linger;
}

// Retail: 0x004cb250
void CommChannel::Appearance(CObject* speakerObject, CObject* receiverUnused,
                              Costume speakerCostume, unsigned inNameIDs,
                              CVoiceProfile* profile, CWin3D* parent)
{
    (void)receiverUnused;
    if (m_CommText != nullptr)
    {
        CWin3D::DeleteTree(m_CommText);
        m_CommText = nullptr;
    }
    StopVoice();
    m_Body = nullptr;
    m_NoPortrait = 0;
    m_WasBusy = 0;
    m_CompleteSender = 0;
    m_CompleteReceiver = 0;
    m_CompleteMsgID = 0;
    CWatchable const* const watch = WatchableOf(speakerObject);
    if (watch != GetSpeaker().Target())
    {
        GetSpeaker().Set(watch);
    }
    m_NameIDs = inNameIDs;
    m_Window.OpenRequest = 1;
    m_Window.CloseRequest = 0;
    m_Window.Open = 1;

    // The head only above detail level 0 (NaN included goes without).
    if ((double)GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0)
    {
        m_Body = g_EngineCharacterCache.FindOrCreate(speakerCostume);
        m_NoPortrait = 0;
        if (m_Body != nullptr)
        {
            int const gender = GetCostumeDescriptions()->GetCostumeGender(speakerCostume);
            Transform pose;
            Win3DIdentityRotation3X3(&pose.rotation); // then overwritten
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
            // SetHeight (only with an instance), SetPosePos and SetPoseOri (always).
            if (m_Body->GetDeformable() != nullptr)
            {
                DALib::g_Deform->SetHeight(m_Body->GetDeformable(), pose.translation.y);
            }
            DALib::g_Deform->SetPosePos(m_Body->GetDeformable(), &pose.translation);
            DALib::g_Deform->SetPoseOri(m_Body->GetDeformable(), &pose.rotation);

            // One pass over the voice's scripts.
            std::list<std::string>& scripts = profile->GetScripts();
            for (std::list<std::string>::iterator it = scripts.begin(); it != scripts.end(); ++it)
            {
                char const* const scriptName = it->c_str();
                Transform root;
                m_Body->GetRootTransform(&root);
                m_Body->SetRootTransform(root);
                if (scriptName[0] == 0)
                    continue;

                int playbackSlot = -1;
                for (int index = 0; index < 4; ++index)
                {
                    if (m_Body->GetAnimID(index) == -1)
                    {
                        playbackSlot = index;
                        break;
                    }
                }
                // The original goes on with slot -1 when all four are in use and writes the
                // name in front of the first animation name; here the script is skipped (no
                // name, no Play, no warning).
                if (playbackSlot == -1)
                    continue;
                m_Body->SetAnimName(playbackSlot, scriptName);
                // The script from the character info database, by the stored name.
                void* const animScript =
                    GetCharacterInfoDB()->AcquireScriptByName(m_Body->GetAnimName(playbackSlot).Data);
                // IDeformable::Play takes every trailing argument as a dword; a float goes through
                // as its bit pattern.
                if (DALib::g_Deform->Play(m_Body->GetDeformable(), &m_Body->GetMutableAnimID(playbackSlot), animScript,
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
                m_Body->Advance(step);
                remainingExact = (double)remaining - step;
                remaining = (float)remainingExact;
            } while (remainingExact > 0.0);

            m_Body->StopAnimations();

            // The second pass.
            for (std::list<std::string>::iterator it = scripts.begin(); it != scripts.end(); ++it)
            {
                char const* const scriptName = it->c_str();
                Transform root;
                m_Body->GetRootTransform(&root);
                m_Body->SetRootTransform(root);
                if (scriptName[0] == 0)
                    continue;

                int playbackSlot = -1;
                for (int index = 0; index < 4; ++index)
                {
                    if (m_Body->GetAnimID(index) == -1)
                    {
                        playbackSlot = index;
                        break;
                    }
                }
                // As in the first pass.
                if (playbackSlot == -1)
                    continue;
                m_Body->SetAnimName(playbackSlot, scriptName);
                void* const animScript =
                    GetCharacterInfoDB()->AcquireScriptByName(m_Body->GetAnimName(playbackSlot).Data);
                if (DALib::g_Deform->Play(m_Body->GetDeformable(), &m_Body->GetMutableAnimID(playbackSlot), animScript,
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
        // "TextControl" is the WINFACTORY<CNNTextControl> static (NNTextControl.cpp),
        // registered before WinMain, as in the original.
        m_CommText = static_cast<CNNTextControl*>(WinFactoryCreate("CommText", "TextControl", parent,
                                                                nullptr));
    }
    if (m_CommText == nullptr)
    {
        return;
    }
    m_CommText->ShowAndActivate();
    Vector const textPos = {-0.51f, 0.229f, -1.0f};
    m_CommText->Init("Normal", &textPos, nullptr, 0.129f, 0.06f, 1.0f, 0, 1, 0, 1);
    FontString* const font = m_CommText->GetFontString();
    font->EnableMultiLine();
    m_CommText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(g_HUDChromeColorRGBA), 1);

    // Pilot name, group name or object name, then m_NameIDs.
    wchar_t idsText[0x100];
    g_NNTextScratchB[0] = 0;
    int lineCount = 0;
    CSimple* const watched = SimpleOfWatchable(GetSpeaker().Target());
    if (watched != nullptr)
    {
        CObject* const object = ObjectOfSimple(watched);
        HUDWideText pilot = {nullptr, 0};
        if (GetShipPilotName(object, &pilot) != 0)
        {
            wcscat(g_NNTextScratchB, pilot.Text);
            lineCount = 1;
        }
        CSimple* const again = SimpleOfWatchable(GetSpeaker().Target());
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
                GetObjectIDsName(ObjectOfSimple(SimpleOfWatchable(GetSpeaker().Target())));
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
        if (pilot.Text != nullptr)
        {
            free(pilot.Text);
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
        m_CommText->SetText(g_NNTextScratchB);
    }
}

// Retail: 0x004cbc40
bool CommChannel::TickVoice(float dt)
{
    bool const noLines = m_Lines.empty();
    if ((IsSpeakerWatched() != 0 && SimpleOfWatchable(GetSpeaker().Target()) == nullptr) || noLines)
    {
        StopVoice();
    }
    else
    {
        CommLine* const current = &m_Lines[m_Cursor];
        float panValue = 0.0f;
        if (!CSpaceApp::GetScriptCameraLatch() && IsPositional() == 1)
        {
            ICamera* const listener = GetClientSoundListenerObject();
            CSimple const* const speakerSimple = SimpleOfWatchable(GetSpeaker().Target());
            if (speakerSimple != nullptr && listener != nullptr)
            {
                // The speaker in the listener's frame.
                Vector const speakerPos = speakerSimple->GetPosition();
                Transform const view = listener->GetTransform();
                float const deltaX = speakerPos.x - view.translation.x;
                float const deltaY = speakerPos.y - view.translation.y;
                float const deltaZ = speakerPos.z - view.translation.z;
                // Each axis is the dot product with a rotation column, summed z, y, x.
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
        if (current->Source != nullptr)
        {
            current->Source->SetPan(panValue);
            current->Source->SetAttenuation(
                (float)((double)GetDuckDB() + GetAttenuation()));
        }
        if (current->Source != nullptr && current->Source->IsFinished() != 0)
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

    bool busy = m_Window.Open != 0 && m_Window.CloseRequest == 0;
    if (IsSpeakerWatched() == 0 || SimpleOfWatchable(GetSpeaker().Target()) != nullptr)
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
    m_Window.OpenRequest = 0;
    m_Window.CloseRequest = 1;
    m_Body = nullptr;
    if (m_CommText != nullptr)
    {
        m_CommText->HideAndDeactivate();
    }
}

// Retail: 0x004cc140
void CommChannel::WindowTick(float dt, CGameCamera* cam)
{
    if (m_Window.Open == 0)
    {
        return;
    }
    if (m_Window.OpenRequest != 0)
    {
        m_Window.OpenFraction = 1.0f;
        m_Window.OpenRequest = 0;
        m_Window.Open = 1;
    }
    else if (m_Window.CloseRequest != 0)
    {
        m_Window.OpenFraction = 0.0f;
        m_Window.CloseRequest = 0;
        m_Window.Open = 0;
    }
    m_Window.Layout(AsCamera(Win3DGetCamera()));

    // Cam's viewport is the screen rect of corners 0 and 3.
    Vector const upper = m_Window.CornerXform[0].translation;
    Vector const lower = m_Window.CornerXform[3].translation;
    int projected[4];
    int const* const screen = HUDProjectScreenRect(projected, &upper, &lower);
    int viewRect[4] = {screen[0], screen[1], screen[2], screen[3]};
    cam->SetViewportEx(viewRect, 1);

    if (m_Window.Open == 0)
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
    if (IsSpeakerWatched() != 0 && SimpleOfWatchable(GetSpeaker().Target()) == nullptr && m_Window.Open != 0 &&
        m_Window.CloseRequest == 0)
    {
        CloseWindow();
    }
}

// Retail: 0x004cc2c0
void CommChannel::Cancel()
{
    if (m_Window.Open != 0 && m_Window.CloseRequest == 0)
    {
        CloseWindow();
    }
    if (SinglePlayer())
    {
        g_Server->CommComplete(m_CompleteSender, m_CompleteReceiver, m_CompleteMsgID,
                               CommResult::CANCELLED);
    }
    StopVoice();
}

// Retail: 0x004cc440
void CommChannel::DrawFrame()
{
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG);
    ICamera* const cam = AsCamera(Win3DGetCamera());
    Win3DSetViewport(cam, g_HUDCommCpp, 0x660);
    Win3DApplyCamera(cam);
    CEngineLight::ClearRegisteredList();
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

    float const winX = m_Window.WinPos.x;
    float const winY = m_Window.WinPos.y;
    float const winZ = m_Window.WinPos.z;
    Transform model;
    TransformSetIdentity(model);
    Win3DBindModelview(nullptr, &model);

    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, D3DBLEND_ZERO);
    Win3DBegin(WIN3D_LINES);
    Win3DColor4Ubv(g_HUDChromeColorRGBA);

    // The top-left corner.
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
    Win3DEnd();
}

// Retail: 0x004cc660
void CommChannel::DrawPortrait(CGameCamera* cam, CEngineLight* light, void* backdropTexture)
{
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
    EngineLightApplyList(lights, 1, camIface, nullptr);
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
    {
        unsigned char const full[3] = {0xff, 0xff, 0xff};
        EngineLightSetAmbientRGBBytes(full);
    }
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthFunc(D3DCMP_LESSEQUAL);
    Win3DSetDepthWrite(1);

    if (m_Body != nullptr && m_Body->GetDeformable() != nullptr)
    {
        int zeros[5] = {0, 0, 0, 0, 0};
        int outLOD = 0;
        DALib::g_Deform->SetLOD(m_Body->GetDeformable(), 0.0f, zeros);
        DALib::g_Deform->Draw(m_Body->GetDeformable(), cam, zeros, nullptr, &outLOD, 0);
        DALib::g_MaterialBatcher->FlushAll(1);
    }
    CEngineLight::ClearRegisteredList();
}

// Retail: 0x004cc9a0
void CommDrawStatic(int const* rect)
{
    TextureRef* const staticTexture = GetHUDStaticTexture();
    if (staticTexture->Texture == nullptr)
    {
        staticTexture->Load("static");
    }
    Win3DSetOrtho2D();
    Win3DBindTexture(staticTexture->GetGPUHandle(0));
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DColor3Ub(STATIC_BRIGHTNESS, STATIC_BRIGHTNESS, STATIC_BRIGHTNESS);
    switch (GetHUDStaticBlend())
    {
    case HUD_STATIC_BLEND_SRCALPHA_INVSRCALPHA:
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case HUD_STATIC_BLEND_SRCALPHA_ONE:
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_ONE);
        break;
    case HUD_STATIC_BLEND_SRCCOLOR_INVSRCALPHA:
        Win3DSetBlendFunc(D3DBLEND_SRCCOLOR, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case HUD_STATIC_BLEND_SRCCOLOR_ONE:
        Win3DSetBlendFunc(D3DBLEND_SRCCOLOR, WIN3D_BLEND_ONE);
        break;
    case HUD_STATIC_BLEND_ONE_INVSRCALPHA:
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_INV_SRC_ALPHA);
        break;
    case HUD_STATIC_BLEND_ONE_ONE:
        Win3DColor3Ub(0x80, 0x80, 0x80);
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
        break;
    case HUD_STATIC_BLEND_OPAQUE:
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
// CHUD_Receiver
// ============================================================================================

// Retail: 0x004cd350
CHUD_Receiver::CHUD_Receiver(INIReader& reader) : m_Light(nullptr), m_LowEndCommButton(nullptr)
{
    m_PlayerSlot.Inbox = nullptr;
    m_PlayerSlot.Channel = nullptr;
    m_PlayerSlot.Priority = 0;
    m_PlayerSlot.Active = 0;
    m_PlayerSlot.Deferred = 0;
    m_OtherSlot = m_PlayerSlot;
    // Retail leaves these until the ini sets them; the port zeroes them.
    memset(&m_SpeakerRotate, 0, sizeof(m_SpeakerRotate));
    memset(&m_MaleOffset, 0, sizeof(m_MaleOffset));
    memset(&m_FemaleOffset, 0, sizeof(m_FemaleOffset));
    m_Camera.Construct();

    CWin3D::Reparent(this, nullptr);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);
    CHUDItem::m_Name = "RadioReceiver";
    m_Light = nullptr;
    // Only the near and far planes.
    m_Camera.ZNear = 1.4f;
    m_Camera.ZFar = 50.0f;

    while (reader.ReadValue())
    {
        if (m_PlayerChannel.m_Window.ReadINI(reader))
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
            m_Camera.SetHalfFovX(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("backdrop"))
        {
            m_Backdrop.Load(reader.GetValueString());
        }
    }

    // The portrait key light.
    CEngineLight* const newLight = static_cast<CEngineLight*>(operator new(sizeof(CEngineLight)));
    EngineLightInit(newLight, LIGHT_NONE);
    newLight->SetType(LIGHT_POINT, false);
    Vector const lightPos = {0.23f, 0.31f, -0.92f};
    newLight->SetPosition(&lightPos);
    unsigned char const lightColour[3] = {0x80, 0x80, 0x80};
    newLight->SetColorBytesAlt(lightColour);
    newLight->SetRadius(1.0e9f);
    if (newLight->Enable())
    {
        m_Light = newLight;
    }
    else
    {
        EngineLightDelete(newLight);
        m_Light = nullptr;
    }

    // Channel A takes the receiver's pose, and its window a fixed spot.
    m_PlayerChannel.m_SpeakerRotate = m_SpeakerRotate;
    m_PlayerChannel.m_MaleOffset = m_MaleOffset;
    m_PlayerChannel.m_FemaleOffset = m_FemaleOffset;
    m_PlayerChannel.m_Window.WinPos = {-1.068f, 0.65f, -2.392f};

    m_PlayerSlot.Channel = &m_PlayerChannel;
    m_PlayerSlot.Inbox = &g_CommInboxPlayer;
    m_OtherSlot.Inbox = &g_CommInboxOther;
    m_OtherSlot.Channel = &m_OtherChannel;
    g_CommDuck.TargetDB = 0.0f;
    g_CommDuck.CurrentDB = 0.0f;
    g_CommDuck.FadeRemaining = -1.0f;
    g_CommDuck.RefCount = 0;
    SetHUDCommInstance(this);

    // The low-detail comm button.
    m_LowEndCommButton = WinFactoryCreate("LowEndCommButton", "ButtonControl", this, nullptr);
    if (m_LowEndCommButton == nullptr)
        return;

    Vector const commButtonOffset = {-0.1617f, 0.0986f, -0.362f};
    Vector const commButtonHalfExtents = {0.0f, 0.0f, 0.0f};
    static_cast<CNNButtonControl*>(m_LowEndCommButton)
        ->Init("interface\\HUD\\HUD_genericcomm.3db", nullptr, nullptr, nullptr,
               &commButtonOffset, nullptr, &commButtonHalfExtents, 0, 0, 0, 0, 0, 0, 0);
    m_LowEndCommButton->HideAndDeactivate();
}

// Retail: 0x004ce8f0
CHUD_Receiver::~CHUD_Receiver()
{
    CWin3D::DeleteTree(m_LowEndCommButton);
    if (m_Backdrop.Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(m_Backdrop.Texture);
        m_Backdrop.Texture = nullptr;
    }
    if (m_Light != nullptr)
    {
        EngineLightDelete(m_Light);
    }
    m_Light = nullptr;
    g_EngineCharacterCache.DeleteAll();
    SetHUDCommInstance(nullptr);
    m_Camera.ClearWatched();
    // The members follow: m_Backdrop (nothing left to release), channel B (Reset, the window,
    // StopVoice, the vector, the watcher), channel A, then CHUDItem's watcher and CWin3D's
    // destructor.
}

// Retail: 0x004cdf30
bool CHUD_Receiver::Init()
{
    g_CommInboxPlayer.Count = 0;
    g_CommInboxOther.Count = 0;
    return true;
}

// Retail: 0x00406d10
void CHUD_Receiver::UpdateInactive()
{
    Update();
}

// Retail: 0x004cd9d0
void CHUD_Receiver::Update()
{
    // No null test on the button.
    if (m_PlayerChannel.m_Window.Open != 0 &&
        (!((double)GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0) || m_PlayerChannel.m_NoPortrait == 1))
    {
        m_LowEndCommButton->ShowAndActivate();
    }
    else
    {
        m_LowEndCommButton->HideAndDeactivate();
    }
    if (ShouldSkipLocalServerTick())
    {
        return;
    }
    // Win3D's child walk, the next sibling read first.
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
        {
            child->Update();
        }
        else
        {
            child->UpdateInactive();
        }
        child = next;
    }

    float const dt = (float)GetClientFrameTimeCapped();
    UpdateSlot(&m_PlayerSlot, dt);
    UpdateSlot(&m_OtherSlot, dt);
    ClientSoundFadeDB(g_CommDuck.CurrentDB, g_CommDuck.TargetDB, dt, &g_CommDuck.FadeRemaining,
                      &g_CommDuck.CurrentDB);
    if (m_OtherSlot.Channel != nullptr)
    {
        m_OtherSlot.Channel->m_DuckDB = g_CommDuck.CurrentDB;
    }
    m_PlayerChannel.WindowTick(dt, &m_Camera);
}

// Retail: 0x004cd8a0
void CHUD_Receiver::Draw()
{
    if (IsLetterboxVisible())
    {
        return;
    }
    if (IsNNNavMapOpen())
    {
        return;
    }
    if (Win3DFindByName("NN_Trade") != nullptr)
    {
        return;
    }
    void* const backdropTexture = m_Backdrop.GetGPUHandle(0);
    CEngineLight* const portraitLight = m_Light;
    if (m_PlayerChannel.m_Window.Open != 0)
    {
        m_PlayerChannel.DrawFrame();
        if ((double)GetPerfOptionSlot(PERF_SLOT_DYNAMIC_COMM_HEAD) > 0.0)
        {
            ICamera* const win3DCam = AsCamera(Win3DGetCamera());
            if (m_PlayerChannel.m_Body != nullptr && m_PlayerChannel.m_Body->GetDeformable() != nullptr)
            {
                m_PlayerChannel.DrawPortrait(&m_Camera, portraitLight, backdropTexture);
                Win3DSetViewport(win3DCam, g_HUDCommCpp, 0x6ee);
            }
            Win3DSetViewport(win3DCam, g_HUDCommCpp, 0xbd8);
            m_PlayerChannel.m_Window.DrawCorners();
            Win3DSetOrtho2D();
            Win3DDisable(WIN3D_CULL_FACE);
            if (m_PlayerChannel.m_Window.StaticFlag != 0)
            {
                CommDrawStatic(m_PlayerChannel.m_Window.Rect);
            }
        }
        ICamera* const win3DCam = AsCamera(Win3DGetCamera());
        Win3DSetViewport(win3DCam, g_HUDCommCpp, 0x6f5);
        Win3DApplyCamera(win3DCam);
    }
    DrawChildren();
}

// Retail: 0x004cdf40
int CHUD_Receiver::MaxVoicePriority(CommMessage const* msg)
{
    int best = -100;
    CVoiceProfile* const profile = LookupClientVoice(msg->VoiceID);
    if (profile == nullptr)
    {
        return -100;
    }
    for (int index = 0; index < msg->TextCount; ++index)
    {
        CVoiceMsg* const voiceMsg = profile->FindMessage(msg->TextIDs[index]);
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

// Retail: 0x004cdfc0
void CHUD_Receiver::CommCancelled(CommMessage const* msg)
{
    if (SinglePlayer())
    {
        g_Server->CommComplete(msg->Sender, msg->Receiver, LastTextID(msg), msg->Result);
    }
}

// Retail: 0x004ce4c0
void CHUD_Receiver::UpdateSlot(CommSlot* slot, float dt)
{
    bool const finished = slot->Channel->TickVoice(dt);
    if (finished)
    {
        slot->Priority = 0;
        slot->Active = 0;
    }
    CommMessage head;
    if (!slot->Inbox->Peek(&head))
    {
        return;
    }
    int const best = MaxVoicePriority(&head);

    // A negative-priority head drops itself when something higher is
    // playing.
    bool droppedFlag = false;
    if (best < 0 && slot->Active != 0 && best < slot->Priority)
    {
        CommMessage dropped;
        slot->Inbox->Pop(&dropped);
        droppedFlag = true;
        dropped.Result = CommResult::CANCELLED;
        CommCancelled(&dropped);
    }
    // A negative-priority message playing is cut by anything above it.
    if (slot->Active != 0 && slot->Priority < 0 && best > slot->Priority)
    {
        slot->Channel->Cancel();
    }
    if (droppedFlag)
    {
        return;
    }
    if (finished)
    {
        slot->Inbox->Pop(&head); // into the peek record
        Dispatch(slot, &head);
        slot->Deferred = 0;
    }
    else if (best > g_CommConflictPriorityCutoff)
    {
        if (slot->Deferred == 0)
        {
            slot->Deferred = 1;
        }
    }
    else
    {
        CommMessage dropped;
        slot->Inbox->Pop(&dropped);
        dropped.Result = CommResult::CANCELLED;
        CommCancelled(&dropped);
    }
}

// Retail: 0x004ce000
void CHUD_Receiver::Dispatch(CommSlot* slot, CommMessage* msg)
{
    CVoiceProfile* const profile = LookupClientVoice(msg->VoiceID);
    if (profile == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid VOICE id (%u) attempted to speak\n",
              g_HUDCommCpp, 0x934, msg->VoiceID);
        return;
    }
    msg->Attenuation = 0.0f;

    // The distance attenuation against the HUD's target (the player).
    CWatchable const* const targetWatch = CHUDItem::m_Target.Target();
    IObjRW* const targetRw = ObjRwFromWatchable(targetWatch);
    if (targetWatch != nullptr && targetRw != nullptr && msg->Sender != 0)
    {
        CObject* const senderObject = CommObjectOf(msg->Sender);
        if (senderObject == nullptr)
        {
            CommCancelled(msg);
            return;
        }
        if (!IsPlayerObjRwID(msg->Sender))
        {
            Vector const objectPos = senderObject->GetPosition();
            Vector const targetPos = targetRw->GetPosition();
            float const deltaX = objectPos.x - targetPos.x;
            float const deltaY = objectPos.y - targetPos.y;
            float const deltaZ = objectPos.z - targetPos.z;
            double const length = sqrt((double)deltaX * deltaX +
                                       (double)deltaY * deltaY +
                                       (double)deltaZ * deltaZ);
            float const distance = (float)(length - senderObject->GetRadius());
            if (IsPlayerObjRwID(msg->Receiver))
            {
                // At or beyond FAR_DIST (NaN included).
                if (!(g_CommPlayerFarDist > distance))
                {
                    msg->Attenuation = g_CommPlayerFarDistAtten;
                }
                else
                {
                    msg->Attenuation = 0.0f;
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
                    msg->Attenuation = startAtten;
                }
                else if (distance > maxDist)
                {
                    CommCancelled(msg);
                    return;
                }
                else
                {
                    msg->Attenuation = (float)(
                        ((double)maxAtten - startAtten) *
                            ((double)distance / maxDist) +
                        startAtten);
                }
            }
        }
    }

    // The priority of what is about to play.
    slot->Priority = MaxVoicePriority(msg);
    slot->Active = 1;

    if (!IsPlayerObjRwID(msg->Receiver) && !IsPlayerObjRwID(msg->Sender))
    {
        // Someone else's chatter, positional, no window.
        CommChannel* const channel = slot->Channel;
        channel->Reset();
        channel->Play(msg, false, false, true, &channel->m_CompleteSender, &channel->m_CompleteReceiver,
                      &channel->m_CompleteMsgID);
        channel->m_Linger = msg->Linger;
        return;
    }

    bool const toPlayer = IsPlayerObjRwID(msg->Receiver);
    bool const fromPlayer = IsPlayerObjRwID(msg->Sender);
    bool const noCostume = msg->SenderCostume.PartIDs[0] == 0 &&
                            msg->SenderCostume.PartIDs[1] == 0 &&
                            msg->SenderCostume.PartIDs[2] == 0 &&
                            msg->SenderCostume.PartIDs[3] == 0 &&
                            msg->SenderCostume.AccessoryCount == 0;
    bool const letterbox = IsLetterboxVisible();
    if (toPlayer && !fromPlayer && !noCostume && !letterbox)
    {
        // The talking head.
        CommChannel* const channel = slot->Channel;
        channel->Reset();
        PlayOrRewindUISoundSlot(UI_SOUND_HUD_COMM_WINDOW);
        CObject* const senderObject = CommObjectOf(msg->Sender);
        CObject* const receiverObject = CommObjectOf(msg->Receiver);
        channel->Appearance(senderObject, receiverObject, msg->SenderCostume, msg->CaptionIDs,
                            profile, this);
        channel->Play(msg, false, true, false, &channel->m_CompleteSender, &channel->m_CompleteReceiver,
                      &channel->m_CompleteMsgID);
        channel->m_Linger = msg->Linger;
        return;
    }
    slot->Channel->PlayNoPortrait(msg, !letterbox);
}

// ============================================================================================
// Free functions
// ============================================================================================

void SetHUDCommInstance(CHUD_Receiver* instance)
{
    g_HUDCommInstance = instance;
}

// Retail: 0x004cc880
bool HUDCommIsWatchedObjectID(unsigned objectID)
{
    CHUD_Receiver const* const instance = g_HUDCommInstance;
    if (instance == nullptr)
    {
        return false;
    }

    // Channel B's watcher first.
    CSimple const* const first = SimpleOfWatchable(instance->GetOtherChannel().GetSpeaker().Target());
    if (first != nullptr && first->GetID() == objectID)
    {
        return true;
    }

    // Then channel A's.
    CSimple const* const second = SimpleOfWatchable(instance->GetPlayerChannel().GetSpeaker().Target());
    if (second != nullptr && second->GetID() == objectID)
    {
        return true;
    }
    return false;
}

// Retail: 0x004cc8d0
bool HUDCommIsWindowOpen()
{
    // The window byte, masked while the letterbox is up.
    CHUD_Receiver const* const instance = g_HUDCommInstance;
    if (instance == nullptr)
    {
        return false;
    }
    unsigned char const open = instance->GetPlayerChannel().GetWindow().Open;
    return !IsLetterboxVisible() && open != 0;
}

// Retail: 0x004cc900
void HUDCommPreloadCostume(Costume const* speakerCostume)
{
    if (g_HUDCommInstance == nullptr)
    {
        return;
    }
    if (g_EngineCharacterCache.FindOrCreate(*speakerCostume) == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to load costume %d/%d\n", g_HUDCommCpp, 0x119,
              speakerCostume->PartIDs[1], speakerCostume->PartIDs[0]);
    }
}

// Retail: 0x004a2c50
bool IsNNNavMapOpen()
{
    return Win3DFindByName("NeuroNetNavMap") != nullptr;
}
