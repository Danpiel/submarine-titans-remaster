#pragma once
#include "hdlayer.h"
#include "spriteframe.h"

// Repeats what the game has drawn in high resolution, by looking at the pixels before and after that
namespace HdCompose {
	// For pictures the game mixes with what is below them
	struct Blend {
		bool IsKnown[256]; // Colors of the picture
		uint8_t Rows[256][256]; // The result for a color of the picture and the color below it
	};

	// The part of a picture that has been drawn
	struct Drawing {
		const Sprites::Picture* Picture; // nullptr when there's no high resolution version
		const uint8_t* ColorTable; // The colors of a team, can be nullptr
		const uint8_t* ShadeTable; // What the game probably used to change the colors below the picture, can be nullptr
		const Blend* Blend; // nullptr when the picture hides what is below it
		int32_t SourceX; // Of the upper left corner within the picture
		int32_t SourceY;
		int32_t Width;
		int32_t Height;
		const uint8_t* Before; // Width * Height
		const uint8_t* After;
		int32_t AfterStride;
	};

	enum class Result {
		Nothing,
		Picture, // Drawn with the pixels of the picture
		Shade // The colors have been changed
	};

	// Where the blocks are. Below is nullptr when the pixel only has a single color
	struct Blocks {
		uint8_t* Output;
		int32_t OutputStride;
		const uint8_t* Below;
		int32_t BelowStride;
	};

	// The target has these functions:
	//   bool Locate(int32_t x, int32_t y, uint8_t before, Blocks* blocks), false: leave it as it is
	//   void Finish(int32_t x, int32_t y, uint8_t after)
	//   void Forget(int32_t x, int32_t y), for a pixel that has changed in a way that can't be repeated

	inline uint32_t ReadFour(const uint8_t* bytes)
	{
		uint32_t value;
		memcpy(&value, bytes, sizeof(value));
		return value;
	}

	template<class Target>
	void PutPicture(const Drawing& drawing, const std::vector<uint8_t>& visible, Target& target)
	{
		const Sprites::Image& original = drawing.Picture->Original;
		const Sprites::Image& detailed = drawing.Picture->Detailed;
		const int32_t scale = HdLayer::Scale;
		const int32_t width = drawing.Width;
		const uint8_t* table = drawing.ColorTable;
		for (int32_t y = 0; y < drawing.Height; ++y)
		{
			const uint8_t* after = drawing.After + (size_t)y * drawing.AfterStride;
			for (int32_t x = 0; x < width; ++x)
			{
				const size_t position = (size_t)y * width + x;
				const size_t source = ((size_t)(drawing.SourceY + y) * scale * detailed.Width) + (size_t)(drawing.SourceX + x) * scale;
				const uint8_t* opaque = &detailed.Opaque[source];
				const uint8_t* pixels = &detailed.Pixels[source];
				const uint8_t before = drawing.Before[position];
				if (!visible[position])
				{
					// The outline of the replacement may reach into a pixel the original leaves empty
					const bool isEmpty = !original.Opaque[(size_t)(drawing.SourceY + y) * original.Width + drawing.SourceX + x];
					const bool isOutline = isEmpty && ((x > 0 && visible[position - 1]) || (x + 1 < width && visible[position + 1])
						|| (y > 0 && visible[position - width]) || (y + 1 < drawing.Height && visible[position + width]));

					bool isAny = false;
					for (int32_t row = 0; isOutline && row < scale; ++row)
					{
						for (int32_t i = 0; i < scale; ++i)
							isAny |= opaque[(size_t)row * detailed.Width + i] != 0;
					}

					if (!isAny)
					{
						if (after[x] != before)
							target.Forget(x, y);

						continue;
					}
				}

				Blocks blocks;
				if (!target.Locate(x, y, before, &blocks))
					continue;

				for (int32_t row = 0; row < scale; ++row)
				{
					const uint8_t* rowOpaque = opaque + (size_t)row * detailed.Width;
					const uint8_t* rowPixels = pixels + (size_t)row * detailed.Width;
					const uint8_t* below = blocks.Below ? blocks.Below + (size_t)row * blocks.BelowStride : nullptr;
					uint8_t* output = blocks.Output + (size_t)row * blocks.OutputStride;
					if (drawing.Blend)
					{
						const uint8_t usual = original.Pixels[(size_t)(drawing.SourceY + y) * original.Width + drawing.SourceX + x];
						for (int32_t i = 0; i < scale; ++i)
						{
							const uint8_t under = below ? below[i] : before;
							const uint8_t color = drawing.Blend->IsKnown[rowPixels[i]] ? rowPixels[i] : usual;
							output[i] = rowOpaque[i] && drawing.Blend->IsKnown[color] ? drawing.Blend->Rows[color][under] : under;
						}

						continue;
					}

					if (scale == 4 && table == nullptr)
					{
						// 1 becomes 0xFF
						const uint32_t mask = ReadFour(rowOpaque) * 0xFF;
						const uint32_t rest = below ? ReadFour(below) : before * 0x01010101u;
						const uint32_t value = (ReadFour(rowPixels) & mask) | (rest & ~mask);
						memcpy(output, &value, sizeof(value));
						continue;
					}

					// Transparent parts show what was there before, which can be another replacement
					for (int32_t i = 0; i < scale; ++i)
						output[i] = rowOpaque[i] ? (table ? table[rowPixels[i]] : rowPixels[i]) : (below ? below[i] : before);
				}

				target.Finish(x, y, after[x]);
			}
		}
	}

