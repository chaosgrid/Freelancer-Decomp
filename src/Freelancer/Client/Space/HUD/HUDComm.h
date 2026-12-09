// The HUD comm window (HUD_Receiver): the talking head, caption and voice lines of incoming
// messages, and the comm inbox that IClient::SendComm fills.
//
// Retail: freelancer.exe, Client\Space\HUD_Comm.cpp (FDUMP path .rdata 0x005d7220; its
// EngineCharacter half is EngineCharacter.cpp) and Client\space\radio.h (the comm inbox, FDUMP
// path .rdata 0x005decec).

#pragma once

// The one element is HUD_Receiver (RTTI .?AUHUD_Receiver@@ : Win3D @0, HUDItem @0x7c; retail
// 0x5b8 bytes, the port's 0x594). Its factory is the static HUDFACTORY<HUD_Receiver>
// DAT_00673578 ("Receiver"; XC entry LAB_004cc850, ctor FUN_004cd270, atexit LAB_004cc870 ->
// FUN_004cf010), vftable 0x005d74d0 whose Create FUN_004cd2e0 is operator new(0x5b8) +
// FUN_004cd350 and the HUDItem face.
//
// vftables:
//   Win3D face 0x005d764c (28 slots) -- overrides 0 FUN_004ce8d0 (scalar deleting dtor around
//     FUN_004ce8f0), 11 FUN_004cd9d0 Update, 12 FUN_00406d10 (UpdateInactive is Update), 13
//     FUN_004cd8a0 Draw; every other slot is Win3D's 0x005d5544 entry.
//   HUDItem face 0x005d761c (11 slots) -- overrides 0 LAB_004cee70 (the this-adjusting thunk
//     to FUN_004ce8d0) and 3 FUN_004cdf30 Init (both inbox counts zeroed, true).
//
// It owns two comm channels. Channel A (+0xb4) is the one with a window: the talking head
// (EngineCharacter body, a HUD_genericcomm.3db corner frame, the static noise) and the caption
// TextControl. Channel B (+0x284) only speaks. Slot A (+0x454) feeds channel A from the player's
// inbox DAT_00673f48 (messages the player's ship sends or receives), slot B (+0x464) feeds
// channel B from DAT_006735c0 (everything else).
//
// Voice lines: CVoiceMsg is an Archetype::ISound (ISound.h); PlayLine hands it to
// FUN_00428680 (PlayClientSoundArch). The talking head: Appearance (FUN_004cb250) resolves each
// voice script through gf\CharacterInfo.cpp's script database (CharacterInfoDB.h, FUN_004356c0 /
// FUN_00434e90, filled by FUN_004354e0 / FUN_004355e0) and plays it with IDeformable slot 7.

#include "Common/Graphics/MeshHolder.h"   // CClientMeshHolder
#include "Common/Costume.h"     // Costume
#include "Common/Reputation.h"
#include "Server/IServerTypes.h" // CommResult
#include "HUD.h"   // HUDItem
#include "Space/Cameras/GameCam.h"  // CGameCamera
#include "Common/Graphics/ShapeDB.h"     // TextureRef
#include "Interface/Win3D.h"
#include "X86Math/X86Math.h"            // Matrix, Vector, Transform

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

// One comm message (0x98 bytes). Field names follow what reads them (pub::SpaceObj::SendComm's
// caption_ids / permutation_ids are +0x40 / +0x88).
struct CommMessage
{
    // FUN_004cdc30 -- the four costume parts and the accessory count 0, TextCount 1, +0x88 and
    // +0x90 zero; nothing else is written (FUN_004cdc10 is the costume-only half). The port
    // zeroes the rest too: retail leaves it as whatever the stack or .bss held.
    CommMessage();

