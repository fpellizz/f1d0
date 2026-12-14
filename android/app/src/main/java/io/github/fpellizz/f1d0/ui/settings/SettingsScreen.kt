package io.github.fpellizz.f1d0.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.DisplayLanguage
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PetConfig
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.F1d0TextField
import io.github.fpellizz.f1d0.ui.components.ListGroup
import io.github.fpellizz.f1d0.ui.components.ListRow
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.components.PetSlider
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.components.SelectableTile
import io.github.fpellizz.f1d0.ui.components.Segmented
import io.github.fpellizz.f1d0.ui.components.SwitchRow
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlin.math.roundToInt

/** Settings of the selected F1d0 (ux.md §3.7): pet (name, sex, animal, colour), display and LED, sub-pages. */
@Composable
fun SettingsScreen(
    onBack: () -> Unit,
    onNight: () -> Unit,
    onPlace: () -> Unit,
    onLanguage: () -> Unit,
    onWifi: () -> Unit,
    onFriends: () -> Unit,
    onPhone: () -> Unit,
) {
    val vm: SettingsViewModel = hiltViewModel()
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val cfg by vm.config.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val friends by vm.friends.collectAsStateWithLifecycle()
    val saved by vm.saved.collectAsStateWithLifecycle()
    val pairedPets by vm.pairedPets.collectAsStateWithLifecycle()
    val reachable = state?.reachability != Reachability.UNREACHABLE
    val name = cfg?.name ?: pet?.name ?: "F1d0"
    val context = LocalContext.current

    F1d0Screen(
        title = stringResource(R.string.set_title_of, name),
        onBack = onBack,
        messages = vm.messages,
        refreshing = refreshing,
        onRefresh = vm::refresh,
        banner = if (!reachable) ({ Banner(stringResource(R.string.err_unreachable, name)) }) else null,
    ) {
        val c = cfg ?: return@F1d0Screen
        SettingsPetCard(
            cfg = c, enabled = reachable,
            onName = vm::setName, onSex = vm::setSex, onAnimal = vm::setAnimal, onColor = vm::setColor,
        )

        ListGroup {
            var drag by remember(c.brightness) { mutableStateOf(c.brightness.toFloat()) }
            ListRow(
                title = stringResource(R.string.set_brightness), icon = F1d0Icons.Sun, divider = false, enabled = reachable,
                trailing = { Text(stringResource(R.string.set_brightness_value, drag.roundToInt()), style = MaterialTheme.typography.labelMedium, color = F1d0Theme.colors.ink2) },
                below = {
                    PetSlider(
                        value = drag, onValueChange = { drag = it }, onValueChangeFinished = { vm.setBrightness(drag.roundToInt()) },
                        valueRange = 5f..100f, label = stringResource(R.string.set_brightness),
                        modifier = Modifier.padding(top = 4.dp),
                    )
                },
            )
            SwitchRow(stringResource(R.string.set_info_auto), c.infoAuto, vm::setInfoAuto, subtitle = stringResource(R.string.set_info_auto_sub), icon = F1d0Icons.Clock, enabled = reachable)
            SwitchRow(stringResource(R.string.set_led), c.ledOn, vm::setLedOn, subtitle = stringResource(R.string.set_led_sub), icon = F1d0Icons.Led, enabled = reachable)
            SwitchRow(stringResource(R.string.set_led_night), c.ledNight, vm::setLedNight, icon = F1d0Icons.Moon, enabled = reachable)
        }

        ListGroup {
            val night = if (c.nightFrom == c.nightTo) stringResource(R.string.set_night_off)
            else stringResource(R.string.set_night_sub, io.github.fpellizz.f1d0.ui.common.Format.hour(c.nightFrom), io.github.fpellizz.f1d0.ui.common.Format.hour(c.nightTo))
            ListRow(stringResource(R.string.title_night), subtitle = night, icon = F1d0Icons.Moon, divider = false, chevron = true, onClick = onNight)

            val place = c.place.ifBlank { stringResource(R.string.set_place_none) }
            val tz = tzName(context, c.timezone)
            ListRow(stringResource(R.string.title_place), subtitle = if (tz != null && c.place.isNotBlank()) "$place · ${tz.substringBefore(" (")}" else place, icon = F1d0Icons.Pin, chevron = true, onClick = onPlace)

            val appLang = appLanguageLabel(context)
            val dispLang = stringResource(if (c.displayLanguage == DisplayLanguage.EN) R.string.set_lang_en else R.string.set_lang_it)
            ListRow(stringResource(R.string.title_language), subtitle = stringResource(R.string.set_language_sub, appLang, dispLang), icon = F1d0Icons.Language, chevron = true, onClick = onLanguage)

            val wifiSub = when {
                saved != null && c.ssid.isNotBlank() -> stringResource(R.string.set_wifi_sub, c.ssid, pluralStringResource(R.plurals.set_saved_n, saved!!.saved.size, saved!!.saved.size))
                saved != null -> stringResource(R.string.set_wifi_sub_nossid, pluralStringResource(R.plurals.set_saved_n, saved!!.saved.size, saved!!.saved.size))
                c.ssid.isNotBlank() -> stringResource(R.string.set_wifi_sub_ssid, c.ssid)
                else -> null
            }
            ListRow(stringResource(R.string.title_wifi), subtitle = wifiSub, icon = F1d0Icons.Wifi, chevron = true, onClick = onWifi)
            ListRow(stringResource(R.string.set_phone_title), subtitle = stringResource(R.string.set_phone_sub), icon = F1d0Icons.Phone, chevron = true, onClick = onPhone)
        }

        SectionCard(title = stringResource(R.string.title_friends), icon = F1d0Icons.Friends) {
            val list = friends?.list.orEmpty()
            if (list.isEmpty()) {
                Text(stringResource(R.string.set_friends_preview_empty), style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2)
            } else {
                list.take(2).forEachIndexed { i, f ->
                    FriendRow(f, pairedPets, divider = i > 0, compact = true)
                }
            }
            PillButton(stringResource(R.string.set_see_all), onFriends, Modifier.padding(top = 10.dp).fillMaxWidth(), style = PillStyle.SOFT)
        }
    }
}

@Composable
private fun FieldTitle(text: String) {
    Text(
        text, style = MaterialTheme.typography.titleSmall, color = F1d0Theme.colors.ink,
        modifier = Modifier.padding(start = 4.dp, top = 16.dp, bottom = 8.dp).semantics { heading() },
    )
}

/** Card "Il cucciolo": name, sex, animal, colour. */
@Composable
private fun SettingsPetCard(
    cfg: PetConfig,
    enabled: Boolean,
    onName: (String) -> Unit,
    onSex: (PetSex) -> Unit,
    onAnimal: (Animal) -> Unit,
    onColor: (Int) -> Unit,
) {
    SectionCard(title = stringResource(R.string.set_card_pet), icon = F1d0Icons.Paw) {
        // ---- name
        var text by rememberSaveable(cfg.name) { mutableStateOf(cfg.name) }
        var touched by remember { mutableStateOf(false) }
        var hadFocus by remember { mutableStateOf(false) }
        val focus = LocalFocusManager.current
        val errRes = if (touched) nameError(text) else null
        val dirty = text != cfg.name
        fun commit() {
            touched = true
            if (dirty && enabled && nameError(text) == null) onName(text.trimEnd())
        }
        F1d0TextField(
            label = stringResource(R.string.set_name_label, hostOf(text)),
            value = text, onValueChange = { text = it; touched = true },
            enabled = enabled, isError = errRes != null,
            supporting = errRes?.let { stringResource(it) },
            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
            keyboardActions = KeyboardActions(onDone = { commit(); focus.clearFocus() }),
            modifier = Modifier.onFocusChanged { if (hadFocus && !it.hasFocus) commit(); hadFocus = it.hasFocus },
        )
        if (dirty && enabled) {
            PillButton(stringResource(R.string.action_save), { commit(); focus.clearFocus() }, Modifier.padding(top = 8.dp), style = PillStyle.SOFT, enabled = nameError(text) == null)
        }

        // ---- sex
        FieldTitle(stringResource(R.string.set_sex_title))
        Segmented(
            options = listOf(
                PetSex.UNSET to stringResource(R.string.set_sex_unset),
                PetSex.MALE to stringResource(R.string.set_sex_male),
                PetSex.FEMALE to stringResource(R.string.set_sex_female),
            ),
            selected = cfg.sex, onSelect = { if (enabled) onSex(it) },
        )

        // ---- animal
        FieldTitle(stringResource(R.string.set_animal_title))
        val cols = if (LocalDensity.current.fontScale >= 1.5f) 2 else 4
        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Animal.entries.chunked(cols).forEach { row ->
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    row.forEach { a ->
                        SelectableTile(
                            selected = a == cfg.animal, onClick = { onAnimal(a) }, enabled = enabled,
                            modifier = Modifier.weight(1f), shape = RoundedCornerShape(18.dp),
                            background = F1d0Theme.colors.background, contentPadding = PaddingValues(4.dp),
                        ) {
                            PetPortrait(a, Mood.IDLE, Modifier.size(56.dp))
                            Text(stringResource(a.labelRes(cfg.sex)), style = MaterialTheme.typography.labelSmall.copy(fontSize = 11.5.sp), color = F1d0Theme.colors.ink, textAlign = TextAlign.Center, maxLines = 1)
                        }
                    }
                    repeat(cols - row.size) { Spacer(Modifier.weight(1f)) }
                }
            }
        }

        // ---- colour
        FieldTitle(stringResource(R.string.set_color_title))
        ColorPicker(selected = cfg.color, enabled = enabled, onPick = onColor)
        Note(stringResource(R.string.set_color_note))
    }
}
