// Declarations of the movie.dll crypto library: field arithmetic, limb kernels, modular
// exponentiation, random streams, RC4, MD4 and SHA-1.
//
// One section per crypto source file, in the order below.
//
// Retail: movie.dll, the DRM crypto library linked into it.

#pragma once

#include <windows.h>
#include <stddef.h>

// ---- MovieFieldOps.cpp ----

// Declarations of the finite-field arithmetic of the movie.dll crypto library and of the field
// context behind IWMAuthorizer::GetSharedData.
//
// MovieField describes one field (kind 1 is arithmetic modulo a number, kinds 2 and 3 are binary
// fields), MovieFieldRecord a pair of field elements and MovieFieldContext the object built
// from the constants in MovieFieldOps.cpp.
//
// Retail: movie.dll, the field arithmetic cluster.


// The field descriptor Movie_BindFieldHeader fills. The field / fieldWords arguments of the
// field helpers point at one; they read it as dwords (field[0], field[2], ...).
// Kind 1 is arithmetic modulo the record at Modulus. Kinds 2 and 3 are the XOR-based kinds:
// their adds are XOR, kind 2 multiplies through Pairs, kind 3 through ShiftXorModulus.
struct MovieField
{
    unsigned int LimbCount;            // +0x000 dwords per group (Movie_GroupBytes)
    unsigned int BitCount;             // +0x004 1 for kind 1; the bit count walked by kinds 2 and 3 (Movie_ShiftFieldLimbs, Movie_TraceFieldLimbs)
    unsigned int Kind;                 // +0x008 1, 2 or 3; every helper switches on it
    unsigned int* Scratch;             // +0x00C kind 1: scratch of Movie_MultiplyModulo (Movie_MultiplyFieldLimbs)
    unsigned int* Modulus;             // +0x010 kind 1: the modulus record Movie_BuildModulusRecord builds
    unsigned int Unused;               // +0x014 no reader or writer
    unsigned int PairCount;            // +0x018 kind 2: entries at Pairs (Movie_MultiplyBinaryField)
    unsigned short* Pairs;             // +0x01C kind 2: two bit positions per entry; Movie_BindFieldHeader sets 0
    unsigned int TraceBit;             // +0x020 kind 3: the single set bit Movie_TraceFieldLimbs starts from; Movie_BindFieldHeader sets 0
    unsigned int ShiftXorModulus[0x40]; // +0x024 kind 3: modulus of MultiplyLimbsShiftXor (Movie_MultiplyFieldLimbs, Movie_FieldUnaryByKind)
    unsigned int TopShift;             // +0x124 kinds 2 and 3: unused high bits of the last limb (Movie_MultiplyBinaryField, Movie_TraceFieldLimbs)
    unsigned int TopMask;              // +0x128 kind 2: mask ANDed into the last limb (Movie_ShiftFieldLimbs, Movie_MultiplyBinaryField)
    unsigned int One[0x40];            // +0x12C the field's one: kind 1 copies the modulus record's one (Movie_BindFieldHeader)
};

static_assert(offsetof(MovieField, Kind) == 0x8, "the field helpers read Kind as field[2]");
static_assert(offsetof(MovieField, Modulus) == 0x10, "MovieField::Modulus offset");
static_assert(offsetof(MovieField, Pairs) == 0x1C, "MovieField::Pairs offset");
static_assert(offsetof(MovieField, TraceBit) == 0x20, "MovieField::TraceBit offset");
static_assert(offsetof(MovieField, ShiftXorModulus) == 0x24, "MovieField::ShiftXorModulus offset");
static_assert(offsetof(MovieField, TopShift) == 0x124, "MovieField::TopShift offset");
static_assert(offsetof(MovieField, TopMask) == 0x128, "MovieField::TopMask offset");
static_assert(offsetof(MovieField, One) == 0x12C, "MovieField::One offset");
static_assert(sizeof(MovieField) == 0x22C, "MovieField size");

// The record Movie_CommitFieldPair fills. The fieldHolder / fieldBlock arguments point at one;
// the helpers fetch the descriptor from its first dword.
struct MovieFieldRecord
{
    MovieField* Field;       // stored by Movie_CommitFieldPair
    unsigned int Left[0x40];  // copy of Movie_CommitFieldPair's left
    unsigned int Right[0x40]; // copy of Movie_CommitFieldPair's right
};

