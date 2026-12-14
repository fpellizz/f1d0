package io.github.fpellizz.f1d0.ui.onboarding

import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.ViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.F1d0TextField
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.Lead
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import javax.inject.Inject

@HiltViewModel
class ManualAddressViewModel @Inject constructor(private val repository: PetRepository) : ViewModel() {
    private val _address = MutableStateFlow("")
    val address: StateFlow<String> = _address.asStateFlow()
    private val _busy = MutableStateFlow(false)
    val busy: StateFlow<Boolean> = _busy.asStateFlow()
    private val _notFound = MutableStateFlow(false)
    val notFound: StateFlow<Boolean> = _notFound.asStateFlow()

    fun onAddressChange(text: String) {
        _address.value = text
        _notFound.value = false
    }

    fun search(onFound: (String) -> Unit) {
        val target = normalize(_address.value)
        if (target.isEmpty() || _busy.value) return
        viewModelScope.launch {
            _busy.value = true
            repository.probe(target)
                .onSuccess { onFound(target) }
                .onFailure { _notFound.value = true }
            _busy.value = false
        }
    }

    /** `http://Luna.local/` → `luna.local`. */
    private fun normalize(raw: String): String =
        raw.trim().removePrefix("http://").removePrefix("https://").substringBefore('/').trim().lowercase()
}

@Composable
fun ManualAddressScreen(onBack: () -> Unit, onFound: (address: String) -> Unit, vm: ManualAddressViewModel = hiltViewModel()) {
    val address by vm.address.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val notFound by vm.notFound.collectAsStateWithLifecycle()
    val search = { vm.search(onFound) }
    F1d0Screen(title = null, onBack = onBack) {
        ObTitle(stringResource(R.string.ob_manual_title))
        Lead(stringResource(R.string.ob_manual_lead))
        F1d0TextField(
            label = stringResource(R.string.ob_manual_label),
            value = address,
            onValueChange = vm::onAddressChange,
            placeholder = stringResource(R.string.ob_manual_hint),
            supporting = stringResource(if (notFound) R.string.ob_manual_notfound else R.string.ob_manual_help),
            isError = notFound,
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, imeAction = ImeAction.Search),
            keyboardActions = KeyboardActions(onSearch = { search() }),
            enabled = !busy,
        )
        PillButton(
            stringResource(R.string.ob_manual_search), search, Modifier.fillMaxWidth(),
            style = PillStyle.PRIMARY, icon = F1d0Icons.Search, enabled = address.isNotBlank(), busy = busy, minHeight = 54.dp,
        )
    }
}
