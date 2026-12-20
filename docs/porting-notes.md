# Porting notes

What differs from the KatiePoint themes these come from.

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
  step needs pull request #4877; without it the date is only set by connecting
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
