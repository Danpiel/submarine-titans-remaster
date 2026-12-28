#include "subtitans.h"
#include "testmode.h"
#include "inbetweenframes.h"
#include "smoothmotionpatch.h"
#include "interfacescalepatch.h"

#include <cmath>
#include <cstdio>

namespace SmoothMotion {
	typedef int(__thiscall* DrawPictureFunction)(uint8_t* system);
	typedef int(__thiscall* DrawSceneFunction)(uint8_t* scene);
	typedef int(__stdcall* PresentFunction)(void* screen, int);
	typedef int(__thiscall* MoveCameraFunction)(uint8_t* scene, double x, double y);
	typedef int(__thiscall* SnapCameraFunction)(uint8_t* scene, double* x, double* y, int32_t* pixelsX, int32_t* pixelsY, int32_t* depth);
	typedef int(__thiscall* SetSpritePositionFunction)(uint8_t* scene, uint32_t index, float x, float y, float z);
	typedef int(__stdcall* SetSpriteFrameFunction)(uint8_t* sprite, int32_t layer, int32_t number);
	typedef int(__stdcall* MovePictureFunction)(uint8_t* screen, uint32_t index, int32_t frame, int32_t x, int32_t y);

	static DrawPictureFunction DrawPicture = nullptr;
	static DrawSceneFunction DrawScene = nullptr;
	static PresentFunction Present = nullptr;
	static MoveCameraFunction MoveCamera = nullptr;
	static SnapCameraFunction SnapCamera = nullptr;
	static SetSpritePositionFunction SetSpritePosition = nullptr;
	static SetSpriteFrameFunction SetSpriteFrame = nullptr;
	static MovePictureFunction MovePicture = nullptr;

	// Memory of the game
	static uint8_t* const* ScenePointer = nullptr;
	static uint8_t* const* ScreenPointer = nullptr;
	static const int32_t* ViewState = nullptr; // 0: there's no map
	static const int32_t* SkippedPictures = nullptr; // Steps until the game shows one, at the highest speed that isn't every step
	static float* CameraPosition = nullptr;
	static const uint32_t* StepLength = nullptr; // In milliseconds

	// System object of the game
	constexpr uint32_t SystemIsShowing = 0x4EF6;
	constexpr uint32_t SystemIsBlocked = 0x4EFA;

	// Screen object of the game, everything that isn't part of the scene is a picture on top of it
	constexpr uint32_t ScreenPictureCount = 0x1A0;
	constexpr uint32_t ScreenPictures = 0x1B0;
	constexpr uint32_t PicturePosition = 0x18;
	constexpr uint32_t MousePointer = 0; // The first picture
	constexpr int32_t KeepFrame = -2;

	// Scene object of the game
	constexpr uint32_t SceneCameraX = 0x98;
	constexpr uint32_t SceneCameraY = 0xA0;
	constexpr uint32_t ScenePixelsPerUnit = 0xD8;
	constexpr uint32_t SceneAnimationTime = 0x2A0; // That passes with every picture
	constexpr uint32_t SceneSpriteCount = 0x310;
	constexpr uint32_t SceneSprites = 0x31C;

	// Sprite within a scene
	constexpr uint32_t SpriteSize = 0x114;
	constexpr uint32_t SpriteKind = 0x04;
	constexpr uint32_t SpritePosition = 0x74;
	constexpr uint32_t SpriteLayerCount = 0x94;
	constexpr uint32_t SpriteAnimations = 0xA0; // Number of frames and pointer to the frames, for every layer
	constexpr uint32_t SpriteLayers = 0xA4; // Number of the current frame and flags
	constexpr uint32_t SpriteAllocated = 0x8000;
	constexpr uint32_t SpriteRemoved = 0x4000;
	constexpr uint32_t SpriteTimed = 0x0200;
	constexpr uint32_t SpriteKindOther = 0x7000; // Lines and such, without animations
	constexpr uint16_t LayerVisible = 0xC000;
	constexpr uint16_t LayerIsSprite = 0x0001; // The number is the one of another sprite
	constexpr uint32_t SpriteKindAttached = 0x0100; // Together with SpriteTimed: gets the position of another sprite when it's drawn

