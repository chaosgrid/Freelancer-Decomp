// The finite-field arithmetic of the movie.dll crypto library: add, subtract, negate, multiply,
// square and compare in each field kind, and the field context that Authorizer.cpp's authorizer
// builds, queries and releases under a lock.
//
// Declared in MovieFieldHolder.h.
//
// Retail: movie.dll, the field arithmetic cluster.

#include "Crypto.h"
#include "Limbs.h"
#include "MovieFieldHolder.h"

#include "../Runtime.h"

#include "../MediaPlayer.h"

#include <intrin.h>

CRITICAL_SECTION g_MovieGraphLock;
int g_MovieGraphLockInit = 0;
int g_MovieGraphCode = 0;

// Helpers local to this file.
namespace
{
    // Five dwords at .rdata:06ada788, 06ada79c, 06ada7b0, 06ada7c4, 06ada7d8, 06ada7ec.
    // 06ada7ec is 20 bytes (its tail shows up as DAT_06ada7f8 / DAT_06ada7fc).
    const unsigned int g_Limbs788[5] = { 0x141424F7u, 0x31415926u, 0x27182818u, 0x01234567u, 0x89ABCDEF };
    const unsigned int g_Limbs79c[5] = { 0x28C2A675u, 0xEC149044, 0x2716B26Eu, 0x01234567u, 0x89ABCDEF };
    const unsigned int g_Limbs7b0[5] = { 0xEBE41497, 0x4780C009u, 0x7632FF3Du, 0xD277BCE8, 0x37A5ABCCu };
    const unsigned int g_Limbs7c4[5] = { 0x9328239E, 0xD78FDEDF, 0x28E85F1Au, 0x725E2F32u, 0x0DD8DABFu };
    const unsigned int g_Limbs7d8[5] = { 0x109FA120u, 0xBA38DAF0, 0x3510C07Du, 0xD6A3A1E5, 0x8723947F };
    const unsigned int g_Limbs7ec[5] = { 0xA379936F, 0xD4ED7ACD, 0x8C3C5856, 0x1075522Du, 0x44574491u };

    // NEG / SBB / AND 0x7fffbffb / ADD 0x80004005. Nonzero -> 0, zero -> 0x80004005.
    long Movie_CodeFromFlag(unsigned int flag)
    {
        unsigned int mask = (flag != 0) ? 0x7fffbffbu : 0u;
        return (long)(mask + 0x80004005);
    }

    // REP MOVSD + REP MOVSB. ByteCount from `SHL count,2` makes the MOVSB trip count 0.
    void Movie_MoveBytes(void* dst, const void* src, unsigned int byteCount)
    {
        unsigned int dwordCount = byteCount >> 2;
        unsigned int tail = byteCount & 3;
        unsigned int* dstDwords = (unsigned int*)dst;
        const unsigned int* srcDwords = (const unsigned int*)src;
        unsigned int index;
        for (index = 0; index < dwordCount; index = index + 1)
        {
            dstDwords[index] = srcDwords[index];
        }
        unsigned char* dstBytes = (unsigned char*)dst + (dwordCount * 4);
        const unsigned char* srcBytes = (const unsigned char*)src + (dwordCount * 4);
        for (index = 0; index < tail; index = index + 1)
        {
            dstBytes[index] = srcBytes[index];
        }
    }

    // IMUL by Groups, then SHL 2. FUN_06ac3110 / FUN_06ac3140.
    unsigned int Movie_GroupBytes(const int* field, int groups)
    {
        return (field[0] * (unsigned int)groups) << 2;
    }
} // namespace

// Retail: 0x06ac3110
long __stdcall Movie_ZeroFieldGroups(unsigned int* dest, int groups, int* field)
{
    unsigned int dwords = Movie_GroupBytes(field, groups) >> 2;
    unsigned int index;
    for (index = 0; index < dwords; index = index + 1)
    {
        dest[index] = 0;
    }
    return 1;
}

// Retail: 0x06ac3140
long __stdcall Movie_CopyFieldGroups(unsigned int* source, unsigned int* dest, int groups, int* field)
{
    unsigned int dwords = Movie_GroupBytes(field, groups) >> 2;
    unsigned int index;
    for (index = 0; index < dwords; index = index + 1)
    {
        dest[index] = source[index];
    }
    return 1;
}

// Helpers local to this file.
namespace
{
    void Movie_Copy5(unsigned int* dst, const unsigned int* src)
    {
        unsigned int index;
        for (index = 0; index < 5; index = index + 1)
        {
            dst[index] = src[index];
        }
    }

    // x86 SHL/SHR mask the count to 5 bits.
    unsigned int Movie_Shl(unsigned int value, unsigned int count)
    {
        return value << (count & 31);
    }

    unsigned int Movie_Shr(unsigned int value, unsigned int count)
    {
        return value >> (count & 31);
    }
} // namespace

