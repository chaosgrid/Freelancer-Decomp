// EngineCharacter: a character "body" is one skeletal deformable (DALib::g_Deform) built from a
// Costume's four bodyparts, with up to four accessory meshes hung on its hardpoints.
//
// The talking head of the comm HUD (HUDComm.cpp) plays animations on it; UIWin uses the same
// cache for the NeuroNet character windows.
//
// Retail: freelancer.exe, cmn\EngineCharacter.h (the FDUMP file name).

#pragma once

// Built bodies live in one global list. A node holds the Costume the body was built from, the
// body and a reference count. FindOrCreate returns the body of a node whose Costume compares
// equal (CostumeIsEqual) after bumping its count, else builds a new body and appends a node
// with count 1 -- also when building failed, in which case the node holds a null body. Nothing
// decrements the count: bodies live until CHUD_Receiver's destructor empties the list or the
// static destructor runs.
//
// The list is a std::list<EngineCharacterCacheNode>.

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
// The part description handed to IDeformable::CreateAlias. {m_Count, m_Entries} is the Parts
// table Deformable2 reads: each entry a DeformPartDesc with one DeformLODDesc (the part path's
// Source) -- LODCount 1, Path null, so the part is opened as Source.Name through
// Source.FileSystem, and Flags 1 stops after LOD 0. Source.Fraction comes back written.
// ------------------------------------------------------------------------------------------

// One part path and the LOD source that points at it.
struct EngineCharacterPartPath
{
    FixedString<0x80> Path;          // length, then chars (<= 0x7f)
    DeformLODDesc Source;       // {DALib::g_DataFileSystem, Path's chars, Fraction}
    int TypeID;                  // the bodypart kind (0..3)
};

struct EngineCharacterBodyDesc
{
    // The eight entries {0,0,0,0,0,-1} and eight empty paths, m_Count = 0,
    // m_Entries = &m_Entry[0]; then the Costume's four bodyparts in the order
    // partIDs[1] (type 0, inserted at the front), partIDs[0] (type 1), partIDs[2] (type 2, through
    // AddPart) and partIDs[3] (type 3). A zero id is skipped; an id the costume table does
    // not know still takes a slot, with an empty path.
    explicit EngineCharacterBodyDesc(Costume const& source);

    // Adds a part; with typeID 0 and parts already present it goes in front (ShiftPartsUp).
    // Full (8) -> nothing.
    void AddPart(int typeID, char const* path);
    // Fill slot index: the path (<= 0x7f chars, a null path
    // stores ""), DALib::g_DataFileSystem and the path pointer in the pair, entry {1, &pair, 0, 0, 1}, the
    // type. Count is the caller's business.
    void SetPart(int index, int typeID, char const* path);
    // Move slots 0..6 up by one (7 is lost), re-pointing each moved
    // entry at its new pair and each moved pair at its new path.
    void ShiftPartsUp();
    // Null without parts; else a material-library reference per part
    // (Archetype::ResolveMaterialEntry(path, true, -1)), IDeformable::CreateAlias with this
    // desc, an FDUMP on failure, and the references released.
    void* CreateDeformable();

    struct LayoutCheck;

private:
    int m_Count;                                   // +0x00
    DeformPartDesc* m_Entries;                    // +0x04 = &m_Entry[0]
    // Never written or read; IDeformable::CreateAlias reads only m_Count and m_Entries.
    unsigned char m_Unknown08[0x60];               // +0x08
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
// What Connect needs to hang one accessory.
// ------------------------------------------------------------------------------------------
struct EngineCharacterAccessoryLink
{
    // Three empty strings and an empty material-path vector.
    EngineCharacterAccessoryLink();
    // The vector's buffer freed.
    ~EngineCharacterAccessoryLink();

    // MiscUtilLoadEngineInstance(Mesh, DALib::g_DataFileSystem, 0, 0,
    // &MaterialPaths, 0, 0), FindHardpoint(bone, CharacterHardpoint), then
    // IHardpoint::ConnectHardpoints(hardpoint, {CharacterHardpoint, crc}, instance,
    // {AccessoryHardpoint, crc}); either failure FDUMPs. Returns the instance whatever happened.
    InstanceIndex Connect(long bone);

