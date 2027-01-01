#!/usr/bin/env python3
"""gen.py: both sides of gl32 from gles2.list.

  gen.py LIST OUTDIR   writes gl32_api.h (types, prototypes, call numbers),
                       gen_client.inc (the 32-bit side's functions),
                       gen_server.inc (the server's readers and their table),
                       gen_fake.inc   (a GL that only writes down what it is asked: the test)
"""
import re
import sys

FLAGS = {"local", "cown", "internal", "chook", "shook", "sguard", "wait"}
SIGNED = {"GLint", "GLsizei", "GLintptr", "GLsizeiptr"}
FLOATS = {"GLfloat", "GLclampf"}
# The test's GL writes these by hand (test/fake_hand.c): they keep state
FAKE_HAND = {"glBindBuffer", "glBufferData", "glBufferSubData", "glDeleteBuffers", "glEnableVertexAttribArray",
             "glDisableVertexAttribArray", "glVertexAttribPointer", "glDrawArrays", "glDrawElements", "glGetString",
             "glGetIntegerv", "glGetFloatv", "glGetBooleanv", "glGetUniformfv", "glGetUniformiv", "glShaderSource",
             "glGetError", "glPixelStorei", "glShaderBinary", "glGetVertexAttribPointerv", "glGetProgramiv",
             "glGetActiveAttrib", "glGetAttribLocation", "glEnable"}


class Arg:
    def __init__(self, text):
        m = re.match(r"^(.*?)(\w+)\s*(?:\[(in\??|out\??|str)\s*(.*)\])?$", text.strip())
        if not m:
            sys.exit("gen.py: cannot read the argument '%s'" % text)
        self.type = m.group(1).strip()
        self.name = m.group(2)
        self.kind = (m.group(3) or "").rstrip("?")
        self.null = (m.group(3) or "").endswith("?")
        self.expr = m.group(4) or ""
        self.decl = "%s%s%s" % (self.type, "" if self.type.endswith("*") else " ", self.name)
        if "*" in self.type and not self.kind:
            self.kind = "raw"


class Call:
    def __init__(self, line, op):
        m = re.match(r"^((?:\w+ )*?)((?:const )?\w+ \*?)(\w+)\((.*)\)$", line)
        if not m:
            sys.exit("gen.py: cannot read '%s'" % line)
        self.flags = set(m.group(1).split())
        if self.flags - FLAGS:
            sys.exit("gen.py: unknown word in '%s'" % line)
        self.ret = m.group(2).strip()
        self.name = m.group(3)
        self.op = op
        self.args = [] if m.group(4).strip() == "void" else [Arg(a) for a in split(m.group(4))]
        self.local = "local" in self.flags
        if not self.local and any(a.kind == "raw" for a in self.args):
            sys.exit("gen.py: %s has a pointer with no rule" % self.name)
        self.plain = [a for a in self.args if a.kind == ""]
        self.ins = [a for a in self.args if a.kind in ("in", "str")]
        self.outs = [a for a in self.args if a.kind == "out"]
        self.wait = self.ret != "void" or bool(self.outs) or "wait" in self.flags
        self.proto = "%s%s%s(%s)" % (self.ret, "" if self.ret.endswith("*") else " ", self.name,
                                     ", ".join(a.decl for a in self.args) or "void")
        self.names = ", ".join(a.name for a in self.args)


def split(text):
    out, depth, cur = [], 0, ""
    for c in text:
        if c in "[(":
            depth += 1
        elif c in "])":
            depth -= 1
        if c == "," and depth == 0:
            out.append(cur)
            cur = ""
        else:
            cur += c
    return out + [cur]


def word(a):
    return "gl32_f(%s)" % a.name if a.type in FLOATS else "(uint32_t)%s" % a.name


def unword(a, i):
    if a.type in FLOATS:
        return "gl32_uf(gl32_rd(w + %d))" % i
    if a.type in SIGNED:
        return "(%s)(int32_t)gl32_rd(w + %d)" % (a.type, i)
    return "(%s)gl32_rd(w + %d)" % (a.type, i)


def in_size(a):
    if a.kind == "str":
        return "%s ? (int64_t)strlen((const char *)%s) + 1 : 0" % (a.name, a.name)
    return "%s ? (int64_t)(%s) : 0" % (a.name, a.expr)