// Retail: 0x06ac2690
long __stdcall Movie_SearchFieldWitness(unsigned int* seed, unsigned int* element, unsigned int* fieldBlock)
{
    MovieFieldRecord* record = (MovieFieldRecord*)fieldBlock;
    unsigned int* field = (unsigned int*)fieldBlock[0];
    unsigned int block[5];
    unsigned int work[64];
    unsigned int* past = element + field[0];
    long ok = 1;
    unsigned int found = 0;
    int round;
    int kind = (int)field[2];

    block[0] = seed[0];
    block[1] = seed[1];
    block[2] = seed[2];
    block[3] = seed[3];
    if (kind <= 0 || kind > 3)
    {
        return 0;
    }
    for (round = 0; round < 100; round = round + 1)
    {
        long step;
        if (ok == 0)
        {
            return ok;
        }
        if (found != 0)
        {
            break;
        }
        block[4] = (unsigned int)round;
        Movie_CopyAndReduceLimbs(block, 5, element, (unsigned int*)field[4]);
        if (field[2] == 1 || Movie_FieldLimbsAreZero((int)element, (int*)field) != 0)
        {
            step = Movie_MultiplyThenAddField(element, element, record->Left, work, field);
            if (step == 0 || Movie_MultiplyThenAddField(element, work, record->Right, work, field) == 0)
            {
                ok = 0;
            }
            else
            {
                ok = 1;
                found = Movie_SquareFieldLimbs(work, past, field);
            }
        }
        else
        {
            if (Movie_MultiplyFieldLimbs(element, element, work, field) == 0 ||
                Movie_MultiplyAfterUnary(record->Right, work, work, field) == 0 ||
                Movie_AddFieldLimbs(work, element, work, (int*)field) == 0 ||
                Movie_AddFieldLimbs(work, record->Left, work, (int*)field) == 0)
            {
                ok = 0;
            }
            else
            {
                ok = 1;
                if (Movie_TraceFieldLimbs(work, past, field) != 0)
                {
                    ok = Movie_MultiplyFieldLimbs(element, past, past, field) != 0 ? 1 : 0;
                    found = 1;
                }
            }
        }
    }
    if (ok == 0 || found != 0)
    {
        return ok;
    }
    return 0;
}

long __stdcall Movie_CopyAndReduceLimbs(unsigned int* src, unsigned int count, unsigned int* dst, unsigned int* modulus)
{
    unsigned int local[5];
    unsigned int index;
    if (count > 5)
    {
        return 0;
    }
    for (index = 0; index < count; index = index + 1)
    {
        local[index] = src[index];
    }
    Movie_ReduceModulo(local, count, dst, modulus);
    return 1;
}

// Retail: 0x06ac28c0
long  MovieFieldHolder::HresultIfNonZero()
{
    return Movie_CodeFromFlag((unsigned int)(m_Context != 0));
}

// Retail: 0x06ac28e0
long  MovieFieldHolder::HresultIfNonZeroLocked()
{
    long result;
    EnterCriticalSection(&g_MovieGraphLock);
    result = HresultIfNonZero();
    LeaveCriticalSection(&g_MovieGraphLock);
    return result;
}

// Retail: 0x06ac2910
void  MovieFieldHolder::AllocateFieldContext()
{
    MovieFieldContext* object;
    Movie_InitForProcessor();
    object = (MovieFieldContext*)MovieOperatorNew(sizeof(MovieFieldContext));
    m_Context = object;
    if (object == 0)
        return;

    long status = Movie_BuildFieldContext(object, (unsigned int*)g_Limbs788, (unsigned int*)g_Limbs79c, (unsigned int*)g_Limbs7b0, (unsigned int*)g_Limbs7c4, 0x06ada7d8, 0x06ada7ec);
    if (status != 0)
    {
        MovieOperatorDelete(m_Context);
        m_Context = 0;
    }
}

// Retail: 0x06ac2970
long __stdcall Movie_BuildFieldContext(MovieFieldContext* object, unsigned int* limbsA, unsigned int* limbsB, unsigned int* limbsC, unsigned int* limbsD, int nonNullA, int nonNullB)
{
    long built;
    long ok;
    unsigned int* modulus;
    if (object == 0 || limbsA == 0 || limbsB == 0 || limbsC == 0 || limbsD == 0 || nonNullA == 0 || nonNullB == 0)
    {
        return E_INVALIDARG;
    }
    Movie_Copy5(object->ModulusLimbs, limbsA);
    Movie_Copy5(object->Divisor, limbsB);
    modulus = object->Modulus;
    built = Movie_BuildModulusRecord(object->ModulusLimbs, 5, 1, modulus);
    Movie_CopyAndReduceLimbs(limbsC, 5, object->PairLeft, modulus);
    Movie_CopyAndReduceLimbs(limbsD, 5, object->PairRight, modulus);
    ok = 0;
    if (built != 0)
    {
        if (Movie_BindFieldHeader((int)modulus, (int)object->Scratch, (int*)&object->Field) != 0)
        {
            if (Movie_CommitFieldPair(object->PairLeft, object->PairRight, (unsigned int*)&object->Field, (unsigned int*)&object->Record) != 0)
            {
                ok = 1;
            }
        }
    }
    Movie_CopyAndReduceLimbs((unsigned int*)g_Limbs7d8, 5, object->Element, modulus);
    Movie_CopyAndReduceLimbs((unsigned int*)g_Limbs7ec, 5, object->Element + 5, modulus);
    if (ok == 0)
        return E_FAIL;

    if (MultiplyByFieldFactors(object->Element, (int*)&object->Record) != 0)
    {
        if (CollectSquaredRows(object->Element, 4, 0x3c, object->Rows, &object->Record) != 0)
        {
            object->DivisorCount = 5;
            StoreLeadingReciprocal((int)object->Divisor, 5, object->DivisorReciprocal);
            return 0;
        }
    }
    return E_FAIL;
}

