#include "menudots.h"

#include <algorithm>
#include <cmath>

namespace MenuDots {
	constexpr int32_t Around = 4; // Distance of the pixels a dot is compared with
	constexpr float Smallest = 9.f; // Mean difference of the brightness in the middle of a dot
	constexpr float MostNoise = 5.f; // Of the brightness around a dot: water, no boat
	constexpr float NoiseShare = 0.25f; // A strong dot can be seen in front of a plant, too
	constexpr float WeakestDot = 15.f; // Brightness of its very middle
	constexpr float LineShare = 0.4f; // Something as bright on two opposite sides: a line goes through, no dot
	constexpr float DarkWater = 80.f; // Brightness, a boat or the ground. What moves there is a lamp rather than a dot
	constexpr float Farthest = 48.f; // Pixels in a step

	// The camera goes through the water, so all dots come from this point of the picture
	constexpr float CenterX = 411.f;
	constexpr float CenterY = 351.f;

	// How far a dot is away from its way, which goes on from a place it has left to one it has reached. Large when it can't be the same one.
	static float GetError(const Dot& from, const Dot& to)
	{
		constexpr float Never = 1000.f;
		const float x = from.X - CenterX;
		const float y = from.Y - CenterY;
		const float distance = std::sqrt(x * x + y * y);
		if (distance < 20.f)
			return Never;

		const float moveX = to.X - from.X;
		const float moveY = to.Y - from.Y;
		const float along = (moveX * x + moveY * y) / distance;
		const float across = std::abs(moveX * y - moveY * x) / distance;
		if (along < 1.f || along > 0.2f * distance || across > 1.2f + 0.07f * along)
			return Never;

		return across;
	}

	// Things that come closer at the same speed: the reciprocal of the distance changes evenly
	static float GetNextDistance(float first, float second)
	{
		const float reciprocal = 2.f / second - 1.f / first;
		return reciprocal > 0.f ? 1.f / reciprocal : 1000.f;
	}

	static float GetDistance(const Dot& dot)
	{
		return std::sqrt((dot.X - CenterX) * (dot.X - CenterX) + (dot.Y - CenterY) * (dot.Y - CenterY));
	}

	bool IsInside(const Dot& dot, const MenuMotion::Area& area)
	{
		return dot.X >= area.Left && dot.X < area.Right && dot.Y >= area.Top && dot.Y < area.Bottom;
	}

