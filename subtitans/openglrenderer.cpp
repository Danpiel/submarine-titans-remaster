#include "subtitans.h"
#include "windowfocus.h"
#include "testmode.h"
#include "surface.h"
#include "hdlandscape.h"
#include "hdfog.h"
#include "interfacescalepatch.h"
#include "smoothmotionpatch.h"
#include "menurenderer.h"
#include "openglrenderer.h"

#include "glew/include/GL/glew.h"
#include "glew/include/GL/wglew.h"

#include <emmintrin.h>

#ifdef _DEBUG
#define _IMGUI_ENABLED
#endif

#ifdef _IMGUI_ENABLED
#include "imgui/imgui.h"
#include "imgui/imgui_impl_opengl3.h"
#endif

OpenGLRenderer::OpenGLRenderer()
{
}

OpenGLRenderer::~OpenGLRenderer()
{

}

bool SetPixelFormat(HDC deviceContext)
{
	// Only allowed to be called once
	if (GetPixelFormat(deviceContext) != 0)
		return true;

	PIXELFORMATDESCRIPTOR pixelFormatDescriptor;
	memset(&pixelFormatDescriptor, 0, sizeof(PIXELFORMATDESCRIPTOR));

	pixelFormatDescriptor.nSize = sizeof(PIXELFORMATDESCRIPTOR);
	pixelFormatDescriptor.nVersion = 1;
	pixelFormatDescriptor.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	pixelFormatDescriptor.iPixelType = PFD_TYPE_RGBA;
	pixelFormatDescriptor.cColorBits = 32;
	pixelFormatDescriptor.cAlphaBits = 0;
	pixelFormatDescriptor.cDepthBits = 24;
	pixelFormatDescriptor.cStencilBits = 8;
	pixelFormatDescriptor.iLayerType = PFD_MAIN_PLANE;

	int32_t pixelFormat = ChoosePixelFormat(deviceContext, &pixelFormatDescriptor);
	if (!pixelFormat)
		return false;

	if (!SetPixelFormat(deviceContext, pixelFormat, &pixelFormatDescriptor))
		return false;

	return true;
}

bool IsOpenGL3Compatible(HDC deviceContext)
{
	if (!SetPixelFormat(deviceContext))
	{
		GetLogger()->Error("%s %s\n", __FUNCTION__, "failed to set the pixel format");
		return false;
	}

	HGLRC openGLContext = wglCreateContext(deviceContext);
	if (!wglMakeCurrent(deviceContext, openGLContext))
	{
		wglDeleteContext(openGLContext);
		return false;
	}

	GetLogger()->Informational("%s %s %s %s\n", __FUNCTION__, "GPU:", glGetString(GL_VENDOR), glGetString(GL_RENDERER));

	bool result = glewInit() == GLEW_OK && GLEW_VERSION_3_3;
	if (!result)
		GetLogger()->Error("%s %s\n", __FUNCTION__, "this system does not support OpenGL 3.3");

	if (!wglewIsSupported("WGL_ARB_create_context"))
	{
		GetLogger()->Error("%s %s\n", __FUNCTION__, "no support for WGL_ARB_create_context");
		result = false;
	}

	wglMakeCurrent(nullptr, nullptr);
	wglDeleteContext(openGLContext);
	return result;
}

bool OpenGLRenderer::Create()
{
	if (!Global::RenderWindow)
	{
		GetLogger()->Error("%s %s\n", __FUNCTION__, "RenderWindow hasn't been set");
		return false;
	}

	if (RenderThread)
	{
		GetLogger()->Warning("%s %s\n", __FUNCTION__, "already created");
		return false;
	}

	HDC deviceContext = GetDC(Global::RenderWindow);
	bool isCompatible = IsOpenGL3Compatible(deviceContext);
	ReleaseDC(Global::RenderWindow, deviceContext);

	if (isCompatible)
	{
		IsThreadRunning = true;
		RenderThread = new std::thread(&OpenGLRenderer::Run, this);
	}

	return isCompatible;
}

void OpenGLRenderer::OnCreatePrimarySurface(Surface* primarySurface)
{
	Mutex.lock();
	Global::RenderInformation oldInformation;
	memcpy(&oldInformation, &RenderInformation, sizeof(Global::RenderInformation));
	RenderInformation = Global::GetRenderInformation();

	if(memcmp(&oldInformation, &RenderInformation, sizeof(Global::RenderInformation)) != 0)
		RecalculateSurface = true;

	PrimarySurface = primarySurface;
	Mutex.unlock();
}

void OpenGLRenderer::OnDestroyPrimarySurface()
{
	Mutex.lock();
	PrimarySurface = nullptr;
	Mutex.unlock();
}

const char* vertexShader = R"(
#version 330 core
layout (location = 0) in vec3 pos;
layout (location = 1) in vec2 uv;

out vec2 surfaceUv;

void main()
{
	gl_Position.xyz = pos;
	gl_Position.w = 1.0;

	surfaceUv = uv;
}
)";

// The enlarged parts of the interface, see interfacescalepatch.h. Every shader has a function getColor for the color of the surface at the position
#define PARTS_VARIABLES R"(
uniform ivec2 surfaceSize; // Without the loose pictures below it
uniform int partCount;
uniform ivec4 partSources[48]; // Left, top, right and bottom
uniform vec4 partPlaces[48]; // Position of the surface, scale and the transparent color + 1

vec2 position; // On the surface
vec2 positionSize; // How much of the surface a pixel of the screen covers
ivec2 lowest; // The pixels around it that belong to the same part
ivec2 highest;
)"

#define PARTS_MAIN R"(
vec4 getLooseColor(uint transparent)
{
	int scale = hasHdLayer ? hdScale : 1;
	vec2 center = position * float(scale);
	vec2 radius = max(positionSize * float(scale), 1.f) * 0.5f - 0.001f;
	vec2 start = center - radius;
	vec2 end = center + radius;
	ivec2 first = ivec2(floor(start));
	ivec2 last = min(ivec2(floor(end)), first + 8);
	vec4 sum = vec4(0.f);
	float total = 0.f;
	for (int y = first.y; y <= last.y; ++y)
	{
		float height = min(end.y, float(y + 1)) - max(start.y, float(y));
		for (int x = first.x; x <= last.x; ++x)
		{
			float weight = height * (min(end.x, float(x + 1)) - max(start.x, float(x)));
			ivec2 texel = clamp(ivec2(x, y), lowest * scale, highest * scale + scale - 1);
			uint index = texelFetch(surface, texel / scale, 0).r;
			if (hasHdLayer && (texelFetch(hdStates, texel / scale, 0).r & 3u) == 1u)
				index = texelFetch(hdPixels, texel, 0).r;

			if (index != transparent)
				sum += vec4(texelFetch(palette, ivec2(index, 0), 0).rgb, 1.f) * weight;

			total += weight;
		}
	}

	return sum / total;
}

