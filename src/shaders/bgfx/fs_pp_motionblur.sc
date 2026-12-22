// license:GPLv3+

#ifdef STEREO
$input v_texcoord0, v_eye
#else
$input v_texcoord0
#endif

#include "common.sh"

#define NUM_BALLS 16 // The first 5 are used (2 positions, then the inverse ellipsoid transform), but the size must match the ball shadows uniform of the same name // also adapt renderview and shader when changing
uniform vec4 balls[NUM_BALLS];
#ifdef STEREO
	uniform mat4 matProj[2];
	uniform mat4 matProjInv[2];
#else
	uniform mat4 matProj;
	uniform mat4 matProjInv;
#endif
uniform vec4 w_h_height;
#define NSAMPLES_F (w_h_height.w)

SAMPLER2DSTEREO(tex_fb_filtered,  0); // Current Render
SAMPLER2DSTEREO(tex_bloom,        1); // Previous Render
SAMPLER2DSTEREO(tex_depth,        4); // Current Render DepthBuffer

#define tex_prev_render tex_bloom
#define tex_cur_render  tex_fb_filtered

vec3 viewToUnitSphere(const vec3 v)
{
	return vec3(dot(v, balls[2].xyz), dot(v, balls[3].xyz), dot(v, balls[4].xyz));
}

