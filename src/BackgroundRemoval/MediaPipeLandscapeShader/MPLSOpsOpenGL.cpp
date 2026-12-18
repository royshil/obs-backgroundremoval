// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "MPLSOpsOpenGL.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCodeGLSL.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSLayers.hpp>

// A pass: the body of the function pass() of a program named <name>, as the pixel shader PS_<name> of the technique
// <name> in MPLSOpsEffect.cpp. The name is a string literal. MPLS_GLSL_PASSES() (MPLSCodeGLSL.hpp) expands to one per
// pass.
#define MPLS_GLSL_PASS(name, body) PassSource{name, body},

namespace BackgroundRemoval
{

namespace
{

/// Throws std::runtime_error naming what when OpenGL has recorded an error.
void throwIfOpenGLError(const char *what)
{
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR)
    {
        char code[16];
        std::snprintf(code, sizeof(code), "0x%04X", error);
        throw std::runtime_error(std::string(what) + ": OpenGL error " + code);
    }
}

using MPLSDetail::MPLSLayers::kGateMlps;
using MPLSDetail::MPLSLayers::kLayers;
using MPLSDetail::MPLSLayers::kLayerWeights;
using MPLSDetail::MPLSLayers::LayerOp;
using MPLSDetail::MPLSLayers::LayerTextureShape;
using MPLSDetail::MPLSLayers::LayerWeights;
using MPLSDetail::MPLSLayers::textureShapeOf;

/// A program: its name and the body of its function pass().
struct PassSource
{
    const char *name;
    const char *body;
};

/// The vertex shader of every pass: gs_draw_sprite(), a strip of two triangles over the target, with uv 0 at its first
/// texel, row 0, and 1 at its last, so that the rows of the targets are in the order the CPU writes and reads them.
constexpr char kVertexShader[] = R"GLSL(#version 410 core
out vec2 v_uv;

void main()
{
	vec2 uv = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
	v_uv = uv;
	gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

// The uniforms of MPLSOpsEffect.cpp as libobs-opengl declares them, at the units MPLSOpsOpenGL binds them to, v_uv as
// the vertex shader passes it, and the output. A fragment shader is these, MPLSCodeGLSL::kFunctions, then kMainBegin,
// the body of its pass() and kMainEnd.
// clang-format off
constexpr char kDeclarations[] = R"GLSL(#version 410 core
in vec2 v_uv;
out vec4 o_color;

uniform sampler2D tensor;
uniform sampler2D scale;
uniform sampler2D tensorB;
uniform sampler2D scaleB;
uniform sampler2D tensorR;
uniform sampler2D weights;
uniform sampler2D bias;
uniform sampler2D weightsE;
uniform sampler2D biasE;
)GLSL";

constexpr char kMainBegin[] = R"GLSL(vec4 pass()
{
)GLSL";

constexpr char kMainEnd[] = R"GLSL(}

void main()
{
	o_color = pass();
}
)GLSL";
// clang-format on

/// The programs, generated from the X-macros as MPLSOpsEffect.cpp generates its techniques.
constexpr PassSource kPasses[] = {MPLS_GLSL_PASSES()};

/// The programs of the steps of a ReduceMean pass over A of width x height x slices, or over A + B: mean for one drawn
/// in one pass, or columnSum and rowMean for one drawn in two.
struct MeanSpec
{
    const char *mean;
    const char *columnSum;
    const char *rowMean;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t slices;
    bool addsB;
};

#define MPLS_GL_MEAN_SPEC_OnePass(kind, width, height, slices)                                                         \
    MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean), nullptr, nullptr
#define MPLS_GL_MEAN_SPEC_TwoPasses(kind, width, height, slices)                                                       \
    nullptr, MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                              \
        MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean)
#define MPLS_GL_MEAN_SPEC(kind, width, height, slices, passes)                                                         \
    MeanSpec{MPLS_GL_MEAN_SPEC_##passes(kind, width, height, slices), width, height, slices,                           \
             MPLSDetail::MPLSLayers::MeanKind::kind == MPLSDetail::MPLSLayers::MeanKind::MeanAddB},

/// The ReduceMean passes, as MPLS_MEANS lists them.
constexpr MeanSpec kMeans[] = {MPLS_MEANS(MPLS_GL_MEAN_SPEC)};

#undef MPLS_GL_MEAN_SPEC
#undef MPLS_GL_MEAN_SPEC_TwoPasses
#undef MPLS_GL_MEAN_SPEC_OnePass

#define MPLS_GL_GATE_MLP_NAME(reduce, expand, slices, hiddenSlices, outputSlices) MPLS_GATE_MLP_TECHNIQUE(expand),

/// The programs of the gates drawn in one pass, as MPLS_GATE_MLPS lists them, in the order of kGateMlps.
constexpr const char *kGateMlpPasses[] = {MPLS_GATE_MLPS(MPLS_GL_GATE_MLP_NAME)};

#undef MPLS_GL_GATE_MLP_NAME

static_assert(std::size(kGateMlpPasses) == kGateMlps.size());

/// The texture units of the programs, and the names of their samplers.
enum TextureUnit : GLuint
{
    kTensor = 0,
    kScale,
    kTensorB,
    kScaleB,
    kTensorR,
    kWeights,
    kBias,
    kWeightsE,
    kBiasE,
    kTextureUnitCount,
};

constexpr std::array<const char *, kTextureUnitCount> kSamplerNames = {
    "tensor", "scale", "tensorB", "scaleB", "tensorR", "weights", "bias", "weightsE", "biasE",
};

auto compileShader(GLenum type, const std::string &source, std::string_view name) -> GLuint
{
    const GLuint shader = glCreateShader(type);
    const char *const text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<std::size_t>(length > 0 ? length : 1), '\0');
        glGetShaderInfoLog(shader, length, nullptr, log.data());
        glDeleteShader(shader);
        throw std::runtime_error("Failed to compile the MediaPipeLandscape OpenGL pass " + std::string(name) + ": " +
                                 log);
    }
    return shader;
}

// MARK: - Compositor

