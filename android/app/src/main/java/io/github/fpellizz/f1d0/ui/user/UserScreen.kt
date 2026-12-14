package io.github.fpellizz.f1d0.ui.user

import androidx.annotation.StringRes
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.ForwardSettings
import io.github.fpellizz.f1d0.core.KnownApp
import io.github.fpellizz.f1d0.core.KnownApps
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.NotificationCounters
import io.github.fpellizz.f1d0.core.model.NotifyType
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetStatus
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.GroupTitle
import io.github.fpellizz.f1d0.ui.components.ListGroup
import io.github.fpellizz.f1d0.ui.components.ListRow
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PetAvatar
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.components.SwitchRow
import io.github.fpellizz.f1d0.ui.components.SwitchVisual
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import java.time.LocalTime

/** "Tu e i tuoi F1d0" (ux.md §3.9): this phone, alerts on the display, your pets. */
@Composable
fun UserScreen(onBack: () -> Unit, onAddPet: () -> Unit, onNoPetsLeft: () -> Unit, vm: UserViewModel = hiltViewModel()) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val pets by vm.pets.collectAsStateWithLifecycle()
    val settings by vm.settings.collectAsStateWithLifecycle()
    val reach by vm.reachability.collectAsStateWithLifecycle()
    val counters by vm.counters.collectAsStateWithLifecycle()
    val access by vm.listenerAccess.collectAsStateWithLifecycle()
    val testBusy by vm.testBusy.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val context = LocalContext.current

    LifecycleEventEffect(Lifecycle.Event.ON_RESUME) { vm.recheckAccess() }

    val status = state?.status
    val name = status?.config?.name ?: pet?.name ?: "F1d0"
    val reachable = state?.reachability != Reachability.UNREACHABLE

    F1d0Screen(
        title = stringResource(R.string.user_title),
        onBack = onBack,
        messages = vm.messages,
        refreshing = refreshing,
        onRefresh = vm::refresh,
        banner = if (reachable) null else {
            { Banner(stringResource(R.string.user_offline, name)) }
        },
    ) {
        if (pet != null) {
            PhoneCard(
                name = name, status = status, reachable = reachable, busy = busy,
                onAddPhone = onAddPet,
                onForgetBle = vm::forgetBlePhones,
                onRegisterWifi = vm::registerWifiPhone,
                onForgetWifi = vm::forgetWifiPhone,
            )
        }
        AlertsCard(
            settings = settings, access = access, pets = pets, counters = counters, reachable = reachable,
            testBusy = testBusy, tokenBusy = "token" in busy,
            onUpdate = vm::update,
            onOpenAccess = { context.startActivity(vm.accessSettingsIntent().addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK)) },
            onTest = vm::sendTest,
            onRenewToken = vm::renewToken,
            onClearToken = vm::clearToken,
        )
        PetsCard(
            pets = pets, reach = reach,
            onNotify = vm::setPetNotify,
            onRemove = { id -> vm.removePet(id, onNoPetsLeft) },
            onAdd = onAddPet,
        )
    }
}

// ------------------------------------------------------------------ this phone

