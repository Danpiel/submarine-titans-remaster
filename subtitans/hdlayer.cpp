#include "subtitans.h"
#include "hdlayer.h"

#include <emmintrin.h>

int32_t HdLayer::Scale = 2;

HdLayer::HdLayer(int32_t width, int32_t height)
	: Width(width)
	, Height(height)
	, Pixels((size_t)width * height * Scale * Scale)
	, Expected((size_t)width * height)
	, Valid((size_t)width * height)
	, Haze((size_t)width * height)
	, Fog((size_t)width * height)
	, Bounds{ 0, 0, 0, 0 }
{
}

void HdLayer::Include(int32_t left, int32_t top, int32_t right, int32_t bottom)
{
	if (IsEmpty())
	{
		Bounds = { left, top, right, bottom };
		return;
	}

	Bounds.left = min(Bounds.left, left);
	Bounds.top = min(Bounds.top, top);
	Bounds.right = max(Bounds.right, right);
	Bounds.bottom = max(Bounds.bottom, bottom);
}

void HdLayer::Clear(const RECT& rectangle)
{
	RECT area;
	if (!IntersectRect(&area, &rectangle, &Bounds))
		return;

	for (int32_t y = area.top; y < area.bottom; ++y)
		memset(&Valid[(size_t)y * Width + area.left], 0, area.right - area.left);

	if (EqualRect(&area, &Bounds))
	{
		Bounds = { 0, 0, 0, 0 };
		LandscapeView = View();
	}
}

void HdLayer::SetLandscapeView(const View& view)
{
	if (LandscapeView == view)
		return;

	if (LandscapeView.Generation != 0)
	{
		for (int32_t y = Bounds.top; y < Bounds.bottom; ++y)
		{
			uint8_t* valid = &Valid[(size_t)y * Width];
			for (int32_t x = Bounds.left; x < Bounds.right; ++x)
				valid[x] &= (uint8_t)~Landscape;
		}
	}

	LandscapeView = view;
}

bool HdLayer::HasOwn(const uint8_t* valid, int32_t count)
{
	const __m128i own = _mm_set1_epi8(Own);
	int32_t x = 0;
	for (; x + 16 <= count; x += 16)
	{
		if (_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)(valid + x)), own)))
			return true;
	}

	for (; x < count; ++x)
	{
		if (valid[x] == Own)
			return true;
	}

	return false;
}

void HdLayer::CopyFrom(const HdLayer& source, const RECT& sourceRectangle, int32_t left, int32_t top)
{
	if (&source == this)
	{
		Move(sourceRectangle, left, top);
		return;
	}

	const RECT destination = { left, top, left + sourceRectangle.right - sourceRectangle.left, top + sourceRectangle.bottom - sourceRectangle.top };
	RECT area;
	if (!IntersectRect(&area, &sourceRectangle, &source.Bounds))
	{
		Clear(destination);
		return;
	}

	const int32_t offsetX = left - sourceRectangle.left;
	const int32_t offsetY = top - sourceRectangle.top;
	if (!EqualRect(&area, &sourceRectangle))
		Clear(destination);

	if (source.LandscapeView.Generation != 0)
	{
		View view = source.LandscapeView;
		view.X -= offsetX;
		view.Y -= offsetY;
		SetLandscapeView(view);
	}

	constexpr int32_t Part = 16;
	const int32_t width = area.right - area.left;
	for (int32_t y = area.top; y < area.bottom; ++y)
	{
		const uint8_t* valid = &source.Valid[(size_t)y * source.Width + area.left];
		const size_t to = (size_t)(y + offsetY) * Width + area.left + offsetX;
		memcpy(&Valid[to], valid, width);
		memcpy(&Expected[to], &source.Expected[(size_t)y * source.Width + area.left], width);
		memcpy(&Haze[to], &source.Haze[(size_t)y * source.Width + area.left], width);
		memcpy(&Fog[to], &source.Fog[(size_t)y * source.Width + area.left], width);

		// Most of the picture is landscape, which has nothing to copy
		for (int32_t x = 0; x < width; x += Part)
		{
			const int32_t count = min(Part, width - x);
			if (!HasOwn(valid + x, count))
				continue;

			const uint8_t* from = source.GetBlock(area.left + x, y);
			uint8_t* output = GetBlock(area.left + offsetX + x, y + offsetY);
			for (int32_t row = 0; row < Scale; ++row)
				memcpy(output + (size_t)row * GetStride(), from + (size_t)row * source.GetStride(), (size_t)count * Scale);
		}
	}

	Include(area.left + offsetX, area.top + offsetY, area.right + offsetX, area.bottom + offsetY);
}

void HdLayer::SetFog(const RECT& rectangle, const uint8_t* fog, int32_t fogPitch, const uint8_t* source, int32_t sourcePitch, const uint8_t* result, int32_t resultPitch)
{
	for (int32_t y = rectangle.top; y < rectangle.bottom; ++y)
	{
		const size_t row = (size_t)y * Width;
		const int32_t line = y - rectangle.top;
		const uint8_t* levels = fog + (size_t)line * fogPitch;
		const uint8_t* before = source + (size_t)line * sourcePitch;
		const uint8_t* after = result + (size_t)line * resultPitch;
		for (int32_t x = rectangle.left; x < rectangle.right; ++x)
		{
			const int32_t column = x - rectangle.left;
			const uint8_t level = levels[fogPitch ? column : 0];

			// What has been drawn over a block isn't there anymore after this, the values would be compared with the wrong ones
			if (Expected[row + x] != before[column] || (Fog[row + x] & (FogLevels - 1)) != 0 || level >= FogLevels)
				Valid[row + x] = Nothing;

			Expected[row + x] = after[column];
			Fog[row + x] = (uint8_t)((level & (FogLevels - 1)) | IsFogged);
		}
	}
}

