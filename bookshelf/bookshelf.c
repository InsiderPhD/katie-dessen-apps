// Bookshelf: a dessen home launcher, ported from KatiePoint's built-in
// Bookshelf theme (src/components/themes/bookshelf/BookshelfTheme.cpp).
//
// Top to bottom:
//   [ cover ]  Continue Reading / Start Reading      the "hero" card: the
//   [       ]  Title, author                         focused book, large
//   [       ]  progress                              ======================
//   Recent Books
//   |#| [cover] /#/ [===] [cover] |#|                books on a drawn shelf:
//               [=====]                              face-out, spine-out,
//   ==================================               leaning, or lying in a stack
//   [ Library ] [ Files ]
//   [ OPDS    ] [ Plugins ]                          the home menu as a grid
//   [ Transfer] [ Settings ]
//
// Moving along the shelf changes what the card previews; the card opens the
// book it shows. Each book's pose comes from a hash of its path, so it keeps
// it between visits. Covers need a PSRAM board (dsn_book_cover answers
// DSN_ERR_UNAVAILABLE elsewhere); there a face-out book stands spine-out
// instead, and the other poses need no cover.
//
// Differences from the firmware theme, all forced by the app API:
//  - No description blurb: the firmware keeps it under a std::hash-named cache
//    folder an app cannot locate.
//  - No pinned-book ribbon: the shelf rows do not say which books are pinned.
//  - English labels only.
//  - The menu is the firmware's open_home() destinations (Library, Files, OPDS,
//    Plugins, Transfer, Settings) instead of the fork's Statistics/Clippings.
#include "launcher.h"

// ---- layout constants (pixel values from BookshelfTheme.cpp) ----

#define CONTENT_INSET 20
#define TOP_INSET 12

#define MAX_HERO_COVER_H 340
#define MIN_HERO_COVER_H 90
#define HERO_TEXT_GAP 16
#define HERO_LABEL_GAP 8
#define HERO_TITLE_MAX_LINES 4
#define HERO_AUTHOR_MAX_LINES 2
#define PROGRESS_BAR_H 6
#define PROGRESS_TEXT_GAP 6

#define SECTION_TOP_GAP 18
#define SECTION_LABEL_GAP 8
#define BOOK_GAP 8
#define MAX_SHELF_COVER_H 108
#define MIN_SHELF_COVER_H 48
#define PLANK_EDGE_H 3
#define PLANK_FACE_H 9
#define PLANK_H (PLANK_EDGE_H + PLANK_FACE_H)
#define PLANK_OVERHANG 6
#define SHELF_GRID_GAP 16
#define SELECT_OUTSET 3
#define CARET_H 6

#define SPINE_W 30
#define SPINE_TEXT_PAD 3
#define SPINE_BAND_INSET 7

#define FLAT_BAND_INSET 6
#define FLAT_MAX_LEVELS 3

#define GRID_CELL_H 52
#define GRID_GAP 8
#define GRID_BOTTOM_GAP 10
#define GRID_RADIUS 10
#define GRID_ICON_PAD 14

#define MAX_SLOTS DSN_SHELF_PAGE_MAX  // books asked for; as many as fit are shown
#define MAX_FACE_OUT 5                 // covers on the shelf at most (one buffer each)

// ---- books ----

static char shelfText[MAX_SLOTS * DSN_SHELF_RECORD_MAX + 1];
static struct Book books[MAX_SLOTS];
static int bookCount;

// How each shown book stands.
enum { POSE_COVER, POSE_SPINE, POSE_FLAT, POSE_LEAN };
static unsigned char pose[MAX_SLOTS];
static signed char coverBuf[MAX_SLOTS];        // POSE_COVER: its shelfCovers slot
static unsigned char stackLevel[MAX_SLOTS];    // POSE_FLAT: 0 = bottom of its stack
static signed char stackBase[MAX_SLOTS];       // POSE_FLAT: index of the bottom book
static unsigned char leanAngle[MAX_SLOTS];     // POSE_LEAN: index into LEAN_SIN/LEAN_COS

// Lean angles of 14, 20 and 26 degrees, as sin and cos scaled by 1024.
static const int LEAN_SIN[3] = {248, 350, 449};
static const int LEAN_COS[3] = {994, 962, 920};