// Retail: 0x06ac2ae0
MovieFieldHolder::MovieFieldHolder()
{
    if (g_MovieGraphLockInit == 0)
    {
        InitializeCriticalSection(&g_MovieGraphLock);
        g_MovieGraphLockInit = 1;
    }
    EnterCriticalSection(&g_MovieGraphLock);
    AllocateFieldContext();
    LeaveCriticalSection(&g_MovieGraphLock);
}

// Retail: 0x06ac2b30
void  MovieFieldHolder::ReleaseFieldContext()
{
    void* block;
    EnterCriticalSection(&g_MovieGraphLock);
    block = m_Context;
    if (block != 0)
    {
        MovieOperatorDelete(block);
    }
    LeaveCriticalSection(&g_MovieGraphLock);
}

long __stdcall Movie_ReduceWithFixedWidth(void* base, void* exponent, int exponentCount, void* dest, void* fieldHolder)
{
    return ExponentiateSlidingWindow(base, 4, 0x3c, exponent, exponentCount, dest, fieldHolder);
}

// Retail: 0x06ac2b90
long  MovieFieldHolder::MapFieldLimbs(unsigned int* inLimbs, unsigned int* seed, unsigned int* outLimbs)
{
    // Stack image of SUB ESP,0xDC. Adjacent 5-dword slots so a 10-dword
    // write through local50 / local78 lands in local3c / local64.
    struct Frame
    {
        unsigned int LocalDc[10];
        unsigned int LocalB4[5];
        unsigned int LocalA0[5];
        unsigned int Local8c[5];
        unsigned int Local78[5];
        unsigned int Local64[5];
        unsigned int Local50[5];
        unsigned int Local3c[5];
        unsigned int Local28[10];
    };
    Frame frame;
    MovieFieldContext* context;
    unsigned int index;
    if (m_Context == 0)
    {
        return E_FAIL;
    }
    if (inLimbs == 0 || seed == 0 || outLimbs == 0)
    {
        return E_INVALIDARG;
    }
    context = m_Context;
    Movie_CopyAndReduceLimbs(inLimbs, 5, frame.LocalA0, context->Modulus);
    Movie_CopyAndReduceLimbs(inLimbs + 5, 5, frame.Local8c, context->Modulus);
    if (MultiplyByFieldFactors(frame.LocalA0, (int*)&context->Record) == 0)
    {
        return E_FAIL;
    }
    if (Movie_SearchFieldWitness(seed, frame.Local28, (unsigned int*)&context->Record) == 0)
    {
        return E_FAIL;
    }
    Movie_FillRandomBelow((int)context->ModulusLimbs, frame.LocalB4, 5);
    if (Movie_ReduceWithFixedWidth(context->Rows, frame.LocalB4, 5, frame.Local50, &context->Record) == 0)
    {
        return E_FAIL;
    }
    if (MultiplyByFieldFactors(frame.LocalA0, (int*)&context->Record) == 0)
    {
        return E_FAIL;
    }
    if (Movie_ReduceExpandedRows(frame.LocalA0, frame.LocalB4, 5, frame.LocalDc, &context->Record) == 0)
    {
        return E_FAIL;
    }
    if (Movie_AddFieldElements(frame.LocalDc, frame.Local28, frame.Local78, 1, (unsigned int*)&context->Record) == 0)
    {
        return E_FAIL;
    }
    Movie_CopyOrReduceField(frame.Local50, frame.LocalDc, context->Modulus);
    for (index = 0; index < 5; index = index + 1)
    {
        outLimbs[index] = frame.LocalDc[index];
    }
    Movie_CopyOrReduceField(frame.Local3c, frame.LocalDc, context->Modulus);
    for (index = 0; index < 5; index = index + 1)
    {
        outLimbs[5 + index] = frame.LocalDc[index];
    }
    Movie_CopyOrReduceField(frame.Local78, frame.LocalDc, context->Modulus);
    for (index = 0; index < 5; index = index + 1)
    {
        outLimbs[10 + index] = frame.LocalDc[index];
    }
    Movie_CopyOrReduceField(frame.Local64, frame.LocalDc, context->Modulus);
    for (index = 0; index < 5; index = index + 1)
    {
        outLimbs[0xf + index] = frame.LocalDc[index];
    }
    return 0;
}

