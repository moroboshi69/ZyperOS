#!/usr/bin/env python3
"""Does every translated text fit the C buffer it is written into?

    python3 tools/i18n-fit.py         fails, naming the buffer, the string and
                                      the bytes each language needs
    python3 tools/i18n-fit.py --list  also what it sized and what it could not

A buffer sized for English cuts another language, in UTF-8 often in the middle
of a letter (make check-strings; the screen's width is check-i18n-shots').

Two parts, each against every language of res/strings:

1. What the source says by itself: an snprintf with a T() or TN() in it, into a
   char array this can size, following a buffer that was passed as a parameter
   back to its callers. A %d counts as three digits; a %s that is not a
   translated string counts as nothing (names and paths are cut by design).
2. COMPOSED, below: what the source puts together where this cannot see it.
"""
import ast
import math
import operator
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import i18n  # noqa: E402

# ---- what the source cannot say ---------------------------------------------
#
# Add a line when a translated text reaches a buffer through a variable (a
# table of string IDs, a format chosen first, a buffer copied again): the file,
# the declaration with its size in the group, and what goes in, piece by piece.
# A piece is a string ID, a tuple of alternatives (the longest counts) or other
# text. A line that no longer matches its file fails, so it cannot go stale.

# a port's d-pad says four of its keymap's words (KEY_WORD, src/controls.c)
KEY = ("controls.space", "controls.key_arrows", "controls.click", "controls.right_click",
       "controls.middle_click", "controls.arrow.up", "controls.arrow.down",
       "controls.arrow.left", "controls.arrow.right")
DPAD = [KEY, "/", KEY, "/", KEY, "/", KEY]
# the d-pad as an extra page's button (EXTRAS, src/controls.c)
EXTRA_KEY = ("controls.select_dpad", "controls.key.dpad")
SIGNAL = [("wifimenu.signal_connected", "wifimenu.signal_saved", "wifimenu.signal_open"),
          ("wifimenu.strong", "wifimenu.good", "wifimenu.weak")]
# why the File Transfer page's update routes refused (xfer_update)
WHY = ("sysupdate.no_program", "sysupdate.no_system_update", "sysupdate.no_release_key",
       "sysupdate.busy", "sysupdate.busy_already", "sysupdate.not_update_file",
       "sysupdate.name_too_long", "sysupdate.send_files_first")

COMPOSED = [
    ("src/controls.c", r"char dpad\[(\w+)\];", DPAD),
    ("src/controls.c", r"char val\[(\w+)\]; int pair; \} crow;", ["controls.turbo"] + DPAD),
    ("src/controls.h", r"char val\[CTL_MAX_ROWS\]\[(\w+)\];", ["controls.turbo"] + DPAD),
    ("src/controls.c", r"char key\[(\w+)\]; char val\[\w+\]; int pair; \} crow;", [EXTRA_KEY]),
    ("src/controls.h", r"char key\[CTL_MAX_ROWS\]\[(\w+)\];", [EXTRA_KEY]),
    ("src/wifi_menu.h", r"char\s+vals\[WIFI_MAX_NETS\]\[(\w+)\];", SIGNAL),
    ("src/hare.c", r"part\[XFER_PATH_MAX \+ 8\], why\[(\w+)\]", [WHY]),
    ("src/xfer_screen.c", r'no\[(\w+)\] = ""', [WHY]),
    # and as that page reads it, under the status line
    ("src/httpd.c", r"char buf\[(\w+)\];\s+int n;\s+if \(r->replied\)",
     ["500 Internal Server Error\n", WHY, "\n"]),
]

NUMBER = 3              # digits a %d is counted as
ARITHMETIC = {ast.Add: operator.add, ast.Sub: operator.sub, ast.Mult: operator.mul, ast.Div: operator.floordiv}
CONVERSION = re.compile(r"%(?:\d+\$)?[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:hh|h|ll|l|z)?([a-zA-Z%])")


