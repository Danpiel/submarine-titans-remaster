#include "subtitans.h"
#include "hdlayer.h"
#include "menurenderer.h"

#include "glew/include/GL/glew.h"

#include <algorithm>
#include <emmintrin.h>
#include <string>

using MenuMotion::Area;
using MenuBackground::Step;

uint32_t CreateShader(const char* fragmentShader); // openglrenderer.cpp

constexpr int32_t Columns = MenuBackground::Width / MenuMotion::Cell;
constexpr int32_t Rows = MenuBackground::Height / MenuMotion::Cell;
constexpr int32_t EdgeWidth = 24;
constexpr uint8_t PlainKind = 255;
constexpr uint8_t InnerEdge = 64; // Added to the number of a window or 0: something of the game next to the background, a high resolution block can have some of both
constexpr uint8_t InnerKnown = 80; // The same, and it is known which pixels of the block belong to the game
constexpr uint8_t InnerSolid = 96; // The same, but there's nothing of the background in it
constexpr uint8_t OuterEdge = 128; // The background next to something of the game
constexpr int32_t SourceCount = 129; // See the shaders
constexpr uint32_t BlockSize = 16; // High resolution pixels

// The first units belong to the picture of the game
enum Unit : int32_t {
	PixelsUnit = 7,
	HdPixelsUnit,
	StatesUnit,
	PictureUnit,
	LatestUnit,
	NowUnit,
	BeforeUnit,
	VectorsUnit,
	TimesUnit,
	MovingUnit,
	KindsUnit,
	GlassUnit,
	CoveredUnit
};

// Every shader starts with it: where the parts of the picture are on the screen
static const char* const placeShader = R"(
#version 330 core
uniform vec2 origin; // Lower left corner of the picture on the screen
uniform vec2 size;
uniform float extent; // Half the width of the screen that is filled, in pixels of the picture
uniform float centerY;
uniform float upwards;
uniform vec2 sources[129]; // Distance from the middle in the picture for even distances on the screen, up to the extent, and the enlargement there
uniform vec2 edges; // Damaged columns left, right
uniform vec4 label; // Left, top, right, bottom of the shadow behind a text, all 0: none

out vec4 renderColor;

const vec2 surfaceSize = vec2(800.f, 600.f);

vec2 toUv(vec2 position)
{
	return vec2(position.x, surfaceSize.y - position.y) / surfaceSize;
}

// The place in the picture that is shown here
vec2 widen(vec2 position)
{
	float middle = surfaceSize.x / 2.f;
	float shown = abs(position.x - middle);
	float index = min(shown / extent, 1.f) * float(sources.length() - 1);
	int first = min(int(index), sources.length() - 2);
	vec2 source = mix(sources[first], sources[first + 1], index - float(first));
	float height = (position.y - centerY) / (1.f + (source.y - 1.f) * upwards);
	return vec2(middle + sign(position.x - middle) * min(source.x, middle - (position.x < middle ? edges.x : edges.y)), centerY + height);
}

float getShadow(vec2 position)
{
	if (label.z <= label.x)
		return 1.f;

	vec2 outside = max(max(label.xy - position, position - label.zw), 0.f);
	return mix(0.45f, 1.f, smoothstep(0.f, 36.f, length(outside)));
}

)";

// A dot disappears from a canvas, the water around it is almost the same
static const char* const eraseShader = R"(
uniform sampler2D latest;
uniform sampler2D moving;
uniform vec2 place;

const float reach = 4.5f;

vec4 getEdge(vec2 position, vec2 along, float far)
{
	vec3 color = vec3(0.f);
	for (int i = -1; i <= 1; ++i)
		color += textureLod(latest, toUv(position + along * float(i)), 0.f).rgb / 3.f;

	bool isInside = all(greaterThanEqual(position, vec2(1.f))) && all(lessThan(position, surfaceSize - 1.f));
	float weight = isInside && textureLod(moving, position / surfaceSize, 0.f).r > 0.99f ? 1.f / (far + 0.25f) : 0.f;
	return vec4(color * weight, weight);
}

void main()
{
	vec2 position = vec2(gl_FragCoord.x, size.y - gl_FragCoord.y) / size * surfaceSize;
	vec2 offset = position - place;
	if (length(offset) > reach)
		discard;

	vec4 sum = getEdge(vec2(place.x - reach, position.y), vec2(0.f, 1.f), offset.x + reach) + getEdge(vec2(place.x + reach, position.y), vec2(0.f, 1.f), reach - offset.x)
		+ getEdge(vec2(position.x, place.y - reach), vec2(1.f, 0.f), offset.y + reach) + getEdge(vec2(position.x, place.y + reach), vec2(1.f, 0.f), reach - offset.y);
	if (sum.a <= 0.f)
		discard;

	float share = (1.f - smoothstep(reach - 1.5f, reach, length(offset))) * smoothstep(0.5f, 1.f, textureLod(moving, position / surfaceSize, 0.f).r);
	renderColor = vec4(sum.rgb / sum.a, share);
}
)";

// A dot between two pictures, on top of the background that is on the screen already
static const char* const dotShader = R"(
uniform sampler2D moving;
uniform usampler2D kinds; // See below
uniform mat3 glassMatrices[8];
uniform vec3 glassLights[8];
uniform vec2 place;
uniform vec4 color;

const float radius = 0.95f;

void main()
{
	vec2 pixel = gl_FragCoord.xy - origin;
	vec2 position = vec2(pixel.x, size.y - pixel.y) / size * surfaceSize;
	bool isOutside = position.x < 0.f || position.x >= surfaceSize.x;
	int kind = isOutside ? 255 : int(texelFetch(kinds, ivec2(position), 0).r);
	if (abs(position.x - surfaceSize.x / 2.f) > extent || kind == 0 || (kind >= 64 && kind < 128))
		discard;

	vec2 source = widen(position);
	vec2 offset = source - place;
	float share = exp(-dot(offset, offset) / (2.f * radius * radius)) * smoothstep(0.4f, 1.f, textureLod(moving, source / surfaceSize, 0.f).r);
	vec3 shown = color.rgb * getShadow(position);
	int number = kind == 255 ? 0 : kind % 16;
	if (number > 0)
		shown = clamp(glassMatrices[number - 1] * shown + glassLights[number - 1], 0.f, 1.f);

	renderColor = vec4(shown, color.a * share);
}
)";

static const char* const menuShader = R"(
uniform sampler2D picture;
uniform sampler2D now;
uniform sampler2D before;
uniform sampler2D vectors; // Movement of a cell, in pixels
uniform sampler2D times; // Start and 1 / length of the step of a cell
uniform sampler2D moving;
uniform usampler2D kinds; // 0: something of the game, 255: the background, otherwise the number of a window that the background can be seen through, 0 for none, and what is added at an edge

// The picture of the game and its background, for the edges
uniform sampler2D palette;
uniform usampler2D pixels;
uniform usampler2D blocks;
uniform usampler2D states;
uniform bool hasBlocks;
uniform usampler2D backPixels;
uniform usampler2D backBlocks;
uniform usampler2D backStates;
uniform bool hasBackBlocks;
uniform usampler2D glassTables; // For every color behind a window the one that is shown, and if it's known
uniform int blockSize;
uniform usampler2D covered; // A bit for every pixel of a block that belongs to the game

uniform mat3 glassMatrices[8]; // What it does with the colors behind it
uniform vec3 glassLights[8];
uniform float time;

const float cellSize = 4.f;

bool isInFront(vec2 position)
{
	return all(greaterThanEqual(position, vec2(0.f))) && all(lessThan(position, surfaceSize)) && texelFetch(moving, ivec2(position), 0).r < 0.5f;
}

// How close something that stands still in front of the scene is, 1 for less than the reach: the smooth scaling mixes the pixels next to each other,
// and the outline isn't exact. And the direction away from it
vec3 getNearness(vec2 position)
{
	const float reach = 2.f; // Pixels
	vec4 moves; // Upper left, upper right, lower left, lower right
	for (int i = 0; i < 4; ++i)
		moves[i] = textureLod(moving, (position + reach * vec2(i % 2 * 2 - 1, i / 2 * 2 - 1)) / surfaceSize, 0.f).r;

	vec2 away = vec2(moves.y + moves.w - moves.x - moves.z, moves.z + moves.w - moves.x - moves.y);
	float far = length(away);
	return vec3(far > 0.01f ? away / far * reach : vec2(0.f), smoothstep(0.02f, 0.24f, 1.f - dot(moves, vec4(0.25f))));
}

