# Code rules

Rules for changing the code without changing what the game does.

The source was rebuilt from the original game, function by function. A function rebuilt from the
original carries that function's address in the comment above its definition, written as
`// Retail: 0x065c3730`. That address is what lets anyone check a function against the
original, so it stays with the function through every rename and move.

## The basic rule

A cleanup does not change behaviour. The same steps run in the same order, with the same
results, the same errors and the same object lifetimes.

- Do not add safety checks, and do not modernise code on the way.
- If you find a bug, leave it and report it. A fix is a separate change (see [Bugs](#bugs)).
- A successful build does not show that behaviour is unchanged. Compare the compiled functions
  before and after the change. They must be identical, or differ only in ways that are
  explained, for example the same operations in a different order.

### Closeness to the original

The aim is the original's behaviour in readable code. The compiled code does not have to match
the original's, or the previous build's, instruction for instruction.

- A change is acceptable when the same operations run on the same values with the same effects:
  other registers, another stack layout, another order of basic blocks, a helper that is inlined
  or called, stores of independent values in another order.
- Where two forms behave the same, the more readable one is used, also where the original's code
  has another shape: a test of a pointer that cannot be null, a helper the compiler inlines or
  does not inline, a value copied through a temporary.
- These stay exact: the bytes written to packets and files; floating-point results that feed an
  integer conversion, a comparison, the physics state, a packet or a file; the order of calls and
  writes that other code can observe; when objects are created and destroyed.
- The comparison of compiled functions finds unintended changes. A difference is read and
  explained. A difference alone is no reason to undo a change.

## Names

- Give a function, member or parameter a real name only when you know what it does. Read the
  code that writes it, the code that reads it and the original function first. Do not guess.
- A member whose purpose is not known keeps a placeholder name made from its offset, such as
  `Field_0x10`, with a comment saying what writes it and whether anything reads it.
- Rename everywhere in one change: the declaration, the definition and every use.
- Keep the original address in the comment above the definition (see [Comments](#comments)).
- A name that is looked up as text at run time stays as it is: a function found with
  `GetProcAddress`, a name bound to a script, an ini key, a registry value.

### Naming convention

One convention holds for every name the project's source declares, including names that the
original's source spelled differently and names that a DLL exports. All modules are built from
this source together, so an exported name changes on both sides at once. The whole tree follows
it.

1. Classes: `C` followed by a capitalised name (`CShip`, `CDPClient`). A record with a virtual
   function or a polymorphic base is a class. Every other record has a capitalised name without
   prefix, also when it has constructors, a destructor or methods (`EquipDesc`, `INIReader`,
   `FixedString`, `LoginInfo`); a suffix says its role where one fits. Interfaces: `I`
   (`IServerImpl`). Enum types: a capitalised name (`DestroyType`). An alias of a class is named
   like a class. A function-pointer typedef ends in `Fn` (`GetClientInterfaceFn`). A template
   type parameter ends in `Type` (`PacketType`); single letters stay.
2. Functions and methods: capitalised words (`GetShip`, `HandleClientLogout`). A function,
   global or class whose name starts with a module tag keeps the tag and its underscore, and both
   parts are written by the rules (`Movie_IsPlaying`, `DACOM_Acquire`). Other underscores are left
   out (`INIReader`).
3. Data members. A record with behaviour keeps its data members private, or protected where
   derived classes use them directly (see [Access](#access)), and names them `m_` and a
   capitalised name (`m_Server`). A record has behaviour when its fields are used mostly inside
   its own member functions; it can be a class (`CShip`) or a record without virtual functions
   (`StreamingSound`). A data record has public fields without prefix, each word capitalised
   (`AccountName`, `ShipID`), also when it has helper methods. One-letter fields and the fields
   of math types stay in lower case: `Vector` has `x`, `y` and `z`. A field never takes the name
   of a type; it is named for its role then (`Costume BaseCostume`). Data records
   are descriptions, parameter blocks, packet and file payloads and math types. A record that
   only carries data is a data record also when it has virtual functions and a `C` name by
   rule 1 (`CShipCreateInfo`). In a member function, no parameter or local has the name of a
   member or field. Static members: `s_` (`s_TheMaker`). Globals: `g_` (`g_Engine`).
4. Constants and enumerators: upper case with underscores (`NO_AFFILIATION`), also a constant
   declared inside a function (`COLUMNS`). An enumerator of an unscoped enum starts with the words
   that name its group (`EQUIP_TYPE_NONE`, `CLASS_SHIP`, `PACKET_CHANNEL_COMMON`).
5. Locals and parameters: first word in lower case, later words capitalised (`maxPlayers`).
6. No letters that state a type: no `b` for booleans, no `p` for pointers, no `dw`, no `k` for
   constants, no `S` or `X` before a struct, no `F` or `G`.
7. Abbreviations keep their capitals inside a name (`GetShipID`, `s_FuseINIFiles`); at the start
   of a local, parameter or field they are lower case (`iniPath`). The abbreviations written in
   capitals: AABB, AI, ALE, ARGB, BPS, CD, CLSID, CPU, CRC, CSV, DA, DB, DDS, DP, FL, FX, GF, GPU,
   GUID, HP, HTTP, HUD, IB, ID (IDs), IID, IME, INI, IP, LOD, MD5, MP, NN, RGB, RGBA, RPC, RTC, SP,
   TGA, UI, URL, UTF, UV, VB, XML.
8. Where the original's source is known to have used another name (from an exported symbol, a
   class name stored for run-time type information, or a text), a short comment on the
   declaration gives it: `struct ClientStats  // retail: client_stats_t`.
9. A rename includes the comments: a word that names an entity is written with its present
   name. The original's names appear only in `// retail:` comments and in sentences about the
   original.

Three schemes keep apart names that the rules alone would make equal:

- the classes of the namespace `Archetype` end in `Archetype` (`Archetype::CShipArchetype`, beside
  Common's `CShip`);
- Server.dll's game object classes carry `Srv` after the `C` (`CSrvShip`);
- a type that a method of the same name would hide ends in `Info` (`ActivateCruiseInfo`).

Outside the convention:

- names declared by Windows, DirectX, the C++ standard library and third-party source kept in
  the tree (the physics library, Lua, zlib), and the member names those interfaces require
  (`begin`, `size`, `QueryInterface`);
- names that outside code calls on a record of this project: the members of a traits class given
  to a library template (`compare` of `CaseInsensitiveCharTraits`), and an override of a virtual function of
  an outside class (`element_added` of `PhySys::CPhantom`);
- namespaces, which keep their names (`pub`, `Archetype`);
- COM identifiers, which follow COM's scheme of `IID_` or `CLSID_` and the interface or class name
  (`IID_IGunAccount`, `CLSID_GunConnection`);
- names looked up as text at run time (see above);
- placeholder names made from an offset (`Field_0x10`).

## Files

- A file is named after the class or record it mainly holds, in that name's spelling without the
  `C` (`CShip` is in `Ship.h` and `Ship.cpp`), or after its topic in capitalised words
  (`ObjectLookup.cpp`). Abbreviations keep their capitals (`XMLReader.cpp`). A class name with an
  underscore keeps it (`HUD_Status.cpp`).
- The folder states the module. A file name has no module prefix. Where two modules have a class
  for the same thing, the class names differ and the files with them
  (`Common/Objects/Ship.cpp`, `Server/Space/SrvShip.cpp`).
- A header and its source file have the same base name. A header that only its own module
  includes ends in `Internal` (`ObjectInternal.h`) and is never included from another module.
- A header that more than one module includes is under `src/include/<Module>/`. Every class and
  function that a DLL exports is declared there.
- Include lines: a shared header by module and name (`#include "Common/Ship.h"`), a header of
  the file's own folder by its name alone (`#include "ObjectInternal.h"`), a header of the own
  module in another folder from the module's root (`#include "AI/AISteerInternal.h"`). No
  include reaches `src/include` through `../`.
- The first comment of a file says what the file holds and, where it is known, names the
  original's binary and source file in one line (`// Retail: Common.dll, Common\CShip.cpp.`).
  The original's path is written as the binary spells it.
- In a project file, the order of the source files is the link order and the order in which
  globals with constructors are initialised. A new file is added at the place that keeps this
  order; the list is never sorted. Moving a global with a constructor to another file is a code
  change and is checked as one.
- The functions, constants, variables and types that only one source file uses are in an unnamed
  namespace in that file, not `static`. The comment line directly above `namespace` says what the
  block holds: `// Constants local to this file.`, `// Variables local to this file.`,
  `// Types and helpers local to this file.` (at least one type) or
  `// Helpers local to this file.` (anything else). The block closes with `} // namespace`.
- Third-party source in the tree (the physics library, Lua, zlib, qhull) keeps its file names.

## Comments

A comment says what the code does, or why it looks odd: behaviour of the original kept on
purpose, a type or an order chosen for exact floating-point results, a difference from the
original, a known bug that is kept or fixed. Keep comments short, in plain present tense, one
idea per sentence. Say what the reader cannot see from the code itself:

- who owns an object and how long it lives,
- units and ranges, and whether a number counts bytes or elements,
- conditions, side effects, and why an unusual order matters,
- what the original does at this place, where that explains the code.

Comments describe the code as it is. A comment that only repeats the declaration or the code is
left out. These do not belong in a comment: history and dates, how a fact was found or proved,
addresses of single instructions or data, member offsets, sizes of classes, virtual table slots,
instruction text, and compiler mechanics such as adjustor thunks or folded functions. Offsets and
sizes are written only on packet and file records and on records still handled as raw memory,
the records that have size or offset asserts (see [Types and casts](#types-and-casts)).

- A header says what a class is for, what a function does where its name does not say it, and
  what a member holds. It contains no addresses.
- In a source file, the comment block directly above a function gives a short description where
  the body is not obvious. Its last line is the address of the original function, as
  `// Retail: 0x06295fa0`: the full virtual address, eight lower-case hex digits. A function
  with no counterpart in the original has no address line.
- Comments inside a body explain a step, an order or a kept behaviour of the original. They
  contain no addresses.

A long explanation goes into the comment above the function or into the module's page under
`docs/re/`.

Every source file starts with a short comment that says what the file holds. Its last line names
the original module the code comes from, or says that the file exists only in this project.

## Types and casts

- Replace `void*` and byte pointers by the real type once every place that produces or uses the
  value agrees on it. Changing a type does not change who owns the object: no new `AddRef` or
  `Release`, no smart pointers.
- Remove a cast by fixing the type of the member, argument or return value it works around.
- Write a conversion between number types, or between an enum and a number, as `(type)x`. Casts
  to pointers and references are `static_cast`; `reinterpret_cast` and `const_cast` stay. A
  floating-point conversion keeps `static_cast` where `(type)x` makes the compiler compute or
  store intermediate values differently (about 1,800 places).
- Read the bits of a value as another type with `BitCast`, and store bits into an existing object
  with `BitCopy` (`src/include/Port/BitCast.h`). A float result of `BitCast` can pass through the x87
  unit, so use it only for bits that are a float value; where a float object receives bits that
  may be anything (an integer or a pointer kept in a float slot, a field read from a file or a
  packet), use `BitCopy`, which is exact for every bit pattern.
- Packet and file records keep integer-typed fields for float values that are only passed on.
- Size and offset asserts (`static_assert` on `sizeof` and `offsetof`) exist for packet, file and
  external-interface records and for records still handled as raw memory. Other records have
  none.
- Take care with three things when removing a cast: a pointer to a class with several base
  classes moves when it is converted, `const` must not be dropped, and reading a float's bits
  as an integer is not the same as converting its value.
- A type shared between DLLs is declared once, in a header under `src/include/`. Change all
  users together, and keep the order of virtual functions.
- Three floats that are a position, a direction or a size are a `Vector`; three floats that are
  a colour are a `ColorRGB`. An array stays an array where the code walks it with an index.

## Memory

- Use `new`, `new[]`, `delete` and `delete[]` in place of raw allocation calls when the type and
  the number of objects are known. Change the allocation and every release of it together.
- Keep the order of initialisation, construction and destruction.

## Constants

- Replace a bare number by an existing enum or named constant when its meaning is certain.
  Keep its width and sign. Do not merge values of different kinds into one enum.
- A string resource id is an enumerator of `StringID` (`src/include/Resources/StringIDs.h`), which
  carries the original text. A new id gets an enumerator there.

## Functions and classes

- A function that belongs to a class in the original is a member function here too, called as
  `Object->Function(...)`.
- Access members by name. Where code reads a member as an offset from a base pointer, replace
  the offset by the named member and convert every use of that offset in the same change.
- Do not reorder global variables whose initialisation depends on one another.
- When the rest of a function or loop body is one `if` block without `else`, or the block is
  followed only by a `return`, `continue` or `break`, write the test as an early exit and leave
  the block unindented. Invert a comparison of integers or pointers by its operator and any other
  condition as `!(...)` (a floating-point `a >= b` is not `!(a < b)`), so that the condition is
  still evaluated once and in the same order; do not do it where an object of the block would be
  destroyed later than before. The rewrite stays when the behaviour is the same (see
  [Closeness to the original](#closeness-to-the-original)).
- Use the shared helpers in place of their long forms: `ObjectCast<T>` and `IsObjectClass`
  (`Object.h`) for a class test of a `CObject`, `WatchedObject` (`IObjInspectImpl.h`) for
  the object a watcher holds, `MatrixSetIdentity` and `TransformSetIdentity` (`Math3D.h`),
  `TextOrEmpty` (`TextOrEmpty.h`) for a text that may be null, and the `Hide`, `Show`,
  `Disable` and `Enable` members of `CWinControl` for a constant visibility or state.
- A vector or matrix set from constants is one braced assignment (`pos = {0.0f, 0.0f, 0.0f};`).
  Common's physics and AI code writes the components one by one where a braced assignment would
  change how intermediate values are stored.

### Access

- The data members of a class are private. A member is protected when derived classes use it
  on their own object in ways the public functions do not cover: writes in overrides and
  constructors, composite updates, address arithmetic. All other code, including a derived class
  working on another object, uses the public member functions.
- A trivial accessor is defined inline in the class body. A getter `GetX() const` returns the
  value, or a const reference for a class type; a setter `SetX(value)` stores the value; a
  predicate is named `IsX` or `HasX`. A getter that hands out a non-const reference to data (a
  record, a vector, an array, a string) says so in its name (`GetMutableSnap`). A member that is
  itself a class with private data, such as a manager or a list class, is handed out by a const
  and a non-const getter of the same name (`GetEquipManager`). Where the original has the
  accessor under another name, a `// retail:` comment gives that name.
- Where outside code writes a member in a recurring pattern, such as two fields always written
  together or a flag bit set and cleared, the class has a named operation for it
  (`SetGroupMission`, `ShowAndActivate`) and the sites call it.
- A direct write becomes a call of a plain setter. An accessor or operation that does more than
  the write replaces a direct write only where the original calls or inlines it at that place.
  `CShip::SetThrottle` also switches the engine on; it replaces the written-out blocks at the
  two places where the original has `set_throttle` inlined.
- Functions that work on one class's data become its member functions in the same change.
- A class is completed together with its bases, base first. A base shared by many classes keeps
  its access until it is done as one unit.
- Offset checks that private members keep out of namespace scope go into a nested
  `struct LayoutCheck`, declared in the class and defined after it.
- MSVC does not check access to the members of an anonymous union. Their uses from outside the
  class are found by search.

## Bugs

The original game has bugs. Some are fixed in this project, others are kept. For a bug that is
not yet listed:

- Do not fix it inside a cleanup. Report it, with what the code does and what it was meant to do.
- Check the claim against the original code before anything is changed. Some apparent bugs are
  behaviour that other code depends on.
- A fix is its own change, decided by the project owner. It is then listed in
  [retail_bugs_fixed.md](retail_bugs_fixed.md) with what the original does, what the code does
  now, and what a player can notice.
- A fix for a case that can almost never occur and that changes nothing observable gets at most
  a comment at the place, and no row in the lists.
- A fix that changes how the unmodified game looks or plays is optional: it sits behind a switch
  in `src/include/Port/OptionalFixes.h` and is off by default.
- Where the code behaves differently from the original for another reason, the difference is
  listed in [deviations.md](deviations.md); a difference only in source form or compiled code is
  not listed.
