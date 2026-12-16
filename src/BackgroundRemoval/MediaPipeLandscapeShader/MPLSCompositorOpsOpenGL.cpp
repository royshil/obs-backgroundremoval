// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "MPLSCompositorOpsOpenGL.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

namespace BackgroundRemoval
{

namespace
{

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

/// One triangle that covers the target, with uv 0 at its first texel, row 0, and 1 past its last, as gs_draw_sprite()
/// under the projection of the target, so that the rows of the images are in the order the CPU writes and reads them.
constexpr char kVertexShader[] = R"GLSL(#version 410 core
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
};

/// The texture units of the programs, and the names of their samplers.
enum TextureUnit : GLuint
{
    kImage = 0,
    kBlurred,
    kMask,
    kProbability,
    kGuide,
    kTextureUnitCount,
};

constexpr std::array<const char *, kTextureUnitCount> kSamplerNames = {"image", "blurred", "mask", "probability",
                                                                       "guide"};

auto compileShader(GLenum type, const std::string &source) -> GLuint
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
        throw std::runtime_error("Failed to compile a mask compositor OpenGL shader: " + log);
    }
    return shader;
}

auto glImage(const MPLSCompositorOps::Image &image) noexcept -> const MPLSCompositorOpsOpenGL::GLImage &
{
    return static_cast<const MPLSCompositorOpsOpenGL::GLImage &>(image);
}

} // namespace

struct MPLSCompositorOpsOpenGL::Impl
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
    };

    /// Whether a pass reads colour decoded from sRGB, and writes it encoded with blending, as the draws do.
    enum class Space
    {
        kRaw,
        kLinear,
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
    Program removeBackground;
    Program drawFrame;
    Program drawBlurred;

    GLuint output = 0;
    GLenum outputTarget = GL_TEXTURE_2D;
    std::array<float, 4> clearColor{};
    bool outputCleared = false;

    ~Impl() noexcept
    {
        for (const Program *program :
             {&refineMask, &copyMask, &guideInputs, &boxFilterHorizontal, &boxFilterVertical, &guidedCoefficients,
              &guidedFinalize, &downsample, &upsample, &removeBackground, &drawFrame, &drawBlurred})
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
        const GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, std::string("#version 410 core\n#define ") +
                                                                            pass + "\n" + kFragmentShader);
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
        for (GLuint unit = 0; unit < kTextureUnitCount; ++unit)
        {
            const GLint location = glGetUniformLocation(program.id, kSamplerNames[unit]);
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
              const Params &params, GLuint image, GLuint blurred, GLuint mask, GLuint probability,
              GLuint guide = 0) noexcept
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

        const std::array<GLuint, kTextureUnitCount> textures = {image, blurred, mask, probability, guide};
        const GLuint sampler = space == Space::kLinear ? decodingSampler : rawSampler;
        for (GLuint unit = 0; unit < kTextureUnitCount; ++unit)
        {
            glActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(GL_TEXTURE_2D, textures[unit]);
            glBindSampler(unit, sampler);
        }
        glDrawArrays(GL_TRIANGLES, 0, 3);

        for (GLuint unit = 0; unit < kTextureUnitCount; ++unit)
        {
            glBindSampler(unit, 0);
        }
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, textureTarget, 0, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDisable(GL_FRAMEBUFFER_SRGB);
        glDisable(GL_BLEND);
    }
};

MPLSCompositorOpsOpenGL::GLImage::GLImage(GLuint texture, GLenum target, std::uint32_t width, std::uint32_t height,
                                          bool owned) noexcept
    : texture(texture), target(target), owned(owned)
{
    this->width = width;
    this->height = height;
}

MPLSCompositorOpsOpenGL::GLImage::~GLImage() noexcept
{
    if (owned)
    {
        glDeleteTextures(1, &texture);
    }
}

auto MPLSCompositorOpsOpenGL::wrap(GLuint texture, std::uint32_t width, std::uint32_t height, GLenum target) noexcept
    -> GLImage
{
    return GLImage(texture, target, width, height, false);
}

MPLSCompositorOpsOpenGL::MPLSCompositorOpsOpenGL() : impl_(std::make_unique<Impl>())
{
    if (!hasOpenGLExtension("GL_EXT_texture_sRGB_decode"))
    {
        throw std::runtime_error("The OpenGL context has no GL_EXT_texture_sRGB_decode");
    }
    Impl &impl = *impl_;
    glGenVertexArrays(1, &impl.vertexArray);
    glGenFramebuffers(1, &impl.framebuffer);
    impl.rawSampler = Impl::makeSampler(GL_SKIP_DECODE_EXT);
    impl.decodingSampler = Impl::makeSampler(GL_DECODE_EXT);

    const GLuint vertexShader = compileShader(GL_VERTEX_SHADER, kVertexShader);
    try
    {
        impl.refineMask = Impl::makeProgram(vertexShader, "PASS_REFINE_MASK");
        impl.copyMask = Impl::makeProgram(vertexShader, "PASS_COPY_MASK");
        impl.guideInputs = Impl::makeProgram(vertexShader, "PASS_GUIDE");
        impl.boxFilterHorizontal = Impl::makeProgram(vertexShader, "PASS_BOX_FILTER_HORIZONTAL");
        impl.boxFilterVertical = Impl::makeProgram(vertexShader, "PASS_BOX_FILTER_VERTICAL");
        impl.guidedCoefficients = Impl::makeProgram(vertexShader, "PASS_GUIDED_COEFFICIENTS");
        impl.guidedFinalize = Impl::makeProgram(vertexShader, "PASS_GUIDED_FINALIZE");
        impl.downsample = Impl::makeProgram(vertexShader, "PASS_DOWNSAMPLE");
        impl.upsample = Impl::makeProgram(vertexShader, "PASS_UPSAMPLE");
        impl.removeBackground = Impl::makeProgram(vertexShader, "PASS_REMOVE_BACKGROUND");
        impl.drawFrame = Impl::makeProgram(vertexShader, "PASS_DRAW_FRAME");
        impl.drawBlurred = Impl::makeProgram(vertexShader, "PASS_DRAW_BLURRED");
    }
    catch (...)
    {
        glDeleteShader(vertexShader);
        throw;
    }
    glDeleteShader(vertexShader);
    throwIfOpenGLError("Failed to set up the mask compositor OpenGL passes");
}