// The object MovieFieldHolder::AllocateFieldContext allocates and Movie_BuildFieldContext fills
// from the six five-limb constants in MovieFieldOps.cpp.
struct MovieFieldContext
{
    unsigned int ModulusLimbs[5];      // g_ModulusLimbs; source of the modulus record
    unsigned int PairLeft[5];          // g_PairLeftLimbs reduced; left of Movie_CommitFieldPair
    unsigned int PairRight[5];         // g_PairRightLimbs reduced; right of Movie_CommitFieldPair
    unsigned int Element[10];          // g_ElementLowLimbs and g_ElementHighLimbs reduced; checked by MultiplyByFieldFactors, expanded by CollectSquaredRows
    unsigned int Divisor[5];           // g_DivisorLimbs; source of DivisorReciprocal
    unsigned int Modulus[0x491];       // modulus record built by Movie_BuildModulusRecord
    unsigned int Scratch[0x8C7];       // Field.Scratch
    MovieFieldRecord Record;
    MovieField Field;
    unsigned int DivisorCount;
    unsigned int DivisorReciprocal[2]; // StoreLeadingReciprocal of Divisor
    unsigned int Rows[0x262];          // table filled by CollectSquaredRows, read by ExponentiateSlidingWindow
};

// Up to 100 rounds; 1 only when a witness is found.
long __stdcall Movie_SearchFieldWitness(unsigned int* seed, unsigned int* element, unsigned int* fieldBlock);

// Copies count dwords (count <= 5) and reduces them with Movie_ReduceModulo.
long __stdcall Movie_CopyAndReduceLimbs(unsigned int* src, unsigned int count, unsigned int* dst, unsigned int* modulus);

// 0 on success, E_INVALIDARG or E_FAIL otherwise.
long __stdcall Movie_BuildFieldContext(MovieFieldContext* object,unsigned int* limbsA, unsigned int* limbsB, unsigned int* limbsC, unsigned int* limbsD, int nonNullA, int nonNullB);

// Forwards to ExponentiateSlidingWindow with window 4 and span 0x3C.
long __stdcall Movie_ReduceWithFixedWidth(void* base, void* exponent, int exponentCount, void* dest, void* fieldHolder);

// Expands value into rows with CollectSquaredRows, then runs ExponentiateSlidingWindow on them.
long __stdcall Movie_ReduceExpandedRows(unsigned int* value, void* exponent, int exponentCount, void* dest, void* fieldHolder);

// Always returns 1. Copies four dwords out.
long __stdcall Movie_StoreLowFourLimbs(unsigned int* source, unsigned int* dest, int* holder);

// Kind 1 adds modulo; kinds 2 and 3 XOR.
long __stdcall Movie_AddFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* sum, int* field);

// Unary-by-kind on right, then multiply by left.
long __stdcall Movie_MultiplyAfterUnary(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* field);

// 1 when the two spans of field[0] dwords compare equal.
long __stdcall Movie_FieldLimbsEqual(int left, int right, int* field);

// Embeds a signed integer; negative values are negated.
long __stdcall Movie_SetFieldFromSigned(unsigned int value, unsigned int* dest, int* field);

// Binds the field to the modulus record as kind 1 and copies the record's one. Returns 1.
long __stdcall Movie_BindFieldHeader(int modulus, int stored, int* field);

// Kind 1 binary gcd or compare-to-1; kind 2 power; kind 3 shift-xor.
long __stdcall Movie_FieldUnaryByKind(unsigned int* source, unsigned int* dest, unsigned int* field);

// 1 when every one of the field[0] dwords is 0.
long __stdcall Movie_FieldLimbsAreZero(int element, int* field);

// Kind 1 multiply-modulo; kind 2 binary multiply; kind 3 shift-xor.
long __stdcall Movie_MultiplyFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int* field);

// Product of left and right, then add addend.
long __stdcall Movie_MultiplyThenAddField(unsigned int* left, unsigned int* right, unsigned int* addend, unsigned int* dest, unsigned int* field);

// Kind 1 negates modulo; kinds 2 and 3 copy.
long __stdcall Movie_NegateFieldLimbs(unsigned int* source, unsigned int* dest, int* field);

// Kind 1 square; kind 2 shift; kind 3 repeated self-multiply.
unsigned int __stdcall Movie_SquareFieldLimbs(unsigned int* source, unsigned int* dest, unsigned int* field);

// Kind 1 subtracts modulo; kinds 2 and 3 XOR.
long __stdcall Movie_SubtractFieldLimbs(unsigned int* left, unsigned int* right, unsigned int* difference, int* field);

// Two shifts, OR, mask of the last limb. Kind 2 only.
long __stdcall Movie_ShiftFieldLimbs(unsigned int* source, unsigned int shift, int dest, unsigned int* field);