    unsigned Sender;          // +0x00 object id
    unsigned Receiver;        // +0x04 object id
    Costume SenderCostume;    // +0x08 (0x34 bytes)
    unsigned VoiceID;         // +0x3c
    unsigned CaptionIDs;      // +0x40 -- the name line of the caption (Appearance's NameIds)
    unsigned TextIDs[16];     // +0x44 -- voice message ids, played in permutation order
    int TextCount;            // +0x84
    unsigned PermutationIDs;  // +0x88 -- ids of a "2, 0, 1" order string; 0 = in order
    float Attenuation;        // +0x8c dB, set by Dispatch from the distance
    float Linger;             // +0x90 seconds the channel stays busy after the last line
    CommResult Result;        // +0x94 -- what CommComplete reports

    // FUN_004ce810 (on To) -- the record copy every queue move uses: the costume's accessory ids only
    // up to its count (FUN_0053c250's rule), every other field whole.
    void CopyFrom(CommMessage const* from);
};

// A fixed 16-record queue (0x984 bytes).
struct CommInbox
{
    // LAB_004c9820 / LAB_004c9860 -- FUN_004cdc30 on every record, Count = 0.
    CommInbox();

    // FUN_004cde50 -- false when empty, else Out = the head (FUN_004ce810's copy, inlined).
    bool Peek(CommMessage* out) const;
    // FUN_004cdc60 -- false when empty, else Out = the head, every other
    // record moved down one and Count - 1.
    bool Pop(CommMessage* out);

    unsigned Count;               // +0x00
    CommMessage Records[16];     // +0x04
};

// DAT_00673f48 -- the player's inbox; DAT_006735c0 -- everyone else's.
extern CommInbox g_CommInboxPlayer;
extern CommInbox g_CommInboxOther;

// LAB_0053bfb0 -- IClient::SendServerSendComm (slot 68): the server's SendComm. PlayerId (the client id) and bUnused (the trailing byte argument) are not
// read. SenderCostume is the costume IClient passes by value (13 of the 23 dwords). TextIds /
// TextCount are copied, the rest go straight into the record. The record is queued in the
// player's inbox when the player's ship (FUN_0054baf0, slot 8) is the sender or the receiver,
// else in the other inbox; a full inbox FDUMPs radio.h line 0x7c.
void ClientSendComm(unsigned playerID, unsigned sender, unsigned receiver, unsigned voiceID,
                    Costume const& senderCostume, unsigned captionIDs, unsigned const* textIDs,
                    int textCount, unsigned permutationIDs, float linger, bool unused);

// ============================================================================================
// Spaceflight ducking shared by both channels (DAT_006735a4..DAT_006735b0).
// ============================================================================================
struct CommDuck
{
    float TargetDB;       // +0x00 DAT_006735a4
    float CurrentDB;      // +0x04 DAT_006735a8 -- channel B's +0x1c follows it every frame
    float FadeRemaining;  // +0x08 DAT_006735ac, -1 = no fade (ClientSoundFadeDB)
    int RefCount;         // +0x0c DAT_006735b0

    // FUN_004ca670 -- --RefCount; at zero the fade back to 0 dB over
    // DAT_006108f8 (SoundCFG.ini ducking_comm_up_time, 0.25 s) starts. Every caller runs
    // PopClientSoundDucking first.
    void Release();
};

extern CommDuck g_CommDuck;

// ============================================================================================
// The channel (0x1d0 bytes): a voice part (+0x00..+0x37), a window (+0x38..+0x16f), the rest.
// ============================================================================================

// One queued voice line (0x10 bytes).
struct CommLine
{
    unsigned MsgID;         // +0x00
    CVoiceMsg* Msg;         // +0x04
    unsigned char Acquired; // +0x08 -- Msg slot 4 (Release) is owed; Play never sets it
    ISoundSource* Source;   // +0x0c
};

class CommVoice
{
public:
    // The first half of FUN_004ca690: the watcher built and set(0), the line vector, then
    // FUN_004ca910.
    CommVoice();
    // FUN_004ca800 (the unwind form; HUD_Receiver's dtor inlines the same steps): the static
    // stopped and released, every line's source stopped and released (FUN_00489dc0), the
    // ducking dropped, FUN_004ca910, the vector freed, the watcher cleared.
    ~CommVoice();

