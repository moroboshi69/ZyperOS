#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The libraries an app carries as source: parts/<name>/ with a library's
files as its makers gave them, and parts/<name>.part, which says how to
compile them (sdk/docs/libraries.md).

    zyper-parts.py check DIR LICENSES
                              every part of the app in DIR held to the rules:
                              a line a part and 0, or what is wrong, a line
                              each, and 1. LICENSES is the list of open
                              licenses (sdk/licenses.txt).
    zyper-parts.py make DIR KIND OUT
                              the makefile that compiles them, into OUT. It
                              is run in DIR, and what it makes is in
                              build/parts/KIND/: a <name>.a each.
    zyper-parts.py archives DIR KIND
                              those archives, a line each, from DIR
    zyper-parts.py headers DIR
                              the folders of headers the app sees, a line
                              each, from DIR

A .part file is read and never run: it names files, folders and defines, in
letters that mean nothing to a shell or to make, so a build of somebody
else's app runs the compiler and nothing else. It needs Python alone.
"""
import fnmatch
import hashlib
import os
import re
import shutil
import stat
import sys

FIRST = 'zyper-part 1'
NAME = re.compile(r'[a-z0-9][a-z0-9-]{0,31}')
# A path under the part's folder: each piece starts with a letter, a digit or
# _, so there is no .., no hidden file, no option and nothing absolute
PIECE = re.compile(r'[A-Za-z0-9_][A-Za-z0-9._+-]*')
GLOB = re.compile(r'[A-Za-z0-9_*][A-Za-z0-9._+*-]*')
DEFINE = re.compile(r'[A-Za-z_][A-Za-z0-9_]*(=([A-Za-z0-9._+/:-]*|"[A-Za-z0-9 ._+/:-]*"))?')
TEXT = re.compile(r'[!-~]+( [!-~]+)*')
SOURCE = re.compile(r'https://[a-z0-9.-]+(/[!-~]*)?')
FILE_MOST = 64 * 1024
LINE_MOST = 255
# More than the largest TLS library has
SOURCES_MOST = 4096
PARTS_MOST = 32
ONCE = ('license', 'source', 'version')
KEYS = ONCE + ('needs', 'files', 'without', 'headers', 'include', 'define')
# For a part's code, which is its makers' and not the app's: no warnings
CFLAGS = '-std=gnu11 -O2 -w'


class Part:
    def __init__(self, name):
        self.name = name
        self.once = {}
        self.needs, self.headers, self.include, self.defines, self.sources = [], [], [], [], []
        # Its files with their size, the time they say and the time this
        # computer got them, which no archive carries: objects that came with an
        # app are never what its files make here
        self.state = []


def path_ok(path, piece=PIECE):
    pieces = path.split('/')
    return all(piece.fullmatch(p) for p in pieces)


def entries(root):
    """The files under a folder, as paths from it, and what is no file or
    folder. Through no link, and nothing is opened."""
    files, odd, todo = [], [], ['']
    while todo:
        rel = todo.pop()
        with os.scandir(os.path.join(root, rel)) as it:
            for e in it:
                path = rel + '/' + e.name if rel else e.name
                mode = e.stat(follow_symlinks=False).st_mode
                if stat.S_ISDIR(mode):
                    todo.append(path)
                elif stat.S_ISREG(mode):
                    files.append(path)
                else:
                    odd.append(path)
    return sorted(files), sorted(odd)


def matching(files, pattern):
    """The files a pattern names: * is any letters inside one folder's names"""
    want = pattern.split('/')
    return [f for f in files
            if len(f.split('/')) == len(want) and
            all(fnmatch.fnmatchcase(a, b) for a, b in zip(f.split('/'), want))]


