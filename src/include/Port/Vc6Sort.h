// Vc6Sort: the std::sort of Visual C++ 6, for the places whose order of equal elements, or
// whose comparison that is not a strict weak order, must come out as in the original.
//
// Median-of-three quicksort while a range holds more than 16 elements, then an insertion sort
// of the first 16 and an unguarded insert of every later element. The algorithm is not stable:
// the order it leaves equal elements in, and the result of a comparison that is not transitive
// or treats some elements as unordered, follow from these exact steps. The current CRT's
// std::sort orders such elements differently. less(a, b) is true when a goes first. Elements
// are copied with their copy constructor and assigned with their operator=.
//
// Port-only: one template for the VC6 std::sort that the original's modules each compiled in.

#pragma once

namespace Vc6Sort
{
    // The median of three by less.
    template <class T, class PredType>
    T Median(T const& a, T const& b, T const& c, PredType less)
    {
        if (less(a, b))
            return less(b, c) ? b : (less(a, c) ? c : a);
        return less(a, c) ? a : (less(b, c) ? c : b);
    }

    // Advance first past elements below pivot, step last back past elements above it; stop
    // when they meet (last <= first), else swap the two and go on.
    template <class T, class PredType>
    T* UnguardedPartition(T* first, T* last, T const& pivot, PredType less)
    {
        for (;; ++first)
        {
            while (less(*first, pivot))
                ++first;
            do
            {
                --last;
            } while (less(pivot, *last));
            if (last <= first)
                return first;
            T const swap = *first;
            *first = *last;
            *last = swap;
        }
    }

    // Shift the elements above value up by one until one is not above it, then store value.
    // An element that value does not go before must exist in front of last.
    template <class T, class PredType>
    void UnguardedInsert(T* last, T value, PredType less)
    {
        T* prev = last - 1;
        while (less(value, *prev))
        {
            *last = *prev;
            last = prev;
            --prev;
        }
        *last = value;
    }

    // An element that goes before the first moves to the front (the range shifted up by one);
    // any other goes through UnguardedInsert.
    template <class T, class PredType>
    void InsertionSort(T* first, T* last, PredType less)
    {
        if (first == last)
            return;
        for (T* current = first + 1; current != last; ++current)
        {
            T const value = *current;
            if (less(value, *first))
            {
                for (T* move = current; move != first; --move)
                    *move = *(move - 1);
                *first = value;
            }
            else
            {
                UnguardedInsert(current, value, less);
            }
        }
    }

    // While more than 16 elements remain, partition around the median of the first, middle
    // ((last - first) / 2) and last element; recurse into the right side when it is not longer
    // than the left one (last - mid <= mid - first), else into the left one, and loop on the
    // other side.
    template <class T, class PredType>
    void SortRange(T* first, T* last, PredType less)
    {
        int count = (int)(last - first);
        while (count > 16)
        {
            T* const mid = UnguardedPartition(
                first, last, Median(*first, first[count / 2], *(last - 1), less), less);
            if ((last - mid) <= (mid - first))
            {
                SortRange(mid, last, less);
                last = mid;
            }
            else
            {
                SortRange(first, mid, less);
                first = mid;
            }
            count = (int)(last - first);
        }
    }

    // std::sort: 16 or fewer -> InsertionSort; otherwise SortRange, InsertionSort of the first
    // 16, and UnguardedInsert of every element after them.
    template <class T, class PredType>
    void Sort(T* first, T* last, PredType less)
    {
        if (last - first <= 16)
        {
            InsertionSort(first, last, less);
            return;
        }
        SortRange(first, last, less);
        InsertionSort(first, first + 16, less);
        for (T* current = first + 16; current != last; ++current)
            UnguardedInsert(current, *current, less);
    }
}
