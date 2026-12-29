#!/usr/bin/env python3
"""test_linux.py <Setup-linux.run> <original game> <work folder> [<folder with files of the 1C disc>] [case...]: installing and removing on Linux, all cases at once, each on its own copy.
The original is only read. The work folder should be on a file system where the case of letters matters."""
import concurrent.futures, hashlib, os, re, shutil, signal, subprocess, sys, time
from pathlib import Path

run_file, original, work = (Path(a).resolve() for a in sys.argv[1:4])
disc = Path(sys.argv[4]).resolve() if len(sys.argv) > 4 and '/' in sys.argv[4] else None
chosen = [a for a in sys.argv[4:] if '/' not in a]
GOG_ONLY = re.compile(r'(unins\d+\..*|Launch Submarine Titans\.lnk)$', re.I)


def tree(folder):
    return {str(f.relative_to(folder)): hashlib.md5(f.read_bytes()).hexdigest() for f in Path(folder).rglob('*') if f.is_file()}


class Case:
    def __init__(self, name):
        self.name, self.lines, self.failed = name, [], False
        self.folder = work / name
        shutil.rmtree(self.folder, ignore_errors=True)
        self.folder.mkdir(parents=True)
        self.game = self.folder / 'Submarine Titans'
        self.env = dict(os.environ, HOME=str(self.folder), XDG_DATA_HOME=str(self.folder / 'data'), XDG_CONFIG_HOME=str(self.folder / 'config'), ST_SETUP_LANGUAGE='en')

    def check(self, what, is_right, more=''):
        self.failed |= not is_right
        self.lines.append(('ok      ' if is_right else 'FAILED  ') + what + ('' if is_right else f'  {more}'))

    def setup(self, *arguments, program=run_file):
        done = subprocess.run([sys.executable, str(program), *map(str, arguments)], env=self.env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.output = done.stdout
        return done.returncode

    def copy_game(self):
        shutil.copytree(original, self.game, copy_function=shutil.copyfile)
        self.before = tree(self.game)

    def is_original(self, what, folder=None):
        now = tree(folder or self.game)
        wrong = sorted(k for k in now.keys() | self.before.keys() if now.get(k) != self.before.get(k))
        self.check(what + ': as the original', not wrong, wrong[:5])

    def settings(self, folder, **changes):
        file = folder / 'subtitans.ini'
        text = file.read_text()
        for name, value in changes.items():
            text = re.sub(rf'(?m)^{name}=.*$', f'{name}={value}', text)
        file.write_text(text)
        return dict(re.findall(r'(?m)^(\w+)=(.*)$', text))


def case_copy(c):
    """Into a copy, English, then an update and taking it back. The names have spaces and other signs."""
    copy = c.folder / "Titans $1 'new' %"
    c.before = {k: v for k, v in tree(original).items() if not GOG_ONLY.fullmatch(k)}
    c.check('installs', c.setup('--install', original, '--copy', copy) == 0, c.output)
    c.check('library and settings are there', all((copy / f).is_file() for f in ('d3drm.dll', 'subtitans.dll', 'subtitans.ini', 'remaster/linux.py', 'Submarine Titans Remaster.sh')))
    entries = sorted((c.folder / 'data/applications').glob('*.desktop'))
    c.check('two entries in the menu', len(entries) == 2, entries)
    if shutil.which('desktop-file-validate'):
        valid = subprocess.run(['desktop-file-validate', *entries], stdout=subprocess.PIPE, text=True)
        c.check('the entries are valid', valid.returncode == 0, valid.stdout)
    c.settings(copy, Width=1280, SkipVideos='true')
    c.check('updates', c.setup('--install', copy) == 0, c.output)
    values = c.settings(copy)
    c.check('the update keeps the settings', (values['Width'], values['SkipVideos']) == ('1280', 'true'), values)
    c.check('a copy of a copy is refused', c.setup('--install', copy, '--copy', c.folder / 'x') == 1)
    c.check('the program in the folder removes', c.setup('--remove', copy, program=copy / 'remaster/linux.py') == 0, c.output)
    c.is_original('removed', copy)
    c.check('no entry stays in the menu', not list((c.folder / 'data/applications').glob('*.desktop')))
    c.check('removing twice is refused', c.setup('--remove', copy) == 1)


def case_letters(c):
    """The game was unpacked with other letters in its names: everything is found, and comes back under the names it had."""
    shutil.copytree(original, c.game, copy_function=shutil.copyfile)
    for file in sorted(c.game.rglob('*'), key=lambda f: -len(f.parts)):
        file.rename(file.with_name(file.name.upper() if len(file.name) % 2 else file.name.lower()))
    c.before = tree(c.game)
    c.check('installs', c.setup('--install', c.game, *(['--disc', disc] if disc else []), '--no-shortcuts') == 0, c.output)
    names = [str(f.relative_to(c.game)).lower() for f in c.game.rglob('*')]
    c.check('no name is there twice', len(names) == len(set(names)), [n for n in names if names.count(n) > 1][:5])
    c.check('removes', c.setup('--remove', c.game) == 0, c.output)
    c.is_original('removed')


def case_killed(c):
    """A power cut or Ctrl+C at several moments."""
    c.copy_game()
    for signals, name in ((signal.SIGKILL, 'killed'), (signal.SIGINT, 'cancelled')):
        for seconds in (.3, .6, 1, 1.6):
            process = subprocess.Popen([sys.executable, str(run_file), '--install', str(c.game), '--no-shortcuts', *(['--disc', str(disc)] if disc else [])], env=c.env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            time.sleep(seconds)
            was_running = process.poll() is None
            process.send_signal(signals)
            process.wait()
            has_record = (c.game / 'remaster/files.txt').is_file()
            what = f'{name} after {seconds} s' + ('' if was_running else ' (was done)')
            if has_record:
                c.check(what + ', removes', c.setup('--remove', c.game) == 0, c.output)
            if signals == signal.SIGKILL and not has_record:  # Before the first change: only saved originals may lie around
                now = tree(c.game)
                c.check(what + ': the game is untouched', all(now.get(k) == v for k, v in c.before.items()))
                shutil.rmtree(c.game / 'remaster', ignore_errors=True)
            else:
                c.is_original(what)


def case_russian(c):
    """Russian from the disc: later, without the disc, with a damaged file."""
    sha = lambda f: hashlib.sha256(f.read_bytes()).hexdigest() if f.is_file() else None
    listed = [line.split('\t') for line in Path(__file__).with_name('files').joinpath('russian.txt').read_text('utf-8').splitlines()]
    used = lambda: sum(sha(c.game / path.replace('\\', '/')) == hash for hash, _, path, _ in listed)
    c.copy_game()
    N = '--no-shortcuts'
    c.check('installs in English', c.setup('--install', c.game, '--no-ru', N) == 0 and used() < len(listed), c.output)
    c.check('a wrong disc is refused', c.setup('--install', c.game, '--disc', '/usr', N) == 1)
    c.check('adds Russian', c.setup('--install', c.game, '--disc', disc, N) == 0 and used() == len(listed), f'{used()} of {len(listed)} {c.output}')
    c.check('updates without the disc', c.setup('--install', c.game, N) == 0 and used() == len(listed), c.output)
    c.check('removes', c.setup('--remove', c.game) == 0, c.output)
    c.is_original('removed')
    bad = c.folder / 'disc'
    shutil.copytree(disc, bad, copy_function=shutil.copyfile)
    file = max((f for f in bad.rglob('*') if f.is_file()), key=lambda f: f.name)
    data = bytearray(file.read_bytes()); data[len(data) // 2] ^= 1; file.write_bytes(data)
    c.check('a damaged disc fails', c.setup('--install', c.game, '--disc', bad, N) == 1 and file.name.lower() in c.output.lower(), c.output)
    c.is_original('after the failure')


def case_damaged(c):
    """A saved original is lost: nothing may change."""
    c.copy_game()
    c.setup('--install', c.game, '--no-shortcuts')
    saved = max((c.game / 'remaster/backup').rglob('*'), key=lambda f: f.stat().st_size if f.is_file() else 0)
    saved.rename(c.folder / 'saved')
    now = tree(c.game)
    c.check('removing is refused', c.setup('--remove', c.game) == 1 and 'Nothing was changed' in c.output, c.output)
    c.check('nothing was touched', tree(c.game) == now)
    shutil.move(c.folder / 'saved', saved)
    c.check('removes with it', c.setup('--remove', c.game) == 0, c.output)
    c.is_original('removed')


def run(name):
    c = Case(name)
    try:
        globals()['case_' + name](c)
    except Exception as e:
        c.check(f'the test itself: {type(e).__name__}', False, e)
    if not c.failed:
        shutil.rmtree(c.folder)
    return c


if __name__ == '__main__':
    names = chosen or ['copy', 'letters', 'killed', 'damaged'] + (['russian'] if disc else [])
    with concurrent.futures.ThreadPoolExecutor(len(names)) as pool:
        cases = list(pool.map(run, names))
    for c in cases:
        print(c.name, *c.lines, sep='\n  ')
    sys.exit(any(c.failed for c in cases))
