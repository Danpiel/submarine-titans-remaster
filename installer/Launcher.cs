// Starts the patched copy of Submarine Titans it lies in, and shows its settings: old or new graphics, wide screen, interface scale, language, smooth motion and so on.
// The window looks like the menus of the game and is in Russian or English, whatever the game uses. Its pictures are the game's own and come with the new graphics (hd\launcher), without them it draws plain water.
//
// Without arguments: the window. --play starts the game straight away. --check only prints what the window would offer.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("Submarine Titans Remaster")]
[assembly: AssemblyDescription("Starts Submarine Titans and has its settings, https://github.com/Danpiel/submarine-titans-remaster")]
[assembly: AssemblyCompany("Danpiel")]
[assembly: AssemblyCopyright("Copyright (c) 2026 Danpiel, MIT License")]
[assembly: AssemblyProduct("Submarine Titans Remaster")]
[assembly: AssemblyVersion("1.2.2.0")]

/// <summary>Texts of the window. Its language can be changed while it's open.</summary>
static class Texts
{
	public static string Language = "en";
	static readonly Dictionary<string, string[]> texts = new Dictionary<string, string[]>
	{
		// Russian, English
		{ "Title", new[] { "Submarine Titans Remaster", "Submarine Titans Remaster" } },
		{ "Settings", new[] { "Настройки", "Settings" } },
		{ "Exit", new[] { "Выход", "Exit" } },
		{ "Cancel", new[] { "Отмена", "Cancel" } },
		{ "Picture", new[] { "Изображение", "Picture" } },
		{ "GameGroup", new[] { "Игра", "Game" } },
		{ "Version", new[] { "Версия {0}", "Version {0}" } },
		{ "SummaryScale", new[] { "интерфейс {0} %", "interface {0}%" } },
		{ "SummaryNew", new[] { "Новая графика HD 4K", "New graphics HD 4K" } },
		{ "SummaryOld", new[] { "Старая графика", "Original graphics" } },
		{ "WideNote", new[] { "Карта на весь экран, картинка не растягивается", "The map fills the screen, the picture is not stretched" } },
		{ "MotionNote", new[] { "Лодки, эффекты и меню двигаются без рывков", "Boats, effects and menus move without jerks" } },
		{ "WideMenusNote", new[] { "Без чёрных полос по бокам", "No black bars at the sides" } },
		{ "SmoothNote", new[] { "Мягче края при увеличении", "Softer edges when enlarged" } },
		{ "FogNote", new[] { "Работает с новой графикой", "Works with the new graphics" } },
		{ "SkipVideosNote", new[] { "Заставка и ролики не показываются", "The intro and the other videos are not shown" } },
		{ "SummaryOwn", new[] { "разрешение из игры", "resolution from the game" } },
		{ "Update", new[] { "Обновить до {0}", "Update to {0}" } },
		{ "NoUpdate", new[] { "Не удалось открыть обновление.\n{0}", "The update could not be opened.\n{0}" } },
		{ "Minimize", new[] { "Свернуть", "Minimize" } },
		{ "LanguageOfWindow", new[] { "Язык окна", "Language of the window" } },
		{ "HintNarrow", new[] { "Без широкого экрана действует разрешение, выбранное в самой игре.", "Without wide screen the resolution chosen in the game itself is used." } },
		{ "Graphics", new[] { "Графика", "Graphics" } },
		{ "Old", new[] { "Старая", "Original" } },
		{ "OldOnly", new[] { "Старая (новая не установлена)", "Original (the new ones are not installed)" } },
		{ "New", new[] { "Новая HD 4K", "New HD 4K" } },
		{ "Wide", new[] { "Широкий экран", "Wide screen" } },
		{ "Size", new[] { "Разрешение (экран {0})", "Resolution (screen {0})" } },
		{ "AsScreen", new[] { "Как у экрана: {0}", "Same as the screen: {0}" } },
		{ "Percent", new[] { "{0}, всё крупнее: {1} %", "{0}, everything larger: {1}%" } },
		{ "Shape", new[] { "{0} ({1})", "{0} ({1})" } },
		{ "ByHand", new[] { "{0}, указано вручную", "{0}, set by hand" } },
		{ "Bars", new[] { ", чёрные полосы по бокам", ", black bars at the sides" } },
		{ "Panel", new[] { "Масштаб интерфейса в миссии", "Interface scale in missions" } },
		{ "Scale", new[] { "{0} %", "{0}%" } },
		{ "NoRoom", new[] { "100 %, крупнее не поместится", "100%, nothing larger fits" } },
		{ "Hint", new[] { "Разрешение задаёт, сколько карты видно. Масштаб карту не меняет: чем выше разрешение, тем крупнее может быть интерфейс.", "The resolution sets how much of the map you see. The scale does not change the map: the higher the resolution, the larger the interface can be." } },
		{ "LanguageOfGame", new[] { "Язык игры", "Language of the game" } },
		{ "NoRussian", new[] { "English (русский не установлен)", "English (Russian is not installed)" } },
		{ "Motion", new[] { "Плавное движение и анимация", "Smooth motion and animation" } },
		{ "WideMenus", new[] { "Меню во всю ширину экрана", "Menus across the whole screen" } },
		{ "Smooth", new[] { "Сглаживать картинку", "Smooth the picture" } },
		{ "Fog", new[] { "Мягкий туман войны", "Soft fog of war" } },
		{ "SkipVideos", new[] { "Пропускать видеоролики", "Skip the videos" } },
		{ "Save", new[] { "Сохранить", "Save" } },
		{ "Play", new[] { "Играть", "Play" } },
		{ "NoSettings", new[] { "Не удалось прочитать настройки ремастера (subtitans.ini). Эта программа должна лежать в папке игры с ремастером.\n{0}", "The settings of the remaster (subtitans.ini) could not be read. This program belongs into the folder of the game with the remaster.\n{0}" } },
		{ "NotSaved", new[] { "Настройки не сохранены: не удалось записать subtitans.ini в папку игры.\n{0}", "The settings were not saved: subtitans.ini in the game folder could not be written.\n{0}" } },
		{ "CloseGame", new[] { "Язык не изменён: сначала закройте игру.\nОстальные настройки сохранены и подействуют при следующем запуске.", "The language was not changed: close the game first.\nThe other settings are saved and take effect the next time it starts." } },
		{ "HalfLanguage", new[] { "Язык сменился не полностью, откройте настройки и выберите его ещё раз.\n{0}", "The language was only partly changed, open the settings and choose it again.\n{0}" } },
		{ "IsRunning", new[] { "Игра уже запущена.", "The game is already running." } },
		{ "IsRunningSaved", new[] { "Игра уже запущена.\nНастройки сохранены и подействуют при следующем запуске.", "The game is already running.\nThe settings are saved and take effect the next time it starts." } },
		{ "NotStarted", new[] { "Не удалось запустить игру.\n{0}", "The game could not be started.\n{0}" } }
	};

	public static string T(string name, params object[] values) { return string.Format(CultureInfo.InvariantCulture, texts[name][Language == "ru" ? 0 : 1], values); }
}

/// <summary>The file subtitans.ini. Comments and unknown settings stay as they are.</summary>
class Settings
{
	readonly string file;
	string text;
	public Settings(string file) { this.file = file; text = File.ReadAllText(file); }

	/// <summary>An empty text for a setting that isn't there.</summary>
	public string this[string name]
	{
		get { return Regex.Match(text, "(?m)^" + name + "=([^\r\n]*)").Groups[1].Value.Trim(); }
		set
		{
			var line = new Regex("(?m)^" + name + "=[^\r\n]*");
			if (line.IsMatch(text)) text = line.Replace(text, m => name + "=" + value, 1);
			else text = new Regex(@"(?m)^\[FEATURE\]").Replace(text, m => m.Value + "\n" + name + "=" + value, 1);	// Older files don't have it
		}
	}

