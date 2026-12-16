// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "MPLSOpsD3D11.hpp"

#include <algorithm>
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

#include <d3dcompiler.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSCodeHLSL.hpp>
#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSLayers.hpp>

using Microsoft::WRL::ComPtr;

// A pass: the body of the pixel shader of a pass named <name>, as the pixel shader PS_<name> of the technique <name> in
// MPLSOpsEffect.cpp. The name is a string literal. MPLS_HLSL_PASSES() (MPLSCodeHLSL.hpp) expands to one per pass.
#define MPLS_HLSL_PASS(name, body) PassSource{name, body},

namespace BackgroundRemoval
{

namespace
{

/// The HLSL of a vertex shader that draws as gs_draw_sprite() under the projection of the target, from a strip of four
/// vertices without a vertex buffer (Draw(4, 0) as D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP): the vertices and their uv
/// as build_sprite_norm() of libobs makes them, uv 0 at the first texel of the target, row 0, at the top, and 1 past
/// its last, so that the rows of the targets are in the order the CPU writes and reads them. It writes VertData, with
/// pos at SV_Position and uv at TEXCOORD0, as the VSDefault of the effects writes it.
constexpr char kSpriteVertexShader[] = R"HLSL(
struct VertData {
	float4 pos : SV_Position;
	float2 uv : TEXCOORD0;
};

VertData main(uint id : SV_VertexID)
{
	VertData vert_out;
	float2 uv = float2(float(id & 1), float(id >> 1));
	vert_out.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
	vert_out.uv = uv;
	return vert_out;
}
)HLSL";

/// Throws std::runtime_error naming what and the result when it failed.
void throwIfFailed(HRESULT result, const char *what)
{
    if (FAILED(result))
    {
        char code[16];
        std::snprintf(code, sizeof(code), "0x%08lX", static_cast<unsigned long>(result));
        throw std::runtime_error(std::string(what) + ": HRESULT " + code);
    }
}

/// Compiles HLSL as libobs-d3d11 compiles the shaders of an effect: D3DCompile() at D3DCOMPILE_OPTIMIZATION_LEVEL3, for
/// target such as "vs_4_0" or "ps_4_0", from the function entry.
/// @throws std::runtime_error with the messages of the compiler when it fails.
auto compileShader(const std::string &source, const char *name, const char *entry, const char *target)
    -> ComPtr<ID3DBlob>
{
    ComPtr<ID3DBlob> shader;
    ComPtr<ID3DBlob> errors;
    const HRESULT result = D3DCompile(source.data(), source.size(), name, nullptr, nullptr, entry, target,
                                      D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader, &errors);
    if (FAILED(result))
    {
        std::string message = std::string("Failed to compile the Direct3D 11 shader ") + name;
        if (errors && errors->GetBufferSize() > 0)
        {
            message += ": ";
            message.append(static_cast<const char *>(errors->GetBufferPointer()), errors->GetBufferSize());
        }
        throw std::runtime_error(message);
    }
    return shader;
}

using MPLSDetail::MPLSLayers::kGateMlps;
using MPLSDetail::MPLSLayers::kLayers;
using MPLSDetail::MPLSLayers::kLayerWeights;
using MPLSDetail::MPLSLayers::LayerTextureShape;
using MPLSDetail::MPLSLayers::LayerWeights;
using MPLSDetail::MPLSLayers::textureShapeOf;

/// A pixel shader: its name and its body.
struct PassSource
{
    const char *name;
    const char *body;
};

// The uniforms of MPLSOpsEffect.cpp as libobs-d3d11 declares them, at the registers MPLSOpsD3D11 binds them to, and
// VertData as the pixel shaders receive it. A pixel shader is these, MPLSCodeHLSL::kFunctions, then kMainBegin, its
// body and kMainEnd.
// clang-format off
constexpr char kDeclarations[] = R"HLSL(
Texture2D tensor : register(t0);
Texture2D scale : register(t1);
Texture2D tensorB : register(t2);
Texture2D scaleB : register(t3);
Texture2D tensorR : register(t4);
Texture2D weights : register(t5);
Texture2D bias : register(t6);
Texture2D weightsE : register(t7);
Texture2D biasE : register(t8);

struct VertData {
	float4 pos : SV_Position;
	float2 uv : TEXCOORD0;
};
)HLSL";
// clang-format on

