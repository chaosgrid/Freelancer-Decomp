// The two phantom listeners of Common.dll's physics layer: PhySys::CPhyCollisionStateManager,
// which switches an object's collisions on and off as intruders enter and leave its phantom, and
// CSphereIntruderChecker, which collects the objects a probe sphere touches.
//
// Retail: Common.dll, PhySys::PhyCollisionStateManager and SphereIntruderChecker.

#pragma once

#include "Exports.h"

#include "Common/PhySys.h"
#include "IVP/ivp_phantom.h"
#include "Common/CheapSet.h"
#include "Math/Math3D.h"

#include <list>

struct CObject;

// IVP classes that the exported CPhyCollisionStateManager functions spell at global scope.
// IVP_Controller_Phantom comes from IVP/ivp_phantom.h and IVP_Real_Object from PhySys.h; only the
// name of IVP_Mindist_Base is needed here (src/ThirdParty/IVP/ivp_collision/ivp_mindist.h defines it).
class IVP_Mindist_Base;

namespace PhySys
{
    // ---- CPhyCollisionStateManager ----
    // Manages per-object collision enable/disable via IVP mindist callbacks. BuildIVPSphere
    // creates it. Only the three IVP_Listener_Phantom functions are virtual; the destructor is
    // not.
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
        // The CObjects (or, with root, their roots) behind
        // every mindist inside this object's phantom, added to out; returns out's count.
        // retail: get_intruding_cobjs
        int GetIntrudingCobjs(bool root, CheapSet<CObject*, std::less<CObject*>>& out);

        // The IVP_Listener_Phantom overrides.
        void mindist_entered_volume(IVP_Controller_Phantom* phantomCtrl, IVP_Mindist_Base* mindistBase) override;
        void mindist_left_volume(IVP_Controller_Phantom* phantomCtrl, IVP_Mindist_Base* mindistBase) override;
        void phantom_is_going_to_be_deleted_event(IVP_Controller_Phantom* phantomCtrl) override;

    protected:
        IVP_Real_Object* GetOtherObject(IVP_Mindist_Base* mindistBase);  // retail: get_other_object
        CObject* MindistToCobject(IVP_Mindist_Base* mindistBase);  // retail: mindist_to_cobject

    private:
        CObject* m_OwnerObject;
        unsigned m_IntruderCount;       // phantom intruders inside
        // A time, not a count: Update() adds dt to it while m_IntruderCount != 0, and it is set
        // to 0 when the phantom is torn down.
        float m_IntruderTime;
        unsigned char m_CollisionType;  // the archetype's PhantomPhysics
    };
#pragma warning(pop)
}

// ---- CSphereIntruderChecker ----
// A phantom listener that collects the CObjects a probe sphere touches. Its only base is
// PhySys::CObjectCB. The port holds a current std::list; no other module allocates the class.
class COMMON_API CSphereIntruderChecker : public PhySys::CObjectCB  // retail: SphereIntruderChecker
{
public:
    // The list's default constructor.
    CSphereIntruderChecker();
    // The list's copy constructor (a fresh head, every element appended in order).
    CSphereIntruderChecker(CSphereIntruderChecker const& other);
    // The list's destructor (CObjectCB has no destructor).
    ~CSphereIntruderChecker();

    // `if (&m_Intruders != &other.m_Intruders) m_Intruders = other.m_Intruders` (the list
    // assignment: overwrite in place, erase the excess, append the rest).
    CSphereIntruderChecker& operator=(CSphereIntruderChecker const& other);

    // Clear the list, probe a sphere phantom of radius at center in system
    // systemID with this as its listener, drop adjacent duplicates, copy the result into out.
    // retail: check_sphere
    void CheckSphere(unsigned systemID, Vector const& center, float radius, std::list<CObject*>& out);

protected:
    // CObjectCB's two callbacks, protected as in the original.
    virtual void Added(CObject* object) override;  // retail: added
    virtual void Deleted(CObject* object) override;  // retail: deleted

private:
    std::list<CObject*> m_Intruders;
};
