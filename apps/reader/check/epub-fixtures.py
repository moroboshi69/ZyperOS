#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Books for check-epub, made here: EPUB 2 and EPUB 3 as careful tools write
them, one as a careless tool does, a locked one, one that locks only its
fonts, and broken ones. Beside each book that must open is what the reader
must say of it (NAME.want), and cases.txt lists what each must do. The same
bytes every time.

    python3 -I epub-fixtures.py OUT_DIR
"""
import os
import sys
import zipfile

CONTAINER = """<?xml version="1.0"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
  <rootfiles><rootfile full-path="%s" media-type="application/oebps-package+xml"/></rootfiles>
</container>"""


def page(mark, encoding="utf-8"):
    text = ('<?xml version="1.0" encoding="%s"?><html xmlns="http://www.w3.org/1999/xhtml">'
            "<head><title>t</title></head><body><p>MARK[%s]</p></body></html>") % (encoding, mark)
    if encoding == "utf-16":
        return b"\xff\xfe" + text.encode("utf-16-le")
    return text.encode("cp1252" if encoding == "windows-1252" else "utf-8")


def make(out, name, files):
    with zipfile.ZipFile(os.path.join(out, name), "w") as z:
        for path, data in files:
            info = zipfile.ZipInfo(path, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_STORED if path == "mimetype" else zipfile.ZIP_DEFLATED
            z.writestr(info, data if isinstance(data, bytes) else data.encode())


OPF2 = """<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="id">
  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:opf="http://www.idpf.org/2007/opf">
    <dc:title>Dom  Casmurro &amp; <i>outros</i></dc:title>
    <dc:title>A second title</dc:title>
    <dc:creator opf:role="aut" opf:file-as="Assis, Machado de">Machado de Assis</dc:creator>
    <dc:creator>Somebody Else</dc:creator>
    <dc:language>pt-BR</dc:language>
    <dc:description>Bento conta a sua vida.&#10;E a d&#250;vida.</dc:description>
    <meta name="cover" content="cover-img"/>
  </metadata>
  <manifest>
    <item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>
    <item id="c1" href="text/chapter%201.xhtml" media-type="application/xhtml+xml"/>
    <item id="c2" href="text/c2.xhtml" media-type="application/xhtml+xml"/>
    <item id="c3" href="./text/../text/c3.xhtml" media-type="application/xhtml+xml"/>
    <item id="cover-img" href="images/capa.jpg" media-type="image/jpeg"/>
    <item id="css" href="style.css" media-type="text/css"/>
  </manifest>
  <spine toc="ncx">
    <itemref idref="c1"/><itemref idref="nothere"/><itemref idref="c2"/><itemref idref="c3" linear="no"/>
  </spine>
</package>"""

NCX = """<?xml version="1.0" encoding="UTF-8"?>
<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1">
  <docTitle><text>Not a chapter</text></docTitle>
  <navMap>
    <navPoint id="n1" playOrder="1"><navLabel><text>I. Do t&#237;tulo</text></navLabel><content src="text/chapter%201.xhtml"/>
      <navPoint id="n2" playOrder="2"><navLabel><text> Uma   parte </text></navLabel><content src="text/chapter%201.xhtml#p2"/></navPoint>
    </navPoint>
    <navPoint id="n3" playOrder="3"><navLabel><text>II. Do livro</text></navLabel><content src="text/c2.xhtml"/></navPoint>
    <navPoint id="n4"><navLabel><text></text></navLabel><content src="text/c3.xhtml"/></navPoint>
  </navMap>
</ncx>"""

OPF3 = """<?xml version="1.0" encoding="utf-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="uid">
  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
    <dc:identifier id="uid">urn:uuid:0</dc:identifier>
    <dc:title id="t">\u543e\u8f29\u306f\u732b\u3067\u3042\u308b</dc:title>
    <dc:creator>\u590f\u76ee\u6f31\u77f3</dc:creator>
    <dc:language>ja</dc:language>
    <meta property="dcterms:modified">2026-01-01T00:00:00Z</meta>
  </metadata>
  <manifest>
    <item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="scripted nav"/>
    <item id="p1" href="xhtml/p1.xhtml" media-type="application/xhtml+xml"/>
    <item id="p2" href="xhtml/p2.xhtml" media-type="application/xhtml+xml"/>
    <item id="img" href="img/front.png" media-type="image/png" properties="cover-image"/>
    <item id="other" href="img/cover-old.png" media-type="image/png"/>
  </manifest>
  <spine page-progression-direction="rtl"><itemref idref="p1"/><itemref idref="p2"/></spine>
