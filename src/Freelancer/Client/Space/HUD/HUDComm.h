// The HUD comm window (CHUD_Receiver): the talking head, caption and voice lines of incoming
// messages, and the comm inbox that IClient::SendComm fills.
//
// Retail: freelancer.exe, Client\Space\HUD_Comm.cpp and Client\space\radio.h (the comm inbox).

#pragma once

// The one element is CHUD_Receiver ([Receiver] section). It owns two comm channels. Channel A
// (m_PlayerChannel) is the one with a window: the talking head (EngineCharacter body, a
// HUD_genericcomm.3db corner frame, the static noise) and the caption text control. Channel B
// (m_OtherChannel) only speaks. Slot A (m_PlayerSlot) feeds channel A from the player's inbox
// g_CommInboxPlayer (messages the player's ship sends or receives), slot B (m_OtherSlot) feeds
// channel B from g_CommInboxOther (everything else).
//
// Voice lines: CVoiceMsg is an Archetype::ISound (ISound.h); PlayLine hands it to
// PlayClientSoundArch. The talking head: Appearance resolves each voice script through the
// character info script database (CharacterInfoDB.h) and plays it with IDeformable::Play.

#include "Common/Graphics/MeshHolder.h"
#include "Common/Costume.h"
#include "Common/Reputation.h"
#include "Server/IServerTypes.h"
#include "HUD.h"
#include "Space/Cameras/GameCam.h"
#include "Common/Graphics/ShapeDB.h"
#include "Interface/Win3D.h"
#include "X86Math/X86Math.h"

#include <stddef.h>
#include <vector>

class INIReader;
class CNNTextControl;
struct CObject;
struct EngineCharacterBody;
struct CEngineLight;
struct CVoiceMsg;
struct CVoiceProfile;
struct ICamera;
struct ISoundSource;

// ============================================================================================
// Radio inbox (radio.h)
// ============================================================================================

// One comm message. Field names follow what reads them.
struct CommMessage
{
    // The four costume parts and the accessory count 0, TextCount 1, PermutationIDs and Linger
    // zero. The original leaves the rest unset; here it is zeroed too.
    CommMessage();

    unsigned Sender;          // object id
    unsigned Receiver;        // object id
    Costume SenderCostume;
    unsigned VoiceID;
    unsigned CaptionIDs;      // the name line of the caption (Appearance's inNameIDs)
    unsigned TextIDs[16];     // voice message ids, played in permutation order
    int TextCount;
    unsigned PermutationIDs;  // ids of a "2, 0, 1" order string; 0 = in order
    float Attenuation;        // dB, set by Dispatch from the distance
    float Linger;             // seconds the channel stays busy after the last line
    CommResult Result;        // what CommComplete reports

    // The record copy every queue move uses: the costume's accessory ids only up to its count
    // (Costume::CopyFrom), every other field whole.
    void CopyFrom(CommMessage const* from);
};

// A fixed 16-record queue.
struct CommInbox
{
    // Every record default-constructed, Count = 0.
    CommInbox();

    // False when empty, else out = the head (CommMessage::CopyFrom).
    bool Peek(CommMessage* out) const;
    // False when empty, else Out = the head, every other
    // record moved down one and Count - 1.
    bool Pop(CommMessage* out);

    unsigned Count;
    CommMessage Records[16];
};

// The player's inbox; everyone else's.
extern CommInbox g_CommInboxPlayer;
extern CommInbox g_CommInboxOther;

// IClient::SendServerSendComm: the server's SendComm. playerID (the client id) and unused (the
// trailing byte argument) are not read. senderCostume is the costume IClient passes by value.
// textIDs / textCount are copied, the rest go straight into the record. The record is queued
// in the player's inbox when the player's ship is the sender or the receiver, else in the
// other inbox; a full inbox logs an FDUMP warning.
void ClientSendComm(unsigned playerID, unsigned sender, unsigned receiver, unsigned voiceID,
                    Costume const& senderCostume, unsigned captionIDs, unsigned const* textIDs,
                    int textCount, unsigned permutationIDs, float linger, bool unused);

