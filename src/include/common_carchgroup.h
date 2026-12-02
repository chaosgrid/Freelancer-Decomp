// CArchGroup, a destructible group of sub-objects of a ship or solar, CArchGrpTraverser, which
// walks one, and CArchGroupManager, the per-object map of groups.
//
// Implemented in Objects/common_carchgroup.cpp.
//
// Retail: Common.dll, classes CArchGroup and CArchGroupManager.

#pragma once

#include "common_exports.h"
#include "common_archetype.h" // SubObjectID, CollisionGroupDesc
#include "common_csys.h"
#include "common_misc.h" // DamageEntry::SubObjFate

#include <cstddef>
#include <map>
#include <vector>

struct CObject;
struct CEqObj;

// SubObjectID and CollisionGroupDesc are declared in common_archetype.h, so that PlayerData
// (server_playerdata.h) can hold them by value without this header.

class COMMON_API ArchGroup  // retail: CArchGroup
{
    // Destroy is protected in retail (?Destroy@CArchGroup@@IAEXXZ), yet its only four callers
    // are CArchGroupManager::DestroyGroups / DestroyDeadGroups / DestroyLowerGroups /
    // DestroyDeadGroup (.text:062a1a25, 062a1a95, 062a1b3a, 062a1c1d) -- the manager is a friend.
    friend class ArchGroupManager;

public:
    // Retail ??0CArchGroup@@QAE@ABUCollisionGroup@Archetype@@QAUCEqObj@@@Z: the owner pointer
    // parameter itself is const (Q, not P).
    ArchGroup(Archetype::CollisionGroup const& arch, CEqObj* const ownerObj);
    ~ArchGroup();
    // Retail exports no copy assignment for CArchGroup.
    ArchGroup& operator=(ArchGroup const&) = delete;

