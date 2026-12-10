// Implementation of the IVP active values and their manager (ivp_active_value.h): named float and
// int values that notify listeners when they change, and the hash that finds them by name.
//
// Retail: Common.dll (Ipion physics), IVP_U_Active_Value, IVP_U_Active_Value_Manager.

#include "ivp_active_value.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../ivp_physics/ivp_core.h"
#include "../ivp_physics/ivp_environment.h"
#include "ivp_crc32.h"
#include "ivp_hash.h"  // IVP_CompareStringsNullsLast, the three-way name compare

// Helpers local to this file.
namespace
{
    // Returns 0 for a null or empty string, else its length --
    // the "has a name" gate InsertActiveFloat / InsertActiveInt apply before
    // hashing.
    // Retail: 0x063569c0
    int IVP_StringLengthOrZero(const char* String)
    {
        if (String == nullptr || *String == '\0')
        {
            return 0;
        }
        return (int)strlen(String);
    }
} // namespace

int GActiveValueChangeCounter = -1;

// ============================================================================
// IVP_U_Active_Value
// ============================================================================

// Name is a copy of NameIn, null for a null name.
// Retail: 0x06361e00
IVP_U_Active_Value::IVP_U_Active_Value(const char* NameIn)
    : Name(NameIn != nullptr ? _strdup(NameIn) : nullptr)
    , ReferenceCount(0)
{
}

// Retail: 0x06361e50
IVP_U_Active_Value::~IVP_U_Active_Value()
{
    if (Name != nullptr)
    {
        free(Name);
        Name = nullptr;
    }
}

// ============================================================================
// IVP_U_Active_Float / IVP_U_Active_Int
// ============================================================================

// Every member starts at zero.
// Retail: 0x06361e80
IVP_U_Active_Float::IVP_U_Active_Float(const char* NameIn)
    : IVP_U_Active_Value(NameIn)
    , Manager(nullptr)
    , Field_0x18(0)
    , DoubleValue(0.0f)
{
}

// Highest index first.
// Retail: 0x06362060
void IVP_U_Active_Float::FireListeners()
{
    for (int Index = static_cast<int>(Listeners.n_elems) - 1; Index >= 0; --Index)
    {
        Listeners.elems[Index]->ActiveFloatChanged(this);
    }
}

// As the IVP_U_Active_Float constructor.
// Retail: 0x06361f00
IVP_U_Active_Int::IVP_U_Active_Int(const char* NameIn)
    : IVP_U_Active_Value(NameIn)
    , Manager(nullptr)
    , Field_0x18(0)
    , IntValue(0)
{
}

// The same body as IVP_U_Active_Float::FireListeners; both share one address.
// Retail: 0x06362060
void IVP_U_Active_Int::FireListeners()
{
    for (int Index = static_cast<int>(Listeners.n_elems) - 1; Index >= 0; --Index)
    {
        Listeners.elems[Index]->ActiveIntChanged(this);
    }
}

// ============================================================================
// IVP_U_Active_Terminal_Double
// ============================================================================

// Retail: 0x06362080
IVP_U_Active_Terminal_Double::IVP_U_Active_Terminal_Double(const char* NameIn, float Value)
    : IVP_U_Active_Float(NameIn)
{
    DoubleValue = Value;
    LastFiredValue = Value;
}

// Retail: 0x063621f0
int IVP_U_Active_Terminal_Double::PrintTypeName()
{
    printf("DoubleVal");
    return 0;
}

// When delayed and owned by a manager, queue the IVP_U_Active_Float_Delayed
// sub-object through AddDelayedFloat, otherwise fire at once.
// Retail: 0x063621a0
void IVP_U_Active_Terminal_Double::SetDoubleValue(float Value, int32_t bDelayed)
{
    DoubleValue = Value;
    ++GActiveValueChangeCounter;
    if (bDelayed != 0 && Manager != nullptr)
    {
        Manager->AddDelayedFloat(static_cast<IVP_U_Active_Float_Delayed*>(this));
        return;
    }
    static_cast<IVP_U_Active_Float_Delayed*>(this)->FireIfChanged();
}

