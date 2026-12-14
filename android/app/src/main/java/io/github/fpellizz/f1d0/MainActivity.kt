package io.github.fpellizz.f1d0

import android.os.Bundle
import android.graphics.Color
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.hilt.lifecycle.viewmodel.compose.hiltViewModel
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.navigation.compose.rememberNavController
import dagger.hilt.android.AndroidEntryPoint
import io.github.fpellizz.f1d0.ui.AppViewModel
import io.github.fpellizz.f1d0.ui.navigation.F1d0NavHost
import io.github.fpellizz.f1d0.ui.theme.F1d0Theme

@AndroidEntryPoint
class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // the app has a light theme only: dark status / navigation bar icons, also in system dark mode
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.light(Color.TRANSPARENT, Color.TRANSPARENT),
            navigationBarStyle = SystemBarStyle.light(Color.TRANSPARENT, Color.TRANSPARENT),
        )
        setContent {
            val vm: AppViewModel = hiltViewModel()
            val ui by vm.ui.collectAsStateWithLifecycle()
            F1d0Theme(petColor = ui.petColor) {
                Box(Modifier.fillMaxSize().background(F1d0Theme.colors.background)) {
                    if (!ui.loading) {
                        val nav = rememberNavController()
                        // decided once: later pairing/unpairing navigates explicitly
                        val startOnboarding = remember { ui.pets.isEmpty() }
                        F1d0NavHost(nav = nav, ui = ui, startOnboarding = startOnboarding)
                    }
                }
            }
        }
    }
}
