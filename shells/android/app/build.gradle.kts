plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

// The real core is dropped here by the core build. Without it, debug builds use the FAKE test double.
val realCore = file("src/main/jniLibs/arm64-v8a/libnightlife_core.so")
val usingFakeCore = !realCore.exists()

android {
    namespace = "org.nightlife.nightword"
    compileSdk { version = release(37) { minorApiLevel = 2 } }
    buildToolsVersion = "37.0.0"
    ndkVersion = "29.0.13846066"

    defaultConfig {
        applicationId = "org.nightlife.nightword"
        minSdk = 28
        targetSdk = 37
        versionCode = 1
        versionName = "0.1.0-g1"
        ndk { abiFilters += "arm64-v8a" }
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        externalNativeBuild {
            cmake {
                arguments += "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON"
                // Passed so that CMake reconfigures when the real library appears or disappears.
                arguments += "-DNL_CORE_PRESENT=${realCore.exists()}"
                providers.gradleProperty("nlHeaderDir").orNull?.let { arguments += "-DNL_HEADER_DIR=$it" }
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    buildTypes {
        debug {
            externalNativeBuild { cmake { arguments += "-DNL_ALLOW_FAKE=ON" } }
            buildConfigField("boolean", "USING_FAKE_CORE", "$usingFakeCore")
        }
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            buildConfigField("boolean", "USING_FAKE_CORE", "false")
        }
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    sourceSets {
        // Contract checks written without Android classes run both on the device and on the host.
        for (tests in listOf("test", "androidTest")) {
            getByName(tests) {
                kotlin.directories.add("src/sharedTest/kotlin")
                resources.directories.add("src/sharedTest/resources")
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

// testsupport/host_tests.sh points host-JVM tests at macOS builds of the native libraries.
tasks.withType<Test>().configureEach {
    providers.gradleProperty("nlHostLib").orNull?.let { systemProperty("java.library.path", it) }
    providers.gradleProperty("nlHostCore").orNull?.let { systemProperty("nightlife.core", it) }
    providers.gradleProperty("nlCorpus").orNull?.let { systemProperty("nightlife.corpus", it) }
    testLogging.showStandardStreams = true
}

// Layout measures with the core's Carlito, so the shell must draw with the very same files.
val checkCarlito = tasks.register("checkCarlito") {
    val coreFonts = rootDir.resolve("../../core/fonts")
    val ours = file("src/main/assets/fonts")
    doLast {
        coreFonts.listFiles { f -> f.name.endsWith(".ttf") }?.forEach { core ->
            val mine = ours.resolve(core.name)
            check(mine.exists() && mine.readBytes().contentEquals(core.readBytes())) {
                "${core.name} differs from core/fonts; copy the core's file into app/src/main/assets/fonts"
            }
        }
    }
}
tasks.named("preBuild") { dependsOn(checkCarlito) }

// Release and device-test builds are of the product, so they need the real core: not the test double,
// neither as the fallback above nor as a file copied to where the real one goes. Debug builds of the
// app may still use it, and say so in BuildConfig.USING_FAKE_CORE.
val checkRealCore = tasks.register("checkRealCore") {
    val core = realCore
    doLast {
        check(core.isFile) {
            "libnightlife_core.so is missing from app/src/main/jniLibs/arm64-v8a. " +
                "Release and androidTest builds never use the FAKE test double."
        }
        val bytes = core.readBytes()
        val elf = byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), 2)
        // e_machine 183 is AArch64.
        check(bytes.size > 64 && bytes.copyOf(5).contentEquals(elf) && bytes[18] == 183.toByte() && bytes[19] == 0.toByte()) {
            "$core is not an arm64 shared library."
        }
        check(!String(bytes, Charsets.ISO_8859_1).contains("NIGHTLIFE_FAKE_CORE")) {
            "$core is the FAKE test double. Release and androidTest builds need the real core."
        }
    }
}
tasks.matching { it.name == "preReleaseBuild" || it.name == "preDebugAndroidTestBuild" }.configureEach {
    dependsOn(checkRealCore)
}

dependencies {
    val compose = platform("androidx.compose:compose-bom:2026.12.00")
    implementation(compose)
    androidTestImplementation(compose)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.activity:activity-compose:1.13.1")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.1")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.11.1")
    implementation("androidx.core:core-ktx:1.20.0")

    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20250517")

    androidTestImplementation("androidx.test:runner:1.7.0")
    androidTestImplementation("androidx.test.ext:junit:1.3.0")
    androidTestImplementation("androidx.compose.ui:ui-test-junit4")
    androidTestImplementation("androidx.test.espresso:espresso-intents:3.7.0")
    androidTestImplementation("androidx.test.espresso:espresso-core:3.7.0")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
