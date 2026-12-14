package io.github.fpellizz.f1d0.ui.settings

import android.app.LocaleManager
import android.content.Context
import android.os.Build
import android.os.LocaleList
import androidx.compose.foundation.layout.Column
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.ConfigUpdate
import io.github.fpellizz.f1d0.core.model.DisplayLanguage
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.GroupTitle
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.Segmented
import io.github.fpellizz.f1d0.ui.components.SectionCard
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import javax.inject.Inject

/** `system`, `it` or `en`: language tag chosen for the app (API 33+; older Androids follow the phone). */
internal fun appLanguageTag(context: Context): String {
    if (Build.VERSION.SDK_INT < 33) return "system"
    val locales = context.getSystemService(LocaleManager::class.java).applicationLocales
    if (locales.isEmpty) return "system"
    return if (locales[0].language == "en") "en" else "it"
}

internal fun appLanguageLabel(context: Context): String = context.getString(
    when (appLanguageTag(context)) {
        "it" -> R.string.set_lang_it
        "en" -> R.string.set_lang_en
        else -> R.string.set_lang_system
    },
)

@HiltViewModel
class LanguageViewModel @Inject constructor(store: PairedPetStore, repository: PetRepository) : PetViewModel(store, repository) {
    private val _display = MutableStateFlow<DisplayLanguage?>(null)
    val display: StateFlow<DisplayLanguage?> = _display

    fun setDisplay(lang: DisplayLanguage) {
        _display.value = lang
        op<Unit>(key = "lang", onFailure = { e ->
            _display.value = null
            message(io.github.fpellizz.f1d0.ui.common.errorText(e, petName))
        }) { id -> repository.updateConfig(id, ConfigUpdate(displayLanguage = lang)) }
    }
}

/** Language of the app (system / IT / EN, API 33+) and of the board display. */
@Composable
fun LanguageScreen(onBack: () -> Unit) {
    val vm: LanguageViewModel = hiltViewModel()
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val override by vm.display.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val reachable = state?.reachability != Reachability.UNREACHABLE
    val cfg = state?.status?.config
    var appTag by remember { mutableStateOf(appLanguageTag(context)) }

    F1d0Screen(
        title = stringResource(R.string.title_language), onBack = onBack, messages = vm.messages,
        banner = if (!reachable) ({ Banner(stringResource(R.string.err_unreachable, cfg?.name ?: pet?.name ?: "F1d0")) }) else null,
    ) {
        SectionCard(title = stringResource(R.string.set_lang_app)) {
            if (Build.VERSION.SDK_INT >= 33) {
                Segmented(
                    options = listOf("system" to stringResource(R.string.set_lang_system), "it" to stringResource(R.string.set_lang_it), "en" to stringResource(R.string.set_lang_en)),
                    selected = appTag,
                    onSelect = { tag ->
                        appTag = tag
                        context.getSystemService(LocaleManager::class.java).applicationLocales =
                            if (tag == "system") LocaleList.getEmptyLocaleList() else LocaleList.forLanguageTags(tag)
                    },
                )
            } else {
                Segmented(options = listOf("system" to stringResource(R.string.set_lang_system)), selected = "system", onSelect = {})
                Note(stringResource(R.string.set_lang_old_note))
            }
        }
        SectionCard(title = stringResource(R.string.set_lang_display)) {
            val current = override ?: cfg?.displayLanguage ?: DisplayLanguage.IT
            Segmented(
                options = listOf(DisplayLanguage.IT to stringResource(R.string.set_lang_it), DisplayLanguage.EN to stringResource(R.string.set_lang_en)),
                selected = current, onSelect = { if (reachable) vm.setDisplay(it) },
            )
            Note(stringResource(R.string.set_lang_display_note))
        }
    }
}