// The scene goes on behind what's in front of it, the closest part that can be seen is almost the same
vec2 avoid(vec2 position)
{
	vec3 near = getNearness(position);
	return position + near.xy * near.z;
}

float getLargest(vec3 color)
{
	return max(color.r, max(color.g, color.b));
}

// Where the movement doesn't explain the difference both pictures would be visible at the same time: such a place changes quickly in the middle of the step
vec3 change(vec3 start, vec3 finish, float share)
{
	float width = mix(1.f, 0.01f, smoothstep(0.04f, 0.2f, getLargest(abs(finish - start))));
	return mix(start, finish, clamp((share - 0.5f) / width + 0.5f, 0.f, 1.f));
}

// The background between two steps of the animations
vec3 getBackground(vec2 position)
{
	vec2 step = texelFetch(times, clamp(ivec2(position / cellSize), ivec2(0), textureSize(times, 0) - 1), 0).rg;
	float part = clamp((time - step.x) * step.y, 0.f, 1.f);
	vec3 end = textureLod(now, toUv(position), 0.f).rgb;
	if (part >= 1.f)
		return end;

	vec3 start = textureLod(before, toUv(position), 0.f).rgb;
	vec3 still = change(start, end, part);
	if (isInFront(position))
		return still;

	// The part of the scene that is at this position now: it was at first and will be at last
	vec2 movement = vec2(0.f);
	for (int i = 0; i < 3; ++i)
		movement = textureLod(vectors, (position + movement * (1.f - part)) / surfaceSize, 0.f).rg;

	vec2 first = avoid(position - movement * part);
	vec2 last = avoid(position + movement * (1.f - part));
	float startShare = (1.f - part) * (1.f - getNearness(first).z);
	float endShare = part * (1.f - getNearness(last).z);
	float seen = startShare + endShare;
	vec3 moved = still;
	if (seen > 0.f)
		moved = change(textureLod(before, toUv(first), 0.f).rgb, textureLod(now, toUv(last), 0.f).rgb, endShare / seen);

	// The edge of something in front is finer than the pixels: what doesn't change there belongs to it. Where both places are hidden there's nothing else to show
	float stays = getNearness(position).z * (1.f - smoothstep(0.03f, 0.1f, getLargest(abs(end - start))));
	return mix(still, moved, min(1.f - stays, smoothstep(0.f, 0.1f, seen)));
}

vec3 seeThrough(int number, vec3 color)
{
	return number > 0 ? clamp(glassMatrices[number - 1] * color + glassLights[number - 1], 0.f, 1.f) : color;
}

vec3 getPaletteColor(uint index)
{
	return texelFetch(palette, ivec2(index, 0), 0).rgb;
}

int getNumber(int kind)
{
	return kind == 255 ? 0 : kind % 16;
}

bool isGames(int kind)
{
	return kind == 0 || (kind >= 64 && kind < 128);
}

// The color that a window shows for a color of the background
vec3 getGlassColor(int number, uint index)
{
	vec3 color = getPaletteColor(index);
	if (number == 0)
		return color;

	uvec2 glass = texelFetch(glassTables, ivec2(index, number - 1), 0).rg;
	return glass.g != 0u ? getPaletteColor(glass.r) : seeThrough(number, color);
}

// If a high resolution pixel in a block of the game shows the background
bool isBackground(uint index, ivec2 texel, ivec2 place, int kind)
{
	if (kind == 0 || (kind >= 96 && kind < 128))
		return false;

	if (kind >= 128)
		return true;

	if (kind >= 80)
	{
		ivec2 rest = texel % blockSize;
		return ((texelFetch(covered, place, 0).r >> uint(rest.y * blockSize + rest.x)) & 1u) == 0u;
	}

	bool isBlock = hasBackBlocks && (texelFetch(backStates, place, 0).r & 3u) == 1u;
	uint behind = isBlock ? texelFetch(backBlocks, texel, 0).r : texelFetch(backPixels, place, 0).r;
	bool isSame = index == behind;
	int number = getNumber(kind);
	if (!isSame && number > 0)
	{
		uvec2 glass = texelFetch(glassTables, ivec2(behind, number - 1), 0).rg;
		isSame = glass.g != 0u ? index == glass.r : distance(getPaletteColor(index), getGlassColor(number, behind)) < 0.08f;
	}

	return isSame;
}

// The smooth scaling has mixed something of the game with the background. How much of it is known from the color it has without that
vec3 exchange(ivec2 place, vec3 color, vec3 behind, vec3 background, bool isInside)
{
	vec3 change = color - behind;
	vec3 game = color;
	float share = isInside ? 1.f : 0.f;
	float smallest = 1000.f;
	for (int i = 0; i < 9; ++i)
	{
		ivec2 other = place + ivec2(i % 3 - 1, i / 3 - 1);
		if (any(lessThan(other, ivec2(0))) || any(greaterThanEqual(other, ivec2(surfaceSize))) || !isGames(int(texelFetch(kinds, other, 0).r)))
			continue;

		vec3 full = getPaletteColor(texelFetch(pixels, other, 0).r) - behind;
		float length2 = dot(full, full);
		if (length2 < 0.004f)
			continue;

		float part = clamp(dot(change, full) / length2, 0.f, 1.f);
		float error = distance(change, full * part);
		if (error < smallest)
		{
			smallest = error;
			share = part;
			game = color + full * (1.f - part);
		}
	}

	// A little of it is only the pattern of the background
	return mix(background, game, isInside ? share : max(share - 0.2f, 0.f) / 0.8f);
}

// The window next to something of the game that is the closest one
int getClosestNumber(vec2 position, int kind)
{
	int number = getNumber(kind);
	float smallest = 1000.f;
	for (int i = 0; i < 9 && isGames(kind); ++i)
	{
		ivec2 other = ivec2(position) + ivec2(i % 3 - 1, i / 3 - 1);
		int otherKind = int(texelFetch(kinds, clamp(other, ivec2(0), ivec2(surfaceSize) - 1), 0).r);
		float far = distance(position, vec2(other) + 0.5f);
		if (!isGames(otherKind) && far < smallest)
		{
			smallest = far;
			number = getNumber(otherKind);
		}
	}

	return number;
}

// A pixel of the screen at the edge of something of the game covers some of it and some of the background, which gets exchanged here
vec3 mixEdge(ivec2 pixel, vec2 position, int kind, vec3 background)
{
	ivec2 place = ivec2(position);
	float scale = hasBlocks ? float(blockSize) : 1.f;
	vec2 center = position * scale;
	vec2 radius = max(surfaceSize / size * scale, 1.f) * 0.5f - 0.001f;
	vec2 start = center - radius;
	vec2 end = center + radius;
	ivec2 first = ivec2(floor(start));
	ivec2 last = min(ivec2(floor(end)), first + 8);
	vec3 sum = vec3(0.f); // Of the blocks, as it should be
	vec3 old = vec3(0.f); // And as the game has them
	float total = 0.f;
	float rest = 0.f; // Without blocks
	for (int y = first.y; y <= last.y; ++y)
	{
		float height = min(end.y, float(y + 1)) - max(start.y, float(y));
		for (int x = first.x; x <= last.x; ++x)
		{
			float weight = height * (min(end.x, float(x + 1)) - max(start.x, float(x)));
			total += weight;
			ivec2 texel = clamp(ivec2(x, y), ivec2(0), ivec2(surfaceSize * scale) - 1);
			ivec2 other = texel / int(scale);
			if (!hasBlocks || (texelFetch(states, other, 0).r & 3u) != 1u)
			{
				rest += weight;
				continue;
			}

			uint index = texelFetch(blocks, texel, 0).r;
			int otherKind = int(texelFetch(kinds, other, 0).r);
			vec3 color = getPaletteColor(index);
			old += color * weight;
			sum += (isBackground(index, texel, other, otherKind) ? seeThrough(getNumber(otherKind), background) : color) * weight;
		}
	}

	if (rest > 0.001f)
	{
		vec3 mixed = texelFetch(picture, pixel, 0).rgb * total - old;
		int number = getClosestNumber(position, kind);
		vec3 behind = getGlassColor(number, texelFetch(backPixels, place, 0).r);
		sum += exchange(place, clamp(mixed / rest, 0.f, 1.f), behind, seeThrough(number, background), isGames(kind)) * rest;
	}

	return clamp(sum / total, 0.f, 1.f);
}