// Covers: {u16 w, u16 h} then MSB-first 1-bit rows, set bit = ink.
// Hero: room for a 3:4 cover at full height (255x340 -> 32 * 340 + 4 bytes).
// Shelf: room for a square one (108x108). A wider cover is fetched shorter
// (fetchCover) and scaled back up into its box. Static, not stack: the app's
// whole memory is one 64 KB block and the stack is a slice of it.
#define HERO_COVER_MAX (4 + ((MAX_HERO_COVER_H * 3 / 4 + 7) / 8) * MAX_HERO_COVER_H)
#define SHELF_COVER_MAX (4 + ((MAX_SHELF_COVER_H + 7) / 8) * MAX_SHELF_COVER_H)
static unsigned char heroCover[HERO_COVER_MAX];
static int heroCoverLen, heroCoverFor = -1;  // book index it holds
static unsigned char shelfCovers[MAX_FACE_OUT][SHELF_COVER_MAX];
static int shelfCoverLen[MAX_FACE_OUT];
static int coversTried;  // shelf covers asked for once (0 = not yet)
static int coversAvailable = 1;

// ---- screen geometry ----

struct Pt {
  int x, y;
};

static int W, H, hintH;
static int smallLh, bodyLh;

struct Layout {
  int left, right;
  struct Rect heroCover;  // box; artwork is fitted inside
  int heroTextX, heroTextW, heroBottom, showHero;
  int sectionLabelY, plankY;
  int slotCount, shelfCoverMaxW, shelfCoverMaxH;
  int flatH, flatW, flatLevels, leanLen;
  // grid
  int gridLeft, gridTop, gridCols, gridRows, gridCellW;
};
static struct Layout L;

// What draw() painted, for taps and up/down navigation.
static struct Rect drawnArt[MAX_SLOTS];   // each book's bounding box as painted
static struct Rect drawnSlot[MAX_SLOTS];  // hit area
static struct Pt leanCorner[MAX_SLOTS][4];  // POSE_LEAN: the rotated outline
static struct Rect drawnHero;

// Selection: 0..slotCount-1 are books, slotCount.. are grid cells.
static int sel, focused;

// ---- loading ----

static void loadShelf(void) { bookCount = loadBooks(0, MAX_SLOTS, shelfText, sizeof shelfText, books); }

// Fetch every cover the current frame could show. Returns 1 if anything new
// arrived (the caller redraws once, not once per cover: each redraw is a
// panel refresh).
static int loadCovers(void) {
  if (!coversAvailable) return 0;
  int changed = 0;
  if (!coversTried) {
    coversTried = 1;
    for (int i = 0; i < L.slotCount; i++) {
      if (pose[i] != POSE_COVER) continue;
      const int k = coverBuf[i];
      shelfCoverLen[k] = 0;
      const int n = fetchCover(books[i].path, books[i].pathLen, L.shelfCoverMaxH, shelfCovers[k], SHELF_COVER_MAX);
      if (n == DSN_ERR_UNAVAILABLE) {
        coversAvailable = 0;
        return changed;
      }
      if (n > 4) {
        shelfCoverLen[k] = n;
        changed = 1;
      }
    }
  }
  if (L.showHero && L.slotCount > 0 && heroCoverFor != focused) {
    heroCoverFor = focused;
    heroCoverLen = 0;
    const int n = fetchCover(books[focused].path, books[focused].pathLen, L.heroCover.h, heroCover, HERO_COVER_MAX);
    if (n == DSN_ERR_UNAVAILABLE) {
      coversAvailable = 0;
      return changed;
    }
    if (n > 4) heroCoverLen = n;
    changed = 1;
  }
  return changed;
}

// ---- layout ----

static void computeLayout(void) {
  L.left = CONTENT_INSET;
  L.right = W - CONTENT_INSET;
  const int contentW = imax(1, L.right - L.left);

  // Grid: two columns of three in portrait, one row of six in landscape where
  // a second row would leave no height for the card.
  L.gridCols = W > H ? 6 : 2;
  L.gridRows = HOME_ITEMS / L.gridCols;
  L.gridLeft = L.left;
  L.gridCellW = imax(1, (contentW - (L.gridCols - 1) * GRID_GAP) / L.gridCols);
  const int gridH = L.gridRows * GRID_CELL_H + (L.gridRows - 1) * GRID_GAP;
  L.gridTop = H - hintH - GRID_BOTTOM_GAP - gridH;

  // Shelf: a cover's box is sized as if five covers and a spine stood there,
  // so a cover keeps its size however the rest of the shelf stands.
  L.shelfCoverMaxW = imax(1, (contentW - (SPINE_W + BOOK_GAP)) / MAX_FACE_OUT - BOOK_GAP);
  const int contentTop = TOP_INSET;
  const int available = L.gridTop - SHELF_GRID_GAP - contentTop;
  L.shelfCoverMaxH = iclamp(imin(MAX_SHELF_COVER_H, available / 3), MIN_SHELF_COVER_H, MAX_SHELF_COVER_H);
  L.plankY = L.gridTop - SHELF_GRID_GAP - PLANK_H;
  L.sectionLabelY = L.plankY - L.shelfCoverMaxH - SECTION_LABEL_GAP - smallLh;

  // A lying book is one line of title thick; its length is a book's height
  // seen from the side, kept short enough to leave room on the shelf.
  L.flatH = imax(smallLh + 6, 20);
  L.flatLevels = iclamp(L.shelfCoverMaxH / L.flatH, 1, FLAT_MAX_LEVELS);
  L.flatW = imin(L.shelfCoverMaxH * 3 / 4, L.shelfCoverMaxW + 16);
  // A leaning book is a spine whose highest corner reaches the shelf height
  // at the steepest angle used.
  L.leanLen = (L.shelfCoverMaxH * 1024 - SPINE_W * LEAN_SIN[2]) / LEAN_COS[0];

  // The card gets what is left; a short screen drops it before it would
  // overlap the shelf.
  const int heroBottom = L.sectionLabelY - SECTION_TOP_GAP;
  const int heroH = imin(MAX_HERO_COVER_H, heroBottom - contentTop);
  L.showHero = heroH >= MIN_HERO_COVER_H;
  const int heroW = imax(1, heroH * 2 / 3);
  L.heroCover = (struct Rect){L.left, contentTop, heroW, imax(0, heroH)};
  L.heroTextX = L.left + heroW + HERO_TEXT_GAP;
  L.heroTextW = imax(1, L.right - L.heroTextX);
  L.heroBottom = imax(L.heroCover.y + L.heroCover.h, heroBottom);
}

