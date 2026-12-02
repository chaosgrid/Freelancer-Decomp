// Text and rich display lists of Common.dll. The parts have their own headers, included from
// here: RichText.h (Rect, ViewRect, TextJustify), FmtStr.h, TextRenderContext.h (the
// TextRenderContext and DeviceTRC renderers) and RenderDisplayList.h (the RDL node classes,
// RenderDisplayList, StyleCollection and the binary and XML RDL readers and writers).
//
// FmtStr is the formatted string (with its nav-marker and style runs) that the game uses for every
// localized text. See Common\RichDisplayList.cpp in retail.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#pragma once

#include "Exports.h"
#include "Math/Math3D.h" // Vector (FmtStr::NavMarker::Position)

// Common.dll TEXT / RDL / geometry cluster.

#include <windows.h>
#include <cstddef>
#include <list>
#include <map>
#include <string>

#include "Common/RichText.h"

#include "Common/FmtStr.h"

#include "Common/TextRenderContext.h"

#include "Common/RenderDisplayList.h"

// MetaList<GoodDesc> is the real MetaList<T> template (common_metalist.h).