void main()
{
	vec2 pixel = gl_FragCoord.xy - origin;
	vec2 position = vec2(pixel.x, size.y - pixel.y) / size * surfaceSize;
	bool isOutside = position.x < 0.f || position.x >= surfaceSize.x;
	int kind = isOutside ? 255 : int(texelFetch(kinds, ivec2(position), 0).r);
	vec3 color;
	if (abs(position.x - surfaceSize.x / 2.f) > extent)
		color = vec3(0.f);
	else if (kind == 0)
		color = texelFetch(picture, ivec2(pixel), 0).rgb;
	else
		color = getBackground(widen(position)) * getShadow(position);

	if (kind > 0 && kind < 255)
	{
		if (kind >= 64)
			color = mixEdge(ivec2(pixel), position, kind, color);
		else
			color = seeThrough(kind, color);
	}

	renderColor = vec4(color, 1.f);
}
)";

static uint32_t CreateTexture(int32_t unit, int32_t filter)
{
	uint32_t texture = 0;
	glGenTextures(1, &texture);
	glActiveTexture(GL_TEXTURE0 + unit);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return texture;
}

bool MenuRenderer::Create()
{
	constexpr float Square[] = {
		// Positions
		-1.f, -1.f, 0.f,
		-1.f,  1.f, 0.f,
		 1.f,  1.f, 0.f,
		 1.f, -1.f, 0.f,
		// UV
		0.f, 1.f,
		0.f, 0.f,
		1.f, 0.f,
		1.f, 1.f
	};

	int32_t program = 0;
	int32_t vertexArray = 0;
	int32_t buffer = 0;
	glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);

	Program = CreateShader((std::string(placeShader) + menuShader).c_str());
	EraseProgram = CreateShader((std::string(placeShader) + eraseShader).c_str());
	DotProgram = CreateShader((std::string(placeShader) + dotShader).c_str());
	if (Program == 0 || EraseProgram == 0 || DotProgram == 0)
		return false;

	glUseProgram(EraseProgram);
	glUniform1i(glGetUniformLocation(EraseProgram, "latest"), LatestUnit);
	glUniform1i(glGetUniformLocation(EraseProgram, "moving"), MovingUnit);
	glUseProgram(DotProgram);
	glUniform1i(glGetUniformLocation(DotProgram, "moving"), MovingUnit);
	glUniform1i(glGetUniformLocation(DotProgram, "kinds"), KindsUnit);

	glUseProgram(Program);
	const std::pair<const char*, int32_t> samplers[] = { { "picture", PictureUnit }, { "now", NowUnit }, { "before", BeforeUnit }, { "vectors", VectorsUnit }, { "times", TimesUnit }, { "moving", MovingUnit }, { "kinds", KindsUnit },
		{ "pixels", 0 }, { "palette", 1 }, { "blocks", 2 }, { "states", 3 }, { "backPixels", PixelsUnit }, { "backBlocks", HdPixelsUnit }, { "backStates", StatesUnit }, { "glassTables", GlassUnit }, { "covered", CoveredUnit } };
	for (const auto& sampler : samplers)
		glUniform1i(glGetUniformLocation(Program, sampler.first), sampler.second);

	glGenVertexArrays(1, &VertexArray);
	glBindVertexArray(VertexArray);
	glGenBuffers(1, &VertexBuffer);
	glBindBuffer(GL_ARRAY_BUFFER, VertexBuffer);
	glBufferData(GL_ARRAY_BUFFER, sizeof(Square), Square, GL_STATIC_DRAW);
	glEnableVertexAttribArray(0);
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, (void*)(12 * sizeof(float)));

	PixelsTexture = CreateTexture(PixelsUnit, GL_NEAREST);
	HdPixelsTexture = CreateTexture(HdPixelsUnit, GL_NEAREST);
	StatesTexture = CreateTexture(StatesUnit, GL_NEAREST);
	VectorsTexture = CreateTexture(VectorsUnit, GL_LINEAR);
	TimesTexture = CreateTexture(TimesUnit, GL_NEAREST);
	MovingTexture = CreateTexture(MovingUnit, GL_LINEAR);
	KindsTexture = CreateTexture(KindsUnit, GL_NEAREST);
	GlassTexture = CreateTexture(GlassUnit, GL_NEAREST);
	CoveredTexture = CreateTexture(CoveredUnit, GL_NEAREST);
	Kinds.assign((size_t)MenuBackground::Width * MenuBackground::Height, 0);
	HasNewKinds = true;
	Times.assign((size_t)Columns * Rows * 2, 0.f);

	glUseProgram(program);
	glBindVertexArray(vertexArray);
	glBindBuffer(GL_ARRAY_BUFFER, buffer);
	return true;
}

void MenuRenderer::Destroy()
{
	for (Canvas* canvas : { &Picture, &Latest, &Now, &Before })
	{
		glDeleteFramebuffers(1, &canvas->Frame);
		glDeleteTextures(1, &canvas->Texture);
		*canvas = Canvas();
	}

	for (uint32_t* texture : { &PixelsTexture, &HdPixelsTexture, &StatesTexture, &VectorsTexture, &TimesTexture, &MovingTexture, &KindsTexture, &GlassTexture, &CoveredTexture })
	{
		glDeleteTextures(1, texture);
		*texture = 0;
	}

	glDeleteBuffers(1, &VertexBuffer);
	glDeleteVertexArrays(1, &VertexArray);
	for (uint32_t* program : { &Program, &EraseProgram, &DotProgram })
	{
		glDeleteProgram(*program);
		*program = 0;
	}
}

// If two pictures have the same content on the left and the right, where no button is
static bool HasSameEdges(const uint8_t* picture, int32_t pictureStride, const uint8_t* other, int32_t otherStride, int32_t otherWidth)
{
	int32_t count = 0;
	int32_t total = 0;
	for (int32_t y = 0; y < MenuBackground::Height; y += 2)
	{
		const uint8_t* row = picture + (size_t)y * pictureStride;
		const uint8_t* otherRow = other + (size_t)y * otherStride;
		for (int32_t x = 0; x < EdgeWidth; ++x)
		{
			count += row[x] == otherRow[x];
			count += row[MenuBackground::Width - 1 - x] == otherRow[otherWidth - 1 - x];
			total += 2;
		}
	}

	// An animation can be one step ahead
	return count * 3 > total;
}

// The first high resolution pixel that belongs to a pixel
static size_t GetBlock(size_t position)
{
	return (position / MenuBackground::Width * HdLayer::Scale * MenuBackground::Width + position % MenuBackground::Width) * HdLayer::Scale;
}

template<class Shown>
static bool HasBlocks(const Shown& shown, const std::vector<uint16_t>& states, size_t position)
{
	return shown.States != nullptr && shown.State.HasHd && shown.States[position] == 1 && states[position] == 1;
}

// Calls it with the pixel behind and the one in front, until it returns false
template<class Shown, class Function>
static bool ForBlock(const Shown& shown, const std::vector<uint8_t>& background, size_t position, Function function)
{
	const int32_t scale = HdLayer::Scale;
	size_t offset = GetBlock(position);
	for (int32_t y = 0; y < scale; ++y, offset += (size_t)MenuBackground::Width * scale)
	{
		for (int32_t x = 0; x < scale; ++x)
		{
			if (!function(background[offset + x], shown.HdPixels[offset + x]))
				return false;
		}
	}

	return true;
}

static bool HasSameRow(const uint8_t* row, const uint8_t* other, int32_t scale)
{
	return scale == 4 ? *(const uint32_t*)row == *(const uint32_t*)other : *(const uint16_t*)row == *(const uint16_t*)other;
}

// If a pixel shows nothing but the background. The background can be one step ahead of the picture
template<class Shown>
static bool IsPlain(const Shown& shown, size_t position, uint8_t pixel)
{
	const auto isSame = [&](const std::vector<uint8_t>& pixels, const std::vector<uint16_t>& states, const std::vector<uint8_t>& hdPixels)
	{
		if (pixel != pixels[position])
			return false;

		if (shown.States == nullptr || !shown.State.HasHd)
			return true;

		if (shown.States[position] != 1 || states[position] != 1)
			return shown.States[position] == states[position];

		const int32_t scale = HdLayer::Scale;
		size_t offset = GetBlock(position);
		for (int32_t y = 0; y < scale; ++y, offset += (size_t)MenuBackground::Width * scale)
		{
			if (!HasSameRow(shown.HdPixels + offset, &hdPixels[offset], scale))
				return false;
		}

		return true;
	};

	return isSame(shown.State.Pixels, shown.State.States, shown.State.HdPixels) || isSame(shown.State.OlderPixels, shown.State.OlderStates, shown.State.OlderHdPixels);
}

