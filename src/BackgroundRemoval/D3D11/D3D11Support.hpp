// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

// What the Direct3D 11 backends of MPLSNetwork and MaskCompositor (MPLSOpsD3D11 and MaskCompositorOpsD3D11) need of
// Direct3D 11 besides a device: the declarations, and the compiler of their shaders. Making a device is left to the
// tool that runs them, such as MPLSApplet. The plugin does not build them.

#if defined(_WIN32)
#include <d3d11.h>
#include <wrl/client.h>
#else
#error "The Direct3D 11 backends are built only on Windows."
#endif

#include <string>

namespace BackgroundRemoval
{

/// The HLSL of a vertex shader that draws as gs_draw_sprite() under the projection of the target, from a strip of four
/// vertices without a vertex buffer (Draw(4, 0) as D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP): the vertices and their uv
/// as build_sprite_norm() of libobs makes them, uv 0 at the first texel of the target, row 0, at the top, and 1 past
/// its last, so that the rows of the targets are in the order the CPU writes and reads them. It writes VertData, with
/// pos at SV_Position and uv at TEXCOORD0, as the VSDefault of the effects writes it.
extern const char kSpriteVertexShader[];

/// Throws std::runtime_error naming what and the result when it failed.
void throwIfFailed(HRESULT result, const char *what);

/// Compiles HLSL as libobs-d3d11 compiles the shaders of an effect: D3DCompile() at D3DCOMPILE_OPTIMIZATION_LEVEL3, for
/// target such as "vs_4_0" or "ps_4_0", from the function entry.
/// @throws std::runtime_error with the messages of the compiler when it fails.
auto compileShader(const std::string &source, const char *name, const char *entry, const char *target)
    -> Microsoft::WRL::ComPtr<ID3DBlob>;

} // namespace BackgroundRemoval
