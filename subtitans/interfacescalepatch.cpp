#include "subtitans.h"
#include "surface.h"
#include "spriteframe.h"
#include "interfacescalepatch.h"

#include <cstdio>

namespace InterfaceScale {
	typedef int(__stdcall* ShowPictureFunction)(uint8_t* screen, int isFull);
	typedef void(__cdecl* DrawFrameFunction)();
	typedef int(__stdcall* DrawOwnFunction)(uint8_t* display, int32_t depth, int32_t frame, int32_t x, int32_t y, int32_t width, int32_t height, void* user);
	typedef int(__stdcall* SetClipFunction)(uint8_t* display, int32_t x, int32_t y, int32_t width, int32_t height, int32_t* previous);
	typedef int(__stdcall* DrawSpriteFunction)(uint8_t* destination, int32_t pitch, const Sprites::Frame* frame, int32_t x, int32_t y, int32_t width, int32_t height,
		const uint8_t* table, const uint8_t* mask, int32_t maskPitch, int32_t maskX, int32_t maskY);

	typedef int(__stdcall* PlacePictureFunction)(uint8_t* screen, uint32_t index, int32_t frame, int32_t x, int32_t y);

	static ShowPictureFunction ShowPicture = nullptr;
	static DrawFrameFunction DrawFrame = nullptr;
	static SetClipFunction SetClip = nullptr;
	static DrawSpriteFunction DrawSprite = nullptr;
	static PlacePictureFunction PlacePicture = nullptr;
	static uint32_t DrawTooltip = 0;
	static uint32_t DrawMessage = 0;
	static uint32_t DrawWindow = 0;

	// Memory of the game
	static uint8_t* const* ScenePointer = nullptr;
	static uint8_t* const* ScreenPointer = nullptr;
	static uint8_t* const* CurrentScreen = nullptr; // While its picture is put together
	static const int32_t* ViewState = nullptr; // 0: there's no map
	static uint8_t* const* CurrentPicture = nullptr;
	static const Sprites::Frame* const* CurrentFrame = nullptr;

	// Screen object of the game
	constexpr uint32_t ScreenDisplay = 0x00;
	constexpr uint32_t ScreenWidth = 0x0C;
	constexpr uint32_t ScreenHeight = 0x10;
	constexpr uint32_t ScreenAreas = 0x14; // Rectangles with left, top, right and bottom
	constexpr uint32_t ScreenOrigins = 0x11C;
	constexpr uint32_t ScreenPictureCount = 0x1A0;
	constexpr uint32_t ScreenOrder = 0x1AC; // Pictures from front to back
	constexpr uint32_t ScreenPictures = 0x1B0;
	constexpr uint32_t MousePointer = 0;
	constexpr uint32_t DisplaySurface = 0x40; // Where the pictures with a function of their own draw

	// Pictures
	constexpr uint32_t PictureFlags = 0x00;
	constexpr uint32_t PicturePosition = 0x18;
	constexpr uint32_t PictureRectangle = 0x28; // x, y, width and height
	constexpr uint32_t PictureArea = 0x50;
	constexpr uint32_t PictureColors = 0xB0;
	constexpr uint32_t PictureMask = 0xB8;
	constexpr uint32_t PictureFunction = 0xCC;
	constexpr uint32_t IsShown = 0x20;
	constexpr uint32_t HasTable = 0x3000;
	constexpr uint32_t HasFunction = 0x4000;
	constexpr uint32_t HasSprite = 0x8000000;

	// The panel. Two windows of the briefing belong to it: one with the speaker slides out from behind the panel, one with a text is above it
	constexpr uint32_t PanelTop = 0x94;
	constexpr uint32_t PanelTextPosition = 0xFC;
	constexpr uint32_t PanelTextHeight = 0x108;
	constexpr uint32_t PanelSpeakerPosition = 0x10C;
	constexpr uint32_t PanelTextPicture = 0x178; // Its number on the screen
	constexpr uint32_t PanelSpeakerPicture = 0x17C;

	// The frame around the map, see RedesignFrame. Everything else of it is a pattern that can be cut anywhere
	constexpr int32_t TopHeight = 30;
	constexpr int32_t TopRightWidth = 406;
	constexpr int32_t LeftWidth = 12;
	constexpr int32_t LeftBottomHeight = 42;
	constexpr int32_t RightWidth = 28;
	constexpr int32_t RightBottomHeight = 204;
	constexpr int32_t BottomHeight = 32;
	constexpr int32_t BottomRightWidth = 133;
	constexpr uint32_t MapArea = 3; // The area of the panel and the windows, which are cut off at the frame

	constexpr int32_t SmallestWidth = 1280; // What the interface needs
	constexpr int32_t SmallestHeight = 720;