static int poseFor(const struct Book *b) {
  switch ((b->hash >> 4) % 10u) {
    case 0: case 1: case 2: case 3: return POSE_COVER;
    case 4: case 5: return POSE_SPINE;
    case 6: case 7: return POSE_FLAT;
    default: return POSE_LEAN;
  }
}

// The horizontal room a leaning book takes beyond the book it leans on, at
// the most: when its top corner rests against a neighbour taller than it.
static int leanAdvance(int angle) { return (L.leanLen * LEAN_SIN[angle] + SPINE_W * LEAN_COS[angle]) / 1024; }

// Decides every book's pose and how many fit. Run before the covers load
// (which only face-out books ask for) and again never: poses do not depend
// on what the covers turn out to be.
static void layoutShelf(void) {
  int x = L.left + BOOK_GAP / 2, covers = 0, level = 0;  // level: books in the open stack
  L.slotCount = 0;
  for (int i = 0; i < bookCount; i++) {
    int p = poseFor(&books[i]);
    if (p == POSE_COVER && covers >= MAX_FACE_OUT) p = POSE_SPINE;
    // A book leans on a standing book before it: a low stack or another
    // leaning book would not hold it up.
    if (p == POSE_LEAN && (i == 0 || (pose[i - 1] != POSE_COVER && pose[i - 1] != POSE_SPINE))) p = POSE_SPINE;
    const int joins = p == POSE_FLAT && i > 0 && pose[i - 1] == POSE_FLAT && level < L.flatLevels;
    int w = 0;
    if (!joins) {
      w = p == POSE_COVER ? L.shelfCoverMaxW : p == POSE_SPINE ? SPINE_W : p == POSE_FLAT ? L.flatW : 0;
      w += BOOK_GAP;
    }
    if (p == POSE_LEAN) {
      leanAngle[i] = (unsigned char)((books[i].hash >> 12) % 3u);
      // It starts at the leaned-on book's edge, in the gap already counted
      // after that book, and the next book's gap follows it.
      w = leanAdvance(leanAngle[i]) + 1;
    }
    if (w && x + w - BOOK_GAP > L.right) break;  // the shelf is full
    x += w;
    pose[i] = (unsigned char)p;
    coverBuf[i] = p == POSE_COVER ? (signed char)covers++ : -1;
    if (p == POSE_FLAT) {
      level = joins ? level + 1 : 1;
      stackLevel[i] = (unsigned char)(level - 1);
      stackBase[i] = (signed char)(joins ? stackBase[i - 1] : i);
    } else {
      level = 0;
    }
    L.slotCount = i + 1;
  }
}

static struct Rect gridCell(int cell) {
  const int col = cell % L.gridCols, row = cell / L.gridCols;
  return (struct Rect){L.gridLeft + col * (L.gridCellW + GRID_GAP), L.gridTop + row * (GRID_CELL_H + GRID_GAP),
                       L.gridCellW, GRID_CELL_H};
}

// ---- drawing ----

static int isDark(const struct Book *b) { return (b->hash >> 8) & 1u; }

