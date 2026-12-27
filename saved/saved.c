// Saved: a dessen app, ported from KatiePoint's Saved screen (its
// src/activities/home/ClippingsActivity.cpp). What you kept from your books in
// one place: highlights and bookmarks by book, and the words you looked up.
//
// All of it is CrossPoint's own, read where CrossPoint keeps it and never
// changed (its docs/file-formats.md, docs/dictionary.md, src/util/BookmarkFile.cpp):
//   /.crosspoint/clippings/epub_<hash of the path>.bin   a book's highlights
//   /.crosspoint/bookmarks/<path, flattened>.json        a book's bookmarks
//   /vocabulary.jsonl                                    every word looked up
// Opening a passage does move the reader's place in that book: see places.h.
#include "screen.h"
#include "places.h"
#include "pages.h"

#define TAB_H 34
#define TAB_PAD 12
#define TAB_GAP 10

enum Tab { HIGHLIGHTS, BOOKMARKS, WORDS, TABS };
static const char *const tabLabel[TABS] = {"Highlights", "Bookmarks", "Words"};
enum Screen { SHOW_LIST, SHOW_ITEMS, SHOW_TEXT };

// ---- memory ----

#define JSON_CAP 6144   // a word's entry holds up to 2 KB of definition, before escapes
#define TEXT_CAP 4200   // the reader's longest highlight is 4096

// The books or words of a tab, and what is saved in the book that is open. As
// rows of pages.h, which says how they can be longer than memory:
//             at                  key                             chapter     page
//   book      its file's number   which book (whereabouts, below) how many are saved
//   passage   its record's place  its place in the text, or       in the book
//             in the file         NOWHERE
//   word      its line's place    hash of the word
static struct List tabList, bookList;
static struct Row opened;  // the book whose passages are shown

// For making the lists, for listings of folders and of the shelf, and for what
// is on the screen.
static union {
  char list[RUN_ROWS * sizeof(struct Row) + JSON_CAP + TEXT_CAP];
  struct {
    struct Row work[RUN_ROWS];
    union {
      char object[JSON_CAP];  // a bookmark or a word, as JSON
      unsigned id[JSON_CAP / 4];
    };
    char body[TEXT_CAP];  // what SHOW_TEXT shows
  };
} arena;
#define LIST_CAP ((int)sizeof arena.list)
#define object arena.object
#define body arena.body

static int bodyLen;
static char bodyMeta[160];   // the line above it
static struct Target target;

static enum Tab tab;
static enum Screen screen;
static int sel, listSel, itemSel;  // sel -1 is the tabs
static int top, perPage;
static int textPage, textPages;

// ---- finding the books ----

#define SHELF 16
#define NO_BOOK 0xffffffffu
static char openedPath[DSN_BOOK_PATH_MAX + 1], openedTitle[64];
static int openedLen;

static unsigned clippingsId(const char *path, int n) { return stdHash(path, n); }
// CrossPoint names the file by the path without its first slash, with _ for the
// others and without what follows the last dot.
static unsigned bookmarksId(const char *path, int n) {
  int dot = n;
  for (int i = 1; i < n; i++)
    if (path[i] == '.') dot = i;
  unsigned h = 2166136261u;
  for (int i = 1; i < dot; i++) h = (h ^ (unsigned char)(path[i] == '/' || path[i] == '\\' ? '_' : path[i])) * 16777619u;
  return h;
}
static int bookmarksFile(const char *path, char *out, int cap) {
  int n = putText(out, 0, cap, "/.crosspoint/bookmarks/"), dot = -1;
  for (path++; *path && n + 6 < cap; path++) {
    if (*path == '.') dot = n;
    out[n++] = *path == '/' || *path == '\\' ? '_' : *path;
  }
  return putText(out, dot >= 0 ? dot : n, cap, ".json");
}

// `count` rows of the shelf from `first`, which names the last read ones; how many there were.
static int shelfRows(int first, int count, void (*row)(const char *path, int pathLen, const char *title, int titleLen, unsigned where)) {
  char *const rows = body;
  const int n = dsn_recent_shelf((unsigned)first, count, rows, TEXT_CAP - 1);
  int k = 0;
  for (int at = 0; at < n; k++) {
    int tab1 = at, end;
    while (tab1 < n && rows[tab1] != '\t' && rows[tab1] != '\n') tab1++;
    int tab2 = imin(tab1 + 1, n);
    while (tab2 < n && rows[tab2] != '\t' && rows[tab2] != '\n') tab2++;
    for (end = tab1; end < n && rows[end] != '\n'; end++) {}
    if (tab1 > at && tab1 < end) row(rows + at, tab1 - at, rows + tab1 + 1, tab2 - tab1 - 1, (unsigned)(first + k));
    at = end + 1;
  }
  return k;
}
#define SHELF_ROWS (TEXT_CAP / DSN_SHELF_RECORD_MAX)  // that fit in body

// Every book known, the shelf's first, until `row` has what it wants.
static int enough;
static void eachBook(void (*row)(const char *path, int pathLen, const char *title, int titleLen, unsigned where)) {
  enough = 0;
  for (int first = 0; first < SHELF && !enough; first += SHELF_ROWS)
    if (shelfRows(first, SHELF_ROWS, row) < SHELF_ROWS) break;
  if (enough || clxOpen() != CLX_OK) return;
  for (int i = 0; i < clx.books && !enough; i++) {
    const struct ClxRecord *const r = clxRecord(i);
    struct ClxNames s;
    const int n = r ? pathOf(r) : 0;
    if (n && clxNamesOf(r, &s)) row(bookPath, n, s.title, s.titleLen, SHELF + (unsigned)i);
  }
}