// Retail: 0x06ac2de0
long __stdcall Movie_ReduceExpandedRows(unsigned int* value, void* exponent, int exponentCount, void* dest, void* fieldHolder)
{
    unsigned char rows[0x988];
    CollectSquaredRows(value, 4, 0x3c, rows, fieldHolder);
    return ExponentiateSlidingWindow(rows, 4, 0x3c, exponent, exponentCount, dest, fieldHolder);
}

// Retail: 0x06ac2e40
long  MovieFieldHolder::MapFieldLimbsLocked(unsigned int* inLimbs, unsigned int* seed, unsigned int* outLimbs)
{
    long result;
    EnterCriticalSection(&g_MovieGraphLock);
    result = MapFieldLimbs(inLimbs, seed, outLimbs);
    LeaveCriticalSection(&g_MovieGraphLock);
    return result;
}

// Retail: 0x06ac2e80
long  MovieFieldHolder::RecoverFieldLimbs(unsigned int* baseLimbs, unsigned int* groups, unsigned int* outWords)
{
    struct Frame
    {
        unsigned int LocalB4[5];
        unsigned int LocalA0[5];
        unsigned int Local8c[5];
        unsigned int Local78[5];
        unsigned int Local64[5];
        unsigned int Local50[10];
        unsigned int Local28[10];
    };
    Frame frame;
    MovieFieldContext* context;
    unsigned int index;
    context = m_Context;
    if (context == 0)
    {
        return E_FAIL;
    }
    if (baseLimbs == 0 || groups == 0 || outWords == 0)
    {
        return E_INVALIDARG;
    }
    for (index = 0; index < 5; index = index + 1)
    {
        frame.LocalB4[index] = baseLimbs[index];
    }
    Movie_CopyAndReduceLimbs(groups, 5, frame.LocalA0, context->Modulus);
    Movie_CopyAndReduceLimbs(groups + 5, 5, frame.Local8c, context->Modulus);
    Movie_CopyAndReduceLimbs(groups + 10, 5, frame.Local78, context->Modulus);
    Movie_CopyAndReduceLimbs(groups + 0xf, 5, frame.Local64, context->Modulus);
    if (MultiplyByFieldFactors(frame.LocalA0, (int*)&context->Record) == 0)
    {
        return E_FAIL;
    }
    if (Movie_ReduceExpandedRows(frame.LocalA0, frame.LocalB4, 5, frame.Local50, &context->Record) == 0)
    {
        return E_FAIL;
    }
    if (Movie_AddFieldElements(frame.Local78, frame.Local50, frame.Local28, -1, (unsigned int*)&context->Record) == 0)
    {
        return E_FAIL;
    }
    return Movie_CodeFromFlag((unsigned int)Movie_StoreLowFourLimbs(frame.Local28, outWords, (int*)&context->Record));
}

// Retail: 0x06ac3000
long __stdcall Movie_StoreLowFourLimbs(unsigned int* source, unsigned int* dest, int* holder)
{
    unsigned int local[5];
    unsigned int* modulus = *(unsigned int**)holder;
    Movie_CopyOrReduceField(source, local, (unsigned int*)modulus[4]);
    // Retail copies the five dwords out; the reduce result (FUN_06ac4080) is ignored.
    dest[0] = local[0];
    dest[1] = local[1];
    dest[2] = local[2];
    dest[3] = local[3];
    return 1;
}

// Retail: 0x06ac3060
long  MovieFieldHolder::RecoverFieldLimbsLocked(unsigned int* baseLimbs, unsigned int* groups, unsigned int* outWords)
{
    long result;
    EnterCriticalSection(&g_MovieGraphLock);
    result = RecoverFieldLimbs(baseLimbs, groups, outWords);
    LeaveCriticalSection(&g_MovieGraphLock);
    return result;
}

// Retail: 0x06ac30a0
long __stdcall Movie_AddFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* sum, int* field)
{
    int kind = field[2];
    int count;
    if (kind == 1)
    {
        Movie_AddModulo(left, right, sum, (unsigned int*)field[4]);
        return 1;
    }
    if (kind <= 1 || kind >= 4)
        return 0;

    count = field[0];
    while (count != 0)
    {
        *sum = *left ^ *right;
        left = left + 1;
        right = right + 1;
        sum = sum + 1;
        count = count - 1;
    }
    return 1;
}

// Retail: 0x06ac3170
long __stdcall Movie_MultiplyAfterUnary(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* field)
{
    unsigned int work[64];
    if (Movie_FieldUnaryByKind(right, work, field) != 0)
    {
        if (Movie_MultiplyFieldLimbs(left, work, dest, field) != 0)
        {
            return 1;
        }
    }
    return 0;
}

// Retail: 0x06ac31d0
long __stdcall Movie_FieldLimbsEqual(int leftAddr, int rightAddr, int* field)
{
    int count;
    unsigned int left;
    unsigned int right;
    int kind = field[2];
    if (kind <= 0 || kind > 3)
    {
        return 0;
    }
    count = field[0];
    for (;;)
    {
        if (count == 0)
        {
            return 1;
        }
        left = *(unsigned int*)(leftAddr + count * 4 - 4);
        right = *(unsigned int*)(rightAddr + count * 4 - 4);
        count = count - 1;
        if (left != right)
        {
            return 0;
        }
    }
}

