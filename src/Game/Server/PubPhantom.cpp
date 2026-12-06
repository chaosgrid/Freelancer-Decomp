// The pub::Phantom exports (trigger volumes), the Server-side phantom record, and the pump that
// turns phantom enter and exit callbacks into controller events.
//
// Retail: Server.dll, namespace pub::Phantom.

#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Common/PathfindManager.h" // PathfindManager (pub::AI::SubmitState)
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "X86Math/X86Math.h"      // CI3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h" // PayloadServerSetDirective (pub::AI::SubmitDirective)
#include "SaveGame.h"   // SaveGame_Writer / ISave / Server_FLS1Transform
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>   // std::out_of_range (Server_VibeID_Free, FUN_06d15f90)
#include <vector>
#include <list>
#include <cwchar>      // wcslen / wcstombs / swprintf

// ===========================================================================
// pub::Phantom exports and the Server-side phantom record.
//
// Retail allocates one 0x28-byte record per phantom (operator new(0x28) at .text:06cfbea5
// / 06cfc07d) whose vtable .rdata:06d66b8c has exactly two slots, LAB_06cffed0 and
// LAB_06cfff30: it is a PhySys::CObjectCB, handed to PhySys::CreatePhantom as the
// PhantomParms+0x40 listener. The pub::Phantom handle IS that record. Layout:
//   +0x00 vtable          +0x04 std::list<unsigned> of ids that entered (alloc byte,
//   +0x08 head, +0x0c size)  +0x10 the same for ids that left (+0x14 head, +0x18 size)
//   +0x1c TypeMask (tested against CSimple::m_TypeBits)  +0x20 the PhySys phantom handle
//   +0x24 the system id.
// Every live record sits on the global std::list at .data:DAT_06d8d8f8 (size
// DAT_06d8d8fc), built by the static initializer LAB_06cffd20 and torn down by the atexit
// FUN_06cffd60 -- here a plain static std::list. .data:DAT_06d8d928 is set while
// FUN_06cffdc0 (Server_PumpPhantomEvents) dispatches; every pub::Phantom export returns
// -5 while it is set.
// ===========================================================================
// Types and helpers local to this file.
namespace {

class CServerPhantom : public PhySys::CObjectCB
{
public:
    // LAB_06cffed0 (vtable +0x00, RET 4): a CSimple (class & 3) whose m_TypeBits (+0xe0)
    // share a bit with TypeMask has its id (+0xb0) appended to Entered.
    void Added(CObject* obj) override;
    // LAB_06cfff30 (vtable +0x04): the same test, onto Left.
    void Deleted(CObject* obj) override;

    // PhySys::CreatePhantom (box or sphere) storing the PhySys handle in m_PhyHandle.
    void CreatePhysics(PhySys::PhantomParms const& parms, Vector const& size)
    {
        PhySys::CreatePhantom(parms, size, m_PhyHandle);
    }
    void CreatePhysics(PhySys::PhantomParms const& parms, float radius)
    {
        PhySys::CreatePhantom(parms, radius, m_PhyHandle);
    }
    void ClearEntered() { m_Entered.clear(); }
    void ClearLeft() { m_Left.clear(); }

