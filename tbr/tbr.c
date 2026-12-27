// To Be Read: a dessen app, ported from KatiePoint's list of the same name
// (src/TbrStore.cpp there). The books you mean to read, in the order you mean
// to read them.
//
// The list is KatiePoint's own file, /.crosspoint/tbr.tsv, a line a book:
//   path <tab> title <tab> author <tab> 1 for a book added when already finished
// so a card moved between the two firmwares keeps its list. As there, a book
// leaves the list when it is finished (unless its flag says it is a reread) or
// when its file is gone.
#include "screen.h"

#define MAX_ENTRIES 50
#define FILE_CAP (24 * 1024)
#define RESULTS_MAX CLX_MAX_BOOKS
static const char LIST[] = "/.crosspoint/tbr.tsv", LIST_NEW[] = "/.crosspoint/tbr.tsv.tmp";

// ---- the list: the file as it is, changed in place ----

static char file[FILE_CAP + 1];
static int fileLen;
static struct Entry {
  int at, len;  // its line, with the line end
  unsigned hash;
} entry[MAX_ENTRIES];
static int entries;

struct Field {
  const char *s;
  int n;
};
enum { PATH, TITLE, AUTHOR, REREAD };
static struct Field field(int i, int want) {
  int from = entry[i].at;
  const int end = from + entry[i].len - 1;
  for (int f = 0;; f++) {
    int to = from;
    while (to < end && file[to] != '\t') to++;
    if (f == want) return (struct Field){file + from, to - from};
    if (to == end) return (struct Field){file + end, 0};
    from = to + 1;
  }
}

static void moveBytes(char *to, const char *from, int n) {
  if (to < from)
    for (int i = 0; i < n; i++) to[i] = from[i];
  else
    while (n-- > 0) to[n] = from[n];
}

static void indexLines(void) {
  entries = 0;
  if (fileLen && file[fileLen - 1] != '\n' && fileLen < FILE_CAP) file[fileLen++] = '\n';
  for (int at = 0, to; at < fileLen; at = to) {
    for (to = at; to < fileLen && file[to] != '\n'; to++) {}
    if (to == fileLen) break;
    to++;
    if (entries == MAX_ENTRIES) {
      fileLen = at;
      break;
    }
    struct Entry *const e = &entry[entries];
    *e = (struct Entry){at, to - at, 0};
    const struct Field path = field(entries, PATH);
    e->hash = pathHash(path.s, path.n);
    if (path.n > 0 && path.n <= DSN_BOOK_PATH_MAX) {
      entries++;
    } else {
      moveBytes(file + at, file + to, fileLen - to);
      fileLen -= to - at;
      to = at;
    }
  }
}

// The new file goes to the card whole before the old one is written over.
static int save(void) {
  if (!fileLen) {
    dsn_fs_delete(LIST_NEW, sizeof LIST_NEW - 1);
    dsn_fs_delete(LIST, sizeof LIST - 1);
    return !fileExists(LIST, sizeof LIST - 1);
  }
  if (dsn_fs_write(LIST_NEW, sizeof LIST_NEW - 1, file, fileLen) < 0) return 0;
  if (dsn_fs_write(LIST, sizeof LIST - 1, file, fileLen) < 0) return 0;
  dsn_fs_delete(LIST_NEW, sizeof LIST_NEW - 1);
  return 1;
}

static void removeEntry(int i) {
  const int at = entry[i].at, len = entry[i].len;
  moveBytes(file + at, file + at + len, fileLen - at - len);
  fileLen -= len;
  indexLines();
}

static void reverse(int from, int to) {
  for (to--; from < to; from++, to--) {
    const char c = file[from];
    file[from] = file[to];
    file[to] = c;
  }
}
static void moveEntry(int from, int to) {
  const int a = entry[imin(from, to)].at, b = entry[imax(from, to)].at + entry[imax(from, to)].len;
  // Turning the two parts round, then the whole, swaps them.
  const int middle = from < to ? a + entry[from].len : b - entry[from].len;
  reverse(a, middle);
  reverse(middle, b);
  reverse(a, b);
  indexLines();
}

static int entryOf(const char *path, int n) {
  const unsigned h = pathHash(path, n);
  for (int i = 0; i < entries; i++) {
    if (entry[i].hash != h) continue;
    const struct Field f = field(i, PATH);
    int k = 0;
    while (k < n && k < f.n && f.s[k] == path[k]) k++;
    if (k == n && k == f.n) return i;
  }
  return -1;
}

