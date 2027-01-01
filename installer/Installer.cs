// Installs the remaster over Submarine Titans (GOG 1.1.0) or into a separate copy of it, and takes it back out.
//
// The files to install are a zip in the resources of the program (see build.py). The high resolution pictures are too large for that:
// they are a second zip, either appended to the program, which makes it a single file, or in remaster.dat beside it.
// Windows Defender reads a program completely before it starts, so a big single file shows no window for a while. The second way avoids that.
// Uninstall.exe in the game folder is the same program without any files and only removes.
// Before the first file of the game changes, all files that will be replaced lie in remaster\backup and are listed in remaster\files.txt.
// So the game can be put back after an interrupted installation too, and installing again continues it.
//
// The Russian files can also stay out: then there is only a list of them, and they come from the player's own 1C disc.
//
// The window also asks GitHub whether there is a newer release. --update <game> shows what is new and, if the player agrees, fetches the new installer and starts it: the launcher calls Uninstall.exe with it.
//
// Without a window: --install <game> [--copy <new folder>] [--no-hd] [--no-ru] [--disc <1C disc>] [--no-directplay] [--no-shortcuts], --remove <game>, --check-updates, --verify <file with its .sig beside it>
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Management;
using System.Net;
using System.Numerics;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("Submarine Titans Remaster")]
[assembly: AssemblyDescription("Installs and removes Submarine Titans Remaster, https://github.com/Danpiel/submarine-titans-remaster")]
[assembly: AssemblyCompany("Danpiel")]
[assembly: AssemblyCopyright("Copyright (c) 2026 Danpiel, MIT License")]
[assembly: AssemblyProduct("Submarine Titans Remaster")]
[assembly: AssemblyVersion("1.2.2.0")]

/// <summary>Texts in two languages: Russian for everyone who has it anywhere in Windows, also as a keyboard only.</summary>
static class L
{
	static readonly bool isRussian = new[] { CultureInfo.CurrentUICulture, CultureInfo.CurrentCulture }
		.Concat(InputLanguage.InstalledInputLanguages.Cast<InputLanguage>().Select(l => l.Culture)).Any(c => c.TwoLetterISOLanguageName == "ru") && Environment.GetEnvironmentVariable("ST_SETUP_LANGUAGE") != "en";
	public static string T(string russian, string english) { return isRussian ? russian : english; }
}

/// <summary>A problem the user can understand and solve. The text is shown as it is.</summary>
class SetupException : Exception
{
	public SetupException(string message, Exception inner = null) : base(message, inner) { }
}

/// <summary>What the installer brings along: files of the parts "core", "hd" and "ru".</summary>
class Payload : IDisposable
{
	/// <summary>Source: where the file lies on the 1C disc, null if the installer brings it along.</summary>
	public class Item { public string Part, Path, Hash, Source; public long Size; public ZipArchive Zip; }

	public const string FileName = "remaster.dat";
	public readonly List<Item> Items = new List<Item>();
	readonly List<ZipArchive> zips = new List<ZipArchive>();

	// An appended zip is followed by its start and this mark
	static readonly byte[] Mark = Encoding.ASCII.GetBytes("STREMAST");

	/// <summary>The files for this program, or null.</summary>
	public static Payload Find(string program)
	{
		var own = Assembly.GetExecutingAssembly().GetManifestResourceStream("files");
		if (own == null) return null;
		var payload = new Payload(); payload.Add(own);
		string beside = Path.Combine(Path.GetDirectoryName(program), FileName);
		var file = File.OpenRead(program); var reader = new BinaryReader(file);
		file.Position = file.Length - 16;
		long start = reader.ReadInt64();
		if (reader.ReadBytes(8).SequenceEqual(Mark) && start > 0 && start < file.Length - 16) payload.Add(new Part(file, start, file.Length - start - 16));
		else
		{
			bool isWhole = file.Length <= LengthOfProgram(reader); file.Dispose();
			if (!isWhole) { payload.Dispose(); throw new InvalidDataException(); }	// Something is appended, but its end is missing
			if (File.Exists(beside)) payload.Add(File.OpenRead(beside));
		}
		return payload;
	}

	/// <summary>Where the last section of a program ends.</summary>
	static long LengthOfProgram(BinaryReader program)
	{
		var file = program.BaseStream; long end = 0;
		file.Position = 60; int header = program.ReadInt32();
		file.Position = header + 6; int count = program.ReadUInt16();
		file.Position = header + 20; int first = header + 24 + program.ReadUInt16();
		for (int i = 0; i < count; i++) { file.Position = first + 40 * i + 16; long size = program.ReadUInt32(); end = Math.Max(end, size + program.ReadUInt32()); }
		return end;
	}

	void Add(Stream file)
	{
		var zip = new ZipArchive(file, ZipArchiveMode.Read); zips.Add(zip);
		var added = new List<Item>();
		using (var reader = new StreamReader(zip.GetEntry("files.txt").Open()))
			for (string line; (line = reader.ReadLine()) != null;)
			{
				var f = line.Split('\t');
				added.Add(new Item { Part = f[0], Hash = f[1], Size = long.Parse(f[2]), Path = f[3], Source = f.Length > 4 ? f[4] : null, Zip = zip });
			}
		Items.RemoveAll(i => i.Source != null && added.Any(a => a.Part == i.Part));	// The Russian files are here, no disc is needed
		Items.AddRange(added);
	}

	public bool Has(string part) { return Items.Any(i => i.Part == part); }
	public long SizeOf(string part) { return Items.Where(i => i.Part == part).Sum(i => i.Size); }
	public Stream Read(Item item) { return item.Source != null ? File.OpenRead(Path.Combine(disc, item.Source)) : item.Zip.GetEntry(item.Part + "/" + item.Path.Replace('\\', '/')).Open(); }

	// --- The 1C disc

	string disc = "";
	public string Disc { set { disc = Root(value); } }
	static string Root(string folder) { return folder.EndsWith(":") ? folder + "\\" : folder; }	// "D:" alone means the current folder of that drive
	public bool HasDiscFiles { get { return Items.Any(i => i.Source != null); } }

	/// <summary>Why the Russian files can't come from this folder, or null. Only looks at names and sizes, their content is checked while it is copied.</summary>
	public string DiscProblem(string folder)
	{
		if (folder == "") return L.T("Вставьте диск «Морские Титаны» от 1С, подключите его образ или укажите папку с его файлами.", "Insert the 1C disc of the game (\"Морские Титаны\"), mount its image or choose a folder with its files.");
		try
		{
			foreach (var item in Items.Where(i => i.Source != null))
			{
				var file = new FileInfo(Path.Combine(Root(folder), item.Source));
				if (!file.Exists) return L.T("Это не диск «Морские Титаны» от 1С, нет файла ", "This is not the 1C disc of the game, there is no ") + item.Source + ".";
				if (file.Length != item.Size) return L.T("Это другое издание диска, отличается файл ", "This is another release of the disc, a different file: ") + item.Source + ".";
			}
			return null;
		}
		catch (ArgumentException) { return L.T("Неверный путь к папке.", "The path of the folder is not valid."); }
		catch (NotSupportedException) { return L.T("Неверный путь к папке.", "The path of the folder is not valid."); }
		catch (IOException e) { return e.Message; }
		catch (UnauthorizedAccessException e) { return e.Message; }
	}

	/// <summary>The drive with the disc or its image, or an empty text.</summary>
	public string FindDisc()
	{
		foreach (var drive in DriveInfo.GetDrives())
			try { if (drive.DriveType == DriveType.CDRom && drive.IsReady && DiscProblem(drive.Name) == null) return drive.Name; }
			catch (IOException) { }
			catch (UnauthorizedAccessException) { }
		return "";
	}

	public void Dispose() { foreach (var zip in zips) zip.Dispose(); }

	/// <summary>A part of a file as a stream of its own.</summary>
	class Part : Stream
	{
		readonly Stream file; readonly long start, length; long position;
		public Part(Stream file, long start, long length) { this.file = file; this.start = start; this.length = length; }
		public override bool CanRead { get { return true; } }
		public override bool CanSeek { get { return true; } }
		public override bool CanWrite { get { return false; } }
		public override long Length { get { return length; } }
		public override long Position { get { return position; } set { position = value; } }
		public override long Seek(long offset, SeekOrigin origin) { return position = offset + (origin == SeekOrigin.Begin ? 0 : origin == SeekOrigin.End ? length : position); }
		public override int Read(byte[] buffer, int offset, int count)
		{
			file.Position = start + position;
			int read = file.Read(buffer, offset, (int)Math.Max(0, Math.Min(count, length - position)));
			position += read;
			return read;
		}
		public override void Flush() { }
		public override void SetLength(long value) { throw new NotSupportedException(); }
		public override void Write(byte[] buffer, int offset, int count) { throw new NotSupportedException(); }
		protected override void Dispose(bool disposing) { if (disposing) file.Dispose(); base.Dispose(disposing); }
	}
}

class Options
{
	public string Game, Copy, Disc;	// Disc: null to look for it
	public bool Hd = true, Russian = true, DirectPlay = true, Shortcuts = true;
}

/// <summary>What was changed in a game folder. Paths are relative to it, except for shortcuts on the desktop.</summary>
class Record
{
	public readonly Dictionary<string, string> Replaced = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);	// Path and the hash of the original
	public readonly HashSet<string> Added = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
	readonly string file;

	Record(string game) { file = PathIn(game); }
	public static string PathIn(string game) { return Path.Combine(game, @"remaster\files.txt"); }

	public static Record Load(string game)
	{
		var record = new Record(game);
		if (File.Exists(record.file))
			foreach (var f in File.ReadAllLines(record.file).Select(l => l.Split('\t')))
				if (f[0] == "replaced") record.Replaced[f[1]] = f[2]; else record.Added.Add(f[1]);
		return record;
	}

	public void Save()
	{
		Directory.CreateDirectory(Path.GetDirectoryName(file));
		var text = string.Concat(Replaced.Select(r => "replaced\t" + r.Key + "\t" + r.Value + "\n")) + string.Concat(Added.Select(a => "added\t" + a + "\n"));
		File.WriteAllText(file + ".new", text);
		if (File.Exists(file)) File.Replace(file + ".new", file, null); else File.Move(file + ".new", file);
	}
}

