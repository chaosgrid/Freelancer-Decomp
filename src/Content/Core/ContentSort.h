// The std::sort that retail Content.dll was built with (VC6 <algorithm>: _Sort_0 / _Sort /
// _Median / _Unguarded_partition / _Insertion_sort / _Unguarded_insert, _SORT_MAX 16).
//
// Every instantiation in retail has this shape, e.g. TU48 FUN_06f55a00 (_Sort_0 with the first
// _Sort pass inlined) + FUN_06f55cd0 (_Sort) for the empathy rates. It is a port of retail
// behaviour, not a replacement for std::sort: the algorithm is not stable, so the final order
// of elements that compare equal is decided by these exact steps; a different sort gives the
// same key order but a different order of ties. Less is the retail predicate (a strict weak
// order): Less(A, B) is true when A goes first.
//
// Retail: Content.dll, the statically compiled VC6 std::sort.

#pragma once

// _Median takes its three elements by value, as VC6's `_Median(_Ty _X, _Ty _Y, _Ty _Z, _Pr _P)`:
// the caller copy-constructs the arguments and the callee destroys them (seen in the TU58
// FZonePathLabel instance, _Median FUN_06f7fea0). Returning a parameter moves it where retail
// copy-constructs the return slot; the returned value is the same.
template <typename ElementType, typename LessType>
ElementType ContentSortMedian(ElementType a, ElementType b, ElementType c, LessType less)
{
    if (less(a, b))
    {
        if (less(b, c))
            return b;
        if (less(a, c))
            return c;
        return a;
    }
    if (less(a, c))
        return a;
    if (less(b, c))
        return c;
    return b;
}

template <typename ElementType, typename LessType>
ElementType* ContentSortPartition(ElementType* first, ElementType* last, ElementType const& pivot, LessType less)
{
    for (;;)
    {
        while (less(*first, pivot))
            ++first;
        do
        {
            --last;
        } while (less(pivot, *last));
        if (last <= first)
            return first;
        ElementType const swap = *first;
        *first = *last;
        *last = swap;
        ++first;
    }
}

// _Sort: partition while more than 16 elements remain; recurse into one side (the right
// side when it is not larger than the left), loop on the other.
template <typename ElementType, typename LessType>
void ContentSortRange(ElementType* first, ElementType* last, LessType less)
{
    while (last - first > 16)
    {
        ElementType const pivot =
            ContentSortMedian(*first, first[(last - first) / 2], *(last - 1), less);
        ElementType* cut = ContentSortPartition(first, last, pivot, less);
        if (last - cut <= cut - first)
        {
            ContentSortRange(cut, last, less);
            last = cut;
        }
        else
        {
            ContentSortRange(first, cut, less);
            first = cut;
        }
    }
}

// _Unguarded_insert: move the element at Position down while it is less than its
// predecessor (a smaller element is known to sit in front).
template <typename ElementType, typename LessType>
void ContentSortInsertUnguarded(ElementType* position, LessType less)
{
    ElementType const value = *position;
    ElementType* previous = position - 1;
    while (less(value, *previous))
    {
        *position = *previous;
        position = previous;
        --previous;
    }
    *position = value;
}

// _Insertion_sort.
template <typename ElementType, typename LessType>
void ContentSortInsertion(ElementType* first, ElementType* last, LessType less)
{
    if (first == last)
        return;
    for (ElementType* it = first + 1; it != last; ++it)
    {
        ElementType const value = *it;
        if (less(value, *first))
        {
            for (ElementType* move = it; move != first; --move)
                *move = *(move - 1);
            *first = value;
        }
        else
        {
            ContentSortInsertUnguarded(it, less);
        }
    }
}

// std::sort(First, Last, Less) as VC6 _Sort_0: up to 16 elements -> insertion sort; else
// _Sort, then an insertion sort of the first 16 and unguarded inserts for the rest.
template <typename ElementType, typename LessType>
void ContentSort(ElementType* first, ElementType* last, LessType less)
{
    if (last - first <= 16)
    {
        ContentSortInsertion(first, last, less);
        return;
    }
    ContentSortRange(first, last, less);
    ContentSortInsertion(first, first + 16, less);
    for (ElementType* it = first + 16; it != last; ++it)
        ContentSortInsertUnguarded(it, less);
}