static void setTitle(const char *path, int pathLen, const char *title, int titleLen) {
  if (titleLen) copyText(openedTitle, sizeof openedTitle, title, titleLen);
  else titleFromPath(path, pathLen, openedTitle, sizeof openedTitle);
}
static void take(const char *path, int pathLen, const char *title, int titleLen, unsigned where) {
  (void)where;
  if (pathLen <= DSN_BOOK_PATH_MAX) openedLen = copyText(openedPath, sizeof openedPath, path, pathLen);
  setTitle(path, pathLen, title, titleLen);
}
// Puts the path and the title of a book in openedPath and openedTitle.
static int findBook(unsigned where) {
  openedLen = openedPath[0] = 0;
  if (where == NO_BOOK) return 0;
  if (where < SHELF) return shelfRows((int)where, 1, take), openedLen;
  const struct ClxRecord *const r = clxRecord((int)(where - SHELF));
  struct ClxNames s;
  const int n = r ? pathOf(r) : 0;
  if (n && clxNamesOf(r, &s)) take(bookPath, n, s.title, s.titleLen, where);
  return openedLen;
}

// ---- highlights ----

static struct ClipFile {
  char path[64];
  int version, count, fixed, tail;
  unsigned first;                // where its records start
  unsigned bookAt; int bookLen;  // the book's path, in the header
} clips;
static unsigned char clipBuf[512];
static struct Window clipWindow = {clips.path, 0, clipBuf, sizeof clipBuf, 0, 0};

#define CHAPTER_NAME 48
// 0: not a file this app can read.
static int openClips(unsigned id, char *title, int cap) {
  const unsigned char *b;
  const int n = putUint(clips.path, putText(clips.path, 0, sizeof clips.path, "/.crosspoint/clippings/epub_"), sizeof clips.path, id);
  clipWindow.pathLen = putText(clips.path, n, sizeof clips.path, ".bin");
  clipWindow.len = 0;
  if (!(b = peekAt(&clipWindow, 0, 3))) return 0;
  clips.version = b[0];
  clips.count = (int)le16(b + 1);
  if (clips.version < 1 || clips.version > 4) return 0;
  clips.fixed = clips.version == 4 ? 106 : clips.version == 3 ? 24 : 20;
  clips.tail = CHAPTER_NAME + (clips.version == 1 ? 4 : 2);
  clips.first = 3;
  for (int i = 0; i < 3; i++) {  // title, author, path
    if (!(b = peekAt(&clipWindow, clips.first, 4))) return 0;
    const unsigned len = le32(b);
    if (len > 4096) return 0;
    if (i == 0 && title) {
      const int take = imin((int)len, cap);  // one more than fits, for the cut
      if (take && !(b = peekAt(&clipWindow, clips.first + 4, take))) return 0;
      copyText(title, cap, (const char *)b, take);
    }
    clips.bookAt = clips.first + 4;
    clips.bookLen = (int)len;
    clips.first += 4 + len;
  }
  return 1;
}

struct Clip {
  unsigned chapter, page, pages, offset, text, textLen;
  char name[CHAPTER_NAME + 1];
};
static int readClip(unsigned at, struct Clip *c) {
  const unsigned char *const b = peekAt(&clipWindow, at, clips.fixed + clips.tail);
  if (!b) return 0;
  c->chapter = le16(b);
  c->page = le16(b + 2);
  c->pages = le16(b + 6);
  c->offset = clips.version == 4 ? le32(b + 24) : NOWHERE;
  const char *const name = (const char *)b + clips.fixed;
  int n = 0;
  while (n < CHAPTER_NAME && name[n]) n++;
  copyText(c->name, sizeof c->name, name, n);
  c->textLen = clips.version == 1 ? le32(b + clips.fixed + CHAPTER_NAME) : le16(b + clips.fixed + CHAPTER_NAME);
  c->text = at + (unsigned)(clips.fixed + clips.tail);
  return 1;
}

// In the order of the book.
static int isEarlier(const struct Row *a, const struct Row *b) {
  if (a->chapter != b->chapter) return a->chapter < b->chapter;
  if (a->key != b->key && a->key != NOWHERE && b->key != NOWHERE) return a->key < b->key;
  return a->page != b->page ? a->page < b->page : a->at < b->at;
}

static void loadClips(void) {
  struct Clip c;
  unsigned at = clips.first;
  for (int i = 0; i < clips.count && readClip(at, &c); i++) {
    addRow((struct Row){at, c.offset, (unsigned short)c.chapter, (unsigned short)c.page});
    at = c.text + c.textLen;
  }
}

// ---- bookmarks ----

static struct ObjectReader reader;
static char marksPath[DSN_BOOK_PATH_MAX + 40];

// JSON text into out, as much as fits, on one line.
static int jsonCut(const char *v, const char *end, char *out, int cap) {
  out[0] = 0;
  if (!v || *v != '"') return 0;
  if (end - v > cap - 6) {  // decoded it is no longer than this
    end = v + cap - 6;
    for (const char *p = end - 12; p < end; p++)
      if (p > v && *p == '\\') end = p;  // not in the middle of an escape
  }
  int n = jsonString(v, end, out, cap);
  if (n <= 0) return 0;
  // Nor of a character, where it was cut.
  int lead = n - 1;
  while (lead > 0 && ((unsigned char)out[lead] & 0xc0) == 0x80) lead--;
  const unsigned char c = (unsigned char)out[lead];
  if (c >= 0xc0 && lead + (c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4) > n) n = lead;
  out[n] = 0;
  return n;
}

