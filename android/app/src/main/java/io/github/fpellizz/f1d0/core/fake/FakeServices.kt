package io.github.fpellizz.f1d0.core.fake

import android.content.Intent
import android.provider.Settings
import io.github.fpellizz.f1d0.core.AppUpdater
import io.github.fpellizz.f1d0.core.ForwardSettings
import io.github.fpellizz.f1d0.core.NotificationForwarding
import io.github.fpellizz.f1d0.core.PairingFailure
import io.github.fpellizz.f1d0.core.PairingManager
import io.github.fpellizz.f1d0.core.PairingStep
import io.github.fpellizz.f1d0.core.UpdateState
import io.github.fpellizz.f1d0.core.model.NotifyType
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.pairing.QrPayload
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.update

/** Fake [AppUpdater]: always finds `9.9.9`, simulates the download. */
class FakeAppUpdater : AppUpdater {
    private val _state = MutableStateFlow<UpdateState>(UpdateState.Idle)
    override val state: StateFlow<UpdateState> = _state.asStateFlow()

    override suspend fun check() {
        _state.value = UpdateState.Checking
        delay(800)
        _state.value = UpdateState.Available("9.9.9", "- Demo release notes", 8_400_000)
    }

    override suspend fun downloadAndInstall() {
        for (i in 0..20) {
            _state.value = UpdateState.Downloading(i / 20f)
            delay(100)
        }
        _state.value = UpdateState.ReadyToInstall
    }

    override fun installPermissionIntent(): Intent = Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES)
}

/** Fake [PairingManager]: walks through every step and succeeds with the QR pet id. */
class FakePairingManager : PairingManager {
    private val confirmed = MutableStateFlow<Boolean?>(null)

    override fun pair(payload: QrPayload): Flow<PairingStep> = flow {
        confirmed.value = null
        val id = when (payload) {
            is QrPayload.AppPairing -> PetId(payload.petId)
            is QrPayload.WebPage -> PetId.ofHost(payload.host)
            is QrPayload.SetupWifi -> {
                emit(PairingStep.Failed(PairingFailure.INVALID_QR)); return@flow
            }
        }
        emit(PairingStep.Connecting)
        delay(1200)
        if (payload is QrPayload.AppPairing) {
            emit(PairingStep.ConfirmCode("123456"))
            while (confirmed.value == null) delay(100)
            if (confirmed.value == false) {
                emit(PairingStep.Failed(PairingFailure.CANCELLED)); return@flow
            }
            emit(PairingStep.WaitingBoardButton)
            delay(1500)
        }
        emit(PairingStep.Done(id))
    }

    override fun confirmCode(accepted: Boolean) {
        confirmed.value = accepted
    }

    override fun cancel() {
        confirmed.value = false
    }
}

/** Fake [NotificationForwarding]: in-memory settings, access always granted. */
class FakeNotificationForwarding : NotificationForwarding {
    private val _settings = MutableStateFlow(ForwardSettings(enabled = true))
    override val settings: Flow<ForwardSettings> = _settings

    override suspend fun update(transform: (ForwardSettings) -> ForwardSettings) = _settings.update(transform)

    override fun hasListenerAccess(): Boolean = true

    override fun accessSettingsIntent(): Intent = Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)

    override suspend fun sendTest(type: NotifyType): Result<Unit> {
        delay(300)
        return Result.success(Unit)
    }
}