	// Places of the loose pictures
	constexpr RECT PointerPlace = { 0, 0, 160, 160 };
	constexpr RECT TooltipPlace = { 160, 0, LooseWidth, 160 };
	constexpr int32_t MessagesTop = 160;
	constexpr int32_t MessageHeight = 20;
	constexpr int32_t MessageCount = 16;
	constexpr int32_t TextTop = MessagesTop + MessageCount * MessageHeight;
	constexpr int32_t WindowsTop = TextTop + 88;
	constexpr RECT TextPlace = { 0, TextTop, LooseWidth, WindowsTop };
	constexpr RECT WindowPlaces[] = { // From the smallest to the largest one
		{ 0, WindowsTop + 400, 760, LooseHeight },
		{ 872, WindowsTop + 220, 1189, WindowsTop + 400 },
		{ 500, WindowsTop + 220, 872, WindowsTop + 400 },
		{ 964, WindowsTop, LooseWidth, WindowsTop + 220 },
		{ 500, WindowsTop, 964, WindowsTop + 220 },
		{ 0, WindowsTop, 500, WindowsTop + 400 },
	};
	constexpr int32_t WindowCount = sizeof(WindowPlaces) / sizeof(WindowPlaces[0]);
	constexpr uint8_t PointerTransparent = 0xFF;
	constexpr uint8_t MessageTransparent = 0x89;
	constexpr uint8_t TextTransparent = 0xFF;
	constexpr uint8_t WindowTransparent = 0xFF;
	constexpr int32_t LargestPointerOffset = 80;

	static float RequestedScale = 1.f;
	static bool IsEnabled = false;
	static bool IsAllowed = false;
	static FILE* LogFile = nullptr;

	std::mutex Mutex;
	static Layout Shown = {}; // Belongs to the primary surface, only changes while the mutex is locked
	static Surface* Loose = nullptr;

	struct LoosePicture {
		const uint8_t* Picture; // nullptr: not drawn
		RECT Source;
	};
	static LoosePicture Pointer = {};
	static LoosePicture Tooltip = {};
	static LoosePicture Messages[MessageCount] = {};
	static LoosePicture Text = {}; // Of the briefing
	static LoosePicture Windows[WindowCount] = {}; // They aren't rectangular, the map is seen beside their buttons

	// What PlaceBriefing has moved
	static const uint8_t* BriefingSpeaker = nullptr;
	static const uint8_t* BriefingText = nullptr;

	// The mouse
	struct Place {
		float X;
		float Y;
		float Scale;
	};
	constexpr Place MapPlace = { 0.f, 0.f, 1.f };
	static Place MousePlace = MapPlace; // What the mouse is on
	static bool IsButtonPressed = false;
	static POINT MouseOnScreen = {};
	static POINT MouseInGame = {};
	static POINT ShownMouse = {}; // Of the last picture

	template <typename T>
	static T& Field(uint8_t* object, uint32_t offset)
	{
		return *(T*)(object + offset);
	}

	void Allow()
	{
		IsAllowed = true;
	}

	bool IsActive()
	{
		return IsEnabled && IsAllowed;
	}

	const Layout& GetLayout()
	{
		return Shown;
	}

	const Surface* GetLoose()
	{
		return Loose;
	}

	static float GetScale(uint8_t* screen)
	{
		if (!IsActive() || screen == nullptr || *ScenePointer == nullptr || *ViewState == 0)
			return 1.f;

		// Only the wide missions have the frame that can be cut
		const int32_t width = Field<int32_t>(screen, ScreenWidth);
		const int32_t height = Field<int32_t>(screen, ScreenHeight);
		const RECT& map = Field<RECT>(screen, ScreenAreas + MapArea * sizeof(RECT));
		if (map.left != LeftWidth || map.top != TopHeight || map.right != width - RightWidth || map.bottom != height - BottomHeight)
			return 1.f;

		return max(1.f, min(RequestedScale, min((float)width / SmallestWidth, (float)height / SmallestHeight)));
	}

	static uint8_t* GetPicture(uint8_t* screen, uint32_t index)
	{
		if (Field<uint32_t>(screen, ScreenPictureCount) <= index || Field<uint8_t**>(screen, ScreenPictures) == nullptr)
			return nullptr;

		return Field<uint8_t**>(screen, ScreenPictures)[index];
	}

	static Surface* GetLooseSurface()
	{
		if (Loose == nullptr)
		{
			DDraw::SurfaceDescription description;
			memset(&description, 0, sizeof(description));
			description.size = sizeof(description);
			description.flags = DDraw::SurfaceDescriptionFlag::Width | DDraw::SurfaceDescriptionFlag::Height | DDraw::SurfaceDescriptionFlag::PixelFormat;
			description.width = LooseWidth;
			description.height = LooseHeight;
			description.pixelFormat.rgbBitCount = 8;
			Loose = new Surface(&description);
		}

		return Loose;
	}