    FixedString<0x80> Mesh;
    FixedString<0x40> AccessoryHardpoint;
    FixedString<0x40> CharacterHardpoint;
    Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> MaterialPaths;

private:
    EngineCharacterAccessoryLink(EngineCharacterAccessoryLink const&) = delete;
    EngineCharacterAccessoryLink& operator=(EngineCharacterAccessoryLink const&) = delete;
};

// ------------------------------------------------------------------------------------------
// The body: the deformable, its accessories and four animation playback slots.
// ------------------------------------------------------------------------------------------
struct EngineCharacterBody
{
    // Inlined in FindOrCreate: four mesh holders, four
    // empty animation names, the transform identity/zero, no deformable, four free animation
    // slots (-1), animation rate 1.0.
    EngineCharacterBody();
    // Reset(), then the holders' own destructors.
    ~EngineCharacterBody();

    // StopAnimations(), release the four accessory holders, and IDeformable::Destroy the
    // deformable.
    void Reset();
    // With a deformable: IDeformable::DestroyAll (drop every playback), then every
    // animation slot that is in use (id != -1) is emptied (name "" and id -1).
    void StopAnimations();
    // IDeformable::GetFirstBone on the deformable into an int that starts at -1; -1
    // without a deformable.
    long GetRootBone() const;
    // *out = the transform IEngine::GetInstanceTransform answers for the root bone. Returns
    // out.
    Transform* GetRootTransform(Transform* out) const;
    // With a deformable: IAnimation2::MixerWalk(root bone, dt * m_AnimRate),
    // IEngine::UpdateInstance(root bone, 0, dt * m_AnimRate), and when
    // IDeformable::GetListCount reports no running playback every animation slot is emptied.
    void Advance(float dt);
    // CUIWinDeform's copy of FindOrCreate's inline
    // build: Reset(), the deformable from key's bodyparts, the accessories hung on it. True when
    // there is a deformable.
    bool Build(Costume const& key);
    // CharCreate.cpp's copy of an EngineCharacter.h inline: IDeformable::GetListCount into a
    // zeroed int; true when no playback runs. No deformable test.
    bool IsPlaybackIdle() const;
    // CharCreate.cpp's copy of the EngineCharacter.h inline the comm HUD also inlines:
    // m_RootTransform refreshed from the root bone, then with a non-empty name: the first free
    // playback slot takes the name, gf\CharacterInfo.cpp's script for it and IDeformable::Play
    // (instance, &m_AnimIDs[slot], script, name, time, blendDuration, speed, 1.0f, flags,
    // -1.0f, 0); a failure FDUMPs a warning. True when Play returned 0. No free slot: nothing
    // is played and false is returned (the original goes on with slot -1).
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

    void* m_Deformable;                // IDeformable instance
    CMeshHolder m_Accessories[4];        // one per accessory
    FixedString<0x80> m_AnimNames[4];        // the script each playback slot runs
    int m_AnimIDs[4];                    // playback ids, -1 = free
    float m_AnimRate;
    Transform m_RootTransform;          // last root-bone transform read

private:
    EngineCharacterBody(EngineCharacterBody const&) = delete;
    EngineCharacterBody& operator=(EngineCharacterBody const&) = delete;
};

// ------------------------------------------------------------------------------------------
// The cache.
// ------------------------------------------------------------------------------------------
struct EngineCharacterCacheNode
{
    Costume CostumeKey;
    EngineCharacterBody* Body;
    unsigned RefCount;
};

class EngineCharacterCache
{
public:
    // The empty list.
    EngineCharacterCache();
    // Per node: the body's animations stopped, its holders
    // released, its deformable destroyed and the body freed; then the node.
    ~EngineCharacterCache();

    EngineCharacterBody* FindOrCreate(Costume const& key);

    // Inlined in CHUD_Receiver's destructor: every body deleted and every node erased. The
    // list itself stays usable.
    void DeleteAll();

private:
    EngineCharacterCache(EngineCharacterCache const&) = delete;
    EngineCharacterCache& operator=(EngineCharacterCache const&) = delete;

    std::list<EngineCharacterCacheNode> m_Nodes;
};

extern EngineCharacterCache g_EngineCharacterCache;
