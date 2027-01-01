// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
// The version comes from CMakeLists.txt, as for the other apps.
val appVersion = Regex("""project\(qsatip VERSION ([0-9.]+)""")
    .find(rootDir.resolve("../CMakeLists.txt").readText())!!.groupValues[1]
// -PbuildNumber=1 to 9 for another upload of the same version to Google Play, which takes each code once.
val buildNumber = (findProperty("buildNumber") as String? ?: "0").toInt().also { require(it in 0..9) }
val appVersionCode = appVersion.split(".").map(String::toInt)
    .let { (a, b, c) -> (a * 10000 + b * 100 + c) * 10 + buildNumber }

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "io.github.issue.qsatip"
    compileSdk {
        version = release(37) { minorApiLevel = 2 }
    }

    defaultConfig {
        applicationId = "io.github.issue.qsatip"
        // Qt 6.12 needs Android 9.
        minSdk = 28
        targetSdk = 36
        versionCode = appVersionCode
        versionName = appVersion
        ndk {
            // -Pabi=armeabi-v7a for TVs and boxes with 32-bit Android, or both, separated by a comma.
            abiFilters += (findProperty("abi") as String? ?: "arm64-v8a").split(",")
        }
    }

    // The release key, from the environment; without it the release APK is unsigned.
    val keystore = System.getenv("QSATIP_KEYSTORE")
    signingConfigs {
        if (keystore != null) {
            create("release") {
                storeFile = file(keystore)
                storePassword = System.getenv("QSATIP_KEYSTORE_PASSWORD")
                keyAlias = System.getenv("QSATIP_KEY_ALIAS")
                keyPassword = System.getenv("QSATIP_KEY_PASSWORD")
            }
        }
    }
    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            if (keystore != null)
                signingConfig = signingConfigs.getByName("release")
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures {
        compose = true
    }
    // The licence texts, shared with the other apps.
    sourceSets.getByName("main").assets.srcDir("../../licenses")
    packaging {
        // Qt finds its plugins as files in the library folder.
        jniLibs.useLegacyPackaging = true
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

dependencies {
    // Qt's Java side, copied here by build-core.sh.
    implementation(fileTree("libs") { include("*.jar") })

    implementation(platform("androidx.compose:compose-bom:2026.12.00"))
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.activity:activity-compose:1.13.1")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.1")
}
