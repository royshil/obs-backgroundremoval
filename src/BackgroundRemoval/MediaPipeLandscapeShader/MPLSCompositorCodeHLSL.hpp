// SPDX-FileCopyrightText: 2026 Kaito Udagawa <umireon@kaito.tokyo>
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

// The pixel shaders of MPLSCompositor shared by the backends that run them as HLSL: MPLSOpsEffect, through the effect
// parser of libobs, and MPLSOpsD3D11, through D3DCompile. Each backend declares the textures, the
// parameters, linearSampler and VertData itself, then appends MPLSCompositorCodeHLSL::kPixelShaders. The pixel shaders
// return TARGET, which libobs translates and MPLSOpsD3D11 defines as SV_Target. They keep to the HLSL that
// libobs also turns into GLSL, since the plugin runs the effect on OpenGL as well.

namespace BackgroundRemoval::MPLSCompositorCodeHLSL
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
 * The probability of the texel of the fragment, unrefined.
 * Uniforms: probability.
 */
float4 PS_CopyMask(VertData v_in) : TARGET
{
	float foreground = probability.Sample(linearSampler, v_in.uv).r;
	return float4(foreground, foreground, foreground, 1.0);
}

/*
 * The opacity of the foreground: 1 where the mask is at least threshold, and 0 elsewhere.
 * Uniforms: mask, threshold.
 */
float foregroundAt(float2 uv)
{
	return step(threshold, mask.Sample(linearSampler, uv).r);
}

/*
 * The inputs of the guided filter (He, Sun and Tang, TPAMI 2013; the fast guided filter of He and
 * Sun, 2015) at the subsampled size of the target: I, the guide, the Rec. 709 luma of the frame as
 * it is encoded; p, the probability thresholded; I p; and I I. The frame and the probability are
 * sampled bilinearly.
 * The Metal renderer of OBS Studio 33.0.3 binds the frame to the probability when the luma comes
 * from a function that reads the frame, so the pass reads both textures itself (SP-00007).
 * Uniforms: image, probability, threshold.
 */
float4 PS_Guide(VertData v_in) : TARGET
{
	float luma = dot(image.Sample(linearSampler, v_in.uv).rgb, float3(0.2126, 0.7152, 0.0722));
	float foreground = step(threshold, probability.Sample(linearSampler, v_in.uv).r);
	return float4(luma, foreground, luma * foreground, luma * luma);
}

/*
 * The mean of each channel of guide over the 2 boxRadius + 1 texels, boxRadius on each side, of a
 * row or a column, counting only the texels inside guide, of maskWidth x maskHeight texels. The two
 * passes give the mean over the window inside the image, as the box filter of the guided filter
 * divides by the number of texels N.
 * Uniforms: guide, maskWidth, maskHeight, boxRadius.
 */
float4 boxMean(float2 uv, int stepX, int stepY)
{
	int x = int(uv.x * float(maskWidth));
	int y = int(uv.y * float(maskHeight));
	float4 sum = float4(0.0, 0.0, 0.0, 0.0);
	float count = 0.0;
	int radius = int(boxRadius);
	for (int d = -radius; d <= radius; d++) {
		int tx = x + d * stepX;
		int ty = y + d * stepY;
		float inside = (tx >= 0 && tx < maskWidth && ty >= 0 && ty < maskHeight) ? 1.0 : 0.0;
		// The Metal renderer of OBS Studio splits the arguments of int3() at every comma, so they hold no calls.
		int cx = clamp(tx, 0, maskWidth - 1);
		int cy = clamp(ty, 0, maskHeight - 1);
		int3 coords = int3(cx, cy, 0);
		sum += guide.Load(coords) * inside;
		count += inside;
	}
	return sum / count;
}

float4 PS_BoxFilterHorizontal(VertData v_in) : TARGET
{
	return boxMean(v_in.uv, 1, 0);
}

float4 PS_BoxFilterVertical(VertData v_in) : TARGET
{
	return boxMean(v_in.uv, 0, 1);
}

/*
 * The coefficients of the guided filter from the means of I, p, I p and I I in guide:
 * a = (mean(I p) - mean(I) mean(p)) / (mean(I I) - mean(I)^2 + eps) and b = mean(p) - a mean(I).
 * Uniforms: guide, maskWidth, maskHeight, eps.
 */