// Binary exponentiation from the high bit of (field[1] - 1).
long __stdcall Movie_PowFieldByBitScan(unsigned int* base, int dest, unsigned int* field);

// Kind-2 product: AND plus the pair cross terms.
long __stdcall Movie_MultiplyBinaryField(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int* field);

// Kind 2 writes bit parity; kind 3 checks the iterated product.
long __stdcall Movie_TraceFieldLimbs(unsigned int* source, unsigned int* dest, unsigned int* field);

// count and flag are the values Movie_BuildFieldContext passes (5 and 1); the body uses them
// as integers. Builds the modulus record. 1 on success, else 0.
long __stdcall Movie_BuildModulusRecord(unsigned int* limbs, unsigned int count, unsigned int flag, unsigned int* record);

// Zeros groups * field[0] dwords and returns 1.
long __stdcall Movie_ZeroFieldGroups(unsigned int* dest, int groups, int* field);

// Copies groups * field[0] dwords from source to dest and returns 1.
long __stdcall Movie_CopyFieldGroups(unsigned int* source, unsigned int* dest, int groups, int* field);

// ---- MovieField.cpp ----

// Declarations of the modular and division arithmetic of the movie.dll crypto library: add,
// subtract, negate, shift and multiply modulo a number, reduction, and limb division.
//
// MovieModScratch is the scratch block of the modular multiply and of the reduction.
//
// Retail: movie.dll, the modular arithmetic code.


// The scratch of the modular multiplies (Movie_MultiplyModulo, Movie_MultiplyFactorModulo,
// Movie_MultiplyTermsModulo) and of ReduceLimbsModulo; Movie_MultiplyModulo and ReduceLimbsModulo
// allocate one when their scratch argument is null.
// The multiply writes the double-width product at Product and passes the same block on,
// so the reduction's copy of its source into Product is in place. Members run up to the next one.
struct MovieModScratch
{
    unsigned int LeftWindow[0x144];       // Movie_EvaluateWindow of left in Movie_MultiplyModulo
    unsigned int LeftMark[0xA];           // its mark bytes
    unsigned int RightWindow[0x145];      // the second operand's window (AlignOddSlot may start it one dword later)
    unsigned int RightMark[0xA];          // its mark bytes
    unsigned int Product[0x289];          // product of the multiply; ReduceLimbsModulo's input
    unsigned int TempA[0x80];             // ReduceLimbsModulo
    unsigned int TempB[0x80];             // ReduceLimbsModulo
    unsigned int Shifted[0x80];           // ReduceLimbsModulo: the input shifted by the record's shift
    unsigned int ReduceProduct[0xD8];     // ReduceLimbsModulo: low window product
    unsigned int ReduceProductHigh[0xD8]; // ReduceLimbsModulo: high window product
    unsigned int PairBase[0x6D];          // ReduceLimbsModulo: window of the partial result
    unsigned int PairTail[4];             // its mark bytes
};

unsigned int __stdcall Movie_CopyOrReduceField(unsigned int* source, unsigned int* dest, unsigned int* modulus);

void __stdcall Movie_AddModulo(unsigned int* left, unsigned int* right, unsigned int* sum, unsigned int* modulus);

// scratch may be null; this function then allocates it.
void __stdcall Movie_MultiplyModulo(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* modulus, unsigned int* scratch);

// scratch is the caller's buffer.
void __stdcall Movie_MultiplyFactorModulo(unsigned int* source, unsigned int* factor, unsigned int* factorTail, unsigned int* dest, unsigned int* modulus, unsigned int* scratch);

// The four terms are forwarded to the product kernel.
void __stdcall Movie_MultiplyTermsModulo(unsigned int* termA, unsigned int* termB, unsigned int* termC, unsigned int* termD, unsigned int* dest, unsigned int* modulus, unsigned int* scratch);

void __stdcall Movie_NegateModulo(unsigned int* source, unsigned int* dest, unsigned int* modulus);

// bitCount is a signed shift.
void __stdcall Movie_ShiftModulo(unsigned int* source, int bitCount, unsigned int* dest, unsigned int* modulus);

void __stdcall Movie_SubtractModulo(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* modulus);

// bound[0] is the split limit; bound is also passed through.
void __stdcall Movie_SplitLimbs(unsigned int* source, unsigned int count, unsigned int* dest, unsigned int* bound);

// 0 if the workspace allocation fails, 1 otherwise.
long __stdcall Movie_ReduceModulo(unsigned int* source, unsigned int count, unsigned int* dest, unsigned int* modulus);

