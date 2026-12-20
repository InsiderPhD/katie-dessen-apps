// Licorice: a dessen home launcher, ported from KatiePoint's built-in Licorice
// theme (src/components/themes/licorice/LicoriceTheme.cpp). A desk calendar:
//
//   [          19                  ]   the date, large
//   [     Saturday, December       ]
//   [ This month    |    Today     ]   a square per day; a ring against the goal
//   [ 2x3 tiles  ]  [  a clipping  ]
//   [ the book you are reading     ]
//
//  - This month and Today come from the firmware's reading session log,
//    /.crosspoint/reading_sessions.jsonl. Confirm or a tap on the card steps
//    the daily goal, kept in this app's own folder.
//  - The clipping is a random entry of /My Clippings.txt, one a visit; Confirm
//    or a tap picks another.
//  - Confirm or a tap on the date joins the saved Wi-Fi, which sets the clock.
//  - The tiles are the firmware's home menu. The book bar opens the book.
//
// Differences from the firmware theme, forced by the app API:
//  - The date, not the time: nothing wakes a waiting app, so a clock would
//    stop at the minute it was drawn.
//  - The daily goal is the app's own, as stock CrossPoint has none.
//  - English labels only, and a cover only on a board with PSRAM.
#include "launcher.h"
#include "pen.h"

// ---- layout constants (pixel values from LicoriceTheme.cpp) ----

#define SIDE_INSET 20
#define TOP_GAP 18
#define BOTTOM_GAP 12
#define SECTION_GAP 12
#define COLUMN_GAP 24
#define DATE_GAP 10
#define DIGIT_H 76
#define DIGIT_H_WIDE 56

#define CARD_GAP 12
#define STATS_CARD_H 190  // fits five grid rows beside the ring and streak
#define MONTH_SHARE 55    // percent of the stats card given to This month
#define CARD_PAD 12
#define CARD_RADIUS 10
#define CARD_STROKE 2
#define SELECTED_STROKE 4
#define MAX_GRID_CELL 28
#define MAX_RING_RADIUS 46
#define RING_PEN 4
#define RING_GAP 8

#define TILE_COLS 2
#define TILE_ROWS (HOME_ITEMS / TILE_COLS)
#define TILE_GAP 8

#define BOOK_PAD 8          // text inside the box, above and below
#define COVER_POKE 10       // the cover overhangs the box by this, top and bottom
#define BOOK_SIDE_MARGIN 14
#define RULE_GAP 6          // the rules stop this far short of the cover
#define BOOK_TEXT_GAP 14
#define BAR_H 8
#define BAR_INSET 2
#define BAR_GAP 6

// ---- state ----

static int W, H, hintH, smallLh, bodyLh;

static struct {
  int digitH;
  struct Rect date, stats, month, today, tiles, clip, book;
} L;

// What can be selected, in the order Left and Right step through.
enum { SEL_DATE, SEL_STATS, SEL_TILE, SEL_CLIP = SEL_TILE + HOME_ITEMS, SEL_BOOK, SEL_COUNT };
static int sel = SEL_BOOK;

static dsn_clock_t now;
static int hasDate;
static unsigned today;  // local day number, days since 1970

static char bookText[DSN_SHELF_RECORD_MAX + 1];
static struct Book book;
static int hasBook;
static unsigned bookSecs;  // read in all, from the log

#define COVER_MAX (4 + 20 * 200)
static unsigned char cover[COVER_MAX];
static int coverLen;

// One file chunk at a time, for the session log and the clippings.
static char chunk[4096];

// ---- small helpers ----

static int same(const char *a, const char *b, int n) {
  for (int i = 0; i < n; i++)
    if (a[i] != b[i]) return 0;
  return 1;
}

static int append(char *out, int n, int cap, const char *s) {
  while (*s && n + 1 < cap) out[n++] = *s++;
  out[n] = 0;
  return n;
}

static int appendNumber(char *out, int n, int cap, unsigned v) {
  char d[12];
  d[putNumber(d, (int)v)] = 0;
  return append(out, n, cap, d);
}

// "1h 4m", "12m".
static int appendDuration(char *out, int n, int cap, unsigned secs) {
  const unsigned mins = secs / 60;
  if (mins >= 60) {
    n = appendNumber(out, n, cap, mins / 60);
    n = append(out, n, cap, "h");
    if (mins % 60 == 0) return n;
    n = append(out, n, cap, " ");
  }
  n = appendNumber(out, n, cap, mins % 60);
  return append(out, n, cap, "m");
}

static void text(int x, int y, int w, const char *s, int font, int align, int flags) {
  if (w > 0) dsn_text_box(x, y, w, font == DSN_FONT_SMALL ? smallLh : bodyLh, s, slen(s), font, align, 1, flags);
}

// ---- dates ----

static const char *const WEEKDAYS[7] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                        "Thursday", "Friday", "Saturday"};
static const char *const MONTHS[12] = {"January", "February", "March",     "April",   "May",      "June",
                                       "July",    "August",   "September", "October", "November", "December"};

// Days since 1970-01-01 of a Gregorian date from 1970 on.
static unsigned dayNumber(int y, int m, int d) {
  if (m <= 2) y--;
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  return (unsigned)(era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468);
}

static int daysInMonth(void) {
  const int y = now.year, m = now.month;
  return (int)((m == 12 ? dayNumber(y + 1, 1, 1) : dayNumber(y, m + 1, 1)) - dayNumber(y, m, 1));
}

// ---- the reading session log ----
//
// One JSON object per line; see "Reading stats" in dessen's docs/writing-apps.md.
// It is never trimmed, so it is streamed.

