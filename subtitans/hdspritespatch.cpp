#include "subtitans.h"
#include "surface.h"
#include "hdpack.h"
#include "hdcompose.h"
#include "hdlandscape.h"
#include "hdspritespatch.h"
#include "inbetweenframes.h"
#include "hdinterface.h"

#include <cstdio>
#include <deque>
#include <memory>
#include <unordered_map>
#include <unordered_set>

using Sprites::Frame;
using Sprites::Image;
using Sprites::Picture;

namespace HdSprites {
	struct Replacement {
		HdPack::Entry Entry;
		HdPack* Pack; // nullptr for the frames the game has made itself
		bool IsDecoded;
		bool IsUsable;
		uint32_t LastUse;
		Picture Picture;
	};

	// Decoded sprites that haven't been drawn for a while are thrown away when there's more than this
	constexpr size_t LargestDecodedSize = 192 * 1024 * 1024;
	constexpr uint32_t WhileInUses = 20000;

	// The hash of a frame takes long compared to drawing it. The same address usually holds the same frame as before
	struct SeenFrame {
		std::vector<uint8_t> Data;
		Replacement* Replacement;
	};

	constexpr size_t LargestSeenSize = 32 * 1024 * 1024;

	static std::unordered_map<const Frame*, SeenFrame> SeenFrames;
	static size_t SeenSize = 0;

	static HdPack Pack;
	static HdPack InterfacePack;

	// Texts, the oldest ones are thrown away when there are more than this
	constexpr size_t LargestMadeSize = 32 * 1024 * 1024;
	static std::deque<uint64_t> MadeFrames;
	static size_t MadeSize = 0;
	static size_t DecodedSize = 0;
	static uint32_t Uses = 0;
	static std::unordered_map<uint64_t, std::unique_ptr<Replacement>> Replacements;
	static std::unordered_set<uint64_t> KnownShapes; // Quick rejection of the sprites without replacement
	static bool IsLogging = false;
	static std::unordered_set<uint64_t> LoggedFrames;

	// Memory of the game
	static const int32_t* ClipRectangle = nullptr;
	static uint8_t* const* SurfaceBuffer = nullptr;
	static const int32_t* SurfacePitch = nullptr;
	static const int32_t* IsZoomed = nullptr;

	// The sprite that's being drawn
	static Surface* Target = nullptr;
	static RECT Area; // On the surface
	static HdCompose::Drawing Current;
	static bool CanBeShade;
	static std::vector<uint8_t> Before;

	static uint64_t Shape(uint32_t size, int32_t width, int32_t height)
	{
		return ((uint64_t)size << 32) | ((uint32_t)(width & 0xFFFF) << 16) | (uint32_t)(height & 0xFFFF);
	}

	void Shrink(Image* image)
	{
		Image result;
		result.Create(image->Width / 2, image->Height / 2);
		for (int32_t y = 0; y < result.Height; ++y)
		{
			for (int32_t x = 0; x < result.Width; ++x)
			{
				int32_t count = 0;
				size_t last = 0;
				for (int32_t i = 0; i < 4; ++i)
				{
					const size_t position = (size_t)(y * 2 + (i >> 1)) * image->Width + x * 2 + (i & 1);
					if (image->Opaque[position])
					{
						last = position;
						++count;
					}
				}

				if (count >= 2)
				{
					result.Pixels[(size_t)y * result.Width + x] = image->Pixels[last];
					result.Opaque[(size_t)y * result.Width + x] = 1;
				}
			}
		}

		*image = std::move(result);
	}

	static void ThrowUnusedAway()
	{
		for (auto& item : Replacements)
		{
			Replacement* replacement = item.second.get();
			if (!replacement->IsDecoded || !replacement->IsUsable || replacement->Pack == nullptr || Uses - replacement->LastUse < WhileInUses)
				continue;

			DecodedSize -= replacement->Picture.Original.GetSize() + replacement->Picture.Detailed.GetSize();
			replacement->Picture = Picture();
			replacement->IsDecoded = false;
		}
	}

