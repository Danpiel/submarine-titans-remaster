#include "hdglyph.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace HdGlyph {
	static const char* const Faces[] = { "Verdana", "Tahoma", "Arial" };
	constexpr int32_t FaceCount = sizeof(Faces) / sizeof(Faces[0]);
	constexpr int32_t FontSize = 256;
	constexpr int32_t CanvasSize = 640;
	constexpr float LeastQuality = 0.25f; // Of the pixels of the text and the ones of the font, how many are the same

	// A character in the size of the font, without the space around it
	struct Shape {
		int32_t Width = 0;
		int32_t Height = 0;
		std::vector<uint8_t> Ink;
	};

	static const Shape& GetShape(int32_t face, uint8_t character)
	{
		static std::map<std::pair<int32_t, uint8_t>, Shape> shapes;
		const auto known = shapes.find({ face, character });
		if (known != shapes.end())
			return known->second;

		Shape& shape = shapes[{ face, character }];
		static HDC context = nullptr;
		static HFONT fonts[FaceCount];
		static uint32_t* canvas = nullptr;
		if (context == nullptr)
		{
			BITMAPINFO info = {};
			info.bmiHeader.biSize = sizeof(info.bmiHeader);
			info.bmiHeader.biWidth = CanvasSize;
			info.bmiHeader.biHeight = -CanvasSize;
			info.bmiHeader.biPlanes = 1;
			info.bmiHeader.biBitCount = 32;
			context = CreateCompatibleDC(nullptr);
			HBITMAP bitmap = CreateDIBSection(context, &info, DIB_RGB_COLORS, (void**)&canvas, nullptr, 0);
			if (context == nullptr || bitmap == nullptr)
				return shape;

			SelectObject(context, bitmap);
			SetTextColor(context, RGB(255, 255, 255));
			SetBkMode(context, TRANSPARENT);
			for (int32_t i = 0; i < FaceCount; ++i)
				fonts[i] = CreateFontA(-FontSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, RUSSIAN_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, DEFAULT_PITCH, Faces[i]);
		}

		if (canvas == nullptr || fonts[face] == nullptr)
			return shape;

		memset(canvas, 0, CanvasSize * CanvasSize * sizeof(uint32_t));
		SelectObject(context, fonts[face]);
		TextOutA(context, CanvasSize / 5, CanvasSize / 5, (const char*)&character, 1);
		GdiFlush();

		RECT box = { CanvasSize, CanvasSize, 0, 0 };
		for (LONG y = 0; y < CanvasSize; ++y)
		{
			for (LONG x = 0; x < CanvasSize; ++x)
			{
				if ((canvas[y * CanvasSize + x] & 0xFFFFFF) == 0)
					continue;

				box.left = std::min(box.left, x);
				box.right = std::max(box.right, x + 1);
				box.top = std::min(box.top, y);
				box.bottom = std::max(box.bottom, y + 1);
			}
		}

		if (box.left >= box.right)
			return shape;

		shape.Width = box.right - box.left;
		shape.Height = box.bottom - box.top;
		shape.Ink.resize((size_t)shape.Width * shape.Height);
		for (int32_t y = 0; y < shape.Height; ++y)
		{
			for (int32_t x = 0; x < shape.Width; ++x)
				shape.Ink[(size_t)y * shape.Width + x] = (canvas[(box.top + y) * CanvasSize + box.left + x] & 0xFFFFFF) != 0;
		}

		return shape;
	}

	struct Original : Bitmap {
		uint8_t Key;

		Original(const Bitmap& bitmap, uint8_t key) : Bitmap(bitmap), Key(key) {}

		uint8_t Get(int32_t x, int32_t y) const { return Pixels[y * Stride + x]; }
		bool IsEmpty(int32_t x, int32_t y) const { return x < 0 || y < 0 || x >= Width || y >= Height || Get(x, y) == Key; }
	};

	struct Colors {
		Border Kind;
		bool IsText[256];
		bool IsBorder[256];
		bool IsDisplay;
		uint32_t Counts[256];
	};

	// A border is between the text and the empty pixels
	static void FindStyle(const Original& page, Colors* colors)
	{
		uint32_t count[256] = {};
		uint32_t left[256] = {};
		uint32_t right[256] = {};
		uint32_t vertical[256] = {};
		for (int32_t y = 0; y < page.Height; ++y)
		{
			for (int32_t x = 0; x < page.Width; ++x)
			{
				const uint8_t color = page.Get(x, y);
				if (color == page.Key)
					continue;

				++count[color];
				left[color] += page.IsEmpty(x - 1, y);
				right[color] += page.IsEmpty(x + 1, y);
				vertical[color] += page.IsEmpty(x, y - 1) || page.IsEmpty(x, y + 1);
			}
		}

		// The digits of a display have two colors without a border, the dark one is for the parts that are off
		uint32_t largest = 0;
		int32_t common = 0;
		for (int32_t i = 0; i < 256; ++i)
			largest = std::max(largest, count[i]);
		for (int32_t i = 0; i < 256; ++i)
			common += count[i] * 4 > largest;

		const auto choose = [&](const auto& isText) {
			bool isAny = false;
			for (int32_t i = 0; i < 256; ++i)
			{
				colors->IsText[i] = count[i] != 0 && isText(i);
				isAny = isAny || colors->IsText[i];
			}

			return isAny;
		};

		if (choose([&](int32_t i) { return (left[i] + right[i]) * 20 <= count[i]; }))
		{
			colors->Kind = Border::Around;
			for (int32_t i = 0; i < 256; ++i)
			{
				if (colors->IsText[i] && vertical[i] * 20 > count[i])
					colors->Kind = Border::Sides;
			}

			return;
		}

		colors->Kind = Border::Shadow;
		if (choose([&](int32_t i) { return right[i] * 20 <= count[i]; }))
			return;

		colors->Kind = Border::None;
		colors->IsDisplay = common > 1;
		choose([](int32_t) { return true; });
	}

	struct Candidate {
		std::vector<uint8_t> Ink; // In high resolution
		float Quality = 0.f;
	};

	static Candidate Place(const Original& original, const Colors& colors, uint8_t character, int32_t face, int32_t scale)
	{
		Candidate result;
		const Shape& shape = GetShape(face, character);
		RECT box = { original.Width, original.Height, 0, 0 };
		for (LONG y = 0; y < original.Height; ++y)
		{
			for (LONG x = 0; x < original.Width; ++x)
			{
				if (original.IsEmpty(x, y) || !colors.IsText[original.Get(x, y)])
					continue;

				box.left = std::min(box.left, x);
				box.right = std::max(box.right, x + 1);
				box.top = std::min(box.top, y);
				box.bottom = std::max(box.bottom, y + 1);
			}
		}

		if (shape.Width == 0 || box.left >= box.right || box.top >= box.bottom)
			return result;

		// The strokes stay even: the width is only changed when the fonts really differ
		const double height = (double)(box.bottom - box.top) * scale;
		const double ratioY = shape.Height / height;
		double width = (double)(box.right - box.left) * scale;
		const double natural = shape.Width / ratioY;
		const double center = (box.left + box.right) * 0.5 * scale;
		if (fabs(natural - width) <= scale)
			width = natural;

		const double ratioX = shape.Width / width;
		const double left = center - width * 0.5;
		const double top = (double)box.top * scale;
		const int32_t fullWidth = original.Width * scale;
		const int32_t fullHeight = original.Height * scale;
		result.Ink.assign((size_t)fullWidth * fullHeight, 0);
		for (int32_t y = 0; y < fullHeight; ++y)
		{
			for (int32_t x = 0; x < fullWidth; ++x)
			{
				int32_t covered = 0;
				for (int32_t i = 0; i < 25; ++i)
				{
					const int32_t shapeX = (int32_t)floor((x + (i % 5 + 0.5) / 5 - left) * ratioX);
					const int32_t shapeY = (int32_t)floor((y + (i / 5 + 0.5) / 5 - top) * ratioY);
					covered += shapeX >= 0 && shapeY >= 0 && shapeX < shape.Width && shapeY < shape.Height && shape.Ink[(size_t)shapeY * shape.Width + shapeX];
				}

				result.Ink[(size_t)y * fullWidth + x] = covered >= 12;
			}
		}

		// The text should be where it was
		int32_t common = 0;
		int32_t all = 0;
		for (int32_t y = 0; y < original.Height; ++y)
		{
			for (int32_t x = 0; x < original.Width; ++x)
			{
				int32_t ink = 0;
				for (int32_t i = 0; i < scale * scale; ++i)
					ink += result.Ink[(size_t)(y * scale + i / scale) * fullWidth + x * scale + i % scale];

				const bool isCovered = ink * 2 >= scale * scale;
				const uint8_t color = original.Get(x, y);
				const bool isText = color != original.Key && colors.IsText[color];
				if (color != original.Key && !isText && !colors.IsBorder[color])
					continue; // A smoothed corner can be both

				common += isCovered && isText;
				all += isCovered || isText;
			}
		}

		result.Quality = all == 0 ? 0.f : (float)common / all;
		return result;
	}

	static uint8_t GetMostFrequent(const uint32_t* counts, uint8_t otherwise)
	{
		const uint32_t* best = std::max_element(counts, counts + 256);
		return *best == 0 ? otherwise : (uint8_t)(best - counts);
	}

	static std::vector<uint8_t> Paint(const Original& original, const Colors& colors, const Candidate& candidate, int32_t scale)
	{
		// Smoothed corners have other colors, the text and the border have the ones that are used the most on the page
		uint32_t common[256] = {};
		uint32_t beside[256] = {};
		for (int32_t y = 0; y < original.Height; ++y)
		{
			for (int32_t x = 0; x < original.Width; ++x)
			{
				const uint8_t color = original.Get(x, y);
				if (color == original.Key)
					continue;

				if (colors.IsText[color])
					common[color] = colors.Counts[color];
				else if (colors.IsBorder[color])
					beside[color] = colors.Counts[color];
			}
		}

		const uint8_t border = GetMostFrequent(beside, original.Key);
		const uint8_t main = GetMostFrequent(common, border);

		// Some fonts have another color in every row
		std::vector<uint8_t> rows(original.Height, main);
		bool isEven = true;
		int32_t last = -1;
		for (int32_t y = 0; y < original.Height; ++y)
		{
			uint32_t row[256] = {};
			uint32_t total = 0;
			for (int32_t x = 0; x < original.Width; ++x)
			{
				const uint8_t color = original.Get(x, y);
				if (color == original.Key || !colors.IsText[color])
					continue;

				++row[color];
				++total;
			}

			if (total == 0)
				continue;

			const uint8_t color = GetMostFrequent(row, main);
			isEven = isEven && row[color] == total;
			if (last < 0)
				std::fill(rows.begin(), rows.begin() + y, color);

			std::fill(rows.begin() + y, rows.end(), color);
			last = y;
		}

		if (!isEven)
			std::fill(rows.begin(), rows.end(), main);

		const int32_t width = original.Width * scale;
		const int32_t height = original.Height * scale;
		std::vector<uint8_t> result((size_t)width * height, original.Key);
		if (colors.Kind != Border::None && border != original.Key)
		{
			// The sides only make the pixels look smoother, there's less to smooth in high resolution
			const int32_t reach = colors.Kind == Border::Sides ? scale / 2 : scale;
			for (int32_t y = 0; y < height; ++y)
			{
				for (int32_t x = 0; x < width; ++x)
				{
					if (!candidate.Ink[(size_t)y * width + x])
						continue;

					const int32_t up = colors.Kind == Border::Around ? scale : 0;
					const int32_t back = colors.Kind == Border::Shadow ? 0 : reach;
					for (int32_t offsetY = -up; offsetY <= up; ++offsetY)
					{
						for (int32_t offsetX = -back; offsetX <= reach; ++offsetX)
						{
							const bool isInside = offsetX * offsetX + offsetY * offsetY <= scale * scale + 1;
							if (isInside && x + offsetX >= 0 && x + offsetX < width && y + offsetY >= 0 && y + offsetY < height)
								result[(size_t)(y + offsetY) * width + x + offsetX] = border;
						}
					}
				}
			}
		}

		for (size_t i = 0; i < result.size(); ++i)
		{
			if (candidate.Ink[i])
				result[i] = rows[i / width / scale];
		}

		return result;
	}

	// Twice as large, with diagonal corners
	static std::vector<uint8_t> Double(const std::vector<uint8_t>& pixels, int32_t width, int32_t height)
	{
		std::vector<uint8_t> result(pixels.size() * 4);
		const auto get = [&](int32_t x, int32_t y) { return pixels[(size_t)std::max(0, std::min(height - 1, y)) * width + std::max(0, std::min(width - 1, x))]; };
		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				const uint8_t color = get(x, y);
				const uint8_t up = get(x, y - 1);
				const uint8_t down = get(x, y + 1);
				const uint8_t left = get(x - 1, y);
				const uint8_t right = get(x + 1, y);
				uint8_t* output = &result[(size_t)y * 4 * width + x * 2];
				const bool isCorner = up != down && left != right;
				output[0] = isCorner && left == up ? left : color;
				output[1] = isCorner && up == right ? right : color;
				output[2 * width] = isCorner && left == down ? left : color;
				output[2 * width + 1] = isCorner && down == right ? right : color;
			}
		}

		return result;
	}

	Glyph Make(uint8_t character, const Bitmap& bitmap, uint8_t key, const Style& style, const Bitmap& page, int32_t scale)
	{
		const int32_t width = bitmap.Width;
		const int32_t height = bitmap.Height;
		const Original original(bitmap, key);
		bool isEmpty = true;
		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
				isEmpty = isEmpty && original.Get(x, y) == key;
		}

		Glyph glyph = {};
		if (isEmpty)
		{
			glyph.Pixels.assign((size_t)width * height * scale * scale, key);
			return glyph;
		}

		Colors colors = {};
		for (int32_t y = 0; y < page.Height; ++y)
		{
			for (int32_t x = 0; x < page.Width; ++x)
				++colors.Counts[page.Pixels[y * page.Stride + x]];
		}

		if (style.Border == Border::Unknown)
		{
			FindStyle(Original(page, key), &colors);
		}
		else
		{
			colors.Kind = style.Border;
			for (int32_t i = 0; i < style.TextColorCount; ++i)
				colors.IsText[style.TextColors[i]] = true;
		}

		uint32_t largest = 0;
		for (int32_t i = 0; i < 256; ++i)
			largest = i != key && !colors.IsText[i] ? std::max(largest, colors.Counts[i]) : largest;
		for (int32_t i = 0; i < 256; ++i)
			colors.IsBorder[i] = i != key && !colors.IsText[i] && colors.Counts[i] * 2 > largest;

		Candidate best;
		for (int32_t face = 0; face < FaceCount && !colors.IsDisplay; ++face)
		{
			// The next ones are for the characters that the first one doesn't have
			if (best.Quality >= LeastQuality)
				break;

			Candidate candidate = Place(original, colors, character, face, scale);
			if (candidate.Quality <= best.Quality)
				continue;

			best = std::move(candidate);
			glyph.Face = Faces[face];
		}

		glyph.Quality = best.Quality;
		if (best.Quality >= LeastQuality)
		{
			glyph.Pixels = Paint(original, colors, best, scale);
			return glyph;
		}

		glyph.Face = nullptr;
		glyph.Pixels.resize((size_t)width * height);
		for (int32_t y = 0; y < height; ++y)
			memcpy(&glyph.Pixels[(size_t)y * width], bitmap.Pixels + y * bitmap.Stride, width);

		if (colors.IsDisplay)
		{
			std::vector<uint8_t> large((size_t)width * height * scale * scale);
			for (size_t i = 0; i < large.size(); ++i)
				large[i] = glyph.Pixels[i / width / scale / scale * width + i % ((size_t)width * scale) / scale];

			glyph.Pixels.swap(large);
			return glyph;
		}

		for (int32_t size = 1; size < scale; size *= 2)
			glyph.Pixels = Double(glyph.Pixels, width * size, height * size);

		return glyph;
	}
}
