// license:GPLv3+

// Ball glow halo: an additive glow around the ball, to help following it (see Ball::Render and the Player.BallGlow settings).
// Drawn after the ball on a second impostor quad, which covers the ball scaled by the halo size, with the rays of the ball
// (same vertex shader and unit sphere space): full strength over the ball, fading to nothing at the halo radius.

$input v_rayOriginView, v_rayDirView, v_rayOriginObj, v_rayDirObj // camera ray in view space and in unit sphere space (same ray parameter)
#ifdef STEREO
    $input v_eye
#endif

#include "common.sh"

uniform mat4 orientation; // unit sphere object space to world space (rot * scale * translate)
#ifdef STEREO
    uniform mat4 matProj[2];
    #define mProj matProj[int(round(v_eye))]
#else
    uniform mat4 matProj;
    #define mProj matProj
#endif
#ifdef CLIP
    uniform vec4 clip_plane;
#endif

uniform vec4 ballGlow; // rgb: linear glow color scaled by its strength, w: halo radius relative to the ball radius

void main()
{
    // Same raycast as the ball (see fs_ball.sc), against the sphere of the halo radius
    const vec3 o_o = v_rayOriginObj;
    const vec3 d_o = v_rayDirObj;
    const float invLenD = inversesqrt(dot(d_o, d_o));
    const vec3 dir = d_o * invLenD;
    const float b = dot(o_o, dir);
    const vec3 h = o_o - b * dir; // ray point closest to the center
    const float dist2 = dot(h, h); // squared distance of the ray to the center, in ball radii
    const float discr = ballGlow.w * ballGlow.w - dist2;
    if (discr <= 0.0)
        discard;
    const float t_dir = -b - sqrt(discr);
    const float t_hit = t_dir * invLenD; // ray parameter, shared with view space
    if (t_hit <= 0.0) // Before the ray origin, that is in front of the near plane: clipped like the rest of the frame
        discard;
    #ifdef CLIP
    if (dot(clip_plane, vec4(mul(orientation, vec4(o_o + t_dir * dir, 1.0)).xyz, 1.0)) < 0.0)
       discard;
    #endif

    // Depth of the halo sphere, so that parts above the ball hide its glow
    const vec4 hit_clip = mul(mProj, vec4(v_rayOriginView + t_hit * v_rayDirView, 1.0));
    #if BGFX_SHADER_LANGUAGE_GLSL || BGFX_SHADER_LANGUAGE_ESSL
        gl_FragDepth = 0.5 + 0.5 * (hit_clip.z / hit_clip.w);
    #else
        gl_FragDepth = hit_clip.z / hit_clip.w;
    #endif

    // Full strength over the ball (distance below 1), quadratic falloff to the halo radius
    const float falloff = saturate((ballGlow.w - sqrt(dist2)) / max(ballGlow.w - 1.0, 0.001));
    gl_FragColor = vec4(ballGlow.rgb * (falloff * falloff), 1.0);
}
