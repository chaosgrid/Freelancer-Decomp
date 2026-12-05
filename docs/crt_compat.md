# C runtime and STL: matching the behaviour of the original

The 2003 binaries of the original game link against the system `MSVCRT.DLL`, `MSVCP60.DLL` or `CRTDLL.DLL` (VC6), or contain a statically compiled VC6 STL. The port is built with a current MSVC and uses the UCRT and the current STL.

Calls of the same name do not always behave the same way. These behaviours differ: number parsing and printing, rounding, container capacity, the failure path of `operator new`, argument validation and locale tables.

Where a game value depends on such behaviour (a hash ID, text on the HUD, a Lua string key), the port reproduces the behaviour of the original. It does not reproduce the binary interface.

Binary compatibility with the original DLLs is not a goal. The `std::string` layouts, the stream vtables, the copy-on-write counters and the private MSVCP60 methods are not reproduced. The port's DLLs use the current STL between them.

## Modules

| What | Where |
|---|---|
| `MsvcrtAtoi`, `MsvcrtWtoi` (+ `MsvcrtWideCharToDigit`, `MsvcrtIsWideSpace`) | `src/include/Port/MsvcrtCompat.h` |
| `MsvcrtAtof` (decimal branch, integer mantissa) | `src/Game/Common/Core/MsvcrtAtof.{h,cpp}` |
| `MsvcrtLegacyVsnprintf`, `MsvcrtFormatLuaNumber`, `MsvcrtNumericVsnprintf` | `src/include/Port/MsvcrtNumericFormat.h` |

Where they are used:

- `MsvcrtAtoi`, `MsvcrtWtoi`: every direct decimal integer parse in the game sources. A ported call of the old runtime's `atoi` / `atol` / `_wtoi` / `_wtol` is written as `MsvcrtAtoi` / `MsvcrtWtoi`; `atoi` and `std::atoi` are forbidden. Where the original calls something else at that place (`strtoul`, its own parser), exactly that is ported. `src/Game/Content` and `src/Engine/IMEUI` contain no bare `atoi` / `atol` / `_wtoi`; `src/Engine/RP9` has not been checked for them.
- `MsvcrtAtof`: Common `ValueNum`, the decimal branch of `ParseNumber`, and the conversion of BINI strings to float.
- `MsvcrtFormatLuaNumber`: `luaV_tostring` in Thorn and luaprofile (`lvm.c`).
- `MsvcrtNumericVsnprintf`: `NumberStringChild::Printf` and `FormatFloat` (`FontString.cpp`).

## Behaviour that is reproduced

- **`atoi`/`atol`/`_wtoi`.** The original runs the loop `total = 10*total + digit` with no overflow check, so the result wraps modulo 2^32. UCRT saturates to `INT_MAX`/`INT_MIN`. The game data stores 32-bit hash IDs in decimal notation (`ship_archetype = 2806013121`, mission target hash IDs in saves via `%u`). Saturation breaks them, and even the "zero / non-zero" checks. Whitespace for `atoi` is exactly `0x09..0x0d` and `0x20`. For `_wtoi` it is the set from `MsvcrtIsWideSpace`, and the `_wtoi` digits are 18 Unicode decimal blocks (`_wchartodigit`). The tables are explicit and do not depend on the process locale; the original does not change `LC_CTYPE`, so its result is the same. Compared with the 32-bit `msvcrt.dll` of Windows 10 19045 on 2 million random strings, the helpers gave 0 differences. The original calls whichever `msvcrt.dll` the system has; for older versions the whitespace set and the Unicode digits that `_wtoi` accepts were not measured.
- **`atof` (Common).** The old grammar yields 0 and stops parsing for `0x10`, `0x1p+2`, `inf` and `nan`. Modern parsing accepts hex and infinities. The implementation takes up to 24 input digits, uses decimal powers with an extended mantissa, rounds before converting to `double`, and handles the sign of zero, the range and `errno`. It does not depend on the x87 precision. The power tables and the subnormal conversion are checked against `_ld12tod` of the system MSVCRT. `ParseNumber` has its own base-N parse and cannot be replaced by `strtod`.
- **`_ftol` in `INI_Reader::get_value_int`** (`063107c0`). A float parameter of a BINI value is truncated to 64 bits, and the low 32 bits are the result (`2^32` gives 0), as in the original.
- **Other `_ftol` calls of the original.** The port casts the value to `long long` and keeps the low 32 bits (or the low byte). In code built with `/arch:IA32` the compiler implements this cast with the CRT helper `__ftol2`, which truncates toward zero in every rounding mode and gives `0x8000000000000000` for NaN, infinities and magnitudes of 2^63 or more, as `_ftol` does. A cast straight to `int` would use `__ftol2_sse`, whose result for magnitudes of 2^31 or more is `0x80000000`.
- **Lua number to string** (`sprintf("%.16g")`). The old CRT gives a three-digit exponent (`1e+020`), `1.#INF` and `1.#QNAN`, and rounds from 17 to 16 digits. The legacy stdio options alone are not enough (14,888 differences on a random sample). The formatter therefore builds 17 digits through `_ecvt_s`, rounds them itself and prints by the `%g` rules. The Lua lexer and `luaO_str2d` parse literals with their own loop, so `strtod` is not involved there.
- **HUD `%.Nf` with a literal suffix.** Half values round away from zero: `sprintf("%.0f", 2.5)` gives `"3"` (UCRT gives `"2"`), and `%.1f` of 1.25 gives `1.3` (UCRT gives `1.2`). Significant digits and zero padding are unchanged. A single `%.Nf` with N <= 100 is covered. Other formats go through the UCRT legacy policy (`_CRT_INTERNAL_PRINTF_LEGACY_*`), and an arbitrary `printf` is not guaranteed to match.

