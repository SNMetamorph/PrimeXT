// Windows OpenGL smoke test; requires a desktop GL 3.2+ compatibility driver.
// cl /std:c++17 /EHsc /W4 tests\hdr_framebuffer_test.cpp /Fe:hdr_framebuffer_test.exe /link opengl32.lib user32.lib gdi32.lib
// hdr_framebuffer_test.exe game_dir\glsl
// Creates a hidden window and tests the actual production GLSL sources.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
constexpr GLenum Framebuffer = 0x8d40, ReadFramebuffer = 0x8ca8, DrawFramebuffer = 0x8ca9;
constexpr GLenum ColorAttachment = 0x8ce0, Complete = 0x8cd5;
constexpr GLenum Rgba32F = 0x8814, Rgb16F = 0x881b, TextureMultisample = 0x9100;
constexpr GLenum VertexShader = 0x8b31, FragmentShader = 0x8b30;
constexpr GLenum CompileStatus = 0x8b81, LinkStatus = 0x8b82, Texture0 = 0x84c0;

void Check(bool condition, const std::string &message)
{
	if (!condition) throw std::runtime_error(message);
}

void Near(float actual, float expected, const char *message, float tolerance = 0.0001f)
{
	Check(std::isfinite(actual) && std::fabs(actual - expected) <= std::max(0.00001f, std::fabs(expected) * tolerance),
		std::string(message) + ": got " + std::to_string(actual) + ", expected " + std::to_string(expected));
}

struct Context
{
	HWND window = nullptr;
	HDC dc = nullptr;
	HGLRC context = nullptr;
	ATOM windowClass = 0;
	void Initialize()
	{
		WNDCLASSA cls = {};
		cls.style = CS_OWNDC;
		cls.lpfnWndProc = DefWindowProcA;
		cls.hInstance = GetModuleHandleA(nullptr);
		cls.lpszClassName = "PrimeXTHdrFramebufferTest";
		windowClass = RegisterClassA(&cls);
		Check(windowClass != 0, "RegisterClass failed");
		window = CreateWindowA(cls.lpszClassName, "HDR test", WS_OVERLAPPEDWINDOW,
			0, 0, 32, 32, nullptr, nullptr, cls.hInstance, nullptr);
		Check(window != nullptr, "CreateWindow failed");
		dc = GetDC(window);
		PIXELFORMATDESCRIPTOR pfd = {};
		pfd.nSize = sizeof(pfd);
		pfd.nVersion = 1;
		pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
		pfd.iPixelType = PFD_TYPE_RGBA;
		pfd.cColorBits = 32;
		const int format = ChoosePixelFormat(dc, &pfd);
		Check(format != 0 && SetPixelFormat(dc, format, &pfd), "SetPixelFormat failed");
		context = wglCreateContext(dc);
		Check(context && wglMakeCurrent(dc, context), "OpenGL context creation failed");
		std::cout << "GL: " << glGetString(GL_VERSION) << ", " << glGetString(GL_RENDERER) << '\n';
	}
	~Context()
	{
		wglMakeCurrent(nullptr, nullptr);
		if (context) wglDeleteContext(context);
		if (dc) ReleaseDC(window, dc);
		if (window) DestroyWindow(window);
		if (windowClass) UnregisterClassA("PrimeXTHdrFramebufferTest", GetModuleHandleA(nullptr));
	}
};