/// <summary>The work itself, without a window.</summary>
class Setup
{
	const string GameHash = "86fad7845393f34671993fb767d345bb471a764548a2618da835637a926284de";	// ST.exe of GOG 1.1.0
	const string Marker = "ST_String.dll";	// Tells the language, the settings window uses it the same way
	const string SettingsFile = "subtitans.ini";
	const long Reserve = 50L << 20;

	public Action<string, double> Report = (text, part) => { };
	volatile bool isCancelled, canCancel;
	public bool Cancel() { return isCancelled = canCancel; }	// Only while installing: taking back always runs to its end
	public readonly List<string> Notes = new List<string>();	// What the user should know although the work is done
	long total, done;
	string step;

	// --- Looking at a game folder

	public static bool IsInstalled(string game) { return File.Exists(Record.PathIn(game)); }

	/// <summary>Why the remaster can't go into this folder, or null.</summary>
	public static string Problem(string game)
	{
		string program;
		try { program = Path.Combine(game, "ST.exe"); } catch (ArgumentException) { return L.T("Неверный путь к папке.", "The path of the folder is not valid."); }
		if (game == "" || !File.Exists(program)) return L.T("В этой папке нет игры (файла ST.exe).", "There is no game in this folder (no ST.exe).");
		if (HashOf(program) != GameHash) return L.T("Это не версия GOG 1.1.0. Ремастер подходит только к ней.", "This is not the GOG version 1.1.0, the only one the remaster is made for.");
		if (!IsInstalled(game) && File.Exists(Path.Combine(game, "subtitans.dll")))
			return L.T("В этой папке уже стоит SubTitans, поставленный не этим установщиком. Выберите чистую игру.", "SubTitans is in this folder already, put there by something else. Choose an unchanged game.");
		return null;
	}

