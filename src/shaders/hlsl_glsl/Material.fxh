// license:GPLv3+

//
// Lights
//

// disable warning 'pow(f, e) will not work for negative f, use abs(f) or conditionally handle negative values if you expect them' as it is fairly common and not actionable.
#pragma warning(disable : 3571)

#define NUM_LIGHTS 2

#define iLightPointNum NUM_LIGHTS
#define iLightPointBallsNum (NUM_LIGHTS+NUM_BALL_LIGHTS)

#ifdef GLSL
#if iLightPointBallsNum == iLightPointNum // basic shader
uniform vec4 basicLightPos[iLightPointNum];
uniform vec4 basicLightEmission[iLightPointNum];
#define lightPos basicLightPos
#define lightEmission basicLightEmission
#else // ball shader
uniform vec4 ballLightPos[iLightPointBallsNum];
uniform vec4 ballLightEmission[iLightPointBallsNum];
#define lightPos ballLightPos
#define lightEmission ballLightEmission
#endif

#else // HLSL
struct CLight
{
   float3 vPos;
   float fRadius; // ball shader: radius of the light seen as a sphere (see DoBallLight), 0 for points
   float3 vEmission;
   float fPad;
};
#if iLightPointBallsNum == iLightPointNum // basic shader
const float4 basicPackedLights[4]; //!! 4x4 = NUM_LIGHTSx8
static const CLight lights[iLightPointBallsNum] = (CLight[iLightPointBallsNum])basicPackedLights;
#define packedLights basicPackedLights
#else // ball shader
const float4 ballPackedLights[20]; //!! 4x20 = (NUM_LIGHTS+NUM_BALL_LIGHTS)x8
static const CLight lights[iLightPointBallsNum] = (CLight[iLightPointBallsNum])ballPackedLights;
#define packedLights ballPackedLights
#endif
#endif

const float4 cAmbient_LightRange; //!! remove completely, just rely on envmap/IBL?

const float2 fenvEmissionScale_TexWidth;

const float2 fDisableLighting_top_below;

texture Texture1; // envmap
texture Texture2; // envmap radiance

sampler2D tex_env : TEXUNIT1 = sampler_state // environment
{
   Texture = (Texture1);
   MIPFILTER = LINEAR; //!! ?
   MAGFILTER = LINEAR;
   MINFILTER = LINEAR;
   ADDRESSU = Wrap;
   ADDRESSV = Clamp;
   SRGBTexture = true;
};

sampler2D tex_diffuse_env : TEXUNIT2 = sampler_state // diffuse environment contribution/radiance
{
   Texture = (Texture2);
   MIPFILTER = NONE;
   MAGFILTER = LINEAR;
   MINFILTER = LINEAR;
   ADDRESSU = Wrap;
   ADDRESSV = Clamp;
   SRGBTexture = true;
};

//
// Material Params
//

const float4 cBase_Alpha; //!! 0.04-0.95 in RGB

const float4 Roughness_WrapL_Edge_Thickness; // wrap in [0..1] for rim/wrap lighting

//
// Material Helper Functions
//

// Lower alpha on border of geometry
// - blending: amount of effect (0=no darkening, 1=full darkening)
// - thickness: thickness (0=no darkening, 1=darkening linear with N.V dot product)
float GeometricOpacity(const float NdotV, const float alpha, const float blending, const float thickness)
{
    //old version without thickness
    //return lerp(alpha, 1.0, blending*pow(1.0-abs(NdotV),5)); // fresnel for falloff towards silhouette

    //new version (COD/IW, t = thickness), thickness = 0.05 roughly corresponds to above version
    const float x = abs(NdotV); // flip normal in case of wrong orientation (backside lighting)
    const float g = blending * (1.0 - (x / (x * (1.0 - thickness) + thickness))); // Smith-Schlick G
    return lerp(alpha, 1.0, g); // fake opacity lerp to 'shadowed'
}