	static void Clear(const RECT& area, uint8_t color)
	{
		for (int32_t y = area.top; y < area.bottom; ++y)
			memset(Loose->SurfaceBuffer + y * Loose->Stride + area.left, color, area.right - area.left);

		if (Loose->Hd)
			Loose->Hd->Clear(area);
	}

	class Builder {
	public:
		Builder(Layout& layout, int32_t width, int32_t height, float scale)
			: Target(layout), Width(width), Height(height), Scale(scale)
		{
			Target.Width = width;
			Target.Height = height;
			Target.Count = 0;
		}

		void Add(const RECT& source, float x, float y, int32_t transparent = None)
		{
			if (Target.Count >= MaxParts || source.left >= source.right || source.top >= source.bottom)
				return;

			// The pieces of the panel are next to each other
			if (Target.Count > 0 && transparent == None)
			{
				Part& last = Target.Parts[Target.Count - 1];
				if (last.Transparent == None && last.X == x && last.Y == y && last.Source.top == source.top && last.Source.bottom == source.bottom
					&& (last.Source.right == source.left || last.Source.left == source.right))
				{
					last.Source.left = min(last.Source.left, source.left);
					last.Source.right = max(last.Source.right, source.right);
					return;
				}
			}

			Target.Parts[Target.Count++] = { source, x, y, Scale, transparent, source.top < Height, { source.left, source.top } };
		}

		// Its upper left corner is shown at the position
		void AddLoose(const RECT& source, float left, float top, int32_t transparent)
		{
			const RECT below = { source.left, source.top + Height, source.right, source.bottom + Height };
			Add(below, left - below.left * Scale, top - below.top * Scale, transparent);
		}

		float FromRight() const { return Width * (1.f - Scale); }
		float FromBottom() const { return Height * (1.f - Scale); }
		float FromCenter() const { return Width * (1.f - Scale) / 2.f; }

		void AddFrame()
		{
			const float right = FromRight();
			const float bottom = FromBottom();
			Add({ Width - TopRightWidth, 0, Width, TopHeight }, right, 0.f);
			Add({ 0, 0, Width - TopRightWidth, TopHeight }, 0.f, 0.f);
			Add({ Width - BottomRightWidth, Height - BottomHeight, Width, Height }, right, bottom);
			Add({ 0, Height - BottomHeight, Width - BottomRightWidth, Height }, 0.f, bottom);
			Add({ 0, Height - LeftBottomHeight, LeftWidth, Height - BottomHeight }, 0.f, bottom);
			Add({ 0, TopHeight, LeftWidth, Height - LeftBottomHeight }, 0.f, 0.f);
			Add({ Width - RightWidth, Height - BottomHeight - RightBottomHeight, Width, Height - BottomHeight }, right, bottom);
			Add({ Width - RightWidth, TopHeight, Width, Height - BottomHeight - RightBottomHeight }, right, 0.f);
		}

		// The enlarged window has to hide the original one. The pieces of the panel stay together
		void AddWindow(const RECT& source, const RECT& panel, bool isBriefing, const RECT* loose)
		{
			RECT area = source.top >= panel.top && !isBriefing ? panel : source;
			if (area.left <= LeftWidth)
				area.left = 0;
			if (area.top <= TopHeight)
				area.top = 0;
			if (area.right >= Width - RightWidth)
				area.right = Width;
			if (area.bottom >= Height - BottomHeight)
				area.bottom = Height;

			float x = FromCenter();
			float y = FromBottom();
			if (isBriefing)
				y = (1.f - Scale) * area.bottom; // It's where it has to be, see PlaceBriefing
			else if (area.bottom < panel.top)
			{
				x = Spread(area.left, area.right, Width);
				y = Spread(area.top, area.bottom, Height);
			}

			if (area.left == 0)
				x = 0.f;
			else if (area.right == Width)
				x = FromRight();

			if (area.top == 0)
				y = 0.f;

			x = Cover(x, area.left, area.right);
			y = Cover(y, area.top, area.bottom);
			if (loose == nullptr)
			{
				Add(source, x, y);
				return;
			}

			const int32_t count = Target.Count;
			AddLoose(*loose, source.left * Scale + x, source.top * Scale + y, WindowTransparent);
			if (Target.Count == count)
				return;

			Part& part = Target.Parts[count];
			part.TakesMouse = true;
			part.Original = { source.left, source.top };
		}