#define GL_FUNCTIONS(X) \
	X(GLuint, CreateShader, (GLenum)) \
	X(void, ShaderSource, (GLuint, GLsizei, const char *const *, const GLint *)) \
	X(void, CompileShader, (GLuint)) \
	X(void, GetShaderiv, (GLuint, GLenum, GLint *)) \
	X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, char *)) \
	X(void, DeleteShader, (GLuint)) \
	X(GLuint, CreateProgram, ()) \
	X(void, AttachShader, (GLuint, GLuint)) \
	X(void, LinkProgram, (GLuint)) \
	X(void, GetProgramiv, (GLuint, GLenum, GLint *)) \
	X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei *, char *)) \
	X(void, DeleteProgram, (GLuint)) \
	X(void, UseProgram, (GLuint)) \
	X(GLint, GetUniformLocation, (GLuint, const char *)) \
	X(void, Uniform1f, (GLint, GLfloat)) \
	X(void, Uniform1i, (GLint, GLint)) \
	X(void, Uniform2f, (GLint, GLfloat, GLfloat)) \
	X(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat)) \
	X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
	X(void, ActiveTexture, (GLenum)) \
	X(void, GenFramebuffers, (GLsizei, GLuint *)) \
	X(void, DeleteFramebuffers, (GLsizei, const GLuint *)) \
	X(void, BindFramebuffer, (GLenum, GLuint)) \
	X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
	X(GLenum, CheckFramebufferStatus, (GLenum)) \
	X(void, TexImage2DMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLboolean)) \
	X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))

#define DECLARE_GL(result, name, args) using name##Function = result(APIENTRY *)args; name##Function name = nullptr;
GL_FUNCTIONS(DECLARE_GL)
#undef DECLARE_GL

