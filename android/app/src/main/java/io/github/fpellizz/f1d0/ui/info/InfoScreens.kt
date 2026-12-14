package io.github.fpellizz.f1d0.ui.info

import kotlinx.coroutines.delay
import androidx.compose.runtime.remember
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.foundation.relocation.bringIntoViewRequester
import androidx.compose.foundation.relocation.BringIntoViewRequester
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Spacer
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.BuildConfig
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.UpdateState
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.KeyValues
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import io.github.fpellizz.f1d0.ui.common.asString
import android.content.Intent

/** Info (ux.md §3.8): firmware update, weather, network, system, app version. */
@Composable
fun InfoScreen(onBack: () -> Unit, onUpdate: () -> Unit, focusApp: Boolean = false, vm: InfoViewModel = hiltViewModel()) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val version by vm.version.collectAsStateWithLifecycle()
    val latest by vm.latest.collectAsStateWithLifecycle()
    val appState by vm.appState.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val context = LocalContext.current

    val status = state?.status
    val name = status?.config?.name ?: pet?.name ?: "F1d0"
    val reachable = state?.reachability != Reachability.UNREACHABLE
    val female = status?.config?.sex == PetSex.FEMALE

    F1d0Screen(
        title = stringResource(R.string.info_title, name),
        onBack = onBack,
        messages = vm.messages,
        refreshing = refreshing,
        onRefresh = vm::refresh,
        banner = if (reachable) null else {
            { Banner(stringResource(if (female) R.string.offline_banner_now_f else R.string.offline_banner_now_m, name)) }
        },
    ) {
        InfoContent(
            state = InfoUi(
                version = version,
                latest = latest,
                appState = appState,
                reachable = reachable,
                status = status,
            ),
            onUpdate = onUpdate,
            focusApp = focusApp,
            onCheckApp = vm::checkApp,
            onDownloadApp = vm::downloadApp,
            onAllowInstall = { context.startActivity(vm.installPermissionIntent().addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) },
        )
    }
}

internal data class InfoUi(
    val version: io.github.fpellizz.f1d0.core.model.VersionInfo?,
    val latest: LatestFirmware,
    val appState: UpdateState,
    val reachable: Boolean,
    val status: io.github.fpellizz.f1d0.core.model.PetStatus?,
)

@Composable
private fun InfoContent(state: InfoUi, onUpdate: () -> Unit, onCheckApp: () -> Unit, onDownloadApp: () -> Unit, onAllowInstall: () -> Unit, focusApp: Boolean = false) {
    val context = LocalContext.current
    val v = state.version
    val status = state.status
    val installed = v?.version ?: ""

    // ---- firmware update
    SectionCard(title = stringResource(R.string.info_card_update), icon = F1d0Icons.Up) {
        val latest = state.latest
        val newer = latest is LatestFirmware.Known && installed.isNotEmpty() && isNewerVersion(latest.release.tag, installed)
        val latestText = when (latest) {
            LatestFirmware.Loading -> stringResource(R.string.info_latest_checking)
            LatestFirmware.Failed -> stringResource(R.string.info_latest_unknown)
            is LatestFirmware.Known -> if (newer) latest.release.tag else stringResource(R.string.info_latest_same, latest.release.tag)
        }
        KeyValues(
            rows = listOf(
                stringResource(R.string.info_installed) to installed.ifEmpty { "…" },
                stringResource(R.string.info_latest) to latestText,
            ),
            highlight = if (newer) setOf(1) else emptySet(),
        )
        Spacer(Modifier.height(14.dp))
        PillButton(
            text = stringResource(R.string.info_update_btn),
            onClick = onUpdate,
            style = PillStyle.PRIMARY,
            icon = F1d0Icons.Up,
            enabled = state.reachable,
            modifier = Modifier.fillMaxWidth(),
        )
        Note(stringResource(R.string.info_update_note), Modifier.padding(top = 10.dp))
    }

    // ---- weather
    SectionCard(title = stringResource(R.string.info_card_weather), icon = F1d0Icons.Cloud) {
        val w = status?.weather
        val place = status?.config?.place.orEmpty().ifBlank { stringResource(R.string.info_place_unset) }
        if (w == null) {
            KeyValues(listOf(place to stringResource(R.string.info_weather_none)))
        } else {
            val temp = "%.0f".format(w.temperatureC)
            KeyValues(
                listOf(
                    place to stringResource(R.string.info_weather_value, temp, stringResource(w.kind.labelRes())),
                    stringResource(R.string.info_weather_updated) to Format.ago(context, w.ageSeconds),
                ),
            )
        }
    }

    // ---- network
    SectionCard(title = stringResource(R.string.info_card_network), icon = F1d0Icons.Wifi) {
        val net = status?.network
        val rows = buildList {
            add(stringResource(R.string.info_net_ssid) to (status?.config?.ssid?.ifBlank { null } ?: v?.ssid ?: "—"))
            val rssi = net?.rssi ?: v?.rssi
            add(stringResource(R.string.info_net_signal) to if (rssi != null && rssi != 0) Format.signal(context, rssi) else "—")
            (net?.host)?.let { add(stringResource(R.string.info_net_address) to "$it.local") }
            add(stringResource(R.string.info_net_ip) to (net?.ip ?: v?.ip ?: "—"))
            add(stringResource(R.string.info_net_mac) to (v?.mac ?: "—"))
            add(stringResource(R.string.info_net_rejoins) to (v?.rejoins?.toString() ?: "—"))
            val why = net?.lastDisconnectText.orEmpty()
            add(
                stringResource(R.string.info_net_disconnect) to
                    if (why.isBlank()) stringResource(R.string.info_none) else UiText.Firmware(why).asString(),
            )
        }
        KeyValues(rows)
    }

    // ---- system
    SectionCard(title = stringResource(R.string.info_card_system), icon = F1d0Icons.Chip) {
        val uptime = v?.uptimeSeconds ?: status?.uptimeSeconds
        val rows = buildList {
            add(stringResource(R.string.info_sys_uptime) to (uptime?.let { Format.duration(context, it) } ?: "—"))
            if (v != null) {
                add(stringResource(R.string.info_sys_memory) to stringResource(R.string.info_sys_memory_value, Format.kb(v.freeHeapBytes), Format.kb(v.minFreeHeapBytes)))
                add(stringResource(R.string.info_sys_built) to v.built)
                add(stringResource(R.string.info_sys_idf) to v.idf)
                add(stringResource(R.string.info_sys_chip) to stringResource(R.string.info_sys_chip_value, v.chip, v.chipRevision, v.flashMb))
                add(stringResource(R.string.info_sys_reset) to UiText.Firmware(v.resetReason).asString())
            } else if (status != null) {
                add(stringResource(R.string.info_sys_memory) to Format.kb(status.freeHeapBytes))
            }
        }
        KeyValues(rows)
    }

    // ---- app (scrolled into view when opened from the update notification)
    val appCard = remember { BringIntoViewRequester() }
    LaunchedEffect(focusApp) { if (focusApp) { delay(300); appCard.bringIntoView() } }
    SectionCard(Modifier.bringIntoViewRequester(appCard), title = stringResource(R.string.info_card_app), icon = F1d0Icons.Phone) {
        KeyValues(listOf(stringResource(R.string.info_app_version) to BuildConfig.VERSION_NAME))
        Spacer(Modifier.height(12.dp))
        AppUpdateBlock(state.appState, onCheckApp, onDownloadApp, onAllowInstall)
    }
}