// A window of glass changes every color of the background in the same way, the pixels that have this color belong to it.
// The edge of a letter can be in a pixel that has the color of the glass itself
template<class Shown, class Function>
static bool IsGlass(const Shown& shown, const uint8_t* table, const bool* isKnown, Function isNear, size_t position, uint8_t pixel)
{
	const auto isSame = [&](const std::vector<uint8_t>& pixels, const std::vector<uint16_t>& states, const std::vector<uint8_t>& hdPixels)
	{
		const uint8_t behind = pixels[position];
		if (isKnown[behind] ? pixel != table[behind] : !isNear(behind, pixel))
			return false;

		if (shown.States == nullptr || !shown.State.HasHd || shown.States[position] != 1)
			return true;

		return states[position] == 1 && ForBlock(shown, hdPixels, position, [&](uint8_t from, uint8_t to) { return !isKnown[from] || table[from] == to; });
	};

	return isSame(shown.State.Pixels, shown.State.States, shown.State.HdPixels) || isSame(shown.State.OlderPixels, shown.State.OlderStates, shown.State.OlderHdPixels);
}

// Which colors are in front of which color. Every pixel counts the same, with a block or without
template<class Shown>
static void CountColors(const Shown& shown, size_t position, uint8_t pixel, uint32_t counts[256][256])
{
	if (HasBlocks(shown, shown.State.States, position))
		ForBlock(shown, shown.State.HdPixels, position, [&](uint8_t from, uint8_t to) { ++counts[from][to]; return true; });
	else
		counts[shown.State.Pixels[position]][pixel] += BlockSize;
}

// A window the game has told about
void MenuRenderer::MarkArea(const Shown& shown, const MenuBackground::Glass& glass, std::vector<uint8_t>* mask)
{
	const Area& area = glass.Area;
	int32_t glassCount = 0;
	int32_t plainCount = 0;
	for (int32_t y = area.Top; y < area.Bottom; y += 2)
	{
		const uint8_t* row = shown.Pixels + (size_t)y * shown.Stride;
		const size_t position = (size_t)y * MenuBackground::Width;
		for (int32_t x = area.Left; x < area.Right; ++x)
		{
			const uint8_t latest = shown.State.Pixels[position + x];
			const uint8_t older = shown.State.OlderPixels[position + x];
			const bool isPlain = row[x] == latest || row[x] == older;
			const bool isGlass = row[x] == glass.Table[latest] || row[x] == glass.Table[older];
			glassCount += isGlass && !isPlain;
			plainCount += isPlain && !isGlass;
		}
	}

	// It isn't there anymore
	if (glassCount <= plainCount)
		return;

	auto table = std::find_if(GlassTables.begin(), GlassTables.end(), [&](const GlassTable& item) { return !item.IsGuessed && memcmp(item.Colors, glass.Table, sizeof(item.Colors)) == 0; });
	if (table == GlassTables.end())
	{
		if (GlassTables.size() >= MostTables)
			return;

		GlassTables.emplace_back();
		table = GlassTables.end() - 1;
		memcpy(table->Colors, glass.Table, sizeof(table->Colors));
		std::fill_n(table->IsKnown, 256, true);
		table->IsGuessed = false;
		HasNewTables = true;
	}

	const uint8_t number = (uint8_t)(table - GlassTables.begin() + 1);
	for (int32_t y = area.Top; y < area.Bottom; ++y)
	{
		const uint8_t* row = shown.Pixels + (size_t)y * shown.Stride;
		for (int32_t x = area.Left; x < area.Right; ++x)
		{
			const size_t position = (size_t)y * MenuBackground::Width + x;
			if (IsGlass(shown, table->Colors, table->IsKnown, [](uint8_t, uint8_t) { return false; }, position, row[x]))
				(*mask)[position] = number;
			else if ((*mask)[position] == PlainKind && shown.State.Drawn[position] == MenuBackground::Shaded)
				(*mask)[position] = 0; // A text in front of the window that happens to have the same color
		}
	}
}

// Nobody knows where the windows with this table are: they are where nearly everything fits to it
void MenuRenderer::MarkGuessed(const Shown& shown, size_t index, std::vector<uint8_t>* mask)
{
	constexpr int32_t Tile = 8;
	constexpr int32_t TileColumns = MenuBackground::Width / Tile;
	constexpr int32_t TileRows = MenuBackground::Height / Tile;
	constexpr int32_t EnoughPixels = Tile * Tile / 3;

	enum Kind : uint8_t { Unknown, Plain, Glass, Border };

	GlassTable& table = GlassTables[index];
	const uint8_t number = (uint8_t)(index + 1);

	// Colors that are rare in the background
	const auto isNear = [&](uint8_t from, uint8_t to)
	{
		constexpr float Tolerance = 0.06f;
		if (!HasGlassColors || Colors.empty())
			return false;

		const uint8_t* behind = &Colors[from * 4]; // Blue, green, red
		const uint8_t* front = &Colors[to * 4];
		for (int32_t i = 0; i < 3; ++i)
		{
			const float* matrix = GlassMatrices + index * 9 + i;
			const float expected = (matrix[0] * behind[2] + matrix[3] * behind[1] + matrix[6] * behind[0]) / 255.f + GlassLights[index * 3 + i];
			if (std::abs((std::min)((std::max)(expected, 0.f), 1.f) - front[2 - i] / 255.f) > Tolerance)
				return false;
		}

		return true;
	};

	static std::vector<uint8_t> marks; // 1: only fits to the glass, 2: fits to both
	static std::vector<uint8_t> kinds;
	marks.assign(mask->size(), 0);
	kinds.assign((size_t)TileColumns * TileRows, Unknown);
	for (int32_t tileY = 0; tileY < TileRows; ++tileY)
	{
		for (int32_t tileX = 0; tileX < TileColumns; ++tileX)
		{
			int32_t glassCount = 0;
			int32_t plainCount = 0;
			int32_t bothCount = 0;
			for (int32_t y = tileY * Tile; y < (tileY + 1) * Tile; ++y)
			{
				const uint8_t* row = shown.Pixels + (size_t)y * shown.Stride;
				for (int32_t x = tileX * Tile; x < (tileX + 1) * Tile; ++x)
				{
					const size_t position = (size_t)y * MenuBackground::Width + x;
					if ((*mask)[position] != 0 && (*mask)[position] != PlainKind)
						continue;

					const bool isPlain = (*mask)[position] == PlainKind;
					const bool isGlass = IsGlass(shown, table.Colors, table.IsKnown, isNear, position, row[x]);
					marks[position] = isGlass ? (isPlain ? 2 : 1) : 0;
					glassCount += isGlass && !isPlain;
					plainCount += isPlain && !isGlass;
					bothCount += isPlain && isGlass;
				}
			}

			uint8_t& kind = kinds[(size_t)tileY * TileColumns + tileX];
			if (glassCount > plainCount && glassCount + bothCount >= EnoughPixels)
				kind = glassCount * 4 >= bothCount ? Glass : Unknown;
			else if (plainCount > 0)
				kind = Plain;
		}
	}

	// Black stays black behind the glass, such a part belongs to a window if there's glass on both sides of it
	const auto isBetween = [&](int32_t x, int32_t y, int32_t stepX, int32_t stepY)
	{
		for (const int32_t direction : { -1, 1 })
		{
			int32_t column = x;
			int32_t row = y;
			uint8_t kind = Unknown;
			while (kind == Unknown)
			{
				column += stepX * direction;
				row += stepY * direction;
				if (column < 0 || row < 0 || column >= TileColumns || row >= TileRows)
					return false;

				kind = kinds[(size_t)row * TileColumns + column];
			}

			if (kind != Glass)
				return false;
		}

		return true;
	};

	static std::vector<uint8_t> found;
	found = kinds;
	for (int32_t y = 0; y < TileRows; ++y)
	{
		for (int32_t x = 0; x < TileColumns; ++x)
		{
			const size_t tile = (size_t)y * TileColumns + x;
			if (kinds[tile] == Unknown && (isBetween(x, y, 1, 0) || isBetween(x, y, 0, 1)))
				found[tile] = Glass;
		}
	}

	kinds = found;
	for (int32_t y = 0; y < TileRows; ++y)
	{
		for (int32_t x = 0; x < TileColumns; ++x)
		{
			const size_t tile = (size_t)y * TileColumns + x;
			if (kinds[tile] != Glass && ((x > 0 && kinds[tile - 1] == Glass) || (x + 1 < TileColumns && kinds[tile + 1] == Glass) || (y > 0 && kinds[tile - TileColumns] == Glass) || (y + 1 < TileRows && kinds[tile + TileColumns] == Glass)))
				found[tile] = Border;
		}
	}

	static uint32_t counts[256][256];
	bool hasUnknown = false;
	for (int32_t y = 0; y < MenuBackground::Height; ++y)
	{
		const uint8_t* row = shown.Pixels + (size_t)y * shown.Stride;
		for (int32_t x = 0; x < MenuBackground::Width; ++x)
		{
			const uint8_t kind = found[(size_t)(y / Tile) * TileColumns + x / Tile];
			if (kind != Glass && kind != Border)
				continue;

			const size_t position = (size_t)y * MenuBackground::Width + x;
			if (kind == Glass && !table.IsKnown[shown.State.Pixels[position]])
			{
				if (!hasUnknown)
					memset(counts, 0, sizeof(counts));

				hasUnknown = true;
				CountColors(shown, position, row[x], counts);
			}

			if (kind == Border && marks[position] == 1)
			{
				int32_t around = 0;
				for (int32_t i = (std::max)(y - 1, 0); i <= (std::min)(y + 1, MenuBackground::Height - 1); ++i)
				{
					for (int32_t j = (std::max)(x - 1, 0); j <= (std::min)(x + 1, MenuBackground::Width - 1); ++j)
						around += marks[(size_t)i * MenuBackground::Width + j] == 1;
				}

				if (around >= 4)
					(*mask)[position] = number;
			}
			else if (kind == Glass && marks[position] != 0)
			{
				(*mask)[position] = number;
			}
		}
	}

	// The animations bring new colors
	for (int32_t color = 0; color < 256 && hasUnknown; ++color)
	{
		if (table.IsKnown[color])
			continue;

		const uint32_t* results = counts[color];
		const uint32_t* best = std::max_element(results, results + 256);
		uint32_t total = 0;
		for (int32_t i = 0; i < 256; ++i)
			total += results[i];

		if (*best >= 3 * BlockSize && *best * 5 >= total * 4)
		{
			table.Colors[color] = (uint8_t)(best - results);
			table.IsKnown[color] = true;
			HasNewTables = true;
		}
	}
}

