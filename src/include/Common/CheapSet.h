// CheapSet<T, Pred>: a "set" kept as an unsorted vector, used for the object intruder sets.
//
// It appears in two interfaces only (CObject::GetIntruderSetR and
// PhySys::CPhyCollisionStateManager::GetIntrudingCobjs); every member is inline.
//
// Retail: Common.dll, struct CheapSet.

#pragma once

#include <functional>
#include <utility>
#include <vector>

// An unsorted vector used as a set. Find is a linear walk comparing with operator==; Pred is
// never used and only takes part in the type name.
template <class T, class PredType = std::less<T>>
struct CheapSet
{
    typedef typename std::vector<T>::iterator Iterator;
    typedef typename std::vector<T>::const_iterator ConstIterator;

    Iterator Find(T const& value)
    {
        Iterator it = Items.begin();
        for (; it != Items.end(); ++it)
        {
            if (*it == value)
                return it;
        }
        return Items.end();
    }

    ConstIterator Find(T const& value) const
    {
        ConstIterator it = Items.begin();
        for (; it != Items.end(); ++it)
        {
            if (*it == value)
                return it;
        }
        return Items.end();
    }

    // Finds the value; when absent, appends it and finds it again. The bool is true for a new
    // element and false for one already present.
    std::pair<Iterator, bool> Insert(T const& value)
    {
        Iterator it = Find(value);
        if (it != Items.end())
            return std::pair<Iterator, bool>(it, false);
        Items.insert(Items.end(), value);
        return std::pair<Iterator, bool>(Find(value), true);
    }

    // The element count; 0 while the vector has no storage.
    int Num() const { return static_cast<int>(Items.size()); }

    std::vector<T> Items;
};
