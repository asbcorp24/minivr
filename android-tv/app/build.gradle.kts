plugins {
 id("com.android.application")
 id("org.jetbrains.kotlin.android")
}
val shared = rootProject.file("../android-native/app/src")
val generatedShared = layout.buildDirectory.dir("generated/shared-kotlin")
val syncSharedSources by tasks.registering(Sync::class) {
 from(shared.resolve("main/java")) {
  exclude("**/MainActivity.kt", "**/NativeMenuDialogs.kt")
 }
 into(generatedShared)
}
android {
 namespace = "ru.specdpo.minivr"
 compileSdk = 35
 defaultConfig {
  applicationId = "ru.specdpo.minivr.tv"
  minSdk = 26
  targetSdk = 35
  versionCode = 1
  versionName = "0.1.0"
  buildConfigField("String","API_BASE","\"https://vr.specdpo.ru\"")
 }
 sourceSets {
  getByName("main").java.srcDir(generatedShared)
  getByName("main").res.srcDir(shared.resolve("main/res"))
  getByName("test").java.srcDir(shared.resolve("test/java"))
 }
 buildFeatures { buildConfig = true }
 compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
 kotlinOptions { jvmTarget = "17" }
}
tasks.named("preBuild") { dependsOn(syncSharedSources) }
tasks.withType<org.jetbrains.kotlin.gradle.tasks.KotlinCompile>().configureEach { dependsOn(syncSharedSources) }
dependencies {
 implementation("com.journeyapps:zxing-android-embedded:4.3.0")
 testImplementation("junit:junit:4.13.2")
}
