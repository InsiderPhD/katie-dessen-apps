# Katie's dessen themes

Home screens for e-readers running
[CrossPoint](https://github.com/crosspoint-reader/crosspoint-reader), as apps
for [dessen](https://github.com/Free-Ink/dessen), its app runtime. They are
ported from the home themes of
[KatiePoint](https://github.com/InsiderPhD/katiepoint-crosspoint-fork), a CrossPoint
fork, so that any CrossPoint reader can have them.

| [Bookshelf](bookshelf) | [Licorice](licorice) |
|---|---|
| Your recent books on a shelf: face-out, spine-out, leaning on each other or lying in a stack. | A desk calendar: the date, your reading month, today's goal and streak, a random clipping and your book. |
| ![The current book over a shelf of standing, leaning and stacked books, and a menu](docs/screenshots/bookshelf.png) | ![The date over a calendar of reading days, a menu, a quote and the current book](docs/screenshots/licorice.png) |
| ![Bookshelf in landscape](docs/screenshots/bookshelf-landscape.png) | ![Licorice in landscape](docs/screenshots/licorice-landscape.png) |

Pictures are from dessen's desktop runner, with invented books, as on a reader
without PSRAM (X3, X4). With PSRAM, covers show.

Two more KatiePoint screens, the BookFusion home screen and Authors & Series,
are in [dessen-bookfusion](https://github.com/InsiderPhD/dessen-bookfusion).

**Early days:** CrossPoint's app support is
[not merged yet](https://github.com/crosspoint-reader/crosspoint-reader/pull/4559),
so you need a build from that branch. These have been used on an Xteink X4;
other readers are untested.

## Install

1. Build them (below).
2. Copy the folders `bookshelf` and `licorice` from `build/sd/plugins/` into `/plugins/` on the SD card.
3. Choose one under Settings > Display > Home Launcher. To leave it, hold Back
   for one second.

## What was missing in the firmware

They run on the branch above as it is. Porting them led to two fixes for it:

- [#4876](https://github.com/crosspoint-reader/crosspoint-reader/pull/4876):
  apps can tell Left and Right from Up and Down, so you can move along the shelf
  and up a stack. Without it, every key steps through everything in order.
- [#4877](https://github.com/crosspoint-reader/crosspoint-reader/pull/4877): the
  clock is set when an app joins Wi-Fi, which Licorice needs to set its date.

[Porting notes](docs/porting-notes.md) has what differs from KatiePoint, and why.

## Build

You need a [dessen](https://github.com/Free-Ink/dessen) checkout beside this
one and an RV32 GCC (PlatformIO's `toolchain-riscv32-esp` works). The pictures
also need dessen's desktop runner (`build/dessen` there).

```sh
make sd       # the apps, into build/sd/plugins/
make shots    # every screen, into build/shots/
```

Set `DESSEN=` or `RISCV=` if yours are elsewhere. freeink-sdk's desktop
renderer ignores text rotation, so pictures show spine titles flat until you
patch it; a reader needs no patch. Before building the runner:

```sh
git -C ../freeink-sdk apply ../katies-dessen-themes/patches/freeink-sdk-rotated-text.patch
```

## Licence

[MIT](LICENSE). Icons: CrossPoint's Lyra set (MIT) and
[Lucide](https://lucide.dev) (ISC).