// Retail: 0x06ac3220
long __stdcall Movie_SetFieldFromSigned(unsigned int value, unsigned int* dest, int* field)
{
    int signedValue = (int)value;
    int sign = signedValue >> 31;
    unsigned int absolute = ((unsigned int)signedValue ^ (unsigned int)sign) - (unsigned int)sign;
    int kind = field[2];
    if (kind == 1)
    {
        Movie_ReduceModulo(&absolute, 1, dest, (unsigned int*)field[4]);
        if (signedValue < 0)
        {
            Movie_NegateFieldLimbs(dest, dest, field);
        }
        return 1;
    }
    if (kind <= 1 || kind >= 4)
        return 0;

    if ((absolute & 1) != 0)
    {
        Movie_MoveBytes(dest, ((MovieField*)field)->One, Movie_GroupBytes(field, 1));
        return 1;
    }
    ZeroBytes(dest, Movie_GroupBytes(field, 1));
    return 1;
}

// The modulus record keeps its limb count at [0x40] and its one at [0x451] (byte +0x1144).
// Retail: 0x06ac32b0
long __stdcall Movie_BindFieldHeader(int modulus, int stored, int* field)
{
    MovieField* header = (MovieField*)field;
    int count = ((int*)modulus)[0x40];
    int* src = (int*)modulus + 0x451;
    int* dst = (int*)header->One;
    header->Scratch = (unsigned int*)stored;
    header->Pairs = 0;
    header->TraceBit = 0;
    header->Modulus = (unsigned int*)modulus;
    header->LimbCount = (unsigned int)count;
    header->BitCount = 1;
    header->Kind = 1;
    while (count != 0)
    {
        *dst = *src;
        src = src + 1;
        dst = dst + 1;
        count = count - 1;
    }
    return 1;
}

// Retail: 0x06ac3300
long __stdcall Movie_FieldUnaryByKind(unsigned int* source, unsigned int* dest, unsigned int* field)
{
    unsigned int workLow[64];
    unsigned int workHigh[64];
    int flag = 1;
    unsigned int count = field[0];
    unsigned int second = field[1];
    unsigned int kind = field[2];
    long step;
    if (kind == 1)
    {
        unsigned int* modulus = (unsigned int*)field[4];
        if (modulus[0x44] == 1)
        {
            step = BinaryGcdLimbs(source, modulus, dest, 0);
            return step != 0 ? 1 : 0;
        }
        {
            unsigned int produced = Movie_ExtendedEuclidLimbs(source, count, modulus, count, dest, 0, workHigh, 0);
            flag = 1;
            step = CompareLimbs((int)workHigh, produced, (int)&flag, 1);
            return step == 0 ? 1 : 0;
        }
    }
    if (kind == 2)
    {
        step = Movie_PowFieldByBitScan(source, (int)dest, field);
        return step != 0 ? 1 : 0;
    }
    if (kind != 3)
        return 0;

    step = ReduceLimbsShiftXor(source, second, field + 9, second + 1, workLow, workHigh);
    if (step != 0)
    {
        flag = 1;
        step = CompareLimbs((int)workHigh, count, (int)&flag, 1);
        if (step == 0)
        {
            Movie_MoveBytes(dest, workLow, Movie_GroupBytes((int*)field, 1));
            return 1;
        }
    }
    return 0;
}

// Retail: 0x06ac3450
long __stdcall Movie_FieldLimbsAreZero(int element, int* field)
{
    int count;
    int kind = field[2];
    if (kind <= 0 || kind > 3)
    {
        return 0;
    }
    count = field[0];
    while (count != 0)
    {
        int word = *(int*)(element + count * 4 - 4);
        count = count - 1;
        if (word != 0)
        {
            return 0;
        }
    }
    return 1;
}

// Retail: 0x06ac3490
long __stdcall Movie_MultiplyFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int* field)
{
    unsigned int kind = field[2];
    if (kind == 1)
    {
        Movie_MultiplyModulo(left, right, product, (unsigned int*)field[4], (unsigned int*)field[3]);
        return 1;
    }
    if (kind == 2)
    {
        return Movie_MultiplyBinaryField(left, right, product, field);
    }
    if (kind == 3)
    {
        return MultiplyLimbsShiftXor((int)left, (int)right, product, (int)(field + 9), field[1]);
    }
    return 0;
}

// Retail: 0x06ac3500
long __stdcall Movie_MultiplyThenAddField(unsigned int* left, unsigned int* right, unsigned int* addend, unsigned int* dest, unsigned int* field)
{
    unsigned int work[64];
    if (Movie_MultiplyFieldLimbs(left, right, work, field) != 0)
    {
        if (Movie_AddFieldLimbs(work, addend, dest, (int*)field) != 0)
        {
            return 1;
        }
    }
    return 0;
}