@Composable
private fun PhoneCard(
    name: String,
    status: PetStatus?,
    reachable: Boolean,
    busy: Set<String>,
    onAddPhone: () -> Unit,
    onForgetBle: () -> Unit,
    onRegisterWifi: () -> Unit,
    onForgetWifi: () -> Unit,
) {
    val c = F1d0Theme.colors
    var confirmForget by remember { mutableStateOf(false) }
    val ble = status?.presence?.ble
    val wifi = status?.presence?.wifiPhone

    SectionCard(title = stringResource(R.string.user_card_phone), icon = F1d0Icons.Phone) {
        Note(stringResource(R.string.user_phone_lead, name), Modifier.padding(bottom = 8.dp))
        ListGroup(background = c.background) {
            ListRow(
                title = stringResource(R.string.user_bt), icon = F1d0Icons.Bluetooth, divider = false,
                subtitle = when {
                    ble == null -> null
                    ble.bondedCount == 0 -> stringResource(R.string.user_bt_none)
                    ble.near -> stringResource(R.string.user_bt_near, ble.bondedCount)
                    else -> stringResource(R.string.user_bt_paired, ble.bondedCount)
                },
            )
            ListRow(
                title = stringResource(R.string.user_wifi), icon = F1d0Icons.Wifi,
                subtitle = when {
                    wifi == null -> null
                    !wifi.configured -> stringResource(R.string.user_wifi_none)
                    wifi.near -> wifi.ip?.let { stringResource(R.string.user_wifi_near, it) } ?: stringResource(R.string.user_wifi_set)
                    else -> stringResource(R.string.user_wifi_far)
                },
            )
        }
        Spacer(Modifier.height(12.dp))
        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            PillButton(stringResource(R.string.user_bt_add), onAddPhone, Modifier.fillMaxWidth(), PillStyle.SOFT, F1d0Icons.Bluetooth)
            PillButton(
                stringResource(R.string.user_bt_forget), { confirmForget = true }, Modifier.fillMaxWidth(), PillStyle.DANGER, F1d0Icons.Trash,
                enabled = reachable && (ble?.bondedCount ?: 0) > 0, busy = "bt_forget" in busy,
            )
            PillButton(
                stringResource(R.string.user_wifi_register), onRegisterWifi, Modifier.fillMaxWidth(), PillStyle.SOFT, F1d0Icons.Wifi,
                enabled = reachable, busy = "wifi_register" in busy,
            )
            if (wifi?.configured == true) {
                PillButton(
                    stringResource(R.string.user_wifi_forget), onForgetWifi, Modifier.fillMaxWidth(), PillStyle.DANGER, F1d0Icons.Trash,
                    enabled = reachable, busy = "wifi_forget" in busy,
                )
            }
        }
        Note(stringResource(R.string.user_phone_note, name), Modifier.padding(top = 10.dp))
    }

    if (confirmForget) {
        ConfirmDialog(
            title = stringResource(R.string.user_bt_forget_title),
            text = stringResource(R.string.user_bt_forget_text, name),
            confirm = stringResource(R.string.user_bt_forget),
            onConfirm = { confirmForget = false; onForgetBle() },
            onDismiss = { confirmForget = false },
        )
    }
}

// ------------------------------------------------------------------ alerts

private data class AppLook(val letter: String, val color: Color, @StringRes val label: Int)

private fun KnownApp.look(): AppLook = when (packageName) {
    "com.google.android.gm" -> AppLook("G", Color(0xFFD93025), R.string.user_app_gmail)
    "com.google.android.apps.messaging" -> AppLook("M", Color(0xFF1A73E8), R.string.user_app_messages)
    "com.whatsapp" -> AppLook("W", Color(0xFF128C4B), R.string.user_app_whatsapp)
    "org.telegram.messenger" -> AppLook("T", Color(0xFF1C83C4), R.string.user_app_telegram)
    "org.thoughtcrime.securesms" -> AppLook("S", Color(0xFF3A76F0), R.string.user_app_signal)
    "com.microsoft.office.outlook" -> AppLook("O", Color(0xFF0F6CBD), R.string.user_app_outlook)
    else -> AppLook(label.take(1).uppercase(), Color(0xFF6E5A84), R.string.user_app_gmail)
}

/** `.app-ic`: coloured rounded square with a letter. */
@Composable
private fun AppBadge(letter: String, color: Color) {
    Box(
        Modifier.size(36.dp).clip(RoundedCornerShape(11.dp)).background(color).clearAndSetSemantics {},
        contentAlignment = Alignment.Center,
    ) {
        Text(letter, color = Color.White, fontSize = 17.sp, fontWeight = FontWeight.Black)
    }
}

