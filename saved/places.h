// Opening a book at a passage, and going back to the page it was open at. Part
// of saved.c.
//
// dsn_open_book() takes no place: the reader opens a book where its own
// progress.bin says. So that is written first, as the reader writes it, with
// the passage's place in the text of its chapter. The page that was there is
// kept in this app's folder (places.bin) and offered at the top of the list
// until it is used or the book has been read past it.
#include "book.h"

#define PLACES_MAX 3
#define NOWHERE 0xffffffffu
struct Saved {
  unsigned book;          // hash of its path
  unsigned short target;  // the chapter it was sent to
  unsigned char len, bytes[10];  // progress.bin as it was
  char cache[64], path[DSN_BOOK_PATH_MAX + 1], title[64];
};
static struct Saved place[PLACES_MAX];  // the oldest first
static int places;

// Where to go: a chapter, and in it the count of visible characters before the
// passage, or a page of so many, or a part in billionths.
struct Target {
  unsigned chapter, offset, page, pages;
  u64 intra;
};

static int placesPath(char *path, int cap) { return dsn_config_path("places.bin", path, cap); }
static int savePlaces(void) {
  char path[160];
  const int n = placesPath(path, sizeof path);
  if (n <= 0) return 0;
  if (!places) return dsn_fs_delete(path, n), 1;
  return dsn_fs_write(path, n, place, places * (int)sizeof place[0]) >= 0;
}
static void dropPlace(int i) {
  for (places--; i < places; i++) place[i] = place[i + 1];
}

static int readProgress(const char *cache, unsigned char *out) {
  char path[96];
  const int n = putText(path, putText(path, 0, sizeof path, cache), sizeof path, "/progress.bin");
  const int got = dsn_fs_read(path, n, out, 10);
  return got == 4 || got == 6 || got == 10 ? got : 0;
}
static int writeProgress(const char *cache, const unsigned char *bytes, int len) {
  char path[96];
  const int n = putText(path, putText(path, 0, sizeof path, cache), sizeof path, "/progress.bin");
  return dsn_fs_write(path, n, bytes, len) >= 0;
}
static int isAfter(const unsigned char *a, int an, const unsigned char *b, int bn) {
  if (le16(a) != le16(b)) return le16(a) > le16(b);
  return an == 10 && bn == 10 ? le32(a + 6) > le32(b + 6) : le16(a + 2) > le16(b + 2);
}

// The kept pages, without those that were since read past.
static void loadPlaces(void) {
  char path[160];
  const int n = placesPath(path, sizeof path);
  const int got = n > 0 ? dsn_fs_read(path, n, place, sizeof place) : 0;
  places = got > 0 && got % (int)sizeof place[0] == 0 ? got / (int)sizeof place[0] : 0;
  int changed = 0;
  for (int i = places - 1; i >= 0; i--) {
    struct Saved *const p = &place[i];
    unsigned char now[10];
    p->cache[sizeof p->cache - 1] = p->path[DSN_BOOK_PATH_MAX] = p->title[sizeof p->title - 1] = 0;
    const int len = readProgress(p->cache, now);
    if (len && fileExists(p->path, slen(p->path)) &&
        (le16(now) == p->target || !isAfter(now, len, p->bytes, p->len)))
      continue;
    dropPlace(i);
    changed = 1;
  }
  if (changed) savePlaces();
}

// Keeps the page the book is open at, unless one is kept already: looking at
// several passages in a row still goes back to where the reading was.
static int keepPlace(const char *path, int pathLen, const char *title, const char *cache, const unsigned char *bytes, int len,
                     unsigned target) {
  const unsigned book = pathHash(path, pathLen);
  for (int i = 0; i < places; i++)
    if (place[i].book == book) {
      place[i].target = (unsigned short)target;
      return savePlaces();
    }
  if (places == PLACES_MAX) dropPlace(0);
  struct Saved *const p = &place[places++];
  for (int i = 0; i < (int)sizeof *p; i++) ((char *)p)[i] = 0;
  p->book = book;
  p->target = (unsigned short)target;
  p->len = (unsigned char)len;
  for (int i = 0; i < len; i++) p->bytes[i] = bytes[i];
  putText(p->cache, 0, sizeof p->cache, cache);
  copyText(p->path, sizeof p->path, path, pathLen);
  copyText(p->title, sizeof p->title, title, slen(title));
  return savePlaces();
}

enum { OPEN_FAILED, OPEN_MISSING };
// Opens the book, at the target when the reader has it laid out already (one
// never opened has no progress to change). Returns only when it could not.
static int openAt(const char *path, int pathLen, const char *title, const struct Target *t, char *list, int listCap) {
  if (!fileExists(path, pathLen)) return OPEN_MISSING;
  static struct Layout l;
  unsigned char was[10];
  const int known = loadLayout(path, &l, list, listCap), len = known ? readProgress(l.cache, was) : 0;
  if (len && t->chapter < l.chapters && keepPlace(path, pathLen, title, l.cache, was, len, t->chapter)) {
    if (t->offset != NOWHERE || t->pages) {
      // The chapter's laid-out pages go: with them there the reader takes the
      // page number as it is, without them it looks the text's place up.
      char file[96];
      int n = putText(file, putText(file, 0, sizeof file, l.cache), sizeof file, "/sections/");
      n = putUint(file, n, sizeof file, t->chapter);
      dsn_fs_delete(file, putText(file, n, sizeof file, ".bin"));
      const unsigned part[3] = {t->chapter, t->page, t->pages};
      unsigned char b[10];
      for (int i = 0; i < 3; i++) b[2 * i] = (unsigned char)part[i], b[2 * i + 1] = (unsigned char)(part[i] >> 8);
      for (int i = 0; i < 4; i++) b[6 + i] = (unsigned char)(t->offset >> 8 * i);
      writeProgress(l.cache, b, t->offset != NOWHERE ? 10 : 6);
    } else {
      struct Place from, to = {1, t->chapter, t->intra, 0, 0};
      loadPlace(&l, &from);
      savePlace(&l, &from, &to);
    }
  }
  dsn_open_book(path, pathLen);
  return OPEN_FAILED;
}

static int goBack(int i) {
  const struct Saved *const p = &place[i];
  const int len = copyText(bookPath, sizeof bookPath, p->path, slen(p->path));
  if (!fileExists(bookPath, len)) return OPEN_MISSING;
  if (!writeProgress(p->cache, p->bytes, p->len)) return OPEN_FAILED;
  dropPlace(i);
  savePlaces();
  dsn_open_book(bookPath, len);
  return OPEN_FAILED;
}
