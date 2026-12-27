# Katie's dessen apps

Home screens, reading lists and [BookFusion](https://www.bookfusion.com) for
e-readers running
[CrossPoint](https://github.com/crosspoint-reader/crosspoint-reader), as apps
for [dessen](https://github.com/Free-Ink/dessen), its app runtime. They are
ported from [KatiePoint](https://github.com/InsiderPhD/katiepoint-crosspoint-fork),
a CrossPoint fork, so that any CrossPoint reader can have them. Install the ones
you like: each works without the others.

![The first screen of each of the seven apps](docs/screenshots/apps.png)

| Home screens | |
|---|---|
| [Bookshelf](bookshelf) | Your recent books on a shelf: face-out, spine-out, leaning on each other or lying in a stack. |
| [Licorice](licorice) | A desk calendar: the date, your reading month, today's goal and streak, a random clipping and your book. |
| [Reading Now](readingnow) | The books you are reading as a carousel, with your bookshelf under it. |

| Your books | |
|---|---|
| [Saved](saved) | Your highlights and bookmarks by book, and the words you looked up. Opens the book at the passage, and keeps the page you were on. |
| [To Be Read](tbr) | The books you want to read next, in order. Add them from your library, by hand or by search. |
| [Authors & Series](groups) | Your library as folders, by author, by series in reading order, or by tag. Reading Now shows these lists too. |
| [BookFusion](bfsync) | Browse, search and download your BookFusion library. Keeps your place, highlights and bookmarks in step both ways, and sends your reading time. |

**Early days:** you need a build of CrossPoint's `develop`, as app support is
not in a release yet, and BookFusion needs more than that: see
[what works today](#what-works-today). Saved and To Be Read have only been used
on the desktop so far, the others on an Xteink X4. Other readers are untested.

## Install

1. Build them (below).
2. Copy the folders you want from `build/sd/plugins/` into `/plugins/` on the SD card.
3. For a home screen: Settings > Display > Home Launcher. To leave it, hold Back
   for one second. The other apps are under Plugins.

Each app's own README, linked above, has the details.
[Porting notes](docs/porting-notes.md) has what differs from KatiePoint, and why.

## More screenshots

Made with dessen's desktop runner, with invented books, as on a reader without
PSRAM (X3, X4). With PSRAM, the home screens show the real covers. The fonts
differ a little on a reader.

### Saved, and To Be Read

| A book's highlights | A book in the list |
|---|---|
| ![Highlights, each with its chapter](docs/screenshots/saved-book.png) | ![What can be done with a book: open, move, remove](docs/screenshots/tbr-book.png) |

### Series

| Series | In reading order |
|---|---|
| ![Series as folders, then books without one](docs/screenshots/series.png) | ![The two books of one series](docs/screenshots/series-open.png) |

### BookFusion

| Sign in with your phone | Pick a list | Pick a book | Read it |
|---|---|---|---|
| ![A QR code and a short code to enter on your phone](docs/screenshots/sign-in.png) | ![Search, all books, currently reading, favorites, plan to read, completed, my shelves](docs/screenshots/library.png) | ![A page of books, with those already on the reader marked](docs/screenshots/books.png) | ![A finished download, with Read now](docs/screenshots/downloaded.png) |

| Both places, and you choose | Or let it sync by itself |
|---|---|
| ![70% on this reader and 92.8% on BookFusion, with a choice between them](docs/screenshots/sync-book.png) | ![Switches for syncing on close, sleep, open and while reading](docs/screenshots/automatic-sync.png) |

Automatic sync works in the background, behind Home or the page you are reading.

### Sideways

![Bookshelf in landscape](docs/screenshots/bookshelf-landscape.png)
![Licorice in landscape](docs/screenshots/licorice-landscape.png)

## What works today

As of 27 December 2026. App support is in CrossPoint's `develop`, but not in a
release: 2.1.0 is older.

| App | On `develop` | Still waiting for |
|---|---|---|
| Bookshelf, Reading Now, Authors & Series | Works | Nothing |
| Saved, To Be Read | Should work: checked against its code, not yet on a reader | Nothing |
| Licorice | Works, but only CrossPoint's own Wi-Fi screens set the date | [#4974](https://github.com/crosspoint-reader/crosspoint-reader/pull/4974) |
| BookFusion | Needs your own build of CrossPoint | Everything under [BookFusion](#bookfusion-needs-more) |

### Merged

Porting these apps showed what was missing, so the fixes went back as pull requests.

| | What for | In `develop` |
|---|---|---|
| [#4559](https://github.com/crosspoint-reader/crosspoint-reader/pull/4559) | dessen apps at all | Yes, 25 December |
| [#4876](https://github.com/crosspoint-reader/crosspoint-reader/pull/4876) | Left and Right apart from Up and Down | Yes, with #4559 |
| [dessen #17](https://github.com/Free-Ink/dessen/pull/17) | BookFusion: deleting highlights | Yes |
| [dessen #16](https://github.com/Free-Ink/dessen/pull/16) | BookFusion: downloads, whose links are over 1,024 bytes | **No**: `develop` has to move to a newer dessen |

### Open

All four pass their checks, have no conflicts, and wait for a maintainer's review.

| | What for |
|---|---|
| [#4974](https://github.com/crosspoint-reader/crosspoint-reader/pull/4974) | The right date once online: Licorice and BookFusion |
| [#4975](https://github.com/crosspoint-reader/crosspoint-reader/pull/4975) | BookFusion: HTTPS on readers without PSRAM (X3, X4) |
| [#4976](https://github.com/crosspoint-reader/crosspoint-reader/pull/4976) | BookFusion: memory for a sync started by closing a book, and downloads into a new folder |
| [#4977](https://github.com/crosspoint-reader/crosspoint-reader/pull/4977) | BookFusion: automatic sync behind the screen, and Sync Progress in the book's menu |

They replace #4877, #4878, #4889 and #4890, which closed when #4559 was merged.

### BookFusion needs more

1. The four open pull requests above.
2. A newer dessen in CrossPoint, with [dessen #16](https://github.com/Free-Ink/dessen/pull/16). No pull request does this yet.
3. A build with `-DDVM_RVC=1`. BookFusion's two programs are compressed
   (RV32IMC) to leave Wi-Fi enough memory, and dessen runs those only when built
   with that. It stays an option rather than the default, as it nearly doubles
   the interpreter ([dessen #18](https://github.com/Free-Ink/dessen/pull/18) was declined), so a CrossPoint release will not run
   BookFusion unless CrossPoint turns it on.

### To watch

[#4772](https://github.com/crosspoint-reader/crosspoint-reader/pull/4772), not ours, puts series in CrossPoint's library index and changes its
version. If it is merged, `common/clix.h` needs an update before Authors &
Series, Saved and To Be Read can find books again, and Reading Now its authors.

## Build

You need a [dessen](https://github.com/Free-Ink/dessen) checkout beside this
one, #17 or newer, with its desktop runner built (`build/dessen`, and
`build/dessen-rvc` for the tests), and an RV32 GCC. PlatformIO's
`toolchain-riscv32-esp` works.

```sh
make sd      # the apps, into build/sd/plugins/
make test    # Saved with long lists, and BookFusion against a made-up card and server
make shots   # every screen, into build/shots/
```

Set `DESSEN=` or `RISCV=` if yours are elsewhere. No test talks to BookFusion.

The pictures above are made by `tools/docs_shots.py`,
`tools/docs_shots_bookfusion.py` and then `tools/gallery.py`. freeink-sdk's
desktop renderer ignores text rotation, so they show Bookshelf's spine titles
flat until you patch it; a reader needs no patch. Before building the runner:

```sh
git -C ../freeink-sdk apply ../katie-dessen-apps/patches/freeink-sdk-rotated-text.patch
```

`bfsync` is two programs, `app.bin` (the library and settings) and `sync.bin`,
so that each leaves Wi-Fi enough memory on an ESP32-C3. If you add to
`sync.bin`, mind the size `make` prints: an X4 has room for about 54,800 bytes
of it, stack included.

## BookFusion and your data

BookFusion does not make or endorse these apps. Only the BookFusion app needs an
account there. It improves on the
[BookFusion plugin](https://github.com/itsthisjustin/bookfusion.crosspoint-plugin)
for CrossPoint, and you need only one of the two.

Your sign-in is kept on the SD card, in the app's folder, and is sent only to
bookfusion.com. **Settings > Unlink this reader** removes it. Take care not to
share a copy of the card with it on.

## Licence

[MIT](LICENSE). Icons: CrossPoint's Lyra set (MIT) and
[Lucide](https://lucide.dev) (ISC).