	static Replacement* FindReplacement(const Frame* frame)
	{
		SeenFrame& seen = SeenFrames[frame];
		if (seen.Data.size() == frame->Size && memcmp(seen.Data.data(), frame, frame->Size) == 0)
			return seen.Replacement;

		const auto iterator = Replacements.find(HdPack::Hash((const uint8_t*)frame, frame->Size));
		Replacement* replacement = iterator != Replacements.end() ? iterator->second.get() : nullptr;

		SeenSize += frame->Size;
		SeenSize -= seen.Data.size();
		seen.Data.assign((const uint8_t*)frame, (const uint8_t*)frame + frame->Size);
		seen.Replacement = replacement;
		if (SeenSize > LargestSeenSize)
		{
			SeenFrames.clear();
			SeenSize = 0;
		}

		return replacement;
	}

	const Picture* FindPicture(const Frame* frame)
	{
		if (KnownShapes.find(Shape(frame->Size, frame->Width, frame->Height)) == KnownShapes.end())
			return nullptr;

		Replacement* replacement = FindReplacement(frame);
		if (replacement == nullptr)
			return nullptr;

		replacement->LastUse = ++Uses;
		if (!replacement->IsDecoded)
		{
			static uint32_t lastCleaning = 0;
			if (DecodedSize > LargestDecodedSize && Uses - lastCleaning >= WhileInUses / 4)
			{
				lastCleaning = Uses;
				ThrowUnusedAway();
			}

			static std::vector<uint8_t> data;
			const HdPack::Entry& entry = replacement->Entry;
			HdPack& pack = *replacement->Pack;
			replacement->IsDecoded = true;
			replacement->IsUsable = entry.Width == frame->Width && entry.Height == frame->Height
				&& replacement->Picture.Original.Decode(frame) && pack.Read(entry, &data)
				&& replacement->Picture.Detailed.Decode(data.data(), data.size(), entry.Width * pack.GetScale(), entry.Height * pack.GetScale());

			if (replacement->IsUsable && HdLayer::Scale < pack.GetScale())
				Shrink(&replacement->Picture.Detailed);

			if (replacement->IsUsable)
				DecodedSize += replacement->Picture.Original.GetSize() + replacement->Picture.Detailed.GetSize();
			else
				GetLogger()->Warning("%s %s\n", __FUNCTION__, "a sprite can't be decoded");
		}

		return replacement->IsUsable ? &replacement->Picture : nullptr;
	}

	void AddPicture(const Frame* frame, Picture&& picture)
	{
		const uint64_t hash = HdPack::Hash((const uint8_t*)frame, frame->Size);
		std::unique_ptr<Replacement>& replacement = Replacements[hash];
		if (replacement)
			return;

		replacement.reset(new Replacement());
		replacement->IsDecoded = true;
		replacement->IsUsable = true;
		replacement->Picture = std::move(picture);
		KnownShapes.insert(Shape(frame->Size, frame->Width, frame->Height));
		MadeFrames.push_back(hash);
		MadeSize += replacement->Picture.Original.GetSize() + replacement->Picture.Detailed.GetSize();
		while (MadeSize > LargestMadeSize && MadeFrames.size() > 1)
		{
			const auto oldest = Replacements.find(MadeFrames.front());
			MadeSize -= oldest->second->Picture.Original.GetSize() + oldest->second->Picture.Detailed.GetSize();
			Replacements.erase(oldest);
			MadeFrames.pop_front();
		}

		// They point to the replacements, and to the missing ones too
		SeenFrames.clear();
		SeenSize = 0;
	}

