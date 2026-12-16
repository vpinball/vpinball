// license:GPLv3+

#ifdef STEREO
$input v_texcoord0, v_eye
#else
$input v_texcoord0
#endif

#include "common.sh"

SAMPLER2DSTEREO(tex_fb_filtered,  0); // Framebuffer (filtered)

#ifdef OUTPUT_ENCODE
// Converts the source to the colorspace of a HDR output (see RenderView::ApplyOutputEncoding and Renderer::RenderAncillaryWindow)
uniform vec4 exposure_wcg;
#define outputScale (exposure_wcg.x)       // Scale applied to linear values, from the source unit to the output one
#define isPQInput   (exposure_wcg.y == 1.) // Source is HDR10/BT.2100 (PQ BT.2020, 1.0 is 10000 nits)
#define isLinInput  (exposure_wcg.y == 2.) // Source is linear Rec.709, otherwise (neither PQ nor linear) sRGB encoded
#define isPQOutput  (exposure_wcg.z == 1.) // Output is HDR10/BT.2100 (PQ BT.2020, 1.0 is 10000 nits), otherwise scRGB (linear Rec.709, 1.0 is 80 nits)
#endif

void main()
{
#ifdef OUTPUT_ENCODE
	vec3 color = texStereoNoLod(tex_fb_filtered, v_texcoord0).rgb;
	BRANCH if (isPQInput)
		color = PQBT2020ToLinearSRGB(color);
	else BRANCH if (isLinInput)
		color = max(color, vec3_splat(0.0)); // Float source, which may hold negative values (undefined for PQ)
	else
		color = InvGamma(color);
	color *= outputScale;
	BRANCH if (isPQOutput)
		color = LinearSRGBToPQBT2020(color);
	gl_FragColor = vec4(color, 1.0);
#else
	gl_FragColor = vec4(texStereoNoLod(tex_fb_filtered, v_texcoord0).rgb, 1.0);
#endif
}
