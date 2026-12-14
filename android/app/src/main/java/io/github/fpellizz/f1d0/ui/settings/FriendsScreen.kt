package io.github.fpellizz.f1d0.ui.settings

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.sizeIn
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import io.github.fpellizz.f1d0.R
import io.github.fpellizz.f1d0.core.PairedPetStore
import io.github.fpellizz.f1d0.core.PetRepository
import io.github.fpellizz.f1d0.core.model.Animal
import io.github.fpellizz.f1d0.core.model.Friend
import io.github.fpellizz.f1d0.core.model.FriendId
import io.github.fpellizz.f1d0.core.model.FriendSide
import io.github.fpellizz.f1d0.core.model.FriendsInfo
import io.github.fpellizz.f1d0.core.model.Mood
import io.github.fpellizz.f1d0.core.model.PairedPet
import io.github.fpellizz.f1d0.core.model.PetId
import io.github.fpellizz.f1d0.core.model.Reachability
import io.github.fpellizz.f1d0.ui.common.Format
import io.github.fpellizz.f1d0.ui.common.PetViewModel
import io.github.fpellizz.f1d0.ui.common.UiText
import io.github.fpellizz.f1d0.ui.common.errorText
import io.github.fpellizz.f1d0.ui.components.Banner
import io.github.fpellizz.f1d0.ui.components.EmptyState
import io.github.fpellizz.f1d0.ui.components.F1d0Icons
import io.github.fpellizz.f1d0.ui.components.F1d0Screen
import io.github.fpellizz.f1d0.ui.components.Note
import io.github.fpellizz.f1d0.ui.components.PetAvatar
import io.github.fpellizz.f1d0.ui.components.PetPortrait
import io.github.fpellizz.f1d0.ui.components.PillButton
import io.github.fpellizz.f1d0.ui.components.PillStyle
import io.github.fpellizz.f1d0.ui.components.SectionCard
import io.github.fpellizz.f1d0.ui.components.desaturate
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import javax.inject.Inject

@HiltViewModel
class FriendsViewModel @Inject constructor(store: PairedPetStore, repository: PetRepository) : PetViewModel(store, repository) {
    private val _friends = MutableStateFlow<FriendsInfo?>(null)
    val friends: StateFlow<FriendsInfo?> = _friends

    val pairedPets: StateFlow<List<PairedPet>> = store.pets.stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), emptyList())

    init {
        viewModelScope.launch { pet.map { it?.id }.filterNotNull().distinctUntilChanged().collect { load(it) } }
    }

    override suspend fun onRefresh(id: PetId) = load(id)

    private suspend fun load(id: PetId) {
        repository.friends(id).onSuccess { _friends.value = it }.onFailure { message(errorText(it, petName)) }
    }

    fun reload() {
        val id = petId ?: return
        viewModelScope.launch { load(id) }
    }

    fun introduce(f: Friend) = op<Unit>(key = "add:${f.id}", ok = UiText.of(R.string.set_friend_added, f.name), onSuccess = { reload() }) { id ->
        repository.addFriend(id, f.id)
    }

    fun forget(f: Friend) = op<Unit>(key = "del:${f.id}", ok = UiText.of(R.string.set_friend_removed, f.name), onSuccess = { reload() }) { id ->
        repository.removeFriend(id, f.id)
    }

    fun throwBall(f: Friend) = op<Unit>(key = "ball:${f.id}", ok = UiText.of(R.string.set_friend_ball_sent, f.name)) { id ->
        repository.throwBall(id, f.id)
    }

    fun setSide(f: Friend, side: FriendSide) {
        if (f.side == side) return
        updateLocal(f.id) { it.copy(side = side) }
        op<Unit>(key = "side:${f.id}", onFailure = { e ->
            updateLocal(f.id) { it.copy(side = f.side) }
            message(errorText(e, petName))
        }) { id -> repository.setFriendSide(id, f.id, side) }
    }

    private fun updateLocal(id: FriendId, change: (Friend) -> Friend) {
        _friends.value = _friends.value?.let { info -> info.copy(list = info.list.map { if (it.id == id) change(it) else it }) }
    }
}

