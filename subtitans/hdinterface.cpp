#include "subtitans.h"
#include "surface.h"
#include "hdpack.h"
#include "hdcompose.h"
#include "hdlandscape.h"
#include "hdspritespatch.h"
#include "hdfonts.h"
#include "hdinterface.h"
#include "menubackground.h"

#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

using Sprites::Frame;
using Sprites::Image;
using Sprites::Picture;

namespace HdInterface {
	// Pictures of the archives, found by the hash of their pixels
	struct Replacement {
		HdPack::Entry Entry;
		std::unique_ptr<HdLayer> Layer; // With the original pixels as the expected ones
		uint32_t LastUse;
		bool IsDamaged;
	};

	constexpr size_t LargestDecodedSize = 96 * 1024 * 1024;

	static HdPack Pack;
	static std::unordered_map<uint64_t, Replacement> Replacements;
	static std::unordered_set<uint32_t> KnownSizes; // Quick rejection of the bitmaps without replacement
	static size_t DecodedSize = 0;
	static uint32_t Uses = 0;

	// A bitmap in the memory of the game. The layer has the upper row first, no matter how the bitmap is stored
	struct Canvas {
		const uint8_t* Header;
		uint8_t* Pixels;
		int32_t Width;
		int32_t Height;
		int32_t Pitch;
		bool IsBottomUp;
		bool IsDrawn; // By the game, it doesn't have the pixels of an archive anymore
		std::unique_ptr<HdLayer> Layer; // Only when it has been drawn

		// When it isn't drawn
		bool IsChecked;
		uint32_t Sample; // Of the pixels when it has been checked
		uint64_t Hash;
		Replacement* Replacement;

		uint8_t* GetUpperRow() const { return IsBottomUp ? Pixels + (size_t)Pitch * (Height - 1) : Pixels; }
		int32_t GetStride() const { return IsBottomUp ? -Pitch : Pitch; }
		size_t GetSize() const { return (size_t)Pitch * Height; }
	};

	static std::recursive_mutex Mutex; // The memory can be freed by another thread
	static std::map<const uint8_t*, Canvas> Canvases; // By the address of the pixels
	static bool IsEnabled = false;
	static FILE* LogFile = nullptr;
	static std::unordered_set<uint64_t> Logged;

	// Not available in an anonymous structure of the game
	static int32_t ReadInt(const uint8_t* address, int32_t offset)
	{
		int32_t value;
		memcpy(&value, address + offset, sizeof(value));
		return value;
	}

	static uint32_t SizeKey(int32_t width, int32_t height)
	{
		return ((uint32_t)width << 16) | (uint32_t)height;
	}

	static void Log(const char* what, const Canvas& canvas, uint64_t hash)
	{
		if (LogFile == nullptr || !Logged.insert(hash ^ ((uint64_t)what[0] << 32)).second)
			return;

		fprintf(LogFile, "%s %016llx %ix%i\n", what, hash, canvas.Width, canvas.Height);
		fflush(LogFile);

		FILE* file = nullptr;
		if (what[0] != 'm' || fopen_s(&file, "hd\\missing.bin", "ab") != 0 || file == nullptr)
			return;

		const int32_t size[] = { canvas.Width, canvas.Height };
		fwrite(&hash, sizeof(hash), 1, file);
		fwrite(size, sizeof(size), 1, file);
		for (int32_t y = 0; y < canvas.Height; ++y)
			fwrite(canvas.GetUpperRow() + y * canvas.GetStride(), canvas.Width, 1, file);

		fclose(file);
	}

	// How the game draws a picture of an archive: the pixels of the key are missing, the ones of the shade change what is below them
	static void LogKeys(const Canvas* canvas, int32_t key, int32_t shade)
	{
		if (LogFile == nullptr || canvas == nullptr || canvas->IsDrawn || !canvas->IsChecked || !Logged.insert(canvas->Hash * 31 + (uint64_t)(key + 1) * 1000 + (uint64_t)(shade + 1)).second)
			return;

		fprintf(LogFile, "key %016llx %i %i\n", canvas->Hash, key, shade);
		fflush(LogFile);
	}

	// Canvases