// ============================================================================================
// Spaceflight ducking shared by both channels.
// ============================================================================================
struct CommDuck
{
    float TargetDB;
    float CurrentDB;      // channel B's m_DuckDB follows it every frame
    float FadeRemaining;  // -1 = no fade (ClientSoundFadeDB)
    int RefCount;

    // --RefCount; at zero the fade back to 0 dB over SoundCFG.ini's ducking_comm_up_time
    // (0.25 s) starts. Every caller runs PopClientSoundDucking first.
    void Release();
};

extern CommDuck g_CommDuck;

// ============================================================================================
// The channel: a voice part (CommVoice), a window (CommWindow), the talking head and caption.
// ============================================================================================

// One queued voice line.
struct CommLine
{
    unsigned MsgID;
    CVoiceMsg* Msg;
    unsigned char Acquired; // Msg->Release() is owed; Play never sets it
    ISoundSource* Source;
};

class CommVoice
{
public:
    // The watcher built and cleared, the line vector, then ResetState.
    CommVoice();
    // The static stopped and released, every line's source stopped and released, the ducking
    // dropped, ResetState, the vector freed, the watcher cleared.
    ~CommVoice();

    // The watcher cleared (when set), m_Static through m_DuckDB zero, m_WatchSpeaker = 1,
    // m_Positional = 1.
    void ResetState();
    // Per line: Msg->Release() when Acquired == 1, the source stopped and
    // released; then the vector emptied.
    void StopLines();
    // The static stopped and released, StopLines, the ducking dropped, then ResetState.
    void StopVoice();
    // The static-source release every stop path runs: Stop, Release, null.
    void StopStatic();
    // The ducking drop every stop path runs.
    void DropDucking();

    // Queue msg's lines (in the permutation order read from PermutationIDs' resource string)
    // and start the first. staticSound adds "comm_static_1", duck ducks the mix, positionalArg
    // pans by the speaker's position. The out parameters get the sender, the receiver and the
    // last queued message id when anything was queued.
    void Play(CommMessage const* msg, bool staticSound, bool duck, bool positionalArg,
              unsigned* outSender, unsigned* outReceiver, unsigned* outLastMsgID);
    // Start line (PlayClientSoundArch with the channel's play key); on failure the 3 s timer
    // runs instead. Returns true.
    bool PlayLine(CommLine* line);
    // The pan of a listener-space
    // offset: 0 when the speaker is more than ~10 degrees above/below or within 0.1 of the
    // listener, else F * 100 * -sin(a) / max(cos(a), F * 0.01) with a = atan2(-x, |y|) * R / 180,
    // F / R being SoundCFG.ini's spaceflight_dialogue_pan_factor / _range (20 / 90).
    static float Pan(float x, float y, float z);

    BaseWatcher const& GetSpeaker() const { return m_Speaker; }
    BaseWatcher& GetSpeaker() { return m_Speaker; }
    unsigned char IsSpeakerWatched() const { return m_WatchSpeaker; }
    float GetAttenuation() const { return m_Attenuation; }
    float GetDuckDB() const { return m_DuckDB; }
    unsigned char IsPositional() const { return m_Positional; }

private:
    // The receiver drives its two channels.
    friend class CHUD_Receiver;

    BaseWatcher m_Speaker;          // the sender's CSimple self-watchable
    unsigned char m_WatchSpeaker;  // 1: busy only while m_Speaker lives
    ISoundSource* m_Static;         // "comm_static_1"

protected:
    float m_Timer;                  // 3 s stand-in when a line fails to start

private:
    unsigned char m_Ducking;
    unsigned char m_KeyBit2;       // bit 2 of the play key's flags; only Play writes it (0)
    float m_Attenuation;            // the message's Attenuation
    float m_DuckDB;                 // channel B: g_CommDuck.CurrentDB every frame
    unsigned char m_Positional;

protected:
    // The queued lines and the index of the line playing.
    std::vector<CommLine> m_Lines;
    size_t m_Cursor;

private:
    CommVoice(CommVoice const&) = delete;
    CommVoice& operator=(CommVoice const&) = delete;
};