static const char SESSIONS[] = "/.crosspoint/reading_sessions.jsonl";
#define HISTORY_DAYS 2048  // the longest streak that can be shown
static unsigned char readDays[HISTORY_DAYS / 8];  // a bit per day, by day number modulo HISTORY_DAYS
static unsigned todaySecs;

static int wasRead(unsigned day) { return readDays[day % HISTORY_DAYS / 8] >> (day % 8) & 1; }

// The value after "key": in a line, or 0. Quotes inside strings are escaped,
// so the pattern cannot match inside one. The search goes on from `at`, the
// last key found, and only then from the start of the line: the firmware
// writes the keys in the order they are asked for, so a line is walked once.
static const char *field(const char *line, const char **at, const char *end, const char *key) {
  const int n = slen(key);
  for (const char *s = *at; s + n <= end; s++)
    if (s[1] == key[1] && same(s, key, n)) return *at = s + n;
  for (const char *s = line; s < *at && s + n <= end; s++)
    if (same(s, key, n)) return *at = s + n;
  return 0;
}

static int number(const char *line, const char **at, const char *end, const char *key) {
  const char *p = field(line, at, end, key);
  if (!p) return 0;
  const int neg = p < end && *p == '-';
  int v = 0;
  for (p += neg; p < end && *p >= '0' && *p <= '9' && v < 200000000; p++) v = v * 10 + (*p - '0');
  return neg ? -v : v;
}

// Whether the JSON string at p is exactly want.
static int stringIs(const char *p, const char *end, const char *want) {
  while (p < end && *p != '"') {
    if (*p == '\\' && ++p == end) return 0;
    if (*p++ != *want++) return 0;
  }
  return p < end && !*want;
}

static void addSession(const char *s, const char *end) {
  const char *at = s;
  const int start = number(s, &at, end, "\"start\":");
  const int secs = number(s, &at, end, "\"secs\":");
  const int tz = iclamp(number(s, &at, end, "\"tz\":"), -720, 840);
  // The firmware's own sanity limits for a session.
  if (start < 946684800 || secs <= 0 || secs > 7 * 86400) return;
  const char *path = hasBook ? field(s, &at, end, "\"path\":\"") : 0;
  if (path && stringIs(path, end, book.path)) bookSecs += (unsigned)secs;
  if (!hasDate) return;
  const unsigned day = ((unsigned)start + (unsigned)(tz * 60)) / 86400u;
  if (day > today || today - day >= HISTORY_DAYS) return;  // a wrong clock, or too old to show
  readDays[day % HISTORY_DAYS / 8] |= (unsigned char)(1u << (day % 8));
  if (day == today) todaySecs += (unsigned)secs;
}

static void loadSessions(void) {
  for (int i = 0; i < (int)sizeof readDays; i++) readDays[i] = 0;
  todaySecs = bookSecs = 0;
  int len = 0, skip = 0;
  unsigned offset = 0;
  for (;;) {
    const int n = dsn_fs_read_at(SESSIONS, sizeof SESSIONS - 1, offset, chunk + len, (int)sizeof chunk - len);
    if (n <= 0) return;  // the end, or no log yet; an unfinished last line is left out
    offset += (unsigned)n;
    len += n;
    int s = 0;
    for (int i = 0; i < len; i++) {
      if (chunk[i] != '\n') continue;
      if (!skip) addSession(chunk + s, chunk + i);
      skip = 0;
      s = i + 1;
    }
    for (int i = s; i < len; i++) chunk[i - s] = chunk[i];
    len -= s;
    if (len == (int)sizeof chunk) len = 0, skip = 1;  // a line longer than the buffer
  }
}

// The last session's offset from UTC in minutes, as the firmware logged it; 0
// without one. The log's end is found by halving, as no call gives a size.
static int lastOffset(void) {
  unsigned lo = 0, hi = 4096;  // a byte is at lo - 1 (or lo is 0), none at hi
  char c;
  while (hi < 1u << 30 && dsn_fs_read_at(SESSIONS, sizeof SESSIONS - 1, hi, &c, 1) == 1) lo = hi + 1, hi *= 2;
  while (lo < hi) {
    const unsigned mid = lo + (hi - lo) / 2;
    if (dsn_fs_read_at(SESSIONS, sizeof SESSIONS - 1, mid, &c, 1) == 1) lo = mid + 1;
    else hi = mid;
  }
  const unsigned cap = sizeof chunk;
  const int n = dsn_fs_read_at(SESSIONS, sizeof SESSIONS - 1, lo > cap ? lo - cap : 0, chunk, (int)cap);
  int tz = 0;
  for (int i = 0, from = 0; i < n; i++) {
    if (chunk[i] != '\n') continue;
    const char *at = chunk + from;
    if (field(chunk + from, &at, chunk + i, "\"tz\":")) {
      at = chunk + from;
      tz = number(chunk + from, &at, chunk + i, "\"tz\":");
    }
    from = i + 1;
  }
  return iclamp(tz, -720, 840);
}