// Many pixels aren't the ones of the background, but there's always the same color in front of the same color: it's a window
void MenuRenderer::GuessTable(const Shown& shown, const std::vector<uint8_t>& mask)
{
	constexpr uint32_t EnoughPixels = 8000;
	constexpr int32_t EnoughColors = 6;

	if (GlassTables.size() >= MostTables)
		return;

	static uint32_t counts[256][256];
	memset(counts, 0, sizeof(counts));
	uint32_t total = 0;
	for (int32_t y = 0; y < MenuBackground::Height; ++y)
	{
		const uint8_t* row = shown.Pixels + (size_t)y * shown.Stride;
		for (int32_t x = 0; x < MenuBackground::Width; ++x)
		{
			const size_t position = (size_t)y * MenuBackground::Width + x;
			if (mask[position] == 0)
			{
				CountColors(shown, position, row[x], counts);
				++total;
			}
		}
	}

	if (total < EnoughPixels)
		return;

	GlassTable table = {};
	table.IsGuessed = true;
	uint32_t explained = 0;
	bool isUsed[256] = {};
	for (int32_t color = 0; color < 256; ++color)
	{
		const uint32_t* results = counts[color];
		const uint32_t* best = std::max_element(results, results + 256);
		uint32_t sum = 0;
		for (int32_t i = 0; i < 256; ++i)
			sum += results[i];

		if (*best < 8 * BlockSize || *best * 2 < sum)
			continue;

		table.Colors[color] = (uint8_t)(best - results);
		table.IsKnown[color] = true;
		isUsed[table.Colors[color]] = true;
		explained += *best;
	}

	explained /= BlockSize;
	if (explained < EnoughPixels || explained * 2 < total || std::count(isUsed, isUsed + 256, true) < EnoughColors)
		return;

	GlassTables.push_back(table);
	HasNewTables = true;
}

// If the 16 pixels and all of their neighbors are the same, which is so nearly everywhere
static bool IsUniform(const uint8_t* pixel)
{
	const __m128i first = _mm_set1_epi8((char)*pixel);
	__m128i isSame = _mm_set1_epi8(-1);
	for (const int32_t row : { 0, -MenuBackground::Width, MenuBackground::Width })
	{
		for (const int32_t column : { -1, 1 })
			isSame = _mm_and_si128(isSame, _mm_cmpeq_epi8(first, _mm_loadu_si128((const __m128i*)(pixel + row + column))));
	}

	return _mm_movemask_epi8(isSame) == 0xFFFF;
}

// The smooth scaling mixes something of the game with the background next to it, and high resolution blocks can have some of both
template<class Shown>
static void MarkEdges(const Shown& shown, std::vector<uint8_t>* mask)
{
	const bool hasBlocks = shown.States != nullptr && shown.State.HasHd;
	static std::vector<uint8_t> solid;
	solid = *mask;
	for (int32_t y = 1; y < MenuBackground::Height - 1; ++y)
	{
		for (int32_t x = 1; x < MenuBackground::Width - 1; ++x)
		{
			const size_t position = (size_t)y * MenuBackground::Width + x;
			const uint8_t* pixel = &solid[position];
			if (x + 17 < MenuBackground::Width && IsUniform(pixel) && (*pixel != 0 || !hasBlocks || std::count(&shown.State.Drawn[position], &shown.State.Drawn[position] + 16, MenuBackground::Opaque) == 16))
			{
				x += 15;
				continue;
			}

			int32_t games = 0;
			uint8_t other = 0;
			for (const int32_t offset : { -1, 1, -MenuBackground::Width, MenuBackground::Width, -MenuBackground::Width - 1, -MenuBackground::Width + 1, MenuBackground::Width - 1, MenuBackground::Width + 1 })
			{
				games += pixel[offset] == 0;
				if (other == 0)
					other = pixel[offset];
			}

			// Between the lines of a letter
			const bool isDrawn = shown.State.Drawn[position] == MenuBackground::Opaque;
			for (int32_t distance = 2; distance <= 4 && other == 0 && *pixel == 0 && !isDrawn && hasBlocks; ++distance)
			{
				if (x < distance || y < distance || x + distance >= MenuBackground::Width || y + distance >= MenuBackground::Height)
					break;

				for (const int32_t offset : { -distance, distance, -distance * MenuBackground::Width, distance * MenuBackground::Width })
				{
					if (other == 0)
						other = pixel[offset];
				}
			}

			if (*pixel != 0)
			{
				if (games > 0)
					(*mask)[position] = OuterEdge + (*pixel == PlainKind ? 0 : *pixel);
			}
			else if (other != 0)
			{
				const uint16_t covered = shown.State.Covered[position];
				const bool isSolid = !HasBlocks(shown, shown.State.States, position) || covered == 0xFFFF;
				(*mask)[position] = (isSolid ? InnerSolid : covered != 0 ? InnerKnown : InnerEdge) + (other == PlainKind ? 0 : other);
			}
		}
	}
}

void MenuRenderer::FindKinds(const Shown& shown)
{
	static std::vector<uint8_t> mask;
	mask.resize(Kinds.size());
	for (int32_t y = 0; y < MenuBackground::Height; ++y)
	{
		const uint8_t* row = shown.Pixels + (size_t)y * shown.Stride;
		for (int32_t x = 0; x < MenuBackground::Width; ++x)
		{
			const size_t position = (size_t)y * MenuBackground::Width + x;
			mask[position] = shown.State.Drawn[position] != MenuBackground::Opaque && IsPlain(shown, position, row[x]) ? PlainKind : 0;
		}
	}

	if (MenuBackground::IsWide())
	{
		HasGlassColors = !Colors.empty() && !GlassTables.empty();
		if (HasGlassColors)
			UpdateGlassColors(Colors.data(), shown.State);

		for (const MenuBackground::Glass& glass : shown.State.Glasses)
			MarkArea(shown, glass, &mask);

		const size_t count = GlassTables.size();
		for (size_t i = 0; i < count; ++i)
		{
			if (GlassTables[i].IsGuessed)
				MarkGuessed(shown, i, &mask);
		}

		GuessTable(shown, mask);
		if (GlassTables.size() > count)
		{
			HasGlassColors = !Colors.empty();
			if (HasGlassColors)
				UpdateGlassColors(Colors.data(), shown.State);

			MarkGuessed(shown, count, &mask);
		}

		MarkEdges(shown, &mask);
	}

	if (Covered != shown.State.Covered)
	{
		Covered = shown.State.Covered;
		HasNewKinds = true;
	}

	if (mask != Kinds)
	{
		Kinds.swap(mask);
		HasNewKinds = true;
	}
}