	constexpr float LargestSpriteStep = 128.f; // Pixels, anything beyond that is no movement
	constexpr int32_t LargestCameraStep = 256;
	constexpr int32_t LargestPointerOffset = 64;
	constexpr double LongestFrame = 130.; // Milliseconds, slower animations stand still in between
	constexpr uint32_t HullLayer = 14; // The other layers of a boat turn like this one

	struct Position {
		float X;
		float Y;
		float Z;

		bool operator==(const Position& other) const { return memcmp(this, &other, sizeof(Position)) == 0; }
	};

	struct Animation {
		int32_t Count;
		const Sprites::Frame* const* Frames;
	};

	struct Layer {
		int16_t Number;
		uint16_t Flags;
	};

	// An animation on its way from one frame to the next
	struct KnownLayer {
		const Sprites::Frame* const* Frames;
		int32_t From;
		int32_t To;
		int32_t Shown; // Part of the way that's on the screen
		double Start;
		double Length;
	};

	struct Known {
		Position Position;
		bool IsThere;
		std::vector<KnownLayer> Layers;
	};

	struct Movement {
		uint32_t Index;
		Position From;
		Position To;
		Position Shown;
	};

	static bool IsEnabled = false;
	static double PicturePeriod = 1000. / 60.;

	static uint8_t* Scene = nullptr; // The positions belong to this one
	static uint8_t* System = nullptr;
	static std::vector<Known> KnownSprites;
	static std::vector<Movement> Movements;

	static std::vector<std::pair<uint32_t, uint32_t>> Animated; // Sprites and their layers
	static bool IsDrawing = false;
	static double PictureTime = 0; // The moment the picture shows

	static bool IsCameraMoving = false;
	static double CameraFromX, CameraFromY, CameraToX, CameraToY;

	static double StepStart = 0; // When the current step should have started
	static double NextPicture = 0; // When the monitor should get another one
	static bool IsPictureReady = false; // It has already been drawn

	static bool IsPointerThere = false;
	static int32_t PointerOffsetX, PointerOffsetY; // The pointer above an object is a frame around the position of the mouse

	static FILE* LogFile = nullptr;
	static double LogDrawTime = 0;

	template<typename T>
	static T& Field(uint8_t* object, uint32_t offset)
	{
		return *(T*)(object + offset);
	}

	static double Now()
	{
		static LARGE_INTEGER frequency = {};
		if (frequency.QuadPart == 0)
			QueryPerformanceFrequency(&frequency);

		LARGE_INTEGER counter;
		QueryPerformanceCounter(&counter);
		return counter.QuadPart * 1000. / frequency.QuadPart;
	}

	static uint8_t* GetSprite(uint32_t index)
	{
		return Field<uint8_t*>(Scene, SceneSprites) + (size_t)index * SpriteSize;
	}

	static bool IsPlaced(uint8_t* sprite)
	{
		const uint32_t flags = Field<uint32_t>(sprite, 0);
		if ((flags & SpriteAllocated) == 0 || (flags & SpriteRemoved) != 0)
			return false;

		return (flags & SpriteTimed) == 0 || (Field<uint32_t>(sprite, SpriteKind) & SpriteKindAttached) == 0;
	}

	static void Forget()
	{
		Scene = nullptr;
		KnownSprites.clear();
		Movements.clear();
		Animated.clear();
		InBetween::Clear();
		IsCameraMoving = false;
	}

	// The game can remove the scene at any time
	static bool IsSceneThere()
	{
		if (Scene != nullptr && *ScenePointer == Scene && *ViewState != 0)
			return true;

		Forget();
		return false;
	}

	static int GetPart(const KnownLayer& layer, double time)
	{
		if (layer.From == layer.To)
			return InBetween::Parts;

		return min(max((int)((time - layer.Start) / layer.Length * InBetween::Parts + 0.5), 0), InBetween::Parts);
	}