// Equal and unordered both return, so the listeners fire only when the two
// values are ordered and different.
// Retail: 0x06362160
void IVP_U_Active_Terminal_Double::FireIfChanged()
{
    if (!(DoubleValue < LastFiredValue) && !(DoubleValue > LastFiredValue))
    {
        return;
    }
    LastFiredValue = DoubleValue;
    FireListeners();
}

// ============================================================================
// IVP_U_Active_Terminal_Int
// ============================================================================

// Retail: 0x063620f0
IVP_U_Active_Terminal_Int::IVP_U_Active_Terminal_Int(const char* NameIn, int32_t Value)
    : IVP_U_Active_Int(NameIn)
{
    IntValue = Value;
    LastFiredValue = Value;
}

// Retail: 0x06362260
int IVP_U_Active_Terminal_Int::PrintTypeName()
{
    printf("IntVal");
    return 0;
}

// As SetDoubleValue, queueing through AddDelayedInt.
// Retail: 0x06362210
void IVP_U_Active_Terminal_Int::SetIntValue(int32_t Value, int32_t bDelayed)
{
    IntValue = Value;
    ++GActiveValueChangeCounter;
    if (bDelayed != 0 && Manager != nullptr)
    {
        Manager->AddDelayedInt(static_cast<IVP_U_Active_Int_Delayed*>(this));
        return;
    }
    static_cast<IVP_U_Active_Int_Delayed*>(this)->FireIfChanged();
}

// Retail: 0x06362180
void IVP_U_Active_Terminal_Int::FireIfChanged()
{
    if (IntValue == LastFiredValue)
    {
        return;
    }
    LastFiredValue = IntValue;
    FireListeners();
}

// ============================================================================
// IVP_U_Active_Value_Hash
// ============================================================================

// 1 when IVP_CompareStringsNullsLast reports the names equal, else 0.
// Retail: 0x06361580
int IVP_U_Active_Value_Hash::Compare(void* Elem0, void* Elem1)
{
    const IVP_U_Active_Value* Value0 = static_cast<const IVP_U_Active_Value*>(Elem0);
    const IVP_U_Active_Value* Value1 = static_cast<const IVP_U_Active_Value*>(Elem1);
    const int Result = IVP_CompareStringsNullsLast(Value0->Name, Value1->Name);
    return Result == 0 ? 1 : 0;
}

// Every stored value (SizeMm down to 0) loses one reference and is deleted at
// zero; then the IVP_VHash destructor runs.
// Retail: 0x063614a0
IVP_U_Active_Value_Hash::~IVP_U_Active_Value_Hash()
{
    IVP_VHash_Slot* Entries = Elems;
    for (int Index = SizeMm; Index >= 0; --Index)
    {
        IVP_U_Active_Value* Value = static_cast<IVP_U_Active_Value*>(Entries[Index].Elem);
        if (Value == nullptr)
            continue;

        --Value->ReferenceCount;
        if (Value->ReferenceCount == 0)
        {
            delete Value;
        }
    }
}

// The receiver is unused. CRC-32 of the name (IEEE table g_IVP_Crc32Table)
// | 0x80000000, the IVP_VHash "occupied" marker. No null-name guard, as in the
// original (the inserters check IVP_StringLengthOrZero first).
// Retail: 0x06361530
unsigned IVP_U_Active_Value_Hash::GetHashIndex(IVP_U_Active_Value* Value)
{
    const unsigned char* s = reinterpret_cast<const unsigned char*>(Value->Name);
    unsigned crc = 0xffffffffu;
    while (*s != 0)
    {
        crc = (crc >> 8) ^ g_IVP_Crc32Table[(*s ^ crc) & 0xffu];
        ++s;
    }
    return crc | 0x80000000u;
}

// ============================================================================
// IVP_U_Active_Value_Manager
// ============================================================================

// Both hashes start with 16 slots; the constructor ends with a direct
// (non-virtual) call of InitActiveValuesGeneric.
// Retail: 0x063615a0
IVP_U_Active_Value_Manager::IVP_U_Active_Value_Manager(int32_t DeleteOnEnvDeleteIn)
    : DeleteOnEnvDelete(DeleteOnEnvDeleteIn)
    , FloatHash(nullptr)
    , IntHash(nullptr)
    , CurrentTime(nullptr)
    , SearchTemplate(nullptr)
{
    FloatHash = new IVP_U_Active_Value_Hash(0x10);
    IntHash = new IVP_U_Active_Value_Hash(0x10);
    SearchTemplate = new IVP_U_Active_Value(nullptr);
    CurrentTime = nullptr;
    InitActiveValuesGeneric();
}

