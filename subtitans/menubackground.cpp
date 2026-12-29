#include "subtitans.h"
#include "surface.h"
#include "hdpack.h"
#include "spriteframe.h"
#include "menubackground.h"

#include <algorithm>
#include <condition_variable>

using MenuMotion::Area;

namespace MenuBackground {
	std::mutex Mutex;
	State Shared;

	constexpr double LongestPeriod = 250.; // Something that's drawn less often isn't an animation
	constexpr double ShortestPeriod = 15.;
	constexpr double Regular = 0.3; // Share of the period an animation may be early or late

	// Something that has been drawn at the same place again and again
	struct Track {
		Area Area;
		double LastTime;
		double Period; // 0: not known yet
		double Beat; // The time without the small differences
	};

	struct Task {
		Area Area;
		bool IsStep;
		double Period;
		double Time;
		double Beat; // See Track
	};

	static bool IsWideEnabled = false;
	static bool IsSmoothEnabled = false;
	static const Surface* Background = nullptr;
	static uint64_t Key = 0; // Of the background
	static uint32_t Generations = 0;
	static std::vector<Track> Tracks;
	static std::vector<Task> Tasks;
	static std::condition_variable HasTasks;
	static bool IsWorking = false;

	double Now()
	{
		static const double frequency = []() {
			LARGE_INTEGER value;
			QueryPerformanceFrequency(&value);
			return value.QuadPart / 1000.;
		}();
		LARGE_INTEGER counter;
		QueryPerformanceCounter(&counter);
		return counter.QuadPart / frequency;
	}

	void Enable(bool isWide, bool isSmooth)
	{
		IsWideEnabled = isWide;
		IsSmoothEnabled = isSmooth;
	}

	bool IsEnabled()
	{
		return IsWideEnabled || IsSmoothEnabled;
	}

	bool IsWide()
	{
		return IsWideEnabled;
	}

	// The outlines of what's in front of the animations in the menus of the game. Otherwise everything would seem to be in front until something has moved there
	static const uint16_t Outlines[] = {
#include "menuoutlines.inl"
	};

	struct OutlineEntry {
		uint64_t Key;
		size_t Offset; // Of the lengths, in turn of what's in front and of what moves
	};

	// Empty if it isn't known
	static std::vector<uint8_t> GetOutline(uint64_t key)
	{
		static const OutlineEntry entries[] = {
#include "menuoutlinekeys.inl"
		};

		std::vector<uint8_t> moving;
		for (const OutlineEntry& entry : entries)
		{
			if (entry.Key != key)
				continue;

			bool isMoving = false;
			for (size_t i = entry.Offset; moving.size() < (size_t)Width * Height; ++i)
			{
				moving.insert(moving.end(), Outlines[i], isMoving ? 255 : 0);
				isMoving = !isMoving;
			}
		}

		return moving;
	}

	// Not every picture has the same middle
	static SideView GetSides(uint64_t key)
	{
		struct Entry {
			uint64_t Key;
			SideView Sides;
		};

		static const Entry entries[] = {
#include "menusides.inl"
		};

		for (const Entry& entry : entries)
		{
			if (entry.Key == key)
				return entry.Sides;
		}

		return SideView();
	}

	// Worker: the movement takes a few milliseconds, neither the game nor the renderer should wait for it

