#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Make one of the books the reader ships with from Project Gutenberg's file
of it. The book's text is in the public domain; the name "Project
Gutenberg" is a trademark, and its license asks that a copy given on under
another name carries none of its text. So everything of its own comes out:
its header and its license at the book's ends, its name in each page's
title, its lines in the contents, its marks in the package and the style
sheet. What is left is the book. The script fails if the name is still
anywhere in the result.

    python3 -I clean-book.py IN.epub OUT.epub SLUG [drop-cover]

"drop-cover" is for a book whose cover is a picture its maker drew with its
own name on it: the cover leaves the book, and the reader draws a card for
it as for any book with none. A cover is a picture, so no script can read
it: each one was looked at.

Run again only to take a book anew. The same input gives the same bytes.
"""
import re
import sys
import zipfile

MARK = re.compile(r"gutenberg|pglaf|distributed proofread|\bPG\b", re.I)


def drop_elements(text, opener):
    """Take out each element whose start tag matches `opener`, with all inside it."""
    while True:
        m = opener.search(text)
        if not m:
            return text
        name = m.group(1)
        depth, at = 1, m.end()
        for t in re.finditer(r"<(/?)%s\b[^>]*?(/?)>" % re.escape(name), text[m.end():]):
            if t.group(2):
                continue
            depth += -1 if t.group(1) else 1
            if depth == 0:
                at = m.end() + t.end()
                break
        else:
            at = len(text)
        text = text[:m.start()] + text[at:]


def clean_page(text, title):
    text = drop_elements(text, re.compile(r"<(header|section|div|footer)\b[^>]*\bclass=\"[^\"]*pg-?boilerplate[^\"]*\"[^>]*>"))
    text = drop_elements(text, re.compile(r"<(header|section|div|footer)\b[^>]*\bid=\"pg-(?:header|footer)\"[^>]*>"))
    text = re.sub(r"\s*\|\s*Project Gutenberg\s*(</title>)", r"\1", text)
    text = re.sub(r"(<title>)\s*The Project Gutenberg e[Bb]ook of\s*", r"\1", text)
    # A page that had its license under the book's last words is titled for it
    text = re.sub(r"<title>[^<]*gutenberg[^<]*</title>", lambda m: "<title>%s</title>" % title, text, flags=re.I)
    # Its note on its other editions of the book, and links out to it
    text = re.sub(r"<(h[1-6]|table)\b[^>]*>(?:(?!</\1>).)*?gutenberg(?:(?!</\1>).)*?</\1>\s*", "", text, flags=re.I | re.S)
    text = re.sub(r"<a\b[^>]*href=\"[^\"]*gutenberg[^\"]*\"[^>]*>((?:(?!</a>).)*?)</a>", r"\1", text, flags=re.I | re.S)
    text = re.sub(r"<meta\b[^>]*(?:gutenberg|Ebookmaker)[^>]*/?>\s*", "", text, flags=re.I)
    text = re.sub(r"<link\b[^>]*gutenberg[^>]*/?>\s*", "", text, flags=re.I)
    # A paragraph that is only the makers' credit: not the author's words
    text = re.sub(r"<(p|div|pre)\b[^>]*>(?:(?!</\1>).)*?(?:gutenberg|distributed proofread|pglaf)(?:(?!</\1>).)*?</\1>\s*", "", text, flags=re.I | re.S)
    return text


def clean_contents(text):
    # An entry of the contents that names it leads to what was taken out
    text = re.sub(r"<li\b[^>]*>\s*<a\b[^>]*>(?:(?!</a>).)*?gutenberg(?:(?!</a>).)*?</a>\s*</li>\s*", "", text, flags=re.I | re.S)
    text = re.sub(r"<navPoint\b[^>]*>\s*<navLabel>\s*<text>(?:(?!</text>).)*?gutenberg(?:(?!</text>).)*?</text>\s*</navLabel>\s*<content\b[^>]*/>\s*</navPoint>\s*", "", text, flags=re.I | re.S)
    return text


def clean_package(text, slug):
    # Its tool's notes to itself, and the name it gave the first page
    text = re.sub(r"<!--.*?-->\s*", "", text, flags=re.S)
    text = text.replace('"pg-header"', '"front"').replace('"pg-footer"', '"back"')
    text = re.sub(r"(<dc:identifier\b[^>]*>)[^<]*gutenberg[^<]*(</dc:identifier>)", r"\1urn:zyperos:books:%s\2" % slug, text, flags=re.I)
    text = re.sub(r"\s*<dc:(?:source|publisher|contributor|rights)\b[^>]*>[^<]*(?:gutenberg|pglaf)[^<]*</dc:\w+>", "", text, flags=re.I)
    text = re.sub(r"\s*<dc:source\b[^>]*>[^<]*</dc:source>", "", text)
    text = re.sub(r"\s*<meta\b[^>]*(?:gutenberg|pglaf)[^>]*(?:/>|>[^<]*</meta>)", "", text, flags=re.I)
    text = re.sub(r"\s*<meta\b[^>]*>[^<]*(?:gutenberg|pglaf)[^<]*</meta>", "", text, flags=re.I)
    return text


def clean_sheet(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"[^{}]*(?:pg-|pgheader|pgfooter|gutenberg)[^{}]*\{[^{}]*\}\s*", "", text, flags=re.I)


CHAPTER = re.compile(r"<body\b[^>]*>\s*<div class=\"chapter\">([^<]+)</div>\s*(?:<div class=\"sidenote\">\s*<i>([^<]+)</i>\s*</div>)?")
ENTRY = re.compile(r"<a\b[^>]*href=\"([^\"#]*)(#[^\"]*)?\"[^>]*>((?:(?!</a>).)*)</a>", re.S)


def add_chapters(files, package):
    """A file that opens with a chapter's name (<div class="chapter">, with
    the chapter's own words in the side note after it) and that the contents
    do not lead to gets its entry there: the book's maker marked no heading
    in it, so its tool listed none. The entry reads as the book's own
    printed contents do: "I. Down the Rabbit-Hole". Both lists are written
    anew, flat but for what stood under an entry before, in reading order."""
    by_name = dict(files)
    listed = by_name[package].decode("utf-8")
    hrefs = dict(re.findall(r"<item\b[^>]*?href=\"([^\"]*)\"[^>]*?id=\"([^\"]*)\"", listed))
    hrefs.update((h, i) for i, h in re.findall(r"<item\b[^>]*?id=\"([^\"]*)\"[^>]*?href=\"([^\"]*)\"", listed))
    ids = {i: h for h, i in hrefs.items()}
    order = [ids[i] for i in re.findall(r"<itemref\b[^>]*idref=\"([^\"]*)\"", listed) if i in ids]
    folder = package.rsplit("/", 1)[0] + "/" if "/" in package else ""
    nav = [n for n, d in files if n.lower().endswith(".xhtml") and b'epub:type="toc"' in d]
    ncx = [n for n, d in files if n.lower().endswith(".ncx")]
    if not nav or not ncx:
        return files
    text = by_name[nav[0]].decode("utf-8")
    toc = re.search(r"(<nav\b[^>]*epub:type=\"toc\"[^>]*>\s*)<ol>(.*?)</ol>(\s*</nav>)", text, flags=re.S)
    if not toc:
        return files
    # What is there: each entry with how deep it stands
    entries = []
    depth = 0
    for m in re.finditer(r"<ol\b[^>]*>|</ol>|" + ENTRY.pattern, "<ol>" + toc.group(2) + "</ol>", flags=re.S):
        if m.group(0).startswith("<ol"):
            depth += 1
        elif m.group(0) == "</ol>":
            depth -= 1
        else:
            entries.append([depth, m.group(1), m.group(2) or "", re.sub(r"\s+", " ", m.group(3)).strip()])
    # (an entry to a place inside a file is not one to the chapter it opens with)
    have = {e[1] for e in entries if not e[2]}
    new = []
    for href in order:
        page = by_name.get(folder + href)
        found = page and CHAPTER.search(page.decode("utf-8"))
        if not found or href in have:
            continue
        name, words = (re.sub(r"\s+", " ", g or "").strip() for g in found.groups())
        number = re.sub(r"(?i)^chapter\s+", "", name)
        new.append([1, href, "", "%s. %s" % (number, words) if words and number != name else name])
    if not new:
        return files
    # In reading order: a chapter's entry before what its file already had
    place = {h: i for i, h in enumerate(order)}
    both = sorted(enumerate(entries + new), key=lambda e: (place.get(e[1][1], len(order)), e[0] < len(entries), e[0]))
    both = [e for _, e in both]
    # What stood under an entry that is now before a chapter stands under the chapter
    for i, e in enumerate(both):
        e[0] = 1 if i == 0 else min(e[0], both[i - 1][0] + 1)

    def nested(open_list, close_list, item):
        out, at = [], 0
        for i, e in enumerate(both):
            while at < e[0]:
                out.append(open_list)
                at += 1
            out.append(item(i, e))
            after = both[i + 1][0] if i + 1 < len(both) else 0
            if after <= e[0]:
                out.append(close_list[0])
                for _ in range(e[0] - max(after, 1) if after else e[0] - 1):
                    out.append(close_list[1] + close_list[0])
                    at -= 1
        return "".join(out)

    items = nested("<ol>", ("</li>", "</ol>"), lambda i, e: '<li><a href="%s%s" id="np-%d">%s</a>' % (e[1], e[2], i + 1, e[3]))
    text = text[:toc.start()] + toc.group(1) + items + "</ol>" + toc.group(3) + text[toc.end():]
    by_name[nav[0]] = text.encode("utf-8")
    text = by_name[ncx[0]].decode("utf-8")
    points = nested("", ("</navPoint>", ""), lambda i, e: '<navPoint id="np-%d" playOrder="0"><navLabel><text>%s</text></navLabel><content src="%s%s"/>'
                    % (i + 1, e[3], e[1], e[2]))
    text = re.sub(r"(<navMap\b[^>]*>).*?(</navMap>)", lambda m: m.group(1) + points + m.group(2), text, flags=re.S)
    # Each place in the file's order, one number after another
    count = iter(range(1, 1 << 20))
    text = re.sub(r"playOrder=\"\d+\"", lambda m: 'playOrder="%d"' % next(count), text)
    by_name[ncx[0]] = text.encode("utf-8")
    return [(n, by_name[n]) for n, _ in files]


def main(src, out, slug, drop_cover):
    z = zipfile.ZipFile(src)
    files = []
    left = []
    gone = []
    package = [n for n in z.namelist() if n.lower().endswith(".opf")][0]
    listed = z.read(package).decode("utf-8")
    found = re.search(r"<dc:title\b[^>]*>([^<]*)</dc:title>", listed)
    title = found.group(1).strip() if found else slug
    cover = None
    if drop_cover:
        named = re.search(r"<meta\b[^>]*name=\"cover\"[^>]*content=\"([^\"]*)\"", listed)
        item = re.search(r"<item\b[^>]*properties=\"[^\"]*cover-image[^\"]*\"[^>]*/>", listed) \
            or (named and re.search(r"<item\b[^>]*id=\"%s\"[^>]*/>" % re.escape(named.group(1)), listed))
        if not item:
            raise SystemExit("%s: no cover to drop" % src)
        cover = re.search(r"href=\"([^\"]*)\"", item.group(0)).group(1)
    for name in z.namelist():
        data = z.read(name)
        low = name.lower()
        if cover and name.rsplit("/", 1)[-1] == cover:
            continue
        if low.endswith((".xhtml", ".html", ".htm", ".opf", ".ncx", ".css", ".xml")):
            text = data.decode("utf-8")
            if cover:
                # The cover's picture, wherever a page or the package names it
                text = re.sub(r"\s*<(?:img|image|link|item)\b[^>]*\"%s\"[^>]*/?>" % re.escape(cover), "", text)
                text = re.sub(r"\s*<meta\b[^>]*name=\"cover\"[^>]*/>", "", text)
            if low.endswith(".opf"):
                text = clean_package(text, slug)
            elif low.endswith(".css"):
                text = clean_sheet(text)
            else:
                text = clean_page(text, title)
                text = clean_contents(text)
                body = re.search(r"<body\b[^>]*>(.*)</body>", text, flags=re.S)
                if low.endswith((".xhtml", ".html", ".htm")) and body and not re.search(r"<(?:img|image)\b", body.group(1)) \
                        and not re.sub(r"<[^>]*>|\s", "", body.group(1)) and "nav" not in low and "toc" not in low:
                    # A page that held nothing of the book: it leaves the book
                    gone.append(name)
                    continue
                if low.endswith(".ncx"):
                    text = re.sub(r"(<meta\b[^>]*name=\"dtb:uid\"[^>]*content=\")[^\"]*(\")", r"\1urn:zyperos:books:%s\2" % slug, text)
                    text = re.sub(r"(content=\")[^\"]*gutenberg[^\"]*(\"[^>]*name=\"dtb:uid\")", r"\1urn:zyperos:books:%s\2" % slug, text, flags=re.I)
            for m in MARK.finditer(text):
                left.append("%s: ...%s..." % (name, re.sub(r"\s+", " ", text[max(0, m.start() - 90):m.end() + 60])))
            data = text.encode("utf-8")
        files.append((name, data))
    # A page that left is no longer listed, read, or pointed at
    for name in gone:
        short = name.rsplit("/", 1)[-1]
        fixed = []
        for other, data in files:
            low = other.lower()
            if low.endswith(".opf"):
                text = data.decode("utf-8")
                item = re.search(r"<item\b[^>]*href=\"%s\"[^>]*/>" % re.escape(short), text)
                if item:
                    ident = re.search(r"\bid=\"([^\"]*)\"", item.group(0))
                    text = text.replace(item.group(0), "")
                    if ident:
                        text = re.sub(r"\s*<itemref\b[^>]*idref=\"%s\"[^>]*/>" % re.escape(ident.group(1)), "", text)
                data = text.encode("utf-8")
            elif low.endswith((".xhtml", ".ncx")):
                text = data.decode("utf-8")
                text = re.sub(r"<li\b[^>]*>\s*<a\b[^>]*href=\"%s[^\"]*\"[^>]*>(?:(?!</a>).)*?</a>\s*</li>\s*" % re.escape(short), "", text, flags=re.S)
                text = re.sub(r"<navPoint\b[^>]*>\s*<navLabel>(?:(?!</navLabel>).)*?</navLabel>\s*<content\b[^>]*src=\"%s[^\"]*\"[^>]*/>\s*</navPoint>\s*" % re.escape(short), "", text, flags=re.S)
                data = text.encode("utf-8")
            fixed.append((other, data))
        files = fixed
    files = add_chapters(files, package)
    if left:
        sys.stderr.write("%s: its maker's name is still in it, %d times:\n  %s\n" % (src, len(left), "\n  ".join(left[:12])))
        raise SystemExit(1)
    with zipfile.ZipFile(out, "w") as w:
        for name, data in sorted(files, key=lambda f: (f[0] != "mimetype", f[0])):
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_STORED if name == "mimetype" else zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            w.writestr(info, data, compresslevel=9)
    print("%s: %d files, %d pages that were not the book's left out" % (out, len(files), len(gone)))


if __name__ == "__main__":
    if len(sys.argv) not in (4, 5) or (len(sys.argv) == 5 and sys.argv[4] != "drop-cover"):
        raise SystemExit("usage: clean-book.py IN.epub OUT.epub SLUG [drop-cover]")
    main(sys.argv[1], sys.argv[2], sys.argv[3], len(sys.argv) == 5)