	public bool Is(string name, bool otherwise = false) { return this[name] == "" ? otherwise : this[name].Equals("true", StringComparison.OrdinalIgnoreCase); }
	public void Set(string name, bool value) { this[name] = value ? "true" : "false"; }
	public int Number(string name) { int number; return int.TryParse(this[name], NumberStyles.None, CultureInfo.InvariantCulture, out number) ? number : 0; }
	public void Save() { File.WriteAllText(file, text); }
}

/// <summary>The patched copy of the game.</summary>
class Game
{
	public readonly string Folder;	// Without a \ at the end
	public Game(string folder) { Folder = folder.TrimEnd('\\'); }

	public string SettingsFile { get { return Path.Combine(Folder, "subtitans.ini"); } }
	public bool HasHd { get { return File.Exists(Path.Combine(Folder, @"hd\sprites.hdp")); } }

	public static bool IsRunning
	{
		get
		{
			var processes = Process.GetProcessesByName("ST");
			foreach (var process in processes) process.Dispose();
			return processes.Length > 0;
		}
	}

	// --- Starting

	const string FoldersKey = @"SOFTWARE\Ellipse Studios\Submarine Titans\Directories", GogKey = @"SOFTWARE\GOG.com\Games\1476453752";

	/// <summary>The folder of the unchanged game as GOG has noted it, or null if that's this one or there is none.</summary>
	string FindOriginal()
	{
		using (var machine = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry32))
		using (var key = machine.OpenSubKey(GogKey))
		{
			var folder = key == null ? null : key.GetValue("path") as string;
			if (folder == null || folder.TrimEnd('\\').Equals(Folder, StringComparison.OrdinalIgnoreCase)) return null;
			return File.Exists(Path.Combine(folder, "ST.exe")) ? folder.TrimEnd('\\') : null;
		}
	}

	/// <summary>
	/// Starts the game and waits until it is closed. False: it was running already.
	/// The game takes its folders from the registry, where they point at the original. They are switched to this folder while the game runs and put back when it closes.
	/// </summary>
	public bool Play()
	{
		// Two copies at once would mix up the folders
		bool isFirst;
		using (var only = new Mutex(true, @"Local\SubmarineTitansRemasterPlay", out isFirst))
		{
			if (!isFirst || IsRunning) return false;

			var folders = new Dictionary<string, string> { { "MainPath", @"\" }, { "SoundPath", @"\SOUND\" }, { "MusicPath", @"\MUSIC\" }, { "VideoPath", @"\VIDEO\" }, { "DataPath", @"\DATA\" } };
			using (var key = Registry.CurrentUser.CreateSubKey(FoldersKey))
			{
				var old = folders.Keys.ToDictionary(name => name, name => key.GetValue(name));
				// Still switched to this folder: the last time ended before they were put back, by a power cut for example
				var original = Folder + folders["MainPath"] == old["MainPath"] as string ? FindOriginal() : null;
				if (original != null) old = folders.ToDictionary(f => f.Key, f => (object)(original + f.Value));
				try
				{
					foreach (var f in folders) key.SetValue(f.Key, Folder + f.Value);
					using (var process = Process.Start(new ProcessStartInfo(Path.Combine(Folder, "ST.exe")) { WorkingDirectory = Folder, UseShellExecute = true })) process.WaitForExit();
				}
				finally
				{
					foreach (var f in old.Where(f => f.Value != null)) key.SetValue(f.Key, f.Value);
				}
			}

			GC.KeepAlive(only);
			return true;
		}
	}

	// --- Language: the files that differ are kept in lang\<code>. The game uses those that are copied over its folder.

	const string Marker = "ST_String.dll";	// Tells the language. The installer uses it the same way
	public static readonly Dictionary<string, string> LanguageNames = new Dictionary<string, string> { { "ru", "Русский (с диска 1С)" }, { "en", "English (GOG)" } };

	string LanguageFolder(string code) { return Path.Combine(Folder, "lang", code); }

	/// <summary>The installed languages, none if there is only the original one.</summary>
	public List<string> Languages { get { return LanguageNames.Keys.Where(code => Directory.Exists(LanguageFolder(code))).ToList(); } }

	/// <summary>The language in use, or null.</summary>
	public string Language
	{
		get
		{
			var used = HashOf(Path.Combine(Folder, Marker));
			return used == null ? null : Languages.FirstOrDefault(code => HashOf(Path.Combine(LanguageFolder(code), Marker)) == used);
		}
		set
		{
			// The marker goes last, so an interrupted copy still counts as the previous language
			string folder = LanguageFolder(value);
			foreach (var file in Directory.GetFiles(folder, "*", SearchOption.AllDirectories).Select(f => f.Substring(folder.Length + 1)).OrderBy(f => f.Equals(Marker, StringComparison.OrdinalIgnoreCase)))
			{
				string to = Path.Combine(Folder, file);
				Directory.CreateDirectory(Path.GetDirectoryName(to));
				if (File.Exists(to)) File.SetAttributes(to, File.GetAttributes(to) & ~FileAttributes.ReadOnly);
				File.Copy(Path.Combine(folder, file), to, true);
			}
		}
	}

	static string HashOf(string file)
	{
		if (!File.Exists(file)) return null;
		using (var f = File.OpenRead(file)) using (var sha = new SHA256Cng()) return Convert.ToBase64String(sha.ComputeHash(f));
	}
}

/// <summary>A resolution to choose. 0x0 follows the screen.</summary>
class PictureSize
{
	public int Width, Height;
	public string Kind;	// Name of its text
	public string Value;	// Percent or shape
	public bool HasBars;
}

/// <summary>The sizes that fit the screen.</summary>
class Sizes
{
	// The library needs that much for its wide screen, and the panel is that large at 100 %
	const int LeastWidth = 1280, LeastHeight = 720;

	public readonly Size Screen;
	public readonly List<PictureSize> List = new List<PictureSize>();	// None if the screen is too small for the wide screen
	public readonly PictureSize Current;
	readonly int width, height;	// What the game gets of the screen: wider ones are shown as 16:9 with black bars

	public Sizes(Size screen, Settings settings)
	{
		Screen = screen; width = screen.Width; height = screen.Height;
		bool hasBars = false;
		int widest = height * 16 / 9;
		if (width > widest + 8) { width = widest - widest % 4; hasBars = true; }
		if (width < LeastWidth || height < LeastHeight) return;

		List.Add(new PictureSize { Kind = "AsScreen", HasBars = hasBars });
		// The same shape, only sizes that divide the screen evenly
		foreach (var percent in new[] { 120, 125, 400m / 3, 150, 160, 175, 200, 225, 240, 250, 300 })
		{
			decimal w = Math.Round(width * 100 / percent, 3), h = Math.Round(height * 100 / percent, 3);
			if (w >= LeastWidth && h >= LeastHeight && w % 4 == 0 && h % 1 == 0) List.Add(new PictureSize { Width = (int)w, Height = (int)h, Kind = "Percent", Value = Math.Round(percent).ToString(CultureInfo.InvariantCulture), HasBars = hasBars });
		}
		// Narrower shapes
		foreach (var s in new[] { Tuple.Create(1920, 1200, "16:10"), Tuple.Create(1680, 1050, "16:10"), Tuple.Create(1280, 800, "16:10"), Tuple.Create(1600, 1200, "4:3"), Tuple.Create(1440, 1080, "4:3"), Tuple.Create(1280, 960, "4:3"), Tuple.Create(1280, 1024, "5:4") })
			if (s.Item2 <= height && (double)s.Item1 / s.Item2 < (double)width / height - .01) List.Add(new PictureSize { Width = s.Item1, Height = s.Item2, Kind = "Shape", Value = s.Item3, HasBars = true });

		// The full size counts as the size of the screen
		int usedWidth = settings.Number("Width"), usedHeight = settings.Number("Height");
		Current = usedWidth == width && usedHeight == height ? List[0] : List.FirstOrDefault(s => s.Width == usedWidth && s.Height == usedHeight);
		if (Current == null && usedWidth > 0 && usedHeight > 0) List.Add(Current = new PictureSize { Width = usedWidth, Height = usedHeight, Kind = "ByHand" });	// Written into the file by hand
		if (Current == null) Current = List[0];
	}

	public string NameOf(PictureSize size)
	{
		return Texts.T(size.Kind, size.Width == 0 ? NameOf(width, height) : NameOf(size.Width, size.Height), size.Value) + (size.HasBars ? Texts.T("Bars") : "");
	}
	public static string NameOf(int width, int height) { return width + "×" + height; }

	/// <summary>Sizes of the panel in percent. The library makes it only as large as its own pixels allow.</summary>
	public List<int> PanelsOf(PictureSize size)
	{
		int w = size.Width > 0 ? size.Width : width, h = size.Height > 0 ? size.Height : height;
		int largest = Math.Max(100, Math.Min(w * 100 / LeastWidth, h * 100 / LeastHeight));
		return new[] { 100, 125, 150, 175, 200, 250, 300 }.Where(p => p < largest).Concat(new[] { largest }).ToList();
	}
	public static string PanelName(int percent, int largest) { return largest == 100 ? Texts.T("NoRoom") : Texts.T("Scale", percent); }
}

/// <summary>Colours, fonts and shapes after the menus of the game. Places are given for a window of 1120x730 and grow with it.</summary>
static class Look
{
	public static readonly Color Green = Color.FromArgb(24, 232, 56), Cyan = Color.FromArgb(120, 230, 246), Light = Color.FromArgb(218, 240, 246), Pale = Color.FromArgb(126, 164, 178), Line = Color.FromArgb(44, 150, 174), Dark = Color.FromArgb(5, 14, 20);
	public static float Scale = 1;
	static readonly string family = new InstalledFontCollection().Families.Any(f => f.Name == "Bahnschrift") ? "Bahnschrift" : "Segoe UI";

	public static int Size(float value) { return (int)Math.Round(value * Scale); }
	public static Rectangle Area(float x, float y, float width, float height) { return Rectangle.FromLTRB(Size(x), Size(y), Size(x + width), Size(y + height)); }
	public static Font Font(float size, FontStyle style = FontStyle.Regular) { return new Font(family, size * Scale, style, GraphicsUnit.Pixel); }

	public static GraphicsPath Round(RectangleF r, float radius)
	{
		float d = Math.Max(1, radius * 2);
		var path = new GraphicsPath();
		path.AddArc(r.X, r.Y, d, d, 180, 90); path.AddArc(r.Right - d, r.Y, d, d, 270, 90); path.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); path.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
		path.CloseFigure();
		return path;
	}

	/// <summary>A rectangle with its corners cut off, like the metal of the game's buttons.</summary>
	public static GraphicsPath Cut(RectangleF r, float c)
	{
		var path = new GraphicsPath();
		path.AddPolygon(new[] { new PointF(r.X + c, r.Y), new PointF(r.Right - c, r.Y), new PointF(r.Right, r.Y + c), new PointF(r.Right, r.Bottom - c), new PointF(r.Right - c, r.Bottom), new PointF(r.X + c, r.Bottom), new PointF(r.X, r.Bottom - c), new PointF(r.X, r.Y + c) });
		return path;
	}

	public static void Prepare(Graphics g) { g.SmoothingMode = SmoothingMode.AntiAlias; g.PixelOffsetMode = PixelOffsetMode.HighQuality; g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit; }
	public static Color Fade(Color color, float strength) { return Color.FromArgb((int)(255 * Math.Max(0, Math.Min(1, strength))), color); }
	public static Color Mix(Color a, Color b, float part) { return Color.FromArgb((int)(a.R + (b.R - a.R) * part), (int)(a.G + (b.G - a.G) * part), (int)(a.B + (b.B - a.B) * part)); }

	/// <summary>Capitals with room between them, in the middle of the area. Smaller if they don't fit.</summary>
	public static void Capitals(Graphics g, string text, float size, float space, Color color, RectangleF area, bool isLeft = false)
	{
		// Drawn as shapes: letters written one by one would each be moved to whole pixels and dance
		text = text.ToUpper(CultureInfo.GetCultureInfo(Texts.Language));
		using (var letters = new FontFamily(family))
		using (var path = new GraphicsPath(FillMode.Winding))	// The strokes of a letter may overlap
		{
			float x = 0, em = size * Scale, unit = em / letters.GetEmHeight(FontStyle.Bold), baseline = letters.GetCellAscent(FontStyle.Bold) * unit;
			using (var font = Font(size, FontStyle.Bold))
			using (var format = new StringFormat(StringFormat.GenericTypographic) { FormatFlags = StringFormatFlags.MeasureTrailingSpaces | StringFormatFlags.NoWrap | StringFormatFlags.NoClip })
				foreach (var letter in text)
				{
					if (letter != ' ') path.AddString(letter.ToString(), letters, (int)FontStyle.Bold, em, new PointF(x, 0), format);
					x += g.MeasureString(letter.ToString(), font, PointF.Empty, format).Width + space * Scale;
				}
			float width = x - space * Scale, height = em * .7f, fit = Math.Min(1, area.Width / width);	// A capital is .7 of the size
			using (var place = new Matrix(fit, 0, 0, fit, isLeft ? area.X : area.X + (area.Width - width * fit) / 2, area.Y + area.Height / 2 + (height / 2 - baseline) * fit)) path.Transform(place);
			using (var brush = new SolidBrush(color)) g.FillPath(brush, path);
		}
	}

	public static void Words(Graphics g, string text, Font font, Color color, RectangleF area, StringAlignment across = StringAlignment.Near, bool canWrap = false)
	{
		using (var format = new StringFormat(StringFormat.GenericTypographic) { Alignment = across, LineAlignment = canWrap ? StringAlignment.Near : StringAlignment.Center, Trimming = StringTrimming.EllipsisCharacter, FormatFlags = canWrap ? 0 : StringFormatFlags.NoWrap })
		using (var brush = new SolidBrush(color)) g.DrawString(text, font, brush, new RectangleF(area.X, area.Y + (canWrap ? 0 : Scale), area.Width, area.Height), format);
	}

	/// <summary>The display of the game's buttons: dark glass with fine lines and a green frame. Lit: 0 to 1.</summary>
	public static void Display(Graphics g, RectangleF r, float lit, Color color)
	{
		float radius = Math.Min(9 * Scale, r.Height / 3);
		using (var path = Round(r, radius))
		{
			using (var glass = new LinearGradientBrush(RectangleF.Inflate(r, 1, 1), Mix(Color.FromArgb(9, 20, 20), Mix(Dark, color, .30f), lit), Mix(Color.FromArgb(3, 8, 9), Mix(Dark, color, .12f), lit), 90f)) g.FillPath(glass, path);
			var state = g.Save();
			g.SetClip(path, CombineMode.Intersect);
			g.SmoothingMode = SmoothingMode.None;
			using (var pen = new Pen(Fade(Color.Black, .30f))) for (float y = r.Y; y < r.Bottom; y += Math.Max(3, Size(3))) g.DrawLine(pen, r.X, y, r.Right, y);
			g.Restore(state);
			for (int i = 3; i > 0; i--) using (var glow = new Pen(Fade(color, (.05f + .10f * lit) * (4 - i) / 2), (2 + i * 2.2f) * Scale)) g.DrawPath(glow, path);
			using (var pen = new Pen(Mix(Mix(Dark, color, .72f), color, lit), 2 * Scale)) g.DrawPath(pen, path);
		}
	}

	/// <summary>The metal around a display.</summary>
	public static void Metal(Graphics g, RectangleF r, float cut)
	{
		using (var path = Cut(r, cut))
		{
			using (var metal = new LinearGradientBrush(RectangleF.Inflate(r, 1, 1), Color.FromArgb(72, 92, 100), Color.FromArgb(14, 20, 24), 90f)) g.FillPath(metal, path);
			using (var edge = new LinearGradientBrush(RectangleF.Inflate(r, 1, 1), Color.FromArgb(150, 188, 198), Color.FromArgb(24, 36, 42), 90f)) using (var pen = new Pen(edge, Math.Max(1, Scale))) g.DrawPath(pen, path);
		}
	}

	/// <summary>Draws what the window shows behind one of its controls.</summary>
	public static void Behind(Control control, Graphics g)
	{
		var window = control.FindForm() as MainWindow;
		if (window != null) g.DrawImage(window.Backdrop, control.ClientRectangle, new Rectangle(control.Location, control.ClientSize), GraphicsUnit.Pixel);
		Prepare(g);
	}
}