	template<class Target>
	bool PutShade(const Drawing& drawing, Target& target)
	{
		// A shadow turns every color into another one, always in the same way
		uint8_t learned[256];
		bool isKnown[256] = {};
		int32_t changed = 0;
		int32_t conflicts = 0;
		int32_t unexplained = 0;
		for (int32_t y = 0; y < drawing.Height; ++y)
		{
			const uint8_t* before = drawing.Before + (size_t)y * drawing.Width;
			const uint8_t* after = drawing.After + (size_t)y * drawing.AfterStride;
			for (int32_t x = 0; x < drawing.Width; ++x)
			{
				if (before[x] == after[x])
					continue;

				++changed;
				if (!isKnown[before[x]])
				{
					isKnown[before[x]] = true;
					learned[before[x]] = after[x];
				}
				else if (learned[before[x]] != after[x])
				{
					++conflicts;
				}

				if (drawing.ShadeTable == nullptr || drawing.ShadeTable[before[x]] != after[x])
					++unexplained;
			}
		}

		if (changed == 0 || conflicts > 0)
			return false;

		const uint8_t* table = unexplained == 0 ? drawing.ShadeTable : nullptr;
		const Sprites::Image* mask = drawing.Picture ? &drawing.Picture->Detailed : nullptr;
		const int32_t scale = HdLayer::Scale;
		for (int32_t y = 0; y < drawing.Height; ++y)
		{
			const uint8_t* before = drawing.Before + (size_t)y * drawing.Width;
			const uint8_t* after = drawing.After + (size_t)y * drawing.AfterStride;
			for (int32_t x = 0; x < drawing.Width; ++x)
			{
				if (before[x] == after[x])
					continue;

				Blocks blocks;
				if (!target.Locate(x, y, before[x], &blocks))
					continue;

				if (blocks.Below == nullptr)
				{
					target.Forget(x, y);
					continue;
				}

				const uint8_t* opaque = mask ? &mask->Opaque[(size_t)(drawing.SourceY + y) * scale * mask->Width + (size_t)(drawing.SourceX + x) * scale] : nullptr;
				for (int32_t row = 0; row < scale; ++row)
				{
					for (int32_t i = 0; i < scale; ++i)
					{
						const uint8_t below = blocks.Below[(size_t)row * blocks.BelowStride + i];
						const bool isShaded = opaque == nullptr || opaque[(size_t)row * mask->Width + i];
						blocks.Output[(size_t)row * blocks.OutputStride + i] = !isShaded ? below : (table ? table[below] : (isKnown[below] ? learned[below] : after[x]));
					}
				}

				target.Finish(x, y, after[x]);
			}
		}

		return true;
	}

	// The buffer is only there so it doesn't have to be made again every time
	template<class Target>
	Result Repeat(const Drawing& drawing, bool canBeShade, std::vector<uint8_t>& visible, Target& target)
	{
		if (drawing.Picture != nullptr)
		{
			// What the pixels of the picture became: hidden behind something else, drawn as expected, or something this doesn't know (transparency)
			const Sprites::Image& original = drawing.Picture->Original;
			visible.assign((size_t)drawing.Width * drawing.Height, 0);
			int32_t drawn = 0;
			int32_t unknown = 0;
			for (int32_t y = 0; y < drawing.Height; ++y)
			{
				const uint8_t* before = drawing.Before + (size_t)y * drawing.Width;
				const uint8_t* after = drawing.After + (size_t)y * drawing.AfterStride;
				const size_t source = (size_t)(drawing.SourceY + y) * original.Width + drawing.SourceX;
				for (int32_t x = 0; x < drawing.Width; ++x)
				{
					if (!original.Opaque[source + x])
						continue;

					const uint8_t index = original.Pixels[source + x];
					const uint8_t expected = drawing.Blend ? drawing.Blend->Rows[index][before[x]] : (drawing.ColorTable ? drawing.ColorTable[index] : index);
					if (after[x] == expected && (!drawing.Blend || drawing.Blend->IsKnown[index]))
					{
						visible[(size_t)y * drawing.Width + x] = 1;
						++drawn;
					}
					else if (after[x] != before[x])
					{
						++unknown;
					}
				}
			}

			if (drawn > 0 && unknown * 4 <= drawn)
			{
				PutPicture(drawing, visible, target);
				return Result::Picture;
			}
		}

		return canBeShade && PutShade(drawing, target) ? Result::Shade : Result::Nothing;
	}
}
