#pragma once
#include "menumotion.h"
#include <cstdint>
#include <vector>

// The plankton in the water of the menus: dots of a few pixels that move much farther with every picture than they are large, all of them in
// their own way. The movement of a whole cell can't show that. So the dots are taken out of the pictures and drawn on their paths instead.
namespace MenuDots {
	constexpr uint64_t Background = 0x3926D52982056CFF; // The choice of a campaign, CMPGN_BKG

	struct Dot {
		float X; // In pixels of the picture
		float Y;
		float Strength; // Of its middle, in brightness
		uint8_t Color; // Of its middle
		bool IsClear; // Nothing but water around it
		bool IsDark; // Around it
	};

	// What a dot does between two pictures. One that comes or goes has no strength at first or at last
	struct Path {
		Dot First;
		Dot Last;
	};

	bool IsInside(const Dot& dot, const MenuMotion::Area& area);

	// The small bright dots of an area, with nothing but water around them
	void Find(const uint8_t* pixels, const uint8_t* isMoving, const float* brightness, int32_t width, int32_t height, const MenuMotion::Area& area, std::vector<Dot>* dots);

	class Tracker {
	public:
		void Clear();
		void Forget(const MenuMotion::Area& area); // Something else is there now

		// With every picture of an animation, after the field has found the movement of everything larger
		void Update(const uint8_t* before, const uint8_t* now, const uint8_t* isMoving, const float* brightness, const MenuMotion::Field& field, const MenuMotion::Area& area);

		std::vector<Path> Paths; // From the picture before to this one, in the last area

	private:
		struct Known {
			MenuDots::Dot Dot;
			float SpeedX = 0.f; // Its last step
			float SpeedY = 0.f;
			bool HasSpeed = false;
		};

		std::vector<Known> All; // Of the last picture
	};
}
