#include "subtitans.h"
#include "surface.h"
#include "hdpack.h"
#include "hdcompose.h"
#include "hdspritespatch.h"
#include "hdlandscape.h"
#include "parallel.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <unordered_map>
#include <emmintrin.h>

using Sprites::Frame;

namespace HdLandscape {
	// The map of the game
	constexpr int32_t MapPixels = 0x0C;
	constexpr int32_t MapPitch = 0x28;
	constexpr int32_t MapHeight = 0x2C;
	constexpr int32_t MapClip = 0x30; // left, top, right, bottom
	constexpr int32_t MapDrawingMode = 0x124; // 0: triangles with textures
	constexpr int32_t MapColorTable = 0x298; // Used for everything once it has been drawn, usually there's none
	constexpr int32_t MapShadeTables = 0x27C;
	constexpr int32_t MapShadeTableCount = 0x278;
	constexpr int32_t MapZoom = 0x2F0; // Percent: 100, 67 or 40
	constexpr int32_t MapNearest = 0x16C;
	constexpr int32_t MapFarthest = 0x170;
	constexpr int32_t MapDepths = 0x14; // 16 bits per pixel
	constexpr int32_t MapHazyPixels = 0x1C; // A copy of the upper rows with darker colors
	constexpr int32_t MapHazyRows = 0x174;
	constexpr int32_t MapHazeTables = 0x158; // For the upper 8 bits of the depth
	constexpr int32_t MapFogTables = 0x154;
	constexpr int32_t MapFogTableCounts = 0x148; // 3 numbers: from clear to seen before, from there to black, and one more group. Without the first table, which changes nothing

	// A cell of the map
	constexpr int32_t CellOverlayKey = 0x0A;
	constexpr int32_t CellShadedTexture = 0x0C; // Used instead of the others when it's there
	constexpr int32_t CellTexture = 0x10;
	constexpr int32_t CellOverlay = 0x14;

	constexpr int32_t TextureSize = 64;
	constexpr size_t TextureBytes = TextureSize * TextureSize;
	constexpr uint8_t Key = 255; // No texture has this color, except for the parts that can be seen through

	// More than what's visible, so the picture that's still on the screen doesn't change when the camera has moved a bit
	constexpr int32_t Margin = 128;
	constexpr size_t MostShadedTextures = 600;
	constexpr size_t MostDirtyAreas = 64;

	typedef void(__thiscall* DrawFunction)(uint8_t* map);
	typedef void(__thiscall* DrawFaceFunction)(uint8_t* map, const uint8_t* cell, int32_t face, const void* vertices);
	typedef int(__thiscall* MoveFunction)(uint8_t* map, int32_t toX, int32_t toY, int32_t fromX, int32_t fromY, int32_t width, int32_t height, int32_t depth);
	typedef int(__thiscall* DrawDecorationFunction)(uint8_t* map, uint8_t* pixels, int32_t pitch, const Frame* frame, int32_t x, int32_t y, int32_t depth, int32_t part, int32_t isShadow);

	typedef void(__stdcall* CopyDarkFunction)(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height, const uint8_t* table);
	typedef void(__stdcall* CopyFogFunction)(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, const uint8_t* fog, int32_t fogPitch, int32_t width, int32_t height, const uint8_t* tables);

	static DrawFunction Draw = nullptr;
	static DrawFaceFunction DrawFace = nullptr;
	static MoveFunction Move = nullptr;
	static DrawDecorationFunction DrawDecoration = nullptr;
	static DrawFunction AddHaze = nullptr;
	typedef int(__thiscall* DrawShadowFunction)(uint8_t* scene, uint8_t* pixels, int32_t pitch, const int16_t* points, int32_t count, int32_t isFlat, const uint8_t* table);
	static DrawShadowFunction DrawShadow = nullptr;
	static CopyDarkFunction CopyDark = nullptr;
	static CopyFogFunction CopyFog = nullptr;
	static const Surface* Scene = nullptr; // The map without fog

	// Memory of the game
	static const int32_t* Vertices = nullptr;
	static const int32_t* TextureCoordinates = nullptr;
	static const uint8_t* const* PartlyShadedTable = nullptr;
	static const uint8_t* const* FullyShadedTable = nullptr;

	// The textures
	static HdPack Pack;
	struct PackedTexture {
		HdPack::Entry Entry;
		std::vector<uint8_t> Pixels; // Once it has been used
	};
	static std::unordered_map<uint64_t, PackedTexture> Textures;

	struct Texture {
		uint8_t Original[TextureBytes]; // The game uses the same memory again for other landscapes
		const uint8_t* Pixels = nullptr;
		int32_t Scale = 1;
	};

	struct ShadedTexture {
		uint8_t Original[TextureBytes];
		std::vector<uint8_t> Pixels;
		uint32_t LastUse = 0;
	};

	static std::unordered_map<const uint8_t*, std::unique_ptr<Texture>> KnownTextures;
	static std::unordered_map<const uint8_t*, std::unique_ptr<ShadedTexture>> ShadedTextures;
	static uint32_t Uses = 0;

	// The ring
	static std::mutex Mutex;
	static uint8_t* Map = nullptr;
	static const uint8_t* Buffer = nullptr; // Of the game
	static int32_t BufferPitch = 0;
	static int32_t BufferHeight = 0;
	static int32_t Width = 0; // In pixels of the game
	static int32_t Height = 0;
	static int32_t OriginX = 0; // Of the buffer within the endless landscape
	static int32_t OriginY = 0;
	static uint32_t Generation = 0;
	static std::vector<uint8_t> Pixels; // High resolution
	static std::vector<uint8_t> Known; // What the buffer of the game looked like at that time
	static std::vector<uint8_t> States; // HdLayer::Landscape or HdLayer::Nothing
	static std::vector<RECT> DirtyAreas; // Within the ring, in pixels of the game

	// The colors of the distance and the fog
	static const uint8_t* HazyBuffer = nullptr; // Of the game
	static const uint8_t* Depths = nullptr;
	static int32_t HazyRows = 0;
	static std::vector<uint8_t> Tables((size_t)TableRows * 256);
	static uint32_t TablesVersion = 0;
	static const uint8_t* FogTables = nullptr; // Of the game

	// While the game draws
	static bool IsDrawing = false;
	static bool IsCleared = false;
	static RECT Clip;

	// For the log
	static bool IsLogging = false;
	struct {
		uint32_t Faces;
		uint32_t Decorations;
		uint32_t Repeated;
		uint32_t Shades;
		uint32_t Unknown;
		uint32_t MissingTextures;
		uint32_t FailedTextures;
		uint32_t MadeTextures;
		double OwnTime;
	} Counts;

	static double Now()
	{
		static LARGE_INTEGER frequency = {};
		if (frequency.QuadPart == 0)
			QueryPerformanceFrequency(&frequency);

		LARGE_INTEGER counter;
		QueryPerformanceCounter(&counter);
		return counter.QuadPart * 1000. / frequency.QuadPart;
	}

