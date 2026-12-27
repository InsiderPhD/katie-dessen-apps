// What the list apps (To Be Read, Saved) share: the screen's measures, a
// header with CrossPoint's back arrow, rows, messages, and the path of a book
// in the library index.
#pragma once
#include "clix.h"
#include "back.h"  // after the calls it makes

#define SIDE 20
#define TOP 10
#define ICON 24
#define PAD 8

static int W, H, hintH, smallLh, bodyLh, hasTouch;
static int backSide;  // CrossPoint's back arrow in the header, a square: 0 without touch
static int lineH;     // a row of one line

static inline void openScreen(void) {
  dsn_device_info info;
  for (int i = 0; i < (int)sizeof info; i++) ((unsigned char *)&info)[i] = 0;
  dsn_device(&info, sizeof info);
  W = dsn_screen_width();
  H = dsn_screen_height();
  hintH = info.hint_height;
  hasTouch = info.has_touch;
  backSide = hasTouch ? imax(44, info.min_touch) : 0;
  smallLh = dsn_line_height(DSN_FONT_SMALL);
  bodyLh = dsn_line_height(DSN_FONT_BODY);
  lineH = imax(imax(40, smallLh + 8), backSide);
}

static inline char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

// n cut to at most max bytes, never inside a UTF-8 character.
static inline int cutText(const char *s, int n, int max) {
  if (n <= max) return n;
  n = max;
  while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80) n--;
  return n;
}
static inline int copyText(char *out, int cap, const char *s, int n) {
  n = cutText(s, n, cap - 1);
  for (int i = 0; i < n; i++) out[i] = (unsigned char)s[i] < ' ' ? ' ' : s[i];
  out[n] = 0;
  return n;
}

// ---- drawing ----

static inline void text(int x, int y, int w, const char *s, int n, int font, int align, int flags) {
  n = cutText(s, n, 200);
  if (w > 0 && n > 0) dsn_text_box(x, y, w, font == DSN_FONT_SMALL ? smallLh : bodyLh, s, n, font, align, 1, flags);
}
static inline int headerH(void) { return imax(TOP + bodyLh + 10, backSide + 3); }

// On a touch screen the title follows CrossPoint's back arrow, which a tap
// makes Back. `side` is a few words at the right.
static inline void drawTitle(const char *title, int n, const char *side) {
  const int band = headerH() - 3, sideN = slen(side), sideW = sideN ? textWidth(side, sideN, DSN_FONT_SMALL, 0) + 2 : 0;
  if (backSide) backArrow(SIDE / 2, (band - backSide) / 2, backSide);
  text(SIDE + backSide, (band - bodyLh) / 2, W - 2 * SIDE - backSide - (sideW ? sideW + PAD : 0), title, n, DSN_FONT_BODY,
       DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  text(W - SIDE - sideW, (band - smallLh) / 2, sideW, side, sideN, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  dsn_fill(0, band, W, 3, DSN_BLACK);
}

// Hints for Back and Confirm only.
static inline void drawTwoHints(const char *confirm) {
  char hints[40];
  int n = 0;
  if (hintH <= 0) return;
  for (const char *s = *confirm ? "Back\n" : "Back"; *s;) hints[n++] = *s++;
  while (*confirm && n < (int)sizeof hints) hints[n++] = *confirm++;
  dsn_button_hints(hints, n);
}

static inline void drawMessage(const char *title, const char *a, const char *b, const char *confirm) {
  dsn_clear();
  drawTitle(title, slen(title), "");
  const int y = headerH() + 24;
  dsn_text_box(SIDE, y, W - 2 * SIDE, 4 * bodyLh, a, slen(a), DSN_FONT_BODY, DSN_ALIGN_LEFT, 4, 0);
  dsn_text_box(SIDE, y + 4 * bodyLh + 8, W - 2 * SIDE, 4 * smallLh, b, slen(b), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 4, 0);
  drawTwoHints(confirm);
  dsn_refresh();
}
// Shows a message until it is left. 1: by Confirm or a tap.
static inline int askMessage(const char *title, const char *a, const char *b, const char *confirm) {
  drawMessage(title, a, b, confirm);
  for (;;) {
    const unsigned type = DSN_EV_TYPE(dsn_wait_event());
    if (type == DSN_EV_BACK || type == DSN_EV_SWIPE_RIGHT) return 0;
    if (type == DSN_EV_CONFIRM || type == DSN_EV_TAP) return 1;
  }
}

static inline void drawScrollbar(int y, int h, int page, int pages) {
  if (pages < 2) return;
  const int bar = imax(12, h / pages);
  dsn_fill(W - 10, y, 1, h, DSN_BLACK);
  dsn_fill(W - 14, y + (h - bar) * page / (pages - 1), 4, bar, DSN_BLACK);
}

static inline void drawSelection(struct Rect r) { dsn_fill_round(r.x, r.y, r.w, r.h, DSN_LIGHT_GRAY, 6, DSN_CORNERS_ALL); }

static inline void drawIcon24(const unsigned char *icon, int x, int y) {
  dsn_bitmap(x, y, ICON, ICON, icon, 72, ICON, ICON, DSN_BITMAP_MASK, DSN_BITMAP_CENTER, DSN_BLACK, 0);
}

// ---- books in the library index ----

static char bookPath[DSN_BOOK_PATH_MAX + 1];

// The path of a book, in bookPath; its length, or 0.
static inline int pathOf(const struct ClxRecord *r) {
  static unsigned folderAt[CLX_MAX_BOOKS / 16];  // where every 16th folder is
  static char foldersKnown;
  const unsigned end = clx.folderStart + clx.folderLen;
  const unsigned char *p;
  const int id = r->folderId;
  if (id >= clx.folders || clx.folders > CLX_MAX_BOOKS) return 0;
  if (!foldersKnown) {
    unsigned at = clx.folderStart;
    for (int i = 0; i < clx.folders; i++) {
      if (i % 16 == 0) folderAt[i / 16] = at;
      if (at >= end || !(p = peekAt(&clxNames, at, 1))) return 0;
      at += 1u + *p;
    }
    foldersKnown = 1;
  }
  unsigned at = folderAt[id / 16];
  for (int i = id / 16 * 16; i < id; i++) {
    if (!(p = peekAt(&clxNames, at, 1))) return 0;
    at += 1u + *p;
  }
  if (!(p = peekAt(&clxNames, at, 1))) return 0;
  int n = *p;
  if (!(p = peekAt(&clxNames, at + 1, n))) return 0;
  for (int i = 0; i < n; i++) bookPath[i] = (char)p[i];
  if (!n || bookPath[n - 1] != '/') bookPath[n++] = '/';
  struct ClxNames s;
  if (!clxNamesOf(r, &s) || n + s.nameLen > DSN_BOOK_PATH_MAX) return 0;
  for (int i = 0; i < s.nameLen; i++) bookPath[n++] = s.name[i];
  bookPath[n] = 0;
  return n;
}

// The file's name without its folder and ending: a book's title when it has none.
static inline int titleFromPath(const char *path, int len, char *out, int cap) {
  int from = len, to = len;
  while (from > 0 && path[from - 1] != '/') from--;
  for (int i = len - 1; i > from; i--)
    if (path[i] == '.') {
      to = i;
      break;
    }
  return copyText(out, cap, path + from, to - from);
}

static inline int fileExists(const char *path, int len) {
  char c;
  return len > 0 && dsn_fs_read_at(path, len, 0, &c, 1) == 1;
}