class CommWindow
{
public:
    CommWindow();
    // The corner holder released when it has an instance, then its destructor (the same
    // release again).
    ~CommWindow();

    // Corner / btn_pos / win_pos / win_size / fly_time / static; false for any
    // other key.
    bool ReadINI(INIReader& reader);
    // The four corner transforms from the open fraction and
    // Rect from Cam's projection of corners 0 and 3.
    void Layout(ICamera* cam);
    // Ambient white, then the corner mesh drawn at each of the four transforms.
    void DrawCorners();

    unsigned char Open;
    int Rect[4];                  // screen rect of corners 0 and 3 (ctor 0, 0, 1, 1)
    // The original has 0x10 bytes here that nothing writes or reads.
    Vector WinPos;               // "win_pos" (ctor 0.3, 0.3, -1)
    Vector BtnPos;               // "btn_pos" (ctor 0, 0, -2)
    float WinSizeX;               // "win_size" (ctor 0.2)
    float WinSizeY;               // (ctor 0.2)
    float OpenFraction;           // 1 open, 0 closed; nothing animates it
    float FlyTime;                // "fly_time" (ctor 0.5); read by nothing
    unsigned char OpenRequest;
    unsigned char CloseRequest;
    unsigned char StaticFlag;        // "static" (ctor 1)
    CClientMeshHolder Corner;     // "corner" mesh
    Transform CornerXform[4];

private:
    CommWindow(CommWindow const&) = delete;
    CommWindow& operator=(CommWindow const&) = delete;
};

class CommChannel : public CommVoice
{
public:
    CommChannel();
    // Reset's body, then the window's and the voice's destructors.
    ~CommChannel();

    // m_CommText's tree deleted, StopVoice's body, m_Body = null and m_NoPortrait, m_WasBusy
    // and the CommComplete ids zeroed. The window stays as it is.
    void Reset();
    // Reset without deleting the window state, then
    // Play(msg, false, false, positionalArg) and the message's linger.
    void PlayNoPortrait(CommMessage const* msg, bool positionalArg);
    // Open the window on the speaker: the talking head from speakerCostume
    // (PERF_SLOT_DYNAMIC_COMM_HEAD above 0), the caption text control under parent with the
    // pilot name / group name / object name and inNameIDs.
    void Appearance(CObject* speakerObject, CObject* receiverUnused, Costume speakerCostume,
                    unsigned inNameIDs, CVoiceProfile* profile, CWin3D* parent);
    // Advance the lines; true while the channel is idle (the
    // window closed or closing, the speaker gone, the linger run out). On the busy-to-idle edge
    // single player gets CommComplete SUCCESS.
    bool TickVoice(float dt);
    // Open/close requests, Layout on the Win3D camera, Cam's
    // viewport from corners 0 and 3, the head advanced by Dt in 0.2 s steps, and the window
    // closed once the speaker is gone.
    void WindowTick(float dt, CGameCamera* cam);
    // Close the window, CommComplete CANCELLED in single player, StopVoice.
    void Cancel();
    // The window close every path runs: requests, m_Body = null and the caption hidden.
    void CloseWindow();
    // The chrome rectangle around winPos (line list, additive).
    void DrawFrame();
    // The backdrop quad and the head through Cam with Light.
    void DrawPortrait(CGameCamera* cam, CEngineLight* light, void* backdropTexture);

    CommWindow const& GetWindow() const { return m_Window; }

private:
    // The receiver drives its two channels.
    friend class CHUD_Receiver;