/// Whether the current context has the extension.
auto hasOpenGLExtension(const char *name) noexcept -> bool
{
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint index = 0; index < count; ++index)
    {
        const auto *const extension =
            reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(index)));
        if (extension && std::strcmp(extension, name) == 0)
        {
            return true;
        }
    }
    return false;
}

/// One triangle that covers the target, with uv 0 at its first texel, row 0, and 1 past its last, as gs_draw_sprite()
/// under the projection of the target, so that the rows of the images are in the order the CPU writes and reads them.
constexpr char kCompositorVertexShader[] = R"GLSL(#version 410 core
out vec2 v_uv;

void main()
{
	vec2 uv = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
	v_uv = uv;
	gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

/// The pixel shaders of MPLSCompositorCodeHLSL.hpp, ported one to one: the same taps, weights and order of the sums.
/// Each program defines one of the PASS_ macros and takes main() from it.
constexpr char kFragmentShader[] = R"GLSL(
in vec2 v_uv;
out vec4 o_color;

uniform sampler2D image;
uniform sampler2D blurred;
uniform sampler2D mask;
uniform sampler2D probability;
uniform sampler2D guide;
uniform sampler2D background;

uniform vec2 halfPixel;
uniform float threshold;
uniform int maskWidth;
uniform int maskHeight;
uniform float strength;
uniform float focusPoint;
uniform float levelOffset;
uniform float levelScale;
uniform float eps;
uniform float boxRadius;
uniform vec4 backgroundRegion;

float foregroundAt(vec2 uv)
{
	return step(threshold, texture(mask, uv).r);
}

vec4 boxMean(vec2 uv, int stepX, int stepY)
{
	int x = int(uv.x * float(maskWidth));
	int y = int(uv.y * float(maskHeight));
	vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
	float count = 0.0;
	int radius = int(boxRadius);
	for (int d = -radius; d <= radius; d++) {
		int tx = x + d * stepX;
		int ty = y + d * stepY;
		float inside = (tx >= 0 && tx < maskWidth && ty >= 0 && ty < maskHeight) ? 1.0 : 0.0;
		ivec2 coords = ivec2(clamp(tx, 0, maskWidth - 1), clamp(ty, 0, maskHeight - 1));
		sum += texelFetch(guide, coords, 0) * inside;
		count += inside;
	}
	return sum / count;
}

float foregroundProbability(vec2 uv)
{
	float m = texture(mask, uv).r;
	float below = 0.5 * m / max(threshold, 1.0e-6);
	float above = 0.5 + 0.5 * (m - threshold) / max(1.0 - threshold, 1.0e-6);
	return mix(below, above, step(threshold, m));
}

float fragmentStrength(vec2 uv)
{
	float foreground = foregroundProbability(uv);
	return strength * (foreground * focusPoint + (1.0 - foreground) * (1.0 - focusPoint));
}

vec4 straightAlpha(vec4 premultiplied)
{
	premultiplied.rgb *= (premultiplied.a > 0.0) ? (1.0 / premultiplied.a) : 0.0;
	return premultiplied;
}

vec4 dualUpsample(vec2 uv)
{
	vec4 sum = texture(blurred, uv + vec2(-halfPixel.x * 2.0, 0.0));
	sum += texture(blurred, uv + vec2(-halfPixel.x, halfPixel.y)) * 2.0;
	sum += texture(blurred, uv + vec2(0.0, halfPixel.y * 2.0));
	sum += texture(blurred, uv + vec2(halfPixel.x, halfPixel.y)) * 2.0;
	sum += texture(blurred, uv + vec2(halfPixel.x * 2.0, 0.0));
	sum += texture(blurred, uv + vec2(halfPixel.x, -halfPixel.y)) * 2.0;
	sum += texture(blurred, uv + vec2(0.0, -halfPixel.y * 2.0));
	sum += texture(blurred, uv + vec2(-halfPixel.x, -halfPixel.y)) * 2.0;
	return sum / 12.0;
}

float levelWeight(float t)
{
	return clamp((t * (2.0 * t * t + 1.0) - levelOffset) * levelScale, 0.0, 1.0);
}

#if defined(PASS_REFINE_MASK)
void main()
{
	int x = int(v_uv.x * float(maskWidth));
	int y = int(v_uv.y * float(maskHeight));
	float foreground = 0.0;
	float count = 0.0;
	for (int dy = -2; dy <= 2; dy++) {
		for (int dx = -2; dx <= 2; dx++) {
			int tx = x + dx;
			int ty = y + dy;
			float inside = (tx >= 0 && tx < maskWidth && ty >= 0 && ty < maskHeight) ? 1.0 : 0.0;
			ivec2 coords = ivec2(clamp(tx, 0, maskWidth - 1), clamp(ty, 0, maskHeight - 1));
			foreground += step(threshold, texelFetch(probability, coords, 0).r) * inside;
			count += inside;
		}
	}
	float share = foreground / count;
	o_color = vec4(share, share, share, 1.0);
}
#elif defined(PASS_COPY_MASK)
void main()
{
	float foreground = texture(probability, v_uv).r;
	o_color = vec4(foreground, foreground, foreground, 1.0);
}
#elif defined(PASS_GUIDE)
void main()
{
	float luma = dot(texture(image, v_uv).rgb, vec3(0.2126, 0.7152, 0.0722));
	float foreground = step(threshold, texture(probability, v_uv).r);
	o_color = vec4(luma, foreground, luma * foreground, luma * luma);
}
#elif defined(PASS_BOX_FILTER_HORIZONTAL)
void main()
{
	o_color = boxMean(v_uv, 1, 0);
}
#elif defined(PASS_BOX_FILTER_VERTICAL)
void main()
{
	o_color = boxMean(v_uv, 0, 1);
}
#elif defined(PASS_GUIDED_COEFFICIENTS)
void main()
{
	int x = int(v_uv.x * float(maskWidth));
	int y = int(v_uv.y * float(maskHeight));
	vec4 means = texelFetch(guide, ivec2(x, y), 0);
	// Rounding can make the variance of a flat window slightly negative, so it is held at 0.
	float variance = max(means.w - means.x * means.x, 0.0);
	float covariance = means.z - means.x * means.y;
	float a = covariance / (variance + eps);
	float b = means.y - a * means.x;
	o_color = vec4(a, b, 0.0, 1.0);
}
#elif defined(PASS_GUIDED_FINALIZE)
void main()
{
	vec4 coefficients = texture(guide, v_uv);
	float luma = dot(texture(image, v_uv).rgb, vec3(0.2126, 0.7152, 0.0722));
	float q = clamp(coefficients.r * luma + coefficients.g, 0.0, 1.0);
	o_color = vec4(q, q, q, 1.0);
}
#elif defined(PASS_REPLACE_BACKGROUND)
void main()
{
	vec2 uv = v_uv;
	vec4 person = texture(image, uv) * step(threshold, texture(mask, uv).r);
	vec4 backdrop = texture(background, uv * backgroundRegion.xy + backgroundRegion.zw);
	o_color = person + backdrop * (1.0 - person.a);
}
#elif defined(PASS_REMOVE_BACKGROUND)
void main()
{
	o_color = straightAlpha(texture(image, v_uv)) * foregroundAt(v_uv);
}
#elif defined(PASS_DOWNSAMPLE)
void main()
{
	vec2 uv = v_uv;
	vec4 sum = texture(image, uv) * 4.0;
	sum += texture(image, uv - halfPixel);
	sum += texture(image, uv + halfPixel);
	sum += texture(image, uv + vec2(halfPixel.x, -halfPixel.y));
	sum += texture(image, uv - vec2(halfPixel.x, -halfPixel.y));
	o_color = sum / 8.0;
}
#elif defined(PASS_UPSAMPLE)
void main()
{
	vec2 uv = v_uv;
	o_color = mix(texture(image, uv), dualUpsample(uv), levelWeight(fragmentStrength(uv)));
}
#elif defined(PASS_DRAW_FRAME)
void main()
{
	o_color = straightAlpha(texture(image, v_uv));
}
#elif defined(PASS_DRAW_BLURRED)
void main()
{
	vec2 uv = v_uv;
	o_color = straightAlpha(mix(texture(image, uv), texture(blurred, uv), levelWeight(fragmentStrength(uv))));
}
#endif
)GLSL";