/** Friends (ux.md §3.7): who is around, sides, ball, introduce / forget. */
@Composable
fun FriendsScreen(onBack: () -> Unit) {
    val vm: FriendsViewModel = hiltViewModel()
    val pet by vm.pet.collectAsStateWithLifecycle()
    val state by vm.petState.collectAsStateWithLifecycle()
    val info by vm.friends.collectAsStateWithLifecycle()
    val paired by vm.pairedPets.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()
    val refreshing by vm.refreshing.collectAsStateWithLifecycle()
    val reachable = state?.reachability != Reachability.UNREACHABLE
    val cfg = state?.status?.config
    val name = cfg?.name ?: pet?.name ?: "F1d0"
    var forget by remember { mutableStateOf<Friend?>(null) }

    F1d0Screen(
        title = stringResource(R.string.title_friends), onBack = onBack, messages = vm.messages,
        refreshing = refreshing, onRefresh = vm::refresh,
        banner = if (!reachable) ({ Banner(stringResource(R.string.err_unreachable, name)) }) else null,
    ) {
        val list = info?.list.orEmpty()
        SectionCard(title = stringResource(R.string.title_friends), icon = F1d0Icons.Friends) {
            if (info != null && list.isEmpty()) {
                EmptyState(
                    stringResource(R.string.set_friends_empty),
                    art = { PetPortrait(cfg?.animal ?: pet?.animal ?: Animal.CAT, Mood.SAD, Modifier.size(120.dp).desaturate(true, .5f)) },
                    actionLabel = stringResource(R.string.set_friends_search_again), onAction = vm::reload,
                )
            } else {
                list.forEachIndexed { i, f ->
                    FriendRow(
                        f, paired, divider = i > 0, enabled = reachable, busy = busy,
                        onSide = { vm.setSide(f, it) }, onBall = { vm.throwBall(f) },
                        onForget = { forget = f }, onIntroduce = { vm.introduce(f) },
                    )
                }
            }
        }
        Note(stringResource(R.string.set_friends_note), Modifier.padding(horizontal = 4.dp))
        info?.let { i ->
            val count = i.list.count { it.isFriend }
            Note(stringResource(R.string.set_friends_count, count, i.maxFriends), Modifier.padding(horizontal = 4.dp))
            Note(stringResource(R.string.set_friends_code, i.ownId.hex), Modifier.padding(horizontal = 4.dp))
        }
        PillButton(stringResource(R.string.action_refresh), vm::reload, Modifier.fillMaxWidth(), style = PillStyle.SOFT, icon = F1d0Icons.Refresh, enabled = reachable)
    }

    forget?.let { f ->
        AlertDialog(
            onDismissRequest = { forget = null },
            containerColor = F1d0Theme.colors.surface,
            title = { Text(stringResource(R.string.set_friend_forget_q, f.name), style = MaterialTheme.typography.titleMedium, color = F1d0Theme.colors.ink) },
            text = { Text(stringResource(R.string.set_friend_forget_body), style = MaterialTheme.typography.bodyMedium, color = F1d0Theme.colors.ink2) },
            confirmButton = { PillButton(stringResource(R.string.set_wifi_forget), { vm.forget(f); forget = null }, style = PillStyle.DANGER) },
            dismissButton = { PillButton(stringResource(R.string.action_cancel), { forget = null }, style = PillStyle.GHOST) },
        )
    }
}