	/// <summary>The folder with the remaster, if there is one already, or else of the game: from its GOG entry in the registry, or what the game itself has noted there.</summary>
	public static string FindGame()
	{
		using (var hklm = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry32))
		{
			var folders = new[] {
				Value(hklm, @"SOFTWARE\GOG.com\Games\1476453752", "path"),
				Value(Registry.CurrentUser, @"SOFTWARE\Ellipse Studios\Submarine Titans\Directories", "MainPath")
			}.Where(f => !string.IsNullOrEmpty(f)).Select(f => f.TrimEnd('\\')).ToList();
			folders = folders.Concat(folders.Select(f => f + CopyName)).Where(f => File.Exists(Path.Combine(f, "ST.exe"))).ToList();
			return folders.FirstOrDefault(IsInstalled) ?? folders.FirstOrDefault() ?? "";
		}
	}
	public const string CopyName = " Remaster";	// What the folder of a copy gets behind its name

	static string Value(RegistryKey root, string key, string name)
	{
		using (var k = root.OpenSubKey(key))
		{
			var value = k == null ? null : k.GetValue(name) as string;
			// The game writes rubbish behind the end of its own texts
			return value == null ? null : string.Concat(value.TakeWhile(c => c != '\0' && Array.IndexOf(Path.GetInvalidPathChars(), c) < 0));
		}
	}

	/// <summary>Whether the Russian files are there. Those from a disc have to be complete, because without it they can't be renewed.</summary>
	public static bool HasRussian(Payload payload, string game)
	{
		string folder = Path.Combine(game, @"lang\ru");
		if (!Directory.Exists(folder)) return false;
		return payload.Items.Where(i => i.Source != null).All(i => { var file = new FileInfo(Path.Combine(folder, i.Path)); return file.Exists && file.Length == i.Size; });
	}

	static bool IsSame(string file, Payload.Item item) { var f = new FileInfo(file); return f.Exists && f.Length == item.Size && HashOf(file) == item.Hash; }

	public static bool CanWrite(string folder)
	{
		for (folder = Path.GetFullPath(folder); !Directory.Exists(folder);) if ((folder = Path.GetDirectoryName(folder)) == null) return true;
		var file = Path.Combine(folder, "remaster-" + Guid.NewGuid().ToString("N") + ".tmp");
		try { File.Create(file).Dispose(); File.Delete(file); return true; }
		catch (UnauthorizedAccessException) { return false; }
		catch (IOException) { return true; }	// Installing tells what is wrong
	}

	static void CheckNotRunning(string game)
	{
		foreach (var name in new[] { "ST", "STEditor", "STConfig", "STAiMake", "Submarine Titans Remaster" })
			foreach (var process in Process.GetProcessesByName(name))
			{
				string path = null;
				try { path = process.MainModule.FileName; } catch (Win32Exception) { } catch (InvalidOperationException) { continue; }
				if (path == null || path.StartsWith(game + "\\", StringComparison.OrdinalIgnoreCase))
					throw new SetupException(L.T("Сначала закройте игру и её программы (", "Close the game and its programs first (") + name + ".exe).");
			}
	}

	// --- DirectPlay

	const string DirectPlayQuery = "SELECT InstallState FROM Win32_OptionalFeature WHERE Name='DirectPlay'";

	/// <summary>Whether Windows has DirectPlay switched on, null if it doesn't tell.</summary>
	public static bool? HasDirectPlay()
	{
		try
		{
			using (var search = new ManagementObjectSearcher(DirectPlayQuery))
				foreach (var feature in search.Get()) return Convert.ToInt32(feature["InstallState"]) == 1;
		}
		catch (ManagementException) { }
		catch (COMException) { }
		return null;
	}

	void EnableDirectPlay()
	{
		Step(L.T("Включаю DirectPlay…", "Switching on DirectPlay…"));
		if (HasDirectPlay() == true) return;
		int code;
		try
		{
			var start = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "dism.exe"), "/online /enable-feature /featurename:DirectPlay /all /norestart /quiet");
			start.Verb = "runas"; start.UseShellExecute = true; start.WindowStyle = ProcessWindowStyle.Hidden;
			using (var process = Process.Start(start)) { process.WaitForExit(); code = process.ExitCode; }
		}
		catch (Win32Exception e) { code = e.NativeErrorCode; }
		if (code == 3010) Notes.Add(L.T("DirectPlay включится после перезагрузки Windows.", "DirectPlay will be on after Windows restarts."));
		else if (code == 1223) Notes.Add(L.T("DirectPlay не включён: вы отказались от прав администратора. Запустите установку ещё раз, если игра попросит DirectPlay.", "DirectPlay was not switched on: administrator rights were declined. Run the installation again if the game asks for DirectPlay."));
		else if (code != 0) Notes.Add(L.T("DirectPlay включить не удалось (код ", "DirectPlay could not be switched on (code ") + code + L.T("). Его можно включить в «Компонентах Windows»: «Компоненты прежних версий», DirectPlay.", "). You can do it under \"Windows Features\": \"Legacy Components\", DirectPlay."));
	}

	// --- Installing

	/// <summary>Returns the folder with the remaster.</summary>
	public string Install(Payload payload, Options options)
	{
		string game = Path.GetFullPath(options.Game).TrimEnd('\\'), problem = Problem(game);
		if (problem != null) throw new SetupException(problem);
		CheckNotRunning(game);

		string copy = options.Copy == null ? null : Path.GetFullPath(options.Copy).TrimEnd('\\');
		var toCopy = new List<string>();
		if (copy != null)
		{
			if (IsInstalled(game)) throw new SetupException(L.T("В этой папке ремастер уже стоит. Для копии нужна чистая игра.", "The remaster is in this folder already. A copy needs an unchanged game."));
			if ((copy + "\\").StartsWith(game + "\\", StringComparison.OrdinalIgnoreCase)) throw new SetupException(L.T("Копия не может лежать внутри папки игры.", "The copy can't be inside the folder of the game."));
			if (File.Exists(copy) || Directory.Exists(copy) && Directory.EnumerateFileSystemEntries(copy).Any())
				throw new SetupException(L.T("Папка для копии уже занята: ", "The folder for the copy is in use already: ") + copy);
			toCopy = FilesToCopy(game);
		}

		string target = copy ?? game;
		var record = Record.Load(target);
		bool isUpdate = IsInstalled(target);
		bool hadHd = File.Exists(Path.Combine(target, @"hd\sprites.hdp")), hadRussian = HasRussian(payload, target);
		// The settings are written last, so they are there only after a finished installation
		string settings = Path.Combine(target, SettingsFile), russianMarker = Path.Combine(target, @"lang\ru", Marker);
		bool isEnglish = File.Exists(settings) && File.Exists(russianMarker) && HashOf(Path.Combine(target, Marker)) != HashOf(russianMarker);
		// Parts that are there already are renewed, whatever was chosen
		var items = payload.Items.Where(i => i.Part == "core" || i.Part == "hd" && (options.Hd || hadHd) || i.Part == "ru" && (options.Russian || hadRussian)).ToList();
		var russian = items.Where(i => i.Part == "ru").ToList();
		// The disc is only needed for files that aren't there yet
		var there = new HashSet<Payload.Item>(russian.Where(i => i.Source != null && IsSame(Path.Combine(target, @"lang\ru", i.Path), i)));
		if (russian.Any(i => i.Source != null && !there.Contains(i)))
		{
			string disc = options.Disc ?? payload.FindDisc(), missing = payload.DiscProblem(disc);
			if (missing != null) throw new SetupException(missing);
			payload.Disc = disc;
		}

		// What changes: the brought files, and the files of the game that the chosen language replaces
		var targets = items.Where(i => i.Part != "ru").Select(i => i.Path).Concat(russian.Select(i => i.Path)).ToList();
		Func<string, long> size = p => { var f = new FileInfo(Path.Combine(copy != null ? game : target, p)); return f.Exists ? f.Length : 0; };
		var toBackUp = targets.Where(p => !record.Replaced.ContainsKey(p) && !record.Added.Contains(p)).ToList();
		long copySize = toCopy.Sum(size), backupSize = toBackUp.Sum(size), bringSize = items.Sum(i => i.Size), languageSize = russian.Sum(i => i.Size);
		CheckSpace(target, copySize + backupSize * 2 + (isUpdate ? 0 : bringSize) + languageSize);
		total = copySize + backupSize * 2 + bringSize + languageSize; done = 0;

		if (options.DirectPlay) EnableDirectPlay();
		bool madeFolder = copy != null && !Directory.Exists(copy);
		canCancel = true;
		try
		{
			if (toCopy.Count > 0) Step(L.T("Копирую игру…", "Copying the game…"));
			foreach (var path in toCopy) CopyFile(Path.Combine(game, path), Path.Combine(target, path));

			Step(L.T("Сохраняю оригинальные файлы…", "Saving the original files…"));
			foreach (var path in toBackUp)
			{
				var from = Path.Combine(target, path);
				if (File.Exists(from)) record.Replaced[path] = CopyFile(from, Path.Combine(target, @"remaster\backup", path), true);
				else record.Added.Add(path);
			}
			foreach (var item in russian)
			{
				record.Added.Add(@"lang\ru\" + item.Path);
				if (record.Replaced.ContainsKey(item.Path)) record.Added.Add(@"lang\en\" + item.Path);
			}
			record.Added.Add("subtitans.log");	// Written by the library
			record.Save();

			foreach (var item in russian.Where(i => record.Replaced.ContainsKey(i.Path)))
			{
				string english = Path.Combine(target, @"lang\en", item.Path);
				if (!File.Exists(english)) CopyFile(Path.Combine(target, @"remaster\backup", item.Path), english);
			}

			foreach (var part in new[] { "core", "hd", "ru" }.Where(p => items.Any(i => i.Part == p)))
			{
				Step(part == "core" ? L.T("Ставлю патч…", "Installing the patch…") : part == "hd" ? L.T("Ставлю новую графику…", "Installing the new graphics…") : L.T("Ставлю русский язык…", "Installing the Russian language…"));
				foreach (var item in items.Where(i => i.Part == part && i.Path != SettingsFile))
					if (there.Contains(item)) done += item.Size;
					else Unpack(payload, item, Path.Combine(target, part == "ru" ? @"lang\ru" : "", item.Path));
			}
			if (russian.Count > 0 && !isEnglish)
				foreach (var item in russian.OrderBy(i => i.Path == Marker))	// The marker last: an interrupted copy still counts as English
					CopyFile(Path.Combine(target, @"lang\ru", item.Path), Path.Combine(target, item.Path));

			MakeShortcuts(target, record, options.Shortcuts);
			RemoveOld(target, record);
			WriteSettings(payload, settings, hadHd || items.Any(i => i.Part == "hd"), !hadHd);
		}
		catch (Exception e)
		{
			canCancel = isCancelled = false;
			var reason = e is OperationCanceledException ? L.T("Установка отменена.", "The installation was cancelled.") : L.T("Установка не удалась. ", "The installation failed. ") + e.Message;
			if (isUpdate) throw new SetupException(reason + L.T(" Запустите её ещё раз, чтобы закончить, или откатите ремастер.", " Run it again to finish, or remove the remaster."), e);
			try
			{
				if (copy != null) DeleteCopy(copy, toCopy, record, madeFolder); else TakeBack(target, record);
			}
			catch (Exception e2)
			{
				throw new SetupException(reason + L.T(" Вернуть всё как было пока не удалось: ", " Putting everything back has not worked yet: ") + e2.Message + L.T(" Запустите откат ещё раз.", " Run the removal again."), e);
			}
			throw new SetupException(reason + (copy != null ? L.T(" Начатая копия удалена.", " The unfinished copy was deleted.") : L.T(" Игра возвращена в прежний вид.", " The game is as it was before.")), e);
		}
		canCancel = isCancelled = false;
		Report(L.T("Готово.", "Done."), 1);
		return target;
	}

	// The uninstaller of GOG and its shortcut know only the original folder: from the copy they would remove or start the original
	static List<string> FilesToCopy(string game)
	{
		return Directory.EnumerateFiles(game, "*", SearchOption.AllDirectories).Select(f => f.Substring(game.Length + 1))
			.Where(f => !Regex.IsMatch(f, @"^(unins\d+\..*|Launch Submarine Titans\.lnk)$", RegexOptions.IgnoreCase)).ToList();
	}

	static void CheckSpace(string target, long needed)
	{
		long free = FreeSpace(target);
		if (free >= 0 && free < needed + Reserve)
			throw new SetupException(L.T("Не хватает места на диске: нужно ", "Not enough space on the disk: needed ") + SizeText(needed + Reserve) + L.T(", свободно ", ", free ") + SizeText(free) + ".");
	}

	public static long FreeSpace(string folder)
	{
		try { return new DriveInfo(Path.GetPathRoot(Path.GetFullPath(folder))).AvailableFreeSpace; }
		catch (ArgumentException) { return -1; }	// A network folder
		catch (IOException) { return -1; }
	}

	void Unpack(Payload payload, Payload.Item item, string to)
	{
		Directory.CreateDirectory(Path.GetDirectoryName(to));
		MakeWritable(to);
		string hash;
		using (var from = payload.Read(item)) using (var file = File.Create(to)) hash = Pour(from, file);
		if (hash != item.Hash && item.Source != null) throw new InvalidDataException(L.T("Файл на диске повреждён или из другого издания: ", "A file of the disc is damaged or from another release: ") + item.Source + ".");
		if (hash != item.Hash) throw new InvalidDataException(L.T("Файл установщика повреждён: ", "A file of the installer is damaged: ") + item.Path + ".");
	}

	/// <summary>Settings that are there already keep their values.</summary>
	static void WriteSettings(Payload payload, string file, bool hasHd, bool isNewHd)
	{
		string text, old = File.Exists(file) ? File.ReadAllText(file) : null;
		using (var reader = new StreamReader(payload.Read(payload.Items.First(i => i.Path == SettingsFile)))) text = reader.ReadToEnd();
		Action<string, string> set = (name, value) => text = Regex.Replace(text, "(?m)^" + name + "=[^\r\n]*", name + "=" + value);
		if (old != null) foreach (Match m in Regex.Matches(old, "(?m)^(\\w+)=([^\r\n]*)")) set(m.Groups[1].Value, m.Groups[2].Value.Replace("$", "$$"));
		if (!hasHd) set("HdSprites", "false"); else if (isNewHd) set("HdSprites", "true");
		File.WriteAllText(file, text);
	}

	// --- Shortcuts

	/// <summary>The program that starts the game and shows its settings, see Launcher.cs.</summary>
	public const string Launcher = "Submarine Titans Remaster.exe";
	public const string PlayArgument = "--play";

	const string PlayName = "Submarine Titans Remaster.lnk";
	static readonly string[] settingsNames = { "Настройки Submarine Titans.lnk", "Submarine Titans settings.lnk" };

	static void MakeShortcuts(string target, Record record, bool onDesktop)
	{
		string launcher = Path.Combine(target, Launcher), icon = Path.Combine(target, "goggame-1476453752.ico");
		if (!File.Exists(icon)) icon = Path.Combine(target, "ST.exe");
		Action<string, string, string> make = (file, program, arguments) =>
		{
			// A shortcut of the same name that isn't ours stays as it is
			if (Path.IsPathRooted(file) && File.Exists(file) && !record.Added.Contains(file)) return;
			record.Added.Add(file); record.Save();
			MakeShortcut(Path.Combine(target, file), program, arguments, target, icon);
		};
		make(L.T("Откатить ремастер.lnk", "Remove the remaster.lnk"), Path.Combine(target, @"remaster\Uninstall.exe"), "");

		// On the desktop: those that were chosen, and those from an earlier installation, which may still lead to its scripts
		string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
		var there = record.Added.Where(a => Path.IsPathRooted(a) && File.Exists(a)).ToList();
		foreach (var file in there.Concat(onDesktop ? new[] { Path.Combine(desktop, PlayName), Path.Combine(desktop, L.T(settingsNames[0], settingsNames[1])) } : new string[0]).Distinct(StringComparer.OrdinalIgnoreCase))
			make(file, launcher, Path.GetFileName(file).Equals(PlayName, StringComparison.OrdinalIgnoreCase) ? PlayArgument : "");
	}

	/// <summary>Until version 1.1.0 scripts started the game and showed the settings, with shortcuts in the folder of the game.</summary>
	static void RemoveOld(string target, Record record)
	{
		foreach (var file in new[] { "Play.ps1", "Settings.ps1", PlayName }.Concat(settingsNames).Where(record.Added.Contains))
		{
			Delete(Path.Combine(target, file));
			record.Added.Remove(file);
		}
		record.Save();
	}

	// The script object of Windows (WScript.Shell) loses Russian letters on some systems, this one doesn't
	[ComImport, Guid("000214F9-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	interface IShellLink
	{
		void GetPath(IntPtr file, int size, IntPtr data, uint flags);
		void GetIDList(out IntPtr list); void SetIDList(IntPtr list);
		void GetDescription(IntPtr text, int size); void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string text);
		void GetWorkingDirectory(IntPtr folder, int size); void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string folder);
		void GetArguments(IntPtr text, int size); void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string text);
		void GetHotkey(out short key); void SetHotkey(short key);
		void GetShowCmd(out int show); void SetShowCmd(int show);
		void GetIconLocation(IntPtr file, int size, out int index); void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string file, int index);
		void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string file, uint reserved);
		void Resolve(IntPtr window, uint flags);
		void SetPath([MarshalAs(UnmanagedType.LPWStr)] string file);
	}
	[ComImport, Guid("00021401-0000-0000-C000-000000000046")] class ShellLink { }

	static void MakeShortcut(string file, string program, string arguments, string folder, string icon)
	{
		var link = (IShellLink)new ShellLink();
		link.SetPath(program); link.SetArguments(arguments); link.SetWorkingDirectory(folder); link.SetIconLocation(icon, 0);
		((IPersistFile)link).Save(file, true);
		Marshal.FinalReleaseComObject(link);
	}

	// --- Taking it back

	public void Remove(string folder)
	{
		string game = Path.GetFullPath(folder).TrimEnd('\\');
		if (!IsInstalled(game)) throw new SetupException(L.T("В этой папке нет ремастера: ", "There is no remaster in this folder: ") + game);
		CheckNotRunning(game);
		try { TakeBack(game, Record.Load(game)); }
		catch (IOException e) { throw new SetupException(L.T("Откат не закончен: ", "The removal is not finished: ") + e.Message + L.T(" Запустите его ещё раз.", " Run it again."), e); }
		catch (UnauthorizedAccessException e) { throw new SetupException(L.T("Откат не закончен: ", "The removal is not finished: ") + e.Message + L.T(" Запустите его ещё раз.", " Run it again."), e); }
		Report(L.T("Игра возвращена в прежний вид.", "The game is as it was before."), 1);
	}

	void TakeBack(string game, Record record)
	{
		Step(L.T("Возвращаю оригинальные файлы…", "Putting back the original files…"));
		string backup = Path.Combine(game, @"remaster\backup");
		total = record.Replaced.Keys.Sum(p => { var f = new FileInfo(Path.Combine(backup, p)); return f.Exists ? f.Length * 2 : 0; }); done = 0;

		// Nothing is touched unless everything can be put back
		var damaged = new List<string>(); var toRestore = new List<string>();
		foreach (var r in record.Replaced)
		{
			var saved = Path.Combine(backup, r.Key); var now = Path.Combine(game, r.Key);
			if (File.Exists(now) && HashOf(now) == r.Value) continue;
			if (File.Exists(saved) && HashWithProgress(saved) == r.Value) toRestore.Add(r.Key); else damaged.Add(r.Key);
		}
		if (damaged.Count > 0)
			throw new SetupException(L.T("Нет сохранённых оригиналов: ", "Saved originals are missing: ") + string.Join(", ", damaged.Take(5)) + (damaged.Count > 5 ? L.T(" и ещё ", " and ") + (damaged.Count - 5) : "") + L.T(". Ничего не изменено. Переустановите игру из GOG.", ". Nothing was changed. Install the game again from GOG."));

		foreach (var path in toRestore)
			if (CopyFile(Path.Combine(backup, path), Path.Combine(game, path)) != record.Replaced[path])
				throw new IOException(L.T("файл ", "the file ") + path + L.T(" записан с ошибкой.", " was not written correctly."));

		Step(L.T("Убираю файлы ремастера…", "Removing the files of the remaster…"));
		foreach (var path in record.Added) Delete(Path.Combine(game, path));
		foreach (var path in record.Replaced.Keys) Delete(Path.Combine(backup, path));
		// The list goes last: until then removing can start again
		Delete(Record.PathIn(game));
		foreach (var path in record.Added.Where(p => !Path.IsPathRooted(p)).Concat(record.Replaced.Keys.Select(p => @"remaster\backup\" + p)).ToList())
			DeleteEmptyFolders(game, Path.GetDirectoryName(path));
	}

	void DeleteCopy(string copy, List<string> copied, Record record, bool madeFolder)
	{
		Step(L.T("Удаляю начатую копию…", "Deleting the unfinished copy…"));
		var paths = copied.Concat(record.Added).Concat(record.Replaced.Keys.Select(p => @"remaster\backup\" + p)).Concat(new[] { @"remaster\files.txt", @"remaster\files.txt.new" }).Distinct().ToList();
		foreach (var path in paths) Delete(Path.Combine(copy, path));
		foreach (var path in paths.Where(p => !Path.IsPathRooted(p))) DeleteEmptyFolders(copy, Path.GetDirectoryName(path));
		if (madeFolder && Directory.Exists(copy) && !Directory.EnumerateFileSystemEntries(copy).Any()) Directory.Delete(copy);
	}

	static void DeleteEmptyFolders(string game, string folder)
	{
		for (; !string.IsNullOrEmpty(folder); folder = Path.GetDirectoryName(folder))
		{
			var path = Path.Combine(game, folder);
			if (Directory.Exists(path)) { if (Directory.EnumerateFileSystemEntries(path).Any()) return; Directory.Delete(path); }
		}
	}

	static void Delete(string file)
	{
		for (int tries = 0; File.Exists(file); tries++)
			try { MakeWritable(file); File.Delete(file); }
			catch (UnauthorizedAccessException) { if (tries == 20) throw; Thread.Sleep(250); }	// The uninstaller in the game folder may still be closing
			catch (IOException) { if (tries == 20) throw; Thread.Sleep(250); }
	}

	// --- Files

	static void MakeWritable(string file) { if (File.Exists(file)) File.SetAttributes(file, File.GetAttributes(file) & ~FileAttributes.ReadOnly); }

	/// <summary>Returns the hash of what was read. With check the copy is read again and compared.</summary>
	string CopyFile(string from, string to, bool check = false)
	{
		Directory.CreateDirectory(Path.GetDirectoryName(to));
		MakeWritable(to);
		string hash;
		using (var source = File.OpenRead(from))
		{
			var file = File.Create(to);
			try { using (file) hash = Pour(source, file); }
			catch { File.Delete(to); throw; }
		}
		File.SetLastWriteTimeUtc(to, File.GetLastWriteTimeUtc(from));
		if (check && HashWithProgress(to) != hash) throw new IOException(L.T("Файл ", "The file ") + to + L.T(" записан с ошибкой.", " was not written correctly."));
		return hash;
	}

	string Pour(Stream from, Stream to)
	{
		using (var sha = new SHA256Cng())
		{
			var buffer = new byte[1 << 20];
			for (int read; (read = from.Read(buffer, 0, buffer.Length)) > 0;)
			{
				if (isCancelled) throw new OperationCanceledException();
				if (to != null) to.Write(buffer, 0, read);
				sha.TransformBlock(buffer, 0, read, null, 0);
				done += read;
				Report(step, total == 0 ? 0 : Math.Min(1, (double)done / total));
			}
			sha.TransformFinalBlock(buffer, 0, 0);
			return Hex(sha.Hash);
		}
	}

	string HashWithProgress(string file) { using (var f = File.OpenRead(file)) return Pour(f, null); }
	static string HashOf(string file) { using (var f = File.OpenRead(file)) using (var sha = new SHA256Cng()) return Hex(sha.ComputeHash(f)); }
	static string Hex(byte[] hash) { return string.Concat(hash.Select(b => b.ToString("x2"))); }
	void Step(string text) { step = text; Report(text, total == 0 ? 0 : Math.Min(1, (double)done / total)); }

	public static string SizeText(long bytes) { return bytes >= 1L << 30 ? (bytes / (double)(1L << 30)).ToString("0.0") + L.T(" ГБ", " GB") : (bytes >> 20) + L.T(" МБ", " MB"); }

	/// <summary>Space the choice needs at the end: copy of the game, saved originals, brought files, second language.</summary>
	public static long Needed(Payload payload, string game, Options options)
	{
		long russian = options.Russian ? payload.SizeOf("ru") : 0, originals = options.Russian ? 180L << 20 : 0;
		return (options.Copy != null ? FilesToCopy(game).Sum(f => new FileInfo(Path.Combine(game, f)).Length) : 0)
			+ payload.SizeOf("core") + (options.Hd ? payload.SizeOf("hd") : 0) + russian * 2 + originals * 2 + Reserve;
	}
}

/// <summary>Checks a detached OpenPGP signature (gpg --detach-sign) by the release key of Danpiel, which lies on a hardware token. Windows knows neither OpenPGP nor Ed25519, so both are here, as in RFC 4880 and RFC 8032.
/// Everything here is public, so it need not run in constant time.</summary>
static class Signature
{
	/// <summary>Fingerprint 09A3E978A69DEAF1DB6A0F223617EDC8425AEF1C. Whoever gets into the account on GitHub still can't sign with it.</summary>
	static readonly byte[] key = Bytes("4fad72d0b84f251a92529ea8022171a8de0b99dc50445ab09b755e53a4c6fe80");

	static readonly BigInteger p = BigInteger.Pow(2, 255) - 19, order = BigInteger.Pow(2, 252) + BigInteger.Parse("27742317777372353535851937790883648493"), d = Mod(-121665 * Inverse(121666)), root = BigInteger.ModPow(2, (p - 1) / 4, p);

	public static bool IsGood(byte[] data, byte[] signature)
	{
		try
		{
			// One packet, a signature: version 4, of a file, EdDSA, SHA-256 or SHA-512
			int i = 1, size; if (signature.Length < 12 || (signature[0] & 0x80) == 0) return false;
			if ((signature[0] & 0x40) != 0) { if ((signature[0] & 63) != 2 || signature[1] >= 192) return false; size = signature[i++]; }
			else { if ((signature[0] >> 2 & 15) != 2) return false; int width = signature[0] & 3; if (width > 1) return false; size = signature[i++]; if (width == 1) size = size << 8 | signature[i++]; }
			if (signature.Length != i + size) return false;
			var s = signature.Skip(i).ToArray(); if (s[0] != 4 || s[1] != 0 || s[2] != 22 || s[3] != 8 && s[3] != 10) return false;
			int hashed = 6 + (s[4] << 8 | s[5]), at = hashed + 2 + (s[hashed] << 8 | s[hashed + 1]);
			byte[] text = data.Concat(s.Take(hashed)).Concat(new byte[] { 4, 255, (byte)(hashed >> 24), (byte)(hashed >> 16), (byte)(hashed >> 8), (byte)hashed }).ToArray(), digest;
			using (HashAlgorithm h = s[3] == 8 ? (HashAlgorithm)new SHA256Cng() : new SHA512Cng()) digest = h.ComputeHash(text);
			at += 2; byte[] r = Number(s, ref at), t = Number(s, ref at); return at == s.Length && Verify(digest, r, t);
		}
		catch (IndexOutOfRangeException) { return false; }
	}
	// 32 bytes, written without the zeros in front
	static byte[] Number(byte[] s, ref int at) { int n = ((s[at] << 8 | s[at + 1]) + 7) / 8; at += 2; if (n > 32) throw new IndexOutOfRangeException(); var r = new byte[32]; for (int i = 0; i < n; i++) r[32 - n + i] = s[at++]; return r; }

	static bool Verify(byte[] message, byte[] r, byte[] s)
	{
		BigInteger factor = Little(s); var a = Decode(key); if (factor >= order || a == null) return false;
		BigInteger h; using (var sha = new SHA512Cng()) h = Little(sha.ComputeHash(r.Concat(key).Concat(message).ToArray())) % order;
		var b = Bytes(string.Concat(Enumerable.Repeat("66", 32))); b[0] = 0x58;
		a[0] = Mod(-a[0]); a[3] = Mod(-a[3]);	// s * B - h * A has to be R
		return Encode(Add(Times(Decode(b), factor), Times(a, h))).SequenceEqual(r);
	}

	// Points as x, y, z, t with x = X / z, y = Y / z, x * y = t / z
	static BigInteger[] Add(BigInteger[] m, BigInteger[] n)
	{
		BigInteger a = (m[1] - m[0]) * (n[1] - n[0]) % p, b = (m[1] + m[0]) * (n[1] + n[0]) % p, c = 2 * m[3] * n[3] % p * d % p, e = 2 * m[2] * n[2] % p, f = b - a, g = e - c, h = e + c, i = b + a;
		return new[] { Mod(f * g), Mod(h * i), Mod(g * h), Mod(f * i) };
	}
	static BigInteger[] Times(BigInteger[] point, BigInteger n) { var r = new BigInteger[] { 0, 1, 1, 0 }; for (; n > 0; n >>= 1) { if (!n.IsEven) r = Add(r, point); point = Add(point, point); } return r; }
	static BigInteger[] Decode(byte[] b)
	{
		var c = (byte[])b.Clone(); int sign = c[31] >> 7; c[31] &= 127; BigInteger y = Little(c); if (y >= p) return null;
		BigInteger square = Mod((y * y - 1) * Inverse(d * y * y + 1)), x = BigInteger.ModPow(square, (p + 3) / 8, p);
		if (Mod(x * x - square) != 0) x = Mod(x * root); if (Mod(x * x - square) != 0 || x == 0) return null; if ((int)(x & 1) != sign) x = p - x;
		return new[] { x, y, 1, Mod(x * y) };
	}
	static byte[] Encode(BigInteger[] n) { BigInteger z = Inverse(n[2]), x = Mod(n[0] * z), y = Mod(n[1] * z); var b = y.ToByteArray(); Array.Resize(ref b, 32); b[31] |= (byte)((int)(x & 1) << 7); return b; }
	static BigInteger Mod(BigInteger n) { n %= p; return n < 0 ? n + p : n; }
	static BigInteger Inverse(BigInteger n) { return BigInteger.ModPow(Mod(n), p - 2, p); }
	static BigInteger Little(byte[] b) { return new BigInteger(b.Concat(new byte[1]).ToArray()); }
	static byte[] Bytes(string hex) { return Enumerable.Range(0, hex.Length / 2).Select(i => Convert.ToByte(hex.Substring(2 * i, 2), 16)).ToArray(); }

	/// <summary>--verify: whether this file.sig fits this file.</summary>
	public static int Tell(string file, TextWriter output) { bool good = IsGood(File.ReadAllBytes(file), File.ReadAllBytes(file + ".sig")); output.WriteLine(good ? "good" : "BAD"); return good ? 0 : 1; }
}

/// <summary>What a newer release brings, from its page on GitHub, and its installer.</summary>
class Release
{
	public Version Version; public string Changes;

	/// <summary>All releases after the own one, the latest first. Throws a SetupException when GitHub can't be asked.</summary>
	public static List<Release> Newer()
	{
		try
		{
			var all = (object[])new JavaScriptSerializer { MaxJsonLength = 1 << 24 }.DeserializeObject(Text(Updates.Api + "/releases?per_page=30"));
			return all.Cast<Dictionary<string, object>>().Where(r => !(bool)r["draft"] && !(bool)r["prerelease"]).Select(r => new Release { Version = VersionOf((string)r["tag_name"]), Changes = ChangesOf((string)r["body"] ?? "") }).Where(r => r.Version != null && r.Version > Updates.Own).OrderByDescending(r => r.Version).ToList();
		}
		catch (Exception e) { if (e is WebException || e is IOException || e is ArgumentException || e is InvalidOperationException || e is InvalidCastException || e is KeyNotFoundException) throw new SetupException(L.T("Не удалось узнать у GitHub, что нового: ", "GitHub could not be asked what is new: ") + e.Message, e); throw; }
	}
	static Version VersionOf(string tag) { Version v; return tag.StartsWith("v") && Version.TryParse(tag.Substring(1), out v) ? v : null; }

	static HttpWebRequest Ask(string address)
	{
		ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072;	// TLS 1.2
		var r = (HttpWebRequest)WebRequest.Create(address); r.UserAgent = Updates.Agent; r.Timeout = r.ReadWriteTimeout = 30000; return r;
	}
	static string Text(string address) { using (var a = Ask(address).GetResponse()) using (var s = new StreamReader(a.GetResponseStream(), Encoding.UTF8)) return s.ReadToEnd(); }

	/// <summary>The notes have the English half, a line ---, and the Russian half. The changes are the first paragraph that begins with "New in" or "Новое в", or the list below it: see .github/release-notes.md.</summary>
	static string ChangesOf(string body)
	{
		var halves = Regex.Split(body.Replace("\r", ""), "\n---+\n"); var lines = halves[L.T("1", "0") == "1" && halves.Length > 1 ? 1 : 0].Split('\n'); var result = new List<string>();
		int i = Array.FindIndex(lines, l => Regex.IsMatch(l, @"^(\*\*)?(New in|Новое в) ")); if (i < 0) return "";
		string first = Regex.Replace(lines[i], @"^(\*\*)?(New in|Новое в) [^:]*:(\*\*)?\s*", ""); if (first != "") result.Add(first);
		while (++i < lines.Length) if (lines[i].StartsWith("* ")) result.Add(lines[i].Substring(2)); else if (lines[i].Trim() != "") break;
		return string.Join("\r\n", result.Select(l => "•  " + Regex.Replace(l, @"\[([^\]]*)\]\([^)]*\)", "$1").Replace("**", "").Replace("`", "")));
	}
	public static string AllChanges(List<Release> releases) { return string.Join("\r\n\r\n", releases.Select(r => L.T("Версия ", "Version ") + r.Version + (r.Changes == "" ? "" : "\r\n" + r.Changes))); }

	/// <summary>The small installer leaves the pictures as they are. That is enough, unless they have changed since the own version.</summary>
	public string Package(bool hasPictures)
	{
		Func<Version, string> list = v => Text(Updates.Raw + "/v" + v + "/installer/files/pictures.txt");
		try { return hasPictures && list(Updates.Own) != list(Version) ? "Setup.exe" : "Setup-small.exe"; }
		catch (WebException e) { throw new SetupException(L.T("Не удалось узнать, изменилась ли новая графика: ", "Could not find out whether the new graphics have changed: ") + e.Message, e); }
	}

	/// <summary>The checksums of the release, signed by Danpiel: see tools/release.py. The first line names the project and the version, so that the files of another release don't pass for this one.</summary>
	Dictionary<string, string> SignedHashes()
	{
		byte[] sums = null, signature = null;
		try { string at = Updates.Site + "/releases/download/v" + Version + "/SHA256SUMS"; sums = Bytes(at); signature = Bytes(at + ".sig"); }
		catch (WebException e) { var answer = e.Response as HttpWebResponse; if (answer == null || answer.StatusCode != HttpStatusCode.NotFound) throw; }
		var lines = signature != null && Signature.IsGood(sums, signature) ? Encoding.UTF8.GetString(sums).Split('\n') : new string[1];
		if (lines[0] != "# " + Updates.Repository + " v" + Version) throw new SetupException(L.T("У этого релиза нет верной подписи автора, поэтому он не будет установлен. Ничего не изменено.", "This release has no valid signature of its author, so it will not be installed. Nothing was changed."));
		return lines.Skip(1).Where(l => l.Length > 66).ToDictionary(l => l.Substring(66), l => l.Substring(0, 64));
	}
	static byte[] Bytes(string address) { using (var a = Ask(address).GetResponse()) using (var s = a.GetResponseStream()) using (var m = new MemoryStream()) { s.CopyTo(m); return m.ToArray(); } }

	/// <summary>Fetches the installer into the temporary folder. It is only kept if it has the SHA-256 that Danpiel has signed.</summary>
	public string Download(string name, Action<long, long> report, Func<bool> isCancelled)
	{
		string hash, folder = Path.Combine(Path.GetTempPath(), "Submarine-Titans-Remaster-update"), file = Path.Combine(folder, "Setup.exe"), part = file + ".part";
		try
		{
			if (!SignedHashes().TryGetValue(name, out hash)) throw new SetupException(L.T("В релизе нет установщика.", "The release has no installer."));
			if (Directory.Exists(folder)) Directory.Delete(folder, true);	// From the last update
			Directory.CreateDirectory(folder);
			using (var answer = Ask(Updates.Site + "/releases/download/v" + Version + "/" + name).GetResponse()) using (var from = answer.GetResponseStream()) using (var to = File.Create(part)) using (var sha = new SHA256Cng())
			{
				var block = new byte[1 << 18]; long done = 0; int n;
				while ((n = from.Read(block, 0, block.Length)) > 0) { if (isCancelled()) throw new OperationCanceledException(); to.Write(block, 0, n); sha.TransformBlock(block, 0, n, null, 0); report(done += n, answer.ContentLength); }
				sha.TransformFinalBlock(block, 0, 0);
				if (string.Concat(sha.Hash.Select(b => b.ToString("x2"))) != hash) throw new SetupException(L.T("Установщик скачался с ошибкой, попробуйте ещё раз.", "The installer was not downloaded correctly, try again."));
			}
			File.Move(part, file); return file;
		}
		catch (Exception e)
		{
			try { File.Delete(part); } catch (IOException) { } catch (UnauthorizedAccessException) { }
			if (e is WebException || e is IOException || e is UnauthorizedAccessException) throw new SetupException(L.T("Не удалось скачать установщик: ", "The installer could not be downloaded: ") + e.Message, e); throw;
		}
	}
}

/// <summary>Shows what is new. Only when the player agrees, the new installer is fetched and started.</summary>
class UpdateWindow : Form
{
	readonly string folder; readonly Func<Release, string> package; readonly bool isInstalled;
	readonly Label title = new Label(), progress = new Label(); readonly RichTextBox changes = new RichTextBox(); readonly ProgressBar bar = new ProgressBar(); readonly Button update = new Button(), close = new Button(); readonly LinkLabel page = new LinkLabel();
	List<Release> releases; bool isBusy; volatile bool isCancelled; const int Wide = 560;

	/// <summary>isInstalled: the remaster in the folder is to be updated at once. Otherwise the new installer only opens.</summary>
	public UpdateWindow(string folder, bool isInstalled, Func<Release, string> package)
	{
		this.folder = folder; this.isInstalled = isInstalled; this.package = package;
		Text = "Submarine Titans Remaster"; Font = new Font("Segoe UI", 10); AutoScaleDimensions = new SizeF(96, 96); AutoScaleMode = AutoScaleMode.Dpi;
		FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = MinimizeBox = false; StartPosition = FormStartPosition.CenterScreen; AutoSize = true; AutoSizeMode = AutoSizeMode.GrowAndShrink; Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
		var panel = new FlowLayoutPanel { FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoSize = true, Padding = new Padding(16) }; Controls.Add(panel);
		title.AutoSize = true; title.MaximumSize = new Size(Wide, 0); title.Font = new Font(Font.FontFamily, 13, FontStyle.Bold); title.Margin = new Padding(3, 0, 3, 8); title.Text = L.T("Узнаю, что нового…", "Finding out what is new…"); panel.Controls.Add(title);
		changes.ReadOnly = true; changes.DetectUrls = false; changes.BorderStyle = BorderStyle.FixedSingle; changes.Size = new Size(Wide, 220); changes.BackColor = SystemColors.Window; changes.TabStop = false; panel.Controls.Add(changes);
		page.Text = L.T("Страница релиза", "Page of the release"); page.AutoSize = true; page.Margin = new Padding(3, 6, 3, 0); panel.Controls.Add(page);
		bar.Width = Wide; bar.Height = 18; bar.Maximum = 1000; bar.Margin = new Padding(3, 10, 3, 0); panel.Controls.Add(bar);
		progress.AutoSize = true; progress.MinimumSize = progress.MaximumSize = new Size(Wide, 0); progress.Text = L.T("Настройки и сохранения останутся.", "Settings and saved games stay."); panel.Controls.Add(progress);
		var buttons = new FlowLayoutPanel { AutoSize = true, Margin = new Padding(0, 8, 0, 0) }; foreach (var b in new[] { update, close }) { b.AutoSize = true; b.Padding = new Padding(8, 2, 8, 2); buttons.Controls.Add(b); } panel.Controls.Add(buttons);
		update.Text = L.T("Обновить", "Update"); update.Enabled = false; close.Text = L.T("Не сейчас", "Not now"); AcceptButton = update; CancelButton = close;
		page.LinkClicked += delegate { try { Process.Start(new ProcessStartInfo(Updates.Page) { UseShellExecute = true }); } catch (Win32Exception e) { progress.Text = Updates.Page + "\n" + e.Message; } };
		update.Click += delegate { Update(releases[0]); };
		close.Click += delegate { Close(); };
	}

	protected override void OnShown(EventArgs e)
	{
		base.OnShown(e);
		Beside(() =>
		{
			var found = Release.Newer(); string text = Release.AllChanges(found);
			return () =>
			{
				releases = found; update.Enabled = found.Count > 0; changes.Text = text;
				title.Text = found.Count > 0 ? L.T("Вышла версия ", "Version ") + found[0].Version + L.T("", " is out") : L.T("Новее версии нет", "There is no newer version"); if (found.Count > 0) update.Select(); else { progress.Text = ""; close.Text = L.T("Закрыть", "Close"); }
			};
		}, L.T("Не получилось", "That did not work"));
	}

	void Update(Release release)
	{
		isBusy = true; isCancelled = false; update.Enabled = false; close.Text = L.T("Отмена", "Cancel"); progress.Text = L.T("Скачиваю…", "Downloading…"); int last = -1;
		Beside(() =>
		{
			string setup = release.Download(package(release), (done, all) => { int p = all > 0 ? (int)(done * 1000 / all) : 0; if (p == last) return; last = p; BeginInvoke(new Action(() => { bar.Value = Math.Min(1000, p); progress.Text = L.T("Скачиваю: ", "Downloading: ") + Setup.SizeText(done) + L.T(" из ", " of ") + Setup.SizeText(all); })); }, () => isCancelled);
			if (isInstalled) CloseLauncher();
			return () =>
			{
				isBusy = false; string arguments = folder == "" ? "" : (isInstalled ? "--update" : "--folder") + " \"" + folder.TrimEnd('\\') + "\"";
				try { Process.Start(new ProcessStartInfo(setup, arguments) { UseShellExecute = false }); } catch (Win32Exception e) { Failed(e.Message); return; }
				DialogResult = DialogResult.OK; Close();
			};
		}, null);
	}

	delegate bool WindowFound(IntPtr window, IntPtr more);
	[DllImport("user32.dll")] static extern bool EnumWindows(WindowFound found, IntPtr more);
	[DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr window, out int process);
	[DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
	[DllImport("user32.dll")] static extern bool PostMessage(IntPtr window, int message, IntPtr a, IntPtr b);

	// Its file is replaced
	void CloseLauncher()
	{
		foreach (var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(Setup.Launcher))) using (p)
			try { if (p.MainModule.FileName.Equals(Path.Combine(folder, Setup.Launcher), StringComparison.OrdinalIgnoreCase)) { int id = p.Id; EnumWindows((w, l) => { int owner; GetWindowThreadProcessId(w, out owner); if (owner == id && IsWindowVisible(w)) PostMessage(w, 0x10, IntPtr.Zero, IntPtr.Zero); return true; }, IntPtr.Zero); p.WaitForExit(5000); } } catch (Win32Exception) { } catch (InvalidOperationException) { }
	}

	void Failed(string text) { isBusy = false; bar.Value = 0; progress.Text = text; close.Text = L.T("Закрыть", "Close"); update.Enabled = releases != null && releases.Count > 0; }

	/// <summary>Runs the work beside the window, then what it returns in the window.</summary>
	void Beside(Func<Action> work, string titleOfFailure)
	{
		ThreadPool.QueueUserWorkItem(delegate
		{
			Action after;
			try { after = work(); }
			catch (SetupException e) { after = () => { Failed(e.Message); if (titleOfFailure != null) title.Text = titleOfFailure; }; }
			catch (OperationCanceledException) { after = () => { isBusy = false; Close(); }; }
			try { BeginInvoke(after); } catch (InvalidOperationException) { }	// Closed meanwhile
		});
	}

	protected override void OnFormClosing(FormClosingEventArgs e)
	{
		if (isBusy) { e.Cancel = isCancelled = true; close.Enabled = false; }
		base.OnFormClosing(e);
	}
}

class SetupWindow : Form
{
	readonly Payload payload;
	readonly Setup setup = new Setup();
	readonly TextBox game = new TextBox(), copy = new TextBox(), disc = new TextBox();
	readonly Button browseGame = new Button(), browseCopy = new Button(), browseDisc = new Button(), install = new Button(), remove = new Button(), close = new Button(), play = new Button(), settings = new Button();
	readonly Label state = new Label(), discState = new Label(), space = new Label(), progress = new Label();
	readonly RadioButton intoCopy = new RadioButton(), intoGame = new RadioButton();
	readonly CheckBox patch = new CheckBox(), hd = new CheckBox(), russian = new CheckBox(), directPlay = new CheckBox(), shortcuts = new CheckBox();
	readonly ProgressBar bar = new ProgressBar();
	readonly FlowLayoutPanel panel = new FlowLayoutPanel();
	readonly LinkLabel newer = new LinkLabel { Visible = false };
	bool isBusy, isValid;
	string shownFolder;
	string finished;	// Folder of the installed remaster

	const int Wide = 560;

	/// <summary>Without a payload the window only removes.</summary>
	public SetupWindow(Payload payload, string folder)
	{
		this.payload = payload;
		Text = "Submarine Titans Remaster";
		Font = new Font("Segoe UI", 10);
		AutoScaleDimensions = new SizeF(96, 96); AutoScaleMode = AutoScaleMode.Dpi;
		FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen;
		AutoSize = true; AutoSizeMode = AutoSizeMode.GrowAndShrink;
		Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);

		panel.FlowDirection = FlowDirection.TopDown; panel.WrapContents = false; panel.AutoSize = true; panel.Padding = new Padding(16);
		Controls.Add(panel);

		newer.AutoSize = true; newer.MaximumSize = new Size(Wide, 0); panel.Controls.Add(newer);
		newer.LinkClicked += delegate { bool isStarted; using (var w = new UpdateWindow(isValid ? Folder : "", false, r => r.Package(payload.Has("hd")))) isStarted = w.ShowDialog(this) == DialogResult.OK; if (isStarted) Close(); };
		AddLabel(L.T("Папка игры (GOG 1.1.0)", "Folder of the game (GOG 1.1.0)"));
		AddRow(game, browseGame);
		state.AutoSize = true; state.MaximumSize = new Size(Wide, 0); panel.Controls.Add(state);
		if (payload != null)
		{
			AddLabel(L.T("Куда поставить", "Where to install"));
			AddChoice(intoCopy, L.T("В отдельную копию игры, оригинал не меняется", "Into a copy of the game, the original stays as it is"));
			AddRow(copy, browseCopy);
			AddChoice(intoGame, L.T("Прямо в игру, с возможностью отката", "Into the game itself, can be taken back"));
			AddLabel(L.T("Что поставить", "What to install"));
			AddChoice(patch, L.T("Патч: современные системы, широкий экран, плавное движение (обязательно)", "Patch: modern systems, wide screen, smooth motion (required)"));
			AddChoice(hd, L.T("Новая графика HD 4K (", "New graphics HD 4K (") + Setup.SizeText(payload.SizeOf("hd")) + ")");
			AddChoice(russian, L.T("Русский язык с диска 1С (", "Russian language from the 1C disc (") + Setup.SizeText(payload.SizeOf("ru")) + ")");
			AddRow(disc, browseDisc); disc.Parent.Margin = new Padding(18, 0, 0, 0); disc.Width -= 18;
			discState.AutoSize = true; discState.MaximumSize = new Size(Wide - 18, 0); discState.Margin = new Padding(21, 0, 3, 3); panel.Controls.Add(discState);
			AddChoice(directPlay, L.T("DirectPlay, компонент Windows", "DirectPlay, a part of Windows"));
			AddChoice(shortcuts, L.T("Ярлыки игры и настроек на рабочем столе", "Shortcuts for the game and its settings on the desktop"));
			patch.Checked = directPlay.Checked = shortcuts.Checked = intoCopy.Checked = true;
			hd.Checked = hd.Visible = payload.Has("hd"); russian.Visible = payload.Has("ru"); russian.Checked = russian.Visible && !payload.HasDiscFiles;	// The small package has no graphics
			patch.Enabled = false;
			space.AutoSize = true; space.Margin = new Padding(3, 8, 3, 0); panel.Controls.Add(space);
		}
		bar.Width = Wide; bar.Height = 18; bar.Maximum = 1000; bar.Margin = new Padding(3, 12, 3, 0); panel.Controls.Add(bar);
		progress.AutoSize = true; progress.MinimumSize = progress.MaximumSize = new Size(Wide, 0); panel.Controls.Add(progress);

		var buttons = new FlowLayoutPanel { AutoSize = true, Margin = new Padding(0, 8, 0, 0) };
		foreach (var b in new[] { install, play, settings, remove, close }) { b.AutoSize = true; b.Padding = new Padding(8, 2, 8, 2); buttons.Controls.Add(b); }
		panel.Controls.Add(buttons);
		install.Text = L.T("Установить", "Install"); play.Text = L.T("Играть", "Play"); settings.Text = L.T("Настройки", "Settings"); remove.Text = L.T("Откатить", "Remove"); close.Text = L.T("Закрыть", "Close");
		ShowButtons(false);

		game.TextChanged += delegate { FolderChanged(); };
		copy.TextChanged += delegate { ShowState(); };
		disc.TextChanged += delegate { discProblem = payload.DiscProblem(disc.Text.Trim()); ShowState(); };
		hd.CheckedChanged += delegate { ShowState(); };
		russian.CheckedChanged += delegate
		{
			// Maybe it was inserted meanwhile
			if (russian.Checked && payload.HasDiscFiles && discProblem != null) { var found = payload.FindDisc(); if (found != "") disc.Text = found; }
			ShowState();
		};
		intoCopy.CheckedChanged += delegate { ShowState(); };
		browseGame.Click += delegate { Browse(game); };
		browseCopy.Click += delegate { Browse(copy); };
		browseDisc.Click += delegate { Browse(disc); };
		install.Click += delegate { StartInstall(); };
		remove.Click += delegate { StartRemove(true); };
		close.Click += delegate { if (!isBusy) Close(); else Cancel(); };
		play.Click += delegate { Launch(Setup.PlayArgument); Close(); };
		settings.Click += delegate { Launch(""); };
		game.Text = folder;
		if (folder == "") FolderChanged();

		if (payload != null && payload.HasDiscFiles)
		{
			discProblem = payload.DiscProblem("");
			ThreadPool.QueueUserWorkItem(delegate
			{
				// A drive may have to start first
				var found = payload.FindDisc();
				if (found != "") Later(() => { if (disc.Text == "" && !isBusy) { disc.Text = found; if (russian.Enabled) russian.Checked = true; } });
			});
		}
		// Only an installer can be out of date, not the program that removes
		if (payload != null) ThreadPool.QueueUserWorkItem(delegate { var latest = Updates.Latest(); Later(() => ShowNewer(latest)); });
		if (payload != null) ThreadPool.QueueUserWorkItem(delegate
		{
			// Asking Windows takes a few seconds
			if (Setup.HasDirectPlay() == true) Later(() => { directPlay.Text = L.T("DirectPlay, компонент Windows (уже включён)", "DirectPlay, a part of Windows (already on)"); directPlay.Checked = false; directPlay.Enabled = false; hasDirectPlay = true; });
			else Later(() => { if (!hasDirectPlay) directPlay.Text = L.T("DirectPlay, компонент Windows (спросит права администратора)", "DirectPlay, a part of Windows (asks for administrator rights)"); });
		});
	}
	bool hasDirectPlay;

	/// <summary>Started by an update that the player has agreed to: everything stays as chosen before, and it begins at once.</summary>
	public bool IsUpdate;
	protected override void OnShown(EventArgs e)
	{
		base.OnShown(e);
		if (!IsUpdate || payload == null || !isValid || !Setup.IsInstalled(Folder)) return;
		directPlay.Checked = shortcuts.Checked = false; if (russian.Enabled) russian.Checked = false;
		StartInstall();
	}

	string discProblem;
	bool NeedsDisc { get { return payload != null && payload.HasDiscFiles && russian.Checked && russian.Enabled; } }	// Not enabled: the files are there already

	// Windows puts a button that is shown later in front of the others
	void ShowButtons(bool isDone)
	{
		install.Visible = payload != null && !isDone; play.Visible = settings.Visible = isDone;
		foreach (var b in new[] { close, remove, settings, play, install }) b.Parent.Controls.SetChildIndex(b, 0);
	}

	void Later(Action action)
	{
		while (!IsHandleCreated && !IsDisposed) Thread.Sleep(50);
		try { BeginInvoke(action); } catch (InvalidOperationException) { }	// Closed meanwhile
	}

	void AddLabel(string text) { panel.Controls.Add(new Label { Text = text, AutoSize = true, Margin = new Padding(3, 10, 3, 2), Font = new Font(Font, FontStyle.Bold) }); }
	void AddChoice(ButtonBase choice, string text) { choice.Text = text; choice.AutoSize = true; panel.Controls.Add(choice); }
	void AddRow(TextBox box, Button button)
	{
		var row = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
		box.Width = Wide - 100; button.Text = L.T("Обзор…", "Browse…"); button.AutoSize = true;
		row.Controls.Add(box); row.Controls.Add(button); panel.Controls.Add(row);
	}

	void Browse(TextBox box)
	{
		using (var dialog = new FolderBrowserDialog { SelectedPath = Directory.Exists(box.Text) ? box.Text : "", ShowNewFolderButton = box == copy })
			if (dialog.ShowDialog(this) == DialogResult.OK) box.Text = dialog.SelectedPath;
	}

	void ShowNewer(Version latest)
	{
		if (latest == null || latest <= Updates.Own) return;
		string link = L.T("Что нового и обновление", "What is new, and the update"), text = L.T("Вышла новая версия ", "There is a new version ") + latest + L.T(", это установщик версии ", ", this installer has ") + Updates.Own + ". ";
		newer.Text = text + link; newer.LinkArea = new LinkArea(text.Length, link.Length); newer.Visible = true;
	}

	string Folder { get { return game.Text.Trim().TrimEnd('\\'); } }

	void FolderChanged()
	{
		string problem;
		try { problem = Setup.Problem(Folder); }
		catch (IOException e) { problem = e.Message; }
		catch (UnauthorizedAccessException e) { problem = e.Message; }
		bool installed = problem == null && Setup.IsInstalled(Folder);
		isValid = problem == null;
		state.Text = problem ?? (installed ? L.T("Ремастер здесь уже стоит: его можно обновить, дополнить или откатить.", "The remaster is here already: it can be updated, extended or removed.") : payload == null ? L.T("В этой папке нет ремастера.", "There is no remaster in this folder.") : L.T("Игра найдена, версия подходит.", "The game was found, its version fits."));
		state.ForeColor = isValid ? SystemColors.ControlText : Color.Firebrick;
		remove.Visible = installed || payload == null;
		remove.Enabled = installed && !isBusy;
		install.Text = installed ? L.T("Обновить", "Update") : L.T("Установить", "Install");
		if (payload != null)
		{
			intoCopy.Enabled = !installed;
			if (installed) intoGame.Checked = true;
			else if (Folder != shownFolder) { intoCopy.Checked = true; copy.Text = isValid ? Folder + Setup.CopyName : ""; }
			shownFolder = Folder;
			// What is there already will be renewed
			if (payload.Has("hd")) ShowPart(hd, installed && File.Exists(Path.Combine(Folder, @"hd\sprites.hdp")));
			if (payload.Has("ru")) ShowPart(russian, installed && Setup.HasRussian(payload, Folder));
		}
		ShowState();
	}

	static void ShowPart(CheckBox box, bool installed) { box.Enabled = !installed; if (installed) box.Checked = true; }

	Options Chosen()
	{
		return new Options { Game = Folder, Copy = intoCopy.Checked ? copy.Text.Trim() : null, Hd = hd.Checked, Russian = russian.Checked, Disc = NeedsDisc ? disc.Text.Trim() : null, DirectPlay = directPlay.Checked, Shortcuts = shortcuts.Checked };
	}

	void ShowState()
	{
		if (payload == null) return;
		copy.Enabled = browseCopy.Enabled = intoCopy.Checked && !isBusy;
		if (!isBusy)
		{
			disc.Parent.Visible = NeedsDisc; discState.Visible = NeedsDisc;
			discState.Text = discProblem ?? L.T("Диск найден: тексты, озвучка и ролики возьмутся с него.", "The disc was found: texts, voices and videos will come from it.");
			discState.ForeColor = discProblem == null ? SystemColors.ControlText : Color.Firebrick;
		}
		install.Enabled = isValid && !isBusy && (!intoCopy.Checked || copy.Text.Trim() != "") && (!NeedsDisc || discProblem == null);
		space.Text = "";
		if (!isValid || Setup.IsInstalled(Folder)) return;
		var options = Chosen();
		try
		{
			long free = Setup.FreeSpace(options.Copy ?? options.Game);
			space.Text = L.T("Нужно места: ", "Space needed: ") + Setup.SizeText(Setup.Needed(payload, Folder, options)) + (free < 0 ? "" : L.T(", свободно: ", ", free: ") + Setup.SizeText(free));
		}
		catch (Exception e) { if (!(e is ArgumentException || e is IOException || e is UnauthorizedAccessException || e is NotSupportedException)) throw; }
	}

	void Launch(string arguments)
	{
		try { Process.Start(new ProcessStartInfo(Path.Combine(finished, Setup.Launcher), arguments) { WorkingDirectory = finished }); }
		catch (Win32Exception e) { MessageBox.Show(this, e.Message, Text); }
	}

	void StartInstall()
	{
		var options = Chosen();
		if (!Setup.CanWrite(options.Copy ?? options.Game))
		{
			// Everything chosen would have to be passed on, so the new window starts with the folder only
			if (MessageBox.Show(this, L.T("В эту папку можно писать только с правами администратора. Перезапустить установщик с ними?", "Writing into this folder needs administrator rights. Restart the installer with them?"), Text, MessageBoxButtons.YesNo) == DialogResult.Yes) Restart(options.Game);
			return;
		}
		Run(() =>
		{
			var folder = setup.Install(payload, options);
			return () =>
			{
				finished = folder; game.Text = folder; FolderChanged();
				progress.Text = string.Join("\n", new[] { L.T("Готово: ", "Done: ") + folder }.Concat(setup.Notes));
				ShowButtons(true); play.Select();
			};
		});
	}

	public void StartRemove(bool ask)
	{
		string folder = Folder;
		if (ask && MessageBox.Show(this, L.T("Убрать ремастер и вернуть игру в прежний вид?\nСохранения игры останутся.\n\n", "Remove the remaster and put the game back as it was?\nThe saved games stay.\n\n") + folder, Text, MessageBoxButtons.YesNo) != DialogResult.Yes) return;
		if (!Setup.CanWrite(folder)) { Restart(folder); return; }
		Run(() =>
		{
			setup.Remove(folder);
			return () => { finished = null; FolderChanged(); ShowButtons(false); progress.Text = L.T("Игра возвращена в прежний вид.", "The game is as it was before."); };
		});
	}

	void Restart(string folder)
	{
		try
		{
			Process.Start(new ProcessStartInfo(Application.ExecutablePath, (IsUpdate ? "--update" : "--folder") + " \"" + folder + "\"") { Verb = "runas", UseShellExecute = true });
			Close();
		}
		catch (Win32Exception) { progress.Text = L.T("Без прав администратора в эту папку не записать.", "This folder can't be written without administrator rights."); }
	}

	/// <summary>Runs the work beside the window, then what it returns in the window.</summary>
	void Run(Func<Action> work)
	{
		SetBusy(true);
		isCancelling = false; setup.Notes.Clear();
		string text = ""; double part = 0;
		setup.Report = (t, p) => { text = t; part = p; };
		var timer = new System.Windows.Forms.Timer { Interval = 100 };
		timer.Tick += delegate { progress.Text = isCancelling ? L.T("Отменяю…", "Cancelling…") : text; bar.Value = (int)(part * 1000); };
		timer.Start();
		var thread = new Thread(() =>
		{
			Action after; string error = null;
			try { after = work(); }
			catch (Exception e) { error = e is SetupException ? e.Message : e.ToString(); after = null; }
			Later(() =>
			{
				timer.Dispose(); SetBusy(false);
				bar.Value = error == null ? 1000 : 0;
				if (error == null) after(); else { FolderChanged(); progress.Text = error; }
				if (closeWhenDone) Close();
			});
		});
		thread.SetApartmentState(ApartmentState.STA);	// For the shortcuts
		thread.Start();
	}
	bool closeWhenDone, isCancelling;

	void Cancel() { if (setup.Cancel()) { isCancelling = true; close.Enabled = false; } }

	void SetBusy(bool busy)
	{
		isBusy = busy;
		foreach (Control c in panel.Controls) if (!(c is Label || c is ProgressBar) && c.Controls.Contains(close) == false) c.Enabled = !busy;
		patch.Enabled = false; if (hasDirectPlay) directPlay.Enabled = false;
		install.Enabled = remove.Enabled = play.Enabled = settings.Enabled = newer.Enabled = !busy;
		close.Text = busy ? L.T("Отмена", "Cancel") : L.T("Закрыть", "Close"); close.Enabled = true;
	}

	protected override void OnFormClosing(FormClosingEventArgs e)
	{
		if (isBusy)
		{
			e.Cancel = closeWhenDone = true;	// Never stop in the middle
			Cancel();
		}
		base.OnFormClosing(e);
	}
}

static class Program
{
	[STAThread]
	static int Main(string[] args)
	{
		string own = Application.ExecutablePath, problem = null;
		Payload payload = null;
		try { payload = Payload.Find(own); }
		catch (InvalidDataException) { problem = L.T("Установщик повреждён или скопирован не полностью.", "The installer is damaged or was not copied completely."); }
		catch (IOException e) { problem = e.Message; }
		using (payload)
		{
			if (args.Length > 0 && (args[0] == "--install" || args[0] == "--remove")) return RunQuietly(payload, args);
			if (args.Length == 2 && args[0] == "--verify") return Signature.Tell(args[1], Output());
			if (args.Length == 1 && args[0] == "--check-updates") return Tell(Output());

			Application.EnableVisualStyles();
			Application.SetCompatibleTextRenderingDefault(false);
			bool isUpdate = args.Length == 2 && args[0] == "--update"; string folder = args.Length == 2 && (args[0] == "--folder" || isUpdate) ? args[1].TrimEnd('\\') : null;
			if (isUpdate && payload == null)
			{
				if (!own.StartsWith(folder + "\\", StringComparison.OrdinalIgnoreCase)) { Application.Run(new UpdateWindow(folder, true, r => r.Package(File.Exists(Path.Combine(folder, @"hd\sprites.hdp"))))); return 0; }
				// This file is replaced too
				string other = Path.Combine(Path.GetTempPath(), "SubmarineTitansRemasterUpdate.exe");
				try { File.Copy(own, other, true); } catch (IOException) { return 0; }	// The window for the update is open already
				Process.Start(new ProcessStartInfo(other, "--update \"" + folder + "\"") { UseShellExecute = false }); return 0;
			}
			if (payload == null && folder == null)
			{
				if (problem == null && !Setup.IsInstalled(Path.GetDirectoryName(Path.GetDirectoryName(own)) ?? "")) problem = L.T("Этот файл умеет только откатывать, запускайте его в папке игры.", "This file can only remove the remaster, start it in the folder of the game.");
				if (problem != null) { MessageBox.Show(problem, "Submarine Titans Remaster"); return 1; }
				// Started in the game folder: go on from a copy, so that this file can be deleted too
				folder = Path.GetDirectoryName(Path.GetDirectoryName(own));
				string copy = Path.Combine(Path.GetTempPath(), "SubmarineTitansRemasterUninstall.exe");
				File.Copy(own, copy, true);
				Process.Start(new ProcessStartInfo(copy, "--folder \"" + folder + "\"") { UseShellExecute = false });
				return 0;
			}
			Application.Run(new SetupWindow(payload, folder ?? Setup.FindGame()) { IsUpdate = isUpdate });
			return 0;
		}
	}

	public static int Tell(TextWriter output)
	{
		var latest = Updates.Latest();
		output.WriteLine(latest == null ? L.T("Не удалось узнать, есть ли новая версия.", "Could not find out whether there is a new version.")
			: latest > Updates.Own ? L.T("Вышла новая версия ", "There is a new version ") + latest + ": " + Updates.Page : Updates.Own + L.T(": новее версии нет.", ": there is no newer version."));
		if (latest != null && latest > Updates.Own) try { output.WriteLine(Release.AllChanges(Release.Newer()).Replace("\r", "")); } catch (SetupException e) { output.WriteLine(e.Message); return 1; }
		return latest == null ? 1 : 0;
	}

	static StreamWriter Output() { return new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false)) { AutoFlush = true, NewLine = "\n" }; }

	static int RunQuietly(Payload payload, string[] args)
	{
		var setup = new Setup();
		string last = null;
		var output = Output();
		setup.Report = (text, part) => { if (text != last) output.WriteLine(last = text); };
		Func<string, string> after = name => { int i = Array.IndexOf(args, name); return i < 0 || i + 1 >= args.Length ? null : args[i + 1]; };
		try
		{
			if (args[0] == "--remove") setup.Remove(after("--remove"));
			else
			{
				if (payload == null) throw new SetupException(L.T("Этот файл умеет только откатывать.", "This file can only remove the remaster."));
				// Without the disc the game stays English, except where it was asked for
				string disc = after("--disc") ?? (payload.HasDiscFiles ? payload.FindDisc() : null);
				output.WriteLine(setup.Install(payload, new Options {
					Game = after("--install"), Copy = after("--copy"), Disc = disc, Hd = !args.Contains("--no-hd"), Russian = !args.Contains("--no-ru") && disc != "",
					DirectPlay = !args.Contains("--no-directplay"), Shortcuts = !args.Contains("--no-shortcuts") }));
			}
			foreach (var note in setup.Notes) output.WriteLine(note);
			return 0;
		}
		catch (SetupException e) { output.WriteLine(e.Message); return 1; }
	}
}
