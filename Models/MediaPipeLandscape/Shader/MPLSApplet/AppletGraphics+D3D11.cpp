// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

// AppletGraphics on Direct3D 11, for Windows: MPLSOpsD3D11 on the immediate context of a
// device of D3D11Device, which also draws the output into a flip-model swap chain of the window.

#include "AppletGraphics.hpp"
#include "D3D11Device.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <dxgi1_2.h>

#include <BackgroundRemoval/MediaPipeLandscapeShader/MPLSOpsD3D11.hpp>

namespace BackgroundRemoval
{

namespace
{

using Microsoft::WRL::ComPtr;

/// A strip of four vertices over the viewport, from SV_VertexID without a vertex buffer, with the uv of the image: its
/// top row, row 0 of the texture, at the top. The pixel shaders draw the video opaque, and the diagnostics as they are,
/// to be blended over it.
constexpr char kWindowShaders[] = R"HLSL(
cbuffer Constants : register(b0)
{
    float mirror;
    float3 padding;
};

Texture2D image : register(t0);
SamplerState imageSampler : register(s0);

struct VertexOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VertexOut VertexMain(uint id : SV_VertexID)
{
    float2 position = float2(float(id & 1u), float(id >> 1u));
    VertexOut result;
    result.uv = float2(mirror > 0.5 ? 1.0 - position.x : position.x, 1.0 - position.y);
    result.position = float4(position * 2.0 - 1.0, 0.0, 1.0);
    return result;
}

float4 VideoMain(VertexOut input) : SV_Target
{
    return float4(image.Sample(imageSampler, input.uv).rgb, 1.0);
}

float4 OverlayMain(VertexOut input) : SV_Target
{
    return image.Sample(imageSampler, input.uv);
}
)HLSL";

/// The window, which goes last.
class Window final
{
  public:
    explicit Window(const char *title)
        : window_(SDL_CreateWindow(title, 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY))
    {
        if (window_ == nullptr)
        {
            throwSDLError("Cannot create the window");
        }
    }

    Window(const Window &) = delete;
    auto operator=(const Window &) -> Window & = delete;
    Window(Window &&) = delete;
    auto operator=(Window &&) -> Window & = delete;

    ~Window() noexcept
    {
        SDL_DestroyWindow(window_);
    }

    [[nodiscard]] auto get() const noexcept -> SDL_Window *
    {
        return window_;
    }

  private:
    SDL_Window *window_;
};

class AppletGraphicsD3D11 final : public AppletGraphics
{
  public:
    AppletGraphicsD3D11(const char *title, const Settings &settings)
        : window_(title), pipeline_(settings, d3d11_.device()),
          probability_(MPLSOpsD3D11::wrap(pipeline_.ops.probabilityTexture()))
    {
        createSwapChain();
        createWindowPipeline();
        D3D11_QUERY_DESC query{};
        query.Query = D3D11_QUERY_EVENT;
        throwIfFailed(device()->CreateQuery(&query, &finished_), "Cannot create a query");
    }

    [[nodiscard]] auto window() const noexcept -> SDL_Window * override
    {
        return window_.get();
    }

    [[nodiscard]] auto description() const -> std::string override
    {
        return d3d11_.description();
    }

    void infer(const std::uint8_t *rgba) override
    {
        pipeline_.infer(rgba);
    }

    void upload(const std::uint8_t *bgra, std::size_t width, std::size_t height) override
    {
        context()->UpdateSubresource(imageOf(pipeline_.frame(width, height)).texture.Get(), 0, nullptr, bgra,
                                     static_cast<UINT>(width * 4), 0);
    }

    void setBackground(const std::uint8_t *bgra, std::size_t width, std::size_t height) override
    {
        context()->UpdateSubresource(imageOf(pipeline_.background(width, height)).texture.Get(), 0, nullptr, bgra,
                                     static_cast<UINT>(width * 4), 0);
    }

    void composite() override
    {
        pipeline_.composite(*probability_);
        // Waits until the GPU has drawn it, as glFinish() does.
        context()->End(finished_.Get());
        BOOL done = FALSE;
        HRESULT result = S_FALSE;
        while ((result = context()->GetData(finished_.Get(), &done, sizeof(done), 0)) == S_FALSE)
        {
        }
        throwIfFailed(result, "Direct3D 11 failed to draw a frame");
        throwIfFailed(device()->GetDeviceRemovedReason(), "The Direct3D 11 device was removed");
    }

    void setSettings(const Settings &settings) override
    {
        pipeline_.apply(settings);
    }

    void setOverlay(const SDL_Surface &overlay) override
    {
        if (!overlayTexture_ || overlayWidth_ != overlay.w || overlayHeight_ != overlay.h)
        {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(overlay.w);
            desc.Height = static_cast<UINT>(overlay.h);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            // SDL_PIXELFORMAT_RGBA32: the bytes R, G, B and A in this order.
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            overlayView_.Reset();
            overlayTexture_.Reset();
            throwIfFailed(device()->CreateTexture2D(&desc, nullptr, &overlayTexture_),
                          "Cannot create the texture of the diagnostics");
            throwIfFailed(device()->CreateShaderResourceView(overlayTexture_.Get(), nullptr, &overlayView_),
                          "Cannot create the view of the diagnostics");
            overlayWidth_ = overlay.w;
            overlayHeight_ = overlay.h;
        }
        context()->UpdateSubresource(overlayTexture_.Get(), 0, nullptr, overlay.pixels,
                                     static_cast<UINT>(overlay.pitch), 0);
    }

