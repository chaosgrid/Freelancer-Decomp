// CObjectList, the object list CStarSystem keeps per object kind: counting, the sphere
// search, the lookup by id and the per-step update of the list's objects.
//
// Retail: Server.dll, class ObjectList.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"

// Counts the objects whose type bits intersect mask. Every CStarSystem caller passes
// 0xffffffff, so in practice it counts the nodes with any type bit. node->Data is not
// null-tested.
// Retail: 0x06cf5130
unsigned int CObjectList::CountType(unsigned int mask) const
{
    unsigned int count = 0;
    for (MetaNode<CSrvGameObject>* node = m_Head; node != nullptr; node = node->Next) {
        if ((mask & node->Data->GetTypeBits()) != 0)
            ++count;
    }
    return count;
}

// Collects the ids of the matching objects within radius of pos. A negative radius takes
// every matching object without a distance test. The squared radius is rounded to float;
// the distance (dx*dx + dz*dz) + dy*dy stays in double (extended precision on the x87).
// Retail: 0x06cf5020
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
        node = (node == nullptr) ? m_Head : node->Next;
        if (node == nullptr)
            break;

        CSrvGameObject* const wrapper = node->Data;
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

// The first node whose GetID() matches, or null.
// Retail: 0x06cf4f00
MetaNode<CSrvGameObject>* CObjectList::FindByID(unsigned int id) const
{
    MetaNode<CSrvGameObject>* node = nullptr;
    for (;;) {
        node = (node == nullptr) ? m_Head : node->Next;
        if (node == nullptr)
            break;
        if (node->Data->GetID() == id)
            break;
    }
    return node;
}

// Updates every object; one whose Update answers false is unlinked and appended to
// deferred. No null test on Data.
// Retail: 0x06cf4f40
void CObjectList::Tick(float dt, CObjectList* deferred)
{
    SystemListNode* node = nullptr;
    while (Traverse(node, true))
    {
        if (node->Data->Update(dt))
            continue;
        CSrvGameObject* const data = node->Data;
        Remove(node);
        deferred->Append(data);
    }
}