	// Everything that has never changed is in front of the animation, like the frame of a window. A few single pixels don't count, and the
	// pixels next to it are a mix of both
	static void FindMoving(const std::vector<uint8_t>& changed, std::vector<uint8_t>* moving)
	{
		constexpr int32_t Reach = 3;
		static std::vector<uint8_t> solid;
		static std::vector<uint8_t> rows;
		solid.assign(changed.size(), 0);
		rows.assign(changed.size(), 0);
		for (int32_t y = 1; y < Height - 1; ++y)
		{
			const uint8_t* row = &changed[(size_t)y * Width];
			for (int32_t x = 1; x < Width - 1; ++x)
			{
				const uint8_t* pixel = row + x;
				solid[(size_t)y * Width + x] = (pixel[-Width - 1] | pixel[-Width] | pixel[-Width + 1] | pixel[-1] | pixel[0] | pixel[1] | pixel[Width - 1] | pixel[Width] | pixel[Width + 1]) == 0;
			}
		}

		for (int32_t y = 0; y < Height; ++y)
		{
			int32_t last = -Reach - 1; // Solid pixel
			const uint8_t* row = &solid[(size_t)y * Width];
			for (int32_t x = 0; x < Width + Reach; ++x)
			{
				if (x < Width && row[x])
					last = x;

				if (x >= Reach)
					rows[(size_t)y * Width + x - Reach] = x - last <= 2 * Reach;
			}
		}

		moving->assign(changed.size(), 255);
		for (int32_t x = 0; x < Width; ++x)
		{
			int32_t last = -Reach - 1;
			for (int32_t y = 0; y < Height + Reach; ++y)
			{
				if (y < Height && rows[(size_t)y * Width + x])
					last = y;

				if (y >= Reach && y - last <= 2 * Reach)
					(*moving)[(size_t)(y - Reach) * Width + x] = 0;
			}
		}
	}

	static void CopyArea(const std::vector<uint8_t>& from, std::vector<uint8_t>* to, const Area& area)
	{
		for (int32_t y = area.Top; y < area.Bottom; ++y)
			memcpy(&(*to)[(size_t)y * Width + area.Left], &from[(size_t)y * Width + area.Left], (size_t)area.Right - area.Left);
	}

	// If a part of the same scene is still missing. Without it the scene would move on one side of the edge only
	static bool IsMissing(const std::vector<Task>& tasks, double now)
	{
		constexpr int32_t Distance = 16; // Pixels

		for (const Track& track : Tracks)
		{
			const double late = now - track.LastTime - track.Period;
			if (track.Period <= 0. || std::abs(late) > track.Period * Regular)
				continue;

			for (const Task& task : tasks)
			{
				if (task.IsStep && std::abs(task.Period - track.Period) < track.Period * Regular && task.Area.Touches(track.Area, Distance))
					return true;
			}
		}

		return false;
	}

