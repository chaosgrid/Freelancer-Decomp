// The field-record and exponent helpers of the movie.dll crypto library: the record state
// machine, committing and queueing field slots, and exponentiation by window.
//
// Declared in Crypto.h.
//
// Retail: movie.dll, the field-record and exponent code.

#include "Crypto.h"

#include <intrin.h>

// Helpers local to this file.
namespace
{
    // Slots are 0x14f dwords apart. work + 0x53c0 is the scratch passed to the products.
    unsigned int* Movie_ExponentSlot(unsigned int* work, unsigned int index)
    {
        return work + index * 0x14f;
    }
} // namespace

// Walks context[2] records 0x410 bytes apart. A record's state dword is at byte
// 0x881c and the 0x100-byte buffers start at byte 0xe958 of the context. A zero
// flag at *context returns immediately. The second pass clears context[2], then for
// each record applies the state formula and may call Movie_CommitFieldSlot.
// Retail: 0x06ac61a0
void __stdcall Movie_AdvanceFieldRecordStates(int* context)
{
    unsigned char* bytes = (unsigned char*)context;
    unsigned int* outer = (unsigned int*)context[4];
    int mode = context[1];
    int* field = (int*)outer[0];
    int limbCount = field[0];
    int recordCount = context[2];
    if (context[0] == 0)
    {
        return;
    }

    // local400, local300 and local200: 0x100, 0x100 and 0x200 bytes.
    unsigned int work[64 + 64 + 128];
    unsigned int* local400 = work;
    unsigned int* local300 = work + 64;
    unsigned int* local200 = work + 128;
    int liveCount = 0;
    if (recordCount != 0)
    {
        int recordByte = 0;
        int bufferByte = 0;
        int remaining = recordCount;
        while (remaining != 0)
        {
            unsigned int* buffer = (unsigned int*)(bytes + bufferByte + 0xe958);
            int state = *(int*)(bytes + recordByte + 0x881c);
            unsigned int* record = (unsigned int*)(bytes + recordByte + 0x8418);
            unsigned int* atN = record + limbCount;
            unsigned int* at2N = atN + limbCount;
            unsigned int* at3N = at2N + limbCount;
            int stepOk = 0;
            // State 1 copies the second limb group. State 2 subtracts.
            // Any other state zeros the buffer; that call's result is ignored.
            if (state == 1)
            {
                if (context[0] != 0 && Movie_CopyFieldGroups(at2N, buffer, 1, field) != 0)
                {
                    stepOk = 1;
                }
            }
            else if (state == 2)
            {
                if (context[0] != 0 && Movie_SubtractFieldLimbs(record, at2N, buffer, field) != 0)
                {
                    stepOk = 1;
                }
                if (Movie_FieldLimbsAreZero((int)buffer, field) != 0 &&
                    Movie_FieldLimbsEqual((int)atN, (int)at3N, field) != 0)
                {
                    state = 3;
                    if (mode == 0)
                    {
                        if (stepOk != 0 && Movie_AddFieldLimbs(atN, atN, buffer, field) != 0)
                        {
                            stepOk = 1;
                        }
                        else
                        {
                            stepOk = 0;
                        }
                    }
                    else if (stepOk != 0 && Movie_CopyFieldGroups(record, buffer, 1, field) != 0)
                    {
                        stepOk = 1;
                    }
                    else
                    {
                        stepOk = 0;
                    }
                }
            }
            else
            {
                stepOk = 0;
                Movie_ZeroFieldGroups(buffer, 1, field);
            }

            int storedIndex = 0;
            // A zero buffer becomes state 4. A repeat of the previous
            // buffer reuses that slot. Otherwise the buffer is appended.
            if (Movie_FieldLimbsAreZero((int)buffer, field) != 0)
            {
                state = 4;
                storedIndex = 0;
            }
            else if (bufferByte == 0 ||
                Movie_FieldLimbsEqual((int)(bytes + bufferByte + 0xe858), (int)buffer, field) == 0)
            {
                storedIndex = liveCount;
                liveCount = liveCount + 1;
                bufferByte = bufferByte + 0x100;
            }
            else
            {
                storedIndex = liveCount - 1;
            }

            int combined = 0;
            if (context[0] != 0 && stepOk != 0)
            {
                combined = 1;
            }
            context[0] = combined;
            *(int*)(bytes + recordByte + 0x8824) = storedIndex;
            *(int*)(bytes + recordByte + 0x881c) = state;
            recordByte = recordByte + 0x410;
            remaining = remaining - 1;
        }

        if (liveCount != 0)
        {
            int copied = 0;
            if (context[0] != 0 &&
                Movie_CopyFieldGroups((unsigned int*)(bytes + 0xe958), (unsigned int*)(bytes + 0xfd58), 1, field) != 0)
            {
                copied = 1;
            }
            context[0] = copied;
            if (liveCount != 1)
            {
                int byte = 0x100;
                int left = liveCount - 1;
                while (left != 0)
                {
                    int step = 0;
                    if (context[0] != 0 &&
                        Movie_MultiplyFieldLimbs(
                            (unsigned int*)(bytes + byte + 0xe958),
                            (unsigned int*)(bytes + byte + 0xfc58),
                            (unsigned int*)(bytes + byte + 0xfd58),
                            (unsigned int*)field) != 0)
                    {
                        step = 1;
                    }
                    byte = byte + 0x100;
                    left = left - 1;
                    context[0] = step;
                }
            }

            int unary = 0;
            if (context[0] != 0 &&
                Movie_FieldUnaryByKind(
                    (unsigned int*)(bytes + ((unsigned int)liveCount << 8) + 0xfc58),
                    local300,
                    (unsigned int*)field) != 0)
            {
                unary = 1;
            }
            context[0] = unary;

            int down = liveCount - 1;
            if (down != 0)
            {
                unsigned int byte = (unsigned int)down << 8;
                while (down != 0)
                {
                    int step = 0;
                    if (context[0] != 0 &&
                        Movie_MultiplyFieldLimbs(
                            local300,
                            (unsigned int*)(bytes + byte + 0xfc58),
                            (unsigned int*)(bytes + byte + 0xfd58),
                            (unsigned int*)field) != 0 &&
                        Movie_MultiplyFieldLimbs(
                            local300,
                            (unsigned int*)(bytes + byte + 0xe958),
                            local300,
                            (unsigned int*)field) != 0)
                    {
                        step = 1;
                    }
                    byte = byte - 0x100;
                    down = down - 1;
                    context[0] = step;
                }
            }

            int stored = 0;
            if (context[0] != 0 &&
                Movie_CopyFieldGroups(local300, (unsigned int*)(bytes + 0xfd58), 1, field) != 0)
            {
                stored = 1;
            }
            context[0] = stored;
        }
    }

    // The saved record count still bounds the second pass.
    context[2] = 0;
    if (recordCount == 0)
    {
        return;
    }

    int recordByte = 0;
    int index = 0;
    while (index != recordCount)
    {
        int result = context[0];
        if (result == 0)
        {
            return;
        }
        int slot = *(int*)(bytes + recordByte + 0x8820);
        int state = *(int*)(bytes + recordByte + 0x881c);
        int sign = *(int*)(bytes + recordByte + 0x8818);
        int savedIndex = *(int*)(bytes + recordByte + 0x8824);
        unsigned int* record = (unsigned int*)(bytes + recordByte + 0x8418);
        unsigned int* selected = (unsigned int*)(bytes + savedIndex * 0x100 + 0xfd58);
        unsigned int* atN = record + limbCount;
        unsigned int* at2N = atN + limbCount;
        unsigned int* at3N = at2N + limbCount;
        unsigned int stateSlot = (unsigned int)(state - 1);
        int enterSlot = 0;
        // States 1..4. State 0 and states above 4 fail the step.
        if (stateSlot > 3)
        {
            result = 0;
        }
        else if (stateSlot == 0)
        {
            if (result != 0 &&
                Movie_MultiplyFieldLimbs(selected, selected, local400, (unsigned int*)field) != 0 &&
                Movie_MultiplyFieldLimbs(record, local400, local200, (unsigned int*)field) != 0 &&
                Movie_MultiplyFieldLimbs(selected, local400, local400, (unsigned int*)field) != 0 &&
                Movie_MultiplyFieldLimbs(atN, local400, local200 + limbCount, (unsigned int*)field) != 0)
            {
                result = 1;
                enterSlot = 1;
            }
            else
            {
                result = 0;
            }
        }
        else if (stateSlot == 3)
        {
            if (result != 0)
            {
                enterSlot = 1;
            }
        }
        else
        {
            int mathOk = 0;
            if (state == 2)
            {
                if (result != 0 && Movie_SubtractFieldLimbs(atN, at3N, local400, field) != 0)
                {
                    mathOk = Movie_MultiplyFieldLimbs(selected, local400, local400, (unsigned int*)field);
                }
            }
            else if (mode != 0)
            {
                if (result != 0 &&
                    Movie_MultiplyFieldLimbs(atN, selected, local400, (unsigned int*)field) != 0)
                {
                    mathOk = Movie_AddFieldLimbs(record, local400, local400, field);
                }
            }
            else if (result != 0 &&
                Movie_MultiplyFieldLimbs(record, record, local400, (unsigned int*)field) != 0 &&
                Movie_AddFieldLimbs(local400, local400, local300, field) != 0 &&
                Movie_AddFieldLimbs(local400, local300, local400, field) != 0 &&
                Movie_AddFieldLimbs(local400, ((MovieFieldRecord*)outer)->Left, local400, field) != 0 &&
                Movie_MultiplyFieldLimbs(local400, selected, local400, (unsigned int*)field) != 0)
            {
                mathOk = 1;
            }
            if (mathOk != 0)
            {
                mathOk = Movie_MultiplyFieldLimbs(local400, local400, local300, (unsigned int*)field);
            }
            if (mode != 0)
            {
                if (mathOk != 0 &&
                    Movie_AddFieldLimbs(local400, local300, local300, field) != 0 &&
                    Movie_SubtractFieldLimbs(local300, ((MovieFieldRecord*)outer)->Left, local300, field) != 0 &&
                    Movie_SubtractFieldLimbs(local300, record, local300, field) != 0 &&
                    Movie_SubtractFieldLimbs(local300, at2N, local200, field) != 0)
                {
                    mathOk = 1;
                }
                else
                {
                    mathOk = 0;
                }
            }
            else if (mathOk != 0 &&
                Movie_SubtractFieldLimbs(local300, record, local300, field) != 0 &&
                Movie_SubtractFieldLimbs(local300, at2N, local200, field) != 0)
            {
                mathOk = 1;
            }
            else
            {
                mathOk = 0;
            }
            if (mathOk != 0 &&
                Movie_SubtractFieldLimbs(local200, record, local300, field) != 0 &&
                Movie_MultiplyFieldLimbs(local400, local300, local300, (unsigned int*)field) != 0 &&
                Movie_AddFieldLimbs(atN, local300, local200 + limbCount, field) != 0)
            {
                result = 1;
            }
            else
            {
                result = 0;
            }
            sign = (int)(0 - (unsigned int)sign);
            if (result != 0)
            {
                enterSlot = 1;
            }
        }

        // slot is the record's dword at byte 0x8820. Counters are 0x204 bytes apart.
        if (enterSlot != 0)
        {
            if (slot > 0 && slot <= context[3])
            {
                unsigned int scaled = (unsigned int)slot;
                scaled = (scaled << 7) + scaled;
                int* counter = (int*)(bytes + scaled * 4 + 0x314u);
                if (*counter > 0)
                {
                    *counter = *counter - 1;
                    if (result != 0 && state != 4)
                    {
                        Movie_CommitFieldSlot(local200, slot, (unsigned int*)context, sign);
                    }
                }
                else
                {
                    result = 0;
                }
            }
            else
            {
                result = 0;
            }
        }

        int combined = 0;
        if (context[0] != 0 && result != 0)
        {
            combined = 1;
        }
        context[0] = combined;
        recordByte = recordByte + 0x410;
        index = index + 1;
    }
}

