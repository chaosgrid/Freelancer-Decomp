# x86math.dll: 3DMathEngine

`x86math.dll` is a small DACOM module with fast 3D operations (matrices, transforms, quaternions, `InvSqrt`). EngBase, Common, RP9, RendComp, Shading, Thorn, alchemy, Deformable2, flmaterials, Content and Server use it.

This page explains how to obtain the object, which types it has, and which numeric properties the port must keep. The port is `src/Engine/X86Math/`. The public ABI is [src/include/X86Math/X86Math.h](../../src/include/X86Math/X86Math.h) (`CI3DMathEngine`, `MathDesc`, and the inlines `Create3DMathEngine` and `MathEngineCached` that the other modules call). The types `Vector`, `Matrix`, `Transform` and `Quaternion` are in [src/include/Math/Math3D.h](../../src/include/Math/Math3D.h). The slots are described in the comments at the functions in `src/Engine/X86Math/X86Math.cpp`. The rules for calling interfaces of other modules are in [cross_dll_protocol.md](../cross_dll_protocol.md).

## How to obtain the object

The DLL has no PE exports (only `DllMain`). Other modules do not link against x86math. They create the object through `ICOManager::CreateInstance` with the descriptor `{size = 0xC, interface_name = "3DMathEngine", implementation = NULL}`. Field `+8` is NULL or `"x86"`. The factory is registered with priority `0x40000000`. The original has its own copy of this creation function in every module that uses the engine; in the port they all call `Create3DMathEngine` from `X86Math.h`.

The result codes are:

- Success: `GR_OK`, and `*out` is the object with AddRef.
- `desc == 0` or no name: `0xFFFFFFFE`.
- Wrong size, name or implementation: `0xFFFFFFFD`.

The name is compared bytewise with `"3DMathEngine"` (13 bytes). `QueryInterface` on the object always returns `*out = 0` and `GR_GENERIC`. The original does not use the IID `"1.11_I3DMathEngine"`, and `CreateInstance` is the only way to get the object. `AddRef` and `Release` always return 1 (singleton). If `CreateInstance` is broken, EngBase gets null math pointers and crashes on the first call.

`DllMain` (attach) creates the object with two vfptrs (math interface and factory, 8 bytes), builds the `InvSqrt` table and registers the component. If `new` fails, it returns TRUE without building the table.

## Types

- `Vector`: 12 bytes `{X,Y,Z}`.
- `Matrix`: 36 bytes, row-major `d[row][col]`. `out = M * v` gives `out.x = row0·v`.
- `Transform`: 48 bytes, a `Matrix` and the translation at `+0x24`.
- `Quaternion`: 16 bytes `{W,X,Y,Z}` (scalar first).

The slot order of `I3DMathEngine` does not match the reconstruction in the Liberty `3dMath.h`. The vtable of the original defines the order. The port's interface has the original's 26 slots; `QuatSlerp` (`+0x58`) takes the weight by value and reads it from its own stack slot, as in the original. The port's callers in alchemy.dll and thorn.dll push the weight as a raw dword, as the original's callers do, through the helper `I3DMathEngineQuatSlerpRaw` in `X86Math.h`, which is not part of the interface.

## Numeric behaviour that must not be simplified

- Most methods use x87 with intermediate values in 80-bit precision. The order of additions, the early rounding to `float`, and reading the source after writing the destination (input and output that overlap) change the result. The port reproduces them literally. An "equivalent" `float` expression rounds differently, so only a comparison with the original is acceptable.
- `G_MinDet = 1e-8f`. When `|det| <= MIN_DET`, `Inverse` and `GeneralInverse` write the adjugate without dividing and return `GR_INVALID_PARMS`.
- **`InvSqrt` and `Sqrt`** use a table with 10 mantissa bits (`0x400` bytes) and two Newton iterations `(3 - y²x) * y * 0.5`. `Sqrt` is the same result times x. In the PE the table is zeros (BSS). `DllMain` builds it with an x87 generator (`FLD (i|0xFC00)<<14`, `FSQRT`, `FDIVR 1.0`, `(bits+0x2000)>>15`) and then sets `table[0x200] = 0xFF` (the mantissa slot of 1.0, where the computed byte overflows). Comparing with the PE file is not useful. Compare with the live table after `DllMain`. A different x87 control word can cause isolated differences.
- **`TransformListMatrix`** is "FastDot". Each matrix row is classified as `==0`, `==1` or other (27 kernel variants, FPU order: Z·C, then Y·B, then X·A). If the sum of "saved operations" over the three rows is below 4, the common triple MAD is used. Otherwise it makes three indirect kernel calls. It does not use SIMD. The `Transform` variant adds the translation on x87 before the final `float` store. With a zero translation it is a tail call into the Matrix version.
- **`QuatSlerp`** is a normalised lerp (nlerp) and not Shoemake slerp. For `dot >= 0` it computes the lerp `A + T*(B-A)`. Otherwise it computes `A - T*(A+B)` (lerp towards `-B`). The normalisation uses `FSQRT` and `FDIVR 1.0`, and does not use the table-based `InvSqrt`. A zero length is not checked.
- `MatrixToQuaternion` and `QuaternionToMatrix` use the standard formulas (trace, or the largest diagonal). `MatrixToQuaternion` chooses the branch with an x87 comparison, including unordered values. Rounding to `float` happens only when the results are written.

## Differences in the port

1. There is no CRT `_initterm` or onexit. `DllMain` builds the table explicitly after a successful `new`.
2. The FastDot kernels are naked `thiscall` members of `FFastDot`. As in the original, each kernel returns its result unrounded in ST0, and `StoreKernelAdd` adds the translation to that value before the single `float` store. A C++ return would round the result to `float` before the addition. The thresholds and the layout are the same. Slots 16 and 17 stay `DACOM_API` stdcall.
3. The object is created with `::operator new(8, nothrow)` and placement new. MSVC writes the vfptr itself, and the original does it by hand. `sizeof == 8`.
4. `QueryInterface` and `CreateInstance` of the port check the output pointer for NULL. The original writes without a check.
5. Some methods are not completely checked with respect to the preparation of arguments on the FP stack.
