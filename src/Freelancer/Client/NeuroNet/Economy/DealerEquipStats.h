// Builds the item-stat text of the equipment and ship dealer (the tip lines of an archetype), as
// label and value columns in a RenderDisplayList.
//
// The branch table per equipment kind is in docs/re/dealer_equip_stats.md.
//
// Retail: freelancer.exe.

#pragma once

#include "Common/RenderDisplayList.h"

// outRdl receives one AppendTextMaybeXMLRdl per finished line.
// emitLabels / emitValues select the label and the value column (the caller builds them apart).
void BuildDealerEquipmentStatText(RenderDisplayList& outRdl, unsigned archID, bool emitLabels,
                                  bool emitValues);