	private:
		// Keeps the place on the screen: what's in the middle stays there, what's at an edge as well
		float Spread(int32_t start, int32_t end, int32_t size) const
		{
			const int32_t length = end - start;
			if (length >= size)
				return 0.f;

			return start * (size - length * Scale) / (size - length) - start * Scale;
		}

		float Cover(float offset, int32_t start, int32_t end) const
		{
			return max((1.f - Scale) * end, min((1.f - Scale) * start, offset));
		}

		Layout& Target;
		const int32_t Width;
		const int32_t Height;
		const float Scale;
	};

	static bool IsPictureShown(uint8_t* picture)
	{
		return (Field<uint32_t>(picture, PictureFlags) & IsShown) != 0;
	}

	static bool IsStillShown(LoosePicture& loose)
	{
		if (loose.Picture != nullptr && !IsPictureShown((uint8_t*)loose.Picture))
			loose.Picture = nullptr;

		return loose.Picture != nullptr;
	}

	static void AddPointer(Builder& builder, float scale)
	{
		if (!IsStillShown(Pointer))
			return;

		const int32_t* position = &Field<int32_t>((uint8_t*)Pointer.Picture, PicturePosition);
		const int32_t* rectangle = &Field<int32_t>((uint8_t*)Pointer.Picture, PictureRectangle);
		const int32_t offsetX = position[0] - MouseInGame.x;
		const int32_t offsetY = position[1] - MouseInGame.y;
		if (abs(offsetX) > LargestPointerOffset || abs(offsetY) > LargestPointerOffset)
			return;

		builder.AddLoose(Pointer.Source, MouseOnScreen.x + scale * (rectangle[0] - MouseInGame.x), MouseOnScreen.y + scale * (rectangle[1] - MouseInGame.y), PointerTransparent);
	}

	// Belongs to what the mouse is on
	static void AddTooltip(Builder& builder, float scale, int32_t width, int32_t height)
	{
		if (!IsStillShown(Tooltip))
			return;

		const int32_t* rectangle = &Field<int32_t>((uint8_t*)Tooltip.Picture, PictureRectangle);
		const float x = MouseOnScreen.x + scale * (rectangle[0] - MouseInGame.x);
		const float y = MouseOnScreen.y + scale * (rectangle[1] - MouseInGame.y);
		const float left = max(0.f, min(x, width - scale * (Tooltip.Source.right - Tooltip.Source.left)));
		const float top = max(0.f, min(y, height - scale * (Tooltip.Source.bottom - Tooltip.Source.top)));
		builder.AddLoose(Tooltip.Source, left, top, None);
	}

	static void AddMessages(Builder& builder, float scale)
	{
		for (LoosePicture& message : Messages)
		{
			if (!IsStillShown(message))
				continue;

			const int32_t* rectangle = &Field<int32_t>((uint8_t*)message.Picture, PictureRectangle);
			builder.AddLoose(message.Source, scale * rectangle[0], scale * rectangle[1], MessageTransparent);
		}
	}

	static void AddText(Builder& builder, float scale)
	{
		if (!IsStillShown(Text))
			return;

		const int32_t* rectangle = &Field<int32_t>((uint8_t*)Text.Picture, PictureRectangle);
		builder.AddLoose(Text.Source, scale * rectangle[0] + builder.FromRight(), rectangle[1] + rectangle[3] - scale * rectangle[3], TextTransparent);
	}

	static void AddWindows(Builder& builder, uint8_t* screen)
	{
		const uint32_t count = Field<uint32_t>(screen, ScreenPictureCount);
		uint8_t** order = Field<uint8_t**>(screen, ScreenOrder);
		const RECT& map = Field<RECT>(screen, ScreenAreas + MapArea * sizeof(RECT));
		if (order == nullptr)
			return;

		for (LoosePicture& window : Windows)
			IsStillShown(window);

		RECT windows[MaxParts];
		RECT looseSources[MaxParts];
		bool isLoose[MaxParts];
		bool isBriefing[MaxParts];
		int32_t windowCount = 0;
		RECT panel = { map.right, map.bottom, map.left, map.bottom };
		for (uint32_t i = 0; i < count && windowCount < MaxParts; ++i)
		{
			uint8_t* picture = order[i];
			if (picture == nullptr || !IsPictureShown(picture) || Field<uint32_t>(picture, PictureArea) != MapArea || picture == Text.Picture)
				continue;

			const int32_t* rectangle = &Field<int32_t>(picture, PictureRectangle);
			const RECT area = { rectangle[0], rectangle[1], rectangle[0] + rectangle[2], rectangle[1] + rectangle[3] };
			RECT& window = windows[windowCount];
			if (!IntersectRect(&window, &area, &map))
				continue;

			isBriefing[windowCount] = picture == BriefingSpeaker || picture == BriefingText;
			isLoose[windowCount] = false;
			for (const LoosePicture& loose : Windows)
			{
				if (loose.Picture != picture)
					continue;

				// Only what isn't behind the frame
				isLoose[windowCount] = true;
				looseSources[windowCount] = window;
				OffsetRect(&looseSources[windowCount], loose.Source.left - area.left, loose.Source.top - area.top);
			}

			if (window.bottom == map.bottom && !isBriefing[windowCount])
				panel.top = min(panel.top, window.top);

			++windowCount;
		}

		for (int32_t i = 0; i < windowCount; ++i)
		{
			if (windows[i].top < panel.top || isBriefing[i])
				continue;

			panel.left = min(panel.left, windows[i].left);
			panel.right = max(panel.right, windows[i].right);
		}

		for (int32_t i = 0; i < windowCount; ++i)
			builder.AddWindow(windows[i], panel, isBriefing[i], isLoose[i] ? &looseSources[i] : nullptr);
	}