    // FUN_004ca910 -- the watcher cleared (set_pointer(0) when set), +0x0c..+0x1c zero,
    // +0x08 = 1, +0x20 = 1.
    void ResetState();
    // FUN_004caae0 -- per line: Msg slot 4 when acquired == 1, the source stopped and
    // released; then the vector emptied.
    void StopLines();
    // FUN_004cbb40 -- the static stopped and released, StopLines, the ducking dropped, then
    // ResetState's body inline (with the watcher's set_pointer(0) first).
    void StopVoice();
    // The static-source release every stop path inlines: Stop, Release, null.
    void StopStatic();
    // The ducking-drop every stop path inlines.
    void DropDucking();

    // FUN_004cae10 -- queue Msg's lines (in the permutation order read
    // from +0x88's resource string) and start the first. bStaticSound adds "comm_static_1",
    // bDuck ducks the mix, m_Positional pans by the speaker's position. Out* get the sender,
    // the receiver and the last queued message id when anything was queued.
    void Play(CommMessage const* msg, bool staticSound, bool duck, bool positionalArg,
              unsigned* outSender, unsigned* outReceiver, unsigned* outLastMsgID);
    // FUN_004cbfc0 -- start Line (FUN_00428680 with the channel's play key); on failure the 3 s
    // timer runs instead. Returns true.
    bool PlayLine(CommLine* line);
    // FUN_004cc060 (`this` is not read) -- the pan of a listener-space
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

    BaseWatcher m_Speaker;          // +0x00 -- the sender's CSimple::m_SelfWatchable
    unsigned char m_WatchSpeaker;  // +0x08 -- 1: busy only while Speaker lives
    ISoundSource* m_Static;         // +0x0c -- "comm_static_1"

protected:
    float m_Timer;                  // +0x10 -- 3 s stand-in when a line fails to start

private:
    unsigned char m_Ducking;       // +0x14
    unsigned char m_KeyBit2;       // +0x15 -- bit 2 of the play key's flags; only Play writes it (0)
    float m_Attenuation;            // +0x18 -- the message's +0x8c
    float m_DuckDB;                 // +0x1c -- channel B: g_CommDuck.CurrentDB every frame
    unsigned char m_Positional;    // +0x20

protected:
    // +0x24 retail VC6 vector<CommLine> (allocator byte, first, last, end) and +0x34 the
    // iterator of the line playing; the port keeps a std::vector and an index.
    std::vector<CommLine> m_Lines;
    size_t m_Cursor;

private:
    CommVoice(CommVoice const&) = delete;
    CommVoice& operator=(CommVoice const&) = delete;
};

// Retail size 0x138.
class CommWindow
{
public:
    // The window half of FUN_004ca690.
    CommWindow();
    // FUN_004cab70 -- FUN_0059eee0 on the corner holder when it has an instance, then its
    // destructor FUN_0059ef20 (the same release again).
    ~CommWindow();

    // FUN_004ccbd0 -- corner / btn_pos / win_pos / win_size / fly_time / static; false for any
    // other key.
    bool ReadINI(INIReader& reader);
    // FUN_004ccde0 -- the four corner transforms from the open fraction and
    // Rect from Cam's projection of corners 0 and 3.
    void Layout(ICamera* cam);
    // FUN_004cd160 -- ambient white, then the corner mesh drawn at each of the four transforms.
    void DrawCorners();

    // Member offsets in the comments are the original's; the port leaves out the unused member noted below.
    unsigned char Open;          // +0x00
    int Rect[4];                  // +0x04 -- screen rect of corners 0 and 3 (ctor 0, 0, 1, 1)
    // The original has 0x10 bytes here (+0x14..+0x23) that nothing writes or reads.
    Vector WinPos;               // +0x24 "win_pos" (ctor 0.3, 0.3, -1)
    Vector BtnPos;               // +0x30 "btn_pos" (ctor 0, 0, -2)
    float WinSizeX;               // +0x3c "win_size" (ctor 0.2)
    float WinSizeY;               // +0x40 (ctor 0.2)
    float OpenFraction;           // +0x44 -- 1 open, 0 closed; nothing animates it
    float FlyTime;                // +0x48 "fly_time" (ctor 0.5); read by nothing
    unsigned char OpenRequest;   // +0x4c
    unsigned char CloseRequest;  // +0x4d
    unsigned char StaticFlag;        // +0x4e "static" (ctor 1)
    CClientMeshHolder Corner;     // +0x50 "corner" mesh
    Transform CornerXform[4];    // +0x78 / +0xa8 / +0xd8 / +0x108

private:
    CommWindow(CommWindow const&) = delete;
    CommWindow& operator=(CommWindow const&) = delete;
};