float3 FresnelSchlick(const float3 spec, const float LdotH, const float edge)
{
    return spec + (float3(edge,edge,edge) - spec) * pow(1.0 - LdotH, 5.); // UE4: float3(edge,edge,edge) = saturate(50.0*spec.g)
}

// Smith masking-shadowing of the glossy lobe (GGX, alpha^2 = 2/(power+2) from the Blinn-Phong power): G1(L) * G1(V) / NdotV, the
// visibility of the lobe ((power+1)/8 * NdotH^power * this): on rough surfaces the microfacets hide each other from grazing lights and
// views (a much weaker rim), ~1 for smooth ones and at normal incidence. One division: G1(x)/x = 2/(x + sqrt(a2 + (1-a2)*x^2))
float GlossyVisibility(const float NdotL, const float NdotV, const float glossyPower) // VdotH was factored out here, as it cancels with the callers VdotH!
{
    const float a2 = 2.0 / (glossyPower + 2.0);
    const float nv = max(NdotV, 0.0);
    return 4.0 * NdotL / ((NdotL + sqrt(a2 + (1.0 - a2) * NdotL * NdotL)) * (nv + sqrt(a2 + (1.0 - a2) * nv * nv)));
}

//

float3 DoPointLight(const float3 pos, const float3 N, const float3 V, const float3 diffuse, const float3 glossy, const float edge, const float glossyPower, const int i, const bool is_metal) 
{ 
   //!! do in vertex shader?! or completely before?!
   const float3 lightDir = mul_w1(lights[i].vPos, matView) - pos;
   const float3 L = normalize(lightDir);
   const float NdotL = dot(N, L);
   float3 Out = float3(0.0,0.0,0.0);

   // compute diffuse color (lambert with optional rim/wrap component)
   if (!is_metal && (NdotL + Roughness_WrapL_Edge_Thickness.y > 0.0))
      Out = diffuse * ((NdotL + Roughness_WrapL_Edge_Thickness.y) / sqr(1.0+Roughness_WrapL_Edge_Thickness.y));

   // add glossy component (modified ashikhmin/blinn bastard), not fully energy conserving, but good enough
   BRANCH if (NdotL > 0.0)
   {
	 const float3 H = normalize(L + V); // half vector
	 const float NdotH = dot(N, H);
	 const float LdotH = dot(L, H);
	 if ((NdotH > 0.0) && (LdotH > 0.0) /*&& (VdotH > 0.0)*/) // as VdotH = LdotH
		Out += FresnelSchlick(glossy, LdotH, edge) * (((glossyPower + 1.0) * 0.125) * pow(NdotH, glossyPower) * GlossyVisibility(NdotL, dot(N, V), glossyPower)); // VdotH was factored out here, as it cancels with the masking!
   }

   //float fAtten = saturate( 1.0 - dot(lightDir/cAmbient_LightRange.w, lightDir/cAmbient_LightRange.w) );
   //float fAtten = 1.0/dot(lightDir,lightDir); // original/correct falloff

   const float sqrl_lightDir = dot(lightDir,lightDir); // tweaked falloff to have ranged lightsources
   float fAtten = saturate(1.0 - sqrl_lightDir*sqrl_lightDir/(cAmbient_LightRange.w*cAmbient_LightRange.w*cAmbient_LightRange.w*cAmbient_LightRange.w)); //!! pre-mult/invert cAmbient_LightRange.w?
   fAtten = fAtten*fAtten/(sqrl_lightDir + 1.0);

   float3 ambient = glossy;
   if (!is_metal)
       ambient += diffuse;

   const float3 result = Out * lights[i].vEmission * fAtten + ambient * cAmbient_LightRange.xyz;
   if (fDisableLighting_top_below.x != 0.0)
       return lerp(result,diffuse,fDisableLighting_top_below.x);
   else
       return result;
}

