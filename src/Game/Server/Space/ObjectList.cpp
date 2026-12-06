// ObjectList, the object list StarSystem keeps per object kind: counting, the sphere search,
// the lookup by id and the per-step update of the list's objects.
//
// Retail: Server.dll, class ObjectList (06cf4f00..06cf5169).

#include "SrvGameObject.h"
#include "Server/StarSystem.h"

// ObjectList::CountType -- FUN_06cf5130: the objects whose type bits intersect Mask (not a
// size read, not an equality test). Every StarSystem caller passes 0xffffffff, so in
// practice it counts nodes with ANY type bit. node->Data is dereferenced unguarded.
unsigned int CObjectList::CountType(unsigned int mask) const
{
    unsigned int count = 0;
    for (MetaNode<CSrvGameObject>* node = m_Head; node != nullptr; node = node->next) {
        if ((mask & node->data->GetTypeBits()) != 0)
            ++count;
    }
    return count;
}

// ObjectList::CollectInSphere -- FUN_06cf5020. A negative radius takes every matching
// object without a distance test. x87: the squared radius is stored as a float, the
// distance (dx*dx + dz*dz) + dy*dy stays at extended precision.
unsigned int CObjectList::CollectInSphere(unsigned int* outIDs, unsigned int maxCount,
                                           Vector const* pos, float radius,
                                           unsigned int typeMask) const
{
    float const radiusSq = (float)((double)radius * (double)radius);
    unsigned int count = 0;
    if (maxCount == 0)
        return 0;

    MetaNode<CSrvGameObject>* node = nullptr;
    do
    {
        node = (node == nullptr) ? m_Head : node->next;
        if (node == nullptr)
            break;

        CSrvGameObject* const wrapper = node->data;
        if (wrapper == nullptr)
            continue;
        CObject* const raw = wrapper->GetCObject();
        if (raw == nullptr || !IsObjectClass(raw, CObject::CLASS_SIMPLE))
            continue;
        CSimple* const simple = static_cast<CSimple*>(raw);
        if ((simple->GetType() & typeMask) == 0)
            continue;
        if ((typeMask & OBJ_SHIP_MASK) != 0 && wrapper->IsDestroyed())
            continue;

        if ((double)radius < 0.0)
        {
            outIDs[count] = simple->GetID();
            ++count;
            continue;
        }

        double const dx = (double)pos->x - (double)simple->GetPosition().x;
        double const dy = (double)pos->y - (double)simple->GetPosition().y;
        double const dz = (double)pos->z - (double)simple->GetPosition().z;
        double const distSq = (dx * dx + dz * dz) + dy * dy;
        if (distSq <= (double)radiusSq)
        {
            outIDs[count] = simple->GetID();
            ++count;
        }
    } while (count < maxCount);
    return count;
}

// ObjectList::find_by_id -- FUN_06cf4f00: the first node whose get_id() matches, or null.
MetaNode<CSrvGameObject>* CObjectList::FindByID(unsigned int id) const
{
    MetaNode<CSrvGameObject>* node = nullptr;
    for (;;) {
        node = (node == nullptr) ? m_Head : node->next;
        if (node == nullptr)
            break;
        if (node->data->GetID() == id)
            break;
    }
    return node;
}

// ===========================================================================
// FUN_06cf4f40 (thiscall on the list) -- update every object (vt+0x16c); one that
// answers false is unlinked (MetaList::remove inlined) and appended to Deferred
// (FUN_06d11850 is Deferred's AllocNode). No null test on Data.
// ===========================================================================
void CObjectList::Tick(float dt, CObjectList* deferred)
{
    SystemListNode* node = nullptr;
    while (Traverse(node, true))
    {
        if (node->data->Update(dt))
            continue;
        CSrvGameObject* const data = node->data;
        Remove(node);
        deferred->Append(data);
    }
}
