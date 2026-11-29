# Substitutions

A substitution is code in this project that implements something by a different mechanism than
the original game.

## Rule

The project rebuilds the mechanisms of the original game. A substitution is removed and replaced
by a rebuild of the original mechanism.

## Related cases

- **Unused module.** A module is rebuilt and matches the original, but the code that calls it in
  the original has not been rebuilt, so the module does not run. The missing calls are rebuilt
  from the original caller. Until then, changes to the module have no visible effect.
- **Missing code.** A part of the original has not been rebuilt. The place is marked with a
  comment. No stand-in code is added.

## Recorded differences

The deliberate differences from the original are listed in [deviations.md](deviations.md).

No substitution is known whose behaviour differs from the original, apart from the differences that the group "Same behaviour, different source" of deviations.md names itself (the draw order of the star lens flare beads, the last bits of trigonometric results in the physics step).

## Differences that are not substitutions

- **Containers and C runtime.** The code uses `std::map`, `std::vector` and the current C
  runtime where the original used the 2003 versions. Lookups and iteration order must give the
  same results. See [crt_compat.md](crt_compat.md).
- **Renderer.** The original renders through Direct3D 8. This project translates those calls to
  Direct3D 9. See [re/rp9.md](re/rp9.md).

## Signs of a substitution

- A function whose comment names an address in the original, but whose body does not follow the
  original function.
- A call that bypasses a module's interface where the original goes through the interface.
- A function body that is empty or only returns success, where the original does work.
- A condition around drawing or updating that the original does not have.

Whether code is unused is decided by the original: code counts as unused only if nothing in the
original game calls it.
