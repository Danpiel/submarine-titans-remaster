#include "menumotion.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <emmintrin.h>
#include <thread>

namespace MenuMotion {
	constexpr float Stiffness = 64.f; // How much neighbours like to move together
	constexpr float Noise = 2.f; // Of the brightness, larger changes count less: something else has come into view
	constexpr float Crack = 0.1f; // Larger differences between neighbours count less: two things with their own movement
	constexpr int32_t Steps = 3; // Per level, with a new look at the picture
	constexpr int32_t Rounds = 10; // Per step
	constexpr int32_t RoundsWithoutUpdate = 5;
	constexpr float Overshoot = 1.8f;
	constexpr int32_t Margin = 12; // Cells around the area that help
	constexpr float Useful = 0.8f; // Share of the error that may be left for the whole movement
	constexpr float Useless = 0.95f; // No movement from there on
	constexpr float Torn = 0.65f; // Share of the error that may be left in the whole area
	constexpr float LargeChange = 1.f; // Of the brightness, mean value of the area. Below it's mostly noise
	constexpr int32_t JudgedCells = 3; // Around a cell, to find out if a movement explains the change there

	bool Area::Touches(const Area& other, int32_t distance) const
	{
		return Left - distance < other.Right && other.Left - distance < Right && Top - distance < other.Bottom && other.Top - distance < Bottom;
	}

	void Area::Include(const Area& other)
	{
		Left = std::min(Left, other.Left);
		Top = std::min(Top, other.Top);
		Right = std::max(Right, other.Right);
		Bottom = std::max(Bottom, other.Bottom);
	}

	void Plane::Resize(int32_t width, int32_t height)
	{
		Width = width;
		Height = height;
		Stride = (width + 3) / 4 * 4 + 8;
		Values.assign((size_t)Stride * (height + 2), 0.f);
	}

	void Plane::FillBorder()
	{
		for (int32_t y = 0; y < Height; ++y)
		{
			float* row = Row(y);
			row[-1] = row[0];
			row[Width] = row[Width - 1];
		}

		memcpy(Row(-1) - 4, Row(0) - 4, Stride * sizeof(float));
		memcpy(Row(Height) - 4, Row(Height - 1) - 4, Stride * sizeof(float));
	}

	static float Read(const Plane& plane, float x, float y)
	{
		x = std::min(std::max(x, 0.f), plane.Width - 1.001f);
		y = std::min(std::max(y, 0.f), plane.Height - 1.001f);
		const int32_t column = (int32_t)x;
		const int32_t line = (int32_t)y;
		const float right = x - column;
		const float below = y - line;
		const float* upper = plane.Row(line) + column;
		const float* lower = upper + plane.Stride;
		return (upper[0] * (1.f - right) + upper[1] * right) * (1.f - below) + (lower[0] * (1.f - right) + lower[1] * right) * below;
	}

	void Field::Resize(int32_t width, int32_t height)
	{
		Width = width;
		Height = height;
		Columns = width / Cell;
		Rows = height / Cell;
		Vectors.assign((size_t)Columns * Rows, Vector());
	}

	void Field::Clear()
	{
		std::fill(Vectors.begin(), Vectors.end(), Vector());
		for (Past& past : Pasts)
			past.Time = 0;
	}

	// The one that hasn't been used for the longest time if the area is new
	Field::Past* Field::FindPast(const Area& cells)
	{
		Past* oldest = &Pasts[0];
		for (Past& past : Pasts)
		{
			if (past.Time != 0 && memcmp(&past.Cells, &cells, sizeof(cells)) == 0)
				return &past;

			if (past.Time < oldest->Time)
				oldest = &past;
		}

		oldest->Cells = cells;
		oldest->Time = 0;
		return oldest;
	}

	// Values that are multiplied with their weights already
	static void Blur(Plane* plane)
	{
		static thread_local std::vector<float> above;
		static thread_local std::vector<float> here;
		plane->FillBorder();
		above.assign(plane->Row(-1) - 4, plane->Row(-1) - 4 + plane->Stride);
		here.resize(plane->Stride);
		for (int32_t y = 0; y < plane->Height; ++y)
		{
			float* row = plane->Row(y);
			const float* below = plane->Row(y + 1);
			memcpy(here.data(), row - 4, plane->Stride * sizeof(float));
			const float* a = above.data() + 4;
			const float* h = here.data() + 4;
			for (int32_t x = 0; x < plane->Width; ++x)
				row[x] = ((a[x - 1] + 2.f * a[x] + a[x + 1]) + 2.f * (h[x - 1] + 2.f * h[x] + h[x + 1]) + (below[x - 1] + 2.f * below[x] + below[x + 1])) * 0.0625f;

			above.swap(here);
		}
	}

