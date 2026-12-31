#!/usr/bin/env python3
"""The three tables of the docs page "Events and settings" (sdk/docs/events.md),
made from the app SDK's header and the SDK's README, so nobody writes them.

    python3 events_tables.py ROOT            the three tables, as Markdown
    python3 events_tables.py ROOT --check    nothing printed; fails where a name has no words

ROOT is a tree with sdk/include/zyper/zyper.h and sdk/README.md.

    enum_rows(header, 'zy_event_type')   every event zy_poll gives, with the comment on it
    enum_rows(header, 'zy_text_role')    every role text is written in
    environment_rows(header, readme)     every name the library reads from the environment:
                                         the header's own list, and sdk/README.md's words for
                                         a name where it has them ("not set" included)

A row is (name, words). The words are the header's, with a comment's line
breaks taken out. Python's standard library alone.
"""
import re
import sys
from pathlib import Path


class Fault(Exception):
    pass


def tidy(words):
    return re.sub(r'\s+', ' ', words).strip()


def comment_words(raw):
    """A comment as its words: the marks at its start, its end and each line's start gone"""
    raw = re.sub(r'^/\*+', '', raw.strip())
    raw = re.sub(r'\*/$', '', raw)
    return tidy(' '.join(re.sub(r'^\s*\* ?', '', line) for line in raw.split('\n')))


def enum_rows(header, name):
    """An enum's members with their comments, in the header's order. A comment
    stands over its member, or after it on the member's own line."""
    end = re.search(r'\}\s*%s;' % re.escape(name), header)
    start = header.rfind('typedef enum {', 0, end.start()) if end else -1
    if start < 0:
        raise Fault('zyper.h has no enum %s' % name)
    body = header[start + len('typedef enum {'):end.start()]
    rows, over = [], ''
    for piece in re.finditer(r'(/\*.*?\*/)|([A-Z][A-Z0-9_]+)\b[^,/\n]*,?[ \t]*(/\*.*?\*/)?', body, re.S):
        comment, member, beside = piece.groups()
        if comment:
            over = comment_words(comment)
            continue
        rows.append((member, comment_words(beside) if beside else over))
        over = ''
    # An enum's last name with no comment is its count (ZY_TEXT_ROLES): no row
    if rows and not rows[-1][1] and len(rows) > 1:
        rows.pop()
    return rows


def readme_environment(readme):
    """sdk/README.md's rows for the environment: {name: words}"""
    start = readme.find('## What an app is given when it starts')
    if start < 0:
        raise Fault('sdk/README.md has no part "What an app is given when it starts"')
    part = readme[start:]
    end = part.find('\n## ', 4)
    part = part[:end] if end > 0 else part
    rows = {}
    for line in part.split('\n'):
        m = re.match(r'\| (`ZY_[^|]+) \| (.+) \|$', line)
        if m:
            for name in re.findall(r'`(ZY_\w+)`', m.group(1)):
                rows[name] = m.group(2).strip()
    return rows


def environment_rows(header, readme):
    m = re.search(r'/\* ---- What the library reads from the environment ----(.*?)\*/', header, re.S)
    if not m:
        raise Fault('zyper.h has no list of the environment\'s names')
    rows = []
    for line in m.group(1).split('\n'):
        line = re.sub(r'^ \* ?', '', line)
        first = re.match(r'  (ZY_\w+)\s+(.*)$', line)
        if first:
            rows.append([first.group(1), first.group(2)])
        elif rows and re.match(r'\s{10,}\S', line):
            rows[-1][1] += ' ' + line.strip()
    if not rows:
        raise Fault('zyper.h\'s list of the environment has no name')
    more = readme_environment(readme)
    missing = sorted(set(more) - {name for name, _ in rows})
    if missing:
        raise Fault('sdk/README.md names %s, which zyper.h\'s list of the environment does not' % ', '.join(missing))
    # The README's links are from sdk/; the page is in sdk/docs/
    return [(name, tidy(more.get(name) or what).replace('](docs/', '](')) for name, what in rows]


def table(head, rows):
    out = ['| %s | %s |' % head, '|---|---|']
    out += ['| `%s` | %s |' % (name, words.replace('|', '\\|')) for name, words in rows]
    return '\n'.join(out)


def main():
    args = [a for a in sys.argv[1:] if a != '--check']
    if len(args) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    root = Path(args[0])
    header = (root / 'sdk/include/zyper/zyper.h').read_text(encoding='utf-8')
    readme = (root / 'sdk/README.md').read_text(encoding='utf-8')
    try:
        events = [r for r in enum_rows(header, 'zy_event_type') if r[0] != 'ZY_EV_NONE']
        roles = enum_rows(header, 'zy_text_role')
        env = environment_rows(header, readme)
        for name, words in events + roles + env:
            if not words:
                raise Fault('%s has no words in zyper.h' % name)
    except Fault as e:
        print('events-tables: %s' % e, file=sys.stderr)
        return 1
    if '--check' not in sys.argv:
        print(table(('Event', 'What happened'), events), end='\n\n')
        print(table(('Role', 'Its size in units, and what it is for'), roles), end='\n\n')
        print(table(('Name', 'What it says, and what not set means'), env))
    return 0


if __name__ == '__main__':
    sys.exit(main())