	template<class T>
	static T& Field(uint8_t* object, int32_t offset)
	{
		return *(T*)(object + offset);
	}

	template<class T>
	static T Field(const uint8_t* object, int32_t offset)
	{
		return *(const T*)(object + offset);
	}

	static int32_t Wrap(int32_t value, int32_t size)
	{
		const int32_t rest = value % size;
		return rest < 0 ? rest + size : rest;
	}

	static uint8_t* GetRingBlock(int32_t ringX, int32_t ringY)
	{
		return &Pixels[((size_t)ringY * HdLayer::Scale * Width + ringX) * HdLayer::Scale];
	}

	static int32_t GetStride()
	{
		return Width * HdLayer::Scale;
	}

	static void ReadTables(const uint8_t* map)
	{
		const uint8_t* haze = Field<const uint8_t*>(map, MapHazeTables);
		const uint8_t* fog = Field<const uint8_t*>(map, MapFogTables);
		const size_t hazeSize = haze ? (size_t)HdLayer::HazeLevels * 256 : 0;
		const int32_t* fogCounts = (const int32_t*)(map + MapFogTableCounts);
		const size_t fogSize = fog ? (size_t)max(0, min(HdLayer::FogLevels, fogCounts[0] + fogCounts[1] + fogCounts[2] + 1)) * 256 : 0;
		uint8_t* fogCopy = &Tables[(size_t)HdLayer::HazeLevels * 256];
		FogTables = fog;
		if (TablesVersion != 0 && (hazeSize == 0 || memcmp(Tables.data(), haze, hazeSize) == 0) && (fogSize == 0 || memcmp(fogCopy, fog, fogSize) == 0))
			return;

		memcpy(Tables.data(), haze, hazeSize);
		memcpy(fogCopy, fog, fogSize);
		++TablesVersion;
	}

	// Calls the function with the parts of a row or column that stay within the ring: position, position in the ring, length
	template<class Function>
	static void Split(int32_t position, int32_t length, int32_t origin, int32_t size, const Function& function)
	{
		while (length > 0)
		{
			const int32_t start = Wrap(position + origin, size);
			const int32_t count = min(length, size - start);
			function(position, start, count);
			position += count;
			length -= count;
		}
	}

	// Textures

	// The textures of a landscape that isn't shown anymore
	static void ForgetTextures()
	{
		KnownTextures.clear();
		ShadedTextures.clear();
		for (auto& texture : Textures)
			std::vector<uint8_t>().swap(texture.second.Pixels);
	}

	static const Texture* FindTexture(const uint8_t* original)
	{
		std::unique_ptr<Texture>& texture = KnownTextures[original];
		if (texture && memcmp(texture->Original, original, TextureBytes) == 0)
			return texture.get();

		if (!texture)
			texture.reset(new Texture());

		memcpy(texture->Original, original, TextureBytes);
		texture->Pixels = texture->Original;
		texture->Scale = 1;

		const auto iterator = Textures.find(HdPack::Hash(original, TextureBytes));
		if (iterator == Textures.end() || (iterator->second.Pixels.empty() && !Pack.Read(iterator->second.Entry, &iterator->second.Pixels)))
		{
			++Counts.MissingTextures;
			return texture.get();
		}

		texture->Pixels = iterator->second.Pixels.data();
		texture->Scale = Pack.GetScale();
		return texture.get();
	}

	// The game puts a second texture on top of the first one and makes the parts in the shadow of a hill darker.
	// The same is done here, with softer edges of the shadows
	static bool MakeShadedTexture(const uint8_t* cell, ShadedTexture* result)
	{
		const uint8_t* base = Field<const uint8_t*>(cell, CellTexture);
		const uint8_t* overlay = Field<const uint8_t*>(cell, CellOverlay);
		const uint8_t key = cell[CellOverlayKey];
		if (base == nullptr)
		{
			base = overlay;
			overlay = nullptr;
		}

		if (base == nullptr)
			return false;

		const uint8_t* partly = *PartlyShadedTable;
		const uint8_t* fully = *FullyShadedTable;
		if (partly == nullptr || fully == nullptr)
			return false;

		constexpr uint8_t Unsure = 0xFF;
		static uint8_t shades[TextureBytes];
		static bool canBe[TextureBytes][3];
		int32_t failures = 0;
		bool isShaded = false;
		bool isAnyUnsure = false;
		for (size_t i = 0; i < TextureBytes; ++i)
		{
			const uint8_t color = overlay && overlay[i] != key ? overlay[i] : base[i];
			canBe[i][0] = result->Original[i] == color;
			canBe[i][1] = result->Original[i] == partly[color];
			canBe[i][2] = result->Original[i] == fully[color];
			const int32_t count = canBe[i][0] + canBe[i][1] + canBe[i][2];
			failures += count == 0;
			shades[i] = count == 1 ? (canBe[i][0] ? 0 : (canBe[i][1] ? 1 : 2)) : Unsure;
			isAnyUnsure |= count != 1;
			isShaded |= count == 1 && !canBe[i][0];
		}

		if (failures * 50 > (int32_t)TextureBytes)
			return false;

		// Some colors stay the same in a shadow, the pixels around them know better
		for (int32_t round = 0; isShaded && isAnyUnsure && round < 4; ++round)
		{
			static uint8_t previous[TextureBytes];
			memcpy(previous, shades, sizeof(previous));
			isAnyUnsure = false;
			for (int32_t y = 0; y < TextureSize; ++y)
			{
				for (int32_t x = 0; x < TextureSize; ++x)
				{
					const int32_t position = y * TextureSize + x;
					if (previous[position] != Unsure)
						continue;

					int32_t counts[3] = {};
					for (int32_t v = max(0, y - 1); v <= min(TextureSize - 1, y + 1); ++v)
					{
						for (int32_t u = max(0, x - 1); u <= min(TextureSize - 1, x + 1); ++u)
						{
							const uint8_t shade = previous[v * TextureSize + u];
							if (shade != Unsure && (canBe[position][shade] || !(canBe[position][0] || canBe[position][1] || canBe[position][2])))
								++counts[shade];
						}
					}

					const int32_t best = counts[0] >= counts[1] ? (counts[0] >= counts[2] ? 0 : 2) : (counts[1] >= counts[2] ? 1 : 2);
					if (counts[best] > 0)
						shades[position] = (uint8_t)best;
					else
						isAnyUnsure = true;
				}
			}
		}

		if (isAnyUnsure || !isShaded)
		{
			for (uint8_t& shade : shades)
				shade = shade == Unsure ? 0 : shade;
		}

		const Texture* detailedBase = FindTexture(base);
		const Texture* detailedOverlay = overlay ? FindTexture(overlay) : nullptr;
		if (detailedBase->Scale != Pack.GetScale() || (detailedOverlay && detailedOverlay->Scale != Pack.GetScale()))
			return false;

		const int32_t scale = Pack.GetScale();
		const int32_t size = TextureSize * scale;
		result->Pixels.resize((size_t)size * size);
		const uint8_t* tables[3] = { nullptr, partly, fully };
		constexpr int32_t Parts = 8;
		Parallel::Run(Parts, [&](int32_t part) {
			for (int32_t y = size * part / Parts; y < size * (part + 1) / Parts; ++y)
			{
				// Twice the position between the centers of the pixels of the original, in parts of the scale
				const int32_t v = max(0, min((TextureSize - 1) * 2 * scale, y * 2 + 1 - scale));
				const int32_t row = min(v / (2 * scale), TextureSize - 2);
				const int32_t weightY = v - row * 2 * scale;
				for (int32_t x = 0; x < size; ++x)
				{
					const size_t position = (size_t)y * size + x;
					uint8_t color = detailedBase->Pixels[position];
					if (detailedOverlay)
					{
						const uint8_t above = detailedOverlay->Pixels[position];
						const bool isTransparent = key == Key ? above == Key : overlay[(y / scale) * TextureSize + x / scale] == key;
						if (!isTransparent)
							color = above;
					}

					if (isShaded)
					{
						const int32_t u = max(0, min((TextureSize - 1) * 2 * scale, x * 2 + 1 - scale));
						const int32_t column = min(u / (2 * scale), TextureSize - 2);
						const int32_t weightX = u - column * 2 * scale;
						const uint8_t* corner = &shades[row * TextureSize + column];
						const int32_t whole = 2 * scale;
						const int32_t shade = (corner[0] * (whole - weightX) + corner[1] * weightX) * (whole - weightY)
							+ (corner[TextureSize] * (whole - weightX) + corner[TextureSize + 1] * weightX) * weightY;
						const uint8_t* table = tables[(shade * 2 + whole * whole) / (2 * whole * whole)];
						if (table)
							color = table[color];
					}

					result->Pixels[position] = color;
				}
			}
		});

		return true;
	}