	static void Log(const Layout& layout)
	{
		if (LogFile == nullptr)
			return;

		static Layout last = {};
		if (memcmp(&last, &layout, sizeof(layout)) == 0)
			return;

		last = layout;
		fprintf(LogFile, "%i x %i, %i parts, mouse %i, %i as %i, %i\n", layout.Width, layout.Height, layout.Count, MouseOnScreen.x, MouseOnScreen.y, MouseInGame.x, MouseInGame.y);
		for (int32_t i = 0; i < layout.Count; ++i)
		{
			const Part& part = layout.Parts[i];
			fprintf(LogFile, "  %i, %i to %i, %i at %.1f, %.1f to %.1f, %.1f %s\n", part.Source.left, part.Source.top, part.Source.right, part.Source.bottom,
				part.Source.left * part.Scale + part.X, part.Source.top * part.Scale + part.Y, part.Source.right * part.Scale + part.X, part.Source.bottom * part.Scale + part.Y,
				part.Transparent == None ? "" : "with holes");
		}

		fflush(LogFile);
	}

	static int __stdcall ShowPictureHook(uint8_t* screen, int isFull)
	{
		Layout layout;
		memset(&layout, 0, sizeof(layout));
		const float scale = GetScale(screen);
		if (scale > 1.f)
		{
			const int32_t width = Field<int32_t>(screen, ScreenWidth);
			const int32_t height = Field<int32_t>(screen, ScreenHeight);
			Builder builder(layout, width, height, scale);
			AddPointer(builder, scale);
			AddTooltip(builder, scale, width, height);
			builder.AddFrame();
			AddMessages(builder, scale);
			AddWindows(builder, screen);
			AddText(builder, scale);
			Log(layout);
		}

		// The renderer must not see the new picture with the old places
		std::lock_guard<std::mutex> lock(Mutex);
		const int result = ShowPicture(screen, isFull);
		Shown = layout;
		ShownMouse = MouseOnScreen;
		return result;
	}

	static bool Fits(const RECT& place, int32_t width, int32_t height)
	{
		return width > 0 && height > 0 && width <= place.right - place.left && height <= place.bottom - place.top;
	}

	// Draws the mouse pointer. It would be cut off where the panel starts
	static bool DrawPointer(uint8_t* screen, uint8_t* picture)
	{
		const uint32_t flags = Field<uint32_t>(picture, PictureFlags);
		const Sprites::Frame* frame = *CurrentFrame;
		const int32_t* rectangle = &Field<int32_t>(picture, PictureRectangle);
		if (GetScale(screen) <= 1.f || picture != GetPicture(screen, MousePointer) || !(flags & HasSprite) || (flags & (HasTable | HasFunction)) || frame == nullptr
			|| Field<uint8_t*>(picture, PictureMask) != nullptr || !Fits(PointerPlace, rectangle[2], rectangle[3]))
			return false;

		std::lock_guard<std::mutex> lock(Mutex);
		Surface* surface = GetLooseSurface();
		Clear(PointerPlace, PointerTransparent);
		DrawSprite(surface->SurfaceBuffer + PointerPlace.top * surface->Stride + PointerPlace.left, surface->Stride, frame, 0, 0, rectangle[2], rectangle[3],
			Field<const uint8_t*>(picture, PictureColors), nullptr, 0, 0, 0);
		Pointer.Picture = picture;
		Pointer.Source = { PointerPlace.left, PointerPlace.top, PointerPlace.left + rectangle[2], PointerPlace.top + rectangle[3] };
		return true;
	}

	static void __cdecl DrawFrameHook()
	{
		uint8_t* picture = *CurrentPicture;
		if (DrawPointer(*CurrentScreen, picture))
			return;

		if (Pointer.Picture == picture)
			Pointer.Picture = nullptr;

		DrawFrame();
	}

