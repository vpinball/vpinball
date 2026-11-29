// license:GPLv3+

#ifdef STEREO
// offset[1] comes through v_texcoord5 since v_texcoord3 shares TEXCOORD4 with v_eye
$input v_texcoord0, v_texcoord2, v_texcoord5, v_texcoord4, v_eye
#else
$input v_texcoord0, v_texcoord2, v_texcoord5, v_texcoord4
#endif

#include "common.sh"

#define SMAA_INCLUDE_VS 0
#define SMAA_INCLUDE_PS 1
#include "SMAA.sh"

SAMPLER2DSTEREO(tex_fb_filtered, 0);

void main()
{
	vec4 offset[3];
	offset[0] = v_texcoord2;
	offset[1] = v_texcoord5;
	offset[2] = v_texcoord4;
	vec2 rg = SMAAColorEdgeDetectionPS(v_texcoord0, offset, tex_fb_filtered SMAA_STEREO_VARG);
	gl_FragColor = vec4(rg.r, rg.g, 0.0, 0.0);
}