	// Notices when a layer shows another frame than before
	static void Follow(uint32_t index, uint32_t layerIndex, const Animation& animation, const Layer& layer)
	{
		KnownLayer& known = KnownSprites[index].Layers[layerIndex];
		const int32_t number = layer.Number;
		if (known.Frames != animation.Frames || (layer.Flags & LayerVisible) != LayerVisible || (layer.Flags & LayerIsSprite) != 0)
		{
			known = { animation.Frames, number, number, InBetween::Parts, 0., 0. };
			return;
		}

		if (known.To == number)
			return;

		// It takes as long as the previous one, or a single step when it just started
		const double length = max(*StepLength, 1u);
		const double passed = StepStart - known.Start;
		known.From = known.To;
		known.To = number;
		known.Shown = 0;
		known.Start = StepStart;
		known.Length = passed > LongestFrame ? length : max(passed, length);
		Animated.push_back({ index, layerIndex });
	}

	static bool HasLayers(uint8_t* sprite)
	{
		const uint32_t flags = Field<uint32_t>(sprite, 0);
		return (flags & SpriteAllocated) != 0 && (flags & SpriteRemoved) == 0 && (Field<uint32_t>(sprite, SpriteKind) & SpriteKindOther) == 0
			&& Field<const Animation*>(sprite, SpriteAnimations) != nullptr && Field<const Layer*>(sprite, SpriteLayers) != nullptr;
	}

	static void FollowAll(uint32_t index, uint8_t* sprite)
	{
		Known& known = KnownSprites[index];
		if (!HasLayers(sprite))
		{
			known.Layers.clear();
			return;
		}

		const uint32_t count = Field<uint32_t>(sprite, SpriteLayerCount);
		const Animation* animations = Field<const Animation*>(sprite, SpriteAnimations);
		const Layer* layers = Field<const Layer*>(sprite, SpriteLayers);
		known.Layers.resize(count, {});
		for (uint32_t i = 0; i < count; ++i)
			Follow(index, i, animations[i], layers[i]);
	}

	// Called whenever the game needs the frame of a layer to draw it
	static const Sprites::Frame* __cdecl GetFrame(uint8_t* sprite, uint32_t layerIndex, const Sprites::Frame* const* frames, int32_t number)
	{
		const Sprites::Frame* frame = frames[number];
		if (!IsDrawing || Scene == nullptr)
			return frame;

		const size_t offset = sprite - Field<uint8_t*>(Scene, SceneSprites);
		const uint32_t index = (uint32_t)(offset / SpriteSize);
		if (index >= KnownSprites.size() || offset % SpriteSize != 0 || layerIndex >= KnownSprites[index].Layers.size() || !HasLayers(sprite))
			return frame;

		// The animations that belong to the scene go on while it's drawn
		const Animation* animations = Field<const Animation*>(sprite, SpriteAnimations);
		const Layer* layers = Field<const Layer*>(sprite, SpriteLayers);
		Follow(index, layerIndex, animations[layerIndex], layers[layerIndex]);

		KnownLayer& known = KnownSprites[index].Layers[layerIndex];
		if (known.Frames != frames || known.To != number)
			return frame;

		known.Shown = GetPart(known, PictureTime);
		if (known.Shown == InBetween::Parts)
			return frame;

		const Animation& animation = animations[layerIndex];
		if (known.From < 0 || known.From >= animation.Count || number >= animation.Count)
			return frame;

		const Sprites::Frame* from = frames[known.From];
		if (known.Shown == 0)
			return from;

		uint32_t reference = layerIndex;
		if (HullLayer < KnownSprites[index].Layers.size() && layerIndex != HullLayer && animations[HullLayer].Count == animation.Count)
		{
			Follow(index, HullLayer, animations[HullLayer], layers[HullLayer]);
			const KnownLayer& hull = KnownSprites[index].Layers[HullLayer];
			if (hull.From == known.From && hull.To == known.To && hull.Start == known.Start)
				reference = HullLayer;
		}

		const Sprites::Frame* const* referenceFrames = animations[reference].Frames;
		return InBetween::Get(from, frame, known.Shown, referenceFrames[known.From], referenceFrames[number], referenceFrames, animation.Count, number - known.From);
	}