/// The parameters of the programs: the uniforms of kFragmentShader.
struct Params
{
    std::array<float, 2> halfPixel = {0.0F, 0.0F};
    float threshold = 0.0F;
    std::int32_t maskWidth = 0;
    std::int32_t maskHeight = 0;
    float strength = 0.0F;
    float focusPoint = 0.0F;
    float levelOffset = 0.0F;
    float levelScale = 0.0F;
    float eps = 0.0F;
    float boxRadius = 0.0F;
    std::array<float, 4> backgroundRegion = {0.0F, 0.0F, 0.0F, 0.0F};
};

/// The texture units of the programs, and the names of their samplers.
enum CompositorTextureUnit : GLuint
{
    kImage = 0,
    kBlurred,
    kMask,
    kProbability,
    kGuide,
    kBackground,
    kCompositorTextureUnitCount,
};

constexpr std::array<const char *, kCompositorTextureUnitCount> kCompositorSamplerNames = {
    "image", "blurred", "mask", "probability", "guide", "background"};

auto glImage(const MPLSCompositorOps::Image &image) noexcept -> const MPLSOpsOpenGL::GLImage &
{
    return static_cast<const MPLSOpsOpenGL::GLImage &>(image);
}

} // namespace

struct MPLSOpsOpenGL::Impl
{
    /// A packed tensor in an RGBA32F texture, its slices side by side, as in MPLSOpsEffect, and the framebuffer that
    /// draws into it.
    struct GLTensor final : Tensor
    {
        GLuint texture = 0;
        GLuint framebuffer = 0;
    };

    /// The weight and bias textures of a layer, and its program.
    struct LayerResources
    {
        GLuint weights = 0;
        GLuint bias = 0;
        GLuint program = 0;
    };

    /// The programs of the steps of a ReduceMean pass: mean, or 0 and columnSum and rowMean.
    struct MeanPass
    {
        MeanSpec spec;
        GLuint mean = 0;
        GLuint columnSum = 0;
        GLuint rowMean = 0;
    };

    /// The textures of one pass, one per texture unit; 0 for the ones it does not read.
    struct PassTextures
    {
        GLuint tensor = 0;
        GLuint scale = 0;
        GLuint tensorB = 0;
        GLuint scaleB = 0;
        GLuint tensorR = 0;
        GLuint weights = 0;
        GLuint bias = 0;
        GLuint weightsE = 0;
        GLuint biasE = 0;
    };

    GLuint vertexShader = 0;
    GLuint vertexArray = 0;
    /// The programs by name, as kPasses names them.
    std::unordered_map<std::string_view, GLuint> programs;
    /// Bound to the texture units that a pass does not read.
    GLuint unused = 0;
    std::vector<GLuint> textures;
    std::vector<LayerResources> layers;
    std::vector<MeanPass> means;
    /// The program of the gate drawn in one pass whose expand is the layer, indexed as kLayers, or 0.
    std::vector<GLuint> gateMlps;
    GLTensor input;
    /// The foreground probability, kModelWidth x kModelHeight in R8, as the probability texture of MPLSOpsEffect.
    GLTensor probability;
    /// Intermediate tensors in program order, as in MPLSOpsEffect.
    std::deque<GLTensor> tensors;
    std::size_t nextTensor = 0;
    bool inFrame = false;

    /// A GL_TIME_ELAPSED query around the passes of a frame. The OpenGL of macOS on Apple GPUs times only whole command
    /// buffers: GL_TIMESTAMP reads 0, and a query around one pass reads 0 for most passes, even flushed after each.
    GLuint frameQuery = 0;
    double frameMilliseconds = 0.0;

    ~Impl() noexcept
    {
        for (const GLTensor &tensor : tensors)
        {
            glDeleteFramebuffers(1, &tensor.framebuffer);
        }
        glDeleteFramebuffers(1, &probability.framebuffer);
        glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
        for (const auto &[name, program] : programs)
        {
            glDeleteProgram(program);
        }
        glDeleteShader(vertexShader);
        glDeleteVertexArrays(1, &vertexArray);
        glDeleteQueries(1, &frameQuery);
    }

