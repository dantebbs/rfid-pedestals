#include "TagTracker.h"
#include "TagSensor.h"
#include "Log.h"

static const uint8_t MAX_TAGS = 24;
// A reader that has stopped finishing scans (offline, stuck) can't confirm
// anything, so after this long its tags are forgotten silently: no '-' event
// and no key, since nobody actually removed them.
static const uint32_t STALE_MS = 3000;

struct Entry {
  bool used;
  bool present;     // arrival confirmed and reported
  bool seenNow;     // seen during the reader's current scan
  uint8_t reader;
  uint8_t len;
  uint8_t hits;     // scans in a row it was seen
  uint8_t misses;   // scans in a row it was missed
  uint8_t uid[MAX_UID_LEN];
};

static Entry tags[MAX_TAGS];
static uint32_t lastScanMs[MAX_READERS];
static TagEventFn onEvent_ = nullptr;

static void emit(bool appeared, const Entry& e) {
  char hex[2 * MAX_UID_LEN + 1];
  toHex(e.uid, e.len, hex);
  if (onEvent_) onEvent_(appeared, e.reader, hex);
}

static void drop(Entry& e) {
  if (e.present) emit(false, e);
  e.used = false;
}

static Entry* find(uint8_t reader, const uint8_t* uid, uint8_t len) {
  for (Entry& e : tags) {
    if (!e.used || e.reader != reader || e.len != len || memcmp(e.uid, uid, len) != 0) continue;
    return &e;
  }
  return nullptr;
}

void trackerBegin(TagEventFn onEvent) {
  onEvent_ = onEvent;
  memset(tags, 0, sizeof(tags));
  memset(lastScanMs, 0, sizeof(lastScanMs));
}

void trackerSeen(uint8_t reader, const uint8_t* uid, uint8_t len) {
  if (reader >= MAX_READERS || len > MAX_UID_LEN) return;
  if (logOn(LOG_DEBUG)) {
    char hex[2 * MAX_UID_LEN + 1];
    toHex(uid, len, hex);
    logf(LOG_DEBUG, "R%u sees %s", reader + 1, hex);
  }
  Entry* e = find(reader, uid, len);
  if (!e) {
    for (Entry& slot : tags) {
      if (slot.used) continue;
      memset(&slot, 0, sizeof(slot));
      slot.used = true;
      slot.reader = reader;
      slot.len = len;
      memcpy(slot.uid, uid, len);
      e = &slot;
      break;
    }
  }
  if (!e) {
    logf(LOG_INFO, "tag table full (%u tags), ignoring new tag", MAX_TAGS);
    return;
  }
  e->seenNow = true;
}

void trackerScanDone(uint8_t reader) {
  if (reader >= MAX_READERS) return;
  lastScanMs[reader] = millis();
  for (Entry& e : tags) {
    if (!e.used || e.reader != reader) continue;
    if (e.seenNow) {
      e.seenNow = false;
      e.misses = 0;
      if (e.hits < 255) e.hits++;
      if (!e.present && e.hits >= cfg.arriveScans) {
        e.present = true;
        emit(true, e);
      }
    } else {
      e.hits = 0;
      if (e.misses < 255) e.misses++;
      // Not yet confirmed: any miss breaks the run, so forget it.
      if (!e.present || e.misses >= cfg.departScans) drop(e);
    }
  }
}

void trackerService(uint32_t nowMs) {
  for (Entry& e : tags) {
    if (!e.used) continue;
    TagSensor* s = sensors[e.reader];
    // Signed: a scan may have been stamped after nowMs was taken.
    if (!s->online() || (int32_t)(nowMs - lastScanMs[e.reader]) >= (int32_t)STALE_MS) {
      if (e.present) {
        char hex[2 * MAX_UID_LEN + 1];
        toHex(e.uid, e.len, hex);
        logf(LOG_EVENT, "R%u not scanning, forgetting %s (no event sent)", e.reader + 1, hex);
      }
      e.used = false;
    }
  }
}

void trackerClear() {
  for (Entry& e : tags) {
    if (e.used) drop(e);
  }
}

void trackerPrint(Print& out) {
  uint8_t n = 0;
  char line[80];
  for (const Entry& e : tags) {
    if (!e.used) continue;
    char hex[2 * MAX_UID_LEN + 1];
    toHex(e.uid, e.len, hex);
    if (e.present)
      snprintf(line, sizeof(line), "  %-20s R%u  present, missed %u of %u scans", hex, e.reader + 1,
               e.misses, cfg.departScans);
    else
      snprintf(line, sizeof(line), "  %-20s R%u  arriving, seen %u of %u scans", hex, e.reader + 1, e.hits,
               cfg.arriveScans);
    out.println(line);
    n++;
  }
  if (!n) out.println("  (no tags present)");
}
