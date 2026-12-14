package io.github.fpellizz.f1d0

import android.app.Application
import dagger.hilt.android.HiltAndroidApp
import javax.inject.Inject

@HiltAndroidApp
class F1d0App : Application() {

    @Inject lateinit var services: ServicesStartup

    override fun onCreate() {
        super.onCreate()
        services.start()
    }
}