    /// A texture of the format, read with texelFetch(), so without mipmaps or filtering, holding pixels if given.
    auto makeTexture(GLenum internalFormat, GLenum format, GLenum type, std::uint32_t width, std::uint32_t height,
                     const void *pixels = nullptr) -> GLuint
    {
        GLuint texture = 0;
        glGenTextures(1, &texture);
        textures.push_back(texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internalFormat), static_cast<GLsizei>(width),
                     static_cast<GLsizei>(height), 0, format, type, pixels);
        glBindTexture(GL_TEXTURE_2D, 0);
        if (glGetError() != GL_NO_ERROR)
        {
            throw std::runtime_error("Failed to create a MediaPipeLandscape OpenGL texture");
        }
        return texture;
    }

    static auto makeFramebuffer(GLuint texture) -> GLuint
    {
        GLuint framebuffer = 0;
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (status != GL_FRAMEBUFFER_COMPLETE)
        {
            throw std::runtime_error("A MediaPipeLandscape OpenGL target is incomplete");
        }
        return framebuffer;
    }

    auto makeProgram(const PassSource &source) -> GLuint
    {
        const GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER,
                                                    std::string(kDeclarations) + MPLSDetail::MPLSCodeGLSL::kFunctions +
                                                        kMainBegin + source.body + kMainEnd,
                                                    source.name);
        const GLuint program = glCreateProgram();
        glAttachShader(program, vertexShader);
        glAttachShader(program, fragmentShader);
        glLinkProgram(program);
        glDetachShader(program, fragmentShader);
        glDeleteShader(fragmentShader);
        GLint linked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE)
        {
            glDeleteProgram(program);
            throw std::runtime_error(std::string("Failed to link the MediaPipeLandscape OpenGL pass ") + source.name);
        }
        // The samplers read the texture units of their names, as the passes are drawn.
        glUseProgram(program);
        for (GLuint unit = 0; unit < kTextureUnitCount; ++unit)
        {
            const GLint location = glGetUniformLocation(program, kSamplerNames[unit]);
            if (location >= 0)
            {
                glUniform1i(location, static_cast<GLint>(unit));
            }
        }
        glUseProgram(0);
        return program;
    }

    auto program(const char *name) const -> GLuint
    {
        const auto found = programs.find(name);
        if (found == programs.end())
        {
            throw std::runtime_error(std::string("No MediaPipeLandscape OpenGL pass ") + name);
        }
        return found->second;
    }

    auto allocate(std::uint32_t width, std::uint32_t height, std::uint32_t slices) -> const GLTensor &
    {
        if (nextTensor == tensors.size())
        {
            GLTensor tensor;
            tensor.texture = makeTexture(GL_RGBA32F, GL_RGBA, GL_FLOAT, width * slices, height);
            tensor.framebuffer = makeFramebuffer(tensor.texture);
            tensor.width = width;
            tensor.height = height;
            tensor.slices = slices;
            tensors.push_back(tensor);
        }

        const GLTensor &tensor = tensors[nextTensor++];
        if (tensor.width != width || tensor.height != height || tensor.slices != slices)
        {
            throw std::logic_error("MediaPipeLandscape tensor allocation sequence changed");
        }
        return tensor;
    }

    /// Draws a pass into the whole target, as the OpenGL renderer of OBS Studio draws gs_draw_sprite(): the target
    /// bound to a framebuffer, the textures to their units, and a strip of two triangles over it.
    void draw(GLuint program, const GLTensor &target, std::uint32_t targetWidth, std::uint32_t targetHeight,
              const PassTextures &passTextures)
    {
        if (!inFrame)
        {
            throw std::logic_error("A MediaPipeLandscape pass was run outside a frame");
        }
        glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
        glViewport(0, 0, static_cast<GLsizei>(targetWidth), static_cast<GLsizei>(targetHeight));
        glUseProgram(program);
        const std::array<GLuint, kTextureUnitCount> bound = {
            passTextures.tensor,  passTextures.scale, passTextures.tensorB,  passTextures.scaleB, passTextures.tensorR,
            passTextures.weights, passTextures.bias,  passTextures.weightsE, passTextures.biasE,
        };
        for (GLuint unit = 0; unit < kTextureUnitCount; ++unit)
        {
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(GL_TEXTURE_2D, bound[unit] ? bound[unit] : unused);
        }
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    void draw(GLuint program, const GLTensor &target, const PassTextures &passTextures)
    {
        draw(program, target, target.width * target.slices, target.height, passTextures);
    }

    auto meanPass(const Layer &reader, const Tensor &a, bool addsB) const -> const MeanPass &
    {
        for (const MeanPass &pass : means)
        {
            if (pass.spec.width == a.width && pass.spec.height == a.height && pass.spec.slices == a.slices &&
                pass.spec.addsB == addsB)
            {
                return pass;
            }
        }
        throw MPLSLayerError(MPLSLayerError::Reason::kNoMeanPassOfShape, reader.name);
    }

    static auto textureOf(const Tensor *tensor) noexcept -> GLuint
    {
        return tensor ? static_cast<const GLTensor *>(tensor)->texture : 0;
    }
};

struct MPLSOpsOpenGL::CompositorImpl
{
    /// A program and the locations of its uniforms.
    struct Program
    {
        GLuint id = 0;
        GLint halfPixel = -1;
        GLint threshold = -1;
        GLint maskWidth = -1;
        GLint maskHeight = -1;
        GLint strength = -1;
        GLint focusPoint = -1;
        GLint levelOffset = -1;
        GLint levelScale = -1;
        GLint eps = -1;
        GLint boxRadius = -1;
        GLint backgroundRegion = -1;
    };

    /// Whether a pass reads colour as it is stored and writes it so, reads it decoded from sRGB and writes it encoded
    /// with blending, as the draws do, or reads it decoded and writes it encoded without blending, as a pass that
    /// makes a frame does.
    enum class Space
    {
        kRaw,
        kLinear,
        kEncoded,
    };