def bytes_of(text):
    """The bytes text takes, its translated %s arguments not counted"""
    def sub(m):
        kind = m.group(1)
        if kind in "diuf":
            return "9" * NUMBER
        return "%" if kind == "%" else "9" if kind == "c" else ""
    return len(CONVERSION.sub(sub, text).encode())


class Strings:
    def __init__(self):
        errors = []
        self.all = {s.id: s for s in i18n.parse(errors)}
        if errors:
            raise SystemExit("\n".join(errors))
        self.codes = [c for c in i18n.CODES if any(c in s.text for s in self.all.values())]
        self.by_name = {i18n.cname(sid): sid for sid in self.all}

    def size(self, sid, code):
        s = self.all[sid]
        forms = (0, 1) if s.plural else (0,)
        return max(bytes_of(i18n.get(s, code, f)) for f in forms)


# ---- the C source -------------------------------------------------------------

def strip_comments(t):
    pattern = r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\''
    return re.sub(pattern, lambda m: m.group(0) if m.group(0)[0] in "\"'"
                  else re.sub(r"[^\n]", " ", m.group(0)), t, flags=re.S)


def closing(t, i):
    """The index of the bracket that closes the one at t[i]"""
    depth, q = 0, ""
    while i < len(t):
        c = t[i]
        if q:
            if c == "\\":
                i += 1
            elif c == q:
                q = ""
        elif c in "\"'":
            q = c
        elif c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if not depth:
                return i
        i += 1
    return len(t) - 1


def split(t, sep):
    """t cut at sep, outside every bracket and string"""
    out, depth, q, cur, i = [], 0, "", "", 0
    while i < len(t):
        c = t[i]
        if q:
            if c == "\\":
                cur += c
                i += 1
                c = t[i]
            elif c == q:
                q = ""
        elif c in "\"'":
            q = c
        elif c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        if c == sep and not depth and not q:
            out.append(cur.strip())
            cur = ""
        else:
            cur += c
        i += 1
    return out + [cur.strip()]


FUNCTION = re.compile(r"^(static\s+)?(?:[A-Za-z_]\w*[\s*]+)+(\w+)\s*\(([^;{}]*)\)\s*\{", re.M)
DECLARATOR = re.compile(r"\s*((?:\*\s*(?:const\s+)?)*)(\w+)\s*((?:\[[^\]]*\]\s*)*)")


def arithmetic(node):
    """The value of a size written with whole numbers, + - * / and brackets"""
    if isinstance(node, ast.Constant) and type(node.value) is int:
        return node.value
    if isinstance(node, ast.BinOp):
        return ARITHMETIC[type(node.op)](arithmetic(node.left), arithmetic(node.right))
    raise ValueError("not a size")