void LoadFunctions()
{
#define LOAD_GL(result, name, args) \
	name = reinterpret_cast<name##Function>(wglGetProcAddress("gl" #name)); \
	Check(reinterpret_cast<std::uintptr_t>(name) > 3 && reinterpret_cast<std::uintptr_t>(name) != UINTPTR_MAX, "Missing GL function: " #name);
	GL_FUNCTIONS(LOAD_GL)
#undef LOAD_GL
}

std::string Read(const std::filesystem::path &path)
{
	std::ifstream file(path, std::ios::binary);
	Check(bool(file), "Cannot read " + path.string());
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::string ShaderSourceFile(const std::filesystem::path &root, const char *name)
{
	std::istringstream input(Read(root / name));
	std::string line, output;
	while (std::getline(input, line))
	{
		if (line.find("#include") == 0)
		{
			const auto begin = line.find('"');
			const auto end = line.find('"', begin + 1);
			Check(begin != std::string::npos && end != std::string::npos, "Invalid shader include");
			output += ShaderSourceFile(root, line.substr(begin + 1, end - begin - 1).c_str());
		}
		else output += line + '\n';
	}
	return output;
}

GLuint Compile(GLenum type, const std::string &source)
{
	const std::string header = "#version 130\n#define M_PI 3.14159265358979323846\n#define M_PI2 6.28318530717958647692\n";
	const std::string text = header + source;
	const char *pointer = text.c_str();
	GLuint shader = CreateShader(type);
	ShaderSource(shader, 1, &pointer, nullptr);
	CompileShader(shader);
	GLint ok;
	GetShaderiv(shader, CompileStatus, &ok);
	char log[8192] = {};
	if (!ok) GetShaderInfoLog(shader, sizeof(log), nullptr, log);
	Check(ok != 0, std::string("Shader compile failed: ") + log);
	return shader;
}

GLuint Program(const std::filesystem::path &root, const std::string &fragment)
{
	GLuint vertex = Compile(VertexShader, ShaderSourceFile(root, "postfx/generic_vp.glsl"));
	GLuint pixel = Compile(FragmentShader, fragment);
	GLuint program = CreateProgram();
	AttachShader(program, vertex);
	AttachShader(program, pixel);
	LinkProgram(program);
	DeleteShader(vertex);
	DeleteShader(pixel);
	GLint ok;
	GetProgramiv(program, LinkStatus, &ok);
	char log[8192] = {};
	if (!ok) GetProgramInfoLog(program, sizeof(log), nullptr, log);
	Check(ok != 0, std::string("Shader link failed: ") + log);
	return program;
}

struct Texture
{
	GLuint id = 0;
	GLenum target;
	explicit Texture(GLenum format = Rgba32F, const float *data = nullptr, int samples = 0)
		: target(samples ? TextureMultisample : GL_TEXTURE_2D)
	{
		glGenTextures(1, &id);
		glBindTexture(target, id);
		if (samples) TexImage2DMultisample(target, samples, format, 1, 1, GL_TRUE);
		else
		{
			glTexImage2D(target, 0, format, 1, 1, 0, GL_RGBA, GL_FLOAT, data);
			glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(target, GL_TEXTURE_WRAP_S, 0x812f); // CLAMP_TO_EDGE
			glTexParameteri(target, GL_TEXTURE_WRAP_T, 0x812f);
		}
		GLint actualFormat = 0;
		glGetTexLevelParameteriv(target, 0, GL_TEXTURE_INTERNAL_FORMAT, &actualFormat);
		Check(GLenum(actualFormat) == format, "Unexpected texture internal format");
	}
	~Texture() { glDeleteTextures(1, &id); }
	Texture(const Texture &) = delete;
	Texture &operator=(const Texture &) = delete;
};

struct Target
{
	Texture texture;
	GLuint id = 0;
	explicit Target(int samples = 0) : texture(Rgba32F, nullptr, samples)
	{
		GenFramebuffers(1, &id);
		BindFramebuffer(Framebuffer, id);
		FramebufferTexture2D(Framebuffer, ColorAttachment, texture.target, texture.id, 0);
		glDrawBuffer(ColorAttachment);
		glReadBuffer(ColorAttachment);
		Check(CheckFramebufferStatus(Framebuffer) == Complete, "FP32 framebuffer is incomplete");
	}
	~Target() { DeleteFramebuffers(1, &id); }
	Target(const Target &) = delete;
	Target &operator=(const Target &) = delete;
};

void BindTexture(const Texture &texture, int unit = 0)
{
	ActiveTexture(Texture0 + unit);
	glBindTexture(texture.target, texture.id);
}

void Draw(GLuint program, const Target &target)
{
	UseProgram(program);
	BindFramebuffer(Framebuffer, target.id);
	glViewport(0, 0, 1, 1);
	glBegin(GL_QUADS);
	glTexCoord2f(0, 0); glVertex2f(-1, -1);
	glTexCoord2f(1, 0); glVertex2f(1, -1);
	glTexCoord2f(1, 1); glVertex2f(1, 1);
	glTexCoord2f(0, 1); glVertex2f(-1, 1);
	glEnd();
	Check(glGetError() == GL_NO_ERROR, "OpenGL error while rendering");
}

std::array<float, 4> Readback(const Target &target)
{
	BindFramebuffer(ReadFramebuffer, target.id);
	std::array<float, 4> value;
	glReadPixels(0, 0, 1, 1, GL_RGBA, GL_FLOAT, value.data());
	Check(glGetError() == GL_NO_ERROR, "OpenGL readback failed");
	return value;
}
}

int main(int argc, char **argv)
{
	try
	{
		Check(argc == 2, "Usage: hdr_framebuffer_test.exe <game_dir/glsl>");
		Context context;
		context.Initialize();
		LoadFunctions();
		const std::filesystem::path root(argv[1]);
		GLuint solid = Program(root, "uniform vec3 u_Value; void main() { gl_FragColor = vec4(u_Value, 1.0); }\n");
		GLuint meter = Program(root, ShaderSourceFile(root, "postfx/generate_luminance_fp.glsl"));
		GLuint exposure = Program(root, ShaderSourceFile(root, "postfx/generate_exposure_fp.glsl"));
		GLuint bloom = Program(root, ShaderSourceFile(root, "postfx/gaussblurmip_fp.glsl"));
		Target scene, copy, metered, exposed, blurred, multisample(4);
		const float previous[4] = {1, 0, 0, 1};
		Texture history(Rgba32F, previous);
		for (float value : {100000.0f, 262016.0f, 1000000.0f, 0.0f})
		{
			UseProgram(solid);
			Uniform3f(GetUniformLocation(solid, "u_Value"), value, value, value);
			Draw(solid, scene);
			glEnable(GL_BLEND);
			glBlendFunc(GL_ONE, GL_ONE);
			Draw(solid, scene);
			glDisable(GL_BLEND);
			Near(Readback(scene)[0], 2 * value, "Additive FP32 light blending");
			Draw(solid, multisample);
			BindFramebuffer(ReadFramebuffer, multisample.id);
			BindFramebuffer(DrawFramebuffer, scene.id);
			BlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
			Near(Readback(scene)[0], value, "MSAA resolve");
			BindFramebuffer(ReadFramebuffer, scene.id);
			BindFramebuffer(DrawFramebuffer, copy.id);
			BlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
			Near(Readback(copy)[0], value, "Screen copy");

			UseProgram(meter);
			BindTexture(copy.texture);
			Uniform1i(GetUniformLocation(meter, "u_ScreenMap"), 0);
			Uniform2f(GetUniformLocation(meter, "u_ScreenSizeInv"), 1, 1);
			Draw(meter, metered);
			const auto luminance = Readback(metered);
			Near(luminance[1], value, "Raw luminance meter");
			Near(luminance[0], std::log2(std::max(value * 1.05f, 0.0001f)), "Log luminance");

			UseProgram(exposure);
			BindTexture(metered.texture);
			BindTexture(history, 1);
			Uniform1i(GetUniformLocation(exposure, "u_ScreenMap"), 0);
			Uniform1i(GetUniformLocation(exposure, "u_NormalMap"), 1);
			Uniform1f(GetUniformLocation(exposure, "u_MipLod"), 0);
			Uniform1f(GetUniformLocation(exposure, "u_TimeDelta"), 100);
			Draw(exposure, exposed);
			const float expectedExposure = std::clamp(std::exp2(-luminance[0]) / 9.6f, 1e-10f, 1.0f);
			const float actualExposure = Readback(exposed)[0];
			Check(actualExposure > 0 && std::isfinite(actualExposure), "Invalid exposure");
			std::ostringstream exposureError;
			exposureError << "Exposure lost HDR precision: " << actualExposure << " vs " << expectedExposure;
			Check(std::fabs(actualExposure / expectedExposure - 1) < 0.001f, exposureError.str());

			UseProgram(bloom);
			BindTexture(copy.texture);
			Uniform1i(GetUniformLocation(bloom, "u_ScreenMap"), 0);
			Uniform2f(GetUniformLocation(bloom, "u_ScreenSizeInv"), 1, 1);
			Uniform4f(GetUniformLocation(bloom, "u_TexCoordClamp"), 0, 0, 1, 1);
			Uniform1f(GetUniformLocation(bloom, "u_MipLod"), 0);
			Uniform1i(GetUniformLocation(bloom, "u_BloomFirstPass"), 1);
			Uniform1f(GetUniformLocation(bloom, "u_RefractScale"), 1);
			Draw(bloom, blurred);
			Near(Readback(blurred)[0], value, "Bloom range");
			std::cout << "PASS: value " << value << ", luminance " << luminance[1]
				<< ", exposure " << actualExposure << " (blend / 4x MSAA / copy / meter / bloom)\n";
		}

		// Exercise the production lightmap sampler, retaining scaled RGB16F input.
		const std::string fetch = Read(root / "texfetch.h");
		const size_t begin = fetch.find("#if defined( HDR_LIGHTMAP )");
		const size_t end = fetch.find("vec3 deluxemap2D", begin);
		Check(begin != std::string::npos && end != std::string::npos, "Cannot locate production HDR sampler");
		GLuint decode = Program(root, "#define HDR_LIGHTMAP\n" + fetch.substr(begin, end - begin)
			+ "uniform sampler2D u_Input; void main() { gl_FragColor = lightmap2D(u_Input, vec2(0.5), 1.0); }\n");
		const float encoded[4] = {25000, 25000, 25000, 1};
		Texture lightmap(Rgb16F, encoded);
		UseProgram(decode);
		BindTexture(lightmap);
		Uniform1i(GetUniformLocation(decode, "u_Input"), 0);
		Uniform1f(GetUniformLocation(decode, "u_HdrLightmapScale"), 4);
		Draw(decode, scene);
		Near(Readback(scene)[0], 100000, "RGB16F lightmap decode into FP32", 0.001f);
		std::cout << "PASS: scaled RGB16F lightmap restores >65504 in an FP32 render target\n";
		for (GLuint program : {solid, meter, exposure, bloom, decode}) DeleteProgram(program);
	}
	catch (const std::exception &error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