	static void ThrowUnusedAway()
	{
		for (auto iterator = ShadedTextures.begin(); iterator != ShadedTextures.end();)
		{
			if (Uses - iterator->second->LastUse > MostShadedTextures * 4)
				iterator = ShadedTextures.erase(iterator);
			else
				++iterator;
		}

		if (ShadedTextures.size() > MostShadedTextures)
			ShadedTextures.clear();
	}

	static void DrawTriangles();

	static const uint8_t* GetTexture(const uint8_t* cell, int32_t* scale)
	{
		const uint8_t* shaded = Field<const uint8_t*>(cell, CellShadedTexture);
		if (shaded == nullptr)
		{
			const uint8_t* original = Field<const uint8_t*>(cell, CellTexture);
			if (original == nullptr)
				return nullptr;

			const Texture* texture = FindTexture(original);
			*scale = texture->Scale;
			return texture->Pixels;
		}

		std::unique_ptr<ShadedTexture>& texture = ShadedTextures[shaded];
		if (!texture || memcmp(texture->Original, shaded, TextureBytes) != 0)
		{
			if (!texture)
				texture.reset(new ShadedTexture());

			// Triangles that still have to be drawn may use the previous version
			DrawTriangles();
			memcpy(texture->Original, shaded, TextureBytes);
			++Counts.MadeTextures;
			if (!MakeShadedTexture(cell, texture.get()))
			{
				texture->Pixels.clear();
				++Counts.FailedTextures;
			}
		}

		texture->LastUse = ++Uses;
		*scale = texture->Pixels.empty() ? 1 : Pack.GetScale();
		return texture->Pixels.empty() ? texture->Original : texture->Pixels.data();
	}

	// Triangles

	struct Point {
		double X;
		double Y;
		double U;
		double V;
	};

	// They're collected first and drawn together, by several threads
	struct Triangle {
		Point Points[3]; // From top to bottom, in high resolution
		const uint8_t* Texture;
		int32_t TextureScale;
	};
	static std::vector<Triangle> Triangles;

	// Colors of a palette can't be mixed, so neighbors read slightly different positions of the texture.
	// Together they look like a mix of the closest pixels of the texture, instead of showing them as squares
	static void DrawSpan(uint8_t* output, int32_t count, int32_t x, int32_t y, int32_t u, int32_t v, int32_t stepU, int32_t stepV, const uint8_t* texture, int32_t shift)
	{
		constexpr int32_t Part = 0x2000; // An eighth of a pixel of the texture
		static const int32_t shifts[2][2][2] = { { { -1 * Part, -3 * Part }, { 1 * Part, 3 * Part } }, { { 3 * Part, 1 * Part }, { -3 * Part, -1 * Part } } };
		const int32_t (&pattern)[2][2] = shifts[y & 1];
		const int32_t size = TextureSize << shift;
		const int32_t row = 6 + shift;
		const int32_t limit = (size << 16) - 1;
		const int64_t lastU = u + (int64_t)stepU * (count - 1);
		const int64_t lastV = v + (int64_t)stepV * (count - 1);
		const auto isInside = [limit](int64_t value) { return value >= 4 * Part && value <= limit - 4 * Part; };
		if (isInside(u) && isInside(v) && isInside(lastU) && isInside(lastV))
		{
			const int32_t (&even)[2] = pattern[x & 1];
			const int32_t (&odd)[2] = pattern[(x + 1) & 1];
			uint32_t firstU = u + even[0];
			uint32_t firstV = v + even[1];
			uint32_t secondU = u + stepU + odd[0];
			uint32_t secondV = v + stepV + odd[1];
			const uint32_t twiceU = 2 * stepU;
			const uint32_t twiceV = 2 * stepV;
			int32_t i = 0;
			for (; i + 2 <= count; i += 2)
			{
				output[i] = texture[((firstV >> 16) << row) + (firstU >> 16)];
				output[i + 1] = texture[((secondV >> 16) << row) + (secondU >> 16)];
				firstU += twiceU;
				firstV += twiceV;
				secondU += twiceU;
				secondV += twiceV;
			}

			if (i < count)
				output[i] = texture[((firstV >> 16) << row) + (firstU >> 16)];

			return;
		}

		for (int32_t i = 0; i < count; ++i)
		{
			const int32_t (&offset)[2] = pattern[(x + i) & 1];
			output[i] = texture[((max(0, min(limit, v + offset[1])) >> 16) << row) + (max(0, min(limit, u + offset[0])) >> 16)];
			u += stepU;
			v += stepV;
		}
	}

	static void AddTriangle(const uint8_t* texture, int32_t textureScale)
	{
		const int32_t scale = HdLayer::Scale;
		Triangle triangle;
		triangle.Texture = texture;
		triangle.TextureScale = textureScale;
		for (int32_t i = 0; i < 3; ++i)
		{
			Point& point = triangle.Points[i];
			point.X = Vertices[i * 4] / 65536. * scale;
			point.Y = Vertices[i * 4 + 1] / 65536. * scale;
			point.U = TextureCoordinates[i * 2] * (double)textureScale;
			point.V = TextureCoordinates[i * 2 + 1] * (double)textureScale;
		}

		std::sort(triangle.Points, triangle.Points + 3, [](const Point& a, const Point& b) { return a.Y < b.Y || (a.Y == b.Y && a.X < b.X); });
		Triangles.push_back(triangle);
	}

