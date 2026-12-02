// Declarations of the movie.dll crypto library: field arithmetic, limb kernels, modular
// exponentiation, random streams, RC4, MD4 and SHA-1.
//
// One section per crypto source file, in the order below. The retail address is on each
// definition in the .cpp files; calling conventions follow the retail listing.
//
// Retail: movie.dll, the DRM crypto library linked into it.

#pragma once

#include <windows.h>
#include <stddef.h>

// ---- MovieFieldOps ----

// Declarations of the finite-field arithmetic of the movie.dll crypto library and of the field
// context behind IWMAuthorizer::GetSharedData.
//
// MovieField describes one field (kind 1 is arithmetic modulo a number, kinds 2 and 3 are binary
// fields), MovieFieldRecord a pair of field elements and MovieFieldContext the 0x439C-byte
// object built from the constants in the retail image. The retail address of each function is on
// its definition.
//
// Retail: movie.dll, the field arithmetic cluster.


// The field descriptor Movie_BindFieldHeader (FUN_06ac32b0) fills. The Field / FieldWords
// arguments of the field helpers point at one; they read it as dwords (Field[0], Field[2], ...).
// Kind 1 is arithmetic modulo the record at Modulus. Kinds 2 and 3 are the XOR-based kinds:
// their adds are XOR, kind 2 multiplies through Pairs, kind 3 through shiftXorModulus.
struct MovieField
{
    unsigned int limbCount;            // +0x000 dwords per group (Movie_GroupBytes, FUN_06ac3110 / 3140)
    unsigned int bitCount;             // +0x004 1 for kind 1; the bit count walked by kinds 2 and 3 (FUN_06ac36d0, 3b80)
    unsigned int kind;                 // +0x008 1, 2 or 3; every helper switches on it
    unsigned int* scratch;             // +0x00C kind 1: Scratch of Movie_MultiplyModulo (FUN_06ac3490)
    unsigned int* modulus;             // +0x010 kind 1: modulus record (FUN_06ac3d40)
    unsigned int Field_0x14;           // +0x014 no reader or writer in the port
    unsigned int pairCount;            // +0x018 kind 2: entries at Pairs (FUN_06ac38d0)
    unsigned short* pairs;             // +0x01C kind 2: two bit positions per entry (FUN_06ac38d0); 0 after FUN_06ac32b0
    unsigned int traceBit;             // +0x020 kind 3: the single set bit FUN_06ac3b80 starts from; 0 after FUN_06ac32b0
    unsigned int shiftXorModulus[0x40]; // +0x024 kind 3: Modulus of MultiplyLimbsShiftXor (FUN_06ac3490, 3300)
    unsigned int topShift;             // +0x124 kinds 2 and 3: unused high bits of the last limb (FUN_06ac38d0, 3b80)
    unsigned int topMask;              // +0x128 kind 2: mask ANDed into the last limb (FUN_06ac36d0, 38d0)
    unsigned int one[0x40];            // +0x12C the field's one: kind 1 copies the modulus record's at +0x1144 (FUN_06ac32b0)
};

static_assert(offsetof(MovieField, kind) == 0x8, "FUN_06ac3490 reads [field+8]");
static_assert(offsetof(MovieField, modulus) == 0x10, "FUN_06ac30a0 passes [field+0x10] as the modulus");
static_assert(offsetof(MovieField, pairs) == 0x1C, "FUN_06ac32b0 zeros field+0x1C");
static_assert(offsetof(MovieField, traceBit) == 0x20, "FUN_06ac32b0 zeros field+0x20");
static_assert(offsetof(MovieField, shiftXorModulus) == 0x24, "FUN_06ac3490 passes field+0x24");
static_assert(offsetof(MovieField, topShift) == 0x124, "FUN_06ac38d0 reads [field+0x124]");
static_assert(offsetof(MovieField, topMask) == 0x128, "FUN_06ac36d0 ANDs [field+0x128]");
static_assert(offsetof(MovieField, one) == 0x12C, "FUN_06ac32b0 copies into field+0x12C");
static_assert(sizeof(MovieField) == 0x22C, "field+0x22C is the next member of the 0x439C context");

// The record Movie_CommitFieldPair (FUN_06ac8200) fills. The FieldHolder / FieldBlock arguments
// point at one; the helpers fetch the descriptor from its first dword.
struct MovieFieldRecord
{
    MovieField* field;       // +0x000 stored by FUN_06ac8200
    unsigned int left[0x40];  // +0x004 copy of FUN_06ac8200's Left
    unsigned int right[0x40]; // +0x104 copy of FUN_06ac8200's Right
};

static_assert(offsetof(MovieFieldRecord, left) == 0x4, "FUN_06ac8200 copies Left to record+4");
static_assert(offsetof(MovieFieldRecord, right) == 0x104, "FUN_06ac8200 copies Right to record+0x104");
static_assert(sizeof(MovieFieldRecord) == 0x204, "the descriptor follows the record in the 0x439C context");

// The 0x439C-byte object FUN_06ac2910 allocates and FUN_06ac2970 fills from the six
// five-limb constants at .rdata:06ada788..06ada7ec.
struct MovieFieldContext
{
    unsigned int modulusLimbs[5];      // +0x0000 06ada788; source of the modulus record
    unsigned int pairLeft[5];          // +0x0014 06ada7b0 reduced; Left of FUN_06ac8200
    unsigned int pairRight[5];         // +0x0028 06ada7c4 reduced; Right of FUN_06ac8200
    unsigned int element[10];          // +0x003C 06ada7d8 and 06ada7ec reduced; checked by FUN_06ac8010, expanded by FUN_06ac5d70
    unsigned int divisor[5];           // +0x0064 06ada79c; source of divisorReciprocal
    unsigned int modulus[0x491];       // +0x0078 modulus record built by FUN_06ac3d40
    unsigned int scratch[0x8C7];       // +0x12BC Field.Scratch (0x231C bytes)
    MovieFieldRecord record;          // +0x35D8
    MovieField field;                 // +0x37DC
    unsigned int divisorCount;         // +0x3A08 5
    unsigned int divisorReciprocal[2]; // +0x3A0C StoreLeadingReciprocal of Divisor
    unsigned int rows[0x262];          // +0x3A14 table filled by FUN_06ac5d70, read by FUN_06ac5610
};