// Today's date. dsn_clock reads the clock chip, which an X4 has not; its
// firmware keeps the time itself, set over Wi-Fi and stored, and dsn_time has
// that in UTC. It stands still while the reader is off, until the next Wi-Fi.
#define FIRST_TIME 1735689600u  // 2025: anything before it was never set
static void readClock(void) {
  hasDate = dsn_clock(&now, sizeof now) >= 0 && now.year >= 2000 && now.month >= 1 && now.month <= 12 && now.day >= 1;
  if (hasDate) {
    today = dayNumber(now.year, now.month, now.day);
    return;
  }
  const unsigned utc = dsn_time();
  if (utc < FIRST_TIME) return;
  today = (utc + (unsigned)(lastOffset() * 60)) / 86400u;
  // The day number as a date (days from civil, the other way round).
  const unsigned z = today + 719468u, era = z / 146097u, doe = z - era * 146097u;
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  now.day = (unsigned char)(doy - (153 * mp + 2) / 5 + 1);
  now.month = (unsigned char)(mp < 10 ? mp + 3 : mp - 9);
  now.year = (unsigned short)(yoe + era * 400 + (now.month <= 2));
  now.weekday = (unsigned char)((today + 4) % 7);  // 1 January 1970 was a Thursday
  hasDate = 1;
}

// Days in a row up to today; a day not read yet does not break the run.
static unsigned streakDays(void) {
  unsigned n = 0, day = wasRead(today) ? today : today - 1;
  while (n < HISTORY_DAYS - 1 && wasRead(day)) n++, day--;
  return n;
}

// ---- the daily goal ----

static const unsigned char GOALS[] = {10, 15, 20, 30, 45, 60, 90, 120};
#define GOAL_COUNT ((int)sizeof GOALS)
static int goal = 3;  // index into GOALS

static void loadGoal(void) {
  char path[128];
  char digits[4];
  const int n = dsn_config_path("goal.txt", path, sizeof path);
  const int len = n > 0 ? dsn_fs_read(path, n, digits, sizeof digits) : 0;
  int mins = 0;
  for (int i = 0; i < len && digits[i] >= '0' && digits[i] <= '9'; i++) mins = mins * 10 + digits[i] - '0';
  for (int i = 0; i < GOAL_COUNT; i++)
    if (GOALS[i] == mins) goal = i;
}

static void nextGoal(void) {
  char path[128];
  char digits[4];
  goal = (goal + 1) % GOAL_COUNT;
  const int n = dsn_config_path("goal.txt", path, sizeof path);
  if (n > 0) dsn_fs_write(path, n, digits, putNumber(digits, GOALS[goal]));
}

// ---- the clipping ----
//
// /My Clippings.txt holds every saved clipping, Kindle style:
//
//   Title (Author)
//   - Your Highlight on Page 12 | Chapter | Added on ...
//   <blank>
//   text, possibly over several lines
//   ==========

#define QUOTE_ATTEMPTS 6
#define MIN_QUOTE 24  // shorter picks are rolled again, as is the one on show
static const char CLIPPINGS[] = "/My Clippings.txt";
static const char SEPARATOR[] = "==========";
#define SEPARATOR_LEN ((int)sizeof SEPARATOR - 1)
static unsigned clipSize;
static char quote[320], quoteSource[96];

// A byte reader over the clippings file.
static unsigned readPos;
static int chunkLen, chunkPos;
static void seekTo(unsigned pos) {
  readPos = pos;
  chunkLen = chunkPos = 0;
}
static int nextByte(void) {
  if (chunkPos >= chunkLen) {
    chunkLen = dsn_fs_read_at(CLIPPINGS, sizeof CLIPPINGS - 1, readPos, chunk, 512);
    chunkPos = 0;
    if (chunkLen <= 0) {
      chunkLen = 0;
      return -1;
    }
    readPos += (unsigned)chunkLen;
  }
  return (unsigned char)chunk[chunkPos++];
}

// The API has no file size: an offset is inside the file when a byte can be
// read there. Doubles past the end, then halves back to it.
static int hasByteAt(unsigned pos) {
  char c;
  return dsn_fs_read_at(CLIPPINGS, sizeof CLIPPINGS - 1, pos, &c, 1) == 1;
}
static unsigned clippingsSize(void) {
  if (!hasByteAt(0)) return 0;
  unsigned in = 0, out = 4096;
  while (out < 0x10000000u && hasByteAt(out)) in = out, out *= 2;
  // To the nearest 64 bytes: a random offset needs no better.
  while (out - in > 64) {
    const unsigned mid = in + (out - in) / 2;
    if (hasByteAt(mid)) in = mid;
    else out = mid;
  }
  return in + 1;
}

// One line into out (cut to cap - 1, never inside a UTF-8 character), without
// CR or BOM. Returns its length, or -1 at the end of the file.
static int readLine(char *out, int cap) {
  int n = 0, c = nextByte();
  if (c < 0) return -1;
  for (; c >= 0 && c != '\n'; c = nextByte()) {
    if (c == '\r') continue;
    if (n + 1 < cap) out[n] = (char)c;
    n++;
    if (n == 3 && cap > 3 && same(out, "\xEF\xBB\xBF", 3)) n = 0;
  }
  if (n + 1 > cap) {
    n = cap - 1;
    while (n > 0 && (out[n] & 0xC0) == 0x80) n--;
  }
  out[n] = 0;
  return n;
}