void main()
{
	vec2 screenPosition = surfaceUv * vec2(surfaceSize);
	vec2 screenSize = abs(vec2(dFdx(surfaceUv.x), dFdy(surfaceUv.y))) * vec2(surfaceSize);
	vec4 front = vec4(0.f);
	position = screenPosition;
	positionSize = screenSize;
	lowest = ivec2(0);
	highest = surfaceSize - 1;
	for (int i = 0; i < partCount; ++i)
	{
		vec4 place = partPlaces[i];
		ivec4 source = partSources[i];
		vec2 inside = (screenPosition - place.xy) / place.z;
		if (any(lessThan(inside, vec2(source.xy))) || any(greaterThanEqual(inside, vec2(source.zw))))
			continue;

		position = inside;
		positionSize = screenSize / place.z;
		lowest = source.xy;
		highest = source.zw - 1;
		if (place.w == 0.f)
			break;

		front += getLooseColor(uint(place.w) - 1u) * (1.f - front.a);
		position = screenPosition;
		positionSize = screenSize;
		lowest = ivec2(0);
		highest = surfaceSize - 1;
	}

	renderColor = vec4(front.rgb + getColor() * (1.f - front.a), 1.f);
}
)"

// Puts the high resolution pixels over the color of the surface, those that aren't there keep that color.
// A pixel of the screen shows the average of everything it covers, or a mix of the closest ones when it's smaller than a pixel
#define HD_LAYER_FUNCTION R"(
uniform bool hasHdLayer;
uniform bool hasHdLandscape;
uniform int hdScale;
uniform usampler2D hdPixels;
uniform usampler2D hdStates; // Kind, fog * 4, 128 for what's below the fog and haze * 256
uniform usampler2D hdTables;
uniform usampler2D hdLandscape;
uniform ivec2 hdLandscapeOffset;

// See hdfog.h
uniform bool hasHdFog;
uniform usampler2D hdFog;
uniform vec2 hdFogStart;
uniform vec3 hdFogGains[25];

bool isFogSmooth; // For this pixel of the screen
vec3 fogGain;

float getFogLevel()
{
	vec2 cell = (position - hdFogStart) / 4.f;
	ivec2 first = ivec2(floor(cell));
	vec2 rest = cell - vec2(first);
	ivec2 end = textureSize(hdFog, 0) - 1;

	// Most of the picture has the same fog everywhere
	uint corner = texelFetch(hdFog, clamp(first - 1, ivec2(0), end), 0).r;
	if (corner != 255u && corner == texelFetch(hdFog, clamp(first + 2, ivec2(0), end), 0).r && corner == texelFetch(hdFog, clamp(first + ivec2(2, -1), ivec2(0), end), 0).r
		&& corner == texelFetch(hdFog, clamp(first + ivec2(-1, 2), ivec2(0), end), 0).r && corner == texelFetch(hdFog, clamp(first, ivec2(0), end), 0).r)
		return float(corner) / 8.f;

	vec2 rest2 = rest * rest;
	vec2 rest3 = rest2 * rest;
	vec2 weights[4];
	weights[0] = (1.f - 3.f * rest + 3.f * rest2 - rest3) / 6.f;
	weights[1] = (4.f - 6.f * rest2 + 3.f * rest3) / 6.f;
	weights[2] = (1.f + 3.f * rest + 3.f * rest2 - 3.f * rest3) / 6.f;
	weights[3] = rest3 / 6.f;
	float sum = 0.f;
	float total = 0.f;
	for (int y = 0; y < 4; ++y)
	{
		for (int x = 0; x < 4; ++x)
		{
			uint value = texelFetch(hdFog, clamp(first + ivec2(x - 1, y - 1), ivec2(0), end), 0).r;
			if (value == 255u)
				continue;

			float weight = weights[x].x * weights[y].y;
			sum += float(value) * weight;
			total += weight;
		}
	}

	return total < 0.001f ? -1.f : sum / total / 8.f;
}

vec3 hdTexel(ivec2 position, vec3 color)
{
	position = clamp(position, lowest * hdScale, highest * hdScale + hdScale - 1);
	uint state = texelFetch(hdStates, position / hdScale, 0).r;
	uint kind = state & 3u;
	uint fog = (state >> 2) & 31u;
	int haze = int(state >> 8);
	uint index;
	if (kind == 1u)
		index = texelFetch(hdPixels, position, 0).r;
	else if (kind == 2u && hasHdLandscape)
		index = texelFetch(hdLandscape, (position + hdLandscapeOffset) % textureSize(hdLandscape, 0), 0).r;
	else
		return color;

	if (haze != 0)
	{
		// The same pattern the game uses to hide the steps, just finer
		ivec2 cell = position + hdLandscapeOffset;
		int part = (cell.y & 1) == 0 ? cell.x & 3 : 3 - (cell.x & 3);
		index = texelFetch(hdTables, ivec2(index, max(haze - part, 0)), 0).r;
	}

	if (isFogSmooth && (state & 128u) != 0u)
		return texelFetch(palette, ivec2(index, 0), 0).rgb * fogGain;

	if (fog != 0u)
		index = texelFetch(hdTables, ivec2(index, 192u + fog), 0).r;

	return texelFetch(palette, ivec2(index, 0), 0).rgb;
}