	static void Log(const Frame* frame, const uint8_t* colorTable, uint32_t mode)
	{
		if (frame->Size < sizeof(Frame) || frame->Size > 0x400000)
			return;

		const uint64_t hash = HdPack::Hash((const uint8_t*)frame, frame->Size);
		if (!LoggedFrames.insert(hash ^ ((uint64_t)mode << 48)).second)
			return;

		FILE* file = nullptr;
		if (fopen_s(&file, "hd\\seen.txt", "a") != 0 || file == nullptr)
			return;

		fprintf(file, "%016llx size=%u frame=%ix%i at %i,%i canvas=%ux%u flags=%x table=%i mode=%04x screen=%i,%i\n", hash, frame->Size, frame->Width, frame->Height,
			frame->X, frame->Y, frame->CanvasWidth, frame->CanvasHeight, frame->Flags, colorTable != nullptr, mode, (int)ClipRectangle[0], (int)ClipRectangle[1]);
		fclose(file);
	}

	// How the game draws the layer of the sprite: 0x04 and 0x10 change the colours of what is below it, 0x100 draws a single colour
	static uint32_t DrawMode(const uint8_t* stack)
	{
		const uint8_t* sprite = *(const uint8_t* const*)(stack - 0x28);
		const uint8_t* layers = *(const uint8_t* const*)(sprite + 0xA4);
		return *(const uint16_t*)(layers + *(const int32_t*)(stack - 0x48) * 4 + 2);
	}

	bool LayerTarget::Locate(int32_t x, int32_t y, uint8_t before, HdCompose::Blocks* blocks)
	{
		const size_t position = (size_t)(Top + y) * Layer.Width + Left + x;
		blocks->Output = Layer.GetBlock(Left + x, Top + y);
		blocks->OutputStride = Layer.GetStride();
		blocks->Below = nullptr;
		blocks->BelowStride = 0;
		if (Layer.Expected[position] == before && Layer.Valid[position] != HdLayer::Nothing)
			blocks->Below = HdLandscape::ReadBlock(Layer, Left + x, Top + y, &blocks->BelowStride);

		return true;
	}

	void LayerTarget::Finish(int32_t x, int32_t y, uint8_t after)
	{
		const size_t position = (size_t)(Top + y) * Layer.Width + Left + x;
		Layer.Expected[position] = after;
		Layer.Valid[position] = HdLayer::Own;
		Layer.Haze[position] = 0;
		Layer.Fog[position] = 0;
	}

	// Shadows: the game puts the landscape there again, with the colors of a table

	struct KnownShape {
		std::vector<uint8_t> Data;
		Image Shape;
		bool IsUsable;
	};
	static std::unordered_map<const Frame*, KnownShape> KnownShadows;
	static size_t KnownShadowsSize = 0;
	static const Frame* Shadow = nullptr; // That is being drawn
	static bool IsShadowWithoutPicture = false;

	static const Image* FindShape(const Frame* frame)
	{
		constexpr size_t LargestSize = 8 * 1024 * 1024;
		if (KnownShadowsSize > LargestSize)
		{
			KnownShadows.clear();
			KnownShadowsSize = 0;
		}

		KnownShape& known = KnownShadows[frame];
		if (known.Data.size() != frame->Size || memcmp(known.Data.data(), frame, frame->Size) != 0)
		{
			known.Data.assign((const uint8_t*)frame, (const uint8_t*)frame + frame->Size);
			known.IsUsable = known.Shape.Decode(frame);
			KnownShadowsSize += known.Data.size() + known.Shape.GetSize();
		}

		return known.IsUsable ? &known.Shape : nullptr;
	}

