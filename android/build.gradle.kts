// Top-level build file: plugin versions only, configuration lives in each module.
plugins {
    alias(libs.plugins.android.application) apply false
    // AGP 9 compiles Kotlin by itself ("built-in Kotlin"); declaring the Kotlin plugin here only
    // pins the Kotlin Gradle Plugin version that AGP uses.
    alias(libs.plugins.kotlin.android) apply false
    alias(libs.plugins.kotlin.compose) apply false
    alias(libs.plugins.kotlin.serialization) apply false
    alias(libs.plugins.ksp) apply false
    alias(libs.plugins.hilt) apply false
}
