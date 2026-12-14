package io.github.fpellizz.f1d0.ui.common

import androidx.annotation.PluralsRes
import androidx.annotation.StringRes
import androidx.compose.runtime.Composable
import androidx.compose.ui.platform.LocalContext
import android.content.Context
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.model.F1d0Error

/** Text produced by a ViewModel, resolved in the UI (keeps VMs free of Context). */
sealed interface UiText {
    data class Res(@param:StringRes val id: Int, val args: List<Any> = emptyList()) : UiText
    data class Plural(@param:PluralsRes val id: Int, val count: Int, val args: List<Any> = listOf(count)) : UiText
    data class Raw(val text: String) : UiText

    /** Italian text coming from the firmware: translated when the app runs in English. */
    data class Firmware(val text: String) : UiText

    fun resolve(context: Context): String = when (this) {
        is Res -> context.getString(id, *args.map { if (it is UiText) it.resolve(context) else it }.toTypedArray())
        is Plural -> context.resources.getQuantityString(id, count, *args.toTypedArray())
        is Raw -> text
        is Firmware -> FirmwareText.translate(text, FirmwareText.isEnglish(context))
    }

    companion object {
        fun of(@StringRes id: Int, vararg args: Any): UiText = Res(id, args.toList())
    }
}

@Composable
fun UiText.asString(): String = resolve(LocalContext.current)

/**
 * Friendly message for a failure (ux.md §4): "Luna non risponde", "Sta dormendo", firmware
 * texts translated when the app is in English ([FirmwareText]).
 */
fun errorText(error: Throwable, petName: String?): UiText {
    val name = petName ?: "F1d0"
    return when (error) {
        is F1d0Error.Unreachable -> UiText.of(R.string.err_unreachable, name)
        is F1d0Error.Asleep -> UiText.of(R.string.err_asleep, name)
        is F1d0Error.Busy -> UiText.of(R.string.err_busy, name)
        is F1d0Error.Unsupported -> UiText.of(R.string.err_unsupported, name)
        is F1d0Error.NotAuthorized -> UiText.of(R.string.err_not_authorized, name)
        is F1d0Error.InvalidInput -> when (error.field) {
            "name" -> UiText.of(R.string.err_name_ascii)
            else -> UiText.of(R.string.err_invalid, error.field)
        }
        is F1d0Error.Rejected -> FirmwareText.error(error.boardMessage)
        is F1d0Error.UnknownPet -> UiText.of(R.string.err_unknown_pet)
        else -> UiText.of(R.string.err_generic, error.message ?: error.javaClass.simpleName)
    }
}