class Source:
    def __init__(self):
        self.text = {}
        for base, _, files in os.walk(os.path.join(ROOT, "src")):
            for f in sorted(files):
                if f.endswith((".c", ".h")) and not f.startswith("i18n"):
                    path = os.path.join(base, f)
                    rel = os.path.relpath(path, ROOT)
                    with open(path, encoding="utf-8", errors="replace") as fh:
                        self.text[rel] = strip_comments(fh.read())
        self.numbers = {}
        self.types = {}          # (file, name) -> {member: (type, dims, stars)}
        self.variables = {}      # (file, name) -> (type, dims, stars)
        self.functions = {}
        for f, t in self.text.items():
            self.read_numbers(t)
        for f, t in self.text.items():
            self.read_structs(f, t)
            self.functions[f] = [(m.start(), closing(t, m.end() - 1), m.group(2), split(m.group(3), ","),
                                  bool(m.group(1))) for m in FUNCTION.finditer(t)]
        self.type_names = {"char"} | {name for _, name in self.types}

    def read_numbers(self, t):
        for m in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+([^\n]+)$", t, re.M):
            self.numbers.setdefault(m.group(1), m.group(2).strip())
        for m in re.finditer(r"\benum\b\s*\w*\s*\{([^{}]*)\}", t):
            last = "-1"
            for item in split(m.group(1), ","):
                em = re.match(r"(\w+)\s*(?:=\s*(.+))?$", item, re.S)
                if em:
                    last = em.group(2) or "(%s) + 1" % last
                    self.numbers.setdefault(em.group(1), last)

    def value(self, expr, seen=()):
        def name(m):
            n = m.group(0)
            if n in seen or n not in self.numbers:
                raise ValueError(n)
            return str(self.value(self.numbers[n], seen + (n,)))
        try:
            expr = re.sub(r"\b[A-Za-z_]\w*\b", name, expr)
            return arithmetic(ast.parse(expr.strip(), mode="eval").body)
        except (ValueError, SyntaxError, KeyError, ZeroDivisionError):
            return None

    def members(self, f, body, anon):
        out = {}
        body = re.sub(r"^[ \t]*#[^\n]*$", "", body, flags=re.M)
        for k, statement in enumerate(split(body, ";")):
            m = re.match(r"(?:const\s+)?(?:struct|union)\s*\w*\s*\{", statement)
            if m:
                end = closing(statement, m.end() - 1)
                kind = "%s.%d" % (anon, k)
                self.types[f, kind] = self.members(f, statement[m.end():end], kind)
                rest = statement[end + 1:]
            else:
                m = re.match(r"(?:(?:const|volatile|unsigned|signed|static)\s+)*(?:struct\s+)?(\w+)\b(.*)$",
                             statement, re.S)
                if not m:
                    continue
                kind, rest = m.group(1), m.group(2)
            for d in split(rest, ","):
                dm = DECLARATOR.match(d)
                if dm:
                    out[dm.group(2)] = (kind, re.findall(r"\[([^\]]*)\]", dm.group(3)), dm.group(1).count("*"))
        return out

    def read_structs(self, f, t):
        for m in re.finditer(r"\bstruct\b[ \t]*(\w*)\s*\{", t):
            end = closing(t, m.end() - 1)
            anon = "struct@%d" % m.start()
            members = self.members(f, t[m.end():end], anon)
            if m.group(1):
                self.types[f, m.group(1)] = members
            after = t[end + 1:t.find(";", end) if t.find(";", end) >= 0 else len(t)]
            typedef = re.search(r"\btypedef\s*$", t[max(0, m.start() - 20):m.start()])
            for d in split(after, ","):
                dm = DECLARATOR.match(d)
                if not dm:
                    continue
                if typedef:
                    self.types[f, dm.group(2)] = members
                else:
                    self.types[f, anon] = members
                    self.variables[f, dm.group(2)] = (anon, re.findall(r"\[([^\]]*)\]", dm.group(3)),
                                                      dm.group(1).count("*"))

    def type(self, f, name):
        if (f, name) in self.types:
            return self.types[f, name]
        for header_first in (True, False):
            for (g, n), members in self.types.items():
                if n == name and g.endswith(".h") == header_first:
                    return members
        return None

    def function_at(self, f, pos):
        for fn in self.functions[f]:
            if fn[0] <= pos <= fn[1]:
                return fn
        return None

    def declaration(self, f, pos, name):
        """(type, dims, stars) of the variable name, as seen at pos in f"""
        fn = self.function_at(f, pos)
        scopes = [(f, self.text[f][fn[0]:pos])] if fn else []
        scopes.append((f, self.top_level(f)))
        scopes += [(g, self.top_level(g)) for g in self.text if g.endswith(".h")]
        for g, scope in scopes:
            found = None
            if name not in scope:
                continue
            for m in re.finditer(r"%s(?<![\w.>]%s)\b\s*((?:\[[^\]]*\]\s*)*)(?=[;=,)])" % (name, name), scope):
                found = self.declared(scope, m) or found
            if found:
                return found
            if (g, name) in self.variables:
                return self.variables[g, name]
        return None

    def declared(self, scope, m):
        """The declaration m's name ends, if it is one: back from it over the
        declarators before it to the type"""
        start = max(scope.rfind(c, 0, m.start()) for c in ";{}(")
        parts = split(scope[start + 1:m.start()], ",")
        stars = len(re.search(r"([\s*]*)$", parts[-1]).group(1).replace(" ", "").strip())
        for k, part in enumerate(reversed(parts)):
            part = re.sub(r"^[ \t]*#[^\n]*$", "", part, flags=re.M)
            if not part.strip(" \t\n*"):
                continue          # the space, or the stars, after a comma
            typed = re.match(r"\s*(?:(?:static|const|extern|unsigned|signed|volatile)\s+)*(?:struct\s+)?"
                             r"([A-Za-z_]\w*)(?=[\s*]|$)(?:\s+const\b)?", part)
            # the name's own part ends at the type; an earlier one names a
            # declarator after it (a variable may be called as a type is)
            if typed and typed.group(1) in self.type_names and (not k or part[typed.end():].strip()):
                return typed.group(1), re.findall(r"\[([^\]]*)\]", m.group(1)), stars
            if not DECLARATOR.fullmatch(part.split("=")[0].strip() or "-"):
                return None
        return None

    def top_level(self, f):
        """f without the bodies of its functions"""
        if not hasattr(self, "tops"):
            self.tops = {}
        if f not in self.tops:
            t, out, at = self.text[f], [], 0
            for start, end, *_ in self.functions[f]:
                if start >= at:
                    out.append(t[at:start])
                    at = end + 1
            self.tops[f] = "".join(out) + t[at:]
        return self.tops[f]

    def size_of(self, f, pos, expr):
        """The bytes of the char array expr names at pos in f, or None"""
        expr = split(split(expr.strip().lstrip("&"), "+")[0], "-")[0] if "->" not in expr else \
            split(expr.strip().lstrip("&"), "+")[0]
        m = re.match(r"\(?\s*([A-Za-z_]\w*)", expr)
        if not m:
            return None
        found = self.declaration(f, pos, m.group(1))
        if not found:
            return None
        kind, dims, stars = found
        rest = expr[m.end():].strip()
        while rest:
            if rest.startswith("["):
                end = closing(rest, 0)
                if dims:
                    dims = dims[1:]
                elif stars:
                    stars -= 1
                else:
                    return None
                rest = rest[end + 1:].strip()
                continue
            op = re.match(r"(->|\.)\s*(\w+)", rest)
            members = self.type(f, kind) if op else None
            if not members or op.group(2) not in members:
                return None
            kind, dims, stars = members[op.group(2)]
            rest = rest[op.end():].strip()
        if kind != "char" or stars or not dims:
            return None
        # a dimension may be another buffer's sizeof
        sizes = [self.size_of(f, pos, d.strip()[6:].strip(" ()")) if d.strip().startswith("sizeof")
                 else self.value(d) for d in dims]
        return None if None in sizes else math.prod(sizes)

    def buffers(self, f, pos, dst, depth=0):
        """[(bytes, where)] of the buffers dst can be at pos in f"""
        size = self.size_of(f, pos, dst)
        if size:
            return [(size, "%s:%d %s" % (f, self.line(f, pos), dst))]
        fn = self.function_at(f, pos)
        root = re.match(r"\s*([A-Za-z_]\w*)\s*(?:\+|$)", dst)
        if not fn or not root or depth > 2:
            return []
        start, end, name, params, static = fn
        names = [re.sub(r"\[.*", "", p).split()[-1].lstrip("*") if p.split() else "" for p in params]
        if root.group(1) not in names:
            return []
        index, out = names.index(root.group(1)), []
        for g, t in self.text.items():
            if static and g != f:
                continue
            if name not in t:
                continue
            for m in re.finditer(r"%s(?<![\w.>]%s)\s*\(" % (name, name), t):
                caller = self.function_at(g, m.start())
                if not caller:
                    continue
                args = split(t[m.end():closing(t, m.end() - 1)], ",")
                if index < len(args) and args[index] != "NULL":
                    out += self.buffers(g, m.start(), args[index], depth + 1)
        return out

    def line(self, f, pos):
        return self.text[f].count("\n", 0, pos) + 1