</package>"""

NAV = """<?xml version="1.0" encoding="utf-8"?>
<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>x</title></head><body>
<nav epub:type="landmarks"><ol><li><a epub:type="cover" href="xhtml/p1.xhtml">Not this one</a></li></ol></nav>
<nav epub:type="toc" id="toc"><h1>Contents</h1><ol>
  <li><a href="xhtml/p1.xhtml">\u4e00</a>
    <ol><li><a href="xhtml/p1.xhtml#s2">\u4e00 <span>\u306e\u4e8c</span></a></li></ol></li>
  <li><a href="xhtml/p2.xhtml#top">\u4e8c</a></li>
  <li><span>No link, no entry</span></li>
</ol></nav></body></html>"""

OPF_ENTITY = """<package version="3.0"><metadata><title>Entities</title></metadata><manifest>
<item id="nav" href="&#237;ndice.xhtml" media-type="application/xhtml+xml" properties="nav"/>
<item id="a" href="caf&#233;.xhtml" media-type="application/xhtml+xml"/>
<item id="b" href="Don&#39;t.xhtml" media-type="application/xhtml+xml"/>
<item id="c" href="capa&#xE9;.png" media-type="image/png" properties="cover-image"/>
</manifest><spine><itemref idref="a"/><itemref idref="b"/></spine></package>"""

NAV_ENTITY = """<html><body><nav epub:type="toc"><ol>
<li><a href="caf&#233;.xhtml#part">One</a></li><li><a href="Don&#39;t.xhtml">Two</a></li>
</ol></nav></body></html>"""

# What a careless tool writes: no quotes, no spine, wrong case, no contents
OPF_MESSY = """<package version=2.0><metadata><title>Plain &lt;Title&gt;<creator>Nobody
<manifest>
<item id=a href=One.HTML media-type=text/html>
<item id=b href="two.html" media-type="application/xhtml+xml"></item>
<item id=pic href=pics/x.gif media-type=image/gif>
<item href="" id=empty>
</manifest>"""


def main(out):
    os.makedirs(out, exist_ok=True)
    cases = []

    def want(name, text):
        with open(os.path.join(out, name + ".want"), "w", encoding="utf-8") as f:
            f.write(text)
        cases.append("open " + name)

    make(out, "two.epub", [
        ("mimetype", "application/epub+zip"),
        ("META-INF/container.xml", CONTAINER % "OEBPS/content.opf"),
        ("OEBPS/content.opf", OPF2), ("OEBPS/toc.ncx", NCX),
        ("OEBPS/text/chapter 1.xhtml", page("um caf\u00e9")),
        ("OEBPS/text/c2.xhtml", page("dois \u201caspas\u201d \u20ac", "windows-1252")),
        ("OEBPS/text/c3.xhtml", page("tr\u00eas \u732b", "utf-16")),
        ("OEBPS/images/capa.jpg", b"\xff\xd8\xff\xe0 not a real picture"),
        ("OEBPS/style.css", "p { margin: 0 }"),
    ])
    want("two.epub", """title: Dom Casmurro & outros
author: Machado de Assis
language: pt-BR
about: Bento conta a sua vida. E a d\u00favida.
right to left: 0
cover: OEBPS/images/capa.jpg
page: OEBPS/text/chapter 1.xhtml [um caf\u00e9]
page: OEBPS/text/c2.xhtml [dois \u201caspas\u201d \u20ac]
page: OEBPS/text/c3.xhtml [tr\u00eas \u732b]
contents: 0 I. Do t\u00edtulo -> OEBPS/text/chapter 1.xhtml#
contents: 1 Uma parte -> OEBPS/text/chapter 1.xhtml#p2
contents: 0 II. Do livro -> OEBPS/text/c2.xhtml#
""")
    make(out, "three.epub", [
        ("mimetype", "application/epub+zip"),
        ("META-INF/container.xml", CONTAINER % "package.opf"),
        ("package.opf", OPF3), ("nav.xhtml", NAV),
        ("xhtml/p1.xhtml", page("\u543e\u8f29\u306f\u732b\u3067\u3042\u308b")),
        ("xhtml/p2.xhtml", page("\u540d\u524d\u306f\u307e\u3060\u7121\u3044")),
        ("img/front.png", b"\x89PNG not a real picture"), ("img/cover-old.png", b"x"),
    ])
    want("three.epub", """title: \u543e\u8f29\u306f\u732b\u3067\u3042\u308b