static int putField(int at, const char *s, int n, char end) {
  for (int i = 0; i < n; i++) file[at++] = (unsigned char)s[i] < ' ' ? ' ' : s[i];
  file[at++] = end;
  return at;
}
static int addEntry(const char *path, int pathLen, const char *title, int titleLen, const char *author, int authorLen) {
  if (entries == MAX_ENTRIES || fileLen + pathLen + titleLen + authorLen + 5 > FILE_CAP) return 0;
  for (int i = 0; i < pathLen; i++)
    if ((unsigned char)path[i] < ' ') return 0;
  int at = putField(fileLen, path, pathLen, '\t');
  at = putField(at, title, titleLen, '\t');
  at = putField(at, author, authorLen, '\t');
  file[at++] = dsn_book_progress(path, pathLen) >= 100 ? '1' : '0';
  file[at++] = '\n';
  fileLen = at;
  indexLines();
  return 1;
}

enum { LOADED, UNREADABLE };
static int load(void) {
  int n = dsn_fs_read(LIST, sizeof LIST - 1, file, FILE_CAP);
  if (n == DSN_ERR_TOO_BIG) return UNREADABLE;
  if (n <= 0) {
    if (fileExists(LIST, sizeof LIST - 1)) return UNREADABLE;
    // A power cut can leave only the new file.
    n = dsn_fs_read(LIST_NEW, sizeof LIST_NEW - 1, file, FILE_CAP);
  }
  fileLen = imax(0, n);
  indexLines();
  int changed = 0;
  for (int i = entries - 1; i >= 0; i--) {
    const struct Field path = field(i, PATH), reread = field(i, REREAD);
    const int again = reread.n == 1 && reread.s[0] == '1';
    if (fileExists(path.s, path.n) && (again || dsn_book_progress(path.s, path.n) < 100)) continue;
    removeEntry(i);
    changed = 1;
  }
  if (changed) save();
  return LOADED;
}

// ---- screens ----

enum Screen { SHOW_LIST, SHOW_BOOK, SHOW_ADD };
enum { READ, TO_TOP, UP, DOWN, REMOVE, ACTIONS };
static const char *const actionLabel[ACTIONS] = {"Read now", "Move to the top", "Move up", "Move down", "Take off the list"};

static enum Screen screen;
static int selTicked;  // the selected row of Add a book is on the list
static int sel, listSel, addSel, top, perPage;
static int results = -1;  // of a search, or -1: the whole library, newest first
static unsigned short result[RESULTS_MAX];
static char query[64];

static int rowCount(void) {
  switch (screen) {
    case SHOW_LIST: return entries + 1;  // Add a book
    case SHOW_BOOK: return ACTIONS;
    case SHOW_ADD: return 1 + (results >= 0 ? results : clx.books);  // Search
  }
  return 0;
}
static int rowH(void) { return screen == SHOW_BOOK ? lineH + 6 : imax(lineH, 2 * smallLh + 12); }
static int listY(void) { return headerH() + 10 + (screen == SHOW_BOOK ? bodyLh * 2 + smallLh + 20 : 0); }
static struct Rect rowRect(int k) { return (struct Rect){SIDE, listY() + k * rowH(), W - 2 * SIDE - 10, rowH()}; }

static int addBook(int row) { return row < 1 ? -1 : results >= 0 ? result[row - 1] : clxNewest(row - 1); }

static void drawPlus(int x, int y) {
  dsn_fill(x + 3, y + ICON / 2 - 1, ICON - 6, 3, DSN_BLACK);
  dsn_fill(x + ICON / 2 - 1, y + 3, 3, ICON - 6, DSN_BLACK);
}
static void drawTick(int x, int y, int on) {
  dsn_stroke(x + 1, y + 1, ICON - 2, ICON - 2, DSN_BLACK, 2, 4, DSN_CORNERS_ALL);
  if (!on) return;
  dsn_line(x + 6, y + 12, x + 10, y + 17, 3, DSN_BLACK);
  dsn_line(x + 10, y + 17, x + 18, y + 7, 3, DSN_BLACK);
}
static void drawLens(int x, int y) {
  dsn_stroke(x + 2, y + 2, 15, 15, DSN_BLACK, 2, 7, DSN_CORNERS_ALL);
  dsn_line(x + 15, y + 15, x + 21, y + 21, 3, DSN_BLACK);
}

