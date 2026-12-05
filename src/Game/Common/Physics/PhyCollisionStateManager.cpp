// PhySys::PhyCollisionStateManager: tracks one object's collision state, which other objects
// are intruding on it, and turns collisions on or off to match.
//
// It listens to the object's phantom and to the Ipion mindist enter and leave events. The class
// is declared in PhySys.h.
//
// Retail: Common.dll, Common\PhyCollisionStateManager.cpp.

#include "PhySysInternal.h"
#include "Common/Hierarchy.h"
#include "Common/PhyCollisionStateManager.h"

using namespace CmnPhySys;

// Constants local to this file.
namespace
{
    // .rdata:0639b924
    const char g_PhyCollisionStateManagerSource[] = "E:\\FL\\Scratch\\Source\\Common\\PhyCollisionStateManager.cpp";
} // namespace

// ============================================================================
// PhySys::PhyCollisionStateManager
// ============================================================================

PhySys::CPhyCollisionStateManager::CPhyCollisionStateManager(CObject* object)
    : m_OwnerObject(object)
    , m_IntruderCount(0)
    , m_IntruderTime(0.0f)
    , m_CollisionType(0)
{
    // FUN_062814b0. The archetype is read through an
    // ICF-folded getter (CAsteroid::asteroidarch); Object is not tested.
    Archetype::CRootArchetype const* const arch = object->m_Archetype;
    if (arch != nullptr)
        m_CollisionType = (unsigned char)arch->m_PhantomPhysics;
}

// FUN_06280aa0: the padding is not copied.
PhySys::CPhyCollisionStateManager::CPhyCollisionStateManager(CPhyCollisionStateManager const& other)
    : m_OwnerObject(other.m_OwnerObject)
    , m_IntruderCount(other.m_IntruderCount)
    , m_IntruderTime(other.m_IntruderTime)
    , m_CollisionType(other.m_CollisionType)
{
}

PhySys::CPhyCollisionStateManager::~CPhyCollisionStateManager()
{
    // FUN_062814f0. The owner is not tested. A body with a phantom controller has this manager
    // removed from the phantom's listeners.
    IVP_Real_Object* const body = m_OwnerObject->m_BodyPtr;
    if (body == nullptr)
        return;
    IVP_Controller_Phantom* const phantom = body->controller_phantom;
    if (phantom == nullptr)
        return;
    phantom->remove_listener_phantom(this);
}

// FUN_06280ad0 (ICF-shared with CPhysControllerEquip::operator=): no self test, padding not
// copied.
PhySys::CPhyCollisionStateManager& PhySys::CPhyCollisionStateManager::operator=(
    CPhyCollisionStateManager const& other)
{
    m_OwnerObject = other.m_OwnerObject;
    m_IntruderCount = other.m_IntruderCount;
    m_IntruderTime = other.m_IntruderTime;
    m_CollisionType = other.m_CollisionType;
    return *this;
}

// FUN_06281510
void PhySys::CPhyCollisionStateManager::EnableCollisions(bool enable, bool immediate)
{
    IVP_Real_Object* const body = m_OwnerObject->m_BodyPtr;
    if (body == nullptr)
        return;

    // Collision detection is enabled exactly when the two location bits read 01.
    bool const wasEnabled = (body->flags & 0x300) == 0x100;

    if (!enable)
    {
        // Only an enabled body is switched off.
        if (wasEnabled)
        {
            body->enable_collision_detection(false);
            m_IntruderCount = 0;
            m_IntruderTime = 0.0f;
        }
        return;
    }

    // Neither immediate nor a phantom-physics archetype: the deferred path drops the collision
    // phantom and enables detection.
    if (!immediate && m_CollisionType == 0)
    {
        if (body->controller_phantom != nullptr)
        {
            body->convert_phantom_to_object();
            m_IntruderCount = 0;
            m_IntruderTime = 0.0f;
        }
        if (wasEnabled)
            return;
        // The body pointer is re-read here and below, as in retail.
        m_OwnerObject->m_BodyPtr->enable_collision_detection(true);
        return;
    }

    // Immediate (or phantom-physics) path; nothing to do when already enabled.
    if (wasEnabled)
        return;

    // Without a phantom one is built (client_data 1) and this manager becomes its listener.
    if (body->controller_phantom == nullptr)
    {
        IVP_Template_Phantom vpTemplatePhantom;
        vpTemplatePhantom.client_data = (void*)1;
        m_OwnerObject->m_BodyPtr->convert_to_phantom(&vpTemplatePhantom);
        IVP_Real_Object* const converted = m_OwnerObject->m_BodyPtr;
        converted->controller_phantom->add_listener_phantom(this);
    }

    m_OwnerObject->m_BodyPtr->enable_collision_detection(true);

    // With a phantom, a non-phantom archetype, detection enabled and nobody inside, the
    // phantom is turned back into an object at once (m_IntruderCount is already 0).
    IVP_Real_Object* const bodyAfter = m_OwnerObject->m_BodyPtr;
    if (bodyAfter == nullptr || bodyAfter->controller_phantom == nullptr)
        return;
    if (m_CollisionType != 0)
        return;
    if ((bodyAfter->flags & 0x300) != 0x100)
        return;
    if (m_IntruderCount != 0)
        return;
    bodyAfter->convert_phantom_to_object();
    m_IntruderTime = 0.0f;
}

bool PhySys::CPhyCollisionStateManager::GetDesiredCollisionState() const
{
    // FUN_06281630. The owner is not tested.
    IVP_Real_Object const* const body = m_OwnerObject->m_BodyPtr;
    if (body == nullptr)
        return false;
    return (body->flags & 0x300) == 0x100;
}