void __cdecl Movie_InitForProcessor();

void* __stdcall Movie_AllocateBlock(unsigned int size);

void __stdcall Movie_FreeBlock(void* block);

// High half of the reciprocal product.
unsigned int __stdcall Movie_EstimateQuotient(unsigned int carry, unsigned int top, unsigned int second, unsigned int* reciprocal);

// The dividend is (high << 32) | low.
void __stdcall Movie_DivideDoubleWord(unsigned int low, unsigned int high, unsigned int divisor, int* quotient, int* remainder);

// quotient may be 0. Returns the remainder's significant length, or 0 on error.
int __stdcall Movie_DivideLimbs(unsigned int* dividend, unsigned int dividendCount, unsigned int* divisor, int divisorCount, unsigned int* reciprocal, unsigned int quotient, unsigned int* remainder);

// ---- MovieFieldHigh.cpp ----

// Declarations of the limb and field helpers of the movie.dll crypto library: bit length, shifts,
// compare, add and subtract, the window table, shift-xor multiplication for binary fields, and
// the binary gcd.
//
// Retail: movie.dll, the limb and field helpers.

// Strips leading zero limbs, then scans the top limb. Returns the bit length.
int __stdcall LimbBitLength(int limbs, int count);

// In-place shift by a signed count in -32..32. Returns the spilled bits.
unsigned int __stdcall ShiftLimbs(unsigned int* source, unsigned int bitCount, unsigned int* dest, int count);

// Shift by an arbitrary bit count: bit shift, then a whole-limb slide.
void __stdcall ShiftLimbsByBits(unsigned int* source, unsigned int bitCount, unsigned int* dest, unsigned int count);

// Magnitude compare. 1 if left is greater, -1 if right is greater, 0 if equal.
long __stdcall CompareLimbs(int left, unsigned int leftCount, int right, int rightCount);

// Subtracts count limbs. Returns the borrow.
long __stdcall SubtractLimbs(unsigned int* minuend, unsigned int* subtrahend, int difference, int count);

// Adds rightCount limbs, then propagates the carry through left. Returns the carry.
long __stdcall AddLimbs(unsigned int* left, int leftCount, unsigned int* right, int rightCount, int sum);

// Normalizes the leading limbs and writes two dwords: reciprocal, then shift.
void __stdcall StoreLeadingReciprocal(int limbs, unsigned int count, unsigned int* reciprocal);

// Fills the twelve window records: doubled widths, then products by 3^n.
void __stdcall FillWindowTable(unsigned int width);

// The last window slot whose width is >= limbCount.
unsigned int* __stdcall FindWindowSlot(unsigned int limbCount);

// Shift-and-XOR the longer side into the shorter until one bit length is zero.
long __stdcall ReduceLimbsShiftXor(unsigned int* left, unsigned int leftBits, unsigned int* right, unsigned int rightBits, unsigned int* coefficient, unsigned int* remainder);

// Bit-serial shift-XOR multiply of left by right, reduced by modulus.
long __stdcall MultiplyLimbsShiftXor(int left, int right, unsigned int* product, int modulus, unsigned int modulusBits);

// Seeds the work buffer from the field, or hands the same buffers to Movie_LoadFieldOne.
// upper is the scratch base.
long __stdcall SeedFieldWork(unsigned int* value, unsigned int* work, int* fieldHolder, unsigned int* upper);

// Multiplies the value through the record's Left and Right.
long __stdcall MultiplyByFieldFactors(unsigned int* value, int* fieldHolder);

// Kind 1 copies the limbs at the field's Modulus into both halves. Otherwise zeros both halves
// with Movie_ZeroFieldGroups.
long __stdcall StoreFieldUnit(unsigned int* dest, int* fieldHolder);

// Field multiply of left by right through scratch. The kind selects the factor chain.
long __stdcall MultiplyFieldLimbs(unsigned int* left, unsigned int* right, int* fieldHolder, unsigned int* scratch);

// For each row, squares the work buffer, then keeps the row or stores the field unit.
long __stdcall CollectSquaredRows(unsigned int* value, int squareSteps, int rowCount, void* table, void* fieldHolder);

// Rewrites dest until it compares below source. The top limb comes from Movie_DrawBoundedLimb.
long __stdcall ReduceLimbsBelow(int source, unsigned char* dest, unsigned int count);

// Shifts out factors of two and subtracts until one window is zero.
long __stdcall BinaryGcdLimbs(unsigned int* left, unsigned int* context, unsigned int* coefficient, unsigned int* result);