	// The game only draws what has changed
	static bool AreAnimationsMoving(double time)
	{
		for (const auto& item : Animated)
		{
			const KnownLayer& known = KnownSprites[item.first].Layers.size() > item.second ? KnownSprites[item.first].Layers[item.second] : KnownLayer();
			if (known.From != known.To && known.Shown != GetPart(known, time))
				return true;
		}

		return false;
	}

	static void MarkAnimations(double time)
	{
		size_t kept = 0;
		for (size_t i = 0; i < Animated.size(); ++i)
		{
			const auto item = Animated[i];
			if (item.first >= KnownSprites.size() || item.second >= KnownSprites[item.first].Layers.size() || item.first >= Field<uint32_t>(Scene, SceneSpriteCount))
				continue;

			KnownLayer& known = KnownSprites[item.first].Layers[item.second];
			uint8_t* sprite = GetSprite(item.first);
			if (known.From == known.To || !HasLayers(sprite) || item.second >= Field<uint32_t>(sprite, SpriteLayerCount))
				continue;

			const Animation& animation = Field<const Animation*>(sprite, SpriteAnimations)[item.second];
			const int32_t current = Field<const Layer*>(sprite, SpriteLayers)[item.second].Number;
			const int part = GetPart(known, time);
			if (part != known.Shown && animation.Frames == known.Frames && current >= 0 && known.From >= 0 && current != known.From)
			{
				SetSpriteFrame(sprite, item.second, known.From);
				SetSpriteFrame(sprite, item.second, current);
			}

			if (part == InBetween::Parts)
				known.From = known.To;
			else
				Animated[kept++] = item;
		}

		Animated.resize(kept);
	}

	// Finds out what has moved in the last step
	static void FindMovements()
	{
		Movements.clear();

		if (*ScenePointer == nullptr || *ViewState == 0)
		{
			Forget();
			return;
		}

		if (Scene != *ScenePointer)
		{
			Forget();
			Scene = *ScenePointer;
		}

		const uint32_t count = Field<uint32_t>(Scene, SceneSpriteCount);
		const float pixelsPerUnit = (float)Field<double>(Scene, ScenePixelsPerUnit);
		KnownSprites.resize(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			uint8_t* sprite = GetSprite(i);
			Known& known = KnownSprites[i];
			FollowAll(i, sprite);

			const bool wasThere = known.IsThere;
			known.IsThere = IsPlaced(sprite);
			if (!known.IsThere)
				continue;

			const Position position = Field<Position>(sprite, SpritePosition);
			if (wasThere && !(position == known.Position))
			{
				const float x = position.X - known.Position.X;
				const float y = position.Y - known.Position.Y;
				const float z = position.Z - known.Position.Z;
				if (sqrtf(x * x + y * y + z * z) * pixelsPerUnit < LargestSpriteStep)
					Movements.push_back({ i, known.Position, position, position });
			}

			known.Position = position;
		}
	}

	static void PlaceSprite(Movement& movement, const Position& position)
	{
		if (position == movement.Shown)
			return;

		// Leave it alone when the game has moved or removed it in the meantime
		if (movement.Index >= Field<uint32_t>(Scene, SceneSpriteCount))
			return;

		uint8_t* sprite = GetSprite(movement.Index);
		if (!IsPlaced(sprite) || !(Field<Position>(sprite, SpritePosition) == movement.Shown))
			return;

		SetSpritePosition(Scene, movement.Index, position.X, position.Y, position.Z);
		movement.Shown = position;
	}

