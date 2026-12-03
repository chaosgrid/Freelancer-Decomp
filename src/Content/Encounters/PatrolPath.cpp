// Implementation of the zone path class declared in PatrolPath.h: building the polyline and
// the queries over it.
//
// The STL instantiations of the retail run (06f38120..06f38cf0) are the std containers used
// here.
//
// Retail: Content.dll, the COMDAT run at the head of TU45 (06f37110-06f38e00).

#include "PatrolPath.h"

#include "Core/ContentInternal.h"    // SubtractVectors (FUN_06eeaee0)
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Server/Pub.h"

namespace
{
    // FUN_06f0bb80 (cdecl): Out = A + B, each component stored as a float.
    Vector AddVectors(Vector const& a, Vector const& b)
    {
        Vector result;
        result.z = a.z + b.z;
        result.y = a.y + b.y;
        result.x = a.x + b.x;
        return result;
    }

    // FUN_06f37d00 (cdecl): Out = V * (1.0f / Divisor). Retail stores the rounded reciprocal
    // but keeps the unrounded one on the x87 stack: z is scaled by the unrounded value, y and
    // x by the reloaded float.
    Vector DivideVector(Vector const& v, float divisor)
    {
        double const exactReciprocal = 1.0 / (double)divisor;
        float const reciprocal = (float)exactReciprocal;
        Vector result;
        result.z = (float)(exactReciprocal * v.z);
        result.y = (float)((double)reciprocal * v.y);
        result.x = (float)((double)reciprocal * v.x);
        return result;
    }

    // Squared length summed x, z, y (retail x87 order in FUN_06f37110).
    double LengthSquaredXZY(Vector const& v)
    {
        return (double)v.x * v.x + (double)v.z * v.z
             + (double)v.y * v.y;
    }

    // Linear find of the entry with ObjectId (FUN_06f38120, also inlined).
    std::vector<PatrolPathObject>::iterator FindPathObject(std::vector<PatrolPathObject>* objects,
                                                            unsigned int objectID)
    {
        std::vector<PatrolPathObject>::iterator it = objects->begin();
        while (it != objects->end() && it->objectID != objectID)
            ++it;
        return it;
    }

    // FUN_06eb5f30 != end.
    bool ContainsIndex(std::vector<int> const& indices, int value)
    {
        for (std::vector<int>::const_iterator it = indices.begin(); it != indices.end(); ++it)
        {
            if (*it == value)
                return true;
        }
        return false;
    }
}