MPLSCompositorOpsOpenGL::~MPLSCompositorOpsOpenGL() noexcept = default;

void MPLSCompositorOpsOpenGL::begin(const Image &output, std::array<float, 4> clearColor) noexcept
{
    impl_->output = glImage(output).texture;
    impl_->outputTarget = glImage(output).target;
    impl_->clearColor = clearColor;
    impl_->outputCleared = false;
}

auto MPLSCompositorOpsOpenGL::createImage(std::uint32_t width, std::uint32_t height, Format format)
    -> std::unique_ptr<Image>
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

void MPLSCompositorOpsOpenGL::run(const RefineMaskOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    params.maskWidth = static_cast<std::int32_t>(op.probability.width);
    params.maskHeight = static_cast<std::int32_t>(op.probability.height);
    impl_->draw(impl_->refineMask, glImage(op.target).texture, op.target.width, op.target.height, Impl::Space::kRaw,
                params, 0, 0, 0, glImage(op.probability).texture);
}

void MPLSCompositorOpsOpenGL::run(const CopyMaskOp &op) noexcept
{
    impl_->draw(impl_->copyMask, glImage(op.target).texture, op.target.width, op.target.height, Impl::Space::kRaw,
                Params{}, 0, 0, 0, glImage(op.probability).texture);
}

void MPLSCompositorOpsOpenGL::run(const GuideOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    impl_->draw(impl_->guideInputs, glImage(op.target).texture, op.target.width, op.target.height, Impl::Space::kRaw,
                params, glImage(op.frame).texture, 0, 0, glImage(op.probability).texture);
}

void MPLSCompositorOpsOpenGL::run(const BoxFilterOp &op) noexcept
{
    Params params;
    params.maskWidth = static_cast<std::int32_t>(op.source.width);
    params.maskHeight = static_cast<std::int32_t>(op.source.height);
    params.boxRadius = static_cast<float>(op.radius);
    impl_->draw(op.vertical ? impl_->boxFilterVertical : impl_->boxFilterHorizontal, glImage(op.target).texture,
                op.target.width, op.target.height, Impl::Space::kRaw, params, 0, 0, 0, 0, glImage(op.source).texture);
}

void MPLSCompositorOpsOpenGL::run(const GuidedCoefficientsOp &op) noexcept
{
    Params params;
    params.maskWidth = static_cast<std::int32_t>(op.means.width);
    params.maskHeight = static_cast<std::int32_t>(op.means.height);
    params.eps = op.eps;
    impl_->draw(impl_->guidedCoefficients, glImage(op.target).texture, op.target.width, op.target.height,
                Impl::Space::kRaw, params, 0, 0, 0, 0, glImage(op.means).texture);
}

void MPLSCompositorOpsOpenGL::run(const GuidedFinalizeOp &op) noexcept
{
    impl_->draw(impl_->guidedFinalize, glImage(op.target).texture, op.target.width, op.target.height, Impl::Space::kRaw,
                Params{}, glImage(op.frame).texture, 0, 0, 0, glImage(op.coefficients).texture);
}

void MPLSCompositorOpsOpenGL::run(const DownsampleOp &op) noexcept
{
    Params params;
    params.halfPixel = op.halfPixel;
    impl_->draw(impl_->downsample, glImage(op.target).texture, op.target.width, op.target.height, Impl::Space::kRaw,
                params, glImage(op.source).texture, 0, 0, 0);
}

void MPLSCompositorOpsOpenGL::run(const UpsampleOp &op) noexcept
{
    Params params;
    params.halfPixel = op.halfPixel;
    params.strength = op.strength;
    params.focusPoint = op.focusPoint;
    params.levelOffset = op.levelOffset;
    params.levelScale = op.levelScale;
    params.threshold = op.threshold;
    impl_->draw(impl_->upsample, glImage(op.target).texture, op.target.width, op.target.height, Impl::Space::kRaw,
                params, glImage(op.unblurred).texture, glImage(op.lower).texture, glImage(op.mask).texture, 0);
}

void MPLSCompositorOpsOpenGL::run(const RemoveBackgroundOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    impl_->draw(impl_->removeBackground, impl_->output, op.frame.width, op.frame.height, Impl::Space::kLinear, params,
                glImage(op.frame).texture, 0, glImage(op.mask).texture, 0);
}

void MPLSCompositorOpsOpenGL::run(const DrawFrameOp &op) noexcept
{
    impl_->draw(impl_->drawFrame, impl_->output, op.frame.width, op.frame.height, Impl::Space::kLinear, Params{},
                glImage(op.frame).texture, 0, 0, 0);
}

void MPLSCompositorOpsOpenGL::run(const DrawBlurredOp &op) noexcept
{
    Params params;
    params.strength = op.strength;
    params.focusPoint = op.focusPoint;
    params.levelOffset = op.levelOffset;
    params.levelScale = op.levelScale;
    params.threshold = op.threshold;
    impl_->draw(impl_->drawBlurred, impl_->output, op.frame.width, op.frame.height, Impl::Space::kLinear, params,
                glImage(op.frame).texture, glImage(op.blurred).texture, glImage(op.mask).texture, 0);
}

} // namespace BackgroundRemoval