	static void Work()
	{
		constexpr double Quiet = 4.; // Milliseconds without another part until the step is complete
		constexpr double LongestStep = 40.;
		constexpr double LongestLatency = 60.;
		constexpr int32_t Distance = 16; // Pixels, parts next to each other belong together

		static MenuMotion::Field field;
		static MenuDots::Tracker tracker;
		static std::vector<uint8_t> before;
		static std::vector<uint8_t> now;
		static std::vector<uint8_t> changed; // Since the background is there
		static std::vector<uint8_t> moving;
		field.Resize(Width, Height);
		uint32_t generation = 0;
		uint64_t key = 0;
		bool isKnown = false; // What's in front
		double latency = 22.;

		std::unique_lock<std::mutex> lock(Mutex);
		while (true)
		{
			HasTasks.wait(lock, []() { return !Tasks.empty(); });

			// The game draws all animations of a menu one after another
			const double first = Tasks.front().Time;
			while (!Tasks.empty() && (Now() - Tasks.back().Time < Quiet || IsMissing(Tasks, Now())) && Now() - first < LongestStep)
				HasTasks.wait_for(lock, std::chrono::milliseconds(1));

			const std::vector<Task> tasks = std::move(Tasks);
			Tasks.clear();
			if (tasks.empty() || Shared.Generation == 0)
				continue;

			bool hasNewMoving = false;
			if (generation != Shared.Generation)
			{
				generation = Shared.Generation;
				before = Shared.Pixels;
				now = Shared.Pixels;
				field.Clear();
				tracker.Clear();
				if (key != Key || changed.empty())
				{
					key = Key;
					changed = GetOutline(key);
					isKnown = !changed.empty();
					changed.resize(Shared.Pixels.size(), 0);
					moving = changed;
				}

				hasNewMoving = true;
			}

			float brightness[256];
			memcpy(brightness, Shared.Brightness, sizeof(brightness));
			for (const Task& task : tasks)
				CopyArea(Shared.Pixels, &now, task.Area);

			lock.unlock();

			// Animations next to each other are parts of the same scene
			std::vector<Step> steps;
			std::vector<Area> scenes;
			for (const Task& task : tasks)
			{
				if (!task.IsStep)
				{
					CopyArea(now, &before, task.Area);
					tracker.Forget(task.Area);
					continue;
				}

				Step step;
				step.Area = task.Area;
				step.Start = task.Beat + latency;
				step.Period = task.Period;
				steps.push_back(std::move(step));

				Area scene = task.Area;
				for (size_t i = 0; i < scenes.size();)
				{
					if (!scenes[i].Touches(scene, Distance))
					{
						++i;
						continue;
					}

					scene.Include(scenes[i]);
					scenes.erase(scenes.begin() + i);
					i = 0; // It's larger now
				}

				scenes.push_back(scene);
				for (int32_t y = task.Area.Top; y < task.Area.Bottom; ++y)
				{
					for (size_t i = (size_t)y * Width + task.Area.Left; i < (size_t)y * Width + task.Area.Right; ++i)
					{
						if (!isKnown && before[i] != now[i] && !changed[i])
						{
							changed[i] = 255;
							hasNewMoving = true;
						}
					}
				}
			}

			if (hasNewMoving && !isKnown)
				FindMoving(changed, &moving);

			for (const Area& scene : scenes)
			{
				field.Update(before.data(), now.data(), moving.data(), brightness, scene);
				Step* last = nullptr;
				for (Step& step : steps)
				{
					if (scene.Touches(step.Area, 0))
						last = &step;
				}

				// All parts at the same time, or a movement would break at the edge between them
				for (Step& step : steps)
				{
					if (!scene.Touches(step.Area, 0))
						continue;

					step.IsCut = field.IsCut;
					step.Start = last->Start;
					step.Period = last->Period;
				}

				if (key != MenuDots::Background)
					continue;

				tracker.Update(before.data(), now.data(), moving.data(), brightness, field, scene);
				if (last)
				{
					last->DotArea = scene;
					last->Dots = tracker.Paths;
				}
			}

			for (size_t i = 0; i < steps.size(); ++i)
			{
				Step& step = steps[i];
				const Area& area = step.Area;
				step.Cells = { area.Left / MenuMotion::Cell, area.Top / MenuMotion::Cell, (std::min)((area.Right + MenuMotion::Cell - 1) / MenuMotion::Cell, field.Columns), (std::min)((area.Bottom + MenuMotion::Cell - 1) / MenuMotion::Cell, field.Rows) };
				for (int32_t row = step.Cells.Top; row < step.Cells.Bottom; ++row)
					step.Vectors.insert(step.Vectors.end(), field.Vectors.begin() + (size_t)row * field.Columns + step.Cells.Left, field.Vectors.begin() + (size_t)row * field.Columns + step.Cells.Right);

				if (i == 0 && hasNewMoving)
					step.Moving = moving;

				CopyArea(now, &before, area);
			}

			// The steps have to be ready in time, but the distance to the game should stay the same
			const double delay = Now() - first + 1.;
			latency = (std::min)((std::max)(latency - 0.02, delay), LongestLatency);

			lock.lock();
			if (generation != Shared.Generation)
				continue;

			if (hasNewMoving)
				Shared.Moving = moving;

			for (Step& step : steps)
				Shared.Steps.push_back(std::move(step));
		}
	}

	// Game

	static void Clear()
	{
		Background = nullptr;
		Tracks.clear();
		Tasks.clear();

		// The memory is needed in the missions
		const uint32_t generation = 0;
		State empty;
		memcpy(empty.Brightness, Shared.Brightness, sizeof(empty.Brightness));
		empty.Generation = generation;
		std::swap(Shared, empty);
	}

