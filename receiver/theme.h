#pragma once
#include <stdbool.h>
#include "themes/hearth.h"
#define PANEL_W (TALL ? 272 : 480)
#define PANEL_H (TALL ? 480 : 272)
#define TRAY_Y (TALL ? 342 : 197)
#define CONTENT_END (tray ? TRAY_Y : PANEL_H)
#define PAGE_HOME 0
#define PAGE_AGENTS 1
#define PAGE_SYSTEM 2
#define PAGE_LAYERS 3
#define PAGE_TYPING 4
#define PAGE_PAD 5
#define PAGE_COUNT 6
// Swipe order is independent of the USB command IDs.
static const unsigned sequence[PAGE_COUNT] = {PAGE_HOME, PAGE_AGENTS, PAGE_LAYERS, PAGE_TYPING,
                                              PAGE_SYSTEM, PAGE_PAD};

static inline bool page_available(unsigned id, bool feed) {
  return feed || (id != PAGE_AGENTS && id != PAGE_SYSTEM);
}
static inline unsigned page_at(unsigned slot, bool feed) {
  for (unsigned i = 0; i < PAGE_COUNT; i++)
    if (page_available(sequence[i], feed) && slot-- == 0)
      return sequence[i];
  return PAGE_HOME;
}
static inline unsigned page_count(bool feed) { return feed ? PAGE_COUNT : PAGE_COUNT - 2; }