constexpr char kMainBegin[] = "\nfloat4 main(VertData v_in) : SV_Target\n{\n";
constexpr char kMainEnd[] = "}\n";

/// The pixel shaders, generated from the X-macros as MPLSOpsEffect.cpp generates its techniques.
constexpr PassSource kPasses[] = {MPLS_HLSL_PASSES()};

/// The pixel shaders of the steps of a ReduceMean pass over A of width x height x slices, or over A + B: mean for one
/// drawn in one pass, or columnSum and rowMean for one drawn in two.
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

#define MPLS_D3D11_MEAN_SPEC_OnePass(kind, width, height, slices)                                                      \
    MPLS_MEAN_TECHNIQUE(kind, width, height, slices, Mean), nullptr, nullptr
#define MPLS_D3D11_MEAN_SPEC_TwoPasses(kind, width, height, slices)                                                    \
    nullptr, MPLS_MEAN_TECHNIQUE(kind, width, height, slices, ColumnSum),                                              \
        MPLS_MEAN_TECHNIQUE(kind, width, height, slices, RowMean)
#define MPLS_D3D11_MEAN_SPEC(kind, width, height, slices, passes)                                                      \
    MeanSpec{MPLS_D3D11_MEAN_SPEC_##passes(kind, width, height, slices), width, height, slices,                        \
             MPLSDetail::MPLSLayers::MeanKind::kind == MPLSDetail::MPLSLayers::MeanKind::MeanAddB},

/// The ReduceMean passes, as MPLS_MEANS lists them.
constexpr MeanSpec kMeans[] = {MPLS_MEANS(MPLS_D3D11_MEAN_SPEC)};

#undef MPLS_D3D11_MEAN_SPEC
#undef MPLS_D3D11_MEAN_SPEC_TwoPasses
#undef MPLS_D3D11_MEAN_SPEC_OnePass

#define MPLS_D3D11_GATE_MLP_NAME(reduce, expand, slices, hiddenSlices, outputSlices) MPLS_GATE_MLP_TECHNIQUE(expand),

/// The pixel shaders of the gates drawn in one pass, as MPLS_GATE_MLPS lists them, in the order of kGateMlps.
constexpr const char *kGateMlpPasses[] = {MPLS_GATE_MLPS(MPLS_D3D11_GATE_MLP_NAME)};

#undef MPLS_D3D11_GATE_MLP_NAME

static_assert(std::size(kGateMlpPasses) == kGateMlps.size());

/// The registers of the textures of the pixel shaders, as kDeclarations declares them.
enum TextureRegister : UINT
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
    kTextureRegisterCount,
};

} // namespace

struct MPLSOpsD3D11::Impl
{
    /// A packed tensor in an R32G32B32A32_FLOAT texture, its slices side by side, as in MPLSOpsEffect, with the view
    /// that reads it and the view that draws into it.
    struct D3D11Tensor final : Tensor
    {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> view;
        ComPtr<ID3D11RenderTargetView> target;
    };

    /// The weight and bias textures of a layer, and its pixel shader.
    struct LayerResources
    {
        ComPtr<ID3D11ShaderResourceView> weights;
        ComPtr<ID3D11ShaderResourceView> bias;
        ID3D11PixelShader *shader = nullptr;
    };

    /// The pixel shaders of the steps of a ReduceMean pass: mean, or null and columnSum and rowMean.
    struct MeanPass
    {
        MeanSpec spec;
        ID3D11PixelShader *mean = nullptr;
        ID3D11PixelShader *columnSum = nullptr;
        ID3D11PixelShader *rowMean = nullptr;
    };