	// The rows are those of the game's buffer
	static void DrawTriangle(const Triangle& triangle, int32_t top, int32_t bottom)
	{
		const int32_t scale = HdLayer::Scale;
		const int32_t shift = triangle.TextureScale == 4 ? 2 : (triangle.TextureScale == 2 ? 1 : 0);
		const uint8_t* texture = triangle.Texture;
		const Point& a = triangle.Points[0];
		const Point& b = triangle.Points[1];
		const Point& c = triangle.Points[2];
		const double area = (b.X - a.X) * (c.Y - a.Y) - (c.X - a.X) * (b.Y - a.Y);
		if (fabs(area) < 0.5)
			return;

		// The change of the texture coordinates per pixel is the same everywhere
		const double stepUX = ((b.U - a.U) * (c.Y - a.Y) - (c.U - a.U) * (b.Y - a.Y)) / area;
		const double stepUY = ((c.U - a.U) * (b.X - a.X) - (b.U - a.U) * (c.X - a.X)) / area;
		const double stepVX = ((b.V - a.V) * (c.Y - a.Y) - (c.V - a.V) * (b.Y - a.Y)) / area;
		const double stepVY = ((c.V - a.V) * (b.X - a.X) - (b.V - a.V) * (c.X - a.X)) / area;
		const int32_t clipLeft = Clip.left * scale;
		const int32_t clipRight = Clip.right * scale;
		const int32_t firstRow = max(top * scale, (int32_t)ceil(a.Y - 0.5));
		const int32_t lastRow = min(bottom * scale, (int32_t)ceil(c.Y - 0.5));
		const int32_t ringWidth = Width * scale;
		const int32_t ringHeight = Height * scale;
		for (int32_t y = firstRow; y < lastRow; ++y)
		{
			const double center = y + 0.5;
			const double longSide = a.X + (center - a.Y) * (c.X - a.X) / (c.Y - a.Y);
			const Point& start = center < b.Y ? a : b;
			const Point& end = center < b.Y ? b : c;
			if (end.Y <= start.Y)
				continue;

			const double shortSide = start.X + (center - start.Y) * (end.X - start.X) / (end.Y - start.Y);
			const int32_t left = max(clipLeft, (int32_t)ceil(min(longSide, shortSide) - 0.5));
			const int32_t right = min(clipRight, (int32_t)ceil(max(longSide, shortSide) - 0.5));
			if (left >= right)
				continue;

			const double offsetX = left + 0.5 - a.X;
			const double offsetY = center - a.Y;
			int32_t u = (int32_t)(a.U + stepUX * offsetX + stepUY * offsetY);
			int32_t v = (int32_t)(a.V + stepVX * offsetX + stepVY * offsetY);
			const int32_t ringY = Wrap(y + OriginY * scale, ringHeight);
			uint8_t* row = &Pixels[(size_t)ringY * ringWidth];
			Split(left, right - left, OriginX * scale, ringWidth, [&](int32_t, int32_t ringX, int32_t count) {
				DrawSpan(row + ringX, count, ringX, ringY, u, v, (int32_t)stepUX, (int32_t)stepVX, texture, shift);
				u += (int32_t)stepUX * count;
				v += (int32_t)stepVX * count;
			});
		}
	}

	// A part of the landscape

	// Calls the function with the first and the last row of every part of the clip rectangle
	static void ForRows(const std::function<void(int32_t, int32_t)>& function)
	{
		constexpr int32_t PartSize = 8000; // Pixels of the game. Less than this isn't worth another thread
		constexpr int32_t MostParts = 24;
		const int32_t rows = Clip.bottom - Clip.top;
		const int32_t parts = max(1, min(min(rows, MostParts), (Clip.right - Clip.left) * rows / PartSize));
		Parallel::Run(parts, [&](int32_t part) {
			function(Clip.top + rows * part / parts, Clip.top + rows * (part + 1) / parts);
		});
	}

	static void Begin(uint8_t* map)
	{
		Clip = { max(0, Field<int32_t>(map, MapClip)), max(0, Field<int32_t>(map, MapClip + 4)),
			min(BufferPitch, Field<int32_t>(map, MapClip + 8)), min(BufferHeight, Field<int32_t>(map, MapClip + 12)) };
		IsDrawing = Clip.left < Clip.right && Clip.top < Clip.bottom;
		IsCleared = false;
		Triangles.clear();
	}

	// Whatever comes next has to be on top of the triangles
	static void DrawTriangles()
	{
		if (IsCleared && Triangles.empty())
			return;

		const int32_t scale = HdLayer::Scale;
		ForRows([scale](int32_t top, int32_t bottom) {
			for (int32_t y = IsCleared ? bottom : top; y < bottom; ++y)
			{
				// Nothing has been drawn here
				const int32_t ringY = Wrap(y + OriginY, Height);
				Split(Clip.left, Clip.right - Clip.left, OriginX, Width, [&](int32_t, int32_t ringX, int32_t count) {
					uint8_t* block = GetRingBlock(ringX, ringY);
					for (int32_t row = 0; row < scale; ++row)
						memset(block + (size_t)row * GetStride(), Key, (size_t)count * scale);
				});
			}

			for (const Triangle& triangle : Triangles)
				DrawTriangle(triangle, top, bottom);
		});

		IsCleared = true;
		Triangles.clear();
	}

