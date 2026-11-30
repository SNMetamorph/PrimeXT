// Windows OpenGL smoke test; requires a desktop GL 3.2+ compatibility driver.
// cl /std:c++17 /EHsc /W4 tests\hdr_framebuffer_test.cpp /Fe:hdr_framebuffer_test.exe /link opengl32.lib user32.lib gdi32.lib
// hdr_framebuffer_test.exe game_dir\glsl
// Creates a hidden window and tests HDR buffers and BRDF material lighting
// using the actual production GLSL sources.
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
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "../common/spherical_harmonics.h"
#include "../client/render/gl_vertexlight_hdr.h"
#include "../common/hdr_vertexlight.h"

namespace
{
	constexpr GLenum Framebuffer = 0x8d40, ReadFramebuffer = 0x8ca8, DrawFramebuffer = 0x8ca9;
	constexpr GLenum ColorAttachment = 0x8ce0, Complete = 0x8cd5;
	constexpr GLenum Rgba32F = 0x8814, Rgb16F = 0x881b, TextureMultisample = 0x9100;
	constexpr GLenum VertexShader = 0x8b31, FragmentShader = 0x8b30;
	constexpr GLenum CompileStatus = 0x8b81, LinkStatus = 0x8b82, Texture0 = 0x84c0;

	void Check(bool condition, const std::string &message)
	{
		if (!condition)
			throw std::runtime_error(message);
	}

	void Near(float actual, float expected, const char *message, float tolerance = 0.0001f)
	{
		Check(std::isfinite(actual) &&
				  std::fabs(actual - expected) <= std::max(0.00001f, std::fabs(expected) * tolerance),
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
			window = CreateWindowA(cls.lpszClassName, "HDR test", WS_OVERLAPPEDWINDOW, 0, 0, 32, 32, nullptr, nullptr,
								   cls.hInstance, nullptr);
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
			if (context)
				wglDeleteContext(context);
			if (dc)
				ReleaseDC(window, dc);
			if (window)
				DestroyWindow(window);
			if (windowClass)
				UnregisterClassA("PrimeXTHdrFramebufferTest", GetModuleHandleA(nullptr));
		}
	};

#define GL_FUNCTIONS(X)                                                                                                \
	X(void, GenVertexArrays, (GLsizei, GLuint *))                                                                      \
	X(void, BindVertexArray, (GLuint))                                                                                 \
	X(void, DeleteVertexArrays, (GLsizei, const GLuint *))                                                             \
	X(void, GenBuffers, (GLsizei, GLuint *))                                                                           \
	X(void, BindBuffer, (GLenum, GLuint))                                                                              \
	X(void, DeleteBuffers, (GLsizei, const GLuint *))                                                                  \
	X(void, BufferData, (GLenum, std::ptrdiff_t, const void *, GLenum))                                                \
	X(void, EnableVertexAttribArray, (GLuint))                                                                         \
	X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))                            \
	X(void, BindAttribLocation, (GLuint, GLuint, const char *))                                                        \
	X(void, VertexAttrib3f, (GLuint, GLfloat, GLfloat, GLfloat))                                                       \
	X(void, VertexAttrib4f, (GLuint, GLfloat, GLfloat, GLfloat, GLfloat))                                              \
	X(GLuint, CreateShader, (GLenum))                                                                                  \
	X(void, ShaderSource, (GLuint, GLsizei, const char *const *, const GLint *))                                       \
	X(void, CompileShader, (GLuint))                                                                                   \
	X(void, GetShaderiv, (GLuint, GLenum, GLint *))                                                                    \
	X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, char *))                                                    \
	X(void, DeleteShader, (GLuint))                                                                                    \
	X(GLuint, CreateProgram, ())                                                                                       \
	X(void, AttachShader, (GLuint, GLuint))                                                                            \
	X(void, LinkProgram, (GLuint))                                                                                     \
	X(void, GetProgramiv, (GLuint, GLenum, GLint *))                                                                   \
	X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei *, char *))                                                   \
	X(void, DeleteProgram, (GLuint))                                                                                   \
	X(void, UseProgram, (GLuint))                                                                                      \
	X(GLint, GetUniformLocation, (GLuint, const char *))                                                               \
	X(void, Uniform1f, (GLint, GLfloat))                                                                               \
	X(void, Uniform1i, (GLint, GLint))                                                                                 \
	X(void, Uniform2f, (GLint, GLfloat, GLfloat))                                                                      \
	X(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat))                                                             \
	X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))                                                    \
	X(void, ActiveTexture, (GLenum))                                                                                   \
	X(void, GenFramebuffers, (GLsizei, GLuint *))                                                                      \
	X(void, DeleteFramebuffers, (GLsizei, const GLuint *))                                                             \
	X(void, BindFramebuffer, (GLenum, GLuint))                                                                         \
	X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))                                             \
	X(GLenum, CheckFramebufferStatus, (GLenum))                                                                        \
	X(void, TexImage2DMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLboolean))                             \
	X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))

#define DECLARE_GL(result, name, args)                                                                                 \
	using name##Function = result(APIENTRY *) args;                                                                    \
	name##Function name = nullptr;
	GL_FUNCTIONS(DECLARE_GL)
