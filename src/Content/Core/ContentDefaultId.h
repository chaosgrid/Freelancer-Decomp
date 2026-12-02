// The "default" static ID of Content.dll, a second header included after ContentStaticIds.h.
//
// Some retail translation units carry one more _initterm thunk that writes CreateID("default")
// into a TU-private global (among them TU0-14 06ea1200..06ea58c0, TU26 06eeec30, TU27
// 06eef390, TU33 06efeae0, TU35 06f041a0, TU38 06f0e200). Internal linkage, so each including
// source file gets its own copy, as in retail.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"

static unsigned int const ID_DEFAULT = CreateID("default");