def read_part(top, name, bad):
    where = 'parts/%s.part' % name
    part = Part(name)

    def no(line, what):
        bad.append('%s:%d: %s' % (where, line, what))

    path = os.path.join(top, name + '.part')
    if not stat.S_ISREG(os.lstat(path).st_mode):
        bad.append('%s: it is no file' % where)
        return part
    with open(path, 'rb') as f:
        data = f.read(FILE_MOST + 1)
    if len(data) > FILE_MOST:
        bad.append('%s: more than %d bytes' % (where, FILE_MOST))
        return part
    lines = data.decode('utf-8', 'replace').split('\n')
    if lines[0] != FIRST:
        no(1, 'the first line is "%s"' % FIRST)
        return part
    folder = os.path.join(top, name)
    files, odd = entries(folder)
    for f in files:
        st = os.lstat(os.path.join(folder, f))
        part.state.append('%s %d %d %d' % (ascii(f), st.st_size, st.st_mtime_ns, st.st_ctime_ns))
    for f in odd:
        bad.append('parts/%s/%s: a part holds files and folders alone' % (name, f))
    want, without = {}, set()
    for at, line in enumerate(lines[1:], 2):
        if not line or line.startswith('#'):
            continue
        key, _, value = line.partition(' ')
        if len(line) > LINE_MOST:
            no(at, 'more than %d characters' % LINE_MOST)
        elif key not in KEYS:
            no(at, 'no key "%s": a part has %s' % (key[:32], ', '.join(KEYS)))
        elif not TEXT.fullmatch(value):
            no(at, '%s has no value, or a space or a letter too many' % key)
        elif key in ONCE:
            if key in part.once:
                no(at, 'a second %s' % key)
            elif key == 'source' and not SOURCE.fullmatch(value):
                no(at, 'the source is an https:// address')
            part.once[key] = value
        elif key == 'needs':
            if not NAME.fullmatch(value) or value == name:
                no(at, 'needs another part\'s name')
            elif value not in part.needs:
                part.needs.append(value)
        elif key in ('files', 'without'):
            if not path_ok(value, GLOB):
                no(at, 'a path inside parts/%s, with * for any letters of a name' % name)
                continue
            found = matching(files, value)
            if not found:
                no(at, 'no file of parts/%s is named by "%s"' % (name, value))
            elif key == 'without':
                without.update(found)
            else:
                for f in found:
                    want.setdefault(f, at)
        elif key in ('headers', 'include'):
            if value != '.' and not path_ok(value):
                no(at, 'a folder inside parts/%s, or . for the part\'s own' % name)
            elif not os.path.isdir(os.path.join(folder, value)):
                no(at, 'no folder "%s" in parts/%s' % (value, name))
            else:
                at_dir = 'parts/' + name if value == '.' else 'parts/%s/%s' % (name, value)
                (part.headers if key == 'headers' else part.include).append(at_dir)
        elif not DEFINE.fullmatch(value):
            no(at, 'a define is NAME, NAME=VALUE or NAME="VALUE", of letters, digits and . _ + / : -')
        else:
            part.defines.append(value)
    for key in ONCE:
        if key not in part.once:
            bad.append('%s: no %s line' % (where, key))
    for f, at in sorted(want.items()):
        if f in without:
            continue
        if not f.endswith('.c'):
            no(at, '"%s" is no .c file: zyper compiles C alone' % f[:80])
        elif not path_ok(f):
            no(at, '"%s" is a name zyper does not take: letters, digits, . _ + and -' % f[:80])
        else:
            part.sources.append(f)
    if not part.sources and not bad:
        bad.append('%s: no files line leaves a .c file to compile' % where)
    if len(part.sources) > SOURCES_MOST:
        bad.append('%s: %d files, and a part is %d at most' % (where, len(part.sources), SOURCES_MOST))
    return part


def parts_of(app):
    """The app's parts, in their names' order, and what is wrong with them"""
    top, bad, parts = os.path.join(app, 'parts'), [], []
    try:
        st = os.lstat(top)
    except FileNotFoundError:
        return parts, bad
    if not stat.S_ISDIR(st.st_mode):
        return parts, ['parts: it is no folder']
    folders, files = set(), set()
    for name in sorted(os.listdir(top)):
        if name == '.DS_Store' or name.startswith('._'):
            continue
        mode = os.lstat(os.path.join(top, name)).st_mode
        base = name if stat.S_ISDIR(mode) else name[:-5]
        if not NAME.fullmatch(base) or (not stat.S_ISDIR(mode) and not name.endswith('.part')):
            bad.append('parts/%s: a part is a folder and its .part file, named in lower case letters, digits and dashes'
                       % ascii(name)[1:-1][:80])
        else:
            (folders if stat.S_ISDIR(mode) else files).add(base)
    for name in sorted(folders - files):
        bad.append('parts/%s: there is no parts/%s.part that says how it is built' % (name, name))
    for name in sorted(files - folders):
        bad.append('parts/%s.part: there is no folder parts/%s' % (name, name))
    both = sorted(folders & files)
    if len(both) > PARTS_MOST:
        return parts, bad + ['parts: %d of them, and an app has %d at most' % (len(both), PARTS_MOST)]
    for name in both:
        parts.append(read_part(top, name, bad))
    for part in parts:
        for other in part.needs:
            if other not in both:
                bad.append('parts/%s.part: it needs %s, and there is no such part' % (part.name, other))
    return parts, bad