// does /PI-corrected lookup/final color already
float3 DoEnvmapDiffuse(const float3 N, const float3 diffuse)
{
   const float3 env = texNoLod(tex_diffuse_env, ray_to_equirectangular_uv(N)).xyz;
   return diffuse * env * fenvEmissionScale_TexWidth.x;
}

//!! PI?
// Glossy environment lighting. The envmap mip levels are prefiltered at load (see Renderer::EnvmapPrecalc): the level of height h
// holds the envmap seen through the Blinn-Phong lobe of power 0.75 h^2 - 1. Below power 11 (VPX roughness 0.25, levelHeight 2),
// too wide for the coarsest levels, it fades into the diffuse irradiance at the normal (only read then, see lightLoop).
// Like the point lights' glossy term, it rises towards 'edge' at grazing angles (Fresnel). The weight is the Fresnel rise of a GGX lobe
// with Smith masking-shadowing at NdotV 0.2 (fitted within 0.013, see GlossyVisibility): 0.04 for the widest lobe (VPX roughness 0), as
// rough surfaces hide their grazing facets, 0.43 at roughness 0.5, 0.93 for a mirror
float EnvmapGlossyLevelHeight(const float glossyPower)
{
   return 1.0 + 0.5*log2((glossyPower + 1.0) * (1.0/3.0)); // log2 of the height of the level holding this power: 2 sqrt((n+1)/3)
}

float3 DoEnvmapGlossy(const float2 Ruv, const float3 irradiance, const float3 glossy, const float levelHeight, const float NdotV, const float edge, const float glossyPower)
{
   const float3 env = tex2Dlod(tex_env, float4(Ruv, 0., max(log2(fenvEmissionScale_TexWidth.y) - levelHeight, 0.))).xyz;
   const float fresnelWeight = 1.0 / (1.0 + exp(-0.56 * (log2(glossyPower) - 6.49))); // VPX roughness (0..1 maps to power 2..2048)
   const float3 glossyF = glossy + ((float3)(edge) - glossy) * (fresnelWeight * pow(1.0 - NdotV, 5.));
   return glossyF * lerp(irradiance, env, saturate(levelHeight - 1.0)) * fenvEmissionScale_TexWidth.x;
}

//!! PI?
float3 DoEnvmap2ndLayer(const float3 color1stLayer, const float3 pos, const float3 N, const float3 V, const float NdotV, const float2 Ruv, const float3 specular)
{
   const float3 w = FresnelSchlick(specular, NdotV, Roughness_WrapL_Edge_Thickness.z); //!! ?
   const float3 env = texNoLod(tex_env, Ruv).xyz;
   return lerp(color1stLayer, env*fenvEmissionScale_TexWidth.x, w); // weight (optional) lower diffuse/glossy layer with clearcoat/specular
}

