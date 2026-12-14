package io.github.fpellizz.f1d0.ui.onboarding

import android.Manifest
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.ViewModel
import androidx.lifecycle.compose.LifecycleResumeEffect
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.NotificationForwarding
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.components.StepDots
import io.github.fpellizz.f1d0.ui.theme.F1d0Shapes
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import javax.inject.Inject

@HiltViewModel
class PermissionsViewModel @Inject constructor(private val forwarding: NotificationForwarding) : ViewModel() {
    fun hasListenerAccess(): Boolean = forwarding.hasListenerAccess()
    fun accessSettingsIntent(): Intent = forwarding.accessSettingsIntent()
}

private fun Context.granted(permission: String) =
    ContextCompat.checkSelfPermission(this, permission) == PackageManager.PERMISSION_GRANTED

private fun Context.start(intent: Intent) {
    runCatching { startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
}

@Composable
fun PermissionsScreen(onBack: () -> Unit, onNext: () -> Unit, vm: PermissionsViewModel = hiltViewModel()) {
    val context = LocalContext.current
    var nearby by remember { mutableStateOf(context.granted(Manifest.permission.BLUETOOTH_CONNECT)) }
    var access by remember { mutableStateOf(vm.hasListenerAccess()) }
    // true once the user was sent to the notification access page: if it is still off on return
    // the likely cause is "restricted settings" of a sideloaded APK
    var visitedAccessPage by rememberSaveable { mutableStateOf(false) }

    // permissions granted from the system settings while the app was in the background
    LifecycleResumeEffect(Unit) {
        nearby = context.granted(Manifest.permission.BLUETOOTH_CONNECT)
        access = vm.hasListenerAccess()
        onPauseOrDispose {}
    }

    val openAccessPage = {
        visitedAccessPage = true
        context.start(vm.accessSettingsIntent())
    }
    val nearbyLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { nearby = it }
    // POST_NOTIFICATIONS (API 33+) first, then the access page whatever the answer
    val postLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { openAccessPage() }

    PermissionsContent(
        nearby = nearby,
        access = access,
        showRestrictedHelp = visitedAccessPage && !access,
        onBack = onBack,
        onNext = onNext,
        onAllowNearby = { nearbyLauncher.launch(Manifest.permission.BLUETOOTH_CONNECT) },
        onAllowAccess = {
            if (Build.VERSION.SDK_INT >= 33 && !context.granted(Manifest.permission.POST_NOTIFICATIONS)) {
                postLauncher.launch(Manifest.permission.POST_NOTIFICATIONS)
            } else {
                openAccessPage()
            }
        },
        onOpenAppInfo = {
            context.start(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", context.packageName, null)))
        },
    )
}

@Composable
internal fun PermissionsContent(
    nearby: Boolean,
    access: Boolean,
    showRestrictedHelp: Boolean,
    onBack: () -> Unit,
    onNext: () -> Unit,
    onAllowNearby: () -> Unit,
    onAllowAccess: () -> Unit,
    onOpenAppInfo: () -> Unit,
) {
    F1d0Screen(title = null, onBack = onBack) {
        StepDots(total = 4, current = 4)
        ObTitle(stringResource(R.string.ob_perms_title))
        ObText(stringResource(R.string.ob_perms_text))
        PermissionCard(
            F1d0Icons.Bluetooth, stringResource(R.string.ob_perm_nearby), stringResource(R.string.ob_perm_nearby_why),
            granted = nearby, onAllow = onAllowNearby,
        )
        PermissionCard(
            F1d0Icons.Bell, stringResource(R.string.ob_perm_notif), stringResource(R.string.ob_perm_notif_why),
            granted = access, onAllow = onAllowAccess,
        )
        if (showRestrictedHelp) {
            SectionCard(title = stringResource(R.string.ob_restricted_title), icon = F1d0Icons.Lock) {
                Note(stringResource(R.string.ob_restricted_text))
                PillButton(stringResource(R.string.ob_restricted_open), onOpenAppInfo, Modifier.padding(top = 12.dp).fillMaxWidth())
            }
        }
        PillButton(stringResource(R.string.ob_perm_next), onNext, Modifier.fillMaxWidth(), style = PillStyle.SOFT, minHeight = 54.dp)
    }
}

/** `.perm`: icon, bold title, why, then "Consenti" (primary) or a green "Consentito". */
@Composable
private fun PermissionCard(icon: ImageVector, title: String, why: String, granted: Boolean, onAllow: () -> Unit) {
    val c = F1d0Theme.colors
    Row(
        Modifier.fillMaxWidth().clip(F1d0Shapes.Card).background(c.surface).padding(16.dp),
        horizontalArrangement = Arrangement.spacedBy(14.dp),
        verticalAlignment = Alignment.Top,
    ) {
        Icon(icon, null, Modifier.padding(top = 2.dp).size(28.dp), tint = c.pet.petDeep)
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.titleMedium, color = c.ink)
            Text(why, style = MaterialTheme.typography.bodySmall.copy(lineHeight = 19.sp), color = c.ink2, modifier = Modifier.padding(top = 2.dp, bottom = 10.dp))
            if (granted) {
                Row(
                    Modifier.heightIn(min = 44.dp).semantics(mergeDescendants = true) {},
                    verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Icon(F1d0Icons.Check, null, Modifier.size(20.dp), tint = c.energy)
                    Text(stringResource(R.string.ob_perm_allowed), style = MaterialTheme.typography.labelLarge, color = c.energy)
                }
            } else {
                PillButton(stringResource(R.string.ob_perm_allow), onAllow, style = PillStyle.PRIMARY, minHeight = 48.dp)
            }
        }
    }
}

@Preview(showBackground = true, heightDp = 780)
@Composable
private fun PermissionsPreview() = F1d0Theme { PermissionsContent(nearby = true, access = false, showRestrictedHelp = true, {}, {}, {}, {}, {}) }
