#include "subtitans.h"
#include "hdfonts.h"
#include "hdglyph.h"

#include <cstdio>
#include <set>
#include <string>

namespace HdFonts {
	static bool IsLogging = false;

	void Initialize(bool isLogging)
	{
		IsLogging = isLogging;
	}

	// The object of a font in the memory of the game
	enum Offset : int32_t {
		Context = 0xFD, // With the font of the system, nullptr when the characters come from a file
		ShadowX = 0x149,
		GrowX = 0x159,
		GrowY = 0x15D,
		Colors = 0x185, // The color around the text, then for every color of the text: the one of the border, the ones of the text
		ColorsPerText = 0x189
	};

	template<class T>
	static T Read(const uint8_t* font, int32_t offset)
	{
		T value;
		memcpy(&value, font + offset, sizeof(value));
		return value;
	}

	static HdGlyph::Style GetStyle(const uint8_t* font, int32_t color)
	{
		HdGlyph::Style style = {};
		const uint8_t* colors = Read<const uint8_t*>(font, Offset::Colors);
		const int32_t count = Read<int32_t>(font, Offset::ColorsPerText);
		if (Read<HDC>(font, Offset::Context) == nullptr || colors == nullptr || count < 2 || count > 32 || color < 0 || color > 32)
		{
			style.Border = HdGlyph::Border::Unknown;
			return style;
		}

		const uint8_t* own = colors + 1 + (size_t)color * count;
		style.TextColors = own + 1;
		style.TextColorCount = count - 1;
		if (Read<int32_t>(font, Offset::ShadowX) != 0)
			style.Border = HdGlyph::Border::Shadow;
		else if (Read<int32_t>(font, Offset::GrowY) != 0)
			style.Border = HdGlyph::Border::Around;
		else if (Read<int32_t>(font, Offset::GrowX) != 0)
			style.Border = HdGlyph::Border::Sides;
		else
			style.Border = HdGlyph::Border::None;

		return style;
	}

	static void Log(const uint8_t* font, uint8_t character, int32_t color, const HdLayer& page, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels, int32_t stride, uint8_t key)
	{
		static std::set<std::pair<const uint8_t*, std::string>> seen;
		std::string bytes;
		for (int32_t row = 0; row < height; ++row)
			bytes.append((const char*)pixels + row * stride, width);

		if (!seen.insert({ font, bytes }).second)
			return;

		FILE* file = nullptr;
		if (fopen_s(&file, "hd\\fonts.bin", "ab") != 0 || file == nullptr)
			return;

		const HdGlyph::Style style = GetStyle(font, color);
		uint8_t colors[32] = {};
		if (style.TextColors)
			memcpy(colors, style.TextColors, style.TextColorCount);

		const int32_t header[] = { (int32_t)font, page.Width, page.Height, x, y, width, height, key, character, color, (int32_t)style.Border, 0, style.TextColorCount };
		fwrite(header, sizeof(header), 1, file);
		fwrite(colors, sizeof(colors), 1, file);
		fwrite(bytes.data(), bytes.size(), 1, file);
		fclose(file);
	}

	static bool IsDrawn(const HdLayer& page, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels, int32_t stride)
	{
		for (int32_t row = 0; row < height; ++row)
		{
			const size_t position = (size_t)(y + row) * page.Width + x;
			if (memcmp(&page.Expected[position], pixels + row * stride, width) != 0)
				return false;

			for (int32_t i = 0; i < width; ++i)
			{
				if (page.Valid[position + i] != HdLayer::Own)
					return false;
			}
		}

		return true;
	}

	void DrawCharacter(const uint8_t* font, uint8_t character, int32_t color, HdLayer& page, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels, int32_t stride, uint8_t key)
	{
		if (IsLogging)
			Log(font, character, color, page, x, y, width, height, pixels, stride, key);

		if (IsDrawn(page, x, y, width, height, pixels, stride))
			return;

		const int32_t scale = HdLayer::Scale;
		const HdGlyph::Bitmap whole = { pixels - (ptrdiff_t)y * stride - x, stride, page.Width, page.Height };
		const HdGlyph::Glyph glyph = HdGlyph::Make(character, { pixels, stride, width, height }, key, GetStyle(font, color), whole, scale);
		for (int32_t row = 0; row < height * scale; ++row)
			memcpy(page.GetBlock(x, y) + (size_t)row * page.GetStride(), &glyph.Pixels[(size_t)row * width * scale], (size_t)width * scale);

		for (int32_t row = 0; row < height; ++row)
		{
			const size_t position = (size_t)(y + row) * page.Width + x;
			memcpy(&page.Expected[position], pixels + row * stride, width);
			memset(&page.Valid[position], HdLayer::Own, width);
			memset(&page.Haze[position], 0, width);
			memset(&page.Fog[position], 0, width);
		}

		page.Include(x, y, x + width, y + height);
	}
}