vec3 addHdLayer(vec3 color)
{
	if (!hasHdLayer)
		return color;

	isFogSmooth = false;
	if (hasHdFog)
	{
		float level = getFogLevel();
		int row = clamp(int(level), 0, 23);
		isFogSmooth = level >= 0.f;
		fogGain = mix(hdFogGains[row], hdFogGains[row + 1], clamp(level - float(row), 0.f, 1.f));
	}

	vec2 center = position * float(hdScale);
	vec2 radius = max(positionSize * float(hdScale), 1.f) * 0.5f - 0.001f;
	vec2 start = center - radius;
	vec2 end = center + radius;
	ivec2 first = ivec2(floor(start));
	ivec2 last = min(ivec2(floor(end)), first + 8);
	vec3 sum = vec3(0.f);
	float total = 0.f;
	for (int y = first.y; y <= last.y; ++y)
	{
		float height = min(end.y, float(y + 1)) - max(start.y, float(y));
		for (int x = first.x; x <= last.x; ++x)
		{
			float weight = height * (min(end.x, float(x + 1)) - max(start.x, float(x)));
			sum += hdTexel(ivec2(x, y), color) * weight;
			total += weight;
		}
	}

	return sum / total;
}
)"

const char* fragmentShader8Bit = R"(
#version 330 core
uniform usampler2D surface;
uniform sampler2D palette;

in vec2 surfaceUv;
out vec4 renderColor;
)" PARTS_VARIABLES HD_LAYER_FUNCTION R"(
vec3 getColor()
{
	uint index = texelFetch(surface, clamp(ivec2(floor(position)), lowest, highest), 0).r;
	return addHdLayer(texelFetch(palette, ivec2(index, 0), 0).rgb);
}
)" PARTS_MAIN;

const char* fragmentShader32Bit = R"(
#version 330 core
uniform sampler2D surface;

in vec2 surfaceUv;
out vec4 renderColor;

void main()
{
	renderColor = vec4(texture(surface, surfaceUv).rgb, 1.f);
}
)";


const char* fragmentShaderRetro8Bit = R"(
#version 330 core
uniform usampler2D surface;uniform sampler2D palette;in vec2 surfaceUv;out vec4 renderColor;
)" PARTS_VARIABLES HD_LAYER_FUNCTION R"(
ivec2 i;vec3 A;float W,B,K,E;vec2 D,N,P;
vec3 C(int x,int y){return texelFetch(palette,ivec2(texelFetch(surface,clamp(i+ivec2(x,y),lowest,highest),0).r,0),0).rgb;}
float L(vec3 c){return dot(c,vec3(.5,1,.5));}
void T(int x,int y,vec3 c){vec2 o=vec2(x,y)-P,v=vec2(dot(o,D),dot(o,vec2(-D.y,D.x)))*N;float d=min(dot(v,v),K),b=.4*d-1.,a=B*d-1.;b=(1.5625*b*b-.5625)*a*a;A+=c*b;W+=b;}
float G(float a,float c,float e,float w,out float g){g=(e-a)*w;a=min(abs(e-a)/max(max(abs(e-c),abs(c-a)),1e-5),1.);return a*a*w;}
void S(float w,vec3 a,vec3 b,vec3 c,vec3 d,vec3 e){float m=L(c),p,q;E+=G(L(b),m,L(d),w,p)+G(L(a),m,L(e),w,q);D+=vec2(p,q);}
vec3 getColor(){P=position-.5;i=ivec2(floor(P));P=fract(P);vec3 b=C(0,-1),c=C(1,-1),e=C(-1,0),f=C(0,0),g=C(1,0),h=C(2,0),q=C(-1,1),j=C(0,1),k=C(1,1),l=C(2,1),n=C(0,2),o=C(1,2);float x=P.x,y=P.y,u=1.-x,v=1.-y;D=vec2(0);E=W=0.;A=vec3(0);S(u*v,b,e,f,g,j);S(x*v,c,f,g,h,k);S(u*y,f,q,j,k,n);S(x*y,g,j,k,l,o);x=dot(D,D);D=x<3e-5?vec2(1,0):D/sqrt(x);E*=.5;E*=E;N=vec2(1.+(1./max(abs(D.x),abs(D.y))-1.)*E,1.-.5*E);B=.5-.29*E;K=1./B;T(0,-1,b);T(1,-1,c);T(-1,0,e);T(0,0,f);T(1,0,g);T(2,0,h);T(-1,1,q);T(0,1,j);T(1,1,k);T(2,1,l);T(0,2,n);T(1,2,o);return addHdLayer(clamp(A/W,min(min(f,g),min(j,k)),max(max(f,g),max(j,k))));}
)" PARTS_MAIN;