// FUN_06f37110.
PatrolPath::PatrolPath(ZonePathLabel* const* first, ZonePathLabel* const* last,
                         CSystemInfo* inSystem)
{
    m_System = inSystem;
    m_Loop = false;
    m_Label.m_ID = (*first)->label.m_ID;
    m_Usage = (*first)->usage;
    m_MissionEligible = (*first)->missionEligible;

    // The number of path indices over the whole label range.
    int indexCount = 0;
    for (ZonePathLabel* it = *first; it != *last; ++it)
        indexCount += (int)it->indices.size();

    // The labels in path-index order; each gets its zone's two ends. A label listing several
    // indices is taken once per index. Retail does not stop at a missing index: the scan
    // ends on *Last and that record is used (06f37281).
    std::vector<ZonePathLabel*> steps;
    for (int index = 1; index <= indexCount; ++index)
    {
        ZonePathLabel* step = *first;
        while (step != *last && !ContainsIndex(step->indices, index))
            ++step;
        SystemZone* zone = m_System->FindZone(step->zoneID);                   // FUN_06f72cb0
        zone->GetPathEnds(&step->start, &step->end);                        // FUN_06fa7ff0
        steps.insert(steps.end(), step);                                     // FUN_06eb5770
    }

    // One step -> its two ends.
    if (steps.begin() + 1 == steps.end())
    {
        ZonePathLabel* step = steps.front();
        m_Loop = false;
        m_Points.insert(m_Points.end(), 1, step->start);                         // FUN_06f6f3e0
        m_Points.insert(m_Points.end(), 1, step->end);
    }
    else
    {
        // Which end of the first step lies nearer the second step's segment: the start
        // distance is rounded to float, the end distance is not; start only when less.
        ZonePathLabel* firstStep = steps[0];
        ZonePathLabel* secondStep = steps[1];
        Vector startClosest;
        Vector endClosest;
        float const startDistance = (float)DistanceSquaredToSegment(
            &firstStep->start, &secondStep->start, &secondStep->end, &startClosest);
        double const endDistance = DistanceSquaredToSegment(
            &firstStep->end, &secondStep->start, &secondStep->end, &endClosest);
        Vector const nearObject = ((double)startDistance < endDistance)
            ? firstStep->start : firstStep->end;

        // Near equals Start when every squared component difference is at most 1 (greater
        // or unordered fails). The far end is the first point; Current is the near end, not
        // yet added.
        double const deltaX = (double)nearObject.x - firstStep->start.x;
        double const deltaY = (double)nearObject.y - firstStep->start.y;
        double const deltaZ = (double)nearObject.z - firstStep->start.z;
        Vector current;
        if (deltaX * deltaX <= 1.0 && deltaY * deltaY <= 1.0 && deltaZ * deltaZ <= 1.0)
        {
            m_Points.insert(m_Points.end(), firstStep->end);                    // FUN_06f38170
            current = firstStep->start;
        }
        else
        {
            m_Points.insert(m_Points.end(), firstStep->start);                  // FUN_06f38170
            current = firstStep->end;
        }

        // Every further step adds the midpoint between Current and its nearer end; its other
        // end becomes Current. The start is taken only when strictly nearer.
        for (std::vector<ZonePathLabel*>::iterator it = steps.begin() + 1; it != steps.end(); ++it)
        {
            ZonePathLabel* step = *it;
            Vector const toStart = SubtractVectors(current, step->start);
            Vector const toEnd = SubtractVectors(current, step->end);
            Vector joint;
            if (LengthSquaredXZY(toEnd) > LengthSquaredXZY(toStart))
            {
                joint = DivideVector(AddVectors(current, step->start), 2.0f);
                current = step->end;
            }
            else
            {
                joint = DivideVector(AddVectors(current, step->end), 2.0f);
                current = step->start;
            }
            m_Points.insert(m_Points.end(), 1, joint);                           // FUN_06f6f3e0
        }

        // A path whose last end lies within 5000 of its first point (DAT_06fb95d0 = 25e6,
        // only less passes) is a loop; both ends become their midpoint (float adds, then
        // * 0.5f DAT_06fb605c). The difference is inlined here (float stores z, y, x), not a
        // call of SubtractVectors.
        Vector gap;
        gap.z = m_Points.front().z - current.z;
        gap.y = m_Points.front().y - current.y;
        gap.x = m_Points.front().x - current.x;
        if (LengthSquaredXZY(gap) < 25000000.0)
        {
            m_Loop = true;
            Vector const sum = AddVectors(current, m_Points.front());
            Vector middle;
            middle.x = sum.x * 0.5f;
            middle.y = sum.y * 0.5f;
            middle.z = sum.z * 0.5f;
            m_Points.insert(m_Points.end(), 1, middle);
            m_Points.front() = middle;
        }
        else
        {
            m_Loop = false;
            m_Points.insert(m_Points.end(), 1, current);
        }
    }

    // Every step index under its zone.
    int stepIndex = 0;
    for (std::vector<ZonePathLabel*>::iterator it = steps.begin(); it != steps.end(); ++it)
    {
        unsigned int const zoneID = (*it)->zoneID;
        std::map<unsigned int, std::vector<int>>::iterator found = m_ZoneSteps.find(zoneID);
        if (found == m_ZoneSteps.end())
        {
            // FUN_06f38410.
            found = m_ZoneSteps.insert(
                std::pair<unsigned int const, std::vector<int>>(zoneID, std::vector<int>())).first;
        }
        found->second.insert(found->second.end(), 1, stepIndex);            // FUN_06f937c0
        ++stepIndex;
    }
}

