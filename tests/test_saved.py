"""Saved with more on the card than an app has memory for. Each list is paged
through to its end, and what was shown is compared with the order worked out
here.

  python3 tests/test_saved.py <dessen runner> <saved.bin> <work folder>"""
import json, os, random, re, shutil, stat, subprocess, sys

RUN, APP, WORK = map(os.path.abspath, sys.argv[1:4])
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT + "/tools")
import make_saved

random.seed(7)
failed = 0
DUNE = "/Books/Dune.epub"


def check(what, ok, more=""):
    global failed
    failed += not ok
    print("ok  " if ok else "FAIL", what, "" if ok else more)


def fresh():
    shutil.rmtree(WORK, ignore_errors=True)
    shutil.copytree(ROOT + "/fixtures/library", WORK)
    shutil.rmtree(WORK + "/app", ignore_errors=True)
    for name in ("clippings", "bookmarks"):
        shutil.rmtree(f"{WORK}/.crosspoint/{name}")
        os.makedirs(f"{WORK}/.crosspoint/{name}")
    make_saved.ROOT, make_saved.CP = WORK, WORK + "/.crosspoint"


def run(keys):
    """The screens drawn, each a list of (x, text)."""
    env = dict(os.environ, DESSEN_FS_ROOT=WORK, DESSEN_SCREEN="480x800")
    p = subprocess.run([RUN, APP], input=keys + "\n", capture_output=True, text=True, env=env, errors="replace")
    if p.returncode:
        check(f"{keys[:20]} ends well", False, p.stderr[-300:])
    return [[(int(x), t) for x, t in re.findall(r"^text (-?\d+),-?\d+ (.*)$", s, re.M)] for s in p.stdout.split("\nrefresh")[:-1]]


def pages_on_card():
    return sorted(os.listdir(WORK + "/app")) if os.path.isdir(WORK + "/app") else []


def clip(i, chapter, offset):
    return (chapter, offset // 100, 60, offset, "", f"passage {i}")


# Highlights of one book, at the sizes where the lists change how they are kept.
for count in (1, 95, 96, 97, 192, 193, 511, 512, 513, 1024, 1025, 3000):
    fresh()
    clips = [clip(i, random.randrange(40), random.randrange(6000)) for i in range(count)]
    make_saved.clippings(DUNE, "Dune", "Frank Herbert", clips)
    want = [c[5] for c in sorted(clips, key=lambda c: (c[0], c[3]))]  # ones at the same place in any order
    screens = run("c" + "^" * (count // 5))
    got = [t for s in screens for x, t in s if x == 28 and t.startswith("passage")]
    place = {c[5]: (c[0], c[3]) for c in clips}
    check(f"{count} highlights, in the order of the book",
          sorted(got) == sorted(want) and [place[t] for t in got] == [place[t] for t in want], (len(got), len(want), got[:5], want[:5]))
    check(f"  and {'nothing' if count <= 96 else 'only pages'} on the card", not any("run" in f for f in pages_on_card()) and
          len(pages_on_card()) == (0 if count <= 96 else -(-count // 96)), pages_on_card())

# From the last of them, back to the books and into another.
make_saved.clippings("/Books/Piranesi.epub", "Piranesi", "Susanna Clarke", [clip(9999, 1, 1)])
last = run("ncpc" + "bb" + "pc")
check("the last of 3000 opens", any(t == "3000 of 3000" for s in last for _, t in s), last[-3:])
check("and another book after it", ("passage 9999" in [t for _, t in last[-1]]), last[-1])

# Bookmarks: 700 in one book.
fresh()
marks = [make_saved.mark(random.randrange(40), 0.5, f"mark {i}", offset=random.randrange(9000)) for i in range(700)]
make_saved.bookmarks(DUNE, marks)
want = [m["summary"] for m in sorted(marks, key=lambda m: (m["si"], m["vo"]))]
got = [t for s in run("pcnc" + "^" * 200) for x, t in s if t.startswith("mark ")]
got = list(dict.fromkeys(got))
check("700 bookmarks, in the order of the book", got == want, (len(got), got[:5], want[:5]))

# Words, most of them more than once: each where it was looked up last.
for count in (400, 6000):
    fresh()
    asked = [f"w{random.randrange(count * 2 // 3)}x" for _ in range(count)]
    with open(WORK + "/vocabulary.jsonl", "w") as f:
        for i, word in enumerate(asked):
            f.write(json.dumps({"v": 1, "id": f"{i:032x}", "word": word.upper() if i % 2 else word, "headword": word.upper() if i % 2 else word,
                                "definition": f"meaning {i} " + "of it " * (i % 40), "title": "Dune", "author": "Frank Herbert"}) + "\n")
    last = {w: i for i, w in enumerate(asked)}
    want = [f"meaning {i}" for i in sorted(last.values(), reverse=True)]
    got = [re.match(r"meaning \d+", t).group() for s in run("pcc" + "^" * (count // 8)) for x, t in s if t.startswith("meaning")]
    got = list(dict.fromkeys(got))
    check(f"{len(want)} different words of {count}, the newest first", got == want, (len(got), len(want), got[:4], want[:4]))

# More books than were listed before, and more than a listing holds.
for count in (300, 1400):
    fresh()
    make_saved.bookmarks("/Books/Piranesi.epub", [make_saved.mark(1, 0.1, "One")])
    make_saved.clippings(DUNE, "Dune", "Frank Herbert", [clip(1, 1, 1)] * 3)
    make_saved.clippings("/Books/Kindred.epub", "Kindred", "Octavia E. Butler", [])
    for i in range(count):
        make_saved.clippings(f"/Old/Book {i}.epub", f"Old book {i}", "Nobody", [clip(i, 0, i)] * (i % 3 + 1))
    screens = run("^" * (count // 10 + 5))
    got = [t for s in screens for x, t in s if x == 60]
    if count == 300:
        check("300 books that are gone, after the one that is not", got[0] == "Dune" and sorted(got[1:]) == sorted(f"Old book {i}" for i in range(count)),
              (len(got), got[:4]))
    else:
        check("too many files to list: the books on the card", got == ["Dune"], (len(got), got[:4]))
        check("  with their counts", any(t == "3" for _, t in screens[-1]), screens[-1])

# A card that takes nothing.
fresh()
make_saved.clippings(DUNE, "Dune", "Frank Herbert", [clip(i, i % 9, i) for i in range(600)])
os.makedirs(WORK + "/app", exist_ok=True)
os.chmod(WORK + "/app", stat.S_IRUSR | stat.S_IXUSR)
screens = run("c")
os.chmod(WORK + "/app", stat.S_IRWXU)
check("a full card is said to be one", any("could not be kept" in t for s in screens for _, t in s), screens[-1])

print(f"FAILED {failed}" if failed else "all passed")
sys.exit(failed > 0)
