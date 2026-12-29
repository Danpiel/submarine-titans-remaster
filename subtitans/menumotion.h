#pragma once
#include <cstdint>
#include <vector>

// Finds out how the parts of a picture have moved since the previous one, for the pictures in between.
// It's an optical flow: every place gets the movement that explains the change of its brightness best, and neighbours like to move together.
// The search starts on a tiny version of the picture, so things can move far.
namespace MenuMotion {
	constexpr int32_t Cell = 4; // Pixels, every cell has its own movement

	struct Vector {
		float X = 0.f; // From the previous picture to the current one, in pixels
		float Y = 0.f;
	};

	struct Area {
		int32_t Left, Top, Right, Bottom; // Right and bottom are exclusive

		bool IsEmpty() const { return Left >= Right || Top >= Bottom; }
		bool Touches(const Area& other, int32_t distance) const;
		void Include(const Area& other);
	};

	// A picture with a border, which always has the values next to it
	struct Plane {
		int32_t Width = 0;
		int32_t Height = 0;
		int32_t Stride = 0;
		std::vector<float> Values;

		void Resize(int32_t width, int32_t height);
		void FillBorder();
		float* Row(int32_t y) { return &Values[(size_t)(y + 1) * Stride + 4]; }
		const float* Row(int32_t y) const { return &Values[(size_t)(y + 1) * Stride + 4]; }
	};

	struct Level {
		Plane Before;
		Plane Now;
		Plane Weight; // 0: only things in front of the scene
	};

	// Looks for the movement
	struct Search {
		Plane X; // From now to before, in pixels of the level
		Plane Y;
		Plane Moved;
		Plane Seen; // Share of a pixel that's visible in both pictures
		Plane SlopeX;
		Plane SlopeY;
		Plane Change;
		Plane Trust;
		Plane Bond;

		void Solve(const Level& level);
		void SolveAll(const Level* levels, int32_t count);
	};

	class Field : private Search {
	public:
		void Resize(int32_t width, int32_t height); // Of the picture
		void Clear(); // Also forgets the last step

		// The pictures have no gaps between the rows. What's always the same (isMoving is 0) is something in front of the scene, its brightness doesn't count.
		// Only the cells of the area get new vectors
		void Update(const uint8_t* before, const uint8_t* now, const uint8_t* isMoving, const float* brightness, const Area& area);

		int32_t Width = 0;
		int32_t Height = 0;
		int32_t Columns = 0;
		int32_t Rows = 0;
		std::vector<Vector> Vectors; // Columns * Rows
		bool IsCut = false; // The last area has changed too much for a movement

	private:
		static constexpr int32_t LevelCount = 5;
		static constexpr int32_t PastCount = 8;

		// The last step of an area
		struct Past {
			Area Cells = {};
			Plane X;
			Plane Y;
			uint32_t Time = 0; // 0: unused
		};

		Past* FindPast(const Area& cells);
		void MakeFirstLevel(const uint8_t* before, const uint8_t* now, const uint8_t* isMoving, const float* brightness, const Area& cells);
		static void MakeNextLevel(const Level& from, Level* to);
		static void Shrink(const Plane& from, int32_t width, int32_t height, Plane* to);
		void TakeBetter(const Level& level);
		void Smooth(const Level& level);
		void DropUseless(const Level& level);

		Level Levels[LevelCount];
		Search Other;
		Past Pasts[PastCount]; // Several things move in a menu, each at its own pace
		Past* Last = nullptr; // Of the current area
		uint32_t Time = 0;
		Plane Kept; // Where the last step has been used because there's no other way to tell the movement
		float Roughest = 0.f; // For tests
	};
}