constexpr float _squareVertexData[]{
	// POS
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

HGLRC CreateOpenGLContext(HDC deviceContext)
{
	if (!SetPixelFormat(deviceContext))
		return nullptr;

	HGLRC legacyContext = wglCreateContext(deviceContext);
	if (!wglMakeCurrent(deviceContext, legacyContext))
	{
		wglDeleteContext(legacyContext);
		return nullptr;
	}

	if(glewInit() != GLEW_OK)
	{
		wglDeleteContext(legacyContext);
		return nullptr;
	}
	
	// Create modern context
	const int attributes[] = {
		WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
		WGL_CONTEXT_MINOR_VERSION_ARB, 3,
		0,
	};

	HGLRC context = wglCreateContextAttribsARB(deviceContext, nullptr, attributes);
	if (!context)
	{
		wglDeleteContext(legacyContext);
		return nullptr;
	}

	if (!wglMakeCurrent(deviceContext, context))
	{
		wglDeleteContext(context);
		wglDeleteContext(legacyContext);
		return nullptr;
	}

	wglDeleteContext(legacyContext);
	return context;
}


uint32_t CreateShader(const char* fragmentShader)
{
	uint32_t vertexShaderId = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(vertexShaderId, 1, &vertexShader, NULL);
	glCompileShader(vertexShaderId);
	int32_t compileSucceeded = 0;
	glGetShaderiv(vertexShaderId, GL_COMPILE_STATUS, &compileSucceeded);
	if (!compileSucceeded)
	{
		GetLogger()->Error("%s %s\n", __FUNCTION__, "failed to compile vertex shader");

		char errorBuffer[1024 - 16];
		glGetShaderInfoLog(vertexShaderId, sizeof(errorBuffer), NULL, errorBuffer);
		GetLogger()->Error("%s", errorBuffer);

		return 0;
	}

	uint32_t fragmentShaderId = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(fragmentShaderId, 1, &fragmentShader, NULL);
	glCompileShader(fragmentShaderId);
	glGetShaderiv(fragmentShaderId, GL_COMPILE_STATUS, &compileSucceeded);
	if (!compileSucceeded)
	{
		GetLogger()->Error("%s %s\n", __FUNCTION__, "failed to compile fragment shader");

		char errorBuffer[1024 - 16];
		glGetShaderInfoLog(fragmentShaderId, sizeof(errorBuffer), NULL, errorBuffer);
		GetLogger()->Error("%s", errorBuffer);

		return 0;
	}

	uint32_t shaderProgramId = glCreateProgram();
	glAttachShader(shaderProgramId, vertexShaderId);
	glAttachShader(shaderProgramId, fragmentShaderId);
	glLinkProgram(shaderProgramId);
	glGetProgramiv(shaderProgramId, GL_LINK_STATUS, &compileSucceeded);
	if (!compileSucceeded)
	{
		GetLogger()->Error("%s %s\n", __FUNCTION__, "failed to link shader program");

		char errorBuffer[1024 - 16];
		glGetProgramInfoLog(shaderProgramId, sizeof(errorBuffer), NULL, errorBuffer);
		GetLogger()->Error("%s", errorBuffer);

		return 0;
	}
	
	glDetachShader(shaderProgramId, vertexShaderId);
	glDetachShader(shaderProgramId, fragmentShaderId);

	glDeleteShader(vertexShaderId);
	glDeleteShader(fragmentShaderId);

	GetLogger()->Informational("%s %s\n", __FUNCTION__, "shader has been compiled");

	return shaderProgramId;
}

void InitImGui()
{
#ifdef _IMGUI_ENABLED
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGui::StyleColorsDark();

	ImGui_ImplOpenGL3_Init("#version 330 core");
	
	auto io = &ImGui::GetIO();
	io->DisplaySize.x = static_cast<float>(Global::MonitorWidth);
	io->DisplaySize.y = static_cast<float>(Global::MonitorHeight);
#endif
}

void OpenGLRenderer::RecalculateGLSurface()
{
	float* recalculatedSurface = new float[sizeof(_squareVertexData) / sizeof(float)];
	memcpy(recalculatedSurface, _squareVertexData, sizeof(_squareVertexData));

	if (RenderInformation.Padding != 0)
	{
		recalculatedSurface[0] += (float)RenderInformation.Padding * 2 / RenderInformation.MonitorWidth;
		recalculatedSurface[3] += (float)RenderInformation.Padding * 2 / RenderInformation.MonitorWidth;
		recalculatedSurface[6] -= (float)RenderInformation.Padding * 2 / RenderInformation.MonitorWidth;
		recalculatedSurface[9] -= (float)RenderInformation.Padding * 2 / RenderInformation.MonitorWidth;
	}

	glBufferData(GL_ARRAY_BUFFER, sizeof(_squareVertexData), recalculatedSurface, GL_STATIC_DRAW);
	delete[] recalculatedSurface;
}

static void SetUniforms8Bit(uint32_t shaderProgramId)
{
	glUniform1i(glGetUniformLocation(shaderProgramId, "surface"), 0);
	glUniform1i(glGetUniformLocation(shaderProgramId, "palette"), 1);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hdPixels"), 2);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hdStates"), 3);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hdLandscape"), 4);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hdTables"), 5);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hdFog"), 6);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hasHdFog"), 0);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hdScale"), HdLayer::Scale);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hasHdLayer"), 0);
	glUniform1i(glGetUniformLocation(shaderProgramId, "hasHdLandscape"), 0);
	glUniform1i(glGetUniformLocation(shaderProgramId, "partCount"), 0);
}

static void SetParts(uint32_t shaderProgramId, const InterfaceScale::Layout& layout)
{
	int32_t sources[InterfaceScale::MaxParts * 4];
	float places[InterfaceScale::MaxParts * 4];
	for (int32_t i = 0; i < layout.Count; ++i)
	{
		const InterfaceScale::Part& part = layout.Parts[i];
		const int32_t source[] = { part.Source.left, part.Source.top, part.Source.right, part.Source.bottom };
		const float place[] = { part.X, part.Y, part.Scale, (float)(part.Transparent + 1) };
		static_assert(InterfaceScale::None == -1, "0 is a part without holes");
		memcpy(sources + i * 4, source, sizeof(source));
		memcpy(places + i * 4, place, sizeof(place));
	}

	glUniform1i(glGetUniformLocation(shaderProgramId, "partCount"), layout.Count);
	if (layout.Count == 0)
		return;

	glUniform4iv(glGetUniformLocation(shaderProgramId, "partSources"), layout.Count, sources);
	glUniform4fv(glGetUniformLocation(shaderProgramId, "partPlaces"), layout.Count, places);
}

// Copy of the high resolution pixels of the primary surface
struct HdFrame {
	std::vector<uint8_t> Pixels;
	std::vector<uint16_t> States; // The kind of the pixel, fog * 4, 128 for what's below the fog and haze * 256
	HdFog Fog;
	bool HasFog = false;
	std::vector<RECT> Areas; // With pixels that are shown, in pixels of the surface
	HdLayer::View LandscapeView;
	int32_t Width = 0; // Of the surface
	int32_t Height = 0;
	bool HasPixels = false;