// The background behind the glass isn't at the same place as in the picture of the game, and its colors aren't the ones of the palette anymore.
// The tables are made of a tint and a darkening, so there's a matrix that does nearly the same: least squares with the colors of this background
void MenuRenderer::UpdateGlassColors(const uint8_t* palette, const MenuBackground::State& state)
{
	double weights[256];
	std::fill_n(weights, 256, 1.);
	for (const uint8_t pixel : state.Pixels)
		weights[pixel] += 1.;

	for (size_t number = 0; number < GlassTables.size(); ++number)
	{
		double rows[4][7] = {}; // Red, green, blue, 1 | the three results
		for (int32_t i = 0; i < 256; ++i)
		{
			if (!GlassTables[number].IsKnown[i])
				continue;

			const uint8_t* from = palette + i * 4; // Blue, green, red
			const uint8_t* to = palette + GlassTables[number].Colors[i] * 4;
			const double values[7] = { from[2] / 255., from[1] / 255., from[0] / 255., 1., to[2] / 255., to[1] / 255., to[0] / 255. };
			for (int32_t row = 0; row < 4; ++row)
			{
				for (int32_t column = 0; column < 7; ++column)
					rows[row][column] += weights[i] * values[row] * values[column];
			}
		}

		// A background with few colors doesn't say enough about the others
		for (int32_t i = 0; i < 3; ++i)
			rows[i][i] += 1.;

		for (int32_t pivot = 0; pivot < 4; ++pivot)
		{
			int32_t best = pivot;
			for (int32_t row = pivot + 1; row < 4; ++row)
			{
				if (std::abs(rows[row][pivot]) > std::abs(rows[best][pivot]))
					best = row;
			}

			std::swap(rows[pivot], rows[best]);
			for (int32_t row = 0; row < 4; ++row)
			{
				if (row == pivot)
					continue;

				const double factor = rows[row][pivot] / rows[pivot][pivot];
				for (int32_t column = pivot; column < 7; ++column)
					rows[row][column] -= rows[pivot][column] * factor;
			}
		}

		for (int32_t result = 0; result < 3; ++result)
		{
			for (int32_t color = 0; color < 3; ++color)
				GlassMatrices[number * 9 + color * 3 + result] = (float)(rows[color][4 + result] / rows[color][color]);

			GlassLights[number * 3 + result] = (float)(rows[3][4 + result] / rows[3][3]);
		}
	}
}

void MenuRenderer::SetPicture(const uint8_t* pixels, int32_t stride, const uint16_t* states, const uint8_t* hdPixels)
{
	if (Program == 0)
		return;

	const std::lock_guard<std::mutex> lock(MenuBackground::Mutex);
	const MenuBackground::State& state = MenuBackground::Shared;
	if (pixels == nullptr || state.Generation == 0)
	{
		IsMatching = false;

		// Missions need the memory
		if (state.Generation == 0 && Generation != 0)
		{
			Generation = 0;
			CurrentScreen = {};
			for (const Canvas& canvas : { Picture, Latest, Now, Before })
			{
				glDeleteFramebuffers(1, &canvas.Frame);
				glDeleteTextures(1, &canvas.Texture);
			}

			Picture = Latest = Now = Before = Canvas();
			glActiveTexture(GL_TEXTURE0 + HdPixelsUnit);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, 1, 1, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr);
			HasHd = false;
		}

		return;
	}

	// The game draws the next menu before it shows it, the last one stays until then
	const bool isNew = HasSameEdges(pixels, stride, state.Pixels.data(), MenuBackground::Width, MenuBackground::Width);
	if (isNew)
	{
		HasToLoad = HasToLoad || state.Generation != Generation || (state.HasHd && !HasHd);
		IsMatching = true;
	}
	else
	{
		IsMatching = IsMatching && state.Generation != Generation && HasSameEdges(pixels, stride, Edges.data(), EdgeWidth * 2, EdgeWidth * 2);
	}

	if (!IsMatching)
		return;

	if (isNew)
	{
		if (state.Generation != Generation)
			GlassTables.clear();

		FindKinds({ pixels, stride, states, hdPixels, state });
	}

	HasBlockPixels = states != nullptr;

	Edges.resize((size_t)EdgeWidth * 2 * MenuBackground::Height);
	for (int32_t y = 0; y < MenuBackground::Height; ++y)
	{
		const uint8_t* row = pixels + (size_t)y * stride;
		memcpy(&Edges[(size_t)y * EdgeWidth * 2], row, EdgeWidth);
		memcpy(&Edges[(size_t)y * EdgeWidth * 2 + EdgeWidth], row + MenuBackground::Width - EdgeWidth, EdgeWidth);
	}
}

bool MenuRenderer::IsMoving() const
{
	return IsMatching && (!Waiting.empty() || MenuBackground::Now() < End);
}

void MenuRenderer::Resize(const Screen& screen)
{
	CurrentScreen = screen;
	const std::pair<Canvas*, int32_t> canvases[] = { { &Picture, PictureUnit }, { &Latest, LatestUnit }, { &Now, NowUnit }, { &Before, BeforeUnit } };
	for (const auto& item : canvases)
	{
		Canvas& canvas = *item.first;
		if (canvas.Texture == 0)
		{
			canvas.Texture = CreateTexture(item.second, GL_LINEAR);
			glGenFramebuffers(1, &canvas.Frame);
		}

		glActiveTexture(GL_TEXTURE0 + item.second);
		glBindTexture(GL_TEXTURE_2D, canvas.Texture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, screen.Width - screen.Padding * 2, screen.Height, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
		glBindFramebuffer(GL_FRAMEBUFFER, canvas.Frame);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, canvas.Texture, 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			GetLogger()->Error("%s %s\n", __FUNCTION__, "a frame buffer isn't complete");
	}

	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

RECT MenuRenderer::GetPlace(const Area& area) const
{
	constexpr int32_t Around = 3; // Pixels, the smooth scaling looks at the next ones

	const int32_t width = CurrentScreen.Width - CurrentScreen.Padding * 2;
	const int32_t height = CurrentScreen.Height;
	const double scaleX = (double)width / MenuBackground::Width;
	const double scaleY = (double)height / MenuBackground::Height;
	RECT place; // The lower row is the first one
	place.left = (std::max)((int32_t)std::floor((area.Left - Around) * scaleX), 0);
	place.right = (std::min)((int32_t)std::ceil((area.Right + Around) * scaleX), width);
	place.top = (std::max)((int32_t)std::floor(height - (area.Bottom + Around) * scaleY), 0);
	place.bottom = (std::min)((int32_t)std::ceil(height - (area.Top - Around) * scaleY), height);
	return place;
}

void MenuRenderer::Upload(const Area& area, const MenuBackground::State& state)
{
	const int32_t scale = HdLayer::Scale;
	const int32_t width = area.Right - area.Left;
	const int32_t height = area.Bottom - area.Top;
	const size_t position = (size_t)area.Top * MenuBackground::Width + area.Left;

	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, MenuBackground::Width);
	glActiveTexture(GL_TEXTURE0 + PixelsUnit);
	glTexSubImage2D(GL_TEXTURE_2D, 0, area.Left, area.Top, width, height, GL_RED_INTEGER, GL_UNSIGNED_BYTE, &state.Pixels[position]);
	if (HasHd)
	{
		glActiveTexture(GL_TEXTURE0 + StatesUnit);
		glTexSubImage2D(GL_TEXTURE_2D, 0, area.Left, area.Top, width, height, GL_RED_INTEGER, GL_UNSIGNED_SHORT, &state.States[position]);
		glActiveTexture(GL_TEXTURE0 + HdPixelsUnit);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, MenuBackground::Width * scale);
		glTexSubImage2D(GL_TEXTURE_2D, 0, area.Left * scale, area.Top * scale, width * scale, height * scale, GL_RED_INTEGER, GL_UNSIGNED_BYTE,
			&state.HdPixels[((size_t)area.Top * scale * MenuBackground::Width + area.Left) * scale]);
	}

	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

// With the same program as the picture of the game, both have to be the same where there's nothing else
void MenuRenderer::DrawBackground(const Area& area, uint32_t pictureProgram)
{
	const RECT place = GetPlace(area);
	glUniform1i(glGetUniformLocation(pictureProgram, "surface"), PixelsUnit);
	glUniform1i(glGetUniformLocation(pictureProgram, "hdPixels"), HdPixelsUnit);
	glUniform1i(glGetUniformLocation(pictureProgram, "hdStates"), StatesUnit);
	glUniform1i(glGetUniformLocation(pictureProgram, "hasHdLayer"), HasHd ? 1 : 0);

	glBindFramebuffer(GL_FRAMEBUFFER, Latest.Frame);
	glEnable(GL_SCISSOR_TEST);
	glScissor(place.left, place.top, place.right - place.left, place.bottom - place.top);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	glDisable(GL_SCISSOR_TEST);

	glUniform1i(glGetUniformLocation(pictureProgram, "surface"), 0);
	glUniform1i(glGetUniformLocation(pictureProgram, "hdPixels"), 2);
	glUniform1i(glGetUniformLocation(pictureProgram, "hdStates"), 3);
}

void MenuRenderer::Copy(const Canvas& from, const Canvas& to, const Area& area) const
{
	const RECT place = GetPlace(area);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, from.Frame);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to.Frame);
	glBlitFramebuffer(place.left, place.top, place.right, place.bottom, place.left, place.top, place.right, place.bottom, GL_COLOR_BUFFER_BIT, GL_NEAREST);
}