// Stands a book spine-out: dark or light by hash, a tooled band near each
// end, and the title running up the spine.
static void drawSpine(const struct Book *b, struct Rect r) {
  const int dark = isDark(b);
  if (dark) dsn_fill_round(r.x, r.y, r.w, r.h, DSN_BLACK, 2, DSN_CORNERS_ALL);
  else dsn_stroke(r.x, r.y, r.w, r.h, DSN_BLACK, 1, 2, DSN_CORNERS_ALL);
  const int ink = dark ? DSN_WHITE : DSN_BLACK;
  dsn_line(r.x + 3, r.y + SPINE_BAND_INSET, r.x + r.w - 4, r.y + SPINE_BAND_INSET, 1, ink);
  dsn_line(r.x + 3, r.y + r.h - 1 - SPINE_BAND_INSET, r.x + r.w - 4, r.y + r.h - 1 - SPINE_BAND_INSET, 1, ink);
  const int runY = r.y + SPINE_BAND_INSET + SPINE_TEXT_PAD;
  const int runH = r.h - 2 * (SPINE_BAND_INSET + SPINE_TEXT_PAD);
  if (runH <= 0) return;
  // Reads bottom-to-top: CW90 is the one rotation the device renderer draws
  // (drawTextRotated90CW, as in the firmware theme); CCW90 would come out flat.
  dsn_text_box(r.x, runY, r.w, runH, b->title, b->titleLen, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1,
               DSN_TEXT_BOLD | DSN_TEXT_ROT_CW90 | (dark ? DSN_TEXT_INVERTED : 0));
}

// A book lying on its side, spine to the reader: the title reads across it.
static void drawFlat(const struct Book *b, struct Rect r) {
  const int dark = isDark(b);
  if (dark) dsn_fill_round(r.x, r.y, r.w, r.h, DSN_BLACK, 2, DSN_CORNERS_ALL);
  else {
    dsn_fill(r.x, r.y, r.w, r.h, DSN_WHITE);
    dsn_stroke(r.x, r.y, r.w, r.h, DSN_BLACK, 1, 2, DSN_CORNERS_ALL);
  }
  const int ink = dark ? DSN_WHITE : DSN_BLACK;
  dsn_line(r.x + FLAT_BAND_INSET, r.y + 3, r.x + FLAT_BAND_INSET, r.y + r.h - 4, 1, ink);
  dsn_line(r.x + r.w - 1 - FLAT_BAND_INSET, r.y + 3, r.x + r.w - 1 - FLAT_BAND_INSET, r.y + r.h - 4, 1, ink);
  const int tx = r.x + FLAT_BAND_INSET + 4, tw = r.w - 2 * (FLAT_BAND_INSET + 4);
  if (tw > 0)
    dsn_text_box(tx, r.y + (r.h - smallLh) / 2, tw, smallLh, b->title, b->titleLen, DSN_FONT_SMALL, DSN_ALIGN_CENTER,
                 1, DSN_TEXT_BOLD | (dark ? DSN_TEXT_INVERTED : 0));
}

// p + (along * u + across * v) / 1024, for a lean's unit vectors in Q10.
static struct Pt offset(struct Pt p, int ux, int uy, int vx, int vy, int along, int across) {
  return (struct Pt){p.x + (along * ux + across * vx) / 1024, p.y + (along * uy + across * vy) / 1024};
}

// A leaning spine's title. The API turns text only by 90 degrees, so the
// upright title is drawn through a stack of full-width clips, each one pixel
// further left than the one below: a shear along the slant. At this size it
// reads better than a true rotation, which breaks the letters up, and it takes
// one draw per pixel of lean. p0: the book's bottom-left corner; sn, cs: Q10.
static void drawSlantedTitle(const struct Book *b, struct Pt p0, int sn, int cs, int len, int ink) {
  const int pad = SPINE_BAND_INSET + SPINE_TEXT_PAD + 2;  // + 2: the bands slope, the box does not
  // The run's two ends on the spine's centre line.
  const struct Pt low = offset(p0, -sn, -cs, cs, -sn, pad, SPINE_W / 2);
  const int runH = (len - 2 * pad) * cs / 1024, top = low.y - runH;
  if (runH <= 0) return;
  for (int y = low.y; y > top;) {
    const int shift = (low.y - y) * sn / cs;
    int y0 = y;  // the rows above y that share its shift
    while (y0 > top && (low.y - y0) * sn / cs == shift) y0--;
    const int x = low.x - shift - SPINE_W / 2;
    dsn_set_clip(x, y0, SPINE_W, y - y0);
    dsn_text_box(x, top, SPINE_W, runH, b->title, b->titleLen, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1,
                 DSN_TEXT_BOLD | DSN_TEXT_ROT_CW90 | (ink == DSN_WHITE ? DSN_TEXT_INVERTED : 0));
    y = y0;
  }
  dsn_set_clip(0, 0, -1, -1);
}