// The depth is context[0x4456]. The slot limbs are at context[0x45 + slot * 0x81].
// Returns slot when *context is 0. Every other path increments the depth, merges
// the step into *context as 0 or 1, then decrements the depth.
// Retail: 0x06ac69a0
long __stdcall Movie_CommitFieldSlot(unsigned int* limbs, int slot, unsigned int* context, int sign)
{
    unsigned int flag = context[0];
    unsigned int* fieldHolder = (unsigned int*)context[4];
    unsigned int slotIndex = (unsigned int)slot;
    unsigned int* slotLimbs = context + slotIndex * 0x81 + 0x45u;
    if (flag == 0)
    {
        return slot;
    }

    unsigned int depth = context[0x4456];
    context[0x4456] = depth + 1;
    unsigned int step = flag;
    // Depths other than 0 and 1 fail the step.
    if (depth != 0 && depth != 1)
    {
        step = 0;
    }
    else if (Movie_FieldElementIsUnit((int)limbs, (int*)fieldHolder) == 0)
    {
        if (Movie_FieldElementIsUnit((int)slotLimbs, (int*)fieldHolder) != 0)
        {
            // The callee's result is collapsed to 0 or 1.
            long blended = Movie_CopyOrNegatePair(limbs, slotLimbs, (int*)fieldHolder, sign);
            if (blended != 0)
            {
                step = 1;
            }
            else
            {
                step = 0;
            }
        }
        else
        {
            int* field = (int*)fieldHolder[0];
            unsigned int* saved = (unsigned int*)((unsigned char*)context + depth * 0x200 + 0x1115cu);
            if (Movie_CopyFieldGroups(slotLimbs, saved, 2, field) != 0 &&
                StoreFieldUnit(slotLimbs, (int*)fieldHolder) != 0)
            {
                step = 1;
            }
            else
            {
                step = 0;
            }
            // Movie_AssignWindowSlot runs after both the success and the failure side.
            Movie_AssignWindowSlot(saved, limbs, slot, (int*)context, sign);
        }
    }

    unsigned int result = 0;
    if (context[0] != 0 && step != 0)
    {
        result = 1;
    }
    context[0] = result;
    context[0x4456] = context[0x4456] - 1;
    return (long)result;
}