	static bool PutShadow(HdLayer& layer, LayerTarget& target)
	{
		const Image* shape = Shadow && Current.ShadeTable ? FindShape(Shadow) : nullptr;
		if (layer.LandscapeView.Generation == 0 || (shape == nullptr && !IsShadowWithoutPicture))
			return false;

		if (shape && (Current.SourceX + Current.Width > shape->Width || Current.SourceY + Current.Height > shape->Height))
			return false;

		const int32_t width = Current.Width;
		const int32_t height = Current.Height;
		const uint8_t* table = Current.ShadeTable;

		// With one more pixel on every side
		static std::vector<uint8_t> visible;
		const int32_t stride = width + 2;
		visible.assign((size_t)stride * (height + 2), 0);

		uint8_t color;
		const uint8_t* block;
		int32_t blockStride;
		int32_t drawn = 0;
		for (int32_t y = 0; y < height; ++y)
		{
			const uint8_t* opaque = shape ? &shape->Opaque[(size_t)(Current.SourceY + y) * shape->Width + Current.SourceX] : nullptr;
			const uint8_t* before = Current.Before + (size_t)y * width;
			const uint8_t* after = Current.After + (size_t)y * Current.AfterStride;
			for (int32_t x = 0; x < width; ++x)
			{
				if ((opaque ? opaque[x] : after[x] != before[x]) && HdLandscape::ReadLandscape(layer, Area.left + x, Area.top + y, &color, &block, &blockStride) && table[color] == after[x])
				{
					visible[(size_t)(y + 1) * stride + x + 1] = 1;
					++drawn;
				}
			}
		}

		if (drawn == 0)
			return false;

		if (shape == nullptr)
		{
			// Colors that stay the same in the shadow. There are changes around them
			for (int32_t y = 0; y < height; ++y)
			{
				for (int32_t x = 0; x < width; ++x)
				{
					uint8_t* here = &visible[(size_t)(y + 1) * stride + x + 1];
					const int32_t around = (here[-1] & 1) + (here[1] & 1) + (here[-stride] & 1) + (here[stride] & 1) + (here[-stride - 1] & 1) + (here[-stride + 1] & 1) + (here[stride - 1] & 1) + (here[stride + 1] & 1);
					if (!*here && around > 4 && HdLandscape::ReadLandscape(layer, Area.left + x, Area.top + y, &color, &block, &blockStride) && table[color] == Current.After[(size_t)y * Current.AfterStride + x])
						*here = 2;
				}
			}

			for (uint8_t& pixel : visible)
				pixel = pixel != 0;
		}

		const int32_t scale = HdLayer::Scale;
		for (int32_t y = 0; y < height; ++y)
		{
			const uint8_t* after = Current.After + (size_t)y * Current.AfterStride;
			for (int32_t x = 0; x < width; ++x)
			{
				const uint8_t* here = &visible[(size_t)(y + 1) * stride + x + 1];
				const uint8_t before = Current.Before[(size_t)y * width + x];
				const bool isEdge = !(here[-1] && here[1] && here[-stride] && here[stride] && here[-stride - 1] && here[-stride + 1] && here[stride - 1] && here[stride + 1]);
				if (!*here && (after[x] != before || !(here[-1] || here[1] || here[-stride] || here[stride])))
					continue;

				if (!HdLandscape::ReadLandscape(layer, Area.left + x, Area.top + y, &color, &block, &blockStride) || block == nullptr)
					continue;

				HdCompose::Blocks blocks;
				target.Locate(x, y, before, &blocks);
				for (int32_t row = 0; row < scale; ++row)
				{
					for (int32_t i = 0; i < scale; ++i)
					{
						bool isShaded = true;
						if (isEdge)
						{
							// Between the centers of the four closest pixels, for an outline without steps
							const int32_t u = i * 2 + 1 - scale;
							const int32_t v = row * 2 + 1 - scale;
							const uint8_t* beside = here + (u < 0 ? -1 : 1);
							const int32_t below = v < 0 ? -stride : stride;
							const int32_t weightX = abs(u);
							const int32_t weightY = abs(v);
							const int32_t whole = 2 * scale;
							const int32_t sum = (here[0] * (whole - weightX) + beside[0] * weightX) * (whole - weightY) + (here[below] * (whole - weightX) + beside[below] * weightX) * weightY;
							isShaded = sum * 2 > whole * whole;
						}

						blocks.Output[(size_t)row * blocks.OutputStride + i] = isShaded ? table[block[(size_t)row * blockStride + i]]
							: (blocks.Below ? blocks.Below[(size_t)row * blocks.BelowStride + i] : before);
					}
				}

				target.Finish(x, y, after[x]);
			}
		}

		return true;
	}