	// Finds a place for a picture that isn't drawn on the surface
	static LoosePicture* FindLoose(uint8_t* picture, int32_t width, int32_t height, uint8_t* background)
	{
		if (picture == BriefingText)
		{
			if (!Fits(TextPlace, width, height))
				return nullptr;

			*background = TextTransparent;
			Text.Source = { TextPlace.left, TextPlace.top, TextPlace.left + width, TextPlace.top + height };
			return &Text;
		}

		const uint32_t function = Field<uint32_t>(picture, PictureFunction);
		if (function == DrawTooltip)
		{
			if (!Fits(TooltipPlace, width, height))
				return nullptr;

			*background = 0;
			Tooltip.Source = { TooltipPlace.left, TooltipPlace.top, TooltipPlace.left + width, TooltipPlace.top + height };
			return &Tooltip;
		}

		if (function == DrawWindow)
		{
			// One that has no place any more is drawn on the surface
			LoosePicture* free = nullptr;
			for (int32_t i = 0; i < WindowCount; ++i)
			{
				const RECT& place = WindowPlaces[i];
				if ((Windows[i].Picture != picture && (free != nullptr || IsStillShown(Windows[i]))) || !Fits(place, width, height))
					continue;

				free = &Windows[i];
				free->Source = { place.left, place.top, place.left + width, place.top + height };
				if (free->Picture == picture)
					break;
			}

			*background = WindowTransparent;
			return free;
		}

		if (function != DrawMessage)
			return nullptr;

		const RECT place = { 0, 0, LooseWidth, MessageHeight };
		if (!Fits(place, width, height))
			return nullptr;

		int32_t index = None;
		for (int32_t i = 0; i < MessageCount; ++i)
		{
			if (Messages[i].Picture == picture)
			{
				index = i;
				break;
			}

			if (index == None && !IsStillShown(Messages[i]))
				index = i;
		}

		if (index == None)
			return nullptr;

		*background = MessageTransparent;
		const int32_t top = MessagesTop + index * MessageHeight;
		Messages[index].Source = { 0, top, width, top + height };
		return &Messages[index];
	}

	static void Forget(const uint8_t* picture)
	{
		if (Tooltip.Picture == picture)
			Tooltip.Picture = nullptr;

		if (Text.Picture == picture)
			Text.Picture = nullptr;

		for (LoosePicture& message : Messages)
		{
			if (message.Picture == picture)
				message.Picture = nullptr;
		}

		for (LoosePicture& window : Windows)
		{
			if (window.Picture == picture)
				window.Picture = nullptr;
		}
	}

	static int __stdcall DrawOwnHook(uint8_t* picture, uint8_t* display, int32_t depth, int32_t frame, int32_t x, int32_t y, int32_t width, int32_t height, void* user)
	{
		const DrawOwnFunction draw = Field<DrawOwnFunction>(picture, PictureFunction);
		uint8_t background = 0;
		std::unique_lock<std::mutex> lock(Mutex);
		LoosePicture* loose = GetScale(*CurrentScreen) > 1.f ? FindLoose(picture, width, height, &background) : nullptr;
		if (loose == nullptr)
		{
			Forget(picture);
			lock.unlock();
			return draw(display, depth, frame, x, y, width, height, user);
		}

		Surface* surface = GetLooseSurface();
		Clear(loose->Source, background);
		loose->Picture = picture;

		// The game adds the origin of the area to the position
		const uint32_t area = Field<uint32_t>(picture, PictureArea);
		const int32_t* origin = &Field<int32_t>(*CurrentScreen, ScreenOrigins + area * 8);
		void*& target = Field<void*>(display, DisplaySurface);
		void* originalTarget = target;
		int32_t clip[4];
		target = surface;
		SetClip(display, loose->Source.left, loose->Source.top, width, height, clip);
		const int result = draw(display, depth, frame, loose->Source.left - origin[0], loose->Source.top - origin[1], width, height, user);
		SetClip(display, clip[0], clip[1], clip[2], clip[3], nullptr);
		target = originalTarget;
		return result;
	}

	// The picture is in eax
	static __declspec(naked) void DrawOwnImplementation()
	{
		__asm pop ecx; // Where to return to
		__asm push eax;
		__asm push ecx;
		__asm jmp DrawOwnHook;
	}

	static uint8_t* PlaceWindow(uint8_t* screen, uint32_t index, int32_t x, int32_t y)
	{
		uint8_t* picture = GetPicture(screen, index);
		if (picture == nullptr)
			return nullptr;

		const int32_t* position = &Field<int32_t>(picture, PicturePosition);
		if (position[0] != x || position[1] != y)
			PlacePicture(screen, index, -1, x, y);

		return picture;
	}