// The text up to the separator, white space as single spaces, cut back to a
// word with an ellipsis when it outgrows the buffer.
static void readQuote(void) {
  static char line[sizeof quote];
  int n = 0, len, cut = 0;
  quote[0] = 0;
  while ((len = readLine(line, sizeof line)) >= 0) {
    if (len == SEPARATOR_LEN && same(line, SEPARATOR, SEPARATOR_LEN)) break;
    if (len == (int)sizeof line - 1) cut = 1;
    if (n && len && quote[n - 1] != ' ' && n + 1 < (int)sizeof quote) quote[n++] = ' ';
    for (int i = 0; i < len; i++) {
      const char c = line[i] == '\t' ? ' ' : line[i];
      if (c == ' ' && (n == 0 || quote[n - 1] == ' ')) continue;
      if (n + 4 >= (int)sizeof quote) {
        cut = 1;
        break;
      }
      quote[n++] = c;
    }
  }
  if (cut) {
    int word = n;
    while (word > 0 && quote[word - 1] != ' ') word--;
    if (word > n / 2) n = word;
    else  // hardly any spaces (Japanese, say): between two characters instead
      while (n > 0 && (quote[n - 1] & 0xC0) == 0x80) n--;
    if (n > 0 && (quote[n - 1] & 0xC0) == 0xC0) n--;
    while (n > 0 && quote[n - 1] == ' ') n--;
    n = append(quote, n, sizeof quote, "\xE2\x80\xA6");
  }
  while (n > 0 && quote[n - 1] == ' ') n--;
  quote[n] = 0;
}

// Seeks somewhere, skips to the next entry (wrapping at the end), reads it.
static void pickClipping(void) {
  static char line[SEPARATOR_LEN + 2];
  char before[32];  // enough of the one on show to pick a different one
  for (int i = 0; i < (int)sizeof before; i++) before[i] = quote[i];
  if (!clipSize) clipSize = clippingsSize();
  quote[0] = quoteSource[0] = 0;
  for (int attempt = 0; clipSize && attempt < QUOTE_ATTEMPTS; attempt++) {
    const unsigned start = dsn_random() % clipSize;
    seekTo(start);
    for (int len = 0; start > 0 && len >= 0;) {
      len = readLine(line, sizeof line);
      if (len == SEPARATOR_LEN && same(line, SEPARATOR, SEPARATOR_LEN)) break;
    }
    // The separator may have been the file's last: wrap to the first entry.
    int len = 0;
    for (int blank = 0; blank < 4 && len == 0; blank++) {
      len = readLine(quoteSource, sizeof quoteSource);
      if (len < 0) {
        seekTo(0);
        len = 0;
      }
    }
    readLine(line, sizeof line);  // "- Your Highlight on ..."
    readQuote();
    if (slen(quote) >= MIN_QUOTE && !same(quote, before, imin(slen(quote), sizeof before))) break;
  }
  if (!quote[0]) quoteSource[0] = 0;
}

// ---- layout ----

static int bookTextH(void) { return bodyLh + 2 * smallLh; }
static int bookRowH(void) { return 2 * (1 + BOOK_PAD + COVER_POKE) + bookTextH() + BAR_GAP + BAR_H; }

static void cardRow(int x, int w, int y, int h) {
  const int half = (w - CARD_GAP) / 2;
  L.tiles = (struct Rect){x, y, half, h};
  L.clip = (struct Rect){x + half + CARD_GAP, y, w - half - CARD_GAP, h};
}

// Portrait stacks date / stats / tiles + clipping / book, spare height shared
// between the gaps. A wide screen splits into two columns instead.
static void computeLayout(void) {
  const int x = SIDE_INSET, w = imax(1, W - 2 * SIDE_INSET), y0 = TOP_GAP, y1 = H - hintH - BOTTOM_GAP;
  const int barH = bookRowH();
  if (W <= H) {
    L.digitH = DIGIT_H;
    L.date = (struct Rect){x, y0, w, DIGIT_H + DATE_GAP + bodyLh};
    L.book = (struct Rect){x, y1 - barH, w, barH};
    const int top = L.date.y + L.date.h + SECTION_GAP, room = L.book.y - SECTION_GAP - top;
    const int statsH = imax(1, imin(STATS_CARD_H, (room - CARD_GAP) / 2));
    const int rowH = imax(1, imin((w - CARD_GAP) / 2, room - CARD_GAP - statsH));
    const int spare = imax(0, room - CARD_GAP - statsH - rowH) / 3;
    L.stats = (struct Rect){x, top + spare, w, statsH};
    cardRow(x, w, top + 2 * spare + statsH + CARD_GAP, rowH);
  } else {
    const int colW = (w - COLUMN_GAP) / 2, rx = x + colW + COLUMN_GAP, rw = w - colW - COLUMN_GAP;
    L.digitH = DIGIT_H_WIDE;
    L.date = (struct Rect){x, y0, colW, DIGIT_H_WIDE + DATE_GAP + bodyLh};
    const int top = L.date.y + L.date.h + SECTION_GAP;
    L.stats = (struct Rect){x, top, colW, imax(1, y1 - top)};
    L.book = (struct Rect){rx, y1 - barH, rw, barH};
    cardRow(rx, rw, y0, imax(1, L.book.y - SECTION_GAP - y0));
  }
  const int monthW = L.stats.w * MONTH_SHARE / 100;
  L.month = (struct Rect){L.stats.x, L.stats.y, monthW, L.stats.h};
  L.today = (struct Rect){L.stats.x + monthW, L.stats.y, L.stats.w - monthW, L.stats.h};
}

static struct Rect tile(int k) {
  const struct Rect f = L.tiles;
  const int w = (f.w - (TILE_COLS - 1) * TILE_GAP) / TILE_COLS, h = (f.h - (TILE_ROWS - 1) * TILE_GAP) / TILE_ROWS;
  return (struct Rect){f.x + k % TILE_COLS * (w + TILE_GAP), f.y + k / TILE_COLS * (h + TILE_GAP), w, h};
}

static void drawFrame(struct Rect r, int selected) {
  dsn_stroke(r.x, r.y, r.w, r.h, DSN_BLACK, selected ? SELECTED_STROKE : CARD_STROKE, CARD_RADIUS, DSN_CORNERS_ALL);
}