	// Memory that belongs to the game and may not be there
	static bool CopyTable(const uint8_t* table, uint8_t* copy)
	{
		__try
		{
			memcpy(copy, table, 256);
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}

		return true;
	}

	// The game has a table with the result for every color of the sprite and every color below it. It only exists for the colors the sprite has
	static const HdCompose::Blend* ReadBlend(const Image& image, const uint8_t* table)
	{
		static HdCompose::Blend blend;
		memset(blend.IsKnown, 0, sizeof(blend.IsKnown));

		bool isUsed[256] = {};
		for (int32_t y = 0; y < Current.Height; ++y)
		{
			const size_t source = (size_t)(Current.SourceY + y) * image.Width + Current.SourceX;
			for (int32_t x = 0; x < Current.Width; ++x)
				isUsed[image.Pixels[source + x]] |= image.Opaque[source + x] != 0;
		}

		for (int32_t i = 0; i < 256; ++i)
			blend.IsKnown[i] = isUsed[i] && CopyTable(table + i * 256, blend.Rows[i]);

		return &blend;
	}

	// Call this when Area and the sources of Current have been set
	static void StartDrawing(Surface* surface, const Picture* picture, const uint8_t* colorTable, const uint8_t* shadeTable, bool canBeShade)
	{
		const int32_t width = Area.right - Area.left;
		const int32_t height = Area.bottom - Area.top;
		Before.resize((size_t)width * height);
		for (int32_t y = 0; y < height; ++y)
			memcpy(&Before[(size_t)y * width], surface->SurfaceBuffer + (size_t)(Area.top + y) * surface->Stride + Area.left, width);

		Current.Picture = picture;
		Current.ColorTable = colorTable;
		Current.ShadeTable = shadeTable;
		Current.Blend = nullptr;
		Current.Width = width;
		Current.Height = height;
		Current.Before = Before.data();
		Current.After = surface->SurfaceBuffer + (size_t)Area.top * surface->Stride + Area.left;
		Current.AfterStride = surface->Stride;
		CanBeShade = canBeShade && surface->Hd && !surface->Hd->IsEmpty();
		Target = surface;
	}

	static void FinishDrawing()
	{
		if (Target == nullptr)
			return;

		static std::vector<uint8_t> visible;
		HdLayer& layer = Target->GetHdLayer();
		LayerTarget target = { layer, Area.left, Area.top };
		if (PutShadow(layer, target) || HdCompose::Repeat(Current, CanBeShade, visible, target) != HdCompose::Result::Nothing)
			layer.Include(Area.left, Area.top, Area.right, Area.bottom);

		Target = nullptr;
	}