	// The enlarged panel reaches higher than the original one and would hide the windows that stand on it. The game gets them drawn further up,
	// so that they hide their own original when they are enlarged from their lower edge
	static void __stdcall PlaceBriefing(uint8_t* panel)
	{
		uint8_t* screen = *ScreenPointer;
		if (screen == nullptr)
			return;

		const float scale = GetScale(screen);
		const int32_t top = Field<int32_t>(panel, PanelTop);
		const float shownTop = scale * top + (1.f - scale) * Field<int32_t>(screen, ScreenHeight);
		const int32_t* speaker = &Field<int32_t>(panel, PanelSpeakerPosition);
		const int32_t* text = &Field<int32_t>(panel, PanelTextPosition);
		const int32_t height = Field<int32_t>(panel, PanelTextHeight);

		// The text stands on the other window when that is out
		const int32_t textBottom = (int32_t)ceilf(shownTop - scale * (top - text[1] - height));
		BriefingSpeaker = PlaceWindow(screen, Field<uint32_t>(panel, PanelSpeakerPicture), speaker[0], speaker[1] - top + (int32_t)ceilf(shownTop));
		BriefingText = PlaceWindow(screen, Field<uint32_t>(panel, PanelTextPicture), text[0], textBottom - height);
	}

	namespace BriefingDetour {
		constexpr unsigned long DetourSize = 6;
		static unsigned long JmpFromAddress = 0;
		static unsigned long JmpBackAddress = 0;

		static __declspec(naked) void Implementation()
		{
			__asm pushad;
			__asm pushfd;
			__asm push esi;
			__asm call PlaceBriefing;
			__asm popfd;
			__asm popad;
			__asm mov edx, dword ptr ds:[esi + 0x178];
			__asm jmp [JmpBackAddress];
		}
	}

	bool TranslateMouse(int32_t* x, int32_t* y)
	{
		MouseOnScreen = { *x, *y };
		const bool wasButtonPressed = IsButtonPressed;
		const Global::_MouseInformation& mouse = Global::MouseInformation;
		IsButtonPressed = mouse.lPressed != 0 || mouse.rPressed != 0 || mouse.mPressed != 0;

		if (Shown.Count == 0)
		{
			MousePlace = MapPlace;
			MouseInGame = MouseOnScreen;
			return false;
		}

		// Whoever moves the slider of a window or draws a frame on the map stays there until the button is released
		if (!wasButtonPressed || !IsButtonPressed)
		{
			MousePlace = MapPlace;
			for (int32_t i = 0; i < Shown.Count; ++i)
			{
				const Part& part = Shown.Parts[i];
				if (!part.TakesMouse)
					continue;

				const float insideX = (*x + .5f - part.X) / part.Scale;
				const float insideY = (*y + .5f - part.Y) / part.Scale;
				if (insideX < part.Source.left || insideX >= part.Source.right || insideY < part.Source.top || insideY >= part.Source.bottom)
					continue;

				// The map is seen through the holes
				if (part.Transparent != None && Loose->SurfaceBuffer[((int32_t)insideY - Shown.Height) * Loose->Stride + (int32_t)insideX] == part.Transparent)
					continue;

				MousePlace = { part.X + (part.Source.left - part.Original.x) * part.Scale, part.Y + (part.Source.top - part.Original.y) * part.Scale, part.Scale };
				break;
			}
		}

		MouseInGame.x = (int32_t)floorf((*x + .5f - MousePlace.X) / MousePlace.Scale);
		MouseInGame.y = (int32_t)floorf((*y + .5f - MousePlace.Y) / MousePlace.Scale);
		MouseInGame.x = max(0, min(MouseInGame.x, Shown.Width - 1));
		MouseInGame.y = max(0, min(MouseInGame.y, Shown.Height - 1));
		*x = MouseInGame.x;
		*y = MouseInGame.y;
		return MouseOnScreen.x != ShownMouse.x || MouseOnScreen.y != ShownMouse.y;
	}
}

InterfaceScalePatch::InterfaceScalePatch()
{
	GetLogger()->Informational("Constructing %s\n", __func__);

	ShowPictureCallAddress = 0;
	DrawFrameCallAddress = 0;
	DrawOwnCallAddress = 0;
	BriefingDetourAddress = 0;
	DrawSpriteAddress = 0;
	SetClipAddress = 0;
	DrawTooltipAddress = 0;
	DrawMessageAddress = 0;
	DrawWindowAddress = 0;
	PlacePictureAddress = 0;
	SceneAddress = 0;
	ScreenAddress = 0;
	ViewStateAddress = 0;
	CurrentScreenAddress = 0;
	CurrentPictureAddress = 0;
	CurrentFrameAddress = 0;
	Percent = 100;
	LogParts = false;
}