    CommWindow m_Window;
    EngineCharacterBody* m_Body;
    unsigned char m_NoPortrait;
    Matrix m_SpeakerRotate;            // "speaker_rotate"
    Vector m_MaleOffset;               // "male_speaker_offset"
    Vector m_FemaleOffset;             // "female_speaker_offset"
    unsigned m_NameIDs;
    float m_Linger;
    CNNTextControl* m_CommText;          // "CommText"
    int m_WasBusy;
    unsigned m_CompleteSender;          // CommComplete's three ids
    unsigned m_CompleteReceiver;
    unsigned m_CompleteMsgID;

    CommChannel(CommChannel const&) = delete;
    CommChannel& operator=(CommChannel const&) = delete;
};

// One inbox feeding one channel.
struct CommSlot
{
    CommInbox* Inbox;
    CommChannel* Channel;
    int Priority;                 // of the message playing
    unsigned char Active;
    unsigned char Deferred;      // a conflicting message is waiting
};

// The [HUD] static_txm noise over Rect, blended by static_blend.
void CommDrawStatic(int const* rect);

// ============================================================================================
// CHUD_Receiver
// ============================================================================================
class CHUD_Receiver : public CWin3D, public CHUDItem  // retail: HUD_Receiver
{
public:
    explicit CHUD_Receiver(INIReader& reader);
    ~CHUD_Receiver() override;

    void Update() override;
    // Calls Update.
    void UpdateInactive() override;
    void Draw() override;
    // Both inbox counts zeroed; true.
    bool Init() override;

    // Start msg on slot's channel.
    void Dispatch(CommSlot* slot, CommMessage* msg);
    // The per-frame slot logic.
    void UpdateSlot(CommSlot* slot, float dt);
    // The highest voice-message priority of msg's lines, -100 without one (or without the
    // voice).
    static int MaxVoicePriority(CommMessage const* msg);
    // In single player,
    // CommComplete(sender, receiver, last text id, msg->Result).
    static void CommCancelled(CommMessage const* msg);

    CommChannel const& GetPlayerChannel() const { return m_PlayerChannel; }
    CommChannel& GetPlayerChannel() { return m_PlayerChannel; }
    CommChannel const& GetOtherChannel() const { return m_OtherChannel; }
    CommChannel& GetOtherChannel() { return m_OtherChannel; }

private:
    CommChannel m_PlayerChannel;
    CommChannel m_OtherChannel;
    CommSlot m_PlayerSlot;
    CommSlot m_OtherSlot;
    TextureRef m_Backdrop;             // "backdrop"
    Matrix m_SpeakerRotate;            // "speaker_rotate"
    Vector m_MaleOffset;
    Vector m_FemaleOffset;
    CGameCamera m_Camera;               // "video_fovx", near 1.4 / far 50
    CEngineLight* m_Light;
    CWin3D* m_LowEndCommButton;

private:
    CHUD_Receiver(CHUD_Receiver const&) = delete;
    CHUD_Receiver& operator=(CHUD_Receiver const&) = delete;
};

// The live CHUD_Receiver, or null (set by its constructor, cleared by its destructor).
void SetHUDCommInstance(CHUD_Receiver* instance);

// With a live CHUD_Receiver: true when the CSimple channel B watches, else the one channel A
// watches, has id objectID. Callers include CHUD_ContactList and CHUDTargetableObjects.
bool HUDCommIsWatchedObjectID(unsigned objectID);
// Channel A's window is open and the letterbox is down.
bool HUDCommIsWindowOpen();
// With a live CHUD_Receiver, build (or find) the body of the costume in the
// EngineCharacter cache; an FDUMP warning when it cannot be built.
void HUDCommPreloadCostume(Costume const* speakerCostume);

// A registered CWin3D named "NeuroNetNavMap" exists. Its one caller is CHUD_Receiver::Draw.
bool IsNNNavMapOpen();