// ---- the date ----
//
// Digits are lines and elliptical arcs on a 60 x 100 unit box, traced with a
// round pen: no font here is near this size, and a scaled glyph is blocky.
// Angles are degrees, clockwise from 3 o'clock.

// A line (a, b) -> (c, d) when e == f, else an arc: centre (a, b), radii
// (c, d), from e to f degrees.
struct Stroke {
  unsigned char glyph, a, b, c, d;
  short e, f;
};
#define DASH 10
static const struct Stroke STROKES[] = {
    {0, 30, 50, 27, 47, 0, 360},                                                          // 0
    {1, 30, 3, 30, 97, 0, 0},    {1, 30, 3, 15, 18, 0, 0},    {1, 17, 97, 43, 97, 0, 0},  // 1
    {2, 30, 28, 26, 25, 165, 400}, {2, 50, 44, 3, 97, 0, 0},  {2, 3, 97, 58, 97, 0, 0},   // 2
    {3, 30, 27, 25, 24, 195, 450}, {3, 30, 74, 27, 24, 270, 520},                         // 3
    {4, 44, 97, 44, 3, 0, 0},    {4, 44, 3, 3, 68, 0, 0},     {4, 3, 68, 58, 68, 0, 0},   // 4
    {5, 54, 3, 12, 3, 0, 0},     {5, 12, 3, 8, 47, 0, 0},     {5, 30, 68, 27, 29, 220, 520},  // 5
    {6, 30, 70, 27, 27, 0, 360}, {6, 30, 70, 27, 67, 180, 285},                           // 6
    {7, 3, 3, 57, 3, 0, 0},      {7, 57, 3, 22, 97, 0, 0},                                // 7
    {8, 30, 26, 22, 23, 0, 360}, {8, 30, 74, 27, 23, 0, 360},                             // 8
    {9, 30, 30, 27, 27, 0, 360}, {9, 30, 30, 27, 67, 0, 105},                             // 9
    {DASH, 12, 50, 48, 50, 0, 0},
};
#define GLYPH_W 60
#define GLYPH_GAP 20

static void drawGlyph(int glyph, int ox, int oy, int h) {
  const int r = h / 15;
#define UNIT(v) (((v) * h + 50) / 100)
  for (int i = 0; i < (int)(sizeof STROKES / sizeof *STROKES); i++) {
    const struct Stroke *s = &STROKES[i];
    if (s->glyph != glyph) continue;
    if (s->e == s->f) penLine(ox + UNIT(s->a), oy + UNIT(s->b), ox + UNIT(s->c), oy + UNIT(s->d), r);
    else penArc(ox + UNIT(s->a), oy + UNIT(s->b), UNIT(s->c), UNIT(s->d), s->e, s->f, r);
  }
#undef UNIT
}

static const char *dateNote;  // shown in place of the weekday until the next key

static void drawDate(void) {
  const struct Rect r = L.date;
  if (sel == SEL_DATE) drawFrame((struct Rect){r.x, r.y - 10, r.w, r.h + 16}, 1);
  const int h = L.digitH;
  int glyphs[2] = {DASH, DASH}, n = 2;
  if (hasDate && now.day < 10) glyphs[0] = now.day, n = 1;
  else if (hasDate) glyphs[0] = now.day / 10, glyphs[1] = now.day % 10;
  int x = r.x + (r.w - (n * (GLYPH_W + GLYPH_GAP) - GLYPH_GAP) * h / 100) / 2;
  for (int i = 0; i < n; i++, x += (GLYPH_W + GLYPH_GAP) * h / 100) drawGlyph(glyphs[i], x, r.y, h);

  char line[40];
  int len = 0;
  if (dateNote) {
    append(line, len, sizeof line, dateNote);
  } else if (hasDate) {
    len = append(line, len, sizeof line, WEEKDAYS[now.weekday % 7]);
    len = append(line, len, sizeof line, ", ");
    append(line, len, sizeof line, MONTHS[now.month - 1]);
  } else {
    append(line, len, sizeof line, "Date not set. Select to sync");
  }
  text(r.x, r.y + h + DATE_GAP, r.w, line, DSN_FONT_BODY, DSN_ALIGN_CENTER, 0);
}

// ---- This month | Today ----

// A day still to come: every other pixel of a square's outline, built once as
// a bitmap (a grey stroke comes out black on the device).
static void drawDottedSquare(int x, int y, int size) {
  static unsigned char bits[MAX_GRID_CELL * ((MAX_GRID_CELL + 7) / 8)];
  static int built;
  const int row = (size + 7) / 8;
  if (built != size) {
    for (int i = 0; i < (int)sizeof bits; i++) bits[i] = 0;
    for (int j = 0; j < size; j++)
      for (int i = 0; i < size; i++)
        if ((i == 0 || j == 0 || i == size - 1 || j == size - 1) && !((i + j) & 1)) bits[j * row + i / 8] |= 0x80 >> (i & 7);
    built = size;
  }
  dsn_bitmap(x, y, size, size, bits, row * size, size, size, DSN_BITMAP_BW, DSN_BITMAP_CENTER, DSN_BLACK, 0);
}