// Retail: 0x06ac3570
long __stdcall Movie_NegateFieldLimbs(unsigned int* source, unsigned int* dest, int* field)
{
    int kind = field[2];
    if (kind == 1)
    {
        Movie_NegateModulo(source, dest, (unsigned int*)field[4]);
        return 1;
    }
    if (kind > 1 && kind < 4)
    {
        Movie_MoveBytes(dest, source, Movie_GroupBytes(field, 1));
        return 1;
    }
    return 0;
}

// Retail: 0x06ac35c0
unsigned int __stdcall Movie_SquareFieldLimbs(unsigned int* source, unsigned int* dest, unsigned int* field)
{
    unsigned int kind = field[2];
    unsigned int second = field[1];
    if (kind == 1)
    {
        return SquareLimbByKind(source, dest, (unsigned int*)field[4]);
    }
    if (kind == 2)
    {
        return (unsigned int)Movie_ShiftFieldLimbs(source, second - 1, (int)dest, field);
    }
    if (kind != 3)
        return 0;

    unsigned int ok = 1;
    unsigned int left = second;
    Movie_MoveBytes(dest, source, field[0] << 2);
    if (second == 1)
        return ok;

    left = second - 1;
    do
    {
        if (ok == 0 || Movie_MultiplyFieldLimbs(dest, dest, dest, field) == 0)
        {
            ok = 0;
        }
        else
        {
            ok = 1;
        }
        left = left - 1;
    } while (left != 0);
    return ok;
}

// Retail: 0x06ac3660
long __stdcall Movie_SubtractFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* difference, int* field)
{
    int kind = field[2];
    int count;
    if (kind == 1)
    {
        Movie_SubtractModulo(left, right, difference, (unsigned int*)field[4]);
        return 1;
    }
    if (kind <= 1 || kind >= 4)
        return 0;

    count = field[0];
    while (count != 0)
    {
        *difference = *left ^ *right;
        left = left + 1;
        right = right + 1;
        difference = difference + 1;
        count = count - 1;
    }
    return 1;
}

// Retail: 0x06ac36d0
long __stdcall Movie_ShiftFieldLimbs(unsigned int* source, unsigned int shift, int dest, unsigned int* field)
{
    unsigned int low[64];
    unsigned int high[64];
    long flag = 1;
    unsigned int words = field[0];
    unsigned int limit = field[1];
    unsigned int index;
    unsigned int* out = (unsigned int*)dest;
    if (field[2] != 2)
    {
        return 0;
    }
    if ((int)shift < 0 || (int)shift > (int)limit)
    {
        flag = 0;
    }
    ShiftLimbsByBits(source, shift, low, words);
    ShiftLimbsByBits(source, shift - limit, high, words);
    for (index = 0; index < words; index = index + 1)
    {
        out[index] = high[index] | low[index];
    }
    out[words - 1] &= field[0x4a];
    return flag;
}

// Retail: 0x06ac3790
long __stdcall Movie_PowFieldByBitScan(unsigned int* base, int dest, unsigned int* field)
{
    unsigned int power[64];
    unsigned int squared[64];
    unsigned int exponent = field[1] - 1;
    unsigned long bit = 0;
    int bitIndex;
    long ok;
    _BitScanReverse(&bit, exponent | 1);
    bitIndex = (int)bit;
    if (Movie_FieldLimbsAreZero((int)base, (int*)field) != 0)
    {
        return 0;
    }
    // FUN_06ac3140 always returns 1, so retail's failure test is never taken.
    Movie_MoveBytes(power, base, Movie_GroupBytes((int*)field, 1));
    for (;;)
    {
        ok = 1;
        for (;;)
        {
            if (bitIndex == 0)
            {
                if (ok == 0)
                {
                    return 0;
                }
                if (Movie_ShiftFieldLimbs(power, 1, dest, field) == 0)
                {
                    return 0;
                }
                return 1;
            }
            if (ok != 0)
            {
                unsigned int shifted = exponent >> (unsigned int)bitIndex;
                if (Movie_ShiftFieldLimbs(power, shifted, (int)squared, field) != 0 &&
                    Movie_MultiplyBinaryField(power, squared, power, field) != 0)
                {
                    ok = 1;
                }
                else
                {
                    ok = 0;
                }
            }
            else
            {
                ok = 0;
            }
            bitIndex = bitIndex - 1;
            if (((exponent >> (unsigned int)bitIndex) & 1) != 0)
            {
                break;
            }
            if (ok == 0)
            {
                return 0;
            }
        }
        if (ok == 0)
        {
            return 0;
        }
        if (Movie_ShiftFieldLimbs(power, 1, (int)power, field) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyBinaryField(power, base, power, field) == 0)
        {
            return 0;
        }
    }
}