def client(c):
    if c.local:
        return ""
    own = "cown" in c.flags or "internal" in c.flags
    head = ("static %s gl32_send_%s(%s)" % (c.ret, c.name, ", ".join(a.decl for a in c.args) or "void")) if own \
        else "GL32_API " + c.proto
    n_words = len(c.plain) + sum(1 for a in c.outs if a.null)
    o = [head, "{"]
    pre = []
    for a in c.ins:
        o.append("\tint64_t e_%s = %s;" % (a.name, in_size(a)))
        o.append("\tuint32_t n_%s = e_%s > 0 && e_%s < 0x7fffffff ? (uint32_t)e_%s : 0;" % ((a.name,) * 4))
    size = " + ".join(["(uint64_t)%du" % (n_words * 4)] + ["4u + GL32_PAD4(n_%s)" % a.name for a in c.ins])
    for a in c.outs:
        pre.append("\tif (!gl32_out_ok(%s)) return%s;" % (a.expr, "" if c.ret == "void" else " 0"))
    begin = "gl32_begin(%d, %s, %d)" % (c.op, size, 1 if c.wait else 0)
    o.append("\tuint32_t *w;")
    if c.ins:
        o.append("\tunsigned char *p;")
    if c.wait:
        o.append("\tconst unsigned char *a;")
    if c.ret != "void":
        o.append("\t%s rv;" % c.ret)
    o.append("")
    o += pre
    o.append("\tif (!(w = %s)) return%s;" % (begin, "" if c.ret == "void" else " 0"))
    if "chook" in c.flags:
        o.append("\tgl32_c_%s(%s);" % (c.name, c.names))
    i = 0
    for a in c.plain:
        o.append("\tw[%d] = %s;" % (i, word(a)))
        i += 1
    for a in c.outs:
        if a.null:
            o.append("\tw[%d] = %s != NULL;" % (i, a.name))
            i += 1
    if c.ins:
        o.append("\tp = (unsigned char *)(w + %d);" % n_words)
    for a in c.ins:
        o.append("\tp = gl32_put(p, %s, n_%s);" % (a.name, a.name))
    if not c.wait:
        o.append("\tgl32_end();")
    else:
        o.append("\ta = gl32_end();")
        if c.ret != "void":
            o.append("\tif (!a) return 0;")
            o.append("\trv = (%s)gl32_word(a);" % c.ret)
            o.append("\ta += 4;")
        else:
            o.append("\tif (!a) return;")
        for a in c.outs:
            o.append("\t{")
            o.append("\t\tint64_t e = (%s);" % a.expr)
            o.append("\t\tuint32_t n = e > 0 ? (uint32_t)e : 0;")
            o.append("")
            o.append("\t\tif (%s) memcpy(%s, a, n);" % (a.name, a.name))
            o.append("\t\ta += GL32_PAD4(n);")
            o.append("\t}")
        if c.ret != "void":
            o.append("\treturn rv;")
    o.append("}")
    return "\n".join(o) + "\n\n"


def server(c):
    if c.local:
        return ""
    n_words = len(c.plain) + sum(1 for a in c.outs if a.null)
    o = ["static int gl32_r_%s(const uint32_t *w, const unsigned char *end, unsigned char *ans, unsigned char *ans_end)" % c.name, "{"]
    i = 0
    decl, body = [], []
    for a in c.plain:
        decl.append("\t%s %s;" % (a.type, a.name))
        body.append("\t%s = %s;" % (a.name, unword(a, i)))
        i += 1
    for a in c.outs:
        decl.append("\t%s = NULL;" % a.decl)
        if a.null:
            decl.append("\tuint32_t want_%s;" % a.name)
            body.append("\twant_%s = gl32_rd(w + %d);" % (a.name, i))
            i += 1
    for a in c.ins:
        decl.append("\tconst void *%s;" % a.name)
        decl.append("\tuint32_t n_%s;" % a.name)
    if c.ins:
        decl.append("\tconst unsigned char *p = (const unsigned char *)(w + %d);" % n_words)
    if c.ret != "void":
        decl.append("\tunsigned char *rv_at;")
    o += decl
    o.append("")
    o.append("\tif ((const unsigned char *)(w + %d) > end) return -1;" % n_words)
    o += body
    for a in c.ins:
        o.append("\tif (!(p = gl32_get(p, end, &%s, &n_%s))) return -1;" % (a.name, a.name))
    for a in c.ins:
        if a.kind == "str":
            o.append("\tif (%s && (!n_%s || ((const char *)%s)[n_%s - 1])) return -1;" % ((a.name,) * 4))
            if not a.null:
                o.append("\tif (!%s) return -2;" % a.name)
        else:
            o.append("\t{")
            o.append("\t\tint64_t e = (%s);" % a.expr)
            o.append("")
            if a.null:
                o.append("\t\tif (%s && (e < 0 || (uint64_t)e > n_%s)) return -2;" % (a.name, a.name))
            else:
                o.append("\t\tif (e < 0 || (e > 0 && (!%s || (uint64_t)e > n_%s))) return -2;" % (a.name, a.name))
            o.append("\t}")
    if c.ret != "void":
        o.append("\tif (ans_end - ans < 4) return -1;")
        o.append("\trv_at = ans;")
        o.append("\tans += 4;")
    for a in c.outs:
        o.append("\t{")
        o.append("\t\tint64_t e = (%s);" % a.expr)
        o.append("\t\tuint32_t n = e > 0 ? (uint32_t)e : 0;")
        o.append("")
        o.append("\t\tif (e < 0 || e > ans_end - ans - 8) return -2;")
        o.append("\t\tmemset(ans, 0, n);")
        o.append("\t\t%s%s = (%s)ans;" % ("if (want_%s) " % a.name if a.null else "", a.name, a.type))
        o.append("\t\tans += GL32_PAD4(n);")
        o.append("\t}")
    # A string is checked for its end and then read again by the driver: both
    # on a copy of this program's own, which the other side cannot change
    strs = [a for a in c.ins if a.kind == "str"]
    for a in strs:
        o.append("\tif (%s && !(%s = gl32_own(%s, n_%s))) return -2;" % (a.name, a.name, a.name, a.name))
    cast = lambda a: "(%s)%s" % (a.type, a.name) if a.kind in ("in", "str") else a.name
    # sguard: the server's own function decides whether the driver is called
    call = "%s%s(%s)" % ("gl32_g_" if "sguard" in c.flags else "", c.name, ", ".join(cast(a) for a in c.args))
    if c.ret != "void":
        o.append("\tgl32_wr(rv_at, (uint32_t)%s);" % call)
    else:
        o.append("\t%s;" % call)
    if "shook" in c.flags:
        o.append("\tgl32_s_%s(%s);" % (c.name, ", ".join(cast(a) for a in c.args)))
    for a in strs:
        o.append("\tfree((void *)(uintptr_t)%s);" % a.name)
    if not c.outs and c.ret == "void":
        o.append("\t(void)ans; (void)ans_end;")
    o.append("\treturn 0;")
    o.append("}")
    return "\n".join(o) + "\n\n"