struct Mark {
  unsigned chapter, page, pages, offset;
  u64 part;  // of the whole book, in billionths
};
static struct Mark readMark(const char *s, const char *end) {
  static const char step[] = "DocFragment[";
  char xpath[96];
  struct Mark m = {0xffff, jsonUint(jsonFind(s, end, "pp"), end), jsonUint(jsonFind(s, end, "pc"), end), NOWHERE,
                   jsonNano(jsonFind(s, end, "percentage"), end)};
  // The chapter: the xpath's DocFragment[N], from 1; else the reader's own count.
  const int len = jsonCut(jsonFind(s, end, "xpath"), end, xpath, sizeof xpath);
  for (int i = 0; i + (int)sizeof step < len && m.chapter == 0xffff; i++) {
    int k = 0;
    while (step[k] && xpath[i + k] == step[k]) k++;
    if (!step[k]) m.chapter = (jsonUint(xpath + i + k, xpath + len) - 1) & 0xffff;
  }
  if (m.chapter == 0xffff) m.chapter = jsonUint(jsonFind(s, end, "si"), end);
  const char *const offset = jsonFind(s, end, "vo");
  if (offset && *offset >= '0' && *offset <= '9') m.offset = jsonUint(offset, end);
  return m;
}
static int countMarks(void) {
  int count = 0;
  char none;  // they are not kept, only told from the end of the file
  openObjects(&reader, marksPath, 0, 3);
  while (nextObject(&reader, &none, 1) != 0) count++;
  return count;
}
static void loadMarks(void) {
  int n;
  openObjects(&reader, marksPath, 0, 3);
  while ((n = nextObject(&reader, object, JSON_CAP)) != 0) {
    if (n < 0) continue;
    const struct Mark m = readMark(object, object + n);
    // Sorted by the part of the book, in 65536ths, where there is no offset.
    addRow((struct Row){reader.offset - (unsigned)n, m.offset, (unsigned short)m.chapter,
                        (unsigned short)divide(m.part * 65535, NANO)});
  }
}
// Reads one again, into object: its length, without the ones after it.
static int markAt(unsigned at) {
  openObjects(&reader, marksPath, at, 1);
  return imax(0, nextObject(&reader, object, JSON_CAP));
}

// ---- words ----

static const char WORDS_FILE[] = "/vocabulary.jsonl";

static int isNewer(const struct Row *a, const struct Row *b) { return a->at > b->at; }
static int isSameNewer(const struct Row *a, const struct Row *b) { return a->key != b->key ? a->key < b->key : a->at > b->at; }

// The first line end from i on, or n. Four bytes at a time: most of the file is
// definitions, which are only skipped here.
static int lineEnd(const char *s, int i, int n) {
  for (; i < n && i % 4; i++)
    if (s[i] == '\n') return i;
  for (; i + 4 <= n; i += 4) {
    const unsigned x = *(const unsigned *)(const void *)(s + i) ^ 0x0a0a0a0au;
    if ((x - 0x01010101u) & ~x & 0x80808080u) break;
  }
  while (i < n && s[i] != '\n') i++;
  return i;
}
static void addWord(const char *line, int n, unsigned at) {
  char word[164];
  int len = jsonCut(jsonFind(line, line + n, "headword"), line + n, word, sizeof word);
  if (!len) len = jsonCut(jsonFind(line, line + n, "word"), line + n, word, sizeof word);
  for (int i = 0; i < len; i++) word[i] = lower(word[i]);
  if (len) addRow((struct Row){at, pathHash(word, len), 0, 0});
}
// Every line's place, a word only once: where it was looked up last.
static void loadWords(void) {
  static char head[400];  // of a line that goes on in the next read: its word is near the start
  int n = 0, got;
  unsigned offset = 0, start = 0;
  while ((got = dsn_fs_read_at(WORDS_FILE, sizeof WORDS_FILE - 1, offset, object, JSON_CAP)) > 0) {
    for (int i = 0, to; i < got; i = to + 1) {
      to = lineEnd(object, i, got);
      if (n || to == got) {
        for (int k = i; k < to && n < (int)sizeof head; k++) head[n++] = object[k];
        if (to == got) break;
        addWord(head, n, start);
      } else {
        addWord(object + i, imin(to - i, sizeof head), start);
      }
      start = offset + (unsigned)to + 1;
      n = 0;
    }
    offset += (unsigned)got;
  }
  oneOfEach(&tabList, isNewer);
}
// Up to `cap` bytes of its line, into object.
static const char *wordAt(int row, int cap) {
  const int got = dsn_fs_read_at(WORDS_FILE, sizeof WORDS_FILE - 1, rowAt(&tabList, row)->at, object, cap);
  int n = 0;
  while (n < got && object[n] != '\n') n++;
  return object + n;
}