	// Takes over an area of the background, the pixels can be somewhere else
	static void Take(const Surface* surface, const Area& area, const uint8_t* pixels, int32_t stride)
	{
		const HdLayer* layer = surface->Hd.get();
		const bool hasLayer = layer && !layer->IsEmpty();
		const int32_t scale = HdLayer::Scale;
		const int32_t width = area.Right - area.Left;
		if (hasLayer && !Shared.HasHd)
		{
			Shared.HasHd = true;
			Shared.HdPixels.assign(layer->Pixels.size(), 0);
			Shared.States.assign((size_t)Width * Height, 0);
			Shared.OlderHdPixels = Shared.HdPixels;
			Shared.OlderStates = Shared.States;
		}

		for (int32_t y = area.Top; y < area.Bottom; ++y)
		{
			const uint8_t* row = pixels + (ptrdiff_t)(y - area.Top) * stride;
			const size_t position = (size_t)y * Width + area.Left;
			memcpy(&Shared.OlderPixels[position], &Shared.Pixels[position], width);
			memcpy(&Shared.Pixels[position], row, width);
			if (!Shared.HasHd)
				continue;

			std::copy_n(&Shared.States[position], width, &Shared.OlderStates[position]);
			if (!hasLayer)
			{
				std::fill_n(&Shared.States[position], width, (uint16_t)0);
				continue;
			}

			for (int32_t x = 0; x < width; ++x)
				Shared.States[position + x] = layer->Valid[position + x] == HdLayer::Own && layer->Expected[position + x] == row[x];

			const uint8_t* block = layer->GetBlock(area.Left, y);
			for (int32_t i = 0; i < scale; ++i)
			{
				const uint8_t* from = block + (size_t)i * layer->GetStride();
				uint8_t* to = &Shared.HdPixels[from - layer->Pixels.data()];
				memcpy(&Shared.OlderHdPixels[from - layer->Pixels.data()], to, (size_t)width * scale);
				memcpy(to, from, (size_t)width * scale);
			}
		}
	}

	static void Start(Surface* surface, const uint8_t* pixels, int32_t stride)
	{
		constexpr Area Everything = { 0, 0, Width, Height };

		Tracks.clear();
		Tasks.clear();
		Shared.Changes.clear();
		Shared.Steps.clear();
		Shared.Glasses.clear();
		Shared.Drawn.assign((size_t)Width * Height, 0);
		Shared.Covered.assign((size_t)Width * Height, 0);
		Shared.HasHd = false;
		Background = surface;
		Shared.Pixels.resize((size_t)Width * Height);
		Shared.OlderPixels.resize(Shared.Pixels.size());
		Take(surface, Everything, pixels, stride);

		// The last menu isn't an older state of this one
		Shared.OlderPixels = Shared.Pixels;
		if (Shared.HasHd)
		{
			Shared.OlderHdPixels = Shared.HdPixels;
			Shared.OlderStates = Shared.States;
		}

		const uint64_t key = HdPack::Hash(Shared.Pixels.data(), Shared.Pixels.size());
		if (key != Key || Shared.Moving.empty())
		{
			Shared.Moving = GetOutline(key);
			Shared.Moving.resize(Shared.Pixels.size(), 0);
		}

		Key = key;
		Shared.Sides = GetSides(key);
		Shared.Generation = ++Generations;
		GetLogger()->Debug("%s %016llx\n", __FUNCTION__, key);

		if (IsSmoothEnabled && !IsWorking)
		{
			IsWorking = true;
			std::thread(Work).detach();
		}
	}