def fake(c):
    if "internal" in c.flags or c.name in FAKE_HAND:
        return ""
    o = [c.proto, "{", "\tfake_name(\"%s\");" % c.name]
    for a in c.args:
        if a.kind == "":
            o.append("\tfake_%s(%s);" % ("f" if a.type in FLOATS else "u", a.name))
        elif a.kind in ("in", "str"):
            o.append("\t{ int64_t e = %s; fake_blob(%s, e > 0 ? (size_t)e : 0); }" % (in_size(a), a.name))
        elif a.kind == "out":
            o.append("\t{ int64_t e = (%s); if (%s) fake_fill(%s, e > 0 ? (size_t)e : 0); }" % (a.expr, a.name, a.name))
    o.append("\tfake_done();")
    if c.ret != "void":
        o.append("\treturn (%s)fake_ret();" % c.ret)
    o.append("}")
    return "\n".join(o) + "\n\n"


def main():
    lines = [l.strip() for l in open(sys.argv[1]) if l.strip() and not l.startswith("#")]
    calls = [Call(l, i) for i, l in enumerate(lines)]
    out = sys.argv[2]
    note = "/* Made by gen.py from gles2.list. Do not edit. */\n"
    with open(out + "/gl32_api.h", "w") as f:
        f.write(note + "#ifndef GL32_API_H\n#define GL32_API_H\n#include <stddef.h>\n#include <stdint.h>\n")
        f.write("#ifndef GL32_CALLS_ONLY\n")
        f.write("typedef unsigned int GLenum, GLuint, GLbitfield;\ntypedef int GLint, GLsizei;\n"
                "typedef unsigned char GLboolean, GLubyte;\ntypedef short GLshort;\ntypedef unsigned short GLushort;\ntypedef char GLchar;\ntypedef float GLfloat, GLclampf;\n"
                "typedef void GLvoid;\ntypedef ptrdiff_t GLintptr, GLsizeiptr;\n")
        f.write("#ifndef GL32_API\n#define GL32_API\n#endif\n")
        for c in calls:
            if "internal" not in c.flags:
                f.write("GL32_API %s;\n" % c.proto)
        f.write("#endif\n#define GL32_CALLS %d\n" % len(calls))
        # Each call's number in a record, for the test that writes records by hand
        for c in calls:
            f.write("#define GL32_OP_%s %d\n" % (c.name, c.op))
        f.write("#endif\n")
    with open(out + "/gen_client.inc", "w") as f:
        f.write(note + "".join(client(c) for c in calls))
    with open(out + "/gen_server.inc", "w") as f:
        f.write(note + "".join(server(c) for c in calls))
        f.write("typedef int (*gl32_reader)(const uint32_t *, const unsigned char *, unsigned char *, unsigned char *);\n")
        f.write("static const gl32_reader gl32_readers[GL32_CALLS] = {\n")
        for c in calls:
            f.write("\t%s,\n" % ("NULL" if c.local else "gl32_r_" + c.name))
        f.write("};\nstatic const char *const gl32_names[GL32_CALLS] = {\n")
        for c in calls:
            f.write("\t\"%s\",\n" % c.name)
        f.write("};\n")
    with open(out + "/gen_fake.inc", "w") as f:
        f.write(note + "".join(fake(c) for c in calls))
    print("gen.py: %d calls, %d local, %d waiting" % (len(calls), sum(c.local for c in calls),
                                                      sum(c.wait and not c.local for c in calls)))


main()
