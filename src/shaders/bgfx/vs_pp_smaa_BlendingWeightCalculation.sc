$input a_position, a_texcoord0
#ifdef STEREO
// offset[1] goes through v_texcoord5 since v_texcoord3 shares TEXCOORD4 with v_eye
$output v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord5, v_texcoord4, v_eye
uniform vec4 layer;
#else
$output v_texcoord0, v_texcoord1, v_texcoord2, v_texcoord5, v_texcoord4
#endif

#include "common.sh"

#define SMAA_INCLUDE_VS 1
#define SMAA_INCLUDE_PS 0
#include "SMAA.sh"

void main()
{
	vec2 pixcoord;
	vec4 offset[3];
	SMAABlendingWeightCalculationVS(a_texcoord0.xy, pixcoord, offset);
	v_texcoord0 = a_texcoord0.xy;
	v_texcoord1 = pixcoord;
	v_texcoord2 = offset[0];
	v_texcoord5 = offset[1];
	v_texcoord4 = offset[2];
#if TEX_V_IS_UP
	gl_Position = vec4(a_position.x, -a_position.y, 0.0, 1.0);
#else
	gl_Position = vec4(a_position.x, a_position.y, 0.0, 1.0);
#endif
	#ifdef STEREO
		gl_Layer = gl_InstanceID;
		v_eye = layer.x + gl_InstanceID;
	#endif
}