// Retail: 0x06ac38d0
long __stdcall Movie_MultiplyBinaryField(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int* field)
{
    unsigned int copy2Raw[257];
    unsigned int copy1Raw[257];
    unsigned int* copy2 = copy2Raw + 1;
    unsigned int* copy1 = copy1Raw + 1;
    unsigned int shift = field[0x49];
    unsigned int count = field[0];
    unsigned short* pairs = (unsigned short*)field[7];
    unsigned int pairCount = field[6];
    unsigned int complement = 0x20 - shift;
    long square;
    unsigned int index;
    if (field[2] != 2)
    {
        return 0;
    }
    for (index = 0; index < count; index = index + 1)
    {
        unsigned int word2 = right[index];
        unsigned int word1 = left[index];
        copy2[index] = word2;
        copy1[index] = word1;
        product[index] = word2 & word1;
    }
    square = Movie_ShiftFieldLimbs(product, 1, (int)product, field);
    {
        unsigned int ret1 = ShiftLimbs(copy1, 0 - shift, copy1 + count, (int)count);
        unsigned int ret2 = ShiftLimbs(copy2, 0 - shift, copy2 + count, (int)count);
        if (shift != 0)
        {
            // ORs into the last copied dword (index Count - 1), not [Count].
            copy1[(int)count - 1] |= Movie_Shl(ret1, complement);
            copy2[(int)count - 1] |= Movie_Shl(ret2, complement);
        }
    }
    if (left != right)
    {
        unsigned int pair;
        for (pair = 0; pair < pairCount; pair = pair + 1)
        {
            unsigned int bitsA = pairs[0];
            unsigned int bitsB = pairs[1];
            unsigned int shiftA = bitsA & 0x1f;
            unsigned int shiftB = bitsB & 0x1f;
            unsigned int baseA = bitsA >> 5;
            unsigned int baseB = bitsB >> 5;
            unsigned int invA = 0x1f - shiftA;
            unsigned int invB = 0x1f - shiftB;
            unsigned int limb;
            pairs = pairs + 2;
            for (limb = 0; limb < count; limb = limb + 1)
            {
                unsigned int ia = baseA + limb;
                unsigned int ib = baseB + limb;
                unsigned int left1 = Movie_Shl(copy1[ia + 1] << 1, invA) | Movie_Shr(copy1[ia], shiftA);
                unsigned int right1 = Movie_Shl(copy2[ib + 1] << 1, invB) | Movie_Shr(copy2[ib], shiftB);
                unsigned int left2 = Movie_Shl(copy2[ia + 1] << 1, invA) | Movie_Shr(copy2[ia], shiftA);
                unsigned int right2 = Movie_Shl(copy1[ib + 1] << 1, invB) | Movie_Shr(copy1[ib], shiftB);
                product[limb] ^= (left1 & right1) ^ (left2 & right2);
            }
        }
    }
    product[count - 1] &= field[0x4a];
    return square != 0 ? 1 : 0;
}

// Retail: 0x06ac3b80
long __stdcall Movie_TraceFieldLimbs(unsigned int* source, unsigned int* dest, unsigned int* field)
{
    unsigned int kind = field[2];
    unsigned int words = field[0];
    unsigned int bits = field[1];
    unsigned int shift = field[0x49];
    if (kind == 2)
    {
        unsigned int parity = 0;
        unsigned int index = 0;
        unsigned int* out = dest;
        if (bits != 0)
        {
            do
            {
                unsigned int wordIndex = index >> 5;
                unsigned int bit = index & 0x1f;
                unsigned int taken = Movie_Shr(source[wordIndex], bit) & 1;
                unsigned int cleared;
                unsigned int written;
                parity = parity ^ taken;
                cleared = ~(Movie_Shl((~parity) & 1, bit));
                written = Movie_Shl(parity & 1, bit);
                out[wordIndex] = (cleared & out[wordIndex]) | written;
                index = index + 1;
            } while (index != bits);
        }
        {
            unsigned int* last = (unsigned int*)((unsigned char*)out + words * 4 - 4u);
            unsigned int masked = Movie_Shr(Movie_Shl(*last, shift), shift);
            *last = masked;
        }
        return parity == 0 ? 1 : 0;
    }
    if (kind != 3)
        return 0;

    unsigned int local[64];
    unsigned int bitPlace = field[8];
    unsigned int bitWord = bitPlace >> 5;
    unsigned int bitMask = 1u << (bitPlace & 0x1f);
    long ok;
    unsigned int* slot;
    ZeroBytes(local, Movie_GroupBytes((int*)field, 1));
    ok = 1;
    ZeroBytes(dest, Movie_GroupBytes((int*)field, 1));
    slot = local + bitWord;
    *slot = bitMask;
    if (bits != 1)
    {
        unsigned int left = bits - 1;
        do
        {
            if (ok != 0 &&
                Movie_MultiplyFieldLimbs(local, local, local, field) != 0 &&
                Movie_MultiplyFieldLimbs(dest, dest, dest, field) != 0 &&
                Movie_MultiplyThenAddField(local, source, dest, dest, field) != 0)
            {
                ok = 1;
            }
            else
            {
                ok = 0;
            }
            *slot = *slot ^ bitMask;
            left = left - 1;
        } while (left != 0);
    }
    if (ok != 0 &&
        Movie_MultiplyThenAddField(dest, dest, dest, local, field) != 0 &&
        Movie_FieldLimbsEqual((int)local, (int)source, (int*)field) != 0)
    {
        return 1;
    }
    return 0;
}

