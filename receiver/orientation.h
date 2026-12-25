#pragma once
// Clockwise quarter turns in the panel's native 480x272 coordinates.
static inline void native_rect(int turn, int *x, int *y, int *w, int *h) {
  int a = *x, b = *y, c = *w, d = *h;
  if (turn & 1) {
    *w = d;
    *h = c;
  }
  switch (turn) {
  case 1:
    *x = 480 - b - d;
    *y = a;
    break;
  case 2:
    *x = 480 - a - c;
    *y = 272 - b - d;
    break;
  case 3:
    *x = b;
    *y = 272 - a - c;
    break;
  }
}
static inline void logical_point(int turn, int *x, int *y) {
  int a = *x, b = *y;
  switch (turn) {
  case 1:
    *x = b;
    *y = 479 - a;
    break;
  case 2:
    *x = 479 - a;
    *y = 271 - b;
    break;
  case 3:
    *x = 271 - b;
    *y = a;
    break;
  }
}
static inline int hit(int tall, int x, int y) {
  if (x < 58 && y < 46)
    return 9;
  if (tall) {
    if (y >= 168 && y < 338)
      return 7;
    x -= 10;
    y -= 342;
    if (x < 0 || y < 0 || x >= 252 || y >= 130 || x % 86 >= 80 || y % 68 >= 62)
      return -1;
    return x / 86 + 3 * (y / 68);
  }
  x -= 16;
  if (y >= 104 && y < 193)
    return 7;
  if (x < 0 || x >= 448 || x % 76 >= 68 || y < 197 || y >= 261)
    return -1;
  return x / 76;
}

static inline int dashboard_hit(int tall, int x, int y, int open, int typing) {
  int end = open ? (tall ? 342 : 197) : (tall ? 480 : 272);
  if (x < 58 && y < 42)
    return 9;
  if (y < 42 && x >= (tall ? 230 : 438))
    return 14;
  if (y < 39 && x >= (tall ? 58 : 152))
    return 14;
  if (y >= end)
    return open ? hit(tall, x, y) : -1;
  if (y >= end - 31)
    return open ? 12 : 11;
  if (typing && (tall ? y >= 128 : x >= 260) && y >= 42)
    return 13;
  return -1;
}