	static void Add(Surface* surface, const Area& area, const uint8_t* pixels, int32_t stride)
	{
		constexpr size_t MostChanges = 64;

		const double now = Now();
		auto track = std::find_if(Tracks.begin(), Tracks.end(), [&](const Track& item) { return memcmp(&item.Area, &area, sizeof(area)) == 0; });
		const bool isKnown = track != Tracks.end();
		if (!isKnown)
		{
			Tracks.push_back({ area, now, 0., now });
			track = Tracks.end() - 1;
		}

		const double period = now - track->LastTime;
		const bool isStep = IsSmoothEnabled && isKnown && period < LongestPeriod;
		if (isStep && period > ShortestPeriod)
			track->Period = track->Period > 0. && std::abs(period - track->Period) < track->Period * Regular ? track->Period * 0.8 + period * 0.2 : period;

		if (!isStep)
			track->Period = 0.;

		// The game is a few milliseconds early or late all the time, which would be visible
		const double expected = track->Beat + track->Period;
		track->Beat = isStep && std::abs(now - expected) < track->Period * Regular ? expected + (now - expected) * 0.15 : now;
		track->LastTime = now;

		// Two parts of the same scene must not be shown at different times, a movement would break at the edge between them
		for (const Track& other : Tracks)
		{
			if (&other != &*track && isStep && other.Period > 0. && now - other.LastTime < track->Period * Regular && std::abs(other.Period - track->Period) < track->Period * Regular)
			{
				track->Beat = other.Beat;
				track->Period = other.Period;
				break;
			}
		}

		// Most animations don't change with every step
		bool isSame = isKnown;
		for (int32_t y = area.Top; y < area.Bottom && isSame; ++y)
			isSame = memcmp(&Shared.Pixels[(size_t)y * Width + area.Left], pixels + (ptrdiff_t)(y - area.Top) * stride, (size_t)area.Right - area.Left) == 0;

		if (isSame)
			return;

		Take(surface, area, pixels, stride);

		// Nobody looks at them while something else is on the screen
		if (Shared.Changes.size() >= MostChanges)
		{
			Shared.Changes.clear();
			Shared.Steps.clear();
			Shared.Changes.push_back({ { 0, 0, Width, Height }, false });
		}
		else
		{
			Shared.Changes.push_back({ area, isStep });
		}

		if (IsSmoothEnabled)
		{
			Tasks.push_back({ area, isStep, track->Period > 0. ? track->Period : 66., now, track->Beat });
			HasTasks.notify_one();
		}
	}

	static bool CanBeBackground(const Surface* surface)
	{
		return surface->BitsPerPixel == 8 && surface->Width == Width && surface->Height == Height;
	}

	void BeforeCopy(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels, int32_t stride)
	{
		if (!IsEnabled() || !CanBeBackground(target))
			return;

		std::lock_guard<std::mutex> lock(Mutex);
		if (x == 0 && y == 0 && width == Width && height == Height)
			Start(target, pixels, stride);
		else if (target == Background)
			Add(target, { x, y, x + width, y + height }, pixels, stride);
	}

	void OnAnimation(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height)
	{
		if (!IsEnabled() || width <= 0 || height <= 0)
			return;

		std::lock_guard<std::mutex> lock(Mutex);
		if (target == Background)
			Add(target, { x, y, x + width, y + height }, target->SurfaceBuffer + (size_t)y * target->Stride + x, target->Stride);
	}

	// The surface that gets the buttons
	static bool IsInFront(const Surface* surface)
	{
		return Background && surface != Background && CanBeBackground(surface) && !surface->IsPrimary() && !Shared.Drawn.empty();
	}

	// Which pixels of a block a picture has
	static uint16_t GetCovered(const Sprites::Image& detailed, int32_t x, int32_t y)
	{
		const int32_t scale = HdLayer::Scale;
		uint16_t covered = 0;
		for (int32_t row = 0; row < scale; ++row)
		{
			const uint8_t* opaque = &detailed.Opaque[((size_t)y * scale + row) * detailed.Width + (size_t)x * scale];
			for (int32_t i = 0; i < scale; ++i)
				covered |= (uint16_t)((opaque[i] != 0) << (row * scale + i));
		}

		return covered;
	}

