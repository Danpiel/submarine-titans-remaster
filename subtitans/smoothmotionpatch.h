#pragma once
#include "patch.h"

// The game moves everything in steps, 25 times per second, and shows every step once.
// This shows the movement in between the steps: the pictures of a step move from the previous position to the new
// one while the game waits for its next step. The game itself keeps its speed and never sees positions in between.
// The animations get additional pictures as well, see inbetweenframes.h, and the mouse pointer follows the mouse all the time.
class SmoothMotionPatch : public Patch {
public:
	SmoothMotionPatch();
	virtual ~SmoothMotionPatch();

	bool Validate() override;
	bool Apply() override;

	const wchar_t* ErrorMessage() override { return L"Failed to apply the smooth motion patch"; }

	// Functions of the game
	unsigned long DrawSceneAddress;
	unsigned long PresentAddress;
	unsigned long MoveCameraAddress;
	unsigned long SnapCameraAddress;
	unsigned long SetSpritePositionAddress;
	unsigned long SetSpriteFrameAddress;
	unsigned long MovePictureAddress;

	// Places to change
	unsigned long DrawPictureTableAddress; // Entry of the virtual function table
	unsigned long MoveCameraCallAddress;
	unsigned long MoveCameraDoneAddress; // After the game has read the position of the camera back
	unsigned long DrawFrameDetourAddress; // The game takes the frame of a layer to draw it
	unsigned long MeasureFrameDetourAddress; // Same for the area it needs

	// Memory of the game
	unsigned long SceneAddress;
	unsigned long ScreenAddress;
	unsigned long ViewStateAddress;
	unsigned long SkippedPicturesAddress;
	unsigned long CameraPositionAddress;
	unsigned long StepLengthAddress;

	int PicturesPerSecond; // 0: as many as the monitor shows
	bool LogPictures;
};

namespace SmoothMotion {
	bool IsActive();

	// In milliseconds. 0: as many pictures as the monitor shows
	double GetPicturePeriod(int requestedPicturesPerSecond);

	// Called by the main loop when there are no window messages left. Returns true when it's time for the next step of the game,
	// otherwise the main loop has to look for window messages and call it again
	bool Wait();
}