static_assert(offsetof(MovieFieldContext, divisor) == 0x64, "FUN_06ac2970 copies 06ada79c to object+0x64");
static_assert(offsetof(MovieFieldContext, modulus) == 0x78, "FUN_06ac2b90 passes object+0x78 as the modulus");
static_assert(offsetof(MovieFieldContext, scratch) == 0x12BC, "FUN_06ac2970 binds object+0x12BC as the scratch");
static_assert(offsetof(MovieFieldContext, record) == 0x35D8, "FUN_06ac2b90 passes object+0x35D8 as the record");
static_assert(offsetof(MovieFieldContext, field) == 0x37DC, "FUN_06ac2970 binds the descriptor at object+0x37DC");
static_assert(offsetof(MovieFieldContext, divisorCount) == 0x3A08, "FUN_06ac2970 stores 5 at object+0x3A08");
static_assert(offsetof(MovieFieldContext, rows) == 0x3A14, "FUN_06ac2b90 passes object+0x3A14 to FUN_06ac2b60");
static_assert(sizeof(MovieFieldContext) == 0x439C, "operator new(0x439C) in FUN_06ac2910");

// Field-arithmetic helpers for the COM object at vtable PTR_FUN_06ada770.
// FUN_06ac1e50 (PlayMovie, approach 0) installs an IServiceProvider at
// g_ServiceProvider. QueryService (FUN_06ac1b60) builds that object, and its
// vtable slot +0x14 (FUN_06ac2549) works through an MovieFieldHolder: the constructor,
// HresultIfNonZeroLocked, RecoverFieldLimbsLocked, MapFieldLimbsLocked and ReleaseFieldContext
// (FUN_06ac2ae0 / 28e0 / 3060 / 2e40 / 2b30).
// The rest of this file is that cluster calling itself.

// DAT_06ae0960, the CRITICAL_SECTION these helpers take. DAT_06ae0978 is the
// one-shot init flag. DAT_06ae097c is the status dword FUN_06ac3d40 writes.
extern CRITICAL_SECTION g_MovieGraphLock;
extern int g_MovieGraphLockInit;
extern int g_MovieGraphCode;

// The four-byte object FUN_06ac2549 keeps on its stack at [EBP-4]: a pointer to the field
// context. Its functions are thiscall with ECX = the object. The owner calls
// ReleaseFieldContext itself at each exit; there is no destructor.
struct MovieFieldHolder
{
    // FUN_06ac2ae0. Lazy-inits the lock, then AllocateFieldContext under it.
    MovieFieldHolder();

    // FUN_06ac2b30. Under the lock, frees the context when it is nonzero. The pointer is not
    // cleared.
    void  ReleaseFieldContext();

    // FUN_06ac28e0. EnterCriticalSection, HresultIfNonZero, Leave.
    long  HresultIfNonZeroLocked();

    // FUN_06ac2e40. RET 0xC. MapFieldLimbs under the lock.
    long  MapFieldLimbsLocked(unsigned int* inLimbs, unsigned int* seed, unsigned int* outLimbs);

    // FUN_06ac3060. RET 0xC. RecoverFieldLimbs under the lock.
    long  RecoverFieldLimbsLocked(unsigned int* baseLimbs, unsigned int* groups, unsigned int* outWords);

private:
    // FUN_06ac2910. Allocates 0x439C and fills it, or stores 0.
    void  AllocateFieldContext();

    // FUN_06ac28c0. 0 -> 0x80004005, nonzero -> 0.
    long  HresultIfNonZero();

    // FUN_06ac2b90. RET 0xC. Four groups of five limbs into OutLimbs.
    long  MapFieldLimbs(unsigned int* inLimbs, unsigned int* seed, unsigned int* outLimbs);

    // FUN_06ac2e80. RET 0xC. Inverse of the map; HRESULT from the low-half store.
    long  RecoverFieldLimbs(unsigned int* baseLimbs, unsigned int* groups, unsigned int* outWords);

    MovieFieldContext* m_Context; // +0x00 operator new(0x439C), or 0
};

static_assert(sizeof(MovieFieldHolder) == 4, "FUN_06ac2549 reserves one dword at [EBP-4]");

// FUN_06ac2690. stdcall, RET 0xC. Up to 100 rounds; 1 only when a witness is found.
long __stdcall Movie_SearchFieldWitness(unsigned int* seed, unsigned int* element, unsigned int* fieldBlock);

// FUN_06ac2870. stdcall, RET 0x10. Copies Count dwords (Count <= 5) and calls 0x06ac4e20.
long __stdcall Movie_CopyAndReduceLimbs(unsigned int* src, unsigned int count, unsigned int* dst, unsigned int* modulus);

// FUN_06ac2970. stdcall, RET 0x1C. 0 on success, 0x80070057 or 0x80004005 otherwise.
long __stdcall Movie_BuildFieldContext(MovieFieldContext* object,unsigned int* limbsA, unsigned int* limbsB, unsigned int* limbsC, unsigned int* limbsD, int nonNullA, int nonNullB);

// FUN_06ac2b60. stdcall, RET 0x14. Forwards to FUN_06ac5610 with 4 and 0x3C inserted.
long __stdcall Movie_ReduceWithFixedWidth(void* base, void* exponent, int exponentCount, void* dest, void* fieldHolder);

// FUN_06ac2de0. stdcall, RET 0x14. Five stack arguments (the decompiled signature shows one).
long __stdcall Movie_ReduceExpandedRows(unsigned int* value, void* exponent, int exponentCount, void* dest, void* fieldHolder);