    GLuint vertexArray = 0;
    GLuint framebuffer = 0;
    /// Bilinear, clamped samplers that read sRGB textures as they are stored and decoded.
    GLuint rawSampler = 0;
    GLuint decodingSampler = 0;
    Program refineMask;
    Program copyMask;
    Program guideInputs;
    Program boxFilterHorizontal;
    Program boxFilterVertical;
    Program guidedCoefficients;
    Program guidedFinalize;
    Program downsample;
    Program upsample;
    Program replaceBackground;
    Program removeBackground;
    Program drawFrame;
    Program drawBlurred;

    GLuint output = 0;
    GLenum outputTarget = GL_TEXTURE_2D;
    std::array<float, 4> clearColor{};
    bool outputCleared = false;

    ~CompositorImpl() noexcept
    {
        for (const Program *program :
             {&refineMask, &copyMask, &guideInputs, &boxFilterHorizontal, &boxFilterVertical, &guidedCoefficients,
              &guidedFinalize, &downsample, &upsample, &replaceBackground, &removeBackground, &drawFrame, &drawBlurred})
        {
            glDeleteProgram(program->id);
        }
        glDeleteSamplers(1, &rawSampler);
        glDeleteSamplers(1, &decodingSampler);
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteVertexArrays(1, &vertexArray);
    }

    static auto makeProgram(GLuint vertexShader, const char *pass) -> Program
    {
        const GLuint fragmentShader = compileShader(
            GL_FRAGMENT_SHADER, std::string("#version 410 core\n#define ") + pass + "\n" + kFragmentShader, pass);
        Program program;
        program.id = glCreateProgram();
        glAttachShader(program.id, vertexShader);
        glAttachShader(program.id, fragmentShader);
        glLinkProgram(program.id);
        glDetachShader(program.id, fragmentShader);
        glDeleteShader(fragmentShader);
        GLint linked = GL_FALSE;
        glGetProgramiv(program.id, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE)
        {
            glDeleteProgram(program.id);
            throw std::runtime_error(std::string("Failed to link the mask compositor OpenGL pass ") + pass);
        }
        glUseProgram(program.id);
        for (GLuint unit = 0; unit < kCompositorTextureUnitCount; ++unit)
        {
            const GLint location = glGetUniformLocation(program.id, kCompositorSamplerNames[unit]);
            if (location >= 0)
            {
                glUniform1i(location, static_cast<GLint>(unit));
            }
        }
        glUseProgram(0);
        program.halfPixel = glGetUniformLocation(program.id, "halfPixel");
        program.threshold = glGetUniformLocation(program.id, "threshold");
        program.maskWidth = glGetUniformLocation(program.id, "maskWidth");
        program.maskHeight = glGetUniformLocation(program.id, "maskHeight");
        program.strength = glGetUniformLocation(program.id, "strength");
        program.focusPoint = glGetUniformLocation(program.id, "focusPoint");
        program.levelOffset = glGetUniformLocation(program.id, "levelOffset");
        program.levelScale = glGetUniformLocation(program.id, "levelScale");
        program.eps = glGetUniformLocation(program.id, "eps");
        program.boxRadius = glGetUniformLocation(program.id, "boxRadius");
        program.backgroundRegion = glGetUniformLocation(program.id, "backgroundRegion");
        return program;
    }

    static auto makeSampler(GLint decode) -> GLuint
    {
        GLuint sampler = 0;
        glGenSamplers(1, &sampler);
        glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(sampler, GL_TEXTURE_SRGB_DECODE_EXT, decode);
        return sampler;
    }

    /// Draws one pass that covers target, of width x height, with the textures and the params. The first draw into the
    /// output clears it.
    void draw(const Program &program, GLuint target, std::uint32_t width, std::uint32_t height, Space space,
              const Params &params, GLuint image, GLuint blurred, GLuint mask, GLuint probability, GLuint guide = 0,
              GLuint background = 0) noexcept
    {
        if (!target)
        {
            return;
        }
        const GLenum textureTarget = target == output ? outputTarget : GL_TEXTURE_2D;
        glBindVertexArray(vertexArray);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, textureTarget, target, 0);
        glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_SCISSOR_TEST);
        if (space == Space::kLinear)
        {
            glEnable(GL_FRAMEBUFFER_SRGB);
            if (target == output && !outputCleared)
            {
                glDisable(GL_BLEND);
                glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
                glClear(GL_COLOR_BUFFER_BIT);
                outputCleared = true;
            }
            // The blend of a filter in OBS: by the source alpha, for the colour and the alpha alike.
            glEnable(GL_BLEND);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        else if (space == Space::kEncoded)
        {
            glEnable(GL_FRAMEBUFFER_SRGB);
            glDisable(GL_BLEND);
        }
        else
        {
            glDisable(GL_FRAMEBUFFER_SRGB);
            glDisable(GL_BLEND);
        }

        glUseProgram(program.id);
        glUniform2f(program.halfPixel, params.halfPixel[0], params.halfPixel[1]);
        glUniform1f(program.threshold, params.threshold);
        glUniform1i(program.maskWidth, params.maskWidth);
        glUniform1i(program.maskHeight, params.maskHeight);
        glUniform1f(program.strength, params.strength);
        glUniform1f(program.focusPoint, params.focusPoint);
        glUniform1f(program.levelOffset, params.levelOffset);
        glUniform1f(program.levelScale, params.levelScale);
        glUniform1f(program.eps, params.eps);
        glUniform1f(program.boxRadius, params.boxRadius);
        glUniform4f(program.backgroundRegion, params.backgroundRegion[0], params.backgroundRegion[1],
                    params.backgroundRegion[2], params.backgroundRegion[3]);

        const std::array<GLuint, kCompositorTextureUnitCount> textures = {image,       blurred, mask,
                                                                          probability, guide,   background};
        const GLuint sampler = space == Space::kRaw ? rawSampler : decodingSampler;
        for (GLuint unit = 0; unit < kCompositorTextureUnitCount; ++unit)
        {
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(GL_TEXTURE_2D, textures[unit]);
            glBindSampler(unit, sampler);
        }
        glDrawArrays(GL_TRIANGLES, 0, 3);

        for (GLuint unit = 0; unit < kCompositorTextureUnitCount; ++unit)
        {
            glBindSampler(unit, 0);
        }
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, textureTarget, 0, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDisable(GL_FRAMEBUFFER_SRGB);
        glDisable(GL_BLEND);
    }
};

