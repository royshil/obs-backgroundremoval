// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "MaskCompositorOpsD3D11.hpp"

#include "MaskCompositorCodeHLSL.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>

#include <d3dcompiler.h>

using Microsoft::WRL::ComPtr;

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

// The uniforms of MaskCompositorOpsEffect.cpp at the registers MaskCompositorOpsD3D11 binds them to, the parameters in
// a constant buffer as libobs-d3d11 gathers them into one, and TARGET as libobs-d3d11 translates it. The pixel shaders
// of MaskCompositorCodeHLSL.hpp follow them, and each is compiled from its own entry point.
// clang-format off
constexpr char kDeclarations[] = R"HLSL(
#define TARGET SV_Target
Texture2D image : register(t0);
Texture2D blurred : register(t1);
Texture2D mask : register(t2);
Texture2D probability : register(t3);
Texture2D guide : register(t4);

cbuffer Params : register(b0)
{
	float2 halfPixel;
	float threshold;
	int maskWidth;
	int maskHeight;
	float strength;
	float focusPoint;
	float levelOffset;
	float levelScale;
	float eps;
	float boxRadius;
};

SamplerState linearSampler : register(s0);

struct VertData {
	float4 pos : SV_Position;
	float2 uv : TEXCOORD0;
};

)HLSL";
// clang-format on

/// The constant buffer Params of kDeclarations, in its packing.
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
    std::array<float, 1> padding = {0.0F};
};

static_assert(sizeof(Params) == 48, "Params is not packed as the constant buffer");

/// The registers of the textures of the pixel shaders, as kDeclarations declares them.
enum TextureRegister : UINT
{
    kImage = 0,
    kBlurred,
    kMask,
    kProbability,
    kGuide,
    kTextureRegisterCount,
};

auto d3d11Image(const MaskCompositorOps::Image &image) noexcept -> const MaskCompositorOpsD3D11::D3D11Image &
{
    return static_cast<const MaskCompositorOpsD3D11::D3D11Image &>(image);
}

} // namespace

struct MaskCompositorOpsD3D11::Impl
{
    /// Whether a pass reads colour as it is stored and writes it so, or reads it decoded from sRGB and writes it
    /// encoded with blending, as the draws do.
    enum class Space
    {
        kRaw,
        kLinear,
    };

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VertexShader> vertexShader;
    ComPtr<ID3D11RasterizerState> rasterizerState;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11BlendState> blendState;
    ComPtr<ID3D11Buffer> params;
    ComPtr<ID3D11PixelShader> refineMask;
    ComPtr<ID3D11PixelShader> copyMask;
    ComPtr<ID3D11PixelShader> guideInputs;
    ComPtr<ID3D11PixelShader> boxFilterHorizontal;
    ComPtr<ID3D11PixelShader> boxFilterVertical;
    ComPtr<ID3D11PixelShader> guidedCoefficients;
    ComPtr<ID3D11PixelShader> guidedFinalize;
    ComPtr<ID3D11PixelShader> downsample;
    ComPtr<ID3D11PixelShader> upsample;
    ComPtr<ID3D11PixelShader> removeBackground;
    ComPtr<ID3D11PixelShader> drawFrame;
    ComPtr<ID3D11PixelShader> drawBlurred;

    ComPtr<ID3D11RenderTargetView> output;
    std::array<float, 4> clearColor{};
    bool outputCleared = false;