	void Find(const uint8_t* pixels, const uint8_t* isMoving, const float* brightness, int32_t width, int32_t height, const MenuMotion::Area& area, std::vector<Dot>* dots)
	{
		dots->clear();
		constexpr int32_t RingSize = 8 * Around;
		static const std::vector<std::pair<int32_t, int32_t>> ring = []() {
			std::vector<std::pair<int32_t, int32_t>> places;
			for (int32_t y = -Around; y <= Around; ++y)
			{
				for (int32_t x = -Around; x <= Around; ++x)
				{
					if ((std::max)(std::abs(x), std::abs(y)) == Around)
						places.push_back({ x, y });
				}
			}

			return places;
		}();

		const auto getMean = [&](int32_t x, int32_t y) { // The dot is a small cross
			const uint8_t* pixel = pixels + (size_t)y * width + x;
			const float sum = brightness[pixel[0]] * 1.5f + brightness[pixel[-1]] + brightness[pixel[1]] + brightness[pixel[-width]] + brightness[pixel[width]];
			return std::round(sum / 5.5f * 64.f) / 64.f; // The same for the same colors in another order
		};

		constexpr int32_t Border = Around + 1;
		const int32_t left = (std::max)(area.Left, Border);
		const int32_t right = (std::min)(area.Right, width - Border);
		for (int32_t y = (std::max)(area.Top, Border); y < (std::min)(area.Bottom, height - Border); ++y)
		{
			for (int32_t x = left; x < right; ++x)
			{
				const size_t position = (size_t)y * width + x;
				if (!isMoving[position])
					continue;

				// Most places are ruled out at once
				const uint8_t* pixel = pixels + position;
				if (brightness[pixel[0]] < Smallest + (std::min)((std::min)(brightness[pixel[-Around]], brightness[pixel[Around]]), (std::min)(brightness[pixel[-Around * width]], brightness[pixel[Around * width]])))
					continue;

				const float mean = getMean(x, y);
				bool isHighest = true;
				for (int32_t i = 0; i < 9 && isHighest; ++i)
				{
					if (i == 4)
						continue;

					const float other = getMean(x + i % 3 - 1, y + i / 3 - 1);
					isHighest = i < 4 ? mean > other : mean >= other;
				}

				if (!isHighest)
					continue;

				uint8_t color = pixel[0];
				for (int32_t i = 0; i < 9; ++i)
				{
					const uint8_t other = pixel[(i / 3 - 1) * width + i % 3 - 1];
					if (brightness[other] > brightness[color])
						color = other;
				}

				const float here = brightness[color];

				float values[RingSize];
				int32_t count = 0;
				for (const auto& place : ring)
				{
					const size_t other = position + (ptrdiff_t)place.second * width + place.first;
					if (isMoving[other])
						values[count++] = brightness[pixels[other]];
				}

				if (count < RingSize * 5 / 8)
					continue;

				std::nth_element(values, values + count / 2, values + count);
				const float water = values[count / 2];
				if (mean - water < Smallest || here - water < WeakestDot)
					continue;

				float noise = 0.f;
				for (int32_t i = 0; i < count; ++i)
					noise += std::abs(values[i] - water);

				if (noise > (std::max)(MostNoise, NoiseShare * (here - water)) * count)
					continue;

				bool isLine = false;
				for (size_t i = 0; i < ring.size() / 2 && !isLine; ++i)
				{
					const size_t first = position + (ptrdiff_t)ring[i].second * width + ring[i].first;
					const size_t second = position - (ptrdiff_t)ring[i].second * width - ring[i].first;
					isLine = isMoving[first] && isMoving[second] && (std::min)(brightness[pixels[first]], brightness[pixels[second]]) - water > LineShare * (here - water);
				}

				if (isLine)
					continue;

				float sum = 0.f;
				float sumX = 0.f;
				float sumY = 0.f;
				for (int32_t row = -2; row <= 2; ++row)
				{
					for (int32_t column = -2; column <= 2; ++column)
					{
						const float value = (std::max)(brightness[pixel[row * width + column]] - water - MostNoise, 0.f);
						sum += value;
						sumX += value * column;
						sumY += value * row;
					}
				}

				if (sum > 0.f)
					dots->push_back({ x + 0.5f + sumX / sum, y + 0.5f + sumY / sum, here - water, color, noise <= MostNoise * count, water < DarkWater });
			}
		}
	}

	// The place a step later or earlier, for dots whose speed isn't known
	static Dot Move(const Dot& dot, float share)
	{
		Dot moved = dot;
		moved.X += (dot.X - CenterX) * share;
		moved.Y += (dot.Y - CenterY) * share;
		return moved;
	}

	// If it's a part of something larger, moving or not: then it was at the place where the field says it comes from. Something fast hides it
	// from time to time, the water around the dots is slow
	static bool IsKnownPart(const uint8_t* before, const float* brightness, const MenuMotion::Field& field, const Dot& dot)
	{
		constexpr int32_t Reach = 2;
		constexpr float Same = 0.5f; // Of the strength
		constexpr float Fast = 3.f; // Pixels in a step
		constexpr float Slow = 0.3f; // A boat that waits

		const int32_t column = (std::min)((int32_t)dot.X / MenuMotion::Cell, field.Columns - 1);
		const int32_t row = (std::min)((int32_t)dot.Y / MenuMotion::Cell, field.Rows - 1);
		const MenuMotion::Vector& vector = field.Vectors[(size_t)row * field.Columns + column];
		const float speed = std::sqrt(vector.X * vector.X + vector.Y * vector.Y);
		if (speed > (dot.IsDark ? Slow : Fast))
			return true;

		const int32_t x = (int32_t)std::floor(dot.X - vector.X);
		const int32_t y = (int32_t)std::floor(dot.Y - vector.Y);
		const float middle = brightness[dot.Color];
		float brightest = 0.f;
		for (int32_t i = (std::max)(y - Reach, 0); i <= (std::min)(y + Reach, field.Height - 1); ++i)
		{
			for (int32_t j = (std::max)(x - Reach, 0); j <= (std::min)(x + Reach, field.Width - 1); ++j)
				brightest = (std::max)(brightest, brightness[before[(size_t)i * field.Width + j]]);
		}

		return brightest > middle - dot.Strength * (1.f - Same);
	}

	void Tracker::Clear()
	{
		Paths.clear();
		All.clear();
	}