    void present(bool mirror, int scale) override
    {
        int drawableWidth = 0;
        int drawableHeight = 0;
        SDL_GetWindowSizeInPixels(window_.get(), &drawableWidth, &drawableHeight);
        if (drawableWidth <= 0 || drawableHeight <= 0)
        {
            return;
        }
        resizeSwapChain(drawableWidth, drawableHeight);

        ID3D11DeviceContext *const context = this->context();
        // Every state the draws need, for the passes of the backends leave theirs on the context.
        ID3D11RenderTargetView *const target = backBufferTarget_.Get();
        context->OMSetRenderTargets(1, &target, nullptr);
        const std::array<float, 4> black{0.0F, 0.0F, 0.0F, 1.0F};
        context->ClearRenderTargetView(target, black.data());
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        context->VSSetShader(vertexShader_.Get(), nullptr, 0);
        context->RSSetState(rasterizerState_.Get());

        if (const MPLSCompositorOps::Image *const output = pipeline_.output())
        {
            const CentredRectangle video = fitFrame(output->width, output->height, drawableWidth, drawableHeight);
            setViewport(video.x, video.y, video.width, video.height);
            draw(videoShader_.Get(), mirror ? mirroredConstants_.Get() : constants_.Get(), imageOf(*output).view.Get(),
                 linearSampler_.Get(), nullptr);
        }
        if (overlayView_)
        {
            setViewport(0, 0, overlayWidth_ * scale, overlayHeight_ * scale);
            draw(overlayShader_.Get(), constants_.Get(), overlayView_.Get(), pointSampler_.Get(), blendState_.Get());
        }
        // The output is a target of the compositor again on the next frame.
        ID3D11ShaderResourceView *const none = nullptr;
        context->PSSetShaderResources(0, 1, &none);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        // Without waiting for the display, as the clock of F paces the frames.
        throwIfFailed(swapChain_->Present(0, 0), "Cannot show a frame in the window");
    }

  private:
    [[nodiscard]] auto device() const noexcept -> ID3D11Device *
    {
        return d3d11_.device();
    }

    [[nodiscard]] auto context() const noexcept -> ID3D11DeviceContext *
    {
        return d3d11_.context();
    }

    [[nodiscard]] static auto imageOf(const MPLSCompositorOps::Image &image) noexcept
        -> const MPLSOpsD3D11::D3D11Image &
    {
        return static_cast<const MPLSOpsD3D11::D3D11Image &>(image);
    }

