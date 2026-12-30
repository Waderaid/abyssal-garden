import java.io.File

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.waderaid.abyssalgarden.vr"
    compileSdk = 35
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "com.waderaid.abyssalgarden.vr"
        minSdk = 32
        targetSdk = 34
        versionCode = System.getenv("APP_VERSION_CODE")?.toIntOrNull() ?: 1
        versionName = System.getenv("APP_VERSION_NAME")?.takeIf { it.isNotBlank() } ?: "1.0.0"

        buildConfigField("String", "GITHUB_REPO", "\"Waderaid/abyssal-garden\"")

        ndk {
            abiFilters += listOf("arm64-v8a")
        }

        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DANDROID_STL=c++_shared",
                    "-DANDROID_ARM_NEON=TRUE"
                )
                cppFlags += listOf("-std=c++20", "-O3", "-fexceptions", "-frtti")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            // Sign release builds with keystore if configured in env, otherwise debug signing
            // allows direct sideloading on Meta Quest 3 without blocking CI builds.
            val ksPath = System.getenv("KEYSTORE_PATH")
            if (!ksPath.isNullOrBlank() && File(ksPath).exists()) {
                signingConfig = signingConfigs.create("release") {
                    storeFile = File(ksPath)
                    storePassword = System.getenv("KEYSTORE_PASSWORD") ?: ""
                    keyAlias = System.getenv("KEY_ALIAS") ?: ""
                    keyPassword = System.getenv("KEY_PASSWORD") ?: ""
                }
            } else {
                signingConfig = signingConfigs.getByName("debug")
            }
        }
        debug {
            isDebuggable = true
        }
    }

    buildFeatures {
        prefab = true
        buildConfig = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = "17"
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    androidResources {
        noCompress += listOf("spv", "ogg", "mp4")
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }
}

val shaderSrcDir = file("src/main/shaders")
val shaderOutDir = file("src/main/assets/shaders")

val compileShaders = tasks.register("compileShaders") {
    group = "build"
    description = "Compiles GLSL 450 shaders to SPIR-V using NDK glslc"
    inputs.dir(shaderSrcDir)
    outputs.dir(shaderOutDir)

    doLast {
        val sdkDir = android.sdkDirectory
        val osTag = when {
            System.getProperty("os.name").lowercase().contains("mac") -> "darwin-x86_64"
            System.getProperty("os.name").lowercase().contains("win") -> "windows-x86_64"
            else -> "linux-x86_64"
        }
        val exeExt = if (osTag.startsWith("windows")) ".exe" else ""
        val glslc = File(sdkDir, "ndk/${android.ndkVersion}/shader-tools/$osTag/glslc$exeExt")
        require(glslc.exists()) { "glslc not found at ${glslc.absolutePath}" }

        shaderOutDir.mkdirs()
        val exts = setOf("vert", "frag", "comp")
        val shaderFiles = shaderSrcDir.listFiles { f ->
            f.isFile && f.extension.lowercase() in exts
        }?.sortedBy { it.name } ?: emptyList()

        require(shaderFiles.isNotEmpty()) { "No shader files found in ${shaderSrcDir.absolutePath}" }

        shaderFiles.forEach { src ->
            val outFile = File(shaderOutDir, "${src.name}.spv")
            val proc = ProcessBuilder(
                glslc.absolutePath,
                "--target-env=vulkan1.1",
                "-O",
                "-I", shaderSrcDir.absolutePath,
                "-o", outFile.absolutePath,
                src.absolutePath
            ).redirectErrorStream(true).start()
            val log = proc.inputStream.bufferedReader().readText()
            val code = proc.waitFor()
            if (code != 0) {
                throw GradleException("Shader compile failed for ${src.name}:\n$log")
            }
            logger.lifecycle("Compiled shader: ${src.name} -> ${outFile.name} (${outFile.length()} bytes)")
        }
    }
}

tasks.named("preBuild") {
    dependsOn(compileShaders)
}

dependencies {
    implementation("org.khronos.openxr:openxr_loader_for_android:1.1.43")
    implementation("com.google.oboe:oboe:1.9.3")
    implementation("androidx.media3:media3-exoplayer:1.6.1")
    implementation("androidx.core:core-ktx:1.15.0")

    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20240303")
}
