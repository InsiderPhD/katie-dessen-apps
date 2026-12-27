#!/usr/bin/env python3
"""Makes the pictures in docs/screenshots, with invented books.

  python3 tools/docs_shots.py [dessen checkout]

The desktop font has no curly quotes, so these are built with plain ones."""
import os, re, shutil, subprocess, sys

import make_saved

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DESSEN = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ROOT + "/../dessen")
WORK, OUT = ROOT + "/build/docs", ROOT + "/docs/screenshots"
BOOKS = [("The Lantern Coast", "Mara Ellery", 62), ("Salt and Cedar", "Jonah Pryce", 14), ("Nine Doors Down", "Cal Whitlock", 48),
         ("Harbour Lights", "Jonah Pryce", 71), ("An Atlas of Rain", "Wren Halloway", 5), ("Night Ferry", "Tomas Reka", 30),
         ("Low Tide", "Priya Anand", 88), ("Quiet Engine", "Ines Calder", 9), ("Small Gods", "Ada Finch", -1), ("Fog", "Ines Calder", -1)]

shutil.rmtree(WORK, ignore_errors=True)
shutil.copytree(ROOT + "/fixtures/shelf", WORK + "/card")
for part in ("common", "bookshelf", "licorice", "saved", "tbr", "readingnow", "groups", "bfsync"):
    shutil.copytree(f"{ROOT}/{part}", f"{WORK}/src/{part}")
for name in ("common/launcher.h", "bookshelf/bookshelf.c", "licorice/licorice.c"):
    text = open(f"{WORK}/src/{name}").read()
    for odd, plain in ((r"\xe2\x80\x9c", r"\""), (r"\xe2\x80\x9d", r"\""), (r"\xe2\x80\x94", "-"), (r"\xc2\xb7", "-")):
        text = re.sub(re.escape(odd), lambda _: plain, text, flags=re.I)
    open(f"{WORK}/src/{name}", "w").write(text)
shutil.copy(ROOT + "/Makefile", WORK + "/src/Makefile")
subprocess.run(["make", "-s", "-C", WORK + "/src", "DESSEN=" + DESSEN], check=True, stdout=subprocess.DEVNULL)
first = "/Books/Dune.epub"  # the one the reading log is about; the other folder makes for a mix of poses
with open(WORK + "/card/.dessen/shelf.tsv", "w") as f:
    for i, (title, author, percent) in enumerate(BOOKS):
        f.write(f"{first if not i else f'/Books/3696/{title}.epub'}\t{title}\t{author}\t{percent}\n")
os.makedirs(OUT, exist_ok=True)


def shot(app, name, keys="", size="480x800", card="card"):
    # The clock is stopped at noon on 19 December 2026.
    env = dict(os.environ, DESSEN_FS_ROOT=f"{WORK}/{card}", DESSEN_HINTS="1", DESSEN_NOW="1797681600", TZ="UTC",
               DESSEN_SCREEN=size, DESSEN_SNAPSHOT=f"{OUT}/{name}.png")
    subprocess.run([DESSEN + "/build/dessen", f"{WORK}/src/build/{app}.bin"], input=keys + "\n", text=True, env=env,
                   check=True, capture_output=True)


shot("bookshelf", "bookshelf")
shot("bookshelf", "bookshelf-landscape", size="800x480")
shot("licorice", "licorice")
shot("licorice", "licorice-landscape", size="800x480")

# A second card, for the apps that show what was saved.
CARD = WORK + "/library"
make_saved.ROOT, make_saved.CP = CARD, CARD + "/.crosspoint"
where = {title: f"/Books/{title}.epub" for title, _, _ in BOOKS}
who = {title: author for title, author, _ in BOOKS}
for path in where.values():
    make_saved.write(CARD + path, "a book")
make_saved.write(CARD + "/.dessen/shelf.tsv", "".join(f"{where[t]}\t{t}\t{a}\t{p}\n" for t, a, p in BOOKS))
COAST = [(1, 2, 14, 640, "2. The Keeper's Daughter", "Keep the map folded. A map that is always open is only a tablecloth."),
         (4, 6, 18, 5150, "5. Low Water", "The tide had gone out so far that the harbour looked like a room with the furniture taken away."),
         (6, 1, 12, 210, "7. What the Fog Kept", "Nobody on the pier would say who had been the last to trim the lamp."),
         (8, 9, 16, 7400, "9. Landfall", "She had expected the end of the road to look more like an end.")]
make_saved.clippings(where["The Lantern Coast"], "The Lantern Coast", "Mara Ellery", COAST)
for title, count in (("Salt and Cedar", 2), ("Nine Doors Down", 7), ("An Atlas of Rain", 3)):
    make_saved.clippings(where[title], title, who[title], COAST[:1] * count)
make_saved.write(make_saved.CP + "/tbr.tsv", "".join(
    f"{where[t]}\t{t}\t{who[t]}\t0\n" for t in ("Night Ferry", "Small Gods", "Harbour Lights", "Fog", "Quiet Engine")))
shot("saved", "saved", card="library")
shot("saved", "saved-book", "c", card="library")
shot("tbr", "tbr", card="library")
shot("tbr", "tbr-book", "nnc", card="library")
