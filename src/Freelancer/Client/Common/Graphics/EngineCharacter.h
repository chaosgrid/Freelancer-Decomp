// EngineCharacter: a character "body" is one skeletal deformable (DALib::g_Deform) built from a
// Costume's four bodyparts, with up to four accessory meshes hung on its hardpoints.
//
// The talking head of the comm HUD (HUDComm.cpp) plays animations on it; UIWin uses the same
// cache for the NeuroNet character windows.
//
// Retail: freelancer.exe, cmn\EngineCharacter.h (the FDUMP file name).

#pragma once

// Retail keeps built bodies in one global list DAT_006735b4 (ctor LAB_004c98a0 ->
// FUN_004c98c0, atexit LAB_004c98f0 -> FUN_004c9900). A node is 0x44 bytes: next, prev, the
// Costume the body was built from (+0x08, 0x34 bytes), the body (+0x3c) and a reference count
// (+0x40). FindOrCreate (FUN_004c9a80) returns the body of a node whose Costume compares equal
// (Costume_is_equal) after bumping its count, else builds a new body and appends a node with
// count 1 -- also when building failed, in which case the node holds a null body. Nothing in
// the PE ever decrements the count: bodies live until HUD_Receiver's destructor empties the
// list or the atexit destructor runs.
//
// The port keeps the list as std::list<EngineCharacterCacheNode> (no retail ABI).

#include "Common/CliArch.h"
#include "Common/Costume.h"
#include "MeshHolder.h"
#include "Common/Reputation.h"
#include "Common/FixedString.h"
// DeformPartDesc / DeformLODDesc (IDeformable::Create's table) come from Deformable2/IDeformable.h,
// which must be reached through DALib.h (it declares IEngine2 before IDeformable.h does).
#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "X86Math/X86Math.h"

#include <list>

struct IFileSystem;

// ------------------------------------------------------------------------------------------
// The part description handed to IDeformable::CreateAlias (FUN_004ca3c0). Built on the stack
// by FUN_004c9f00 (0x5c8 bytes). {Count, Entries} is the Parts table Deformable2's
// FUN_065f36c0 reads: each entry an DeformPartDesc with one DeformLODDesc (the part path's
// Source) -- LodCount 1, Path null, so the part is opened as Source.Name through
// Source.FileSystem, and Flags 1 stops after LOD 0. Source.Fraction comes back written.
// ------------------------------------------------------------------------------------------

// One part path (0x94 bytes, at desc +0x128 + i * 0x94).
struct EngineCharacterPartPath
{
    FixedString<0x80> Path;          // +0x00 length, +0x04 chars (<= 0x7f)
    DeformLODDesc Source;       // +0x84 {*DALib::g_Data, Path's chars, Fraction}
    int TypeID;                  // +0x90 the bodypart kind (0..3)
};

struct EngineCharacterBodyDesc
{
    // FUN_004c9f00 (thiscall, RET 4) -- the eight entries {0,0,0,0,0,-1} and eight empty paths,
    // Count = 0, Entries = &Entry[0]; then the Costume's four bodyparts in the order
    // partIDs[1] (type 0, inserted at the front), partIDs[0] (type 1), partIDs[2] (type 2, through
    // FUN_004ca070) and partIDs[3] (type 3). A zero id is skipped; an id the costume table does
    // not know still takes a slot, with an empty path.
    explicit EngineCharacterBodyDesc(Costume const& source);

    // FUN_004ca070 (thiscall, RET 8) -- add a part; with TypeId 0 and parts already present it
    // goes in front (the FUN_004ca2f0 shift, inlined). Full (8) -> nothing.
    void AddPart(int typeID, char const* path);
    // FUN_004ca220 (thiscall, RET 0xc) -- fill slot Index: the path (<= 0x7f chars, a null path
    // stores ""), *DALib::g_Data and the path pointer in the pair, entry {1, &pair, 0, 0, 1}, the
    // type. Count is the caller's business.
    void SetPart(int index, int typeID, char const* path);
    // FUN_004ca2f0 (thiscall) -- move slots 0..6 up by one (7 is lost), re-pointing each moved
    // entry at its new pair and each moved pair at its new path.
    void ShiftPartsUp();
    // FUN_004ca3c0 (thiscall) -- 0 without parts; else a material-library reference per part
    // (FUN_0041aa50(PathText, 1, -1)), IDeformable::CreateAlias (slot 5) with this desc, an
    // FDUMP (line 0xd5) on failure, and the references released (FUN_0041b030).
    void* CreateDeformable();

