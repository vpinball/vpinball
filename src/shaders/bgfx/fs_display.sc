// license:GPLv3+

//
// Shader for DMD, CRT and segment displays
//
// They all follow the same model: an emitting surface with a glass above it.
// The difference between them is how the emitter is modeled.
//
// The shading is evaluated at the glass level which is defined by a tint and 
// a roughness (no refraction, but a slight parralax is applied, at vertex shader
// for simplicity and performance). When roughness is 0, the glass transmit what 
// is behind it, resulting in a tinted view of the emitter. When roughness is 1,
// the glass transmit a diffuse accumulation of light incoming from surroundings.
//
// The glass is defined by a uniform color/roughness pair which can be modulated
// by a texture
//

$input v_texcoord0, v_texcoord1
#ifdef CLIP
	$input v_clipDistance
#endif

// CRTNUANCE is a CRT shader build with the other filter, so every CRT path below applies to it as well and only the
// filter selection differs. Aliasing it here keeps that single difference in one place
#if defined(CRTNUANCE) && !defined(CRT)
	#define CRT
#endif

#include "common.sh"

// Common emitter uniforms
SAMPLER2D(displayTex, 0); // Display texture (meaning depends on display type)
#define displayUv v_texcoord1

uniform vec4 vColor_Intensity;
#define lit               (vColor_Intensity.rgb)
#define diffuseStrength   (vColor_Intensity.w)

uniform vec4 staticColor_Alpha;
#define unlit             (staticColor_Alpha.rgb)
#define displayOutputMode (staticColor_Alpha.w)

uniform vec4 exposure_wcg;
#define uiSdrWhite        (exposure_wcg.x) // Encoded_HDR only: UI SDR white, > 0 for HDR10 (1.0 is 10000 nits), < 0 for scRGB (negated, 1.0 is 80 nits)

// Base glass properties
uniform vec4 glassTint_Roughness;
#define glassTint         (glassTint_Roughness.rgb)
#define glassRoughness    (glassTint_Roughness.w)

// Textured glass
SAMPLER2D(displayGlass, 1); // Glass over display texture (usually dirt and scratches, optionally tinting)
uniform vec4 w_h_height;
#define glassAmbient      (w_h_height.rgb) // Room light reflected by the dirt of the glass image (its alpha), see main()
#define hasGlass          (w_h_height.w != 0.0)
#define glassUv           v_texcoord0

// Common uniform for display specific properties
uniform vec4 displayProperties;


#if defined(TARGET_essl)
	// Offset to the texel center, as sampling on the texel border can be unstable (invSize = 1 / texture size)
	#define texFetch(tex, pos, invSize) texNoLod(tex, (vec2(pos) + vec2_splat(0.5)) * invSize)
#else
	#define texFetch(tex, pos, invSize) texelFetch(tex, pos, 0)
#endif


/////////////////////////////////////////////////////////////////////////////////////////
//
// Segment display
//

#ifdef SEG
	uniform vec4 alphaSegState[4];
	#define segTileSize   (displayProperties.xy) // Size in texels of a SDF tile (the texture holds 4 RGBA tiles side by side, each channel being the SDF of a segment)
	#define displayWhite  (displayProperties.z)  // Output white (SDR) or peak (HDR), see Renderer::DisplayOutput
	#define fullLevelY    (displayProperties.w)  // Luminance of a fully lit segment relative to the output white or peak, see DisplayToneMap

	SAMPLER2D(displayCov, 2); // Prefiltered version of displayTex: left half holds the sharp coverage, right half the squared SDF (see Renderer::SetupSegmentRenderer)
#endif


/////////////////////////////////////////////////////////////////////////////////////////
//
// Dot Matrix Display
//

