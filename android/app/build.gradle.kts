import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.compose)
    alias(libs.plugins.kotlin.serialization)
    alias(libs.plugins.ksp)
    alias(libs.plugins.hilt)
}

// ---- version: appVersion=X.Y.Z in gradle.properties (or -PappVersion=...) ----
val appVersion: String = providers.gradleProperty("appVersion").getOrElse("0.1.0")
val appVersionCode: Int = run {
    val m = Regex("""^(\d+)\.(\d+)\.(\d+)$""").matchEntire(appVersion)
        ?: error("appVersion must be MAJOR.MINOR.PATCH, got '$appVersion'")
    val (major, minor, patch) = m.destructured
    require(minor.toInt() < 1000 && patch.toInt() < 1000) { "minor/patch must be < 1000" }
    major.toInt() * 1_000_000 + minor.toInt() * 1_000 + patch.toInt()
}

// ---- release signing: kept outside the repo ----
// ~/.config/f1d0-android/keystore.properties: storeFile, storePassword, keyAlias, keyPassword
// (override the path with -Pf1d0.signing=/path/to/keystore.properties)
val signingFile = file(
    providers.gradleProperty("f1d0.signing").getOrElse(
        "${System.getProperty("user.home")}/.config/f1d0-android/keystore.properties"
    )
)
val signingProps: Properties? = signingFile.takeIf { it.isFile }?.let { f ->
    Properties().apply { f.inputStream().use { load(it) } }
}

android {
    namespace = "io.github.fpellizz.f1d0"
    compileSdk = 36

    defaultConfig {
        applicationId = "io.github.fpellizz.f1d0"
        minSdk = 31
        targetSdk = 36
        versionCode = appVersionCode
        versionName = appVersion
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"

        // Real HTTP/BLE services by default; -Pf1d0.fake=true builds talk to the fakes
        // (Luna and Figaro, no board needed: demos, screenshots, UI work).
        buildConfigField(
            "boolean", "USE_FAKE_REPOSITORY",
            providers.gradleProperty("f1d0.fake").getOrElse("false").toBoolean().toString(),
        )
    }

    signingConfigs {
        if (signingProps != null) {
            create("release") {
                storeFile = file(signingProps.getProperty("storeFile"))
                storePassword = signingProps.getProperty("storePassword")
                keyAlias = signingProps.getProperty("keyAlias")
                keyPassword = signingProps.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        debug {
            applicationIdSuffix = ".debug"
            versionNameSuffix = "-debug"
        }
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = if (signingProps != null) {
                signingConfigs.getByName("release")
            } else {
                logger.warn("F1d0: ${signingFile.path} not found, release APK signed with the DEBUG key")
                signingConfigs.getByName("debug")
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    lint {
        // Versions are pinned on purpose (android-36 is the installed platform, Hilt limits
        // Kotlin): see gradle/libs.versions.toml.
        disable += setOf("GradleDependency", "NewerVersionAvailable", "OldTargetApi")
    }

    packaging {
        resources.excludes += "/META-INF/{AL2.0,LGPL2.1}"
    }
}

kotlin {
    // Compile with a JDK 17 toolchain (a full JDK with javac is needed; Gradle itself may run on
    // a newer JRE). Auto-download is disabled in gradle.properties: install a JDK 17 locally.
    jvmToolchain(17)
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.lifecycle.viewmodel.compose)
    implementation(libs.androidx.navigation.compose)
    implementation(libs.androidx.datastore.preferences)
    implementation(libs.androidx.hilt.navigation.compose)

    implementation(platform(libs.compose.bom))
    implementation(libs.compose.ui)
    implementation(libs.compose.ui.graphics)
    implementation(libs.compose.ui.tooling.preview)
    implementation(libs.compose.material3)
    debugImplementation(libs.compose.ui.tooling)
    debugImplementation(libs.compose.ui.test.manifest)

    implementation(libs.hilt.android)
    ksp(libs.hilt.compiler)

    implementation(libs.kotlinx.coroutines.android)
    implementation(libs.kotlinx.serialization.json)
    implementation(libs.okhttp)
    implementation(libs.androidx.work.runtime)
    implementation(libs.coil.compose)
    implementation(libs.coil.svg)
    // onboarding QR scan: CameraX + bundled ML Kit model (no Play Services download)
    implementation(libs.camera.camera2)
    implementation(libs.camera.lifecycle)
    implementation(libs.camera.view)
    implementation(libs.mlkit.barcode.scanning)

    testImplementation(libs.junit)
    testImplementation(libs.kotlinx.coroutines.test)
    testImplementation(libs.okhttp.mockwebserver)
}
