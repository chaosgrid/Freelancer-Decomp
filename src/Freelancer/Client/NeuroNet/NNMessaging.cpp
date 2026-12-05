// The voice queue: enqueueing voice lines and the per-frame tick that starts and drops the head
// entry. See NNMessaging.h.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp.

#include "NNMessaging.h"

#include "Common/Audio/ClientSoundArch.h"  // PlayClientSoundArchIfIdle (FUN_004285f0), SetClientSoundSourceType
#include "Space/PlayerBehavior.h"  // GetPlayerObjRW (FUN_0054baf0)
#include "Space/Letterbox.h"  // IsLetterboxVisible (FUN_0041a3e0)
#include "Space/Environment/StarSys.h"         // StarSysHasVoiceMessage (FUN_00553660), StarSysPreloadVoiceMessage
#include "Common/Audio/Voice.h"   // LookupClientVoice (FUN_00430ab0), CVoiceProfile, CVoiceMsg

#include "Common/FLIDMaker.h"        // CreateID
#include "DACOM/DACOM.h"            // FDUMP
#include "SoundManager/SoundManager.h"     // ISoundSource

#include <list>

// Types and helpers local to this file.
namespace
{
    // One queue entry: the 12-byte payload of a list node (node +0x08..+0x13).
    struct NNVoiceMessage
    {
        unsigned m_MsgID;         // +0x00
        unsigned char m_KeyBit2; // +0x04
        ISoundSource* m_Source;   // +0x08

        NNVoiceMessage(unsigned inMsgID, unsigned char inKeyBit2)
            : m_MsgID(inMsgID), m_KeyBit2(inKeyBit2), m_Source(nullptr)
        {
        }

        // FUN_00489a50 / FUN_00489f70 (flag 0) / FUN_00489dc0: stop (vt+0x60) and release
        // (vt+8) the playing source.
        ~NNVoiceMessage()
        {
            if (m_Source != nullptr)
            {
                m_Source->Stop();
                m_Source->Release();
                m_Source = nullptr;
            }
        }

        NNVoiceMessage(NNVoiceMessage const&) = delete;
        NNVoiceMessage& operator=(NNVoiceMessage const&) = delete;

        // FUN_00489a80
        void Play();
    };

    // DAT_00671f50: constructed by the XC entry LAB_00489c70 (FUN_00489c90), destroyed at exit
    // through LAB_00489cc0 -> FUN_00489cd0. std::list keeps the same FIFO order and size count.
    std::list<NNVoiceMessage> g_NNVoiceQueue;

    unsigned g_NNVoiceID = 0;                  // DAT_00671f5c
    CVoiceProfile* g_NNVoiceProfile = nullptr; // DAT_00671f70

    // NN_Messaging.cpp's overflow limit (0x00489b70).
    int const NN_VOICE_QUEUE_CAPACITY = 4;

    // FUN_00489a80: start the entry's line through the NNVoice profile.
    void NNVoiceMessage::Play()
    {
        if (IsLetterboxVisible()) // FUN_0041a3e0
        {
            return;
        }
        if (g_NNVoiceProfile == nullptr)
        {
            return;
        }
        // With a player ship, make sure the line is on the system's preload list.
        if (GetPlayerObjRW() != nullptr)
        {
            if (!StarSysHasVoiceMessage(g_NNVoiceID, m_MsgID)) // FUN_00553660
            {
                StarSysPreloadVoiceMessage(g_NNVoiceID, m_MsgID); // FUN_00553590
            }
        }
        CVoiceMsg* const msg = g_NNVoiceProfile->FindMessage(m_MsgID); // profile vt+0x14
        if (msg == nullptr)
        {
            return;
        }
        // The play key: the flags take the entry's flag in bit 2. Deviation: retail leaves bits
        // 3..31 of the flags as stack garbage; the port has 0. The other fields are 0.
        SoundPlayKey playKey = {};
        playKey.flags = (unsigned)((m_KeyBit2 << 2) & 4);
        ISoundSource* handle = nullptr;
        PlayClientSoundArchIfIdle(msg, &playKey, &handle);
        // FUN_004285f0 writes the out pointer only when it starts a source.
        if (handle != nullptr)
        {
            m_Source = handle;
        }
        // Category 5: voice.
        if (m_Source != nullptr)
        {
            SetClientSoundSourceType(m_Source, 5);
        }
    }

    // FUN_00489b50 (thiscall on DAT_00671f50, RET 8).
    void NNVoiceQueuePush(unsigned msgID, unsigned char keyBit2)
    {
        int const countBefore = (int)g_NNVoiceQueue.size();
        if (countBefore >= NN_VOICE_QUEUE_CAPACITY)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                  "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_Messaging.cpp", 0xa2,
                  "NN Message inbox overflow!");
            return;
        }
        for (std::list<NNVoiceMessage>::iterator it = g_NNVoiceQueue.begin();
             it != g_NNVoiceQueue.end(); ++it)
        {
            if (it->m_MsgID == msgID)
            {
                return;
            }
        }
        g_NNVoiceQueue.emplace_back(msgID, keyBit2);
        // The queue was empty: start the new head now.
        if (countBefore == 0)
        {
            g_NNVoiceQueue.front().Play();
        }
    }
} // namespace

void NNVoiceInit()
{
    // FUN_00489de0.
    g_NNVoiceID = CreateID("NNVoice");
    g_NNVoiceProfile = LookupClientVoice(g_NNVoiceID);
}

void NNVoiceTick(float unused)
{
    // FUN_00489e00.
    (void)unused;
    if (g_NNVoiceQueue.empty())
    {
        return;
    }
    // IsFinished is vt+0x74.
    ISoundSource* const headSource = g_NNVoiceQueue.front().m_Source;
    if (headSource != nullptr && headSource->IsFinished() == 0)
    {
        return;
    }
    g_NNVoiceQueue.pop_front();
    if (!g_NNVoiceQueue.empty())
    {
        g_NNVoiceQueue.front().Play();
    }
}

void NNVoiceEnqueue(unsigned msgID, unsigned char keyBit2)
{
    // FUN_00489e80.
    NNVoiceQueuePush(msgID, keyBit2);
}

void NNVoiceEnqueueByName(char const* name)
{
    // FUN_00489ea0.
    NNVoiceQueuePush(CreateID(name), 0);
}