// The book a word was looked up in: the entry has no path, so by its title and author.
static struct {
  char title[256], author[164];
  int titleLen, authorLen;
  unsigned where;
} sought;
static int sameText(const char *a, int an, const char *b, int bn) {
  if (an != bn) return 0;
  while (an > 0 && a[an - 1] == b[an - 1]) an--;
  return !an;
}
static void seek(const char *path, int pathLen, const char *title, int titleLen, unsigned where) {
  if (!sameText(title, titleLen, sought.title, sought.titleLen)) return;
  if (where >= SHELF && sought.authorLen) {
    struct ClxNames s;
    const struct ClxRecord *const r = clxRecord((int)(where - SHELF));
    if (!r || !clxNamesOf(r, &s) || !sameText(s.author, s.authorLen, sought.author, sought.authorLen)) return;
  }
  // The shelf's rows are compared by title only, so one in the index is better.
  sought.where = where;
  enough = where >= SHELF;
  (void)path, (void)pathLen;
}
static int findWordsBook(void) {
  sought.where = NO_BOOK;
  if (sought.titleLen) eachBook(seek);
  return findBook(sought.where);
}

// ---- lists ----

// While a long list is made.
static void sayWait(void) {
  static const char wait[] = "Looking through what you saved...";
  dsn_clear();
  drawTitle("Saved", 5, "");
  text(SIDE, headerH() + 24, W - 2 * SIDE, wait, sizeof wait - 1, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  dsn_refresh();
}
static void sayFailed(void) {
  askMessage("Saved", "This list is too long for memory, and could not be kept on the card.", "The card may be full or locked.", "OK");
}

// The id in the name of a file in this tab's folder; 0 when it is another file.
static int idOfFile(const char *name, int n, unsigned *id) {
  if (tab == BOOKMARKS) {
    *id = pathHash(name, imax(0, n - 5));
    return n > 5 && sameText(name + n - 5, 5, ".json", 5);
  }
  static const char before[] = "epub_";  // epub_<number>.bin
  int k = 0;
  while (before[k] && k < n && name[k] == before[k]) k++;
  if (before[k]) return 0;
  const int digits = k;
  for (*id = 0; k < n && name[k] >= '0' && name[k] <= '9'; k++) *id = *id * 10 + (unsigned)(name[k] - '0');
  return k > digits && sameText(name + k, n - k, ".bin", 4);
}

#define IDS_MAX (JSON_CAP / 4)
static int ids;  // of the files, sorted; -1: too many to list, so each book is asked for its own
static unsigned taken[IDS_MAX / 32];
static int idsLeft;  // without a book yet
static unsigned shelfId[SHELF];
static char shelfTitle[SHELF][50];

static void listIds(void) {
  static const char *const folder[] = {"/.crosspoint/clippings", "/.crosspoint/bookmarks"};
  char *const list = arena.list;
  unsigned *const found = (unsigned *)arena.work;  // over the listing, as every name is longer than its id
  const int n = dsn_fs_list(folder[tab], slen(folder[tab]), list, LIST_CAP);
  ids = 0;
  for (int at = 0, to; at < n && ids <= IDS_MAX; at = to + 1) {
    unsigned id;
    for (to = at; to < n && list[to] != '\n'; to++) {}
    if (idOfFile(list + at, to - at, &id)) {
      if (ids < IDS_MAX) found[ids] = id;
      ids++;
    }
  }
  if (n == DSN_ERR_TOO_BIG || ids > IDS_MAX) ids = -1;
  for (int i = 0; i < ids; i++) {
    int j = i;
    for (; j > 0 && arena.id[j - 1] > found[i]; j--) arena.id[j] = arena.id[j - 1];
    arena.id[j] = found[i];
  }
  for (int i = 0; i < IDS_MAX / 32; i++) taken[i] = 0;
  for (int i = 0; i < SHELF; i++) shelfId[i] = 0;
}
// Where an id is among them, or -1.
static int indexOf(unsigned id) {
  int from = 0, to = ids;
  while (from < to) {
    const int mid = (from + to) / 2;
    if (arena.id[mid] < id) from = mid + 1;
    else to = mid;
  }
  return from < ids && arena.id[from] == id ? from : -1;
}

static void addBook(unsigned id, unsigned where, int count) {
  if (count) addRow((struct Row){id, where, (unsigned short)count, 0});
}
static void match(const char *path, int pathLen, const char *title, int titleLen, unsigned where) {
  const unsigned id = tab == BOOKMARKS ? bookmarksId(path, pathLen) : clippingsId(path, pathLen);
  if (where < SHELF) {
    take(path, pathLen, title, titleLen, where);
    copyText(shelfTitle[where], sizeof shelfTitle[0], openedTitle, slen(openedTitle));
  }
  if (ids >= 0) {
    const int i = indexOf(id);
    if (i < 0 || taken[i / 32] >> i % 32 & 1) return;
    taken[i / 32] |= 1u << i % 32;
    enough = --idsLeft == 0;
  } else {
    // The index has the books of the shelf as well.
    for (int i = 0; i < SHELF; i++)
      if (shelfId[i] == id) return;
    if (where < SHELF) shelfId[where] = id;
  }
  if (tab == HIGHLIGHTS) {
    addBook(id, where, openClips(id, 0, 0) ? clips.count : 0);
  } else {
    take(path, pathLen, title, titleLen, where);
    bookmarksFile(openedPath, marksPath, sizeof marksPath);
    addBook(id, where, countMarks());
  }
}

// The last read first, then by title, then those that are gone.
static int isAbove(const struct Row *a, const struct Row *b) { return a->key != b->key ? a->key < b->key : a->at < b->at; }

static void loadTab(enum Tab t) {
  tab = t;
  screen = SHOW_LIST;
  sel = 0;
  if (t == WORDS) {
    char c;
    if (dsn_fs_read_at(WORDS_FILE, sizeof WORDS_FILE - 1, 200000, &c, 1) == 1) sayWait();
    startList(arena.work, isSameNewer);
    loadWords();
  } else {
    listIds();
    if (ids < 0 || ids > 40) sayWait();
    startList(arena.work, isAbove);
    idsLeft = ids;
    if (ids) eachBook(match);
    // Highlights of a book that is gone can still be read.
    for (int i = 0; i < ids && t == HIGHLIGHTS; i++)
      if (!(taken[i / 32] >> i % 32 & 1)) addBook(arena.id[i], NO_BOOK, openClips(arena.id[i], 0, 0) ? clips.count : 0);
  }
  if (!finishList(&tabList)) sayFailed();
}

static void openBook(int i) {
  opened = *rowAt(&tabList, i);
  findBook(opened.key);
  startList(arena.work, isEarlier);
  if (tab == HIGHLIGHTS) {
    const int gone = opened.key == NO_BOOK;
    if (openClips(opened.at, gone ? openedTitle : 0, sizeof openedTitle)) {
      if (!openedLen && clips.bookLen <= DSN_BOOK_PATH_MAX) {
        // Not among the books known: where it was when this was saved.
        const int got = dsn_fs_read_at(clips.path, clipWindow.pathLen, clips.bookAt, openedPath, clips.bookLen);
        openedLen = got == clips.bookLen ? got : 0;
        openedPath[openedLen] = 0;
      }
      if (clips.count > RUN_ROWS) sayWait();
      loadClips();
    }
  } else {
    bookmarksFile(openedPath, marksPath, sizeof marksPath);
    loadMarks();
  }
  if (!finishList(&bookList)) sayFailed();
  screen = SHOW_ITEMS;
  sel = 0;
}

// What is stepped through: the words, or the passages of the open book.
static struct List *passages(void) { return tab == WORDS ? &tabList : &bookList; }
static int rowCount(void) {
  if (screen == SHOW_LIST) return places + tabList.count;
  return screen == SHOW_ITEMS ? bookList.count : 0;
}

// ---- drawing ----

static struct Rect tabPill[TABS];
static int rowH(void) { return screen == SHOW_ITEMS ? (tab == HIGHLIGHTS ? 3 : 2) * smallLh + 16 : lineH; }
static int listY(void) { return headerH() + (screen == SHOW_LIST ? 10 + TAB_H : 0) + 10; }
static struct Rect rowRect(int k) { return (struct Rect){SIDE, listY() + k * rowH(), W - 2 * SIDE - 10, rowH()}; }

static void drawTabs(void) {
  int x = SIDE;
  for (int t = 0; t < TABS; t++) {
    const int n = slen(tabLabel[t]), w = textWidth(tabLabel[t], n, DSN_FONT_SMALL, 0) + 2 * TAB_PAD + 2;
    const struct Rect r = {x, headerH() + 10, w, TAB_H};
    tabPill[t] = r;
    if (t == (int)tab) dsn_fill_round(r.x, r.y, r.w, r.h, DSN_BLACK, r.h / 2, DSN_CORNERS_ALL);
    if (t == (int)tab && sel < 0) dsn_stroke(r.x - 4, r.y - 4, r.w + 8, r.h + 8, DSN_BLACK, 2, r.h / 2 + 4, DSN_CORNERS_ALL);
    text(r.x + TAB_PAD, r.y + (r.h - smallLh) / 2, r.w - 2 * TAB_PAD, tabLabel[t], n, DSN_FONT_SMALL, DSN_ALIGN_CENTER,
         t == (int)tab ? DSN_TEXT_INVERTED : 0);
    x += w + TAB_GAP;
  }
}

static void drawReturnIcon(int x, int y) {
  dsn_line(x + 4, y + 9, x + 17, y + 9, 2, DSN_BLACK);
  dsn_line(x + 4, y + 9, x + 10, y + 3, 2, DSN_BLACK);
  dsn_line(x + 4, y + 9, x + 10, y + 15, 2, DSN_BLACK);
  dsn_line(x + 17, y + 9, x + 17, y + 20, 2, DSN_BLACK);
  dsn_line(x + 8, y + 20, x + 18, y + 20, 2, DSN_BLACK);
}

static void drawListRow(int row, struct Rect r) {
  const int y = r.y + (r.h - smallLh) / 2, iconY = r.y + (r.h - ICON) / 2, x = r.x + PAD, right = r.x + r.w - PAD;
  char line[330];
  if (row < places) {
    const int n = putText(line, putText(line, 0, sizeof line, "Back to your page in "), sizeof line, place[row].title);
    drawReturnIcon(x, iconY);
    text(x + ICON + PAD, y, right - x - ICON - PAD, line, n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
    return;
  }
  row -= places;
  if (tab == WORDS) {  // the word, then what it means
    const char *const end = wordAt(row, 512);
    int n = jsonCut(jsonFind(object, end, "headword"), end, line, 164);
    if (!n) n = jsonCut(jsonFind(object, end, "word"), end, line, 164);
    const int w = imin(textWidth(line, n, DSN_FONT_SMALL, DSN_TEXT_BOLD) + 2, (right - x) / 2);
    text(x, y, w, line, n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, DSN_TEXT_BOLD);
    n = jsonCut(jsonFind(object, end, "definition"), end, line, 200);
    n = copyText(line, sizeof line, line, n);
    text(x + w + 2 * PAD, y, right - x - w - 2 * PAD, line, n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
    return;
  }
  const struct Row b = *rowAt(&tabList, row);
  char value[8];
  if (b.key < SHELF) copyText(openedTitle, sizeof openedTitle, shelfTitle[b.key], slen(shelfTitle[b.key]));
  else if (b.key != NO_BOOK) findBook(b.key);
  else if (!openClips(b.at, openedTitle, sizeof openedTitle)) return;
  const int v = putNumber(value, b.chapter), vw = textWidth(value, v, DSN_FONT_SMALL, 0) + 2;
  drawIcon24(ic_book24, x, iconY);
  text(right - vw, y, vw, value, v, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  text(x + ICON + PAD, y, right - vw - PAD - (x + ICON + PAD), openedTitle, slen(openedTitle), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
}

static int putPercent(char *out, int n, int cap, u64 part) {
  n = putUint(out, n, cap, (unsigned)imin(100, (int)divide(part + 5000000, 10000000)));
  return putText(out, n, cap, "%");
}
static int putChapter(char *out, int n, int cap, unsigned chapter) {
  return putUint(out, putText(out, n, cap, "Section "), cap, chapter + 1);
}

static void drawItemRow(int row, struct Rect r) {
  const struct Row *const it = rowAt(&bookList, row);
  const int x = r.x + PAD, w = r.w - 2 * PAD;
  char line[330], meta[80];
  int n = 0, m = 0, lines = 1;
  if (tab == HIGHLIGHTS) {
    struct Clip c;
    if (!readClip(it->at, &c)) return;
    n = imax(0, dsn_fs_read_at(clips.path, clipWindow.pathLen, c.text, line, imin((int)c.textLen, 260)));
    const int cut = n < (int)c.textLen;
    if (cut) n = cutText(line, n, n - 1);
    n = copyText(line, sizeof line, line, n);
    if (cut) n = putText(line, n, sizeof line, "\xe2\x80\xa6");
    m = c.name[0] ? putText(meta, 0, sizeof meta, c.name) : putChapter(meta, 0, sizeof meta, c.chapter);
    lines = 2;
  } else {
    const char *const end = object + markAt(it->at);
    const struct Mark k = readMark(object, end);
    n = jsonCut(jsonFind(object, end, "name"), end, line, 260);
    if (!n) n = jsonCut(jsonFind(object, end, "summary"), end, line, 260);
    if (n) n = copyText(line, sizeof line, line, n);
    else n = putChapter(line, 0, sizeof line, k.chapter);
    m = putPercent(meta, 0, sizeof meta, k.part);
  }
  dsn_text_box(x, r.y + 6, w, lines * smallLh, line, n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, lines, 0);
  text(x, r.y + 8 + lines * smallLh, w, meta, m, DSN_FONT_SMALL, DSN_ALIGN_RIGHT, 0);
  dsn_fill(r.x, r.y + r.h - 1, r.w, 1, DSN_LIGHT_GRAY);
}

// How many bytes of s fit on a line of width w: up to a space, or between any
// two characters of a script that has none.
static int lineOf(const char *s, int n, int w) {
  int fits = 0;
  for (int i = 0; i < n;) {
    int to = i + 1;
    while (to < n && ((unsigned char)s[to] & 0xc0) == 0x80) to++;
    const int wide = (unsigned char)s[i] >= 0xe3;
    if (s[i] == '\n') return textWidth(s, i, DSN_FONT_BODY, 0) <= w || !fits ? to : fits;
    if (s[i] == ' ' || wide || to == n || to >= 200) {
      if (textWidth(s, s[i] == ' ' ? i : to, DSN_FONT_BODY, 0) > w) {
        if (fits) return fits;
        // One long word: as much of it as there is room for.
        for (i = 1; i < to; i++)
          if (((unsigned char)s[i] & 0xc0) != 0x80 && textWidth(s, i, DSN_FONT_BODY, 0) > w) break;
        for (i--; i > 1 && ((unsigned char)s[i] & 0xc0) == 0x80;) i--;
        return imax(1, i);
      }
      fits = to;
      if (to >= 200) return fits;
    }
    i = to;
  }
  return n;
}

// Under a text on a touch screen: a tap elsewhere must not move the book.
static struct Rect goButton(void) {
  const int h = hasTouch ? backSide + 4 : 0;
  return (struct Rect){SIDE, H - hintH - 10 - h, hasTouch ? W - 2 * SIDE : 0, h};
}

static void drawText(void) {
  static const char label[] = "Go to this page";
  const struct Rect go = goButton();
  const int y = headerH() + 14 + smallLh + 10, w = W - 2 * SIDE;
  const int lines = imax(1, (go.y - (go.h ? 10 : 0) - y) / (bodyLh + 2));
  char side[24];
  int line = 0;
  for (int at = 0; at < bodyLen; line++) {
    const int n = lineOf(body + at, bodyLen - at, w);
    if (line / lines == textPage)
      text(SIDE, y + line % lines * (bodyLh + 2), w, body + at, n - (body[at + n - 1] == '\n'), DSN_FONT_BODY, DSN_ALIGN_LEFT, 0);
    at += n;
  }
  textPages = imax(1, (line + lines - 1) / lines);
  int n = putNumber(side, itemSel + 1);
  n = putText(side, n, sizeof side, " of ");
  side[n + putNumber(side + n, passages()->count)] = 0;
  drawTitle(openedTitle, slen(openedTitle), side);
  text(SIDE, headerH() + 12, w, bodyMeta, slen(bodyMeta), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 0);
  drawScrollbar(y, lines * (bodyLh + 2), textPage, textPages);
  if (!go.h) return;
  dsn_stroke(go.x, go.y, go.w, go.h, DSN_BLACK, 2, 8, DSN_CORNERS_ALL);
  text(go.x, go.y + (go.h - smallLh) / 2, go.w, label, sizeof label - 1, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 0);
}

static void draw(void) {
  static const char *const none[TABS] = {"No highlights yet. Select text in a book to keep a passage.",
                                         "No bookmarks yet. Add one from the menu in a book.",
                                         "No words yet. Look one up in a book and it is kept here."};
  dsn_clear();
  if (screen == SHOW_TEXT) {
    drawText();
    if (hintH > 0) drawHints("Back\nGo to", 0);
    dsn_refresh();
    return;
  }
  const int rows = rowCount(), y = listY();
  perPage = imax(1, (H - hintH - 10 - y) / rowH());
  top = imax(0, sel) / perPage * perPage;
  if (screen == SHOW_LIST) {
    drawTitle("Saved", 5, "");
    drawTabs();
  } else {
    char count[8];
    count[putNumber(count, bookList.count)] = 0;
    drawTitle(openedTitle, slen(openedTitle), count);
  }
  for (int k = 0; k < perPage && top + k < rows; k++) {
    const struct Rect r = rowRect(k);
    if (top + k == sel) drawSelection(r);
    if (screen == SHOW_LIST) drawListRow(top + k, r);
    else drawItemRow(top + k, r);
  }
  if (rows == places)
    dsn_text_box(SIDE, y + places * rowH() + 10, W - 2 * SIDE, 3 * smallLh, none[tab], slen(none[tab]), DSN_FONT_SMALL, DSN_ALIGN_LEFT, 3, 0);
  drawScrollbar(y, perPage * rowH(), top / perPage, (rows + perPage - 1) / perPage);
  if (hintH > 0) {
    if (sel < 0) drawHints("Back\nNext tab", 0);
    else if (!rows) drawTwoHints("");
    else drawHints(screen == SHOW_ITEMS && tab == BOOKMARKS ? "Back\nGo to" : "Back\nOpen", 0);
  }
  dsn_refresh();
}

// ---- opening ----

static void cleanBody(void) {
  int n = 0;
  for (int i = 0; i < bodyLen; i++) {
    const char c = body[i];
    if (c == '\r') continue;
    body[n++] = c != '\n' && (unsigned char)c < ' ' ? ' ' : c;
  }
  while (n > 0 && (body[n - 1] == '\n' || body[n - 1] == ' ')) n--;
  bodyLen = n;
}

// Puts a highlight, or a word and its meaning, on the screen.
static void showText(int row) {
  itemSel = row;
  screen = SHOW_TEXT;
  textPage = bodyLen = bodyMeta[0] = 0;
  if (tab == HIGHLIGHTS) {
    struct Clip c;
    if (!readClip(rowAt(&bookList, row)->at, &c)) return;
    bodyLen = imax(0, dsn_fs_read_at(clips.path, clipWindow.pathLen, c.text, body, imin((int)c.textLen, TEXT_CAP)));
    if (c.name[0]) putText(bodyMeta, 0, sizeof bodyMeta, c.name);
    else putChapter(bodyMeta, 0, sizeof bodyMeta, c.chapter);
    target = (struct Target){c.chapter, c.offset, c.page, c.pages, 0};
  } else {
    const char *const end = wordAt(row, JSON_CAP);
    if (!jsonCut(jsonFind(object, end, "headword"), end, openedTitle, sizeof openedTitle))
      jsonCut(jsonFind(object, end, "word"), end, openedTitle, sizeof openedTitle);
    bodyLen = jsonCut(jsonFind(object, end, "definition"), end, body, TEXT_CAP);
    sought.titleLen = jsonCut(jsonFind(object, end, "title"), end, sought.title, sizeof sought.title);
    sought.authorLen = jsonCut(jsonFind(object, end, "author"), end, sought.author, sizeof sought.author);
    copyText(bodyMeta, sizeof bodyMeta, sought.title, sought.titleLen);
    const char *const offset = jsonFind(object, end, "start_offset"), *const chapter = jsonFind(object, end, "spine");
    const int known = offset && *offset >= '0' && *offset <= '9' && chapter;
    target = (struct Target){known ? jsonUint(chapter, end) : 0xffff, known ? jsonUint(offset, end) : NOWHERE, 0, 0, 0};
  }
  cleanBody();
}

static void sayWhy(int why) {
  if (why == OPEN_MISSING)
    askMessage("Saved", "This book is not on the card any more.", "It may have been moved, renamed or deleted.", "OK");
  else
    askMessage("Saved", "This book could not be opened.", "", "OK");
}

// Opens the book of what is shown, there.
static int goToTarget(void) {
  int why = OPEN_MISSING;
  if (tab == WORDS) {
    if (findWordsBook()) why = openAt(openedPath, openedLen, sought.title, &target, arena.list, LIST_CAP);
  } else if (openedLen) {
    why = openAt(openedPath, openedLen, openedTitle, &target, arena.list, LIST_CAP);
  }
  sayWhy(why);
  if (screen == SHOW_TEXT) showText(itemSel);  // its memory was used for a listing
  return 1;
}

static int goToMark(int row) {
  const char *const end = object + markAt(rowAt(&bookList, row)->at);
  const struct Mark m = readMark(object, end);
  target = (struct Target){m.chapter, m.offset, m.page, m.pages, 0};
  if (m.offset == NOWHERE && !m.pages) {
    // A synced one can have only its part of the book: how far into the chapter that is.
    static struct Layout l;
    int ok = loadLayout(openedPath, &l, arena.list, LIST_CAP) && m.chapter < l.chapters;
    const unsigned before = ok && m.chapter ? sizeThrough(&l, m.chapter - 1, 0, &ok) : 0;
    const unsigned size = ok ? sizeThrough(&l, m.chapter, 0, &ok) - before : 0;
    const u64 through = m.part * l.size;
    if (ok && size && through > (u64)before * NANO) target.intra = divide(through - (u64)before * NANO, size);
    if (target.intra > NANO) target.intra = NANO;
  }
  return goToTarget();
}

// ---- input ----

static int showTab(int t, int keepTabs) {
  if (t < 0 || t >= TABS || t == (int)tab) return 0;
  loadTab((enum Tab)t);
  if (keepTabs) sel = -1;
  return 1;
}

static int activate(int row) {
  if (row < 0 || row >= rowCount()) return 0;
  sel = row;
  if (screen == SHOW_ITEMS) {
    if (tab == BOOKMARKS) return goToMark(row);
    showText(row);
    return 1;
  }
  if (row < places) {
    sayWhy(goBack(row));
    loadPlaces();
    loadTab(tab);
    return 1;
  }
  listSel = row;
  if (tab == WORDS) showText(row - places);
  else openBook(row - places);
  return 1;
}

static int leave(void) {
  switch (screen) {
    case SHOW_LIST: dsn_exit(0); break;
    case SHOW_ITEMS:
      screen = SHOW_LIST;
      sel = listSel;
      return 1;
    case SHOW_TEXT:
      screen = tab == WORDS ? SHOW_LIST : SHOW_ITEMS;
      sel = tab == WORDS ? places + itemSel : itemSel;
      return 1;
  }
  return 0;
}

static int moveTo(int row) {
  row = iclamp(row, 0, imax(0, rowCount() - 1));
  if (row == sel) return 0;
  sel = row;
  return 1;
}
static int movePage(int dir) {
  if (screen == SHOW_TEXT) {
    if (textPage + dir >= 0 && textPage + dir < textPages) return textPage += dir, 1;
    if (itemSel + dir < 0 || itemSel + dir >= passages()->count) return 0;
    showText(itemSel + dir);
    return 1;
  }
  const int page = top / perPage + dir;
  return page < 0 || page * perPage >= rowCount() ? 0 : moveTo(page * perPage);
}

// In a list Up and Down step through the rows, by way of the tabs where there
// are some, and Left and Right turn pages, or tabs. Confirm on the tabs turns
// them too, for firmware that does not tell Left and Right from Up and Down.
// In a text both go through its pages, then to the next one.
static int navigate(int dir, int sideways) {
  const int first = screen == SHOW_LIST ? -1 : 0;
  if (screen == SHOW_TEXT) return movePage(dir);
  if (sel < 0 && sideways) return showTab((int)tab + dir, 1);
  if (sideways) return movePage(dir);
  const int count = rowCount() - first;
  if (count < 2) {
    if (screen != SHOW_LIST || sel < 0) return 0;
    sel = -1;  // nothing here, but there are the tabs
    return 1;
  }
  sel = (sel - first + dir + count) % count + first;
  return 1;
}

static int tap(int x, int y) {
  if (screen == SHOW_TEXT) return contains(goButton(), x, y) ? goToTarget() : 0;
  if (screen == SHOW_LIST)
    for (int t = 0; t < TABS; t++)
      if (contains(tabPill[t], x, y)) return showTab(t, 0);
  for (int k = 0; k < perPage && top + k < rowCount(); k++)
    if (contains(rowRect(k), x, y)) return activate(top + k);
  return 0;
}

int main(void) {
  loadKeys();
  openScreen();
  tabList.name = "tab";
  bookList.name = "book";
  loadPlaces();
  loadTab(HIGHLIGHTS);
  draw();
  for (;;) {
    const unsigned e = dsn_wait_event();
    int changed = 0;
    switch (DSN_EV_TYPE(e)) {
      case DSN_EV_BACK: changed = leave(); break;
      case DSN_EV_CONFIRM:
        changed = screen == SHOW_TEXT ? goToTarget() : sel < 0 ? showTab(((int)tab + 1) % TABS, 1) : activate(sel);
        break;
      case DSN_EV_TAP: changed = tap(DSN_EV_X(e), DSN_EV_Y(e)); break;
      case DSN_EV_PREV: changed = navigate(-1, isSideways(e)); break;
      case DSN_EV_NEXT: changed = navigate(1, isSideways(e)); break;
      case DSN_EV_SWIPE_UP: changed = movePage(1); break;
      case DSN_EV_SWIPE_DOWN: changed = movePage(-1); break;
      case DSN_EV_SWIPE_LEFT: changed = screen == SHOW_LIST && showTab((int)tab + 1, 0); break;
      case DSN_EV_SWIPE_RIGHT: changed = screen == SHOW_LIST ? showTab((int)tab - 1, 0) : leave(); break;
    }
    if (changed) draw();
  }
}
