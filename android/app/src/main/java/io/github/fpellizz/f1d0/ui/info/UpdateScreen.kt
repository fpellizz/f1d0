package io.github.fpellizz.f1d0.ui.info

import android.net.Uri
import android.provider.OpenableColumns
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.model.FirmwareImage
import io.github.fpellizz.f1d0.core.model.OtaPhase
import io.github.fpellizz.f1d0.core.model.OtaState
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.asString
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.KeyValues
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

/** Firmware update (ux.md §3.8 / §4): GitHub or file, with a blocking screen while the OTA runs. */
@Composable
fun UpdateScreen(onBack: () -> Unit, vm: UpdateViewModel = hiltViewModel()) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val version by vm.version.collectAsStateWithLifecycle()
    val latest by vm.latest.collectAsStateWithLifecycle()
    val ota by vm.ota.collectAsStateWithLifecycle()
    val upload by vm.uploadProgress.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val context = LocalContext.current

    val name = state?.status?.config?.name ?: pet?.name ?: "F1d0"
    val reachable = state?.reachability != Reachability.UNREACHABLE

    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) {
            val resolver = context.contentResolver
            var display = "firmware.bin"
            var size = 0L
            resolver.query(uri, null, null, null, null)?.use { c ->
                if (c.moveToFirst()) {
                    val n = c.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                    val s = c.getColumnIndex(OpenableColumns.SIZE)
                    if (n >= 0) display = c.getString(n) ?: display
                    if (s >= 0 && !c.isNull(s)) size = c.getLong(s)
                }
            }
            vm.upload(FirmwareImage(display, size) { resolver.openInputStream(uri) ?: error("cannot open $uri") })
        }
    }

    // Board ERROR stays until the user closes it here; reset when the phase moves on.
    var errorDismissed by rememberSaveable { mutableStateOf(false) }
    val phase = ota?.phase ?: OtaPhase.IDLE
    LaunchedEffect(phase) { if (phase != OtaPhase.ERROR) errorDismissed = false }

    val blocking = upload != null || (phase != OtaPhase.IDLE && !(phase == OtaPhase.ERROR && errorDismissed))
    BackHandler(enabled = blocking) { if (phase == OtaPhase.ERROR) errorDismissed = true }

    if (blocking) {
        OtaBlocking(
            name = name,
            ota = ota,
            uploadProgress = upload,
            onClose = { errorDismissed = true },
        )
        return
    }

    F1d0Screen(
        title = stringResource(R.string.upd_title),
        onBack = onBack,
        messages = vm.messages,
        refreshing = refreshing,
        onRefresh = vm::refresh,
        banner = if (reachable) null else {
            { Banner(stringResource(R.string.upd_offline, name)) }
        },
    ) {
        val installed = version?.version ?: ota?.currentVersion.orEmpty()
        SectionCard(title = stringResource(R.string.upd_title), icon = F1d0Icons.Up) {
            val rows = buildList {
                add(stringResource(R.string.upd_installed) to installed.ifEmpty { "…" })
                ota?.runningPartition?.takeIf { it.isNotBlank() }?.let { add(stringResource(R.string.upd_partition) to it) }
                (latest as? LatestFirmware.Known)?.let { add(stringResource(R.string.info_latest) to it.release.tag) }
            }
            KeyValues(rows)
        }

        SectionCard(title = stringResource(R.string.upd_from_github), icon = F1d0Icons.Download) {
            val l = latest
            val newer = l is LatestFirmware.Known && installed.isNotEmpty() && isNewerVersion(l.release.tag, installed)
            when {
                l is LatestFirmware.Failed -> Note(stringResource(R.string.upd_gh_fail), color = F1d0Theme.colors.danger)
                l is LatestFirmware.Known && newer -> Note(stringResource(R.string.upd_new, l.release.tag), color = F1d0Theme.colors.pet.petDeep)
                l is LatestFirmware.Known -> Note(stringResource(R.string.upd_latest, l.release.tag))
                else -> {}
            }
            Spacer(Modifier.height(10.dp))
            if (l is LatestFirmware.Known && newer) {
                PillButton(
                    text = stringResource(R.string.upd_install_tag, l.release.tag),
                    onClick = { vm.installFromGitHub(l.release.tag) },
                    style = PillStyle.PRIMARY, icon = F1d0Icons.Download,
                    enabled = reachable, busy = "github" in busy,
                    modifier = Modifier.fillMaxWidth(),
                )
            } else {
                PillButton(
                    text = stringResource(R.string.upd_check),
                    onClick = vm::checkLatest,
                    style = PillStyle.SOFT, icon = F1d0Icons.Refresh,
                    busy = l is LatestFirmware.Loading,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }

        SectionCard(title = stringResource(R.string.upd_from_file), icon = F1d0Icons.File) {
            PillButton(
                text = stringResource(R.string.upd_pick_file),
                onClick = { picker.launch(arrayOf("application/octet-stream", "*/*")) },
                style = PillStyle.SOFT, icon = F1d0Icons.File,
                enabled = reachable, busy = "upload" in busy,
                modifier = Modifier.fillMaxWidth(),
            )
            Note(stringResource(R.string.upd_note, name), Modifier.padding(top = 10.dp))
        }
    }
}

/** Full-screen state while the board receives / confirms / installs (ux.md §4 "OTA in corso"). */
@Composable
private fun OtaBlocking(name: String, ota: OtaState?, uploadProgress: Float?, onClose: () -> Unit) {
    val c = F1d0Theme.colors
    val phase = if (uploadProgress != null) OtaPhase.RECEIVING else ota?.phase ?: OtaPhase.RECEIVING
    val pct = if (uploadProgress != null) (uploadProgress * 100).toInt() else (ota?.progress ?: 0)

    Column(
        Modifier.fillMaxSize().background(c.background).padding(28.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) {
        when (phase) {
            OtaPhase.CONFIRM -> {
                val left = ota?.confirmSecondsLeft ?: 0
                Text(stringResource(R.string.upd_confirm_title), style = MaterialTheme.typography.headlineSmall, color = c.ink, textAlign = TextAlign.Center)
                Spacer(Modifier.height(18.dp))
                Text(
                    stringResource(R.string.upd_seconds, left),
                    fontSize = 88.sp, fontWeight = FontWeight.Black, color = c.pet.petDeep,
                    modifier = Modifier.semantics { liveRegion = LiveRegionMode.Polite },
                )
                Spacer(Modifier.height(18.dp))
                Text(
                    stringResource(R.string.upd_confirm, name, left, ota?.version ?: stringResource(R.string.upd_confirm_unknown)),
                    style = MaterialTheme.typography.bodyLarge, color = c.ink, textAlign = TextAlign.Center,
                )
            }
            OtaPhase.INSTALLING -> {
                Text(stringResource(R.string.upd_busy_title, name), style = MaterialTheme.typography.headlineSmall, color = c.ink, textAlign = TextAlign.Center)
                Spacer(Modifier.height(18.dp))
                Text(stringResource(R.string.upd_installing), style = MaterialTheme.typography.bodyLarge, color = c.ink, textAlign = TextAlign.Center,
                    modifier = Modifier.semantics { liveRegion = LiveRegionMode.Polite })
                Spacer(Modifier.height(18.dp))
                ProgressTrack(pct / 100f)
            }
            OtaPhase.ERROR -> {
                Text(stringResource(R.string.upd_error), style = MaterialTheme.typography.headlineSmall, color = c.danger, textAlign = TextAlign.Center)
                Spacer(Modifier.height(14.dp))
                Text(
                    stringResource(R.string.upd_error_text, UiText.Firmware(ota?.message.orEmpty()).asString()),
                    style = MaterialTheme.typography.bodyLarge, color = c.ink, textAlign = TextAlign.Center,
                )
                Spacer(Modifier.height(22.dp))
                PillButton(stringResource(R.string.upd_close), onClose, Modifier.fillMaxWidth(), PillStyle.PRIMARY)
            }
            else -> {
                Text(stringResource(R.string.upd_busy_title, name), style = MaterialTheme.typography.headlineSmall, color = c.ink, textAlign = TextAlign.Center)
                Spacer(Modifier.height(18.dp))
                val text = when {
                    phase == OtaPhase.DOWNLOADING -> stringResource(R.string.upd_downloading, name, pct)
                    pct >= 100 -> stringResource(R.string.upd_checking_file, name)
                    else -> stringResource(R.string.upd_sending, pct)
                }
                Text(text, style = MaterialTheme.typography.bodyLarge, color = c.ink, textAlign = TextAlign.Center,
                    modifier = Modifier.semantics { liveRegion = LiveRegionMode.Polite })
                Spacer(Modifier.height(18.dp))
                ProgressTrack(pct / 100f)
                Spacer(Modifier.height(18.dp))
                Note(stringResource(R.string.upd_busy_hint, name), color = c.ink2)
            }
        }
    }
}

@Composable
private fun ProgressTrack(progress: Float) {
    val c = F1d0Theme.colors
    val p = progress.coerceIn(0f, 1f)
    val desc = stringResource(R.string.upd_progress_desc)
    Box(
        Modifier.fillMaxWidth().height(18.dp).clip(RoundedCornerShape(9.dp)).background(c.pet.petSoft)
            .semantics { contentDescription = desc; progressBarRangeInfo = ProgressBarRangeInfo(p, 0f..1f) },
    ) {
        Box(Modifier.fillMaxWidth(p).fillMaxHeight().clip(RoundedCornerShape(9.dp)).background(c.pet.petDeep))
    }
}

@Preview(widthDp = 390, heightDp = 700)
@Composable
private fun OtaConfirmPreview() {
    F1d0Theme(petColor = 0xB15CFF) {
        OtaBlocking("Luna", OtaState(OtaPhase.CONFIRM, 100, "v0.18.0", null, 23, "v0.17.1", "ota_0"), null, {})
    }
}

@Preview(widthDp = 390, heightDp = 700)
@Composable
private fun OtaSendingPreview() {
    F1d0Theme(petColor = 0xB15CFF) {
        OtaBlocking("Luna", null, 0.42f, {})
    }
}