// FUN_06ac3000. stdcall, RET 0xC. Always returns 1. Copies four dwords out.
long __stdcall Movie_StoreLowFourLimbs(unsigned int* source, unsigned int* dest, int* holder);

// FUN_06ac30a0. stdcall, RET 0x10. Kind 1 adds modulo; kinds 2 and 3 XOR.
long __stdcall Movie_AddFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* sum, int* field);

// FUN_06ac3170. stdcall, RET 0x10. Unary-by-kind on Right, then multiply by Left.
long __stdcall Movie_MultiplyAfterUnary(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* field);

// FUN_06ac31d0. stdcall, RET 0xC. 1 when the Count-dword spans compare equal.
long __stdcall Movie_FieldLimbsEqual(int left, int right, int* field);

// FUN_06ac3220. stdcall, RET 0xC. Embeds a signed integer; negative values are negated.
long __stdcall Movie_SetFieldFromSigned(unsigned int value, unsigned int* dest, int* field);

// FUN_06ac32b0. stdcall, RET 0xC. Returns 1. EAX is set before REP MOVSD.
long __stdcall Movie_BindFieldHeader(int modulus, int stored, int* field);

// FUN_06ac3300. stdcall, RET 0xC. Kind 1 binary gcd or compare-to-1; kind 2 power; kind 3 shift-xor.
long __stdcall Movie_FieldUnaryByKind(unsigned int* source, unsigned int* dest, unsigned int* field);

// FUN_06ac3450. stdcall, RET 0x8. 1 when every Count dword is 0.
long __stdcall Movie_FieldLimbsAreZero(int element, int* field);

// FUN_06ac3490. stdcall, RET 0x10. Kind 1 multiply-modulo; kind 2 binary multiply; kind 3 shift-xor.
long __stdcall Movie_MultiplyFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int* field);

// FUN_06ac3500. stdcall, RET 0x14. Product of Left and Right, then add Addend.
long __stdcall Movie_MultiplyThenAddField(unsigned int* left, unsigned int* right, unsigned int* addend, unsigned int* dest, unsigned int* field);

// FUN_06ac3570. stdcall, RET 0xC. Kind 1 negates modulo; kinds 2 and 3 copy.
long __stdcall Movie_NegateFieldLimbs(unsigned int* source, unsigned int* dest, int* field);

// FUN_06ac35c0. stdcall, RET 0xC. Kind 1 square; kind 2 shift; kind 3 repeated self-multiply.
unsigned int __stdcall Movie_SquareFieldLimbs(unsigned int* source, unsigned int* dest, unsigned int* field);

// FUN_06ac3660. stdcall, RET 0x10. Kind 1 subtracts modulo; kinds 2 and 3 XOR.
long __stdcall Movie_SubtractFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* difference, int* field);

// FUN_06ac36d0. stdcall, RET 0x10. Two shifts, OR, mask of the last limb. Kind 2 only.
long __stdcall Movie_ShiftFieldLimbs(unsigned int* source, unsigned int shift, int dest, unsigned int* field);

// FUN_06ac3790. stdcall, RET 0xC. Binary exponentiation from the high bit of (field[1] - 1).
long __stdcall Movie_PowFieldByBitScan(unsigned int* base, int dest, unsigned int* field);

// FUN_06ac38d0. stdcall, RET 0x10. Kind-2 product: AND plus the pair cross terms.
long __stdcall Movie_MultiplyBinaryField(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int* field);

// FUN_06ac3b80. stdcall, RET 0xC. Kind 2 writes bit parity; kind 3 checks the iterated product.
long __stdcall Movie_TraceFieldLimbs(unsigned int* source, unsigned int* dest, unsigned int* field);

// FUN_06ac3d40. stdcall, RET 0x10. Count and Flag are the immediates pushed
// by FUN_06ac2970 (5 and 1); the body uses them as integers, not pointers.
// Builds the modulus record. 1 on success, else 0.
long __stdcall Movie_BuildModulusRecord(unsigned int* limbs, unsigned int count, unsigned int flag, unsigned int* record);

// 0x06ac3110. RET 0xC. Zeros Groups * Field[0] dwords and returns 1.
long __stdcall Movie_ZeroFieldGroups(unsigned int* dest, int groups, int* field);

// 0x06ac3140. RET 0x10. Copies Groups * Field[0] dwords from Source to Dest and returns 1.
long __stdcall Movie_CopyFieldGroups(unsigned int* source, unsigned int* dest, int groups, int* field);

// ---- MovieField ----

// Declarations of the modular and division arithmetic of the movie.dll crypto library: add,
// subtract, negate, shift and multiply modulo a number, reduction, and limb division.
//
// MovieModScratch is the scratch block of the modular multiply and of the reduction. Each body
// is in MovieField.cpp and the retail address is on the definition. Calling conventions match
// the listing RET n.
//
// Retail: movie.dll, the modular arithmetic code.


// The 0x231C-byte scratch of the modular multiply (0x06ac4160, 4250, 42e0) and of
// ReduceLimbsModulo (0x06ac45a0); either allocates one when its Scratch argument is null.
// The multiply writes the double-width product at Product and passes the same block on,
// so the reduction's copy of its Source into Product is in place. Members run up to the next one.
struct MovieModScratch
{
    unsigned int leftWindow[0x144];       // +0x0000 0x06ac4160: Movie_EvaluateWindow of Left
    unsigned int leftMark[0xA];           // +0x0510 its mark bytes
    unsigned int rightWindow[0x145];      // +0x0538 the second operand's window (Movie_AlignDword may start it one dword later)
    unsigned int rightMark[0xA];          // +0x0A4C its mark bytes
    unsigned int product[0x289];          // +0x0A74 product of the multiply; ReduceLimbsModulo's Input
    unsigned int tempA[0x80];             // +0x1498 ReduceLimbsModulo
    unsigned int tempB[0x80];             // +0x1698 ReduceLimbsModulo
    unsigned int shifted[0x80];           // +0x1898 ReduceLimbsModulo: the input shifted by the record's shift
    unsigned int reduceProduct[0xD8];     // +0x1A98 ReduceLimbsModulo: low window product
    unsigned int reduceProductHigh[0xD8]; // +0x1DF8 ReduceLimbsModulo: high window product (reduceProduct + 0x360)
    unsigned int pairBase[0x6D];          // +0x2158 ReduceLimbsModulo: window of the partial result
    unsigned int pairTail[4];             // +0x230C its mark bytes
};