#ifdef DMD
	#define N_SAMPLES      2                            // Number of surrounding dots in diffuse evaluation (this has a big performance impact)
	uniform vec4 vRes_Alpha_time;
	#define dmdSize        (vRes_Alpha_time.xy)         // Display size in dots
	#define addBlendMod    (vRes_Alpha_time.z)          // 0 = plain opaque output, otherwise the 'modulate vs add' factor, negative to absorb instead of amplify, see main()
	#define displayWhite   (vRes_Alpha_time.w)          // Output white (SDR) or peak (HDR), see Renderer::DisplayOutput
	#define coloredDMD     (displayProperties.x != 0.0) // Linear luminance or sRGB color
	#define sdfOffset      (displayProperties.y)        // Offset needed for SDF=0.5 at border decreasing to 0.0: 0.5 * (1.0 + (1.0 / (float(N_SAMPLES) + 0.5)) * dotSize / 2.0)
	#define dotThreshold   (displayProperties.z)        // Threshold inside SDF (so >= 0.5): 0.5 + 0.5 * dotSize * (1.0 - dotSharpness), darkening the dot from its border inward (antialiasing is added by thr below)
	#define fullLevelY     (displayProperties.w)        // Luminance of a fully lit dot relative to the output white or peak, see DisplayToneMap
#endif

/////////////////////////////////////////////////////////////////////////////////////////
//
// CRT display
//

#ifdef CRT
	uniform vec4 vRes_Alpha_time;
	#define crtSize        (vRes_Alpha_time.xy)   // input display size in pixels
	#define addBlendMod    (vRes_Alpha_time.z)    // 0 = plain opaque output, otherwise the 'modulate vs add' factor, negative to absorb instead of amplify, see main()
	#define displayWhite   (vRes_Alpha_time.w)    // Output white (SDR) or peak (HDR), see Renderer::DisplayOutput
	#define crtMode        (displayProperties.x)  // main render mode (pixelated, smoothed, CRT)
	// Output size in pixels is evaluated per pixel in main(), see 'outSize' there

	// Number of jittered samples per pixel when a CRT filter is downscaled, 1 disables oversampling path
	#define CRT_OVERSAMPLE          9
	#define CRT_OVERSAMPLE_KOROBOV  2 // Generator for Korobov (4 -> 1 or 3, 8 -> 5, 13 -> 8, 21 -> 13, etc)
	#define CRT_OVERSAMPLE2         4
	#define CRT_OVERSAMPLE_KOROBOV2 1 // Generator for Korobov (4 -> 1 or 3, 8 -> 5, 13 -> 8, 21 -> 13, etc)

	// CRT emulation, one permutation each:
	//   CRT        Timothy Lottes' CRTS filter (scanlines, warp, shadow mask, tonemapping)                    // from testing: preferrable for low res  (Bally Vidpins, Mr. Games, Gottlieb Caveman)
	//   CRTNUANCE  Nuance's CRT filter (convergence errors, ghosting, vignetting, scanlines, aperture grille) // from testing: preferrable for high res (Pin2K)
	// The renderer picks between them per display, see Renderer::SetupCRTRender
#ifndef CRTNUANCE

	// See definition in include header, and experiment here: https://www.shadertoy.com/view/MtSfRK
	// #define CRTS_DEBUG 1
	#define CRTS_GPU 1
	#define CRTS_GLSL 1
	//#define CRTS_2_TAP 1
	#define CRTS_TONE 1
	#define CRTS_CONTRAST 0
	#define CRTS_SATURATION 0
	#define CRTS_WARP 1
	//#define CRTS_MASK_GRILLE 1
	//#define CRTS_MASK_GRILLE_LITE 1
	//#define CRTS_MASK_NONE 1
	#define CRTS_MASK_SHADOW 1
	// Setup the function which returns input image color, which CRTS wants linear. displayTex is bound as sRGB so the
	// sampler has already decoded it, and an InvGamma here would decode twice and render the display far too dark
	vec3 CrtsFetch(vec2 uv) {
		return texFetch(displayTex, ivec2(uv * crtSize), vec2_splat(1.0) / crtSize).rgb;
	}
	
	#include "fs_crt_lottes.fs"