// A spine tipped over to the left until it rests on the book before it, drawn
// as a rotated rectangle from two triangles, its bands and its title.
// prevRight/prevTop: the leaned-on book's right edge and top. Returns the new
// right edge.
static int drawLean(int i, int prevRight, int prevTop) {
  const struct Book *b = &books[i];
  const int s = LEAN_SIN[leanAngle[i]], c = LEAN_COS[leanAngle[i]];
  const int len = L.leanLen, t = SPINE_W;
  // Along the book (up, leaning left) and across it (to the right), Q10.
  const int ux = -s, uy = -c, vx = c, vy = -s;
  // Its left edge touches the neighbour's top corner, or its own top corner
  // touches the neighbour's side when the neighbour is the taller.
  const int prevH = L.plankY - prevTop;
  const int reach = prevH * 1024 >= len * c ? len * s / 1024 : prevH * s / c;
  const struct Pt p0 = {prevRight + reach + 1, L.plankY};
  struct Pt *k = leanCorner[i];
  k[0] = p0;
  k[1] = offset(p0, ux, uy, vx, vy, 0, t);
  k[2] = offset(p0, ux, uy, vx, vy, len, t);
  k[3] = offset(p0, ux, uy, vx, vy, len, 0);
  const int dark = isDark(b);
  const int fill = dark ? DSN_BLACK : DSN_WHITE;
  dsn_triangle(k[0].x, k[0].y, k[1].x, k[1].y, k[2].x, k[2].y, fill);
  dsn_triangle(k[0].x, k[0].y, k[2].x, k[2].y, k[3].x, k[3].y, fill);
  if (!dark)
    for (int e = 0; e < 4; e++) dsn_line(k[e].x, k[e].y, k[(e + 1) % 4].x, k[(e + 1) % 4].y, 1, DSN_BLACK);
  const int ink = dark ? DSN_WHITE : DSN_BLACK;
  for (int band = 0; band < 2; band++) {
    const int along = band ? len - SPINE_BAND_INSET : SPINE_BAND_INSET;
    const struct Pt a = offset(p0, ux, uy, vx, vy, along, 3), z = offset(p0, ux, uy, vx, vy, along, t - 4);
    dsn_line(a.x, a.y, z.x, z.y, 1, ink);
  }
  drawSlantedTitle(b, p0, s, c, len, ink);
  const int left = k[3].x, top = imin(k[2].y, k[3].y), right = k[1].x;
  drawnArt[i] = (struct Rect){left, top, right - left, L.plankY - top};
  return right;
}

static void drawPlank(void) {
  const int x = imax(0, L.left - PLANK_OVERHANG);
  const int w = imin(W, L.right + PLANK_OVERHANG) - x;
  dsn_fill(x, L.plankY, w, PLANK_EDGE_H, DSN_BLACK);
  dsn_fill(x, L.plankY + PLANK_EDGE_H, w, PLANK_FACE_H, DSN_LIGHT_GRAY);
  dsn_line(x, L.plankY + PLANK_H - 1, x + w - 1, L.plankY + PLANK_H - 1, 1, DSN_BLACK);
}

static void drawShelf(void) {
  static const char label[] = "Recent Books";
  dsn_text_box(L.left, L.sectionLabelY, L.right - L.left, smallLh, label, sizeof label - 1, DSN_FONT_SMALL,
               DSN_ALIGN_LEFT, 1, DSN_TEXT_BOLD);
  // Books pack from the left like a real shelf; layoutShelf already made sure
  // the row fits.
  int x = L.left + BOOK_GAP / 2;
  int prevRight = x, prevTop = L.plankY, stackX = x;
  for (int i = 0; i < L.slotCount; i++) {
    const struct Book *b = &books[i];
    struct Rect drawn;
    switch (pose[i]) {
      case POSE_COVER:
        if (shelfCoverLen[coverBuf[i]] > 4) {
          const struct Rect box = {x, L.plankY - L.shelfCoverMaxH, L.shelfCoverMaxW, L.shelfCoverMaxH};
          drawn = drawCover(shelfCovers[coverBuf[i]], shelfCoverLen[coverBuf[i]], box, 1, 0);
          break;
        }
        __attribute__((fallthrough));  // no cover, so it stands spine-out
      case POSE_SPINE:
        drawn = (struct Rect){x, L.plankY - L.shelfCoverMaxH, SPINE_W, L.shelfCoverMaxH};
        drawSpine(b, drawn);
        break;
      case POSE_FLAT: {
        if (stackLevel[i] == 0) stackX = x;
        // Each book a little shorter or longer and nudged sideways, so the
        // stack looks piled by hand rather than machined.
        const int trim = (int)((b->hash >> 12) % 3u) * 6;
        const int nudge = (int)((b->hash >> 16) % 3u) * trim / 4;
        drawn = (struct Rect){stackX + nudge, L.plankY - (stackLevel[i] + 1) * L.flatH, L.flatW - trim, L.flatH};
        drawFlat(b, drawn);
        break;
      }
      default: {  // POSE_LEAN
        const int right = drawLean(i, prevRight, prevTop);
        drawnSlot[i] = (struct Rect){drawnArt[i].x, drawnArt[i].y, drawnArt[i].w + BOOK_GAP / 2, drawnArt[i].h};
        prevRight = right;
        prevTop = drawnArt[i].y;
        x = right + BOOK_GAP;
        continue;
      }
    }
    drawnArt[i] = drawn;
    if (pose[i] == POSE_FLAT) {
      // A lying book's hit area is itself; the stack's footprint is flatW.
      drawnSlot[i] = (struct Rect){stackX - BOOK_GAP / 2, drawn.y, L.flatW + BOOK_GAP, drawn.h};
      const int topOfStack = i + 1 >= L.slotCount || pose[i + 1] != POSE_FLAT || stackBase[i + 1] != stackBase[i];
      prevRight = stackX + L.flatW;
      prevTop = drawn.y;
      if (topOfStack) x = stackX + L.flatW + BOOK_GAP;
    } else {
      drawnSlot[i] = (struct Rect){drawn.x - BOOK_GAP / 2, L.plankY - L.shelfCoverMaxH, drawn.w + BOOK_GAP,
                                   L.shelfCoverMaxH};
      prevRight = drawn.x + drawn.w;
      prevTop = drawn.y;
      x += drawn.w + BOOK_GAP;
    }
  }
  drawPlank();
}