    void SetRelativeHealth(float frac);
    // .text:062a0260: the quotient stays unrounded in ST0 and retail consumers use it there
    // (freelancer.exe 004e6d37 FSUBR, 00545a1d FCOMP double; Server.dll 06ceb2fd FCOMP), so
    // it is double here (export ?GetRelativeHealth@CArchGroup@@QBENXZ; retail QBEMXZ).
    double GetRelativeHealth() const;
    void Kill(DamageEntry::SubObjFate fateValue);
    DamageEntry::SubObjFate GetFate() const;
    // 0x062a0130. True once State is 2 (killed) or 3 (destroyed).
    bool IsDead() const;
    // .text:062a0150. True once State is 3 (destroyed).
    bool IsDestroyed() const;
    // 0x062a0280. Fills Out.Id from Arch->Id and Out.Health from
    // HitPts / Arch->HitPts (same ratio as GetRelativeHealth).
    void GetCollisionGroupDesc(CollisionGroupDesc& out) const;
    CacheString const& Name() const;
    // .text:062a0120: Arch->Id (word at CollisionGroup+0x04), no null check.
    unsigned short GetID() const;
    // 0x062a02a0. -1 once State==3 (destroyed), else m_RootIndex.
    long GetRootIndex() const;
    // 0x062a02b0. False once State==3; else IsDescendant(m_RootIndex, InstIndex).
    bool IsInstInGroup(long instIndex) const;
    // 0x062a0300. Out=(0,0,0); false once State==3 or m_RootIndex==-1; else
    // Out=PhySys::GetVelocity(Owner), true.
    bool GetVelocity(Vector& out) const;
    // Listing 0x40360 (?GetCenterOfMass@CArchGroup@@QBE_NAAVVector@@@Z, export 1511).
    // Out=(0,0,0); false once State==3 or m_RootIndex==-1. Otherwise populates the
    // m_BoundsValid/m_BoundRadius/m_BoundCenter cache once via GetBoundingSphere, then returns
    // the cached (root-local) center re-based into world space through
    // IEngine::GetInstanceTransform(m_RootIndex) [+0xa0] + CI3DMathEngine::TransformXform
    // [+0x28] -- the same pair CExternalEquip::GetConnectionPosition uses.
    bool GetCenterOfMass(Vector& out) const;
    // Listing 0x40400 (?GetRadius@CArchGroup@@QBE_NAAM@Z, export 1636). Same guards and the
    // same one-shot cache fill, but hands back m_BoundRadius untransformed (retail never
    // re-scales it).
    bool GetRadius(float& out) const;
    // 0x062a0690. -1 once State==3; else Hierarchy::GetDepth(m_RootIndex, InstIndex).
    int InstDepthInGroup(long instIndex) const;
    float GetHitPoints() const;
    void SetHitPoints(float newHitPts);
    // .text:062a0200: the exact FILD value stays in ST0 and retail consumers use it there
    // (Server.dll 06cebb73 FDIV ST0,ST1, 06d01408 FMUL; Common 062ab5f4 FADD), so it is double
    // here (export ?GetMaxHitPoints@CArchGroup@@QBENXZ; retail QBEMXZ).
    double GetMaxHitPoints() const;
    unsigned GetCollisionGroupType() const;
    CObject* RetreiveDestroyedObj();
    bool Separable() const;
    bool DestroysParent() const;
    bool IsRootHealthProxy() const;
    IDString const& ExplosionTypeName() const;
    IDString const& DebrisTypeName() const;
    float ExplosionParentImpulse() const;
    float ExplosionGroupImpulse() const;
    unsigned LinkedEquipmentType() const;
    float LinkedEquipmentDamage() const;
    float ExplosionResistance() const;
    // 0x062a0740/0x062a0770: Arch+0x40 / Arch+0x4c as Archetype::DamageObjInfoList (no null
    // check on Arch).
    Archetype::DamageObjInfoList const& ParentDamageObjs() const;
    Archetype::DamageObjInfoList const& GroupDamageObjs() const;
    // 0x062a0760: reinterpret Arch+0x58 as Archetype::FuseIgnitionList (no null-check).
    Archetype::FuseIgnitionList const& FuseIgnitions() const;

protected:
    // Listing 0x40450 (?Destroy@CArchGroup@@IAEXXZ): protected, called by CArchGroupManager.
    void Destroy();
    // .text:062a0e00 (?LoadDamageObjs@CArchGroup@@IAEXXZ), called at the end of the ctor
    // (062a01cf): for every entry of the parent then the group damage-object list, look the
    // archetype up with Archetype::GetSimple and, when found, call its vtable +0x0c (load).
    void LoadDamageObjs();
    // .text:062a0e70 (?FreeDamageObjs@CArchGroup@@IAEXXZ), tail-jumped from the dtor
    // (062a01f2): the same two walks, calling Archetype::Root::Release instead.
    void FreeDamageObjs();
    // .text:062a0c10 (?AttachDamageObjs@CArchGroup@@IBEXPAUCObject@@ABVDamageObjInfoList@
    // Archetype@@@Z, ordinal 1217, protected const). For every {hardpoint, archetype} entry
    // whose hardpoint exists on Target and is not yet recorded on the owner: records it, spawns
    // a CObject of that archetype, connects its "DpConnect" to the hardpoint and, when that
    // succeeds, builds its physics body and attaches it to Target. Called by Destroy
    // (062a0477, 062a05f1).
    void AttachDamageObjs(CObject* target, Archetype::DamageObjInfoList const& list) const;
    // Listing 0x407a0 (?GetBoundingSphere@CArchGroup@@IBEXAAMAAVVector@@@Z, export 1508).
    // Builds a world-space AABB over the group's root instance extent plus every descendant
    // instance whose Owner->inst_to_subobj_id() equals this group's Arch->Id, reduces it to
    // a centre/radius, refines the radius against every contributing child sphere, and
    // finally maps the centre back into the root instance's local frame. Only ever called
    // through the GetCenterOfMass/GetRadius cache fill above.
    void GetBoundingSphere(float& outRadius, Vector& outCenter) const;

public:
    // State values: the ctor sets 1, Kill 2, Destroy 3.
    enum
    {
        STATE_ALIVE = 1,
        STATE_KILLED = 2,
        STATE_DESTROYED = 3,
    };