@Composable
private fun AppUpdateBlock(state: UpdateState, onCheck: () -> Unit, onDownload: () -> Unit, onAllowInstall: () -> Unit) {
    val c = F1d0Theme.colors
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        when (state) {
            UpdateState.Idle -> PillButton(stringResource(R.string.info_app_check), onCheck, Modifier.fillMaxWidth(), PillStyle.SOFT, F1d0Icons.Refresh)
            UpdateState.Checking -> PillButton(stringResource(R.string.info_app_checking), onCheck, Modifier.fillMaxWidth(), PillStyle.SOFT, busy = true)
            is UpdateState.UpToDate -> {
                Note(stringResource(R.string.info_app_uptodate), color = c.energy)
                PillButton(stringResource(R.string.info_app_check), onCheck, Modifier.fillMaxWidth(), PillStyle.GHOST, F1d0Icons.Refresh)
            }
            is UpdateState.Available -> {
                Text(
                    stringResource(R.string.info_app_available, state.version),
                    style = MaterialTheme.typography.titleSmall, color = c.pet.petDeep,
                )
                state.notes?.takeIf { it.isNotBlank() }?.let { Note(it.trim().take(400)) }
                PillButton(stringResource(R.string.info_app_install), onDownload, Modifier.fillMaxWidth(), PillStyle.PRIMARY, F1d0Icons.Download)
            }
            is UpdateState.Downloading -> {
                val pct = (state.progress * 100).toInt().coerceIn(0, 100)
                Text(stringResource(R.string.info_app_downloading, pct), style = MaterialTheme.typography.labelLarge, color = c.ink)
                val desc = stringResource(R.string.info_progress_desc)
                Box(
                    Modifier.fillMaxWidth().height(14.dp).clip(RoundedCornerShape(7.dp)).background(c.pet.petSoft)
                        .semantics {
                            contentDescription = desc
                            progressBarRangeInfo = ProgressBarRangeInfo(state.progress.coerceIn(0f, 1f), 0f..1f)
                        },
                ) {
                    Box(Modifier.fillMaxWidth(state.progress.coerceIn(0f, 1f)).fillMaxHeight().clip(RoundedCornerShape(7.dp)).background(c.pet.petDeep))
                }
            }
            UpdateState.ReadyToInstall -> Note(stringResource(R.string.info_app_ready), color = c.ink)
            UpdateState.NeedsInstallPermission -> {
                Note(stringResource(R.string.info_app_perm), color = c.ink)
                PillButton(stringResource(R.string.info_app_perm_btn), onAllowInstall, Modifier.fillMaxWidth(), PillStyle.PRIMARY)
            }
            is UpdateState.Error -> {
                Note(stringResource(R.string.info_app_error, state.message), color = c.danger)
                PillButton(stringResource(R.string.action_retry), onCheck, Modifier.fillMaxWidth(), PillStyle.SOFT, F1d0Icons.Refresh)
            }
        }
    }
}

@Preview(widthDp = 390, heightDp = 1200)
@Composable
private fun InfoPreview() {
    val status = io.github.fpellizz.f1d0.core.fake.FakeData.lunaStatus()
    F1d0Theme(petColor = 0xB15CFF) {
        Column(Modifier.background(F1d0Theme.colors.background).padding(20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            InfoContent(
                InfoUi(io.github.fpellizz.f1d0.core.fake.FakeData.version(status), LatestFirmware.Failed, UpdateState.Downloading(.4f), true, status),
                {}, {}, {}, {},
            )
        }
    }
}
