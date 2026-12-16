// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "MPLSOpsOpenGL.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <iterator>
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

MPLSOpsOpenGL::MPLSOpsOpenGL() : impl_(std::make_unique<Impl>())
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

} // namespace BackgroundRemoval