float4 PS_GuidedCoefficients(VertData v_in) : TARGET
{
	int x = int(v_in.uv.x * float(maskWidth));
	int y = int(v_in.uv.y * float(maskHeight));
	int3 coords = int3(x, y, 0);
	float4 means = guide.Load(coords);
	// Rounding can make the variance of a flat window slightly negative, so it is held at 0.
	float variance = max(means.w - means.x * means.x, 0.0);
	float covariance = means.z - means.x * means.y;
	float a = covariance / (variance + eps);
	float b = means.y - a * means.x;
	return float4(a, b, 0.0, 1.0);
}

/*
 * The output of the guided filter at the size of the frame: q = mean(a) I + mean(b), with I the luma
 * of the frame as PS_Guide takes it and the means of the coefficients in guide magnified
 * bilinearly, clamped to [0, 1]. It reads both textures itself, as PS_Guide does.
 * Uniforms: image, guide.
 */
float4 PS_GuidedFinalize(VertData v_in) : TARGET
{
	float4 coefficients = guide.Sample(linearSampler, v_in.uv);
	float luma = dot(image.Sample(linearSampler, v_in.uv).rgb, float3(0.2126, 0.7152, 0.0722));
	float q = saturate(coefficients.r * luma + coefficients.g);
	return float4(q, q, q, 1.0);
}

/*
 * The foreground probability of a fragment: the refined mask, mapped linearly from [0, threshold]
 * to [0, 0.5] and from [threshold, 1] to [0.5, 1], so that the blur follows the outline that
 * threshold draws; at 0.5 the map is the identity. The focus distance is measured against this, so
 * changing what the blur follows is a change of this function alone.
 * Uniforms: mask, threshold.
 */
float foregroundProbability(float2 uv)
{
	float m = mask.Sample(linearSampler, uv).r;
	float below = 0.5 * m / max(threshold, 1.0e-6);
	float above = 0.5 + 0.5 * (m - threshold) / max(1.0 - threshold, 1.0e-6);
	return lerp(below, above, step(threshold, m));
}

/*
 * The strength for a fragment: strength times its focus distance, the blend of the distances of the
 * person (focus point 0) and the background (focus point 1) by its foreground probability; see
 * PS_Upsample.
 * Uniforms: mask, threshold, focusPoint, strength.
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
 * The image with the background removed, in straight alpha: all four channels scaled by the
 * foreground, so that a removed texel is 0 also in its color, whatever blend draws it.
 * Uniforms: image, mask, threshold.
 */
float4 PS_RemoveBackground(VertData v_in) : TARGET
{
	return straightAlpha(image.Sample(linearSampler, v_in.uv)) * foregroundAt(v_in.uv);
}

/*
 * The frame over the background image, premultiplied, in linear space: the frame where it is the
 * foreground, over the background image sampled at uv * backgroundRegion.xy + backgroundRegion.zw,
 * and the background image alone elsewhere. The target stores it encoded, as it stores the frame.
 * The pass reads every texture itself (SP-00007 requirement 2).
 * Uniforms: image (the frame), background, mask, threshold, backgroundRegion.
 */
float4 PS_ReplaceBackground(VertData v_in) : TARGET
{
	float2 uv = v_in.uv;
	float4 person = image.Sample(linearSampler, uv) * step(threshold, mask.Sample(linearSampler, uv).r);
	float4 backdrop = background.Sample(linearSampler, uv * backgroundRegion.xy + backgroundRegion.zw);
	return person + backdrop * (1.0 - person.a);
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
 * Uniforms: blurred (the lower level), image (this level before the blur), mask, threshold,
 * focusPoint, halfPixel, strength, levelOffset, levelScale.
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
 * Uniforms: image (the frame), blurred (the level), mask, threshold, focusPoint, strength,
 * levelOffset, levelScale.
 */
float4 PS_DrawBlurred(VertData v_in) : TARGET
{
	float2 uv = v_in.uv;
	return straightAlpha(lerp(image.Sample(linearSampler, uv), blurred.Sample(linearSampler, uv),
				  levelWeight(fragmentStrength(uv))));
}

)HLSL";
// clang-format on

} // namespace BackgroundRemoval::MPLSCompositorCodeHLSL
