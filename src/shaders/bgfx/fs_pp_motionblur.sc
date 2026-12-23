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

	// Camera ray (the projection center is not always the view space origin: scene scale, layback, stereo eye shift, ...). The pixel's
	// points are matProjInv * (x, y, z, 1) = base + z * column 2 (homogeneous): one product gives the ray and the rendered fragment
	#ifdef STEREO
		const vec4 rayBase = mul(matProjInv[int(v_eye)], vec4(projPos.xy, 0.0, 1.0));
		const vec4 rayZ = mul(matProjInv[int(v_eye)], vec4(0.0, 0.0, 1.0, 0.0));
	#else
		const vec4 rayBase = mul(matProjInv, vec4(projPos.xy, 0.0, 1.0));
		const vec4 rayZ = mul(matProjInv, vec4(0.0, 0.0, 1.0, 0.0));
	#endif
	const vec4 rayFar = rayBase + rayZ;
	const vec4 pixelPos = rayBase + screenDepth * rayZ;
	const vec3 rayNear = rayBase.xyz / rayBase.w;
	const vec3 rayDirection = normalize(rayFar.xyz / rayFar.w - rayNear);
	// Origin at the ray point nearest to the ball, for small intersection terms (precision)
	const vec3 ball_pos = balls[0].xyz;
	const vec3 prev_ball_pos = balls[1].xyz;
	const vec3 rayOrigin = rayNear + dot(ball_pos - rayNear, rayDirection) * rayDirection;
	const float pixelDepth = dot(pixelPos.xyz / pixelPos.w - rayOrigin, rayDirection);

	// Ray / ellipsoid intersections, in the ellipsoid's unit sphere space, for the ball at prev + t * (cur - prev):
	// a s^2 - 2 b(t) s + c(t) = 0, s being the view space distance along the ray, b and c polynomials in t
	const vec3 rayUnit = viewToUnitSphere(rayDirection);
	const float a = dot(rayUnit, rayUnit);
	const float invA = 1.0 / a;
	const vec3 prevOfsUnit = viewToUnitSphere(prev_ball_pos - rayOrigin);
	const vec3 deltaUnit = viewToUnitSphere(ball_pos - prev_ball_pos);
	const float b0 = dot(rayUnit, prevOfsUnit);
	const float bd = dot(rayUnit, deltaUnit);
	const float c0 = dot(prevOfsUnit, prevOfsUnit) - 1.0;
	const float c1 = 2.0 * dot(prevOfsUnit, deltaUnit);
	const float c2 = dot(deltaUnit, deltaUnit);

	// Start with current ball position, as it allows to detect occluded pixel and select the best background (no ball) color source
	vec3 color = texStereoNoLod(tex_cur_render, screenUV).rgb;
	vec3 noIntersectColor;
	bool depth_is_not_ball = true;
	{
		const float b = b0 + bd;
		const float c = c0 + c1 + c2 - 0.15; // Radius^2 of 1.15, a magic number to avoid acne at the border of the ball (wrongly considering there is no intersection when the pixel is partially occluded by the ball)
		const float det = b * b - a * c;
		BRANCH if (det < 0.0) {
			// No intersection with current ball pos: background of the ball is available in current render
			noIntersectColor = color;
		} else {
			// Nearest intersection (other intersection is b + sqrt(det) which is always farther from camera with our setup)
			const float hit_distance = (b - sqrt(det)) * invA;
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

	// Process interpolated positions from previous (excluded as part of previous frame) to current (excluded as already processed).
	// The current render has a sample's intersection at intersection + (1 - t) * (cur - prev), the previous one at that minus (cur - prev):
	// projected as a linear mix of 3 projections
	#ifdef STEREO
		const mat4 proj = matProj[int(round(v_eye))]; // FIXME v_eye needs to be flat interpolated, but if declared as such in varying.def.sc, DX11 will fail (OpenGL/Vulkan are good)
	#else
		const mat4 proj = matProj;
	#endif
	const vec4 projOrigin = mul(proj, vec4(rayOrigin, 1.0));
	const vec4 projDirection = mul(proj, vec4(rayDirection, 0.0));
	const vec4 projDelta = mul(proj, vec4(ball_pos - prev_ball_pos, 0.0));
	const float inv_nsamples = 1.0 / NSAMPLES_F;
	//float weight_sum = shutter_function(0.);
	for (int i = 1; i < nSamples; i++)
	{
		const float mix_pos = float(i) * inv_nsamples;
		const float b = b0 + mix_pos * bd;
		const float c = c0 + mix_pos * (c1 + mix_pos * c2);
		const float det = b * b - a * c;
		//const float weight = shutter_function(mix_pos);
		//weight_sum += weight;
		const float hit_distance = (b - sqrt(max(det, 0.0))) * invA;
		BRANCH if (det < 0.0 || (depth_is_not_ball && pixelDepth < hit_distance - 1.0)) { // Samples missing the ball or occluded skip the projections and the 2 fetches below
			// No intersection: use the selected background render
			color += noIntersectColor; // * weight;
		} else {
			// Intersection: build up render at current sample from corresponding points from previous and current renders
			vec4 cur_proj = projOrigin + hit_distance * projDirection + (1.0 - mix_pos) * projDelta;
			vec4 prev_proj = cur_proj - projDelta; // FIXME should use previous MVP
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