#else

	// Setup the function which returns input image color, which this filter wants in non linear 'display gamma' space.
	// SetupCRTRender binds this permutation without sRGB decoding, so all fine
	// Explicit LOD as this is called from the oversampling loop, where implicit derivatives are meaningless (see CrtEmitter)
	vec3 CrtsNuanceFetch(vec2 uv) {
		return texNoLod(displayTex, clamp(uv, vec2_splat(0.0), vec2_splat(1.0))).rgb;
	}

	#include "fs_crt_nuance.fs"

#endif

// Evaluate the emitter at a single sample position (uv is normalized to the display, outSize is on-screen size in pixels).
// dUvDx/dUvDy (screen space derivatives of uv) passed explicitly since this is also called from the oversampling
// loop of main(), where the implicit ones would be those of the jittered positions, hence meaningless
vec3 CrtEmitter(const vec2 uv, const vec2 outSize, const vec2 dUvDx, const vec2 dUvDy)
{
	// Pixelated and smoothed only differ by the sampler they are bound with (point magnification for the former,
	// linear for the latter), both relying on implicit mipmapping/anisotropic filtering when the display is downscaled
	BRANCH if (crtMode != 2.0)
	{
		return texture2DGrad(displayTex, uv, dUvDx, dUvDy).rgb;
	}
	else // CRT
	{
	#ifdef CRTNUANCE
		return CrtsNuanceFilter(
		  uv,       // Input position (normalized)
		  crtSize,  // input size (in pixels)
		  outSize); // output size (in pixels)
	#else
		return CrtsFilter(
		  uv * outSize, // Input position
		  crtSize / outSize, // inputSize / outputSize (in pixels)
		  crtSize * vec2(0.5,0.5), // half input size
		  1.0 / crtSize, // 1.0 / input size
		  1.0 / outSize, // 1.0 / output size
		  2.0 / outSize, // 2.0 / output size
		  crtSize.y, // input height
		  vec2(1.0/48.0,1.0/24.0), // x and y warp
		  0.7, // Scanline thinness (same as third of CrtsTone below)
		  -2.5, // Horizonal scan blur
		  0.5, // Shadow mask effect (same as last of CrtsTone below)
		  CrtsTone(1.0,0.0,0.7,0.5));
	#endif
	}
}

#endif


// Tonemapping of the displays drawn outside of the tonemapped scene (desktop backdrop, embedded or dedicated window, see Renderer::ColorSpace)
// into [0, displayWhite], the output white (SDR) or peak (HDR) in units of the target (see Renderer::DisplayOutput)
#define MAX_BURST 1000.0 // Clamp of the brightest channel, as overflow leads to nan/inf, rendered as black blobs (at least on NVidia hardware)