    auto makePixelShader(const std::string &source, const char *entry) const -> ComPtr<ID3D11PixelShader>
    {
        const ComPtr<ID3DBlob> blob = compileShader(source, entry, entry, "ps_4_0");
        ComPtr<ID3D11PixelShader> shader;
        throwIfFailed(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader),
                      "Failed to create a mask compositor Direct3D 11 pixel shader");
        return shader;
    }

    /// Draws one pass that covers target, of width x height, with the textures and the params. The first draw into the
    /// output clears it.
    void draw(ID3D11PixelShader *shader, ID3D11RenderTargetView *target, std::uint32_t width, std::uint32_t height,
              Space space, const Params &values, ID3D11ShaderResourceView *image, ID3D11ShaderResourceView *blurred,
              ID3D11ShaderResourceView *maskView, ID3D11ShaderResourceView *probabilityView,
              ID3D11ShaderResourceView *guideView = nullptr) noexcept
    {
        if (!target)
        {
            return;
        }
        ID3D11DeviceContext &immediate = *context.Get();
        // The target first, which unbinds it as a texture of the pass before, then the textures of this pass.
        immediate.OMSetRenderTargets(1, &target, nullptr);
        if (space == Space::kLinear)
        {
            if (target == output.Get() && !outputCleared)
            {
                immediate.ClearRenderTargetView(target, clearColor.data());
                outputCleared = true;
            }
            // The blend of a filter in OBS: by the source alpha, for the colour and the alpha alike.
            immediate.OMSetBlendState(blendState.Get(), nullptr, 0xFFFFFFFF);
        }
        else
        {
            immediate.OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        }
        const D3D11_VIEWPORT viewport{0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height), 0.0F, 1.0F};
        immediate.RSSetViewports(1, &viewport);
        immediate.RSSetState(rasterizerState.Get());
        immediate.OMSetDepthStencilState(nullptr, 0);
        immediate.IASetInputLayout(nullptr);
        immediate.IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        immediate.VSSetShader(vertexShader.Get(), nullptr, 0);
        immediate.PSSetShader(shader, nullptr, 0);
        immediate.UpdateSubresource(params.Get(), 0, nullptr, &values, 0, 0);
        ID3D11Buffer *const buffer = params.Get();
        immediate.PSSetConstantBuffers(0, 1, &buffer);
        ID3D11SamplerState *const samplerState = sampler.Get();
        immediate.PSSetSamplers(0, 1, &samplerState);
        const std::array<ID3D11ShaderResourceView *, kTextureRegisterCount> textures = {image, blurred, maskView,
                                                                                        probabilityView, guideView};
        immediate.PSSetShaderResources(0, kTextureRegisterCount, textures.data());
        immediate.Draw(4, 0);

        const std::array<ID3D11ShaderResourceView *, kTextureRegisterCount> none{};
        immediate.PSSetShaderResources(0, kTextureRegisterCount, none.data());
        immediate.OMSetRenderTargets(0, nullptr, nullptr);
        immediate.OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    }

    /// The view a pass reads an image through: decoded from sRGB in linear space, as it is stored otherwise.
    static auto viewOf(const Image &image, Space space) noexcept -> ID3D11ShaderResourceView *
    {
        const D3D11Image &d3d11 = d3d11Image(image);
        return space == Space::kLinear ? d3d11.decodingView.Get() : d3d11.view.Get();
    }
};

auto MaskCompositorOpsD3D11::wrap(ID3D11Texture2D *texture) -> std::unique_ptr<D3D11Image>
{
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    DXGI_FORMAT stored = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT decoded = DXGI_FORMAT_UNKNOWN;
    switch (desc.Format)
    {
    case DXGI_FORMAT_R8_UNORM:
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        stored = decoded = desc.Format;
        break;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        stored = DXGI_FORMAT_B8G8R8A8_UNORM;
        decoded = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        break;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        stored = DXGI_FORMAT_R8G8B8A8_UNORM;
        decoded = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        break;
    default:
        throw std::runtime_error(
            "A mask compositor Direct3D 11 image is not R8_UNORM, a typeless RGBA8 or a float RGBA");
    }

    ComPtr<ID3D11Device> device;
    texture->GetDevice(&device);
    auto image = std::make_unique<D3D11Image>();
    image->texture = texture;
    image->width = desc.Width;
    image->height = desc.Height;
    if (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipLevels = 1;
        view.Format = stored;
        throwIfFailed(device->CreateShaderResourceView(texture, &view, &image->view),
                      "Failed to create a view of a mask compositor Direct3D 11 image");
        image->decodingView = image->view;
        if (decoded != stored)
        {
            view.Format = decoded;
            throwIfFailed(device->CreateShaderResourceView(texture, &view, &image->decodingView),
                          "Failed to create a view of a mask compositor Direct3D 11 image");
        }
    }
    if (desc.BindFlags & D3D11_BIND_RENDER_TARGET)
    {
        D3D11_RENDER_TARGET_VIEW_DESC target{};
        target.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        target.Format = stored;
        throwIfFailed(device->CreateRenderTargetView(texture, &target, &image->target),
                      "Failed to create a target of a mask compositor Direct3D 11 image");
        image->encodingTarget = image->target;
        if (decoded != stored)
        {
            target.Format = decoded;
            throwIfFailed(device->CreateRenderTargetView(texture, &target, &image->encodingTarget),
                          "Failed to create a target of a mask compositor Direct3D 11 image");
        }
    }
    return image;
}

