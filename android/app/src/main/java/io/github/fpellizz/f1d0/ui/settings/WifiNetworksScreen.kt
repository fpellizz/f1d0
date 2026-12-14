package io.github.fpellizz.f1d0.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.ui.unit.dp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.core.model.SavedNetworks
import io.github.fpellizz.f1d0.core.model.WifiNetwork
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.errorText
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.F1d0TextField
import io.github.fpellizz.f1d0.ui.components.ListGroup
import io.github.fpellizz.f1d0.ui.components.ListRow
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.RoundIconButton
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.components.StatusChip
import io.github.fpellizz.f1d0.ui.components.SwitchRow
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import javax.inject.Inject

@HiltViewModel
class WifiViewModel @Inject constructor(store: PairedPetStore, repository: PetRepository) : PetViewModel(store, repository) {
    private val _saved = MutableStateFlow<SavedNetworks?>(null)
    val saved: StateFlow<SavedNetworks?> = _saved

    /** null = never scanned. */
    private val _scan = MutableStateFlow<List<WifiNetwork>?>(null)
    val scan: StateFlow<List<WifiNetwork>?> = _scan

    init {
        viewModelScope.launch { pet.map { it?.id }.filterNotNull().distinctUntilChanged().collect { loadSaved(it) } }
    }

    override suspend fun onRefresh(id: PetId) = loadSaved(id)

    private suspend fun loadSaved(id: PetId) {
        repository.savedNetworks(id).onSuccess { _saved.value = it }.onFailure { message(errorText(it, petName)) }
    }

    fun scan() = op<List<WifiNetwork>>(key = "scan", onSuccess = { _scan.value = it }) { id -> repository.scanWifi(id) }

    fun forget(ssid: String) = op<Unit>(key = "forget:$ssid", ok = UiText.of(R.string.set_wifi_forgot), onSuccess = { reloadSaved() }) { id ->
        repository.forgetNetwork(id, ssid)
    }

    /** [password] null with [open] false = the password already saved on the board. */
    fun join(ssid: String, password: String?, open: Boolean, done: () -> Unit) = op<io.github.fpellizz.f1d0.core.model.WifiJoinResult>(
        key = "join",
        onSuccess = { r ->
            val name = petName ?: "F1d0"
            message(if (r.restarting) UiText.of(R.string.set_wifi_restarting, name, ssid) else UiText.of(R.string.set_wifi_done))
            reloadSaved()
            done()
        },
    ) { id -> repository.joinWifi(id, ssid, password, open) }

    private fun reloadSaved() {
        val id = petId ?: return
        viewModelScope.launch { loadSaved(id) }
    }
}

private data class ConnectTarget(val ssid: String, val open: Boolean, val saved: Boolean, val manual: Boolean)