	static bool HasKey(const uint8_t* pixels, int32_t count)
	{
		const __m128i key = _mm_set1_epi8((char)Key);
		int32_t x = 0;
		for (; x + 16 <= count; x += 16)
		{
			if (_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)(pixels + x)), key)))
				return true;
		}

		for (; x < count; ++x)
		{
			if (pixels[x] == Key)
				return true;
		}

		return false;
	}

	static void End(uint8_t* map)
	{
		if (!IsDrawing)
			return;

		DrawTriangles();
		IsDrawing = false;
		const uint8_t* table = Field<const uint8_t*>(map, MapColorTable);
		const int32_t scale = HdLayer::Scale;
		const int32_t stride = GetStride();
		ForRows([&](int32_t first, int32_t last) {
			for (int32_t y = first; y < last; ++y)
			{
				const int32_t ringY = Wrap(y + OriginY, Height);
				const uint8_t* original = Buffer + (size_t)y * BufferPitch;
				Split(Clip.left, Clip.right - Clip.left, OriginX, Width, [&](int32_t x, int32_t ringX, int32_t count) {
					uint8_t* block = GetRingBlock(ringX, ringY);
					uint8_t* states = &States[(size_t)ringY * Width + ringX];
					memcpy(&Known[(size_t)ringY * Width + ringX], original + x, count);

					bool hasKey = false;
					for (int32_t row = 0; row < scale; ++row)
					{
						uint8_t* pixels = block + (size_t)row * stride;
						hasKey |= HasKey(pixels, count * scale);
						if (table)
						{
							for (int32_t i = 0; i < count * scale; ++i)
								pixels[i] = pixels[i] == Key ? Key : table[pixels[i]];
						}
					}

					memset(states, HdLayer::Landscape, count);
					if (!hasKey)
						return;

					// The game has drawn something else there, or there's a small gap between two triangles
					for (int32_t i = 0; i < count; ++i)
					{
						int32_t missing = 0;
						for (int32_t row = 0; row < scale; ++row)
						{
							uint8_t* pixels = block + (size_t)row * stride + (size_t)i * scale;
							for (int32_t j = 0; j < scale; ++j)
							{
								if (pixels[j] == Key)
								{
									pixels[j] = original[x + i];
									++missing;
								}
							}
						}

						if (missing == scale * scale)
							states[i] = HdLayer::Nothing;
					}
				});
			}
		});

		Split(Clip.top, Clip.bottom - Clip.top, OriginY, Height, [&](int32_t, int32_t ringY, int32_t rows) {
			Split(Clip.left, Clip.right - Clip.left, OriginX, Width, [&](int32_t, int32_t ringX, int32_t count) {
				DirtyAreas.push_back({ ringX, ringY, ringX + count, ringY + rows });
			});
		});

		if (DirtyAreas.size() > MostDirtyAreas)
			DirtyAreas.assign(1, { 0, 0, Width, Height });
	}

	static void Log(char kind, uint8_t* map, double time)
	{
		static FILE* file = nullptr;
		if (!IsLogging || (file == nullptr && fopen_s(&file, "hd\\land.txt", "w") != 0) || file == nullptr)
			return;

		fprintf(file, "%c mode=%i clip=%i,%i,%i,%i of %ix%i origin=%i,%i table=%i faces=%u decorations=%u repeated=%u shades=%u unknown=%u made=%u failed=%u missing=%u shaded=%u time=%.2f of %.2f\n", kind,
			Field<int32_t>(map, MapDrawingMode), (int)Clip.left, (int)Clip.top, (int)Clip.right, (int)Clip.bottom, BufferPitch, BufferHeight, OriginX, OriginY,
			Field<const uint8_t*>(map, MapColorTable) != nullptr, Counts.Faces, Counts.Decorations, Counts.Repeated, Counts.Shades, Counts.Unknown,
			Counts.MadeTextures, Counts.FailedTextures, Counts.MissingTextures, (uint32_t)ShadedTextures.size(), Counts.OwnTime, time);
		fflush(file);
	}

	static void DrawPart(uint8_t* map, char kind)
	{
		memset(&Counts, 0, sizeof(Counts));
		const double start = Now();
		double own = start;
		{
			std::lock_guard<std::mutex> lock(Mutex);
			ReadTables(map);
			Begin(map);
			Counts.OwnTime += Now() - own;

			Draw(map);

			own = Now();
			End(map);
		}
		Counts.OwnTime += Now() - own;
		Log(kind, map, Now() - start);
	}

	static void __fastcall DrawEverythingHook(uint8_t* map)
	{
		uint8_t* pixels = Field<uint8_t*>(map, MapPixels);
		const int32_t pitch = Field<int32_t>(map, MapPitch);
		const int32_t height = Field<int32_t>(map, MapHeight);
		if (pixels == nullptr || pitch <= 0 || height <= 0 || pitch > 8192 || height > 8192)
		{
			Draw(map);
			return;
		}

		{
			std::lock_guard<std::mutex> lock(Mutex);
			Map = map;
			Buffer = pixels;

			const int32_t width = pitch + Margin;
			if (width != Width || height + Margin != Height)
			{
				Width = width;
				Height = height + Margin;
				Pixels.assign((size_t)Width * Height * HdLayer::Scale * HdLayer::Scale, 0);
				Known.assign((size_t)Width * Height, 0);
				States.assign((size_t)Width * Height, HdLayer::Nothing);
			}
			else
			{
				std::fill(States.begin(), States.end(), HdLayer::Nothing);
			}

			BufferPitch = pitch;
			BufferHeight = height;
			OriginX = 0;
			OriginY = 0;
			++Generation;
			DirtyAreas.clear();
		}

		// There are 720 textures in a landscape. With more than that, some belong to a previous mission
		constexpr size_t MostTextures = 1000;
		if (KnownTextures.size() > MostTextures)
			ForgetTextures();

		ThrowUnusedAway();
		DrawPart(map, 'E');
	}

	static void __fastcall DrawEdgeHook(uint8_t* map)
	{
		if (map == Map && Field<uint8_t*>(map, MapPixels) == Buffer && Field<int32_t>(map, MapPitch) == BufferPitch && Field<int32_t>(map, MapHeight) == BufferHeight)
			DrawPart(map, 'e');
		else
			Draw(map);
	}

	static int __fastcall MoveHook(uint8_t* map, void*, int32_t toX, int32_t toY, int32_t fromX, int32_t fromY, int32_t width, int32_t height, int32_t depth)
	{
		if (map == Map)
		{
			std::lock_guard<std::mutex> lock(Mutex);
			OriginX += fromX - toX;
			OriginY += fromY - toY;
		}

		return Move(map, toX, toY, fromX, fromY, width, height, depth);
	}

	static void __fastcall DrawFaceHook(uint8_t* map, void*, const uint8_t* cell, int32_t face, const void* vertices)
	{
		DrawFace(map, cell, face, vertices);
		if (!IsDrawing || map != Map || Field<int32_t>(map, MapDrawingMode) != 0)
			return;

		const double start = IsLogging ? Now() : 0.;
		int32_t scale = 1;
		const uint8_t* texture = GetTexture(cell, &scale);
		if (texture != nullptr)
			AddTriangle(texture, scale);

		if (IsLogging)
		{
			++Counts.Faces;
			Counts.OwnTime += Now() - start;
		}
	}

	// Plants and other things that belong to the landscape

	struct RingTarget {
		int32_t Left; // Of the drawing, within the buffer
		int32_t Top;

		bool Locate(int32_t x, int32_t y, uint8_t before, HdCompose::Blocks* blocks)
		{
			uint8_t* block = GetRingBlock(Wrap(Left + x + OriginX, Width), Wrap(Top + y + OriginY, Height));
			blocks->Output = block;
			blocks->OutputStride = GetStride();
			blocks->Below = block;
			blocks->BelowStride = GetStride();
			for (int32_t row = 0; row < HdLayer::Scale; ++row)
			{
				for (int32_t i = 0; i < HdLayer::Scale; ++i)
				{
					uint8_t& pixel = block[(size_t)row * GetStride() + i];
					if (pixel == Key)
						pixel = before;
				}
			}

			return true;
		}

		void Finish(int32_t, int32_t, uint8_t) {}

		void Forget(int32_t x, int32_t y)
		{
			uint8_t* block = GetRingBlock(Wrap(Left + x + OriginX, Width), Wrap(Top + y + OriginY, Height));
			for (int32_t row = 0; row < HdLayer::Scale; ++row)
				memset(block + (size_t)row * GetStride(), Key, HdLayer::Scale);
		}
	};

	static const uint8_t* GetShadeTable(const uint8_t* map, int32_t depth)
	{
		const int32_t nearest = Field<int32_t>(map, MapNearest);
		const int32_t range = Field<int32_t>(map, MapFarthest) - nearest;
		const int32_t count = Field<int32_t>(map, MapShadeTableCount);
		const uint8_t* tables = Field<const uint8_t*>(map, MapShadeTables);
		if (tables == nullptr || range == 0 || count <= 0)
			return nullptr;

		return tables + max(0, min(count - 1, (depth - nearest) * count / range)) * 256;
	}

	static int __fastcall DrawDecorationHook(uint8_t* map, void*, uint8_t* pixels, int32_t pitch, const Frame* frame, int32_t x, int32_t y, int32_t depth, int32_t part, int32_t isShadow)
	{
		// With pixels left out (2 of 3 or 2 of 5 are drawn) there's no high resolution version. The place is known well enough
		const int32_t zoom = Field<int32_t>(map, MapZoom);
		const int32_t divisor = zoom == 67 ? 3 : (zoom == 40 ? 5 : 2);
		const int32_t margin = divisor == 2 ? 0 : 4;
		const RECT area = {
			max(Clip.left, x + frame->X * 2 / divisor - margin),
			max(Clip.top, y + frame->Y * 2 / divisor - margin),
			min(Clip.right, x + (frame->X + frame->Width) * 2 / divisor + margin),
			min(Clip.bottom, y + (frame->Y + frame->Height) * 2 / divisor + margin)
		};
		if (!IsDrawing || map != Map || pixels != Buffer || area.left >= area.right || area.top >= area.bottom)
			return DrawDecoration(map, pixels, pitch, frame, x, y, depth, part, isShadow);

		const double start = IsLogging ? Now() : 0.;
		DrawTriangles();
		static std::vector<uint8_t> before;
		const int32_t width = area.right - area.left;
		const int32_t height = area.bottom - area.top;
		before.resize((size_t)width * height);
		for (int32_t row = 0; row < height; ++row)
			memcpy(&before[(size_t)row * width], Buffer + (size_t)(area.top + row) * BufferPitch + area.left, width);

		const double original = IsLogging ? Now() : 0.;
		const int result = DrawDecoration(map, pixels, pitch, frame, x, y, depth, part, isShadow);
		const double repeat = IsLogging ? Now() : 0.;

		HdCompose::Drawing drawing;
		drawing.Picture = divisor == 2 ? HdSprites::FindPicture(frame) : nullptr;
		drawing.ColorTable = nullptr;
		drawing.Blend = nullptr;
		drawing.ShadeTable = isShadow ? GetShadeTable(map, depth) : nullptr;
		drawing.SourceX = area.left - x - frame->X;
		drawing.SourceY = area.top - y - frame->Y;
		drawing.Width = width;
		drawing.Height = height;
		drawing.Before = before.data();
		drawing.After = Buffer + (size_t)area.top * BufferPitch + area.left;
		drawing.AfterStride = BufferPitch;

		static std::vector<uint8_t> visible;
		RingTarget target = { area.left, area.top };
		const HdCompose::Result kind = HdCompose::Repeat(drawing, true, visible, target);
		if (kind == HdCompose::Result::Nothing)
		{
			for (int32_t v = 0; v < height; ++v)
			{
				for (int32_t u = 0; u < width; ++u)
				{
					if (drawing.After[(size_t)v * BufferPitch + u] != before[(size_t)v * width + u])
						target.Forget(u, v);
				}
			}
		}

		if (IsLogging)
		{
			++Counts.Decorations;
			Counts.Repeated += kind == HdCompose::Result::Picture;
			Counts.Shades += kind == HdCompose::Result::Shade;
			Counts.Unknown += kind == HdCompose::Result::Nothing;
			Counts.OwnTime += Now() - repeat + original - start;
		}

		return result;
	}

	// The same things, but drawn again for every picture
	static int __fastcall DrawDecorationOnSceneHook(uint8_t* scene, void*, uint8_t* pixels, int32_t pitch, const Frame* frame, int32_t x, int32_t y, int32_t depth, int32_t part, int32_t isShadow)
	{
		const int32_t* clip = &Field<int32_t>(scene, MapClip);
		HdSprites::DrawOnSurface(frame, pixels, pitch, x + frame->X, y + frame->Y, { clip[0], clip[1], clip[2], clip[3] }, [&]() {
			DrawDecoration(scene, pixels, pitch, frame, x, y, depth, part, isShadow);
		});
		return 0;
	}

	// The shadow of a boat is a polygon that follows the ground
	static int __fastcall DrawShadowHook(uint8_t* scene, void*, uint8_t* pixels, int32_t pitch, const int16_t* points, int32_t count, int32_t isFlat, const uint8_t* table)
	{
		constexpr int32_t PointSize = 4; // X, y, depth
		const int32_t* clip = &Field<int32_t>(scene, MapClip);
		RECT area = { INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN };
		for (int32_t i = 0; i < count; ++i)
		{
			const int16_t* point = points + (size_t)i * PointSize;
			area = { min(area.left, point[0] - 1), min(area.top, point[1] - 1), max(area.right, point[0] + 2), max(area.bottom, point[1] + 2) };
		}

		const RECT visible = { max(area.left, clip[0]), max(area.top, clip[1]), min(area.right, clip[2]), min(area.bottom, clip[3]) };
		int result = 0;
		const auto draw = [&]() { result = DrawShadow(scene, pixels, pitch, points, count, isFlat, table); };
		if (visible.left < visible.right && visible.top < visible.bottom)
			HdSprites::ShadeOnSurface(pixels, pitch, visible, table, draw);
		else
			draw();

		return result;
	}

	// What the rest of the game sees of it

	static void __fastcall AddHazeHook(uint8_t* map)
	{
		AddHaze(map);

		std::lock_guard<std::mutex> lock(Mutex);
		if (map != Map)
			return;

		HazyBuffer = Field<const uint8_t*>(map, MapHazyPixels);
		HazyRows = max(0, min(BufferHeight, Field<int32_t>(map, MapHazyRows)));
		Depths = Field<const uint8_t*>(map, MapDepths);
		ReadTables(map);
	}

	// The part of a surface that belongs to these pixels
	static Surface* FindArea(const uint8_t* pixels, int32_t pitch, int32_t width, int32_t height, RECT* area)
	{
		Surface* surface = Surface::FindByPixel(pixels);
		if (surface == nullptr || surface->BitsPerPixel != 8 || surface->Stride != pitch)
			return nullptr;

		const int32_t offset = (int32_t)(pixels - surface->SurfaceBuffer);
		*area = { offset % pitch, offset / pitch, offset % pitch + width, offset / pitch + height };
		return area->right <= surface->Width && area->bottom <= surface->Height ? surface : nullptr;
	}

	static void FollowFog(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, const uint8_t* fog, int32_t fogPitch, int32_t width, int32_t height)
	{
		RECT from;
		RECT to;
		if (width <= 0 || height <= 0 || destinationPitch <= 0 || sourcePitch <= 0)
			return;

		const Surface* sourceSurface = FindArea(source, sourcePitch, width, height, &from);
		Surface* surface = FindArea(destination, destinationPitch, width, height, &to);
		if (sourceSurface == nullptr || surface == nullptr || sourceSurface == surface)
			return;

		Scene = sourceSurface;
		surface->CopyHdLayer(sourceSurface, from, to.left, to.top);
		if (surface->Hd && !surface->Hd->IsEmpty())
			surface->Hd->SetFog(to, fog, fogPitch, source, sourcePitch, destination, destinationPitch);
	}

	bool IsScene(const Surface* surface)
	{
		return surface == Scene;
	}

	void ForgetScene(const Surface* surface)
	{
		if (surface == Scene)
			Scene = nullptr;
	}

	static void __stdcall CopyDarkHook(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height, const uint8_t* table)
	{
		CopyDark(destination, destinationPitch, source, sourcePitch, width, height, table);

		const uint8_t level = FogTables && table >= FogTables ? (uint8_t)min(255, (int32_t)((table - FogTables) / 256)) : 255;
		FollowFog(destination, destinationPitch, source, sourcePitch, &level, 0, width, height);
	}

	static void __stdcall CopyFogHook(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, const uint8_t* fog, int32_t fogPitch, int32_t width, int32_t height, const uint8_t* tables)
	{
		CopyFog(destination, destinationPitch, source, sourcePitch, fog, fogPitch, width, height, tables);
		FollowFog(destination, destinationPitch, source, sourcePitch, fog, fogPitch, width, height);
	}

	static void ReadHaze(uint8_t* output, const uint8_t* depths, int32_t count)
	{
		int32_t x = 0;
		for (; x + 16 <= count; x += 16)
		{
			const __m128i first = _mm_srli_epi16(_mm_loadu_si128((const __m128i*)(depths + x * 2)), 8);
			const __m128i second = _mm_srli_epi16(_mm_loadu_si128((const __m128i*)(depths + x * 2 + 16)), 8);
			_mm_storeu_si128((__m128i*)(output + x), _mm_packus_epi16(first, second));
		}

		for (; x < count; ++x)
			output[x] = depths[x * 2 + 1];
	}

	bool Show(HdLayer* layer, const RECT& destination, const uint8_t* source, int32_t pitch)
	{
		const bool isHazy = HazyBuffer && source >= HazyBuffer && source < HazyBuffer + (size_t)BufferPitch * HazyRows;
		if (Map == nullptr || pitch != BufferPitch || (!isHazy && (source < Buffer || source >= Buffer + (size_t)BufferPitch * BufferHeight)))
			return false;

		const int32_t offset = (int32_t)(source - (isHazy ? HazyBuffer : Buffer));
		const int32_t left = offset % BufferPitch;
		const int32_t top = offset / BufferPitch;
		const int32_t width = destination.right - destination.left;
		const int32_t height = destination.bottom - destination.top;
		if (left + width > BufferPitch || top + height > (isHazy ? HazyRows : BufferHeight))
			return false;

		HdLayer::View view;
		view.X = left - destination.left + OriginX;
		view.Y = top - destination.top + OriginY;
		view.Generation = Generation;
		layer->SetLandscapeView(view);

		const __m128i landscape = _mm_set1_epi8(HdLayer::Landscape);
		for (int32_t y = 0; y < height; ++y)
		{
			const uint8_t* pixels = source + (size_t)y * pitch;
			const size_t row = (size_t)(destination.top + y) * layer->Width + destination.left;
			uint8_t* valid = &layer->Valid[row];
			memcpy(&layer->Expected[row], pixels, width);
			memset(&layer->Fog[row], 0, width);
			uint8_t* haze = &layer->Haze[row];
			if (isHazy)
			{
				const size_t position = (size_t)(top + y) * BufferPitch + left;
				ReadHaze(haze, Depths + position * 2, width);
				pixels = Buffer + position;
			}
			else
			{
				memset(haze, 0, width);
			}

			const int32_t ringY = Wrap(top + y + OriginY, Height);
			Split(left, width, OriginX, Width, [&](int32_t position, int32_t ringX, int32_t count) {
				// Only where the buffer still has what was there when the high resolution version was drawn
				const uint8_t* known = &Known[(size_t)ringY * Width + ringX];
				const uint8_t* states = &States[(size_t)ringY * Width + ringX];
				const uint8_t* now = pixels + position - left;
				uint8_t* output = valid + position - left;
				int32_t x = 0;
				for (; x + 16 <= count; x += 16)
				{
					const __m128i same = _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)(known + x)), _mm_loadu_si128((const __m128i*)(now + x)));
					_mm_storeu_si128((__m128i*)(output + x), _mm_and_si128(_mm_and_si128(same, landscape), _mm_loadu_si128((const __m128i*)(states + x))));
				}

				for (; x < count; ++x)
					output[x] = known[x] == now[x] ? states[x] : HdLayer::Nothing;
			});
		}

		layer->Include(destination.left, destination.top, destination.right, destination.bottom);
		return true;
	}

	const uint8_t* ReadBlock(const HdLayer& layer, int32_t x, int32_t y, int32_t* stride)
	{
		const HdLayer::View& view = layer.LandscapeView;
		const size_t position = (size_t)y * layer.Width + x;
		const bool isLandscape = layer.Valid[position] == HdLayer::Landscape;
		const int32_t haze = isLandscape ? layer.Haze[position] : 0;
		const int32_t fog = layer.Fog[position] & (HdLayer::FogLevels - 1);
		if (isLandscape && (view.Generation == 0 || view.Generation != Generation))
			return nullptr;

		const uint8_t* block = isLandscape ? GetRingBlock(Wrap(x + view.X, Width), Wrap(y + view.Y, Height)) : layer.GetBlock(x, y);
		*stride = isLandscape ? GetStride() : layer.GetStride();
		if (haze == 0 && fog == 0)
			return block;

		static uint8_t result[4 * 4];
		const int32_t scale = HdLayer::Scale;
		const int32_t left = (x + view.X) * scale;
		const int32_t top = (y + view.Y) * scale;
		const uint8_t* fogTable = &Tables[(size_t)(HdLayer::HazeLevels + fog) * 256];
		for (int32_t row = 0; row < scale; ++row)
		{
			for (int32_t i = 0; i < scale; ++i)
			{
				uint8_t color = block[(size_t)row * *stride + i];
				if (haze != 0)
				{
					const int32_t part = ((left + i) & 3) ^ ((top + row) & 1 ? 3 : 0);
					color = Tables[(size_t)max(0, min(HdLayer::HazeLevels - 1, haze) - part) * 256 + color];
				}

				result[row * scale + i] = fog != 0 ? fogTable[color] : color;
			}
		}

		*stride = scale;
		return result;
	}

	bool ReadLandscape(const HdLayer& layer, int32_t x, int32_t y, uint8_t* color, const uint8_t** block, int32_t* stride)
	{
		const HdLayer::View& view = layer.LandscapeView;
		if (view.Generation == 0 || view.Generation != Generation)
			return false;

		// The ring is larger than the buffer, the rest of it has nothing to do with the view
		const int32_t left = x + view.X - OriginX;
		const int32_t top = y + view.Y - OriginY;
		if (left < 0 || top < 0 || left >= BufferPitch || top >= BufferHeight)
			return false;

		const int32_t ringX = Wrap(x + view.X, Width);
		const int32_t ringY = Wrap(y + view.Y, Height);
		const size_t position = (size_t)ringY * Width + ringX;
		*color = Known[position];
		*block = States[position] == HdLayer::Landscape ? GetRingBlock(ringX, ringY) : nullptr;
		*stride = GetStride();
		return true;
	}

	bool UpdateTables(Copy* copy, std::vector<uint8_t>* tables)
	{
		std::lock_guard<std::mutex> lock(Mutex);
		if (copy->TablesVersion == TablesVersion)
			return false;

		copy->TablesVersion = TablesVersion;
		*tables = Tables;
		return true;
	}

	bool Update(const HdLayer::View& view, Copy* copy, const UploadFunction& upload)
	{
		if (view.Generation == 0)
			return false;

		{
			std::lock_guard<std::mutex> lock(Mutex);
			if (view.Generation == Generation && !Pixels.empty())
			{
				const int32_t scale = HdLayer::Scale;
				if (copy->Width != Width * scale || copy->Height != Height * scale)
				{
					copy->Width = Width * scale;
					copy->Height = Height * scale;
					upload(nullptr, GetStride(), { 0, 0, copy->Width, copy->Height });
				}

				for (const RECT& area : DirtyAreas)
					upload(GetRingBlock(area.left, area.top), GetStride(), { area.left * scale, area.top * scale, area.right * scale, area.bottom * scale });

				DirtyAreas.clear();
				copy->Generation = Generation;
			}
		}

		if (copy->Generation != view.Generation)
			return false;

		copy->OffsetX = Wrap(view.X, copy->Width / HdLayer::Scale) * HdLayer::Scale;
		copy->OffsetY = Wrap(view.Y, copy->Height / HdLayer::Scale) * HdLayer::Scale;
		return true;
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

	static bool LoadTextures()
	{
		if (!Pack.Open(L"hd\\land.hdp"))
			return false;

		const size_t size = TextureBytes * Pack.GetScale() * Pack.GetScale();
		for (const HdPack::Entry& entry : Pack.Entries)
		{
			if (entry.Width != TextureSize || entry.Height != TextureSize || entry.Size != size)
				return false;

			Textures[entry.Hash].Entry = entry;
		}

		return true;
	}
}