    /// The textures of one pass, one per register; null for the ones it does not read, which read as zero.
    struct PassTextures
    {
        ID3D11ShaderResourceView *tensor = nullptr;
        ID3D11ShaderResourceView *scale = nullptr;
        ID3D11ShaderResourceView *tensorB = nullptr;
        ID3D11ShaderResourceView *scaleB = nullptr;
        ID3D11ShaderResourceView *tensorR = nullptr;
        ID3D11ShaderResourceView *weights = nullptr;
        ID3D11ShaderResourceView *bias = nullptr;
        ID3D11ShaderResourceView *weightsE = nullptr;
        ID3D11ShaderResourceView *biasE = nullptr;
    };

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VertexShader> vertexShader;
    ComPtr<ID3D11RasterizerState> rasterizerState;
    /// The pixel shaders by name, as kPasses names them.
    std::unordered_map<std::string_view, ComPtr<ID3D11PixelShader>> shaders;
    std::vector<LayerResources> layers;
    std::vector<MeanPass> means;
    /// The pixel shader of the gate drawn in one pass whose expand is the layer, indexed as kLayers, or null.
    std::vector<ID3D11PixelShader *> gateMlps;
    D3D11Tensor input;
    /// The foreground probability, kModelWidth x kModelHeight in R8_UNORM, as the probability texture of
    /// MPLSOpsEffect.
    D3D11Tensor probability;
    /// A staging copy of the probability that the CPU reads.
    ComPtr<ID3D11Texture2D> probabilityStaging;
    /// Intermediate tensors in program order, as in MPLSOpsEffect.
    std::deque<D3D11Tensor> tensors;
    std::size_t nextTensor = 0;
    bool inFrame = false;

    /// Timestamps around the passes of a frame, within a disjoint query that gives their frequency.
    ComPtr<ID3D11Query> disjointQuery;
    ComPtr<ID3D11Query> beginQuery;
    ComPtr<ID3D11Query> endQuery;
    double frameMilliseconds = 0.0;

    /// A texture of the format, read with Load(), so without mipmaps, holding pixels of rowBytes per row if given.
    auto makeTexture(DXGI_FORMAT format, std::uint32_t width, std::uint32_t height, UINT bindFlags,
                     const void *pixels = nullptr, std::size_t rowBytes = 0) const -> ComPtr<ID3D11Texture2D>
    {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = pixels && bindFlags == D3D11_BIND_SHADER_RESOURCE ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
        desc.BindFlags = bindFlags;
        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem = pixels;
        data.SysMemPitch = static_cast<UINT>(rowBytes);
        ComPtr<ID3D11Texture2D> texture;
        throwIfFailed(device->CreateTexture2D(&desc, pixels ? &data : nullptr, &texture),
                      "Failed to create a MediaPipeLandscape Direct3D 11 texture");
        return texture;
    }

    auto makeView(ID3D11Texture2D *texture) const -> ComPtr<ID3D11ShaderResourceView>
    {
        ComPtr<ID3D11ShaderResourceView> view;
        throwIfFailed(device->CreateShaderResourceView(texture, nullptr, &view),
                      "Failed to create a view of a MediaPipeLandscape Direct3D 11 texture");
        return view;
    }

    /// A texture that a pass draws into, of the format, and its views.
    auto makeTarget(DXGI_FORMAT format, std::uint32_t width, std::uint32_t height) const -> D3D11Tensor
    {
        D3D11Tensor tensor;
        tensor.texture =
            makeTexture(format, width, height, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, nullptr);
        tensor.view = makeView(tensor.texture.Get());
        throwIfFailed(device->CreateRenderTargetView(tensor.texture.Get(), nullptr, &tensor.target),
                      "Failed to create a MediaPipeLandscape Direct3D 11 target");
        return tensor;
    }