    void createSwapChain()
    {
        auto *const hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window_.get()),
                                                                    SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        if (hwnd == nullptr)
        {
            throwSDLError("Cannot get the HWND of the window");
        }
        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        throwIfFailed(d3d11_.device()->QueryInterface(IID_PPV_ARGS(&dxgiDevice)), "Cannot get the DXGI device");
        throwIfFailed(dxgiDevice->GetAdapter(&adapter), "Cannot get the adapter");
        throwIfFailed(adapter->GetParent(IID_PPV_ARGS(&factory)), "Cannot get the DXGI factory");
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        throwIfFailed(factory->CreateSwapChainForHwnd(device(), hwnd, &desc, nullptr, nullptr, &swapChain_),
                      "Cannot create the swap chain of the window");
        throwIfFailed(factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER), "Cannot associate the window");
    }

    /// Resizes the buffers of the swap chain to the drawable, and makes the target of its back buffer.
    void resizeSwapChain(int width, int height)
    {
        if (backBufferTarget_ && width == backBufferWidth_ && height == backBufferHeight_)
        {
            return;
        }
        context()->OMSetRenderTargets(0, nullptr, nullptr);
        backBufferTarget_.Reset();
        throwIfFailed(
            swapChain_->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_UNKNOWN, 0),
            "Cannot resize the swap chain of the window");
        ComPtr<ID3D11Texture2D> backBuffer;
        throwIfFailed(swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer)), "Cannot get the back buffer");
        throwIfFailed(device()->CreateRenderTargetView(backBuffer.Get(), nullptr, &backBufferTarget_),
                      "Cannot create the target of the back buffer");
        backBufferWidth_ = width;
        backBufferHeight_ = height;
    }

    void createWindowPipeline()
    {
        const std::string source = kWindowShaders;
        const ComPtr<ID3DBlob> vertex = compileShader(source, "MPLSApplet window", "VertexMain", "vs_4_0");
        const ComPtr<ID3DBlob> video = compileShader(source, "MPLSApplet window", "VideoMain", "ps_4_0");
        const ComPtr<ID3DBlob> overlay = compileShader(source, "MPLSApplet window", "OverlayMain", "ps_4_0");
        throwIfFailed(
            device()->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &vertexShader_),
            "Cannot create the vertex shader of the window");
        throwIfFailed(
            device()->CreatePixelShader(video->GetBufferPointer(), video->GetBufferSize(), nullptr, &videoShader_),
            "Cannot create the pixel shader of the video");
        throwIfFailed(device()->CreatePixelShader(overlay->GetBufferPointer(), overlay->GetBufferSize(), nullptr,
                                                  &overlayShader_),
                      "Cannot create the pixel shader of the diagnostics");

        const auto createConstants = [&](float mirror, ComPtr<ID3D11Buffer> &buffer) {
            const std::array<float, 4> values{mirror, 0.0F, 0.0F, 0.0F};
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = sizeof(values);
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SUBRESOURCE_DATA data{};
            data.pSysMem = values.data();
            throwIfFailed(device()->CreateBuffer(&desc, &data, &buffer), "Cannot create the constants of the window");
        };
        createConstants(0.0F, constants_);
        createConstants(1.0F, mirroredConstants_);

        const auto createSampler = [&](D3D11_FILTER filter, ComPtr<ID3D11SamplerState> &sampler) {
            D3D11_SAMPLER_DESC desc{};
            desc.Filter = filter;
            desc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
            desc.MaxLOD = D3D11_FLOAT32_MAX;
            throwIfFailed(device()->CreateSamplerState(&desc, &sampler), "Cannot create a sampler of the window");
        };
        createSampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR, linearSampler_);
        createSampler(D3D11_FILTER_MIN_MAG_MIP_POINT, pointSampler_);

        D3D11_BLEND_DESC blend{};
        blend.RenderTarget[0].BlendEnable = TRUE;
        blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_SRC_ALPHA;
        blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        throwIfFailed(device()->CreateBlendState(&blend, &blendState_), "Cannot create the blend of the diagnostics");

        // The strip faces either way.
        D3D11_RASTERIZER_DESC rasterizer{};
        rasterizer.FillMode = D3D11_FILL_SOLID;
        rasterizer.CullMode = D3D11_CULL_NONE;
        rasterizer.DepthClipEnable = TRUE;
        throwIfFailed(device()->CreateRasterizerState(&rasterizer, &rasterizerState_),
                      "Cannot create the rasterizer state of the window");
    }

    void setViewport(int x, int y, int width, int height) const noexcept
    {
        D3D11_VIEWPORT viewport{};
        viewport.TopLeftX = static_cast<float>(x);
        viewport.TopLeftY = static_cast<float>(y);
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MaxDepth = 1.0F;
        context()->RSSetViewports(1, &viewport);
    }

    void draw(ID3D11PixelShader *shader, ID3D11Buffer *constants, ID3D11ShaderResourceView *view,
              ID3D11SamplerState *sampler, ID3D11BlendState *blend) const noexcept
    {
        ID3D11DeviceContext *const context = this->context();
        context->VSSetConstantBuffers(0, 1, &constants);
        context->PSSetShader(shader, nullptr, 0);
        context->PSSetShaderResources(0, 1, &view);
        context->PSSetSamplers(0, 1, &sampler);
        context->OMSetBlendState(blend, nullptr, 0xFFFFFFFF);
        context->Draw(4, 0);
    }

    // The window first, so that it goes after the swap chain of its HWND.
    Window window_;
    D3D11Device d3d11_;
    AppletPipeline<MPLSOpsD3D11> pipeline_;
    /// The probability of the network, the R8 texture of MPLSOpsD3D11, as the plugin keeps it.
    std::unique_ptr<MPLSOpsD3D11::D3D11Image> probability_;
    ComPtr<ID3D11Query> finished_;

    ComPtr<IDXGISwapChain1> swapChain_;
    ComPtr<ID3D11RenderTargetView> backBufferTarget_;
    int backBufferWidth_ = 0;
    int backBufferHeight_ = 0;
    ComPtr<ID3D11VertexShader> vertexShader_;
    ComPtr<ID3D11PixelShader> videoShader_;
    ComPtr<ID3D11PixelShader> overlayShader_;
    ComPtr<ID3D11Buffer> constants_;
    ComPtr<ID3D11Buffer> mirroredConstants_;
    ComPtr<ID3D11SamplerState> linearSampler_;
    ComPtr<ID3D11SamplerState> pointSampler_;
    ComPtr<ID3D11BlendState> blendState_;
    ComPtr<ID3D11RasterizerState> rasterizerState_;
    ComPtr<ID3D11Texture2D> overlayTexture_;
    ComPtr<ID3D11ShaderResourceView> overlayView_;
    int overlayWidth_ = 0;
    int overlayHeight_ = 0;
};

} // namespace

auto AppletGraphics::create(const char *title, const Settings &settings) -> std::unique_ptr<AppletGraphics>
{
    return std::make_unique<AppletGraphicsD3D11>(title, settings);
}

} // namespace BackgroundRemoval