	void OnDrawSprite(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height, const Sprites::Frame* frame, int32_t frameX, int32_t frameY, const Sprites::Image* detailed)
	{
		if (!IsEnabled() || width <= 0 || height <= 0)
			return;

		std::lock_guard<std::mutex> lock(Mutex);
		const bool isPointer = frame->Width >= 26 && frame->Width <= 34 && frame->Height >= 38 && frame->Height <= 46;
		const bool isScrollButton = frame->Width == frame->Height && frame->Width <= 26;
		if (target == Background || (Background && Shared.Sides.HasSprites && CanBeBackground(target) && !target->IsPrimary() && !isPointer && !isScrollButton))
		{
			Add(target, { x, y, x + width, y + height }, target->SurfaceBuffer + (size_t)y * target->Stride + x, target->Stride);
			return;
		}

		static Sprites::Image image;
		if (!IsInFront(target) || frameX < 0 || frameY < 0 || frameX + width > frame->Width || frameY + height > frame->Height || !image.Decode(frame))
			return;

		for (int32_t row = 0; row < height; ++row)
		{
			const uint8_t* opaque = &image.Opaque[(size_t)(frameY + row) * image.Width + frameX];
			uint8_t* drawn = &Shared.Drawn[(size_t)(y + row) * Width + x];
			uint16_t* covered = &Shared.Covered[(size_t)(y + row) * Width + x];
			for (int32_t i = 0; i < width; ++i)
			{
				if (opaque[i])
					drawn[i] = Opaque;

				if (detailed)
					covered[i] |= GetCovered(*detailed, frameX + i, frameY + row);
				else if (opaque[i])
					covered[i] = 0xFFFF;
			}
		}
	}

	void OnDrawBitmap(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels, int32_t stride, int32_t key, int32_t shade, const uint16_t* covered)
	{
		if (!IsEnabled())
			return;

		std::lock_guard<std::mutex> lock(Mutex);
		if (!IsInFront(target))
			return;

		for (int32_t row = 0; row < height; ++row)
		{
			const uint8_t* from = pixels + (ptrdiff_t)row * stride;
			uint8_t* drawn = &Shared.Drawn[(size_t)(y + row) * Width + x];
			for (int32_t i = 0; i < width; ++i)
			{
				if (from[i] != key)
					drawn[i] = from[i] == shade ? Shaded : Opaque;

				Shared.Covered[(size_t)(y + row) * Width + x + i] |= covered ? covered[(size_t)row * width + i] : (from[i] != key && from[i] != shade ? 0xFFFF : 0);
			}
		}
	}

	void OnRestore(Surface* target, const Surface* source, int32_t x, int32_t y, int32_t width, int32_t height)
	{
		if (!IsEnabled() || source == target || target->IsPrimary())
			return;

		std::lock_guard<std::mutex> lock(Mutex);
		if (!IsInFront(target))
			return;

		for (int32_t row = 0; row < height; ++row)
		{
			std::fill_n(&Shared.Drawn[(size_t)(y + row) * Width + x], width, (uint8_t)0);
			std::fill_n(&Shared.Covered[(size_t)(y + row) * Width + x], width, (uint16_t)0);
		}
	}

	void OnShade(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* table, const uint8_t* pixels, int32_t stride, int32_t shade)
	{
		constexpr size_t MostGlasses = 32;

		if (!IsWide() || width <= 0 || height <= 0)
			return;

		std::lock_guard<std::mutex> lock(Mutex);
		if (!Background || !CanBeBackground(target))
			return;

		// The glass can be a small part of the bitmap, a check box has its text next to it
		Area area = { width, height, 0, 0 };
		for (int32_t row = 0; row < height && pixels; ++row)
		{
			const uint8_t* from = pixels + (ptrdiff_t)row * stride;
			const uint8_t* first = std::find(from, from + width, (uint8_t)shade);
			if (first == from + width)
				continue;

			int32_t last = width - 1;
			while (from[last] != shade)
				--last;

			area = { (std::min)(area.Left, (int32_t)(first - from)), (std::min)(area.Top, row), (std::max)(area.Right, last + 1), row + 1 };
		}

		if (!pixels)
			area = { 0, 0, width, height };
		else if (area.Right <= area.Left)
			return;

		Glass glass = { { x + area.Left, y + area.Top, x + area.Right, y + area.Bottom } };
		memcpy(glass.Table, table, sizeof(glass.Table));
		for (const Glass& known : Shared.Glasses)
		{
			if (memcmp(&known, &glass, sizeof(glass)) == 0)
				return;
		}

		if (Shared.Glasses.size() >= MostGlasses)
			Shared.Glasses.erase(Shared.Glasses.begin());

		Shared.Glasses.push_back(glass);
	}

