// The asteroid field's cube map and the MedAsteroid game object each live asteroid of a field
// cube gets on the client.
//
// The classes are declared in CliAsteroidMed.h.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#include "CliAsteroidMed.h"

#include "CliAsteroid.h"
#include "Space/Effects/Action_Explode.h"   // Action_Explode (FUN_005361e0)
#include "Space/Objects/ClientObjDB.h"       // ClientObjDB_RegisterGameobj (FUN_00540c30)
#include "Server/Pub.h"
#include "Server/IServer.h"  // IServer::SPBadLandsObjCollision (slot 54)
#include "Server/IServerTypes.h"
#include "Common/CmnMisc.h"        // SinglePlayer
#include "DACOM/DACOM.h"              // FDUMP
#include "Space/PlayerSpawn.h"       // GetPlayerConnectionID (DAT_00673344)
#include "Network/ServerConnect.h"     // GetLocalServerInterface (DAT_0067ecd0)

#include <cstdint>
#include <new>
#include <utility>

// Helpers local to this file.
namespace
{
    // .rdata:005dc47c -- CliAsteroid.cpp's FDUMP file argument.
    char const g_CliAsteroidSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\CliAsteroid.cpp";

    static_assert(sizeof(CliAsteroidCubeMap) <= sizeof(CliAsteroid::m_CubeMapStorage),
                  "the cube map must fit the retail 0x14 bytes at FCliAsteroid+0x08");
    static_assert(alignof(CliAsteroidCubeMap) <= 8, "FCliAsteroid+0x08 is 8-aligned");
} // namespace

// ===========================================================================
// MedAsteroid
// ===========================================================================

CCliMedAsteroidGameobj::CCliMedAsteroidGameobj()
    : CClientGameobj(ClientGameobjKind::MED_ASTEROID)
{
    // bWatchListed (+0xa8) is not written here; ApplyEvent stores the instant-kill byte into it
    // after PostCreateInit (slot 92) has already read it.
}

CCliMedAsteroidGameobj::~CCliMedAsteroidGameobj()
{
}

bool CCliMedAsteroidGameobj::Find(unsigned const& id)
{
    // The exe imports the reference overload of CObject::Find and passes the slot's own
    // reference argument through.
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    if (m_Object != nullptr)
        Advise(true);
    return m_Object != nullptr;
}

void CCliMedAsteroidGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                                     void const* d)
{
    // Retail also tests Other's CBase (+0xc), never null for a live Other. class & 0x503 is a
    // CShip.
    if (m_WatchListed != 0 && other != nullptr && other->GetObject() != nullptr &&
        IsObjectClass(other->GetObject(), CObject::CLASS_SHIP))
    {
        Explode(&contact->point);
        return;
    }
    // Retail tail-jumps to GameObject's FUN_00539cd0.
    CClientGameobj::OnSurfaceCollisionHit(contact, b, other, d);
}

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

    // In multiplayer only an Other the local player owns reports -- its class & 3 object's
    // OwnerPlayer (+0xb4), or the player connection id (FUN_0054bb00) when the narrow fails.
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

    // No null test of the server interface. Retail leaves the word at +0x0a as the stack held
    // it; the port zeroes it.
    SPBadLandsObjCollisionInfo info;
    info.badLandsObjID = GetID();
    info.objectID = other->GetID();
    info.subObjID = (unsigned short)reinterpret_cast<uintptr_t>(d);
    info.Pad_0x0a = 0;
    GetLocalServerInterface()
        ->SPBadLandsObjCollision(info, GetPlayerConnectionID());
}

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
    if (m_ExplosionArch->m_Process != Archetype::Explosion::PROCESS_NONE)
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
    : m_CubeID(0)
    , m_CubeSize(0xfa)
{
}

CliAsteroidCube::~CliAsteroidCube()
{
    for (std::map<unsigned long, CCliMedAsteroidGameobj*>::iterator it = m_Asteroids.begin();
         it != m_Asteroids.end(); ++it)
    {
        it->second->MarkForRemoval(true);
    }
}

void CliAsteroidCube::ApplyEvent(CmnAsteroid::AsteroidMarker const* event)
{
    std::map<unsigned long, CCliMedAsteroidGameobj*>::iterator const it =
        m_Asteroids.find(event->asteroidID);

    if (event->cubeActive) // +0x0c
    {
        if (it != m_Asteroids.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x72d,
                  "asteroid cube told to create asteroid that already exists");
            return;
        }
        CCliMedAsteroidGameobj* const med = new CCliMedAsteroidGameobj();
        m_Asteroids.insert(std::pair<unsigned long const, CCliMedAsteroidGameobj*>(
            event->asteroidID, med));
        med->Find(event->objID);
        med->PostCreateInit();
        // The instant-kill byte is stored after PostCreateInit, as retail.
        med->SetWatchListed(event->instantKill ? 1 : 0);
        ClientObjDB_RegisterGameobj(med, false);
        return;
    }

    if (it == m_Asteroids.end())
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CliAsteroidSourceFile, 0x739,
              "asteroid cube told to delete asteroid that does not exist");
        return;
    }
    it->second->MarkForRemoval(true);
    m_Asteroids.erase(it);
}

// ===========================================================================
// The field's cube map (FCliAsteroid +0x08)
// ===========================================================================

CliAsteroidCubeMap& CliAsteroid::CubeMap()
{
    return *reinterpret_cast<CliAsteroidCubeMap*>(m_CubeMapStorage);
}

void CliAsteroid::CubeMapConstruct()
{
    // Retail's allocator bytes (+0x08, +0x09), the byte at +0x14 and the head node -- one
    // std::map here.
    new (m_CubeMapStorage) CliAsteroidCubeMap();
}

void CliAsteroid::CubeMapDestruct()
{
    // Each pair's destructor (FUN_00522480) runs the value's FUN_00524af0.
    CubeMap().~CliAsteroidCubeMap();
}
