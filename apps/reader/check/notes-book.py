#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A small book for check-screens, made here: what the four books of the pack
do not have. A note marked as EPUB 3 marks one, a note marked as the older
books' tools mark one, a plain link to another chapter, a picture, words
with accents for Search, a file of twelve pictures, a few a page, and a last
file of fourteen very small ones, more on its first page than the reader
keeps open at a time; and a last file whose words are in every cut and size
a book can ask for, thirty typefaces, more than the reader keeps open. The
same bytes every time.

    python3 -I notes-book.py OUT.epub
"""
import struct
import sys
import zlib
import zipfile


def png(w, h):
    """A picture of two colors, w by h"""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\x00" + b"".join((b"\x9a\x3b\x2a" if (x // 8 + y // 8) % 2 else b"\xe9\xd8\xa6") for x in range(w)) for y in range(h))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


HEAD = '<?xml version="1.0" encoding="UTF-8"?><html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>t</title></head><body>'
FILES = [
    ("mimetype", "application/epub+zip"),
    ("META-INF/container.xml", '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
     '<rootfiles><rootfile full-path="OEBPS/book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>'),
    ("OEBPS/book.opf", '<?xml version="1.0" encoding="UTF-8"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">'
     '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">notes-book</dc:identifier>'
     "<dc:title>A Book of Notes</dc:title><dc:creator>The Check</dc:creator><dc:language>en</dc:language></metadata>"
     '<manifest><item id="one" href="one.xhtml" media-type="application/xhtml+xml"/>'
     '<item id="two" href="two.xhtml" media-type="application/xhtml+xml"/>'
     '<item id="notes" href="notes.xhtml" media-type="application/xhtml+xml"/>'
     '<item id="plate" href="plate.png" media-type="image/png"/>'
     '<item id="many" href="many.xhtml" media-type="application/xhtml+xml"/>'
     '<item id="tiny" href="tiny.xhtml" media-type="application/xhtml+xml"/>'
     '<item id="faces" href="faces.xhtml" media-type="application/xhtml+xml"/>'
     '<item id="speck" href="speck.png" media-type="image/png"/>'
     + "".join('<item id="d%d" href="dot%d.png" media-type="image/png"/>' % (i, i) for i in range(12)) +
     '<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/></manifest>'
     '<spine><itemref idref="one"/><itemref idref="two"/><itemref idref="notes"/><itemref idref="many"/><itemref idref="tiny"/><itemref idref="faces"/></spine></package>'),
    ("OEBPS/nav.xhtml", HEAD + '<nav epub:type="toc"><ol><li><a href="one.xhtml">One</a></li><li><a href="two.xhtml">Two</a></li>'
     '<li><a href="notes.xhtml">Notes</a></li></ol></nav></body></html>'),
    ("OEBPS/one.xhtml", HEAD + "<h1>One</h1>"
     '<p>The first mark<a epub:type="noteref" href="notes.xhtml#n1">1</a> is EPUB 3\'s.</p>'
     '<p>The second<a class="fnanchor" href="#fn2">[2]</a> is an older book\'s, and see <a href="two.xhtml#there">the second chapter</a>.</p>'
     '<p><img src="plate.png" alt="A plate"/></p>'
     '<p id="fn2">[2] The second note is in this same file.</p></body></html>'),
    ("OEBPS/two.xhtml", HEAD + "<h1>Two</h1><p>Um caf\u00e9 no CORA\u00c7\u00c3O da cidade.</p>"
     '<p id="there">The place a plain link leads to. The coffee was cold.</p></body></html>'),
    ("OEBPS/notes.xhtml", HEAD + '<h1>Notes</h1><p id="n1">1. The first note, in a file of its own.</p></body></html>'),
    ("OEBPS/plate.png", png(160, 240)),
    ("OEBPS/many.xhtml", HEAD + "".join('<p><img src="dot%d.png" alt="dot"/></p>' % i for i in range(12)) + "</body></html>"),
    ("OEBPS/tiny.xhtml", HEAD + "<p>" + '<img src="speck.png" alt="speck"/>' * 14 + "</p></body></html>"),
    ("OEBPS/faces.xhtml", HEAD + "".join(
        "<%s>%s%s%s%s</%s>" % (tag, cut[0], size[0], "Words %d here" % (n * 12 + c * 3 + z), size[1], tag) + cut[1] if False else
        "<%s>%s%sWords %d here%s%s</%s>" % (tag, cut[0], size[0], n * 12 + c * 3 + z, size[1], cut[1], tag)
        for n, tag in enumerate(("p", "h1", "h2", "h3"))
        for c, cut in enumerate((("", ""), ("<i>", "</i>"), ("<b>", "</b>"), ("<b><i>", "</i></b>")))
        for z, size in enumerate((("", ""), ("<small>", "</small>"), ("<big>", "</big>")))) + "</body></html>"),
    ("OEBPS/speck.png", png(6, 6)),
] + [("OEBPS/dot%d.png" % i, png(16, 16 + i)) for i in range(12)]


def main(out):
    with zipfile.ZipFile(out, "w") as z:
        for path, data in FILES:
            info = zipfile.ZipInfo(path, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_STORED if path == "mimetype" else zipfile.ZIP_DEFLATED
            z.writestr(info, data if isinstance(data, bytes) else data.encode("utf-8"))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