	void OnDestroy(const Surface* surface)
	{
		std::lock_guard<std::mutex> lock(Mutex);
		if (surface == Background)
			Clear();
	}

	// Hooks for the original graphics

	typedef int32_t(__stdcall* DrawAnimationFunction)(const uint8_t* player);
	typedef int32_t(__stdcall* DrawSpriteFunction)(uint8_t* destination, int32_t pitch, const Sprites::Frame* frame, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* table, const uint8_t* mask, int32_t maskPitch, int32_t maskX, int32_t maskY);
	typedef int32_t(__stdcall* CopyWithShadeFunction)(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height, const uint8_t* table, uint32_t shade, int32_t key);

	static unsigned long CopyReturnAddress = 0;
	static DrawAnimationFunction DrawAnimation = nullptr;
	static DrawSpriteFunction DrawSprite = nullptr;
	static CopyWithShadeFunction CopyWithShade = nullptr;

	// The part of the surface that belongs to these pixels
	static bool Locate(const uint8_t* pixels, int32_t pitch, int32_t width, int32_t height, Surface** surface, int32_t* x, int32_t* y)
	{
		if (width <= 0 || height <= 0)
			return false;

		// Both copies can start with the lower row
		const uint8_t* upper = pitch < 0 ? pixels + (ptrdiff_t)(height - 1) * pitch : pixels;
		*surface = Surface::FindByPixel(upper);
		if (*surface == nullptr || (*surface)->BitsPerPixel != 8 || (height > 1 && abs(pitch) != (*surface)->Stride))
			return false;

		const int32_t offset = (int32_t)(upper - (*surface)->SurfaceBuffer);
		*x = offset % (*surface)->Stride;
		*y = offset / (*surface)->Stride;
		return *x + width <= (*surface)->Width && *y + height <= (*surface)->Height;
	}

	static void __cdecl OnCopy(const int32_t* arguments)
	{
		const uint8_t* destination = (const uint8_t*)arguments[0];
		const int32_t destinationPitch = arguments[1];
		const uint8_t* source = (const uint8_t*)arguments[2];
		const int32_t sourcePitch = arguments[3];
		const int32_t width = arguments[4];
		const int32_t height = arguments[5];
		Surface* surface = nullptr;
		int32_t x = 0;
		int32_t y = 0;
		if (!Locate(destination, destinationPitch, width, height, &surface, &x, &y) || !CanBeBackground(surface))
			return;

		if (const Surface* from = Surface::FindByPixel(source))
		{
			OnRestore(surface, from, x, y, width, height);
			return;
		}

		// The upper row of the surface first
		if (destinationPitch < 0)
			BeforeCopy(surface, x, y, width, height, source + (ptrdiff_t)(height - 1) * sourcePitch, -sourcePitch);
		else
			BeforeCopy(surface, x, y, width, height, source, sourcePitch);
	}

	static __declspec(naked) void CopyImplementation()
	{
		// Original code
		__asm push ebp;
		__asm mov ebp, esp;

		__asm pushad;
		__asm pushfd;
		__asm lea eax, [ebp + 0x08];
		__asm push eax;
		__asm call OnCopy;
		__asm add esp, 0x04;
		__asm popfd;
		__asm popad;

		// Original code
		__asm mov eax, [ebp + 0x18];
		__asm jmp [CopyReturnAddress];
	}

