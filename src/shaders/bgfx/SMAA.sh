uniform vec4 u_SmaaMetrics;

//#define SMAA_PRESET_MEDIUM
#define SMAA_PRESET_HIGH
//#define SMAA_USE_DEPTH
//#define SMAA_USE_STENCIL
#define SMAA_USE_COLOR // otherwise luma

uniform vec4 w_h_height; 
#define SMAA_RT_METRICS w_h_height

// Combined-sampler port used for every bgfx target: standalone HLSL SamplerState objects
// (Linear/PointSampler) cannot be bound through bgfx's pipeline layout (they only surface as
// bogus uniforms on DX, and crash RADV pipeline compilation on Vulkan). Scene textures
// (colorTex, edgesTex, blendTex, predicationTex, velocityTex, depthTex, current/previousColorTex)
// use the SMAAStereo* port family: under STEREO they are texture arrays sampled through v_eye,
// otherwise the family aliases the mono SMAA* port. The areaTex/searchTex lookup tables are
// shared by both eyes and stay mono (SMAATexture2D / SMAASample*).
#define SMAA_CUSTOM_SL

#if BGFX_SHADER_LANGUAGE_GLSL || BGFX_SHADER_LANGUAGE_ESSL
#define lerp(a, b, t) mix(a, b, t)
#define saturate(a) clamp(a, 0.0, 1.0)
#define mad(a, b, c) (a * b + c)
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define int2 ivec2
#define int3 ivec3
#define int4 ivec4
#define bool2 bvec2
#define bool3 bvec3
#define bool4 bvec4
#endif

#define SMAATexture2D(tex) sampler2D tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) texture2DLod(tex, coord, 0.0)
#define SMAASampleLevelZeroPoint(tex, coord) texture2DLod(tex, coord, 0.0)
#define SMAASampleLevelZeroOffset(tex, coord, offset) texture2DLodOffset(tex, coord, 0.0, offset)
#define SMAASample(tex, coord) texture2D(tex, coord)
#define SMAASamplePoint(tex, coord) texture2D(tex, coord)
#define SMAASampleOffset(tex, coord, offset) texture2DLodOffset(tex, coord, 0.0, offset)
// Branch hints of the reference HLSL path (early outs on non-edge pixels), using bgfx's BRANCH: [branch] on HLSL style targets
// (DirectX, SPIR-V, Metal, WGSL), empty on GLSL/ESSL. No derivative based sampling happens inside the branched blocks
#define SMAA_BRANCH BRANCH
#if BGFX_SHADER_LANGUAGE_GLSL || BGFX_SHADER_LANGUAGE_ESSL
#define SMAA_FLATTEN
#else
#define SMAA_FLATTEN [flatten]
#endif

// bgfx shaderc does not make varyings visible inside functions on non-GLSL targets
// (HLSL dialect), so the eye index is threaded through the library as an explicit
// trailing function argument (same convention as the FXAA/NFAA/SSAO shaders). It is
// named smaa_eye: v_eye is a reserved varying name that shaderc rewrites in vs code.
#ifdef STEREO
#define SMAA_STEREO_PARAM , float smaa_eye
#define SMAA_STEREO_ARG , smaa_eye
#define SMAA_STEREO_VARG , v_eye
#else
#define SMAA_STEREO_PARAM
#define SMAA_STEREO_ARG
#define SMAA_STEREO_VARG
#endif

#ifdef STEREO
#define SMAAStereoTexture2D(tex) sampler2DArray tex
#define SMAAStereoSampleLevelZero(tex, coord) texture2DArrayLod(tex, vec3(coord, smaa_eye), 0.0)
#define SMAAStereoSampleLevelZeroPoint(tex, coord) texture2DArrayLod(tex, vec3(coord, smaa_eye), 0.0)
#define SMAAStereoSampleLevelZeroOffset(tex, coord, offset) texture2DArrayLodOffset(tex, vec3(coord, smaa_eye), 0.0, offset)
#define SMAAStereoSample(tex, coord) texture2DArray(tex, vec3(coord, smaa_eye))
#define SMAAStereoSamplePoint(tex, coord) texture2DArray(tex, vec3(coord, smaa_eye))
#define SMAAStereoSampleOffset(tex, coord, offset) texture2DArrayLodOffset(tex, vec3(coord, smaa_eye), 0.0, offset)
#else
#define SMAAStereoTexture2D(tex) SMAATexture2D(tex)
#define SMAAStereoSampleLevelZero(tex, coord) SMAASampleLevelZero(tex, coord)
#define SMAAStereoSampleLevelZeroPoint(tex, coord) SMAASampleLevelZeroPoint(tex, coord)
#define SMAAStereoSampleLevelZeroOffset(tex, coord, offset) SMAASampleLevelZeroOffset(tex, coord, offset)
#define SMAAStereoSample(tex, coord) SMAASample(tex, coord)
#define SMAAStereoSamplePoint(tex, coord) SMAASamplePoint(tex, coord)
#define SMAAStereoSampleOffset(tex, coord, offset) SMAASampleOffset(tex, coord, offset)
#endif

#include "SMAA.hlsl"
