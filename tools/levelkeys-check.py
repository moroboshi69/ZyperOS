#!/usr/bin/env python3
"""check-levelkeys: the volume and the brightness answer on every page.

A page is a loop that reads the buttons (plat_input_poll) and draws. Nobody
else reads the level keys while it runs, so a loop that leaves out
levels_keys() (src/levels.h) has dead volume and brightness keys, and
nothing says so: the page works, and the keys do nothing. The same for a page
that reads them and leaves plat_draw_osd() out of its frame: the level moves
and no bar shows it.

So each place that reads the buttons is looked at:
  - in a loop, that loop calls levels_keys(), itself or by a function it calls
    once a pass (mp4_keys). A function that has a loop of its own around the
    call is another page and does not count;
  - in a function that is one pass of a page (page_input), that function does,
    or every loop that calls it;
  - and what puts that loop's frame up draws the bar on it.

The loops that leave it out on purpose are in NONE, each with the reason. An
entry whose loop is gone, or calls it by now, fails too.

  levelkeys-check.py            the check
  levelkeys-check.py --prove    the check against itself: each page's call taken
                                out, one at a time, and each must come out red"""
import functools
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
POLL, KEYS, BAR, SHOW = 'plat_input_poll', 'levels_keys', 'plat_draw_osd', 'plat_present'

NONE = {
    ('devtools_buttons.c', 'run'): 'the button test shows every key as the kernel sends it, and none does anything else',
    ('devtools_display.c', 'run'): 'the screen test has the backlight for itself and puts the level of before back',
    ('main.c', 'panel_leave_run'): 'the menu leaving over the paused game: any press ends it, and the game goes on',
    ('menu_runner.c', 'wifi_fresh'): 'no page: a wait of a few ms for the radio, which draws nothing',
    ('sync_screen.c', 'sync_state_from'): 'no page: a wait of a few ms for Sync, which draws nothing',
    ('powerscreens.c', 'lowbatt_gate'): 'the handheld is too low to start: POWER is its only key',
    ('powerscreens.c', 'chg_send_off'): 'the handheld turns off: POWER is its only key',
    ('powerscreens.c', 'charging_run'): 'the handheld is off on its charger: any key lights the screen',
}

# ...and what puts up a frame with no bar on purpose
BARLESS = {
    'focus_frame': 'the sprite of the home alone, only while no bar is up (focus_ok)',
}


def strip(text):
    """The code alone, each character where it was: no comments, no strings"""
    blank = lambda m: re.sub(r'[^\n]', ' ', m.group(0))
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', blank, text, flags=re.S)


def closes(code, at):
    """Where the bracket at `at` closes"""
    pair = {'{': '}', '(': ')'}
    depth, one = 0, code[at]
    for i in range(at, len(code)):
        if code[i] == one:
            depth += 1
        elif code[i] == pair[one]:
            depth -= 1
            if not depth:
                return i
    return len(code)


class Function:
    def __init__(self, file, name, static, code, at, end):
        self.file, self.name, self.static = file, name, static
        self.code, self.at = code[at:end], at
        self.line = code.count('\n', 0, at) + 1
        self.called = [(m.group(1), m.start()) for m in re.finditer(r'(?<![\w.>])([A-Za-z_]\w*)\s*\(', self.code)]
        self.loops = []
        for m in re.finditer(r'\b(while|for|do)\b', self.code):
            i = m.end()
            if m.group(1) != 'do':
                i = self.code.find('(', i)
                i = closes(self.code, i) + 1
            j = i + len(self.code[i:]) - len(self.code[i:].lstrip())
            if self.code[j:j + 1] == '{':
                self.loops.append((m.start(), closes(self.code, j)))
            elif m.group(1) == 'for' or self.code[j:j + 1] != ';':
                self.loops.append((m.start(), self.code.find(';', j)))

    def calls(self, name):
        return [at for called, at in self.called if called == name]

    def loop(self, at):
        """The innermost loop `at` is in, or None"""
        around = [l for l in self.loops if l[0] <= at <= l[1]]
        return min(around, key=lambda l: l[1] - l[0]) if around else None


@functools.lru_cache(maxsize=None)
def parsed(file, text):
    """The functions of one file"""
    code, out = strip(text), []
    for m in re.finditer(r'^([A-Za-z_][^;{}#]*?\b(\w+)\s*\([^;{}]*\))\s*\n\{', code, flags=re.M):
        out.append(Function(file, m.group(2), m.group(1).startswith('static'), code, m.end() - 1,
                            closes(code, m.end() - 1) + 1))
        out[-1].line = code.count('\n', 0, m.start()) + 1
    return out