static_assert(offsetof(MovieModScratch, leftMark) == 0x510, "LEA [scratch+0x510] in 0x06ac4160");
static_assert(offsetof(MovieModScratch, rightWindow) == 0x538, "LEA [scratch+0x538] in 0x06ac4160 and 0x06ac4250");
static_assert(offsetof(MovieModScratch, rightMark) == 0xA4C, "LEA [scratch+0xa4c] in 0x06ac4160 and 0x06ac4250");
static_assert(offsetof(MovieModScratch, product) == 0xA74, "LEA [scratch+0xa74] in 0x06ac4160, 4250, 42e0 and 45a0");
static_assert(offsetof(MovieModScratch, tempA) == 0x1498, "LEA [scratch+0x1498] in 0x06ac45a0");
static_assert(offsetof(MovieModScratch, tempB) == 0x1698, "LEA [scratch+0x1698] in 0x06ac45a0");
static_assert(offsetof(MovieModScratch, shifted) == 0x1898, "LEA [scratch+0x1898] in 0x06ac45a0");
static_assert(offsetof(MovieModScratch, reduceProduct) == 0x1A98, "LEA [scratch+0x1a98] in 0x06ac45a0");
static_assert(offsetof(MovieModScratch, reduceProductHigh) == 0x1DF8, "0x1a98 + 0x360 in 0x06ac45a0");
static_assert(offsetof(MovieModScratch, pairBase) == 0x2158, "LEA [scratch+0x2158] in 0x06ac45a0");
static_assert(offsetof(MovieModScratch, pairTail) == 0x230C, "LEA [scratch+0x230c] in 0x06ac45a0");
static_assert(sizeof(MovieModScratch) == 0x231C, "PUSH 0x231c before Movie_AllocateBlock in 0x06ac4160 and 0x06ac45a0");

// 0x06ac4080. RET 0xC.
unsigned int __stdcall Movie_CopyOrReduceField(unsigned int* source, unsigned int* dest, unsigned int* modulus);

// 0x06ac40e0. RET 0x10.
void __stdcall Movie_AddModulo(unsigned int* left, unsigned int* right, unsigned int* sum, unsigned int* modulus);

// 0x06ac4160. RET 0x14. Scratch may be null; this function then allocates it.
void __stdcall Movie_MultiplyModulo(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* modulus, unsigned int* scratch);

// 0x06ac4250. RET 0x18. Scratch is the caller's buffer.
void __stdcall Movie_MultiplyFactorModulo(unsigned int* source, unsigned int* factor, unsigned int* factorTail, unsigned int* dest, unsigned int* modulus, unsigned int* scratch);

// 0x06ac42e0. RET 0x1C. The four terms are forwarded to the product kernel.
void __stdcall Movie_MultiplyTermsModulo(unsigned int* termA, unsigned int* termB, unsigned int* termC, unsigned int* termD, unsigned int* dest, unsigned int* modulus, unsigned int* scratch);

// 0x06ac4340. RET 0xC.
void __stdcall Movie_NegateModulo(unsigned int* source, unsigned int* dest, unsigned int* modulus);

// 0x06ac4390. RET 0x10. BitCount is a signed shift.
void __stdcall Movie_ShiftModulo(unsigned int* source, int bitCount, unsigned int* dest, unsigned int* modulus);

// 0x06ac4550. RET 0x10.
void __stdcall Movie_SubtractModulo(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* modulus);

// 0x06ac4db0. RET 0x10. Bound[0] is the split limit; Bound is also passed through.
void __stdcall Movie_SplitLimbs(unsigned int* source, unsigned int count, unsigned int* dest, unsigned int* bound);

// 0x06ac4e20. RET 0x10. 0 if the workspace allocation fails, 1 otherwise.
long __stdcall Movie_ReduceModulo(unsigned int* source, unsigned int count, unsigned int* dest, unsigned int* modulus);

// 0x06ac4f40. cdecl.
void __cdecl Movie_InitForProcessor();

// 0x06ac4f80. RET 0x4.
void* __stdcall Movie_AllocateBlock(unsigned int size);

// 0x06ac4fb0. RET 0x4.
void __stdcall Movie_FreeBlock(void* block);

// 0x06ac4fd0. RET 0x10. High half of the reciprocal product.
unsigned int __stdcall Movie_EstimateQuotient(unsigned int carry, unsigned int top, unsigned int second, unsigned int* reciprocal);

// 0x06ac5050. RET 0x14. Dividend is (High << 32) | Low.
void __stdcall Movie_DivideDoubleWord(unsigned int low, unsigned int high, unsigned int divisor, int* quotient, int* remainder);

// 0x06ac5090. RET 0x1C. Quotient may be 0. Returns the remainder's significant length, or 0 on error.
int __stdcall Movie_DivideLimbs(unsigned int* dividend, unsigned int dividendCount, unsigned int* divisor, int divisorCount, unsigned int* reciprocal, unsigned int quotient, unsigned int* remainder);

// ---- MovieFieldHigh ----

// Declarations of the limb and field helpers of the movie.dll crypto library: bit length, shifts,
// compare, add and subtract, the window table, shift-xor multiplication for binary fields, and
// the binary gcd.
//
// Bodies are in MovieFieldHigh.cpp. The retail address is on each definition and the calling
// conventions match the listing RET n.
//
// Retail: movie.dll, the limb and field helpers.

// 0x06ac8d40. RET 0x8. Strips leading zero limbs, then BSR. Returns the bit length.
int __stdcall LimbBitLength(int limbs, int count);