HdLandscapePatch::HdLandscapePatch()
{
	GetLogger()->Informational("Constructing %s\n", __func__);

	DrawEverythingCallAddress = 0;
	memset(DrawEdgeCallAddresses, 0, sizeof(DrawEdgeCallAddresses));
	DrawFaceCallAddress = 0;
	MoveCallAddress = 0;
	memset(DrawDecorationCallAddresses, 0, sizeof(DrawDecorationCallAddresses));
	DrawDecorationOnSceneCallAddress = 0;
	AddHazeCallAddress = 0;
	DrawShadowCallAddress = 0;
	CopyDarkCallAddress = 0;
	CopyFogCallAddress = 0;
	VerticesAddress = 0;
	TextureCoordinatesAddress = 0;
	PartlyShadedTableAddress = 0;
	FullyShadedTableAddress = 0;
	LogDrawing = false;
}

HdLandscapePatch::~HdLandscapePatch()
{
	GetLogger()->Informational("Destructing %s\n", __func__);
}

bool HdLandscapePatch::Validate()
{
	for (unsigned long address : DrawEdgeCallAddresses)
	{
		if (address == 0)
			return false;
	}

	for (unsigned long address : DrawDecorationCallAddresses)
	{
		if (address == 0)
			return false;
	}

	return AddHazeCallAddress != 0 && DrawShadowCallAddress != 0 && CopyDarkCallAddress != 0 && CopyFogCallAddress != 0 && DrawEverythingCallAddress != 0 && DrawFaceCallAddress != 0 && MoveCallAddress != 0 && DrawDecorationOnSceneCallAddress != 0
		&& VerticesAddress != 0 && TextureCoordinatesAddress != 0 && PartlyShadedTableAddress != 0 && FullyShadedTableAddress != 0;
}

