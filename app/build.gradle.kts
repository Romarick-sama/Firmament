import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// Clé de release : variables d'environnement (CI) ou local.properties (poste local, hors git).
val localProps = Properties().apply {
    rootProject.file("local.properties").takeIf { it.exists() }?.inputStream()?.use { load(it) }
}
fun secret(name: String): String? =
    (System.getenv(name) ?: localProps.getProperty(name))?.takeIf { it.isNotBlank() }
val releaseKeystore = secret("FIRMAMENT_KEYSTORE")?.let { path ->
    rootProject.file(path).also { require(it.exists()) { "FIRMAMENT_KEYSTORE introuvable : $it" } }
}

android {
    namespace = "app.firmament"
    compileSdk = 36

    defaultConfig {
        applicationId = "app.firmament"
        minSdk = 26
        targetSdk = 36
        versionCode = 4
        versionName = "0.4.0"
        ndk {
            abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64")
        }
    }

    ndkVersion = "28.2.13676358"
    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.31.6"
        }
    }

    signingConfigs {
        if (releaseKeystore != null) {
            create("release") {
                storeFile = releaseKeystore
                storePassword = secret("FIRMAMENT_KEYSTORE_PASSWORD")
                keyAlias = secret("FIRMAMENT_KEY_ALIAS") ?: "firmament"
                // Keystore PKCS12 : même mot de passe pour la clé et le magasin.
                keyPassword = secret("FIRMAMENT_KEY_PASSWORD") ?: secret("FIRMAMENT_KEYSTORE_PASSWORD")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = if (releaseKeystore != null) {
                signingConfigs.getByName("release")
            } else {
                // Sans clé (fork, première compilation) : APK installable mais non interchangeable.
                logger.warn("Firmament : FIRMAMENT_KEYSTORE absent, APK release signée avec la clé de debug.")
                signingConfigs.getByName("debug")
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures {
        viewBinding = true
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

dependencies {
    val camerax = "1.5.3"
    implementation("androidx.core:core-ktx:1.17.0")
    implementation("androidx.activity:activity-ktx:1.12.4")
    implementation("androidx.camera:camera-core:$camerax")
    implementation("androidx.camera:camera-camera2:$camerax")
    implementation("androidx.camera:camera-lifecycle:$camerax")
    implementation("androidx.camera:camera-view:$camerax")

    testImplementation("junit:junit:4.13.2")
}

// Test du pont JNI sur ordinateur : la bibliothèque hôte est compilée par
//   cmake -S app/src/main/cpp -B build/host-jni && cmake --build build/host-jni
tasks.withType<Test>().configureEach {
    systemProperty("java.library.path", rootProject.file("build/host-jni").absolutePath)
    systemProperty("firmament.assets", file("src/main/assets").absolutePath)
}