/// <summary>Lights a control up while the mouse is over it.</summary>
class Light
{
	readonly Control control;
	readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer { Interval = 15 };
	bool isOver;
	public float Value { get; private set; }

	public Light(Control control)
	{
		this.control = control;
		control.MouseEnter += delegate { isOver = true; timer.Start(); };
		control.MouseLeave += delegate { isOver = false; timer.Start(); };
		control.VisibleChanged += delegate { if (!control.Visible) { isOver = false; Value = 0; timer.Stop(); } };
		control.Disposed += delegate { timer.Dispose(); };
		timer.Tick += delegate
		{
			Value = Math.Max(0, Math.Min(1, Value + (isOver ? .16f : -.10f)));
			if (Value == (isOver ? 1 : 0)) timer.Stop();
			control.Invalidate();
		};
	}
}

/// <summary>A button of the game's menus.</summary>
class PlateButton : Button
{
	readonly Light light;
	public bool IsMain;
	public PlateButton() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Opaque, true); light = new Light(this); Cursor = Cursors.Hand; }

	protected override void OnPaint(PaintEventArgs e)
	{
		var g = e.Graphics;
		Look.Behind(this, g);
		float s = Look.Scale, border = (IsMain ? 9 : 7) * s;
		var r = new RectangleF(s, s, Width - 2 * s, Height - 2 * s);
		Look.Metal(g, r, 12 * s);
		r.Inflate(-border - 4 * s, -border);
		bool isPressed = (MouseButtons & MouseButtons.Left) != 0 && Capture;
		Look.Display(g, r, isPressed ? 1 : (IsMain ? .35f : 0) + light.Value * .5f, Look.Green);
		if (Focused && ShowFocusCues) using (var pen = new Pen(Look.Cyan, Math.Max(1, s))) using (var path = Look.Round(RectangleF.Inflate(r, -4 * s, -4 * s), 6 * s)) g.DrawPath(pen, path);
		Look.Capitals(g, Text, IsMain ? 25 : 17, IsMain ? 4 : 2, Look.Mix(Look.Green, Color.White, light.Value * .45f), RectangleF.Inflate(r, -10 * s, 0));
	}
}