// Outline around the book plus a caret on the plank front, so the selection
// reads even on a mostly black cover.
static void drawShelfSelection(int i) {
  const struct Rect a = drawnArt[i];
  if (pose[i] == POSE_LEAN) {
    // The outline follows the slant: each corner pushed out along both axes.
    const int s = LEAN_SIN[leanAngle[i]], c = LEAN_COS[leanAngle[i]];
    const int ux = -s, uy = -c, vx = c, vy = -s, o = SELECT_OUTSET * 1024;
    struct Pt q[4];
    const int du[4] = {-1, -1, 1, 1}, dv[4] = {-1, 1, 1, -1};
    for (int k = 0; k < 4; k++)
      q[k] = (struct Pt){leanCorner[i][k].x + (du[k] * o / 1024 * ux + dv[k] * o / 1024 * vx) / 1024,
                         leanCorner[i][k].y + (du[k] * o / 1024 * uy + dv[k] * o / 1024 * vy) / 1024};
    for (int k = 0; k < 4; k++) dsn_line(q[k].x, q[k].y, q[(k + 1) % 4].x, q[(k + 1) % 4].y, 2, DSN_BLACK);
  } else {
    dsn_stroke(a.x - SELECT_OUTSET, a.y - SELECT_OUTSET, a.w + 2 * SELECT_OUTSET, a.h + 2 * SELECT_OUTSET, DSN_BLACK,
               2, 4 + SELECT_OUTSET, DSN_CORNERS_ALL);
  }
  const int cx = a.x + a.w / 2, top = L.plankY + PLANK_EDGE_H + 1;
  dsn_triangle(cx - CARET_H, top, cx + CARET_H, top, cx, top + CARET_H, DSN_BLACK);
}

static void drawGrid(void) {
  for (int cell = 0; cell < HOME_ITEMS; cell++) {
    const struct Rect r = gridCell(cell);
    const int selected = sel == L.slotCount + cell;
    // LightGray with a heavy border rather than inverted: the icons are ink-only.
    if (selected) {
      dsn_fill_round(r.x, r.y, r.w, r.h, DSN_LIGHT_GRAY, GRID_RADIUS, DSN_CORNERS_ALL);
      dsn_stroke(r.x, r.y, r.w, r.h, DSN_BLACK, 3, GRID_RADIUS, DSN_CORNERS_ALL);
    } else {
      dsn_stroke(r.x, r.y, r.w, r.h, DSN_BLACK, 1, GRID_RADIUS, DSN_CORNERS_ALL);
    }
    int textX = r.x + GRID_ICON_PAD;
    if (r.w > 2 * HOME_ICON + 2 * GRID_ICON_PAD) {  // narrow cells drop the icon
      drawHomeIcon(homeDest[cell], textX, r.y + (r.h - HOME_ICON) / 2);
      textX += HOME_ICON + GRID_ICON_PAD / 2;
    } else {
      textX = r.x + 4;
    }
    const int textW = r.x + r.w - GRID_ICON_PAD / 2 - textX;
    if (textW > 0)
      dsn_text_box(textX, r.y, textW, r.h, homeLabel[cell], slen(homeLabel[cell]), DSN_FONT_SMALL,
                   textX == r.x + 4 ? DSN_ALIGN_CENTER : DSN_ALIGN_LEFT, 1, 0);
  }
}

