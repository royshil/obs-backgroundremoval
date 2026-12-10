// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#include "D3D11Support.hpp"

#include <cstdio>
#include <stdexcept>
#include <string>

#include <d3dcompiler.h>

namespace BackgroundRemoval
{

extern const char kSpriteVertexShader[] = R"HLSL(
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

void throwIfFailed(HRESULT result, const char *what)
{
    if (FAILED(result))
    {
        char code[16];
        std::snprintf(code, sizeof(code), "0x%08lX", static_cast<unsigned long>(result));
        throw std::runtime_error(std::string(what) + ": HRESULT " + code);
    }
}

auto compileShader(const std::string &source, const char *name, const char *entry, const char *target)
    -> Microsoft::WRL::ComPtr<ID3DBlob>
{
    Microsoft::WRL::ComPtr<ID3DBlob> shader;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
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

} // namespace BackgroundRemoval