    std::list<unsigned int> const& GetEntered() const { return m_Entered; }
    std::list<unsigned int> const& GetLeft() const { return m_Left; }
    void SetTypeMask(unsigned int value) { m_TypeMask = value; }
    void* GetPhyHandle() const { return m_PhyHandle; }
    unsigned int GetSystemID() const { return m_SystemID; }
    void SetSystemID(unsigned int value) { m_SystemID = value; }

private:
    std::list<unsigned int> m_Entered;  // +0x04 .. +0x0f
    std::list<unsigned int> m_Left;      // +0x10 .. +0x1b
    unsigned int m_TypeMask = 0;         // +0x1c
    void* m_PhyHandle = nullptr;         // +0x20
    unsigned int m_SystemID = 0;         // +0x24
    // FUN_06cfbd60 is the destructor (Left, then Entered: member destruction order).
};

void CServerPhantom::Added(CObject* obj)
{
    if (obj == nullptr) return;
    if (!IsObjectClass(obj, CObject::CLASS_SIMPLE)) return;
    if ((static_cast<CSimple*>(obj)->GetType() & m_TypeMask) == 0) return;
    m_Entered.push_back(static_cast<CSimple*>(obj)->GetID());
}

void CServerPhantom::Deleted(CObject* obj)
{
    if (obj == nullptr) return;
    if (!IsObjectClass(obj, CObject::CLASS_SIMPLE)) return;
    if ((static_cast<CSimple*>(obj)->GetType() & m_TypeMask) == 0) return;
    m_Left.push_back(static_cast<CSimple*>(obj)->GetID());
}

std::list<CServerPhantom*> g_Phantoms;   // .data:DAT_06d8d8f8 / DAT_06d8d8fc
bool g_PhantomPumpBusy = false;        // .data:DAT_06d8d928

// The linear search every export opens with (e.g. .text:06cfbce1).
std::list<CServerPhantom*>::iterator FindPhantom(void* handle)
{
    std::list<CServerPhantom*>::iterator it = g_Phantoms.begin();
    while (it != g_Phantoms.end() && *it != handle)
        ++it;
    return it;
}

} // namespace

// FUN_06cffdc0, called once per server physics tick from FUN_06d001d0. With the busy
// latch set, dispatches controller events 0x2d (enter) / 0x2e (exit) with a PhantomMessage
// for every queued id, emptying both lists.
void Server_PumpPhantomEvents()
{
    g_PhantomPumpBusy = true;
    for (std::list<CServerPhantom*>::iterator it = g_Phantoms.begin(); it != g_Phantoms.end(); ++it) {
        CServerPhantom* const ph = *it;
        for (std::list<unsigned int>::const_iterator id = ph->GetEntered().begin();
             id != ph->GetEntered().end(); ++id) {
            pub::Controller::PhantomMessage event;
            event.objectID = *id;
            event.phantom = ph;
            event.systemID = ph->GetSystemID();
            Server_ControllerDispatch(0, pub::Controller::Message::PHANTOM_ENTER, &event);
        }
        ph->ClearEntered();
        for (std::list<unsigned int>::const_iterator id = ph->GetLeft().begin();
             id != ph->GetLeft().end(); ++id) {
            pub::Controller::PhantomMessage event;
            event.objectID = *id;
            event.phantom = ph;
            event.systemID = ph->GetSystemID();
            Server_ControllerDispatch(0, pub::Controller::Message::PHANTOM_EXIT, &event);
        }
        ph->ClearLeft();
    }
    g_PhantomPumpBusy = false;
}

