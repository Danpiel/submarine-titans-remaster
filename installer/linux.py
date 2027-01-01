#!/usr/bin/env python3
"""Installs the remaster over Submarine Titans (GOG 1.1.0) on Linux or into a separate copy of it, starts the game with Wine and takes the remaster back out.

The files to install are the zip of the Windows installer (see build.py): appended to this program (one .run file), or in a Setup.exe beside it.
The copy of the program in the game folder has no files to install. It starts the game, changes the settings and removes.
The list of changes and the saved originals are the same as those of Installer.cs, so either of the two can take back what the other one did.

Without questions: --install <game> [--copy <new folder>] [--no-hd] [--no-ru] [--disc <1C disc>] [--no-shortcuts], --remove <game>, --play <game>, --settings <game>, --update <game>, --check-updates
"""
import sys
if sys.version_info < (3, 8):
    sys.exit('Python 3.8 or later is needed.')
import argparse, fcntl, glob, hashlib, http.client, json, os, re, shutil, signal, subprocess, tempfile, urllib.error, urllib.request, zipfile
from pathlib import Path

VERSION = '1.2.2'
REPOSITORY = 'Danpiel/submarine-titans-remaster'
RELEASE_KEY = bytes.fromhex('4fad72d0b84f251a92529ea8022171a8de0b99dc50445ab09b755e53a4c6fe80')  # Of Danpiel, Ed25519 on a hardware token, fingerprint 09A3E978A69DEAF1DB6A0F223617EDC8425AEF1C. Whoever gets into the account on GitHub still can't sign with it
PAGE = f'https://github.com/{REPOSITORY}/releases/latest'
STAND_IN = os.environ.get('ST_UPDATES')  # For the tests
SITE = STAND_IN or f'https://github.com/{REPOSITORY}'
API = STAND_IN + '/api' if STAND_IN else f'https://api.github.com/repos/{REPOSITORY}'
RAW = STAND_IN + '/raw' if STAND_IN else f'https://raw.githubusercontent.com/{REPOSITORY}'
GAME_HASH = '86fad7845393f34671993fb767d345bb471a764548a2618da835637a926284de'  # ST.exe of GOG 1.1.0
MARKER = 'ST_String.dll'  # Tells the language, the Windows programs use it the same way
SETTINGS = 'subtitans.ini'
RECORD = 'remaster\\files.txt'
BACKUP = 'remaster\\backup\\'
RESERVE = 50 << 20
COPY_NAME = ' Remaster'
HOME = Path.home()
DATA = Path(os.environ.get('XDG_DATA_HOME') or HOME / '.local/share')
CONFIG = Path(os.environ.get('XDG_CONFIG_HOME') or HOME / '.config')
PREFIX = DATA / 'submarine-titans-remaster/prefix'  # A Wine folder of its own: nothing else on the system changes

IS_RUSSIAN = (os.environ.get('ST_SETUP_LANGUAGE') or os.environ.get('LC_ALL') or os.environ.get('LC_MESSAGES') or os.environ.get('LANG') or '').startswith('ru')


def T(russian, english):
    return russian if IS_RUSSIAN else english


class Problem(Exception):
    """Something the user can understand and solve. The text is shown as it is."""


# --- Files. The lists have the paths of Windows, and on Linux the case of the letters matters

def at(root, path):
    """The file of a Windows path below a folder, whatever the case of its letters. What isn't there gets the name from the path."""
    place = Path(root)
    for name in str(path).replace('\\', '/').split('/'):
        exact = place / name
        if not os.path.lexists(exact) and place.is_dir():
            exact = next((e for e in place.iterdir() if e.name.lower() == name.lower()), exact)
        place = exact
    return place


def is_outside(path):
    """Whether a path of the list is not below the game: a menu entry, or a shortcut on the desktop of Windows."""
    return path.startswith('/') or path[1:2] == ':'