Measured coverage (`crt_numeric_regression`, `Release|Win32`): 20,025 `atof` comparisons (`double` bits and `errno`), 300,009 Lua formatter cases, 2,988,419 HUD formatting cases and 41 bounded-buffer cases, with 0 differences. These are finite samples and do not cover all inputs.

## Known UCRT / MSVCRT differences (measured)

| Case | MSVCRT (retail) | UCRT |
|---|---|---|
| `atoi("2806013121")` | -1488954175 | 2147483647 |
| `atof("0x10")`, `atof("inf")` | 0 | 16, Inf |
| `sscanf("1e+", "%lf", &d)` | 1, writes 1.0 | EOF, writes nothing |
| `sprintf("%.0f", 2.5)`, `"%.1f"` of 1.25 | `3`, `1.3` | `2`, `1.2` |
| `sprintf("%.16g", 1e20)` | `1e+020` | `1e+20` |
| Inf/NaN in `%g` | `1.#INF` / `1.#QNAN` | `inf` / `nan` |
| `strtoul("-4294967297", 0, 10)` | 1, ERANGE | 4294967295, ERANGE |
| `operator new(SIZE_MAX)` | null | `std::bad_alloc` |
| `_stricmp("a","z")` | -1 | -25 (sign matches) |
| `iswspace(U+0085)`, `iswcntrl(U+00AD)` | false | true |
| `iswctype` | mask differences at U+00AA/B5/BA, U+0085, U+00AD, U+0009/A0 | — |
| `strftime("%c")` in the C locale | `06/06/24 08:02:03` | `Thu Jun  6 08:02:03 2024` |
| `acos(0.5)` (scalar export) | differs by 1 ULP | — |
| `pow(NaN, 0)` | NaN, `EDOM` | 1, `errno` = 0 |
| `localtime` < 0 | NULL, `errno` not set | NULL, `EINVAL` |
| `_ftol` / out-of-range conversion | low 32 bits (4294967296 → 0) | `0x80000000` |
| `clearfp` | does not return SSE flags | returns a normalised status |

These match, and must not be changed: `rand`/`srand` (4 seeds x 100,000 values), `strtol` for valid strings, `isalnum`/`isalpha`/`isdigit`/`isspace`/`isxdigit`/`tolower`/`toupper` in the C locale, `iswspace` except U+0085, `memcmp`/`strcmp` by sign, `qsort` (127 arrays), `calloc` (failure on overflow on both sides) and `_snprintf` (return and bytes for count 0..6). Replacing `rand` with `mt19937`, or `sscanf("%d")` with `strtol`, changes the mechanism.

## STL and C++ runtime

Selected bodies of the statically compiled STL and of MSVCP60 were compared with the current `std::`. The results that matter for maintenance:

- **`vector<T>` growth.** The original takes `size + max(size, 1)`. The current STL takes `max(new, cap + cap/2)`. Contents and insertion of an element of the same vector match. Capacity and the size of the allocator request differ. Capacity on its own does not change game logic. Code that depends on the `c_str()` or `data()` address after growth must be checked separately.
- **Allocation failure.** The original `operator new` (MSVCRT) returns null. The current one throws `bad_alloc`. The original's compiler therefore tests the result of every `new` expression for null before it runs the constructor, and stores null when the allocation failed. The port does not reproduce these tests: with the current `operator new` the null case does not occur, and the process ends at the failed allocation. On an exception, VC6 `string::_Grow` repeats the allocation with `(request+2)*width`. A vector of the original in the empty state, with a null from the allocator, skips the store and leaves wrong bounds. This state is not reproduced. Any other failure policy is a deliberate deviation.
- **`filebuf::setbuf`.** `setbuf(nullptr, 0)` returns null with `EINVAL` in the original (`_IOFBF` mode) and returns `this` (unbuffered) in the current STL. `setbuf(buf, 16)` keeps ownership of the borrowed `FILE` in the original, and the current STL closes it in the destructor. `setbuf(buf, 1)` invokes the invalid-parameter handler (by default the process is terminated).
- **Imported data.** For `npos` and `_Nullstr` the numeric sentinel matches. The address of the empty string differs in the current STL. This is string storage and has no effect on behaviour.
- **Exceptions.** No behavioural differences were found in the selected areas: constructors, copying and destructors of `logic_error`/`runtime_error`/`out_of_range`, MSVCRT `exception`, `_Xran`/`_Xlen`, RTTI casts and `type_info`, `CxxFrameHandler`, `except_handler3`, `_EH_prolog`, `_CxxThrowException`.
- **Streams.** The virtual streambuf/filebuf slots (`overflow`, `underflow`, `xsgetn`, `xsputn`, `sync`...) matched in the selected scenarios. Printing `float` or `double` through `ostream` changes only text dumps, not the binary network packets. The vbtable layouts differ (offset 88 against 104). This does not matter for the game, because no ABI is assumed.
- **Time.** `time`, `_ftime`, `clock`, `_strdate` and `_strtime` matched. `_daylight` after `_tzset` is a zone code in the original, not a boolean. The boolean meaning matches.

## Places where a difference can matter

These are known uses of a function whose behaviour differs. Defects of the original that the port corrects are in [retail_bugs_fixed.md](retail_bugs_fixed.md), those it keeps are in [retail_bugs_kept.md](retail_bugs_kept.md), and the intended differences are in [deviations.md](deviations.md).

- `RichTextEditWin::OnChar` (`0057ceb0`): UCRT `iswcntrl(U+00AD)` is true. The original goes on to the filter and the insertion.
- Thorn's Lua `io_date` (`liolib.c`, original `06f55f30`): `strftime("%c")` gives a different format by default.
- Common `FUN_06328f20` / `SplitTextAtSize`: `iswspace(U+0085)` changes the wrap boundary.
- Allocation failure in the rpclocal decoders (`06da5550`, `06da7b90`).
- `setlocale` in Thorn accepts current aliases (`en-US`, `.UTF8`). The old runtime refuses them.

It is not known whether each difference can be reached with the shipped data and scripts.

## How the differences were measured

The comparison used two runtimes on the same machine: the system 32-bit `C:\Windows\SysWOW64\msvcrt.dll` (7.0.19041.x), `msvcp60.dll` and `crtdll.dll`, against MSVC 19.44 / UCRT (`/MD`, `/arch:IA32`, `/fp:precise`). The system MSVCRT is updated together with Windows, so it is not identical to the one of 2003.

To check a new CRT or STL function that a module of the original calls:

1. Write a separate Win32 exe (a real MSBuild project, not `cl /Zs`). It loads the system MSVCRT/MSVCP60 only as a reference and compares it with the current runtime on test vectors: boundary values, `errno`, `endptr`, state. Do not pass objects of one side to the other, and do not mix their `FILE` or heap.
2. Check the code in the original that uses the result. A difference that this code cannot reach is not a defect of the game.
3. If the code depends on the difference, add a helper in `src/include/Port/Msvcrt*.h` (or `src/Game/Common/Core`) and check the call again against the original.

## Limits of the coverage

- Not covered: unnamed, inline and computed CRT/STL calls, about 170 local STL bodies, the full locale and DBCS behaviour, `new_handler` and real out-of-memory.
- The invalid-parameter handler of the current CRT may terminate the process on inputs that MSVCRT accepted silently. The checks cannot be disabled globally, and not every call can be moved to the `_s` variants.
- `clock` is monotonic (QPC) and `time_t` is 64-bit. Check units and serialisation where the values are used. The VC6 layout is not restored.