namespace pub {

// pub::Phantom exports -- the record, the global list and the event pump are above
// namespace pub::SpaceObj (Server_PumpPhantomEvents).
namespace Phantom {

// pub::Phantom::Create (box) -- retail .text:06cfbe20. Size components must be > 0 (NaN
// rejected). CreatePhantom's result is not tested. Deviation: PhantomParms bytes retail
// leaves unwritten (+0x07 .. +0x0f) are zeroed here.
SERVER_API int __cdecl Create(unsigned int systemID, const Vector& size, const Vector& pos,
                              const Matrix& orient, unsigned int typeMask, void*& outHandle) {
    if (g_PhantomPumpBusy) return -5;
    if (!(size.x > 0.0f)) return -4;
    if (!(size.y > 0.0f)) return -4;
    if (!(size.z > 0.0f)) return -4;
    if ((systemID & 0x3fffffff) == 0) return -4;

    CServerPhantom* const ph = new CServerPhantom();                       // operator new(0x28)
    PhySys::PhantomParms parms;
    memset(&parms, 0, sizeof(parms));
    parms.systemID = systemID;
    parms.physicalUnmoveable = 1;
    parms.resolveCompoundMindists = 0;
    parms.name[0] = 0;
    parms.position = pos;
    parms.orientation = orient;
    parms.listener = ph;
    ph->SetTypeMask(typeMask);
    ph->SetSystemID(systemID);
    ph->CreatePhysics(parms, size);
    outHandle = ph;
    g_Phantoms.push_back(ph);
    return 0;
}

// pub::Phantom::Create (sphere) -- retail .text:06cfc020. As the box version with an
// identity orientation; radius must be > 0 (NaN rejected).
SERVER_API int __cdecl Create(unsigned int systemID, float radius, const Vector& center,
                              unsigned int typeMask, void*& outHandle) {
    if (g_PhantomPumpBusy) return -5;
    if (!(radius > 0.0f)) return -4;
    if ((systemID & 0x3fffffff) == 0) return -4;

    CServerPhantom* const ph = new CServerPhantom();
    PhySys::PhantomParms parms;
    memset(&parms, 0, sizeof(parms));
    parms.systemID = systemID;
    parms.physicalUnmoveable = 1;
    parms.resolveCompoundMindists = 0;
    parms.name[0] = 0;
    parms.position = center;
    parms.orientation = Matrix(1.0f, 0.0f, 0.0f,
                               0.0f, 1.0f, 0.0f,
                               0.0f, 0.0f, 1.0f);
    parms.listener = ph;
    ph->SetTypeMask(typeMask);
    ph->SetSystemID(systemID);
    ph->CreatePhysics(parms, radius);
    outHandle = ph;
    g_Phantoms.push_back(ph);
    return 0;
}

// pub::Phantom::Destroy -- retail .text:06cfbcd0. A handle not on the global list -> -2.
SERVER_API int __cdecl Destroy(void* handle) {
    if (g_PhantomPumpBusy) return -5;
    std::list<CServerPhantom*>::iterator it = FindPhantom(handle);
    if (it == g_Phantoms.end()) return -2;
    PhySys::DestroyPhantom((*it)->GetPhyHandle());
    delete *it;                                                          // FUN_06cfbd60
    g_Phantoms.erase(it);
    return 0;
}

// pub::Phantom::SetActive -- retail .text:06cfbfd0.
SERVER_API int __cdecl SetActive(void* handle, bool active) {
    if (g_PhantomPumpBusy) return -5;
    std::list<CServerPhantom*>::iterator it = FindPhantom(handle);
    if (it == g_Phantoms.end()) return -2;
    PhySys::SetCollisionStatePhantom((*it)->GetPhyHandle(), active);
    return 0;
}

// pub::Phantom::Attach -- retail .text:06cfc1e0. A missing object is -2, a missing handle
// -3. The CObject is taken under the (& 1) test, not null-tested after.
SERVER_API int __cdecl Attach(const unsigned int& objID, void* handle) {
    if (g_PhantomPumpBusy) return -5;
    CSrvGameObject* const obj = Server_LookupLiveObject(objID);
    if (obj == nullptr) return -2;
    std::list<CServerPhantom*>::iterator it = FindPhantom(handle);
    if (it == g_Phantoms.end()) return -3;
    CObject* raw = obj->GetCObject();
    if (raw != nullptr && !IsObjectClass(raw, CObject::CLASS_OBJECT))
        raw = nullptr;
    if (PhySys::AttachPhantom(raw, (*it)->GetPhyHandle()) != 0) return -1;
    return 0;
}

// pub::Phantom::Detach -- retail .text:06cfc270.
SERVER_API int __cdecl Detach(void* handle) {
    if (g_PhantomPumpBusy) return -5;
    std::list<CServerPhantom*>::iterator it = FindPhantom(handle);
    if (it == g_Phantoms.end()) return -2;
    if (PhySys::DetachPhantom((*it)->GetPhyHandle()) != 0) return -1;
    return 0;
}

} // namespace Phantom

} // namespace pub