// 0x06ac8bd0. RET 0x10. In-place shift by a signed count in -32..32. Returns the spilled bits.
unsigned int __stdcall ShiftLimbs(unsigned int* source, unsigned int bitCount, unsigned int* dest, int count);

// 0x06ac8b30. RET 0x10. Shift by an arbitrary bit count: bit shift, then a whole-limb slide.
void __stdcall ShiftLimbsByBits(unsigned int* source, unsigned int bitCount, unsigned int* dest, unsigned int count);

// 0x06ac8a90. RET 0x10. Magnitude compare. 1 if Left is greater, -1 if Right is greater, 0 if equal.
long __stdcall CompareLimbs(int left, unsigned int leftCount, int right, int rightCount);

// 0x06ac89d0. RET 0x10. Subtracts Count limbs. Returns the borrow in EAX.
long __stdcall SubtractLimbs(unsigned int* minuend, unsigned int* subtrahend, int difference, int count);

// 0x06ac8500. RET 0x14. Adds RightCount limbs, then propagates the carry through Left. Returns the carry.
long __stdcall AddLimbs(unsigned int* left, int leftCount, unsigned int* right, int rightCount, int sum);

// 0x06ac54d0. RET 0xC. Normalizes the leading limbs and writes two dwords: reciprocal, then shift.
void __stdcall StoreLeadingReciprocal(int limbs, unsigned int count, unsigned int* reciprocal);

// 0x06aca7d0. RET 0x4. Fills the twelve window records: doubled widths, then products by 3^n.
void __stdcall FillWindowTable(unsigned int width);

// 0x06aca860. RET 0x4. The last window slot whose width is >= LimbCount.
unsigned int* __stdcall FindWindowSlot(unsigned int limbCount);

// 0x06ac9d20. RET 0x18. Shift-and-XOR the longer side into the shorter until one bit length is zero.
long __stdcall ReduceLimbsShiftXor(unsigned int* left, unsigned int leftBits, unsigned int* right, unsigned int rightBits, unsigned int* coefficient, unsigned int* remainder);

// 0x06ac9f60. RET 0x14. Bit-serial shift-XOR multiply of Left by Right, reduced by Modulus.
long __stdcall MultiplyLimbsShiftXor(int left, int right, unsigned int* product, int modulus, unsigned int modulusBits);

// 0x06ac6bb0. RET 0x10. Seeds the work buffer from the field, or hands the same buffers to 0x06ac7570.
// The fourth push is the scratch base.
long __stdcall SeedFieldWork(unsigned int* value, unsigned int* work, int* fieldHolder, unsigned int* upper);

// 0x06ac8010. RET 0x8. Multiplies the value through the two field factors at +4 and +0x104.
long __stdcall MultiplyByFieldFactors(unsigned int* value, int* fieldHolder);

// 0x06ac8190. RET 0x8. Kind 1 duplicates the constant at Field+0x10. Otherwise calls 0x06ac3110.
long __stdcall StoreFieldUnit(unsigned int* dest, int* fieldHolder);

// 0x06ac7210. RET 0x10. Field multiply of Left by Right through Scratch. Kind selects the factor chain.
long __stdcall MultiplyFieldLimbs(unsigned int* left, unsigned int* right, int* fieldHolder, unsigned int* scratch);

// 0x06ac5d70. RET 0x14. For each row, squares the work buffer, then keeps the row or stores the field unit.
long __stdcall CollectSquaredRows(unsigned int* value, int squareSteps, int rowCount, void* table, void* fieldHolder);

// 0x06ac8360. RET 0xC. Rewrites Dest until it compares below Source. Top limb comes from 0x06ac8300.
long __stdcall ReduceLimbsBelow(int source, unsigned char* dest, unsigned int count);

// 0x06aca0f0. RET 0x10. Shifts out factors of two and subtracts until one window is zero.
long __stdcall BinaryGcdLimbs(unsigned int* left, unsigned int* context, unsigned int* coefficient, unsigned int* result);

// 0x06aca470. RET 0xC. Squares Output and returns 1 when that square equals Input.
unsigned int __stdcall SquareLimbByKind(unsigned int* input, unsigned int* output, unsigned int* context);

// ---- MovieFieldMid ----

// Declarations of the division and field-element helpers of the movie.dll crypto library:
// division by one limb, field-element add and negate, window slot bookkeeping, and drawing a
// random limb below a bound.
//
// Bodies are in MovieFieldMid.cpp. The retail address is on each definition and the calling
// conventions match the listing RET n.
//
// Retail: movie.dll, the field-element helpers.

// 0x06ac52f0. RET 0x14. Divide Dividend by one limb. Quotient may be 0.
// Returns the remainder. The listing types the fifth argument int*; the body uses it as the length.
unsigned int __stdcall Movie_DivideByLimb(unsigned int* dividend, unsigned int divisorLimb, unsigned int* reciprocal, unsigned int quotient, int dividendCount);

// 0x06ac7570. RET 0xC. Copies the constant at Field+0x12c into the first two groups and zeros the next three.
// Scratch is the third argument the RET pops; the body never reads it.
long __stdcall Movie_LoadFieldOne(unsigned int* work, int* fieldHolder, unsigned int* scratch);

// 0x06ac75d0. RET 0x10. A zero tail at First+2*Count stores the field unit into Second.
// Otherwise Second's halves are First * u^2 and (First+Count) * u^3, where u is the unary of the tail.
long __stdcall Movie_ScalePairByTail(unsigned int* first, unsigned int* second, int* fieldHolder, unsigned int* scratch);

// 0x06ac7680. RET 0x14. Decrements the two window counters, then assigns the pair at +1 and -1.
void __stdcall Movie_RecordWindowSumDiff(unsigned int* sumSlot, unsigned int* diffSlot, int first, int second, int* state);

// 0x06ac7760. RET 0x14. Binds (First, Second) to a window slot. Sign selects copy or negate.
void __stdcall Movie_AssignWindowSlot(unsigned int* first, unsigned int* second, int slot, int* state, int sign);