void HdLayer::SetClear(const RECT& rectangle)
{
	for (int32_t y = rectangle.top; y < rectangle.bottom; ++y)
		memset(&Fog[(size_t)y * Width + rectangle.left], IsFogged, rectangle.right - rectangle.left);
}

void HdLayer::Move(const RECT& sourceRectangle, int32_t left, int32_t top)
{
	if (IsEmpty() || (left == sourceRectangle.left && top == sourceRectangle.top))
		return;

	// The areas can overlap, start with the row that isn't needed anymore
	const int32_t width = sourceRectangle.right - sourceRectangle.left;
	const int32_t height = sourceRectangle.bottom - sourceRectangle.top;
	const bool isDownwards = top > sourceRectangle.top;
	for (int32_t i = 0; i < height; ++i)
	{
		const int32_t y = isDownwards ? height - 1 - i : i;
		const size_t from = (size_t)(sourceRectangle.top + y) * Width + sourceRectangle.left;
		const size_t to = (size_t)(top + y) * Width + left;
		memmove(&Valid[to], &Valid[from], width);
		memmove(&Expected[to], &Expected[from], width);
		memmove(&Haze[to], &Haze[from], width);
		memmove(&Fog[to], &Fog[from], width);

		// The rest of the surface still shows the landscape at its old position
		for (int32_t x = 0; x < width; ++x)
			Valid[to + x] &= (uint8_t)~Landscape;

		for (int32_t j = 0; j < Scale; ++j)
		{
			const int32_t row = isDownwards ? Scale - 1 - j : j;
			memmove(GetBlock(left, top + y) + (size_t)row * GetStride(), GetBlock(sourceRectangle.left, sourceRectangle.top + y) + (size_t)row * GetStride(), (size_t)width * Scale);
		}
	}

	Include(left, top, left + width, top + height);
}

void HdLayer::RemoveOverwritten(const uint8_t* surfaceBuffer, int32_t stride, const RECT& rectangle)
{
	// One more pixel on every side, for the comparison with the pixels around
	const RECT surroundings = { rectangle.left - 1, rectangle.top - 1, rectangle.right + 1, rectangle.bottom + 1 };
	RECT area;
	if (!IntersectRect(&area, &surroundings, &Bounds))
		return;

	const int32_t width = area.right - area.left;
	const int32_t height = area.bottom - area.top;

	// 1: still there, 2: overwritten
	static std::vector<uint8_t> states;
	states.resize((size_t)width * height);

	static std::vector<uint8_t> isRowOverwritten;
	isRowOverwritten.assign((size_t)height + 2, 0); // With one more at the start and the end

	bool isAnyOverwritten = false;
	const __m128i one = _mm_set1_epi8(1);
	for (int32_t y = 0; y < height; ++y)
	{
		const uint8_t* valid = &Valid[(size_t)(area.top + y) * Width + area.left];
		const uint8_t* expected = &Expected[(size_t)(area.top + y) * Width + area.left];
		const uint8_t* pixels = surfaceBuffer + (size_t)(area.top + y) * stride + area.left;
		uint8_t* state = &states[(size_t)y * width];

		int32_t x = 0;
		__m128i overwritten = _mm_setzero_si128();
		for (; x + 16 <= width; x += 16)
		{
			const __m128i own = _mm_and_si128(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)(valid + x)), one), one);
			const __m128i same = _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)(expected + x)), _mm_loadu_si128((const __m128i*)(pixels + x)));
			const __m128i different = _mm_andnot_si128(same, own);
			overwritten = _mm_or_si128(overwritten, different);
			_mm_storeu_si128((__m128i*)(state + x), _mm_add_epi8(own, different));
		}

		bool isOverwritten = _mm_movemask_epi8(_mm_cmpeq_epi8(overwritten, _mm_setzero_si128())) != 0xFFFF;
		for (; x < width; ++x)
		{
			state[x] = valid[x] != Own ? 0 : (expected[x] == pixels[x] ? 1 : 2);
			isOverwritten |= state[x] == 2;
		}

		isRowOverwritten[(size_t)y + 1] = isOverwritten;
		isAnyOverwritten |= isOverwritten;
	}

	if (!isAnyOverwritten)
		return;

	// When the background is restored, some of its pixels have the same value as the sprite that used to be there.
	// They are on their own between overwritten ones, while the pixels of a sprite that's still there are not.
	for (int32_t y = 0; y < height; ++y)
	{
		if (!isRowOverwritten[y] && !isRowOverwritten[(size_t)y + 1] && !isRowOverwritten[(size_t)y + 2])
			continue;

		const size_t row = (size_t)(area.top + y) * Width + area.left;
		for (int32_t x = 0; x < width; ++x)
		{
			const uint8_t state = states[(size_t)y * width + x];
			if (state == 0)
				continue;

			bool isOverwritten = state == 2;
			if (!isOverwritten)
			{
				int32_t counts[3] = {};
				for (int32_t v = max(0, y - 1); v <= min(height - 1, y + 1); ++v)
				{
					for (int32_t u = max(0, x - 1); u <= min(width - 1, x + 1); ++u)
						++counts[states[(size_t)v * width + u]];
				}

				isOverwritten = counts[2] > counts[1];
			}

			if (isOverwritten)
				Valid[row + x] = Nothing;
		}
	}
}
