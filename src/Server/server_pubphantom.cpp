// The pub::Phantom exports (trigger volumes), the Server-side phantom record, and the pump that
// turns phantom enter and exit callbacks into controller events.
//
// Retail: Server.dll, namespace pub::Phantom.

#include "../include/server_pub.h"
#include "../include/common_pathfind.h" // PathfindManager (pub::AI::SubmitState)
#include "../include/common_id.h"
#include "../include/common_goods.h"
#include "../include/common_universe.h"
#include "../include/common_archetype.h"
#include "../include/common_reputation.h"
#include "../include/common_iface.h"
#include "../include/common_cobjdb.h"
#include "../include/common_csys.h"
#include "../include/common_cobject.h"
#include "../include/server_playerdata.h"
#include "../include/server_exports.h"
#include "../include/server_basedb.h"
#include "../include/server_cobject.h"
#include "../include/common_physys.h"
#include "../include/server_gameobject.h"
#include "../include/server_sysdb.h"
#include "../include/common_misc.h"
#include "../include/common_net.h"      // IsMPServer (AdjustCash's gate)
#include "../include/common_newchar.h"   // RtcSlider::get_slider (pub::GF::GetRtcPerformanceSlider)
#include "../include/x86math.h"      // I3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "../include/server_createinfo.h" // Server_Acquire3DMathEngine (FUN_06d5ff70)
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // FPayloadServerSetDirective (pub::AI::SubmitDirective)
#include "../include/server_savefile.h"   // SaveGame_Writer / ISave / Server_FLS1Transform
#include "../include/common_casteroid.h"
#include "server_internal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>     // std::memcpy (SpaceObj::Create EquipIdMaker seed)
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
//   +0x1c TypeMask (tested against CSimple::TypeBits)  +0x20 the PhySys phantom handle
//   +0x24 the system id.
// Every live record sits on the global std::list at .data:DAT_06d8d8f8 (size
// DAT_06d8d8fc), built by the static initializer LAB_06cffd20 and torn down by the atexit
// FUN_06cffd60 -- here a plain static std::list. .data:DAT_06d8d928 is set while
// FUN_06cffdc0 (Server_PumpPhantomEvents) dispatches; every pub::Phantom export returns
// -5 while it is set.
// ===========================================================================
namespace {

class ServerPhantom : public PhySys::CObjectCB
{
public:
    // LAB_06cffed0 (vtable +0x00, RET 4): a CSimple (class & 3) whose TypeBits (+0xe0)
    // share a bit with TypeMask has its id (+0xb0) appended to Entered.
    void added(CObject* Obj) override;
    // LAB_06cfff30 (vtable +0x04): the same test, onto Left.
    void deleted(CObject* Obj) override;

    std::list<unsigned int> Entered;   // +0x04 .. +0x0f
    std::list<unsigned int> Left;      // +0x10 .. +0x1b
    unsigned int TypeMask = 0;         // +0x1c
    void* PhyHandle = nullptr;         // +0x20
    unsigned int SystemId = 0;         // +0x24
    // FUN_06cfbd60 is the destructor (Left, then Entered: member destruction order).
};

void ServerPhantom::added(CObject* Obj)
{
    if (Obj == nullptr) return;
    if ((static_cast<unsigned int>(Obj->ObjectClass) & CObject::ClassSimple) != CObject::ClassSimple) return;
    if ((static_cast<CSimple*>(Obj)->TypeBits & TypeMask) == 0) return;
    Entered.push_back(static_cast<CSimple*>(Obj)->Id);
}

void ServerPhantom::deleted(CObject* Obj)
{
    if (Obj == nullptr) return;
    if ((static_cast<unsigned int>(Obj->ObjectClass) & CObject::ClassSimple) != CObject::ClassSimple) return;
    if ((static_cast<CSimple*>(Obj)->TypeBits & TypeMask) == 0) return;
    Left.push_back(static_cast<CSimple*>(Obj)->Id);
}

std::list<ServerPhantom*> GPhantoms;   // .data:DAT_06d8d8f8 / DAT_06d8d8fc
bool GbPhantomPumpBusy = false;        // .data:DAT_06d8d928

// The linear search every export opens with (e.g. .text:06cfbce1).
std::list<ServerPhantom*>::iterator FindPhantom(void* Handle)
{
    std::list<ServerPhantom*>::iterator It = GPhantoms.begin();
    while (It != GPhantoms.end() && *It != Handle)
        ++It;
    return It;
}

} // namespace

// FUN_06cffdc0, called once per server physics tick from FUN_06d001d0. With the busy
// latch set, dispatches controller events 0x2d (enter) / 0x2e (exit) with
// {id, phantom, SystemId} for every queued id, emptying both lists.
void Server_PumpPhantomEvents()
{
    GbPhantomPumpBusy = true;
    for (std::list<ServerPhantom*>::iterator It = GPhantoms.begin(); It != GPhantoms.end(); ++It) {
        ServerPhantom* const Ph = *It;
        for (std::list<unsigned int>::iterator Id = Ph->Entered.begin();
             Id != Ph->Entered.end(); ++Id) {
            unsigned int Event[3];
            Event[0] = *Id;
            Event[1] = static_cast<unsigned int>(reinterpret_cast<uintptr_t>(Ph));
            Event[2] = Ph->SystemId;
            Server_ControllerDispatch(0, pub::Controller::EMessage::PhantomEnter, Event);
        }
        Ph->Entered.clear();
        for (std::list<unsigned int>::iterator Id = Ph->Left.begin();
             Id != Ph->Left.end(); ++Id) {
            unsigned int Event[3];
            Event[0] = *Id;
            Event[1] = static_cast<unsigned int>(reinterpret_cast<uintptr_t>(Ph));
            Event[2] = Ph->SystemId;
            Server_ControllerDispatch(0, pub::Controller::EMessage::PhantomExit, Event);
        }
        Ph->Left.clear();
    }
    GbPhantomPumpBusy = false;
}

