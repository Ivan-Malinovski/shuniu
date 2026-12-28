#pragma once
#include <stdbool.h>
#include <stdint.h>

// No blocking delays in the input loop, even if a key immediately follows blanking.
enum lcd_phase { LCD_ACTIVE, LCD_ASLEEP, LCD_WAKING, LCD_SETTLING };
enum lcd_action { LCD_WAIT, LCD_ENTER, LCD_EXIT, LCD_ENABLE, LCD_RESTORE };
struct lcd_power { enum lcd_phase phase; uint32_t since; };
static inline enum lcd_action lcd_step(struct lcd_power *p, bool lit, uint32_t now) {
  uint32_t age = now - p->since;
  switch (p->phase) {
  case LCD_ACTIVE:
    if (lit) return LCD_WAIT;
    p->phase = LCD_ASLEEP; p->since = now;
    return LCD_ENTER;
  case LCD_ASLEEP:
    if (!lit || age < 120) return LCD_WAIT;
    p->phase = LCD_WAKING; p->since = now;
    return LCD_EXIT;
  case LCD_WAKING:
    if (age < 120) return LCD_WAIT;
    p->phase = LCD_SETTLING; p->since = now;
    return LCD_ENABLE;
  case LCD_SETTLING:
    if (age < 50) return LCD_WAIT;
    p->phase = LCD_ACTIVE;
    return LCD_RESTORE;
  }
  return LCD_WAIT;
}
