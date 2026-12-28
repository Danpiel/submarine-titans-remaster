#include "subtitans.h"
#include "surface.h"
#include "palette.h"
#include "irenderer.h"
#include "hdspritespatch.h"
#include "inbetweenframes.h"

#include <memory>
#include <unordered_map>

using Sprites::Frame;
using Sprites::Image;
using Sprites::Picture;

namespace InBetween {
	constexpr float Squash = 0.8f; // The ground is seen from this angle, so a circle on it is an ellipse
	constexpr size_t LargestSize = 128 * 1024 * 1024;
	constexpr float LargestDifference = 100.f; // Of 255 on average, more than that has nothing to do with each other
	constexpr float Pi = 3.14159265f;

	enum class Change {
		Turn,
		Fade,
		None
	};

	struct Pair {
		Change Change;
		float Angle;
		float CenterX;
		float CenterY;
	};

	struct Made {
		std::vector<uint8_t> Data; // Empty: use one of the originals
		Picture Picture;
		bool HasDetailed;
	};

	struct Key {
		const Frame* From;
		const Frame* To;
		int Part;

		bool operator==(const Key& other) const { return From == other.From && To == other.To && Part == other.Part; }
	};

	struct KeyHash {
		size_t operator()(const Key& key) const { return ((size_t)key.From * 31 + (size_t)key.To) * 31 + key.Part; }
	};

	static std::unordered_map<Key, std::unique_ptr<Made>, KeyHash> Frames;
	static std::unordered_map<Key, Pair, KeyHash> Pairs;
	static std::unordered_map<const Frame*, const Made*> FramesByAddress;
	static Statistics Statistics = {};

	static uint32_t Colors[256] = {};
	static bool IsUsed[256] = {}; // By a frame that has been here
	static std::vector<int16_t> Mixed[Parts]; // -1: not known yet

