// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

// The pixel shaders of MaskCompositor shared by the backends that run them as HLSL: MaskCompositorOpsEffect, through
// the effect parser of libobs, and MaskCompositorOpsD3D11, through D3DCompile. Each backend declares the textures, the
// parameters, linearSampler and VertData itself, then appends MaskCompositorCodeHLSL::kPixelShaders. The pixel shaders
// return TARGET, which libobs translates and MaskCompositorOpsD3D11 defines as SV_Target. They keep to the HLSL that
// libobs also turns into GLSL, since the plugin runs the effect on OpenGL as well.

namespace BackgroundRemoval::MaskCompositorCodeHLSL
{

// clang-format off
inline constexpr char kPixelShaders[] = R"HLSL(
/*
 * The share of the foreground in the 5x5 window around the fragment of the mask, where a texel is
 * foreground when its probability reaches the threshold. Only texels inside the probability are
 * counted, as ONNX AveragePool with count_include_pad = 0.
 * Uniforms: probability, threshold, maskWidth, maskHeight.
 */
float4 PS_RefineMask(VertData v_in) : TARGET
{
	int x = int(v_in.uv.x * float(maskWidth));
	int y = int(v_in.uv.y * float(maskHeight));
	float foreground = 0.0;
	float count = 0.0;
	for (int dy = -2; dy <= 2; dy++) {
		for (int dx = -2; dx <= 2; dx++) {
			int tx = x + dx;
			int ty = y + dy;
			float inside = (tx >= 0 && tx < maskWidth && ty >= 0 && ty < maskHeight) ? 1.0 : 0.0;
			// The Metal renderer of OBS Studio splits the arguments of int3() at every comma, so they hold no calls.
			int cx = clamp(tx, 0, maskWidth - 1);
			int cy = clamp(ty, 0, maskHeight - 1);
			int3 coords = int3(cx, cy, 0);
			foreground += step(threshold, probability.Load(coords).r) * inside;
			count += inside;
		}
	}
	float share = foreground / count;
	return float4(share, share, share, 1.0);
}

/*
 * 1 in the foreground, 0 in the background.
 * Uniforms: mask.
 */
float foregroundAt(float2 uv)
{
	return step(0.5, mask.Sample(linearSampler, uv).r);
}

/*
 * The foreground probability of a fragment: the refined mask, transformed. The transform is the
 * identity for now. The focus distance is measured against this, so changing what the blur follows
 * is a change of this function alone.
 * Uniforms: mask.
 */
float foregroundProbability(float2 uv)
{
	return mask.Sample(linearSampler, uv).r;
}

/*
 * The strength for a fragment: strength times its focus distance, the blend of the distances of the
 * person (focus point 0) and the background (focus point 1) by its foreground probability; see
 * PS_Upsample.
 * Uniforms: mask, focusPoint, strength.
 */
float fragmentStrength(float2 uv)
{
	float foreground = foregroundProbability(uv);
	return strength * (foreground * focusPoint + (1.0 - foreground) * (1.0 - focusPoint));
}

/*
 * A texel of the frame in straight alpha. The frame is rendered premultiplied, as
 * obs_source_process_filter_begin() renders a filter's target, and is blurred so, which is how
 * transparency blurs correctly. OBS blends what a filter draws by its alpha, so the final draws
 * divide the color by it, as the filters of OBS Studio do.
 */
float4 straightAlpha(float4 premultiplied)
{
	premultiplied.rgb *= (premultiplied.a > 0.0) ? (1.0 / premultiplied.a) : 0.0;
	return premultiplied;
}

/*
 * The image with the background removed, in straight alpha.
 * Uniforms: image, mask.
 */
float4 PS_RemoveBackground(VertData v_in) : TARGET
{
	return straightAlpha(image.Sample(linearSampler, v_in.uv)) * foregroundAt(v_in.uv);
}

/*
 * The downsample filter of Dual filtering (Marius Bjorge, "Bandwidth-Efficient Rendering",
 * SIGGRAPH 2015): the center at weight 1/2 and the four corners of the output texel at 1/8 each.
 * halfPixel is half a texel of the output, the lower resolution, in uv.
 * Uniforms: image, halfPixel.
 */
float4 PS_Downsample(VertData v_in) : TARGET
{
	float2 uv = v_in.uv;
	float4 sum = image.Sample(linearSampler, uv) * 4.0;
	sum += image.Sample(linearSampler, uv - halfPixel);
	sum += image.Sample(linearSampler, uv + halfPixel);
	sum += image.Sample(linearSampler, uv + float2(halfPixel.x, -halfPixel.y));
	sum += image.Sample(linearSampler, uv - float2(halfPixel.x, -halfPixel.y));
	return sum / 8.0;
}

/*
 * The upsample filter of Dual filtering (Bjorge, SIGGRAPH 2015): four diagonal taps at 1/6 and four
 * axial taps twice as far at 1/12, a ring around the fragment. halfPixel is half a texel of the
 * input, the lower resolution, in uv. The result is blended with the same level before the blur by
 * the weight of this level for the fragment:
 *   focus distance = q focusPoint + (1 - q) (1 - focusPoint), with q the foreground probability:
 *     the person lies at focus point 0 and the background at 1, and a fragment is q of the one and
 *     1 - q of the other, so its distance is the blend of theirs. The outline between them is not a
 *     depth of its own, so it is never in focus by itself;
 *   t = strength * focus distance, the strength for the fragment;
 *   weight = clamp((t (2 t^2 + 1) - levelOffset) * levelScale, 0, 1).
 * The distance is linear in q, so computing it here gives the same as at the size of the mask and
 * magnified, without a pass of its own.
 * See blurLevelOffset() and blurLevelScale() in BlurLevels.hpp for levelOffset and levelScale.
 * Uniforms: blurred (the lower level), image (this level before the blur), mask, focusPoint,
 * halfPixel, strength, levelOffset, levelScale.
 */
/*
 * The ring of the upsample filter of Dual filtering around the fragment, from the lower level in
 * blurred; halfPixel is half a texel of it.
 * Uniforms: blurred, halfPixel.
 */
float4 dualUpsample(float2 uv)
{
	float4 sum = blurred.Sample(linearSampler, uv + float2(-halfPixel.x * 2.0, 0.0));
	sum += blurred.Sample(linearSampler, uv + float2(-halfPixel.x, halfPixel.y)) * 2.0;
	sum += blurred.Sample(linearSampler, uv + float2(0.0, halfPixel.y * 2.0));
	sum += blurred.Sample(linearSampler, uv + float2(halfPixel.x, halfPixel.y)) * 2.0;
	sum += blurred.Sample(linearSampler, uv + float2(halfPixel.x * 2.0, 0.0));
	sum += blurred.Sample(linearSampler, uv + float2(halfPixel.x, -halfPixel.y)) * 2.0;
	sum += blurred.Sample(linearSampler, uv + float2(0.0, -halfPixel.y * 2.0));
	sum += blurred.Sample(linearSampler, uv + float2(-halfPixel.x, -halfPixel.y)) * 2.0;
	return sum / 12.0;
}

/*
 * The weight of a level for a fragment whose strength is t.
 * Uniforms: levelOffset, levelScale.
 */
float levelWeight(float t)
{
	return clamp((t * (2.0 * t * t + 1.0) - levelOffset) * levelScale, 0.0, 1.0);
}

float4 PS_Upsample(VertData v_in) : TARGET
{
	float2 uv = v_in.uv;
	return lerp(image.Sample(linearSampler, uv), dualUpsample(uv), levelWeight(fragmentStrength(uv)));
}

/*
 * The frame as it is, in straight alpha, for a blur of strength 0.
 * Uniforms: image.
 */
float4 PS_DrawFrame(VertData v_in) : TARGET
{
	return straightAlpha(image.Sample(linearSampler, v_in.uv));
}

/*
 * The blurred image in straight alpha: the frame blended with pyramid level kBlurStopLevel,
 * magnified bilinearly, by the weight of levels 1 to kBlurStopLevel taken as one level,
 * levelOffset 0 and levelScale blurStopScale(kBlurStopLevel), in linear space. A fragment in focus
 * takes the frame as it is, so the subject keeps the frame's resolution; the bilinear magnification
 * makes the strength approximate below the resolution of that level. The alpha is the frame's,
 * blurred with it, so an opaque source stays opaque and a translucent one keeps its transparency.
 * Uniforms: image (the frame), blurred (the level), mask, focusPoint, strength, levelOffset,
 * levelScale.
 */
float4 PS_DrawBlurred(VertData v_in) : TARGET
{
	float2 uv = v_in.uv;
	return straightAlpha(lerp(image.Sample(linearSampler, uv), blurred.Sample(linearSampler, uv),
				  levelWeight(fragmentStrength(uv))));
}

)HLSL";
// clang-format on

} // namespace BackgroundRemoval::MaskCompositorCodeHLSL