MaskCompositorOpsD3D11::MaskCompositorOpsD3D11(ID3D11Device *device) : impl_(std::make_unique<Impl>())
{
    Impl &impl = *impl_;
    impl.device = device;
    device->GetImmediateContext(&impl.context);

    const ComPtr<ID3DBlob> vertexBlob = compileShader(kSpriteVertexShader, "VSDefault", "main", "vs_4_0");
    throwIfFailed(device->CreateVertexShader(vertexBlob->GetBufferPointer(), vertexBlob->GetBufferSize(), nullptr,
                                             &impl.vertexShader),
                  "Failed to create the mask compositor Direct3D 11 vertex shader");
    const std::string source = std::string(kDeclarations) + MaskCompositorCodeHLSL::kPixelShaders;
    impl.refineMask = impl.makePixelShader(source, "PS_RefineMask");
    impl.copyMask = impl.makePixelShader(source, "PS_CopyMask");
    impl.guideInputs = impl.makePixelShader(source, "PS_Guide");
    impl.boxFilterHorizontal = impl.makePixelShader(source, "PS_BoxFilterHorizontal");
    impl.boxFilterVertical = impl.makePixelShader(source, "PS_BoxFilterVertical");
    impl.guidedCoefficients = impl.makePixelShader(source, "PS_GuidedCoefficients");
    impl.guidedFinalize = impl.makePixelShader(source, "PS_GuidedFinalize");
    impl.downsample = impl.makePixelShader(source, "PS_Downsample");
    impl.upsample = impl.makePixelShader(source, "PS_Upsample");
    impl.removeBackground = impl.makePixelShader(source, "PS_RemoveBackground");
    impl.drawFrame = impl.makePixelShader(source, "PS_DrawFrame");
    impl.drawBlurred = impl.makePixelShader(source, "PS_DrawBlurred");

    // The rasterizer of libobs-d3d11 with culling off: a sprite is drawn whatever its winding.
    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_NONE;
    rasterizer.DepthClipEnable = TRUE;
    throwIfFailed(device->CreateRasterizerState(&rasterizer, &impl.rasterizerState),
                  "Failed to create the mask compositor Direct3D 11 rasterizer state");

    // linearSampler of the effect: Filter = Linear, AddressU = AddressV = Clamp, as libobs-d3d11 makes it.
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    throwIfFailed(device->CreateSamplerState(&sampler, &impl.sampler),
                  "Failed to create the mask compositor Direct3D 11 sampler");

    D3D11_BLEND_DESC blend{};
    D3D11_RENDER_TARGET_BLEND_DESC &target = blend.RenderTarget[0];
    target.BlendEnable = TRUE;
    target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOp = D3D11_BLEND_OP_ADD;
    target.SrcBlendAlpha = D3D11_BLEND_SRC_ALPHA;
    target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    throwIfFailed(device->CreateBlendState(&blend, &impl.blendState),
                  "Failed to create the mask compositor Direct3D 11 blend state");

    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = sizeof(Params);
    buffer.Usage = D3D11_USAGE_DEFAULT;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    throwIfFailed(device->CreateBuffer(&buffer, nullptr, &impl.params),
                  "Failed to create the mask compositor Direct3D 11 constant buffer");
}

MaskCompositorOpsD3D11::~MaskCompositorOpsD3D11() noexcept = default;

void MaskCompositorOpsD3D11::begin(const Image &output, std::array<float, 4> clearColor) noexcept
{
    impl_->output = d3d11Image(output).encodingTarget;
    impl_->clearColor = clearColor;
    impl_->outputCleared = false;
}

auto MaskCompositorOpsD3D11::createImage(std::uint32_t width, std::uint32_t height, Format format)
    -> std::unique_ptr<Image>
{
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    switch (format)
    {
    case Format::kMask:
        desc.Format = DXGI_FORMAT_R8_UNORM;
        break;
    case Format::kColor:
        desc.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS;
        break;
    case Format::kFloat:
        desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        break;
    case Format::kHalf:
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        break;
    }
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture;
    throwIfFailed(impl_->device->CreateTexture2D(&desc, nullptr, &texture),
                  "Failed to create a mask compositor Direct3D 11 texture");
    return wrap(texture.Get());
}

void MaskCompositorOpsD3D11::run(const RefineMaskOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    params.maskWidth = static_cast<std::int32_t>(op.probability.width);
    params.maskHeight = static_cast<std::int32_t>(op.probability.height);
    impl_->draw(impl_->refineMask.Get(), d3d11Image(op.target).target.Get(), op.target.width, op.target.height,
                Impl::Space::kRaw, params, nullptr, nullptr, nullptr, d3d11Image(op.probability).view.Get());
}

void MaskCompositorOpsD3D11::run(const CopyMaskOp &op) noexcept
{
    impl_->draw(impl_->copyMask.Get(), d3d11Image(op.target).target.Get(), op.target.width, op.target.height,
                Impl::Space::kRaw, Params{}, nullptr, nullptr, nullptr, d3d11Image(op.probability).view.Get());
}