    auto shader(const char *name) const -> ID3D11PixelShader *
    {
        const auto found = shaders.find(name);
        if (found == shaders.end())
        {
            throw std::runtime_error(std::string("No MediaPipeLandscape Direct3D 11 pass ") + name);
        }
        return found->second.Get();
    }

    auto allocate(std::uint32_t width, std::uint32_t height, std::uint32_t slices) -> const D3D11Tensor &
    {
        if (nextTensor == tensors.size())
        {
            D3D11Tensor tensor = makeTarget(DXGI_FORMAT_R32G32B32A32_FLOAT, width * slices, height);
            tensor.width = width;
            tensor.height = height;
            tensor.slices = slices;
            tensors.push_back(std::move(tensor));
        }

        const D3D11Tensor &tensor = tensors[nextTensor++];
        if (tensor.width != width || tensor.height != height || tensor.slices != slices)
        {
            throw std::logic_error("MediaPipeLandscape tensor allocation sequence changed");
        }
        return tensor;
    }

    /// Draws a pass into the whole target, as the Direct3D 11 renderer of OBS Studio draws gs_draw_sprite(): the
    /// target bound alone, the textures to their registers, and a strip of four vertices over it.
    void draw(ID3D11PixelShader *pixelShader, const D3D11Tensor &target, std::uint32_t targetWidth,
              std::uint32_t targetHeight, const PassTextures &passTextures)
    {
        if (!inFrame)
        {
            throw std::logic_error("A MediaPipeLandscape pass was run outside a frame");
        }
        // The target first, which unbinds it as a texture of the pass before, then the textures of this pass.
        ID3D11RenderTargetView *const renderTarget = target.target.Get();
        context->OMSetRenderTargets(1, &renderTarget, nullptr);
        const D3D11_VIEWPORT viewport{0.0F, 0.0F, static_cast<float>(targetWidth), static_cast<float>(targetHeight),
                                      0.0F, 1.0F};
        context->RSSetViewports(1, &viewport);
        context->PSSetShader(pixelShader, nullptr, 0);
        const std::array<ID3D11ShaderResourceView *, kTextureRegisterCount> bound = {
            passTextures.tensor,  passTextures.scale, passTextures.tensorB,  passTextures.scaleB, passTextures.tensorR,
            passTextures.weights, passTextures.bias,  passTextures.weightsE, passTextures.biasE,
        };
        context->PSSetShaderResources(0, kTextureRegisterCount, bound.data());
        context->Draw(4, 0);
    }

    void draw(ID3D11PixelShader *pixelShader, const D3D11Tensor &target, const PassTextures &passTextures)
    {
        draw(pixelShader, target, target.width * target.slices, target.height, passTextures);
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

    static auto viewOf(const Tensor *tensor) noexcept -> ID3D11ShaderResourceView *
    {
        return tensor ? static_cast<const D3D11Tensor *>(tensor)->view.Get() : nullptr;
    }
};

MPLSOpsD3D11::MPLSOpsD3D11(ID3D11Device *device) : impl_(std::make_unique<Impl>())
{
    Impl &impl = *impl_;
    impl.device = device;
    device->GetImmediateContext(&impl.context);

    const ComPtr<ID3DBlob> vertexBlob = compileShader(kSpriteVertexShader, "VSDefault", "main", "vs_4_0");
    throwIfFailed(device->CreateVertexShader(vertexBlob->GetBufferPointer(), vertexBlob->GetBufferSize(), nullptr,
                                             &impl.vertexShader),
                  "Failed to create the MediaPipeLandscape Direct3D 11 vertex shader");
    for (const PassSource &source : kPasses)
    {
        const ComPtr<ID3DBlob> blob = compileShader(std::string(kDeclarations) + MPLSDetail::MPLSCodeHLSL::kFunctions +
                                                        kMainBegin + source.body + kMainEnd,
                                                    source.name, "main", "ps_4_0");
        ComPtr<ID3D11PixelShader> pixelShader;
        throwIfFailed(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &pixelShader),
                      "Failed to create a MediaPipeLandscape Direct3D 11 pixel shader");
        impl.shaders.emplace(source.name, std::move(pixelShader));
    }