	static void __cdecl BeforeDraw(const uint8_t* stack, const uint8_t* scene)
	{
		Target = nullptr;
		Shadow = nullptr;

		// The scene is shrunk by leaving out pixels, high resolution sprites don't fit there
		if (*IsZoomed || *SurfaceBuffer == nullptr)
			return;

		const Frame* frame = *(const Frame**)(stack - 0x30);
		if (frame == nullptr)
			return;

		const uint32_t mode = DrawMode(stack);
		bool isInBetween = false;
		const Picture* replacement = InBetween::Find(frame, &isInBetween);
		if (!isInBetween)
		{
			if (IsLogging)
				Log(frame, *(const uint8_t**)(stack - 0x1C), mode);

			replacement = FindPicture(frame);
		}

		constexpr uint32_t ShadeModes = 0x04 | 0x10;
		const bool canBeShade = (mode & ShadeModes) != 0;
		if (replacement == nullptr && !canBeShade)
			return;

		Surface* surface = Surface::FindByBuffer(*SurfaceBuffer);
		if (surface == nullptr || surface->BitsPerPixel != 8 || surface->Stride != *SurfacePitch)
			return;

		if (replacement == nullptr && (!surface->Hd || surface->Hd->IsEmpty()))
			return;

		// Tall sprites are drawn in parts, stack - 0x68 is the top of the part
		const uint8_t* sprite = *(const uint8_t**)(stack - 0x28);
		Current.SourceX = ClipRectangle[0] - *(const int32_t*)(stack - 0x6C);
		Current.SourceY = ClipRectangle[1] - *(const int32_t*)(sprite + 0x50) - frame->Y;
		Area.left = ClipRectangle[0] + *(const int32_t*)(scene + 0x20);
		Area.top = ClipRectangle[1] + *(const int32_t*)(scene + 0x24);
		Area.right = Area.left + ClipRectangle[2];
		Area.bottom = Area.top + ClipRectangle[3];

		const int32_t width = replacement ? replacement->Original.Width : frame->Width;
		const int32_t height = replacement ? replacement->Original.Height : frame->Height;
		if (Current.SourceX < 0 || Current.SourceY < 0 || Current.SourceX + ClipRectangle[2] > width || Current.SourceY + ClipRectangle[3] > height
			|| Area.left < 0 || Area.top < 0 || Area.right > surface->Width || Area.bottom > surface->Height || Area.left >= Area.right || Area.top >= Area.bottom)
			return;

		// The same order as in the game: 0x100, 0x10, 0x04
		const bool isBlend = (mode & 0x110) == 0x10;
		const bool isShadow = (mode & 0x114) == 0x04;
		Shadow = isShadow ? frame : nullptr;
		StartDrawing(surface, replacement, isBlend ? nullptr : *(const uint8_t**)(stack - 0x1C), isShadow ? *(const uint8_t**)(stack - 0x3C) : nullptr, canBeShade);

		const uint8_t* blendTable = *(const uint8_t* const*)(sprite + 0xB0);
		if (isBlend && replacement != nullptr && blendTable != nullptr)
			Current.Blend = ReadBlend(replacement->Original, blendTable);
	}

	static void __cdecl AfterDraw()
	{
		FinishDrawing();
	}

	void DrawOnSurface(const Frame* frame, uint8_t* pixels, int32_t pitch, int32_t x, int32_t y, const RECT& clip, const std::function<void()>& draw)
	{
		const RECT position = { x, y, x + frame->Width, y + frame->Height };
		Surface* surface = Surface::FindByPixel(pixels);
		const Picture* picture = surface && !*IsZoomed ? FindPicture(frame) : nullptr;
		if (picture == nullptr || surface->BitsPerPixel != 8 || surface->Stride != pitch || !IntersectRect(&Area, &position, &clip))
		{
			draw();
			return;
		}

		Current.SourceX = Area.left - x;
		Current.SourceY = Area.top - y;

		const int32_t offset = (int32_t)(pixels - surface->SurfaceBuffer);
		OffsetRect(&Area, offset % pitch, offset / pitch);
		if (Area.left < 0 || Area.top < 0 || Area.right > surface->Width || Area.bottom > surface->Height)
		{
			draw();
			return;
		}

		Shadow = nullptr;
		StartDrawing(surface, picture, nullptr, nullptr, false);
		draw();
		FinishDrawing();
	}

	void ShadeOnSurface(uint8_t* pixels, int32_t pitch, const RECT& area, const uint8_t* table, const std::function<void()>& draw)
	{
		Surface* surface = Surface::FindByPixel(pixels);
		if (table == nullptr || surface == nullptr || surface->BitsPerPixel != 8 || surface->Stride != pitch || !surface->Hd || surface->Hd->IsEmpty() || *IsZoomed)
		{
			draw();
			return;
		}

		const int32_t offset = (int32_t)(pixels - surface->SurfaceBuffer);
		const RECT whole = { 0, 0, (LONG)surface->Width, (LONG)surface->Height };
		RECT position = area;
		OffsetRect(&position, offset % pitch, offset / pitch);
		if (!IntersectRect(&Area, &position, &whole))
		{
			draw();
			return;
		}

		Shadow = nullptr;
		IsShadowWithoutPicture = true;
		Current.SourceX = 0;
		Current.SourceY = 0;
		StartDrawing(surface, nullptr, nullptr, table, true);
		draw();
		FinishDrawing();
		IsShadowWithoutPicture = false;
	}

