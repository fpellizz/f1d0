package io.github.fpellizz.f1d0.ui.onboarding

import android.content.Intent
import android.net.Uri
import android.provider.Settings
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PetSex
import io.github.fpellizz.f1d0.ui.common.labelRes
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Lead
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.components.breathing
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlin.math.min

// Onboarding (ux.md §3.1): Welcome → Scan QR (or address) → Found → [Setup Wi-Fi] → Permissions → Done.
// One file per screen: ScanQr.kt, ManualAddress.kt, Found.kt, Permissions.kt; here Welcome, SetupWifi, Done.

// ---------------------------------------------------------------- 1. Welcome

/** Parade of the mockup: animal, x, y (dp, top-left of a 120 dp image), scale. */
private val PARADE = listOf(
    Triple(Animal.CAT, 90 to 40, 1.3f),
    Triple(Animal.DOG, 0 to 130, 1f),
    Triple(Animal.BUNNY, 180 to 130, 1f),
    Triple(Animal.HAMSTER, 30 to 10, .7f),
    Triple(Animal.PENGUIN, 200 to 20, .8f),
    Triple(Animal.PANDA, 100 to 180, .9f),
)

@Composable
fun WelcomeScreen(onStart: () -> Unit) {
    ObFullScreen(
        stepCurrent = 1,
        art = {
            val desc = stringResource(R.string.ob_welcome_art)
            BoxWithConstraints(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                // the 300 dp parade shrinks on short screens instead of overflowing
                val s = min(1f, maxHeight.value / 300f)
                Box(
                    Modifier.size(300.dp).graphicsLayer { scaleX = s; scaleY = s }
                        .semantics { contentDescription = desc },
                ) {
                    PARADE.forEach { (animal, pos, scale) ->
                        PetPortrait(
                            animal, Mood.IDLE,
                            Modifier.offset(pos.first.dp, pos.second.dp).size(120.dp).graphicsLayer { scaleX = scale; scaleY = scale }
                                .clearAndSetSemantics {},
                        )
                    }
                }
            }
        },
        bottom = {
            ObTitle(stringResource(R.string.ob_welcome_title))
            ObText(stringResource(R.string.ob_welcome_text))
            Spacer(Modifier.height(6.dp))
            PillButton(stringResource(R.string.ob_welcome_start), onStart, Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, minHeight = 54.dp)
        },
    )
}

// ---------------------------------------------------------------- 5. Setup Wi-Fi (placeholder)

/**
 * The contract has no provisioning API yet (WifiNetworkSpecifier + /api/scan + joinWifi on the
 * setup AP): this screen explains the manual path that works today (ux.md §3.1 case 2).
 */
@Composable
@Suppress("UNUSED_PARAMETER")
fun SetupWifiScreen(setupSsid: String, onBack: () -> Unit, onJoined: () -> Unit) {
    val context = LocalContext.current
    F1d0Screen(title = null, onBack = onBack) {
        ObTitle(stringResource(R.string.ob_wifi_title))
        Lead(stringResource(R.string.ob_wifi_lead, setupSsid))
        SectionCard(title = null) {
            Text(stringResource(R.string.ob_wifi_soon), style = MaterialTheme.typography.bodyMedium, color = io.github.fpellizz.f1d0.ui.theme.F1d0Theme.colors.ink2)
            Spacer(Modifier.height(12.dp))
            Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                NumberedStep(1, stringResource(R.string.ob_wifi_step1, setupSsid))
                NumberedStep(2, stringResource(R.string.ob_wifi_step2))
                NumberedStep(3, stringResource(R.string.ob_wifi_step3))
            }
        }
        PillButton(
            stringResource(R.string.ob_wifi_open_settings),
            { runCatching { context.startActivity(Intent(Settings.ACTION_WIFI_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) } },
            Modifier.fillMaxWidth(),
        )
        PillButton(
            stringResource(R.string.ob_wifi_open_page),
            { runCatching { context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("http://192.168.4.1")).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) } },
            Modifier.fillMaxWidth(),
        )
        PillButton(stringResource(R.string.ob_wifi_done), onBack, Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, minHeight = 54.dp)
    }
}

@Composable
private fun NumberedStep(n: Int, text: String) {
    val c = F1d0Theme.colors
    Row(horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.Top) {
        Box(Modifier.size(28.dp).clip(CircleShape).background(c.pet.petSoft), contentAlignment = Alignment.Center) {
            Text("$n", style = MaterialTheme.typography.labelLarge, color = c.pet.petDeep)
        }
        Text(text, style = MaterialTheme.typography.bodyMedium, color = c.ink, modifier = Modifier.weight(1f).padding(top = 3.dp))
    }
}

// ---------------------------------------------------------------- 7. Done

@Composable
fun DoneScreen(onFinish: () -> Unit, vm: DoneViewModel = hiltViewModel()) {
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val config = state?.status?.config
    val name = config?.name ?: pet?.name
    val animal = config?.animal ?: pet?.animal ?: Animal.CAT
    val sex = config?.sex ?: PetSex.UNSET
    DoneContent(name, animal, sex, onFinish)
}

@Composable
internal fun DoneContent(name: String?, animal: Animal, sex: PetSex, onFinish: () -> Unit) {
    val shown = name ?: stringResource(R.string.ob_done_default_name)
    val desc = stringResource(R.string.ob_portrait_desc, shown, stringResource(animal.labelRes(sex)), stringResource(Mood.LOVE.labelRes(sex)))
    ObFullScreen(
        stepCurrent = null,
        art = {
            PetPortrait(animal, Mood.LOVE, Modifier.size(240.dp).breathing(), contentDescription = desc)
        },
        bottom = {
            ObTitle(stringResource(R.string.ob_done_title, shown))
            ObText(stringResource(R.string.ob_done_text))
            Spacer(Modifier.height(6.dp))
            PillButton(stringResource(R.string.ob_done_go, shown), onFinish, Modifier.fillMaxWidth(), style = PillStyle.PRIMARY, minHeight = 54.dp)
        },
    )
}

@Preview(showBackground = true, heightDp = 780)
@Composable
private fun WelcomePreview() = F1d0Theme { WelcomeScreen {} }

@Preview(showBackground = true, heightDp = 780)
@Composable
private fun DonePreview() = F1d0Theme { DoneContent("Luna", Animal.CAT, PetSex.FEMALE) {} }

@Preview(showBackground = true, heightDp = 780)
@Composable
private fun SetupWifiPreview() = F1d0Theme { SetupWifiScreen("F1d0-AB12", {}, {}) }
