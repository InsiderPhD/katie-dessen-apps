// A sorted list of any length, in pages on the card. An app has 64 KB for
// everything, so only one page of a list is in memory; the others are files in
// the app's folder (cache-<name>-<page>), read when a row on them is asked for.
// A list that fits on one page is never written.
//
// To make one: startList, addRow for each row in any order, finishList. Rows
// collect in `work`. When that is full it is sorted and written as a run
// (cache-run-<n>), and finishList merges the runs, holding a little of each.
#pragma once
#include "book.h"

struct Row {  // what is in it is the app's to say
  unsigned at, key;
  unsigned short chapter, page;
};
#define PAGE_ROWS 96
#define RUN_ROWS 512  // of work
#define RUNS_MAX 128  // so 65,536 rows at most: any after those are left out

struct List {
  const char *name;
  int count, page;  // the page that is in memory
  struct Row row[PAGE_ROWS];
};
typedef int (*Order)(const struct Row *a, const struct Row *b);  // whether a is before b

static struct {
  struct Row *work;
  Order order;
  int n, runs, last;         // rows in work, runs written, rows in the last of them
  int failed;                // a file could not be written or read
  unsigned short at[RUNS_MAX];  // merging: the next row of each run
} making;

static int pageFile(const char *name, int k, char *path, int cap) {
  char file[24];
  putUint(file, putText(file, putText(file, 0, sizeof file, name), sizeof file, "-"), sizeof file, (unsigned)k);
  return dsn_cache_path(file, path, cap);
}
static void writeRows(const char *name, int k, const struct Row *rows, int count) {
  char path[160];
  const int n = pageFile(name, k, path, sizeof path);
  if (n <= 0 || dsn_fs_write(path, n, rows, count * (int)sizeof *rows) < 0) making.failed = 1;
}
static int readRows(const char *name, int k, int first, struct Row *rows, int count) {
  char path[160];
  const int n = pageFile(name, k, path, sizeof path), size = count * (int)sizeof *rows;
  return n > 0 && dsn_fs_read_at(path, n, (unsigned)first * sizeof *rows, rows, size) == size;
}

// A row; one that cannot be read has no place in any file. Valid until the
// next call on the same list.
static const struct Row *rowAt(struct List *l, int i) {
  static const struct Row none = {0xffffffffu, 0xffffffffu, 0xffff, 0xffff};
  if (i < 0 || i >= l->count) return &none;
  const int page = i / PAGE_ROWS;
  if (page != l->page) {
    l->page = -1;
    if (!readRows(l->name, page, 0, l->row, imin(PAGE_ROWS, l->count - page * PAGE_ROWS))) return &none;
    l->page = page;
  }
  return &l->row[i % PAGE_ROWS];
}

static void sortRows(struct Row *rows, int n, Order order) {
  int gap = 1;
  while (gap < n / 3) gap = gap * 3 + 1;
  for (; gap > 0; gap /= 3)
    for (int i = gap; i < n; i++) {
      const struct Row t = rows[i];
      int j = i;
      for (; j >= gap && order(&t, &rows[j - gap]); j -= gap) rows[j] = rows[j - gap];
      rows[j] = t;
    }
}

static void startList(struct Row *work, Order order) {
  making.work = work;
  making.order = order;
  making.n = making.runs = making.failed = 0;
}
static void saveRun(void) {
  sortRows(making.work, making.n, making.order);
  writeRows("run", making.runs++, making.work, making.last = making.n);
  making.n = 0;
}
static void addRow(struct Row row) {
  if (making.n == RUN_ROWS) {
    if (making.runs == RUNS_MAX - 1) return;  // the last run is the one in work
    saveRun();
  }
  making.work[making.n++] = row;
}

static void appendRow(struct List *l, const struct Row *row) {
  if (l->count && l->count % PAGE_ROWS == 0) writeRows(l->name, l->count / PAGE_ROWS - 1, l->row, PAGE_ROWS);
  l->row[l->count++ % PAGE_ROWS] = *row;
}

// The runs into the list, in order; with `unique`, one row of each key: the first.
static void mergeRuns(struct List *l, int unique) {
  if (making.n) saveRun();
  const int runs = making.runs, part = RUN_ROWS / runs;  // of work, for each run
  unsigned lastKey = 0;
  for (int r = 0; r < runs; r++) {
    making.at[r] = 0;
    if (!readRows("run", r, 0, making.work + r * part, imin(part, r == runs - 1 ? making.last : RUN_ROWS))) making.failed = 1;
  }
  while (!making.failed) {
    int best = -1;
    for (int r = 0; r < runs; r++) {
      if (making.at[r] == (r == runs - 1 ? making.last : RUN_ROWS)) continue;
      if (best < 0 || making.order(&making.work[r * part + making.at[r] % part], &making.work[best * part + making.at[best] % part]))
        best = r;
    }
    if (best < 0) break;
    const struct Row row = making.work[best * part + making.at[best] % part];
    if (!unique || !l->count || row.key != lastKey) appendRow(l, &row);
    lastKey = row.key;
    const int at = ++making.at[best], left = (best == runs - 1 ? making.last : RUN_ROWS) - at;
    if (left && at % part == 0 && !readRows("run", best, at, making.work + best * part, imin(part, left))) making.failed = 1;
  }
  for (int r = 0; r < runs; r++) {
    char path[160];
    const int n = pageFile("run", r, path, sizeof path);
    if (n > 0) dsn_fs_delete(path, n);
  }
  making.runs = 0;
}

static void endList(struct List *l) {
  if (l->count > PAGE_ROWS) writeRows(l->name, (l->count - 1) / PAGE_ROWS, l->row, (l->count - 1) % PAGE_ROWS + 1);
  l->page = (l->count - 1) / PAGE_ROWS;
  if (making.failed) l->count = 0;
}
// 0 when the card would not take it: the list is empty then.
static int finishList(struct List *l) {
  l->count = 0;
  if (making.runs) {
    mergeRuns(l, 0);
  } else {
    sortRows(making.work, making.n, making.order);
    for (int i = 0; i < making.n; i++) appendRow(l, &making.work[i]);
  }
  endList(l);
  return !making.failed;
}

// Before finishList: of the rows with the same key only the first in this
// order stays, and the list gets another. The order must sort by key first.
// The list is where they wait when they do not fit in work.
static void oneOfEach(struct List *l, Order order) {
  if (!making.runs) {
    int kept = 0;
    sortRows(making.work, making.n, making.order);
    for (int i = 0; i < making.n; i++)
      if (!kept || making.work[i].key != making.work[kept - 1].key) making.work[kept++] = making.work[i];
    making.n = kept;
    making.order = order;
    return;
  }
  l->count = 0;
  mergeRuns(l, 1);
  endList(l);
  const int failed = making.failed;
  startList(making.work, order);
  for (int i = 0; i < l->count; i++) addRow(*rowAt(l, i));
  making.failed |= failed;
}