// Calls Movie_AdvanceFieldRecordStates while *context is live and context[2] is 0x14.
// Returns the count before the increment.
// Retail: 0x06ac6b70
int __stdcall Movie_AllocateFieldRecord(int* context)
{
    if (context[0] == 0)
    {
        return 0;
    }
    while (context[2] == 0x14)
    {
        Movie_AdvanceFieldRecordStates(context);
        if (context[0] == 0)
        {
            break;
        }
    }
    if (context[0] == 0)
    {
        return 0;
    }
    int index = context[2];
    context[2] = index + 1;
    return index;
}

// high is limbs + 2 * field[0].
// A nonzero zero-test result is returned as is. Slot 0 returns 0.
// A high half equal to the field's One goes to Movie_CommitFieldSlot. Otherwise the
// record at index * 0x410 gets state 1, the slot, and the sign, and three
// limb groups are copied to its byte 0x8418.
// Retail: 0x06ac6a90
long __stdcall Movie_QueueOrCommitFieldLimbs(unsigned int* limbs, unsigned int slot, unsigned int* context, unsigned int sign)
{
    unsigned int* fieldHolder = (unsigned int*)context[4];
    int* field = (int*)fieldHolder[0];
    int limbCount = field[0];
    unsigned int* high = limbs + limbCount * 2;
    if (context[0] == 0)
    {
        return 0;
    }
    long zero = Movie_FieldLimbsAreZero((int)high, field);
    if (zero != 0)
    {
        return zero;
    }
    if (slot == 0)
    {
        return 0;
    }
    unsigned int* constant = ((MovieField*)field)->One;
    if (Movie_FieldLimbsEqual((int)high, (int)constant, field) != 0)
    {
        return Movie_CommitFieldSlot(limbs, (int)slot, context, (int)sign);
    }

    int index = Movie_AllocateFieldRecord((int*)context);
    unsigned char* record = (unsigned char*)context + (unsigned int)index * 0x410;
    *reinterpret_cast<unsigned int*>(record + 0x881c) = 1;
    *reinterpret_cast<unsigned int*>(record + 0x8820) = slot;
    *reinterpret_cast<unsigned int*>(record + 0x8818) = sign;
    unsigned int* counter = context + slot * 0x81 + 0xc5u;
    *counter = *counter + 1;
    // A dead flag skips the copy. Both failure sides store 0.
    if (context[0] != 0 &&
        Movie_CopyFieldGroups(limbs, (unsigned int*)(record + 0x8418), 3, field) != 0)
    {
        context[0] = 1;
        return 1;
    }
    context[0] = 0;
    return 0;
}

