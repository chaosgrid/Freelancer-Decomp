// Redirect to the declaration of IMEFocus, the input-focus manager, in src/include/imeui.h, plus
// the private headers that IMEFocus.cpp needs.
//
// Retail: imeui.dll, class IMEFocus.

#pragma once

#include "imeui.h"

// Implementation TUs still need the private helpers that IMEFocus.cpp uses.
#include "IMEInputBox.h"
#include "CImeUiFont.h"
#include "ImeUiCore.h"