	static void Divide(Plane* values, const Plane& weight)
	{
		for (int32_t y = 0; y < values->Height; ++y)
		{
			float* row = values->Row(y);
			const float* weights = weight.Row(y);
			for (int32_t x = 0; x < values->Width; ++x)
				row[x] = weights[x] > 0.001f ? row[x] / weights[x] : 0.f;
		}

		values->FillBorder();
	}

	static void Multiply(Plane* values, const Plane& weight)
	{
		for (int32_t y = 0; y < values->Height; ++y)
		{
			float* row = values->Row(y);
			const float* weights = weight.Row(y);
			for (int32_t x = 0; x < values->Width; ++x)
				row[x] *= weights[x];
		}
	}

	void Field::MakeFirstLevel(const uint8_t* before, const uint8_t* now, const uint8_t* isMoving, const float* brightness, const Area& cells)
	{
		Level& level = Levels[0];
		const int32_t width = cells.Right - cells.Left;
		const int32_t height = cells.Bottom - cells.Top;
		for (Plane* plane : { &level.Before, &level.Now, &level.Weight })
			plane->Resize(width, height);

		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				float sumBefore = 0.f;
				float sumNow = 0.f;
				int32_t count = 0;
				for (int32_t row = 0; row < Cell; ++row)
				{
					const size_t position = (size_t)((cells.Top + y) * Cell + row) * Width + (cells.Left + x) * Cell;
					for (size_t i = position; i < position + Cell; ++i)
					{
						if (!isMoving[i])
							continue;

						sumBefore += brightness[before[i]];
						sumNow += brightness[now[i]];
						++count;
					}
				}

				constexpr float Share = 1.f / (Cell * Cell);
				level.Before.Row(y)[x] = sumBefore * Share;
				level.Now.Row(y)[x] = sumNow * Share;
				level.Weight.Row(y)[x] = count * Share;
			}
		}

		for (Plane* plane : { &level.Before, &level.Now, &level.Weight })
			Blur(plane);

		Divide(&level.Before, level.Weight);
		Divide(&level.Now, level.Weight);
	}

	void Field::MakeNextLevel(const Level& from, Level* to)
	{
		static thread_local Plane weight;
		static thread_local Plane values;
		weight = from.Weight;
		Blur(&weight);
		const auto shrink = [](const Plane& large, Plane* small) {
			small->Resize(large.Width / 2, large.Height / 2);
			for (int32_t y = 0; y < small->Height; ++y)
			{
				const float* upper = large.Row(2 * y);
				const float* lower = large.Row(2 * y + 1);
				float* row = small->Row(y);
				for (int32_t x = 0; x < small->Width; ++x)
					row[x] = (upper[2 * x] + upper[2 * x + 1] + lower[2 * x] + lower[2 * x + 1]) * 0.25f;
			}
		};

		shrink(weight, &to->Weight);
		for (const auto& item : { std::make_pair(&from.Before, &to->Before), std::make_pair(&from.Now, &to->Now) })
		{
			values = *item.first;
			Multiply(&values, from.Weight);
			Blur(&values);
			shrink(values, item.second);
			Divide(item.second, to->Weight);
		}
	}

	void Search::Solve(const Level& level)
	{
		const int32_t width = level.Now.Width;
		const int32_t height = level.Now.Height;
		for (Plane* plane : { &Moved, &Seen, &SlopeX, &SlopeY, &Change, &Trust, &Bond })
			plane->Resize(width, height);

		for (int32_t step = 0; step < Steps; ++step)
		{
			for (int32_t y = 0; y < height; ++y)
			{
				float* moved = Moved.Row(y);
				const float* movementX = X.Row(y);
				const float* movementY = Y.Row(y);
				const float* weight = level.Weight.Row(y);
				float* seen = Seen.Row(y);
				for (int32_t x = 0; x < width; ++x)
				{
					moved[x] = Read(level.Before, x + movementX[x], y + movementY[x]);
					const float before = Read(level.Weight, x + movementX[x], y + movementY[x]); // What was behind something can't be compared
					seen[x] = weight[x] * before * before;
				}
			}

			Moved.FillBorder();
			for (int32_t y = 0; y < height; ++y)
			{
				const float* moved = Moved.Row(y);
				const float* now = level.Now.Row(y);
				const float* movementX = X.Row(y);
				const float* movementY = Y.Row(y);
				const int32_t stride = Moved.Stride;
				float* slopeX = SlopeX.Row(y);
				float* slopeY = SlopeY.Row(y);
				float* change = Change.Row(y);
				for (int32_t x = 0; x < width; ++x)
				{
					slopeX[x] = 0.25f * (moved[x + 1] - moved[x - 1] + now[x + 1] - now[x - 1]);
					slopeY[x] = 0.25f * (moved[x + stride] - moved[x - stride] + now[x + stride] - now[x - stride]);
					change[x] = moved[x] - now[x] - slopeX[x] * movementX[x] - slopeY[x] * movementY[x];
				}
			}

			for (int32_t round = 0; round < Rounds; ++round)
			{
				X.FillBorder();
				Y.FillBorder();
				if (round % RoundsWithoutUpdate == 0)
				{
					const __m128 noise = _mm_set1_ps(Noise * Noise);
					const __m128 crack = _mm_set1_ps(Crack * Crack);
					const __m128 bondScale = _mm_set1_ps(Stiffness * Crack);
					for (int32_t y = 0; y < height; ++y)
					{
						for (int32_t x = 0; x < width; x += 4)
						{
							const __m128 u = _mm_loadu_ps(X.Row(y) + x);
							const __m128 v = _mm_loadu_ps(Y.Row(y) + x);
							const __m128 error = _mm_add_ps(_mm_loadu_ps(Change.Row(y) + x), _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(SlopeX.Row(y) + x), u), _mm_mul_ps(_mm_loadu_ps(SlopeY.Row(y) + x), v)));
							_mm_storeu_ps(Trust.Row(y) + x, _mm_mul_ps(_mm_loadu_ps(Seen.Row(y) + x), _mm_rsqrt_ps(_mm_add_ps(_mm_mul_ps(error, error), noise))));

							__m128 sum = crack;
							for (const __m128& difference : { _mm_sub_ps(_mm_loadu_ps(X.Row(y) + x + 1), u), _mm_sub_ps(_mm_loadu_ps(X.Row(y + 1) + x), u), _mm_sub_ps(_mm_loadu_ps(Y.Row(y) + x + 1), v), _mm_sub_ps(_mm_loadu_ps(Y.Row(y + 1) + x), v) })
								sum = _mm_add_ps(sum, _mm_mul_ps(difference, difference));

							_mm_storeu_ps(Bond.Row(y) + x, _mm_mul_ps(bondScale, _mm_rsqrt_ps(sum)));
						}
					}

					Bond.FillBorder();
				}

				// Every second pixel, then the others in between
				const __m128 overshoot = _mm_set1_ps(Overshoot);
				const __m128 tiny = _mm_set1_ps(1e-6f);
				for (int32_t color = 0; color < 2; ++color)
				{
					for (int32_t y = 0; y < height; ++y)
					{
						const __m128 mask = _mm_castsi128_ps(((y + color) & 1) == 0 ? _mm_set_epi32(0, -1, 0, -1) : _mm_set_epi32(-1, 0, -1, 0));
						float* rowX = X.Row(y);
						float* rowY = Y.Row(y);
						const float* bond = Bond.Row(y);
						const float* bondAbove = Bond.Row(y - 1);
						const int32_t stride = X.Stride;
						for (int32_t x = 0; x < width; x += 4)
						{
							const __m128 left = _mm_loadu_ps(bond + x - 1);
							const __m128 above = _mm_loadu_ps(bondAbove + x);
							const __m128 here = _mm_loadu_ps(bond + x);
							const __m128 bonds = _mm_add_ps(_mm_add_ps(left, above), _mm_add_ps(here, here));
							const auto gather = [&](const float* row) {
								return _mm_add_ps(_mm_add_ps(_mm_mul_ps(left, _mm_loadu_ps(row + x - 1)), _mm_mul_ps(above, _mm_loadu_ps(row + x - stride))),
									_mm_mul_ps(here, _mm_add_ps(_mm_loadu_ps(row + x + 1), _mm_loadu_ps(row + x + stride))));
							};

							const __m128 slopeX = _mm_loadu_ps(SlopeX.Row(y) + x);
							const __m128 slopeY = _mm_loadu_ps(SlopeY.Row(y) + x);
							const __m128 change = _mm_loadu_ps(Change.Row(y) + x);
							const __m128 trust = _mm_loadu_ps(Trust.Row(y) + x);
							const __m128 oldX = _mm_loadu_ps(rowX + x);
							const __m128 oldY = _mm_loadu_ps(rowY + x);
							const auto relax = [&](const __m128& old, const __m128& sum, const __m128& slope, const __m128& rest) {
								const __m128 wanted = _mm_div_ps(_mm_sub_ps(sum, _mm_mul_ps(_mm_mul_ps(trust, slope), rest)), _mm_add_ps(_mm_add_ps(bonds, tiny), _mm_mul_ps(trust, _mm_mul_ps(slope, slope))));
								const __m128 result = _mm_add_ps(old, _mm_mul_ps(overshoot, _mm_sub_ps(wanted, old)));
								return _mm_or_ps(_mm_and_ps(mask, result), _mm_andnot_ps(mask, old));
							};

							const __m128 newX = relax(oldX, gather(rowX), slopeX, _mm_add_ps(change, _mm_mul_ps(slopeY, oldY)));
							const __m128 newY = relax(oldY, gather(rowY), slopeY, _mm_add_ps(change, _mm_mul_ps(slopeX, newX)));
							_mm_storeu_ps(rowX + x, newX);
							_mm_storeu_ps(rowY + x, newY);
						}

						rowX[-1] = rowX[0];
						rowY[-1] = rowY[0];
						rowX[width] = rowX[width - 1];
						rowY[width] = rowY[width - 1];
					}
				}
			}
		}
	}

	// From the smallest level to the largest one
	void Search::SolveAll(const Level* levels, int32_t count)
	{
		for (int32_t number = count - 1; number >= 0; --number)
		{
			const Level& level = levels[number];
			for (Plane* plane : { &X, &Y })
			{
				if (plane->Width == level.Now.Width && plane->Height == level.Now.Height)
					continue;

				const Plane small = *plane;
				plane->Resize(level.Now.Width, level.Now.Height);
				for (int32_t y = 0; y < plane->Height; ++y)
				{
					for (int32_t x = 0; x < plane->Width; ++x)
						plane->Row(y)[x] = 2.f * Read(small, (x + 0.5f) * small.Width / plane->Width - 0.5f, (y + 0.5f) * small.Height / plane->Height - 0.5f);
				}
			}

			Solve(level);
		}
	}

	// A movement for a smaller level
	void Field::Shrink(const Plane& from, int32_t width, int32_t height, Plane* to)
	{
		to->Resize(width, height);
		const int32_t scale = std::max(from.Width / width, 1);
		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				float sum = 0.f;
				int32_t count = 0;
				for (int32_t row = y * scale; row < std::min((y + 1) * scale, from.Height); ++row)
				{
					for (int32_t column = x * scale; column < std::min((x + 1) * scale, from.Width); ++column)
					{
						sum += from.Row(row)[column];
						++count;
					}
				}

				to->Row(y)[x] = count > 0 ? sum / (count * scale) : 0.f;
			}
		}
	}

	// Of two movements, at every place the one that explains the change better
	void Field::TakeBetter(const Level& level)
	{
		constexpr float Hidden = 6.f; // Error of something that has been behind something else, it can't be compared
		constexpr int32_t Around = 6; // Cells that decide together

		const int32_t width = level.Now.Width;
		const int32_t height = level.Now.Height;
		const auto judge = [&](const Plane& movementX, const Plane& movementY, Plane* error) {
			error->Resize(width, height);
			for (int32_t y = 0; y < height; ++y)
			{
				for (int32_t x = 0; x < width; ++x)
				{
					const float fromX = x + movementX.Row(y)[x];
					const float fromY = y + movementY.Row(y)[x];
					const float seen = Read(level.Weight, fromX, fromY);
					const float share = seen * seen;
					error->Row(y)[x] = level.Weight.Row(y)[x] * (share * std::abs(Read(level.Before, fromX, fromY) - level.Now.Row(y)[x]) + (1.f - share) * Hidden);
				}
			}

			for (int32_t i = 0; i < Around; ++i)
				Blur(error);
		};

		judge(X, Y, &SlopeX);
		judge(Other.X, Other.Y, &SlopeY);
		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				if (SlopeY.Row(y)[x] < 0.8f * SlopeX.Row(y)[x])
				{
					X.Row(y)[x] = Other.X.Row(y)[x];
					Y.Row(y)[x] = Other.Y.Row(y)[x];
				}
			}
		}
	}

	// A light that goes on or off can't be explained by a movement, the search tears its surroundings apart to do it anyway.
	// Such a place goes on as in the last step. The edge of a boat is torn, too, but that's only a line
	void Field::Smooth(const Level& level)
	{
		constexpr float LargeStep = 1.f; // Between two neighbours, in cells
		constexpr float Tolerated = 0.3f; // Mean value around a cell
		constexpr float Chaotic = 0.42f;
		constexpr float SmallError = 30.f; // Of the brightness
		constexpr float LargeError = 45.f;
		constexpr float Spread = 10.f;
		constexpr int32_t Around = 5; // Cells

		const int32_t width = level.Now.Width;
		const int32_t height = level.Now.Height;
		Plane& rough = SlopeX; // Not needed anymore
		Plane& weight = SlopeY;
		Plane& error = Change;
		error.Resize(width, height);
		rough.Resize(width, height);
		weight.Resize(width, height);
		X.FillBorder();
		Y.FillBorder();
		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				const float* rowX = X.Row(y) + x;
				const float* rowY = Y.Row(y) + x;
				const float step = std::max(std::max(std::abs(rowX[1] - rowX[0]), std::abs(rowX[X.Stride] - rowX[0])), std::max(std::abs(rowY[1] - rowY[0]), std::abs(rowY[Y.Stride] - rowY[0])));
				const float seen = level.Weight.Row(y)[x];
				const float fromX = x + rowX[0];
				const float fromY = y + rowY[0];
				const float before = Read(level.Weight, fromX, fromY);
				error.Row(y)[x] = seen * before * before * std::abs(Read(level.Before, fromX, fromY) - level.Now.Row(y)[x]);
				rough.Row(y)[x] = seen * std::min(step / LargeStep, 1.f);
				weight.Row(y)[x] = seen;
			}
		}

		for (int32_t i = 0; i < Around; ++i)
		{
			Blur(&rough);
			Blur(&weight);
			Blur(&error);
		}

		bool isTorn = false;
		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				const float share = weight.Row(y)[x] > 0.05f ? rough.Row(y)[x] / weight.Row(y)[x] : 0.f;
				const float unexplained = weight.Row(y)[x] > 0.05f ? error.Row(y)[x] / weight.Row(y)[x] : 0.f;
				const float chaos = std::min(std::max((share - Tolerated) / (Chaotic - Tolerated), 0.f), 1.f);
				Roughest = std::max(Roughest, chaos * unexplained);
				weight.Row(y)[x] = 1.f - chaos * std::min(std::max((unexplained - SmallError) / (LargeError - SmallError), 0.f), 1.f);
				isTorn = isTorn || weight.Row(y)[x] < 1.f;
			}
		}

		if (!isTorn)
			return;

		// Also what's next to it
		for (int32_t i = 0; i < Around; ++i)
			Blur(&weight);

		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				const float good = std::max(1.f - Spread * (1.f - weight.Row(y)[x]), 0.f);
				X.Row(y)[x] = X.Row(y)[x] * good + Last->X.Row(y)[x] * (1.f - good);
				Y.Row(y)[x] = Y.Row(y)[x] * good + Last->Y.Row(y)[x] * (1.f - good);
				Kept.Row(y)[x] = 1.f - good;
			}
		}
	}

	// Lights that go on and off change without moving. The error that's left tells them apart
	void Field::DropUseless(const Level& level)
	{
		const int32_t width = level.Now.Width;
		const int32_t height = level.Now.Height;
		Plane& still = SlopeX; // Not needed anymore
		Plane& moved = SlopeY;
		float stillError = 0.f;
		float movedError = 0.f;
		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				const float now = level.Now.Row(y)[x];
				const float fromX = x + X.Row(y)[x];
				const float fromY = y + Y.Row(y)[x];
				const float seen = Read(level.Weight, fromX, fromY); // What comes out from behind something can't be judged
				const float weight = level.Weight.Row(y)[x];
				const float change = weight * std::abs(level.Before.Row(y)[x] - now);
				still.Row(y)[x] = change;
				moved.Row(y)[x] = weight * seen * seen * std::abs(Read(level.Before, fromX, fromY) - now);
				stillError += change * seen * seen;
				movedError += moved.Row(y)[x];
			}
		}

		// Something large came too far in a single step, like a boat right in front of the window or the first picture after the last one.
		// A wrong movement would tear it apart
		IsCut = stillError > LargeChange * (width * height) && movedError > stillError * Torn;
		if (IsCut)
		{
			X.Resize(width, height);
			Y.Resize(width, height);
			Last->Time = 0;
			return;
		}

		for (int32_t i = 0; i < JudgedCells * JudgedCells; ++i)
		{
			Blur(&still);
			Blur(&moved);
		}

		for (int32_t y = 0; y < height; ++y)
		{
			for (int32_t x = 0; x < width; ++x)
			{
				const float error = still.Row(y)[x];
				const float share = error > 0.f ? moved.Row(y)[x] / error : 1.f;
				const float use = std::max(std::min(std::max((Useless - share) / (Useless - Useful), 0.f), 1.f), Kept.Row(y)[x]);
				X.Row(y)[x] *= use;
				Y.Row(y)[x] *= use;
			}
		}
	}

	void Field::Update(const uint8_t* before, const uint8_t* now, const uint8_t* isMoving, const float* brightness, const Area& area)
	{
		// The rows of a plane have a multiple of 4 values
		Area cells = { std::max(area.Left / Cell - Margin, 0) & ~3, std::max(area.Top / Cell - Margin, 0), std::min((area.Right + Cell - 1) / Cell + Margin, Columns), std::min((area.Bottom + Cell - 1) / Cell + Margin, Rows) };
		IsCut = false;
		Roughest = 0.f;
		if (cells.IsEmpty())
			return;

		MakeFirstLevel(before, now, isMoving, brightness, cells);
		int32_t count = 1;
		while (count < LevelCount && Levels[count - 1].Now.Width >= 16 && Levels[count - 1].Now.Height >= 16)
		{
			MakeNextLevel(Levels[count - 1], &Levels[count]);
			++count;
		}

		// Things usually go on as in the last step. Without it, something with a repeated pattern can seem to move in another way.
		// But the last step may also mislead, so both are tried
		const Level& smallest = Levels[count - 1];
		Last = FindPast(cells);
		const bool hasLast = Last->Time != 0;
		const auto start = [&](Search* search) {
			search->X.Resize(smallest.Now.Width, smallest.Now.Height);
			search->Y.Resize(smallest.Now.Width, smallest.Now.Height);
		};

		if (hasLast)
		{
			std::thread other([&]() {
				start(&Other);
				Other.SolveAll(Levels, count);
			});

			Shrink(Last->X, smallest.Now.Width, smallest.Now.Height, &X);
			Shrink(Last->Y, smallest.Now.Width, smallest.Now.Height, &Y);
			SolveAll(Levels, count);
			other.join();
			TakeBetter(Levels[0]);
			Solve(Levels[0]);
		}
		else
		{
			start(this);
			SolveAll(Levels, count);
		}

		Kept.Resize(X.Width, X.Height);
		if (hasLast)
			Smooth(Levels[0]);

		Last->X = X;
		Last->Y = Y;
		Last->Time = ++Time;
		DropUseless(Levels[0]);

		const Area inner = { std::max(area.Left / Cell, 0), std::max(area.Top / Cell, 0), std::min((area.Right + Cell - 1) / Cell, Columns), std::min((area.Bottom + Cell - 1) / Cell, Rows) };
		for (int32_t row = inner.Top; row < inner.Bottom; ++row)
		{
			for (int32_t column = inner.Left; column < inner.Right; ++column)
			{
				Vector& vector = Vectors[(size_t)row * Columns + column];
				vector.X = -Cell * X.Row(row - cells.Top)[column - cells.Left];
				vector.Y = -Cell * Y.Row(row - cells.Top)[column - cells.Left];
			}
		}
	}
}