# ---- the two parts --------------------------------------------------------------

def ids_in(strings, expr):
    """The string IDs of expr's T() and TN() calls"""
    out = []
    for m in re.finditer(r"\bT(N?)\(", expr):
        inside = expr[m.end():closing(expr, m.end() - 1)]
        if m.group(1):
            inside = split(inside, ",")[0]
        out += [strings.by_name[x] for x in re.findall(r"\bS_\w+", inside) if x in strings.by_name]
    return out


def literal(expr):
    parts = re.findall(r'"((?:\\.|[^"\\])*)"', expr)
    return "".join(parts).replace("\\n", "\n").replace('\\"', '"') if expr.startswith('"') else ""


def calls(source, strings):
    """(what, need per language, buffer expression, file, position)"""
    for f, t in source.text.items():
        for m in re.finditer(r"\bsnprintf\s*\(", t):
            args = split(t[m.end():closing(t, m.end() - 1)], ",")
            if len(args) < 3 or not source.function_at(f, m.start()):
                continue
            fmt, rest = ids_in(strings, args[2]), [ids_in(strings, a) for a in args[3:]]
            if not fmt and not any(rest):
                continue
            need = {}
            for code in strings.codes:
                total = max(strings.size(i, code) for i in fmt) if fmt else bytes_of(literal(args[2]))
                total += sum(max(strings.size(i, code) for i in ids) for ids in rest if ids)
                need[code] = total + 1
            what = ", ".join(fmt + [i for ids in rest for i in ids])
            yield what, need, args[0], f, m.start()