	void Copy(const Surface* surface)
	{
		constexpr int32_t Tile = 16;

		HasPixels = false;
		HasFog = false;
		Areas.clear();

		const HdLayer* layer = surface->Hd.get();
		if (layer == nullptr || layer->IsEmpty() || surface->BitsPerPixel != 8)
		{
			States.clear();
			return;
		}

		Width = layer->Width;
		Height = layer->Height;
		LandscapeView = layer->LandscapeView;
		Pixels.resize(layer->Pixels.size());
		States.assign(layer->Valid.size(), 0);

		const RECT& bounds = layer->Bounds;
		const int32_t scale = HdLayer::Scale;
		static std::vector<uint8_t> isUsed;
		static std::vector<size_t> mixed; // Parts of rows where something hides a part of the landscape
		mixed.clear();
		for (int32_t top = bounds.top / Tile * Tile; top < bounds.bottom; top += Tile)
		{
			const int32_t bottom = min(top + Tile, Height);
			isUsed.assign((size_t)Width / Tile + 2, 0);
			for (int32_t y = max(top, bounds.top); y < min(bottom, bounds.bottom); ++y)
			{
				const size_t row = (size_t)y * Width;
				const uint8_t* pixels = surface->SurfaceBuffer + (size_t)y * surface->Stride;
				for (int32_t left = bounds.left / Tile * Tile; left < bounds.right; left += Tile)
				{
					const int32_t count = min(Tile, Width - left);
					uint8_t valid[Tile];
					uint16_t* states = &States[row + left];
					if (count == Tile)
					{
						const __m128i same = _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)&layer->Expected[row + left]), _mm_loadu_si128((const __m128i*)(pixels + left)));
						const __m128i kinds = _mm_and_si128(same, _mm_loadu_si128((const __m128i*)&layer->Valid[row + left]));
						const __m128i level = _mm_loadu_si128((const __m128i*)&layer->Fog[row + left]);
						const __m128i fog = _mm_or_si128(_mm_slli_epi16(_mm_and_si128(level, _mm_set1_epi8(HdLayer::FogLevels - 1)), 2), _mm_and_si128(level, _mm_set1_epi8((char)HdLayer::IsFogged)));
						const __m128i haze = _mm_loadu_si128((const __m128i*)&layer->Haze[row + left]);
						const __m128i low = _mm_or_si128(kinds, fog);
						_mm_storeu_si128((__m128i*)valid, kinds);

						const __m128i landscape = _mm_set1_epi8(HdLayer::Landscape);
						const int32_t shown = _mm_movemask_epi8(_mm_cmpeq_epi8(kinds, landscape));
						if (shown != 0 && _mm_movemask_epi8(_mm_cmpeq_epi8(_mm_or_si128(kinds, _mm_loadu_si128((const __m128i*)&layer->Valid[row + left])), landscape)) != shown)
							mixed.push_back(row + left);
						_mm_storeu_si128((__m128i*)states, _mm_unpacklo_epi8(low, haze));
						_mm_storeu_si128((__m128i*)(states + 8), _mm_unpackhi_epi8(low, haze));
					}
					else
					{
						for (int32_t x = 0; x < count; ++x)
						{
							const size_t position = row + left + x;
							valid[x] = layer->Expected[position] == pixels[left + x] ? layer->Valid[position] : HdLayer::Nothing;
							states[x] = (uint16_t)(valid[x] | (layer->Fog[position] & (HdLayer::FogLevels - 1)) << 2 | (layer->Fog[position] & HdLayer::IsFogged) | layer->Haze[position] << 8);
						}
					}

					if (!HdLayer::HasOwn(valid, count))
						continue;

					isUsed[left / Tile] = 1;
					const uint8_t* from = layer->GetBlock(left, y);
					const size_t stride = layer->GetStride();
					uint8_t* to = &Pixels[from - layer->Pixels.data()];
					for (int32_t i = 0; i < scale; ++i)
						memcpy(to + i * stride, from + i * stride, (size_t)count * scale);
				}
			}

			for (int32_t left = 0; left * Tile < Width; ++left)
			{
				if (!isUsed[left])
					continue;

				int32_t right = left + 1;
				while (isUsed[right])
					++right;

				Areas.push_back({ left * Tile, top, min(right * Tile, Width), bottom });
				left = right;
			}
		}

		RemoveSingle(mixed, Tile);
		HasFog = Global::SmoothFog && Fog.Update(States, Width, Height, LandscapeView);
		HasPixels = true;
	}

	// Where the panel hides the landscape, a few of its pixels have the same color as the landscape. They look like dirt with another resolution
	void RemoveSingle(const std::vector<size_t>& parts, int32_t length)
	{
		constexpr int32_t Fewest = 4;
		constexpr uint16_t Kind = 3;
		const int32_t around[] = { -Width - 1, -Width, -Width + 1, -1, 1, Width - 1, Width, Width + 1 };
		static std::vector<size_t> single;
		single.clear();
		for (const size_t part : parts)
		{
			for (size_t position = part; position < part + length; ++position)
			{
				if ((States[position] & Kind) != HdLayer::Landscape)
					continue;

				int32_t count = 0;
				for (const int32_t offset : around)
				{
					const size_t neighbour = position + offset;
					count += neighbour >= States.size() || (States[neighbour] & Kind) != HdLayer::Nothing;
				}

				if (count < Fewest)
					single.push_back(position);
			}
		}

		for (const size_t position : single)
			States[position] &= ~Kind;
	}
};