/// <summary>Minimizes or closes the window.</summary>
class CornerButton : Button
{
	readonly Light light;
	readonly bool isClose;
	public CornerButton(bool isClose) { this.isClose = isClose; TabStop = false; SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Opaque, true); SetStyle(ControlStyles.Selectable, false); light = new Light(this); }

	protected override void OnPaint(PaintEventArgs e)
	{
		var g = e.Graphics;
		Look.Behind(this, g);
		float s = Look.Scale, x = Width / 2f, y = Height / 2f, a = 5.5f * s;
		using (var path = Look.Round(new RectangleF(s, s, Width - 2 * s, Height - 2 * s), 6 * s)) using (var brush = new SolidBrush(Look.Mix(Look.Dark, isClose ? Color.FromArgb(200, 40, 40) : Look.Line, light.Value))) using (var glass = new SolidBrush(Look.Fade(brush.Color, .55f + light.Value * .4f))) g.FillPath(glass, path);
		using (var pen = new Pen(Look.Light, 1.6f * s) { StartCap = LineCap.Round, EndCap = LineCap.Round })
		{
			if (isClose) { g.DrawLine(pen, x - a, y - a, x + a, y + a); g.DrawLine(pen, x - a, y + a, x + a, y - a); }
			else g.DrawLine(pen, x - a, y + a * .6f, x + a, y + a * .6f);
		}
	}
}

/// <summary>A switch with its name and an explanation at the left.</summary>
class Toggle : CheckBox
{
	readonly Light light;
	public string Note { get { return AccessibleDescription; } set { AccessibleDescription = value; Invalidate(); } }
	public Toggle() { AutoSize = false; SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Opaque, true); light = new Light(this); Cursor = Cursors.Hand; }

	protected override void OnPaint(PaintEventArgs e)
	{
		var g = e.Graphics;
		Look.Behind(this, g);
		float s = Look.Scale, width = 46 * s, height = 22 * s, y = (Height - height) / 2;
		if (light.Value > 0 && Enabled) using (var brush = new SolidBrush(Look.Fade(Look.Line, light.Value * .16f))) using (var path = Look.Round(new RectangleF(0, 0, Width, Height), 5 * s)) g.FillPath(brush, path);
		using (var font = Look.Font(16)) Look.Words(g, Text, font, Enabled ? Look.Mix(Look.Light, Color.White, light.Value) : Look.Fade(Look.Pale, .6f), new RectangleF(10 * s, 5 * s, Width - width - 30 * s, 22 * s));
		using (var font = Look.Font(13)) Look.Words(g, Note, font, Look.Fade(Look.Pale, Enabled ? 1 : .6f), new RectangleF(10 * s, 28 * s, Width - width - 30 * s, 18 * s));

		var r = new RectangleF(Width - width - 10 * s, y, width, height);
		var color = !Enabled ? Look.Mix(Look.Dark, Look.Pale, .5f) : Checked ? Look.Green : Look.Mix(Look.Dark, Look.Pale, .75f);
		using (var path = Look.Round(r, height / 2 - .5f))
		{
			using (var brush = new SolidBrush(Look.Mix(Look.Dark, color, Checked ? .30f : .08f))) g.FillPath(brush, path);
			using (var pen = new Pen(color, 1.6f * s)) g.DrawPath(pen, path);
		}
		float knob = height - 9 * s, left = Checked ? r.Right - knob - 4.5f * s : r.X + 4.5f * s;
		if (Checked && Enabled) using (var glow = new SolidBrush(Look.Fade(color, .25f))) g.FillEllipse(glow, left - 3 * s, y + 1.5f * s, knob + 6 * s, knob + 6 * s);
		using (var brush = new SolidBrush(color)) g.FillEllipse(brush, left, y + 4.5f * s, knob, knob);
		if (Focused && ShowFocusCues) using (var pen = new Pen(Look.Fade(Look.Cyan, .7f), Math.Max(1, s))) using (var path = Look.Round(new RectangleF(s, s, Width - 2 * s, Height - 2 * s), 5 * s)) g.DrawPath(pen, path);
	}
}