/** Saved networks, scan, join (ux.md §3.7): everything the web page does for Wi-Fi. */
@Composable
fun WifiNetworksScreen(onBack: () -> Unit) {
    val vm: WifiViewModel = hiltViewModel()
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val saved by vm.saved.collectAsStateWithLifecycle()
    val scan by vm.scan.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val reachable = state?.reachability != Reachability.UNREACHABLE
    val name = state?.status?.config?.name ?: pet?.name ?: "F1d0"
    val context = LocalContext.current
    var connect by remember { mutableStateOf<ConnectTarget?>(null) }
    var forget by remember { mutableStateOf<String?>(null) }
    val savedSsids = saved?.saved?.map { it.ssid }.orEmpty().toSet()

    F1d0Screen(
        title = stringResource(R.string.title_wifi), onBack = onBack, messages = vm.messages,
        refreshing = refreshing, onRefresh = vm::refresh,
        banner = if (!reachable) ({ Banner(stringResource(R.string.err_unreachable, name)) }) else null,
    ) {
        SectionCard(
            title = stringResource(R.string.set_wifi_saved_title), icon = F1d0Icons.Wifi,
            trailing = saved?.let { s -> { Text(stringResource(R.string.set_wifi_saved_count, s.saved.size, s.max), style = MaterialTheme.typography.labelMedium, color = F1d0Theme.colors.ink2) } },
        ) {
            val list = saved?.saved.orEmpty()
            if (list.isEmpty()) {
                Text(stringResource(R.string.set_wifi_none_saved), style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2)
            } else {
                ListGroup(background = F1d0Theme.colors.background) {
                    list.forEachIndexed { i, n ->
                        ListRow(
                            title = n.ssid, divider = i > 0, icon = F1d0Icons.Wifi,
                            trailing = {
                                PillButton(
                                    stringResource(R.string.set_wifi_forget), { forget = n.ssid }, style = PillStyle.DANGER,
                                    enabled = reachable && !n.active, busy = "forget:${n.ssid}" in busy,
                                )
                            },
                            below = if (n.active) ({ StatusChip(stringResource(R.string.set_wifi_in_use), Modifier.padding(top = 6.dp), dot = F1d0Theme.colors.energy) }) else null,
                        )
                    }
                }
            }
        }

        PillButton(
            stringResource(if ("scan" in busy) R.string.set_wifi_scanning else R.string.set_wifi_scan), vm::scan,
            Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, icon = F1d0Icons.Refresh, enabled = reachable, busy = "scan" in busy,
        )

        scan?.let { nets ->
            SectionCard(title = stringResource(R.string.set_wifi_scan_title)) {
                if (nets.isEmpty()) {
                    Text(stringResource(R.string.set_wifi_scan_empty), style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2)
                } else {
                    val openTag = stringResource(R.string.set_wifi_open_tag)
                    val protectedTag = stringResource(R.string.set_wifi_protected)
                    val savedTag = stringResource(R.string.set_wifi_saved_tag)
                    ListGroup(background = F1d0Theme.colors.background) {
                        nets.sortedByDescending { it.rssi }.forEachIndexed { i, n ->
                            val isSaved = n.ssid in savedSsids
                            val tags = listOfNotNull(
                                Format.signal(context, n.rssi),
                                if (n.open) openTag else protectedTag,
                                if (isSaved) savedTag else null,
                            ).joinToString(" · ")
                            ListRow(
                                title = n.ssid, subtitle = tags, divider = i > 0, icon = F1d0Icons.Wifi, enabled = reachable,
                                onClick = { connect = ConnectTarget(n.ssid, n.open, isSaved, manual = false) },
                                trailing = { if (!n.open) Icon(F1d0Icons.Lock, null, Modifier.size(18.dp), tint = F1d0Theme.colors.ink2) },
                            )
                        }
                    }
                }
            }
        }

        ListGroup {
            ListRow(
                stringResource(R.string.set_wifi_other), icon = F1d0Icons.Plus, divider = false, enabled = reachable,
                onClick = { connect = ConnectTarget("", open = false, saved = false, manual = true) },
            )
        }

        Column(verticalArrangement = Arrangement.spacedBy(0.dp)) {
            Note(stringResource(R.string.set_wifi_note_24))
            Note(stringResource(R.string.set_wifi_note_enc))
            Note(stringResource(R.string.set_wifi_note_setup))
        }
    }

    connect?.let { t ->
        ConnectDialog(
            target = t, joining = "join" in busy,
            onDismiss = { connect = null },
            onConnect = { ssid, pass, open -> vm.join(ssid, pass, open) { connect = null } },
        )
    }
    forget?.let { ssid ->
        AlertDialog(
            onDismissRequest = { forget = null },
            containerColor = F1d0Theme.colors.surface,
            title = { Text(stringResource(R.string.set_wifi_forget_q, ssid), style = MaterialTheme.typography.titleMedium, color = F1d0Theme.colors.ink) },
            text = { Text(stringResource(R.string.set_wifi_forget_body), style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2) },
            confirmButton = { PillButton(stringResource(R.string.set_wifi_forget), { vm.forget(ssid); forget = null }, style = PillStyle.DANGER) },
            dismissButton = { PillButton(stringResource(R.string.action_cancel), { forget = null }, style = PillStyle.GHOST) },
        )
    }
}

@Composable
private fun ConnectDialog(target: ConnectTarget, joining: Boolean, onDismiss: () -> Unit, onConnect: (ssid: String, password: String?, open: Boolean) -> Unit) {
    var ssid by remember { mutableStateOf(target.ssid) }
    var pass by remember { mutableStateOf("") }
    var show by remember { mutableStateOf(false) }
    var openNet by remember { mutableStateOf(target.open) }
    val c = F1d0Theme.colors
    val ready = ssid.isNotBlank() && (openNet || pass.isNotEmpty())
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = c.surface,
        title = {
            Text(
                if (target.manual) stringResource(R.string.set_wifi_other) else stringResource(R.string.set_wifi_connect_title, target.ssid),
                style = MaterialTheme.typography.titleMedium, color = c.ink,
            )
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                if (target.manual) {
                    F1d0TextField(stringResource(R.string.set_wifi_ssid), ssid, { ssid = it.take(32) })
                    SwitchRow(stringResource(R.string.set_wifi_open_net), openNet, { openNet = it }, divider = false)
                } else if (target.open) {
                    Text(stringResource(R.string.set_wifi_open_net), style = MaterialTheme.typography.bodyMedium, color = c.ink2)
                }
                if (!openNet) {
                    F1d0TextField(
                        label = stringResource(R.string.set_wifi_password), value = pass, onValueChange = { pass = it },
                        visualTransformation = if (show) VisualTransformation.None else PasswordVisualTransformation(),
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password, autoCorrectEnabled = false),
                        trailing = {
                            RoundIconButton(
                                if (show) F1d0Icons.EyeOff else F1d0Icons.Eye,
                                stringResource(if (show) R.string.set_wifi_hide else R.string.set_wifi_show),
                                { show = !show },
                            )
                        },
                    )
                    if (target.saved) {
                        PillButton(stringResource(R.string.set_wifi_use_saved), { onConnect(ssid, null, false) }, Modifier.fillMaxWidth(), style = PillStyle.SOFT, icon = F1d0Icons.Lock, enabled = !joining)
                    }
                }
            }
        },
        confirmButton = {
            PillButton(
                stringResource(R.string.set_wifi_connect), { onConnect(ssid.trim(), if (openNet) null else pass, openNet) },
                style = PillStyle.PRIMARY, enabled = ready, busy = joining,
            )
        },
        dismissButton = { PillButton(stringResource(R.string.action_cancel), onDismiss, style = PillStyle.GHOST) },
    )
}