class Source:
    def __init__(self, texts):
        self.all, self.by = [], {}
        for file, text in texts.items():
            for f in parsed(file, text):
                self.all.append(f)
                self.by.setdefault(f.name, []).append(f)
        self.once = self.closure(KEYS)

    def named(self, file, name):
        """The function `name` is in `file`: its own, or the one shared"""
        found = self.by.get(name, [])
        return ([f for f in found if f.file == file] or [f for f in found if not f.static] or [None])[0]

    def callees(self, f, span=None):
        first, end = span or (0, len(f.code))
        for name, at in f.called:
            if first <= at < end:
                g = self.named(f.file, name)
                if g and g is not f:
                    yield g, at

    def closure(self, name):
        """The functions that call `name` once as they run: outside a loop of theirs"""
        done = {id(f): f for f in self.all if any(not f.loop(at) for at in f.calls(name))}
        while True:
            more = [f for f in self.all if id(f) not in done and
                    any(id(g) in done and not f.loop(at) for g, at in self.callees(f))]
            if not more:
                return done
            done.update((id(f), f) for f in more)

    def has(self, f, span):
        """Whether levels_keys() is called in `span` of `f`, once a pass"""
        return any(span[0] <= at <= span[1] for at in f.calls(KEYS)) or \
            any(id(g) in self.once for g, at in self.callees(f, span))

    def places(self, name=POLL, seen=()):
        """(function, loop or None) for each read of the buttons that answers for the level keys"""
        for f in self.all:
            for at in f.calls(name):
                loop = f.loop(at)
                if loop:
                    yield f, loop
                elif id(f) in self.once:
                    yield f, (0, len(f.code))
                elif f.name in seen:
                    continue
                else:
                    callers = [(g, l) for g, l in self.places(f.name, seen + (f.name,))
                               if self.named(g.file, f.name) is f]
                    yield from callers or [(f, None)]

    def no_bar(self, f, loop):
        """What puts this loop's frame up with no bar on it"""
        up = []
        body = f.code[loop[0]:loop[1]]
        if re.search(r'\b%s\s*\(' % SHOW, body) and not re.search(r'\b%s\s*\(' % BAR, body):
            up.append(f.name)
        for g, _ in self.callees(f, loop):
            if g.calls(SHOW) and not g.loops and not g.calls(BAR) and g.name not in BARLESS:
                up.append(g.name)
        return sorted(set(up))


def look(texts, none=NONE):
    """What is wrong, each as a line"""
    src = Source(texts)
    bad, used, pages = [], set(), 0
    for f, loop in src.places():
        key = (f.file, f.name)
        where = 'src/%s:%d: %s()' % (f.file, f.line, f.name)
        if loop and src.has(f, loop):
            pages += 1
            if loop != (0, len(f.code)):
                bad += ['%s: %s() puts its frame up with no %s(): no bar shows the level' % (where, g, BAR)
                        for g in src.no_bar(f, loop)]
            continue
        if key in none:
            used.add(key)
            continue
        bad.append('%s reads the buttons and never calls %s(): the volume and the brightness keys do nothing there'
                   % (where, KEYS))
    for key in none:
        if key not in used:
            bad.append('%s: %s() is in NONE, and no loop of that name leaves %s() out: take the entry out'
                       % (key[0], key[1], KEYS))
    return sorted(set(bad)), pages, src


def copies(texts, pages):
    """The source with one page's call taken out, for each call of the pages in `pages`"""
    for file, name in sorted(pages):
        for f in parsed(file, texts[file]):
            for at in f.calls(KEYS) if f.name == name else ():
                at += f.at
                yield file, name, {**texts, file: texts[file][:at] + 'x' + texts[file][at:]}


def main():
    texts = {p.name: p.read_text(errors='replace') for p in sorted((ROOT / 'src').glob('*.c'))}
    bad, pages, src = look(texts)
    if '--prove' in sys.argv:
        if bad:
            sys.exit('check-levelkeys: the source is red already')
        tried = green = 0
        for file, name, copy in copies(texts, {(f.file, f.name) for f, loop in src.places() if loop}):
            tried += 1
            if not look(copy)[0]:
                green += 1
                print('src/%s: with %s() out of %s() the check stays green' % (file, KEYS, name))
        planted = 'void planted_page(app *a)\n{\n\tfor (;;) {\n\t\tplat_input_poll(&a->in);\n\t\t%s\n\t\tplat_present();\n\t}\n}\n'
        for inside, words in (('', KEYS), ('levels_keys(&a->in, BOOST_HIDE);', BAR), ('confirm_ask(a, CQ_A, "");', KEYS)):
            tried += 1
            if not any('planted_page' in b and words in b for b in look({**texts, 'planted.c': planted % inside})[0]):
                green += 1
                print('a planted page with "%s" stays green' % inside)
        if green:
            sys.exit(1)
        print('check-levelkeys: %d broken copies, each red' % tried)
        return
    for b in bad:
        print(b)
    if bad:
        sys.exit('check-levelkeys: %d to repair: call %s() once a pass (BOOST_HIDE in a menu, src/boost.h), '
                 'or give the reason in NONE of tools/levelkeys-check.py' % (len(bad), KEYS))
    print('check-levelkeys: %d pages read the level keys, %d say why not' % (pages, len(NONE)))


if __name__ == '__main__':
    main()
