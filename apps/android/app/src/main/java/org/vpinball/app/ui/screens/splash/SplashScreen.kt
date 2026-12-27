package org.vpinball.app.ui.screens.splash

import android.graphics.BitmapFactory
import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.painter.BitmapPainter
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import org.vpinball.app.BuildInfo
import org.vpinball.app.R
import org.vpinball.app.ui.theme.AmbientBackground

@Composable
fun SplashScreen(modifier: Modifier = Modifier) {
    Box(modifier = modifier.fillMaxSize()) {
        AmbientBackground()

        Column(modifier = Modifier.fillMaxSize().safeDrawingPadding(), horizontalAlignment = Alignment.CenterHorizontally) {
            Spacer(modifier = Modifier.weight(1f))

            Box(modifier = Modifier.weight(1f), contentAlignment = Alignment.Center) {
                val logo = splashLogoPainter()
                Image(
                    painter = logo,
                    contentDescription = null,
                    modifier = Modifier.widthIn(max = 300.dp).aspectRatio(logo.intrinsicSize.width / logo.intrinsicSize.height).shimmer(),
                )
            }

            Spacer(modifier = Modifier.weight(1f))

            Text(
                text = BuildInfo.PROVENANCE,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.align(Alignment.CenterHorizontally),
            )

            Text(
                text = BuildInfo.version,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 4.dp, bottom = 24.dp).align(Alignment.CenterHorizontally),
            )
        }
    }
}

@Composable
private fun splashLogoPainter(): Painter {
    val context = LocalContext.current
    val index = rememberSaveable { (1..4).random() }
    val logo =
        remember(index) {
            runCatching { context.assets.open("assets/vpinball-logo$index.webp").use { BitmapFactory.decodeStream(it) } }
                .getOrNull()
                ?.let { BitmapPainter(it.asImageBitmap()) }
        }
    return logo ?: painterResource(id = R.drawable.img_vpinball_logo)
}