// Percent (or Not started / Finished) on bottomY with its bar above it.
static void drawProgress(int x, int w, int bottomY, int pct) {
  char buf[16];
  const char *s = buf;
  int n;
  if (pct <= 0) s = "Not started", n = 11;
  else if (pct >= 100) s = "Finished", n = 8;
  else {
    n = putNumber(buf, pct);
    buf[n++] = '%';
  }
  const int textY = bottomY - smallLh;
  dsn_text_box(x, textY, w, smallLh, s, n, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 1, 0);
  if (pct <= 0) return;
  const int barY = textY - PROGRESS_TEXT_GAP - PROGRESS_BAR_H;
  dsn_stroke(x, barY, w, PROGRESS_BAR_H, DSN_BLACK, 1, PROGRESS_BAR_H / 2, DSN_CORNERS_ALL);
  const int fillW = w * imin(100, pct) / 100;
  if (fillW >= PROGRESS_BAR_H) dsn_fill_round(x, barY, fillW, PROGRESS_BAR_H, DSN_BLACK, PROGRESS_BAR_H / 2, DSN_CORNERS_ALL);
}

// Lines a string will take at width w, estimated from its one-line width. The
// box it goes in is capped at maxLines and the firmware cuts what overflows,
// so a short estimate costs a truncation, never an overlap.
static int linesFor(const char *s, int n, int font, int flags, int w, int maxLines) {
  const int tw = textWidth(s, n, font, flags);
  const int lines = (tw + tw / 8 + w - 1) / imax(1, w);  // ~12% slack for word breaks
  return iclamp(lines, 1, maxLines);
}

static void drawHero(void) {
  const struct Book *b = &books[focused];
  struct Rect art;
  if (heroCoverFor == focused && heroCoverLen > 4) art = drawCover(heroCover, heroCoverLen, L.heroCover, 0, 1);
  else art = drawPlaceholder(L.heroCover);

  const char *heading = b->percent > 0 ? "Continue Reading" : "Start Reading";
  dsn_text_box(L.heroTextX, L.heroCover.y, L.heroTextW, smallLh, heading, slen(heading), DSN_FONT_SMALL,
               DSN_ALIGN_LEFT, 1, DSN_TEXT_BOLD);

  // Progress sits on the card's bottom edge: full width when there is room
  // under the cover, otherwise in the column beside it.
  const int artBottom = art.y + art.h;
  const int progressBlockH = smallLh + PROGRESS_TEXT_GAP + PROGRESS_BAR_H;
  const int progressTop = L.heroBottom - progressBlockH;
  const int fullWidth = progressTop >= artBottom + HERO_TEXT_GAP;
  drawProgress(fullWidth ? L.left : L.heroTextX, fullWidth ? L.right - L.left : L.heroTextW, L.heroBottom, b->percent);

  // Title then author in the column beside the cover, stopping above the
  // progress row.
  const int textBottom = (fullWidth ? artBottom : progressTop) - HERO_LABEL_GAP;
  int y = L.heroCover.y + smallLh + HERO_LABEL_GAP;
  int room = (textBottom - y) / bodyLh;
  if (room <= 0) return;
  const int titleLines = imin(room, linesFor(b->title, b->titleLen, DSN_FONT_BODY, DSN_TEXT_BOLD, L.heroTextW,
                                             HERO_TITLE_MAX_LINES));
  dsn_text_box(L.heroTextX, y, L.heroTextW, titleLines * bodyLh, b->title, b->titleLen, DSN_FONT_BODY, DSN_ALIGN_LEFT,
               titleLines, DSN_TEXT_BOLD);
  y += titleLines * bodyLh + 4;
  room = (textBottom - y) / smallLh;
  if (b->authorLen == 0 || room <= 0) return;
  const int authorLines =
      imin(room, linesFor(b->author, b->authorLen, DSN_FONT_SMALL, 0, L.heroTextW, HERO_AUTHOR_MAX_LINES));
  dsn_text_box(L.heroTextX, y, L.heroTextW, authorLines * smallLh, b->author, b->authorLen, DSN_FONT_SMALL,
               DSN_ALIGN_LEFT, authorLines, 0);
}

static void drawEmpty(void) {
  static const char msg[] = "No books yet. Open one from Files, or add books to the Library.";
  const int top = TOP_INSET, h = L.sectionLabelY - TOP_INSET;
  if (h < 3 * bodyLh) return;
  dsn_text_box(L.left, top + (h - 3 * bodyLh) / 2, L.right - L.left, 3 * bodyLh, msg, sizeof msg - 1, DSN_FONT_BODY,
               DSN_ALIGN_CENTER, 3, 0);
}

static void showHints(void) {
  if (hintH <= 0) return;
  drawHints("Files\nOpen", 1);
}