	static double Now()
	{
		LARGE_INTEGER frequency;
		LARGE_INTEGER counter;
		QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&counter);
		return counter.QuadPart * 1000. / frequency.QuadPart;
	}

	static int32_t GetChannel(uint32_t color, int channel)
	{
		return (color >> (channel * 8)) & 0xFF;
	}

	static float GetDifference(uint8_t a, uint8_t b)
	{
		if (a == b)
			return 0.f;

		int32_t sum = 0;
		for (int i = 0; i < 3; ++i)
			sum += abs(GetChannel(Colors[a], i) - GetChannel(Colors[b], i));

		return sum / 3.f;
	}

	static bool IsTeamColor(uint8_t index)
	{
		return index >= 10 && index < 16;
	}

	// The color of the palette that's closest to the mixture
	static uint8_t Mix(uint8_t from, uint8_t to, int part)
	{
		if (from == to)
			return from;

		int16_t& known = Mixed[part][from * 256 + to];
		if (known >= 0)
			return (uint8_t)known;

		if (IsTeamColor(from) != IsTeamColor(to))
			return (uint8_t)(known = part * 2 < Parts ? from : to);

		int32_t wanted[3];
		for (int i = 0; i < 3; ++i)
			wanted[i] = (GetChannel(Colors[from], i) * (Parts - part) + GetChannel(Colors[to], i) * part + Parts / 2) / Parts;

		int32_t best = INT32_MAX;
		for (int candidate = 0; candidate < 256; ++candidate)
		{
			if (!IsUsed[candidate] || IsTeamColor((uint8_t)candidate) != IsTeamColor(from))
				continue;

			int32_t distance = 0;
			for (int i = 0; i < 3; ++i)
			{
				const int32_t difference = GetChannel(Colors[candidate], i) - wanted[i];
				distance += difference * difference;
			}

			if (distance < best)
			{
				best = distance;
				known = (int16_t)candidate;
			}
		}

		return (uint8_t)known;
	}

	// How different the second frame is from the first one after it has been turned
	static float Compare(const Frame* fromFrame, const Image& from, const Frame* toFrame, const Image& to, float angle, float centerX, float centerY)
	{
		const float cosine = cosf(angle);
		const float sine = sinf(angle);
		const int32_t left = min(fromFrame->X, toFrame->X);
		const int32_t top = min(fromFrame->Y, toFrame->Y);
		const int32_t right = max(fromFrame->X + from.Width, toFrame->X + to.Width);
		const int32_t bottom = max(fromFrame->Y + from.Height, toFrame->Y + to.Height);

		float sum = 0.f;
		int32_t count = 0;
		for (int32_t y = top; y < bottom; y += 2)
		{
			for (int32_t x = left; x < right; x += 2)
			{
				const float u = x - centerX;
				const float v = (y - centerY) / Squash;
				const int32_t fromX = (int32_t)floorf(centerX + cosine * u + sine * v + 0.5f) - fromFrame->X;
				const int32_t fromY = (int32_t)floorf(centerY + Squash * (cosine * v - sine * u) + 0.5f) - fromFrame->Y;
				const int32_t toX = x - toFrame->X;
				const int32_t toY = y - toFrame->Y;
				const bool isFrom = fromX >= 0 && fromY >= 0 && fromX < from.Width && fromY < from.Height && from.Opaque[(size_t)fromY * from.Width + fromX];
				const bool isTo = toX >= 0 && toY >= 0 && toX < to.Width && toY < to.Height && to.Opaque[(size_t)toY * to.Width + toX];
				if (!isFrom && !isTo)
					continue;

				++count;
				sum += isFrom && isTo ? GetDifference(from.Pixels[(size_t)fromY * from.Width + fromX], to.Pixels[(size_t)toY * to.Width + toX]) : 255.f;
			}
		}

		return count > 0 ? sum / count : 0.f;
	}

	static Pair FindChange(const Frame* fromFrame, const Frame* toFrame, const Frame* const* animation, int32_t count, int32_t change)
	{
		Pair pair = { Change::None, 0.f, 0.f, 0.f };

		Image from;
		Image to;
		if (fromFrame->CanvasWidth != toFrame->CanvasWidth || fromFrame->CanvasHeight != toFrame->CanvasHeight || !from.Decode(fromFrame) || !to.Decode(toFrame))
			return pair;

		const float still = Compare(fromFrame, from, toFrame, to, 0.f, 0.f, 0.f);
		if (still < LargestDifference)
			pair.Change = Change::Fade;

		// Things that turn have pictures for 24 directions or 8, which may all have the same number of phases
		for (int32_t directions : { 24, 8 })
		{
			const int32_t phases = count / directions;
			if (phases == 0 || count % directions != 0 || change % phases != 0)
				continue;

			int32_t turn = change / phases % directions;
			if (turn > directions / 2)
				turn -= directions;
			else if (turn < -directions / 2)
				turn += directions;

			const float angle = turn * 2 * Pi / directions;
			if (turn == 0 || fabsf(angle) > Pi / 3.9f)
				continue;

			float sum = 0.f;
			for (int32_t i = 0; i < count; ++i)
				sum += animation[i]->Y + (animation[i]->Height - 1) / 2.f;

			const float centerX = fromFrame->CanvasWidth / 2.f - 0.6f;
			const float centerY = sum / count;
			if (Compare(fromFrame, from, toFrame, to, angle, centerX, centerY) < still * 0.75f)
				return { Change::Turn, angle, centerX, centerY };
		}

		return pair;
	}

	// The area the turned frame needs on the canvas
	static RECT GetTurnedArea(const Frame* frame, float angle, float centerX, float centerY)
	{
		const float cosine = cosf(angle);
		const float sine = sinf(angle);
		float left = 1e6f, top = 1e6f, right = -1e6f, bottom = -1e6f;
		for (int i = 0; i < 4; ++i)
		{
			const float u = frame->X + (i & 1) * (frame->Width - 1) - centerX;
			const float v = (frame->Y + (i >> 1) * (frame->Height - 1) - centerY) / Squash;
			const float x = centerX + cosine * u - sine * v;
			const float y = centerY + Squash * (cosine * v + sine * u);
			left = min(left, x);
			top = min(top, y);
			right = max(right, x);
			bottom = max(bottom, y);
		}

		RECT area;
		area.left = max((int32_t)floorf(left), 0);
		area.top = max((int32_t)floorf(top), 0);
		area.right = min((int32_t)ceilf(right) + 1, (int32_t)frame->CanvasWidth);
		area.bottom = min((int32_t)ceilf(bottom) + 1, (int32_t)frame->CanvasHeight);
		return area;
	}

	static void Turn(const Frame* frame, const Image& source, int scale, float angle, const Pair& pair, const RECT& area, Image* result)
	{
		const float cosine = cosf(angle);
		const float sine = sinf(angle);
		result->Create((area.right - area.left) * scale, (area.bottom - area.top) * scale);
		for (int32_t y = 0; y < result->Height; ++y)
		{
			for (int32_t x = 0; x < result->Width; ++x)
			{
				// Centers of the pixels, in pixels of the original
				const float u = area.left + (x + 0.5f) / scale - 0.5f - pair.CenterX;
				const float v = (area.top + (y + 0.5f) / scale - 0.5f - pair.CenterY) / Squash;
				const int32_t sourceX = (int32_t)floorf((pair.CenterX + cosine * u + sine * v + 0.5f - frame->X) * scale);
				const int32_t sourceY = (int32_t)floorf((pair.CenterY + Squash * (cosine * v - sine * u) + 0.5f - frame->Y) * scale);
				if (sourceX < 0 || sourceY < 0 || sourceX >= source.Width || sourceY >= source.Height)
					continue;

				const size_t from = (size_t)sourceY * source.Width + sourceX;
				const size_t to = (size_t)y * result->Width + x;
				result->Pixels[to] = source.Pixels[from];
				result->Opaque[to] = source.Opaque[from];
			}
		}
	}

	static void Fade(const Frame* fromFrame, const Image& from, const Frame* toFrame, const Image& to, int scale, int part, const RECT& area, Image* result)
	{
		result->Create((area.right - area.left) * scale, (area.bottom - area.top) * scale);
		for (int32_t y = 0; y < result->Height; ++y)
		{
			const int32_t fromY = y + (area.top - fromFrame->Y) * scale;
			const int32_t toY = y + (area.top - toFrame->Y) * scale;
			for (int32_t x = 0; x < result->Width; ++x)
			{
				const int32_t fromX = x + (area.left - fromFrame->X) * scale;
				const int32_t toX = x + (area.left - toFrame->X) * scale;
				const bool isFrom = fromX >= 0 && fromY >= 0 && fromX < from.Width && fromY < from.Height && from.Opaque[(size_t)fromY * from.Width + fromX];
				const bool isTo = toX >= 0 && toY >= 0 && toX < to.Width && toY < to.Height && to.Opaque[(size_t)toY * to.Width + toX];
				const uint8_t fromPixel = isFrom ? from.Pixels[(size_t)fromY * from.Width + fromX] : 0;
				const uint8_t toPixel = isTo ? to.Pixels[(size_t)toY * to.Width + toX] : 0;

				const size_t position = (size_t)y * result->Width + x;
				if (isFrom && isTo)
					result->Pixels[position] = Mix(fromPixel, toPixel, part);
				else if (isFrom && part * 2 <= Parts)
					result->Pixels[position] = fromPixel;
				else if (isTo && part * 2 >= Parts)
					result->Pixels[position] = toPixel;
				else
					continue;

				result->Opaque[position] = 1;
			}
		}
	}

	static void Make(const Frame* from, const Frame* to, int part, const Pair& pair, Made* made)
	{
		made->HasDetailed = false;
		if (pair.Change == Change::None || from->CanvasWidth != to->CanvasWidth || from->CanvasHeight != to->CanvasHeight)
		{
			++Statistics.Kept;
			return;
		}

		RECT area;
		if (pair.Change == Change::Turn)
		{
			// From the closest one
			const bool isFirst = part * 2 <= Parts;
			const Frame* frame = isFirst ? from : to;
			const float angle = pair.Angle * (isFirst ? part : part - Parts) / Parts;
			area = GetTurnedArea(frame, angle, pair.CenterX, pair.CenterY);

			Image source;
			if (area.left >= area.right || area.top >= area.bottom || !source.Decode(frame))
				return;

			Turn(frame, source, 1, angle, pair, area, &made->Picture.Original);

			const Picture* picture = HdSprites::FindPicture(frame);
			if (picture != nullptr)
			{
				Turn(frame, picture->Detailed, HdLayer::Scale, angle, pair, area, &made->Picture.Detailed);
				made->HasDetailed = true;
			}

			++Statistics.Turned;
		}
		else
		{
			area.left = min(from->X, to->X);
			area.top = min(from->Y, to->Y);
			area.right = max(from->X + from->Width, to->X + to->Width);
			area.bottom = max(from->Y + from->Height, to->Y + to->Height);

			Image first;
			Image second;
			if (!first.Decode(from) || !second.Decode(to))
				return;

			const Picture* firstPicture = HdSprites::FindPicture(from);
			const Picture* secondPicture = HdSprites::FindPicture(to);
			for (const Image* image : { (const Image*)&first, (const Image*)&second, firstPicture ? &firstPicture->Detailed : nullptr, secondPicture ? &secondPicture->Detailed : nullptr })
			{
				if (image == nullptr)
					continue;

				for (size_t i = 0; i < image->Pixels.size(); ++i)
				{
					if (image->Opaque[i])
						IsUsed[image->Pixels[i]] = true;
				}
			}

			Fade(from, first, to, second, 1, part, area, &made->Picture.Original);
			if (firstPicture != nullptr && secondPicture != nullptr)
			{
				Fade(from, firstPicture->Detailed, to, secondPicture->Detailed, HdLayer::Scale, part, area, &made->Picture.Detailed);
				made->HasDetailed = true;
			}

			++Statistics.Faded;
		}

		if (!made->Picture.Original.Encode(*from, area.left, area.top, &made->Data))
			made->Data.clear();
	}

	void Clear()
	{
		Frames.clear();
		Pairs.clear();
		FramesByAddress.clear();
		Statistics.Size = 0;
	}

	void Prepare()
	{
		// The colors change when a mission starts
		Surface* surface = Global::Backend ? Global::Backend->GetPrimarySurface() : nullptr;
		Palette* palette = surface ? surface->AttachedPalette : nullptr;
		if (palette != nullptr)
		{
			uint32_t colors[256];
			palette->Mutex.lock();
			memcpy(colors, palette->RawPalette, sizeof(colors));
			palette->Mutex.unlock();

			if (Mixed[0].empty() || memcmp(colors, Colors, sizeof(colors)) != 0)
			{
				memcpy(Colors, colors, sizeof(colors));
				for (std::vector<int16_t>& mixed : Mixed)
					mixed.assign(256 * 256, -1);

				memset(IsUsed, 0, sizeof(IsUsed));
				++Statistics.Cleared;
				Clear();
			}
		}

		if (Statistics.Size > LargestSize)
		{
			++Statistics.Cleared;
			Clear();
		}
	}

	const Frame* Get(const Frame* from, const Frame* to, int part, const Frame* referenceFrom, const Frame* referenceTo, const Frame* const* animation, int32_t count, int32_t change)
	{
		if (Mixed[0].empty())
			return to;

		std::unique_ptr<Made>& made = Frames[{ from, to, part }];
		if (made == nullptr)
		{
			const double start = Now();
			auto pair = Pairs.find({ referenceFrom, referenceTo, 0 });
			if (pair == Pairs.end())
				pair = Pairs.insert({ { referenceFrom, referenceTo, 0 }, FindChange(referenceFrom, referenceTo, animation, count, change) }).first;

			made.reset(new Made());
			Make(from, to, part, pair->second, made.get());
			if (!made->Data.empty())
				FramesByAddress[(const Frame*)made->Data.data()] = made.get();

			Statistics.Size += sizeof(Made) + made->Data.size() + made->Picture.Original.GetSize() + made->Picture.Detailed.GetSize();
			Statistics.Time += Now() - start;
		}

		if (made->Data.empty())
			return part * 2 < Parts ? from : to;

		return (const Frame*)made->Data.data();
	}

	const Picture* Find(const Frame* frame, bool* isMadeHere)
	{
		const auto iterator = FramesByAddress.find(frame);
		*isMadeHere = iterator != FramesByAddress.end();
		return *isMadeHere && iterator->second->HasDetailed ? &iterator->second->Picture : nullptr;
	}

	const struct Statistics& GetStatistics()
	{
		return Statistics;
	}
}