/**
 * `.friend` row. [compact] = only avatar and text (Settings preview); otherwise the actions
 * (side, ball, forget / introduce) go on a wrapping line under the text.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun FriendRow(
    friend: Friend,
    pairedPets: List<PairedPet>,
    divider: Boolean,
    modifier: Modifier = Modifier,
    compact: Boolean = false,
    enabled: Boolean = true,
    busy: Set<String> = emptySet(),
    onSide: (FriendSide) -> Unit = {},
    onBall: () -> Unit = {},
    onForget: () -> Unit = {},
    onIntroduce: () -> Unit = {},
) {
    val c = F1d0Theme.colors
    val context = LocalContext.current
    val mine = pairedPets.firstOrNull { it.id.value == friend.id.hex }
    val avatar = if (compact) 40.dp else 52.dp
    val state = when {
        !friend.isFriend -> stringResource(R.string.set_friend_new)
        friend.near -> stringResource(R.string.set_friend_near)
        else -> stringResource(R.string.set_friend_far)
    }
    Column(
        modifier.fillMaxWidth().padding(vertical = 10.dp)
            .then(if (divider) Modifier.topLine(c.line) else Modifier),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            PetAvatar(
                content = { PetPortrait(mine?.animal ?: Animal.PANDA, Mood.IDLE, Modifier.size(avatar).desaturate(!friend.near)) },
                ring = mine?.let { Color(0xFF000000.toInt() or it.color) },
                background = c.background, modifier = Modifier.size(avatar),
            )
            Column(Modifier.weight(1f)) {
                Text(friend.name, style = MaterialTheme.typography.titleSmall.copy(fontSize = 15.5.sp), color = c.ink)
                Text(
                    stringResource(R.string.set_friend_status, state, Format.ago(context, friend.seenSecondsAgo)),
                    style = MaterialTheme.typography.bodySmall, color = c.ink2,
                )
                if (mine != null) Text(stringResource(R.string.set_friend_yours), style = MaterialTheme.typography.bodySmall, color = c.pet.petDeep)
            }
        }
        if (!compact) {
            FlowRow(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (friend.isFriend) {
                    SideControl(friend.name, friend.side, enabled, onSide)
                    if (friend.near) PillButton(stringResource(R.string.set_friend_ball), onBall, style = PillStyle.PRIMARY, icon = F1d0Icons.Ball, enabled = enabled, busy = "ball:${friend.id}" in busy)
                    PillButton(stringResource(R.string.set_wifi_forget), onForget, style = PillStyle.DANGER, enabled = enabled, busy = "del:${friend.id}" in busy)
                } else {
                    PillButton(stringResource(R.string.set_friend_introduce), onIntroduce, style = PillStyle.PRIMARY, icon = F1d0Icons.Plus, enabled = enabled, busy = "add:${friend.id}" in busy)
                }
            }
        }
    }
}

private fun Modifier.topLine(color: Color): Modifier = drawBehind {
    drawLine(color, Offset(0f, 0f), Offset(size.width, 0f), 1.5.dp.toPx())
}

/** `.side`: two 44×40 buttons (left / right) in a rounded container, selected = pet-deep. */
@Composable
private fun SideControl(name: String, side: FriendSide?, enabled: Boolean, onSide: (FriendSide) -> Unit) {
    val c = F1d0Theme.colors
    Row(Modifier.sizeIn(minHeight = 48.dp).clip(RoundedCornerShape(16.dp)).background(c.background).padding(3.dp), verticalAlignment = Alignment.CenterVertically) {
        listOf(FriendSide.LEFT to F1d0Icons.Left, FriendSide.RIGHT to F1d0Icons.Right).forEach { (s, icon) ->
            val on = side == s
            val desc = stringResource(if (s == FriendSide.LEFT) R.string.set_side_left else R.string.set_side_right, name)
            Box(
                Modifier.size(44.dp, 40.dp).clip(RoundedCornerShape(13.dp))
                    .background(if (on) c.pet.petDeep else Color.Transparent)
                    .selectable(selected = on, enabled = enabled, role = Role.RadioButton, onClick = { onSide(s) })
                    .semantics { contentDescription = desc },
                contentAlignment = Alignment.Center,
            ) {
                Icon(icon, null, Modifier.size(20.dp), tint = if (on) Color.White else c.ink)
            }
        }
    }
}

@Preview(showBackground = true, backgroundColor = 0xFFFFF1F6)
@Composable
private fun FriendRowPreview() = F1d0Theme {
    SectionCard(Modifier.padding(16.dp)) {
        FriendRow(Friend(FriendId("1a2b3c4d"), "Figaro", true, true, -54, 2, FriendSide.RIGHT), emptyList(), divider = false)
        FriendRow(Friend(FriendId("9c0d1e2f"), "Briciola", false, true, -79, 12, null), emptyList(), divider = true)
    }
}