// A book's title over its author, and how far it was read.
static void drawBook(struct Rect r, struct Field title, struct Field author, const char *path, int pathLen) {
  char name[200], value[8];
  const int percent = dsn_book_progress(path, pathLen);
  int v = 0;
  if (percent >= 0 && percent <= 100) v = putNumber(value, percent), value[v++] = '%';
  if (!title.n) title = (struct Field){name, titleFromPath(path, pathLen, name, sizeof name)};
  const int vw = v ? textWidth(value, v, DSN_FONT_SMALL, 0) + 2 : 0;
  const int y = r.y + (r.h - (author.n ? 2 : 1) * smallLh) / 2;
  text(r.x, y, r.w - (v ? vw + PAD : 0), title.s, title.n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
  if (v) text(r.x + r.w - vw, y, vw, value, v, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  text(r.x, y + smallLh, r.w, author.s, author.n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
}

static void drawRow(int row, struct Rect r) {
  const int x = r.x + PAD, iconY = r.y + (r.h - ICON) / 2, textX = x + ICON + PAD;
  const struct Rect rest = {textX, r.y, r.x + r.w - PAD - textX, r.h};
  const char *label = 0;
  if (row == sel) drawSelection(r);
  if (screen == SHOW_BOOK) {
    text(x + PAD, r.y + (r.h - smallLh) / 2, r.w - 4 * PAD, actionLabel[row], slen(actionLabel[row]), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  } else if (screen == SHOW_LIST && row == entries) {
    drawPlus(x, iconY);
    label = "Add a book";
  } else if (screen == SHOW_LIST) {
    char number[4];
    const struct Field path = field(row, PATH);
    text(x, r.y + (r.h - bodyLh) / 2, ICON + 4, number, putNumber(number, row + 1), DSN_FONT_BODY, DSN_ALIGN_LEFT, 0);
    drawBook(rest, field(row, TITLE), field(row, AUTHOR), path.s, path.n);
  } else if (row == 0) {
    drawLens(x, iconY);
    label = results >= 0 ? "Search again" : "Search";
  } else {
    struct ClxNames s;
    const struct ClxRecord *const rec = clxRecord(addBook(row));
    const int n = rec ? pathOf(rec) : 0;
    if (!n || !clxNamesOf(rec, &s)) return;
    char title[256], author[256];  // the index is read again below
    const struct Field t = {title, copyText(title, sizeof title, s.title, s.titleLen)};
    const struct Field a = {author, copyText(author, sizeof author, s.author, s.authorLen)};
    const int on = entryOf(bookPath, n) >= 0;
    if (row == sel) selTicked = on;
    drawTick(x, iconY, on);
    drawBook(rest, t, a, bookPath, n);
  }
  if (label) text(textX, r.y + (r.h - smallLh) / 2, rest.w, label, slen(label), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
}

static int putCount(char *out, int a, const char *between, int b) {
  int n = putNumber(out, a);
  while (*between) out[n++] = *between++;
  n += putNumber(out + n, b);
  out[n] = 0;
  return n;
}

static void draw(void) {
  const int rows = rowCount(), y = listY();
  char side[24] = "";
  perPage = imax(1, (H - hintH - 10 - y) / rowH());
  top = sel / perPage * perPage;
  dsn_clear();
  if (screen == SHOW_BOOK) {
    const struct Field path = field(listSel, PATH), author = field(listSel, AUTHOR);
    struct Field title = field(listSel, TITLE);
    char name[200];
    if (!title.n) title = (struct Field){name, titleFromPath(path.s, path.n, name, sizeof name)};
    putCount(side, listSel + 1, " of ", entries);
    drawTitle("To Be Read", 10, side);
    dsn_text_box(SIDE, headerH() + 14, W - 2 * SIDE, 2 * bodyLh, title.s, cutText(title.s, title.n, 200), DSN_FONT_BODY,
                 DSN_ALIGN_LEFT, 2, DSN_TEXT_BOLD);
    text(SIDE, headerH() + 14 + 2 * bodyLh, W - 2 * SIDE, author.s, author.n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  } else if (screen == SHOW_ADD) {
    if (entries) putCount(side, entries, " of ", MAX_ENTRIES);
    drawTitle(results >= 0 ? query : "Add a book", results >= 0 ? slen(query) : 10, side);
  } else {
    if (entries) side[putNumber(side, entries)] = 0;
    drawTitle("To Be Read", 10, side);
  }
  for (int k = 0; k < perPage && top + k < rows; k++) drawRow(top + k, rowRect(k));
  const char *note = "";
  if (screen == SHOW_LIST && !entries) note = "Nothing to read next yet. Books you add here wait in the order you want to read them.";
  if (screen == SHOW_ADD && !results) note = "No book has that in its title or author.";
  dsn_text_box(SIDE, y + rowH() + 16, W - 2 * SIDE, *note ? 4 * smallLh : 0, note, slen(note), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 4, 0);
  drawScrollbar(y, perPage * rowH(), top / perPage, (rows + perPage - 1) / perPage);
  if (hintH > 0)
    drawHints(screen == SHOW_LIST   ? sel == entries ? "Back\nAdd" : "Back\nSelect"
              : screen == SHOW_BOOK ? "Back\nSelect"
              : !sel                ? "Back\nSearch"
              : selTicked           ? "Back\nRemove"
                                    : "Back\nAdd", 0);
  dsn_refresh();
}

// ---- adding ----

// Lower case, without apostrophes, straight or curly: "paladins grace" finds
// "Paladin's Grace".
static int foldText(const char *s, int n, char *out, int cap) {
  int k = 0;
  for (int i = 0; i < n && k + 1 < cap; i++) {
    if (s[i] == '\'') continue;
    if (i + 2 < n && (unsigned char)s[i] == 0xe2 && (unsigned char)s[i + 1] == 0x80 && ((unsigned char)s[i + 2] & 0xfe) == 0x98) {
      i += 2;
      continue;
    }
    out[k++] = lower(s[i]);
  }
  out[k] = 0;
  return k;
}
// Whether every word of `words` is somewhere in s.
static int hasWords(const char *s, const char *words) {
  while (*words) {
    int n = 0, found = 0;
    while (words[n] && words[n] != ' ') n++;
    for (const char *p = s; n && *p && !found; p++) {
      int k = 0;
      while (k < n && p[k] == words[k]) k++;
      found = k == n;
    }
    if (n && !found) return 0;
    words += n;
    while (*words == ' ') words++;
  }
  return 1;
}

static void search(void) {
  static char asked[64], folded[64], names[800];
  const int n = dsn_text_input("Title or author", 15, asked, sizeof asked);
  if (n < 0) return;
  asked[iclamp(n, 0, (int)sizeof asked - 1)] = 0;
  foldText(asked, slen(asked), folded, sizeof folded);
  int blank = 1;
  for (const char *s = folded; *s; s++) blank &= *s == ' ';
  sel = 0;
  results = blank ? -1 : 0;
  if (blank) return;
  copyText(query, sizeof query, asked, slen(asked));
  for (int i = 0; i < clx.books && results < RESULTS_MAX; i++) {
    const struct ClxRecord *const r = clxRecord(i);
    struct ClxNames s;
    if (!r || !clxNamesOf(r, &s)) continue;
    int k = foldText(s.title, s.titleLen, names, sizeof names);
    names[k++] = ' ';
    k += foldText(s.author, s.authorLen, names + k, (int)sizeof names - k);
    names[k++] = ' ';
    if (!s.titleLen) foldText(s.name, s.nameLen, names + k, (int)sizeof names - k);
    else names[k] = 0;
    if (hasWords(names, folded)) result[results++] = (unsigned short)i;
  }
  sel = results ? 1 : 0;
}

static void saveFailed(void) {
  askMessage("To Be Read", "The list could not be saved.", "The card may be full or locked.", "OK");
  load();
}

static int toggle(int row) {
  const struct ClxRecord *const rec = clxRecord(addBook(row));
  const int n = rec ? pathOf(rec) : 0;
  struct ClxNames s;
  if (!n || !clxNamesOf(rec, &s)) return 0;
  const int have = entryOf(bookPath, n);
  if (have >= 0) removeEntry(have);
  else if (!addEntry(bookPath, n, s.title, s.titleLen, s.author, s.authorLen)) {
    askMessage("To Be Read", "The list is full.", "It holds 50 books. Take one off to add another.", "OK");
    return 1;
  }
  if (!save()) saveFailed();
  return 1;
}

static int openAdd(void) {
  const int state = clxOpen();
  if (state == CLX_UNKNOWN) {
    askMessage("Add a book", "This version of CrossPoint keeps its library in a way this app does not know.",
               "Look for a newer To Be Read.", "");
  } else if (state != CLX_OK || !clx.books) {
    if (askMessage("Add a book", "CrossPoint has not listed your books yet.", "Open the Library once, then come back.", "Library"))
      dsn_open_home(DSN_HOME_LIBRARY);
  } else {
    listSel = sel;
    screen = SHOW_ADD;
    results = -1;
    sel = addSel = 0;
  }
  return 1;
}

// ---- input ----

static int openEntry(int i) {
  const struct Field path = field(i, PATH);
  if (dsn_open_book(path.s, path.n) < 0) askMessage("To Be Read", "This book could not be opened.", "", "OK");
  return 1;
}

static int act(int action) {
  const int at = listSel;
  int to = at;
  switch (action) {
    case READ: return openEntry(at);
    case TO_TOP: to = 0; break;
    case UP: to = at - 1; break;
    case DOWN: to = at + 1; break;
    case REMOVE:
      removeEntry(at);
      screen = SHOW_LIST;
      sel = imin(at, imax(0, entries - 1));
      if (!save()) saveFailed();
      return 1;
  }
  if (to < 0 || to >= entries || to == at) return 0;
  moveEntry(at, to);
  listSel = to;
  if (!save()) {
    saveFailed();
    screen = SHOW_LIST;
    sel = 0;
  }
  return 1;
}

static int activate(int row) {
  if (row < 0 || row >= rowCount()) return 0;
  sel = row;
  switch (screen) {
    case SHOW_LIST:
      if (row == entries) return openAdd();
      listSel = row;
      screen = SHOW_BOOK;
      sel = 0;
      return 1;
    case SHOW_BOOK: return act(row);
    case SHOW_ADD:
      if (row) return toggle(row);
      search();
      return 1;
  }
  return 0;
}

static int leave(void) {
  if (screen == SHOW_LIST) dsn_exit(0);
  if (screen == SHOW_ADD && results >= 0) {
    results = -1;
    sel = 0;
    return 1;
  }
  screen = SHOW_LIST;
  sel = iclamp(listSel, 0, entries);
  return 1;
}

static int moveTo(int row) {
  row = iclamp(row, 0, rowCount() - 1);
  if (row == sel) return 0;
  sel = row;
  return 1;
}
static int movePage(int dir) {
  const int page = top / perPage + dir;
  return page < 0 || page * perPage >= rowCount() ? 0 : moveTo(page * perPage);
}
static int navigate(int dir, int sideways) {
  const int rows = rowCount();
  if (sideways) return movePage(dir);
  return moveTo((sel + dir + rows) % rows);
}
static int tap(int x, int y) {
  for (int k = 0; k < perPage && top + k < rowCount(); k++)
    if (contains(rowRect(k), x, y)) return activate(top + k);
  return 0;
}

int main(void) {
  loadKeys();
  openScreen();
  if (load() == UNREADABLE) {
    // Not to be written over.
    askMessage("To Be Read", "Your list could not be read.", "It is in /.crosspoint/tbr.tsv on the card.", "");
    dsn_exit(0);
  }
  draw();
  for (;;) {
    const unsigned e = dsn_wait_event();
    int changed = 0;
    switch (DSN_EV_TYPE(e)) {
      case DSN_EV_BACK:
      case DSN_EV_SWIPE_RIGHT: changed = leave(); break;
      case DSN_EV_CONFIRM: changed = activate(sel); break;
      case DSN_EV_TAP: changed = tap(DSN_EV_X(e), DSN_EV_Y(e)); break;
      case DSN_EV_PREV: changed = navigate(-1, isSideways(e)); break;
      case DSN_EV_NEXT: changed = navigate(1, isSideways(e)); break;
      case DSN_EV_SWIPE_UP: changed = movePage(1); break;
      case DSN_EV_SWIPE_DOWN: changed = movePage(-1); break;
    }
    if (changed) draw();
  }
}
