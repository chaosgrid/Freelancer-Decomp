// Builds the item-stat text of the equipment and ship dealer (the tip lines of an archetype), as
// label and value columns in a RenderDisplayList.
//
// The branch table per equipment kind is in docs/re/dealer_equip_stats.md.
//
// Retail: freelancer.exe, FUN_00484090.

#pragma once

#include "Common/RenderDisplayList.h"

// OutRdl receives one AppendTextMaybeXmlRdl (FUN_0057e2c0) per finished line.
// bEmitLabels / bEmitValues match retail param_3 / param_4 (caller splits label vs value columns).
void BuildDealerEquipmentStatText(RenderDisplayList& outRdl, unsigned archID, bool emitLabels,
                                  bool emitValues);