author: \u590f\u76ee\u6f31\u77f3
language: ja
about: 
right to left: 1
cover: img/front.png
page: xhtml/p1.xhtml [\u543e\u8f29\u306f\u732b\u3067\u3042\u308b]
page: xhtml/p2.xhtml [\u540d\u524d\u306f\u307e\u3060\u7121\u3044]
contents: 0 \u4e00 -> xhtml/p1.xhtml#
contents: 1 \u4e00 \u306e\u4e8c -> xhtml/p1.xhtml#s2
contents: 0 \u4e8c -> xhtml/p2.xhtml#top
""")
    # Names with an accent and an apostrophe, each written as a numeric
    # entity: its "#" is not the start of a part
    make(out, "entity.epub", [
        ("mimetype", "application/epub+zip"),
        ("META-INF/container.xml", CONTAINER % "caf&#233;/Don&#39;t.opf"),
        ("caf\u00e9/Don't.opf", OPF_ENTITY),
        ("caf\u00e9/\u00edndice.xhtml", NAV_ENTITY),
        ("caf\u00e9/caf\u00e9.xhtml", page("um")), ("caf\u00e9/Don't.xhtml", page("dois")),
        ("caf\u00e9/capa\u00e9.png", b"x"),
    ])
    want("entity.epub", """title: Entities
author: 
language: 
about: 
right to left: 0
cover: caf\u00e9/capa\u00e9.png
page: caf\u00e9/caf\u00e9.xhtml [um]
page: caf\u00e9/Don't.xhtml [dois]
contents: 0 One -> caf\u00e9/caf\u00e9.xhtml#part
contents: 0 Two -> caf\u00e9/Don't.xhtml#
""")
    make(out, "messy.epub", [
        ("META-INF/container.xml", CONTAINER % "ops/BOOK.opf"),
        ("OPS/book.opf", OPF_MESSY),
        ("OPS/one.html", page("one")), ("OPS/two.html", page("two")), ("OPS/pics/x.gif", b"GIF89a"),
    ])
    want("messy.epub", """title: Plain <Title>
author: Nobody
language: 
about: 
right to left: 0
cover: -
page: ops/One.HTML [one]
page: ops/two.html [two]
""")
    lock = """<encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" xmlns:enc="http://www.w3.org/2001/04/xmlenc#">
<enc:EncryptedData><enc:EncryptionMethod Algorithm="%s"/><enc:CipherData><enc:CipherReference URI="%s"/></enc:CipherData></enc:EncryptedData></encryption>"""
    base = [("mimetype", "application/epub+zip"), ("META-INF/container.xml", CONTAINER % "package.opf"),
            ("package.opf", OPF3), ("nav.xhtml", NAV),
            ("xhtml/p1.xhtml", page("a")), ("xhtml/p2.xhtml", page("b")), ("img/front.png", b"x")]
    make(out, "fonts.epub", base + [("META-INF/encryption.xml", lock % ("http://www.idpf.org/2008/embedding", "fonts/a.otf"))])
    cases.append("opens fonts.epub")
    make(out, "locked.epub", base + [("META-INF/encryption.xml", lock % ("http://www.w3.org/2001/04/xmlenc#aes128-cbc", "xhtml/p1.xhtml"))])
    cases.append("fail locked.epub LOCKED")
    # A book whose contents file is listed and not there is read with none
    make(out, "nonav.epub", [f for f in base if f[0] != "nav.xhtml"])
    cases.append("opens nonav.epub")
    make(out, "plain.zip", [("readme.txt", "not a book")])
    cases.append("fail plain.zip NOT_A_BOOK")
    make(out, "nopackage.epub", [("META-INF/container.xml", CONTAINER % "gone.opf"), ("a.xhtml", page("a"))])
    cases.append("fail nopackage.epub DAMAGED")
    make(out, "nopages.epub", [("META-INF/container.xml", CONTAINER % "p.opf"), ("p.opf", "<package><manifest></manifest></package>")])
    cases.append("fail nopages.epub DAMAGED")
    make(out, "norootfile.epub", [("META-INF/container.xml", "<container/>")])
    cases.append("fail norootfile.epub DAMAGED")
    cases.append("fail nothere.epub NO_FILE")
    for name, text in (("package.txt", OPF2), ("nav.txt", NAV), ("ncx.txt", NCX), ("messy.txt", OPF_MESSY)):
        with open(os.path.join(out, name), "w", encoding="utf-8") as f:
            f.write(text)
    cases.append("mutate 12000 3")
    with open(os.path.join(out, "cases.txt"), "w") as f:
        f.write("\n".join(cases) + "\n")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: epub-fixtures.py OUT_DIR")
    main(sys.argv[1])
