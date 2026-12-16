// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

#if defined(_WIN32)
#include <d3d11.h>
#include <wrl/client.h>
#else
#error "The Direct3D 11 applet is built only on Windows."
#endif

namespace BackgroundRemoval
{

/// Throws std::runtime_error naming what and the result when it failed.
void throwIfFailed(HRESULT result, const char *what);

/// Compiles HLSL as libobs-d3d11 compiles the shaders of an effect: D3DCompile() at D3DCOMPILE_OPTIMIZATION_LEVEL3, for
/// target such as "vs_4_0" or "ps_4_0", from the function entry.
/// @throws std::runtime_error with the messages of the compiler when it fails.
auto compileShader(const std::string &source, const char *name, const char *entry, const char *target)
    -> Microsoft::WRL::ComPtr<ID3DBlob>;

/// A Direct3D 11 device on the default adapter, of the feature levels libobs-d3d11 asks for, 11.0 down to 10.0, for the
/// Direct3D 11 backends of MPLSApplet: the checks, which draw into textures of their own, and the app, which draws into
/// a swap chain of its window besides. With MPLS_D3D11_DEBUG set in the environment, the device has the debug layer,
/// which needs the Graphics Tools of Windows, and the device prints the warnings and errors it recorded to the standard
/// error when it is destroyed.
class D3D11Device final
{
  public:
    /// Creates the device.
    /// @throws std::runtime_error when it cannot be created.
    D3D11Device();
    ~D3D11Device() noexcept;

    D3D11Device(const D3D11Device &) = delete;
    auto operator=(const D3D11Device &) -> D3D11Device & = delete;
    D3D11Device(D3D11Device &&) = delete;
    auto operator=(D3D11Device &&) -> D3D11Device & = delete;

    [[nodiscard]] auto device() const noexcept -> ID3D11Device *
    {
        return device_.Get();
    }

    [[nodiscard]] auto context() const noexcept -> ID3D11DeviceContext *
    {
        return context_.Get();
    }

    /// The adapter and the feature level.
    [[nodiscard]] auto description() const -> std::string;

  private:
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
};

} // namespace BackgroundRemoval
