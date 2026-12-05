# imeui.dll

`imeui.dll` is the IME (Input Method Editor) user-interface layer for CJK and multilingual text in the game. It provides the caret, the input buffer, the composition, reading and candidate windows, colours, fonts and the input-focus manager, on top of Windows IMM32 and TSF. This page is meant for anyone who changes input fields (chat, menu fields) or the handling of IME messages.

The port is in `src/Engine/IMEUI/`. The public classes are in `src/include/IMEUI/IMEUI.h`. Whole classes are exported through `IMEUI_API`, so no `.def` is needed. Function addresses and notes on single functions are in the comments in `src/Engine/IMEUI/`.

The original exports 85 names: constructors, destructors, assignment operators, vftables and class methods. The port is compared with them by class, method and number of arguments, without VC6 decoration or ordinals.

## Contents

- `CCaret` is the blinking caret. Field `+4` is a DWORD `BlinkTimestamp` and not an HWND. The constructor ignores the input HWND. `UpdateCaret` takes composition, show and blink, tick overflow, and a strict excess of the blink interval into account.
- `CInputBox` holds the text buffer, DBCS and UTF-16 input, navigation (`MoveCaret*`, `AddChar`, `DeleteChar`), the character filter, the caption and the margins.
- `IMEInputBox : CInputBox` positions the composition, reading and candidate windows. It holds the font (`LOGFONT` and `HFONT`), the IME state and the toolbar.
- `IMEFocus` is a singleton. It holds the list of registered fields, the message dispatcher (`WndProc`, `OnChar`, `OnKeyDown`, `OnLButtonDown`, `OnKillFocus`), the colours (`_IMEUI_APPEARANCE`) and `Draw`.
- `CImeUiFont_Base` and `CImeUiFont` are the GDI font and string metrics. The base class has five slots (`SetHeight`, `SetColor`, `SetPosition`, `GetTextExtent`, `Draw`) and no virtual destructor. The separate `FSymbolFont` adds a sixth slot, `SetSymbol`. Its empty height, position and draw functions and its zero metrics are the behaviour of the original.
- The internal engine (`IMEUICore.cpp`) handles IMM32 (`ImmGetCandidateList`, `ImmGetCompositionString`, `ImmNotifyIME`, `GetReadingString`), the reading of legacy Chinese IMEs, composition, candidates, TSF, and hiding and restoring the language bar (`ITfLangBarMgr`). The status bar and the `GDrawFan` geometry are in `IMEUIToolbar.cpp`.

The virtual method tables of `IMEFocus`, `CInputBox` and `IMEInputBox` have 12, 11 and 14 slots. The abstract draw and caret slots stay pure virtual. All public classes and the appearance structure are declared once in `src/include/IMEUI/IMEUI.h`, which the sources include directly.

## Things that are easy to break

- `_IMEUI_APPEARANCE` occupies `0x3c` bytes: three symbol colours, byte height, alpha and position, a font pointer, candidate colours (`+0x1c` is `CandidateColor`), five composition-attribute background colours, a byte alpha and the composition text colour (`+0x38`). String resources 1..16 and the numeric parsing keep the record widths. The resource ring is four buffers of `0x800` bytes each. The `LoadStringW` limit of 2048 characters is kept as in the original.
- The `IMEFocus` constructor stores only the low byte of the HWND in field `+4`. The copy constructor copies that byte, and assignment leaves the previous one. List nodes are copied separately, and pointers to fields are kept. Exception handling in the constructor and destructor uses an RAII list guard. The destructor allows an outgoing exception (`noexcept(false)`), as the original does.
- `IMEFocus::Draw` calls the virtual `Draw(Context)` of every registered field between the IME render passes. `WndProc` calls the core only when the list is not empty, then dispatches size, activate and focus. `WM_ACTIVATE` uses `ImeUi_SetActive`.
- Resource initialisation starts with `LoadLibraryW` and falls back to `LoadLibraryA` on failure. The Windows 9x and MSLU loader is not carried over. The W and A branches of IMM32 and the legacy IME reading variants are kept. The compiler exception handling and deleting-destructor thunks, the PE imports and exports, and the NT loader are replaced by modern infrastructure.

## Quirks of the original that are kept

These are not replaced by defensive checks: shallow copying of buffers and of the font pointer in `CInputBox`, fixed array limits, and the `DeleteObject` call on a DC.

Operation with installed CJK IMEs has not been tested. The code exists and builds.