/// <summary>A few choices side by side.</summary>
class Segments : Control
{
	string[] items = new string[0];
	int index, over = -1;
	public event EventHandler SelectedIndexChanged;

	public Segments()
	{
		SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Opaque | ControlStyles.Selectable, true);
		TabStop = true; AccessibleRole = AccessibleRole.PageTabList; Cursor = Cursors.Hand;
	}

	public string[] Items { get { return items; } }
	public override string Text { get { return index >= 0 && index < items.Length ? items[index] : ""; } set { } }

	/// <summary>Doesn't report a change.</summary>
	public void Fill(IEnumerable<string> names, int chosen) { items = names.ToArray(); index = chosen; AccessibleDescription = Text; Invalidate(); }

	public int SelectedIndex
	{
		get { return index; }
		set
		{
			if (value == index || value < 0 || value >= items.Length) return;
			index = value; AccessibleDescription = Text; Invalidate();
			AccessibilityNotifyClients(AccessibleEvents.DescriptionChange, -1);
			if (SelectedIndexChanged != null) SelectedIndexChanged(this, EventArgs.Empty);
		}
	}

	int At(int x) { return items.Length == 0 ? -1 : Math.Max(0, Math.Min(items.Length - 1, x * items.Length / Math.Max(1, Width))); }
	protected override void OnMouseDown(MouseEventArgs e) { base.OnMouseDown(e); if (e.Button == MouseButtons.Left) { Focus(); SelectedIndex = At(e.X); } }
	protected override void OnMouseMove(MouseEventArgs e) { base.OnMouseMove(e); if (over != At(e.X)) { over = At(e.X); Invalidate(); } }
	protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); over = -1; Invalidate(); }
	protected override void OnGotFocus(EventArgs e) { base.OnGotFocus(e); Invalidate(); }
	protected override void OnLostFocus(EventArgs e) { base.OnLostFocus(e); Invalidate(); }
	protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); Invalidate(); }
	protected override bool IsInputKey(Keys key) { return key == Keys.Left || key == Keys.Right || base.IsInputKey(key); }
	protected override void OnKeyDown(KeyEventArgs e) { base.OnKeyDown(e); if (e.KeyCode == Keys.Left) SelectedIndex--; else if (e.KeyCode == Keys.Right) SelectedIndex++; }

	protected override void OnPaint(PaintEventArgs e)
	{
		var g = e.Graphics;
		Look.Behind(this, g);
		float s = Look.Scale;
		var r = new RectangleF(s, s, Width - 2 * s, Height - 2 * s);
		using (var path = Look.Round(r, 6 * s))
		{
			using (var brush = new SolidBrush(Look.Fade(Look.Dark, .72f))) g.FillPath(brush, path);
			using (var pen = new Pen(Look.Fade(Look.Line, Enabled ? .9f : .4f), Math.Max(1, s))) g.DrawPath(pen, path);
		}
		using (var font = Look.Font(15))
			for (int i = 0; i < items.Length; i++)
			{
				var part = new RectangleF(r.X + r.Width * i / items.Length, r.Y, r.Width / items.Length, r.Height);
				bool isChosen = i == index;
				if (isChosen && Enabled) Look.Display(g, RectangleF.Inflate(part, -2 * s, -2 * s), .25f, Look.Green);
				Look.Words(g, items[i], font, !Enabled ? Look.Fade(Look.Pale, .6f) : isChosen ? Look.Green : i == over ? Color.White : Look.Cyan, part, StringAlignment.Center);
			}
		if (Focused && ShowFocusCues) using (var pen = new Pen(Look.Cyan, Math.Max(1, s))) using (var path = Look.Round(r, 6 * s)) g.DrawPath(pen, path);
	}
}

/// <summary>A list that opens downwards.</summary>
class DropList : ComboBox
{
	[StructLayout(LayoutKind.Sequential)] struct Info { public int Size; public int ItemLeft, ItemTop, ItemRight, ItemBottom, ButtonLeft, ButtonTop, ButtonRight, ButtonBottom; public int State; public IntPtr Combo, Edit, List; }
	[DllImport("user32.dll")] static extern bool GetComboBoxInfo(IntPtr window, ref Info info);
	[DllImport("uxtheme.dll", CharSet = CharSet.Unicode)] static extern int SetWindowTheme(IntPtr window, string app, string list);

	readonly Light light;
	public DropList()
	{
		DropDownStyle = ComboBoxStyle.DropDownList; DrawMode = DrawMode.OwnerDrawFixed; FlatStyle = FlatStyle.Flat; MaxDropDownItems = 14; IntegralHeight = true;
		BackColor = Color.FromArgb(6, 30, 42); ForeColor = Look.Cyan; Cursor = Cursors.Hand;
		SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Opaque, true);
		light = new Light(this);
	}

	protected override void OnHandleCreated(EventArgs e)
	{
		base.OnHandleCreated(e);
		var info = new Info(); info.Size = Marshal.SizeOf(info);
		if (GetComboBoxInfo(Handle, ref info)) SetWindowTheme(info.List, "DarkMode_Explorer", null);	// A dark scroll bar where Windows has one
	}

	protected override void OnDrawItem(DrawItemEventArgs e)
	{
		if (e.Index < 0) return;
		bool isOver = (e.State & DrawItemState.Selected) != 0;
		Look.Prepare(e.Graphics);
		using (var brush = new SolidBrush(isOver ? Color.FromArgb(10, 84, 104) : BackColor)) e.Graphics.FillRectangle(brush, e.Bounds);
		using (var font = Look.Font(15)) Look.Words(e.Graphics, Items[e.Index].ToString(), font, e.Index == SelectedIndex ? Look.Green : isOver ? Color.White : Look.Cyan, RectangleF.FromLTRB(e.Bounds.Left + 12 * Look.Scale, e.Bounds.Top, e.Bounds.Right, e.Bounds.Bottom));
	}

	protected override void OnPaint(PaintEventArgs e)
	{
		var g = e.Graphics;
		Look.Behind(this, g);
		float s = Look.Scale, a = 4.5f * s, x = Width - 20 * s, y = Height / 2f;
		var r = new RectangleF(s, s, Width - 2 * s, Height - 2 * s);
		using (var path = Look.Round(r, 6 * s))
		{
			using (var brush = new SolidBrush(Look.Fade(Look.Mix(Look.Dark, Look.Line, light.Value * .25f), .72f))) g.FillPath(brush, path);
			using (var pen = new Pen(Focused && ShowFocusCues ? Look.Cyan : Look.Fade(Look.Line, Enabled ? .9f : .4f), Math.Max(1, s))) g.DrawPath(pen, path);
		}
		var color = Enabled ? Look.Green : Look.Fade(Look.Pale, .6f);
		using (var font = Look.Font(15)) Look.Words(g, Text, font, color, new RectangleF(13 * s, 0, Width - 48 * s, Height));
		using (var pen = new Pen(color, 2 * s) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round }) g.DrawLines(pen, new[] { new PointF(x - a, y - a / 2), new PointF(x, y + a / 2), new PointF(x + a, y - a / 2) });
	}
}

/// <summary>A text on the picture.</summary>
class Caption : Label
{
	public float Points = 14;
	public Color Color = Look.Cyan;
	public StringAlignment Across = StringAlignment.Near;
	public bool CanWrap;
	public Caption() { AutoSize = false; SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Opaque, true); }
	protected override void OnPaint(PaintEventArgs e) { Look.Behind(this, e.Graphics); using (var font = Look.Font(Points)) Look.Words(e.Graphics, Text, font, Enabled ? Color : Look.Fade(Look.Pale, .6f), ClientRectangle, Across, CanWrap); }
	protected override void WndProc(ref Message m) { if (m.Msg == 0x84) m.Result = (IntPtr)(-1); else base.WndProc(ref m); }	// The window can be dragged by its texts too
}