#if defined(CRT)
// CRT/LCD/video frames are display referred (authored for SDR, white at the SDR white): shown as authored, clipped at the output white or
// peak, keeping the hue
vec3 DisplayToneMap(const vec3 color, const float white, const float reflectedY /* unused */)
{
    return color * (white / max(white, max(max(color.r, color.g), color.b)));
}
#else
// DMD (luminance and RGB frames) and segments, alike on SDR and HDR, mapped like the ACES 2.0 output transform: lightness, then gamut.
// The emitted light is first scaled on the CPU, all shades alike (see Renderer.cpp GetDisplayLevel), so the brightest channel of the full
// level may exceed what the output shows when brightness is traded for color (Color Fade). Colors the output can show are then kept as
// they are. The others have their light above the full level (dot and segment profiles, glow) clipped to it, keeping the hue, then fade
// toward white at constant Oklab lightness and hue: only the shades the output can not show in their color lose saturation, the brighter
// the more
// reflectedY is the luminance of the room light reflected by the glass dirt, added to the full level for the clip
vec3 DisplayToneMap(const vec3 color, const float white, const float reflectedY)
{
    vec3 c = min(color, vec3_splat(MAX_BURST)) * (1.0 / white); // Relative to the output white or peak
    BRANCH if (max(max(c.r, c.g), c.b) <= 1.0)
        return c * white;
    const float y = dot(c, vec3(0.2126, 0.7152, 0.0722)); // Rec. 709 luminance (linear)
    const float maxY = fullLevelY + reflectedY * (1.0 / white);
    c *= (y > maxY && maxY > 0.0) ? maxY / y : 1.0;
    // Oklab (Bjoern Ottosson, 2020) lightness and chroma, as the cube roots of the LMS cone responses (c is never negative here)
    const vec3 lms_ = pow(vec3(dot(c, vec3(0.4122214708, 0.5363325363, 0.0514459929)), dot(c, vec3(0.2119034982, 0.6806995451, 0.1073969566)),
        dot(c, vec3(0.0883024619, 0.2817188376, 0.6299787005))), vec3_splat(1.0 / 3.0));
    const float L = min(dot(lms_, vec3(0.2104542553, 0.7936177850, -0.0040720468)), 1.0); // At most white
    const vec2 ab = vec2(dot(lms_, vec3(1.9779984951, -2.4285922050, 0.4505937099)), dot(lms_, vec3(0.0259040371, 0.7827717662, -0.8086757660)));
    // Back to LMS, the chroma scaled by t: lms_(t) = L + t * k
    const vec3 k = vec3(dot(ab, vec2(0.3963377774, 0.2158037573)), dot(ab, vec2(-0.1055613458, -0.0638541728)), dot(ab, vec2(-0.0894841775, -1.2914855480)));
    // Largest chroma scale that the output can show (bisection: 7 steps keep the chroma within 1/128, always in the gamut)
    float lo = 0.0;
    float hi = 1.0;
    UNROLL for (int i = 0; i < 7; ++i)
    {
        const float t = 0.5 * (lo + hi);
        const vec3 q = vec3_splat(L) + t * k;
        const vec3 lms = q * q * q;
        const vec3 p = vec3(dot(lms, vec3(4.0767416621, -3.3077115913, 0.2309699292)), dot(lms, vec3(-1.2684380046, 2.6097574011, -0.3413193965)),
            dot(lms, vec3(-0.0041960863, -0.7034186147, 1.7076127010)));
        const bool inGamut = max(max(p.r, p.g), p.b) <= 1.0 && min(min(p.r, p.g), p.b) >= 0.0;
        lo = inGamut ? t : lo;
        hi = inGamut ? hi : t;
    }
    // TODO HDR outputs: this is the Rec.709 gamut, while HDR displays usually cover about P3 (HDR10 encodes BT.2020). Testing against the
    // display gamut (P3, or the primaries reported by the system) would keep bright saturated colors more saturated (an sRGB red can be about
    // 1.2x brighter on a P3 panel)
    const vec3 q = vec3_splat(L) + lo * k;
    const vec3 lms = q * q * q;
    return clamp(vec3(dot(lms, vec3(4.0767416621, -3.3077115913, 0.2309699292)), dot(lms, vec3(-1.2684380046, 2.6097574011, -0.3413193965)),
        dot(lms, vec3(-0.0041960863, -0.7034186147, 1.7076127010))), 0.0, 1.0) * white;
}
#endif

#if !defined(CLIP)
	EARLY_DEPTH_STENCIL
