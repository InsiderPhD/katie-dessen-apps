"""Writes highlights, bookmarks, words and a reading list onto a test card, the
way CrossPoint and KatiePoint store them, to try Saved and To Be Read with.

  python3 tools/make_saved.py <folder>

The folder is a card with books and a library index (fixtures/library). Every
passage here is made up. Highlights are written as each of the four versions of
the file CrossPoint has had."""
import json, os, struct, sys

ROOT = sys.argv[1] if __name__ == "__main__" else ""
CP = ROOT + "/.crosspoint"  # docs_shots.py sets both
NOWHERE = 0xffffffff


def std_hash(text):
    """std::hash<std::string> on a 32-bit CrossPoint (libstdc++'s _Hash_bytes)."""
    m, mask, s = 0x5bd1e995, 0xffffffff, text.encode()
    h = 0xc70f6907 ^ len(s)
    while len(s) >= 4:
        k = int.from_bytes(s[:4], "little") * m & mask
        k ^= k >> 24
        h = (h * m & mask) ^ (k * m & mask)
        s = s[4:]
    if s:
        h = (h ^ int.from_bytes(s, "little")) * m & mask
    h = (h ^ h >> 13) * m & mask
    return h ^ h >> 15


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "wb").write(data if isinstance(data, bytes) else data.encode())


def text(s, kind="<I"):
    return struct.pack(kind, len(s.encode())) + s.encode()


def clippings(book, title, author, clips, version=4):
    out = struct.pack("<BH", version, len(clips)) + text(title) + text(author) + text(book)
    for chapter, page, pages, offset, name, passage in clips:
        out += struct.pack("<8HI", chapter, page, page, pages, 3, 9, 7, 0, 1797681600)
        if version >= 3:
            out += struct.pack("<I", 0x1234)
        if version >= 4:
            out += struct.pack("<IIQB", offset, offset + len(passage), 0, 1) + bytes(65)
        out += name.encode()[:47].ljust(48, b"\0") + text(passage, "<I" if version == 1 else "<H")
    write(f"{CP}/clippings/epub_{std_hash(book)}.bin", out)


def bookmarks(book, marks):
    name = book[1:].replace("/", "_").rsplit(".", 1)[0]
    write(f"{CP}/bookmarks/{name}.json", json.dumps({"bookmarks": marks, "acct": "someone", "del": ["00112233445566aa"]},
                                                    ensure_ascii=False, separators=(",", ":")))


def mark(chapter, part, summary, name=None, pages=12, page=3, offset=None):
    m = {"xpath": f"/body/DocFragment[{chapter + 1}]/body/p[4]/text().0", "percentage": part, "summary": summary,
         "si": chapter, "pc": pages, "pp": page}
    if name:
        m["name"] = name
    if offset is not None:
        m["vo"] = offset
    return m


def layout(book, chapters, progress):
    """The book's folder, as far as the apps read it: book.bin and the saved place."""
    folder = f"{CP}/epub_{std_hash(book)}_{os.path.getsize(ROOT + book)}_1700000000"
    strings = b"".join(text(s) for s in ("Title", "Author", "en", "", ""))
    lut = 9 + len(strings)
    at, table, records = lut + 4 * (2 * chapters), [], b""
    for i in range(chapters):
        table.append(at + len(records))
        records += text(f"c{i}.xhtml") + struct.pack("<Ih", 10000 * (i + 1), i)
    for i in range(chapters):
        table.append(at + len(records))
        records += text(f"Chapter {i + 1}") + bytes(8)
    write(folder + "/book.bin", struct.pack("<BIHH", 11, lut, chapters, chapters) + strings +
          struct.pack(f"<{len(table)}I", *table) + records)
    write(folder + "/progress.bin", progress)
    for i in range(chapters):
        write(f"{folder}/sections/{i}.bin", b"laid out")