@Composable
private fun AlertsCard(
    settings: ForwardSettings,
    access: Boolean,
    pets: List<PairedPet>,
    counters: NotificationCounters?,
    reachable: Boolean,
    testBusy: NotifyType?,
    tokenBusy: Boolean,
    onUpdate: (transform: (ForwardSettings) -> ForwardSettings) -> Unit,
    onOpenAccess: () -> Unit,
    onTest: (NotifyType) -> Unit,
    onRenewToken: () -> Unit,
    onClearToken: () -> Unit,
) {
    val c = F1d0Theme.colors
    var quietDialog by remember { mutableStateOf(false) }

    SectionCard(title = stringResource(R.string.user_card_alerts), icon = F1d0Icons.Bell) {
        Note(stringResource(R.string.user_alerts_lead), Modifier.padding(bottom = 8.dp))
        ListGroup(background = c.background) {
            SwitchRow(
                title = stringResource(R.string.user_alerts_enable), icon = F1d0Icons.Bell, divider = false,
                checked = settings.enabled, onCheckedChange = { v -> onUpdate { it.copy(enabled = v) } },
            )
            ListRow(
                title = stringResource(if (access) R.string.user_access_ok else R.string.user_access_missing),
                subtitle = if (access) null else stringResource(R.string.user_access_missing_sub),
                icon = if (access) F1d0Icons.Check else F1d0Icons.Warning,
                chevron = true, onClick = onOpenAccess,
                trailing = {
                    Text(
                        stringResource(if (access) R.string.user_access_manage else R.string.user_access_grant),
                        style = MaterialTheme.typography.labelMedium, color = c.pet.petDeep,
                    )
                },
            )
        }
        if (!access) Note(stringResource(R.string.user_access_restricted), Modifier.padding(top = 8.dp))

        Spacer(Modifier.height(12.dp))
        ListGroup(background = c.background) {
            KnownApps.ALL.forEachIndexed { i, app ->
                val look = app.look()
                val label = if (app.packageName in KNOWN_LABELLED) stringResource(look.label) else app.label
                SwitchRow(
                    title = label, divider = i > 0,
                    leading = { AppBadge(look.letter, look.color) },
                    checked = app.packageName in settings.apps,
                    onCheckedChange = { on -> onUpdate { s -> s.copy(apps = if (on) s.apps + app.packageName else s.apps - app.packageName) } },
                )
            }
            SwitchRow(
                title = stringResource(R.string.user_sender), subtitle = stringResource(R.string.user_sender_sub),
                icon = F1d0Icons.User,
                checked = settings.includeSender, onCheckedChange = { v -> onUpdate { it.copy(includeSender = v) } },
            )
            SwitchRow(
                title = stringResource(R.string.user_calls), subtitle = stringResource(R.string.user_calls_sub),
                leading = { PhoneBadge() },
                checked = settings.calls, onCheckedChange = { v -> onUpdate { it.copy(calls = v) } },
            )
            val from = settings.quietFrom
            val to = settings.quietTo
            ListRow(
                title = stringResource(R.string.user_quiet), icon = F1d0Icons.Moon, chevron = true,
                subtitle = if (from != null && to != null) {
                    stringResource(R.string.user_quiet_range, Format.hour(from.hour), Format.hour(to.hour))
                } else stringResource(R.string.user_quiet_none),
                onClick = { quietDialog = true },
            )
            ListRow(
                title = stringResource(R.string.user_targets), icon = F1d0Icons.Paw,
                subtitle = if (settings.targets.isEmpty() || pets.isEmpty()) stringResource(R.string.user_targets_all)
                else pets.filter { it.id in settings.targets }.joinToString(", ") { it.name },
            )
            if (pets.size > 1) {
                pets.forEach { p ->
                    val effective = if (settings.targets.isEmpty()) pets.map { it.id }.toSet() else settings.targets
                    SwitchRow(
                        title = p.name, divider = true,
                        leading = { MiniAvatar(p) },
                        checked = p.id in effective,
                        onCheckedChange = { on ->
                            val all = pets.map { it.id }.toSet()
                            val next = if (on) effective + p.id else effective - p.id
                            if (next.isNotEmpty()) onUpdate { it.copy(targets = if (next == all) emptySet() else next) }
                        },
                    )
                }
            }
        }

        // tests
        Spacer(Modifier.height(14.dp))
        GroupTitle(stringResource(R.string.user_tests))
        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TestButton(R.string.user_test_mail, NotifyType.MAIL, testBusy, reachable, onTest, Modifier.weight(1f))
                TestButton(R.string.user_test_message, NotifyType.MESSAGE, testBusy, reachable, onTest, Modifier.weight(1f))
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TestButton(R.string.user_test_call, NotifyType.CALL, testBusy, reachable, onTest, Modifier.weight(1f))
                TestButton(R.string.user_test_call_end, NotifyType.CALL_END, testBusy, reachable, onTest, Modifier.weight(1f))
            }
        }
        if (counters != null) {
            val text = stringResource(R.string.user_counters_value, counters.mail, counters.message, counters.call)
            Note(
                stringResource(R.string.user_counters) + ": " + text +
                    if (counters.ringing) " · " + stringResource(R.string.user_counters_ringing) else "",
                Modifier.padding(top = 10.dp),
            )
        }

        // advanced
        Spacer(Modifier.height(14.dp))
        GroupTitle(stringResource(R.string.user_advanced))
        Note(stringResource(if (counters?.tokenSet == true) R.string.user_token_on else R.string.user_token_off))
        Spacer(Modifier.height(8.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            PillButton(stringResource(R.string.user_token_renew), onRenewToken, Modifier.weight(1f), PillStyle.SOFT, enabled = reachable, busy = tokenBusy)
            PillButton(stringResource(R.string.user_token_clear), onClearToken, Modifier.weight(1f), PillStyle.DANGER, enabled = reachable && counters?.tokenSet == true)
        }
    }

    if (quietDialog) {
        QuietHoursDialog(
            from = settings.quietFrom, to = settings.quietTo,
            onSave = { f, t -> quietDialog = false; onUpdate { it.copy(quietFrom = f, quietTo = t) } },
            onClear = { quietDialog = false; onUpdate { it.copy(quietFrom = null, quietTo = null) } },
            onDismiss = { quietDialog = false },
        )
    }
}