    // The rasterizer of libobs-d3d11 with culling off: a sprite is drawn whatever its winding.
    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_NONE;
    rasterizer.DepthClipEnable = TRUE;
    throwIfFailed(device->CreateRasterizerState(&rasterizer, &impl.rasterizerState),
                  "Failed to create the MediaPipeLandscape Direct3D 11 rasterizer state");

    // One pixel shader and one weight and bias texture per layer. Weights are R16G16B16A16_FLOAT, which holds them
    // exactly, as in MPLSOpsEffect; the generated arrays are rows of IEEE half texels without padding.
    impl.layers.reserve(kLayers.size());
    for (std::size_t index = 0; index < kLayers.size(); ++index)
    {
        const char *const name = kLayers[index].name.data();
        const LayerTextureShape shape = textureShapeOf(kLayers[index]);
        const LayerWeights &layerWeights = kLayerWeights[index];
        Impl::LayerResources resources;
        try
        {
            const ComPtr<ID3D11Texture2D> weights =
                impl.makeTexture(DXGI_FORMAT_R16G16B16A16_FLOAT, shape.weightsWidth, shape.weightsHeight,
                                 D3D11_BIND_SHADER_RESOURCE, layerWeights.weights.data(), shape.weightsWidth * 8);
            const ComPtr<ID3D11Texture2D> bias =
                impl.makeTexture(DXGI_FORMAT_R16G16B16A16_FLOAT, shape.biasWidth, 1, D3D11_BIND_SHADER_RESOURCE,
                                 layerWeights.bias.data(), shape.biasWidth * 8);
            resources.weights = impl.makeView(weights.Get());
            resources.bias = impl.makeView(bias.Get());
        }
        catch (const std::runtime_error &)
        {
            throw MPLSLayerError(MPLSLayerError::Reason::kWeightTexturesNotCreated, name);
        }
        resources.shader = impl.shader(name);
        impl.layers.push_back(std::move(resources));
    }

    impl.means.reserve(std::size(kMeans));
    for (const MeanSpec &spec : kMeans)
    {
        impl.means.push_back(Impl::MeanPass{
            .spec = spec,
            .mean = spec.mean ? impl.shader(spec.mean) : nullptr,
            .columnSum = spec.columnSum ? impl.shader(spec.columnSum) : nullptr,
            .rowMean = spec.rowMean ? impl.shader(spec.rowMean) : nullptr,
        });
    }

    impl.gateMlps.assign(kLayers.size(), nullptr);
    for (std::size_t index = 0; index < std::size(kGateMlpPasses); ++index)
    {
        impl.gateMlps[kGateMlps[index].expand] = impl.shader(kGateMlpPasses[index]);
    }

    // The input is 8 bits per channel, as the BGRA render target that MPLSOpsEffect draws the frame into; the passes
    // read it as RGBA floats in [0, 1] whichever order the channels are stored in.
    impl.input.texture =
        impl.makeTexture(DXGI_FORMAT_R8G8B8A8_UNORM, kModelWidth, kModelHeight, D3D11_BIND_SHADER_RESOURCE, nullptr);
    impl.input.view = impl.makeView(impl.input.texture.Get());
    impl.input.width = kModelWidth;
    impl.input.height = kModelHeight;
    impl.input.slices = 1;
    impl.probability = impl.makeTarget(DXGI_FORMAT_R8_UNORM, kModelWidth, kModelHeight);
    impl.probability.width = kModelWidth;
    impl.probability.height = kModelHeight;
    impl.probability.slices = 1;
    D3D11_TEXTURE2D_DESC staging{};
    impl.probability.texture->GetDesc(&staging);
    staging.Usage = D3D11_USAGE_STAGING;
    staging.BindFlags = 0;
    staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    throwIfFailed(device->CreateTexture2D(&staging, nullptr, &impl.probabilityStaging),
                  "Failed to create the MediaPipeLandscape Direct3D 11 staging texture");