class CommChannel : public CommVoice
{
public:
    // FUN_004ca690.
    CommChannel();
    // FUN_004ca940 (the unwind form; HUD_Receiver's dtor inlines it): Reset's body, then the
    // window's and the voice's destructors.
    ~CommChannel();

    // FUN_004cabd0 -- m_CommText's tree deleted, StopVoice's body, body = 0 and +0x174 / +0x1c0..
    // +0x1cc zeroed. The window stays as it is.
    void Reset();
    // FUN_004cad10 -- Reset without deleting the window state, then
    // Play(Msg, 0, 0, m_Positional) and the message's linger.
    void PlayNoPortrait(CommMessage const* msg, bool positionalArg);
    // FUN_004cb250 -- open the window on Speaker: the talking head from
    // SpeakerCostume (perf option slot 5 above 0), the caption text control under Parent with
    // the pilot name / group name / object name and NameIds.
    void Appearance(CObject* speakerObject, CObject* receiverUnused, Costume speakerCostume,
                    unsigned inNameIDs, CVoiceProfile* profile, CWin3D* parent);
    // FUN_004cbc40 -- advance the lines; true while the channel is idle (the
    // window closed or closing, the speaker gone, the linger run out). On the busy-to-idle edge
    // single player gets CommComplete SUCCESS.
    bool TickVoice(float dt);
    // FUN_004cc140 -- open/close requests, Layout on the Win3D camera, Cam's
    // viewport from corners 0 and 3, the head advanced by Dt in 0.2 s steps, and the window
    // closed once the speaker is gone.
    void WindowTick(float dt, CGameCamera* cam);
    // FUN_004cc2c0 -- close the window, CommComplete CANCELLED in single player, StopVoice.
    void Cancel();
    // The window close every path inlines: requests, body = 0 and the caption hidden.
    void CloseWindow();
    // FUN_004cc440 -- the chrome rectangle around winPos (line list, additive).
    void DrawFrame();
    // FUN_004cc660 -- the backdrop quad and the head through Cam with Light.
    void DrawPortrait(CGameCamera* cam, CEngineLight* light, void* backdropTexture);

    CommWindow const& GetWindow() const { return m_Window; }

private:
    // The receiver drives its two channels.
    friend class CHUD_Receiver;

    CommWindow m_Window;               // +0x38
    EngineCharacterBody* m_Body;       // +0x170
    unsigned char m_NoPortrait;        // +0x174
    Matrix m_SpeakerRotate;            // +0x178 "speaker_rotate"
    Vector m_MaleOffset;               // +0x19c "male_speaker_offset"
    Vector m_FemaleOffset;             // +0x1a8 "female_speaker_offset"
    unsigned m_NameIDs;                 // +0x1b4
    float m_Linger;                     // +0x1b8
    CNNTextControl* m_CommText;          // +0x1bc "m_CommText"
    int m_WasBusy;                     // +0x1c0
    unsigned m_CompleteSender;          // +0x1c4 -- CommComplete's three ids
    unsigned m_CompleteReceiver;        // +0x1c8
    unsigned m_CompleteMsgID;           // +0x1cc

    CommChannel(CommChannel const&) = delete;
    CommChannel& operator=(CommChannel const&) = delete;
};

// One inbox feeding one channel (0x10 bytes).
struct CommSlot
{
    CommInbox* Inbox;            // +0x00
    CommChannel* Channel;        // +0x04
    int Priority;                 // +0x08 -- of the message playing
    unsigned char Active;        // +0x0c
    unsigned char Deferred;      // +0x0d -- a conflicting message is waiting
};