private val KNOWN_LABELLED = setOf(
    "com.google.android.gm", "com.google.android.apps.messaging", "com.whatsapp",
    "org.telegram.messenger", "org.thoughtcrime.securesms", "com.microsoft.office.outlook",
)

@Composable
private fun PhoneBadge() {
    Box(
        Modifier.size(36.dp).clip(RoundedCornerShape(11.dp)).background(F1d0Theme.colors.pet.petDeep).clearAndSetSemantics {},
        contentAlignment = Alignment.Center,
    ) {
        androidx.compose.material3.Icon(F1d0Icons.Phone, null, Modifier.size(20.dp), tint = Color.White)
    }
}

@Composable
private fun TestButton(@StringRes label: Int, type: NotifyType, busy: NotifyType?, reachable: Boolean, onTest: (NotifyType) -> Unit, modifier: Modifier) {
    PillButton(stringResource(label), { onTest(type) }, modifier, PillStyle.SOFT, enabled = reachable && busy == null, busy = busy == type)
}

@Composable
private fun QuietHoursDialog(from: LocalTime?, to: LocalTime?, onSave: (LocalTime, LocalTime) -> Unit, onClear: () -> Unit, onDismiss: () -> Unit) {
    var f by remember { mutableStateOf(from?.hour ?: 22) }
    var t by remember { mutableStateOf(to?.hour ?: 8) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.user_quiet_title)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(stringResource(R.string.user_quiet_text), style = MaterialTheme.typography.bodyMedium)
                HourPicker(stringResource(R.string.user_quiet_from), f) { f = it }
                HourPicker(stringResource(R.string.user_quiet_to), t) { t = it }
            }
        },
        confirmButton = { TextButton(onClick = { onSave(LocalTime.of(f, 0), LocalTime.of(t, 0)) }, modifier = Modifier.heightIn(min = 48.dp)) { Text(stringResource(R.string.action_save)) } },
        dismissButton = {
            Row {
                TextButton(onClick = onClear, modifier = Modifier.heightIn(min = 48.dp)) { Text(stringResource(R.string.user_quiet_clear)) }
                TextButton(onClick = onDismiss, modifier = Modifier.heightIn(min = 48.dp)) { Text(stringResource(R.string.action_cancel)) }
            }
        },
    )
}

@Composable
private fun HourPicker(label: String, hour: Int, onChange: (Int) -> Unit) {
    val c = F1d0Theme.colors
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(label, style = MaterialTheme.typography.titleSmall, color = c.ink, modifier = Modifier.weight(1f))
        PillButton("−", { onChange((hour + 23) % 24) }, style = PillStyle.GHOST, modifier = Modifier.size(48.dp))
        Text(Format.hour(hour), style = MaterialTheme.typography.titleMedium, color = c.pet.petDeep, modifier = Modifier.padding(horizontal = 8.dp))
        PillButton("+", { onChange((hour + 1) % 24) }, style = PillStyle.GHOST, modifier = Modifier.size(48.dp))
    }
}

// ------------------------------------------------------------------ pets