	static void PlaceCamera(double x, double y)
	{
		int32_t pixelsX = 0;
		int32_t pixelsY = 0;
		int32_t depth = 0;
		SnapCamera(Scene, &x, &y, &pixelsX, &pixelsY, &depth);
		if (pixelsX != 0 || pixelsY != 0)
			MoveCamera(Scene, x, y);
	}

	// 0: everything is where it was before the last step of the game, 1: everything is where it belongs
	static void Place(double progress)
	{
		if (!IsSceneThere())
			return;

		const float part = (float)progress;
		for (Movement& movement : Movements)
		{
			if (progress >= 1.)
			{
				PlaceSprite(movement, movement.To);
				continue;
			}

			const Position& from = movement.From;
			const Position& to = movement.To;
			PlaceSprite(movement, { from.X + (to.X - from.X) * part, from.Y + (to.Y - from.Y) * part, from.Z + (to.Z - from.Z) * part });
		}

		if (IsCameraMoving)
		{
			if (progress >= 1.)
				PlaceCamera(CameraToX, CameraToY);
			else
				PlaceCamera(CameraFromX + (CameraToX - CameraFromX) * progress, CameraFromY + (CameraToY - CameraFromY) * progress);
		}

		if (progress >= 1.)
		{
			Movements.clear();
			IsCameraMoving = false;
		}
	}

	static bool IsMoving()
	{
		return !Movements.empty() || IsCameraMoving;
	}

	static void StartDrawing(double time)
	{
		PictureTime = time;
		IsDrawing = IsSceneThere();
		if (IsDrawing)
		{
			InBetween::Prepare();
			MarkAnimations(time);
		}
	}

	static double GetProgress(double time)
	{
		const double length = max(*StepLength, 1u);
		return min(max((time - StepStart) / length, 0.), 1.);
	}

	static void Log(char kind, double now, double progress)
	{
		if (LogFile == nullptr)
			return;

		const uint8_t* sprite = Movements.empty() ? nullptr : GetSprite(Movements[0].Index);
		fprintf(LogFile, "%c %.2f %.3f %u %i %.2f step=%u camera=%.3f,%.3f", kind, now, progress, (uint32_t)Movements.size(), IsCameraMoving, LogDrawTime, *StepLength,
			Scene ? Field<double>(Scene, SceneCameraX) : 0., Scene ? Field<double>(Scene, SceneCameraY) : 0.);
		if (sprite)
			fprintf(LogFile, " sprite=%u at %i,%i %.3f,%.3f", Movements[0].Index, *(const int32_t*)(sprite + 0x64), *(const int32_t*)(sprite + 0x68),
				*(const float*)(sprite + SpritePosition), *(const float*)(sprite + SpritePosition + 4));

		const auto& made = InBetween::GetStatistics();
		fprintf(LogFile, " animated=%u turned=%u faded=%u kept=%u cleared=%u time=%.1f size=%uK\n", (uint32_t)Animated.size(), made.Turned, made.Faded, made.Kept, made.Cleared, made.Time, (uint32_t)(made.Size / 1024));
	}

	static const int32_t* GetPointerPosition()
	{
		uint8_t* screen = *ScreenPointer;
		if (screen == nullptr || Field<uint32_t>(screen, ScreenPictureCount) <= MousePointer || Field<uint8_t**>(screen, ScreenPictures) == nullptr)
			return nullptr;

		uint8_t* picture = Field<uint8_t**>(screen, ScreenPictures)[MousePointer];
		return picture ? &Field<int32_t>(picture, PicturePosition) : nullptr;
	}

	// The game looks at the mouse once per step. It can't have moved since then when this is called within the step
	static void FindPointer()
	{
		const int32_t* position = GetPointerPosition();
		IsPointerThere = position != nullptr;
		if (!IsPointerThere)
			return;

		int32_t x = Global::MouseInformation.x;
		int32_t y = Global::MouseInformation.y;
		InterfaceScale::TranslateMouse(&x, &y);
		PointerOffsetX = position[0] - x;
		PointerOffsetY = position[1] - y;
		IsPointerThere = abs(PointerOffsetX) <= LargestPointerOffset && abs(PointerOffsetY) <= LargestPointerOffset;
	}

