# Porting notes

What differs from KatiePoint, where these come from. BookFusion itself is
described in [its README](../bfsync/README.md).

## Bookshelf: what differs from the firmware theme

The shelf gained two poses the firmware theme never had: books leaning on a
standing neighbour (a rotated rectangle drawn from two triangles) and books
lying in stacks of up to three. A book's pose comes from an FNV-1a hash of its
path, so it keeps it between visits. Up/Down climb a stack before moving to
the grid.

The app API (dessen `abi/freeink.api`) sets these:

- **Covers need PSRAM.** `dsn_book_cover` is unavailable on ESP32-C3 boards
  (X4, X3), so there face-out books stand spine-out; the other poses need no
  cover.
- **No description blurb** on the card: the firmware's description cache sits
  under a `std::hash`-named folder an app cannot compute.
- **No pinned-book ribbon:** the shelf rows do not say which books are pinned.
- **English only**, and the menu is the firmware's `open_home` destinations
  (Library, Files, OPDS, Plugins, Transfer, Settings).
- **Spine titles read bottom to top.** That is the only text rotation the
  reader's renderer draws.
- **Leaning titles are sheared, not rotated.** The reader turns text only by 90
  degrees, so the upright title is drawn through a stack of clips, each shifted
  a pixel along the slant. No new API is needed.

## Licorice: what differs from the firmware theme

- **The date instead of the clock.** Nothing wakes a waiting app, so a clock
  would stop at the minute it was drawn.
- **Confirm or a tap on the date syncs it.** An app cannot set the clock, so
  this joins the saved Wi-Fi and the firmware asks a time server. That second
  step needs pull request #4974, still open; without it the date is only set by connecting
  on one of CrossPoint's own Wi-Fi screens. An X4 has no clock chip: its date stands still while the
  power is off, and is in UTC, as CrossPoint hides the timezone setting there.
- **Reading days, streak and time come from stock CrossPoint's session log**
  (`/.crosspoint/reading_sessions.jsonl`), streamed in full on every visit. It
  starts empty on a reader that has only run KatiePoint.
- **The stats card sets the daily goal** (10 minutes to 2 hours, kept in the
  app's own folder): stock CrossPoint has neither a goal nor a Statistics
  screen to open.
- **The clipping card picks another clipping**, as `open_home` has no Clippings
  destination. It reads the same `/My Clippings.txt`.
- **Six tiles** with labels, stock CrossPoint's home menu, instead of four.
- **Covers need PSRAM**, and the app is **English only**, as above.

## Saved and To Be Read: what differs from the firmware's screens

KatiePoint has these as one screen, Saved. Here they are two apps: To Be Read
is a list you edit, Saved only shows what CrossPoint stored.

- **Files that are not part of the app API.** Saved reads CrossPoint's
  highlights (`/.crosspoint/clippings/`, versions 1 to 4), bookmarks
  (`/.crosspoint/bookmarks/`) and words (`/vocabulary.jsonl`); both apps read
  its library index (`library.idx`, version 2). A CrossPoint that changes one of
  these needs a newer app. A highlights file of a version not known is left out.
- **Opening at a passage writes `progress.bin`.** `dsn_open_book` takes no
  place, so the app writes the reader's saved place first, with the passage's
  offset in the chapter's text, and deletes that chapter's laid-out pages: with
  them there, the reader goes by the page number and not the offset. The place
  that was there is kept in the app's folder (`places.bin`). An API call to open
  a book at an offset would replace all of `saved/places.h`.
- **Nothing is deleted from Saved.** Bookmarks and highlights carry what their
  sync needs to know about deleted ones, and that is the reader's to keep.
- **The reading list is KatiePoint's file**, `/.crosspoint/tbr.tsv`, with the
  same rules. Stock CrossPoint has no such list, so a book is added in the app
  and not from the Library or the reader.
- **A word knows its book by title and author only.** It opens the first book
  in the library with both.
- **Lists longer than memory are kept on the card.** Saved has about 6 KB to
  work in. `common/pages.h` sorts what fits, writes the rest to the app's folder
  as sorted runs, merges them, and leaves the list there in pages of 96 rows
  (`cache-tab-<n>`, `cache-book-<n>`); one page of each is in memory. A list of
  up to 96 is never written, and all are made again on every visit. The ceiling
  is 65,536 rows.
- **A folder of files can be too full to list.** `dsn_fs_list` gives a whole
  folder or nothing, and Saved has 16 KB for it: some 800 books with highlights.
  Past that it asks for the file of every book on the card instead. That is
  slower, and leaves out highlights of books that are gone.

`tools/make_saved.py` writes the test card's saved things (`fixtures/library`);
the books and index there are from `tools/make_library.py`. `tests/test_saved.py`
pages through lists of up to 6,000.

## Reading Now: what differs from the firmware theme

- **The name.** In KatiePoint this is the BookFusion theme, after that app's
  Bookshelf screen. It has no connection to BookFusion and syncs nothing, so it
  does not carry the name.
- **The Authors, Series and Tags lines open the `groups` app**, as an app
  cannot open the firmware's own lists. They show when `groups` is installed in
  `/plugins/groups/`; otherwise a second row of books takes their place.
- **No "All" filter or "+" button**, which did nothing in the theme either.
- **Covers need PSRAM**; without it each book gets a cover set in type.
- **English only**, for now.

## Authors & Series: how it works

- **Authors** are read from CrossPoint's library index,
  `/.crosspoint/library.idx`. That file is CrossPoint's own and not part of the
  app API: the app takes version 2 and says so when it meets another.
- **Series and tags** are not in the index, so the app reads each EPUB's
  metadata once and keeps it in its own folder. It stops at `</metadata>` and
  saves every four books, so a scan can be stopped. Only new and changed books
  are read again.
- **What differs from the firmware's browser**: no sort menu, no renaming or
  deleting, titles rather than file names, and at most 850 folders to a list
  (the books of any beyond that follow the folders).
- CrossPoint pull request
  [#4772](https://github.com/crosspoint-reader/crosspoint-reader/pull/4772)
  would put series in the index and change its version. If it is merged,
  `common/clix.h` needs the new version, and series need no scan.
- `tools/make_library.py` makes test libraries, indexed by CrossPoint's own
  builder. `fixtures/library` is one.

## Left and Right

dessen marks Left and Right with `DSN_EV_SIDEWAYS` only when the firmware calls
`FreeInkHost::markSideways()`, which CrossPoint does with pull request
[#4876](https://github.com/crosspoint-reader/crosspoint-reader/pull/4876).
Without it the two arrive as plain Up and Down, so the apps step through
everything with either pair until they see a marked key, then use both
directions (`isSideways()` in `common/launcher.h`). Each app remembers that in
`sideways.txt` in its folder; delete it after going back to a firmware without
the fix, or Up and Down alone will not reach everything. Build with
`-DSIDEWAYS_KEYS=1` to test the second way on the desktop.