def composed(source, strings):
    for f, declaration, pieces in COMPOSED:
        t = source.text.get(f)
        found = list(re.finditer(declaration, t)) if t else []
        size = source.value(found[0].group(1)) if len(found) == 1 else None
        if not size:
            raise SystemExit("i18n-fit: COMPOSED: %r matches %d lines of %s; give it the one declaration"
                             % (declaration, len(found), f))
        need, what = {code: 1 for code in strings.codes}, []
        for piece in pieces:
            options = piece if isinstance(piece, tuple) else (piece,)
            ids = [p for p in options if p in strings.all]
            missing = [p for p in options if p not in strings.all and re.match(r"[a-z0-9_]+\.[a-z0-9_.]+$", p)]
            if missing:
                raise SystemExit("i18n-fit: COMPOSED: no string %s" % ", ".join(missing))
            for code in strings.codes:
                need[code] += max(strings.size(i, code) for i in ids) if ids else max(len(p.encode()) for p in options)
            what += [i for i in ids if i not in what]
        yield ", ".join(what), need, size, "%s:%d" % (f, source.line(f, found[0].start()))


def main():
    strings, source = Strings(), Source()
    listing = "--list" in sys.argv[1:]
    failures, sized, unsized = [], [], []
    for what, need, dst, f, pos in calls(source, strings):
        where = "%s:%d" % (f, source.line(f, pos))
        buffers = source.buffers(f, pos, dst)
        if not buffers:
            unsized.append("%s %s (%s)" % (where, dst, what))
            continue
        size, owner = min(buffers)
        sized.append("%s %s[%d] %s" % (where, dst, size, what))
        over = {c: n for c, n in need.items() if n > size}
        if over:
            failures.append((where, "%s, %d bytes (%s)" % (dst, size, owner), what, over))
    for what, need, size, where in composed(source, strings):
        sized.append("%s COMPOSED[%d] %s" % (where, size, what))
        over = {c: n for c, n in need.items() if n > size}
        if over:
            failures.append((where, "%d bytes" % size, what, over))
    if listing:
        print("\n".join(["sized:"] + sized + ["not sized:"] + unsized))
    for where, buffer, what, over in failures:
        print("%s: %s is too small for %s: %s" %
              (where, buffer, what, ", ".join("%s needs %d" % (c, n) for c, n in sorted(over.items()))))
    print("i18n-fit: %d texts into a sized buffer, %d not sized, %d too small (%d languages)"
          % (len(sized), len(unsized), len(failures), len(strings.codes)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