static void CreateIndexTexture(uint32_t* textureId)
{
	glGenTextures(1, textureId);
	glBindTexture(GL_TEXTURE_2D, *textureId);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void OpenGLRenderer::Run()
{
	HDC deviceContext = GetDC(Global::RenderWindow);
	HGLRC openGLContext = CreateOpenGLContext(deviceContext);
	if (openGLContext == nullptr)
	{
		GetLogger()->Error("%s %s\n", __FUNCTION__, "failed to create OpenGL context");

		ReleaseDC(Global::RenderWindow, deviceContext);
		return;
	}

	uint32_t shaderProgram8BitId = CreateShader(Global::RetroShader ? fragmentShaderRetro8Bit : fragmentShader8Bit);
	if (shaderProgram8BitId == 0)
	{
		wglMakeCurrent(nullptr, nullptr);
		wglDeleteContext(openGLContext);
		ReleaseDC(Global::RenderWindow, deviceContext);
		return;
	}

	uint32_t shaderProgram32BitId = CreateShader(fragmentShader32Bit);
	if (shaderProgram32BitId == 0)
	{
		glDeleteProgram(shaderProgram8BitId);

		wglMakeCurrent(nullptr, nullptr);
		wglDeleteContext(openGLContext);
		ReleaseDC(Global::RenderWindow, deviceContext);
		return;
	}

	glUseProgram(shaderProgram8BitId);

	SetUniforms8Bit(shaderProgram8BitId);

	/* Create images */
	uint32_t surfaceTextureId = 0;
	uint32_t paletteTextureId = 0;

	glGenTextures(1, &surfaceTextureId);
	glGenTextures(1, &paletteTextureId);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, surfaceTextureId);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, paletteTextureId);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);

	HdFrame hdFrame;

	// The loose pictures of the enlarged interface are below the surface in all textures
	InterfaceScale::Layout layout = {};
	std::vector<uint8_t> loosePixels;
	HdFrame hdLooseFrame;
	int32_t looseHeight = 0;
	int32_t hdTextureLooseHeight = 0;
	uint32_t hdPixelsTextureId = 0;
	uint32_t hdStatesTextureId = 0;
	int32_t hdTextureWidth = 0;
	int32_t hdTextureHeight = 0;
	uint32_t hdLandscapeTextureId = 0;
	uint32_t hdTablesTextureId = 0;
	uint8_t paletteBuffer[1024] = {};
	std::vector<uint8_t> hdTables;
	uint32_t hdFogTextureId = 0;
	int32_t hdFogWidth = 0;
	int32_t hdFogHeight = 0;
	float hdFogGains[HdFog::Levels * 3] = {};
	uint8_t hdFogPalette[sizeof(paletteBuffer)] = {};
	bool hasHdFogGains = false;
	HdLandscape::Copy hdLandscape;
	bool hasHdLandscape = false;
	glActiveTexture(GL_TEXTURE2);
	CreateIndexTexture(&hdPixelsTextureId);
	glActiveTexture(GL_TEXTURE3);
	CreateIndexTexture(&hdStatesTextureId);
	glActiveTexture(GL_TEXTURE4);
	CreateIndexTexture(&hdLandscapeTextureId);
	glActiveTexture(GL_TEXTURE5);
	CreateIndexTexture(&hdTablesTextureId);
	glActiveTexture(GL_TEXTURE6);
	CreateIndexTexture(&hdFogTextureId);
	glActiveTexture(GL_TEXTURE5);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, 256, HdLandscape::TableRows, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr);

	glViewport(0, 0, Global::MonitorWidth, Global::MonitorHeight);

	uint32_t vboId = 0;
	uint32_t vertexBufferId = 0;
	glGenVertexArrays(1, &vboId);
	glBindVertexArray(vboId);

	glGenBuffers(1, &vertexBufferId);
	glBindBuffer(GL_ARRAY_BUFFER, vertexBufferId);
	glBufferData(GL_ARRAY_BUFFER, sizeof(_squareVertexData), _squareVertexData, GL_STATIC_DRAW);

	glEnableVertexAttribArray(0);
	glEnableVertexAttribArray(1);

	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
	glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, (void*)(12 * sizeof(float)));

	GetLogger()->Informational("%s %s\n", __FUNCTION__, "is running");

	InterfaceScale::Allow();

	MenuRenderer menu;
	if (MenuBackground::IsEnabled() && !menu.Create())
		MenuBackground::Enable(false, false);

	const double menuPicturePeriod = SmoothMotion::GetPicturePeriod(GetConfiguration()->GetInt32(L"FEATURE", L"SmoothMotionRate", 0));
	MenuRenderer::Screen menuScreen = {};
	bool isPictureNew = false; // The game has drawn since the last one
	uint32_t pictureChanges = 0;
	uint32_t lastBlank = 0;

	InitImGui();

	RenderInformation = Global::GetRenderInformation();
	RecalculateGLSurface();

	uint8_t* surfaceBuffer = nullptr;
	uint32_t surfaceBufferSize = 0;

	int32_t currentWidth = 0;
	int32_t currentHeight = 0;
	int32_t currentBitsPerPixel = 0;
	bool refreshGLTexture = false;

	Mutex.lock();
	while (IsThreadRunning)
	{
		Mutex.unlock();

		uint32_t drawTime = timeGetTime();
		const double pictureStart = MenuBackground::Now();

		// Clear
		glClear(GL_COLOR_BUFFER_BIT);

		if (surfaceBuffer)
		{
			// Upload the surface. Re-allocate only when the resolution or bit depth changed
			if (menu.IsShown() && !isPictureNew)
			{
				// The background moves on
			}
			else if (currentBitsPerPixel == 8)
			{
				glActiveTexture(GL_TEXTURE0);
				glBindTexture(GL_TEXTURE_2D, surfaceTextureId);
				if (refreshGLTexture)
					glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, currentWidth, currentHeight + looseHeight, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr);

				glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, currentWidth, currentHeight, GL_RED_INTEGER, GL_UNSIGNED_BYTE, surfaceBuffer);
				if (layout.Count > 0)
					glTexSubImage2D(GL_TEXTURE_2D, 0, 0, currentHeight, InterfaceScale::LooseWidth, looseHeight, GL_RED_INTEGER, GL_UNSIGNED_BYTE, loosePixels.data());

				glUniform2i(glGetUniformLocation(shaderProgram8BitId, "surfaceSize"), currentWidth, currentHeight);
				SetParts(shaderProgram8BitId, layout);

				glActiveTexture(GL_TEXTURE1);
				glBindTexture(GL_TEXTURE_2D, paletteTextureId);
				glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_BGRA, GL_UNSIGNED_BYTE, paletteBuffer);

				glUniform1i(glGetUniformLocation(shaderProgram8BitId, "hasHdLayer"), hdFrame.HasPixels ? 1 : 0);
				if (hdFrame.HasPixels)
				{
					const int32_t width = hdFrame.Width;
					const int32_t height = hdFrame.Height;
					const int32_t scale = HdLayer::Scale;
					const bool isResized = width != hdTextureWidth || height != hdTextureHeight || looseHeight != hdTextureLooseHeight;
					hdTextureWidth = width;
					hdTextureHeight = height;
					hdTextureLooseHeight = looseHeight;

					glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

					glActiveTexture(GL_TEXTURE2);
					glBindTexture(GL_TEXTURE_2D, hdPixelsTextureId);
					if (isResized)
						glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, width * scale, (height + looseHeight) * scale, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr);

					glPixelStorei(GL_UNPACK_ROW_LENGTH, width * scale);
					for (const RECT& area : hdFrame.Areas)
					{
						glTexSubImage2D(GL_TEXTURE_2D, 0, area.left * scale, area.top * scale, (area.right - area.left) * scale, (area.bottom - area.top) * scale,
							GL_RED_INTEGER, GL_UNSIGNED_BYTE, &hdFrame.Pixels[((size_t)area.top * scale * width + area.left) * scale]);
					}

					if (layout.Count > 0)
					{
						glPixelStorei(GL_UNPACK_ROW_LENGTH, InterfaceScale::LooseWidth * scale);
						for (const RECT& area : hdLooseFrame.Areas)
						{
							glTexSubImage2D(GL_TEXTURE_2D, 0, area.left * scale, (height + area.top) * scale, (area.right - area.left) * scale, (area.bottom - area.top) * scale,
								GL_RED_INTEGER, GL_UNSIGNED_BYTE, &hdLooseFrame.Pixels[((size_t)area.top * scale * InterfaceScale::LooseWidth + area.left) * scale]);
						}
					}

					glActiveTexture(GL_TEXTURE4);
					glBindTexture(GL_TEXTURE_2D, hdLandscapeTextureId);
					hasHdLandscape = HdLandscape::Update(hdFrame.LandscapeView, &hdLandscape, [](const uint8_t* pixels, int32_t stride, const RECT& area) {
						glPixelStorei(GL_UNPACK_ROW_LENGTH, stride);
						if (pixels == nullptr)
							glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, area.right, area.bottom, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr);
						else
							glTexSubImage2D(GL_TEXTURE_2D, 0, area.left, area.top, area.right - area.left, area.bottom - area.top, GL_RED_INTEGER, GL_UNSIGNED_BYTE, pixels);
					});
					glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

					glUniform1i(glGetUniformLocation(shaderProgram8BitId, "hasHdLandscape"), hasHdLandscape ? 1 : 0);
					glUniform2i(glGetUniformLocation(shaderProgram8BitId, "hdLandscapeOffset"), hdLandscape.OffsetX, hdLandscape.OffsetY);

					glActiveTexture(GL_TEXTURE3);
					glBindTexture(GL_TEXTURE_2D, hdStatesTextureId);
					if (isResized)
						glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, width, height + looseHeight, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, nullptr);

					glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RED_INTEGER, GL_UNSIGNED_SHORT, hdFrame.States.data());
					if (layout.Count > 0)
					{
						hdLooseFrame.States.resize((size_t)InterfaceScale::LooseWidth * looseHeight);
						glTexSubImage2D(GL_TEXTURE_2D, 0, 0, height, InterfaceScale::LooseWidth, looseHeight, GL_RED_INTEGER, GL_UNSIGNED_SHORT, hdLooseFrame.States.data());
					}

					const bool hasNewTables = HdLandscape::UpdateTables(&hdLandscape, &hdTables);
					if (hasNewTables)
					{
						glActiveTexture(GL_TEXTURE5);
						glBindTexture(GL_TEXTURE_2D, hdTablesTextureId);
						glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, HdLandscape::TableRows, GL_RED_INTEGER, GL_UNSIGNED_BYTE, hdTables.data());
					}

					if (hdFrame.HasFog && !hdTables.empty() && (hasNewTables || !hasHdFogGains || memcmp(hdFogPalette, paletteBuffer, sizeof(paletteBuffer)) != 0))
					{
						memcpy(hdFogPalette, paletteBuffer, sizeof(paletteBuffer));
						if (HdFog::GetGains(&hdTables[(size_t)HdLayer::HazeLevels * 256], paletteBuffer, hdFogGains))
							hasHdFogGains = true;
					}

					const bool hasHdFog = hdFrame.HasFog && hasHdFogGains;
					glUniform1i(glGetUniformLocation(shaderProgram8BitId, "hasHdFog"), hasHdFog ? 1 : 0);
					if (hasHdFog)
					{
						const HdFog& fog = hdFrame.Fog;
						glActiveTexture(GL_TEXTURE6);
						glBindTexture(GL_TEXTURE_2D, hdFogTextureId);
						if (fog.Width != hdFogWidth || fog.Height != hdFogHeight)
							glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, fog.Width, fog.Height, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, nullptr);

						hdFogWidth = fog.Width;
						hdFogHeight = fog.Height;
						glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fog.Width, fog.Height, GL_RED_INTEGER, GL_UNSIGNED_BYTE, fog.Values.data());

						// The middle of the pixel a cell has been read from
						constexpr float Middle = 2.5f;
						glUniform2f(glGetUniformLocation(shaderProgram8BitId, "hdFogStart"), fog.X + Middle, fog.Y + Middle);
						glUniform3fv(glGetUniformLocation(shaderProgram8BitId, "hdFogGains"), HdFog::Levels, hdFogGains);
					}

					glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
				}
			}
			else if (currentBitsPerPixel == 32)
			{
				glActiveTexture(GL_TEXTURE0);
				glBindTexture(GL_TEXTURE_2D, surfaceTextureId);
				if (refreshGLTexture)
					glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, currentWidth, currentHeight, 0, GL_BGRA, GL_UNSIGNED_BYTE, surfaceBuffer);
				else
					glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, currentWidth, currentHeight, GL_BGRA, GL_UNSIGNED_BYTE, surfaceBuffer);

				glActiveTexture(GL_TEXTURE1);
				glBindTexture(GL_TEXTURE_2D, 0);
			}

			if (menu.IsShown())
				menu.Draw(menuScreen, paletteBuffer, isPictureNew, shaderProgram8BitId);
			else
				glDrawArrays(GL_TRIANGLE_FAN, 0, 4);

			isPictureNew = false;
			refreshGLTexture = false;
		}