    CEqObj* m_Owner;                              // +0x00
    Archetype::CollisionGroup const* m_Arch;      // +0x04
    int m_RootIndex;                              // +0x08 FindChild, -1
    float m_HitPts;                               // +0x0c
    int m_Field10;                                // +0x10 the ctor writes 1 (062a019d); nothing in common.dll reads it
    int m_State;                                  // +0x14 STATE_*
    int m_Fate;                                   // +0x18
    CObject* m_DestroyedObj;                      // +0x1c
    // +0x20..+0x33: bounds cache. The ctor zeroes the byte at +0x20 and the dwords at
    // +0x24..+0x30; GetCenterOfMass and GetRadius test +0x20 and pass &(+0x24) / &(+0x28) to
    // GetBoundingSphere. Mutable because all three are const in retail.
    mutable bool m_BoundsValid;                  // +0x20
    mutable float m_BoundRadius;                  // +0x24
    mutable Vector m_BoundCenter;                 // +0x28 .. +0x33
};

static_assert(sizeof(ArchGroup) == 0x34, "CArchGroup sizeof 0x34");
static_assert(offsetof(ArchGroup, m_Arch) == 0x04, "CArchGroup+0x04 CollisionGroup*");
static_assert(offsetof(ArchGroup, m_HitPts) == 0x0c, "CArchGroup+0x0c hit_pts");
static_assert(offsetof(ArchGroup, m_State) == 0x14, "CArchGroup+0x14 state");
static_assert(offsetof(ArchGroup, m_BoundsValid) == 0x20, "CArchGroup+0x20 bounds-cache valid flag");
static_assert(offsetof(ArchGroup, m_BoundRadius) == 0x24, "CArchGroup+0x24 cached bound radius");
static_assert(offsetof(ArchGroup, m_BoundCenter) == 0x28, "CArchGroup+0x28 cached bound center");

// Stateful cursor for CArchGroupManager::Traverse(): an "at start" flag (+0x00) plus the
// current position (+0x04, retail a VC6 _Tree node pointer advanced by _Tree::_Inc
// FUN_063429f0). The port keeps the current group's map key instead of a node pointer:
// a std::map iterator is not trivially copyable in Debug builds, which made the compiler
// export a copy ctor, a dtor and move members that retail does not have. Retail exports
// exactly ??0 (default), ??4 (copy assignment) and Restart; the defaulted copy assignment
// below keeps the implicit move members from being declared.
class COMMON_API ArchGrpTraverser  // retail: CArchGrpTraverser
{
public:
    ArchGrpTraverser();  // .text:06280ec0
    ArchGrpTraverser& operator=(ArchGrpTraverser const&) = default;
    void Restart();       // .text:06280ed0

private:
    friend class ArchGroupManager;
    bool m_AtStart;               // +0x00
    unsigned short m_CurrentKey;  // retail +0x04: node pointer; here the node's key
};

// sizeof 0x18 at CEqObj+0x144. Retail embeds a VC6 std::map at +0x04 (allocator and
// key_compare bytes, head node at +0x08, the tree's own nil node at +0x0c, _Multi at +0x10,
// size at +0x14; ctor .text:06280b60). The port keeps a heap std::map* in the head slot.
class COMMON_API ArchGroupManager  // retail: CArchGroupManager
{
public:
    ArchGroupManager();
    ~ArchGroupManager();

    // 0x06280bd0 / 0x06280d30. Copy the tree but share each CArchGroup* (as std::map's copy
    // does), so two managers can point at the same groups. Exported but unused: nothing
    // copy-constructs a CEqObj.
    ArchGroupManager(ArchGroupManager const& other);
    ArchGroupManager& operator=(ArchGroupManager const& other);