    D3D11_QUERY_DESC query{};
    query.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
    throwIfFailed(device->CreateQuery(&query, &impl.disjointQuery), "Failed to create a Direct3D 11 query");
    query.Query = D3D11_QUERY_TIMESTAMP;
    throwIfFailed(device->CreateQuery(&query, &impl.beginQuery), "Failed to create a Direct3D 11 query");
    throwIfFailed(device->CreateQuery(&query, &impl.endQuery), "Failed to create a Direct3D 11 query");
}

MPLSOpsD3D11::~MPLSOpsD3D11() noexcept = default;

void MPLSOpsD3D11::setInput(const std::uint8_t *rgba, std::size_t rowBytes) noexcept
{
    impl_->context->UpdateSubresource(impl_->input.texture.Get(), 0, nullptr, rgba, static_cast<UINT>(rowBytes), 0);
}

auto MPLSOpsD3D11::input() const noexcept -> const Tensor &
{
    return impl_->input;
}

void MPLSOpsD3D11::beginFrame() noexcept
{
    Impl &impl = *impl_;
    impl.nextTensor = 0;
    impl.inFrame = true;
    ID3D11DeviceContext &context = *impl.context.Get();
    context.Begin(impl.disjointQuery.Get());
    context.End(impl.beginQuery.Get());
    context.IASetInputLayout(nullptr);
    context.IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context.VSSetShader(impl.vertexShader.Get(), nullptr, 0);
    context.RSSetState(impl.rasterizerState.Get());
    context.OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    context.OMSetDepthStencilState(nullptr, 0);
}

void MPLSOpsD3D11::finish()
{
    Impl &impl = *impl_;
    if (!impl.inFrame)
    {
        throw std::logic_error("No MediaPipeLandscape frame was begun");
    }
    impl.inFrame = false;
    ID3D11DeviceContext &context = *impl.context.Get();
    // The last target is unbound, so that the compositor can read the probability.
    context.OMSetRenderTargets(0, nullptr, nullptr);
    context.End(impl.endQuery.Get());
    context.End(impl.disjointQuery.Get());

    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
    while (context.GetData(impl.disjointQuery.Get(), &disjoint, sizeof(disjoint), 0) == S_FALSE)
    {
    }
    UINT64 begin = 0;
    UINT64 end = 0;
    while (context.GetData(impl.beginQuery.Get(), &begin, sizeof(begin), 0) == S_FALSE)
    {
    }
    while (context.GetData(impl.endQuery.Get(), &end, sizeof(end), 0) == S_FALSE)
    {
    }
    impl.frameMilliseconds = disjoint.Disjoint || disjoint.Frequency == 0
                                 ? -1.0
                                 : static_cast<double>(end - begin) * 1000.0 / static_cast<double>(disjoint.Frequency);
    throwIfFailed(impl.device->GetDeviceRemovedReason(), "Direct3D 11 failed to run the MediaPipeLandscape passes");
}

auto MPLSOpsD3D11::frameMilliseconds() const noexcept -> double
{
    return impl_->frameMilliseconds;
}