void MenuRenderer::Begin(const Step& step)
{
	const Area& cells = step.Cells;
	for (int32_t row = cells.Top; row < cells.Bottom; ++row)
	{
		for (int32_t column = cells.Left; column < cells.Right; ++column)
		{
			float* cell = &Times[((size_t)row * Columns + column) * 2];
			cell[0] = (float)(step.Start + (step.IsCut ? step.Period / 2. : 0.) - Origin);
			cell[1] = step.IsCut ? 1000.f : (float)(1. / step.Period);
		}
	}

	End = (std::max)(End, step.Start + step.Period);

	if (!cells.IsEmpty())
	{
		glActiveTexture(GL_TEXTURE0 + VectorsUnit);
		glTexSubImage2D(GL_TEXTURE_2D, 0, cells.Left, cells.Top, cells.Right - cells.Left, cells.Bottom - cells.Top, GL_RG, GL_FLOAT, step.Vectors.data());
	}

	if (!step.Moving.empty())
	{
		glActiveTexture(GL_TEXTURE0 + MovingUnit);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, MenuBackground::Width, MenuBackground::Height, GL_RED, GL_UNSIGNED_BYTE, step.Moving.data());
	}
}

void MenuRenderer::ForgetDots(const Area& area)
{
	Dots.erase(std::remove_if(Dots.begin(), Dots.end(), [&](const MovingDot& dot) { return MenuDots::IsInside(dot.Path.First, area) || MenuDots::IsInside(dot.Path.Last, area); }), Dots.end());
}

// From the picture at the end of the step, which is the one at the start of the next step
void MenuRenderer::EraseDots()
{
	constexpr int32_t Reach = 5;

	int32_t program = 0;
	glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	glUseProgram(EraseProgram);
	glUniform2f(glGetUniformLocation(EraseProgram, "size"), (float)(CurrentScreen.Width - CurrentScreen.Padding * 2), (float)CurrentScreen.Height);
	const int32_t location = glGetUniformLocation(EraseProgram, "place");
	glBindFramebuffer(GL_FRAMEBUFFER, Now.Frame);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_SCISSOR_TEST);
	for (const MovingDot& moving : Dots)
	{
		const MenuDots::Dot& dot = moving.Path.Last;
		if (dot.Strength <= 0.f)
			continue;

		const RECT place = GetPlace({ (int32_t)dot.X - Reach, (int32_t)dot.Y - Reach, (int32_t)dot.X + Reach + 1, (int32_t)dot.Y + Reach + 1 });
		if (place.left >= place.right || place.top >= place.bottom)
			continue;

		glScissor(place.left, place.top, place.right - place.left, place.bottom - place.top);
		glUniform2f(location, dot.X, dot.Y);
		glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	}

	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_BLEND);
	glUseProgram(program);
}

void MenuRenderer::DrawDots(const Screen& screen, const uint8_t* palette, double time, float extent, const float* sources)
{
	constexpr float Middle = MenuBackground::Width / 2.f;
	constexpr float Reach = 3.5f; // Pixels of the picture
	constexpr float MostAlpha = 0.98f;

	if (Dots.empty())
		return;

	glUseProgram(DotProgram);
	SetSides(DotProgram, screen, extent, sources);
	glUniformMatrix3fv(glGetUniformLocation(DotProgram, "glassMatrices"), MostTables, GL_FALSE, GlassMatrices);
	glUniform3fv(glGetUniformLocation(DotProgram, "glassLights"), MostTables, GlassLights);
	const int32_t placeLocation = glGetUniformLocation(DotProgram, "place");
	const int32_t colorLocation = glGetUniformLocation(DotProgram, "color");
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_SCISSOR_TEST);

	const float scaleX = (float)(screen.Width - screen.Padding * 2) / MenuBackground::Width;
	const float scaleY = (float)screen.Height / MenuBackground::Height;
	const float distance = extent / (SourceCount - 1);
	for (const MovingDot& dot : Dots)
	{
		const MenuDots::Dot& first = dot.Path.First;
		const MenuDots::Dot& last = dot.Path.Last;
		const float part = (float)(std::min)((std::max)((time - dot.Start) / dot.Period, 0.), 1.);
		const float alpha = (first.Strength > 0.f ? 1.f - part : 0.f) + (last.Strength > 0.f ? part : 0.f);
		if (alpha <= 0.f)
			continue;

		const float x = first.X + (last.X - first.X) * part;
		const float y = first.Y + (last.Y - first.Y) * part;

		// Where that is on the screen, the opposite of widen in the shader
		const float source = std::abs(x - Middle);
		int32_t index = 0;
		while (index < SourceCount - 2 && sources[(index + 1) * 2] < source)
			++index;

		const float step = (std::max)(sources[(index + 1) * 2] - sources[index * 2], 0.001f);
		const float share = (source - sources[index * 2]) / step;
		const float enlargement = sources[index * 2 + 1] + (sources[index * 2 + 3] - sources[index * 2 + 1]) * share;
		const float shownX = Middle + (x < Middle ? -1.f : 1.f) * (index + share) * distance;
		const float shownY = Sides.CenterY + (y - Sides.CenterY) * (1.f + (enlargement - 1.f) * Sides.Upwards);
		const float reach = Reach * (std::max)((std::max)(distance / step, enlargement), 1.f);
		const int32_t left = (std::max)((int32_t)std::floor(screen.Padding + (shownX - reach) * scaleX), 0);
		const int32_t right = (std::min)((int32_t)std::ceil(screen.Padding + (shownX + reach) * scaleX), screen.Width);
		const int32_t bottom = (std::max)((int32_t)std::floor(screen.Height - (shownY + reach) * scaleY), 0);
		const int32_t top = (std::min)((int32_t)std::ceil(screen.Height - (shownY - reach) * scaleY), screen.Height);
		if (left >= right || bottom >= top)
			continue;

		const uint8_t* start = palette + first.Color * 4; // Blue, green, red
		const uint8_t* end = palette + last.Color * 4;
		float color[3];
		for (int32_t i = 0; i < 3; ++i)
			color[i] = (start[2 - i] + (end[2 - i] - start[2 - i]) * part) / 255.f;

		glScissor(left, bottom, right - left, top - bottom);
		glUniform2f(placeLocation, x, y);
		glUniform4f(colorLocation, color[0], color[1], color[2], alpha * MostAlpha);
		glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	}

	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_BLEND);
}

void MenuRenderer::SetSides(uint32_t program, const Screen& screen, float extent, const float* sources) const
{
	glUniform2f(glGetUniformLocation(program, "origin"), (float)screen.Padding, 0.f);
	glUniform2f(glGetUniformLocation(program, "size"), (float)(screen.Width - screen.Padding * 2), (float)screen.Height);
	glUniform1f(glGetUniformLocation(program, "extent"), extent);
	glUniform2fv(glGetUniformLocation(program, "sources"), SourceCount, sources);
	glUniform1f(glGetUniformLocation(program, "centerY"), Sides.CenterY);
	glUniform1f(glGetUniformLocation(program, "upwards"), Sides.Upwards);
	glUniform2f(glGetUniformLocation(program, "edges"), Sides.LeftEdge, Sides.RightEdge);
	glUniform4fv(glGetUniformLocation(program, "label"), 1, Sides.Label);
}

void MenuRenderer::ForgetSteps()
{
	Dots.clear();
	Waiting.clear();
	Origin = MenuBackground::Now();
	End = 0.;
	for (size_t i = 0; i < Times.size(); i += 2)
	{
		Times[i] = -1000.f; // Already over
		Times[i + 1] = 1.f;
	}
}

