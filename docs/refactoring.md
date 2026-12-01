# Code rules

Rules for changing the code without changing what the game does.

The source was rebuilt from the original game, function by function. Most functions carry a
comment with the address of the original function they were rebuilt from, written as
`FUN_0049aa30` or `.text:065c3730`. That address is what lets anyone check a function against
the original, so it stays with the function through every rename and move.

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
- Keep the original address in the comment on the declaration. A renamed virtual function also
  keeps its slot offset in the comment.
- A name that is looked up as text at run time stays as it is: a function found with
  `GetProcAddress`, a name bound to a script, an ini key, a registry value.

### Naming convention

One convention holds for every name the project's source declares, including names that the
original's source spelled differently and names that a DLL exports. All modules are built from
this source together, so an exported name changes on both sides at once. It is applied module by
module; a module that has had no naming pass keeps its present names until then. The network
modules (rpclocal, RemoteServer, RemoteClient, RemoteCommon, DALib) follow it.

1. Classes: `C` followed by a capitalised name (`CShip`, `CDPClient`). Interfaces: `I`
   (`IServerImpl`). Plain data structs: a capitalised name without prefix, with a suffix that
   says the role where one fits (`EquipDesc`, `LoginInfo`). Enum types: a capitalised name
   (`DestroyType`). A record with a virtual function, a method, a destructor or a polymorphic
   base is a class; any other record is a plain data struct. An alias of a class is named like
   a class. A function-pointer typedef ends in `Fn` (`GetClientInterfaceFn`). A template type
   parameter ends in `Type` (`PacketType`); single letters stay.
2. Functions and methods: capitalised words (`GetShip`, `HandleClientLogout`).
3. Class members: `m_` and a capitalised name (`m_Server`). Static members: `s_` (`s_GroupMap`).
   Globals: `g_` (`g_Windowed`). Fields of a plain data struct: no prefix, first word in lower
   case (`info.maxPlayers`).
4. Constants and enumerators: upper case with underscores (`CRUISE_DRAG`). An enumerator of an
   unscoped enum starts with the words that name its group (`PACKET_CHANNEL_COMMON`).
5. Locals and parameters: first word in lower case, later words capitalised (`maxPlayers`).
6. No letters that state a type: no `b` for booleans, no `p` for pointers, no `dw`, no `k` for
   constants, no `S` or `X` before a struct, no `F` or `G`.
7. Abbreviations keep their capitals inside a name (`GroupID`, `INIFiles`); at the start of a
   local, parameter or field they are lower case (`iniFiles`). The abbreviations written in
   capitals: BPS, CD, CSV, DP, FL, GF, GUID, HP, ID (IDs), INI, IP, MD5, MP, NN, RPC, RTC, SP,
   UI, URL.
8. Where the original's source is known to have used another name (from an exported symbol, a
   class name stored for run-time type information, or a text), a short comment on the
   declaration gives it: `// retail: get_position`.
9. A rename includes the comments: a word that names an entity is written with its present
   name. The original's names appear only in `// retail:` comments and in sentences about the
   original.

Outside the convention:

- names declared by Windows, DirectX, the C++ standard library and third-party source kept in
  the tree (the physics library, Lua, zlib), and the member names those interfaces require
  (`begin`, `size`, `QueryInterface`);
- names looked up as text at run time (see above);
- placeholder names made from an offset (`Field_0x10`).

## Comments

Keep comments short. Say what the reader cannot see from the code itself:

- who owns an object and how long it lives,
- units, and whether a number counts bytes or elements,
- why an unusual order matters,
- what the original does at this place, with the address, where that explains the code.

A long explanation goes into the comment above the function or into the module's page under
`docs/re/`. Comments describe the code as it is. They contain no history and no dates.

Every source file starts with a short comment that says what the file holds. Its last line names
the original module the code comes from, or says that the file exists only in this project.

## Types and casts

- Replace `void*` and byte pointers by the real type once every place that produces or uses the
  value agrees on it. Changing a type does not change who owns the object: no new `AddRef` or
  `Release`, no smart pointers.
- Remove a cast by fixing the type of the member, argument or return value it works around.
  Do not swap one kind of cast for another mechanically.
- Take care with three things when removing a cast: a pointer to a class with several base
  classes moves when it is converted, `const` must not be dropped, and reading a float's bits
  as an integer is not the same as converting its value.
- A type shared between DLLs is declared once, in a header under `src/include/`. Change all
  users together, and keep the order of virtual functions.
- Three floats that are a position, a direction or a size are a `Vector`; three floats that are
  a colour are an `FColorRGB`. An array stays an array where the code walks it with an index.

## Memory

- Use `new`, `new[]`, `delete` and `delete[]` in place of raw allocation calls when the type and
  the number of objects are known. Change the allocation and every release of it together.
- Keep the order of initialisation, construction and destruction.

## Constants

- Replace a bare number by an existing enum or named constant when its meaning is certain.
  Keep its width and sign. Do not merge values of different kinds into one enum.
- A string resource id is an enumerator of `EStringId` (`src/include/string_ids.h`), which
  carries the original text. A new id gets an enumerator there.

## Functions and classes

- A function that belongs to a class in the original is a member function here too, called as
  `Object->Function(...)`.
- Access members by name. Where code reads a member as an offset from a base pointer, replace
  the offset by the named member and convert every use of that offset in the same change.
- Do not reorder global variables whose initialisation depends on one another.

## Bugs

The original game has bugs. Some are fixed in this project, others are kept. For a bug that is
not yet listed:

- Do not fix it inside a cleanup. Report it, with what the code does and what it was meant to do.
- Check the claim against the original code before anything is changed. Some apparent bugs are
  behaviour that other code depends on.
- A fix is its own change, decided by the project owner. It is then listed in
  [retail_bugs_fixed.md](retail_bugs_fixed.md) with what the original does, what the code does
  now, and what a player can notice.
- A fix that changes how the unmodified game looks or plays is optional: it sits behind a switch
  in `src/include/optional_fixes.h` and is off by default.
- Where the code behaves differently from the original for another reason, the difference is
  listed in [deviations.md](deviations.md); a difference only in source form or compiled code is
  not listed.
