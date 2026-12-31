#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Walk the MP4 card and the Quick Settings shortcut on the dummy display.
The player's socket, the card, the two databases and every setting are temporary.
"""
import importlib.machinery
import importlib.util
import os
import sqlite3
import shutil
from contextlib import ExitStack, closing
from pathlib import Path
import subprocess
import struct
import tempfile
import time
import zlib

import deskwalk as dw

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / 'build-native/zyperos'
HOME = 'MP4 / Library'
VIDEOS = 'MP4 / Videos'
SHOW = 'Cloud Post'
MUSIC = 'MP4 / Music'
EP = 'Videos/Cloud Post/Season 2/S02E02 - The Blue Parcel.mp4'


def module(name, file):
    loader = importlib.machinery.SourceFileLoader(name, str(ROOT / 'tools' / file))
    spec = importlib.util.spec_from_loader(name, loader)
    obj = importlib.util.module_from_spec(spec)
    loader.exec_module(obj)
    return obj


video = module('video_walk', 'video-pages-check.py')
desk = module('desk', 'desk')
rs = module('rs', 'readme-shots.py')
resume = module('mp4resume', 'mp4resume-start.py')


def png(w, h):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress((b'\0' + b'\x80' * w) * h)) + chunk(b'IEND', b''))


class Player(video.Daemon):
    def command(self, line):
        if line.startswith('PLAY\t') and 'paused=1' in line.split('\t'):
            resume.Player.command(self, line)
        else:
            super().command(line)

    def send(self, line):
        if '/Videos/' in self.file:
            super().send(line)
        else:
            video.quit_check.Daemon.send(self, line)


def run(tmp, device, only=False, saved_song=False, case=None):
    entry = case and case.startswith('entry-')
    if entry:
        saved_song = case in ('entry-saved', 'entry-playing', 'entry-paused')
        only = case == 'entry-video'
    fault = case if case in ('locked', 'missing', 'absent', 'held') else None
    if fault:
        case = 'follow'
    card = tmp / 'card'
    rs.card_dirs(card)
    desk.card_sounds(card)
    paths = [EP, 'Videos/Cloud Post/Season 1/S01E01 - Wind Map.mp4',
             'Videos/Cloud Post/Season 2/S02E01 - First Light.mp4',
             'Videos/Music Videos/Mira Vale/01 Violet Exit.mp4',
             'Videos/Music Videos/Mira Vale/02 Static Bloom.mp4',
             'Videos/Tape Box/Ferry Ride.mp4']
    if not only:
        paths += ['Music/Mira Vale/Evening Mile/01 Violet Exit.mp3',
                  'Audiobooks/Eva Shaw/The Signal House/01 Signal.mp3']
    if case == 'artist-queue':
        paths.append('Music/Mira Vale/Sunrise/01 Glass Moon.mp3')
    if case in ('playlist', 'quick'):
        paths.append('Music/Other/Elsewhere/01 Road.mp3')
    media = paths[3:5] if case == 'clip' else paths[-1:] if case == 'entry-book' else paths
    if case in ('books', 'book-break'):
        second_file = 'Audiobooks/Eva Shaw/The Signal House/02 Dawn.mp3'
        media = [paths[-1], second_file, 'Audiobooks/Tim Bay/North/01 North.mp3']
    for name in media:
        path = card / name
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_bytes(b'fixture')
    rs.set_settings(card, {'tour.done': '1', 'bgm.popup': 'off', 'video.' + EP: '81.0', 'videoseen.' + EP: '2',
                           'video.' + paths[3]: '76.0', 'video.' + paths[4]: '77.0',
                           'videoseen.' + paths[3]: '9', 'videoseen.' + paths[4]: '10',
                           'book.Audiobooks/Eva Shaw/The Signal House': '75.0\t01 Signal.mp3'}, True)
    if case in ('search', 'help'):
        # A name with a Q for each kind: the keyboard opens on it
        for name in ('Music/Mira Vale/Evening Mile/02 Quill.mp3', 'Audiobooks/Tim Bay/Quorum/01 One.mp3', 'Videos/Quartz.mp4'):
            path = card / name
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(b'fixture')
        for name in ('Screenshots/ZyperOS/Quest 2026-11-21 08.00.00.png', 'Screenshots/ZyperOS/Quest 2026-11-21 09.00.00.png',
                     'Screenshots/ZyperOS/Other 2026-11-21 10.00.00.png', 'Pictures/Quay/Boats.png', 'Pictures/Quay/Quilt.png'):
            path = card / name
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(png(256, 224))
    if case == 'slideshow':
        for at in ('08', '09'):
            pic = card / f'Screenshots/ZyperOS/MP4 2026-11-21 {at}.00.00.png'
            pic.parent.mkdir(exist_ok=True, parents=True)
            pic.write_bytes(png(256, 224))
    if case == 'book-break':
        # Last heard two hours ago
        rs.set_settings(card, {'bookwhen.Audiobooks/Eva Shaw/The Signal House': str(int(time.time()) - 7200)}, True)
    if case in ('books', 'book-break'):
        rs.set_settings(card, {'book.Audiobooks/Eva Shaw/The Signal House': '75.0\t02 Dawn.mp3',
                               'bookspeed.Audiobooks/Eva Shaw/The Signal House': '1.25'}, True)
    if case in ('film-restart', 'film-cancel'):
        (card / 'Videos/Zulu.mp4').touch()
        rs.set_settings(card, {'video.' + paths[5]: '120.0', 'videoseen.' + paths[5]: '4'}, True)
    if case in ('cinema', 'records'):
        art = ROOT / 'design/illustrations/mp4'
        shutil.copyfile(art / 'posters/cloud-post.jpg', card / 'Videos/Cloud Post/poster.jpg')
        (card / 'Videos/Cloud Post/description.txt').write_text('Ira delivers the mail above the clouds.')
        (card / 'Videos/Tape Box/Ferry Ride.txt').write_text('One last trip across the bay.')
        shutil.copyfile(art / 'albums/evening-mile.jpg', card / 'Music/Mira Vale/Evening Mile/cover.jpg')
        shutil.copyfile(art / 'clips/violet-exit.jpg', (card / paths[3]).with_suffix('.jpg'))
        rs.set_settings(card, {'mp4.look': 'cassette'}, True)
    if case == 'pt-BR':
        rs.set_settings(card, {'language': 'pt-BR'}, True)
    if saved_song:
        rs.set_settings(card, {'mp4.resume': 'paused\talbum\t67.0\t' + paths[-2]}, True)
    if case in ('playlist', 'quick'):
        track = paths[6]
        rs.set_settings(card, {'mp4.resume': f'paused\tlist\t0.0\t{track}'}, True)
        (card / 'Music/.media').mkdir(parents=True, exist_ok=True)
        (card / 'Music/.media/resume-queue').write_text(
            'ZMQ1\nid\t1.1.000000001\nstate\tpaused\nat\t0.0\nmode\t0\nseed\t1\nbook\t0\nvideos\t0\n'
            f'names\t1\nall\t0\nspeed\t1.00\nroot\t{card}\nartist\t\nalbum\t\nn\t2\npos\t0\norder\t0 1\n'
            f'track\t{track}\ntrack\t{paths[-1]}\n')
    if case == 'boot':
        rs.set_settings(card, {'mp4.resume': 'playing\talbum\t91.0\t' + paths[4]}, True)
    if case in ('position', 'follow', 'parent'):
        rs.set_settings(card, {'video.' + paths[5]: '300.0', 'videoseen.' + paths[5]: '4'}, True)

    def folder_rule(name, kind):
        library = card / 'shared/.zyperos/library.db'
        library.parent.mkdir(parents=True, exist_ok=True)
        with closing(sqlite3.connect(library)) as db, db:
            db.execute('CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY NOT NULL,value TEXT NOT NULL)')
            db.execute('INSERT OR REPLACE INTO settings VALUES(?,?)', ('mp4.folder.Videos/' + name, str(kind)))

    if case == 'parent':
        season = card / 'Videos/Tape Box/Season 1'
        season.mkdir()
        (season / 'S01E01 - Morning.mp4').write_bytes(b'fixture')
        folder_rule('Tape Box/Season 1', 1)  # Music Videos
    sock, msock, flags, ctl = (tmp / f for f in ['d', 'm', 'flags', 'ctl'])
    flags.mkdir()
    ctl.mkdir()
    daemon = Player(str(msock), str(card / 'Videos/none.mp4'))
    daemon.len = 600.0
    daemon.state = 'stopped'
    env = desk.card_env(card, None)
    env.update(SDL_VIDEODRIVER='dummy', SDL_RENDER_DRIVER='software', SDL_AUDIODRIVER='dummy',
               ZYPEROS_DESK_FORCE='1', ZYPEROS_DESK_SOCK=str(sock), ZYPEROS_MP4_SOCKET=str(msock),
               ZYPEROS_FLAG_DIR=str(flags), ZYPEROS_CTL_DIR=str(ctl), ZYPEROS_EQ_FILE=str(tmp/'eq'))
    env.pop('ZYPEROS_HEADLESS', None)
    log = tmp / 'launcher.log'
    # Make only the library unavailable. The separate position database
    # must remain writable throughout the handover.
    blocked = ExitStack()
    libfile = card / 'shared/.zyperos/library.db'
    if fault:
        folder_rule('Tape Box', 3)
        if fault in ('missing', 'absent'):
            saved = libfile.with_suffix('.saved')
            libfile.rename(saved)
            blocked.callback(saved.rename, libfile)
            if fault == 'missing':
                libfile.mkdir()
                blocked.callback(libfile.rmdir)
        else:
            owner = blocked.enter_context(closing(sqlite3.connect(libfile)))
            owner.execute('PRAGMA locking_mode=EXCLUSIVE')
            owner.execute('PRAGMA journal_mode=WAL')
            owner.execute('BEGIN EXCLUSIVE')
    with log.open('w') as out:
        args = ['--mp4-follow'] if case == 'follow' else ['--device', device]
        p = subprocess.Popen([str(BIN), *args], env=env, stdout=out, stderr=subprocess.STDOUT)
        w = dw.Walk(sock, p, log)

        def expect(screen, focus=None):
            def seen():
                state = w.state()
                return state.get('screen') == screen and (focus is None or state.get('focus') == focus)
            if not dw.until(lambda: p.poll() is not None or seen()) or p.poll() is not None:
                raise AssertionError((screen, focus, w.state(), log.read_text(errors='replace')[-1000:]))

        def step(key, screen, focus=None):
            assert w.press(key)
            expect(screen, focus)

        def plays():
            return [dict(pair.split('=', 1) for pair in row.split('\t')[1:] if '=' in pair)
                    for row in list(daemon.got) if row.startswith('PLAY\t')]

        def shot(name):
            if os.environ.get('MP4_HOME_SHOTS'):
                dest = Path(os.environ['MP4_HOME_SHOTS']) / (device + '-' + name + '.png')
                dw.ask(sock, f'shot {dest}')

        def setting(key):
            with closing(sqlite3.connect(f'file:{card / "userdata/zyperos.db"}?mode=ro', uri=True)) as db:
                row = db.execute("SELECT value FROM settings WHERE key=?", (key,)).fetchone()
                return row[0] if row else None

        def position():
            return float(setting('video.' + paths[5]))

        def video_tools(row=None):
            """From the home's Videos: their library, on `row`"""
            step('a', VIDEOS + ' / All')
            step('down', VIDEOS + ' / Library', 'Continue Watching')
            assert row is None or w.to('down', row, VIDEOS + ' / Library'), w.state()

        def music_videos(focus=None):
            """From the home's Videos or Music: Music's third tab"""
            if w.at(HOME, 'Videos'):
                step('left', HOME, 'Music')
            if only:
                step('a', MUSIC + ' / Music Videos', focus)
                return
            step('a', MUSIC + ' / Albums', 'Evening Mile')
            step('l1', MUSIC + ' / Music Videos', focus)

        def details(row, screen, focus=None):
            """X on a cover, and A on a row of its Details (None: the first,
            Play or Resume)"""
            assert w.press('x') and dw.until(lambda: w.state().get('focus') in ('Play', 'Resume')), w.state()
            assert row is None or w.to('down', row), (row, w.state())
            step('a', screen, focus)

        def folder(name):
            if not w.at(HOME, 'Videos'):
                step('down', HOME, 'Videos')
            video_tools('Folders')
            step('a', 'MP4 / Folders / Videos')
            assert w.to('down', name)

        def retype(folder, before, after):
            step('x', 'Folder Type', before)
            assert w.to('down', after, 'Folder Type')
            step('a', 'MP4 / Folders / Videos', folder)

        try:
            if case == 'follow':
                # The menu changes the type after the follower's initial scan.
                # Hand it the same file as a playing clip, as the menu does.
                assert dw.until(lambda: 'beside the program' in w.text()), w.text()
                if fault == 'absent':
                    assert not libfile.exists(), 'the follower created a replacement library'
                if fault != 'held':
                    blocked.close()

                def hand_over(kind, at):
                    if fault == 'held' and kind == 1:
                        # The new rule is committed, but the follower cannot
                        # read it until the exclusive owner lets go.
                        owner.execute("UPDATE settings SET value='1' WHERE key='mp4.folder.Videos/Tape Box'")
                        owner.commit()
                    else:
                        folder_rule('Tape Box', kind)
                        with closing(sqlite3.connect(libfile)) as check:
                            value, = check.execute("SELECT value FROM settings WHERE key='mp4.folder.Videos/Tape Box'").fetchone()
                            assert int(value) == kind
                    with daemon.lock:
                        connects = daemon.got.count('<connect>')
                        daemon.file, daemon.state, daemon.at = str(card / paths[5]), 'playing', at
                    tracks = [paths[5], paths[3]] if fault == 'held' and kind == 1 else [paths[5]]
                    order = ' '.join(str(i) for i in range(len(tracks)))
                    new = flags / 'new'
                    new.write_text(f'ZMQ1\nstate\tplaying\nat\t{at}\nmode\t0\nseed\t1\nbook\t0\nvideos\t1\n'
                                   f'each\t{int(kind == 3)}\nnames\t1\nall\t0\nspeed\t1.00\nroot\t{card}\n'
                                   f'artist\t\nalbum\t\nn\t{len(tracks)}\npos\t0\norder\t{order}\n'
                                   + ''.join(f'track\t{path}\n' for path in tracks))
                    new.replace(flags / 'zyperos_mp4_queue')
                    assert dw.until(lambda: daemon.got.count('<connect>') > connects and setting('mp4.resume')), w.text()

                hand_over(1, 90.0)  # Music Videos
                daemon.say('paused')
                assert dw.until(lambda: (setting('mp4.resume') or '').startswith('paused\t')), w.text()
                paused = setting('mp4.resume'), setting('video.' + paths[5])
                daemon.end()
                if fault == 'held':
                    assert dw.until(lambda: len(plays()) == 1), w.text()
                    assert plays()[0]['path'].endswith(paths[3]) and float(plays()[0]['at']) == 0, plays()
                    daemon.end()
                assert dw.until(lambda: setting('mp4.resume') is None), w.text()
                after = setting('video.' + paths[5]), setting('videoseen.' + paths[5])
                assert (paused, after) == (('paused\talbum\t0.0\t' + paths[5], '300.0'), ('300.0', '4')), (paused, after)
                blocked.close()
                hand_over(3, 320.0)  # Films again, in the same follower
                daemon.say('paused')
                assert dw.until(lambda: setting('video.' + paths[5]) == '320.0'), w.text()
                return
            if case == 'boot':
                assert w.up('Now Playing'), w.state()
                assert dw.until(lambda: len(plays()) == 1)
                first = plays()[0]
                assert first.get('paused') == '1' and first['path'].endswith(paths[4]), first
                assert float(first['at']) == 0, first
                assert w.press('r1') and dw.until(lambda: len(plays()) == 2)
                assert plays()[1]['path'].endswith(paths[3]) and float(plays()[1]['at']) == 0, plays()
                return
            assert w.up('systems'), (w.state(), w.text()[-500:])
            assert w.to('right', 'MP4', 'systems'), w.state()
            assert 'No games yet' not in w.drawn(), w.drawn()
            if case == 'books':
                books = 'MP4 / Audiobooks'
                chapters = 'Audiobooks / The Signal House'
                step('a', HOME, 'The Signal House')
                step('x', 'The Signal House', 'Resume')
                step('down', 'The Signal House', 'Files')
                step('a', chapters, 'Dawn')
                step('b', HOME, 'The Signal House')
                step('down', HOME, 'Audiobooks')
                step('a', books, 'The Signal House')
                step('down', books, 'North')
                step('up', books, 'The Signal House')
                step('x', 'The Signal House', 'Resume')
                step('down', 'The Signal House', 'Files')
                step('a', chapters, 'Dawn')
                step('b', books, 'The Signal House')
                assert not plays()
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1)
                assert plays()[0]['path'].endswith(second_file) and float(plays()[0]['at']) == 75
                assert float(plays()[0]['speed']) == 1.25
                step('b', chapters, 'Dawn')
                step('a', 'Now Playing')
                step('b', chapters, 'Dawn')
                assert len(plays()) == 1
                step('up', chapters, 'Signal')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 2)
                assert plays()[1]['path'].endswith(paths[-1]) and float(plays()[1]['at']) == 0
                assert w.press('r1') and dw.until(lambda: len(plays()) == 3)
                step('b', chapters, 'Dawn')
                step('b', books, 'The Signal House')
                step('b', HOME, 'Audiobooks')
                step('b', 'systems', 'MP4')
                return
            if case == 'book-break':
                book = 'The Signal House'

                def sent(word):
                    return [row for row in list(daemon.got) if row.split('\t')[0] == word]
                step('a', HOME, book)
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1)
                # The player finds the chapter's start, with the file open
                assert plays()[0].get('back') == '30.0' and float(plays()[0]['at']) == 75, plays()
                assert w.press('a') and dw.until(lambda: sent('PAUSE'))
                assert w.press('a') and dw.until(lambda: sent('RESUME'))
                assert not sent('SEEK'), 'it went back after no break'
                step('x', book, 'Rewind After a Break')
                assert w.press('right') and dw.until(lambda: setting('mp4.book_back') == '0'), w.state()
                assert w.to('down', 'Sleep Timer', book)
                # Off, 15, 30, 60 and round: a book has no End of Song
                for _ in range(4):
                    assert w.press('right')
                assert w.to('down', 'Files', book) and 'End of Song' not in w.drawn(), w.drawn()
                step('a', 'Audiobooks / ' + book, 'Dawn')
                return
            if case == 'search':
                every, quest = 'MP4 / Search / All', 'Screenshots/ZyperOS/Quest 2026-11-21 0'
                step('a', HOME)
                assert w.to('left', 'Search', HOME) or (w.press('down') and w.to('left', 'Search', HOME)), w.state()
                step('a', 'Search')
                # The keyboard opens on Q
                assert w.press('a') and dw.until(lambda: w.state().get('focus', '').lower() == 'q'), w.state()
                step('start', every)
                rows = [w.state()['focus']]
                for _ in range(6):
                    assert w.press('down') and dw.until(lambda: w.state()['focus'] != rows[-1]), (rows, w.state())
                    rows.append(w.state()['focus'])
                assert sorted(set(rows)) == ['Quartz', 'Quay', 'Quest', 'Quill', 'Quilt', 'Quorum'], rows
                # A game is its captures alone, and B is what was found
                assert w.to('down', 'Quest', every)
                step('a', 'Captures Quest All', quest + '9.00.00.png')
                step('b', every, 'Quest')
                assert w.to('down', 'Quay', every)
                step('a', 'Photos Quay')
                step('b', every, 'Quay')
                assert w.to('down', 'Quilt', every)
                step('a', 'Album Viewer', 'Pictures/Quay/Quilt.png')
                step('b', every, 'Quilt')
                assert w.to('down', 'Quill', every)
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1) and plays()[0]['path'].endswith('02 Quill.mp3'), plays()
                step('b', every, 'Quill')
                step('r1', 'MP4 / Music / Search' if w.at('MP4 / Music') else 'Music / Search', 'Quill')
                step('r1', 'MP4 / Videos / Search', 'Quartz')
                step('r1', 'MP4 / Search / Captures', 'Quest')
                step('r1', 'MP4 / Search / Photos')
                assert w.to('down', 'Quilt', 'MP4 / Search / Photos')
                assert w.press('x') and dw.until(lambda: w.state().get('focus') != 'Quilt'), w.state()
                step('b', 'MP4 / Search / Photos', 'Quilt')
                step('b', 'Search')
                # B takes the letter out, and with none goes back
                assert w.press('b')
                step('b', HOME, 'Search')
                return
            if case == 'help':
                def screen(name, focus=None):
                    assert dw.until(lambda: w.state().get('screen') == name and focus in (None, w.state().get('focus'))), (name, focus, w.state())

                def read(name, first, back):
                    """The list, its first page, the next and the last, a scroll, and out: `back` again"""
                    screen(name, first)
                    assert w.press('a')
                    screen(name + ' / ' + first)
                    assert w.press('l1') and dw.until(lambda: w.state()['screen'] not in (name, name + ' / ' + first)), w.state()
                    last = w.state()['screen']
                    assert w.press('r1')
                    screen(name + ' / ' + first)
                    part = w.state()['focus']
                    for _ in range(8):
                        assert w.press('down')
                    assert dw.until(lambda: w.state()['focus'] != part), (part, w.state())
                    assert w.press('b')
                    screen(name, first)
                    assert last != name
                    assert w.press('b')
                    back()
                step('a', HOME)
                home = w.state()
                # MENU is on Help, and that is the home's
                assert w.press('menu') and dw.until(lambda: w.state().get('focus') == 'Help'), w.state()
                assert w.press('a')
                read('Help', 'Buttons', lambda: (screen('MP4', 'Help'), w.press('b'), screen(HOME)))
                assert w.press('down') and w.to('left', 'Videos', HOME) or w.to('right', 'Videos', HOME), (home, w.state())
                step('a', VIDEOS + ' / All')
                assert w.press('menu') and dw.until(lambda: w.state().get('focus') == 'Videos Help'), w.state()
                assert w.press('a')
                read('Videos Help', 'Buttons', lambda: screen('MP4', 'Videos Help'))
                assert w.press('b')
                screen(VIDEOS + ' / All')
                # A row's own page with Y, and Details again on the same row
                assert w.press('x') and dw.until(lambda: w.state()['screen'] != VIDEOS + ' / All'), w.state()
                details_of = w.state()['screen']
                assert w.to('down', 'Mark Season as Watched') or w.to('down', 'Mark as Watched'), w.state()
                row = w.state()['focus']
                assert w.press('y')
                screen('Videos Help / Continue and Watched')
                assert w.press('b')
                screen(details_of, row)
                assert w.to('down', 'Help', details_of) and w.press('a')
                screen('Videos Help', 'Buttons')
                # MENU and X close all of it
                assert w.press('x')
                screen(details_of, 'Help')
                step('b', VIDEOS + ' / All')
                step('b', HOME, 'Videos')
                assert w.to('right', 'Captures', HOME)
                step('a', 'Captures All')
                assert w.press('menu')
                screen('Captures', 'Captures Help')
                assert w.press('a')
                read('Captures Help', 'Buttons', lambda: screen('Captures', 'Captures Help'))
                # The rows under it are the ones they say
                assert w.to('down', 'Sort By', 'Captures')
                assert w.press('y')
                screen('Captures Help / Find and Sort')
                assert w.press('b')
                screen('Captures', 'Sort By')
                assert w.press('a')
                screen('Sort By')
                step('b', 'Captures All')
                # A picture's own Details, on the page and open
                assert w.press('a')
                screen('Album Viewer')
                assert w.press('menu') and w.press('a')
                screen('Captures Help', 'Buttons')
                assert w.press('b') and w.press('b')
                screen('Album Viewer')
                step('b', 'Captures All')
                step('start', 'Album Slideshow')
                assert w.press('menu')
                screen('Slideshow', 'Help')
                assert w.to('up', 'Each Picture', 'Slideshow') and w.press('y')
                screen('Captures Help / Slideshow with Music')
                assert w.press('b')
                screen('Slideshow', 'Each Picture')
                return
            if case == 'slideshow':
                page, show = 'Captures All', 'Album Slideshow'
                newest = 'Screenshots/ZyperOS/MP4 2026-11-21 09.00.00.png'

                def music(row):
                    """Its Details, and `row` in Music's list"""
                    assert w.press('x') and dw.until(lambda: w.state().get('focus') == 'Music'), w.state()
                    assert w.press('a') and dw.until(lambda: w.state().get('focus') != 'Music'), w.state()
                    assert w.to('down', row), (row, w.state())
                    assert w.press('a')
                    expect('Slideshow', 'Music')
                    step('b', show)
                step('a', HOME)
                assert w.to('right', 'Captures', HOME) or (w.press('down') and w.to('right', 'Captures', HOME)), w.state()
                step('a', page, newest)
                # Nothing plays: no favorites, so every song
                step('start', show)
                assert dw.until(lambda: len(plays()) == 1), daemon.got
                assert '/Music/' in plays()[0]['path'], plays()
                music('Off')
                assert dw.until(lambda: daemon.state == 'stopped'), daemon.got
                assert setting('album.show_music') == 'off'
                step('b', page)
                step('start', show)
                assert len(plays()) == 1, 'it was Off'
                music('Shuffle All')
                assert dw.until(lambda: len(plays()) == 2), daemon.got
                step('b', page)
                assert dw.until(lambda: daemon.state == 'stopped'), 'the music it started plays on'
                # A song of MP4's plays on in it, and is back after another
                step('b', HOME, 'Captures')
                assert w.to('left', 'Music', HOME)
                step('a', MUSIC + ' / Albums', 'Evening Mile')
                details('Play', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 3)
                step('b', MUSIC + ' / Albums')
                step('b', HOME, 'Music')
                assert w.to('right', 'Captures', HOME)
                step('a', page, newest)
                step('start', show)
                assert len(plays()) == 3, 'what plays is not begun again'
                music('Shuffle All')
                assert dw.until(lambda: len(plays()) == 4)
                step('b', page)
                assert dw.until(lambda: len(plays()) == 5), 'the song of before is not back'
                assert plays()[4]['path'] == plays()[2]['path'], plays()
                return
            if case in ('film-restart', 'film-cancel'):
                films = VIDEOS + ' / Films'
                step('a', HOME, 'Ferry Ride')
                step('down', HOME, 'Videos')
                step('a', VIDEOS + ' / All')
                step('l1', films, 'Ferry Ride')
                if case == 'film-cancel':
                    details('Resume', 'Now Playing')
                    step('b', films, 'Ferry Ride')
                    step('right', films, 'Zulu')
                    step('a', VIDEOS + ' / Zulu')
                    step('b', films, 'Zulu')
                    assert len(plays()) == 1
                else:
                    step('a', VIDEOS + ' / Ferry Ride')
                    assert w.press('x') and dw.until(lambda: w.at(focus='Play from Start')), w.state()
                    step('a', 'Now Playing')
                    assert dw.until(lambda: len(plays()) == 1) and float(plays()[0]['at']) == 0
                    assert w.press('r1') and dw.until(lambda: len(plays()) == 2), plays()
                    assert plays()[1]['path'].endswith('/Zulu.mp4')
                    step('b', films, 'Zulu')
                return
            if case == 'clip-ended':
                clips = MUSIC + ' / Music Videos'
                step('a', HOME, SHOW)
                step('down', HOME, 'Videos')
                music_videos('Static Bloom')
                step('right', clips, 'Violet Exit')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1 and setting('mp4.resume'))
                step('b', clips, 'Violet Exit')
                details('Up Next', 'Music Videos / Up Next', 'Violet Exit')
                daemon.end()
                assert dw.until(lambda: setting('mp4.resume') is None)
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 2), plays()
                assert plays()[1]['path'].endswith(paths[3]) and float(plays()[1]['at']) == 0
                return
            if case == 'direct-resume':
                step('a', HOME, SHOW)
                step('down', HOME, 'Videos')
                step('a', VIDEOS + ' / All', SHOW)
                for key, tab, focus in [('r1', 'Shows', SHOW), ('r1', 'Films', 'Ferry Ride')]:
                    step(key, VIDEOS + ' / ' + tab, focus)
                    details(None, 'Now Playing')
                    assert dw.until(lambda: daemon.state == 'playing')
                    assert w.press('a') and dw.until(lambda: daemon.state == 'paused')
                    before = len(plays())
                    step('b', VIDEOS + ' / ' + tab, focus)
                    details(None, 'Now Playing')
                    assert dw.until(lambda: daemon.state == 'playing'), daemon.got
                    assert len(plays()) == before, daemon.got
                    step('b', VIDEOS + ' / ' + tab, focus)
                return
            if case == 'artist-queue':
                albums, artists = MUSIC + ' / Albums', MUSIC + ' / Artists'
                step('a', HOME, SHOW)
                step('down', HOME, 'Videos')
                step('left', HOME, 'Music')
                step('a', albums, 'Evening Mile')
                for tab, total in ((albums, 1), (artists, 2), (albums, 1)):
                    w.afresh()
                    details('Play', 'Now Playing')
                    step('down', 'Now Playing / Up Next', 'Violet Exit')
                    assert dw.until(lambda: f'Up Next · 1 / {total}' in w.drawn_afresh()), (total, w.drawn_afresh())
                    if total == 2:
                        step('down', 'Now Playing / Up Next', 'Glass Moon')
                    step('b', 'Now Playing')
                    step('b', tab)
                    if total == 1:
                        step('r1', artists, 'Mira Vale')
                    else:
                        step('l1', albums, 'Evening Mile')
                return
            if case == 'records':
                albums = MUSIC + ' / Albums'
                artists = MUSIC + ' / Artists'
                clips = MUSIC + ' / Music Videos'
                step('a', HOME, SHOW)
                step('down', HOME, 'Videos')
                step('left', HOME, 'Music')
                assert w.press('a') and dw.until(lambda: w.at(MUSIC))
                assert w.at(albums, 'Evening Mile'), w.state()
                step('r1', artists, 'Mira Vale')
                step('r1', clips, 'Static Bloom')
                step('right', clips, 'Violet Exit')
                assert not plays()
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1)
                assert plays()[0]['path'].endswith(paths[3]) and float(plays()[0]['at']) == 0
                step('b', clips, 'Violet Exit')
                step('left', clips, 'Static Bloom')
                details('Up Next', 'Music Videos / Up Next', 'Violet Exit')
                step('b', clips, 'Static Bloom')
                details('Up Next', 'Music Videos / Up Next', 'Violet Exit')
                step('up', 'Music Videos / Up Next', 'Static Bloom')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 2)
                assert plays()[1]['path'].endswith(paths[4]) and float(plays()[1]['at']) == 0
                step('b', clips, 'Static Bloom')
                step('r1', albums, 'Evening Mile')
                step('a', 'Mira Vale / Evening Mile', 'Violet Exit')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 3)
                assert plays()[2]['path'].endswith(paths[6]) and setting('mp4.look') == 'cassette'
                assert w.press('start') and dw.until(lambda: setting('mp4.look') == 'vinyl')
                step('b', 'Mira Vale / Evening Mile', 'Violet Exit')
                step('b', albums, 'Evening Mile')
                details('Play', 'Now Playing')
                assert setting('mp4.look') == 'vinyl' and len(plays()) == 3
                step('b', albums, 'Evening Mile')
                step('down', MUSIC + ' / Library')
                step('b', albums, 'Evening Mile')
                # Previewing clips does not replace the song queue until Y.
                step('l1', clips, 'Static Bloom')
                details('Up Next', 'Music Videos / Up Next', 'Static Bloom')
                assert len(plays()) == 3
                step('y', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 4)
                assert '/Music Videos/' in plays()[-1]['path'] and float(plays()[-1]['at']) == 0
                step('b', clips)
                assert w.state()['focus'] in ('Static Bloom', 'Violet Exit')
                step('b', HOME, 'Music')
                return
            if case == 'cinema':
                step('a', HOME, SHOW)
                step('down', HOME, 'Videos')
                step('a', VIDEOS + ' / All')
                step('r1', VIDEOS + ' / Shows', SHOW)
                assert dw.until(lambda: any('Ira delivers' in x for x in w.drawn())), w.drawn()[-20:]
                step('a', VIDEOS + ' / ' + SHOW, 'The Blue Parcel')
                step('l1', VIDEOS + ' / ' + SHOW, 'Wind Map')
                step('b', VIDEOS + ' / Shows', SHOW)
                step('r1', VIDEOS + ' / Films', 'Ferry Ride')
                step('a', VIDEOS + ' / Ferry Ride')
                assert dw.until(lambda: any('One last trip' in x for x in w.drawn())), w.drawn()[-20:]
                assert not plays()
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1) and plays()[0]['path'].endswith(paths[5])
                step('b', VIDEOS + ' / Films', 'Ferry Ride')
                step('r1', VIDEOS + ' / All')
                step('r1', VIDEOS + ' / Shows', SHOW)
                details('Resume', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 2)
                assert plays()[1]['path'].endswith(EP) and float(plays()[1]['at']) == 81
                step('b', VIDEOS + ' / Shows', SHOW)
                step('b', HOME, 'Videos')
                return
            if case == 'spacing':
                step('a', HOME, SHOW)
                step('down', HOME, 'Videos')
                video_tools()
                for row in ('Recently Added', 'Folders', 'Search'):
                    step('down', VIDEOS + ' / Library', row)
                issues = [line for line in w.text().splitlines() if 'fit: overflow:' in line]
                assert not issues, issues
                return
            if case == 'pt-BR':
                home, music, videos = 'MP4 / Biblioteca', 'MP4 / Música', 'MP4 / Vídeos'
                step('a', home, SHOW)
                step('down', home, 'Vídeos')
                step('a', videos + ' / Tudo', SHOW)
                step('down', videos + ' / Biblioteca')
                assert w.to('down', 'Recentes', videos + ' / Biblioteca'), w.state()
                step('a', videos + ' / Recentes')
                step('b', videos + ' / Biblioteca', 'Recentes')
                step('b', videos + ' / Tudo', SHOW)
                step('b', home, 'Vídeos')
                step('left', home, 'Música')
                step('a', music + ' / Álbuns')
                step('down', music + ' / Biblioteca', 'Playlists')
                step('a', 'Música / Playlists')
                step('down', 'Música / Playlists', 'Recentes')
                return
            if entry:
                expected = 'Violet Exit' if saved_song else 'The Signal House' if case == 'entry-book' else SHOW
                direct = case in ('entry-playing', 'entry-paused', 'entry-episode', 'entry-clip')
                step('a', HOME, expected)
                if direct:
                    if case == 'entry-clip':
                        step('down', HOME, 'Videos')
                        music_videos()
                        step('y', 'Now Playing')
                        step('b', MUSIC + ' / Music Videos')
                        step('b', HOME, 'Music')
                        assert w.press('up')
                    else:
                        step('a', 'Now Playing')
                    assert dw.until(lambda: len(plays()) == 1)
                    if case == 'entry-paused':
                        assert w.press('a') and dw.until(lambda: daemon.state == 'paused')
                    if case == 'entry-clip':
                        expected = 'Violet Exit' if plays()[0]['path'].endswith(paths[3]) else 'Static Bloom'
                    if case == 'entry-clip':
                        expect(HOME, expected)
                    else:
                        step('b', HOME, expected)
                step('b', 'systems', 'MP4')
                # A fresh opening from the card must show the same item as
                # Back from the shortcut, without restarting or pausing it.
                step('a', HOME, expected)
                reference = w.state()
                step('b', 'systems', 'MP4')
                prior = daemon.state, len(plays()), daemon.got.count('STOP')
                step('select', dw.SHEET)
                if direct:
                    step('a', 'Now Playing')
                    assert w.press('b')
                else:
                    assert w.press('a')
                assert dw.until(lambda: w.state().get('screen') not in ('', None, dw.SHEET, 'Now Playing'))
                actual = w.state()
                keys = ('screen', 'focus', 'cursor')
                assert all(reference.get(k) == actual.get(k) for k in keys), (case, reference, actual)
                assert (daemon.state, len(plays()), daemon.got.count('STOP')) == prior
                step('b', 'systems', 'MP4')
                return
            if case in ('quick', 'playlist'):
                step('a', HOME, 'Violet Exit')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1)
                assert plays()[0]['path'].endswith(track) and float(plays()[0]['at']) == 0, plays()
                if case == 'playlist':
                    assert w.press('r1')
                    assert dw.until(lambda: len(plays()) == 2)
                    assert plays()[1]['path'].endswith(paths[-1]), plays()
                else:
                    step('b', HOME, 'Violet Exit')
                    step('x', 'Violet Exit', 'Play Next')
                    step('b', HOME, 'Violet Exit')
                    step('a', 'Now Playing')
                    step('down', 'Now Playing / Up Next')
                    step('b', 'Now Playing')
                    step('b', HOME, 'Violet Exit')
                    step('select', dw.SHEET)
                    step('a', 'Now Playing')
                    step('b', HOME, 'Violet Exit')
                return
            if case == 'clip':
                # Music videos alone on the card, and nothing used yet: the
                # sections alone, and Music opens on them
                step('a', HOME, 'Music')
                step('a', MUSIC + ' / Music Videos')
                step('y', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1)
                step('b', MUSIC + ' / Music Videos')
                step('b', HOME, 'Music')
                step('up', HOME)
                assert w.state()['focus'] in ('Static Bloom', 'Violet Exit'), w.state()
                step('a', 'Now Playing')
                assert len(plays()) == 1, plays()
                return
            if case == 'parent':
                step('a', HOME, 'Ferry Ride')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1)
                assert plays()[0]['path'].endswith(paths[5]) and float(plays()[0]['at']) == 300, plays()
                step('b', HOME, 'Ferry Ride')
                folder('Tape Box')
                parent = 'MP4 / Folders / Videos/Tape Box'
                step('a', parent, 'Season 1')
                step('x', 'Folder Type', 'Music Videos')
                step('up', 'Folder Type', 'Automatic')
                step('a', parent, 'Season 1')
                step('down', parent, 'Ferry Ride.mp4')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 2), (plays(), daemon.got)
                assert plays()[1]['path'] == plays()[0]['path'] and float(plays()[1]['at']) == 300
                # L1 at 300 s seeks to zero. L1 at zero goes to the new season.
                assert w.press('l1') and dw.until(lambda: 'SEEK\tat=0.0' in daemon.got), daemon.got
                assert w.press('l1') and dw.until(lambda: len(plays()) == 3), plays()
                assert plays()[2]['path'].endswith('Season 1/S01E01 - Morning.mp4'), plays()
                return
            if case == 'position':
                step('a', HOME, 'Ferry Ride')
                folder('Tape Box')
                retype('Tape Box', 'Automatic', 'Music Videos')
                step('a', 'MP4 / Folders / Videos/Tape Box', 'Ferry Ride.mp4')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1)
                assert float(plays()[0]['at']) == 0
                with daemon.lock:
                    daemon.at = 90.0
                    daemon.send('POS\tat=90.0\tlen=600.0')
                assert dw.until(lambda: '1:30' in w.drawn())
                assert w.press('a')
                assert dw.until(lambda: (setting('mp4.resume') or '').startswith('paused\t')), daemon.got
                step('b', 'MP4 / Folders / Videos/Tape Box')
                step('b', 'MP4 / Folders / Videos', 'Tape Box')
                assert position() == 300.0
                assert setting('mp4.resume') == 'paused\talbum\t0.0\t' + paths[5], setting('mp4.resume')
                retype('Tape Box', 'Music Videos', 'Films')
                assert setting('mp4.resume') is None
                step('b', VIDEOS + ' / Library', 'Folders')
                step('b', VIDEOS + ' / All')
                step('b', HOME, 'Videos')
                music_videos()
                step('y', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 2)
                assert position() == 300.0, position()
                step('b', MUSIC + ' / Music Videos')
                step('b', HOME, 'Music')
                step('right', HOME, 'Videos')
                folder('Tape Box')
                step('a', 'MP4 / Folders / Videos/Tape Box', 'Ferry Ride.mp4')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 3)
                assert plays()[2]['path'].endswith(paths[5]) and float(plays()[2]['at']) == 300, plays()
                return
            if case == 'rules':
                step('a', HOME, SHOW)
                step('down', HOME, 'Videos')
                step('a', VIDEOS + ' / All', SHOW)
                step('a', VIDEOS + ' / ' + SHOW, 'The Blue Parcel')
                step('l1', VIDEOS + ' / ' + SHOW, 'Wind Map')
                step('a', 'Now Playing')
                step('b', VIDEOS + ' / ' + SHOW)
                step('b', VIDEOS + ' / All', SHOW)
                step('b', HOME, 'Videos')
                folder(SHOW)
                retype(SHOW, 'Automatic', 'Films')
                step('a', 'MP4 / Folders / Videos/Cloud Post', 'Season 1')
                step('a', 'MP4 / Folders / Videos/Cloud Post/Season 1')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 2), plays()
                assert plays()[1]['path'] == plays()[0]['path'], plays()
                daemon.end()
                assert dw.until(lambda: len(plays()) > 2 or w.at('MP4 / Folders / Videos/Cloud Post/Season 1'))
                assert len(plays()) == 2, plays()
                return
            if saved_song:
                step('a', HOME)
                assert w.state()['focus'] == 'Violet Exit', w.state()
                assert not plays()
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 1)
                assert plays()[0]['path'].endswith(paths[-2]) and float(plays()[0]['at']) == 67, plays()
                step('b', HOME, 'Violet Exit')
                step('x', 'Violet Exit', 'Play Next')
                step('b', HOME, 'Violet Exit')
                step('right', HOME, 'The Signal House')
                step('a', 'Now Playing')
                assert dw.until(lambda: len(plays()) == 2)
                assert plays()[1]['path'].endswith(paths[-1]) and float(plays()[1]['at']) == 75, plays()
                step('b', HOME, 'The Signal House')
                print(device, 'paused song at 67 s, Up Next and audiobook at 75 s passed', flush=True)
                return
            step('a', HOME, SHOW)
            shot('home')
            if not only:
                assert w.press('left')
                assert dw.until(lambda: w.at(HOME) and w.state().get('focus') != SHOW)
                assert w.state()['focus'] == 'The Signal House', w.state()
                step('right', HOME, SHOW)
            assert not plays()
            step('x', 'The Blue Parcel', 'Play from Start')
            step('b', HOME, SHOW)
            assert not plays()
            step('a', 'Now Playing')
            assert dw.until(lambda: len(plays()) == 1)
            assert plays()[0]['path'].endswith(EP) and float(plays()[0]['at']) == 81.0, plays()
            step('b', HOME, SHOW)
            step('down', HOME, 'Videos')
            video_tools()
            shot('videos')
            step('a', VIDEOS + ' / Continue Watching', SHOW)
            step('b', VIDEOS + ' / Library', 'Continue Watching')
            step('b', VIDEOS + ' / All', SHOW)
            step('r1', VIDEOS + ' / Shows', SHOW)
            step('b', HOME, 'Videos')
            music_videos()
            assert w.state()['focus'] in ('Static Bloom', 'Violet Exit'), w.state()
            step('y', 'Now Playing')
            assert dw.until(lambda: len(plays()) == 2)
            assert '/Music Videos/' in plays()[-1]['path']
            assert float(plays()[-1]['at']) == 0, plays()[-1]
            assert w.press('r1') and dw.until(lambda: len(plays()) == 3)
            assert float(plays()[-1]['at']) == 0, plays()[-1]
            assert '/Music Videos/' in plays()[-1]['path'] and plays()[1]['path'] != plays()[2]['path']
            assert w.press('l1') and dw.until(lambda: len(plays()) == 4)
            assert plays()[1]['path'] == plays()[3]['path']
            step('b', MUSIC + ' / Music Videos')
            step('b', HOME, 'Music')
            print(device, 'episode at 81 s, Back, Continue Watching and clip queue passed', flush=True)
            step('right', HOME, 'Videos')
            video_tools('Folders')
            step('a', 'MP4 / Folders / Videos')
            assert w.to('down', 'Tape Box'), w.state()
            step('a', 'MP4 / Folders / Videos/Tape Box', 'Ferry Ride.mp4')
            step('b', 'MP4 / Folders / Videos', 'Tape Box')
            stops = daemon.got.count('STOP')
            step('x', 'Folder Type', 'Automatic')
            step('down', 'Folder Type', 'Music Videos')
            step('a', 'MP4 / Folders / Videos', 'Tape Box')
            step('x', 'Folder Type', 'Music Videos')
            step('up', 'Folder Type', 'Automatic')
            step('a', 'MP4 / Folders / Videos', 'Tape Box')
            assert daemon.got.count('STOP') == stops, daemon.got
            assert (card / paths[5]).read_bytes() == b'fixture'
            step('b', VIDEOS + ' / Library', 'Folders')
            # A folder change read the library again: the covers are opened
            # anew, on the tab they were on.
            step('b', VIDEOS + ' / All', SHOW)
            if only:
                step('l1', VIDEOS + ' / Films', 'Ferry Ride')
                assert len(plays()) == 4
            step('b', HOME, 'Videos')
            if not only:
                step('left', HOME, 'Music')
                step('a', MUSIC + ' / Albums', 'Evening Mile')
                step('down', MUSIC + ' / Library')
                assert w.to('down', 'Songs', MUSIC + ' / Library')
                step('b', MUSIC + ' / Albums', 'Evening Mile')
                step('r1', MUSIC + ' / Artists', 'Mira Vale')
                step('l1', MUSIC + ' / Albums', 'Evening Mile')
                step('b', HOME, 'Music')
                step('left', HOME, 'Search')
                assert w.to('left', 'Audiobooks', HOME)
                step('a', 'MP4 / Audiobooks', 'The Signal House')
                step('b', HOME, 'Audiobooks')
            step('menu', 'MP4')
            step('b', HOME, 'Videos' if only else 'Audiobooks')
            step('b', 'systems', 'MP4')
            assert not any('fit: overflow:' in row and '|MP4 / Videos' in row for row in w.text().splitlines())
            print(device, 'folder override, undo, unchanged file, MENU and Back passed', flush=True)
        finally:
            if p.poll() is None:
                try:
                    if case == 'follow':
                        p.terminate()
                    else:
                        dw.ask(sock, 'quit')
                    p.wait(timeout=dw.CEILING)
                except (OSError, subprocess.TimeoutExpired):
                    p.kill()
                    p.wait()
            blocked.close()
            daemon.close()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='mp4h-') as d:
        run(Path(d), 'r36s', case='books')
        print('PASS audiobook resume, file selection, speed and Back', flush=True)
    with tempfile.TemporaryDirectory(prefix='mp4h-') as d:
        run(Path(d), 'r46h', case='spacing')
        print('PASS video labels and counts on a tall panel', flush=True)
    for case in ['idle', 'saved', 'playing', 'paused', 'episode', 'clip', 'video', 'book']:
        with tempfile.TemporaryDirectory(prefix='mp4h-') as d:
            run(Path(d), 'r36s', case='entry-' + case)
            print('PASS entry', case, flush=True)
    for case in ['book-break', 'slideshow', 'search', 'help', 'records', 'artist-queue', 'direct-resume', 'cinema', 'clip-ended', 'film-cancel', 'film-restart', 'pt-BR', 'follow', 'locked', 'missing', 'absent', 'held', 'parent', 'position', 'rules', 'playlist', 'quick', 'clip', 'boot']:
        with tempfile.TemporaryDirectory(prefix='mp4h-') as d:
            run(Path(d), 'pixel2', case=case)
            print('PASS', case, flush=True)
    for device in ['pixel2', 'brick']:
        with tempfile.TemporaryDirectory(prefix='mp4h-') as d:
            run(Path(d), device, device == 'brick')
    with tempfile.TemporaryDirectory(prefix='mp4h-') as d:
        run(Path(d), 'pixel2', saved_song=True)
