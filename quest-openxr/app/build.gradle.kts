plugins { id("com.android.application"); id("org.jetbrains.kotlin.android") }

android {
    namespace = "ru.specdpo.minivr.quest"
    compileSdk = 35
    defaultConfig {
        applicationId = "ru.specdpo.minivr.quest"
        minSdk = 29
        targetSdk = 32
        buildConfigField("String", "API_BASE", "\"https://vr.specdpo.ru\"")
        versionCode = 7
        versionName = "0.1.6"
        ndk { abiFilters += listOf("arm64-v8a") }
        externalNativeBuild {
            cmake { cppFlags += listOf("-std=c++17", "-Wall", "-Wextra") }
        }
    }
    flavorDimensions += "mode"
    productFlavors {
        create("viewer") { dimension = "mode"; manifestPlaceholders["appLabel"] = "MiniVR Quest"; buildConfigField("boolean", "DEPTH_EDITOR", "false") }
        create("editor") { dimension = "mode"; applicationIdSuffix = ".editor"; manifestPlaceholders["appLabel"] = "MiniVR Depth Editor"; buildConfigField("boolean", "DEPTH_EDITOR", "true") }
    }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    buildFeatures { prefab = true; buildConfig = true }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" } }
}

dependencies {
    // Meta's current OpenXR SDK release documents Khronos loader 1.1.53.
    implementation("org.khronos.openxr:openxr_loader_for_android:1.1.53")
}