// Day squares from the 1st (a habit grid, not a wall calendar): read days
// filled, today ringed, days to come dotted.
static void drawMonth(void) {
  const struct Rect r = L.month;
  const int x = r.x + CARD_PAD, y = r.y + CARD_PAD, innerW = r.w - 2 * CARD_PAD;
  text(x, y, innerW, "This month", DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  if (!hasDate) return;
  const int days = daysInMonth();
  const unsigned first = today - now.day + 1;
  int count = 0;
  for (int d = 0; d < now.day; d++) count += wasRead(first + (unsigned)d);

  char label[16];
  append(label, appendNumber(label, 0, sizeof label, (unsigned)count), sizeof label, count == 1 ? " day" : " days");
  if (textWidth("This month", 10, DSN_FONT_SMALL, DSN_TEXT_BOLD) + 10 +
          textWidth(label, slen(label), DSN_FONT_SMALL, 0) <= innerW)
    text(x, y, innerW, label, DSN_FONT_SMALL, DSN_ALIGN_RIGHT, 0);

  const int rows = (days + 6) / 7, gridTop = y + smallLh + 10, gridH = r.y + r.h - CARD_PAD - gridTop;
  const int cell = imin(MAX_GRID_CELL, imin(innerW / 7, gridH / rows));
  if (cell < 6) return;
  const int size = cell - imax(3, cell / 5);
  for (int d = 0; d < days; d++) {
    const int sx = x + d % 7 * cell, sy = gridTop + d / 7 * cell;
    if (d >= now.day) drawDottedSquare(sx, sy, size);
    else if (wasRead(first + (unsigned)d)) dsn_fill_round(sx, sy, size, size, DSN_BLACK, 3, DSN_CORNERS_ALL);
    else dsn_stroke(sx, sy, size, size, DSN_BLACK, d == now.day - 1 ? 2 : 1, 3, DSN_CORNERS_ALL);
  }
}

// Today's reading against the goal as a ring, the streak under it.
static void drawToday(void) {
  const struct Rect r = L.today;
  const int innerW = r.w - 2 * CARD_PAD;
  text(r.x + CARD_PAD, r.y + CARD_PAD, innerW, "Today", DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  const int top = r.y + CARD_PAD + smallLh + RING_GAP, bottom = r.y + r.h - CARD_PAD - smallLh - RING_GAP;
  const int radius = imin(MAX_RING_RADIUS, imin(innerW / 2 - RING_PEN, (bottom - top) / 2 - RING_PEN));
  if (radius < 16) return;
  const int cx = r.x + r.w / 2, cy = (top + bottom) / 2;
  dsn_stroke(cx - radius, cy - radius, 2 * radius + 1, 2 * radius + 1, DSN_BLACK, 1, radius, DSN_CORNERS_ALL);
  const unsigned goalSecs = GOALS[goal] * 60u;
  const int sweep = (int)((todaySecs < goalSecs ? todaySecs : goalSecs) * 360 / goalSecs);
  if (sweep > 0) penArc(cx, cy, radius, radius, 270, 270 + sweep, RING_PEN);

  char s[32];
  appendDuration(s, 0, sizeof s, todaySecs);
  text(cx - radius, cy - smallLh, 2 * radius, s, DSN_FONT_SMALL, DSN_ALIGN_CENTER, DSN_TEXT_BOLD);
  appendDuration(s, append(s, 0, sizeof s, "/ "), sizeof s, goalSecs);
  text(cx - radius, cy, 2 * radius, s, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 0);

  const unsigned streak = hasDate ? streakDays() : 0;
  if (streak) append(s, appendNumber(s, 0, sizeof s, streak), sizeof s, " day streak");
  else append(s, 0, sizeof s, "No streak yet");
  text(r.x + CARD_PAD, r.y + r.h - CARD_PAD - smallLh, innerW, s, DSN_FONT_SMALL, DSN_ALIGN_CENTER, DSN_TEXT_BOLD);
}

// ---- tiles ----

static void drawTiles(void) {
  for (int k = 0; k < HOME_ITEMS; k++) {
    const struct Rect t = tile(k);
    const int selected = sel == SEL_TILE + k;
    if (selected) dsn_fill_round(t.x, t.y, t.w, t.h, DSN_LIGHT_GRAY, CARD_RADIUS, DSN_CORNERS_ALL);
    dsn_stroke(t.x, t.y, t.w, t.h, DSN_BLACK, selected ? SELECTED_STROKE : CARD_STROKE, CARD_RADIUS, DSN_CORNERS_ALL);
    // The label goes under the icon where the tile is tall enough.
    const int labelled = t.h >= HOME_ICON + smallLh + 8;
    const int y = t.y + (t.h - HOME_ICON - (labelled ? smallLh : 0)) / 2;
    drawHomeIcon(homeDest[k], t.x + (t.w - HOME_ICON) / 2, y);
    if (labelled) text(t.x + 4, y + HOME_ICON, t.w - 8, homeLabel[k], DSN_FONT_SMALL, DSN_ALIGN_CENTER, 0);
  }
}

// ---- the clipping card ----

// Draws s wrapped at w, at most maxLines lines, the last with an ellipsis when
// text is left over. Wrapped here, not by the host: a call takes 200 bytes.
static void drawWrapped(const char *s, int x, int y, int w, int maxLines) {
  char line[160];
  for (int row = 0; *s && row < maxLines; row++) {
    const int last = row == maxLines - 1;
    int fit = 0;
    for (int n = 0; s[n];) {
      int end = n;
      while (s[end] && s[end] != ' ') end++;
      if (end > (int)sizeof line - 4) break;
      for (int i = 0; i < end; i++) line[i] = s[i];
      line[end] = 0;
      // The last line has to leave room for its ellipsis.
      const int len = last && s[end] ? append(line, end, sizeof line, "\xE2\x80\xA6") : end;
      if (textWidth(line, len, DSN_FONT_SMALL, 0) > w) break;
      fit = end;
      n = s[end] ? end + 1 : end;
    }
    int next = fit;
    if (!fit) {  // a word wider than the card, or text without spaces: by character
      for (int n = 0; s[n] && s[n] != ' ';) {
        int end = n + 1;
        while ((s[end] & 0xC0) == 0x80) end++;
        if (end > (int)sizeof line - 4) break;
        for (int i = 0; i < end; i++) line[i] = s[i];
        line[end] = 0;
        const int len = last && s[end] ? append(line, end, sizeof line, "\xE2\x80\xA6") : end;
        if (n && textWidth(line, len, DSN_FONT_SMALL, 0) > w) break;
        fit = n = end;
      }
      next = fit;
    }
    for (int i = 0; i < fit; i++) line[i] = s[i];
    line[fit] = 0;
    if (last && s[next]) append(line, fit, sizeof line, "\xE2\x80\xA6");
    text(x, y, w, line, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
    y += smallLh;
    s += next;
    while (*s == ' ') s++;
  }
}

static void drawClipping(void) {
  const struct Rect r = L.clip;
  const int x = r.x + CARD_PAD, w = r.w - 2 * CARD_PAD;
  drawFrame(r, sel == SEL_CLIP);
  if (!quote[0]) {
    text(x, r.y + (r.h - smallLh) / 2, w, "No clippings yet", DSN_FONT_SMALL, DSN_ALIGN_CENTER, 0);
    return;
  }
  static char marked[sizeof quote + 8];
  append(marked, append(marked, append(marked, 0, sizeof marked, "\xE2\x80\x9C"), sizeof marked, quote), sizeof marked,
         "\xE2\x80\x9D");
  const int sourceH = quoteSource[0] ? smallLh + 6 : 0;
  drawWrapped(marked, x, r.y + CARD_PAD, w, imax(1, (r.h - 2 * CARD_PAD - sourceH) / smallLh));
  if (!sourceH) return;
  static char dashed[sizeof quoteSource + 8];
  append(dashed, append(dashed, 0, sizeof dashed, "\xE2\x80\x94 "), sizeof dashed, quoteSource);
  text(x, r.y + r.h - CARD_PAD - smallLh, w, dashed, DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
}

// ---- the book bar ----
//
// Two rules with title / author / progress between them. The cover stands at
// the left, taller than the box, and the rules break around it.

static struct Rect bookCoverBox(void) {
  return (struct Rect){L.book.x + BOOK_SIDE_MARGIN, L.book.y, L.book.h * 2 / 3, L.book.h};
}

static void drawBook(void) {
  const struct Rect r = L.book;
  const int top = r.y + COVER_POKE, bottom = r.y + r.h - COVER_POKE, right = r.x + r.w;
  if (!hasBook) {
    if (sel != SEL_BOOK) {
      dsn_fill(r.x, top, r.w, 1, DSN_BLACK);
      dsn_fill(r.x, bottom - 1, r.w, 1, DSN_BLACK);
    }
    text(r.x, r.y + (r.h - smallLh) / 2, r.w, "No book yet. Open one from Files.", DSN_FONT_SMALL, DSN_ALIGN_CENTER, 0);
    if (sel == SEL_BOOK) dsn_stroke(r.x, top - 3, r.w, bottom - top + 6, DSN_BLACK, 2, CARD_RADIUS, DSN_CORNERS_ALL);
    return;
  }
  const struct Rect art = coverLen > 4 ? drawCover(cover, coverLen, bookCoverBox(), 0, 0) : drawPlaceholder(bookCoverBox());
  if (sel == SEL_BOOK) dsn_stroke(art.x - 4, art.y - 4, art.w + 8, art.h + 8, DSN_BLACK, 2, 9, DSN_CORNERS_ALL);
  const int x = art.x + art.w + BOOK_TEXT_GAP, w = right - BOOK_SIDE_MARGIN - x, ruleX = art.x + art.w + RULE_GAP;
  for (int k = 0; k < 2; k++) {
    const int y = k ? bottom - 1 : top;
    dsn_fill(r.x, y, art.x - RULE_GAP - r.x, 1, DSN_BLACK);
    dsn_fill(ruleX, y, right - ruleX, 1, DSN_BLACK);
  }
  if (w < 40) return;

  int y = top + 1 + BOOK_PAD;
  text(x, y, w, book.title, DSN_FONT_BODY, DSN_ALIGN_LEFT, 0);
  y += bodyLh;
  if (book.author[0]) text(x, y, w, book.author, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  y += smallLh;
  char s[40];  // "12% . 1h 4m"
  int n = 0;
  s[0] = 0;
  if (book.percent >= 0) n = append(s, appendNumber(s, n, sizeof s, (unsigned)book.percent), sizeof s, "%");
  if (bookSecs >= 60) {
    if (n) n = append(s, n, sizeof s, " \xC2\xB7 ");
    n = appendDuration(s, n, sizeof s, bookSecs);
  }
  if (n) text(x, y, w, s, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);

  const int barY = bottom - 1 - BOOK_PAD - BAR_H;
  dsn_stroke(x, barY, w, BAR_H, DSN_BLACK, 1, BAR_H / 2, DSN_CORNERS_ALL);
  const int innerH = BAR_H - 2 * BAR_INSET;
  if (book.percent > 0)
    dsn_fill_round(x + BAR_INSET, barY + BAR_INSET, imax(innerH, (w - 2 * BAR_INSET) * book.percent / 100), innerH,
                   DSN_BLACK, innerH / 2, DSN_CORNERS_ALL);
}

// ---- drawing ----

static void draw(void) {
  dsn_clear();
  drawDate();
  drawFrame(L.stats, sel == SEL_STATS);
  dsn_fill(L.today.x, L.stats.y + CARD_PAD, 1, L.stats.h - 2 * CARD_PAD, DSN_BLACK);
  drawMonth();
  drawToday();
  drawTiles();
  drawClipping();
  drawBook();
  if (hintH > 0) {  // what Confirm does depends on the selection
    drawHints(sel == SEL_DATE    ? "Files\nSync"
              : sel == SEL_STATS ? "Files\nGoal"
              : sel == SEL_CLIP  ? "Files\nAnother"
                                 : "Files\nOpen", 1);
  }
  dsn_refresh();
}

// ---- setting the clock ----

// An app cannot set it, but the firmware asks a time server whenever Wi-Fi
// comes up. That answer arrives a moment after the join, seen as a jump in the
// time; a clock that was right already does not jump, so the wait has an end.
#define SYNC_WAIT_SECS 8
#define SYNC_WAIT_CALLS 20000000  // in case the clock does not run at all

static void syncDate(void) {
  dateNote = "Connecting to Wi-Fi\xE2\x80\xA6";
  draw();
  const unsigned start = dsn_time();
  const int joined = dsn_wifi_connect();
  if (joined >= 0) {
    // A join takes up to 20 seconds: a bigger step than that is the answer.
    const unsigned from = dsn_time();
    unsigned last = from;
    int jumped = from < start || from - start > 60;
    for (int i = 0; !jumped && i < SYNC_WAIT_CALLS && last - from < SYNC_WAIT_SECS; i++) {
      const unsigned t = dsn_time();
      jumped = t < last || t - last > 3;
      last = t;
    }
  }
  readClock();
  loadSessions();
  dateNote = joined == DSN_ERR_UNAVAILABLE ? "No saved Wi-Fi. See Settings"
             : joined < 0                  ? "Could not join Wi-Fi"
             : !hasDate                    ? "No answer from the time server"
                                           : 0;
  draw();
}

// ---- input ----

// Up and Down follow the portrait picture: the date, the stats card, the tiles' rows
// with the clipping beside them, the book.
static int navigateVertical(int down) {
  if (sel == SEL_DATE) return down ? SEL_STATS : sel;
  if (sel == SEL_STATS) return down ? SEL_TILE : SEL_DATE;
  if (sel == SEL_BOOK) return down ? sel : SEL_TILE + HOME_ITEMS - TILE_COLS;
  if (sel == SEL_CLIP) return down ? SEL_BOOK : SEL_STATS;
  const int next = sel - SEL_TILE + (down ? TILE_COLS : -TILE_COLS);
  return next < 0 ? SEL_STATS : next >= HOME_ITEMS ? SEL_BOOK : SEL_TILE + next;
}

static int hitTest(int x, int y) {
  if (contains(L.date, x, y)) return SEL_DATE;
  if (contains(L.stats, x, y)) return SEL_STATS;
  if (contains(L.clip, x, y)) return SEL_CLIP;
  if (contains(L.book, x, y)) return SEL_BOOK;
  for (int k = 0; k < HOME_ITEMS; k++)
    if (contains(tile(k), x, y)) return SEL_TILE + k;
  return -1;
}

// Does what item `what` does. Opening a screen ends the app; the rest redraws.
static void activate(int what) {
  dateNote = 0;
  if (what == SEL_DATE) {
    syncDate();
    return;
  }
  if (what == SEL_STATS) {
    nextGoal();
  } else if (what == SEL_CLIP) {
    pickClipping();
  } else if (what == SEL_BOOK) {
    if (hasBook) dsn_open_book(book.path, book.pathLen);
    else dsn_open_home(DSN_HOME_FILES);
    return;
  } else {
    dsn_open_home(homeDest[what - SEL_TILE]);
    return;
  }
  draw();
}

int main(void) {
  loadKeys();
  dsn_device_info info;
  for (int i = 0; i < (int)sizeof info; i++) ((unsigned char *)&info)[i] = 0;
  dsn_device(&info, sizeof info);
  W = dsn_screen_width();
  H = dsn_screen_height();
  hintH = info.hint_height;
  smallLh = dsn_line_height(DSN_FONT_SMALL);
  bodyLh = dsn_line_height(DSN_FONT_BODY);

  computeLayout();
  readClock();
  loadGoal();
  hasBook = loadBooks(0, 1, bookText, sizeof bookText, &book) == 1;
  loadSessions();
  pickClipping();
  if (hasBook) coverLen = fetchCover(book.path, book.pathLen, bookCoverBox().h, cover, sizeof cover);
  draw();

  for (;;) {
    const unsigned e = dsn_wait_event();
    int next = sel;
    switch (DSN_EV_TYPE(e)) {
      case DSN_EV_BACK:
        dsn_open_home(DSN_HOME_FILES);
        continue;
      case DSN_EV_CONFIRM:
        activate(sel);
        continue;
      case DSN_EV_TAP: {
        const int hit = hitTest(DSN_EV_X(e), DSN_EV_Y(e));
        if (hit >= 0) activate(hit);
        continue;
      }
      case DSN_EV_PREV:
        next = isSideways(e) || !sidewaysKeys ? (sel + SEL_COUNT - 1) % SEL_COUNT : navigateVertical(0);
        break;
      case DSN_EV_NEXT:
        next = isSideways(e) || !sidewaysKeys ? (sel + 1) % SEL_COUNT : navigateVertical(1);
        break;
      default:
        continue;
    }
    if (next == sel) continue;
    sel = next;
    dateNote = 0;
    draw();
  }
}