// ////////////////////////////////////////////////////////////////////////////
// Apply lighting from the environment and the 2 scene lights
// - Lighting is kinda PBR since glossy and diffuse are normalized, and the 2nd layer (specular/clearcoat) is 'blended' via Fresnel
// - Apply the 2 points lights to the diffuse (Lambert with optional rim/wrap) and glossy (Ashikhmin/Blinn) components, clearcoat (a.k.a. specular) is not applied (as point lights).
//   Light energy can be tweaked in order to have ranged lights instead of the physical 1/d² energy
//   This lighting can be 'disabled', in fact replacing it by 2 times the diffuse color (backwards compatibility bug)
// - Apply the environment lighting with diffuse, glossy and a specular/clearcoat layer
//   Diffuse is applied via a precomputed/'filtered' version of the envmap.
//   Glossy is performed with an approximation of the BRDF and the roughness parameter (envmap mip levels prefiltered with the glossy lobe).
//   Specular just does a plain lookup in the envmap.
// - Backside (normal pointing away) is lighted as well as front facing (needed since quite a lot of tables feature wrong normals, or for transparents with 2 pass rendering)
float3 lightLoop(const float3 pos, float3 N, const float3 V, float3 diffuse, float3 glossy, const float3 specular, const float edge, const bool is_metal) // input vectors (N,V) are normalized for BRDF evals
{
   float3 color = float3(0.0, 0.0, 0.0);

   float NdotV = dot(N,V);
   if (NdotV < 0.0)
   {
       // Flip normal in case for backside lighting.
       // Before 10.8, this was disabled when using normal mapping, but since tables are not all well behaving, this caused artefacts (for example Cirqus Voltaire vs Monster Bash), so this is now always performed.
       N = -N;
       NdotV = -NdotV;
   }
   NdotV = min(NdotV, 1.0); // For some reason I don't get, N (which is normalized) dot V (which is also normalized) may lead to value exceeding 1.0 then causing invalid results (in FresnelSchlick, negative pow)

   // normalize BRDF layer inputs //!! use diffuse = (1-glossy)*diffuse instead?
   const float diffuseMax = max(diffuse.x,max(diffuse.y,diffuse.z));
   const float glossyMax = max(glossy.x,max(glossy.y,glossy.z));
   const float specularMax = max(specular.x,max(specular.y,specular.z)); //!! not needed as 2nd layer only so far
   const float sum = diffuseMax + glossyMax /*+ specularMax*/;
   // energy conservation:
   if (sum > 1.0 && fDisableLighting_top_below.x < 1.0) // but allow overly bright contribution if lighting is disabled
   {
      const float invsum = 1.0/sum;
      diffuse  *= invsum;
      glossy   *= invsum;
      //specular *= invsum;
   }

   // Scene point lights
   BRANCH if ((!is_metal && (diffuseMax > 0.0)) || (glossyMax > 0.0))
   {
      BRANCH if (fDisableLighting_top_below.x == 1.0)
         color += float(iLightPointNum) * diffuse; // Old bug kept for backward compatibility: when lighting is disabled, it results to applying it twice
      else for (int i = 0; i < iLightPointNum; i++)
         color += DoPointLight(pos, N, V, diffuse, glossy, edge, Roughness_WrapL_Edge_Thickness.x, i, is_metal); // no clearcoat needed as only pointlights so far
   }

   // Environment IBL
   // trafo back to world for lookup into world space envmap // actually: mul(float4(N,0.0), matViewInverseInverseTranspose), but optimized to save one matrix
   // matView is always an orthonormal matrix, so no need to normalize after transform
   const float3 Nw = /*normalize*/(mul(matView, N).xyz);
   const bool diffuseEnv = !is_metal && (diffuseMax > 0.0);
   const float glossyLevelHeight = EnvmapGlossyLevelHeight(Roughness_WrapL_Edge_Thickness.x);
   // The diffuse irradiance is read once, for the diffuse lighting and the glossy lighting of the roughest powers
   float3 irradiance = float3(0.,0.,0.);
   BRANCH if (diffuseEnv || ((glossyMax > 0.0) && (glossyLevelHeight < 2.0)))
      irradiance = texNoLod(tex_diffuse_env, ray_to_equirectangular_uv(Nw)).xyz;
   if (diffuseEnv)
      color += diffuse * irradiance * fenvEmissionScale_TexWidth.x; // as DoEnvmapDiffuse
   BRANCH if ((glossyMax > 0.0) || (specularMax > 0.0))
   {
      const float3 R = /*normalize*/(mul(matView, ((2.0*NdotV)*N - V)).xyz); // reflect(-V,N), to world space as Nw
      const float2 Ruv = ray_to_equirectangular_uv(R);
      if (glossyMax > 0.0)
         color += DoEnvmapGlossy(Ruv, irradiance, glossy, glossyLevelHeight, NdotV, edge, Roughness_WrapL_Edge_Thickness.x);
      if (specularMax > 0.0)
         color = DoEnvmap2ndLayer(color, pos, N, V, NdotV, Ruv, specular);
   }

   return /*Gamma(ToneMap(*/color/*))*/;
}