def main():
    LONG = " ".join(f"The {w} lamp went out, and nobody on the pier would say who had been the last to trim it." for w in
                    "first second third fourth fifth sixth seventh eighth ninth tenth eleventh twelfth thirteenth last".split())
    DUNE, PIRANESI, EMPIRE = "/Books/Dune.epub", "/Books/Piranesi.epub", "/Books/Sanderson/The Final Empire.epub"
    clippings(DUNE, "Dune", "Frank Herbert", [
        (7, 2, 20, 5150, "Chapter 8", "The tide had gone out so far that the harbour looked like a room with the furniture taken away."),
        (1, 4, 18, 900, "Chapter 2", "Keep the map folded. A map that is always open is only a tablecloth."),
        (1, 2, 18, 310, "", "Short."),
        (3, 9, 22, 4021, "Chapter 4", LONG),
        (4, 1, 9, 77, "Chapter 5", "One line.\nAnd one under it, after a break.\n\nThen a new paragraph.")])
    clippings(PIRANESI, "Piranesi", "Susanna Clarke", [(2, 5, 11, NOWHERE, "Part 2", "An older file, without a place in the text.")], 3)
    clippings(EMPIRE, "The Final Empire", "Brandon Sanderson", [(0, 1, 5, NOWHERE, "Prologue", "Older still.")] * 2, 1)
    clippings("/Books/Gone.epub", "A Book That Was Deleted " + "and has a very long name " * 6, "Nobody",
              [(0, 0, 4, 10, "Chapter 1", "Its highlights can still be read.")])
    clippings("/Books/Kindred.epub", "Kindred", "Octavia E. Butler", [])
    write(CP + "/clippings/epub_123.bin.deleted", b"x" * 65)
    write(CP + "/clippings/epub_77.bin", b"\x09\x01\x00garbage")

    bookmarks(DUNE, [
        mark(5, 0.58, "They came up the stairs in single file, counting", offset=2222),
        mark(2, 0.2512, "\u201cNo,\u201d said the clerk, \u201cnot before the bell\u201d", "Where the plan changes", offset=800),
        mark(9, 0.95, "", pages=0, page=0),
        mark(3, 0.333, "Without a place in the text, so by its page", pages=22, page=9)])
    bookmarks("/Books/Kingfisher/Nettle & Bone.epub", [mark(0, 0.004, "The well was dry", offset=12)])
    bookmarks("/Books/Piranesi.epub", [])
    bookmarks("/Books/Not in the library.epub", [mark(0, 0.5, "Nobody sees this")])

    WORDS = [("lees", "lees", "The sediment of wine in the barrel.\nAlso: the worst part of anything.", "Dune", "Frank Herbert", 3, 4000),
             ("Harbours", "harbour", "A place on the coast where ships may moor in shelter.", "Dune", "Frank Herbert", 7, 5000),
             ("wrack", "wrack", "Seaweed cast up on the shore. " * 50, "Piranesi", "Susanna Clarke", 1, None),
             ("harbour", "harbour", "A place on the coast where ships may moor in shelter.", "Dune", "Frank Herbert", 7, 5150),
             ("quoin", "quoin", "An \"outside corner\" of a wall\\stone.", "A Book That Was Deleted", "Nobody", 0, 9)]
    lines = ["not json", ""]
    for i, (word, head, meaning, title, author, chapter, offset) in enumerate(WORDS):
        lines.append(json.dumps({"v": 1, "id": f"{i:032x}", "timestamp": 1797681600 + i, "word": word, "headword": head,
                                 "definition": meaning, "definition_truncated": False, "title": title, "author": author, "series": "",
                                 "series_index": None, "chapter": f"Chapter {chapter + 1}", "page": 4, "spine": chapter,
                                 "start_offset": offset}, ensure_ascii=False, separators=(",", ":")))
    write(ROOT + "/vocabulary.jsonl", "\n".join(lines) + "\n" + '{"v":1,"headword":"cut o')

    READING = [("/Books/Kingfisher/Nettle & Bone.epub", "Nettle & Bone", "T. Kingfisher", 0),
               ("/Books/Tolkien/Tales.epub", "Tales from the Perilous Realm", "J. R. R. Tolkien", 0),
               (PIRANESI, "Piranesi", "Susanna Clarke", 1),
               ("/Books/Corey/Leviathan Wakes.epub", "", "", 0)]
    write(CP + "/tbr.tsv", "".join(f"{p}\t{t}\t{a}\t{flag}\n" for p, t, a, flag in READING))

    layout(DUNE, 10, struct.pack("<3HI", 4, 6, 9, 3000))
    layout(PIRANESI, 5, struct.pack("<3H", 4, 1, 8))


if __name__ == "__main__":
    main()