    struct LayoutCheck;

private:
    int m_Count;                                   // +0x00
    DeformPartDesc* m_Entries;                    // +0x04 = &Entry[0]
    unsigned char m_Unknown08[0x60];               // +0x08 never written or read (IDeformable::CreateAlias reads only
                                                 // +0x00 / +0x04)
    DeformPartDesc m_Entry[8];                    // +0x68
    EngineCharacterPartPath m_Part[8];            // +0x128

    EngineCharacterBodyDesc(EngineCharacterBodyDesc const&) = delete;
    EngineCharacterBodyDesc& operator=(EngineCharacterBodyDesc const&) = delete;
};

// The head of the body desc is the DeformPartTable IDeformable::CreateAlias reads.
struct EngineCharacterBodyDesc::LayoutCheck
{
    static_assert(offsetof(EngineCharacterBodyDesc, m_Count) == 0 &&
                      offsetof(EngineCharacterBodyDesc, m_Entries) == offsetof(DeformPartTable, Entries),
                  "FEngineCharacterBodyDesc starts with an FDeformPartTable");
    static_assert(offsetof(EngineCharacterBodyDesc, m_Entry) == 0x68, "BodyDesc entries at +0x68");
    static_assert(offsetof(EngineCharacterBodyDesc, m_Part) == 0x128, "BodyDesc paths at +0x128");
};

// ------------------------------------------------------------------------------------------
// FUN_004c9de0's stack record (0x11c bytes): what FUN_004c9e20 needs to hang one accessory.
// ------------------------------------------------------------------------------------------
struct EngineCharacterAccessoryLink
{
    // FUN_004c9de0 -- three empty strings and an empty material-path vector.
    EngineCharacterAccessoryLink();
    // The vector's buffer freed (FUN_004de730; FUN_004ca610 is the same body for the unwind
    // funclets).
    ~EngineCharacterAccessoryLink();

    // FUN_004c9e20 (thiscall, RET 4) -- MiscUtilLoadEngineInstance(Mesh, *DALib::g_Data, 0, 0,
    // &materialPaths, 0, 0), FindHardpoint(Bone, characterHardpoint), then IHardpoint slot 6
    // ConnectHardpoints(hardpoint, {characterHardpoint, crc}, instance, {accessoryHardpoint,
    // crc}); either failure FDUMPs (line 0x4e). Returns the instance whatever happened.
    InstanceIndex Connect(long bone);

    FixedString<0x80> Mesh;                                                     // +0x000
    FixedString<0x40> AccessoryHardpoint;                                       // +0x084
    FixedString<0x40> CharacterHardpoint;                                       // +0x0c8
    Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> MaterialPaths; // +0x10c

private:
    EngineCharacterAccessoryLink(EngineCharacterAccessoryLink const&) = delete;
    EngineCharacterAccessoryLink& operator=(EngineCharacterAccessoryLink const&) = delete;
};

// ------------------------------------------------------------------------------------------
// The body (0x298 bytes).
// ------------------------------------------------------------------------------------------
struct EngineCharacterBody
{
    // Inlined in FindOrCreate: four mesh holders (FUN_00420d40), four
    // empty animation names, the transform identity/zero, no deformable, four free animation
    // slots (-1), animation rate 1.0.
    EngineCharacterBody();
    // FUN_004ca530 -- Reset(), then the holders' own destructors (FUN_00420d10: vptr only).
    // FUN_004ceb30 is the scalar deleting form.
    ~EngineCharacterBody();

