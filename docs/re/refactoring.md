# Readability refactoring

Rules for tasks that improve the readability of already ported code (RP9, RendComp, Shading,
flmaterials, etc.) without changing behaviour.

## Names and comments

- Replace `SlotNN`, `FUN_...` and uninformative names with meaningful ones only after reading the
  implementations, the consumers and the retail listing. A name describes a proven contract (copy
  or ownership transfer, bytes or elements, requested or applied state); do not guess unknown
  semantics.
- Rename the declaration, the implementations and every consumer in one change. Keep the retail
  anchor (the address or the `FUN_...` name) on the declaration: it is what ties the new name to
  the listing. A renamed virtual slot also keeps its slot offset in a comment
  (`// formerly slot +0x50`).
- A member whose meaning is not established keeps a placeholder name made from its offset
  (`Field_0x10`, `Flag29`) and a comment saying what writes it and whether anything reads it. A
  descriptive-sounding name without evidence is worse than the placeholder.
- Comments are short: contract, ownership, lifetime, units, non-trivial ordering, and how the
  code was established from the listing. A long proof belongs in the comment block above the
  function or in the module's document under `docs/re/`, not between the statements.

## Types and casts

- Replace `void*` and byte pointers with concrete types when all producers and consumers
  confirm it. A type change does not change ownership: no `AddRef`/`Release`, smart pointers, or new
  lifetime policy.
- Eliminate casts by fixing the types of fields, arguments and return values; mechanical replacement of
  `static_cast`/`reinterpret_cast` is forbidden. Do not lose the base-class address adjustment under
  multiple inheritance, do not strip `const`, and distinguish a numeric conversion from carrying over the
  bit representation of `float`, colors and packed data.
- A type crossing a DLL boundary is declared once in `src/include/<module>.h`; all consumers
  are changed in the same task, and the order of virtual methods and `DACOM_API` are preserved.

## Memory and initialization

- Replace raw `operator new`/`delete` with `new`, `new[]`, `delete`, `delete[]` when the type
  and the number of objects are known; change the allocation and all release paths together.
- Preserve initialization, construction and destruction order, exception handling and ownership.
  Verify separately the move from a raw block to objects with constructors. Example:
  four `FRpVertexStream` zeroed by hand are equivalent to `new FRpVertexStream[4]{}` with `delete[]`.

## Constants and methods

- Replace magic numbers with existing enums and named constants when the meaning is unambiguous
  (the state identifier in `SetRenderState`/`GetRenderState` is `D3DRENDERSTATETYPE`; the state
  value stays a number, since it holds different kinds of data). Preserve width, signedness and bit
  semantics; do not merge heterogeneous values into one enum.
- Return free functions to real C++ objects according to the retail listing (constructor chain,
  `this`, calls, RTTI). Replace `Base + Offset` accesses with named fields only after converting
  all consumers of the numeric offsets; do not change the field layout before that.
- Do not reorder globals with complex initialization (for example RP9) until their contracts
  are recovered from the full inventory: initializers, writers, readers.
- A string resource id passed as a literal is an enumerator of `EStringId`
  (`src/include/string_ids.h`), whose declaration carries the retail text; a new id gets an
  enumerator there, not a comment at the call.
- Three floats that are a position, direction or extent are a `Vector` (`src/include/math3d.h`,
  with `Matrix`, `Transform` and `Quaternion`); three floats that are a colour are an `FColorRGB`
  (`src/include/color_rgb.h`). An array stays an array where the code walks it with an index.

## Change boundaries

Refactoring preserves algorithms, order of actions, branching, errors, side effects and object
lifetimes. Defensive checks and incidental modernization are not added. A discovered behavioural defect
is recorded in [../sweep_issues.md](../sweep_issues.md) and is fixed in a separate change, once the
owner has decided; a fix that departs from retail is then entered in [deviations.md](deviations.md).

Renaming an exported symbol changes the export: check the export surface
(`dumpbin -exports`) and the imports of all consumers.

A build that succeeds and better names prove nothing about behaviour. A refactoring change is
proven by comparing the compiled functions before and after it: they must be identical, or differ
only in ways that are understood and written down (the same operations in another order or
register). A statement about what retail does is proven by reading the listing.