// 0x06ac7e60. RET 0x8. Kind 1: both halves equal Field[4]. Otherwise the 2*Count limbs are zero.
// 0x06ac69a0 takes a nonzero EAX as success and skips the slot write.
long __stdcall Movie_FieldElementIsUnit(int limbs, int* fieldHolder);

// 0x06ac7f20. RET 0x10. Sign 1 copies two groups. Sign -1 runs 0x06ac7f80. Any other sign returns 0.
long __stdcall Movie_CopyOrNegatePair(unsigned int* source, unsigned int* dest, int* fieldHolder, int sign);

// 0x06ac78a0. RET 0x14. Sign is +1 or -1. Kinds 2 and 3 finish by XOR-mixing the stack buffers.
long __stdcall Movie_AddFieldElements(unsigned int* left, unsigned int* right, unsigned int* dest, int sign, unsigned int* fieldHolder);

// 0x06ac7f80. RET 0xC. Copies the low half. The high half is copied, negated, or added to the low half.
long __stdcall Movie_NegateFieldPair(unsigned int* source, unsigned int* dest, int* fieldHolder);

// 0x06ac8200. RET 0x10. Kind 1 rejects a zero witness. Kinds 2 and 3 reject a zero Right.
long __stdcall Movie_CommitFieldPair(unsigned int* left, unsigned int* right, unsigned int* fieldWords, unsigned int* record);

// 0x06ac8300. RET 0x8. Status 0x2D when Subtrahend < Minuend. Otherwise a value in that inclusive span.
unsigned int __stdcall Movie_DrawBoundedLimb(unsigned int minuend, unsigned int subtrahend);

// 0x06ac8410. RET 0xC. Status 0x30 when Source is not greater than 1 or its top limb is 0.
void __stdcall Movie_FillRandomBelow(int source, void* dest, unsigned int count);

// 0x06ac8490. RET 0x10. Buffer[i] += Source[i] * Scale. Returns the carry.
unsigned int __stdcall Movie_AddScaledLimbs(int source, unsigned int scale, unsigned int* buffer, int count);

// 0x06ac85c0. RET 0x10. Equal-length add. The listing pairs limbs; the carry out is 0 or 1.
long __stdcall Movie_AddLimbsCarry(unsigned int* left, unsigned int* right, int dest, int count);

// 0x06ac8630. RET 0x10. Buffer[i] -= Source[i] * Digit. Returns the borrow.
unsigned int __stdcall Movie_SubtractScaledLimbs(int source, unsigned int digit, unsigned int* buffer, int count);

// ---- MovieFieldRecord ----

// Declarations of the field-record and exponent helpers of the movie.dll crypto library: the
// record state machine, committing and queueing field slots, and exponentiation by window.
//
// Bodies are in MovieFieldRecord.cpp. The retail address is on each definition and the calling
// conventions match the listing RET n.
//
// Retail: movie.dll, the field-record and exponent code.

// 0x06ac61a0. RET 0x4. One step of the record state machine at stride 0x410.
void __stdcall Movie_AdvanceFieldRecordStates(int* context);

// 0x06ac69a0. RET 0x10. Depth at byte +0x11158 must be 0 or 1.
// *Context == 0 returns Slot and writes nothing. Every other path returns 0 or 1.
long __stdcall Movie_CommitFieldSlot(unsigned int* limbs, int slot, unsigned int* context, int sign);

// 0x06ac6a90. RET 0x10. A zero high half returns that test's EAX.
// A high half equal to Field+0x12c commits the slot. Otherwise queues a state-1 record.
long __stdcall Movie_QueueOrCommitFieldLimbs(unsigned int* limbs, unsigned int slot, unsigned int* context, unsigned int sign);

// 0x06ac6b70. RET 0x4. Returns the record index, then increments Context[2].
// While that count is 0x14, flushes through Movie_AdvanceFieldRecordStates.
int __stdcall Movie_AllocateFieldRecord(int* context);

// 0x06ac6c40. RET 0x14. Seeds Scratch + 5*n from Value, then multiplies Left by that seed.
long __stdcall Movie_SeedAndMultiplyLimbs(unsigned int* left, unsigned int* value, unsigned int* dest, unsigned int* fieldHolder, unsigned int* scratch);

// 0x06ac6c90. RET 0x14. Product of two values stored as limb pairs (base, base+n).
long __stdcall Movie_MultiplyPairedLimbs(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* fieldHolder, unsigned int* scratch);

// 0x06ac94c0. RET 0x14. Sliding-window exponentiation. Returns squares + multiplies.
int __stdcall Movie_ExponentiateByWindow(unsigned int* base, unsigned int* exponent, unsigned int exponentLimbs, unsigned int* dest, unsigned int* context);

// ---- MovieExp ----

// Declarations of modular reduction and sliding-window exponentiation for the movie.dll crypto
// library.
//
// Retail: movie.dll, the reduction and exponentiation code.

// 0x06ac45a0. RET 0x18. Modular reduction of a long integer.
long __stdcall ReduceLimbsModulo(unsigned int* source, unsigned int count, unsigned int mode, unsigned int* dest, unsigned int* modulus, void* scratch);

// 0x06ac5610. RET 0x1C. Signed sliding-window exponentiation.
long __stdcall ExponentiateSlidingWindow(void* base, int window, int span, void* exponent, int exponentCount, void* dest, void* fieldHolder);

// ---- MovieKaratsuba ----

// Declarations of the windowed multiplication of the movie.dll crypto library: Karatsuba
// products over windows of limbs, single-limb exponentiation, and the window evaluation.
//
// Bodies are in MovieKaratsuba.cpp. The retail address is on each definition and the calling
// conventions match RET n.
//
// Retail: movie.dll, the windowed multiply code.

// 0x06ac9a30. RET 0x10. One limb. Returns squares plus multiplies.
int __stdcall Movie_ExponentiateLimb(unsigned int* base, unsigned int exponent, unsigned int* dest, unsigned int* context);

