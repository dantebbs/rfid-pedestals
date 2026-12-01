// Turns per-scan sightings into "appeared" and "disappeared" events.
//
// Each reader tracks its own tags and counts in scans (one RF turn of that
// reader), not milliseconds: a tag appears only after that reader has seen it
// on `arrive` scans in a row, and disappears only after it has been missed on
// `depart` scans in a row (both 6 by default). A tag that flickers in and out
// never appears, so it can never cause a removal either. Events carry the
// reader number, so moving a tag from R1 to R2 gives "1-UID" then "2+UID".
#pragma once
#include <Arduino.h>
#include "Config.h"

typedef void (*TagEventFn)(bool appeared, uint8_t reader, const char* uidHex);

void trackerBegin(TagEventFn onEvent);
void trackerSeen(uint8_t reader, const uint8_t* uid, uint8_t len);
void trackerScanDone(uint8_t reader);  // the reader finished one scan (RF turn)
void trackerService(uint32_t nowMs);
void trackerClear();  // reports every present tag as gone, e.g. on a mode change
void trackerPrint(Print& out);