// FUN_06f378c0.
bool PatrolPath::RegisterObject(unsigned int objectID, Vector const* position)
{
    bool registered = false;
    for (unsigned int index = 0; index < m_Points.size(); ++index)
    {
        // The offset is built from float differences; the squares are summed z, y, x.
        // DAT_06fb95d4 = 25e6, only less passes.
        Vector offset;
        offset.x = m_Points[index].x - position->x;
        offset.y = m_Points[index].y - position->y;
        offset.z = m_Points[index].z - position->z;
        double const distanceSquared = (double)offset.z * offset.z
                                     + (double)offset.y * offset.y
                                     + (double)offset.x * offset.x;
        if (!(distanceSquared < 25000000.0))
            continue;

        PatrolPathObject entry;
        entry.objectID = objectID;
        std::vector<PatrolPathObject>::iterator found = FindPathObject(&m_Objects, objectID);
        if (found != m_Objects.end())
        {
            found->pointIndices.insert(found->pointIndices.end(), 1, (int)index);
        }
        else
        {
            // FUN_06f38620 insert(end); retail's re-find afterwards is discarded.
            entry.pointIndices.insert(entry.pointIndices.end(), 1, (int)index);
            m_Objects.insert(m_Objects.end(), entry);
        }
        registered = true;
    }
    return registered;
}

// FUN_06f37aa0.
void PatrolPath::FindObjectsInRange(std::vector<PatrolPathObject>* out, int first, int last,
                                     unsigned int typeMask)
{
    out->clear();

    if (first == -1)
        first = 0;
    if (last == -1)
        last = (int)m_Points.size() - 1;

    for (std::vector<PatrolPathObject>::iterator object = m_Objects.begin();
         object != m_Objects.end(); ++object)
    {
        // A zero mask never matches.
        unsigned int type = 0xffffffff;
        if (typeMask != 0)
            pub::SpaceObj::GetType(object->objectID, type);
        if ((type & typeMask) == 0)
            continue;

        for (std::vector<int>::iterator index = object->pointIndices.begin();
             index != object->pointIndices.end(); ++index)
        {
            // Signed: inside [First, Last]; when First > Last (wrapping): outside (Last, First).
            bool inRange;
            if (first <= last)
                inRange = first <= *index && *index <= last;
            else
                inRange = first <= *index || *index <= last;
            if (!inRange)
                continue;

            // The first index in range settles the object: added unless Out already holds
            // its id, then the index scan stops.
            if (FindPathObject(out, object->objectID) == out->end())
                out->insert(out->end(), *object);
            break;
        }
    }
}

// FUN_06f37d30.
void PatrolPath::GetObjectPointIndices(unsigned int const* objectID, std::vector<int>* out)
{
    out->clear();

    std::vector<PatrolPathObject>::iterator found = FindPathObject(&m_Objects, *objectID);
    if (found == m_Objects.end())
        return;
    // vector operator= (self-assignment skipped).
    if (&found->pointIndices == out)
        return;
    *out = found->pointIndices;
}

// FUN_06f37ea0.
bool PatrolPath::GetZoneSegments(unsigned int zoneID, std::vector<PatrolPathSegment>* out)
{
    out->clear();

    std::map<unsigned int, std::vector<int>>::iterator found = m_ZoneSteps.find(zoneID);  // FUN_06f7b0f0
    if (found == m_ZoneSteps.end())
        return false;

    std::vector<int> const& steps = found->second;
    out->reserve(steps.size() * 2);

    // {step, step + 1} each.
    for (std::vector<int>::const_iterator step = steps.begin(); step != steps.end(); ++step)
    {
        PatrolPathSegment segment;
        segment.firstPoint = *step;
        segment.secondPoint = *step + 1;
        out->insert(out->end(), 1, segment);
    }
    return true;
}

// FUN_06f37ff0.
int PatrolPath::GetZoneIDs(std::vector<unsigned int>* out)
{
    out->clear();
    out->reserve(m_ZoneSteps.size());

    for (std::map<unsigned int, std::vector<int>>::iterator it = m_ZoneSteps.begin();
         it != m_ZoneSteps.end(); ++it)
    {
        out->insert(out->end(), 1, it->first);
    }
    return (int)out->size();
}