InterfaceScalePatch::~InterfaceScalePatch()
{
	GetLogger()->Informational("Destructing %s\n", __func__);
}

bool InterfaceScalePatch::Validate()
{
	return ShowPictureCallAddress != 0 && DrawFrameCallAddress != 0 && DrawOwnCallAddress != 0 && BriefingDetourAddress != 0
		&& DrawSpriteAddress != 0 && SetClipAddress != 0 && DrawTooltipAddress != 0 && DrawMessageAddress != 0 && DrawWindowAddress != 0 && PlacePictureAddress != 0
		&& SceneAddress != 0 && ScreenAddress != 0 && ViewStateAddress != 0 && CurrentScreenAddress != 0 && CurrentPictureAddress != 0 && CurrentFrameAddress != 0;
}

static bool ReplaceCall(unsigned long address, const void* replacement, void* original)
{
	const uint8_t* call = (const uint8_t*)address;
	if (call[0] != 0xE8)
		return false;

	int32_t distance;
	memcpy(&distance, call + 1, sizeof(distance));
	*(unsigned long*)original = address + 5 + distance;

	distance = (int32_t)((unsigned long)replacement - address - 5);
	return MemoryWriter::Write(address + 1, (unsigned char*)&distance, sizeof(distance));
}

bool InterfaceScalePatch::Apply()
{
	GetLogger()->Informational("%s %i %%\n", __FUNCTION__, Percent);

	InterfaceScale::RequestedScale = Percent / 100.f;
	InterfaceScale::SetClip = (InterfaceScale::SetClipFunction)SetClipAddress;
	InterfaceScale::DrawSprite = (InterfaceScale::DrawSpriteFunction)DrawSpriteAddress;
	InterfaceScale::DrawTooltip = DrawTooltipAddress;
	InterfaceScale::DrawMessage = DrawMessageAddress;
	InterfaceScale::DrawWindow = DrawWindowAddress;
	InterfaceScale::PlacePicture = (InterfaceScale::PlacePictureFunction)PlacePictureAddress;
	InterfaceScale::ScenePointer = (uint8_t* const*)SceneAddress;
	InterfaceScale::ScreenPointer = (uint8_t* const*)ScreenAddress;
	InterfaceScale::ViewState = (const int32_t*)ViewStateAddress;
	InterfaceScale::CurrentScreen = (uint8_t* const*)CurrentScreenAddress;
	InterfaceScale::CurrentPicture = (uint8_t* const*)CurrentPictureAddress;
	InterfaceScale::CurrentFrame = (const Sprites::Frame* const*)CurrentFrameAddress;

	if (LogParts)
		fopen_s(&InterfaceScale::LogFile, "interface.txt", "w");

	if (!ReplaceCall(ShowPictureCallAddress, InterfaceScale::ShowPictureHook, &InterfaceScale::ShowPicture)
		|| !ReplaceCall(DrawFrameCallAddress, InterfaceScale::DrawFrameHook, &InterfaceScale::DrawFrame))
		return false;

	// call dword ptr [eax + 0xCC]
	const uint8_t expected[] = { 0xFF, 0x90, 0xCC, 0x00, 0x00, 0x00 };
	if (memcmp((const void*)DrawOwnCallAddress, expected, sizeof(expected)) != 0)
		return false;

	const int32_t distance = (int32_t)((unsigned long)InterfaceScale::DrawOwnImplementation - DrawOwnCallAddress - 5);
	uint8_t call[sizeof(expected)] = { 0xE8, 0, 0, 0, 0, 0x90 };
	memcpy(call + 1, &distance, sizeof(distance));
	if (!MemoryWriter::Write(DrawOwnCallAddress, call, sizeof(call)))
		return false;

	// mov edx, dword ptr [esi + 0x178]
	const uint8_t expectedBriefing[InterfaceScale::BriefingDetour::DetourSize] = { 0x8B, 0x96, 0x78, 0x01, 0x00, 0x00 };
	if (memcmp((const void*)BriefingDetourAddress, expectedBriefing, sizeof(expectedBriefing)) != 0)
		return false;

	InterfaceScale::BriefingDetour::JmpFromAddress = BriefingDetourAddress;
	InterfaceScale::BriefingDetour::JmpBackAddress = BriefingDetourAddress + InterfaceScale::BriefingDetour::DetourSize;
	if (!Detour::Create(InterfaceScale::BriefingDetour::JmpFromAddress, InterfaceScale::BriefingDetour::DetourSize, (unsigned long)InterfaceScale::BriefingDetour::Implementation))
		return false;

	InterfaceScale::IsEnabled = true;
	return true;
}
