package io.github.fpellizz.f1d0.ui.onboarding

import android.Manifest
import android.content.pm.PackageManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.IntentSenderRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairingFailure
import io.github.fpellizz.f1d0.core.PairingStep
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.LifeStage
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.PetProbe
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.components.CushionHero
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.components.breathing
import io.github.fpellizz.f1d0.ui.components.rememberReducedMotion
import io.github.fpellizz.f1d0.ui.components.rememberSquishState
import io.github.fpellizz.f1d0.ui.components.squish
import io.github.fpellizz.f1d0.ui.theme.F1d0TextStyles
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

private const val DEFAULT_PET_COLOR = 0xB15CFF

@Composable
fun FoundScreen(
    address: String,
    pairingUri: String?,
    onBack: () -> Unit,
    onPaired: () -> Unit,
    vm: FoundViewModel = hiltViewModel(),
) {
    val context = LocalContext.current
    LaunchedEffect(address, pairingUri) { vm.load(address, pairingUri) }
    val probe by vm.probe.collectAsStateWithLifecycle()
    val step by vm.step.collectAsStateWithLifecycle()
    val currentOnPaired by rememberUpdatedState(onPaired)
    LaunchedEffect(vm) { vm.paired.collect { currentOnPaired() } }

    // system "connect to F1d0?" companion dialog; pairing goes on by itself after the answer
    val companion = rememberLauncherForActivityResult(ActivityResultContracts.StartIntentSenderForResult()) {}
    LaunchedEffect(step) {
        (step as? PairingStep.ApproveCompanion)?.let { companion.launch(IntentSenderRequest.Builder(it.intentSender).build()) }
    }
    // BLUETOOTH_CONNECT is needed to pair; ask it now (the Permissions step comes later)
    val btLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { vm.pair() }
    val startPairing = {
        val has = ContextCompat.checkSelfPermission(context, Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED
        if (has) vm.pair() else btLauncher.launch(Manifest.permission.BLUETOOTH_CONNECT)
    }

    FoundContent(probe, step, onBack, startPairing, vm::probe, vm::confirmCode)
}

@Composable
internal fun FoundContent(
    probe: FoundProbe,
    step: PairingStep?,
    onBack: () -> Unit,
    onPair: () -> Unit,
    onRetryProbe: () -> Unit,
    onConfirmCode: (Boolean) -> Unit,
) {
    val pet = (probe as? FoundProbe.Ready)?.probe
    // the screen takes the colour of the pet it found
    F1d0Theme(petColor = pet?.color ?: DEFAULT_PET_COLOR) {
        F1d0Screen(title = null, onBack = onBack) {
            StepDotsRow()
            when (probe) {
                FoundProbe.Loading -> LoadingBlock(stringResource(R.string.ob_found_loading))
                FoundProbe.Failed -> {
                    ObTitle(stringResource(R.string.ob_found_error))
                    PillButton(stringResource(R.string.ob_pair_retry), onRetryProbe, Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, icon = F1d0Icons.Refresh, minHeight = 54.dp)
                }
                is FoundProbe.Ready -> ReadyBlock(pet, step, onPair, onConfirmCode)
            }
        }
    }
}

@Composable
private fun StepDotsRow() = io.github.fpellizz.f1d0.ui.components.StepDots(total = 4, current = 3)

@Composable
private fun LoadingBlock(text: String) {
    Row(
        Modifier.fillMaxWidth().padding(vertical = 40.dp).semantics { liveRegion = LiveRegionMode.Polite },
        horizontalArrangement = Arrangement.spacedBy(14.dp, Alignment.CenterHorizontally),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        CircularProgressIndicator(Modifier.size(26.dp), color = F1d0Theme.colors.pet.petDeep, strokeWidth = 3.dp)
        Text(text, style = MaterialTheme.typography.bodyLarge, color = F1d0Theme.colors.ink2)
    }
}

@Composable
private fun ReadyBlock(pet: PetProbe?, step: PairingStep?, onPair: () -> Unit, onConfirmCode: (Boolean) -> Unit) {
    val name = pet?.name ?: stringResource(R.string.ob_done_default_name)
    val animal = pet?.animal ?: Animal.CAT

    val squish = rememberSquishState()
    LaunchedEffect(Unit) { squish.play() }
    val portraitDesc = stringResource(R.string.ob_portrait_desc, name, stringResource(animal.labelRes(PetSex.UNSET)), stringResource(Mood.SURPRISED.labelRes(PetSex.UNSET)))
    CushionHero(Modifier.fillMaxWidth()) {
        PetPortrait(animal, Mood.SURPRISED, Modifier.size(200.dp).squish(squish), contentDescription = portraitDesc)
        if (pet != null) {
            Text(pet.name, style = F1d0TextStyles.PetName, color = F1d0Theme.colors.ink, textAlign = TextAlign.Center)
            val context = LocalContext.current
            Text(
                stringResource(
                    R.string.ob_found_sub,
                    stringResource(pet.animal.labelRes(PetSex.UNSET)).replaceFirstChar { it.uppercase() },
                    stringResource(pet.stage.labelRes(PetSex.UNSET)),
                    Format.days(context, pet.ageDays),
                ),
                style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2, textAlign = TextAlign.Center,
            )
        }
    }

    Column(Modifier.fillMaxWidth().semantics { liveRegion = LiveRegionMode.Polite }, verticalArrangement = Arrangement.spacedBy(10.dp)) {
        when (step) {
            null -> {
                ObTitle(stringResource(R.string.ob_found_title, name))
                ObText(stringResource(R.string.ob_found_text, name))
                PillButton(stringResource(R.string.ob_found_pair, name), onPair, Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, minHeight = 54.dp)
            }
            is PairingStep.Connecting, is PairingStep.ApproveCompanion -> LoadingBlock(stringResource(R.string.ob_pair_connecting, name))
            is PairingStep.Authorizing -> LoadingBlock(stringResource(R.string.ob_pair_authorizing))
            is PairingStep.ConfirmCode -> ConfirmBlock(step.code, onConfirmCode)
            is PairingStep.WaitingBoardButton -> WaitingBlock(name)
            is PairingStep.Done -> LoadingBlock(stringResource(R.string.ob_pair_authorizing))
            is PairingStep.Failed -> {
                ObTitle(stringResource(failureText(step.reason)))
                PillButton(stringResource(R.string.ob_pair_retry), onPair, Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, icon = F1d0Icons.Refresh, minHeight = 54.dp)
            }
        }
    }
}

private fun failureText(reason: PairingFailure): Int = when (reason) {
    PairingFailure.INVALID_QR -> R.string.ob_fail_invalid_qr
    PairingFailure.BLUETOOTH_OFF -> R.string.ob_fail_bt_off
    PairingFailure.PERMISSION_DENIED -> R.string.ob_fail_permission
    PairingFailure.NOT_FOUND -> R.string.ob_fail_not_found
    PairingFailure.BOND_FAILED -> R.string.ob_fail_bond
    PairingFailure.SECRET_REJECTED -> R.string.ob_fail_secret
    PairingFailure.TIMEOUT -> R.string.ob_fail_timeout
    PairingFailure.CANCELLED -> R.string.ob_fail_cancelled
    PairingFailure.BUSY -> R.string.ob_fail_busy
    PairingFailure.UNKNOWN -> R.string.ob_fail_unknown
}

@Composable
private fun ConfirmBlock(code: String, onConfirm: (Boolean) -> Unit) {
    val c = F1d0Theme.colors
    val spoken = code.toList().joinToString(" ")
    ObTitle(stringResource(R.string.ob_pair_code_title))
    SectionCard {
        Text(
            code,
            style = MaterialTheme.typography.displayMedium.copy(fontSize = 44.sp, fontWeight = FontWeight.Black, letterSpacing = 6.sp),
            color = c.pet.petDeep, textAlign = TextAlign.Center,
            modifier = Modifier.fillMaxWidth().semantics { contentDescription = spoken },
        )
    }
    ObText(stringResource(R.string.ob_pair_code_text))
    PillButton(stringResource(R.string.ob_pair_code_ok), { onConfirm(true) }, Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, icon = F1d0Icons.Check, minHeight = 54.dp)
    PillButton(stringResource(R.string.ob_pair_code_no), { onConfirm(false) }, Modifier.fillMaxWidth(), style = PillStyle.GHOST)
}

@Composable
private fun WaitingBlock(name: String) {
    val c = F1d0Theme.colors
    val reduced = rememberReducedMotion()
    val pulse = if (reduced) {
        0f
    } else {
        val t = rememberInfiniteTransition(label = "wait")
        val p by t.animateFloat(0f, 1f, infiniteRepeatable(tween(1400), RepeatMode.Restart), label = "waitP")
        p
    }
    ObTitle(stringResource(R.string.ob_pair_waiting, name))
    Box(Modifier.fillMaxWidth().padding(vertical = 14.dp), contentAlignment = Alignment.Center) {
        Box(
            Modifier.size(96.dp)
                .graphicsLayer { val s = 1f + .9f * pulse; scaleX = s; scaleY = s; alpha = if (reduced) .25f else .5f * (1f - pulse) }
                .clip(CircleShape).background(c.pet.pet),
        )
        Box(Modifier.size(84.dp).breathing().clip(CircleShape).background(c.pet.petDeep), contentAlignment = Alignment.Center) {
            Icon(F1d0Icons.Bluetooth, null, Modifier.size(40.dp), tint = c.pet.onPetDeep)
        }
    }
    ObText(stringResource(R.string.ob_pair_waiting_text))
}

private val PREVIEW_PROBE = PetProbe(
    id = PetId("1a2b3c4d"), name = "Luna", animal = Animal.CAT, color = 0xB15CFF, host = "luna", ip = null,
    ageDays = 12, stage = LifeStage.YOUNG, firmwareVersion = "0.18.0",
)

@Preview(showBackground = true, heightDp = 780)
@Composable
private fun FoundPreview() = F1d0Theme { FoundContent(FoundProbe.Ready(PREVIEW_PROBE), null, {}, {}, {}, {}) }

@Preview(showBackground = true, heightDp = 780)
@Composable
private fun FoundCodePreview() = F1d0Theme { FoundContent(FoundProbe.Ready(PREVIEW_PROBE), PairingStep.ConfirmCode("123456"), {}, {}, {}, {}) }

@Preview(showBackground = true, heightDp = 780)
@Composable
private fun FoundWaitingPreview() = F1d0Theme { FoundContent(FoundProbe.Ready(PREVIEW_PROBE), PairingStep.WaitingBoardButton, {}, {}, {}, {}) }