	// The game copies parts of the picture from one surface to the other by itself as well
	static void __cdecl BeforeCopy(const uint8_t* arguments)
	{
		const uint8_t* destination = *(const uint8_t* const*)arguments;
		const int32_t destinationPitch = *(const int32_t*)(arguments + 0x04);
		const uint8_t* source = *(const uint8_t* const*)(arguments + 0x08);
		const int32_t sourcePitch = *(const int32_t*)(arguments + 0x0C);
		const int32_t width = *(const int32_t*)(arguments + 0x10);
		const int32_t height = *(const int32_t*)(arguments + 0x14);
		if (HdInterface::BeforeCopy(destination, destinationPitch, source, sourcePitch, width, height))
			return;

		if (width <= 0 || height <= 0 || sourcePitch <= 0 || destinationPitch <= 0)
			return;

		Surface* to = Surface::FindByPixel(destination);
		if (to == nullptr || to->BitsPerPixel != 8 || to->Stride != destinationPitch)
			return;

		const int32_t destinationOffset = (int32_t)(destination - to->SurfaceBuffer);
		const int32_t left = destinationOffset % destinationPitch;
		const int32_t top = destinationOffset / destinationPitch;
		if (left + width > to->Width || top + height > to->Height)
			return;

		const Surface* from = Surface::FindByPixel(source);
		const int32_t sourceOffset = from ? (int32_t)(source - from->SurfaceBuffer) : 0;
		const int32_t sourceX = sourceOffset % sourcePitch;
		const int32_t sourceY = sourceOffset / sourcePitch;
		if (from == nullptr || from->BitsPerPixel != 8 || from->Stride != sourcePitch || sourceX + width > from->Width || sourceY + height > from->Height)
		{
			// The landscape, everything on top of it is drawn again
			const RECT area = { left, top, left + width, top + height };
			if (!HdLandscape::Show(&to->GetHdLayer(), area, source, sourcePitch))
				to->Hd->Clear(area);

			return;
		}

		to->CopyHdLayer(from, { sourceX, sourceY, sourceX + width, sourceY + height }, left, top);
	}

	constexpr unsigned long CopyDetourSize = 6;
	constexpr unsigned long BeforeDetourSize = 8;
	constexpr unsigned long AfterDetourSize = 6;
	static unsigned long CopyJmpBackAddress = 0;
	static unsigned long BeforeJmpBackAddress = 0;
	static unsigned long AfterJmpBackAddress = 0;

	__declspec(naked) void CopyImplementation()
	{
		// Original code
		__asm push ebp;
		__asm mov ebp, esp;

		__asm pushad;
		__asm pushfd;
		__asm lea eax, [ebp + 0x08];
		__asm push eax;
		__asm call BeforeCopy;
		__asm add esp, 0x04;
		__asm popfd;
		__asm popad;

		// Original code
		__asm mov eax, [ebp + 0x18];
		__asm jmp [CopyJmpBackAddress];
	}

	__declspec(naked) void BeforeImplementation()
	{
		__asm pushad;
		__asm pushfd;
		__asm push edi; // Scene
		__asm push ebp;
		__asm call BeforeDraw;
		__asm add esp, 0x08;
		__asm popfd;
		__asm popad;

		// Original code
		__asm mov esi, [edi + 0x24];
		__asm mov eax, [ClipRectangle];
		__asm mov eax, [eax + 0x04];
		__asm jmp [BeforeJmpBackAddress];
	}

	__declspec(naked) void AfterImplementation()
	{
		__asm pushad;
		__asm pushfd;
		__asm call AfterDraw;
		__asm popfd;
		__asm popad;

		// Original code
		__asm mov edi, [ebp - 0x20];
		__asm mov edx, [ebp - 0x58];
		__asm jmp [AfterJmpBackAddress];
	}