def hash_of(file):
    sha = hashlib.sha256()
    with open(file, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            sha.update(block)
    return sha.hexdigest()


def delete(file):
    if os.path.lexists(file):
        os.unlink(file)


def delete_empty_folders(game, path):
    folder = at(game, path).parent
    while folder != Path(game) and Path(game) in folder.parents:
        if folder.is_dir():
            if any(folder.iterdir()):
                return
            folder.rmdir()
        folder = folder.parent


def size_text(size):
    return f'{size / (1 << 30):.1f} ' + T('ГБ', 'GB') if size >= 1 << 30 else f'{size >> 20} ' + T('МБ', 'MB')


class Payload:
    """What the installer brings along: files of the parts "core", "hd" and "ru"."""

    class Item:
        def __init__(self, fields):
            self.part, self.hash, self.size, self.path = fields[0], fields[1], int(fields[2]), fields[3]
            self.source = fields[4] if len(fields) > 4 else None  # Where the file lies on the 1C disc

    def __init__(self, file):
        self.zip = zipfile.ZipFile(file)
        self.names = {name.replace('\\', '/').lower(): name for name in self.zip.namelist()}
        self.items = [self.Item(line.split('\t')) for line in self.zip.read('files.txt').decode('utf-8-sig').splitlines() if line]
        if not self.has('core'):  # Setup.exe for Windows has only the big files in its zip
            raise KeyError('core')
        self.disc = None

    @staticmethod
    def find(given=None):
        """From the file that was named, this program itself, or an installer beside it."""
        own = Path(__file__).resolve()
        if own.parent.is_file():
            own = own.parent  # This program runs out of a zip
        files = [Path(given)] if given else [own, *(own.parent / name for name in ('Setup-linux.run', 'Setup-linux-small.run'))]
        for file in files:
            if file.is_file() and zipfile.is_zipfile(file):
                try:
                    return Payload(file)
                except KeyError:  # Another zip
                    pass
        if given:
            raise Problem(T('В этом файле нет ремастера: ', 'There is no remaster in this file: ') + str(given))
        return None

    def size_of(self, part):
        return sum(i.size for i in self.items if i.part == part)

    def has(self, part):
        return any(i.part == part for i in self.items)

    def open(self, item):
        if item.source:
            return open(at(self.disc, item.source), 'rb')
        return self.zip.open(self.names[(item.part + '/' + item.path.replace('\\', '/')).lower()])

    @property
    def disc_items(self):
        return [i for i in self.items if i.source]

    def disc_problem(self, folder):
        """Why the Russian files can't come from this folder, or None. Only looks at names and sizes, their content is checked while it is copied."""
        if not folder:
            return T('Вставьте и подключите диск «Морские Титаны» от 1С или его образ, либо укажите папку с его файлами.',
                     'Insert and mount the 1C disc of the game ("Морские Титаны") or its image, or name a folder with its files.')
        for item in self.disc_items:
            file = at(folder, item.source)
            if not file.is_file():
                return T('Это не диск «Морские Титаны» от 1С, нет файла ', 'This is not the 1C disc of the game, there is no ') + item.source
            if file.stat().st_size != item.size:
                return T('Это другое издание диска, отличается файл ', 'This is another release of the disc, a different file: ') + item.source
        return None

    def find_disc(self):
        """The folder where the disc or its image is mounted, or None."""
        mounts = []
        try:
            for line in Path('/proc/self/mounts').read_text().splitlines():
                folder, kind = line.split()[1:3]
                if kind in ('iso9660', 'udf', 'fuseblk', 'fuse.fuseiso'):
                    mounts.append(re.sub(r'\\([0-7]{3})', lambda m: chr(int(m.group(1), 8)), folder))
        except OSError:
            pass
        for folder in mounts + [f for pattern in ('/run/media/*/*', '/media/*', '/media/*/*', '/mnt/*') for f in glob.glob(pattern)]:
            try:
                if not self.disc_problem(folder):
                    return folder
            except OSError:
                pass
        return None


class Record:
    """What was changed in a game folder. Paths are relative to it, except for the entries in the menu."""

    def __init__(self, game):
        self.file = at(game, RECORD)
        self.replaced, self.added = {}, {}  # By the path in small letters: path and hash of the original, path
        if self.file.is_file():
            for line in self.file.read_text('utf-8-sig').splitlines():
                f = line.split('\t')
                if f[0] == 'replaced':
                    self.replaced[f[1].lower()] = (f[1], f[2])
                elif len(f) > 1:
                    self.add(f[1])

    def add(self, path):
        self.added.setdefault(path.lower(), path)

    def knows(self, path):
        return path.lower() in self.replaced or path.lower() in self.added

    def save(self):
        self.file.parent.mkdir(parents=True, exist_ok=True)
        new = self.file.with_name(self.file.name + '.new')
        with open(new, 'w', encoding='utf-8', newline='') as f:
            f.writelines(f'replaced\t{path}\t{hash}\n' for path, hash in self.replaced.values())
            f.writelines(f'added\t{path}\n' for path in self.added.values())
            f.flush()
            os.fsync(f.fileno())
        os.replace(new, self.file)


class Settings:
    """The file subtitans.ini. Comments and unknown settings stay as they are."""

    def __init__(self, text):
        self.text = text

    @staticmethod
    def load(game):
        with open(at(game, SETTINGS), encoding='utf-8-sig', newline='') as f:
            return Settings(f.read())

    def save(self, game):
        with open(at(game, SETTINGS), 'w', encoding='utf-8', newline='') as f:
            f.write(self.text)

    def values(self):
        return dict(re.findall(r'(?m)^(\w+)=([^\r\n]*)', self.text))

    def get(self, name, otherwise=''):
        return self.values().get(name, '').strip() or otherwise

    def set(self, name, value):
        self.text = re.sub(rf'(?m)^{name}=[^\r\n]*', lambda m: f'{name}={value}', self.text)


# --- Looking at a game folder

def is_installed(game):
    return at(game, RECORD).is_file()


def problem_of(game):
    """Why the remaster can't go into this folder, or None."""
    program = at(game, 'ST.exe')
    if not program.is_file():
        return T('В этой папке нет игры (файла ST.exe): ', 'There is no game in this folder (no ST.exe): ') + str(game)
    if hash_of(program) != GAME_HASH:
        return T('Это не версия GOG 1.1.0. Ремастер подходит только к ней.', 'This is not the GOG version 1.1.0, the only one the remaster is made for.')
    if not is_installed(game) and at(game, 'subtitans.dll').exists():
        return T('В этой папке уже стоит SubTitans, поставленный не этим установщиком. Выберите чистую игру.',
                 'SubTitans is in this folder already, put there by something else. Choose an unchanged game.')
    return None


def find_games():
    """Folders of the game: those of Heroic, and where Wine, Lutris or an unpacked installer usually put it. Those with the remaster first."""
    found = []
    for base in (CONFIG / 'heroic', HOME / '.var/app/com.heroicgameslauncher.hgl/config/heroic'):
        try:
            installed = json.loads((base / 'gog_store/installed.json').read_text('utf-8'))['installed']
            found += [g['install_path'] for g in installed if str(g.get('appName')) == '1476453752']
        except (OSError, ValueError, KeyError, TypeError):
            pass
    places = [HOME / '.wine/drive_c', *HOME.glob('Games/*/drive_c'), *HOME.glob('Games/Heroic/Prefixes/*/drive_c'), *HOME.glob('.local/share/wineprefixes/*/drive_c'), *HOME.glob('.local/share/bottles/bottles/*/drive_c')]
    for place in [*(p / d for p in places for d in ('GOG Games', 'Games', 'Program Files (x86)/GOG Galaxy/Games')), HOME / 'GOG Games', HOME / 'Games', HOME / 'Games/Heroic', HOME, Path.cwd()]:
        found += glob.glob(glob.escape(str(place)) + '/[Ss]ubmarine*[Tt]itans*')
    folders = []
    for f in map(Path, found):
        if at(f, 'ST.exe').is_file() and f.resolve() not in folders:
            folders.append(f.resolve())
    return sorted(folders, key=lambda f: not is_installed(f))


def check_not_running(game):
    for process in glob.glob('/proc/[0-9]*'):
        try:
            command = Path(process, 'cmdline').read_bytes().lower()
            if (b'st.exe' in command or b'steditor.exe' in command) and Path(os.readlink(process + '/cwd')) == Path(game).resolve():
                raise Problem(T('Сначала закройте игру.', 'Close the game first.'))
        except OSError:
            pass


# --- The languages: the files that differ are kept in lang/<code>. The game uses those that are copied over its folder

LANGUAGES = {'ru': 'Русский (с диска 1С)', 'en': 'English (GOG)'}


def languages(game):
    return [code for code in LANGUAGES if at(game, 'lang\\' + code).is_dir()]


def language_of(game):
    used = at(game, MARKER)
    if used.is_file():
        for code in languages(game):
            marker = at(game, f'lang\\{code}\\{MARKER}')
            if marker.is_file() and hash_of(marker) == hash_of(used):
                return code
    return None


def use_language(game, code):
    # The marker goes last, so an interrupted copy still counts as the previous language
    folder = at(game, 'lang\\' + code)
    for file in sorted((f for f in folder.rglob('*') if f.is_file()), key=lambda f: f.name.lower() == MARKER.lower()):
        copy_plainly(file, at(game, str(file.relative_to(folder))))


def copy_plainly(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    delete(target)
    shutil.copyfile(source, target)


# --- The work itself

class Setup:
    def __init__(self):
        self.total = self.done = 0
        self.text = ''
        self.shown = None

    def step(self, text):
        if self.shown is not None and sys.stdout.isatty():
            print()
        self.text, self.shown = text, None
        print(text, end='' if sys.stdout.isatty() else '\n', flush=True)

    def progress(self, size):
        self.done += size
        percent = min(100, self.done * 100 // self.total) if self.total else 0
        if sys.stdout.isatty() and percent != self.shown:
            self.shown = percent
            print(f'\r{self.text} {percent} %', end='', flush=True)

    def finish(self, text):
        if sys.stdout.isatty():
            print()
        print(text)

    def pour(self, source, target=None):
        """Copies and returns the hash of what was read."""
        sha = hashlib.sha256()
        for block in iter(lambda: source.read(1 << 20), b''):
            if target:
                target.write(block)
            sha.update(block)
            self.progress(len(block))
        return sha.hexdigest()

    def copy(self, source, target, check=False):
        """Returns the hash of what was read. With check the copy is read again and compared."""
        target.parent.mkdir(parents=True, exist_ok=True)
        delete(target)
        try:
            with open(source, 'rb') as a, open(target, 'wb') as b:
                hash = self.pour(a, b)
        except BaseException:
            delete(target)
            raise
        times = os.stat(source)
        os.utime(target, ns=(times.st_atime_ns, times.st_mtime_ns))
        if check:
            with open(target, 'rb') as f:
                if self.pour(f) != hash:
                    raise OSError(T('файл записан с ошибкой: ', 'a file was not written correctly: ') + str(target))
        return hash

    def unpack(self, payload, item, target):
        target.parent.mkdir(parents=True, exist_ok=True)
        delete(target)
        with payload.open(item) as a, open(target, 'wb') as b:
            hash = self.pour(a, b)
        if hash != item.hash:
            raise Problem((T('Файл на диске повреждён или из другого издания: ', 'A file of the disc is damaged or from another release: ') + item.source) if item.source
                          else T('Файл установщика повреждён: ', 'A file of the installer is damaged: ') + item.path)

    def install(self, payload, game, copy=None, hd=True, russian=True, disc=None, shortcuts=True):
        """Returns the folder with the remaster."""
        game = Path(game).expanduser().resolve()
        problem = problem_of(game)
        if problem:
            raise Problem(problem)
        check_not_running(game)
        to_copy = []
        if copy:
            copy = Path(copy).expanduser().resolve()
            if is_installed(game):
                raise Problem(T('В этой папке ремастер уже стоит. Для копии нужна чистая игра.', 'The remaster is in this folder already. A copy needs an unchanged game.'))
            if copy == game or game in copy.parents:
                raise Problem(T('Копия не может лежать внутри папки игры.', "The copy can't be inside the folder of the game."))
            if copy.is_file() or copy.is_dir() and any(copy.iterdir()):
                raise Problem(T('Папка для копии уже занята: ', 'The folder for the copy is in use already: ') + str(copy))
            # The uninstaller of GOG and its shortcut know only the original folder
            to_copy = [str(f.relative_to(game)) for f in game.rglob('*') if f.is_file()]
            to_copy = [f for f in to_copy if not re.fullmatch(r'(unins\d+\..*|Launch Submarine Titans\.lnk)', f, re.I)]

        target = copy or game
        record, is_update = Record(target), is_installed(target)
        had_hd, had_russian = at(target, 'hd\\sprites.hdp').is_file(), self.has_russian(payload, target)
        # The settings are written last, so they are there only after a finished installation
        is_english = at(target, SETTINGS).is_file() and at(target, 'lang\\ru\\' + MARKER).is_file() and language_of(target) != 'ru'
        # Parts that are there already are renewed, whatever was chosen
        items = [i for i in payload.items if i.part == 'core' or i.part == 'hd' and (hd or had_hd) or i.part == 'ru' and (russian or had_russian)]
        ru = [i for i in items if i.part == 'ru']
        # The disc is only needed for files that aren't there yet
        there = [i for i in ru if i.source and self.is_same(at(target, 'lang\\ru\\' + i.path), i)]
        if any(i.source and i not in there for i in ru):
            payload.disc = disc or payload.find_disc()
            missing = payload.disc_problem(payload.disc)
            if missing:
                raise Problem(missing)

        # What changes: the brought files, and the files of the game that the chosen language replaces
        source = game if copy else target
        size = lambda path: at(source, path).stat().st_size if at(source, path).is_file() else 0
        to_back_up = [i.path for i in items if not record.knows(i.path)]
        copy_size, backup_size, bring_size, language_size = sum(map(size, to_copy)), sum(map(size, to_back_up)), sum(i.size for i in items), sum(i.size for i in ru)
        self.check_space(target, copy_size + backup_size * 2 + (0 if is_update else bring_size) + language_size)
        self.total, self.done = copy_size + backup_size * 2 + bring_size + language_size, 0

        made_folder = bool(copy) and not copy.exists()
        try:
            if to_copy:
                self.step(T('Копирую игру…', 'Copying the game…'))
            for path in to_copy:
                self.copy(game / path, target / path)

            self.step(T('Сохраняю оригинальные файлы…', 'Saving the original files…'))
            for path in to_back_up:
                if at(target, path).is_file():
                    record.replaced[path.lower()] = (path, self.copy(at(target, path), at(target, BACKUP + path), True))
                else:
                    record.add(path)
            for item in ru:
                record.add('lang\\ru\\' + item.path)
                if item.path.lower() in record.replaced:
                    record.add('lang\\en\\' + item.path)
            record.add('subtitans.log')  # Written by the library
            record.save()

            for item in ru:
                english = at(target, 'lang\\en\\' + item.path)
                if item.path.lower() in record.replaced and not english.is_file():
                    self.copy(at(target, BACKUP + item.path), english)

            for part, text in (('core', T('Ставлю патч…', 'Installing the patch…')), ('hd', T('Ставлю новую графику…', 'Installing the new graphics…')), ('ru', T('Ставлю русский язык…', 'Installing the Russian language…'))):
                if any(i.part == part for i in items):
                    self.step(text)
                for item in (i for i in items if i.part == part and i.path != SETTINGS):
                    if item in there:
                        self.progress(item.size)
                    else:
                        self.unpack(payload, item, at(target, ('lang\\ru\\' if part == 'ru' else '') + item.path))
            if ru and not is_english:
                for item in sorted(ru, key=lambda i: i.path == MARKER):  # The marker last: an interrupted copy still counts as English
                    self.copy(at(target, 'lang\\ru\\' + item.path), at(target, item.path))

            self.copy_program(target, record, shortcuts)
            self.write_settings(payload, target, had_hd or any(i.part == 'hd' for i in items), not had_hd)
        except BaseException as e:
            signal.signal(signal.SIGINT, signal.SIG_IGN)  # Taking back runs to its end
            reason = T('Установка отменена.', 'The installation was cancelled.') if isinstance(e, KeyboardInterrupt) else T('Установка не удалась. ', 'The installation failed. ') + str(e)
            if is_update:
                raise Problem(reason + T(' Запустите её ещё раз, чтобы закончить, или откатите ремастер.', ' Run it again to finish, or remove the remaster.')) from e
            try:
                if copy:
                    self.delete_copy(copy, to_copy, record, made_folder)
                else:
                    self.take_back(target, record)
            except (OSError, Problem) as e2:
                raise Problem(reason + T(' Вернуть всё как было пока не удалось: ', ' Putting everything back has not worked yet: ') + str(e2) + T(' Запустите откат ещё раз.', ' Run the removal again.')) from e
            raise Problem(reason + (T(' Начатая копия удалена.', ' The unfinished copy was deleted.') if copy else T(' Игра возвращена в прежний вид.', ' The game is as it was before.'))) from e
        self.finish(T('Готово.', 'Done.'))
        return target

    @staticmethod
    def has_russian(payload, game):
        """Whether the Russian files are there. Those from a disc have to be complete, because without it they can't be renewed."""
        def is_there(item):
            file = at(game, 'lang\\ru\\' + item.path)
            return file.is_file() and file.stat().st_size == item.size
        return at(game, 'lang\\ru').is_dir() and all(map(is_there, payload.disc_items))

    @staticmethod
    def is_same(file, item):
        return file.is_file() and file.stat().st_size == item.size and hash_of(file) == item.hash

    @staticmethod
    def check_space(target, needed):
        while not target.exists():
            target = target.parent
        free = shutil.disk_usage(target).free
        if free < needed + RESERVE:
            raise Problem(T(f'Не хватает места на диске: нужно {size_text(needed + RESERVE)}, свободно {size_text(free)}.', f'Not enough space on the disk: needed {size_text(needed + RESERVE)}, free {size_text(free)}.'))

    @staticmethod
    def copy_program(target, record, shortcuts):
        """This program without the files to install, a script to start the game, and entries in the menu of the desktop."""
        start = 'Submarine Titans Remaster.sh'
        record.add('remaster\\linux.py')
        record.add(start)
        entries = {DATA / f'applications/submarine-titans-remaster{end}.desktop': content for end, content in (
            ('', ('Submarine Titans Remaster', 'Submarine Titans Remaster', '', 'false')),
            ('-settings', ('Submarine Titans Remaster: settings', 'Submarine Titans Remaster: настройки', ' --settings', 'true')))}
        # Those of an earlier installation are renewed. An entry of another folder with the remaster stays as it is
        entries = {file: content for file, content in entries.items() if record.knows(str(file)) or shortcuts and not file.exists()}
        for file in entries:
            record.add(str(file))
        record.save()

        own = Path(__file__).resolve()
        code = zipfile.ZipFile(own.parent).read('__main__.py') if own.parent.is_file() else own.read_bytes()
        program = at(target, 'remaster\\linux.py')
        if program != own:
            program.write_bytes(code)
        script = target / start
        with open(script, 'w', encoding='utf-8', newline='') as f:
            f.write('#!/bin/sh\n# Starts the game. With --settings: changes the settings, with --remove: takes the remaster back out\n'
                    'game=$(dirname "$(readlink -f "$0")")\nexec python3 "$game/remaster/linux.py" "${1:---play}" "$game"\n')
        for file in (program, script):
            try:
                file.chmod(0o755)
            except OSError:  # A file system without such rights
                pass
        # A desktop entry has its own rules: quoted for the command, % starts a field, and in every value a \ is written twice
        value = lambda text: str(text).replace('\\', '\\\\')
        quoted = value('"' + re.sub(r'(["`$\\])', r'\\\1', str(script)).replace('%', '%%') + '"')
        icon = at(target, 'goggame-1476453752.ico')
        for file, (name, russian_name, argument, terminal) in entries.items():
            file.parent.mkdir(parents=True, exist_ok=True)
            with open(file, 'w', encoding='utf-8', newline='') as f:
                f.write(f'[Desktop Entry]\nType=Application\nName={name}\nName[ru]={russian_name}\nExec={quoted}{argument}\nPath={value(target)}\nIcon={value(icon)}\nTerminal={terminal}\nCategories=Game;StrategyGame;\n')

    @staticmethod
    def write_settings(payload, game, has_hd, is_new_hd):
        """Settings that are there already keep their values."""
        with payload.open(next(i for i in payload.items if i.path == SETTINGS)) as f:
            settings = Settings(f.read().decode('utf-8-sig'))
        if at(game, SETTINGS).is_file():
            for name, value in Settings.load(game).values().items():
                settings.set(name, value)
        if not has_hd or is_new_hd:
            settings.set('HdSprites', 'true' if has_hd else 'false')
        settings.save(game)

    # --- Taking it back

    def remove(self, game):
        game = Path(game).expanduser().resolve()
        if not is_installed(game):
            raise Problem(T('В этой папке нет ремастера: ', 'There is no remaster in this folder: ') + str(game))
        check_not_running(game)
        try:
            self.take_back(game, Record(game))
        except OSError as e:
            raise Problem(T('Откат не закончен: ', 'The removal is not finished: ') + str(e) + T('. Запустите его ещё раз.', '. Run it again.')) from e
        self.finish(T('Игра возвращена в прежний вид.', 'The game is as it was before.'))

    def take_back(self, game, record):
        self.step(T('Возвращаю оригинальные файлы…', 'Putting back the original files…'))
        saved = {path: at(game, BACKUP + path) for path, _ in record.replaced.values()}
        self.total, self.done = sum(f.stat().st_size * 2 for f in saved.values() if f.is_file()), 0

        # Nothing is touched unless everything can be put back
        damaged, to_restore = [], []
        for path, hash in record.replaced.values():
            now = at(game, path)
            if now.is_file() and hash_of(now) == hash:
                continue
            if saved[path].is_file():
                with open(saved[path], 'rb') as f:
                    if self.pour(f) == hash:
                        to_restore.append((path, hash))
                        continue
            damaged.append(path)
        if damaged:
            raise Problem(T('Нет сохранённых оригиналов: ', 'Saved originals are missing: ') + ', '.join(damaged[:5]) + (T(' и ещё ', ' and ') + str(len(damaged) - 5) if len(damaged) > 5 else '')
                          + T('. Ничего не изменено. Переустановите игру из GOG.', '. Nothing was changed. Install the game again from GOG.'))
        for path, hash in to_restore:
            if self.copy(saved[path], at(game, path)) != hash:
                raise OSError(T('файл записан с ошибкой: ', 'a file was not written correctly: ') + path)

        self.step(T('Убираю файлы ремастера…', 'Removing the files of the remaster…'))
        for path in record.added.values():
            if path.startswith('/'):
                delete(path)
            elif not is_outside(path):
                delete(at(game, path))
        for file in saved.values():
            delete(file)
        # The list goes last: until then removing can start again
        delete(record.file)
        for path in [p for p in record.added.values() if not is_outside(p)] + [BACKUP + p for p in saved] + [RECORD]:
            delete_empty_folders(game, path)

    def delete_copy(self, copy, copied, record, made_folder):
        self.step(T('Удаляю начатую копию…', 'Deleting the unfinished copy…'))
        inside = copied + [p for p in record.added.values() if not is_outside(p)] + [BACKUP + p for p, _ in record.replaced.values()] + [RECORD, RECORD + '.new']
        for path in record.added.values():
            if path.startswith('/'):
                delete(path)
        for path in inside:
            delete(at(copy, path))
        for path in inside:
            delete_empty_folders(copy, path)
        if made_folder and copy.is_dir() and not any(copy.iterdir()):
            copy.rmdir()


# --- Playing with Wine

def find_wine():
    """The Wine of the system, or one that Steam, Heroic or Lutris have brought along, or None."""
    given = os.environ.get('WINE')
    if given:
        return shutil.which(given)
    system = shutil.which('wine')
    if system:
        return system
    patterns = [f'{steam}/{place}/files/bin/wine' for steam in ('.steam/steam', '.local/share/Steam', '.var/app/com.valvesoftware.Steam/.local/share/Steam') for place in ('compatibilitytools.d/*', 'steamapps/common/Proton*')]
    patterns += ['.config/heroic/tools/wine/*/bin/wine', '.config/heroic/tools/proton/*/files/bin/wine', '.local/share/lutris/runners/wine/*/bin/wine']
    found = [f for pattern in patterns for f in glob.glob(str(HOME / pattern)) if os.access(f, os.X_OK)]
    return max(found, key=os.path.getmtime) if found else None


def wine_hint():
    system = {}
    try:
        system = dict(re.findall(r'(?m)^(\w+)="?([^"\n]*)"?$', Path('/etc/os-release').read_text()))
    except OSError:
        pass
    kinds = (system.get('ID', '') + ' ' + system.get('ID_LIKE', '')).split()
    commands = {'arch': 'sudo pacman -S wine', 'debian': 'sudo apt install wine', 'ubuntu': 'sudo apt install wine', 'fedora': 'sudo dnf install wine', 'suse': 'sudo zypper install wine', 'opensuse': 'sudo zypper install wine'}
    command = next((commands[k] for k in kinds if k in commands), None)
    return T('Для игры нужен Wine, а его в системе нет.', 'The game needs Wine, and there is none on this system.') + (T(' Установить: ', ' To install it: ') + command if command else '')


def registry(entries):
    """A file for regedit: values by key. Numbers become dwords."""
    text = 'Windows Registry Editor Version 5.00\r\n'
    for key, values in entries.items():
        text += f'\r\n[HKEY_CURRENT_USER\\Software\\Ellipse Studios\\Submarine Titans\\{key}]\r\n'
        for name, value in values.items():
            text += f'"{name}"=' + (f'dword:{value:08x}' if isinstance(value, int) else '"' + value.replace('\\', '\\\\') + '"') + '\r\n'
    return text.encode('utf-16')


def play(game):
    game = Path(game).expanduser().resolve()
    if not is_installed(game):
        raise Problem(T('В этой папке нет ремастера: ', 'There is no remaster in this folder: ') + str(game))
    wine = find_wine()
    if not wine:
        raise Problem(wine_hint())
    PREFIX.mkdir(parents=True, exist_ok=True)
    with open(PREFIX.parent / 'lock', 'w') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            raise Problem(T('Игра уже запущена.', 'The game is already running.'))
        # The library comes in the place of d3drm.dll. The game needs neither .NET nor a browser, so Wine doesn't offer to download them
        env = dict(os.environ, WINEPREFIX=str(PREFIX), WINEDLLOVERRIDES='d3drm=n,b;mscoree=;mshtml=')
        env.setdefault('WINEDEBUG', '-all')
        run = lambda *command: subprocess.run([wine, *command], env=env, cwd=game, stdin=subprocess.DEVNULL).returncode
        ready = PREFIX.parent / 'prefix-ready'
        is_new = not ready.exists()
        if is_new:
            print(T('Готовлю Wine к первому запуску…', 'Preparing Wine for the first start…'), flush=True)
            if run('wineboot', '-u') != 0:
                raise Problem(T('Wine не смог подготовить свою папку: ', 'Wine could not prepare its folder: ') + str(PREFIX))
        # The game gets a drive of its own. So its paths are short and have only letters it knows, wherever it lies
        drive = PREFIX / 'dosdevices/s:'
        if not drive.is_symlink() or os.readlink(drive) != str(game):
            delete(drive)
            drive.symlink_to(game)
        # It reads its folders from the registry. The rest is what the installer of GOG writes
        entries = {'Directories': {'MainPath': 'S:\\', 'SoundPath': 'S:\\SOUND\\', 'MusicPath': 'S:\\MUSIC\\', 'VideoPath': 'S:\\VIDEO\\', 'DataPath': 'S:\\DATA\\', 'InstPath': '.\\'}}
        if is_new:
            entries['Version'] = {'Type': 4294901768, 'CharSet': 1, 'Version': 16842752, 'Folder': 'Submarine Titans', 'Item': 'V9D2PRPQ82ZD5', 'LastPlayer': 'Player', 'CDAudioDrive': '', 'Server': ''}
        file = PREFIX / 'drive_c/submarine-titans.reg'
        file.write_bytes(registry(entries))
        if run('regedit', '/S', 'C:\\submarine-titans.reg') != 0:
            raise Problem(T('Не удалось записать папки игры в реестр Wine.', 'The folders of the game could not be written into the registry of Wine.'))
        ready.touch()
        return run('S:\\ST.exe')


# --- New versions

def latest_version():
    """Asks GitHub which release is the latest, or returns None: without internet the installer works as always. Nothing else is fetched or sent along."""
    class Stay(urllib.request.HTTPRedirectHandler):
        def redirect_request(self, *_):
            return None
    request = urllib.request.Request(SITE + '/releases/latest', method='HEAD', headers={'User-Agent': 'Submarine-Titans-Remaster-Setup'})
    try:
        with urllib.request.build_opener(Stay).open(request, timeout=5):
            return None
    except urllib.error.HTTPError as e:  # The address leads to the release with its number: .../releases/tag/v1.2.3
        found = re.search(r'/tag/v(\d+(?:\.\d+)+)$', e.headers.get('Location') or '')
        return found and found[1]
    except (OSError, ValueError, http.client.HTTPException):
        return None


def is_newer(version):
    return [int(n) for n in version.split('.')] > [int(n) for n in VERSION.split('.')]


def new_version_text(version):
    return T('Вышла новая версия ', 'There is a new version ') + f'{version}: {PAGE}'


def fetch(address):
    return urllib.request.urlopen(urllib.request.Request(address, headers={'User-Agent': 'Submarine-Titans-Remaster-Setup'}), timeout=30)


def is_signed(data, signature):
    """Whether this is a detached OpenPGP signature (gpg --detach-sign) of the data by the release key. As in RFC 4880 and RFC 8032, the same as in Installer.cs."""
    p, order = 2 ** 255 - 19, 2 ** 252 + 27742317777372353535851937790883648493
    d, little = -121665 * pow(121666, p - 2, p) % p, lambda b: int.from_bytes(b, 'little')

    def add(m, n):
        a, b, c, e = (m[1] - m[0]) * (n[1] - n[0]) % p, (m[1] + m[0]) * (n[1] + n[0]) % p, 2 * m[3] * n[3] * d % p, 2 * m[2] * n[2] % p
        return (b - a) * (e - c) % p, (e + c) * (b + a) % p, (e - c) * (e + c) % p, (b - a) * (b + a) % p

    def times(point, n):
        result = (0, 1, 1, 0)
        while n:
            result, point, n = add(result, point) if n & 1 else result, add(point, point), n >> 1
        return result

    def decode(b):
        y = little(b) & (1 << 255) - 1
        square = (y * y - 1) * pow(d * y * y + 1, p - 2, p) % p
        x = pow(square, (p + 3) // 8, p)
        x = x if (x * x - square) % p == 0 else x * pow(2, (p - 1) // 4, p) % p
        x = x if x & 1 == b[31] >> 7 else p - x
        return x, y, 1, x * y % p

    try:
        new, i = signature[0] & 0x40, 2
        size = signature[1]
        if signature[0] & 0x80 == 0 or (signature[0] & 63 if new else signature[0] >> 2 & 15) != 2 or (size >= 192 if new else signature[0] & 3 > 1):
            return False
        if not new and signature[0] & 3 == 1:
            size, i = size << 8 | signature[2], 3
        s = signature[i:]
        if len(s) != size or s[:3] != b'\4\0\x16' or s[3] not in (8, 10):  # Version 4, of a file, EdDSA, SHA-256 or SHA-512
            return False
        hashed = 6 + (s[4] << 8 | s[5])
        at, numbers = hashed + 2 + (s[hashed] << 8 | s[hashed + 1]) + 2, []
        for _ in range(2):
            n = ((s[at] << 8 | s[at + 1]) + 7) // 8
            numbers.append(s[at + 2:at + 2 + n].rjust(32, b'\0'))
            at += 2 + n
        r, factor = numbers[0], little(numbers[1])
        if at != len(s) or len(r) != 32 or factor >= order:
            return False
    except IndexError:
        return False
    digest = (hashlib.sha256 if s[3] == 8 else hashlib.sha512)(data + s[:hashed] + b'\4\xff' + hashed.to_bytes(4, 'big')).digest()
    h = little(hashlib.sha512(r + RELEASE_KEY + digest).digest()) % order
    x, y, z, t = decode(RELEASE_KEY)
    # factor * B - h * A has to be R
    x, y, z, _ = add(times(decode(b'\x58' + b'\x66' * 31), factor), times((p - x, y, z, p - t), h))
    z = pow(z, p - 2, p)
    return (y * z % p | (x * z % p & 1) << 255).to_bytes(32, 'little') == r


def signed_hashes(version):
    """The checksums of the release, signed by Danpiel: see tools/release.py. The first line names the project and the version, so that the files of another release don't pass for this one."""
    address = f'{SITE}/releases/download/v{version}/SHA256SUMS'
    try:
        sums, signature = (fetch(address + end).read() for end in ('', '.sig'))
    except urllib.error.HTTPError as e:
        if e.code != 404:
            raise
        sums = signature = b''
    if not is_signed(sums, signature) or sums.decode().split('\n')[0] != f'# {REPOSITORY} v{version}':
        raise Problem(T('У этого релиза нет верной подписи автора, поэтому он не будет установлен. Ничего не изменено.', 'This release has no valid signature of its author, so it will not be installed. Nothing was changed.'))
    return {line[66:]: line[:64] for line in sums.decode().split('\n')[1:] if line}


def changes_of(body):
    """The first paragraph of the notes that begins with "New in" or "Новое в", or the list below it. The Russian half comes after a line ---."""
    halves = re.split(r'\n---+\n', body.replace('\r', ''))
    lines, found = iter(halves[1 if IS_RUSSIAN and len(halves) > 1 else 0].split('\n')), []
    first = next((l for l in lines if re.match(r'(\*\*)?(New in|Новое в) ', l)), '')
    found.append(re.sub(r'^(\*\*)?(New in|Новое в) [^:]*:(\*\*)?\s*', '', first))
    for line in lines:
        if line.startswith('* '):
            found.append(line[2:])
        elif line.strip():
            break
    return ['  •  ' + re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', l).replace('**', '').replace('`', '') for l in found if l]


def newer_releases():
    """The releases after this version, the latest first: version, changes."""
    try:
        with fetch(API + '/releases?per_page=30') as answer:
            releases = [r for r in json.load(answer) if not r['draft'] and not r['prerelease'] and re.fullmatch(r'v\d+(\.\d+)+', r['tag_name'])]
        found = [(r['tag_name'][1:], changes_of(r['body'] or '')) for r in releases if is_newer(r['tag_name'][1:])]
        return sorted(found, key=lambda r: [int(n) for n in r[0].split('.')], reverse=True)
    except (OSError, ValueError, KeyError, TypeError, http.client.HTTPException) as e:
        raise Problem(T('Не удалось узнать у GitHub, что нового: ', 'GitHub could not be asked what is new: ') + str(e)) from e


def print_changes(releases):
    for version, changes in releases:
        print('\n' + T('Версия ', 'Version ') + version, *changes, sep='\n')


def update(game, is_sure=False):
    """Shows what is new and, after a yes, fetches the new installer and lets it update the game folder."""
    releases = newer_releases()
    if not releases:
        print(VERSION + T(': новее версии нет.', ': there is no newer version.'))
        return 0
    print_changes(releases)
    print('\n' + T('Настройки и сохранения останутся.', 'Settings and saved games stay.'))
    if not is_sure and not ask_yes(T('Обновить?', 'Update?')):
        return 0
    version = releases[0][0]
    check_not_running(game)
    with tempfile.TemporaryDirectory(prefix='submarine-titans-') as folder:
        file = Path(folder) / 'Setup-linux.run'
        try:
            hashes = signed_hashes(version)
            # The small installer leaves the pictures as they are. That is enough, unless they have changed
            lists = [fetch(f'{RAW}/v{v}/installer/files/pictures.txt').read() for v in (VERSION, version)] if at(game, 'hd\\sprites.hdp').is_file() else ['', '']
            name = 'Setup-linux-small.run' if lists[0] == lists[1] else 'Setup-linux.run'
            print(T('Скачиваю ', 'Downloading ') + name + '…', flush=True)
            with fetch(f'{SITE}/releases/download/v{version}/{name}') as answer, open(file, 'wb') as f:
                shutil.copyfileobj(answer, f, 1 << 20)
        except (OSError, http.client.HTTPException) as e:
            raise Problem(T('Не удалось скачать установщик: ', 'The installer could not be downloaded: ') + str(e)) from e
        if hashes.get(name) != hash_of(file):
            raise Problem(T('Установщик скачался с ошибкой, попробуйте ещё раз.', 'The installer was not downloaded correctly, try again.'))
        options = [] if 'ru' in languages(game) else ['--no-ru']
        options += [] if any(path.startswith('/') for path in Record(game).added.values()) else ['--no-shortcuts']
        return subprocess.run([sys.executable, str(file), '--install', str(game), *options]).returncode


def check_updates():
    latest = latest_version()
    if not latest:
        print(T('Не удалось узнать, есть ли новая версия.', 'Could not find out whether there is a new version.'))
        return 1
    print(new_version_text(latest) if is_newer(latest) else VERSION + T(': новее версии нет.', ': there is no newer version.'))
    if is_newer(latest):
        print_changes(newer_releases())
    return 0


# --- Questions in the terminal

def ask(question, otherwise=''):
    answer = input(question + (f' [{otherwise}]' if otherwise else '') + ': ').strip()
    return answer or otherwise


def ask_yes(question, otherwise=True):
    answer = input(question + (T(' [Д/н]: ', ' [Y/n]: ') if otherwise else T(' [д/Н]: ', ' [y/N]: '))).strip().lower()
    return otherwise if not answer else answer[0] in 'yдl1'  # "l" is the key of "д"


def choose(question, names, chosen=None):
    """Returns the index, or None for no answer."""
    print('\n' + question)
    for i, name in enumerate(names):
        print(f'  {i + 1}  {name}' + ('  ←' if i == chosen else ''))
    while True:
        answer = input('> ').strip()
        if not answer:
            return chosen
        if answer.isdigit() and 0 < int(answer) <= len(names):
            return int(answer) - 1


def change_settings(game):
    game = Path(game).expanduser().resolve()
    if not is_installed(game):
        raise Problem(T('В этой папке нет ремастера: ', 'There is no remaster in this folder: ') + str(game))
    settings, used = Settings.load(game), language_of(game)
    language, has_hd = used, at(game, 'hd\\sprites.hdp').is_file()
    latest = latest_version() if settings.get('CheckUpdates', 'true').lower() != 'false' else None
    newer = latest if latest and is_newer(latest) else None
    as_screen, on, off = T('как у экрана', 'same as the screen'), T('да', 'on'), T('нет', 'off')
    switches = [('NativeResolution', T('Широкий экран', 'Wide screen')), ('SmoothMotion', T('Плавное движение и анимация', 'Smooth motion and animation')), ('WideMenus', T('Меню во всю ширину экрана', 'Menus across the whole screen')),
                ('RetroShader', T('Сглаживать картинку', 'Smooth the picture')), ('SmoothFog', T('Мягкий туман войны (с новой графикой)', 'Soft fog of war (with the new graphics)')), ('SkipVideos', T('Пропускать видеоролики', 'Skip the videos'))]
    while True:
        width, height, scale = (int(settings.get(n, '0')) if settings.get(n, '0').isdigit() else 0 for n in ('Width', 'Height', 'InterfaceScale'))
        largest = max(100, min(width * 100 // 1280, height * 100 // 720)) if width and height else 300
        is_on = lambda name: settings.get(name).lower() == 'true'
        rows = [(T('Графика', 'Graphics'), T('новая HD 4K', 'new HD 4K') if is_on('HdSprites') else T('старая', 'original')),
                (T('Разрешение', 'Resolution'), f'{width}×{height}' if width and height else as_screen),
                (T('Масштаб интерфейса в миссии', 'Interface scale in missions'), f'{min(max(100, scale), largest)} %'),
                (T('Язык игры', 'Language of the game'), LANGUAGES.get(language, 'English'))] + [(text, on if is_on(name) else off) for name, text in switches]
        print('\nSubmarine Titans Remaster')
        for i, (name, value) in enumerate(rows):
            print(f'  {i + 1:2}  {name:42} {value}')
        if newer:
            print(T(f'  u   обновить до {newer}', f'  u   update to {newer}'))
        answer = input(T('Номер, чтобы изменить. Enter: сохранить, q: выйти без сохранения\n> ', 'A number changes a line. Enter: save, q: leave without saving\n> ')).strip().lower()
        if answer in ('q', 'й'):
            return
        if newer and answer in ('u', 'г'):  # The same key in both layouts
            update(game)
            return
        if not answer:
            break
        if not answer.isdigit() or not 0 < int(answer) <= len(rows):
            continue
        number = int(answer) - 1
        if number == 0:
            if has_hd:
                settings.set('HdSprites', 'false' if is_on('HdSprites') else 'true')
            else:
                print(T('Новая графика не установлена.', 'The new graphics are not installed.'))
        elif number == 1:
            sizes = [(0, 0), (1280, 720), (1600, 900), (1920, 1080), (2560, 1440), (3840, 2160)]
            if (width, height) not in sizes:
                sizes.append((width, height))
            chosen = choose(T('Разрешение: сколько карты видно', 'Resolution: how much of the map you see'), [f'{w}×{h}' if w else as_screen for w, h in sizes], sizes.index((width, height)))
            settings.set('Width', sizes[chosen][0])
            settings.set('Height', sizes[chosen][1])
        elif number == 2:
            scales = [p for p in (100, 125, 150, 175, 200, 250, 300) if p <= largest]
            chosen = choose(rows[2][0], [f'{p} %' for p in scales], sum(p <= max(100, scale) for p in scales) - 1)
            settings.set('InterfaceScale', scales[chosen])
        elif number == 3:
            codes = languages(game)
            if codes:
                language = codes[(codes.index(language) + 1) % len(codes)] if language in codes else codes[0]
            else:
                print(T('Русский язык не установлен.', 'Russian is not installed.'))
        else:
            name = switches[number - 4][0]
            settings.set(name, 'false' if is_on(name) else 'true')
    settings.save(game)
    if language != used:
        check_not_running(game)
        use_language(game, language)
    print(T('Сохранено. Подействует при следующем запуске игры.', 'Saved. Takes effect the next time the game starts.'))


def ask_for_game():
    games = find_games()
    if games:
        number = choose(T('Папка игры', 'Folder of the game'), [str(g) + (T('  (ремастер уже стоит)', '  (has the remaster)') if is_installed(g) else '') for g in games] + [T('другая', 'another one')], 0)
        if number < len(games):
            return games[number]
    print(T('Нужна Submarine Titans из GOG, версия 1.1.0. Её ставит Heroic Games Launcher, либо установщик GOG через Wine.', 'You need Submarine Titans from GOG, version 1.1.0. Heroic Games Launcher installs it, or the installer of GOG with Wine.'))
    while True:
        folder = Path(ask(T('Папка с файлом ST.exe', 'Folder with ST.exe')).strip('\'"')).expanduser()
        problem = problem_of(folder)
        if not problem:
            return folder.resolve()
        print(problem)


def install_with_questions(payload, given=None):
    print(f'Submarine Titans Remaster {VERSION}')
    latest = latest_version()
    if latest and is_newer(latest):
        print(new_version_text(latest))
    game = Path(given) if given else ask_for_game()
    problem = problem_of(game)
    if problem:
        raise Problem(problem)
    options = {}
    if is_installed(game):
        number = choose(T('В этой папке уже стоит ремастер', 'The remaster is in this folder already'), [T('обновить, настройки и сохранения останутся', 'update, settings and saved games stay'), T('откатить', 'remove'), T('выйти', 'leave')], 0)
        if number == 1:
            return Setup().remove(game)
        if number == 2:
            return None
    else:
        copy = game.with_name(game.name + COPY_NAME)
        if choose(T('Куда поставить', 'Where to install'), [T(f'в отдельную копию, оригинал не изменится: {copy}', f'into a copy, the original stays as it is: {copy}'), T('в саму игру, её файлы можно будет вернуть', 'into the game itself, its files can be put back')], 0) == 0:
            options['copy'] = copy
        if payload.has('hd'):
            options['hd'] = ask_yes(T(f'Новая графика HD 4K ({size_text(payload.size_of("hd"))})?', f'New graphics HD 4K ({size_text(payload.size_of("hd"))})?'))
    if payload.has('ru') and not (is_installed(game) and Setup.has_russian(payload, game)):
        disc = payload.find_disc() if payload.disc_items else None
        if disc or not payload.disc_items:
            options['russian'], options['disc'] = ask_yes(T('Русский язык', 'Russian language') + (T(f' с диска {disc}?', f' from the disc {disc}?') if disc else '?'), IS_RUSSIAN), disc
        else:
            print('\n' + T('Русские тексты, голоса и ролики берутся с вашего диска «Морские Титаны» от 1С.', 'The Russian texts, voices and videos come from your own 1C disc of the game ("Морские Титаны").'))
            options['russian'] = False
            while True:
                folder = ask(T('Папка диска, Enter: без русского языка', 'Folder of the disc, Enter: without Russian')).strip('\'"')
                if not folder:
                    break
                folder = str(Path(folder).expanduser())
                missing = payload.disc_problem(folder)
                if not missing:
                    options['russian'], options['disc'] = True, folder
                    break
                print(missing)
    print()
    target = Setup().install(payload, game, **options)
    print('\n' + T(f'Игра запускается из меню системы («Submarine Titans Remaster») или файлом:\n  {target}/Submarine Titans Remaster.sh', f'Start the game from the menu of your desktop ("Submarine Titans Remaster") or with:\n  {target}/Submarine Titans Remaster.sh'))
    if not find_wine():
        print(wine_hint())
    elif ask_yes(T('Запустить игру сейчас?', 'Start the game now?')):
        play(target)


def tell(problem):
    print('\n' + problem, file=sys.stderr)
    if not sys.stderr.isatty() and (os.environ.get('DISPLAY') or os.environ.get('WAYLAND_DISPLAY')):  # Started from the menu
        for command in (['kdialog', '--error', problem], ['zenity', '--error', '--no-markup', '--text', problem], ['notify-send', 'Submarine Titans', problem], ['xmessage', problem]):
            if shutil.which(command[0]):
                subprocess.run(command)
                return


def in_terminal():
    """Opens a terminal if this was started without one, by a double click for example. Returns whether it goes on there."""
    if sys.stdin and sys.stdin.isatty():
        return False
    own = Path(__file__).resolve()
    own = own.parent if own.parent.is_file() else own
    command = [sys.executable, str(own), *sys.argv[1:], '--wait']
    for terminal, option in (('konsole', '-e'), ('gnome-terminal', '--'), ('kgx', '--'), ('ptyxis', '--'), ('xfce4-terminal', '-x'), ('kitty', None), ('alacritty', '-e'), ('foot', None), ('x-terminal-emulator', '-e'), ('xterm', '-e')):
        if shutil.which(terminal) and (os.environ.get('DISPLAY') or os.environ.get('WAYLAND_DISPLAY')):
            subprocess.Popen([terminal, *([option] if option else []), *command], start_new_session=True)
            return True
    return False


def main():
    parser = argparse.ArgumentParser(description=T('Ремастер Submarine Titans (GOG 1.1.0) для Linux', 'The remaster of Submarine Titans (GOG 1.1.0) for Linux'))
    what = parser.add_mutually_exclusive_group()
    what.add_argument('--install', metavar=T('ИГРА', 'GAME'))
    what.add_argument('--remove', metavar=T('ИГРА', 'GAME'))
    what.add_argument('--play', metavar=T('ИГРА', 'GAME'))
    what.add_argument('--settings', metavar=T('ИГРА', 'GAME'))
    what.add_argument('--update', metavar=T('ИГРА', 'GAME'), help=T('обновить ремастер в этой папке', 'update the remaster in this folder'))
    what.add_argument('--verify', metavar=T('ФАЙЛ', 'FILE'), help=argparse.SUPPRESS)  # Whether the .sig beside it fits
    what.add_argument('--check-updates', action='store_true', help=T('узнать, есть ли новая версия', 'find out whether there is a new version'))
    parser.add_argument('--copy', metavar=T('ПАПКА', 'FOLDER'), help=T('поставить в копию игры', 'install into a copy of the game'))
    parser.add_argument('--no-hd', action='store_true', help=T('без новой графики', 'without the new graphics'))
    parser.add_argument('--no-ru', action='store_true', help=T('без русского языка', 'without Russian'))
    parser.add_argument('--disc', metavar=T('ПАПКА', 'FOLDER'), help=T('диск «Морские Титаны» от 1С', 'the 1C disc of the game'))
    parser.add_argument('--no-shortcuts', action='store_true', help=T('без ярлыков в меню', 'no entries in the menu'))
    parser.add_argument('--from', dest='source', metavar='Setup.exe', help=T('откуда взять файлы ремастера', 'where the files of the remaster are'))
    parser.add_argument('--wait', action='store_true', help=argparse.SUPPRESS)
    options = parser.parse_args()
    code = 0
    try:
        if options.play:
            code = play(options.play)
        elif options.verify:
            code = 0 if is_signed(*(Path(options.verify + end).read_bytes() for end in ('', '.sig'))) else 1
            print('BAD' if code else 'good')
        elif options.check_updates:
            code = check_updates()
        elif options.update:
            code = update(Path(options.update).expanduser().resolve(), True)
        elif options.remove:
            Setup().remove(options.remove)
        elif options.settings:
            if not in_terminal():
                change_settings(options.settings)
        elif options.install:
            payload = Payload.find(options.source)
            if not payload:
                raise Problem(T('Нет файлов ремастера: положите рядом Setup.exe или укажите его: --from.', 'The files of the remaster are missing: put Setup.exe beside this program or name it with --from.'))
            # Without a disc the game stays English, unless one was named
            russian = not options.no_ru and payload.has('ru') and bool(options.disc or not payload.disc_items or payload.find_disc() or Setup.has_russian(payload, Path(options.install).expanduser()))
            print(Setup().install(payload, options.install, options.copy, not options.no_hd, russian, options.disc, not options.no_shortcuts))
        elif not in_terminal():
            payload = Payload.find(options.source)
            own = Path(__file__).resolve().parent.parent
            if payload:
                install_with_questions(payload)
            elif is_installed(own):
                latest = latest_version() if Settings.load(own).get('CheckUpdates', 'true').lower() != 'false' else None
                more = [T(f'обновить до {latest}', f'update to {latest}')] if latest and is_newer(latest) else []
                number = choose(f'Submarine Titans Remaster {VERSION}', [T('играть', 'play'), T('настройки', 'settings'), T('откатить ремастер', 'remove the remaster'), T('выйти', 'leave')] + more, 0)
                if number == 0:
                    code = play(own)
                elif number == 1:
                    change_settings(own)
                elif number == 2:
                    Setup().remove(own)
                elif number == 4:
                    code = update(own)
            else:
                raise Problem(T('Нет файлов ремастера: положите рядом Setup.exe или укажите его: --from.', 'The files of the remaster are missing: put Setup.exe beside this program or name it with --from.'))
    except Problem as e:
        tell(str(e))
        code = 1
    except (KeyboardInterrupt, EOFError):
        print()
        code = 1
    if options.wait:
        input(T('\nEnter закрывает окно.', '\nEnter closes the window.'))
    return code


if __name__ == '__main__':
    sys.exit(main())