#undef DECLARE_GL

	void LoadFunctions()
	{
#define LOAD_GL(result, name, args)                                                                                    \
	name = reinterpret_cast<name##Function>(wglGetProcAddress("gl" #name));                                            \
	Check(reinterpret_cast<std::uintptr_t>(name) > 3 && reinterpret_cast<std::uintptr_t>(name) != UINTPTR_MAX,         \
		  "Missing GL function: " #name);
		GL_FUNCTIONS(LOAD_GL)
#undef LOAD_GL
	}

	std::string Read(const std::filesystem::path &path)
	{
		std::ifstream file(path, std::ios::binary);
		Check(bool(file), "Cannot read " + path.string());
		return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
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
			else
				output += line + '\n';
		}
		return output;
	}

	GLuint Compile(GLenum type, const std::string &source)
	{
		const std::string header =
			"#version 130\n#define M_PI 3.14159265358979323846\n#define M_PI2 6.28318530717958647692\n" +
			std::string(type == FragmentShader ? "#define GLSL_SHADER_FRAGMENT\n" : "#define GLSL_SHADER_VERTEX\n");
		const std::string text = header + source;
		const char *pointer = text.c_str();
		GLuint shader = CreateShader(type);
		ShaderSource(shader, 1, &pointer, nullptr);
		CompileShader(shader);
		GLint ok;
		GetShaderiv(shader, CompileStatus, &ok);
		char log[8192] = {};
		if (!ok)
			GetShaderInfoLog(shader, sizeof(log), nullptr, log);
		Check(ok != 0, std::string("Shader compile failed: ") + log);
		return shader;
	}

	GLuint Program(const std::filesystem::path &root, const std::string &fragment, const std::string &vertexSource = {})
	{
		GLuint vertex = Compile(VertexShader,
								vertexSource.empty() ? ShaderSourceFile(root, "postfx/generic_vp.glsl") : vertexSource);
		GLuint pixel = Compile(FragmentShader, fragment);
		GLuint program = CreateProgram();
		AttachShader(program, vertex);
		AttachShader(program, pixel);
		BindAttribLocation(program, 0, "attr_Position");
		BindAttribLocation(program, 1, "attr_Tangent");
		BindAttribLocation(program, 2, "attr_Binormal");
		BindAttribLocation(program, 3, "attr_Normal");
		BindAttribLocation(program, 4, "attr_TexCoord0");
		BindAttribLocation(program, 5, "attr_TexCoord1");
		BindAttribLocation(program, 6, "attr_TexCoord2");
		BindAttribLocation(program, 7, "attr_BoneIndexes");
		BindAttribLocation(program, 8, "attr_BoneWeights");
		BindAttribLocation(program, 9, "attr_LightStyles");
		BindAttribLocation(program, 10, "attr_LightColor");
		BindAttribLocation(program, 11, "attr_LightVecs");
		for (unsigned style = 0; style < 4; ++style)
		{
			const std::string light = "attr_HdrVertexLight" + std::to_string(style);
			const std::string direction = "attr_HdrVertexDirection" + std::to_string(style);
			BindAttribLocation(program, HdrVertexAttributes::Light[style], light.c_str());
			BindAttribLocation(program, HdrVertexAttributes::Direction[style], direction.c_str());
		}
		LinkProgram(program);
		DeleteShader(vertex);
		DeleteShader(pixel);
		GLint ok;
		GetProgramiv(program, LinkStatus, &ok);
		char log[8192] = {};
		if (!ok)
			GetProgramInfoLog(program, sizeof(log), nullptr, log);
		Check(ok != 0, std::string("Shader link failed: ") + log);
		return program;
	}

	struct Texture
	{
		GLuint id = 0;
		GLenum target;
		explicit Texture(GLenum format = Rgba32F, const float *data = nullptr, int samples = 0, int width = 1,
						 int height = 1)
			: target(samples ? TextureMultisample : GL_TEXTURE_2D)
		{
			glGenTextures(1, &id);
			glBindTexture(target, id);
			if (samples)
				TexImage2DMultisample(target, samples, format, 1, 1, GL_TRUE);
			else
			{
				glTexImage2D(target, 0, format, width, height, 0, GL_RGBA, GL_FLOAT, data);
				glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
				glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
				glTexParameteri(target, GL_TEXTURE_WRAP_S, 0x812f); // CLAMP_TO_EDGE
				glTexParameteri(target, GL_TEXTURE_WRAP_T, 0x812f);
			}
			GLint actualFormat = 0;
			glGetTexLevelParameteriv(target, 0, GL_TEXTURE_INTERNAL_FORMAT, &actualFormat);
			Check(GLenum(actualFormat) == format, "Unexpected texture internal format");
		}
		~Texture()
		{
			glDeleteTextures(1, &id);
		}
		Texture(const Texture &) = delete;
		Texture &operator=(const Texture &) = delete;
	};

	struct Target
	{
		Texture texture;
		GLuint id = 0;
		int width, height;
		explicit Target(int samples = 0, int w = 1, int h = 1)
			: texture(Rgba32F, nullptr, samples, w, h), width(w), height(h)
		{
			GenFramebuffers(1, &id);
			BindFramebuffer(Framebuffer, id);
			FramebufferTexture2D(Framebuffer, ColorAttachment, texture.target, texture.id, 0);
			glDrawBuffer(ColorAttachment);
			glReadBuffer(ColorAttachment);
			Check(CheckFramebufferStatus(Framebuffer) == Complete, "FP32 framebuffer is incomplete");
		}
		~Target()
		{
			DeleteFramebuffers(1, &id);
		}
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
		glViewport(0, 0, target.width, target.height);
		glBegin(GL_QUADS);
		glTexCoord2f(0, 0);
		glVertex2f(-1, -1);
		glTexCoord2f(1, 0);
		glVertex2f(1, -1);
		glTexCoord2f(1, 1);
		glVertex2f(1, 1);
		glTexCoord2f(0, 1);
		glVertex2f(-1, 1);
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

	void TestHdrVertexStreams(const std::filesystem::path &root, GLuint hdr, const Target &output,
							  const float lights[2][3], const float directions[2][3])
	{
		UseProgram(hdr);
		Uniform4f(GetUniformLocation(hdr, "u_LightStyles"), 128, 256, 0, 0);
		Draw(hdr, output);
		const auto reference = Readback(output);
		GLuint legacy = Program(
			root, "varying vec4 var_Test; void main() { gl_FragColor = var_Test; }",
			"attribute vec3 attr_Position; attribute vec4 attr_LightColor; varying vec4 var_Test; void main() { gl_Position = vec4(attr_Position,1); var_Test = attr_LightColor; }");
		struct LegacyVertex
		{
			float position[3], color[4];
		};
		const LegacyVertex vertices[4] = { { { -1, -1, 0 }, { 0.125f, 0.25f, 0.5f, 1 } },
										   { { 1, -1, 0 }, { 0.125f, 0.25f, 0.5f, 1 } },
										   { { -1, 1, 0 }, { 0.125f, 0.25f, 0.5f, 1 } },
										   { { 1, 1, 0 }, { 0.125f, 0.25f, 0.5f, 1 } } };
		std::array<HdrVertexLighting::Vertex, 4> stream = {};
		for (unsigned index = 0; index < stream.size(); ++index)
			for (unsigned style = 0; style < 4; ++style)
				for (unsigned c = 0; c < 3; ++c)
				{
					// Affine gradient across the quad; center should be 1.25x the
					// constant-attribute reference, without RGB8/FP16 quantization.
					stream[index].light[style][c] = style < 2 ? lights[style][c] * (0.5f + 0.5f * index) : 0;
					stream[index].direction[style][c] = directions[style < 2 ? style : 0][c];
				}
		constexpr GLenum arrayBuffer = 0x8892, staticDraw = 0x88e4;
		GLuint buffers[2], arrays[2];
		GenBuffers(2, buffers);
		GenVertexArrays(2, arrays);
		BindBuffer(arrayBuffer, buffers[0]);
		BufferData(arrayBuffer, sizeof(vertices), vertices, staticDraw);
		BindBuffer(arrayBuffer, buffers[1]);
		BufferData(arrayBuffer, sizeof(stream), stream.data(), staticDraw);
		for (GLuint array : arrays)
		{
			BindVertexArray(array);
			BindBuffer(arrayBuffer, buffers[0]);
			EnableVertexAttribArray(0);
			VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LegacyVertex),
								(void *)offsetof(LegacyVertex, position));
			EnableVertexAttribArray(10);
			VertexAttribPointer(10, 4, GL_FLOAT, GL_FALSE, sizeof(LegacyVertex), (void *)offsetof(LegacyVertex, color));
		}
		BindVertexArray(arrays[1]);
		BindBuffer(arrayBuffer, buffers[1]);
		for (unsigned style = 0; style < 4; ++style)
		{
			EnableVertexAttribArray(HdrVertexAttributes::Light[style]);
			VertexAttribPointer(HdrVertexAttributes::Light[style], 3, GL_FLOAT, GL_FALSE, sizeof(stream[0]),
								(void *)(offsetof(HdrVertexLighting::Vertex, light) + style * 3 * sizeof(float)));
			EnableVertexAttribArray(HdrVertexAttributes::Direction[style]);
			VertexAttribPointer(HdrVertexAttributes::Direction[style], 3, GL_FLOAT, GL_FALSE, sizeof(stream[0]),
								(void *)(offsetof(HdrVertexLighting::Vertex, direction) + style * 3 * sizeof(float)));
		}
		const auto render = [&](GLuint program, GLuint array)
		{
			UseProgram(program);
			BindVertexArray(array);
			BindFramebuffer(Framebuffer, output.id);
			glViewport(0, 0, 1, 1);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			Check(glGetError() == GL_NO_ERROR, "HDR/legacy VAO streaming error");
			return Readback(output);
		};
		for (unsigned repeat = 0; repeat < 3; ++repeat)
		{
			const auto ldr = render(legacy, arrays[0]);
			for (unsigned c = 0; c < 4; ++c)
				Near(ldr[c], vertices[0].color[c], "Legacy VAO was modified by HDR stream");
			const auto result = render(hdr, arrays[1]);
			for (unsigned c = 0; c < 4; ++c)
				Near(result[c], reference[c] * (c < 3 ? 1.25f : 1.0f),
					 "FP32 HDR stream layout/binding/interpolation mismatch", 0.001f);
		}
		BindVertexArray(0);
		BindBuffer(arrayBuffer, 0);
		DeleteVertexArrays(2, arrays);
		DeleteBuffers(2, buffers);
		UseProgram(hdr);
		DeleteProgram(legacy);
		std::cout << "PASS: separate FP32 HDR and legacy VAOs retain their stream bindings across switches\n";
	}

	void TestHdrVertexLighting(const std::filesystem::path &root)
	{
		Target output;
		const float albedo[] = { 0.9f, 0.2f, 0.1f, 1 };
		const float material[] = { 0, 0, 1, 0 };			 // rough dielectric, specular disabled
		const float normalPixel[] = { 0.8f, 0.5f, 0.9f, 1 }; // tangent/world N=(0.6,0,0.8)
		Texture color(Rgba32F, albedo), gloss(Rgba32F, material), normal(Rgba32F, normalPixel);
		const float lights[2][3] = { { 1e6f, 200000, 1000 }, { 100, 300000, 2e6f } };
		const float directions[2][3] = { { 0, 0, 1 }, { 0.8f, 0, 0.6f } };
		const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
		glFrontFace(GL_CW); // production studio front faces use the unflipped normal
		for (bool decal : { false, true })
			for (bool pbr : { false, true })
				for (bool normalmapped : { false, true })
					for (bool weighted : { false, true })
					{
						const std::string name = decal ? "forward/decal_studio" : "forward/scene_studio";
						const std::string defines =
							std::string(
								"#define MAXSTUDIOBONES 1\n#define MAX_LIGHTSTYLES 256\n#define VERTEX_LIGHTING\n#define HDR_VERTEX_LIGHTING\n#define HAS_GLOSSMAP\n") +
							(pbr ? "#define APPLY_PBS\n" : "") +
							(normalmapped ? "#define HAS_NORMALMAP\n#define COMPUTE_TBN\n" : "") +
							(weighted ? "#define APPLY_BONE_WEIGHTING\n" : "");
						GLuint program = Program(root, defines + ShaderSourceFile(root, (name + "_fp.glsl").c_str()),
												 defines + ShaderSourceFile(root, (name + "_vp.glsl").c_str()));
						UseProgram(program);
						BindTexture(color, 0);
						BindTexture(gloss, 1);
						BindTexture(normal, 2);
						Uniform1i(GetUniformLocation(program, "u_ColorMap"), 0);
						Uniform1i(GetUniformLocation(program, "u_DecalMap"), 0);
						Uniform1i(GetUniformLocation(program, "u_GlossMap"), 1);
						Uniform1i(GetUniformLocation(program, "u_NormalMap"), 2);
						Uniform1i(GetUniformLocation(program, "u_BRDFApproxMap"), 1);
						for (const char *sampler :
							 { "u_EnvMap0", "u_EnvMap1", "u_SpecularMapIBL0", "u_SpecularMapIBL1" })
							Uniform1i(GetUniformLocation(program, sampler), 4);
						Uniform4f(GetUniformLocation(program, "u_RenderColor"), 1, 1, 1, 1);
						Uniform1f(GetUniformLocation(program, "u_RenderAlpha"), 1);
						Uniform4f(GetUniformLocation(program, "u_BonesArray[0]"), 1, 0, 0, 0);
						Uniform4f(GetUniformLocation(program, "u_BonesArray[1]"), 0, 1, 0, 0);
						Uniform4f(GetUniformLocation(program, "u_BonesArray[2]"), 0, 0, 1, 0);
						VertexAttrib3f(1, 1, 0, 0);
						VertexAttrib3f(2, 0, 1, 0);
						VertexAttrib3f(3, 0, 0, 1);
						VertexAttrib4f(4, 0.5f, 0.5f, 0.5f, 0.5f);
						VertexAttrib4f(7, 0, 0, 0, 0);
						VertexAttrib4f(8, 255, 0, 0, 0);
						for (unsigned style = 0; style < 4; ++style)
						{
							const float *e = lights[style < 2 ? style : 0];
							const float *l = directions[style < 2 ? style : 0];
							VertexAttrib3f(HdrVertexAttributes::Light[style], style < 2 ? e[0] : 0,
										   style < 2 ? e[1] : 0, style < 2 ? e[2] : 0);
							VertexAttrib3f(HdrVertexAttributes::Direction[style], l[0], l[1], l[2]);
						}
						for (bool grazing : { false, true })
						{
							const float vx = grazing ? 0.995f : 0, vz = grazing ? 0.1f : 10;
							Uniform3f(GetUniformLocation(program, "u_ViewOrigin"), vx, 0, vz);
							const float viewLength = std::sqrt(vx * vx + vz * vz);
							for (const auto weights :
								 { std::array<float, 2>{ 128, 0 }, { 0, 128 }, { 128, 256 }, { 0, 0 } })
							{
								Uniform4f(GetUniformLocation(program, "u_LightStyles"), weights[0], weights[1], 0, 0);
								Draw(program, output);
								const auto pixel = Readback(output);
								for (unsigned channel = 0; channel < 3; ++channel)
								{
									float expected = 0;
									for (unsigned style = 0; style < 2; ++style)
									{
										const float *l = directions[style];
										const float hx = l[0] + vx / viewLength, hz = l[2] + vz / viewLength;
										const float halfLength = std::sqrt(hx * hx + hz * hz);
										const float hdotv = (hx * vx + hz * vz) / (halfLength * viewLength);
										const float kd =
											pbr ? 0.98f * (1 - std::pow(std::clamp(1 - hdotv, 0.0f, 1.0f), 5.0f)) : 1;
										const float cosine = normalmapped ? 0.6f * l[0] + 0.8f * l[2] : l[2];
										expected +=
											lights[style][channel] * (weights[style] / 128) * kd * cosine / l[2];
									}
									expected *=
										(decal ? albedo[channel] : linear(albedo[channel])) / SphericalHarmonics::Pi;
									Near(pixel[channel], expected,
										 "HDR vertex lighting: styles, BRDF, normal maps or decal units", 0.003f);
								}
							}
						}
						if (pbr)
						{
							const float metal[] = { 0, 1, 1, 0 };
							BindTexture(gloss, 1);
							glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, metal);
							Uniform4f(GetUniformLocation(program, "u_LightStyles"), 128, 256, 0, 0);
							Draw(program, output);
							const auto pixel = Readback(output);
							for (unsigned c = 0; c < 3; ++c)
								Near(pixel[c], 0, "HDR vertex metal acquired diffuse energy");
							glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, material);
						}
						if (!decal && !pbr && !normalmapped && !weighted)
						{
							TestHdrVertexStreams(root, program, output, lights, directions);
							VertexAttrib3f(HdrVertexAttributes::Light[0], lights[0][0], lights[0][1], lights[0][2]);
							VertexAttrib3f(HdrVertexAttributes::Direction[0], 0, 0, -1);
							Uniform4f(GetUniformLocation(program, "u_LightStyles"), 128, 0, 0, 0);
							Uniform3f(GetUniformLocation(program, "u_ViewOrigin"), 0, 0, -10);
							glFrontFace(GL_CCW);
							Draw(program, output);
							const auto backface = Readback(output);
							for (unsigned c = 0; c < 3; ++c)
								Near(backface[c], linear(albedo[c]) * lights[0][c] / SphericalHarmonics::Pi,
									 "Two-sided HDR vertex light was amplified by a negative baked cosine", 0.003f);
							glFrontFace(GL_CW);
						}
						DeleteProgram(program);
					}
		glFrontFace(GL_CCW);
		std::cout
			<< "PASS: production HDR vertex-light studio/decal shaders, FP32 range, per-style Fresnel, switched styles and normal maps\n";
	}

	void TestHdrProbeShaders(const std::filesystem::path &root)
	{
		const std::string include = ShaderSourceFile(root, "hdr_probes.h");
		GLuint program = Program(
			root,
			include +
				"uniform vec3 u_TestNormal; void main() { gl_FragColor = vec4(HdrProbeIrradiance(u_TestNormal),1); }");
		UseProgram(program);
		SphericalHarmonics::RGB sh;
		for (unsigned i = 0; i < 9; ++i)
		{
			sh.c[i][0] = i == 0 ? 1e6f : (i & 1 ? -10000.0f : 20000.0f);
			sh.c[i][1] = i == 0 ? 250000.0f : 5000.0f * float(i);
			sh.c[i][2] = i == 0 ? 50000.0f : -3000.0f * float(i);
			const std::string name = "u_HdrProbeSH[" + std::to_string(i) + "]";
			Uniform3f(GetUniformLocation(program, name.c_str()), sh.c[i][0], sh.c[i][1], sh.c[i][2]);
		}
		Target output;
		for (unsigned i = 0; i < 100; ++i)
		{
			float n[3], expected[3];
			SphericalHarmonics::SphereDirection(i, 100, n);
			sh.Irradiance(n, expected);
			Uniform3f(GetUniformLocation(program, "u_TestNormal"), n[0], n[1], n[2]);
			Draw(program, output);
			const auto pixel = Readback(output);
			for (unsigned c = 0; c < 3; ++c)
				Near(pixel[c], expected[c], "CPU/GLSL SH9 irradiance mismatch", 0.001f);
		}
		DeleteProgram(program);
		// Render complete studio/decal fragment shaders with the HDR branch both
		// enabled and disabled, not just the SH helper in isolation.
		const float albedo[] = { 0.9f, 0.2f, 0.1f, 1 };
		Texture color(Rgba32F, albedo);
		const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
		for (bool decal : { false, true })
		{
			const std::string fragment =
				ShaderSourceFile(root, decal ? "forward/decal_studio_fp.glsl" : "forward/scene_studio_fp.glsl");
			const std::string vertex = std::string("varying ") + (decal ? "vec4" : "vec2") + R"GLSL( var_TexDiffuse;
varying vec2 var_TexDetail;
varying vec3 var_AmbientLight, var_DiffuseLight, var_LightDir, var_ViewDir, var_Normal, var_Position;
void main() {
 gl_Position = gl_Vertex;
)GLSL" + (decal ? "var_TexDiffuse = vec4(0.5);" : "var_TexDiffuse = vec2(0.5);") +
									   R"GLSL(
 var_TexDetail = vec2(0.5); var_AmbientLight = vec3(0.25); var_DiffuseLight = vec3(0);
 var_LightDir = var_ViewDir = vec3(0,0,1); var_Normal = vec3(0,0,-1); var_Position = vec3(0);
})GLSL";
			GLuint scene = Program(root, fragment, vertex);
			UseProgram(scene);
			BindTexture(color);
			Uniform1i(GetUniformLocation(scene, decal ? "u_DecalMap" : "u_ColorMap"), 0);
			Uniform4f(GetUniformLocation(scene, "u_RenderColor"), 1, 1, 1, 1);
			Uniform1f(GetUniformLocation(scene, "u_RenderAlpha"), 1);
			Uniform2f(GetUniformLocation(scene, "u_LightShade"), 1, 1);
			for (unsigned i = 0; i < 9; ++i)
			{
				const std::string name = "u_HdrProbeSH[" + std::to_string(i) + "]";
				const float value = i == 0 ? 1e5f * std::sqrt(4 * SphericalHarmonics::Pi) : 0;
				Uniform3f(GetUniformLocation(scene, name.c_str()), value, value, value);
			}
			for (int enabled : { 0, 1 })
			{
				Uniform1i(GetUniformLocation(scene, "u_HdrProbeEnabled"), enabled);
				Draw(scene, output);
				const auto pixel = Readback(output);
				for (unsigned c = 0; c < 3; ++c)
					Near(pixel[c], (decal ? albedo[c] : linear(albedo[c])) * (enabled ? 1e5f : 0.25f),
						 "Studio/decal HDR units or LDR fallback changed", 0.001f);
			}
			DeleteProgram(scene);
		}
		for (const char *shader : { "scene_studio", "decal_studio" })
		{
			const std::string name = std::string("forward/") + shader;
			const std::string vertex = ShaderSourceFile(root, (name + "_vp.glsl").c_str());
			const std::string fragment = ShaderSourceFile(root, (name + "_fp.glsl").c_str());
			for (
				const char *variant :
				{ "", "#define APPLY_PBS\n", "#define HAS_NORMALMAP\n#define COMPUTE_TBN\n",
				  "#define APPLY_PBS\n#define HAS_NORMALMAP\n#define COMPUTE_TBN\n#define PARALLAX_OCCLUSION\n",
				  "#define VERTEX_LIGHTING\n", "#define LIGHTING_FULLBRIGHT\n",
				  "#define SURFACE_LIGHTING\n#define APPLY_STYLE0\n",
				  "#define VERTEX_LIGHTING\n#define HDR_VERTEX_LIGHTING\n#define LIGHTING_FULLBRIGHT\n",
				  "#define VERTEX_LIGHTING\n#define HDR_VERTEX_LIGHTING\n#define APPLY_PBS\n#define HAS_NORMALMAP\n#define COMPUTE_TBN\n#define PARALLAX_OCCLUSION\n" })
			{
				const std::string defines =
					std::string("#define MAXSTUDIOBONES 1\n#define MAX_LIGHTSTYLES 256\n") + variant;
				GLuint linked = Program(root, defines + fragment, defines + vertex);
				DeleteProgram(linked);
			}
		}
		std::cout << "PASS: HDR SH9 CPU/GPU parity and linked studio/decal variants (BRDF, normal maps, parallax, "
					 "LDR/static/fullbright)\n";
	}

	void TestExposureAdaptation(const std::filesystem::path &root)
	{
		GLuint program = Program(root, ShaderSourceFile(root, "postfx/generate_exposure_fp.glsl"));
		Texture meter;
		Target history[2];
		UseProgram(program);
		Uniform1i(GetUniformLocation(program, "u_ScreenMap"), 0);
		Uniform1i(GetUniformLocation(program, "u_NormalMap"), 1);
		Uniform1f(GetUniformLocation(program, "u_MipLod"), 0);
		for (const auto transition : { std::array<float, 2>{ 1, 1e6f }, { 1e-7f, 0.01f } })
		{
			const float initial = transition[0];
			const float logLuminance = std::log2(transition[1]);
			const float target = std::clamp(std::exp2(-logLuminance) / 9.6f, 1e-10f, 1.0f);
			const float rate = target > initial ? 0.6f : 1.6f;
			const float metered[] = { logLuminance, transition[1], 0, 0 };
			BindTexture(meter);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, metered);
			for (int fps : { 30, 60, 144 })
			{
				const float first[] = { initial, 0, 0, 0 };
				BindTexture(history[0].texture, 1);
				glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, first);
				Uniform1f(GetUniformLocation(program, "u_TimeDelta"), 1.0f / fps);
				for (int frame = 1; frame <= fps * 3; ++frame)
				{
					const int source = (frame - 1) % 2, dest = frame % 2;
					BindTexture(history[source].texture, 1);
					Draw(program, history[dest]);
					if (frame % fps == 0)
					{
						const float seconds = float(frame) / fps;
						const float expected = std::exp2(std::log2(target) + (std::log2(initial) - std::log2(target)) *
																				 std::exp(-rate * seconds));
						const float actual = Readback(history[dest])[0];
						std::ostringstream error;
						error << "Exposure must adapt in EV space at " << fps << " FPS after " << seconds << "s: got "
							  << actual << ", expected " << expected;
						Check(std::isfinite(actual) && std::fabs(actual / expected - 1) < 0.002f, error.str());
					}
				}
			}
		}
		// Zero is the explicit history sentinel written by InitAutoExposure, not
		// an exposure to interpolate from (and log2(0) is undefined).
		const float bright[] = { std::log2(1e6f), 1e6f, 0, 0 };
		const float unset[] = { 0, 0, 0, 0 };
		BindTexture(meter);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, bright);
		BindTexture(history[0].texture, 1);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, unset);
		for (float delta : { 0.0f, 1.0f / 60, 100.0f })
		{
			Uniform1f(GetUniformLocation(program, "u_TimeDelta"), delta);
			Draw(program, history[1]);
			const float actual = Readback(history[1])[0];
			Check(std::isfinite(actual) && std::fabs(actual / (1e-6f / 9.6f) - 1) < 0.001f,
				  "First metered frame must initialize exposure from scene luminance");
		}
		DeleteProgram(program);
		std::cout
			<< "PASS: EV-space bright/dark exposure transitions at 30/60/144 FPS and first-frame initialization\n";
	}

	void TestNumericalSafety(const std::filesystem::path &root)
	{
		Target output;
		const auto finite = [](const std::array<float, 4> &pixel, const char *message)
		{
			for (float value : pixel)
				Check(std::isfinite(value), std::string(message) + ": " + std::to_string(value));
		};
		GLuint tonemap = Program(root, ShaderSourceFile(root, "postfx/tonemap_fp.glsl"));
		const float unity[] = { 1, 1, 1, 1 };
		Texture history(Rgba32F, unity), source;
		UseProgram(tonemap);
		Uniform1i(GetUniformLocation(tonemap, "u_ScreenMap"), 0);
		Uniform1i(GetUniformLocation(tonemap, "u_ColorMap"), 1);
		for (float value : { 0.6f - 0.45333f, 0.6f, 1e6f, 1e20f })
		{
			const float pixel[] = { value, value, value, 1 };
			BindTexture(source);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, pixel);
			BindTexture(history, 1);
			Draw(tonemap, output);
			const auto result = Readback(output);
			finite(result, "Tonemap pole/high-HDR produced NaN/Inf");
			Near(result[0],
				 value < 0.6f ? value
							  : std::min(1.0f, 0.6f + 0.45333f - 0.45333f * 0.45333f / (value - 0.6f + 0.45333f)),
				 "Tonemap curve");
		}
		DeleteProgram(tonemap);
		std::cout << "PASS: tonemap inactive shoulder pole and high-HDR precision\n";

		GLuint blur = Program(root, ShaderSourceFile(root, "postfx/gaussblurmip_fp.glsl"));
		GLuint composite = Program(root, ShaderSourceFile(root, "postfx/bloom_fp.glsl"));
		for (const auto size : { std::array<int, 2>{ 1, 1 }, { 2, 1 }, { 7, 3 }, { 65, 17 } })
		{
			Target scene(0, size[0], size[1]);
			Target scratch(0, std::max(1, size[0] / 2), std::max(1, size[1] / 2));
			std::vector<float> pixels(size[0] * size[1] * 4, 1e6f);
			BindTexture(scene.texture);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size[0], size[1], GL_RGBA, GL_FLOAT, pixels.data());
			int levels = 1;
			for (int w = size[0], h = size[1]; w > 1 || h > 1; ++levels)
			{
				w = std::max(1, w / 2);
				h = std::max(1, h / 2);
				glTexImage2D(GL_TEXTURE_2D, levels, Rgba32F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
			}
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			int w = size[0], h = size[1];
			for (int level = 1; level < levels; ++level)
			{
				w = std::max(1, w / 2);
				h = std::max(1, h / 2);
				UseProgram(blur);
				BindTexture(scene.texture);
				glTexParameteri(GL_TEXTURE_2D, 0x813d, level - 1); // MAX_LEVEL excludes attached image
				Uniform1i(GetUniformLocation(blur, "u_ScreenMap"), 0);
				Uniform1f(GetUniformLocation(blur, "u_MipLod"), float(level - 1));
				Uniform2f(GetUniformLocation(blur, "u_ScreenSizeInv"), 1.0f / w, 1.0f / h);
				Uniform4f(GetUniformLocation(blur, "u_TexCoordClamp"), 0, 0, 1, 1);
				Uniform1i(GetUniformLocation(blur, "u_BloomFirstPass"), level == 1);
				Uniform1f(GetUniformLocation(blur, "u_RefractScale"), 1);
				BindFramebuffer(Framebuffer, scene.id);
				FramebufferTexture2D(Framebuffer, ColorAttachment, GL_TEXTURE_2D, scene.texture.id, level);
				scene.width = w;
				scene.height = h;
				Draw(blur, scene);
				Near(Readback(scene)[0], 1e6f, "Bloom mip reduction");
			}
			BindTexture(scene.texture);
			glTexParameteri(GL_TEXTURE_2D, 0x813d, levels - 1);
			UseProgram(composite);
			Uniform1i(GetUniformLocation(composite, "u_ScreenMap"), 0);
			Uniform1f(GetUniformLocation(composite, "u_MipLod"), float(levels - 1));
			Draw(composite, scratch);
			finite(Readback(scratch), "Tiny/NPOT bloom composite produced NaN/Inf");
			Near(Readback(scratch)[0], 550000, "Bloom composite preserves HDR and weights");
			std::vector<float> compositePixels(scratch.width * scratch.height * 4);
			glReadPixels(0, 0, scratch.width, scratch.height, GL_RGBA, GL_FLOAT, compositePixels.data());
			for (float component : compositePixels)
				Near(component, 550000, "Bloom composite must be valid across the entire viewport");
			// Restore scene base attachment, then add from the independent texture.
			BindFramebuffer(Framebuffer, scene.id);
			FramebufferTexture2D(Framebuffer, ColorAttachment, GL_TEXTURE_2D, scene.texture.id, 0);
			scene.width = size[0];
			scene.height = size[1];
			GLuint copy = Program(root, "uniform sampler2D u_Input; varying vec2 var_TexCoord; void main() { "
										"gl_FragColor = texture(u_Input, var_TexCoord); }");
			BindTexture(scratch.texture);
			UseProgram(copy);
			Uniform1i(GetUniformLocation(copy, "u_Input"), 0);
			glEnable(GL_BLEND);
			glBlendFunc(GL_ONE, GL_ONE);
			Draw(copy, scene);
			glDisable(GL_BLEND);
			Near(Readback(scene)[0], 1550000, "Independent bloom additive composite");
			DeleteProgram(copy);
		}
		DeleteProgram(composite);
		std::cout << "PASS: bloom mip chain/composite/additive pass at 1x1, 2x1 and NPOT sizes\n";
		// Weight samples before addition: the unweighted four-sample sum would
		// overflow even though this constant image's filtered value is finite.
		const float extreme[] = { 1e38f, 1e38f, 1e38f, 1 };
		BindTexture(source);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, extreme);
		GLuint raw =
			Program(root, "uniform sampler2D u_Input; void main() { gl_FragColor = texture(u_Input, vec2(0.5)); }");
		UseProgram(raw);
		Uniform1i(GetUniformLocation(raw, "u_Input"), 0);
		Draw(raw, output);
		finite(Readback(output), "Extreme HDR texture sample is invalid");
		DeleteProgram(raw);
		UseProgram(blur);
		Uniform1i(GetUniformLocation(blur, "u_ScreenMap"), 0);
		Uniform1f(GetUniformLocation(blur, "u_MipLod"), 0);
		Uniform1i(GetUniformLocation(blur, "u_BloomFirstPass"), 0);
		Draw(blur, output);
		finite(Readback(output), "Finite extreme HDR overflowed in Gaussian sum");
		Near(Readback(output)[0], 1e38f, "Gaussian must preserve extreme finite HDR");

		const float invalid = std::numeric_limits<float>::quiet_NaN();
		const float infinity = std::numeric_limits<float>::infinity();
		GLuint meter = Program(root, ShaderSourceFile(root, "postfx/generate_luminance_fp.glsl"));
		GLuint reduce = Program(root, ShaderSourceFile(root, "postfx/downscale_luminance_fp.glsl"));
		// Do not silently replace bad scene radiance with black: retain evidence
		// of an upstream failure in the raw luminance channel for diagnosis.
		for (float bad : { invalid, infinity, -infinity })
		{
			const float pixel[] = { bad, 1e6f, 1e6f, 1 };
			BindTexture(source);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, pixel);
			UseProgram(meter);
			Uniform1i(GetUniformLocation(meter, "u_ScreenMap"), 0);
			Uniform2f(GetUniformLocation(meter, "u_ScreenSizeInv"), 1, 1);
			Draw(meter, output);
			Check(!std::isfinite(Readback(output)[1]), "Raw luminance must not mask invalid scene radiance");
		}
		const float logPixel[] = { -10, 1e6f, 0, 0 };
		BindTexture(source);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_FLOAT, logPixel);
		UseProgram(reduce);
		Uniform1i(GetUniformLocation(reduce, "u_ScreenMap"), 0);
		Uniform1f(GetUniformLocation(reduce, "u_MipLod"), 0);
		Uniform4f(GetUniformLocation(reduce, "u_TexCoordClamp"), 0, 0, 1, 1);
		Draw(reduce, output);
		finite(Readback(output), "Finite luminance reduction produced NaN/Inf");
		Near(Readback(output)[0], -10, "Negative log luminance must survive reduction");
		Near(Readback(output)[1], 1e6f, "Raw HDR luminance must survive reduction");
		for (GLuint program : { blur, meter, reduce })
			DeleteProgram(program);
		std::cout << "PASS: unmasked invalid scene radiance and signed finite HDR luminance reduction\n";

		// Exercise view-dependent production functions directly, without masking
		// invalid results at the postprocessing boundary.
		const std::string libraries = ShaderSourceFile(root, "mathlib.h") + ShaderSourceFile(root, "lightmodel.h") +
									  ShaderSourceFile(root, "cubemap.h") + ShaderSourceFile(root, "parallax.h");
		for (const char *body :
			 { "gl_FragColor = vec4(SafeNormalize(vec3(1e38,0,0), vec3(0,0,1)),1);",
			   "vec3 n = vec3(0,0,1); MaterialData m = MaterialData(0.5,0.0,1.0,1.0); LightingData l = "
			   "ComputeLighting(n, -n, n, vec3(0.5), vec3(1e6), m); gl_FragColor = vec4(l.diffuse + l.specular,1);",
			   "MaterialData m = MaterialData(0.5,0.0,1.0,1.0); LightingData l = ComputeLighting(vec3(0), vec3(0), "
			   "vec3(0), vec3(0.5), vec3(1e6), m); gl_FragColor = vec4(l.diffuse + l.specular,1);",
			   "gl_FragColor = vec4(CubemapBoxParallaxCorrected(vec3(0,1,0), vec3(1,0,0), vec3(0), vec3(-1), "
			   "vec3(1)),1);",
			   "gl_FragColor = vec4(ParallaxOcclusionMap(vec2(0.5), vec3(1,0,0)),1);" })
		{
			GLuint program = Program(root, "#define APPLY_PBS\n" + libraries + "void main() {" + body + "}");
			UseProgram(program);
			Uniform4f(GetUniformLocation(program, "u_ReliefParams"), 1, 1, 0.1f, 1);
			Draw(program, output);
			finite(Readback(output), "Degenerate BRDF/cubemap/parallax produced NaN/Inf");
			DeleteProgram(program);
		}
		std::cout << "PASS: opposed/zero BRDF vectors, parallel cubemap ray and grazing parallax\n";
	}

	void TestBrushBrdf(const std::filesystem::path &root)
	{
		const std::string vertex = R"GLSL(
uniform vec2 u_TestWeights;
uniform vec3 u_TestView;
centroid varying vec2 var_TexDiffuse;
centroid varying vec2 var_TexDetail;
centroid varying vec2 var_TexGlobal;
centroid varying vec3 var_TexLight0;
centroid varying vec3 var_TexLight1;
centroid varying vec3 var_ViewDir;
centroid varying vec3 var_Position;
varying vec3 var_Normal;
void main()
{
    gl_Position = gl_Vertex;
    var_TexDiffuse = var_TexDetail = var_TexGlobal = vec2(0.5);
    var_TexLight0 = vec3(0.25, 0.5, u_TestWeights.x);
    var_TexLight1 = vec3(0.75, 0.5, u_TestWeights.y);
    var_ViewDir = u_TestView;
    var_Position = vec3(0.0);
    var_Normal = vec3(0.0, 0.0, 1.0);
}
)GLSL";
		const float albedoPixel[] = { 0.9f, 0.2f, 0.1f, 1 };
		const float hdrPixels[] = { 0.25f, 0.25f, 0.25f, 1, 0.25f, 0.25f, 0.25f, 1 };
		const float ldrPixels[] = { 1, 1, 1, 1, 1, 1, 1, 1 };
		const float directions[] = { 0.5f, 0.5f, 1, 1, 0.0025f, 0.5f, 0.55f, 1 };
		const float diffuseMaterial[] = { 0, 0, 1, 0 }; // rough dielectric, specular disabled
		const float metalMaterial[] = { 0, 1, 1, 0 };
		Texture albedo(Rgba32F, albedoPixel), hdr(Rgb16F, hdrPixels, 0, 2);
		Texture ldr(Rgba32F, ldrPixels, 0, 2), deluxe(Rgba32F, directions, 0, 2);
		Texture dielectric(Rgba32F, diffuseMaterial), metal(Rgba32F, metalMaterial);
		Target output;
		const auto linear = [](float value)
		{ return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f); };
		constexpr float pi = 3.14159265358979323846f;
		std::array<float, 3> expected;
		for (size_t channel = 0; channel < expected.size(); ++channel)
			expected[channel] = 0.98f * linear(albedoPixel[channel]) / pi;
		const std::string brush = ShaderSourceFile(root, "forward/scene_bmodel_fp.glsl");
		const std::string styles = "#define APPLY_STYLE0\n#define APPLY_STYLE1\n";

		const auto render = [&](GLuint program, const Texture &material, bool hdrInput, float weight0 = 128,
								float weight1 = 0, bool grazingView = false)
		{
			UseProgram(program);
			BindTexture(albedo, 0);
			BindTexture(hdrInput ? hdr : ldr, 1);
			BindTexture(deluxe, 2);
			BindTexture(material, 3);
			Uniform1i(GetUniformLocation(program, "u_ColorMap"), 0);
			Uniform1i(GetUniformLocation(program, "u_LightMap"), 1);
			Uniform1i(GetUniformLocation(program, "u_DeluxeMap"), 2);
			Uniform1i(GetUniformLocation(program, "u_GlossMap"), 3);
			Uniform1f(GetUniformLocation(program, "u_HdrLightmapScale"), 4);
			Uniform1f(GetUniformLocation(program, "u_LightGamma"), 1);
			Uniform1f(GetUniformLocation(program, "u_Smoothness"), 0);
			Uniform4f(GetUniformLocation(program, "u_RenderColor"), 1, 1, 1, 1);
			Uniform2f(GetUniformLocation(program, "u_TestWeights"), weight0, weight1);
			Uniform3f(GetUniformLocation(program, "u_TestView"), grazingView ? 0.995f : 0, 0, grazingView ? 0.1f : 1);
			Draw(program, output);
			return Readback(output);
		};

		for (bool hdrInput : { false, true })
		{
			const std::string mode = hdrInput ? "#define HDR_LIGHTMAP\n" : "";
			for (bool directional : { false, true })
			{
				const std::string direction = directional ? "#define HAS_DELUXEMAP\n" : "";
				GLuint program = Program(
					root, mode + direction + styles + "#define APPLY_PBS\n#define HAS_GLOSSMAP\n" + brush, vertex);
				const auto color = render(program, dielectric, hdrInput);
				for (size_t channel = 0; channel < expected.size(); ++channel)
					Near(color[channel], expected[channel], "PBR must retain colored brush diffuse");
				const auto conductor = render(program, metal, hdrInput);
				for (size_t channel = 0; channel < 3; ++channel)
					Near(conductor[channel], 0, "Metal must not acquire dielectric diffuse");
				const auto dark = render(program, dielectric, hdrInput, 0, 0);
				for (size_t channel = 0; channel < 3; ++channel)
					Near(dark[channel], 0, "Empty lighting must be initialized to zero");
				DeleteProgram(program);

				program = Program(root, mode + direction + styles + "#define APPLY_PBS\n" + brush, vertex);
				const auto defaultMaterial = render(program, dielectric, hdrInput);
				for (size_t channel = 0; channel < expected.size(); ++channel)
					Near(defaultMaterial[channel], expected[channel] + (directional ? 0.02f / (4 * pi) : 0),
						 "PBR default material must retain diffuse color beside its white specular");
				DeleteProgram(program);

				program = Program(root, mode + direction + styles + "#define HAS_GLOSSMAP\n" + brush, vertex);
				const auto legacy = render(program, dielectric, hdrInput);
				for (size_t channel = 0; channel < expected.size(); ++channel)
					Near(legacy[channel], linear(albedoPixel[channel]), "Non-BRDF brush lighting regression");
				DeleteProgram(program);

				program = Program(root,
								  mode + direction + styles +
									  "#define APPLY_PBS\n#define HAS_GLOSSMAP\n#define LIGHTMAP_DEBUG\n" + brush,
								  vertex);
				const auto debug = render(program, metal, hdrInput);
				for (size_t channel = 0; channel < 3; ++channel)
					Near(debug[channel], 1, "Lightmap debug must show unweighted incident light");
				DeleteProgram(program);
			}
		}

		GLuint multiple = Program(
			root,
			styles + "#define HDR_LIGHTMAP\n#define HAS_DELUXEMAP\n#define APPLY_PBS\n#define HAS_GLOSSMAP\n" + brush,
			vertex);
		const auto first = render(multiple, dielectric, true, 128, 0, true);
		const auto second = render(multiple, dielectric, true, 0, 128, true);
		const auto sum = render(multiple, dielectric, true, 128, 128, true);
		for (size_t channel = 0; channel < 3; ++channel)
			Near(sum[channel], first[channel] + second[channel],
				 "Lightstyles must accumulate per-light Fresnel weights");
		const float reversed[] = { directions[4], directions[5], directions[6], directions[7],
								   directions[0], directions[1], directions[2], directions[3] };
		BindTexture(deluxe);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 1, GL_RGBA, GL_FLOAT, reversed);
		const auto reordered = render(multiple, dielectric, true, 128, 128, true);
		for (size_t channel = 0; channel < 3; ++channel)
			Near(reordered[channel], sum[channel], "Lightstyle order must not change diffuse shading");
		DeleteProgram(multiple);
		std::cout << "PASS: colored PBR brush diffuse (HDR/LDR, directional/fallback), metals, debug, zero light and "
					 "lightstyle additivity/order\n";

		// All users of the shared LightingData contract must compile, including
		// studio lightmaps/IBL and decals that previously had the same undefined kD.
		for (const char *name :
			 { "forward/scene_bmodel_fp.glsl", "forward/scene_studio_fp.glsl", "forward/decal_bmodel_fp.glsl",
			   "forward/decal_studio_fp.glsl", "forward/light_bmodel_fp.glsl", "forward/light_studio_fp.glsl" })
		{
			for (const char *variant :
				 { "", "#define HAS_DELUXEMAP\n#define SURFACE_LIGHTING\n#define APPLY_STYLE0\n",
				   "#define HAS_NORMALMAP\n#define REFLECTION_CUBEMAP\n#define PARALLAX_OCCLUSION\n" })
			{
				GLuint shader = Compile(FragmentShader, std::string("#define APPLY_PBS\n#define LIGHT_PROJ\n") +
															variant + ShaderSourceFile(root, name));
				DeleteShader(shader);
			}
		}
		std::cout << "PASS: shared BRDF contract compiles for brush/studio scenes, decals and dynamic lights\n";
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
		const float previous[4] = { 1, 0, 0, 1 };
		Texture history(Rgba32F, previous);
		for (float value : { 100000.0f, 262016.0f, 1000000.0f, 0.0f })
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
			std::cout << "PASS: value " << value << ", luminance " << luminance[1] << ", exposure " << actualExposure
					  << " (blend / 4x MSAA / copy / meter / bloom)\n";
		}

		// Exercise the production lightmap sampler, retaining scaled RGB16F input.
		const std::string fetch = Read(root / "texfetch.h");
		const size_t begin = fetch.find("#if defined( HDR_LIGHTMAP )");
		const size_t end = fetch.find("vec3 deluxemap2D", begin);
		Check(begin != std::string::npos && end != std::string::npos, "Cannot locate production HDR sampler");
		GLuint decode = Program(
			root,
			"#define HDR_LIGHTMAP\n" + fetch.substr(begin, end - begin) +
				"uniform sampler2D u_Input; void main() { gl_FragColor = lightmap2D(u_Input, vec2(0.5), 1.0); }\n");
		const float encoded[4] = { 25000, 25000, 25000, 1 };
		Texture lightmap(Rgb16F, encoded);
		UseProgram(decode);
		BindTexture(lightmap);
		Uniform1i(GetUniformLocation(decode, "u_Input"), 0);
		Uniform1f(GetUniformLocation(decode, "u_HdrLightmapScale"), 4);
		Draw(decode, scene);
		Near(Readback(scene)[0], 100000, "RGB16F lightmap decode into FP32", 0.001f);
		std::cout << "PASS: scaled RGB16F lightmap restores >65504 in an FP32 render target\n";
		for (GLuint program : { solid, meter, exposure, bloom, decode })
			DeleteProgram(program);
		TestBrushBrdf(root);
		TestNumericalSafety(root);
		TestExposureAdaptation(root);
		TestHdrProbeShaders(root);
		TestHdrVertexLighting(root);
	}
	catch (const std::exception &error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