// 0x06aca450. RET 0x8. Forwards the buffer to 0x06acca95 with two null pointers.
void __stdcall Movie_FillByteBuffer(unsigned char* buffer, unsigned int byteCount);

// 0x06aca890. RET 0x18. The loop at 0x06aca8dd is the body, not a separate entry.
void __stdcall Movie_MultiplyWindows(unsigned int* left, unsigned int* leftTail, unsigned int* right, unsigned int* rightTail, unsigned int* product, unsigned int* dispatch);

// 0x06aca920. RET 0x18. Karatsuba recombination of Groups blocks of three products.
void __stdcall Movie_FoldPartialProducts(unsigned int* products, unsigned int half, unsigned int groups, unsigned int slotWords, unsigned char* signLeft, unsigned char* signRight);

// 0x06acae10. RET 0x1C. The loop at 0x06acaeb5 is the body, not a separate entry.
void __stdcall Movie_MultiplyWindowCross(unsigned int* left, unsigned char* leftMark, unsigned int* right, unsigned char* rightMark, unsigned int* middle, unsigned int* product, unsigned int* dispatch);

// 0x06acb0a0. RET 0x14. Karatsuba split of Blocks operands below Top; one sign byte per block.
void __stdcall Movie_SubtractHalves(unsigned int* top, unsigned int half, unsigned int blocks, unsigned int stride, unsigned char* signs);

// 0x06acb290. RET 0x14. Copies Count limbs, zero-fills to Dispatch[0], then subtracts halves.
void __stdcall Movie_EvaluateWindow(unsigned int* source, unsigned int count, unsigned int* dest, unsigned char* destTail, unsigned int* dispatch);

// ---- MovieLimbArith ----

// Declarations of the limb arithmetic of the movie.dll crypto library between the field helpers
// and SHA-1: scaled stores, low-half and schoolbook multiplication, add and subtract with carry,
// and the extended Euclid.
//
// Each body is in MovieLimbArith.cpp. The retail address is on the definition.
//
// Retail: movie.dll, the wide limb arithmetic.

// 0x06ac86a0. RET 0x10. Dest[i] = Source[i] * Digit. Returns the high carry.
unsigned int __stdcall Movie_StoreScaledLimbs(int source, unsigned int digit, unsigned int* dest, int count);

// 0x06ac86f0. RET 0x10. Low Count limbs of Left[0..Count) * Right[0..Count).
void __stdcall Movie_MultiplyLowLimbs(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int count);

// 0x06ac8910. RET 0x14. Subtract RightCount limbs, then the borrow through Left.
// Returns the borrow. Same arity as AddLimbs. The windowed multiply chooses it when the mark bytes match.
long __stdcall Movie_SubtractLimbsWide(unsigned int* left, int leftCount, unsigned int* right, int rightCount, int sum);

// 0x06ac8a40. RET 0x14. Sum of two limb vectors. The return value counts the carry limb.
unsigned int __stdcall Movie_AddLimbsLength(unsigned int* left, unsigned int leftCount, unsigned int* right, unsigned int rightCount, int dest);

// 0x06ac8d90. RET 0x14. Schoolbook product. A zero short count clears the long count of Dest.
void __stdcall Movie_MultiplySchoolbook(unsigned int* left, unsigned int leftCount, unsigned int* right, unsigned int rightCount, unsigned int* dest);

// 0x06ac8e40. RET 0x20. Extended Euclid on the significant limbs.
// Gcd receives the gcd. Coefficient receives CountB limbs of one Bézout coefficient.
// QuotientOut and Product may be null. Returns the gcd length.
unsigned int __stdcall Movie_ExtendedEuclidLimbs(unsigned int* operandA, unsigned int countA, unsigned int* operandB, unsigned int countB, unsigned int* coefficient, unsigned int* quotientOut, unsigned int* gcd, unsigned int* product);

// ---- MovieLimbMulKernels ----

// Declarations of the fixed-size limb multiplication kernels of the movie.dll crypto library, in
// 1, 2, 3, 4, 6, 8 and 12 limb sizes, reached through one dispatch table.
//
// Retail: movie.dll, the limb multiply kernels.

// Limb-pair multiply table DAT_06add4cc. Slot 1 is the dword at 0x06add4d0.
// Each call multiplies Count separate unsigned integers and writes the products
// back to back. A product is twice as wide as one input. Left == Right selects
// the square body. The retail address is on each definition.

// 0x06acd4c0. RET 0x10. One 32-bit limb -> two limbs.
void __stdcall MultiplyOneLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// 0x06acd540. RET 0x10. Two limbs -> four limbs.
void __stdcall MultiplyTwoLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// 0x06acd6e0. RET 0x10. Three limbs -> six limbs.
void __stdcall MultiplyThreeLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// 0x06acd960. RET 0x10. Four limbs -> eight limbs.
// Count 0 and Count 0x80000000 both return without writing: the prologue adds Count to itself.
void __stdcall MultiplyFourLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// 0x06acde50. RET 0x10. Six limbs -> twelve limbs.
// Returns without writing when the byte count Count*0x30 wraps to 0.
void __stdcall MultiplySixLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// 0x06ace120. RET 0x10. Eight limbs -> sixteen limbs.
// Returns without writing when the byte count Count*0x40 wraps to 0.
void __stdcall MultiplyEightLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// 0x06ace440. RET 0x10. Twelve limbs -> twenty-four limbs.
// Returns without writing when the byte count Count*0x60 wraps to 0.
void __stdcall MultiplyTwelveLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// ---- MovieRandomStream ----

// Declarations of the random byte stream and the Lucas ladder of the movie.dll crypto library.
//
// Retail: movie.dll, the random stream and Lucas ladder code.