	static bool MovePointer()
	{
		const int32_t* position = IsPointerThere ? GetPointerPosition() : nullptr;
		if (position == nullptr)
			return false;

		int32_t x = min(max(Global::MouseInformation.x, 0), Global::InternalWidth - 1);
		int32_t y = min(max(Global::MouseInformation.y, 0), Global::InternalHeight - 1);
		const bool isElsewhere = InterfaceScale::TranslateMouse(&x, &y);
		x += PointerOffsetX;
		y += PointerOffsetY;
		if (position[0] == x && position[1] == y && !isElsewhere)
			return false;

		MovePicture(*ScreenPointer, MousePointer, KeepFrame, x, y);
		return true;
	}

	static bool IsShowing()
	{
		return System != nullptr && Field<int32_t>(System, SystemIsShowing) && !Field<int32_t>(System, SystemIsBlocked);
	}

	// Another picture of the same step, the animations don't go on
	static void DrawMoved(char kind, double time)
	{
		if (!IsShowing() || !IsSceneThere())
			return;

		const double start = Now();
		const double progress = GetProgress(time);
		Place(progress);
		StartDrawing(time);

		int32_t& animationTime = Field<int32_t>(Scene, SceneAnimationTime);
		const int32_t originalTime = animationTime;
		animationTime = 0;
		DrawScene(Scene);
		animationTime = originalTime;
		IsDrawing = false;

		Present(*ScreenPointer, 0);

		LogDrawTime = Now() - start;
		Log(kind, start, progress);
	}

	// Replaces the function of the game that shows the picture at the end of a step
	static int __fastcall DrawPictureHook(uint8_t* system)
	{
		System = system;

		FindPointer();
		FindMovements();

		// The step rarely starts when the monitor needs a picture, so this one is drawn for the moment it's going to be shown
		const double start = Now();
		const double time = max(start, NextPicture);
		const double progress = GetProgress(time);
		const bool isShowing = *SkippedPictures <= 1;
		Place(progress);
		StartDrawing(time);
		const int result = DrawPicture(system);
		IsDrawing = false;
		LogDrawTime = Now() - start;
		Log('S', start, progress);

		if (!isShowing && (IsMoving() || AreAnimationsMoving(time)))
			DrawMoved('s', time);

		IsPictureReady = true;

		return result;
	}

	// Returns whether the movement has been postponed
	static bool __fastcall MoveCameraHook(uint8_t* scene, void*, double x, double y)
	{
		if (Scene == scene && !IsCameraMoving)
		{
			int32_t pixelsX = 0;
			int32_t pixelsY = 0;
			int32_t depth = 0;
			SnapCamera(scene, &x, &y, &pixelsX, &pixelsY, &depth);
			if (abs(pixelsX) <= LargestCameraStep && abs(pixelsY) <= LargestCameraStep)
			{
				CameraFromX = Field<double>(scene, SceneCameraX);
				CameraFromY = Field<double>(scene, SceneCameraY);
				CameraToX = x;
				CameraToY = y;
				IsCameraMoving = true;

				// The game reads the position back from the scene
				CameraPosition[0] = (float)x;
				CameraPosition[1] = (float)y;
				return true;
			}
		}

		IsCameraMoving = false;
		MoveCamera(scene, x, y);
		return false;
	}

	static unsigned long MoveCameraReturnAddress = 0;
	static unsigned long MoveCameraPostponedAddress = 0;

	__declspec(naked) void MoveCameraImplementation()
	{
		// Same registers and stack as for the function of the game
		__asm call MoveCameraHook;
		__asm test al, al;
		__asm jne POSTPONED;
		__asm jmp [MoveCameraReturnAddress];

	POSTPONED:
		__asm jmp [MoveCameraPostponedAddress];
	}