    // FUN_004ca4b0 -- StopAnimations(), release the four accessory holders (FUN_00420f70), and
    // IDeformable::Destroy (slot 6) the deformable.
    void Reset();
    // FUN_004c9a30 -- with a deformable: IDeformable slot 9 (drop every playback), then every
    // animation slot that is in use (id != -1) is emptied (name "" and id -1).
    void StopAnimations();
    // FUN_004ca480 -- IDeformable slot 18 on the deformable into an int that starts at -1; -1
    // without a deformable.
    long GetRootBone() const;
    // FUN_004cba10 (thiscall, RET 4) -- Out = the 12 floats IEngine slot 40
    // GetInstanceTransform answers for the root bone. Returns Out.
    Transform* GetRootTransform(Transform* out) const;
    // FUN_004cba60 (thiscall, RET 4) -- with a deformable: IAnimation2 slot 27 MixerWalk(root
    // bone, Dt * m_AnimRate), IEngine slot 27 UpdateInstance(root bone, 0, Dt * m_AnimRate), and
    // when IDeformable slot 26 reports no running playback every animation slot is emptied.
    void Advance(float dt);
    // FUN_0059b220 (thiscall, RET 4) -- UIWinDeform's (+0x8c) copy of FindOrCreate's inline
    // build: Reset(), the deformable from Key's bodyparts, the accessories hung on it. True when
    // there is a deformable.
    bool Build(Costume const& key);
    // FUN_00560a80 (CharCreate.cpp's copy of an EngineCharacter.h inline) -- IDeformable slot 26
    // GetListCount into a zeroed int; true when no playback runs. No deformable test.
    bool IsPlaybackIdle() const;
    // FUN_00560ab0 (thiscall, RET 0x14; CharCreate.cpp's copy of the EngineCharacter.h inline
    // HUD_Comm also inlines) -- m_RootTransform refreshed from the root bone
    // (IEngine slot 40), then with a non-empty name: the first free playback slot takes the name,
    // gf\CharacterInfo.cpp's script for it (FUN_004356c0 / FUN_00434e90) and IDeformable slot 7
    // Play(instance, &m_AnimIDs[slot], script, name, time, blendDuration, speed, 1.0f, flags,
    // -1.0f, 0);
    // a failure FDUMPs (0x100002, line 0x1f7). True when Play returned 0. No free slot: nothing
    // is played and false is returned (retail writes slot -1).
    bool PlayAnimation(char const* name, unsigned time, float blendDuration, float speed, int flags);

    void* GetDeformable() const { return m_Deformable; }
    int GetAnimID(int index) const { return m_AnimIDs[index]; }
    // IDeformable::Play writes the playback id through the slot's address.
    int& GetMutableAnimID(int index) { return m_AnimIDs[index]; }
    FixedString<0x80> const& GetAnimName(int index) const { return m_AnimNames[index]; }
    void SetAnimName(int index, char const* name) { m_AnimNames[index] = name; }
    void SetRootTransform(Transform const& rootTransform) { m_RootTransform = rootTransform; }

private:
    // The cache's FindOrCreate builds a new body inline (the deformable and the accessories).
    friend class EngineCharacterCache;

    void* m_Deformable;                // +0x000 IDeformable instance
    CMeshHolder m_Accessories[4];        // +0x004 one per accessory (+0x04 = engine instance)
    FixedString<0x80> m_AnimNames[4];        // +0x044 the script each playback slot runs
    int m_AnimIDs[4];                    // +0x254 playback ids, -1 = free
    float m_AnimRate;                    // +0x264 1.0
    Transform m_RootTransform;          // +0x268 last root-bone transform read

private:
    EngineCharacterBody(EngineCharacterBody const&) = delete;
    EngineCharacterBody& operator=(EngineCharacterBody const&) = delete;
};

// ------------------------------------------------------------------------------------------
// The cache.
// ------------------------------------------------------------------------------------------
struct EngineCharacterCacheNode
{
    Costume CostumeKey;            // node +0x08
    EngineCharacterBody* Body;    // node +0x3c
    unsigned RefCount;             // node +0x40
};

class EngineCharacterCache
{
public:
    // FUN_004c98c0 -- the empty list.
    EngineCharacterCache();
    // FUN_004c9900 (atexit LAB_004c98f0) -- per node: the body's animations stopped, its holders
    // released, its deformable destroyed and the body freed; then the node.
    ~EngineCharacterCache();

    // FUN_004c9a80 (thiscall, RET 4).
    EngineCharacterBody* FindOrCreate(Costume const& key);

    // Inlined in HUD_Receiver's destructor: every body deleted
    // (FUN_004ceb30) and every node erased (FUN_00516f70). The list itself stays usable.
    void DeleteAll();

private:
    EngineCharacterCache(EngineCharacterCache const&) = delete;
    EngineCharacterCache& operator=(EngineCharacterCache const&) = delete;

    std::list<EngineCharacterCacheNode> m_Nodes;
};

// DAT_006735b4.
extern EngineCharacterCache g_EngineCharacterCache;
