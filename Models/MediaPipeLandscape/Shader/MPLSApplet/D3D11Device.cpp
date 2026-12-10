// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "D3D11Device.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <d3d11sdklayers.h>
#include <dxgi.h>

namespace BackgroundRemoval
{

D3D11Device::D3D11Device()
{
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (std::getenv("MPLS_D3D11_DEBUG"))
    {
        flags |= D3D11_CREATE_DEVICE_DEBUG;
    }
    throwIfFailed(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                                    static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &device_, nullptr,
                                    &context_),
                  "Failed to create a Direct3D 11 device");
}

D3D11Device::~D3D11Device() noexcept
{
    Microsoft::WRL::ComPtr<ID3D11InfoQueue> infoQueue;
    if (FAILED(device_.As(&infoQueue)))
    {
        return;
    }
    const UINT64 count = infoQueue->GetNumStoredMessages();
    UINT64 reported = 0;
    for (UINT64 index = 0; index < count; ++index)
    {
        SIZE_T length = 0;
        if (FAILED(infoQueue->GetMessage(index, nullptr, &length)))
        {
            continue;
        }
        std::vector<char> storage(length);
        auto *const message = reinterpret_cast<D3D11_MESSAGE *>(storage.data());
        if (SUCCEEDED(infoQueue->GetMessage(index, message, &length)) &&
            message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING)
        {
            std::fprintf(stderr, "Direct3D 11: %.*s\n", static_cast<int>(message->DescriptionByteLength),
                         message->pDescription);
            ++reported;
        }
    }
    std::fprintf(stderr, "Direct3D 11 debug layer: %llu warnings and errors\n",
                 static_cast<unsigned long long>(reported));
}

auto D3D11Device::description() const -> std::string
{
    std::string adapterName = "?";
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc{};
    if (SUCCEEDED(device_.As(&dxgiDevice)) && SUCCEEDED(dxgiDevice->GetAdapter(&adapter)) &&
        SUCCEEDED(adapter->GetDesc(&desc)))
    {
        const int length = WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, nullptr, 0, nullptr, nullptr);
        if (length > 1)
        {
            // The conversion writes the terminating NUL too, which the string then drops.
            adapterName.assign(static_cast<std::size_t>(length), '\0');
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, adapterName.data(), length, nullptr, nullptr);
            adapterName.pop_back();
        }
    }
    const D3D_FEATURE_LEVEL level = device_->GetFeatureLevel();
    char version[32];
    std::snprintf(version, sizeof(version), "%d.%d", (level >> 12) & 0xF, (level >> 8) & 0xF);
    return adapterName + ", Direct3D 11 feature level " + version;
}

} // namespace BackgroundRemoval
