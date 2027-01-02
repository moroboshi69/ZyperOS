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
entry whose loop is gone, or calls it by now, fails too. A single read that
is no page, outside every loop and with no frame after it, is in ONCE with
its reason; that one may be gone.

  levelkeys-check.py            the check
  levelkeys-check.py --prove    the check against itself: each page's call taken
                                out, one at a time, and each must come out red"""
import functools
import re
import signal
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

# One read outside a loop, and no frame after it: no page. A function without
# that line is as good.
ONCE = {
    ('shelf_draw.c', 'power_off_with'): 'the handheld turns off: a last look at whether POWER is held, and the screen goes dark',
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
        self.where = {}
        for name, at in self.called:
            self.where.setdefault(name, []).append(at)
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
        return self.where.get(name, [])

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
    def __init__(self, texts, single=ONCE):
        self.all, self.by, self.single = [], {}, single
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

    def places(self):
        """(function, loop or None) for each read of the buttons that answers for the level keys"""
        for f in self.all:
            for at in f.calls(POLL):
                if (f.file, f.name) in self.single and not f.loop(at) and not self.frame_after(f, at):
                    continue
                yield from [(f, f.loop(at))] if f.loop(at) else self.passes(f)

    def frame_after(self, f, at):
        """Whether `f` puts a frame up after `at`, or may: a loop, or a call of what does"""
        return any(l[0] > at for l in f.loops) or any(a > at for a in f.calls(SHOW)) or \
            any(g.calls(SHOW) for g, _ in self.callees(f, (at, len(f.code))))

    def passes(self, f):
        """The loops that a read of `f`'s outside a loop is a pass of: its
        callers', and their callers'. Each function is looked at once, by
        however many ways up it is reached."""
        todo, looked, found = [f], {id(f)}, []
        while todo:
            f = todo.pop()
            if id(f) in self.once:
                found.append((f, (0, len(f.code))))
                continue
            callers = [(g, at) for g in self.all for at in g.calls(f.name)
                       if self.named(g.file, f.name) is f and (g is not f or g.loop(at))]
            if not callers:
                found.append((f, None))
            for g, at in callers:
                if g.loop(at):
                    found.append((g, g.loop(at)))
                elif id(g) not in looked:
                    looked.add(id(g))
                    todo.append(g)
        return found or [(f, None)]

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


def look(texts, none=NONE, single=ONCE):
    """What is wrong, each as a line"""
    src = Source(texts, single)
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


def ladder(rungs):
    """A page whose read is `rungs` calls down, by two ways at each: 2 ** rungs ways up"""
    step = 'static void %s%d(app *a)\n{\n\tleft%d(a);\n\tright%d(a);\n}\n'
    read = 'static void %s0(app *a)\n{\n\tplat_input_poll(&a->in);\n}\n'
    return ''.join([read % 'left', read % 'right'] +
                   [step % (side, i, i - 1, i - 1) for i in range(1, rungs + 1) for side in ('left', 'right')]) + \
        'void planted_page(app *a)\n{\n\tfor (;;) {\n\t\tleft%d(a);\n\t\tplat_present();\n\t}\n}\n' % rungs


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
        # So many ways up that a walk of each never ends. The limit is work,
        # not time: a busy computer is no slower check
        tried += 1
        signal.signal(signal.SIGVTALRM, lambda *_: sys.exit('a read with 2 ** 60 ways up: no end in 30 s of work'))
        signal.setitimer(signal.ITIMER_VIRTUAL, 30)
        if not any('planted_page' in b for b in look({**texts, 'planted.c': ladder(60)})[0]):
            green += 1
            print('a planted page 60 calls over its read stays green')
        signal.setitimer(signal.ITIMER_VIRTUAL, 0)
        once = {**ONCE, ('planted.c', 'last_look'): 'planted'}
        last = 'void last_look(app *a)\n{\n\tplat_input_poll(&a->in);\n%s}\n'
        for after, good in (('', True), ('\tplat_present();\n', False), ('\twhile (a->running) confirm_ask(a, CQ_A, "");\n', False)):
            tried += not good
            if (not look({**texts, 'planted.c': last % after}, single=once)[0]) != good:
                green += 1
                print('a single read in ONCE with "%s" after it: %s' % (after.strip(), 'red' if good else 'green'))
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
