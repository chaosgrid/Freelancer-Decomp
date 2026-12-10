// Declarations of the IVP active values: named float and int values that notify listeners when
// they change, and the IVP_U_Active_Value_Manager the environment owns.
//
// Retail: Common.dll (Ipion physics), IVP_U_Active_Value, IVP_U_Active_Float, IVP_U_Active_Int,
// IVP_U_Active_Terminal_Double, IVP_U_Active_Terminal_Int, IVP_U_Active_Value_Manager.

#pragma once

#include <cstddef>
#include <cstdint>

#include "ivp_u_vector.h"
#include "ivp_vhash.h"

// ============================================================================
// Names: "current_time" / "double_null" are the two values the manager
// creates. The class names and the remaining member names are the IVP SDK's
// as far as they are known; names marked PORT-LOCAL are descriptive names
// for functions whose SDK name is not known.
// ============================================================================

class IVP_Environment;
class IVP_U_Active_Float;
class IVP_U_Active_Int;
class IVP_U_Active_Value_Manager;

// Starts at -1. Both terminal setters increment it and nothing else in the
// module reads it. PORT-LOCAL NAME.
extern int GActiveValueChangeCounter;

// The listeners an active float / int calls when its value changes:
// FireListeners calls each one with the value as argument. No class
// implements them. PORT-LOCAL function names.
class IVP_U_Active_Float_Listener
{
public:
    virtual void ActiveFloatChanged(IVP_U_Active_Float* Value) = 0;
};

class IVP_U_Active_Int_Listener
{
public:
    virtual void ActiveIntChanged(IVP_U_Active_Int* Value) = 0;
};

// The second base of the terminal values; the terminal classes implement
// FireIfChanged. AddDelayedFloat / AddDelayedInt queue these sub-objects and
// FireDelayed calls FireIfChanged on each. PORT-LOCAL class and function names.
class IVP_U_Active_Float_Delayed
{
public:
    virtual void FireIfChanged() = 0;
};

class IVP_U_Active_Int_Delayed
{
public:
    virtual void FireIfChanged() = 0;
};

class IVP_U_Active_Value
{
public:
    char* Name;           // copy of the constructor's name (null for a null name)
    // 0 at construction; InsertActiveFloat adds 1, InsertActiveInt 2.
    int32_t ReferenceCount;

    explicit IVP_U_Active_Value(const char* NameIn);
    virtual ~IVP_U_Active_Value();
};

class IVP_U_Active_Float : public IVP_U_Active_Value
{
public:
    IVP_U_Vector<IVP_U_Active_Float_Listener> Listeners;
    IVP_U_Active_Value_Manager* Manager;                 // set by InsertActiveFloat
    // Zeroed by the constructor; nothing else touches it.
    uint32_t Field_0x18;
    float DoubleValue;

    explicit IVP_U_Active_Float(const char* NameIn);
    // The body is the vector member's destructor.
    virtual ~IVP_U_Active_Float() {}
    // Pure in this class; the terminal returns 0 after printing its type
    // name. PORT-LOCAL NAME.
    virtual int PrintTypeName() = 0;

    // Calls every listener, highest index first.
    void FireListeners();
};

class IVP_U_Active_Int : public IVP_U_Active_Value
{
public:
    IVP_U_Vector<IVP_U_Active_Int_Listener> Listeners;
    IVP_U_Active_Value_Manager* Manager;               // set by InsertActiveInt
    // Zeroed by the constructor; nothing else touches it.
    uint32_t Field_0x18;
    int32_t IntValue;

    explicit IVP_U_Active_Int(const char* NameIn);
    virtual ~IVP_U_Active_Int() {}
    // Pure in this class. PORT-LOCAL NAME.
    virtual int PrintTypeName() = 0;

    // The same body as the float version.
    void FireListeners();
};

class IVP_U_Active_Terminal_Double : public IVP_U_Active_Float, public IVP_U_Active_Float_Delayed
{
public:
    float LastFiredValue; // the value the listeners were last told

