// Factory registration name of ximage's BigImage component: the string RegisterComponent and
// CreateInstance take, not an interface id (those are in IIDs.h).
//
// Source: docs/re/render.md. The name is retail's; it was not invented.

#pragma once

// Factory registration name of ximage's BigImage component -- the string RegisterComponent /
// CreateInstance take, not an interface id (those are in IIDs.h).
// Source: docs/re/render.md.
// Do not invent names.

namespace Render
{
namespace Factory
{
    // ximage
    static const char g_BigImage[] = "BigImage";
}
}