// Squares output and returns 1 when that square equals input.
unsigned int __stdcall SquareLimbByKind(unsigned int* input, unsigned int* output, unsigned int* context);

// ---- MovieFieldMid.cpp ----

// Declarations of the division and field-element helpers of the movie.dll crypto library:
// division by one limb, field-element add and negate, window slot bookkeeping, and drawing a
// random limb below a bound.
//
// Retail: movie.dll, the field-element helpers.

// Divides dividend by one limb. quotient may be 0. Returns the remainder.
unsigned int __stdcall Movie_DivideByLimb(unsigned int* dividend, unsigned int divisorLimb, unsigned int* reciprocal, unsigned int quotient, int dividendCount);

// Copies the field's One into the first two groups and zeros the next three.
// The body never reads scratch.
long __stdcall Movie_LoadFieldOne(unsigned int* work, int* fieldHolder, unsigned int* scratch);

// A zero tail (the third group of first) stores the field unit into second. Otherwise second's
// halves are first * u^2 and first's second group * u^3, where u is the unary of the tail.
long __stdcall Movie_ScalePairByTail(unsigned int* first, unsigned int* second, int* fieldHolder, unsigned int* scratch);

struct MovieExponentState;

// Decrements the two window counters, then assigns the pair with sign +1 and -1.
void __stdcall Movie_RecordWindowSumDiff(unsigned int* sumSlot, unsigned int* diffSlot, int first, int second, MovieExponentState* state);

// Binds (first, second) to a window slot. sign selects copy or negate.
void __stdcall Movie_AssignWindowSlot(unsigned int* first, unsigned int* second, int slot, MovieExponentState* state, int sign);

// Kind 1: both halves equal the limbs at the field's Modulus. Otherwise the 2*field[0] limbs
// are zero. Movie_CommitFieldSlot takes a nonzero result as success and skips the slot write.
long __stdcall Movie_FieldElementIsUnit(int limbs, int* fieldHolder);

// sign 1 copies two groups. sign -1 runs Movie_NegateFieldPair. Any other sign returns 0.
long __stdcall Movie_CopyOrNegatePair(unsigned int* source, unsigned int* dest, int* fieldHolder, int sign);

// sign is +1 or -1. Kinds 2 and 3 finish by XOR-mixing the temporary buffers.
long __stdcall Movie_AddFieldElements(unsigned int* left, unsigned int* right, unsigned int* dest, int sign, unsigned int* fieldHolder);

// Copies the low half. The high half is copied, negated, or added to the low half.
long __stdcall Movie_NegateFieldPair(unsigned int* source, unsigned int* dest, int* fieldHolder);

// Kind 1 rejects a zero witness. Kinds 2 and 3 reject a zero right.
long __stdcall Movie_CommitFieldPair(unsigned int* left, unsigned int* right, unsigned int* fieldWords, unsigned int* record);

// Status 0x2D when subtrahend < minuend. Otherwise a value in that inclusive span.
unsigned int __stdcall Movie_DrawBoundedLimb(unsigned int minuend, unsigned int subtrahend);

// Status 0x30 when source is not greater than 1 or its top limb is 0.
void __stdcall Movie_FillRandomBelow(int source, void* dest, unsigned int count);

// buffer[i] += source[i] * scale. Returns the carry.
unsigned int __stdcall Movie_AddScaledLimbs(int source, unsigned int scale, unsigned int* buffer, int count);

// Equal-length add, two limbs per step; the carry out is 0 or 1.
long __stdcall Movie_AddLimbsCarry(unsigned int* left, unsigned int* right, int dest, int count);

// buffer[i] -= source[i] * digit. Returns the borrow.
unsigned int __stdcall Movie_SubtractScaledLimbs(int source, unsigned int digit, unsigned int* buffer, int count);

// ---- MovieFieldRecord.cpp ----

// Declarations of the field-record and exponent helpers of the movie.dll crypto library: the
// record state machine, committing and queueing field slots, and exponentiation by window.
//
// Retail: movie.dll, the field-record and exponent code.

// One (First, Second) pair of ExponentiateSlidingWindow: the window slots First + Second and
// First - Second are filled from it once neither of them is still waiting for queued records.
struct MovieWindowPair
{
    int First;
    int Second;
};

// One window slot of ExponentiateSlidingWindow.
struct MovieWindowSlot
{
    unsigned int Limbs[0x80]; // the slot's element pair (two groups of the field's LimbCount)
    // Raised for each pair and queued record that still writes the slot, lowered as they do.
    int UseCount;
};