/// <summary>Two pages in one window: the title of the game with the button to play, and the settings.</summary>
class MainWindow : Form
{
	const int PlannedWidth = 1120, PlannedHeight = 730, PictureHeight = 630;
	[DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value, int size);

	readonly Game game;
	readonly Settings settings;
	readonly List<string> languages;
	readonly List<Control> startPage = new List<Control>(), settingsPage = new List<Control>();
	readonly CornerButton minimize = new CornerButton(false), close = new CornerButton(true);
	readonly Segments windowLanguage = new Segments();
	readonly PlateButton start, open, exit, cancel, save, play, update;
	Version newer;
	readonly Caption summary, version, graphicsLabel, sizeLabel, scaleLabel, hint, languageLabel;
	readonly Segments graphics, scaleList, languageList;
	readonly DropList sizeList;
	readonly Toggle wide, motion, wideMenus, smooth, fog, skipVideos;
	Sizes sizes;
	string language;
	List<int> scales = new List<int> { 100 };
	int scale;	// The wanted one stays while a resolution without room for it is shown
	bool isFilling, isSettings;

	/// <summary>Whether the game should start now.</summary>
	public bool WantsToPlay { get; private set; }

	/// <summary>All that lies behind the controls.</summary>
	public Bitmap Backdrop { get; private set; }

	public MainWindow(Game game, Settings settings, Sizes sizes)
	{
		this.game = game; this.settings = settings; this.sizes = sizes;
		languages = game.Languages;

		// About as large on every screen, and never larger than it
		var room = Screen.PrimaryScreen.WorkingArea;
		float dpi; using (var g = CreateGraphics()) dpi = g.DpiX / 96;
		Look.Scale = Math.Min(Math.Max(dpi, room.Height * .62f / PlannedHeight), Math.Min(room.Width * .96f / PlannedWidth, room.Height * .96f / PlannedHeight));

		AutoScaleMode = AutoScaleMode.None; FormBorderStyle = FormBorderStyle.None; StartPosition = FormStartPosition.CenterScreen; KeyPreview = true; DoubleBuffered = true;
		ClientSize = new Size(Look.Size(PlannedWidth), Look.Size(PlannedHeight)); BackColor = Look.Dark;
		Icon = Icon.ExtractAssociatedIcon(Assembly.GetExecutingAssembly().Location);

		// The buttons lie below the picture on both pages
		start = Put(new PlateButton { IsMain = true }, startPage, 400, 640, 320, 66); open = Put(new PlateButton(), startPage, 160, 646, 220, 54); exit = Put(new PlateButton(), startPage, 740, 646, 220, 54);
		summary = Put(new Caption { Points = 13, Color = Look.Pale, Across = StringAlignment.Center }, startPage, 160, 707, 800, 18);
		version = Put(new Caption { Points = 13, Color = Look.Pale, Across = StringAlignment.Far }, startPage, 960, 707, 144, 18);
		cancel = Put(new PlateButton(), settingsPage, 40, 648, 220, 54); save = Put(new PlateButton(), settingsPage, 600, 648, 220, 54); play = Put(new PlateButton { IsMain = true }, settingsPage, 840, 642, 240, 66);

		update = Put(new PlateButton(), startPage, 400, 14, 320, 50);

		// The picture
		const int left = 60, right = 580, width = 460;
		graphicsLabel = Put(new Caption(), settingsPage, left, 132, width, 20); graphics = Put(new Segments(), settingsPage, left, 156, width, 38);
		wide = PutToggle(left, 210);
		sizeLabel = Put(new Caption(), settingsPage, left, 278, width, 20); sizeList = new DropList { ItemHeight = Look.Size(32) }; Put(sizeList, settingsPage, left, 302, width, 38);
		scaleLabel = Put(new Caption(), settingsPage, left, 362, width, 20); scaleList = Put(new Segments(), settingsPage, left, 386, width, 38);
		hint = Put(new Caption { Points = 13, Color = Look.Pale, CanWrap = true }, settingsPage, left, 444, width, 72);

		// The game
		languageLabel = Put(new Caption(), settingsPage, right, 132, width, 20); languageList = Put(new Segments(), settingsPage, right, 156, width, 38);
		motion = PutToggle(right, 210); wideMenus = PutToggle(right, 272); smooth = PutToggle(right, 334); fog = PutToggle(right, 396); skipVideos = PutToggle(right, 458);

		Put(windowLanguage, null, 16, 14, 92, 30); Put(minimize, null, 1032, 14, 34, 30); Put(close, null, 1072, 14, 34, 30);
		windowLanguage.Fill(new[] { "RU", "EN" }, Texts.Language == "ru" ? 0 : 1);

		windowLanguage.SelectedIndexChanged += delegate { Texts.Language = windowLanguage.SelectedIndex == 0 ? "ru" : "en"; ShowTexts(); };
		minimize.Click += delegate { WindowState = FormWindowState.Minimized; };
		close.Click += delegate { Close(); }; exit.Click += delegate { Close(); };
		open.Click += delegate { ShowPage(true); };
		cancel.Click += delegate { LoadValues(); ShowPage(false); };
		save.Click += delegate { if (Save(false)) { LoadValues(); ShowPage(false); } };
		start.Click += delegate { StartGame(); };
		update.Click += delegate { StartUpdate(); };
		play.Click += delegate { StartGame(); };
		sizeList.SelectedIndexChanged += delegate { if (!isFilling) ShowScales(); };
		scaleList.SelectedIndexChanged += delegate { scale = scales[scaleList.SelectedIndex]; };
		wide.CheckedChanged += delegate { ShowScales(); };
		graphics.SelectedIndexChanged += delegate { fog.Enabled = graphics.SelectedIndex == 1; };

		LoadValues();
		ShowPage(false);
	}

	T Put<T>(T control, List<Control> page, float x, float y, float width, float height) where T : Control
	{
		control.Bounds = Look.Area(x, y, width, height);
		if (page != null) page.Add(control);
		Controls.Add(control);
		return control;
	}

	Toggle PutToggle(float x, float y) { return Put(new Toggle(), settingsPage, x - 10, y, 480, 52); }

	// --- The window itself

	protected override CreateParams CreateParams { get { var p = base.CreateParams; p.Style |= 0xA0000; p.ClassStyle |= 0x20000; return p; } }	// Minimizes from the taskbar, has a shadow
	protected override void OnHandleCreated(EventArgs e)
	{
		base.OnHandleCreated(e);
		int round = 2;
		try { DwmSetWindowAttribute(Handle, 33, ref round, 4); }	// Round corners, only Windows 11 knows them
		catch (DllNotFoundException) { }
	}
	protected override void WndProc(ref Message m)
	{
		base.WndProc(ref m);
		if (m.Msg == 0x84 && (int)m.Result == 1) m.Result = (IntPtr)2;	// Can be dragged anywhere outside its controls
	}
	protected override bool ProcessCmdKey(ref Message m, Keys key)
	{
		if (key != Keys.Escape || sizeList.DroppedDown) return base.ProcessCmdKey(ref m, key);
		if (isSettings) cancel.PerformClick(); else Close();
		return true;
	}
	protected override void OnPaintBackground(PaintEventArgs e) { e.Graphics.DrawImageUnscaled(Backdrop, 0, 0); }
	protected override void Dispose(bool isDisposing) { base.Dispose(isDisposing); if (isDisposing && Backdrop != null) Backdrop.Dispose(); }