void MaskCompositorOpsD3D11::run(const GuideOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    impl_->draw(impl_->guideInputs.Get(), d3d11Image(op.target).target.Get(), op.target.width, op.target.height,
                Impl::Space::kRaw, params, Impl::viewOf(op.frame, Impl::Space::kRaw), nullptr, nullptr,
                d3d11Image(op.probability).view.Get());
}

void MaskCompositorOpsD3D11::run(const BoxFilterOp &op) noexcept
{
    Params params;
    params.maskWidth = static_cast<std::int32_t>(op.source.width);
    params.maskHeight = static_cast<std::int32_t>(op.source.height);
    params.boxRadius = static_cast<float>(op.radius);
    impl_->draw((op.vertical ? impl_->boxFilterVertical : impl_->boxFilterHorizontal).Get(),
                d3d11Image(op.target).target.Get(), op.target.width, op.target.height, Impl::Space::kRaw, params,
                nullptr, nullptr, nullptr, nullptr, d3d11Image(op.source).view.Get());
}

void MaskCompositorOpsD3D11::run(const GuidedCoefficientsOp &op) noexcept
{
    Params params;
    params.maskWidth = static_cast<std::int32_t>(op.means.width);
    params.maskHeight = static_cast<std::int32_t>(op.means.height);
    params.eps = op.eps;
    impl_->draw(impl_->guidedCoefficients.Get(), d3d11Image(op.target).target.Get(), op.target.width, op.target.height,
                Impl::Space::kRaw, params, nullptr, nullptr, nullptr, nullptr, d3d11Image(op.means).view.Get());
}

void MaskCompositorOpsD3D11::run(const GuidedFinalizeOp &op) noexcept
{
    impl_->draw(impl_->guidedFinalize.Get(), d3d11Image(op.target).target.Get(), op.target.width, op.target.height,
                Impl::Space::kRaw, Params{}, Impl::viewOf(op.frame, Impl::Space::kRaw), nullptr, nullptr, nullptr,
                d3d11Image(op.coefficients).view.Get());
}

void MaskCompositorOpsD3D11::run(const DownsampleOp &op) noexcept
{
    Params params;
    params.halfPixel = op.halfPixel;
    impl_->draw(impl_->downsample.Get(), d3d11Image(op.target).target.Get(), op.target.width, op.target.height,
                Impl::Space::kRaw, params, Impl::viewOf(op.source, Impl::Space::kRaw), nullptr, nullptr, nullptr);
}

void MaskCompositorOpsD3D11::run(const UpsampleOp &op) noexcept
{
    Params params;
    params.halfPixel = op.halfPixel;
    params.strength = op.strength;
    params.focusPoint = op.focusPoint;
    params.levelOffset = op.levelOffset;
    params.levelScale = op.levelScale;
    params.threshold = op.threshold;
    impl_->draw(impl_->upsample.Get(), d3d11Image(op.target).target.Get(), op.target.width, op.target.height,
                Impl::Space::kRaw, params, Impl::viewOf(op.unblurred, Impl::Space::kRaw),
                Impl::viewOf(op.lower, Impl::Space::kRaw), d3d11Image(op.mask).view.Get(), nullptr);
}

// As render_filter_tex() draws an sRGB-aware filter: the frame and the blur read decoded, the mask as it is, and the
// output blended in linear space.
void MaskCompositorOpsD3D11::run(const RemoveBackgroundOp &op) noexcept
{
    Params params;
    params.threshold = op.threshold;
    impl_->draw(impl_->removeBackground.Get(), impl_->output.Get(), op.frame.width, op.frame.height,
                Impl::Space::kLinear, params, Impl::viewOf(op.frame, Impl::Space::kLinear), nullptr,
                d3d11Image(op.mask).view.Get(), nullptr);
}

void MaskCompositorOpsD3D11::run(const DrawFrameOp &op) noexcept
{
    impl_->draw(impl_->drawFrame.Get(), impl_->output.Get(), op.frame.width, op.frame.height, Impl::Space::kLinear,
                Params{}, Impl::viewOf(op.frame, Impl::Space::kLinear), nullptr, nullptr, nullptr);
}

void MaskCompositorOpsD3D11::run(const DrawBlurredOp &op) noexcept
{
    Params params;
    params.strength = op.strength;
    params.focusPoint = op.focusPoint;
    params.levelOffset = op.levelOffset;
    params.levelScale = op.levelScale;
    params.threshold = op.threshold;
    impl_->draw(impl_->drawBlurred.Get(), impl_->output.Get(), op.frame.width, op.frame.height, Impl::Space::kLinear,
                params, Impl::viewOf(op.frame, Impl::Space::kLinear), Impl::viewOf(op.blurred, Impl::Space::kLinear),
                d3d11Image(op.mask).view.Get(), nullptr);
}

} // namespace BackgroundRemoval