	constexpr unsigned long DrawFrameDetourSize = 9;
	constexpr unsigned long MeasureFrameDetourSize = 7;
	static unsigned long DrawFrameReturnAddress = 0;
	static unsigned long MeasureFrameReturnAddress = 0;

	__declspec(naked) void DrawFrameImplementation()
	{
		__asm movsx ecx, word ptr [ecx]; // Original code
		__asm push ecx; // Number
		__asm push edx; // Frames
		__asm push dword ptr [ebp - 0x48]; // Layer
		__asm push ebx; // Sprite
		__asm call GetFrame;
		__asm add esp, 0x10;
		__asm mov ecx, eax;
		__asm mov [ebp - 0x30], ecx; // Original code
		__asm jmp [DrawFrameReturnAddress];
	}

	__declspec(naked) void MeasureFrameImplementation()
	{
		__asm push eax;
		__asm movsx edx, word ptr [edx + ebx * 4]; // Original code
		__asm push edx; // Number
		__asm push ecx; // Frames
		__asm push ebx; // Layer
		__asm push edi; // Sprite
		__asm call GetFrame;
		__asm add esp, 0x10;
		__asm mov ecx, eax;
		__asm pop eax;
		__asm jmp [MeasureFrameReturnAddress];
	}

	bool IsActive()
	{
		return IsEnabled;
	}

	bool Wait()
	{
		const double length = *StepLength;
		const double now = Now();
		const double end = StepStart + length;

		if (now < end)
		{
			if (now >= NextPicture)
			{
				if (IsShowing())
				{
					const bool hasPointerMoved = MovePointer();
					if (!IsPictureReady && IsSceneThere() && (IsMoving() || AreAnimationsMoving(now)))
						DrawMoved('m', now);
					else if (hasPointerMoved)
						Present(*ScreenPointer, 0);
				}

				IsPictureReady = false;
				SetEvent(Global::RenderEvent);
				NextPicture = max(NextPicture + PicturePeriod, now + PicturePeriod / 2);
				return false;
			}

			const double wait = min(end, NextPicture) - now;
			if (wait >= 1.)
				Sleep((DWORD)wait);
			else
				Sleep(0);

			return false;
		}

		// The game only works with the real positions
		if (IsMoving())
			Place(1.);

		// Catch up slowly when it's behind, but not with more than a few steps
		StepStart = now - end > length * 5 ? now - length * 2 : end;
		return true;
	}

	static double GetPicturePeriod(int requestedPicturesPerSecond)
	{
		int pictures = requestedPicturesPerSecond;
		if (pictures <= 0)
		{
			DEVMODEW mode = {};
			mode.dmSize = sizeof(mode);
			pictures = EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1 ? (int)mode.dmDisplayFrequency : 60;

			// More than this can't be seen, the positions are whole pixels
			while (pictures > 144)
				pictures /= 2;
		}

		return 1000. / min(max(pictures, 30), 240);
	}
}

SmoothMotionPatch::SmoothMotionPatch()
{
	GetLogger()->Informational("Constructing %s\n", __func__);

	DrawSceneAddress = 0;
	PresentAddress = 0;
	MoveCameraAddress = 0;
	SnapCameraAddress = 0;
	SetSpritePositionAddress = 0;
	SetSpriteFrameAddress = 0;
	MovePictureAddress = 0;
	DrawPictureTableAddress = 0;
	MoveCameraCallAddress = 0;
	MoveCameraDoneAddress = 0;
	DrawFrameDetourAddress = 0;
	MeasureFrameDetourAddress = 0;
	SceneAddress = 0;
	ScreenAddress = 0;
	ViewStateAddress = 0;
	SkippedPicturesAddress = 0;
	CameraPositionAddress = 0;
	StepLengthAddress = 0;
	PicturesPerSecond = 0;
	LogPictures = false;
}

SmoothMotionPatch::~SmoothMotionPatch()
{
	GetLogger()->Informational("Destructing %s\n", __func__);
}