// Multiplies two paired values. A zero high half copies the other
// operand (5 groups) and returns that copy's result. Otherwise the halves are
// squared or copied into scratch at n..6n, and field[2] >= 2 selects the
// product formula (signed compare).
// Retail: 0x06ac6c90
long __stdcall Movie_MultiplyPairedLimbs(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* fieldHolder, unsigned int* scratch)
{
    int* field = (int*)fieldHolder[0];
    int limbCount = field[0];
    unsigned int* constant = ((MovieField*)field)->One;
    unsigned int* leftHalf = left + limbCount;
    unsigned int* leftTail = leftHalf + limbCount;
    unsigned int* rightHalf = right + limbCount;
    unsigned int* rightTail = rightHalf + limbCount;
    unsigned int* destHalf = dest + limbCount;
    unsigned int* destTail = destHalf + limbCount;
    int modeAtLeast2 = 0;
    if (field[2] >= 2)
    {
        modeAtLeast2 = 1;
    }

    // Both results are overwritten before they are tested.
    Movie_FieldLimbsEqual((int)leftTail, (int)constant, field);
    Movie_FieldLimbsEqual((int)rightTail, (int)constant, field);
    if (Movie_FieldLimbsAreZero((int)leftTail, field) != 0)
    {
        return Movie_CopyFieldGroups(right, dest, 5, field);
    }
    if (Movie_FieldLimbsAreZero((int)rightTail, field) != 0)
    {
        return Movie_CopyFieldGroups(left, dest, 5, field);
    }

    int leftMatches = Movie_FieldLimbsEqual((int)leftTail, (int)constant, field);
    int rightMatches = Movie_FieldLimbsEqual((int)rightTail, (int)constant, field);
    unsigned int* scratch0 = scratch;
    unsigned int* scratch1 = scratch + limbCount;
    unsigned int* scratch2 = scratch + limbCount * 2;
    unsigned int* scratch3 = scratch + limbCount * 3;
    unsigned int* scratch4 = scratch + limbCount * 4;
    unsigned int* scratch5 = scratch + limbCount * 5;
    unsigned int* scratch6 = scratch + limbCount * 6;
    int leftOk = 0;
    if (leftMatches != 0)
    {
        if (Movie_CopyFieldGroups(right, scratch2, 1, field) != 0 &&
            Movie_CopyFieldGroups(rightHalf, scratch4, 1, field) != 0)
        {
            leftOk = 1;
        }
    }
    else if (Movie_MultiplyFieldLimbs(leftTail, leftTail, scratch0, (unsigned int*)field) != 0 &&
        Movie_MultiplyFieldLimbs(right, scratch0, scratch2, (unsigned int*)field) != 0 &&
        Movie_MultiplyFieldLimbs(leftTail, scratch0, scratch0, (unsigned int*)field) != 0 &&
        Movie_MultiplyFieldLimbs(rightHalf, scratch0, scratch4, (unsigned int*)field) != 0)
    {
        leftOk = 1;
    }

    int stepOk = 0;
    if (rightMatches != 0)
    {
        if (leftOk != 0 &&
            Movie_CopyFieldGroups(left, scratch1, 1, field) != 0 &&
            Movie_CopyFieldGroups(leftHalf, scratch3, 1, field) != 0)
        {
            stepOk = 1;
        }
    }
    else if (leftOk != 0 &&
        Movie_MultiplyFieldLimbs(rightTail, rightTail, scratch0, (unsigned int*)field) != 0 &&
        Movie_MultiplyFieldLimbs(left, scratch0, scratch1, (unsigned int*)field) != 0 &&
        Movie_MultiplyFieldLimbs(rightTail, scratch0, scratch0, (unsigned int*)field) != 0 &&
        Movie_MultiplyFieldLimbs(leftHalf, scratch0, scratch3, (unsigned int*)field) != 0)
    {
        stepOk = 1;
    }

    if (Movie_FieldLimbsEqual((int)scratch1, (int)scratch2, field) != 0)
    {
        if (Movie_FieldLimbsEqual((int)scratch3, (int)scratch4, field) != 0)
        {
            if (stepOk != 0 && MultiplyFieldLimbs(right, dest, (int*)fieldHolder, scratch) != 0)
            {
                return 1;
            }
            return 0;
        }
        if (stepOk != 0 && Movie_LoadFieldOne(dest, (int*)fieldHolder, scratch) != 0)
        {
            return 1;
        }
        return 0;
    }

    int diffOk = 0;
    if (stepOk != 0 &&
        Movie_SubtractFieldLimbs(scratch1, scratch2, scratch5, field) != 0 &&
        Movie_SubtractFieldLimbs(scratch3, scratch4, scratch6, field) != 0)
    {
        diffOk = 1;
    }

    int mixed = 0;
    if (leftMatches != 0)
    {
        if (diffOk != 0 && Movie_CopyFieldGroups(scratch5, scratch0, 1, field) != 0)
        {
            mixed = 1;
        }
    }
    else if (diffOk != 0 &&
        Movie_MultiplyFieldLimbs(scratch5, leftTail, scratch0, (unsigned int*)field) != 0)
    {
        mixed = 1;
    }

    int ready = 0;
    if (rightMatches != 0)
    {
        if (mixed != 0 && Movie_CopyFieldGroups(scratch0, destTail, 1, field) != 0)
        {
            ready = 1;
        }
    }
    else if (mixed != 0 &&
        Movie_MultiplyFieldLimbs(scratch0, rightTail, destTail, (unsigned int*)field) != 0)
    {
        ready = 1;
    }
    if (ready != 0 &&
        Movie_MultiplyFieldLimbs(scratch5, scratch5, scratch0, (unsigned int*)field) != 0 &&
        Movie_MultiplyFieldLimbs(scratch1, scratch0, scratch1, (unsigned int*)field) != 0 &&
        Movie_MultiplyFieldLimbs(scratch2, scratch0, scratch2, (unsigned int*)field) != 0 &&
        Movie_AddFieldLimbs(scratch1, scratch2, scratch0, field) != 0)
    {
        ready = 1;
    }
    else
    {
        ready = 0;
    }
    if (ready == 0)
    {
        return 0;
    }

    // A failed step above has returned 0 before either formula's first call.
    if (modeAtLeast2 != 0)
    {
        if (Movie_MultiplyFieldLimbs(scratch4, scratch1, scratch1, (unsigned int*)field) != 0 &&
            Movie_MultiplyFieldLimbs(scratch3, scratch2, scratch2, (unsigned int*)field) != 0 &&
            Movie_SubtractFieldLimbs(scratch2, scratch1, scratch2, field) != 0 &&
            Movie_MultiplyFieldLimbs(destTail, destTail, dest, (unsigned int*)field) != 0 &&
            Movie_MultiplyFieldLimbs(((MovieFieldRecord*)fieldHolder)->Left, dest, dest, (unsigned int*)field) != 0 &&
            Movie_AddFieldLimbs(dest, scratch0, dest, field) != 0 &&
            Movie_AddFieldLimbs(scratch6, destTail, scratch0, field) != 0 &&
            Movie_MultiplyFieldLimbs(scratch0, scratch6, scratch6, (unsigned int*)field) != 0 &&
            Movie_SubtractFieldLimbs(scratch6, dest, dest, field) != 0 &&
            Movie_MultiplyFieldLimbs(scratch0, dest, scratch0, (unsigned int*)field) != 0 &&
            Movie_SubtractFieldLimbs(scratch2, scratch0, destHalf, field) != 0)
        {
            return 1;
        }
        return 0;
    }
    if (Movie_MultiplyFieldLimbs(scratch6, scratch6, dest, (unsigned int*)field) != 0 &&
        Movie_SubtractFieldLimbs(dest, scratch0, dest, field) != 0 &&
        Movie_SubtractFieldLimbs(scratch2, scratch1, scratch2, field) != 0 &&
        Movie_MultiplyFieldLimbs(scratch3, scratch2, scratch2, (unsigned int*)field) != 0 &&
        Movie_SubtractFieldLimbs(dest, scratch1, scratch0, field) != 0 &&
        Movie_MultiplyFieldLimbs(scratch0, scratch6, scratch0, (unsigned int*)field) != 0 &&
        Movie_SubtractFieldLimbs(scratch2, scratch0, destHalf, field) != 0)
    {
        return 1;
    }
    return 0;
}