	static int32_t __stdcall DrawAnimationHook(const uint8_t* player)
	{
		const int32_t result = DrawAnimation(player);
		const int32_t* values = (const int32_t*)player;
		if (result != 0 || values[0x30 / 4] == 0)
			return result;

		const int32_t x = values[0];
		const int32_t y = values[1];
		const int32_t width = values[2];
		const int32_t height = values[3];
		Surface* surface = Surface::FindByPixel((const uint8_t*)values[0x38 / 4]);
		if (surface && x >= 0 && y >= 0 && width > 0 && height > 0 && x + width <= surface->Width && y + height <= surface->Height)
			OnAnimation(surface, x, y, width, height);

		return result;
	}

	static int32_t __stdcall DrawSpriteHook(uint8_t* destination, int32_t pitch, const Sprites::Frame* frame, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* table, const uint8_t* mask, int32_t maskPitch, int32_t maskX, int32_t maskY)
	{
		const int32_t result = DrawSprite(destination, pitch, frame, x, y, width, height, table, mask, maskPitch, maskX, maskY);
		Surface* surface = nullptr;
		int32_t left = 0;
		int32_t top = 0;
		if (frame && Locate(destination, pitch, width, height, &surface, &left, &top) && CanBeBackground(surface))
			OnDrawSprite(surface, left, top, width, height, frame, x, y);

		return result;
	}

	static int32_t __stdcall CopyWithShadeHook(uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height, const uint8_t* table, uint32_t shade, int32_t key)
	{
		const int32_t result = CopyWithShade(destination, destinationPitch, source, sourcePitch, width, height, table, shade, key);
		Surface* surface = nullptr;
		int32_t left = 0;
		int32_t top = 0;
		if (table && Locate(destination, destinationPitch, width, height, &surface, &left, &top) && CanBeBackground(surface))
		{
			OnShade(surface, left, top, width, height, table, destinationPitch > 0 ? source : nullptr, sourcePitch, (uint8_t)shade); // Only the lowest byte is a color
			if (destinationPitch > 0)
				OnDrawBitmap(surface, left, top, width, height, source, sourcePitch, key == -1 ? -1 : (uint8_t)key, (uint8_t)shade);
		}

		return result;
	}

	// The start of a function, continues in the function. The size is whole instructions
	template<class Function>
	static bool Replace(uint8_t*& code, uint32_t address, uint32_t size, Function hook, Function* original)
	{
		*original = (Function)code;
		memcpy(code, (const void*)address, size);
		code[size] = 0xE9;
		const uint32_t distance = address + size - ((uint32_t)code + size + 5);
		memcpy(code + size + 1, &distance, sizeof(distance));
		code += size + 5;
		return Detour::Create(address, size, (unsigned long)hook);
	}
}

MenuBackgroundPatch::MenuBackgroundPatch()
{
	GetLogger()->Informational("Constructing %s\n", __func__);

	CopyAddress = 0;
	DrawAnimationAddress = 0;
	DrawSpriteAddress = 0;
	CopyWithShadeAddress = 0;
}

bool MenuBackgroundPatch::Validate()
{
	return CopyAddress != 0 && DrawAnimationAddress != 0 && DrawSpriteAddress != 0 && CopyWithShadeAddress != 0;
}

bool MenuBackgroundPatch::Apply()
{
	using namespace MenuBackground;

	constexpr unsigned long CopySize = 6; // Whole instructions

	GetLogger()->Informational("%s\n", __FUNCTION__);

	uint8_t* code = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
	if (code == nullptr)
		return false;

	CopyReturnAddress = CopyAddress + CopySize;
	return Detour::Create(CopyAddress, CopySize, (unsigned long)CopyImplementation)
		&& Replace(code, DrawAnimationAddress, 5, DrawAnimationHook, &DrawAnimation)
		&& Replace(code, DrawSpriteAddress, 6, DrawSpriteHook, &DrawSprite)
		&& Replace(code, CopyWithShadeAddress, 7, CopyWithShadeHook, &CopyWithShade);
}
