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
#include "Core/IDLists.h"
#include "Server/Pub.h"

// Helpers local to this file.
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
        while (it != objects->end() && it->ObjectID != objectID)
            ++it;
        return it;
    }
} // namespace

// FUN_06f37110.
PatrolPath::PatrolPath(ZonePathLabel* const* first, ZonePathLabel* const* last,
                         CSystemInfo* inSystem)
{
    System = inSystem;
    Loop = false;
    Label.ID = (*first)->Label.ID;
    Usage = (*first)->Usage;
    MissionEligible = (*first)->MissionEligible;

    // The number of path indices over the whole label range.
    int indexCount = 0;
    for (ZonePathLabel* it = *first; it != *last; ++it)
        indexCount += (int)it->Indices.size();

    // The labels in path-index order; each gets its zone's two ends. A label listing several
    // indices is taken once per index. Retail does not stop at a missing index: the scan
    // ends on *Last and that record is used (06f37281).
    std::vector<ZonePathLabel*> steps;
    for (int index = 1; index <= indexCount; ++index)
    {
        ZonePathLabel* step = *first;
        while (step != *last && !Contains(step->Indices, index))
            ++step;
        SystemZone* zone = System->FindZone(step->ZoneID);                   // FUN_06f72cb0
        zone->GetPathEnds(&step->Start, &step->End);                        // FUN_06fa7ff0
        steps.insert(steps.end(), step);                                     // FUN_06eb5770
    }

    // One step -> its two ends.
    if (steps.begin() + 1 == steps.end())
    {
        ZonePathLabel* step = steps.front();
        Loop = false;
        Points.insert(Points.end(), 1, step->Start);                         // FUN_06f6f3e0
        Points.insert(Points.end(), 1, step->End);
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
            &firstStep->Start, &secondStep->Start, &secondStep->End, &startClosest);
        double const endDistance = DistanceSquaredToSegment(
            &firstStep->End, &secondStep->Start, &secondStep->End, &endClosest);
        Vector const nearObject = ((double)startDistance < endDistance)
            ? firstStep->Start : firstStep->End;

        // Near equals Start when every squared component difference is at most 1 (greater
        // or unordered fails). The far end is the first point; Current is the near end, not
        // yet added.
        double const deltaX = (double)nearObject.x - firstStep->Start.x;
        double const deltaY = (double)nearObject.y - firstStep->Start.y;
        double const deltaZ = (double)nearObject.z - firstStep->Start.z;
        Vector current;
        if (deltaX * deltaX <= 1.0 && deltaY * deltaY <= 1.0 && deltaZ * deltaZ <= 1.0)
        {
            Points.insert(Points.end(), firstStep->End);                    // FUN_06f38170
            current = firstStep->Start;
        }
        else
        {
            Points.insert(Points.end(), firstStep->Start);                  // FUN_06f38170
            current = firstStep->End;
        }

        // Every further step adds the midpoint between Current and its nearer end; its other
        // end becomes Current. The start is taken only when strictly nearer.
        for (std::vector<ZonePathLabel*>::iterator it = steps.begin() + 1; it != steps.end(); ++it)
        {
            ZonePathLabel* step = *it;
            Vector const toStart = SubtractVectors(current, step->Start);
            Vector const toEnd = SubtractVectors(current, step->End);
            Vector joint;
            if (LengthSquaredXZY(toEnd) > LengthSquaredXZY(toStart))
            {
                joint = DivideVector(AddVectors(current, step->Start), 2.0f);
                current = step->End;
            }
            else
            {
                joint = DivideVector(AddVectors(current, step->End), 2.0f);
                current = step->Start;
            }
            Points.insert(Points.end(), 1, joint);                           // FUN_06f6f3e0
        }

        // A path whose last end lies within 5000 of its first point (DAT_06fb95d0 = 25e6,
        // only less passes) is a loop; both ends become their midpoint (float adds, then
        // * 0.5f DAT_06fb605c). The difference is inlined here (float stores z, y, x), not a
        // call of SubtractVectors.
        Vector gap;
        gap.z = Points.front().z - current.z;
        gap.y = Points.front().y - current.y;
        gap.x = Points.front().x - current.x;
        if (LengthSquaredXZY(gap) < 25000000.0)
        {
            Loop = true;
            Vector const sum = AddVectors(current, Points.front());
            Vector middle;
            middle.x = sum.x * 0.5f;
            middle.y = sum.y * 0.5f;
            middle.z = sum.z * 0.5f;
            Points.insert(Points.end(), 1, middle);
            Points.front() = middle;
        }
        else
        {
            Loop = false;
            Points.insert(Points.end(), 1, current);
        }
    }

    // Every step index under its zone.
    int stepIndex = 0;
    for (std::vector<ZonePathLabel*>::iterator it = steps.begin(); it != steps.end(); ++it)
    {
        unsigned int const zoneID = (*it)->ZoneID;
        std::map<unsigned int, std::vector<int>>::iterator found = ZoneSteps.find(zoneID);
        if (found == ZoneSteps.end())
        {
            // FUN_06f38410.
            found = ZoneSteps.insert(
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
    for (unsigned int index = 0; index < Points.size(); ++index)
    {
        // The offset is built from float differences; the squares are summed z, y, x.
        // DAT_06fb95d4 = 25e6, only less passes.
        Vector offset;
        offset.x = Points[index].x - position->x;
        offset.y = Points[index].y - position->y;
        offset.z = Points[index].z - position->z;
        double const distanceSquared = (double)offset.z * offset.z
                                     + (double)offset.y * offset.y
                                     + (double)offset.x * offset.x;
        if (!(distanceSquared < 25000000.0))
            continue;

        PatrolPathObject entry;
        entry.ObjectID = objectID;
        std::vector<PatrolPathObject>::iterator found = FindPathObject(&Objects, objectID);
        if (found != Objects.end())
        {
            found->PointIndices.insert(found->PointIndices.end(), 1, (int)index);
        }
        else
        {
            // FUN_06f38620 insert(end); retail's re-find afterwards is discarded.
            entry.PointIndices.insert(entry.PointIndices.end(), 1, (int)index);
            Objects.insert(Objects.end(), entry);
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
        last = (int)Points.size() - 1;

    for (std::vector<PatrolPathObject>::iterator object = Objects.begin();
         object != Objects.end(); ++object)
    {
        // A zero mask never matches.
        unsigned int type = 0xffffffff;
        if (typeMask != 0)
            pub::SpaceObj::GetType(object->ObjectID, type);
        if ((type & typeMask) == 0)
            continue;

        for (std::vector<int>::iterator index = object->PointIndices.begin();
             index != object->PointIndices.end(); ++index)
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
            if (FindPathObject(out, object->ObjectID) == out->end())
                out->insert(out->end(), *object);
            break;
        }
    }
}

// FUN_06f37d30.
void PatrolPath::GetObjectPointIndices(unsigned int const* objectID, std::vector<int>* out)
{
    out->clear();

    std::vector<PatrolPathObject>::iterator found = FindPathObject(&Objects, *objectID);
    if (found == Objects.end())
        return;
    // vector operator= (self-assignment skipped).
    if (&found->PointIndices == out)
        return;
    *out = found->PointIndices;
}

// FUN_06f37ea0.
bool PatrolPath::GetZoneSegments(unsigned int zoneID, std::vector<PatrolPathSegment>* out)
{
    out->clear();

    std::map<unsigned int, std::vector<int>>::iterator found = ZoneSteps.find(zoneID);  // FUN_06f7b0f0
    if (found == ZoneSteps.end())
        return false;

    std::vector<int> const& steps = found->second;
    out->reserve(steps.size() * 2);

    // {step, step + 1} each.
    for (std::vector<int>::const_iterator step = steps.begin(); step != steps.end(); ++step)
    {
        PatrolPathSegment segment;
        segment.FirstPoint = *step;
        segment.SecondPoint = *step + 1;
        out->insert(out->end(), 1, segment);
    }
    return true;
}

// FUN_06f37ff0.
int PatrolPath::GetZoneIDs(std::vector<unsigned int>* out)
{
    out->clear();
    out->reserve(ZoneSteps.size());

    for (std::map<unsigned int, std::vector<int>>::iterator it = ZoneSteps.begin();
         it != ZoneSteps.end(); ++it)
    {
        out->insert(out->end(), 1, it->first);
    }
    return (int)out->size();
}