MPLSOpsOpenGL::MPLSOpsOpenGL() : impl_(std::make_unique<Impl>()), compositor_(std::make_unique<CompositorImpl>())
{
    Impl &impl = *impl_;
    glGenVertexArrays(1, &impl.vertexArray);
    glGenQueries(1, &impl.frameQuery);
    impl.vertexShader = compileShader(GL_VERTEX_SHADER, kVertexShader, "VSDefault");
    for (const PassSource &source : kPasses)
    {
        impl.programs.emplace(source.name, impl.makeProgram(source));
    }
    const float zero[4] = {};
    impl.unused = impl.makeTexture(GL_RGBA32F, GL_RGBA, GL_FLOAT, 1, 1, zero);

    // One program and one weight and bias texture per layer. Weights are RGBA16F, which holds them exactly, as in
    // MPLSOpsEffect; the generated arrays are rows of IEEE half texels without padding.
    impl.layers.reserve(kLayers.size());
    for (std::size_t index = 0; index < kLayers.size(); ++index)
    {
        const char *const name = kLayers[index].name.data();
        const LayerTextureShape shape = textureShapeOf(kLayers[index]);
        const LayerWeights &layerWeights = kLayerWeights[index];
        Impl::LayerResources resources;
        try
        {
            resources.weights = impl.makeTexture(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, shape.weightsWidth,
                                                 shape.weightsHeight, layerWeights.weights.data());
            resources.bias =
                impl.makeTexture(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, shape.biasWidth, 1, layerWeights.bias.data());
        }
        catch (const std::runtime_error &)
        {
            throw MPLSLayerError(MPLSLayerError::Reason::kWeightTexturesNotCreated, name);
        }
        resources.program = impl.program(name);
        impl.layers.push_back(resources);
    }

    impl.means.reserve(std::size(kMeans));
    for (const MeanSpec &spec : kMeans)
    {
        impl.means.push_back(Impl::MeanPass{
            .spec = spec,
            .mean = spec.mean ? impl.program(spec.mean) : 0,
            .columnSum = spec.columnSum ? impl.program(spec.columnSum) : 0,
            .rowMean = spec.rowMean ? impl.program(spec.rowMean) : 0,
        });
    }

    impl.gateMlps.assign(kLayers.size(), 0);
    for (std::size_t index = 0; index < std::size(kGateMlpPasses); ++index)
    {
        impl.gateMlps[kGateMlps[index].expand] = impl.program(kGateMlpPasses[index]);
    }

    // The input is 8 bits per channel, as the BGRA render target that MPLSOpsEffect draws the frame into; the passes
    // read it as RGBA floats in [0, 1].
    impl.input.texture = impl.makeTexture(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kModelWidth, kModelHeight);
    impl.input.width = kModelWidth;
    impl.input.height = kModelHeight;
    impl.input.slices = 1;
    impl.probability.texture = impl.makeTexture(GL_R8, GL_RED, GL_UNSIGNED_BYTE, kModelWidth, kModelHeight);
    impl.probability.framebuffer = Impl::makeFramebuffer(impl.probability.texture);
    impl.probability.width = kModelWidth;
    impl.probability.height = kModelHeight;
    impl.probability.slices = 1;
    throwIfOpenGLError("Failed to set up the MediaPipeLandscape OpenGL passes");
    createCompositorPasses();
}

void MPLSOpsOpenGL::createCompositorPasses()
{
    if (!hasOpenGLExtension("GL_EXT_texture_sRGB_decode"))
    {
        throw std::runtime_error("The OpenGL context has no GL_EXT_texture_sRGB_decode");
    }
    CompositorImpl &impl = *compositor_;
    glGenVertexArrays(1, &impl.vertexArray);
    glGenFramebuffers(1, &impl.framebuffer);
    impl.rawSampler = CompositorImpl::makeSampler(GL_SKIP_DECODE_EXT);
    impl.decodingSampler = CompositorImpl::makeSampler(GL_DECODE_EXT);

    const GLuint vertexShader =
        compileShader(GL_VERTEX_SHADER, kCompositorVertexShader, "the compositor vertex shader");
    try
    {
        impl.refineMask = CompositorImpl::makeProgram(vertexShader, "PASS_REFINE_MASK");
        impl.copyMask = CompositorImpl::makeProgram(vertexShader, "PASS_COPY_MASK");
        impl.guideInputs = CompositorImpl::makeProgram(vertexShader, "PASS_GUIDE");
        impl.boxFilterHorizontal = CompositorImpl::makeProgram(vertexShader, "PASS_BOX_FILTER_HORIZONTAL");
        impl.boxFilterVertical = CompositorImpl::makeProgram(vertexShader, "PASS_BOX_FILTER_VERTICAL");
        impl.guidedCoefficients = CompositorImpl::makeProgram(vertexShader, "PASS_GUIDED_COEFFICIENTS");
        impl.guidedFinalize = CompositorImpl::makeProgram(vertexShader, "PASS_GUIDED_FINALIZE");
        impl.downsample = CompositorImpl::makeProgram(vertexShader, "PASS_DOWNSAMPLE");
        impl.upsample = CompositorImpl::makeProgram(vertexShader, "PASS_UPSAMPLE");
        impl.replaceBackground = CompositorImpl::makeProgram(vertexShader, "PASS_REPLACE_BACKGROUND");
        impl.removeBackground = CompositorImpl::makeProgram(vertexShader, "PASS_REMOVE_BACKGROUND");
        impl.drawFrame = CompositorImpl::makeProgram(vertexShader, "PASS_DRAW_FRAME");
        impl.drawBlurred = CompositorImpl::makeProgram(vertexShader, "PASS_DRAW_BLURRED");
    }
    catch (...)
    {
        glDeleteShader(vertexShader);
        throw;
    }
    glDeleteShader(vertexShader);
    throwIfOpenGLError("Failed to set up the mask compositor OpenGL passes");
}

MPLSOpsOpenGL::~MPLSOpsOpenGL() noexcept = default;