void MPLSOpsD3D11::readProbability(std::uint8_t *probability, std::size_t rowBytes) const noexcept
{
    ID3D11DeviceContext &context = *impl_->context.Get();
    context.CopyResource(impl_->probabilityStaging.Get(), impl_->probability.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context.Map(impl_->probabilityStaging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
    {
        return;
    }
    for (std::uint32_t y = 0; y < kModelHeight; ++y)
    {
        const auto *const row = static_cast<const std::uint8_t *>(mapped.pData) + std::size_t{y} * mapped.RowPitch;
        std::copy(row, row + kModelWidth, probability + std::size_t{y} * rowBytes);
    }
    context.Unmap(impl_->probabilityStaging.Get(), 0);
}

auto MPLSOpsD3D11::probabilityTexture() const noexcept -> ID3D11Texture2D *
{
    return impl_->probability.texture.Get();
}

auto MPLSOpsD3D11::run(const DenseOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Impl::D3D11Tensor &output = impl.allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(resources.shader, output,
              Impl::PassTextures{.tensor = Impl::viewOf(&op.a),
                                 .scale = Impl::viewOf(op.scale),
                                 .tensorB = Impl::viewOf(op.b),
                                 .scaleB = Impl::viewOf(op.scaleB),
                                 .tensorR = Impl::viewOf(op.residual),
                                 .weights = resources.weights.Get(),
                                 .bias = resources.bias.Get()});
    return output;
}

auto MPLSOpsD3D11::run(const DepthwiseOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Impl::D3D11Tensor &output = impl.allocate(op.layer.width, op.layer.height, op.layer.outputSlices);
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(resources.shader, output,
              Impl::PassTextures{
                  .tensor = Impl::viewOf(&op.a), .weights = resources.weights.Get(), .bias = resources.bias.Get()});
    return output;
}

// As MPLSOpsEffect::run(const GateOp &): the means in one pass or two, then reduce and expand in one pass for a gate of
// kGateMlps, or a pass per layer for the others.
auto MPLSOpsD3D11::run(const GateOp &op) -> const Tensor &
{
    Impl &impl = *impl_;
    const Tensor &a = op.a;
    const Impl::MeanPass &pass = impl.meanPass(op.reduce ? *op.reduce : op.expand, a, op.b != nullptr);
    const Impl::D3D11Tensor *means = nullptr;
    if (pass.mean)
    {
        means = &impl.allocate(1, 1, a.slices);
        impl.draw(pass.mean, *means, Impl::PassTextures{.tensor = Impl::viewOf(&a), .tensorB = Impl::viewOf(op.b)});
    }
    else
    {
        const Impl::D3D11Tensor &columns = impl.allocate(a.width * a.slices, 1, 1);
        impl.draw(pass.columnSum, columns,
                  Impl::PassTextures{.tensor = Impl::viewOf(&a), .tensorB = Impl::viewOf(op.b)});
        means = &impl.allocate(1, 1, a.slices);
        impl.draw(pass.rowMean, *means, Impl::PassTextures{.tensor = columns.view.Get()});
    }
    if (!op.reduce)
    {
        return run(DenseOp{.layer = op.expand, .a = *means});
    }

    ID3D11PixelShader *const gateMlp = impl.gateMlps[op.expand.index];
    if (!gateMlp)
    {
        return run(DenseOp{.layer = op.expand, .a = run(DenseOp{.layer = *op.reduce, .a = *means})});
    }

    const Impl::LayerResources &reduce = impl.layers[op.reduce->index];
    const Impl::LayerResources &expand = impl.layers[op.expand.index];
    const Impl::D3D11Tensor &output = impl.allocate(1, 1, op.expand.outputSlices);
    impl.draw(gateMlp, output,
              Impl::PassTextures{.tensor = means->view.Get(),
                                 .weights = reduce.weights.Get(),
                                 .bias = reduce.bias.Get(),
                                 .weightsE = expand.weights.Get(),
                                 .biasE = expand.bias.Get()});
    return output;
}

void MPLSOpsD3D11::run(const DeconvOp &op)
{
    Impl &impl = *impl_;
    const Impl::LayerResources &resources = impl.layers[op.layer.index];
    impl.draw(resources.shader, impl.probability, kModelWidth, kModelHeight,
              Impl::PassTextures{
                  .tensor = Impl::viewOf(&op.a), .weights = resources.weights.Get(), .bias = resources.bias.Get()});
}

} // namespace BackgroundRemoval