// FUN_004cc9a0 -- the [HUD] static_txm noise over Rect, blended by static_blend.
void CommDrawStatic(int const* rect);

// ============================================================================================
// HUD_Receiver
// ============================================================================================
class CHUD_Receiver : public CWin3D, public CHUDItem  // retail: HUD_Receiver
{
public:
    // FUN_004cd350.
    explicit CHUD_Receiver(INIReader& reader);
    // FUN_004ce8f0 (scalar deleting FUN_004ce8d0; HUDItem thunk LAB_004cee70).
    ~CHUD_Receiver() override;

    // Win3D slot 11 FUN_004cd9d0.
    void Update() override;
    // Win3D slot 12 FUN_00406d10 -- a tail call of Update.
    void UpdateInactive() override;
    // Win3D slot 13 FUN_004cd8a0.
    void Draw() override;
    // HUDItem slot 3 FUN_004cdf30 -- both inbox counts zeroed; true.
    bool Init() override;

    // FUN_004ce000 -- start Msg on Slot's channel.
    void Dispatch(CommSlot* slot, CommMessage* msg);
    // FUN_004ce4c0 -- the per-frame slot logic; channel A's copy is inlined into Update with
    // FUN_004cdf40 called instead of inlined.
    void UpdateSlot(CommSlot* slot, float dt);
    // FUN_004cdf40 (`this` is not read) -- the highest voice-message priority of Msg's lines,
    // -100 without one (or without the voice).
    static int MaxVoicePriority(CommMessage const* msg);
    // FUN_004cdfc0 (`this` is not read) -- in single player,
    // CommComplete(sender, receiver, last text id, Msg->Result).
    static void CommCancelled(CommMessage const* msg);

    CommChannel const& GetPlayerChannel() const { return m_PlayerChannel; }
    CommChannel& GetPlayerChannel() { return m_PlayerChannel; }
    CommChannel const& GetOtherChannel() const { return m_OtherChannel; }
    CommChannel& GetOtherChannel() { return m_OtherChannel; }

private:
    CommChannel m_PlayerChannel;            // +0x0b4
    CommChannel m_OtherChannel;            // +0x284
    CommSlot m_PlayerSlot;                  // +0x454
    CommSlot m_OtherSlot;                  // +0x464
    TextureRef m_Backdrop;             // +0x474 "backdrop"
    Matrix m_SpeakerRotate;            // +0x47c "speaker_rotate"
    Vector m_MaleOffset;               // +0x4a0
    Vector m_FemaleOffset;             // +0x4ac
    CGameCamera m_Camera;               // +0x4b8 -- "video_fovx", near 1.4 / far 50
    CEngineLight* m_Light;              // +0x58c (retail +0x5b0)
    CWin3D* m_LowEndCommButton;          // +0x590 (retail +0x5b4)

private:
    CHUD_Receiver(CHUD_Receiver const&) = delete;
    CHUD_Receiver& operator=(CHUD_Receiver const&) = delete;
};

// DAT_006748f8 -- the live HUD_Receiver, or null (set by its ctor, cleared by its dtor).
void SetHUDCommInstance(CHUD_Receiver* instance);

// FUN_004cc880 -- with a live HUD_Receiver: true when the CSimple channel B watches, else the
// one channel A watches, has id ObjectId. Callers include HUD_ContactList and
// HUD_Targetable_Objects (FUN_004ebf70).
bool HUDCommIsWatchedObjectID(unsigned objectID);
// FUN_004cc8d0 -- channel A's window is open and the letterbox is down.
bool HUDCommIsWindowOpen();
// FUN_004cc900 -- with a live HUD_Receiver, build (or find) the body of Costume in the
// EngineCharacter cache; an FDUMP warning when it cannot be built.
void HUDCommPreloadCostume(Costume const* speakerCostume);

// FUN_004a2c50 (retail NavMap.cpp) -- a registered Win3D named "NeuroNetNavMap" exists. Its one
// traced caller is HUD_Receiver::Draw.
bool IsNNNavMapOpen();