	void Tracker::Forget(const MenuMotion::Area& area)
	{
		All.erase(std::remove_if(All.begin(), All.end(), [&](const Known& known) { return IsInside(known.Dot, area); }), All.end());
	}

	void Tracker::Update(const uint8_t* before, const uint8_t* now, const uint8_t* isMoving, const float* brightness, const MenuMotion::Field& field, const MenuMotion::Area& area)
	{
		constexpr float UsualStep = 0.05f; // Of the distance from the center
		std::vector<Dot> found;
		Find(now, isMoving, brightness, field.Width, field.Height, area, &found);

		// The lamps of a boat go with it, and the stones on the ground stay where they are: there's nothing to do.
		// In front of something else it only is a dot if it comes from the water
		std::vector<bool> isPart(found.size(), false);
		for (size_t i = 0; i < found.size(); ++i)
			isPart[i] = !found[i].IsClear || IsKnownPart(before, brightness, field, found[i]);

		std::vector<Known> old;
		for (const Known& known : All)
		{
			if (IsInside(known.Dot, area))
				old.push_back(known);
		}

		Forget(area);
		Paths.clear();

		struct Match {
			float Cost;
			int32_t From;
			int32_t To;
		};

		std::vector<Match> matches;
		std::vector<int32_t> targets(old.size(), -1);
		std::vector<bool> isTaken(found.size(), false);
		for (int32_t i = 0; i < (int32_t)old.size(); ++i)
		{
			const Known& from = old[i];
			for (int32_t j = 0; j < (int32_t)found.size(); ++j)
			{
				const Dot& to = found[j];
				const float moveX = to.X - from.Dot.X;
				const float moveY = to.Y - from.Dot.Y;
				const float distance = std::sqrt(moveX * moveX + moveY * moveY);
				if (distance > Farthest)
					continue;

				if (distance < 0.8f)
				{
					matches.push_back({ 0.f, i, j }); // Not every part of the scene is drawn with every step
					continue;
				}

				const float otherStrength = std::abs(std::log(to.Strength / from.Dot.Strength));
				const float error = GetError(from.Dot, to);
				if (error >= Farthest || otherStrength > 0.4f)
					continue;

				if (from.HasSpeed)
				{
					// It goes on as before
					Dot last = from.Dot;
					last.X -= from.SpeedX;
					last.Y -= from.SpeedY;
					const float other = std::abs(GetDistance(to) - GetNextDistance(GetDistance(last), GetDistance(from.Dot)));
					if (other <= 2.f + 0.2f * distance)
						matches.push_back({ error + other + 3.f * otherStrength, i, j });

					continue;
				}

				// The first step of a dot
				matches.push_back({ 4.f + 2.f * error + 6.f * otherStrength + 0.1f * distance, i, j });
			}
		}

		std::sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) { return a.Cost < b.Cost; });
		for (const Match& match : matches)
		{
			if (targets[match.From] >= 0 || isTaken[match.To])
				continue;

			targets[match.From] = match.To;
			isTaken[match.To] = true;
		}

		// What has been taken out of the last picture has to go on, everything else can be left out
		std::vector<Known> all(found.size());
		for (size_t i = 0; i < found.size(); ++i)
			all[i].Dot = found[i];

		for (size_t i = 0; i < old.size(); ++i)
		{
			const Known& from = old[i];
			if (targets[i] < 0)
			{
				// It fades on its way
				Dot last = Move(from.Dot, UsualStep);
				if (from.HasSpeed)
				{
					last.X = from.Dot.X + from.SpeedX;
					last.Y = from.Dot.Y + from.SpeedY;
				}

				last.Strength = 0.f;
				Paths.push_back({ from.Dot, last });
				continue;
			}

			Known& to = all[targets[i]];
			to.SpeedX = to.Dot.X - from.Dot.X;
			to.SpeedY = to.Dot.Y - from.Dot.Y;
			to.HasSpeed = std::abs(to.SpeedX) + std::abs(to.SpeedY) > 0.8f;
			Paths.push_back({ from.Dot, to.Dot });
		}

		for (size_t j = 0; j < found.size(); ++j)
		{
			if (!isTaken[j])
			{
				if (isPart[j])
					continue;

				Dot start = Move(found[j], -UsualStep);
				start.Strength = 0.f;
				Paths.push_back({ start, found[j] });
			}

			All.push_back(all[j]);
		}
	}
}
