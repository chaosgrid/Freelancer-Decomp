// ArchGroup, a destructible group of sub-objects of a ship or solar, ArchGroupManager, the
// per-object map of groups, and ArchGrpTraverser, which walks that map.
//
// Implemented in Objects/ArchGroupManager.cpp.
//
// Retail: Common.dll, classes CArchGroup and CArchGroupManager.

#pragma once

#include "Exports.h"
#include "Archetype.h"
#include "Csys.h"
#include "CmnMisc.h"
#include "Common/DamageList.h"

#include <cstddef>
#include <map>
#include <vector>

struct CObject;
struct CEqObj;

// SubObjectID and CollisionGroupDesc are declared in Archetype.h, so that PlayerData
// (PlayerData.h) can hold them by value without this header.

class COMMON_API ArchGroup  // retail: CArchGroup
{
    // Destroy is protected, yet its only callers are ArchGroupManager::DestroyGroups,
    // DestroyDeadGroups, DestroyLowerGroups and DestroyDeadGroup, so the manager is a friend.
    friend class ArchGroupManager;

public:
    // The owner pointer parameter itself is const, as in the original.
    ArchGroup(Archetype::CollisionGroup const& arch, CEqObj* const ownerObj);
    ~ArchGroup();
    // No copy assignment, as in the original.
    ArchGroup& operator=(ArchGroup const&) = delete;

    void SetRelativeHealth(float frac);
    // Returns double: the original declares float but leaves the quotient unrounded on the x87
    // stack, and its callers use it unrounded.
    double GetRelativeHealth() const;
    void Kill(DamageEntry::SubObjFate fateValue);
    DamageEntry::SubObjFate GetFate() const;
    // True once m_State is STATE_KILLED or STATE_DESTROYED.
    bool IsDead() const;
    // True once m_State is STATE_DESTROYED.
    bool IsDestroyed() const;
    // Fills out.ID from m_Arch->ID and out.Health from
    // m_HitPts / m_Arch->HitPts (same ratio as GetRelativeHealth).
    void GetCollisionGroupDesc(CollisionGroupDesc& out) const;
    CacheString const& Name() const;
    // m_Arch->ID, no null check.
    unsigned short GetID() const;
    // -1 once destroyed, else m_RootIndex.
    long GetRootIndex() const;
    // False once destroyed; else IsDescendant(m_RootIndex, instIndex).
    bool IsInstInGroup(long instIndex) const;
    // out = (0,0,0); false once destroyed or m_RootIndex == -1; else out = the velocity of the
    // CObject on the root instance, true.
    bool GetVelocity(Vector& out) const;
    // out = (0,0,0); false once destroyed or m_RootIndex == -1. Otherwise fills the
    // m_BoundsValid/m_BoundRadius/m_BoundCenter cache once via GetBoundingSphere, then returns
    // the cached (root-local) center re-based into world space through
    // IEngine::GetInstanceTransform(m_RootIndex) and CI3DMathEngine::TransformXform, the same
    // pair CExternalEquip::GetConnectionPosition uses.
    bool GetCenterOfMass(Vector& out) const;
    // Same guards and the same one-shot cache fill, but hands back m_BoundRadius
    // untransformed.
    bool GetRadius(float& out) const;
    // -1 once destroyed; else Hierarchy::GetDepth(m_RootIndex, instIndex).
    int InstDepthInGroup(long instIndex) const;
    float GetHitPoints() const;
    void SetHitPoints(float newHitPts);
    // Returns double: the original declares float but leaves the exact int value on the x87
    // stack, and its callers use it there.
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
    // m_Arch->DmgObjs and m_Arch->GroupDmgObjs (no null check on m_Arch).
    Archetype::DamageObjInfoList const& ParentDamageObjs() const;
    Archetype::DamageObjInfoList const& GroupDamageObjs() const;
    // m_Arch->Fuses (no null check).
    Archetype::FuseIgnitionList const& FuseIgnitions() const;

protected:
    // Called by ArchGroupManager only.
    void Destroy();
    // Called at the end of the constructor: for every entry of the parent then the group
    // damage-object list, looks the archetype up with Archetype::GetSimple and, when found,
    // loads it.
    void LoadDamageObjs();
    // Called at the end of the destructor: the same two walks, releasing each archetype
    // instead.
    void FreeDamageObjs();
    // For every {hardpoint, archetype} entry whose hardpoint exists on target and is not yet
    // recorded on the owner: records it, spawns a CObject of that archetype, connects its
    // "DpConnect" to the hardpoint and, when that succeeds, builds its physics body and
    // attaches it to target. Called by Destroy.
    void AttachDamageObjs(CObject* target, Archetype::DamageObjInfoList const& list) const;
    // Builds a world-space AABB over the group's root instance extent plus every descendant
    // instance whose m_Owner->InstToSubobjID() equals this group's m_Arch->ID, reduces it to
    // a centre/radius, refines the radius against every contributing child sphere, and
    // finally maps the centre back into the root instance's local frame. Only ever called
    // through the GetCenterOfMass/GetRadius cache fill above.
    void GetBoundingSphere(float& outRadius, Vector& outCenter) const;

public:
    // m_State values: the constructor sets STATE_ALIVE, Kill STATE_KILLED, Destroy
    // STATE_DESTROYED.
    enum
    {
        STATE_ALIVE = 1,
        STATE_KILLED = 2,
        STATE_DESTROYED = 3,
    };

public:
    int GetState() const { return m_State; }

private:
    CEqObj* m_Owner;
    Archetype::CollisionGroup const* m_Arch;
    int m_RootIndex;                              // set by FindChild; -1 for none
    float m_HitPts;
    // The original has an int here that the constructor sets to 1; nothing reads it.
    int m_State;                                  // STATE_*
    DamageEntry::SubObjFate m_Fate;
    CObject* m_DestroyedObj;
    // Bounds cache, filled once by GetCenterOfMass or GetRadius through GetBoundingSphere.
    // Mutable because those three functions are const.
    mutable bool m_BoundsValid;
    mutable float m_BoundRadius;
    mutable Vector m_BoundCenter;
};