// The 0x304-byte block of FUN_06ac3d40. The kind-1 products and then the Span-limb dividend
// of ones live in Dividend; Movie_DivideLimbs writes its quotient and remainder after it.
// Retail size 0x304.
struct MovieModulusBuildBlock
{
    unsigned int Dividend[0x60];
    unsigned int Quotient[0x21];
    unsigned int Remainder[0x40];
};

long __stdcall Movie_BuildModulusRecord(unsigned int* limbs,unsigned int count, unsigned int flag, unsigned int* record)
{
    MovieModulusBuildBlock* buildBlock = static_cast<MovieModulusBuildBlock*>(Movie_AllocateBlock(sizeof(MovieModulusBuildBlock)));
    long result = 0;
    unsigned int* wide;
    unsigned int* half;
    unsigned int halfWord;
    unsigned int inv;
    unsigned int byteCount;
    if (buildBlock == 0)
    {
        return 0;
    }
    unsigned int* block = buildBlock->Dividend;
    if (count == 0 || limbs[count - 1] == 0)
    {
        g_MovieGraphCode = 1;
    }
    else
    {
        wide = FindWindowSlot(count);
        half = FindWindowSlot((count + 1) >> 1);
        if (wide == 0 || half == 0 || count > 0x40)
        {
            g_MovieGraphCode = 3;
        }
        else
        {
            halfWord = *half;
            record[0x44] = flag;
            record[0x41] = halfWord * 2;
            record[0x42] = (unsigned int)wide;
            record[0x40] = count;
            record[0x43] = (unsigned int)half;
            byteCount = count << 2;
            Movie_MoveBytes(record, limbs, byteCount);
            Movie_MoveBytes(record + 0x410, limbs, byteCount);
            record[0x450] = count;
            StoreLeadingReciprocal((int)limbs, count, record + 0x45);
            if ((~limbs[0] & 1) == 0)
            {
                unsigned int step = 5;
                unsigned int limb = limbs[0];
                inv = limb + (((limb + 1) >> 2) * 8u);
                do
                {
                    step = step + step;
                    inv = inv * (2 - inv * limb);
                } while ((int)step < 0x20);
            }
            else
            {
                inv = 0;
            }
            record[0x47] = inv;
            if (flag == 1)
            {
                unsigned int* cursor;
                unsigned int* high;
                unsigned int* table;
                unsigned int left;
                if (inv == 0)
                {
                    g_MovieGraphCode = 2;
                    goto Done;
                }
                record[0x37f] = inv;
                block[count] = Movie_StoreScaledLimbs((int)record, inv, block, (int)count);
                if (halfWord != 1)
                {
                    left = halfWord - 1;
                    cursor = block + 1;
                    high = block + count + 1;
                    table = record + 0x380;
                    do
                    {
                        unsigned int mixed = 0 - (cursor[0] * inv);
                        unsigned int produced;
                        *table = mixed;
                        produced = Movie_AddScaledLimbs((int)record, mixed, cursor, (int)count);
                        cursor = cursor + 1;
                        *high = produced;
                        high = high + 1;
                        table = table + 1;
                        left = left - 1;
                    } while (left != 0);
                }
                Movie_EvaluateWindow(record + 0x37f, halfWord, record + 0x39f, (unsigned char*)(record + 0x40c), half);
                Movie_SplitLimbs(block + halfWord, count, record + 0x29d, half);
            }
            {
                unsigned int span = halfWord + count;
                unsigned int shift = record[0x46];
                unsigned int* ones = block;
                unsigned int fill = span;
                unsigned int* quotient;
                unsigned int* remainder;
                unsigned int one = 1;
                if (span != 0)
                {
                    while (fill != 0)
                    {
                        *ones = 0xffffffff;
                        ones = ones + 1;
                        fill = fill - 1;
                    }
                }
                block[span - 1] = Movie_Shr(0xffffffff, shift);
                quotient = buildBlock->Quotient;
                remainder = buildBlock->Remainder;
                Movie_DivideLimbs(block, span, limbs, (int)count, record + 0x45, (unsigned int)quotient, remainder);
                Movie_EvaluateWindow(quotient, halfWord, record + 0x20c, (unsigned char*)(record + 0x279), half);
                ShiftLimbs(quotient, 0xffffffff, record + 0x27d, (int)halfWord);
                if (*remainder == 0xffffffff)
                {
                    AddLimbs(remainder, (int)count, &one, 1, (int)remainder);
                }
                else
                {
                    *remainder = *remainder + 1;
                }
                SubtractLimbs(record, remainder, (int)remainder, (int)count);
                Movie_SplitLimbs(remainder, count, record + 0x12a, half);
                Movie_SplitLimbs(record, count, record + 0x48, half);
                one = 1;
                Movie_ReduceModulo(&one, 1, record + 0x451, record);
                result = 1;
            }
        }
    }
Done:
    Movie_FreeBlock(buildBlock);
    return result;
}