// A product queued for a window slot by Movie_QueueOrCommitFieldLimbs (State 1, three groups)
// or Movie_AssignWindowSlot (State 2, two pairs). Movie_AdvanceFieldRecordStates resolves the
// queued records together and commits each to its slot.
struct MovieFieldQueueRecord
{
    unsigned int Limbs[0x100];
    int Sign;        // the sign the result is committed with
    int State;       // 1 or 2 when queued; the first pass of Movie_AdvanceFieldRecordStates sets 1..4
    int Slot;        // the window slot the result goes to
    int InverseIndex; // the MovieExponentState::Inverses entry the first pass picked
};

// The most records MovieExponentState holds; a full queue is resolved first.
const int MOVIE_QUEUE_RECORD_COUNT = 0x14;

// The working state of ExponentiateSlidingWindow (one local of it); the slot and queue helpers
// below take it.
struct MovieExponentState
{
    int Success;                     // 1 until a step fails
    int BinaryField;                 // the field's Kind is 2 or 3
    int RecordCount;                 // Records in use
    int Half;                        // the highest window slot, 2^(window - 1)
    MovieFieldRecord* FieldHolder;   // the fieldHolder argument of ExponentiateSlidingWindow
    MovieWindowPair Pairs[0x20];
    MovieWindowSlot Slots[0x41];
    MovieFieldQueueRecord Records[MOVIE_QUEUE_RECORD_COUNT];
    unsigned int Accumulator[0x140]; // the running result, three groups
    unsigned int Product[0x140];     // the second running value of the final combination
    unsigned int Scratch[0x280];     // the scratch of the field products
    // Movie_AdvanceFieldRecordStates: the distinct denominators of the queued records, then
    // their running products, which the batch inversion turns into the inverses.
    unsigned int Denominators[MOVIE_QUEUE_RECORD_COUNT][0x40];
    unsigned int Inverses[MOVIE_QUEUE_RECORD_COUNT][0x40];
    unsigned int Depth;              // Movie_CommitFieldSlot nesting; 0 or 1 is accepted
    unsigned int Saved[2][0x80];     // Movie_CommitFieldSlot: the slot's previous pair per depth
};

// One step of the record state machine: resolves every queued record and commits it.
void __stdcall Movie_AdvanceFieldRecordStates(MovieExponentState* state);

// The depth must be 0 or 1.
// state->Success == 0 returns slot and writes nothing. Every other path returns 0 or 1.
long __stdcall Movie_CommitFieldSlot(unsigned int* limbs, int slot, MovieExponentState* state, int sign);

// A zero high half returns that test's result. A high half equal to the field's One commits
// the slot. Otherwise queues a state-1 record.
long __stdcall Movie_QueueOrCommitFieldLimbs(unsigned int* limbs, unsigned int slot, MovieExponentState* state, unsigned int sign);

// Returns the record index, then increments RecordCount.
// While the queue is full, flushes through Movie_AdvanceFieldRecordStates.
int __stdcall Movie_AllocateFieldRecord(MovieExponentState* state);

// Seeds scratch + 5*n from value, then multiplies left by that seed.
long __stdcall Movie_SeedAndMultiplyLimbs(unsigned int* left, unsigned int* value, unsigned int* dest, unsigned int* fieldHolder, unsigned int* scratch);

// Product of two values stored as limb pairs (base, base+n).
long __stdcall Movie_MultiplyPairedLimbs(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* fieldHolder, unsigned int* scratch);

// Sliding-window exponentiation. Returns squares + multiplies.
int __stdcall Movie_ExponentiateByWindow(unsigned int* base, unsigned int* exponent, unsigned int exponentLimbs, unsigned int* dest, unsigned int* context);

// ---- ModExp.cpp ----

// Declarations of modular reduction and sliding-window exponentiation for the movie.dll crypto
// library.
//
// Retail: movie.dll, the reduction and exponentiation code.

// Modular reduction of a long integer.
long __stdcall ReduceLimbsModulo(unsigned int* source, unsigned int count, unsigned int mode, unsigned int* dest, unsigned int* modulus, void* scratch);

// Signed sliding-window exponentiation.
long __stdcall ExponentiateSlidingWindow(void* base, int window, int span, void* exponent, int exponentCount, void* dest, void* fieldHolder);

// ---- Karatsuba.cpp ----

// Declarations of the windowed multiplication of the movie.dll crypto library: Karatsuba
// products over windows of limbs, single-limb exponentiation, and the window evaluation.
//
// Retail: movie.dll, the windowed multiply code.