// The enlargement grows along the ramp and stays the same behind it, so that the end of the picture gets to the end of the screen
static void GetSources(const MenuBackground::SideView& sides, float extent, float* sources, int32_t count)
{
	constexpr double Middle = MenuBackground::Width / 2.;
	constexpr double Step = 0.25;

	const double enlargement = (extent - sides.Start - sides.Ramp / 2.) / (Middle - sides.Start - sides.Ramp / 2.);
	const auto getFactor = [&](double source)
	{
		const double share = sides.Ramp > 0.f ? (std::min)((std::max)((source - sides.Start) / sides.Ramp, 0.), 1.) : 1.;
		return 1. + (enlargement - 1.) * share * share * (3. - 2. * share);
	};

	double source = 0.;
	double shown = 0.;
	double factor = getFactor(Step / 2.);
	for (int32_t i = 0; i < count; ++i)
	{
		const double wanted = (double)extent * i / (count - 1);
		while (shown < wanted && source < Middle)
		{
			factor = getFactor(source + Step / 2.);
			shown += Step * factor;
			source += Step;
		}

		// The height depends on the enlargement, the smallest mistake would be a step in a straight line
		const double exact = i == count - 1 ? Middle : source - (shown - wanted) / factor;
		sources[i * 2] = (float)exact;
		sources[i * 2 + 1] = (float)(i == 0 ? factor : wanted / exact);
	}
}

void MenuRenderer::Draw(const Screen& screen, const uint8_t* palette, bool isPictureNew, uint32_t pictureProgram)
{
	constexpr Area Everything = { 0, 0, MenuBackground::Width, MenuBackground::Height };
	constexpr size_t PaletteSize = 1024;

	const bool hasOtherColors = Colors.size() != PaletteSize || memcmp(Colors.data(), palette, PaletteSize) != 0;
	const bool isResized = !(screen == CurrentScreen);
	bool isAllNew = hasOtherColors || isResized || HasToLoad;
	const bool hasOtherTimes = isAllNew;
	if (isResized)
		Resize(screen);

	int32_t vertexArray = 0;
	glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
	glBindVertexArray(VertexArray);

	const int32_t width = screen.Width - screen.Padding * 2;
	glViewport(0, 0, width, screen.Height);
	if (isPictureNew || hasOtherColors || isResized)
	{
		glBindFramebuffer(GL_FRAMEBUFFER, Picture.Frame);
		glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	}

	std::vector<MenuBackground::Change> changes;
	{
		const std::lock_guard<std::mutex> lock(MenuBackground::Mutex);
		MenuBackground::State& state = MenuBackground::Shared;
		if (hasOtherColors)
		{
			Colors.assign(palette, palette + PaletteSize);
			for (int32_t i = 0; i < 256; ++i) // Blue, green, red
				state.Brightness[i] = 255.f * std::sqrt((palette[i * 4 + 2] * 0.3f + palette[i * 4 + 1] * 0.55f + palette[i * 4] * 0.15f) / 255.f);
		}

		if (HasToLoad && state.Generation != 0)
		{
			HasToLoad = false;
			Generation = state.Generation;
			Sides = state.Sides;
			HasNewTables = true;
			HasHd = state.HasHd;

			const int32_t scale = HdLayer::Scale;
			glActiveTexture(GL_TEXTURE0 + PixelsUnit);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, MenuBackground::Width, MenuBackground::Height, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr);
			if (HasHd)
			{
				glActiveTexture(GL_TEXTURE0 + StatesUnit);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, MenuBackground::Width, MenuBackground::Height, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, nullptr);
				glActiveTexture(GL_TEXTURE0 + HdPixelsUnit);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, MenuBackground::Width * scale, MenuBackground::Height * scale, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr);
			}

			Upload(Everything, state);
			state.Changes.clear();
			state.Steps.clear();

			static const std::vector<float> noVectors((size_t)Columns * Rows * 2, 0.f);
			glActiveTexture(GL_TEXTURE0 + VectorsUnit);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, Columns, Rows, 0, GL_RG, GL_FLOAT, noVectors.data());
			glActiveTexture(GL_TEXTURE0 + MovingUnit);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, MenuBackground::Width, MenuBackground::Height, 0, GL_RED, GL_UNSIGNED_BYTE, state.Moving.data());
		}
		else if (Generation == state.Generation)
		{
			for (const MenuBackground::Change& change : state.Changes)
				Upload(change.Area, state);

			changes.swap(state.Changes);
			for (Step& step : state.Steps)
				Waiting.push_back(std::move(step));

			state.Steps.clear();
		}

		if ((HasNewTables || hasOtherColors) && Generation == state.Generation)
		{
			HasNewTables = false;
			UpdateGlassColors(palette, state);

			static uint8_t tables[MostTables][256][2];
			memset(tables, 0, sizeof(tables));
			for (size_t table = 0; table < GlassTables.size(); ++table)
			{
				for (int32_t i = 0; i < 256; ++i)
				{
					tables[table][i][0] = GlassTables[table].Colors[i];
					tables[table][i][1] = GlassTables[table].IsKnown[i];
				}
			}

			glActiveTexture(GL_TEXTURE0 + GlassUnit);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8UI, 256, MostTables, 0, GL_RG_INTEGER, GL_UNSIGNED_BYTE, tables);
		}
	}

	if (HasNewKinds)
	{
		HasNewKinds = false;
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glActiveTexture(GL_TEXTURE0 + KindsUnit);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, MenuBackground::Width, MenuBackground::Height, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, Kinds.data());
		if (Covered.size() == Kinds.size())
		{
			glActiveTexture(GL_TEXTURE0 + CoveredUnit);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, MenuBackground::Width, MenuBackground::Height, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, Covered.data());
		}

		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	}

	if (isAllNew)
	{
		DrawBackground(Everything, pictureProgram);
		Copy(Latest, Now, Everything);
		Copy(Latest, Before, Everything);
		ForgetSteps();
	}

	for (const MenuBackground::Change& change : changes)
	{
		if (isAllNew)
			break;

		DrawBackground(change.Area, pictureProgram);
		if (!change.IsStep)
		{
			Copy(Latest, Now, change.Area);
			Copy(Latest, Before, change.Area);
			ForgetDots(change.Area);
		}
	}

	const double time = MenuBackground::Now();
	bool hasBegun = hasOtherTimes;
	const auto begun = std::stable_partition(Waiting.begin(), Waiting.end(), [&](const Step& step) { return step.Start <= time; });

	// The places of neighbours overlap a little, there the first one must not take the new picture away from the second one
	for (auto step = Waiting.begin(); step != begun; ++step)
		Copy(Now, Before, step->Area);

	for (auto step = Waiting.begin(); step != begun; ++step)
	{
		Copy(Latest, Now, step->Area);
		Begin(*step);
		hasBegun = true;
	}

	// Not before all parts of the scene are there
	for (auto step = Waiting.begin(); step != begun; ++step)
	{
		if (step->DotArea.IsEmpty())
			continue;

		ForgetDots(step->DotArea);
		for (const MenuDots::Path& path : step->Dots)
			Dots.push_back({ path, step->Start, step->Period });
	}

	if (begun != Waiting.begin() && !Dots.empty())
		EraseDots();

	Waiting.erase(Waiting.begin(), begun);

	if (hasBegun)
	{
		glActiveTexture(GL_TEXTURE0 + TimesUnit);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RG32F, Columns, Rows, 0, GL_RG, GL_FLOAT, Times.data());
	}

	// The screen
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, screen.Width, screen.Height);
	glUseProgram(Program);
	glUniform1f(glGetUniformLocation(Program, "time"), (float)(time - Origin));
	constexpr float Middle = MenuBackground::Width / 2.f;
	const float extent = MenuBackground::IsWide() ? (std::max)((std::min)((float)screen.Width / screen.Height, 16.f / 9.f) * MenuBackground::Height / 2.f, Middle) : Middle;
	float sources[SourceCount * 2];
	GetSources(Sides, extent, sources, SourceCount);
	SetSides(Program, screen, extent, sources);
	glUniform1i(glGetUniformLocation(Program, "hasBlocks"), HasBlockPixels ? 1 : 0);
	glUniform1i(glGetUniformLocation(Program, "hasBackBlocks"), HasHd ? 1 : 0);
	glUniform1i(glGetUniformLocation(Program, "blockSize"), HdLayer::Scale);
	glUniformMatrix3fv(glGetUniformLocation(Program, "glassMatrices"), MostTables, GL_FALSE, GlassMatrices);
	glUniform3fv(glGetUniformLocation(Program, "glassLights"), MostTables, GlassLights);
	glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
	DrawDots(screen, palette, time, extent, sources);

	glUseProgram(pictureProgram);
	glBindVertexArray(vertexArray);
}