def makefile(parts, kind):
    """What compiles them. Every path is from the app's folder, so the same
    files make the same objects wherever the app is; the compiler and the
    archiver come in ZY_CC and ZY_AR. An object is as old as its part's
    .rules, which is written when a file of the part or of one it needs, a
    flag or the compiler is another: make reads no list of the compiler's, so
    a build folder that came with an app gives it nothing to run."""
    by_name = {p.name: p for p in parts}
    out = 'build/parts/' + kind
    # An archive is made anew: ar adds to one that is there. q and not r: two
    # files of one name in two folders are two members.
    lines = ['# Written by zyper-parts.py', '.SUFFIXES:', '.PHONY: all', 'all: ' + ' '.join('%s/%s.a' % (out, p.name) for p in parts), '']
    for p in parts:
        seen = p.include + p.headers + [d for n in p.needs for d in by_name[n].headers]
        flags = ' '.join([CFLAGS] + ['-I' + d for d in dict.fromkeys(seen)] + ["'-D%s'" % d for d in p.defines])
        objects = ['%s/%s/%s.o' % (out, p.name, f[:-2]) for f in p.sources]
        rules = '%s/%s.rules' % (out, p.name)
        lines.append('%s: ;' % rules)
        lines.append('%s/%s.a: %s %s' % (out, p.name, rules, ' '.join(objects)))
        lines.append('\t@rm -f $@')
        for at in range(0, len(objects), 200):
            lines.append('\t@"$$ZY_AR" qc $@ ' + ' '.join(objects[at:at + 200]))
        lines += ['\t@"$$ZY_AR" s $@', '']
        for f, o in zip(p.sources, objects):
            lines += ['%s: %s' % (o, rules),
                      '\t@mkdir -p %s' % os.path.dirname(o),
                      '\t@"$$ZY_CC" %s -c -o $@ parts/%s/%s' % (flags, p.name, f), '']
        state = [s for q in [p] + [by_name[n] for n in p.needs] for s in [q.name] + q.state]
        yield rules, '\n'.join([flags] + state) + '\n'
    yield None, '\n'.join(lines) + '\n'


def write_if_new(path, text):
    """So that an object is older than its rules only when they changed. A
    new file and a rename: nothing is written through what was there. What
    was built by the old ones goes first, whatever time it says it is from."""
    text = hashlib.sha256(text.encode('utf-8', 'surrogateescape')).hexdigest() + '\n'
    try:
        with open(path) as f:
            if f.read() == text:
                return
    except OSError:
        pass
    if os.path.lexists(path[:-len('.rules')]):
        shutil.rmtree(path[:-len('.rules')])
    if os.path.lexists(path[:-len('.rules')] + '.a'):
        os.unlink(path[:-len('.rules')] + '.a')
    new = path + '.new'
    if os.path.lexists(new):
        os.unlink(new)
    with os.fdopen(os.open(new, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644), 'w') as f:
        f.write(text)
    os.replace(new, path)


def own_folder(app):
    """What is wrong with build/parts, if it is there: an app's folder may come
    from anyone, and a link in it would have the compiler write, or a pack
    remove, somewhere else"""
    for rel in ('build', 'build/parts'):
        path = os.path.join(app, rel)
        if os.path.lexists(path) and not stat.S_ISDIR(os.lstat(path).st_mode):
            return ['%s: it is no folder' % rel]
    if not os.path.isdir(os.path.join(app, 'build/parts')):
        return []
    return ['build/parts/%s: a build has files and folders alone: remove build/parts' % f
            for f in entries(os.path.join(app, 'build/parts'))[1]]


def main(argv):
    what = argv[1] if len(argv) > 1 else ''
    if len(argv) != {'check': 4, 'make': 5, 'archives': 4, 'headers': 3}.get(what, 0):
        print(__doc__, file=sys.stderr)
        return 2
    app = argv[2]
    try:
        parts, bad = parts_of(app)
        if what == 'check' and not bad:
            with open(argv[3], encoding='utf-8') as f:
                known = set(line.strip() for line in f if not line.startswith('#'))
            for p in parts:
                if p.once['license'] not in known:
                    bad.append('parts/%s.part: the license "%s" is not among the open licenses by their SPDX names '
                               '(sdk/licenses.txt)' % (p.name, p.once['license'][:40]))
                text = os.path.join(app, 'licenses', p.name + '.txt')
                if not os.path.isfile(text) or not os.path.getsize(text):
                    bad.append('licenses/%s.txt: there is none: the text of the license of parts/%s' % (p.name, p.name))
        if what == 'make' and not bad:
            bad = own_folder(app)
        if bad:
            print('\n'.join(bad))
            return 1
        if what == 'check':
            for p in parts:
                print('%s %s, %s, %d files' % (p.name, p.once['version'], p.once['license'], len(p.sources)))
        elif what == 'headers':
            for d in dict.fromkeys(d for p in parts for d in p.headers):
                print(d)
        elif what == 'archives':
            for p in parts:
                print('build/parts/%s/%s.a' % (argv[3], p.name))
        else:
            kind, out = argv[3], argv[4]
            os.makedirs(os.path.join(app, 'build/parts', kind), exist_ok=True)
            for rules, text in makefile(parts, kind):
                if rules:
                    write_if_new(os.path.join(app, rules), os.environ.get('ZY_CC', '') + '\n' + text)
                else:
                    with open(out, 'w') as f:
                        f.write(text)
        return 0
    except OSError as e:
        print('%s: %s' % (e.filename or 'parts', e.strerror or e))
        return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
