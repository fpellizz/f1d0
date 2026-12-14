package io.github.fpellizz.f1d0.ui.onboarding

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.EaseInOut
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Icon
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.LifecycleResumeEffect
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.pairing.QrPayload
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.StepDots
import io.github.fpellizz.f1d0.ui.components.rememberReducedMotion
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlinx.coroutines.delay
import java.util.concurrent.atomic.AtomicBoolean

private val VIEWFINDER_BG = Color(0xFF2A1D38)
private val SCAN_LINE = Color(0xFFC99BFF)

@Composable
fun ScanQrScreen(
    onBack: () -> Unit,
    onManual: () -> Unit,
    onPairingQr: (uri: String) -> Unit,
    onWebQr: (address: String) -> Unit,
    onSetupWifiQr: (ssid: String) -> Unit,
) {
    val context = LocalContext.current
    var granted by remember { mutableStateOf(context.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED) }
    var asked by rememberSaveable { mutableStateOf(false) }
    var cameraFailed by remember { mutableStateOf(false) }
    var invalid by remember { mutableStateOf(false) }
    // a valid code navigates once; re-armed when the user comes back to this screen
    val handled = remember { AtomicBoolean(false) }

    LifecycleResumeEffect(Unit) {
        granted = ContextCompat.checkSelfPermission(context, Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED
        handled.set(false)
        onPauseOrDispose {}
    }
    val launcher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) {
        granted = it
        asked = true
    }
    LaunchedEffect(invalid) {
        if (invalid) {
            delay(3500)
            invalid = false
        }
    }

    val onCode: (String) -> Unit = { raw ->
        if (!invalid && !handled.get()) {
            when (val payload = QrPayload.parse(raw)) {
                is QrPayload.AppPairing -> if (handled.compareAndSet(false, true)) onPairingQr(raw.trim())
                is QrPayload.WebPage -> if (handled.compareAndSet(false, true)) onWebQr(payload.host)
                is QrPayload.SetupWifi -> if (handled.compareAndSet(false, true)) onSetupWifiQr(payload.ssid)
                null -> invalid = true
            }
        }
    }

    F1d0Screen(title = null, onBack = onBack) {
        StepDots(total = 4, current = 2)
        ObTitle(stringResource(R.string.ob_scan_title))
        ObText(stringResource(R.string.ob_scan_text))
        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
            Viewfinder(
                cameraOn = granted && !cameraFailed,
                onCode = onCode,
                onCameraError = { cameraFailed = true },
            )
        }
        Box(Modifier.semantics { liveRegion = LiveRegionMode.Polite }) {
            if (invalid) Banner(stringResource(R.string.ob_scan_invalid), icon = F1d0Icons.Warning)
        }
        when {
            granted && cameraFailed -> Banner(stringResource(R.string.ob_cam_unavailable), icon = F1d0Icons.Camera)
            !granted && !asked -> {
                Note(stringResource(R.string.ob_cam_why), Modifier.padding(horizontal = 4.dp))
                PillButton(
                    stringResource(R.string.ob_cam_allow), { launcher.launch(Manifest.permission.CAMERA) },
                    Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, icon = F1d0Icons.Camera, minHeight = 54.dp,
                )
            }
            !granted -> {
                Note(stringResource(R.string.ob_cam_denied), Modifier.padding(horizontal = 4.dp))
                PillButton(
                    stringResource(R.string.ob_cam_settings),
                    {
                        runCatching {
                            context.startActivity(
                                Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", context.packageName, null))
                                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
                            )
                        }
                    },
                    Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, minHeight = 54.dp,
                )
            }
        }
        PillButton(stringResource(R.string.ob_scan_cant), onManual, Modifier.fillMaxWidth(), style = PillStyle.GHOST)
    }
}

/** `.viewfinder`: 280 dp dark rounded square, camera preview, white corner brackets, scan line. */
@Composable
private fun Viewfinder(cameraOn: Boolean, onCode: (String) -> Unit, onCameraError: () -> Unit) {
    val desc = stringResource(R.string.ob_scan_viewfinder)
    val reduced = rememberReducedMotion()
    val line = if (reduced) {
        .5f
    } else {
        val t = rememberInfiniteTransition(label = "scan")
        val p by t.animateFloat(0f, 1f, infiniteRepeatable(tween(2200, easing = EaseInOut), RepeatMode.Reverse), label = "scanY")
        p
    }
    Box(
        Modifier
            .size(280.dp)
            .clip(RoundedCornerShape(40.dp))
            .background(VIEWFINDER_BG)
            .semantics { contentDescription = desc; role = Role.Image },
        contentAlignment = Alignment.Center,
    ) {
        if (cameraOn && !LocalInspectionMode.current) {
            QrCameraPreview(onCode, onCameraError, Modifier.fillMaxSize())
        } else {
            Icon(F1d0Icons.Camera, null, Modifier.size(56.dp), tint = Color.White.copy(alpha = .35f))
        }
        Canvas(Modifier.fillMaxSize()) {
            val inset = 26.dp.toPx()
            val len = 56.dp.toPx()
            val r = 18.dp.toPx()
            val stroke = Stroke(width = 5.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round)
            val w = size.width
            val h = size.height
            bracket(inset, inset, 1f, 1f, len, r, stroke)
            bracket(w - inset, inset, -1f, 1f, len, r, stroke)
            bracket(inset, h - inset, 1f, -1f, len, r, stroke)
            bracket(w - inset, h - inset, -1f, -1f, len, r, stroke)

            val y = inset + (h - 2 * inset) * line
            val x0 = 30.dp.toPx()
            val x1 = w - x0
            drawLine(SCAN_LINE.copy(alpha = .25f), Offset(x0, y), Offset(x1, y), strokeWidth = 12.dp.toPx(), cap = StrokeCap.Round)
            drawLine(SCAN_LINE, Offset(x0, y), Offset(x1, y), strokeWidth = 3.dp.toPx(), cap = StrokeCap.Round)
        }
    }
}

/** One white bracket: corner point (cx, cy), arms going in direction (dx, dy). */
private fun DrawScope.bracket(cx: Float, cy: Float, dx: Float, dy: Float, len: Float, r: Float, stroke: Stroke) {
    val p = Path().apply {
        moveTo(cx, cy + dy * len)
        lineTo(cx, cy + dy * r)
        quadraticTo(cx, cy, cx + dx * r, cy)
        lineTo(cx + dx * len, cy)
    }
    drawPath(p, Color.White, style = stroke)
}

@Preview(showBackground = true, heightDp = 780)
@Composable
private fun ScanQrPreview() = F1d0Theme { ScanQrScreen({}, {}, {}, {}, {}) }
