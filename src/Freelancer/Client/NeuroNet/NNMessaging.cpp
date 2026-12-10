// The voice queue: enqueueing voice lines and the per-frame tick that starts and drops the head
// entry. See NNMessaging.h.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp.

#include "NNMessaging.h"

#include "Common/Audio/ClientSoundArch.h"
#include "Space/PlayerBehavior.h"
#include "Space/Letterbox.h"
#include "Space/Environment/StarSys.h"
#include "Common/Audio/Voice.h"

#include "Common/FLIDMaker.h"
#include "DACOM/DACOM.h"
#include "SoundManager/SoundManager.h"

#include <list>

// Types and helpers local to this file.
namespace
{
    // One queue entry: the voice line, its play-key flag and the playing source.
    struct NNVoiceMessage
    {
        unsigned MsgID;
        unsigned char KeyBit2;
        ISoundSource* Source;

        NNVoiceMessage(unsigned inMsgID, unsigned char inKeyBit2)
            : MsgID(inMsgID), KeyBit2(inKeyBit2), Source(nullptr)
        {
        }

        // Stop and release the playing source.
        ~NNVoiceMessage()
        {
            if (Source != nullptr)
            {
                Source->Stop();
                Source->Release();
                Source = nullptr;
            }
        }

        NNVoiceMessage(NNVoiceMessage const&) = delete;
        NNVoiceMessage& operator=(NNVoiceMessage const&) = delete;

        void Play();
    };

    // The voice queue, in FIFO order.
    std::list<NNVoiceMessage> g_NNVoiceQueue;

    unsigned g_NNVoiceID = 0;
    CVoiceProfile* g_NNVoiceProfile = nullptr;

    // Queue length at which further lines are dropped with a warning.
    int const NN_VOICE_QUEUE_CAPACITY = 4;

    // Start the entry's line through the NNVoice profile.
    // Retail: 0x00489a80
    void NNVoiceMessage::Play()
    {
        if (IsLetterboxVisible())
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
            if (!StarSysHasVoiceMessage(g_NNVoiceID, MsgID))
            {
                StarSysPreloadVoiceMessage(g_NNVoiceID, MsgID);
            }
        }
        CVoiceMsg* const msg = g_NNVoiceProfile->FindMessage(MsgID);
        if (msg == nullptr)
        {
            return;
        }
        // The play key: the flags take the entry's flag in bit 2. The original leaves bits 3..31
        // of the flags uninitialized; here they are 0. The other fields are 0.
        SoundPlayKey playKey = {};
        playKey.Flags = (unsigned)((KeyBit2 << 2) & 4);
        ISoundSource* handle = nullptr;
        PlayClientSoundArchIfIdle(msg, &playKey, &handle);
        // PlayClientSoundArchIfIdle writes the out pointer only when it starts a source.
        if (handle != nullptr)
        {
            Source = handle;
        }
        // Category 5: voice.
        if (Source != nullptr)
        {
            SetClientSoundSourceType(Source, 5);
        }
    }

    // Append a line unless the queue is full or already holds it; into an empty queue it starts
    // at once.
    // Retail: 0x00489b50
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
            if (it->MsgID == msgID)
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

// Retail: 0x00489de0
void NNVoiceInit()
{
    g_NNVoiceID = CreateID("NNVoice");
    g_NNVoiceProfile = LookupClientVoice(g_NNVoiceID);
}

// Retail: 0x00489e00
void NNVoiceTick(float unused)
{
    (void)unused;
    if (g_NNVoiceQueue.empty())
    {
        return;
    }
    ISoundSource* const headSource = g_NNVoiceQueue.front().Source;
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

// Retail: 0x00489e80
void NNVoiceEnqueue(unsigned msgID, unsigned char keyBit2)
{
    NNVoiceQueuePush(msgID, keyBit2);
}

// Retail: 0x00489ea0
void NNVoiceEnqueueByName(char const* name)
{
    NNVoiceQueuePush(CreateID(name), 0);
}