void MPLSOpsOpenGL::setInput(const std::uint8_t *rgba, std::size_t rowBytes) noexcept
{
    glBindTexture(GL_TEXTURE_2D, impl_->input.texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(rowBytes / 4));
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kModelWidth, kModelHeight, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

auto MPLSOpsOpenGL::input() const noexcept -> const Tensor &
{
    return impl_->input;
}

void MPLSOpsOpenGL::beginFrame() noexcept
{
    Impl &impl = *impl_;
    impl.nextTensor = 0;
    impl.inFrame = true;
    glBindVertexArray(impl.vertexArray);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glBeginQuery(GL_TIME_ELAPSED, impl.frameQuery);
}

void MPLSOpsOpenGL::finish()
{
    Impl &impl = *impl_;
    if (!impl.inFrame)
    {
        throw std::logic_error("No MediaPipeLandscape frame was begun");
    }
    impl.inFrame = false;
    glEndQuery(GL_TIME_ELAPSED);
    glFinish();

    GLuint64 elapsed = 0;
    glGetQueryObjectui64v(impl.frameQuery, GL_QUERY_RESULT, &elapsed);
    impl.frameMilliseconds = static_cast<double>(elapsed) / 1e6;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    throwIfOpenGLError("OpenGL failed to run the MediaPipeLandscape passes");
}

auto MPLSOpsOpenGL::frameMilliseconds() const noexcept -> double
{
    return impl_->frameMilliseconds;
}

void MPLSOpsOpenGL::readProbability(std::uint8_t *probability, std::size_t rowBytes) const noexcept
{
    glBindFramebuffer(GL_READ_FRAMEBUFFER, impl_->probability.framebuffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, static_cast<GLint>(rowBytes));
    glReadPixels(0, 0, kModelWidth, kModelHeight, GL_RED, GL_UNSIGNED_BYTE, probability);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
}

auto MPLSOpsOpenGL::probabilityTexture() const noexcept -> GLuint
{
    return impl_->probability.texture;
}

auto MPLSOpsOpenGL::run(const DenseOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Impl::GLTensor &output = impl.allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(resources.program, output,
              Impl::PassTextures{.tensor = Impl::textureOf(&op.a),
                                 .scale = Impl::textureOf(op.scale),
                                 .tensorB = Impl::textureOf(op.b),
                                 .scaleB = Impl::textureOf(op.scaleB),
                                 .tensorR = Impl::textureOf(op.residual),
                                 .weights = resources.weights,
                                 .bias = resources.bias});
    return output;
}

auto MPLSOpsOpenGL::run(const DepthwiseOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Impl::GLTensor &output = impl.allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(
        resources.program, output,
        Impl::PassTextures{.tensor = Impl::textureOf(&op.a), .weights = resources.weights, .bias = resources.bias});
    return output;
}

// As MPLSOpsEffect::run(const GateOp &): the means in one pass or two, then reduce and expand in one pass for a gate of
// kGateMlps, or a pass per layer for the others.
auto MPLSOpsOpenGL::run(const GateOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Tensor &a = op.a;
    const Impl::MeanPass &pass = impl.meanPass(op.reduce ? *op.reduce : op.expand, a, op.b != nullptr);
    const Impl::GLTensor *means = nullptr;
    if (pass.mean)
    {
        means = &impl.allocate(1, 1, a.slices);
        impl.draw(pass.mean, *means,
                  Impl::PassTextures{.tensor = Impl::textureOf(&a), .tensorB = Impl::textureOf(op.b)});
    }
    else
    {
        const Impl::GLTensor &columns = impl.allocate(a.width * a.slices, 1, 1);
        impl.draw(pass.columnSum, columns,
                  Impl::PassTextures{.tensor = Impl::textureOf(&a), .tensorB = Impl::textureOf(op.b)});
        means = &impl.allocate(1, 1, a.slices);
        impl.draw(pass.rowMean, *means, Impl::PassTextures{.tensor = columns.texture});
    }
    if (!op.reduce)
    {
        return run(DenseOp{.layer = op.expand, .a = *means});
    }

    const GLuint gateMlp = impl.gateMlps[op.expand.index];
    if (!gateMlp)
    {
        return run(DenseOp{.layer = op.expand, .a = run(DenseOp{.layer = *op.reduce, .a = *means})});
    }

    const Impl::LayerResources &reduce = impl.layers[op.reduce->index];
    const Impl::LayerResources &expand = impl.layers[op.expand.index];
    const Impl::GLTensor &output = impl.allocate(1, 1, op.expand.outputSlices);
    impl.draw(gateMlp, output,
              Impl::PassTextures{.tensor = means->texture,
                                 .weights = reduce.weights,
                                 .bias = reduce.bias,
                                 .weightsE = expand.weights,
                                 .biasE = expand.bias});
    return output;
}

void MPLSOpsOpenGL::run(const DeconvOp &op)
{
    Impl &impl = *impl_;
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(
        resources.program, impl.probability, kModelWidth, kModelHeight,
        Impl::PassTextures{.tensor = Impl::textureOf(&op.a), .weights = resources.weights, .bias = resources.bias});
}

// MARK: - Compositor

MPLSOpsOpenGL::GLImage::GLImage(GLuint texture, GLenum target, std::uint32_t width, std::uint32_t height,
                                bool owned) noexcept
    : texture(texture), target(target), owned(owned)
{
    this->width = width;
    this->height = height;
}

MPLSOpsOpenGL::GLImage::~GLImage() noexcept
{
    if (owned)
    {
        glDeleteTextures(1, &texture);
    }
}

auto MPLSOpsOpenGL::wrap(GLuint texture, std::uint32_t width, std::uint32_t height, GLenum target) noexcept -> GLImage
{
    return GLImage(texture, target, width, height, false);
}

void MPLSOpsOpenGL::begin(const Image &output, std::array<float, 4> clearColor) noexcept
{
    compositor_->output = glImage(output).texture;
    compositor_->outputTarget = glImage(output).target;
    compositor_->clearColor = clearColor;
    compositor_->outputCleared = false;
}

auto MPLSOpsOpenGL::createImage(std::uint32_t width, std::uint32_t height, Format format) -> std::unique_ptr<Image>
{
    GLint internalFormat = GL_SRGB8_ALPHA8;
    GLenum dataFormat = GL_BGRA;
    GLenum dataType = GL_UNSIGNED_BYTE;
    switch (format)
    {
    case Format::kMask:
        internalFormat = GL_R8;
        dataFormat = GL_RED;
        break;
    case Format::kColor:
        break;
    case Format::kFloat:
        internalFormat = GL_RGBA32F;
        dataFormat = GL_RGBA;
        dataType = GL_FLOAT;
        break;
    case Format::kHalf:
        internalFormat = GL_RGBA16F;
        dataFormat = GL_RGBA;
        dataType = GL_FLOAT;
        break;
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    auto image = std::make_unique<GLImage>(texture, GL_TEXTURE_2D, width, height, true);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0,
                 dataFormat, dataType, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);
    throwIfOpenGLError("Failed to create a mask compositor OpenGL texture");
    return image;
}

void MPLSOpsOpenGL::run(const RefineMaskOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    params.maskWidth = static_cast<std::int32_t>(op.probability.width);
    params.maskHeight = static_cast<std::int32_t>(op.probability.height);
    compositor_->draw(compositor_->refineMask, glImage(op.target).texture, op.target.width, op.target.height,
                      CompositorImpl::Space::kRaw, params, 0, 0, 0, glImage(op.probability).texture);
}

void MPLSOpsOpenGL::run(const CopyMaskOp &op) noexcept
{
    compositor_->draw(compositor_->copyMask, glImage(op.target).texture, op.target.width, op.target.height,
                      CompositorImpl::Space::kRaw, Params{}, 0, 0, 0, glImage(op.probability).texture);
}

void MPLSOpsOpenGL::run(const GuideOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    compositor_->draw(compositor_->guideInputs, glImage(op.target).texture, op.target.width, op.target.height,
                      CompositorImpl::Space::kRaw, params, glImage(op.frame).texture, 0, 0,
                      glImage(op.probability).texture);
}

void MPLSOpsOpenGL::run(const BoxFilterOp &op) noexcept
{
    Params params;
    params.maskWidth = static_cast<std::int32_t>(op.source.width);
    params.maskHeight = static_cast<std::int32_t>(op.source.height);
    params.boxRadius = static_cast<float>(op.radius);
    compositor_->draw(op.vertical ? compositor_->boxFilterVertical : compositor_->boxFilterHorizontal,
                      glImage(op.target).texture, op.target.width, op.target.height, CompositorImpl::Space::kRaw,
                      params, 0, 0, 0, 0, glImage(op.source).texture);
}

void MPLSOpsOpenGL::run(const GuidedCoefficientsOp &op) noexcept
{
    Params params;
    params.maskWidth = static_cast<std::int32_t>(op.means.width);
    params.maskHeight = static_cast<std::int32_t>(op.means.height);
    params.eps = op.eps;
    compositor_->draw(compositor_->guidedCoefficients, glImage(op.target).texture, op.target.width, op.target.height,
                      CompositorImpl::Space::kRaw, params, 0, 0, 0, 0, glImage(op.means).texture);
}

void MPLSOpsOpenGL::run(const GuidedFinalizeOp &op) noexcept
{
    compositor_->draw(compositor_->guidedFinalize, glImage(op.target).texture, op.target.width, op.target.height,
                      CompositorImpl::Space::kRaw, Params{}, glImage(op.frame).texture, 0, 0, 0,
                      glImage(op.coefficients).texture);
}

void MPLSOpsOpenGL::run(const DownsampleOp &op) noexcept
{
    Params params;
    params.halfPixel = op.halfPixel;
    compositor_->draw(compositor_->downsample, glImage(op.target).texture, op.target.width, op.target.height,
                      CompositorImpl::Space::kRaw, params, glImage(op.source).texture, 0, 0, 0);
}

void MPLSOpsOpenGL::run(const UpsampleOp &op) noexcept
{
    Params params;
    params.halfPixel = op.halfPixel;
    params.strength = op.strength;
    params.focusPoint = op.focusPoint;
    params.levelOffset = op.levelOffset;
    params.levelScale = op.levelScale;
    params.threshold = op.threshold;
    compositor_->draw(compositor_->upsample, glImage(op.target).texture, op.target.width, op.target.height,
                      CompositorImpl::Space::kRaw, params, glImage(op.unblurred).texture, glImage(op.lower).texture,
                      glImage(op.mask).texture, 0);
}

// The frame and the background read decoded and the composite written encoded, as OBS stores a frame rendered in the
// sRGB color space; the mask as it is.
void MPLSOpsOpenGL::run(const ReplaceBackgroundOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    params.backgroundRegion = op.region;
    compositor_->draw(compositor_->replaceBackground, glImage(op.target).texture, op.target.width, op.target.height,
                      CompositorImpl::Space::kEncoded, params, glImage(op.frame).texture, 0, glImage(op.mask).texture,
                      0, 0, glImage(op.background).texture);
}

void MPLSOpsOpenGL::run(const RemoveBackgroundOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    compositor_->draw(compositor_->removeBackground, compositor_->output, op.frame.width, op.frame.height,
                      CompositorImpl::Space::kLinear, params, glImage(op.frame).texture, 0, glImage(op.mask).texture,
                      0);
}

void MPLSOpsOpenGL::run(const DrawFrameOp &op) noexcept
{
    compositor_->draw(compositor_->drawFrame, compositor_->output, op.frame.width, op.frame.height,
                      CompositorImpl::Space::kLinear, Params{}, glImage(op.frame).texture, 0, 0, 0);
}

void MPLSOpsOpenGL::run(const DrawBlurredOp &op) noexcept
{
    Params params;
    params.strength = op.strength;
    params.focusPoint = op.focusPoint;
    params.levelOffset = op.levelOffset;
    params.levelScale = op.levelScale;
    params.threshold = op.threshold;
    compositor_->draw(compositor_->drawBlurred, compositor_->output, op.frame.width, op.frame.height,
                      CompositorImpl::Space::kLinear, params, glImage(op.frame).texture, glImage(op.blurred).texture,
                      glImage(op.mask).texture, 0);
}

} // namespace BackgroundRemoval