// Seed offset is limb count * 5. Both callees must return nonzero; success is 1.
// Retail: 0x06ac6c40
long __stdcall Movie_SeedAndMultiplyLimbs(unsigned int* left, unsigned int* value, unsigned int* dest, unsigned int* fieldHolder, unsigned int* scratch)
{
    int* field = (int*)fieldHolder[0];
    int limbCount = field[0];
    unsigned int* work = scratch + limbCount * 5;
    if (SeedFieldWork(value, work, (int*)fieldHolder, scratch) == 0)
    {
        return 0;
    }
    if (Movie_MultiplyPairedLimbs(left, work, dest, fieldHolder, scratch) == 0)
    {
        return 0;
    }
    return 1;
}

// Strips leading zero limbs. Fewer than two limbs goes to
// Movie_ExponentiateLimb. Otherwise widths 3..7 are costed, and width 8 with a non-null
// dest exponentiates at the cheapest width. Returns squares + multiplies.
// Retail: 0x06ac94c0
int __stdcall Movie_ExponentiateByWindow(unsigned int* base, unsigned int* exponent, unsigned int exponentLimbs, unsigned int* dest, unsigned int* context)
{
    unsigned int significant = exponentLimbs;
    while (significant != 0)
    {
        unsigned int limb = exponent[significant - 1];
        significant = significant - 1;
        if (limb != 0)
        {
            significant = significant + 1;
            break;
        }
    }
    if (significant <= 1)
    {
        unsigned int limb = 0;
        if (significant != 0)
        {
            limb = exponent[0];
        }
        return Movie_ExponentiateLimb(base, limb, dest, context);
    }

    unsigned int* dispatch = (unsigned int*)context[0x42];
    unsigned int top = exponent[significant - 1];
    unsigned long bitIndex = 0;
    _BitScanReverse(&bitIndex, top);
    unsigned int bitLength = bitIndex + 1;
    unsigned int second = exponent[significant - 2];
    unsigned int totalBits = (significant + 0x07ffffff) << 5;
    totalBits = totalBits + bitLength;
    unsigned int packed = (second >> 1) >> (bitLength - 1);
    packed = packed | (top << (32 - bitLength));
    int bestWidth = -1;
    int bestMultiplies = 0;
    int bestSquares = 0;
    unsigned int* work = (unsigned int*)Movie_AllocateBlock(0x1721c);
    if (work == 0)
    {
        if (dest == 0)
            return 0;

        unsigned int byteCount = context[0x40] << 2;
        unsigned int words = byteCount >> 2;
        unsigned int tail = byteCount & 3;
        unsigned int index;
        for (index = 0; index < words; index = index + 1)
        {
            dest[index] = 0;
        }
        unsigned char* tailBytes = (unsigned char*)(dest + words);
        unsigned int tailIndex;
        for (tailIndex = 0; tailIndex < tail; tailIndex = tailIndex + 1)
        {
            tailBytes[tailIndex] = 0;
        }
        return 0;
    }

    int width = 3;
    for (;;)
    {
        int usedWidth = width;
        int doReal = 0;
        if (width == 8 && dest != 0)
        {
            doReal = 1;
            usedWidth = bestWidth;
        }
        unsigned int span = 1u << (unsigned int)usedWidth;
        unsigned int window = packed >> (0x1e - (unsigned int)usedWidth);
        unsigned int half = span >> 1;
        unsigned int bitCursor = totalBits - (unsigned int)usedWidth - 2;
        int squareCount = 1;
        int multiplyCount = (int)(half - 1);
        int extra = 0;
        unsigned int accum = 0;
        if (doReal != 0)
        {
            unsigned int* high = Movie_ExponentSlot(work, half - 1);
            Movie_EvaluateWindow(base, context[0x40], work, (unsigned char*)(work + 0x145), dispatch);
            Movie_MultiplyTermsModulo(work, work + 0x145, work, work + 0x145, dest, context, work + 0x53c0);
            Movie_EvaluateWindow(dest, context[0x40], high + 1, (unsigned char*)(high + 0x145), dispatch);
            if (half != 1)
            {
                unsigned int* cursor = work;
                unsigned int left = half - 1;
                while (left != 0)
                {
                    unsigned int* next = cursor + 0x14f;
                    Movie_MultiplyTermsModulo(cursor, cursor + 0x145, high + 1, high + 0x145, dest, context, work + 0x53c0);
                    Movie_EvaluateWindow(dest, context[0x40], next, (unsigned char*)(next + 0x145), dispatch);
                    cursor = next;
                    left = left - 1;
                }
            }
        }

        // Unsigned compare. The switch is on window & 3; 0, 1 and 3 share a case.
        if (window > span * 3 - 2u)
        {
            unsigned int quarter = window >> 2;
            if ((quarter & 1) == 0)
            {
                if (doReal != 0)
                {
                    unsigned int* slot = Movie_ExponentSlot(work, quarter - half);
                    unsigned int* high = Movie_ExponentSlot(work, half - 1);
                    Movie_MultiplyTermsModulo(high, high + 0x145, slot, slot + 0x145, dest, context, work + 0x53c0);
                }
                squareCount = 2;
            }
            else
            {
                if (doReal != 0)
                {
                    unsigned int* slot = Movie_ExponentSlot(work, quarter >> 1);
                    Movie_MultiplyTermsModulo(slot, slot + 0x145, slot, slot + 0x145, dest, context, work + 0x53c0);
                }
                multiplyCount = multiplyCount + 1;
            }
            extra = 1;
            accum = window - quarter * 4;
        }
        else if ((window & 3) == 2)
        {
            if (doReal != 0)
            {
                unsigned int* high = Movie_ExponentSlot(work, half - 1);
                unsigned int* slot = Movie_ExponentSlot(work, (window >> 1) - span);
                Movie_MultiplyTermsModulo(high, high + 0x145, high, high + 0x145, dest, context, work + 0x53c0);
                Movie_MultiplyFactorModulo(dest, slot, slot + 0x145, dest, context, work + 0x53c0);
            }
            squareCount = 2;
            multiplyCount = multiplyCount + 1;
            extra = 0;
            accum = 1;
        }
        else
        {
            extra = 1;
            accum = window - span * 2 + 2u;
        }

        for (;;)
        {
            while (accum < half && bitCursor != 0)
            {
                bitCursor = bitCursor - 1;
                extra = extra + 1;
                unsigned int bit = (exponent[bitCursor >> 5] >> (bitCursor & 0x1f)) & 1;
                accum = bit + accum * 2;
            }
            if (accum != 0)
            {
                unsigned long zeros = 0;
                _BitScanForward(&zeros, accum);
                if ((unsigned int)extra != zeros)
                {
                    unsigned int steps = (unsigned int)extra - zeros;
                    squareCount = (int)((unsigned int)squareCount + steps);
                    while (steps != 0)
                    {
                        if (doReal != 0)
                        {
                            Movie_MultiplyModulo(dest, dest, dest, context, work + 0x53c0);
                        }
                        extra = (int)((unsigned int)extra - 1);
                        steps = steps - 1;
                    }
                }
                if (doReal != 0)
                {
                    unsigned int index = accum >> (zeros + 1);
                    unsigned int* slot = Movie_ExponentSlot(work, index);
                    Movie_MultiplyFactorModulo(dest, slot, slot + 0x145, dest, context, work + 0x53c0);
                }
                multiplyCount = multiplyCount + 1;
                accum = 0;
            }
            if (extra != 0)
            {
                squareCount = squareCount + extra;
                while (extra != 0)
                {
                    if (doReal != 0)
                    {
                        Movie_MultiplyModulo(dest, dest, dest, context, work + 0x53c0);
                    }
                    extra = extra - 1;
                }
            }
            if (bitCursor == 0)
            {
                break;
            }
        }

        int squareDelta = squareCount - bestSquares;
        int multiplyDelta = multiplyCount - bestMultiplies;
        int delta = squareDelta + squareDelta * 2 + multiplyDelta * 4;
        if (bestWidth < 0 || delta < 0)
        {
            bestWidth = usedWidth;
            bestMultiplies = multiplyCount;
            bestSquares = squareCount;
        }
        width = width + 1;
        if (width > 8)
        {
            break;
        }
    }

    Movie_FreeBlock(work);
    return bestSquares + bestMultiplies;
}