// Cursor for ArchGroupManager::Traverse(): an "at start" flag plus the current position. The
// original holds a tree node pointer; here it is the current group's map key, because a
// std::map iterator is not trivially copyable in Debug builds and would add exported copy,
// destructor and move members the original does not have. The defaulted copy assignment
// below keeps the implicit move members from being declared.
class COMMON_API ArchGrpTraverser  // retail: CArchGrpTraverser
{
public:
    ArchGrpTraverser();
    ArchGrpTraverser& operator=(ArchGrpTraverser const&) = default;
    void Restart();

private:
    friend class ArchGroupManager;
    bool m_AtStart;
    unsigned short m_CurrentKey;  // the key of the current group
};

// The map of a CEqObj's ArchGroups by id. The original embeds the std::map; here it is on
// the heap, and the members beside it stand for the original's other tree fields.
class COMMON_API ArchGroupManager  // retail: CArchGroupManager
{
public:
    ArchGroupManager();
    ~ArchGroupManager();

    // Copy the tree but share each ArchGroup* (as std::map's copy does), so two managers can
    // point at the same groups. Exported but unused: nothing copy-constructs a CEqObj.
    ArchGroupManager(ArchGroupManager const& other);
    ArchGroupManager& operator=(ArchGroupManager const& other);

    bool Init(CEqObj* ownerObj);
    bool AddNewArchGroup(ArchGroup* group);
    int Clear();
    // Walks every group via Traverse() (a fresh traverser), counting each whose m_State is
    // neither STATE_KILLED nor STATE_DESTROYED.
    int NumLiving() const;
    bool DestroyDeadGroups();
    // Unlike DestroyDeadGroups/DestroyGroups (which Destroy() a group in place
    // and keep its map entry), destructs and frees the ArchGroup and erases the entry.
    bool DeleteArchGroup(unsigned short groupID);
    // Kills the groups that list's arch group entries name, then destroys every group left
    // in the killed state (the same sweep as DestroyDeadGroups).
    bool DestroyGroups(DamageList const& list, bool allowSeparation);
    ArchGroup* FindByID(unsigned short groupID);
    ArchGroup const* FindByID(unsigned short groupID) const;
    int Size() const;
    // Looks a group up by id; false when not found, else whether it is destroyed when
    // checkDestroyed, else true.
    bool IsOnMap(unsigned short groupID, bool checkDestroyed) const;
    // Linear scan (m_Groups is not indexed by name); matches by CacheString pointer identity
    // (interned strings) and skips groups already killed or destroyed.
    ArchGroup* FindByName(CacheString const& name);
    ArchGroup const* FindByName(CacheString const& name) const;
    ArchGroup* Traverse(ArchGrpTraverser& traverser);
    ArchGroup const* Traverse(ArchGrpTraverser& traverser) const;
    // Finds the group whose InstDepthInGroup(instIndex) is smallest (nearest ancestor) among
    // all groups where it isn't -1 and returns that group's GetID(), or SUBOBJ_ID_NONE if
    // instIndex is -1 or no group contains it.
    unsigned short InstToSubObjID(long instIndex) const;

protected:
    // DestroyLowerGroups then Destroy.
    void DestroyDeadGroup(ArchGroup& group);
    // Force-deletes every other group in m_Groups that sits under deadGroup's instance
    // (IsInstInGroup on deadGroup with the entry's own GetRootIndex()) and is still alive, an
    // inconsistent "UnDead lower group" that is logged. An entry already killed or destroyed
    // recurses (its own lower groups first) and is then destroyed normally instead.
    void DestroyLowerGroups(ArchGroup const& deadGroup);

    // Exported as in the original; nothing in Common.dll reads it.
    static int const MAX_GROUP_DEPTH;

private:
    CEqObj* m_Owner;
    unsigned char m_TreeAllocator;                        // never read
    unsigned char m_TreeCompare;                          // never read
    std::map<unsigned short, ArchGroup*>* m_Groups;
    unsigned m_TreeNilSlot;                               // unused here
    bool m_TreeMulti;                                    // false for a map
    unsigned m_Count;                                     // the map's size
};
