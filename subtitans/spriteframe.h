#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

// The pictures of the sprites, the way the game stores them
namespace Sprites {
#pragma pack(push, 1)
	// Followed by the positions of every 16th row, counted from the end of this header, and the pixels
	struct Frame {
		uint32_t Size; // Including this header
		uint32_t CanvasWidth;
		uint32_t CanvasHeight;
		uint16_t Flags; // From bit 10: how many positions of rows there are, up to 7
		int16_t X; // On the canvas
		int16_t Y;
		int16_t Width;
		int16_t Height;
	};
#pragma pack(pop)

	constexpr uint32_t LargestFrame = 0x400000;

	// Run length encoding used by the game: 0-127 transparent pixels, 128-191 a number of different pixels, 192-255 a repeated pixel
	struct Image {
		int32_t Width = 0;
		int32_t Height = 0;
		std::vector<uint8_t> Pixels;
		std::vector<uint8_t> Opaque;

		void Create(int32_t width, int32_t height)
		{
			Width = width;
			Height = height;
			Pixels.assign((size_t)width * height, 0);
			Opaque.assign((size_t)width * height, 0);
		}

		size_t GetSize() const { return Pixels.size() + Opaque.size(); }

		bool Decode(const uint8_t* data, size_t size, int32_t width, int32_t height)
		{
			Create(width, height);

			size_t position = 0;
			for (int32_t y = 0; y < height; ++y)
			{
				const size_t row = (size_t)y * width;
				int32_t x = 0;
				while (x < width)
				{
					if (position >= size)
						return false;

					const uint8_t code = data[position++];
					const int32_t count = code < 0x80 ? code : code & 0x3F;
					if (x + count > width)
						return false;

					if (code >= 0x80 && count > 0)
					{
						const size_t length = code < 0xC0 ? count : 1;
						if (position + length > size)
							return false;

						if (code < 0xC0)
							memcpy(&Pixels[row + x], data + position, count);
						else
							memset(&Pixels[row + x], data[position], count);

						memset(&Opaque[row + x], 1, count);
						position += length;
					}

					x += count;
				}
			}

			return true;
		}

		bool Decode(const Frame* frame)
		{
			const size_t header = sizeof(Frame) + 2 * (frame->Flags >> 10);
			return frame->Size > header && frame->Size <= LargestFrame && frame->Width > 0 && frame->Height > 0
				&& Decode((const uint8_t*)frame + header, frame->Size - header, frame->Width, frame->Height);
		}

		// The opposite: a picture the game can draw
		bool Encode(const Frame& like, int32_t x, int32_t y, std::vector<uint8_t>* result) const
		{
			const int32_t positions = Height / 16 < 7 ? Height / 16 : 7;
			result->assign(sizeof(Frame) + 2 * (size_t)positions, 0);
			for (int32_t row = 0; row < Height; ++row)
			{
				if (row > 0 && row % 16 == 0 && row / 16 <= positions)
				{
					const size_t position = result->size() - sizeof(Frame);
					if (position > 0xFFFF)
						return false;

					const uint16_t value = (uint16_t)position;
					memcpy(&(*result)[sizeof(Frame) + 2 * ((size_t)row / 16 - 1)], &value, sizeof(value));
				}

				const uint8_t* pixels = &Pixels[(size_t)row * Width];
				const uint8_t* opaque = &Opaque[(size_t)row * Width];
				int32_t column = 0;
				while (column < Width)
				{
					int32_t end = column + 1;
					if (!opaque[column])
					{
						while (end < Width && end - column < 0x7F && !opaque[end])
							++end;

						result->push_back((uint8_t)(end - column));
					}
					else
					{
						while (end < Width && end - column < 0x3F && opaque[end] && pixels[end] == pixels[column])
							++end;

						if (end - column >= 3)
						{
							result->push_back((uint8_t)(0xC0 | (end - column)));
							result->push_back(pixels[column]);
						}
						else
						{
							// Until the next three equal ones
							end = column + 1;
							while (end < Width && end - column < 0x3F && opaque[end]
								&& !(end + 2 < Width && opaque[end + 1] && opaque[end + 2] && pixels[end] == pixels[end + 1] && pixels[end] == pixels[end + 2]))
								++end;

							result->push_back((uint8_t)(0x80 | (end - column)));
							result->insert(result->end(), pixels + column, pixels + end);
						}
					}

					column = end;
				}
			}

			Frame header = like;
			header.Size = (uint32_t)result->size();
			header.Flags = (uint16_t)((like.Flags & 0x3FF) | (positions << 10));
			header.X = (int16_t)x;
			header.Y = (int16_t)y;
			header.Width = (int16_t)Width;
			header.Height = (int16_t)Height;
			memcpy(result->data(), &header, sizeof(header));
			return true;
		}
	};

	// A frame that can be drawn in high resolution
	struct Picture {
		Image Original;
		Image Detailed;
	};
}
