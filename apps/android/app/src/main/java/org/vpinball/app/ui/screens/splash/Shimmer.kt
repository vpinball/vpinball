package org.vpinball.app.ui.screens.splash

import android.graphics.RenderEffect
import android.graphics.RuntimeShader
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.asComposeRenderEffect
import androidx.compose.ui.graphics.graphicsLayer

private const val SHIMMER_SHADER =
    """
    uniform shader content;
    uniform float2 size;
    uniform float time;

    const float GRADIENT_WIDTH = 2.0;
    const float MAX_LIGHTNESS = 0.4;

    half4 main(float2 position) {
        half4 color = content.eval(position);
        float2 uv = position / size;
        float progress = min(mod(time, 5.0) - 1.0, 1.0);
        float start = -GRADIENT_WIDTH + (1.0 + GRADIENT_WIDTH) * progress + GRADIENT_WIDTH * uv.y;
        float gradient = smoothstep(start, start + GRADIENT_WIDTH, uv.x);
        float intensity = sin(gradient * 3.14159265);
        color.rgb = mix(color.rgb, half3(color.a), half(MAX_LIGHTNESS * intensity));
        return color;
    }
    """

@Composable
fun Modifier.shimmer(): Modifier {
    val shader = remember { RuntimeShader(SHIMMER_SHADER) }
    var time by remember { mutableFloatStateOf(0f) }

    LaunchedEffect(Unit) {
        val start = withFrameNanos { it }
        while (true) {
            time = withFrameNanos { (it - start) / 1_000_000_000f }
        }
    }

    return graphicsLayer {
        shader.setFloatUniform("size", size.width, size.height)
        shader.setFloatUniform("time", time)
        renderEffect = RenderEffect.createRuntimeShaderEffect(shader, "content").asComposeRenderEffect()
    }
}