	// --- Its picture

	/// <summary>The first of the pictures that is there, or null.</summary>
	Image PictureOf(params string[] names)
	{
		foreach (var file in names.Select(name => Path.Combine(game.Folder, @"hd\launcher", name + ".jpg")).Where(File.Exists))
			try { return Image.FromStream(new MemoryStream(File.ReadAllBytes(file))); }
			catch (IOException) { }
			catch (UnauthorizedAccessException) { }
			catch (ArgumentException) { }	// Not a picture
		return null;
	}

	void DrawBackdrop()
	{
		var old = Backdrop;
		Backdrop = new Bitmap(ClientSize.Width, ClientSize.Height, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
		using (var g = Graphics.FromImage(Backdrop))
		using (var picture = isSettings ? PictureOf("cockpit") : PictureOf("title-" + Texts.Language, "title-en"))
		{
			float s = Look.Scale;
			Look.Prepare(g);
			g.InterpolationMode = InterpolationMode.HighQualityBicubic;
			var all = new RectangleF(0, 0, ClientSize.Width, ClientSize.Height); var top = new RectangleF(0, 0, all.Width, PictureHeight * s);
			if (picture != null) g.DrawImage(picture, top);
			else
			{
				using (var water = new LinearGradientBrush(RectangleF.Inflate(top, 1, 1), Color.FromArgb(58, 112, 148), Color.FromArgb(6, 16, 32), 90f)) g.FillRectangle(water, top);
				if (!isSettings) Look.Capitals(g, "Submarine Titans", 76, 8, Color.FromArgb(132, 212, 250), new RectangleF(0, 200 * s, all.Width, 160 * s));
			}

			// Darker at the top and into the buttons
			var shade = new RectangleF(0, 0, all.Width, 70 * s);
			using (var brush = new LinearGradientBrush(RectangleF.Inflate(shade, 1, 1), Look.Fade(Look.Dark, .55f), Look.Fade(Look.Dark, 0), 90f)) g.FillRectangle(brush, shade);
			var console = new RectangleF(0, PictureHeight * s, all.Width, all.Height - PictureHeight * s);
			using (var brush = new LinearGradientBrush(RectangleF.Inflate(console, 1, 1), Color.FromArgb(24, 40, 48), Color.FromArgb(6, 12, 16), 90f)) g.FillRectangle(brush, console);
			using (var pen = new Pen(Look.Fade(Look.Line, .8f), Math.Max(1, s))) g.DrawLine(pen, 0, console.Y, all.Width, console.Y);

			if (isSettings)
			{
				using (var brush = new SolidBrush(Look.Fade(Look.Dark, .35f))) g.FillRectangle(brush, top);
				var plate = Look.Area(370, 12, 380, 44);
				Look.Display(g, plate, 0, Look.Green);
				Look.Capitals(g, Texts.T("Settings"), 21, 4, Look.Green, plate);
				DrawPanel(g, 40, 500, Texts.T("Picture")); DrawPanel(g, 560, 500, Texts.T("GameGroup"));
			}
			using (var pen = new Pen(Look.Fade(Look.Line, .55f), Math.Max(1, s))) g.DrawRectangle(pen, s / 2, s / 2, all.Width - s, all.Height - s);
		}
		if (old != null) old.Dispose();
	}

	/// <summary>Blue glass like that behind the game's lists.</summary>
	static void DrawPanel(Graphics g, float x, float width, string title)
	{
		var r = Look.Area(x, 76, width, 456);
		using (var path = Look.Cut(r, 10 * Look.Scale))
		{
			using (var glass = new LinearGradientBrush(RectangleF.Inflate(r, 1, 1), Color.FromArgb(214, 4, 58, 80), Color.FromArgb(222, 3, 30, 46), 90f)) g.FillPath(glass, path);
			using (var pen = new Pen(Look.Line, Math.Max(1, Look.Scale))) g.DrawPath(pen, path);
		}
		Look.Capitals(g, title, 15, 3, Color.White, Look.Area(x + 20, 86, width - 40, 30), true);
		using (var pen = new Pen(Look.Fade(Look.Line, .6f), Math.Max(1, Look.Scale))) g.DrawLine(pen, r.X + 20 * Look.Scale, 120 * Look.Scale, r.Right - 20 * Look.Scale, 120 * Look.Scale);
	}

	// --- What it shows

	void ShowPage(bool toSettings)
	{
		isSettings = toSettings;
		SuspendLayout();
		foreach (var control in startPage) control.Visible = !isSettings;
		foreach (var control in settingsPage) control.Visible = isSettings;
		update.Visible = !isSettings && newer != null;
		AcceptButton = isSettings ? play : start;
		ShowTexts();
		ResumeLayout();
		ActiveControl = isSettings ? (Control)graphics : start;
	}

	/// <summary>Takes everything from the settings of the game.</summary>
	void LoadValues()
	{
		sizes = new Sizes(sizes.Screen, settings);
		language = game.Language;
		scale = Math.Max(100, settings.Number("InterfaceScale"));
		graphics.Fill(new string[2], game.HasHd && settings.Is("HdSprites") ? 1 : 0); graphics.Enabled = game.HasHd;
		languageList.Fill(new string[2], languages.Count > 0 ? languages.IndexOf(language) : 0); languageList.Enabled = languages.Count > 0;
		wide.Checked = sizes.List.Count > 0 && settings.Is("NativeResolution"); wide.Enabled = sizes.List.Count > 0;
		motion.Checked = settings.Is("SmoothMotion");
		wideMenus.Checked = settings.Is("WideMenus", true);
		smooth.Checked = settings.Is("RetroShader");
		fog.Checked = settings.Is("SmoothFog", true); fog.Enabled = graphics.SelectedIndex == 1;
		skipVideos.Checked = settings.Is("SkipVideos");
		sizeList.Items.Clear();	// Chooses the one in use again
		ShowTexts();
	}

	void ShowTexts()
	{
		Text = Texts.T("Title");
		start.Text = play.Text = Texts.T("Play"); open.Text = Texts.T("Settings"); exit.Text = Texts.T("Exit"); cancel.Text = Texts.T("Cancel"); save.Text = Texts.T("Save");
		if (newer != null) update.Text = Texts.T("Update", newer);
		minimize.AccessibleName = Texts.T("Minimize"); close.AccessibleName = Texts.T("Exit"); windowLanguage.AccessibleName = Texts.T("LanguageOfWindow");
		var number = Assembly.GetExecutingAssembly().GetName().Version;
		version.Text = Texts.T("Version", number.ToString(3));

		graphicsLabel.Text = graphics.AccessibleName = Texts.T("Graphics");
		graphics.Fill(game.HasHd ? new[] { Texts.T("Old"), Texts.T("New") } : new[] { Texts.T("OldOnly") }, graphics.SelectedIndex);
		sizeLabel.Text = sizeList.AccessibleName = Texts.T("Size", Sizes.NameOf(sizes.Screen.Width, sizes.Screen.Height));
		if (sizes.List.Count > 0)
		{
			int index = sizeList.Items.Count > 0 ? sizeList.SelectedIndex : sizes.List.IndexOf(sizes.Current);
			isFilling = true;
			sizeList.Items.Clear(); sizeList.Items.AddRange(sizes.List.Select(sizes.NameOf).ToArray<object>()); sizeList.SelectedIndex = index;
			isFilling = false;
		}
		scaleLabel.Text = scaleList.AccessibleName = Texts.T("Panel");
		languageLabel.Text = languageList.AccessibleName = Texts.T("LanguageOfGame");
		languageList.Fill(languages.Count > 0 ? languages.Select(l => Game.LanguageNames[l]) : new[] { Texts.T("NoRussian") }, languageList.SelectedIndex);
		foreach (var t in new[] { Tuple.Create(wide, "Wide"), Tuple.Create(motion, "Motion"), Tuple.Create(wideMenus, "WideMenus"), Tuple.Create(smooth, "Smooth"), Tuple.Create(fog, "Fog"), Tuple.Create(skipVideos, "SkipVideos") }) { t.Item1.Text = Texts.T(t.Item2); t.Item1.Note = Texts.T(t.Item2 + "Note"); }
		ShowScales();

		summary.Text = string.Join("   ·   ", new[] {
			Texts.T(game.HasHd && graphics.SelectedIndex == 1 ? "SummaryNew" : "SummaryOld"),
			!wide.Checked ? Texts.T("SummaryOwn") : sizes.List[sizeList.SelectedIndex].Width == 0 ? Sizes.NameOf(sizes.Screen.Width, sizes.Screen.Height) : Sizes.NameOf(sizes.List[sizeList.SelectedIndex].Width, sizes.List[sizeList.SelectedIndex].Height),
			Texts.T("SummaryScale", wide.Checked ? scales[scaleList.SelectedIndex] : 100), languageList.Text });
		DrawBackdrop();
		Invalidate(true);
	}

	void ShowScales()
	{
		scales = sizes.List.Count > 0 && sizeList.SelectedIndex >= 0 ? sizes.PanelsOf(sizes.List[sizeList.SelectedIndex]) : new List<int> { 100 };
		scaleList.Fill(scales.Select(p => Sizes.PanelName(p, scales.Last())), scales.Count(p => p <= scale) - 1);
		scaleList.Enabled = wide.Checked && scales.Last() > 100;
		scaleLabel.Enabled = sizeLabel.Enabled = sizeList.Enabled = wide.Checked;
		hint.Text = Texts.T(wide.Checked ? "Hint" : "HintNarrow");
	}

	// --- New versions

	protected override void OnShown(EventArgs e)
	{
		base.OnShown(e);
		if (settings.Is("CheckUpdates", true)) ThreadPool.QueueUserWorkItem(delegate { var latest = Updates.Latest(); try { BeginInvoke(new Action(() => ShowNewer(latest))); } catch (InvalidOperationException) { } });	// Closed meanwhile
	}

	void ShowNewer(Version latest)
	{
		if (latest == null || latest <= Updates.Own) return;
		newer = latest; update.Text = Texts.T("Update", newer); update.Visible = !isSettings;
	}

	/// <summary>The installer in the game folder shows what is new and, if the player agrees, does the update. It closes this window then.</summary>
	void StartUpdate()
	{
		string setup = Path.Combine(game.Folder, @"remaster\Uninstall.exe");
		try { Process.Start(File.Exists(setup) ? new ProcessStartInfo(setup, "--update \"" + game.Folder.TrimEnd('\\') + "\"") { UseShellExecute = false } : new ProcessStartInfo(Updates.Page) { UseShellExecute = true }); }
		catch (Win32Exception e) { Program.Show("NoUpdate", e.Message); }
	}

	// --- Saving and starting

	void StartGame()
	{
		if (!Save(true)) return;
		WantsToPlay = true;
		Close();
	}

	/// <summary>Returns whether all is saved and, if wanted, the game can start.</summary>
	bool Save(bool toPlay)
	{
		settings["SettingsLanguage"] = Texts.Language;
		settings.Set("NativeResolution", wide.Checked);
		settings.Set("RetroShader", smooth.Checked);
		settings.Set("SmoothFog", fog.Checked);
		settings.Set("HdSprites", graphics.SelectedIndex == 1);
		settings.Set("SkipVideos", skipVideos.Checked);
		settings.Set("SmoothMotion", motion.Checked);
		settings.Set("WideMenus", wideMenus.Checked);
		if (wide.Checked)
		{
			var size = sizes.List[sizeList.SelectedIndex];
			settings["Width"] = size.Width.ToString(CultureInfo.InvariantCulture);
			settings["Height"] = size.Height.ToString(CultureInfo.InvariantCulture);
			settings["InterfaceScale"] = scales[scaleList.SelectedIndex].ToString(CultureInfo.InvariantCulture);
		}
		try { settings.Save(); }
		catch (IOException e) { Program.Show("NotSaved", e.Message); return false; }
		catch (UnauthorizedAccessException e) { Program.Show("NotSaved", e.Message); return false; }

		bool isRunning = Game.IsRunning;
		string chosen = languages.Count > 0 && languageList.SelectedIndex >= 0 ? languages[languageList.SelectedIndex] : language;
		if (chosen != language)
		{
			if (isRunning) { Program.Show("CloseGame"); return false; }
			Cursor = Cursors.WaitCursor;
			try { game.Language = chosen; }
			catch (IOException e) { Program.Show("HalfLanguage", e.Message); return false; }
			catch (UnauthorizedAccessException e) { Program.Show("HalfLanguage", e.Message); return false; }
			finally { Cursor = Cursors.Default; }
		}
		if (toPlay && isRunning) { Program.Show("IsRunningSaved"); return false; }
		return true;
	}
}

static class Program
{
	public static void Show(string text, params object[] values) { MessageBox.Show(Texts.T(text, values), "Submarine Titans"); }

