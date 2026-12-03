// The Visual C++ 6 std::sort as retail instantiated it, for call sites whose comparator has
// ties and so depends on the order the old algorithm leaves equal elements in.
//
// Median-of-three quicksort while a range holds more than 16 elements, then an insertion sort
// of the first 16 and an unguarded insert of every later element. The current CRT's std::sort
// orders equal elements differently.
//
// Retail: freelancer.exe, the std::sort on FServerInfo* inlined in GetFilteredServers.

#pragma once

// The freelancer.exe instantiation on FServerInfo* (std::sort inlined in GetFilteredServers):
//   FUN_005afea0  _Sort                 (the median and the partition inlined)
//   FUN_005affc0  _Insertion_sort
//   FUN_005b0060  _Median
//   FUN_005b00d0  _Unguarded_partition

namespace Vc6Sort
{
    // FUN_005b0060 (cdecl): the median of three by Less.
    template <class T, class PredType>
    T Median(T a, T b, T c, PredType less)
    {
        if (less(a, b))
            return less(b, c) ? b : (less(a, c) ? c : a);
        return less(a, c) ? a : (less(b, c) ? c : b);
    }

    // FUN_005b00d0 (cdecl): advance First past elements below Pivot, step Last back past
    // elements above it; stop when they meet (Last <= First, unsigned), else swap and go on.
    template <class T, class PredType>
    T* UnguardedPartition(T* first, T* last, T pivot, PredType less)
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

    // _Unguarded_insert (inlined into FUN_005affc0 and std::sort): shift the elements above
    // Value up by one until one is not above it, then store Value.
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

    // FUN_005affc0 (cdecl): an element below the first moves to the front (the range shifted
    // up by one); any other goes through UnguardedInsert.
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

    // FUN_005afea0 (cdecl): while more than 16 elements remain, partition around the median of
    // the first, middle ((Last - First) / 2, signed) and last element; recurse into the shorter
    // side when the right one is not longer (L - M <= M - F), else into the left one.
    template <class T, class PredType>
    void SortRange(T* first, T* last, PredType less)
    {
        int count = static_cast<int>(last - first);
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
            count = static_cast<int>(last - first);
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