    // DoubleValue = LastFiredValue = Value.
    IVP_U_Active_Terminal_Double(const char* NameIn, float Value);
    virtual ~IVP_U_Active_Terminal_Double() {}
    virtual int PrintTypeName() override;
    // PORT-LOCAL NAME.
    virtual void SetDoubleValue(float Value, int32_t bDelayed);
    virtual void FireIfChanged() override;
};

class IVP_U_Active_Terminal_Int : public IVP_U_Active_Int, public IVP_U_Active_Int_Delayed
{
public:
    int32_t LastFiredValue;

    // IntValue = LastFiredValue = Value.
    IVP_U_Active_Terminal_Int(const char* NameIn, int32_t Value);
    virtual ~IVP_U_Active_Terminal_Int() {}
    virtual int PrintTypeName() override;
    // PORT-LOCAL NAME.
    virtual void SetIntValue(int32_t Value, int32_t bDelayed);
    virtual void FireIfChanged() override;
};

// The name-keyed set both manager hashes use.
class IVP_U_Active_Value_Hash : public IVP_VHash
{
public:
    explicit IVP_U_Active_Value_Hash(int Size)
        : IVP_VHash(Size)
    {
    }

    // IVP_CompareStringsNullsLast(Elem0->Name, Elem1->Name) == 0.
    virtual int Compare(void* Elem0, void* Elem1) override;
    // Drops one reference from every stored value and deletes those that
    // reach zero.
    virtual ~IVP_U_Active_Value_Hash();

    // CRC-32 of the value's name | 0x80000000; the receiver is unused.
    unsigned GetHashIndex(IVP_U_Active_Value* Value);
};

class IVP_U_Active_Value_Manager
{
public:
    int32_t DeleteOnEnvDelete;                             // constructor argument
    IVP_U_Active_Value_Hash* FloatHash;
    IVP_U_Active_Value_Hash* IntHash;
    IVP_U_Vector<IVP_U_Active_Float_Delayed> DelayedFloats;
    IVP_U_Vector<IVP_U_Active_Int_Delayed> DelayedInts;
    IVP_U_Active_Terminal_Double* CurrentTime;             // "current_time"
    // Lookup key whose Name is set per lookup.
    IVP_U_Active_Value* SearchTemplate;

    explicit IVP_U_Active_Value_Manager(int32_t DeleteOnEnvDeleteIn);

    virtual ~IVP_U_Active_Value_Manager();
    // `if (DeleteOnEnvDelete) delete this`.
    virtual void EnvironmentWillBeDeleted(IVP_Environment* Environment);
    virtual void InsertActiveFloat(IVP_U_Active_Float* Value);
    // PORT-LOCAL NAME.
    virtual void RemoveActiveFloat(IVP_U_Active_Float* Value);
    virtual void InsertActiveInt(IVP_U_Active_Int* Value);
    // PORT-LOCAL NAME.
    virtual void RemoveActiveInt(IVP_U_Active_Int* Value);
    // PORT-LOCAL NAME.
    virtual void AddDelayedFloat(IVP_U_Active_Float_Delayed* Value);
    // PORT-LOCAL NAME.
    virtual void AddDelayedInt(IVP_U_Active_Int_Delayed* Value);
    // PORT-LOCAL NAME.
    virtual void FireDelayed();
    // PORT-LOCAL NAME.
    virtual void InitActiveValuesGeneric();
    // Called by IVP_Environment::simulate_psi:
    // sets "current_time", then FireDelayed. PORT-LOCAL NAME.
    virtual void RefreshPsiActiveValues(IVP_Environment* Environment);
    // The named float, created if missing.
    // PORT-LOCAL NAME.
    virtual IVP_U_Active_Float* GetActiveFloat(const char* Name, float Value);
    // A new named float, or null if the name
    // exists. PORT-LOCAL NAME.
    virtual IVP_U_Active_Float* CreateActiveFloat(const char* Name, float Value);
    // PORT-LOCAL NAME.
    virtual IVP_U_Active_Int* GetActiveInt(const char* Name, int32_t Value);
    // PORT-LOCAL NAME.
    virtual IVP_U_Active_Int* CreateActiveInt(const char* Name, int32_t Value);
};