static void draw(void) {
  dsn_clear();
  if (L.slotCount == 0) {
    drawEmpty();
    drawPlank();
    drawnHero = (struct Rect){0, 0, 0, 0};
  } else {
    drawShelf();
    if (L.showHero) {
      drawHero();
      drawnHero = (struct Rect){L.left, L.heroCover.y, L.right - L.left, L.heroBottom - L.heroCover.y};
    } else {
      drawnHero = (struct Rect){0, 0, 0, 0};
    }
    if (sel < L.slotCount) drawShelfSelection(sel);
  }
  drawGrid();
  showHints();
  dsn_refresh();
}

// ---- navigation (BookshelfTheme::homeNavigate, plus stacks) ----

static int centerX(struct Rect r) { return r.x + r.w / 2; }

// The book directly above (dir = 1) or below (dir = -1) i in its stack, or -1.
static int stackNeighbour(int i, int dir) {
  if (pose[i] != POSE_FLAT) return -1;
  const int j = i + dir;
  if (j < 0 || j >= L.slotCount || pose[j] != POSE_FLAT || stackBase[j] != stackBase[i]) return -1;
  return j;
}

// Up/Down climb a stack, then move between the shelf and the grid's rows.
// Left/Right (the keys' sideways flag) step through everything in order, and so
// do all four keys where the firmware does not tell them apart.
static int navigateVertical(int down) {
  const int cols = L.gridCols, nBooks = L.slotCount;
  if (sel < nBooks) {
    const int j = stackNeighbour(sel, down ? -1 : 1);
    if (j >= 0) return j;
    if (!down) return sel;
    const int x = centerX(drawnArt[sel]);
    int best = 0;
    for (int c = 1; c < cols; c++)
      if (iabs(centerX(gridCell(c)) - x) < iabs(centerX(gridCell(best)) - x)) best = c;
    return nBooks + best;
  }
  const int cell = sel - nBooks;
  if (down) return cell + cols < HOME_ITEMS ? sel + cols : sel;
  if (cell >= cols) return sel - cols;
  if (nBooks == 0) return sel;
  // Up from the top row: the nearest book, the top of it when it is a stack.
  const int x = centerX(gridCell(cell));
  int best = 0;
  for (int i = 1; i < nBooks; i++)
    if (iabs(centerX(drawnArt[i]) - x) < iabs(centerX(drawnArt[best]) - x)) best = i;
  while (stackNeighbour(best, 1) >= 0) best++;
  return best;
}

static void openSelected(void) {
  if (sel < L.slotCount) dsn_open_book(books[sel].path, books[sel].pathLen);
  else dsn_open_home(homeDest[sel - L.slotCount]);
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

  loadShelf();
  computeLayout();
  layoutShelf();
  draw();
  if (loadCovers()) draw();

  for (;;) {
    const unsigned e = dsn_wait_event();
    const int type = DSN_EV_TYPE(e);
    const int nBooks = L.slotCount, total = nBooks + HOME_ITEMS;
    int next = sel;
    switch (type) {
      case DSN_EV_BACK:
        dsn_open_home(DSN_HOME_FILES);
        continue;
      case DSN_EV_CONFIRM:
        openSelected();
        continue;
      case DSN_EV_TAP:
      case DSN_EV_LONG_PRESS: {
        const int x = DSN_EV_X(e), y = DSN_EV_Y(e);
        if (contains(drawnHero, x, y)) {
          dsn_open_book(books[focused].path, books[focused].pathLen);
          continue;
        }
        // Later books are drawn over earlier ones (a lean over its
        // neighbour), so the last hit wins.
        int hit = -1;
        for (int i = 0; i < nBooks; i++)
          if (contains(drawnSlot[i], x, y)) hit = i;
        if (hit >= 0) {
          dsn_open_book(books[hit].path, books[hit].pathLen);
          continue;
        }
        for (int c = 0; c < HOME_ITEMS; c++)
          if (contains(gridCell(c), x, y)) {
            dsn_open_home(homeDest[c]);
            break;
          }
        continue;
      }
      case DSN_EV_PREV:
        next = isSideways(e) || !sidewaysKeys ? (sel + total - 1) % total : navigateVertical(0);
        break;
      case DSN_EV_NEXT:
        next = isSideways(e) || !sidewaysKeys ? (sel + 1) % total : navigateVertical(1);
        break;
      case DSN_EV_SWIPE_LEFT:
        if (nBooks == 0) continue;
        next = focused + 1 < nBooks ? focused + 1 : focused;
        break;
      case DSN_EV_SWIPE_RIGHT:
        if (nBooks == 0) continue;
        next = focused > 0 ? focused - 1 : 0;
        break;
      default:
        continue;
    }
    if (next == sel) continue;
    sel = next;
    // The card follows the selection along the shelf and holds still while
    // it is in the grid.
    if (sel < nBooks) focused = sel;
    draw();
    if (loadCovers()) draw();
  }
}
