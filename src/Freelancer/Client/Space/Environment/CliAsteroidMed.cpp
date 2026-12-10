// The asteroid field's cube map and the game object (CCliMedAsteroidGameobj) each live asteroid
// of a field cube gets on the client.
//
// The classes are declared in CliAsteroidMed.h.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#include "CliAsteroidMed.h"

#include "CliAsteroid.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Objects/ClientObjDB.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"

#include <cstdint>
#include <new>
#include <utility>

// Helpers local to this file.
namespace
{
    // CliAsteroid.cpp's FDUMP file argument.
    char const g_CliAsteroidSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp";

    static_assert(sizeof(CliAsteroidCubeMap) <= sizeof(CliAsteroid::m_CubeMapStorage),
                  "the cube map must fit the retail 0x14 bytes at FCliAsteroid+0x08");
    static_assert(alignof(CliAsteroidCubeMap) <= 8, "FCliAsteroid+0x08 is 8-aligned");
} // namespace

// ===========================================================================
// CCliMedAsteroidGameobj
// ===========================================================================

CCliMedAsteroidGameobj::CCliMedAsteroidGameobj()
    : CClientGameobj(ClientGameobjKind::MED_ASTEROID)
{
    // m_WatchListed is not written here; ApplyEvent stores the instant-kill byte into it
    // after PostCreateInit has already read it.
}

// Retail: 0x00524ec0
CCliMedAsteroidGameobj::~CCliMedAsteroidGameobj()
{
}

// Retail: 0x00524ee0
bool CCliMedAsteroidGameobj::Find(unsigned const& id)
{
    // The exe imports the reference overload of CObject::Find and passes the slot's own
    // reference argument through.
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    if (m_Object != nullptr)
        Advise(true);
    return m_Object != nullptr;
}

// Retail: 0x00524f20
void CCliMedAsteroidGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                                     void const* d)
{
    // The original also tests other's CBase, never null for a live object.
    if (m_WatchListed != 0 && other != nullptr && other->GetObject() != nullptr &&
        IsObjectClass(other->GetObject(), CObject::CLASS_SHIP))
    {
        Explode(&contact->Point);
        return;
    }
    CClientGameobj::OnSurfaceCollisionHit(contact, b, other, d);
}

// Retail: 0x00524f80
void CCliMedAsteroidGameobj::ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other,
                                     void const* d)
{
    if (m_WatchListed == 0)
    {
        CClientGameobj::ReportCollisionToServer(a, b, other, d);
        return;
    }

    if (other->GetID() == 0)
        return;

    // In multiplayer only an object the local player owns reports -- its CSimple's owner
    // player, or the player connection id when it is no CSimple.
    if (!SinglePlayer())
    {
        CObject* const otherObj = other->GetObject();
        unsigned owner = 0;
        if (otherObj != nullptr && IsObjectClass(otherObj, CObject::CLASS_SIMPLE))
            owner = static_cast<CSimple const*>(otherObj)->GetOwnerPlayer();
        else
            owner = GetPlayerConnectionID();
        if (owner != GetPlayerConnectionID())
            return;
    }

    // With the server connection shut down there is no one to tell. The original leaves
    // Pad_0x0a uninitialised; here it is zero.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return;
    SPBadLandsObjCollisionInfo info;
    info.BadLandsObjID = GetID();
    info.ObjectID = other->GetID();
    info.SubObjID = (unsigned short)reinterpret_cast<uintptr_t>(d);
    info.Pad_0x0a = 0;
    server->SPBadLandsObjCollision(info, GetPlayerConnectionID());
}

// Retail: 0x00525040
void CCliMedAsteroidGameobj::Explode(Vector const* pos)
{
    if (m_Actions.GetActionCount() != 0)
        return;

    if (m_ExplosionArch == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x7a5,
              "asteroid_mine told to explode but has no explosion archetype");
        return;
    }
    if (m_ExplosionArch->Process != Archetype::Explosion::PROCESS_NONE)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x79c,
              "Explosion process for asteroid should be set to none");
        return;
    }
    // The pointer itself, no stack copy (unlike DynamicAsteroid's Explode).
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    m_Actions.Add(CAction_Explode::Create(m_ExplosionArch, this, where));
}

unsigned short* CCliMedAsteroidGameobj::Slot1bc(unsigned short* out, unsigned a, unsigned b,
                                               unsigned c, unsigned d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return CliAsteroidSlot1BcBody(out);
}

// Retail: 0x005250f0
unsigned short* CliAsteroidSlot1BcBody(unsigned short* out)
{
    out[0] = 0;
    out[1] = 0xffff;
    return out;
}

// ===========================================================================
// The cube value
// ===========================================================================

CliAsteroidCube::CliAsteroidCube()
    : CubeID(0)
    , CubeSize(0xfa)
{
}

// Retail: 0x00524af0
CliAsteroidCube::~CliAsteroidCube()
{
    for (std::map<unsigned long, CCliMedAsteroidGameobj*>::iterator it = Asteroids.begin();
         it != Asteroids.end(); ++it)
    {
        it->second->MarkForRemoval(true);
    }
}

// Retail: 0x00524cb0
void CliAsteroidCube::ApplyEvent(CmnAsteroid::AsteroidMarker const* event)
{
    std::map<unsigned long, CCliMedAsteroidGameobj*>::iterator const it =
        Asteroids.find(event->AsteroidID);

    if (event->CubeActive)
    {
        if (it != Asteroids.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x72d,
                  "asteroid cube told to create asteroid that already exists");
            return;
        }
        CCliMedAsteroidGameobj* const med = new CCliMedAsteroidGameobj();
        Asteroids.insert(std::pair<unsigned long const, CCliMedAsteroidGameobj*>(
            event->AsteroidID, med));
        med->Find(event->ObjID);
        med->PostCreateInit();
        // The instant-kill byte is stored after PostCreateInit, as in the original.
        med->SetWatchListed(event->InstantKill ? 1 : 0);
        ClientObjDB_RegisterGameobj(med, false);
        return;
    }

    if (it == Asteroids.end())
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x739,
              "asteroid cube told to delete asteroid that does not exist");
        return;
    }
    it->second->MarkForRemoval(true);
    Asteroids.erase(it);
}

// ===========================================================================
// The field's cube map (CliAsteroid::m_CubeMapStorage)
// ===========================================================================

CliAsteroidCubeMap& CliAsteroid::CubeMap()
{
    return *reinterpret_cast<CliAsteroidCubeMap*>(m_CubeMapStorage);
}

// Retail: 0x005274a0
void CliAsteroid::CubeMapConstruct()
{
    new (m_CubeMapStorage) CliAsteroidCubeMap();
}

// Inline in the original's CliAsteroid destructor: the map's range erase over all pairs,
// then the head node freed.
void CliAsteroid::CubeMapDestruct()
{
    // Each pair's destructor runs ~CliAsteroidCube.
    CubeMap().~CliAsteroidCubeMap();
}