#endif
void main()
{
	#ifdef CLIP
		if (v_clipDistance < 0.0)
			discard;
	#endif

	// Parallax offset between glass and display
	/* Disabled as this is somewhat overkill and a satisfying enough approximation can be applied as a simple texture offset
	float depthAmount = 0.05;
	vec3 dpx = dFdx(pos);
	vec3 dpy = dFdy(pos);
	vec2 duvx = dFdx(glassUV);
	vec2 duvy = dFdy(glassUV);
	vec3 dp2perp = cross(normal, dpy);
	vec3 dp1perp = cross(dpx, normal);
	vec3 T = normalize(dp2perp * duvx.x + dp1perp * duvy.x);
	vec3 B = normalize(dp2perp * duvx.y + dp1perp * duvy.y);
	vec3 eye = normalize(pos);
	vec2 uv = displayUv + depthAmount * vec2(dot(T, eye), dot(B, eye)); */

	vec4 glass;
	float roughness;
	BRANCH if (hasGlass)
	{
		glass = texture2D(displayGlass, glassUv);
		glass.rgb *= glassTint;
		roughness = mix(glass.a, 1.0, glassRoughness);
	}
	else
	{
		glass = vec4(glassTint, 0.0);
		roughness = glassRoughness;
	}

	// Accumulate light from surrounding emitters (somewhat heavy)
	#if defined(SEG)
		// Screen space derivatives of the display uv, giving the on-screen footprint of a SDF tile in texels per
		// output pixel (same evaluation as for CRT displays, see there for more details)
		vec2 dUvDx = dFdx(displayUv);
		vec2 dUvDy = dFdy(displayUv);
		float sdfTexPerPx = max(length(vec2(dUvDx.x, dUvDy.x)) * segTileSize.x, length(vec2(dUvDx.y, dUvDy.y)) * segTileSize.y);
		const bool downscaled = sdfTexPerPx > 1.0;
		// Tile mapping in the prefiltered atlas (8 tiles side by side: 4 sharp coverage, then 4 squared SDF)
		const vec2 covDx = vec2(0.125 * dUvDx.x, dUvDx.y);
		const vec2 covDy = vec2(0.125 * dUvDy.x, dUvDy.y);
		vec4 litLum4 = vec4_splat(0.0);
		vec4 unlitLum4 = vec4_splat(0.0);
		for (int i = 0; i < 4; i++)
		{
			vec4 sharp, diffuse;
			BRANCH if (downscaled)
			{
				// When downscaled, filtering the SDF can not recover the segment coverage since the distance field does
				// not average linearly: the coverage shrinks and the fully lit parts fade away as the display shrinks.
				// Instead, the prefiltered atlas is used: its mipmaps directly hold the emitted light (sharp coverage and
				// squared SDF dispersion) integrated over the output pixel footprint
				const vec2 covUv = vec2(0.125 * (displayUv.x + float(i)), displayUv.y);
				sharp = texture2DGrad(displayCov, covUv, covDx, covDy);
				diffuse = diffuseStrength * texture2DGrad(displayCov, covUv + vec2(0.5, 0.0), covDx, covDy);
			}
			else
			{
				// SDF for 16 segments (4 RGBA tiles, each RGBA channel being the SDF for a given segment)
				vec4 sdf = texNoLod(displayTex, vec2(0.25 * (displayUv.x + float(i)), displayUv.y));
				// Resolve the SDF transition over about one output pixel to antialias the segment borders. The SDF varies
				// by 1/32 per texel (pxrange of 32, see extract-segs.py) so the texel footprint gives the transition width
				// directly. The lower bound is the fixed width used before, reached as soon as it is magnified
				vec4 aa = vec4_splat(max(0.5 * sdfTexPerPx / 32.0, 0.025));
				sharp = smoothstep(vec4_splat(0.5) - aa, vec4_splat(0.5) + aa, sdf);
				diffuse = diffuseStrength * sdf * sdf; // Light dispersion at maximum glass roughness, normalized to the segment light (see Renderer.cpp GetSegHaloGain)
			}
			vec4 light = mix(sharp, diffuse, roughness);
			//unlitLum4 += light;
			//litLum4   += light * alphaSegState[i];
			unlitLum4 = max(light, unlitLum4); // Max gives slightly better results than additive, especially for corners between segs that are overlit otherwise
			litLum4 = max(light * alphaSegState[i], litLum4);
		}
		//vec3 litLum = dot(litLum4, vec4_splat(1.0));
		//float unlitLum = dot(unlitLum4, vec4_splat(1.0));
		vec3 litLum = vec3_splat(max(max(litLum4.x, litLum4.y), max(litLum4.z, litLum4.w)));
		float unlitLum = max(max(unlitLum4.x, unlitLum4.y), max(unlitLum4.z, unlitLum4.w));

	#elif defined(DMD)
		float unlitLum = 0.0;
		vec3 litLum = vec3_splat(0.0);
		vec2 dmdUv = displayUv * dmdSize;
		ivec2 dotPos = ivec2(floor(dmdUv));
		vec2 dotRelativePos = fract(dmdUv) - vec2_splat(0.5);
		float thr = 0.15 * (abs(dFdx(dmdUv.x)) + abs(dFdx(dmdUv.y))); // Magic formula to adjust antialiasing to actual gradient
		float minThr = 0.5 - thr, maxThr = dotThreshold + thr;
		const vec2 invDmdSize = vec2_splat(1.0) / dmdSize;
		for (int y = -N_SAMPLES; y <= N_SAMPLES; y++)
		{
			for (int x = -N_SAMPLES; x <= N_SAMPLES; x++)
			{
				ivec2 dotUv = dotPos + ivec2(x,y);
				if (all(greaterThanEqual(dotUv, ivec2(0,0))) && all(lessThan(dotUv, ivec2(dmdSize))))
				{
					// SDF is 0.5 at dot border, increasing inside, linearly decreasing to 0 outside
					float sdf = clamp(sdfOffset - length(dotRelativePos - vec2(x,y)) * (0.5 / (float(N_SAMPLES) + 0.5)), 0.0, 1.0);
					float sharp = smoothstep(minThr, maxThr, sdf); // Compute dot lighting contribution (0 outside of this dot)
					float diffuse = diffuseStrength * sdf * sdf; // Light dispersion at maximum glass roughness, normalized to the dot light (see Renderer.cpp GetDotHaloGain)
					float light = mix(sharp, diffuse, roughness);
					unlitLum += light;
					if (coloredDMD) // RGB data (maybe sRGB, but this is handled by the hardware sampler)
					{
						litLum += light * texFetch(displayTex, dotUv, invDmdSize).rgb;
					}
					else // linear brightness data
					{
						litLum += light * texFetch(displayTex, dotUv, invDmdSize).rrr;
					}
				}
			}
		}

	#elif defined(CRT)
		float unlitLum = 0.0;
		vec3 litLum;
		// On-screen size of the display in pixels, which both CRT filters scale their scanlines and mask to.
		// The uv gradient gives the exact rasterized pixel density for any projection: playfield or ancillary
		// window, 2D backdrop or perspective 3D (where it rightfully varies over the surface), stereo, VR, and
		// supersampling. Both derivatives are used per axis so that rotated displays stay correct
		vec2 dUvDx = dFdx(displayUv);
		vec2 dUvDy = dFdy(displayUv);
		vec2 inv_outSize = max(vec2(length(vec2(dUvDx.x, dUvDy.x)), length(vec2(dUvDx.y, dUvDy.y))), vec2_splat(1e-8)); // guard against a degenerate (edge on) display
		vec2 outSize = 1.0 / inv_outSize;
	#if CRT_OVERSAMPLE > 1
		// When downscaled: the input grid, the scanlines and the shadow mask are all undersampled, which shows up as moiree. Supersample the emitter over the pixel footprint
		// in this situation. Only needed for CRT, which point samples and synthesizes patterns:
		// the pixelated and smoothed modes are filtered by implicitly (mipmapping/anisotropy) when downscaled.
		float ratio = max(crtSize.x * inv_outSize.x, crtSize.y * inv_outSize.y);
		BRANCH if ((crtMode == 2.0) && (ratio > 1.0)) //!! magic, 'should' be 1.0, but not sufficient due to the approximate/whacky pattern generators
		{
			// Korobov lattice, randomized per pixel (for now constant over time, otherwise temporal noise)
			const vec2 offs = hash22(gl_FragCoord.xy);
			litLum = vec3_splat(0.0);
			UNROLL for (int i = 0; i < CRT_OVERSAMPLE; ++i)
			{
				const float i_float = float(i);
				const vec2 xi = vec2(fract(i_float * (1.0 / float(CRT_OVERSAMPLE)) + offs.x), fract(i_float * (float(CRT_OVERSAMPLE_KOROBOV) / float(CRT_OVERSAMPLE)) + offs.y));
				litLum += CrtEmitter(displayUv + triangularPDF(xi.x) * dUvDx + triangularPDF(xi.y) * dUvDy, outSize, dUvDx, dUvDy);
			}
			litLum *= 1.0 / float(CRT_OVERSAMPLE);
		}
		else BRANCH if ((crtMode == 2.0) && (ratio > 0.31)) //!! 0.31 = magic, 'should' be 1.0, but not sufficient due to the approximate/whacky pattern generators
		{
			// Korobov lattice, randomized per pixel (for now constant over time, otherwise temporal noise)
			const vec2 offs = hash22(gl_FragCoord.xy);
			litLum = vec3_splat(0.0);
			UNROLL for (int i = 0; i < CRT_OVERSAMPLE2; ++i)
			{
				const float i_float = float(i);
				const vec2 xi = vec2(fract(i_float * (1.0 / float(CRT_OVERSAMPLE2)) + offs.x), fract(i_float * (float(CRT_OVERSAMPLE_KOROBOV2) / float(CRT_OVERSAMPLE2)) + offs.y));
				litLum += CrtEmitter(displayUv + triangularPDF(xi.x) * dUvDx + triangularPDF(xi.y) * dUvDy, outSize, dUvDx, dUvDy);
			}
			litLum *= 1.0 / float(CRT_OVERSAMPLE2);
		}
		else
	#endif
		{
			litLum = CrtEmitter(displayUv, outSize, dUvDx, dUvDy);
		}

	#endif

	// Emitted and unlit light transmitted by the glass (its tint and image color), plus the room light reflected by the dirt of the glass image:
	// glassAmbient is the luminance of a white surface under the room light (doubled on the CPU, so the layout value times the dirt alpha)
	vec3 lum = (unlitLum * unlit + litLum * lit) * glass.rgb;
	const vec3 reflected = hasGlass ? glassAmbient * (0.5 * glass.a) : vec3_splat(0.0);
	lum += reflected;
	const float reflectedY = dot(reflected, vec3(0.2126, 0.7152, 0.0722));

	// Convert to output color space
	vec3 outLum;
	BRANCH if (displayOutputMode == 0.0)      // Linear, part of the scene
		outLum = lum;
	else BRANCH if (displayOutputMode == 1.0 || displayOutputMode == 3.0) // Tonemapped linear: desktop backdrop or embedded window (SDR or HDR), HDR dedicated window
		outLum = DisplayToneMap(lum, displayWhite, reflectedY);
	else BRANCH if (displayOutputMode == 2.0) // Tonemapped sRGB, SDR dedicated window or in game UI
		outLum = FBGamma(DisplayToneMap(lum, displayWhite, reflectedY));
	else // Tonemapped, then encoded like the UI on a HDR backbuffer (in game UI preview)
	{
		outLum = DisplayToneMap(lum, displayWhite, reflectedY) * abs(uiSdrWhite);
		BRANCH if (uiSdrWhite > 0.0)
			outLum = LinearSRGBToPQBT2020(outLum);
	}

#if defined(DMD) || defined(CRT)
	// Additive blending, encoded exactly like the flasher shader does, see fs_flasher.sc for the full derivation.
	// Both modes add the very same light and only differ in what they then do to the background, m = |addBlendMod|
	// being the 'modulate vs add' factor steering how much
	if (addBlendMod > 0.0) // Amplify the background
	{
		// Blend unit set to dst' = dst * (1 - src) - src * srcAlpha, giving dst' = dst + outLum * (1 - m * (1 - dst)),
		// an additive term which fades out over a dark background. Needs a render target able to hold the negative
		// intermediate, which the scene ones are (float)
		gl_FragColor = vec4(outLum * (-addBlendMod), 1.0 / addBlendMod - 1.0);
		return;
	}
	else if (addBlendMod < 0.0) // Absorb it instead, for a glass like reflection
	{
		// Blend unit set to the premultiplied alpha 'over' dst' = src + dst * (1 - srcAlpha). The display covers its
		// whole quad, so the coverage is just m: the very same light added, over a background dimmed to 1 - m
		gl_FragColor = vec4(outLum, -addBlendMod);
		return;
	}
#endif

	gl_FragColor = vec4(outLum, 1.0);
}