// exponent is one limb. Returns squares plus multiplies.
int __stdcall Movie_ExponentiateLimb(unsigned int* base, unsigned int exponent, unsigned int* dest, unsigned int* context);

// Forwards the buffer to GenerateRngBytes with two null pointers.
void __stdcall Movie_FillByteBuffer(unsigned char* buffer, unsigned int byteCount);

void __stdcall Movie_MultiplyWindows(unsigned int* left, unsigned int* leftTail, unsigned int* right, unsigned int* rightTail, unsigned int* product, unsigned int* dispatch);

// Karatsuba recombination of groups blocks of three products.
void __stdcall Movie_FoldPartialProducts(unsigned int* products, unsigned int half, unsigned int groups, unsigned int slotWords, unsigned char* signLeft, unsigned char* signRight);

void __stdcall Movie_MultiplyWindowCross(unsigned int* left, unsigned char* leftMark, unsigned int* right, unsigned char* rightMark, unsigned int* middle, unsigned int* product, unsigned int* dispatch);

// Karatsuba split of blocks operands below top; one sign byte per block.
void __stdcall Movie_SubtractHalves(unsigned int* top, unsigned int half, unsigned int blocks, unsigned int stride, unsigned char* signs);

// Copies count limbs, zero-fills to dispatch[0], then subtracts halves.
void __stdcall Movie_EvaluateWindow(unsigned int* source, unsigned int count, unsigned int* dest, unsigned char* destTail, unsigned int* dispatch);

// ---- LimbArith.cpp ----

// Declarations of the limb arithmetic of the movie.dll crypto library between the field helpers
// and SHA-1: scaled stores, low-half and schoolbook multiplication, add and subtract with carry,
// and the extended Euclid.
//
// Retail: movie.dll, the wide limb arithmetic.

// dest[i] = source[i] * digit. Returns the high carry.
unsigned int __stdcall Movie_StoreScaledLimbs(int source, unsigned int digit, unsigned int* dest, int count);

// Low count limbs of left[0..count) * right[0..count).
void __stdcall Movie_MultiplyLowLimbs(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int count);

// Subtracts rightCount limbs, then the borrow through left.
// Returns the borrow. Same arity as AddLimbs. The windowed multiply chooses it when the mark bytes match.
long __stdcall Movie_SubtractLimbsWide(unsigned int* left, int leftCount, unsigned int* right, int rightCount, int sum);

// Sum of two limb vectors. The return value counts the carry limb.
unsigned int __stdcall Movie_AddLimbsLength(unsigned int* left, unsigned int leftCount, unsigned int* right, unsigned int rightCount, int dest);

// Schoolbook product. A zero short count clears the long count of dest.
void __stdcall Movie_MultiplySchoolbook(unsigned int* left, unsigned int leftCount, unsigned int* right, unsigned int rightCount, unsigned int* dest);

// Extended Euclid on the significant limbs.
// gcd receives the gcd. coefficient receives countB limbs of one Bézout coefficient.
// quotientOut and product may be null. Returns the gcd length.
unsigned int __stdcall Movie_ExtendedEuclidLimbs(unsigned int* operandA, unsigned int countA, unsigned int* operandB, unsigned int countB, unsigned int* coefficient, unsigned int* quotientOut, unsigned int* gcd, unsigned int* product);

// ---- LimbMulKernels.cpp ----

// Declarations of the fixed-size limb multiplication kernels of the movie.dll crypto library, in
// 1, 2, 3, 4, 6, 8 and 12 limb sizes, reached through one dispatch table.
//
// Retail: movie.dll, the limb multiply kernels.

// The kernels fill g_WidthProducts in Karatsuba.cpp.
// Each call multiplies count separate unsigned integers and writes the products
// back to back. A product is twice as wide as one input. left == right selects
// the square body.

// One 32-bit limb -> two limbs.
void __stdcall MultiplyOneLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// Two limbs -> four limbs.
void __stdcall MultiplyTwoLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// Three limbs -> six limbs.
void __stdcall MultiplyThreeLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// Four limbs -> eight limbs.
// count 0 and count 0x80000000 both return without writing: count doubled wraps to 0.
void __stdcall MultiplyFourLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// Six limbs -> twelve limbs.
// Returns without writing when the byte count count*0x30 wraps to 0.
void __stdcall MultiplySixLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// Eight limbs -> sixteen limbs.
// Returns without writing when the byte count count*0x40 wraps to 0.
void __stdcall MultiplyEightLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// Twelve limbs -> twenty-four limbs.
// Returns without writing when the byte count count*0x60 wraps to 0.
void __stdcall MultiplyTwelveLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count);

