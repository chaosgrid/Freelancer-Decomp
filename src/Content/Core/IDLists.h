// The id-list helpers the module's loaders and controllers share: a linear membership test, the
// append of a value that is not yet in a list, and the intersection of two id lists.
//
// Retail: Content.dll, FUN_06eb5f30 (std::find over a vector), FUN_06f95e00 (insert-unique),
// FUN_06ef7430 / FUN_06f36d80 (the intersection, one copy per source file), and their inline
// copies.

#pragma once

#include <algorithm>
#include <vector>

// FUN_06eb5f30 != end: value is in values. The second parameter takes the element type, so a
// literal 0 for a vector<unsigned int> converts as at a direct comparison.
template <typename ValueType>
bool Contains(std::vector<ValueType> const& values,
              typename std::vector<ValueType>::value_type const& value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

// FUN_06f95e00 and its inline copies: a linear find, then an insert at the end when the value is
// absent. Retail's out-of-line form also finds the value again after the insert and returns
// {position, inserted}; no caller reads that pair.
template <typename ValueType>
void AppendUnique(std::vector<ValueType>* values,
                  typename std::vector<ValueType>::value_type const& value)
{
    if (!Contains(*values, value))
        values->push_back(value);
}

// FUN_06ef7430 / FUN_06f36d80 (cdecl, hidden return): the ids of first that are also in second,
// each once, in first's order. Both retail copies return a fresh copy of the result, so the
// returned vector's capacity equals its size.
inline std::vector<unsigned int> IntersectIDs(std::vector<unsigned int> const& first,
                                              std::vector<unsigned int> const& second)
{
    std::vector<unsigned int> result;
    for (std::vector<unsigned int>::const_iterator it = first.begin(); it != first.end(); ++it)
    {
        if (Contains(second, *it))
            AppendUnique(&result, *it);
    }
    return std::vector<unsigned int>(result.begin(), result.end());
}