@Composable
private fun MiniAvatar(p: PairedPet) {
    PetAvatar(
        content = { PetPortrait(p.animal, Mood.IDLE, Modifier.size(36.dp)) },
        ring = Color(0xFF000000.toInt() or p.color),
        modifier = Modifier.size(42.dp),
    )
}

@Composable
private fun PetsCard(
    pets: List<PairedPet>,
    reach: Map<PetId, Reachability>,
    onNotify: (PairedPet, Boolean) -> Unit,
    onRemove: (PetId) -> Unit,
    onAdd: () -> Unit,
) {
    val c = F1d0Theme.colors
    var removing by remember { mutableStateOf<PairedPet?>(null) }

    SectionCard(title = stringResource(R.string.user_card_pets), icon = F1d0Icons.Paw) {
        ListGroup(background = c.background) {
            pets.forEachIndexed { i, p ->
                val address = p.host?.let { "$it.local" } ?: p.lastIp.orEmpty()
                val subtitle = when (reach[p.id]) {
                    Reachability.REACHABLE -> stringResource(R.string.user_pet_home, address)
                    Reachability.UNREACHABLE -> stringResource(R.string.user_pet_away, address)
                    else -> address
                }
                ListRow(
                    title = p.name, subtitle = subtitle, divider = i > 0,
                    leading = { MiniAvatar(p) },
                    below = {
                        Row(
                            Modifier.fillMaxWidth().padding(top = 6.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                        ) {
                            val desc = stringResource(R.string.user_pet_alerts_desc, p.name)
                            Row(
                                Modifier.weight(1f).heightIn(min = 48.dp)
                                    .toggleable(value = p.notifyEnabled, role = Role.Switch, onValueChange = { onNotify(p, it) })
                                    .androidSemanticsLabel(desc),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(10.dp),
                            ) {
                                SwitchVisual(p.notifyEnabled)
                                Text(stringResource(R.string.user_pet_alerts), style = MaterialTheme.typography.labelMedium, color = c.ink)
                            }
                            PillButton(stringResource(R.string.user_pet_remove), { removing = p }, style = PillStyle.DANGER, icon = F1d0Icons.Trash)
                        }
                    },
                )
            }
        }
        Spacer(Modifier.height(12.dp))
        PillButton(stringResource(R.string.user_pet_add), onAdd, Modifier.fillMaxWidth(), PillStyle.SOFT, F1d0Icons.Qr)
    }

    removing?.let { p ->
        ConfirmDialog(
            title = stringResource(R.string.user_pet_remove_title, p.name),
            text = stringResource(R.string.user_pet_remove_text, p.name),
            confirm = stringResource(R.string.user_pet_remove),
            onConfirm = { removing = null; onRemove(p.id) },
            onDismiss = { removing = null },
        )
    }
}

private fun Modifier.androidSemanticsLabel(label: String): Modifier =
    this.then(Modifier.semantics { contentDescription = label })

@Composable
private fun ConfirmDialog(title: String, text: String, confirm: String, onConfirm: () -> Unit, onDismiss: () -> Unit) {
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = { Text(text) },
        confirmButton = { TextButton(onClick = onConfirm, modifier = Modifier.heightIn(min = 48.dp)) { Text(confirm, color = F1d0Theme.colors.danger) } },
        dismissButton = { TextButton(onClick = onDismiss, modifier = Modifier.heightIn(min = 48.dp)) { Text(stringResource(R.string.user_cancel)) } },
    )
}

@Preview(widthDp = 390, heightDp = 1600)
@Composable
private fun UserPreview() {
    val pets = io.github.fpellizz.f1d0.core.fake.FakeData.pairedPets
    F1d0Theme(petColor = 0xB15CFF) {
        Column(Modifier.background(F1d0Theme.colors.background).padding(20.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            AlertsCard(
                ForwardSettings(enabled = true, quietFrom = LocalTime.of(22, 0), quietTo = LocalTime.of(8, 0)), true, pets,
                NotificationCounters(true, 3, 12, 1, false), true, null, false, {}, {}, {}, {}, {},
            )
            PetsCard(pets, mapOf(pets[0].id to Reachability.REACHABLE, pets[1].id to Reachability.UNREACHABLE), { _, _ -> }, {}, {})
        }
    }
}