	[STAThread]
	static int Main(string[] args)
	{
		Application.EnableVisualStyles();
		Application.SetCompatibleTextRenderingDefault(false);
		var game = new Game(Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location));
		Settings settings = null;
		string problem = null;
		try { settings = new Settings(game.SettingsFile); }
		catch (IOException e) { problem = e.Message; }
		catch (UnauthorizedAccessException e) { problem = e.Message; }

		// What was chosen last time, otherwise the language of the game, otherwise the one of Windows
		string chosen = settings == null ? "" : settings["SettingsLanguage"], used = game.Language;
		Texts.Language = Game.LanguageNames.ContainsKey(chosen) ? chosen : used ?? (CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "ru" ? "ru" : "en");
		if (settings == null) { Show("NoSettings", problem); return 1; }

		if (!args.Contains("--play"))
		{
			var sizes = new Sizes(Screen.PrimaryScreen.Bounds.Size, settings);
			if (args.Contains("--check")) { Check(game, settings, sizes); return 0; }
			using (var window = new MainWindow(game, settings, sizes))
			{
				Application.Run(window);
				if (!window.WantsToPlay) return 0;
			}
		}

		try
		{
			if (game.Play()) return 0;
			Show("IsRunning");
		}
		catch (Win32Exception e) { Show("NotStarted", e.Message); }
		catch (IOException e) { Show("NotStarted", e.Message); }
		catch (UnauthorizedAccessException e) { Show("NotStarted", e.Message); }
		return 1;
	}

	static void Check(Game game, Settings settings, Sizes sizes)
	{
		var output = new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false)) { AutoFlush = true, NewLine = "\n" };
		output.WriteLine("language " + game.Language + " of " + string.Join(" ", game.Languages) + ", window " + Texts.Language + ", hd=" + settings.Is("HdSprites") + " installed=" + game.HasHd
			+ ", wide=" + settings.Is("NativeResolution") + ", menus=" + settings.Is("WideMenus", true) + ", panel " + Math.Max(100, settings.Number("InterfaceScale")));
		foreach (var size in sizes.List) output.WriteLine((size == sizes.Current ? "> " : "  ") + sizes.NameOf(size) + " | " + string.Join(" ", sizes.PanelsOf(size)));
	}
}
