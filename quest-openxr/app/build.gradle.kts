plugins { id("com.android.application"); id("org.jetbrains.kotlin.android") }

android {
    namespace = "ru.specdpo.minivr.quest"
    compileSdk = 35
    defaultConfig {
        applicationId = "ru.specdpo.minivr.quest"
        minSdk = 29
        targetSdk = 32
        versionCode = 4
        versionName = "0.1.3"
        ndk { abiFilters += listOf("arm64-v8a") }
        externalNativeBuild {
            cmake { cppFlags += listOf("-std=c++17", "-Wall", "-Wextra") }
        }
    }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    buildFeatures { prefab = true }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" } }
}

dependencies {
    // Meta's current OpenXR SDK release documents Khronos loader 1.1.53.
    implementation("org.khronos.openxr:openxr_loader_for_android:1.1.53")
}