	// Bitmaps inside of a larger block of memory disappear without a notice, and the memory can be gone completely
	static bool IsStillThere(const Canvas& canvas)
	{
		__try
		{
			const int32_t* header = (const int32_t*)canvas.Header;
			const volatile uint8_t* pixels = canvas.Pixels;
			pixels[0];
			pixels[canvas.GetSize() - 1];
			return header[0] == 0x28 && header[1] == canvas.Width && header[2] == (canvas.IsBottomUp ? canvas.Height : -canvas.Height);
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	static Canvas* FindCanvas(const uint8_t* pixel)
	{
		auto iterator = Canvases.upper_bound(pixel);
		if (iterator == Canvases.begin())
			return nullptr;

		--iterator;
		Canvas& canvas = iterator->second;
		if (pixel >= canvas.Pixels + canvas.GetSize())
			return nullptr;

		if (IsStillThere(canvas))
			return &canvas;

		if (LogFile)
			fprintf(LogFile, "gone %ix%i\n", canvas.Width, canvas.Height);

		Canvases.erase(iterator);
		return nullptr;
	}

	static void RemoveCanvases(const uint8_t* start, size_t size)
	{
		auto iterator = Canvases.upper_bound(start);
		if (iterator != Canvases.begin())
		{
			auto previous = std::prev(iterator);
			if (start < previous->second.Pixels + previous->second.GetSize())
				Canvases.erase(previous);
		}

		while (iterator != Canvases.end() && iterator->first < start + size)
			iterator = Canvases.erase(iterator);
	}

	static Canvas* Register(const uint8_t* header, const uint8_t* pixels)
	{
		if (header == nullptr)
			return nullptr;

		// BITMAPINFOHEADER
		const int32_t width = ReadInt(header, 0x04);
		const int32_t height = ReadInt(header, 0x08);
		uint16_t bits;
		memcpy(&bits, header + 0x0E, sizeof(bits));
		if (ReadInt(header, 0) != 0x28 || bits != 8 || width <= 0 || width > 0x4000 || height == 0 || abs(height) > 0x4000)
			return nullptr;

		if (pixels == nullptr)
		{
			const int32_t colors = ReadInt(header, 0x20);
			pixels = header + 0x28 + (size_t)(colors > 0 && colors <= 256 ? colors : 256) * 4;
		}

		const auto iterator = Canvases.find(pixels);
		if (iterator != Canvases.end())
		{
			Canvas& known = iterator->second;
			if (known.Header == header && known.Width == width && known.Height == abs(height) && known.IsBottomUp == (height > 0))
				return &known;
		}

		// The surfaces have their own layers
		if (Surface::FindByPixel(pixels) != nullptr)
			return nullptr;

		Canvas canvas = {};
		canvas.Header = header;
		canvas.Pixels = const_cast<uint8_t*>(pixels);
		canvas.Width = width;
		canvas.Height = abs(height);
		canvas.Pitch = (width + 3) & ~3;
		canvas.IsBottomUp = height > 0;
		RemoveCanvases(pixels, canvas.GetSize());
		return &(Canvases[pixels] = std::move(canvas));
	}

	// Pictures

	static void ThrowUnusedAway()
	{
		// The older half
		for (auto& item : Replacements)
		{
			Replacement& replacement = item.second;
			if (!replacement.Layer || Uses - replacement.LastUse < 50)
				continue;

			DecodedSize -= replacement.Layer->Pixels.size() + 4 * replacement.Layer->Valid.size();
			replacement.Layer.reset();
		}
	}

	static const HdLayer* Decode(Replacement& replacement, const Canvas& canvas)
	{
		replacement.LastUse = ++Uses;
		if (replacement.Layer || replacement.IsDamaged)
			return replacement.Layer.get();

		if (DecodedSize > LargestDecodedSize)
			ThrowUnusedAway();

		static std::vector<uint8_t> data;
		Image image;
		const HdPack::Entry& entry = replacement.Entry;
		if (!Pack.Read(entry, &data) || !image.Decode(data.data(), data.size(), entry.Width * Pack.GetScale(), entry.Height * Pack.GetScale()))
		{
			GetLogger()->Warning("%s %s\n", __FUNCTION__, "a picture can't be decoded");
			replacement.IsDamaged = true;
			return nullptr;
		}

		if (HdLayer::Scale < Pack.GetScale())
			HdSprites::Shrink(&image);

		std::unique_ptr<HdLayer> layer(new HdLayer(canvas.Width, canvas.Height));
		layer->Pixels.swap(image.Pixels);
		for (int32_t y = 0; y < canvas.Height; ++y)
			memcpy(&layer->Expected[(size_t)y * canvas.Width], canvas.GetUpperRow() + y * canvas.GetStride(), canvas.Width);

		memset(layer->Valid.data(), HdLayer::Own, layer->Valid.size());
		layer->Bounds = { 0, 0, canvas.Width, canvas.Height };
		DecodedSize += layer->Pixels.size() + 4 * layer->Valid.size();
		replacement.Layer = std::move(layer);
		return replacement.Layer.get();
	}

	static uint32_t GetSample(const Canvas& canvas)
	{
		uint32_t sample = 0;
		const size_t size = canvas.GetSize();
		for (size_t i = 0; i < 61; ++i)
			sample = sample * 31 + canvas.Pixels[size * i / 61];

		return sample;
	}

	// The high resolution version of a bitmap with the pixels of an archive
	static const HdLayer* FindPicture(Canvas& canvas, bool isDifferent)
	{
		if (canvas.IsDrawn || (LogFile == nullptr && KnownSizes.find(SizeKey(canvas.Width, canvas.Height)) == KnownSizes.end()))
			return nullptr;

		const uint32_t sample = GetSample(canvas);
		if (!canvas.IsChecked || isDifferent || canvas.Sample != sample)
		{
			canvas.IsChecked = true;
			canvas.Sample = sample;
			canvas.Hash = HdPack::Hash(canvas.Pixels, canvas.GetSize());
			const auto iterator = Replacements.find(canvas.Hash);
			canvas.Replacement = iterator != Replacements.end() && iterator->second.Entry.Width == canvas.Width && iterator->second.Entry.Height == canvas.Height ? &iterator->second : nullptr;
			Log(canvas.Replacement ? "picture" : "missing", canvas, canvas.Hash);
		}

		return canvas.Replacement ? Decode(*canvas.Replacement, canvas) : nullptr;
	}

	// Something is about to be drawn on it
	static HdLayer* StartDrawing(Canvas& canvas, bool isNeeded)
	{
		if (!canvas.IsDrawn)
		{
			const HdLayer* picture = FindPicture(canvas, false);
			canvas.IsDrawn = true;
			if (picture)
				canvas.Layer.reset(new HdLayer(*picture));
		}

		if (!canvas.Layer && isNeeded)
			canvas.Layer.reset(new HdLayer(canvas.Width, canvas.Height));

		return canvas.Layer.get();
	}

	// A rectangle the game reads or writes

	struct Place {
		Surface* Surface;
		Canvas* Canvas;
		int32_t X; // Upper left corner
		int32_t Y;
		int32_t Direction; // 1 when the first row the game copies is the upper one, otherwise -1
		uint8_t* Pixels; // Of the upper left corner
		int32_t Stride; // To the row below

		bool IsKnown() const { return Surface != nullptr || Canvas != nullptr; }
	};

	static Place Locate(const uint8_t* pixels, int32_t pitch, int32_t width, int32_t height)
	{
		Place place = {};
		int32_t surfaceWidth;
		int32_t surfaceHeight;
		int32_t offset;
		int32_t stride;
		if (Canvas* canvas = FindCanvas(pixels))
		{
			place.Canvas = canvas;
			surfaceWidth = canvas->Width;
			surfaceHeight = canvas->Height;
			offset = (int32_t)(pixels - canvas->Pixels);
			stride = canvas->Pitch;
		}
		else if (Surface* surface = Surface::FindByPixel(pixels))
		{
			if (surface->BitsPerPixel != 8)
				return Place();

			place.Surface = surface;
			surfaceWidth = (int32_t)surface->Width;
			surfaceHeight = (int32_t)surface->Height;
			offset = (int32_t)(pixels - surface->SurfaceBuffer);
			stride = (int32_t)surface->Stride;
		}
		else
		{
			return Place();
		}

		// A single row can have any pitch
		if (height > 1 && abs(pitch) != stride)
			return Place();

		const bool isBottomUp = place.Canvas && place.Canvas->IsBottomUp;
		const int32_t row = offset / stride;
		place.X = offset % stride;
		place.Y = isBottomUp ? surfaceHeight - 1 - row : row;
		place.Direction = height == 1 ? 0 : ((pitch > 0) != isBottomUp ? 1 : -1);
		place.Pixels = const_cast<uint8_t*>(pixels);
		place.Stride = isBottomUp ? -stride : stride;
		if (place.Direction < 0)
		{
			place.Y -= height - 1;
			place.Pixels += (ptrdiff_t)(height - 1) * pitch;
		}

		return place.X + width <= surfaceWidth && place.Y >= 0 && place.Y + height <= surfaceHeight ? place : Place();
	}

	static bool IsSame(const HdLayer& layer, const Place& place, int32_t width, int32_t height)
	{
		for (int32_t y = 0; y < height; ++y)
		{
			if (memcmp(&layer.Expected[(size_t)(place.Y + y) * layer.Width + place.X], place.Pixels + y * place.Stride, width) != 0)
				return false;
		}

		return true;
	}

	static const HdLayer* GetSource(const Place& place, int32_t width, int32_t height)
	{
		const HdLayer* layer = nullptr;
		if (place.Surface)
		{
			layer = place.Surface->Hd.get();
		}
		else if (place.Canvas)
		{
			if (place.Canvas->IsDrawn)
			{
				layer = place.Canvas->Layer.get();
			}
			else
			{
				// Animations have the next picture in the same memory
				layer = FindPicture(*place.Canvas, false);
				if (layer && !IsSame(*layer, place, width, height))
					layer = FindPicture(*place.Canvas, true);
			}
		}

		return layer && !layer->IsEmpty() ? layer : nullptr;
	}

	static HdLayer* GetTarget(const Place& place, bool isNeeded)
	{
		if (place.Canvas)
			return StartDrawing(*place.Canvas, isNeeded);

		return isNeeded || place.Surface->Hd ? &place.Surface->GetHdLayer() : nullptr;
	}

	static bool IsReversed(const Place& to, const Place& from)
	{
		return to.Direction * from.Direction < 0;
	}

	static void Clear(HdLayer* layer, int32_t left, int32_t top, int32_t width, int32_t height)
	{
		if (layer)
			layer->Clear({ left, top, left + width, top + height });
	}

	// The block of a pixel, nullptr when it only has a single color
	static const uint8_t* ReadBlock(const HdLayer* layer, int32_t x, int32_t y, uint8_t pixel, int32_t* stride)
	{
		const size_t position = (size_t)y * layer->Width + x;
		if (layer->Valid[position] == HdLayer::Nothing || layer->Expected[position] != pixel)
			return nullptr;

		if (layer->Valid[position] != HdLayer::Own)
			return HdLandscape::ReadBlock(*layer, x, y, stride);

		*stride = layer->GetStride();
		return layer->GetBlock(x, y);
	}

	static void Finish(HdLayer* layer, size_t position, uint8_t pixel)
	{
		layer->Expected[position] = pixel;
		layer->Valid[position] = HdLayer::Own;
		layer->Haze[position] = 0;
		layer->Fog[position] = 0;
	}

	static void Copy(HdLayer* target, const Place& to, const HdLayer* source, const Place& from, int32_t width, int32_t height)
	{
		const int32_t scale = HdLayer::Scale;
		for (int32_t y = 0; y < height; ++y)
		{
			const uint8_t* pixels = from.Pixels + y * from.Stride;
			const size_t sourcePosition = (size_t)(from.Y + y) * source->Width + from.X;
			const size_t position = (size_t)(to.Y + y) * target->Width + to.X;
			const uint8_t* valid = &source->Valid[sourcePosition];
			const bool isWhole = memcmp(&source->Expected[sourcePosition], pixels, width) == 0 && valid[0] == HdLayer::Own && memcmp(valid, valid + 1, (size_t)width - 1) == 0;
			if (isWhole)
			{
				const uint8_t* block = source->GetBlock(from.X, from.Y + y);
				uint8_t* output = target->GetBlock(to.X, to.Y + y);
				for (int32_t row = 0; row < scale; ++row)
					memcpy(output + (size_t)row * target->GetStride(), block + (size_t)row * source->GetStride(), (size_t)width * scale);

				memcpy(&target->Expected[position], pixels, width);
				memset(&target->Valid[position], HdLayer::Own, width);
				memset(&target->Haze[position], 0, width);
				memset(&target->Fog[position], 0, width);
				continue;
			}

			for (int32_t x = 0; x < width; ++x)
			{
				int32_t stride = 0;
				const uint8_t* block = valid[x] == HdLayer::Nothing ? nullptr : ReadBlock(source, from.X + x, from.Y + y, pixels[x], &stride);
				if (block == nullptr)
				{
					target->Valid[position + x] = HdLayer::Nothing;
					continue;
				}

				uint8_t* output = target->GetBlock(to.X + x, to.Y + y);
				for (int32_t row = 0; row < scale; ++row)
					memcpy(output + (size_t)row * target->GetStride(), block + (size_t)row * stride, scale);

				Finish(target, position + x, pixels[x]);
			}
		}

		target->Include(to.X, to.Y, to.X + width, to.Y + height);
	}

	// Pixels of the key let the ones below through, pixels of the shade change their color
	// The result has a bit for every pixel of a block that hides what is below it, nullptr when no picture has blocks
	static const uint16_t* Compose(const Place& to, const Place& from, int32_t width, int32_t height, const uint8_t* table, int32_t shade, int32_t key)
	{
		const HdLayer* source = IsReversed(to, from) ? nullptr : GetSource(from, width, height);
		LogKeys(from.Canvas, key, shade);
		HdLayer* target = GetTarget(to, source != nullptr);
		if (target == nullptr || (source == nullptr && target->IsEmpty()))
			return nullptr;

		static std::vector<uint16_t> covered;
		covered.assign((size_t)width * height, 0);
		const int32_t scale = HdLayer::Scale;
		bool isAny = false;
		for (int32_t y = 0; y < height; ++y)
		{
			const uint8_t* pixels = from.Pixels + y * from.Stride;
			const uint8_t* below = to.Pixels + y * to.Stride;
			const size_t position = (size_t)(to.Y + y) * target->Width + to.X;
			for (int32_t x = 0; x < width; ++x)
			{
				int32_t stride = 0;
				const uint8_t pixel = pixels[x];
				const uint8_t* block = source ? ReadBlock(source, from.X + x, from.Y + y, pixel, &stride) : nullptr;
				if (block == nullptr && pixel == key)
					continue;

				const uint8_t after = pixel == key ? below[x] : (pixel == shade ? table[below[x]] : pixel);
				if (block == nullptr && pixel != shade)
				{
					covered[(size_t)y * width + x] = 0xFFFF;
					target->Valid[position + x] = HdLayer::Nothing;
					continue;
				}

				int32_t belowStride = 0;
				const uint8_t* belowBlock = ReadBlock(target, to.X + x, to.Y + y, below[x], &belowStride);
				if (block == nullptr && belowBlock == nullptr)
				{
					target->Valid[position + x] = HdLayer::Nothing;
					continue;
				}

				uint8_t result[4][4];
				bool isChanged = false;
				for (int32_t row = 0; row < scale; ++row)
				{
					for (int32_t i = 0; i < scale; ++i)
					{
						const uint8_t under = belowBlock ? belowBlock[(size_t)row * belowStride + i] : below[x];
						const uint8_t color = block ? block[(size_t)row * stride + i] : pixel;
						result[row][i] = color == key ? under : (color == shade ? table[under] : color);
						isChanged |= color != key;
						covered[(size_t)y * width + x] |= (uint16_t)((color != key && color != shade) << (row * scale + i));
					}
				}

				if (!isChanged && pixel == key)
					continue;

				uint8_t* output = target->GetBlock(to.X + x, to.Y + y);
				for (int32_t row = 0; row < scale; ++row)
					memcpy(output + (size_t)row * target->GetStride(), result[row], scale);

				Finish(target, position + x, after);
				isAny = true;
			}
		}

		if (isAny)
			target->Include(to.X, to.Y, to.X + width, to.Y + height);

		return covered.data();
	}

	bool BeforeCopy(const uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height)
	{
		if (!IsEnabled || width <= 0 || height <= 0)
			return false;

		std::lock_guard<std::recursive_mutex> lock(Mutex);
		const Place to = Locate(destination, destinationPitch, width, height);
		if (!to.IsKnown())
			return FindCanvas(destination) != nullptr;

		// From one surface to another, and the landscape
		const Place from = Locate(source, sourcePitch, width, height);
		if (to.Surface && (from.Surface || !from.IsKnown()) && destinationPitch > 0 && sourcePitch > 0)
			return false;

		const HdLayer* sourceLayer = IsReversed(to, from) ? nullptr : GetSource(from, width, height);
		LogKeys(from.Canvas, -1, -1);
		HdLayer* target = GetTarget(to, sourceLayer != nullptr);
		if (sourceLayer == nullptr || sourceLayer == target)
			Clear(target, to.X, to.Y, width, height);
		else
			Copy(target, to, sourceLayer, from, width, height);

		if (to.Surface && from.Canvas)
			MenuBackground::BeforeCopy(to.Surface, to.X, to.Y, width, height, IsReversed(to, from) ? from.Pixels + (ptrdiff_t)(height - 1) * from.Stride : from.Pixels, IsReversed(to, from) ? -from.Stride : from.Stride);

		return true;
	}

	// Replacements of the functions of the game

	typedef uint8_t*(__stdcall* CreateBitmapFunction)(int32_t width, int32_t height, int32_t bits, int32_t colors, int32_t hasPixels);
	typedef void(__cdecl* FreeFunction)(void* memory);
	typedef int32_t(__stdcall* CopyWithKeyFunction)(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height, uint32_t key);
	typedef int32_t(__stdcall* CopyWithShadeFunction)(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height, const uint8_t* table, uint32_t shade, int32_t key);
	typedef int32_t(__stdcall* DrawSpriteFunction)(uint8_t* destination, int32_t pitch, const Frame* frame, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* table, const uint8_t* mask, int32_t maskPitch, int32_t maskX, int32_t maskY);
	typedef int32_t(__stdcall* MakeSpriteFunction)(const Frame** result, const uint8_t* header, const uint8_t* pixels, uint32_t key);
	typedef int32_t(__stdcall* MakeColoredSpriteFunction)(const Frame** result, const uint8_t* header, const uint8_t* pixels, uint32_t firstColor, uint32_t colorCount, uint32_t key);
	typedef int32_t(__stdcall* DrawAnimationFunction)(const uint8_t* player);
	typedef int32_t(__fastcall* DrawCharacterFunction)(uint8_t* font, void* unused, const uint8_t* character, int32_t color);

	static CreateBitmapFunction MakeBitmap;
	static FreeFunction Free;
	static CopyWithKeyFunction CopyWithKey;
	static CopyWithShadeFunction CopyWithShade;
	static DrawSpriteFunction DrawSprite;
	static MakeSpriteFunction MakeSprite;
	static MakeColoredSpriteFunction MakeColoredSprite;
	static DrawAnimationFunction DrawAnimation;
	static DrawCharacterFunction DrawCharacter;

	// While a character is drawn
	static uint8_t* CurrentFont = nullptr;
	static uint8_t CurrentCharacter;
	static int32_t CurrentColor;

	static uint8_t* __stdcall CreateBitmapHook(int32_t width, int32_t height, int32_t bits, int32_t colors, int32_t hasPixels)
	{
		uint8_t* header = MakeBitmap(width, height, bits, colors, hasPixels);
		if (header && hasPixels && bits == 8)
		{
			std::lock_guard<std::recursive_mutex> lock(Mutex);
			Register(header, nullptr);
		}

		return header;
	}

	static void __cdecl FreeHook(void* memory)
	{
		if (memory)
		{
			std::lock_guard<std::recursive_mutex> lock(Mutex);
			const uint8_t* start = (const uint8_t*)memory;
			const auto iterator = Canvases.lower_bound(start);
			if (iterator != Canvases.end() && iterator->second.Header >= start && iterator->second.Header < start + 0x40)
				Canvases.erase(iterator);
		}

		Free(memory);
	}

	static int32_t __stdcall CopyWithKeyHook(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height, uint32_t key)
	{
		if (width > 0 && height > 0)
		{
			std::lock_guard<std::recursive_mutex> lock(Mutex);
			const Place to = Locate(destination, destinationPitch, width, height);
			const Place from = Locate(source, sourcePitch, width, height);
			if (to.IsKnown() && from.IsKnown())
			{
				if (CurrentFont && from.Canvas)
				{
					if (HdLayer* layer = StartDrawing(*from.Canvas, true))
						HdFonts::DrawCharacter(CurrentFont, CurrentCharacter, CurrentColor, *layer, from.X, from.Y, width, height, from.Pixels, from.Stride, (uint8_t)key);
				}

				const uint16_t* covered = Compose(to, from, width, height, nullptr, -1, (uint8_t)key);
				if (to.Surface && !IsReversed(to, from))
					MenuBackground::OnDrawBitmap(to.Surface, to.X, to.Y, width, height, from.Pixels, from.Stride, (uint8_t)key, -1, covered);
			}
		}

		return CopyWithKey(destination, destinationPitch, source, sourcePitch, width, height, key);
	}

	static int32_t __stdcall CopyWithShadeHook(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height, const uint8_t* table, uint32_t shade, int32_t key)
	{
		if (width > 0 && height > 0 && table != nullptr)
		{
			std::lock_guard<std::recursive_mutex> lock(Mutex);
			const Place to = Locate(destination, destinationPitch, width, height);
			const Place from = Locate(source, sourcePitch, width, height);
			if (to.IsKnown() && from.IsKnown())
			{
				const uint16_t* covered = Compose(to, from, width, height, table, (uint8_t)shade, key == -1 ? -1 : (uint8_t)key);
				if (to.Surface)
					MenuBackground::OnShade(to.Surface, to.X, to.Y, width, height, table, IsReversed(to, from) ? nullptr : from.Pixels, from.Stride, (uint8_t)shade);

				if (to.Surface && !IsReversed(to, from))
					MenuBackground::OnDrawBitmap(to.Surface, to.X, to.Y, width, height, from.Pixels, from.Stride, key == -1 ? -1 : (uint8_t)key, (uint8_t)shade, covered);
			}
		}

		return CopyWithShade(destination, destinationPitch, source, sourcePitch, width, height, table, shade, key);
	}

	static int32_t __stdcall DrawSpriteHook(uint8_t* destination, int32_t pitch, const Frame* frame, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* table, const uint8_t* mask, int32_t maskPitch, int32_t maskX, int32_t maskY)
	{
		const auto draw = [&]() { return DrawSprite(destination, pitch, frame, x, y, width, height, table, mask, maskPitch, maskX, maskY); };
		if (width <= 0 || height <= 0 || frame == nullptr)
			return draw();

		std::lock_guard<std::recursive_mutex> lock(Mutex);
		const Place to = Locate(destination, pitch, width, height);
		const Picture* picture = to.IsKnown() && to.Direction >= 0 ? HdSprites::FindPicture(frame) : nullptr;
		if (picture == nullptr || x < 0 || y < 0 || x + width > picture->Original.Width || y + height > picture->Original.Height)
		{
			if (to.Canvas)
				StartDrawing(*to.Canvas, false);

			return draw();
		}

		static std::vector<uint8_t> before;
		static std::vector<uint8_t> visible;
		before.resize((size_t)width * height);
		for (int32_t row = 0; row < height; ++row)
			memcpy(&before[(size_t)row * width], to.Pixels + row * to.Stride, width);

		HdLayer* layer = GetTarget(to, true);
		const int32_t result = draw();

		HdCompose::Drawing drawing = {};
		drawing.Picture = picture;
		drawing.ColorTable = table;
		drawing.SourceX = x;
		drawing.SourceY = y;
		drawing.Width = width;
		drawing.Height = height;
		drawing.Before = before.data();
		drawing.After = to.Pixels;
		drawing.AfterStride = to.Stride;
		HdSprites::LayerTarget target = { *layer, to.X, to.Y };
		if (HdCompose::Repeat(drawing, false, visible, target) != HdCompose::Result::Nothing)
			layer->Include(to.X, to.Y, to.X + width, to.Y + height);

		if (to.Surface)
			MenuBackground::OnDrawSprite(to.Surface, to.X, to.Y, width, height, frame, x, y, &picture->Detailed);

		return result;
	}

	static void AddAnimation(Surface* surface, int32_t x, int32_t y, int32_t width, int32_t height);

	// The animations of the menus are unpacked right into the surface
	static int32_t __stdcall DrawAnimationHook(const uint8_t* player)
	{
		const int32_t result = DrawAnimation(player);
		if (result != 0 || ReadInt(player, 0x30) == 0)
			return result;

		const int32_t x = ReadInt(player, 0x00);
		const int32_t y = ReadInt(player, 0x04);
		const int32_t width = ReadInt(player, 0x08);
		const int32_t height = ReadInt(player, 0x0C);
		uint8_t* pixels = (uint8_t*)ReadInt(player, 0x38);
		std::lock_guard<std::recursive_mutex> lock(Mutex);
		Surface* surface = Surface::FindByPixel(pixels);
		if (surface == nullptr || surface->BitsPerPixel != 8 || x < 0 || y < 0 || width <= 0 || height <= 0 || x + width > (int32_t)surface->Width || y + height > (int32_t)surface->Height)
			return result;

		AddAnimation(surface, x, y, width, height);
		MenuBackground::OnAnimation(surface, x, y, width, height);
		return result;
	}

	static void AddAnimation(Surface* surface, int32_t x, int32_t y, int32_t width, int32_t height)
	{
		if (LogFile == nullptr && KnownSizes.find(SizeKey(width, height)) == KnownSizes.end())
			return;

		// The archive has the lower row first
		static std::vector<uint8_t> copy;
		Canvas canvas = {};
		canvas.Width = width;
		canvas.Height = height;
		canvas.Pitch = (width + 3) & ~3;
		canvas.IsBottomUp = true;
		copy.assign(canvas.GetSize(), 0);
		canvas.Pixels = copy.data();
		const Place place = { surface, nullptr, x, y, 1, surface->SurfaceBuffer + (size_t)y * surface->Stride + x, (int32_t)surface->Stride };
		for (int32_t row = 0; row < height; ++row)
			memcpy(canvas.GetUpperRow() + row * canvas.GetStride(), place.Pixels + row * place.Stride, width);

		const HdLayer* picture = FindPicture(canvas, true);
		if (picture)
		{
			Place from = place;
			from.X = 0;
			from.Y = 0;
			Copy(&surface->GetHdLayer(), place, picture, from, width, height);
		}
	}

	// The captions of the buttons are texts at first
	static void AddSprite(const Frame* frame, const uint8_t* header, const uint8_t* pixels, uint32_t key)
	{
		if (frame == nullptr)
			return;

		std::lock_guard<std::recursive_mutex> lock(Mutex);
		Canvas* canvas = Register(header, pixels);
		if (canvas == nullptr || !canvas->Layer || canvas->Layer->IsEmpty() || frame->X < 0 || frame->Y < 0 || frame->X + frame->Width > canvas->Width || frame->Y + frame->Height > canvas->Height)
			return;

		Picture picture;
		if (!picture.Original.Decode(frame))
			return;

		const int32_t scale = HdLayer::Scale;
		const HdLayer* layer = canvas->Layer.get();
		picture.Detailed.Create(frame->Width * scale, frame->Height * scale);
		for (int32_t y = 0; y < frame->Height; ++y)
		{
			const uint8_t* row = canvas->GetUpperRow() + (frame->Y + y) * canvas->GetStride() + frame->X;
			for (int32_t x = 0; x < frame->Width; ++x)
			{
				int32_t stride = 0;
				const uint8_t* block = ReadBlock(layer, frame->X + x, frame->Y + y, row[x], &stride);
				for (int32_t i = 0; i < scale * scale; ++i)
				{
					const uint8_t color = block ? block[(size_t)(i / scale) * stride + i % scale] : row[x];
					const size_t position = (size_t)(y * scale + i / scale) * picture.Detailed.Width + x * scale + i % scale;
					picture.Detailed.Pixels[position] = color;
					picture.Detailed.Opaque[position] = color != (uint8_t)key;
				}
			}
		}

		HdSprites::AddPicture(frame, std::move(picture));
	}

	static int32_t __stdcall MakeSpriteHook(const Frame** result, const uint8_t* header, const uint8_t* pixels, uint32_t key)
	{
		const int32_t status = MakeSprite(result, header, pixels, key);
		if (status == 0)
			AddSprite(*result, header, pixels, key);

		return status;
	}

	static int32_t __stdcall MakeColoredSpriteHook(const Frame** result, const uint8_t* header, const uint8_t* pixels, uint32_t firstColor, uint32_t colorCount, uint32_t key)
	{
		const int32_t status = MakeColoredSprite(result, header, pixels, firstColor, colorCount, key);
		if (status == 0)
			AddSprite(*result, header, pixels, key);

		return status;
	}

	static int32_t __fastcall DrawCharacterHook(uint8_t* font, void* unused, const uint8_t* character, int32_t color)
	{
		std::lock_guard<std::recursive_mutex> lock(Mutex);
		CurrentFont = character ? font : nullptr;
		CurrentCharacter = character ? *character : 0;
		CurrentColor = color;
		const int32_t result = DrawCharacter(font, unused, character, color);
		CurrentFont = nullptr;
		return result;
	}

	// Functions that keep running as they are, but have the size of the bitmaps

	enum class Watched : uint32_t {
		Fill,
		TwoBitmaps, // The first and the fifth argument
		OneBitmap, // The first argument
		FourthArgument,
		Pixels // Returns the address of the pixels, many callers fill the whole bitmap themselves then
	};

	// "rep stosd" right after the call
	static bool IsFilledBy(const uint8_t* caller)
	{
		for (int32_t i = 0; i < 32; ++i)
		{
			if (caller[i] == 0xF3 && caller[i + 1] == 0xAB)
				return true;
		}

		return false;
	}

	static void __cdecl OnCall(Watched watched, const uint32_t* arguments)
	{
		if (watched == Watched::Pixels && !IsFilledBy((const uint8_t*)arguments[-1]))
			return;

		std::lock_guard<std::recursive_mutex> lock(Mutex);
		if (watched == Watched::FourthArgument)
		{
			Register((const uint8_t*)arguments[3], (const uint8_t*)arguments[4]);
			return;
		}

		Canvas* canvas = Register((const uint8_t*)arguments[0], watched == Watched::Pixels ? nullptr : (const uint8_t*)arguments[1]);
		if (watched == Watched::TwoBitmaps)
			Register((const uint8_t*)arguments[4], (const uint8_t*)arguments[5]);

		// What is around the characters would stay otherwise: those pixels have the color of the filling already
		if (watched == Watched::Pixels && canvas && canvas->IsDrawn)
			Clear(canvas->Layer.get(), 0, 0, canvas->Width, canvas->Height);

		// The decoder of the animations starts with this
		if (watched == Watched::Fill && canvas && canvas->IsDrawn)
			Clear(canvas->Layer.get(), (int32_t)arguments[2], (int32_t)arguments[3], (int32_t)arguments[4], (int32_t)arguments[5]);
	}

	static uint8_t* Code = nullptr;

	static void Put(std::initializer_list<uint8_t> bytes)
	{
		for (uint8_t byte : bytes)
			*Code++ = byte;
	}

	static void PutValue(uint8_t instruction, uint32_t value)
	{
		*Code++ = instruction;
		memcpy(Code, &value, sizeof(value));
		Code += sizeof(value);
	}

	static void PutJump(uint8_t instruction, uint32_t target)
	{
		PutValue(instruction, target - ((uint32_t)Code + 5));
	}

	// The start of the function, continues in the function
	static void* Keep(uint32_t address, uint32_t size)
	{
		uint8_t* start = Code;
		memcpy(Code, (const void*)address, size);
		Code += size;
		PutJump(0xE9, address + size);
		return start;
	}

	template<class Function>
	static bool Replace(uint32_t address, uint32_t size, Function hook, Function* original)
	{
		*original = (Function)Keep(address, size);
		return Detour::Create(address, size, (unsigned long)hook);
	}

	static bool Watch(uint32_t address, uint32_t size, Watched watched)
	{
		const uint8_t* start = Code;
		Put({ 0x60, 0x9C }); // pushad, pushfd
		Put({ 0x8D, 0x44, 0x24, 0x28 }); // lea eax, [esp + 0x28]
		Put({ 0x50 }); // push eax
		PutValue(0x68, (uint32_t)watched); // push
		PutJump(0xE8, (uint32_t)OnCall); // call
		Put({ 0x83, 0xC4, 0x08 }); // add esp, 8
		Put({ 0x9D, 0x61 }); // popfd, popad
		Keep(address, size);
		return Detour::Create(address, size, (unsigned long)start);
	}

	static void LoadPack(const wchar_t* path)
	{
		if (!Pack.Open(path) || Pack.GetScale() < HdLayer::Scale)
		{
			GetLogger()->Warning("%s %s\n", __FUNCTION__, "hd\\pictures.hdp is missing or damaged");
			return;
		}

		for (const HdPack::Entry& entry : Pack.Entries)
		{
			Replacements[entry.Hash].Entry = entry;
			KnownSizes.insert(SizeKey(entry.Width, entry.Height));
		}

		GetLogger()->Informational("%s %u %s\n", __FUNCTION__, (uint32_t)Replacements.size(), "pictures have a high resolution version");
	}
}

HdInterfacePatch::HdInterfacePatch()
{
	GetLogger()->Informational("Constructing %s\n", __func__);

	CreateBitmapAddress = 0;
	FreeAddress = 0;
	FillBitmapAddress = 0;
	CopyBitmapAddress = 0;
	CopyBitmapWithKeyAddress = 0;
	DrawSpriteOnBitmapAddress = 0;
	CopyGlassAddress = 0;
	CopyAnimationAddress = 0;
	CopyWithKeyAddress = 0;
	CopyWithShadeAddress = 0;
	DrawSpriteAddress = 0;
	MakeSpriteAddress = 0;
	MakeColoredSpriteAddress = 0;
	DrawCharacterAddress = 0;
	DrawAnimationAddress = 0;
	GetPixelsAddress = 0;
	LogPictures = false;
}

bool HdInterfacePatch::Validate()
{
	return CreateBitmapAddress != 0 && FreeAddress != 0 && FillBitmapAddress != 0 && CopyBitmapAddress != 0 && CopyBitmapWithKeyAddress != 0
		&& DrawSpriteOnBitmapAddress != 0 && CopyGlassAddress != 0 && CopyAnimationAddress != 0 && CopyWithKeyAddress != 0 && CopyWithShadeAddress != 0
		&& DrawSpriteAddress != 0 && MakeSpriteAddress != 0 && MakeColoredSpriteAddress != 0 && DrawCharacterAddress != 0 && DrawAnimationAddress != 0 && GetPixelsAddress != 0;
}

bool HdInterfacePatch::Apply()
{
	using namespace HdInterface;

	GetLogger()->Informational("%s\n", __FUNCTION__);

	if (LogPictures)
		fopen_s(&LogFile, "hd\\pictures.txt", "w");

	LoadPack(L"hd\\pictures.hdp");
	HdFonts::Initialize(LogPictures);

	Code = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
	if (Code == nullptr)
		return false;

	// The sizes are whole instructions
	IsEnabled = Replace(CreateBitmapAddress, 6, CreateBitmapHook, &MakeBitmap)
		&& Replace(FreeAddress, 6, FreeHook, &Free)
		&& Replace(CopyWithKeyAddress, 6, CopyWithKeyHook, &CopyWithKey)
		&& Replace(CopyWithShadeAddress, 7, CopyWithShadeHook, &CopyWithShade)
		&& Replace(DrawSpriteAddress, 6, DrawSpriteHook, &DrawSprite)
		&& Replace(MakeSpriteAddress, 6, MakeSpriteHook, &MakeSprite)
		&& Replace(MakeColoredSpriteAddress, 6, MakeColoredSpriteHook, &MakeColoredSprite)
		&& Replace(DrawCharacterAddress, 6, DrawCharacterHook, &DrawCharacter)
		&& Replace(DrawAnimationAddress, 5, DrawAnimationHook, &DrawAnimation)
		&& Watch(FillBitmapAddress, 5, Watched::Fill)
		&& Watch(CopyBitmapAddress, 6, Watched::TwoBitmaps)
		&& Watch(CopyBitmapWithKeyAddress, 9, Watched::TwoBitmaps)
		&& Watch(DrawSpriteOnBitmapAddress, 6, Watched::OneBitmap)
		&& Watch(CopyGlassAddress, 5, Watched::FourthArgument)
		&& Watch(CopyAnimationAddress, 5, Watched::FourthArgument)
		&& Watch(GetPixelsAddress, 6, Watched::Pixels);

	return IsEnabled;
}