namespace pub {

// pub::Phantom exports -- the record, the global list and the event pump are above
// namespace pub::SpaceObj (Server_PumpPhantomEvents).
namespace Phantom {

// pub::Phantom::Create (box) -- retail .text:06cfbe20. Size components must be > 0 (NaN
// rejected). CreatePhantom's result is not tested. Deviation: PhantomParms bytes retail
// leaves unwritten (+0x07 .. +0x0f) are zeroed here.
SERVER_API int __cdecl Create(unsigned int SystemId, const Vector& Size, const Vector& Pos,
                              const Matrix& Orient, unsigned int TypeMask, void*& OutHandle) {
    if (GbPhantomPumpBusy) return -5;
    if (!(Size.x > 0.0f)) return -4;
    if (!(Size.y > 0.0f)) return -4;
    if (!(Size.z > 0.0f)) return -4;
    if ((SystemId & 0x3fffffffu) == 0) return -4;

    ServerPhantom* const Ph = new ServerPhantom();                       // operator new(0x28)
    PhySys::PhantomParms Parms;
    memset(&Parms, 0, sizeof(Parms));
    Parms.SystemId = SystemId;
    Parms.bPhysicalUnmoveable = 1;
    Parms.bResolveCompoundMindists = 0;
    Parms.Name[0] = 0;
    Parms.Position = Pos;
    Parms.Orientation = Orient;
    Parms.Listener = Ph;
    Ph->TypeMask = TypeMask;
    Ph->SystemId = SystemId;
    PhySys::CreatePhantom(Parms, Size, Ph->PhyHandle);
    OutHandle = Ph;
    GPhantoms.push_back(Ph);
    return 0;
}

// pub::Phantom::Create (sphere) -- retail .text:06cfc020. As the box version with an
// identity orientation; radius must be > 0 (NaN rejected).
SERVER_API int __cdecl Create(unsigned int SystemId, float Radius, const Vector& Center,
                              unsigned int TypeMask, void*& OutHandle) {
    if (GbPhantomPumpBusy) return -5;
    if (!(Radius > 0.0f)) return -4;
    if ((SystemId & 0x3fffffffu) == 0) return -4;

    ServerPhantom* const Ph = new ServerPhantom();
    PhySys::PhantomParms Parms;
    memset(&Parms, 0, sizeof(Parms));
    Parms.SystemId = SystemId;
    Parms.bPhysicalUnmoveable = 1;
    Parms.bResolveCompoundMindists = 0;
    Parms.Name[0] = 0;
    Parms.Position = Center;
    Parms.Orientation = Matrix(1.0f, 0.0f, 0.0f,
                               0.0f, 1.0f, 0.0f,
                               0.0f, 0.0f, 1.0f);
    Parms.Listener = Ph;
    Ph->TypeMask = TypeMask;
    Ph->SystemId = SystemId;
    PhySys::CreatePhantom(Parms, Radius, Ph->PhyHandle);
    OutHandle = Ph;
    GPhantoms.push_back(Ph);
    return 0;
}

// pub::Phantom::Destroy -- retail .text:06cfbcd0. A handle not on the global list -> -2.
SERVER_API int __cdecl Destroy(void* Handle) {
    if (GbPhantomPumpBusy) return -5;
    std::list<ServerPhantom*>::iterator It = FindPhantom(Handle);
    if (It == GPhantoms.end()) return -2;
    PhySys::DestroyPhantom((*It)->PhyHandle);
    delete *It;                                                          // FUN_06cfbd60
    GPhantoms.erase(It);
    return 0;
}

// pub::Phantom::SetActive -- retail .text:06cfbfd0.
SERVER_API int __cdecl SetActive(void* Handle, bool bActive) {
    if (GbPhantomPumpBusy) return -5;
    std::list<ServerPhantom*>::iterator It = FindPhantom(Handle);
    if (It == GPhantoms.end()) return -2;
    PhySys::SetCollisionStatePhantom((*It)->PhyHandle, bActive);
    return 0;
}

// pub::Phantom::Attach -- retail .text:06cfc1e0. A missing object is -2, a missing handle
// -3. The CObject is taken under the (& 1) test, not null-tested after.
SERVER_API int __cdecl Attach(const unsigned int& ObjId, void* Handle) {
    if (GbPhantomPumpBusy) return -5;
    GameObject* const Obj = Server_LookupLiveObject(ObjId);
    if (Obj == nullptr) return -2;
    std::list<ServerPhantom*>::iterator It = FindPhantom(Handle);
    if (It == GPhantoms.end()) return -3;
    CObject* Raw = Obj->Object;
    if (Raw != nullptr && (static_cast<unsigned int>(Raw->ObjectClass) & CObject::ClassObject) != CObject::ClassObject)
        Raw = nullptr;
    if (PhySys::AttachPhantom(Raw, (*It)->PhyHandle) != 0) return -1;
    return 0;
}

// pub::Phantom::Detach -- retail .text:06cfc270.
SERVER_API int __cdecl Detach(void* Handle) {
    if (GbPhantomPumpBusy) return -5;
    std::list<ServerPhantom*>::iterator It = FindPhantom(Handle);
    if (It == GPhantoms.end()) return -2;
    if (PhySys::DetachPhantom((*It)->PhyHandle) != 0) return -1;
    return 0;
}

} // namespace Phantom

} // namespace pub