bool SmoothMotionPatch::Validate()
{
	return DrawSceneAddress != 0 && PresentAddress != 0 && MoveCameraAddress != 0 && SnapCameraAddress != 0 && SetSpritePositionAddress != 0 && SetSpriteFrameAddress != 0 && MovePictureAddress != 0
		&& DrawPictureTableAddress != 0 && MoveCameraCallAddress != 0 && MoveCameraDoneAddress != 0
		&& DrawFrameDetourAddress != 0 && MeasureFrameDetourAddress != 0
		&& SceneAddress != 0 && ScreenAddress != 0 && ViewStateAddress != 0 && SkippedPicturesAddress != 0 && CameraPositionAddress != 0 && StepLengthAddress != 0;
}

bool SmoothMotionPatch::Apply()
{
	GetLogger()->Informational("%s\n", __FUNCTION__);

	SmoothMotion::DrawPicture = *(SmoothMotion::DrawPictureFunction*)DrawPictureTableAddress;
	SmoothMotion::DrawScene = (SmoothMotion::DrawSceneFunction)DrawSceneAddress;
	SmoothMotion::Present = (SmoothMotion::PresentFunction)PresentAddress;
	SmoothMotion::MoveCamera = (SmoothMotion::MoveCameraFunction)MoveCameraAddress;
	SmoothMotion::SnapCamera = (SmoothMotion::SnapCameraFunction)SnapCameraAddress;
	SmoothMotion::SetSpritePosition = (SmoothMotion::SetSpritePositionFunction)SetSpritePositionAddress;
	SmoothMotion::SetSpriteFrame = (SmoothMotion::SetSpriteFrameFunction)SetSpriteFrameAddress;
	SmoothMotion::MovePicture = (SmoothMotion::MovePictureFunction)MovePictureAddress;

	SmoothMotion::ScenePointer = (uint8_t* const*)SceneAddress;
	SmoothMotion::ScreenPointer = (uint8_t* const*)ScreenAddress;
	SmoothMotion::ViewState = (const int32_t*)ViewStateAddress;
	SmoothMotion::SkippedPictures = (const int32_t*)SkippedPicturesAddress;
	SmoothMotion::CameraPosition = (float*)CameraPositionAddress;
	SmoothMotion::StepLength = (const uint32_t*)StepLengthAddress;

	SmoothMotion::PicturePeriod = SmoothMotion::GetPicturePeriod(PicturesPerSecond);
	GetLogger()->Informational("%s %i %s\n", __FUNCTION__, (int)(1000. / SmoothMotion::PicturePeriod + 0.5), "pictures per second");

	if (LogPictures)
		fopen_s(&SmoothMotion::LogFile, "smooth.txt", "w");

	SmoothMotion::MoveCameraReturnAddress = MoveCameraCallAddress + 5;
	SmoothMotion::MoveCameraPostponedAddress = MoveCameraDoneAddress;
	if (!Detour::Create(MoveCameraCallAddress, 5, (unsigned long)SmoothMotion::MoveCameraImplementation))
		return false;

	SmoothMotion::DrawFrameReturnAddress = DrawFrameDetourAddress + SmoothMotion::DrawFrameDetourSize;
	if (!Detour::Create(DrawFrameDetourAddress, SmoothMotion::DrawFrameDetourSize, (unsigned long)SmoothMotion::DrawFrameImplementation))
		return false;

	SmoothMotion::MeasureFrameReturnAddress = MeasureFrameDetourAddress + SmoothMotion::MeasureFrameDetourSize;
	if (!Detour::Create(MeasureFrameDetourAddress, SmoothMotion::MeasureFrameDetourSize, (unsigned long)SmoothMotion::MeasureFrameImplementation))
		return false;

	unsigned long drawPicture = (unsigned long)SmoothMotion::DrawPictureHook;
	if (!MemoryWriter::Write(DrawPictureTableAddress, (unsigned char*)&drawPicture, sizeof(drawPicture)))
		return false;

	SmoothMotion::IsEnabled = true;
	return true;
}