#ifdef _IMGUI_ENABLED
		if (Global::ImGuiEnabled)
		{
			ImGui_ImplOpenGL3_NewFrame();
			ImGui::NewFrame();

			ImGui::ShowDemoWindow();
			ImGui::Render();
			ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
		}
#endif

		TestMode::SaveRequestedCapture([&](bool isHd) {
			if (currentBitsPerPixel == 8)
				glUniform1i(glGetUniformLocation(shaderProgram8BitId, "hasHdLayer"), isHd && hdFrame.HasPixels ? 1 : 0);

			if (menu.IsShown() && isHd)
			{
				menu.Draw(menuScreen, paletteBuffer, false, shaderProgram8BitId);
				return;
			}

			glClear(GL_COLOR_BUFFER_BIT);
			glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
		});

		SwapBuffers(deviceContext);

		drawTime = timeGetTime() - drawTime;

		// Render if event has been dispatched OR if the rendering will drop under 25fps as some screens like the loading screen do not dispatch the event
		uint32_t longestWait = 40 - min(drawTime, 40);
		if (menu.IsMoving())
			longestWait = (uint32_t)max(pictureStart + menuPicturePeriod - MenuBackground::Now() + 0.5, 0.);

		const bool isRequested = WaitForSingleObject(Global::RenderEvent, longestWait) == WAIT_OBJECT_0;

		WindowFocus::HoldCursor();

		Mutex.lock();
		
		// Not initialized
		if (PrimarySurface == nullptr)
			continue;
		
		// The picture must not freeze while the player uses another window next to the game
		if (!Global::IsGameVisible())
			continue;

		// Prevent flickering caused by palette changes
		if (!PrimarySurface->IsPrimaryValid)
			continue;

		// Can't render without palette
		if (!PrimarySurface->AttachedPalette && PrimarySurface->BitsPerPixel == 8)
			continue; 

		if (!surfaceBuffer)
		{
			const uint32_t requestedBufferSize = PrimarySurface->Stride * PrimarySurface->Height;
			surfaceBuffer = new uint8_t[requestedBufferSize];
			surfaceBufferSize = requestedBufferSize;

			RecalculateGLSurface();
			RecalculateSurface = false;
			refreshGLTexture = true;
		}
		else if (RecalculateSurface)
		{
			const uint32_t requestedBufferSize = PrimarySurface->Stride * PrimarySurface->Height;
			if (requestedBufferSize > surfaceBufferSize)
			{
				delete[] surfaceBuffer;
				surfaceBuffer = new uint8_t[requestedBufferSize];
				surfaceBufferSize = requestedBufferSize;
			}

			RecalculateGLSurface();
			RecalculateSurface = false;
			refreshGLTexture = true;
		}

		std::unique_lock<std::mutex> interfaceLock(InterfaceScale::Mutex); // Always before the one of the surface
		PrimarySurface->PrimaryDrawMutex.lock();

		// Between two steps of the animations the menus stay as they are
		isPictureNew = refreshGLTexture || !menu.IsShown() || pictureChanges != PrimarySurface->Changes;
		pictureChanges = PrimarySurface->Changes;

		if (PrimarySurface->BitsPerPixel == 8)
		{
			if (PrimarySurface->AttachedPalette)
			{
				PrimarySurface->AttachedPalette->Mutex.lock();
				memcpy(paletteBuffer, PrimarySurface->AttachedPalette->RawPalette, sizeof(PrimarySurface->AttachedPalette->RawPalette));
				PrimarySurface->AttachedPalette->Mutex.unlock();
			}
			else
			{
				memset(paletteBuffer, 0, sizeof(paletteBuffer));
			}
		}

		if (isPictureNew)
		{
			if (PrimarySurface->IsPrimaryValid)
				memcpy(surfaceBuffer, PrimarySurface->SurfaceBuffer, PrimarySurface->Stride * PrimarySurface->Height);
			else
				memset(surfaceBuffer, 0, PrimarySurface->Stride * PrimarySurface->Height);

			hdFrame.Copy(PrimarySurface);
		}

		// The game can wait for this, it must not get faster with the pictures in between
		const uint32_t blank = timeGetTime();
		if (isRequested || blank - lastBlank >= 40)
		{
			lastBlank = blank;
			SetEvent(Global::VerticalBlankEvent);
		}

		PrimarySurface->PrimaryDrawMutex.unlock();

		// A picture of another size has replaced the mission the layout is for
		layout = InterfaceScale::GetLayout();
		if (layout.Width != PrimarySurface->Width || layout.Height != PrimarySurface->Height || PrimarySurface->BitsPerPixel != 8)
			layout.Count = 0;

		const Surface* loose = InterfaceScale::GetLoose();
		if (layout.Count > 0 && loose == nullptr)
			layout.Count = 0;

		if (layout.Count > 0)
		{
			loosePixels.assign(loose->SurfaceBuffer, loose->SurfaceBuffer + (size_t)loose->Stride * loose->Height);
			hdLooseFrame.Copy(loose);
			if (looseHeight == 0)
				refreshGLTexture = true;

			looseHeight = InterfaceScale::LooseHeight;
		}

		interfaceLock.unlock();

		if (isPictureNew)
		{
			const bool canBeMenu = MenuBackground::IsEnabled() && layout.Count == 0 && PrimarySurface->BitsPerPixel == 8 && PrimarySurface->Width == MenuBackground::Width && PrimarySurface->Height == MenuBackground::Height;
			menuScreen = { RenderInformation.MonitorWidth, RenderInformation.MonitorHeight, RenderInformation.Padding };
			menu.SetPicture(canBeMenu ? surfaceBuffer : nullptr, PrimarySurface->Stride, hdFrame.HasPixels ? hdFrame.States.data() : nullptr, hdFrame.Pixels.data());
		}

		if (currentBitsPerPixel != PrimarySurface->BitsPerPixel)
		{
			// BBP switched
			if (PrimarySurface->BitsPerPixel == 8)
			{
				glUseProgram(shaderProgram8BitId);

				SetUniforms8Bit(shaderProgram8BitId);
			}
			else if (PrimarySurface->BitsPerPixel == 32)
			{
				glUseProgram(shaderProgram32BitId);

				glUniform1i(glGetUniformLocation(shaderProgram32BitId, "surface"), 0);
			}

			refreshGLTexture = true;
		}

		currentWidth = PrimarySurface->Width;
		currentHeight = PrimarySurface->Height;
		currentBitsPerPixel = PrimarySurface->BitsPerPixel;
	}
	Mutex.unlock();

	// Cleanup
	GetLogger()->Informational("%s %s\n", __FUNCTION__, "is cleaning up");

#ifdef _IMGUI_ENABLED
	ImGui_ImplOpenGL3_Shutdown();
	ImGui::DestroyContext();
#endif

	if (surfaceBuffer)
		delete[] surfaceBuffer;
	
	menu.Destroy();
	glDeleteTextures(1, &hdPixelsTextureId);
	glDeleteTextures(1, &hdStatesTextureId);
	glDeleteTextures(1, &hdLandscapeTextureId);
	glDeleteTextures(1, &hdTablesTextureId);
	glDeleteBuffers(1, &vertexBufferId);
	glDeleteVertexArrays(1, &vboId);

	glDeleteProgram(shaderProgram32BitId);
	glDeleteProgram(shaderProgram8BitId);
	wglMakeCurrent(nullptr, nullptr);
	wglDeleteContext(openGLContext);
	ReleaseDC(Global::RenderWindow, deviceContext);

	GetLogger()->Informational("%s %s\n", __FUNCTION__, "has been cleaned up");
}