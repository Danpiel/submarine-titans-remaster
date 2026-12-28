#pragma once
#include "spriteframe.h"

// Makes the pictures the animations of the game don't have: the ones in between two frames.
// Things that turn are really turned, everything else fades from one frame to the next.
namespace InBetween {
	constexpr int Parts = 4; // Between two frames, so there are 3 new pictures

	// Call this before a picture is drawn, frames from the previous one aren't valid anymore
	void Prepare();

	// Part is 1 to 3. The two reference frames decide how the others change (the hull of a boat for its team colors) and
	// belong to an animation, which knows the center. The result can be one of the two frames
	const Sprites::Frame* Get(const Sprites::Frame* from, const Sprites::Frame* to, int part,
		const Sprites::Frame* referenceFrom, const Sprites::Frame* referenceTo, const Sprites::Frame* const* animation, int32_t count, int32_t change);

	// The high resolution version of a frame made here, if there's one
	const Sprites::Picture* Find(const Sprites::Frame* frame, bool* isMadeHere);

	void Clear();

	struct Statistics {
		uint32_t Turned;
		uint32_t Faded;
		uint32_t Kept; // Too different
		uint32_t Cleared;
		double Time; // Milliseconds
		size_t Size;
	};
	const Statistics& GetStatistics();
}
