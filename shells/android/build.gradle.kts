plugins {
    // AGP 9 compiles Kotlin itself; the Compose plugin below also pins the Kotlin version.
    id("com.android.application") version "9.5.3" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.4.21" apply false
}