void main()
{
	const int nSamples = int(NSAMPLES_F);
	// gl_FragCoord is from bottomLeft for GL/GLES or topLeft for others, so using any of these 2 lines are the same
	//const vec2 screenUV = vec2(gl_FragCoord.x * w_h_height.x, gl_FragCoord.y * w_h_height.y);
	const vec2 screenUV = v_texcoord0.xy;
	#if TEX_V_IS_UP
		// OpenGL and OpenGL ES use -1..1 NDC mapped to 0..1 depth buffer
		const float screenDepth = texStereoNoLod(tex_depth, screenUV).x * 2. - 1.;
		const vec4 projPos = vec4(screenUV.x * 2. - 1., 1. - (1.0 - screenUV.y) * 2., screenDepth, 1.);
	#else
		const float screenDepth = texStereoNoLod(tex_depth, screenUV).x;
		const vec4 projPos = vec4(screenUV.x * 2. - 1., 1. - screenUV.y * 2., screenDepth, 1.);
	#endif

	// Compute position in world/view space of rendered fragment
	#ifdef STEREO
		vec4 pixelPos = mul(matProjInv[int(v_eye)], projPos);
	#else
		vec4 pixelPos = mul(matProjInv, projPos);
	#endif
	pixelPos.xyz /= pixelPos.w;

	// Compute the camera ray. The projection center is not always the view space origin (scene scale, layback, stereo eye shift, ...)
	#ifdef STEREO
		vec4 rayPos0 = mul(matProjInv[int(v_eye)], vec4(projPos.xy, 0.0, 1.0));
		vec4 rayPos1 = mul(matProjInv[int(v_eye)], vec4(projPos.xy, 1.0, 1.0));
	#else
		vec4 rayPos0 = mul(matProjInv, vec4(projPos.xy, 0.0, 1.0));
		vec4 rayPos1 = mul(matProjInv, vec4(projPos.xy, 1.0, 1.0));
	#endif
	rayPos0.xyz /= rayPos0.w;
	rayPos1.xyz /= rayPos1.w;
	const vec3 rayOrigin = rayPos0.xyz;
	const vec3 rayDirection = normalize(rayPos1.xyz - rayPos0.xyz);
	const float pixelDepth = dot(pixelPos.xyz - rayOrigin, rayDirection);

	// Integrate over nSamples samples (nSamples+1 positions excluding the previous one which was already part of the previous displayed frame)
	const vec3 ball_pos = balls[0].xyz;
	const vec3 prev_ball_pos = balls[1].xyz;
	const vec3 rayUnit = viewToUnitSphere(rayDirection);
	const float rayUnitLen2 = dot(rayUnit, rayUnit);
	const vec3 rayOriginUnit = viewToUnitSphere(rayOrigin);
	const vec3 ballUnit = viewToUnitSphere(ball_pos);
	const vec3 prevBallUnit = viewToUnitSphere(prev_ball_pos);

	// Start with current ball position, as it allows to detect occluded pixel and select the best background (no ball) color source
	vec3 color = texStereoNoLod(tex_cur_render, screenUV).rgb;
	vec3 noIntersectColor;
	bool depth_is_not_ball = true;
	{
		// Ray / ellipsoid intersection
		const vec3 ballOfsUnit = ballUnit - rayOriginUnit;
		const float b = dot(rayUnit, ballOfsUnit);
		const float c = dot(ballOfsUnit, ballOfsUnit) - 1.15; // 1.15 is a magic number to avoid acne at the border of the ball (wrongly considering there is no intersection when the pixel is partially occluded by the ball)
		const float det = b * b - rayUnitLen2 * c;
		BRANCH if (det < 0.0) {
			// No intersection with current ball pos: background of the ball is available in current render
			noIntersectColor = color;
		} else {
			// Nearest intersection (other intersection is b + sqrt(det) which is always farther from camera with our setup)
			const float hit_distance = (b - sqrt(det)) / rayUnitLen2;
			if (pixelDepth < hit_distance - 1.0) // 1.0 is a magic value to avoid surface acnee
			{
				// Ball is behind something, disable motion blur (not fully correct as it may be a transparent object with depth write enabled)
				gl_FragColor = vec4(color, 1.);
				return;
			}
			// Intersection with current ball pos: background of the ball will be taken from previous render
			noIntersectColor = texStereoNoLod(tex_prev_render, screenUV).rgb;
			depth_is_not_ball = false;
		}
	}

	// Process interpolated positions from previous (excluded as part of previous frame) to current (excluded as already processed)
	// The previous projection of an intersection is the current one offset by the projected ball displacement
	#ifdef STEREO
		const vec4 prev_proj_ofs = mul(matProj[int(round(v_eye))], vec4(prev_ball_pos - ball_pos, 0.0));
	#else
		const vec4 prev_proj_ofs = mul(matProj, vec4(prev_ball_pos - ball_pos, 0.0));
	#endif
	const float inv_nsamples = 1.0 / NSAMPLES_F;
	//float weight_sum = shutter_function(0.);
	for (int i = 1; i < nSamples; i++)
	{
		const float mix_pos = float(i) * inv_nsamples;
		const vec3 sample_ball_pos = mix(prev_ball_pos, ball_pos, mix_pos);
		const vec3 sampleBallUnit = mix(prevBallUnit, ballUnit, mix_pos);
		const vec3 sampleBallOfsUnit = sampleBallUnit - rayOriginUnit;
		const float b = dot(rayUnit, sampleBallOfsUnit);
		const float c = dot(sampleBallOfsUnit, sampleBallOfsUnit) - 1.0;
		const float det = b * b - rayUnitLen2 * c;
		//const float weight = shutter_function(mix_pos);
		//weight_sum += weight;
		const float sqrt_det = sqrt(max(det, 0.0));
		const float hit_distance = (b - sqrt_det) / rayUnitLen2;
		const vec3 intersect_pos = rayOrigin + hit_distance * rayDirection;
		BRANCH if (det < 0.0 || (depth_is_not_ball && pixelDepth < hit_distance - 1.0)) { // Samples missing the ball or occluded skip the projections and the 2 fetches below
			// No intersection: use the selected background render
			color += noIntersectColor; // * weight;
		} else {
			// Intersection: build up render at current sample from corresponding points from previous and current renders
			const vec3 intersect_ofs = intersect_pos - sample_ball_pos; // intersection position relative to ellipsoid center
			#ifdef STEREO
				// FIXME v_eye needs to be flat interpolated, but if declared as such in varying.def.sc, DX11 will fail (OpenGL/Vulkan are good)
				vec4 cur_proj = mul(matProj[int(round(v_eye))], vec4(ball_pos + intersect_ofs, 1.0));
			#else
				vec4 cur_proj = mul(matProj, vec4(ball_pos + intersect_ofs, 1.0));
			#endif
			vec4 prev_proj = cur_proj + prev_proj_ofs; // FIXME should use previous MVP
			prev_proj.xy /= prev_proj.w;
			cur_proj.xy  /= cur_proj.w;
			#if TEX_V_IS_UP
				// OpenGL and OpenGL ES have reversed texture coordinate system (0,0 is bottom left)
				const vec3 prev_sample = texStereoNoLod(tex_prev_render, vec2_splat(0.5) + 0.5 * prev_proj.xy).rgb;
				const vec3 cur_sample  = texStereoNoLod(tex_cur_render,  vec2_splat(0.5) + 0.5 * cur_proj.xy ).rgb;
			#else
				const vec3 prev_sample = texStereoNoLod(tex_prev_render, vec2_splat(0.5) + 0.5 * vec2(prev_proj.x, -prev_proj.y)).rgb;
				const vec3 cur_sample  = texStereoNoLod(tex_cur_render,  vec2_splat(0.5) + 0.5 * vec2(cur_proj.x,  -cur_proj.y )).rgb;
			#endif
			color += mix(prev_sample, cur_sample, mix_pos); // * weight;
		}
	}

	//gl_FragColor = vec4(color / weight_sum, 1.0);
	gl_FragColor = vec4(color / NSAMPLES_F, 1.0);
}
