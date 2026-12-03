// The two phantom listeners of Common.dll's physics layer: PhySys::CPhyCollisionStateManager,
// which switches an object's collisions on and off as intruders enter and leave its phantom, and
// CSphereIntruderChecker, which collects the objects a probe sphere touches.
//
// Retail: Common.dll, PhySys::PhyCollisionStateManager and SphereIntruderChecker.

#pragma once

#include "Exports.h"

#include "Common/PhySys.h" // PhySys::CObjectCB (CSphereIntruderChecker's base)
// IVP_Listener_Phantom -- PhyCollisionStateManager's base (RTTI COL 063a6948:
// PhyCollisionStateManager, IVP_Listener_Phantom at 0).
#include "IVP/ivp_phantom.h"
// CheapSet<CObject*> -- PhyCollisionStateManager::get_intruding_cobjs' out set.
#include "Common/CheapSet.h"
#include "Math/Math3D.h"

#include <list>

struct CObject;

// IVP classes that retail's exported PhyCollisionStateManager names spell at global scope:
//   ?mindist_entered_volume@PhyCollisionStateManager@PhySys@@UAEXPAVIVP_Controller_Phantom@@PAVIVP_Mindist_Base@@@Z
//   ?get_other_object@PhyCollisionStateManager@PhySys@@IAEPAVIVP_Real_Object@@PAVIVP_Mindist_Base@@@Z
// Only the names are needed here: IVP_Mindist_Base is in src/IVP/ivp_collision/ivp_mindist.h,
// IVP_Controller_Phantom in src/include/IVP/ivp_phantom.h.
class IVP_Real_Object;
class IVP_Mindist_Base;
class IVP_Controller_Phantom;

namespace PhySys
{
    // ---- PhyCollisionStateManager ----
    // Manages per-object collision enable/disable via IVP mindist callbacks.
    // sizeof 0x14 from operator_new(0x14) in BuildIVP_Sphere @ 0x29370.
    // vtable .rdata:0639b864 (COL 063a6948), the three IVP_Listener_Phantom slots
    // 062816e0 / 06281740 / 062ed730 and no destructor slot.
#pragma warning(push)
#pragma warning(disable : 4275)
    // retail: PhyCollisionStateManager
    class COMMON_API CPhyCollisionStateManager : public IVP_Listener_Phantom
    {
    public:
        explicit CPhyCollisionStateManager(CObject* object);
        CPhyCollisionStateManager(CPhyCollisionStateManager const& other);
        ~CPhyCollisionStateManager();

        CPhyCollisionStateManager& operator=(CPhyCollisionStateManager const& other);

        void EnableCollisions(bool enable, bool immediate);  // retail: enable_collisions
        bool GetDesiredCollisionState() const;  // retail: get_desired_collision_state
        bool GetActualCollisionState() const;  // retail: get_actual_collision_state
        void Update(float dt);  // retail: update
        // .text:062817c0 (thiscall, RET 8): the CObjects (or, with bRoot, their roots) behind
        // every mindist inside this object's phantom, added to Out; returns Out's count.
        // retail: get_intruding_cobjs
        int GetIntrudingCobjs(bool root, CheapSet<CObject*, std::less<CObject*>>& out);

        // IVP_Listener_Phantom slots 0 / 1 / 2.
        void mindist_entered_volume(IVP_Controller_Phantom* phantomCtrl, IVP_Mindist_Base* mindistBase) override;
        void mindist_left_volume(IVP_Controller_Phantom* phantomCtrl, IVP_Mindist_Base* mindistBase) override;
        void phantom_is_going_to_be_deleted_event(IVP_Controller_Phantom* phantomCtrl) override;

    protected:
        IVP_Real_Object* GetOtherObject(IVP_Mindist_Base* mindistBase);  // retail: get_other_object
        CObject* MindistToCobject(IVP_Mindist_Base* mindistBase);  // retail: mindist_to_cobject

    private:
        CObject* m_OwnerObject;         // +0x04
        unsigned m_IntruderCount;       // +0x08  phantom intruders inside
        // +0x0c: a float, not a count -- update() (.text:062816c3..062816ca) adds Dt to it
        // while m_IntruderCount != 0 and stores dword 0 when the phantom is torn down.
        float m_IntruderTime;           // +0x0c
        unsigned char m_CollisionType;  // +0x10  from Archetype::Root+0x39
    };
#pragma warning(pop)

    static_assert(sizeof(CPhyCollisionStateManager) == 0x14, "CPhyCollisionStateManager 0x14");
}

// ---- SphereIntruderChecker ----
// A phantom listener that collects the CObjects a probe sphere touches. RTTI
// ".?AVSphereIntruderChecker@@" (.data:063eda28): class hierarchy 063aa948 has two bases --
// itself and PhySys::CObjectCB at offset 0 (base-class array 063aa93c). Retail layout: +0x00
// the vftable .rdata:063a4964 (added / deleted), +0x04 a VC6 std::list<CObject*> (allocator
// byte +0x04, head +0x08, size +0x0c), sizeof 0x10. The port holds a current std::list (No
// retail ABI); no other module allocates the class.
class COMMON_API CSphereIntruderChecker : public PhySys::CObjectCB  // retail: SphereIntruderChecker
{
public:
    // 06332470: the list's default constructor, then the vftable.
    CSphereIntruderChecker();
    // 063324a0: the list's copy constructor (a fresh head, every element appended in order).
    CSphereIntruderChecker(CSphereIntruderChecker const& other);
    // 06332610: the list's destructor (no vftable store; CObjectCB has no destructor).
    ~CSphereIntruderChecker();

    // 06332530: `if (&Intruders != &Other.Intruders) Intruders = Other.Intruders` (VC6
    // list::operator=: overwrite in place, erase the excess, append the rest).
    CSphereIntruderChecker& operator=(CSphereIntruderChecker const& other);

    // 06332660 (RET 0x10): clear the list, probe a sphere phantom of Radius at Center in system
    // SystemId with this as its listener, drop adjacent duplicates, copy the result into Out.
    // retail: check_sphere
    void CheckSphere(unsigned systemID, Vector const& center, float radius, std::list<CObject*>& out);

protected:
    // Retail: ?added@SphereIntruderChecker@@MAEXPAUCObject@@@Z / ?deleted@... (M = protected
    // virtual), CObjectCB's two slots.
    virtual void Added(CObject* object) override;  // retail: added
    virtual void Deleted(CObject* object) override;  // retail: deleted

private:
    std::list<CObject*> m_Intruders;  // +0x04
};