// 0x06acca95. RET 0x10.
// Seed and SeedLength are used together: either pointer null skips both.
// *Seed is the seed-buffer address. *SeedLength is its byte count and is stored back.
void __stdcall GenerateRngBytes(unsigned int* seed, unsigned int* seedLength, unsigned char* output, unsigned int length);

// 0x06acd2b0. RET 0x1C.
// First is P, Second is Q, Third is the exponent. Count is only the exponent's limb count
// for the bit-length call. Fourth and Fifth are the two running values.
// The limb width of those copies is Context[0x40], and Context[0x451] is the starting Fourth value.
void __stdcall LadderLucasModulo(unsigned int* first, unsigned int* second, unsigned int* third, unsigned int count, unsigned int* fourth, unsigned int* fifth, unsigned int* context);

// ---- MovieRngRc4Md4 ----

// Declarations of the random-number pool, RC4 and MD4 code of the movie.dll crypto library.
//
// RngState is the pool (magic 0x1423, 0x100-byte pool at +0x20), Md4Context the MD4 state. A
// 0/1 result is EAX. The retail address is on each definition.
//
// Retail: movie.dll, the RNG, RC4 and MD4 block (06ace800..06acef00).

// Magic 0x1423. The pool is 0x100 bytes at +0x20.
// +0x18 and +0x1c are not read or written in this block.
struct RngState
{
    unsigned int magic;
    unsigned int size;
    unsigned int flags;
    unsigned int step;
    unsigned int index;
    unsigned int mode;
    unsigned int Field_0x18;
    unsigned int Field_0x1C;
    unsigned char buffer[0x100];
};

// Counts are bit lengths. Final leaves the 16-byte digest at +0x58.
struct Md4Context
{
    unsigned int state[4];
    unsigned int bitCountLow;
    unsigned int bitCountHigh;
    unsigned char buffer[64];
    unsigned char digest[16];
};

// 0x06ace800. RET 0x10. Null state returns 0 and writes nothing.
int __stdcall RngInitState(RngState* state, unsigned int step, unsigned int mode, unsigned int flags);

// 0x06ace834. RET 0xC. On success, Buffer receives state+0x20 and Size receives the dword at +0x04.
int __stdcall RngQueryBuffer(RngState* state, unsigned char** buffer, unsigned int* size);

// 0x06ace860. RET 0xC. Mode 1 folds with MD4 (16 bytes); any other mode folds with SHA-1 (20 bytes).
int __stdcall RngStir(RngState* state, const void* data, unsigned int length);

// 0x06ace96e. RET 8. Size is the in/out byte count; its stack slot is lpcbData.
int __stdcall RngReadSeed(unsigned char* data, unsigned int size);

// 0x06ace9b5. RET 8. Writes value "Seed" as type 3 (REG_BINARY).
int __stdcall RngWriteSeed(const unsigned char* data, unsigned int size);

// 0x06ace9f8. RET 8. Creates HKLM\SOFTWARE\Microsoft\Cryptography\RNG.
int __stdcall RngOpenKey(unsigned int access, void** key);

// 0x06acea30. RET 0xC. RC4 keystream XOR. Indices live at box+0x100 and box+0x101.
void __stdcall Rc4Crypt(unsigned char* box, unsigned int length, unsigned char* data);

// 0x06acea91. RET 0xC. Identity permutation, then KSA. KeyLength 0 does not wrap the key index.
void __stdcall Rc4Init(unsigned char* box, unsigned int keyLength, const unsigned char* key);

// 0x06aceb0f. RET 0xC. Four SHA-1 passes over Data sliced by Length>>2, folded into Blocks (0x50 bytes).
int __stdcall MixShaBlocks(const unsigned char* data, unsigned int length, unsigned char* blocks);

// 0x06aced89. RET 8. Both arguments are unread. EAX is 0.
int __stdcall RngTryReadBlock(void* buffer, unsigned int* count);

// 0x06aced90. RET 4.
void __stdcall Md4Init(Md4Context* context);

// 0x06acedc0. RET 0xC.
void __stdcall Md4Update(Md4Context* context, const unsigned char* data, unsigned int length);

// 0x06aceea0. RET 4. Digest is written at Context+0x58.
void __stdcall Md4Final(Md4Context* context);

// 0x06acef00. RET 8. Straight-line MD4 block. Body runs through 0x06acf366.
void __stdcall Md4Transform(unsigned int* state, const unsigned int* block);

// ---- MovieSha ----

// Declarations of the SHA-1 code of the movie.dll crypto library.
//
// Sha1Context is the 0x74-byte context (five state words at +0x18). The compressors are
// __stdcall RET 8 and take the state plus sixteen block words, byte-swapped or not. Retail
// addresses are on the definitions.
//
// Retail: movie.dll, the SHA-1 code.

// Bytes +0x00..+0x17 are part of the object. Init, update, and final do not
// read or write them.
struct Sha1Context
{
    unsigned char Field_0x00[0x18];
    unsigned int state[5];
    unsigned int byteCountHigh;
    unsigned int byteCountLow;
    unsigned char block[64];
};

// Byte-swaps each of the 16 block words, expands them to 80, folds the block into State.
void __stdcall Sha1CompressSwapped(unsigned int* state, const unsigned int* block);

// Copies the 16 block words unchanged, then the same expansion and fold.
void __stdcall Sha1CompressUnswapped(unsigned int* state, const unsigned int* block);

// Clears the byte count and loads the SHA-1 IV.
void __stdcall Sha1Init(Sha1Context* context);

// Absorbs Length bytes. Completes a partial block, compresses whole blocks, stores the tail.
void __stdcall Sha1UpdateSwapped(Sha1Context* context, const unsigned char* data, unsigned int length);

// Same absorption. The compressor copies block words unchanged.
void __stdcall Sha1UpdateUnswapped(Sha1Context* context, const unsigned char* data, unsigned int length);

// Pads with 0x80, zeros, and the 64-bit bit length, absorbs that through the swapped
// update, copies the five state words, then inits the context again.
void __stdcall Sha1Final(Sha1Context* context, unsigned int* digest);