// The two vector members are destroyed after this body, in
// reverse declaration order. CurrentTime is not deleted here: it lives in
// FloatHash, whose destructor drops the reference.
// Retail: 0x063616e0
IVP_U_Active_Value_Manager::~IVP_U_Active_Value_Manager()
{
    if (FloatHash != nullptr)
    {
        delete FloatHash;
    }
    FloatHash = nullptr;
    if (IntHash != nullptr)
    {
        delete IntHash;
    }
    IntHash = nullptr;
    if (SearchTemplate != nullptr)
    {
        delete SearchTemplate;
    }
    SearchTemplate = nullptr;
}

// Retail: 0x063616a0
void IVP_U_Active_Value_Manager::EnvironmentWillBeDeleted(IVP_Environment* Environment)
{
    (void)Environment;
    if (DeleteOnEnvDelete != 0)
    {
        delete this;
    }
}

// Retail: 0x06361860
void IVP_U_Active_Value_Manager::InsertActiveFloat(IVP_U_Active_Float* Value)
{
    char* ValueName = Value->Name;
    if (IVP_StringLengthOrZero(ValueName) == 0)
    {
        printf("insert_active_float: tried to insert active_IVP_FLOAT without name!\n");
        return;
    }
    if (FloatHash->FindElem(Value, FloatHash->GetHashIndex(Value)) != nullptr)
    {
        printf("insert_active_float: name '%s' already exists in name_hash!\n", ValueName);
        return;
    }
    FloatHash->AddElem(Value, FloatHash->GetHashIndex(Value));
    Value->Manager = this;
    Value->ReferenceCount = Value->ReferenceCount + 1;
}

// The original decrements the removed value's reference before its null test,
// so an absent value writes through null; here an absent value returns.
// Retail: 0x06361980
void IVP_U_Active_Value_Manager::RemoveActiveFloat(IVP_U_Active_Float* Value)
{
    IVP_U_Active_Value* Removed =
        static_cast<IVP_U_Active_Value*>(FloatHash->RemoveElem(Value, FloatHash->GetHashIndex(Value)));
    if (Removed == nullptr)
        return;
    Removed->ReferenceCount = Removed->ReferenceCount - 1;
    if (Removed->ReferenceCount == 0 && Removed != nullptr)
    {
        delete Removed;
    }
}

// As InsertActiveFloat on IntHash, except that it adds 2 references, as in
// the original, so one RemoveActiveInt never deletes the value.
// Retail: 0x063618f0
void IVP_U_Active_Value_Manager::InsertActiveInt(IVP_U_Active_Int* Value)
{
    char* ValueName = Value->Name;
    if (IVP_StringLengthOrZero(ValueName) == 0)
    {
        printf("insert_active_int: tried to insert active_int without name!\n");
        return;
    }
    if (IntHash->FindElem(Value, IntHash->GetHashIndex(Value)) != nullptr)
    {
        printf("insert_active_int: name '%s' already exists in name_hash!\n", ValueName);
        return;
    }
    IntHash->AddElem(Value, IntHash->GetHashIndex(Value));
    Value->Manager = this;
    Value->ReferenceCount = Value->ReferenceCount + 2;
}

// RemoveActiveFloat on IntHash.
// Retail: 0x063619c0
void IVP_U_Active_Value_Manager::RemoveActiveInt(IVP_U_Active_Int* Value)
{
    IVP_U_Active_Value* Removed =
        static_cast<IVP_U_Active_Value*>(IntHash->RemoveElem(Value, IntHash->GetHashIndex(Value)));
    if (Removed == nullptr)
        return;
    Removed->ReferenceCount = Removed->ReferenceCount - 1;
    if (Removed->ReferenceCount == 0 && Removed != nullptr)
    {
        delete Removed;
    }
}

// Appends only when absent.
// Retail: 0x06361a00
void IVP_U_Active_Value_Manager::AddDelayedFloat(IVP_U_Active_Float_Delayed* Value)
{
    if (!DelayedFloats.Contains(Value))
    {
        DelayedFloats.Add(Value);
    }
}