bool HdLandscapePatch::Apply()
{
	GetLogger()->Informational("%s\n", __FUNCTION__);

	// Playing with the original landscape is fine as well
	if (!HdLandscape::LoadTextures())
	{
		GetLogger()->Warning("%s %s\n", __FUNCTION__, "hd\\land.hdp is missing or damaged");
		HdLandscape::Textures.clear();
		return true;
	}

	GetLogger()->Informational("%s %u %s\n", __FUNCTION__, (uint32_t)HdLandscape::Textures.size(), "textures of the landscape have a high resolution version");

	HdLandscape::IsLogging = LogDrawing;
	HdLandscape::Vertices = (const int32_t*)VerticesAddress;
	HdLandscape::TextureCoordinates = (const int32_t*)TextureCoordinatesAddress;
	HdLandscape::PartlyShadedTable = (const uint8_t* const*)PartlyShadedTableAddress;
	HdLandscape::FullyShadedTable = (const uint8_t* const*)FullyShadedTableAddress;

	if (!HdLandscape::ReplaceCall(DrawEverythingCallAddress, HdLandscape::DrawEverythingHook, &HdLandscape::Draw)
		|| !HdLandscape::ReplaceCall(DrawFaceCallAddress, HdLandscape::DrawFaceHook, &HdLandscape::DrawFace)
		|| !HdLandscape::ReplaceCall(MoveCallAddress, HdLandscape::MoveHook, &HdLandscape::Move)
		|| !HdLandscape::ReplaceCall(AddHazeCallAddress, HdLandscape::AddHazeHook, &HdLandscape::AddHaze)
		|| !HdLandscape::ReplaceCall(DrawShadowCallAddress, HdLandscape::DrawShadowHook, &HdLandscape::DrawShadow)
		|| !HdLandscape::ReplaceCall(CopyDarkCallAddress, HdLandscape::CopyDarkHook, &HdLandscape::CopyDark)
		|| !HdLandscape::ReplaceCall(CopyFogCallAddress, HdLandscape::CopyFogHook, &HdLandscape::CopyFog)
		|| !HdLandscape::ReplaceCall(DrawDecorationOnSceneCallAddress, HdLandscape::DrawDecorationOnSceneHook, &HdLandscape::DrawDecoration))
		return false;

	for (unsigned long address : DrawEdgeCallAddresses)
	{
		if (!HdLandscape::ReplaceCall(address, HdLandscape::DrawEdgeHook, &HdLandscape::Draw))
			return false;
	}

	for (unsigned long address : DrawDecorationCallAddresses)
	{
		if (!HdLandscape::ReplaceCall(address, HdLandscape::DrawDecorationHook, &HdLandscape::DrawDecoration))
			return false;
	}

	return true;
}
