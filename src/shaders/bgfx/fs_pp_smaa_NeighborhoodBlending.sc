// license:GPLv3+

#ifdef STEREO
$input v_texcoord0, v_texcoord2, v_eye
#else
$input v_texcoord0, v_texcoord2
#endif

#include "common.sh"

#define SMAA_INCLUDE_VS 0
#define SMAA_INCLUDE_PS 1
#include "SMAA.sh"

SAMPLER2DSTEREO(tex_fb_filtered, 0);
SAMPLER2DSTEREO(blendTex,        8);

void main()
{
	gl_FragColor = SMAANeighborhoodBlendingPS(v_texcoord0, v_texcoord2, tex_fb_filtered, blendTex SMAA_STEREO_VARG);
}