bool PhySys::CPhyCollisionStateManager::GetActualCollisionState() const
{
    // FUN_06281650: enabled and without a phantom controller.
    IVP_Real_Object const* const body = m_OwnerObject->m_BodyPtr;
    if (body == nullptr)
        return false;
    if ((body->flags & 0x300) != 0x100)
        return false;
    return body->controller_phantom == nullptr;
}

void PhySys::CPhyCollisionStateManager::Update(float dt)
{
    // FUN_06281680
    IVP_Real_Object* const body = m_OwnerObject->m_BodyPtr;
    if (body == nullptr)
        return;
    if (body->controller_phantom == nullptr)         // no phantom controller
        return;
    if (m_CollisionType != 0)
        return;
    if ((body->flags & 0x300) != 0x100)
        return;
    if (m_IntruderCount == 0)
    {
        body->convert_phantom_to_object();
        m_IntruderTime = 0.0f;
        return;
    }
    m_IntruderTime += dt;
}

// Helpers local to this file.
namespace
{
    // IVP_Mindist_Base slot 1, get_objects, as every callback below starts.
    void PhySys_GetMindistObjects(IVP_Mindist_Base* mindistBase, IVP_Real_Object* outPair[2])
    {
        mindistBase->get_objects(outPair);
    }

    // The shared selection: the pair member that is not the owner -- Pair[1] when
    // Pair[0]->client_data (+0xa4) is the owner, else Pair[0].
    IVP_Real_Object* PhySys_SelectOther(IVP_Real_Object* const pair[2], CObject const* owner)
    {
        return (owner == pair[0]->client_data) ? pair[1] : pair[0];
    }

    // The intruder filter both volume callbacks inline: an object without a client is
    // ignored; when the owner's body location byte (+0x78) is 9, an intruder whose own
    // (signed) location byte is 0x10 or 9 is ignored as well.
    bool PhySys_CountsAsIntruder(CObject const* owner, IVP_Real_Object const* other)
    {
        if (other->client_data == nullptr)
            return false;
        IVP_Real_Object const* const ownerBody = owner->m_BodyPtr;
        if ((uint8_t)ownerBody->flags != 9)
            return true;
        int8_t const otherLocation = (int8_t)other->flags;
        return otherLocation != 0x10 && otherLocation != 9;
    }
} // namespace

// FUN_062816e0
void PhySys::CPhyCollisionStateManager::mindist_entered_volume(IVP_Controller_Phantom* /*PhantomCtrl*/, IVP_Mindist_Base* mindistBase)
{
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    IVP_Real_Object* const other = PhySys_SelectOther(pair, m_OwnerObject);
    if (PhySys_CountsAsIntruder(m_OwnerObject, other))
        ++m_IntruderCount;
}

// FUN_06281740
void PhySys::CPhyCollisionStateManager::mindist_left_volume(IVP_Controller_Phantom* /*PhantomCtrl*/, IVP_Mindist_Base* mindistBase)
{
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    IVP_Real_Object* const other = PhySys_SelectOther(pair, m_OwnerObject);
    if (!PhySys_CountsAsIntruder(m_OwnerObject, other))
        return;
    // A negative count is reported (and kept).
    --m_IntruderCount;
    if ((int)m_IntruderCount < 0)
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PhyCollisionStateManagerSource, 0x11d,
              "Negative intruder count!");
}

void PhySys::CPhyCollisionStateManager::phantom_is_going_to_be_deleted_event(IVP_Controller_Phantom* phantomCtrl)
{
    // Empty; ICF-folded with CostumeDescriptions::warn (FUN_062ed730).
    (void)phantomCtrl;
}

IVP_Real_Object* PhySys::CPhyCollisionStateManager::GetOtherObject(IVP_Mindist_Base* mindistBase)
{
    // FUN_06281940
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    return PhySys_SelectOther(pair, m_OwnerObject);
}

CObject* PhySys::CPhyCollisionStateManager::MindistToCobject(IVP_Mindist_Base* mindistBase)
{
    // FUN_06281970: the non-owner member's client.
    IVP_Real_Object* pair[2];
    PhySys_GetMindistObjects(mindistBase, pair);
    return static_cast<CObject*>(PhySys_SelectOther(pair, m_OwnerObject)->client_data);
}

// FUN_062817c0
int PhySys::CPhyCollisionStateManager::GetIntrudingCobjs(bool root, CheapSet<CObject*, std::less<CObject*>>& out)
{
    // An IVP_VHash slot: {hash index, element}. IVP_VHash has no typed slot accessor; this is
    // the only view of its Elems array outside ivp_vhash.h.
    struct FVHashSlot
    {
        unsigned hashIndex;
        IVP_Mindist_Base* elem;
    };

    IVP_Real_Object* const body = m_OwnerObject->m_BodyPtr;
    if (body != nullptr)
    {
        IVP_Controller_Phantom* const phantom = body->controller_phantom;
        if (phantom != nullptr)
        {
            // SizeMm + 1 slots, the bound re-read on every pass.
            for (int slot = 0; slot < phantom->mindist_set.SizeMm + 1; ++slot)
            {
                IVP_Mindist_Base* const mindist = (reinterpret_cast<FVHashSlot*>(phantom->mindist_set.Elems))[slot].elem;
                if (mindist == nullptr)
                    continue;

                IVP_Real_Object* pair[2];
                PhySys_GetMindistObjects(mindist, pair);
                CObject* const client = static_cast<CObject*>(PhySys_SelectOther(pair, m_OwnerObject)->client_data);
                if (client == nullptr)
                    continue;

                // The root or the client itself, added unless present.
                if (root)
                    out.Insert(GetRoot(client));
                else
                    out.Insert(client);
            }
        }
    }

    return out.Num();
}