// ---- RandomStream.cpp ----

// Declarations of the random byte stream and the Lucas ladder of the movie.dll crypto library.
//
// Retail: movie.dll, the random stream and Lucas ladder code.

// seed and seedLength are used together: either pointer null skips both.
// *seed is the seed-buffer address. *seedLength is its byte count and is stored back.
void __stdcall GenerateRngBytes(unsigned int* seed, unsigned int* seedLength, unsigned char* output, unsigned int length);

// first is P, second is Q, third is the exponent. count is only the exponent's limb count
// for the bit-length call. fourth and fifth are the two running values.
// The limb width of those copies is context[0x40], and context[0x451] is the starting fourth value.
void __stdcall LadderLucasModulo(unsigned int* first, unsigned int* second, unsigned int* third, unsigned int count, unsigned int* fourth, unsigned int* fifth, unsigned int* context);

// ---- RngRc4Md4.cpp ----

// Declarations of the random-number pool, RC4 and MD4 code of the movie.dll crypto library.
//
// RngState is the pool (magic 0x1423, 0x100-byte pool), Md4Context the MD4 state. The pool
// functions return 1 on success and 0 otherwise.
//
// Retail: movie.dll, the RNG, RC4 and MD4 block.

// The random-number pool: magic 0x1423 and a 0x100-byte buffer.
struct RngState
{
    unsigned int Magic;
    unsigned int Size;
    unsigned int Flags;
    unsigned int Step;
    unsigned int Index;
    unsigned int Mode;
    // The original has two dwords here that nothing writes or reads.
    unsigned char Buffer[0x100];
};

// Counts are bit lengths. Md4Final leaves the 16-byte digest in Digest.
struct Md4Context
{
    unsigned int State[4];
    unsigned int BitCountLow;
    unsigned int BitCountHigh;
    unsigned char Buffer[64];
    unsigned char Digest[16];
};

// Null state returns 0 and writes nothing.
int __stdcall RngInitState(RngState* state, unsigned int step, unsigned int mode, unsigned int flags);

// On success, *buffer receives state->Buffer and *size receives state->Size.
int __stdcall RngQueryBuffer(RngState* state, unsigned char** buffer, unsigned int* size);

// Mode 1 folds with MD4 (16 bytes); any other mode folds with SHA-1 (20 bytes).
int __stdcall RngStir(RngState* state, const void* data, unsigned int length);

// Reads the registry value "Seed"; size is the in/out byte count of that query.
int __stdcall RngReadSeed(unsigned char* data, unsigned int size);

// Writes the registry value "Seed" as REG_BINARY.
int __stdcall RngWriteSeed(const unsigned char* data, unsigned int size);

// Creates HKLM\SOFTWARE\Microsoft\Cryptography\RNG.
int __stdcall RngOpenKey(unsigned int access, void** key);

// RC4 keystream XOR. The indices live at box[0x100] and box[0x101].
void __stdcall Rc4Crypt(unsigned char* box, unsigned int length, unsigned char* data);

// Identity permutation, then KSA. keyLength 0 does not wrap the key index.
void __stdcall Rc4Init(unsigned char* box, unsigned int keyLength, const unsigned char* key);

// Four SHA-1 passes over data sliced by length>>2, folded into blocks (0x50 bytes).
int __stdcall MixShaBlocks(const unsigned char* data, unsigned int length, unsigned char* blocks);

// Both arguments are unread. Returns 0.
int __stdcall RngTryReadBlock(void* buffer, unsigned int* count);

void __stdcall Md4Init(Md4Context* context);

void __stdcall Md4Update(Md4Context* context, const unsigned char* data, unsigned int length);

// The digest is written to context->Digest.
void __stdcall Md4Final(Md4Context* context);

// Folds one 64-byte MD4 block into state.
void __stdcall Md4Transform(unsigned int* state, const unsigned int* block);

// ---- Sha.cpp ----

// Declarations of the SHA-1 code of the movie.dll crypto library.
//
// Sha1Context is the 0x74-byte context (five state words at +0x18). The compressors take the
// state plus sixteen block words, byte-swapped or not.
//
// Retail: movie.dll, the SHA-1 code.

// Reserved is part of the object; init, update and final do not read or write it.
struct Sha1Context
{
    unsigned char Reserved[0x18];
    unsigned int State[5];
    unsigned int ByteCountHigh;
    unsigned int ByteCountLow;
    unsigned char Block[64];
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
