#pragma once
#include "menubackground.h"
#include <cstdint>
#include <vector>

// Shows the menus with pictures between two steps of their animations and with sides on a wide screen. Render thread only.
// The picture of the game stays on top as it is: only where it shows nothing but the background, the background is replaced by its own version.
class MenuRenderer {
public:
	bool Create(); // Needs the context
	void Destroy();

	// Call this with every new picture of the game, the lock of the primary surface isn't needed. A picture without pixels isn't a menu
	// The states and the high resolution pixels are the ones of HdFrame, nullptr if there are none
	void SetPicture(const uint8_t* pixels, int32_t stride, const uint16_t* states, const uint8_t* hdPixels);

	bool IsShown() const { return IsMatching; }
	bool IsMoving() const; // It changes without a new picture of the game

	struct Screen {
		int32_t Width;
		int32_t Height;
		int32_t Padding; // To the left and the right of the picture of the game

		bool operator==(const Screen& other) const { return Width == other.Width && Height == other.Height && Padding == other.Padding; }
	};

	// Draws the whole screen. The program for the picture of the game has to be in use and ready to draw it
	void Draw(const Screen& screen, const uint8_t* palette, bool isPictureNew, uint32_t pictureProgram);

private:
	// What's drawn in the size of the screen, without the sides
	struct Canvas {
		uint32_t Texture = 0;
		uint32_t Frame = 0;
	};

	void Resize(const Screen& screen);
	void Upload(const MenuMotion::Area& area, const MenuBackground::State& state);
	void DrawBackground(const MenuMotion::Area& area, uint32_t pictureProgram);
	void Copy(const Canvas& from, const Canvas& to, const MenuMotion::Area& area) const;
	void Begin(const MenuBackground::Step& step);
	void ForgetDots(const MenuMotion::Area& area);
	void EraseDots();
	void DrawDots(const Screen& screen, const uint8_t* palette, double time, float extent, const float* sources);
	void SetSides(uint32_t program, const Screen& screen, float extent, const float* sources) const;
	void ForgetSteps();
	struct Shown { // The picture of the game and the background behind it
		const uint8_t* Pixels;
		int32_t Stride;
		const uint16_t* States;
		const uint8_t* HdPixels;
		const MenuBackground::State& State;
	};

	void FindKinds(const Shown& shown);
	void MarkArea(const Shown& shown, const MenuBackground::Glass& glass, std::vector<uint8_t>* mask);
	void MarkGuessed(const Shown& shown, size_t index, std::vector<uint8_t>* mask);
	void GuessTable(const Shown& shown, const std::vector<uint8_t>& mask);
	void UpdateGlassColors(const uint8_t* palette, const MenuBackground::State& state);
	RECT GetPlace(const MenuMotion::Area& area) const; // On a canvas

	uint32_t Program = 0;
	uint32_t EraseProgram = 0;
	uint32_t DotProgram = 0;
	uint32_t VertexArray = 0;
	uint32_t VertexBuffer = 0;
	uint32_t PixelsTexture = 0;
	uint32_t HdPixelsTexture = 0;
	uint32_t StatesTexture = 0;
	uint32_t VectorsTexture = 0;
	uint32_t TimesTexture = 0;
	uint32_t MovingTexture = 0;
	uint32_t KindsTexture = 0;
	uint32_t GlassTexture = 0;
	uint32_t CoveredTexture = 0;
	Canvas Picture; // The game
	Canvas Latest; // Background: as the game has it, nothing shows it yet
	Canvas Now; // At the end of the step
	Canvas Before; // At the start of the step
	Screen CurrentScreen = {};

	uint32_t Generation = 0; // Of the background in the textures
	bool HasHd = false;
	bool HasBlockPixels = false; // The picture of the game
	bool IsMatching = false;
	bool HasToLoad = false;
	MenuBackground::SideView Sides;
	std::vector<uint8_t> Edges; // Of the last picture that was a menu
	std::vector<uint8_t> Colors;

	// The windows of the game that the background can be seen through
	static constexpr int32_t MostTables = 8;
	struct GlassTable {
		uint8_t Colors[256];
		bool IsKnown[256];
		bool IsGuessed; // From the picture: the game doesn't draw every window with the function for it
	};
	std::vector<uint8_t> Kinds; // For every pixel of the picture, see the shader
	std::vector<uint16_t> Covered; // See MenuBackground::State
	std::vector<GlassTable> GlassTables;
	bool HasNewKinds = false;
	bool HasNewTables = false;
	bool HasGlassColors = false; // The matrices belong to the tables
	float GlassMatrices[MostTables * 9] = {}; // Red, green, blue for the red, green, blue of the background
	float GlassLights[MostTables * 3] = {}; // Added to it

	struct MovingDot {
		MenuDots::Path Path;
		double Start;
		double Period;
	};

	std::vector<MovingDot> Dots; // They aren't on the canvases Now and Before
	std::vector<MenuBackground::Step> Waiting;
	std::vector<float> Times; // Start and speed of every cell
	double Origin = 0.; // Of the times
	double End = 0.; // Of the last step
};