    bool Init(CEqObj* ownerObj);
    bool AddNewArchGroup(ArchGroup* group);
    int Clear();
    // 0x062a17a0. Walks every group via Traverse() (a fresh
    // traverser), counting each whose State isn't Killed(2) or Destroyed(3).
    int NumLiving() const;
    bool DestroyDeadGroups();
    // 0x062a18b0. Unlike DestroyDeadGroups/DestroyGroups (which Destroy() a group in place
    // and keep its map entry), destructs and frees the CArchGroup and erases the entry.
    bool DeleteArchGroup(unsigned short groupID);
    // 0x062a1960. Kills groups named by List's ArchGroupID entries, then
    // sweeps Groups for anything left in the Killed state and destroys it (same tail as
    // DestroyDeadGroups, but this also runs DestroyLowerGroups first, see .cpp).
    bool DestroyGroups(DamageList const& list, bool param2);
    ArchGroup* FindByID(unsigned short groupID);
    ArchGroup const* FindByID(unsigned short groupID) const;  // retail QBE overload, same body .text:062a1540
    // .text:06263bb0 (ICF fold): Count at +0x14.
    int Size() const;
    // 0x062a1460. Looks a group up via the
    // same tree-find as FindByID/FindByName; if not found returns false, else returns
    // (Group->State == 3) when CheckDestroyed, else true.
    bool IsOnMap(unsigned short groupID, bool checkDestroyed) const;
    // 0x062a14e0. Linear scan (unlike FindByID, Groups isn't name-indexed);
    // matches by CacheString pointer identity (interned strings, same as retail's raw
    // pointer compare) and skips groups already Killed/Destroyed (State 2 or 3).
    ArchGroup* FindByName(CacheString const& name);
    ArchGroup const* FindByName(CacheString const& name) const;  // retail QBE overload identical/ICF-folded into 0x62a14e0
    ArchGroup* Traverse(ArchGrpTraverser& traverser);              // 0x062a15a0
    ArchGroup const* Traverse(ArchGrpTraverser& traverser) const;  // retail QBE overload identical/ICF-folded into 0x62a15a0
    // 0x062a1600. Finds the group whose InstDepthInGroup(InstIndex) is smallest
    // (nearest ancestor) among all groups where it isn't -1, returns that group's GetID(), or 0
    // if InstIndex==-1 or no group contains it.
    unsigned short InstToSubObjID(long instIndex) const;

protected:
    // 0x062a1c10. DestroyLowerGroups then Destroy.
    void DestroyDeadGroup(ArchGroup& group);
    // 0x062a1ac0. Force-destroys any OTHER group in Groups that both (a) sits
    // under DeadGroup's instance (IsInstInGroup on DeadGroup, indexed by the entry's own
    // GetRootIndex()) and (b) isn't itself already Killed/Destroyed -- an inconsistent
    // "UnDead lower group" retail logs and force-deletes. An entry already Killed/Destroyed
    // recurses (its own lower groups first) then gets Destroy()'d normally instead.
    void DestroyLowerGroups(ArchGroup const& deadGroup);

    // Retail `protected: static int const CArchGroupManager::MAX_GROUP_DEPTH`, export ordinal
    // 1835, .rdata 0x0639d9dc = 0x7fff. No reader in Common.dll.
    static int const MAX_GROUP_DEPTH;

public:
    CEqObj* m_Owner;                                      // +0x00
    unsigned char m_TreeAllocator;                        // +0x04 never read
    unsigned char m_TreeCompare;                          // +0x05 never read
    std::map<unsigned short, ArchGroup*>* m_Groups;      // +0x08 retail: tree head node
    unsigned m_TreeNilSlot;                               // +0x0c retail: nil node*; unused here
    bool m_TreeMulti;                                    // +0x10 _Multi, false for a map
    unsigned m_Count;                                     // +0x14 the map's size
};

static_assert(sizeof(ArchGroupManager) == 0x18, "CArchGroupManager sizeof 0x18");
static_assert(offsetof(ArchGroupManager, m_Groups) == 0x08, "CArchGroupManager+0x08 map");
static_assert(offsetof(ArchGroupManager, m_TreeMulti) == 0x10, "CArchGroupManager+0x10 _Multi");
static_assert(offsetof(ArchGroupManager, m_Count) == 0x14, "CArchGroupManager+0x14 size");