	static void AddEntries(HdPack& pack)
	{
		for (const HdPack::Entry& entry : pack.Entries)
		{
			std::unique_ptr<Replacement> replacement(new Replacement());
			replacement->Entry = entry;
			replacement->Pack = &pack;
			KnownShapes.insert(Shape(entry.OriginalSize, entry.Width, entry.Height));
			Replacements[entry.Hash] = std::move(replacement);
		}
	}

	static bool LoadPack(const wchar_t* path)
	{
		if (!Pack.Open(path) || Pack.GetScale() < 2)
			return false;

		// More than this takes too much memory
		constexpr int32_t LargestSurface = 1920 * 1200;
		HdLayer::Scale = Global::RenderWidth * Global::RenderHeight > LargestSurface ? 2 : Pack.GetScale();
		AddEntries(Pack);
		return true;
	}
}

HdSpritesPatch::HdSpritesPatch()
{
	GetLogger()->Informational("Constructing %s\n", __func__);

	BeforeDrawDetourAddress = 0;
	AfterDrawDetourAddress = 0;
	CopyDetourAddress = 0;
	ClipRectangleAddress = 0;
	SurfaceBufferAddress = 0;
	SurfacePitchAddress = 0;
	IsZoomedAddress = 0;
	LogFrames = false;
}

HdSpritesPatch::~HdSpritesPatch()
{
	GetLogger()->Informational("Destructing %s\n", __func__);
}

bool HdSpritesPatch::Validate()
{
	return BeforeDrawDetourAddress != 0 && AfterDrawDetourAddress != 0 && CopyDetourAddress != 0 && ClipRectangleAddress != 0
		&& SurfaceBufferAddress != 0 && SurfacePitchAddress != 0 && IsZoomedAddress != 0;
}

bool HdSpritesPatch::Apply()
{
	GetLogger()->Informational("%s\n", __FUNCTION__);

	HdSprites::IsLogging = LogFrames;

	// Playing with the original sprites is fine as well
	if (!HdSprites::LoadPack(L"hd\\sprites.hdp"))
	{
		GetLogger()->Warning("%s %s\n", __FUNCTION__, "hd\\sprites.hdp is missing or damaged");
		HdSprites::Replacements.clear();
		HdSprites::KnownShapes.clear();
		if (!LogFrames)
			return true;
	}

	// The sprites of the menus and the panel
	if (HdSprites::InterfacePack.Open(L"hd\\interface.hdp") && HdSprites::InterfacePack.GetScale() >= HdLayer::Scale)
		HdSprites::AddEntries(HdSprites::InterfacePack);

	GetLogger()->Informational("%s %u %s\n", __FUNCTION__, (uint32_t)HdSprites::Replacements.size(), "sprites have a high resolution version");

	HdSprites::ClipRectangle = (const int32_t*)ClipRectangleAddress;
	HdSprites::SurfaceBuffer = (uint8_t* const*)SurfaceBufferAddress;
	HdSprites::SurfacePitch = (const int32_t*)SurfacePitchAddress;
	HdSprites::IsZoomed = (const int32_t*)IsZoomedAddress;

	HdSprites::CopyJmpBackAddress = CopyDetourAddress + HdSprites::CopyDetourSize;
	if (!Detour::Create(CopyDetourAddress, HdSprites::CopyDetourSize, (unsigned long)HdSprites::CopyImplementation))
		return false;

	HdSprites::BeforeJmpBackAddress = BeforeDrawDetourAddress + HdSprites::BeforeDetourSize;
	if (!Detour::Create(BeforeDrawDetourAddress, HdSprites::BeforeDetourSize, (unsigned long)HdSprites::BeforeImplementation))
		return false;

	HdSprites::AfterJmpBackAddress = AfterDrawDetourAddress + HdSprites::AfterDetourSize;
	return Detour::Create(AfterDrawDetourAddress, HdSprites::AfterDetourSize, (unsigned long)HdSprites::AfterImplementation);
}