// Retail: 0x06361a50
void IVP_U_Active_Value_Manager::AddDelayedInt(IVP_U_Active_Int_Delayed* Value)
{
    if (!DelayedInts.Contains(Value))
    {
        DelayedInts.Add(Value);
    }
}

// Lowest index first, n_elems re-read after each call.
// Retail: 0x06361aa0
void IVP_U_Active_Value_Manager::FireDelayed()
{
    for (int Index = 0; Index < static_cast<int>(DelayedFloats.n_elems); ++Index)
    {
        DelayedFloats.elems[Index]->FireIfChanged();
    }
    DelayedFloats.Clear();
    for (int Index = 0; Index < static_cast<int>(DelayedInts.n_elems); ++Index)
    {
        DelayedInts.elems[Index]->FireIfChanged();
    }
    DelayedInts.Clear();
}

// Retail: 0x063617b0
void IVP_U_Active_Value_Manager::InitActiveValuesGeneric()
{
    IVP_U_Active_Terminal_Double* DoubleNull = new IVP_U_Active_Terminal_Double("double_null", 0.0f);
    CurrentTime = new IVP_U_Active_Terminal_Double("current_time", 0.0f);
    InsertActiveFloat(DoubleNull);
    InsertActiveFloat(CurrentTime);
}

// Retail: 0x06361b30
void IVP_U_Active_Value_Manager::RefreshPsiActiveValues(IVP_Environment* Environment)
{
    if (CurrentTime != nullptr)
    {
        const float Now = Environment->current_time.time_offset + Environment->current_time.time_base;
        CurrentTime->SetDoubleValue(Now, 0);
    }
    FireDelayed();
}

// Retail: 0x06361b80
IVP_U_Active_Float* IVP_U_Active_Value_Manager::GetActiveFloat(const char* Name, float Value)
{
    SearchTemplate->Name = const_cast<char*>(Name);
    void* Found = FloatHash->FindElem(SearchTemplate, FloatHash->GetHashIndex(SearchTemplate));
    SearchTemplate->Name = nullptr;
    if (Found != nullptr)
    {
        return static_cast<IVP_U_Active_Float*>(static_cast<IVP_U_Active_Value*>(Found));
    }
    IVP_U_Active_Terminal_Double* Created = new IVP_U_Active_Terminal_Double(Name, Value);
    InsertActiveFloat(Created);
    return Created;
}

// Retail: 0x06361c20
IVP_U_Active_Float* IVP_U_Active_Value_Manager::CreateActiveFloat(const char* Name, float Value)
{
    SearchTemplate->Name = const_cast<char*>(Name);
    void* Found = FloatHash->FindElem(SearchTemplate, FloatHash->GetHashIndex(SearchTemplate));
    SearchTemplate->Name = nullptr;
    if (Found != nullptr)
    {
        return nullptr;
    }
    IVP_U_Active_Terminal_Double* Created = new IVP_U_Active_Terminal_Double(Name, Value);
    InsertActiveFloat(Created);
    return Created;
}

// Retail: 0x06361d60
IVP_U_Active_Int* IVP_U_Active_Value_Manager::GetActiveInt(const char* Name, int32_t Value)
{
    SearchTemplate->Name = const_cast<char*>(Name);
    void* Found = IntHash->FindElem(SearchTemplate, IntHash->GetHashIndex(SearchTemplate));
    SearchTemplate->Name = nullptr;
    if (Found != nullptr)
    {
        return static_cast<IVP_U_Active_Int*>(static_cast<IVP_U_Active_Value*>(Found));
    }
    IVP_U_Active_Terminal_Int* Created = new IVP_U_Active_Terminal_Int(Name, Value);
    InsertActiveInt(Created);
    return Created;
}

// Retail: 0x06361cc0
IVP_U_Active_Int* IVP_U_Active_Value_Manager::CreateActiveInt(const char* Name, int32_t Value)
{
    SearchTemplate->Name = const_cast<char*>(Name);
    void* Found = IntHash->FindElem(SearchTemplate, IntHash->GetHashIndex(SearchTemplate));
    SearchTemplate->Name = nullptr;
    if (Found != nullptr)
    {
        return nullptr;
    }
    IVP_U_Active_Terminal_Int* Created = new IVP_U_Active_Terminal_Int(Name, Value);
    InsertActiveInt(Created);
    return Created;
}
