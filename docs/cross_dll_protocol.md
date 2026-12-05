# Cross-DLL protocol: declaring and calling interfaces of other modules

The Freelancer client is about 30 modules. They talk to each other through COM-like DACOM interfaces, that is, through objects with a table of virtual functions. This page gives the rules for declaring such an interface and for calling it.

The facts about single interfaces and slots (names, number of arguments, calling convention, which vtable belongs to which class) are in the declarations and slot comments in `src/include/`, not here.

To find out which module an original address belongs to, see the table in [dll_inventory.md](dll_inventory.md#address-ranges-of-the-retail-modules).

## 1. Declaring an interface

- **Naming a slot.** Write the name in the interface declaration, with a `// +0xNN` comment and the address of the function in the original. If the name is not known, leave `SlotNN` and the `// +0xNN` comment. Names are not invented.
- **A type that crosses a DLL boundary** is declared once, in a header under `src/include/<Module>/`. Models: `src/include/DACOM/DACOM.h` and `src/include/ReadFile/ReadFile.h`. `src/include` is already on the include path of every project through `Directory.Build.props`. Do not create `src/<Mod>/include/`.
- **Never declare another module's interface with a body of your own.** Only `#include` it. Two bodies of one interface let the slot order drift apart, and then a call reaches the wrong method.
- **Do not call a slot by number** (`Vtable[5]`) if you can call a method. While raw calls and typed calls use the same table, the indices in the header must match the numbers in the raw lines. Convert an interface all at once.
- **The public interface** consists of interfaces, descriptor structures and IIDs. Names that only the module needs are not exported. This avoids constant name collisions between DLLs.
- **Signatures in headers use modern types** (`std::string`, `wchar_t`), `DACOM_API`/`__stdcall` on every interface method, and no `virtual ~IFoo()`. Types are not adapted to the VC6 name mangling, so some exported names differ from the original's (see [dll_inventory.md](dll_inventory.md), "Plugins and mods built for the original").
- **A module is not finished** while a virtual type that other modules use is still declared privately inside `src/<Module>/`, or while one type has two declarations with different slot counts. A type declared only inside `src/<Module>/` is private to that module.

## 2. IID strings: only `Iids::`

Do not write the string `"1.11_IFoo"` in code. All IID strings are in `src/include/DACOM/IIDs.h` (namespace `Iids`, visible everywhere through `DACOM.h`).

The constant name is the IID without `1.11_` and without the leading `I`: `Object->QueryInterface(Iids::FileSystem, &Out)`.

Add a new IID only with the exact string that the original uses (in `.rdata`, or pushed before `QueryInterface`). The build does not catch a refused `QueryInterface` at run time.

Factory registration names (`"VMeshLibrary"`, `"DirectX8"`) are a different set of strings. They are not collected in one header; `src/include/Render/FactoryNames.h` (`Render::Factory`) holds only ximage's `"BigImage"`.

In comments an IID is written as a string.

## 3. Argument counts and calling conventions

These are mistakes that have occurred in the port.

- **`RET imm16` gives the number of bytes the callee pops.** `__thiscall` (object in `ECX`) also pops its arguments in the callee. With the object as an explicit argument on the stack, the number of arguments is `imm/4 - 1`. With `__thiscall`, it is `imm/4`. The calling side decides, and within one interface the conventions can differ per slot. The first instructions of a function are not enough to tell.
- **A balanced stack does not prove that a call is right.** `__stdcall(a, b)` and `__thiscall(a, b)` pop the same 8 bytes. The receiver in `ECX` does not show in the argument count. If the original reloads `ECX` right before `CALL [vtable+N]` and reads it nowhere else, the call is `__thiscall`. MSVC makes an indirect `__thiscall` call through a virtual function declared `__thiscall`, not through a function pointer. Helpers written in assembly are not needed.
- **A slot declared `DACOM_API` instead of `__thiscall`** makes callers push `this` on the stack on top of the arguments. That is four bytes of extra stack per call. Nothing reports it as long as both sides are `void*`.
- **Use the declared type of the object that is held.** A local called `Engine` may hold an `IScriptEngine`, not an `IEngine`. In a mass conversion, check the declared type and the argument count of every call.
- **Null checks on a slot stay raw.** `Vtable[N] == nullptr` asks whether the slot is set, and a typed call cannot ask that.
- **Which class a sub-object belongs to** follows from the constructor of the enclosing class (`LEA ECX,[this+N]; CALL <ctor>`) and from the RTTI COL at `vftable[-4]`. The address of a method does not tell, because `/OPT:ICF` merges identical bodies of different classes.
- **Output parameters and the hidden return pointer** change the argument count. A returned structure adds a hidden argument. A handle passed "by address" (`destroy_vb`) must not be replaced by a value.
- **`ADD ECX,4` is the address of a sub-object, not a field load.** Do not confuse `LEA` or `ADD` with `MOV` when you work out a nested object.

## 4. Files

| File | What is in it |
|------|-----------|
| `src/include/DACOM/IIDs.h` | all IID strings in namespace `Iids` |
