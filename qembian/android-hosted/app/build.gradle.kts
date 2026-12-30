// SymDroid: the app (android-hosted/README.md). The phone program is the a64 kn_efile, built by
// `python3 tools/hosted/htest.py --arch a64 --rom nokia-808-rm807 --build-only kn_efile`, shipped as
// lib/arm64-v8a/libsymbian.so and run from nativeLibraryDir (docs/hosted-eka2/android/plan.md).
plugins {
    id("com.android.application")
}

val symbianElf = rootProject.file("../build/hosted/htest/a64/nokia-808-rm807/t/kn_efile")
val symbianJni = layout.buildDirectory.dir("symbian-jni").get().asFile
// the 32-bit kn_efile (native ARM, no translator) for phones whose kernel runs AArch32 code (some or all cores):
// `python3 tools/hosted/htest.py --arch arm --rom nokia-808-rm807 --build-only kn_efile`. It goes in the arm64 lib
// directory too: Android extracts only the app's own ABI directory, and this file is exec'd, never loaded.
val symbian32Elf = rootProject.file("../build/hosted/htest/dev/nokia-808-rm807/t/kn_efile")
// N95 phone programs: kn_efile is built for one ROM, so the N95 cannot share the 808 binaries.
val n95Rom = "nokia-n95-8gb-rm320@35.0.001-v05"
val n95Elf = rootProject.file("../build/hosted/htest/a64/$n95Rom/t/kn_efile")
val n95Elf32 = rootProject.file("../build/hosted/htest/dev/$n95Rom/t/kn_efile")

// a build with the firmware inside (private sharing; android-hosted/README.md "APK with the firmware"):
// -PbundleRom=DIR, DIR holding <rom>/manifest.json + *.qsp (tools/hosted/android/bundle_apk.sh). The app imports it on
// its first start. Never committed: the APK then carries proprietary firmware.
val bundleRom = (findProperty("bundleRom") as String?)?.let { rootProject.file(it) }

val copySymbian by tasks.registering(Copy::class) {
    description = "the a64 kn_efile as lib/arm64-v8a/libsymbian.so"
    inputs.file(symbianElf).optional()
    doFirst {
        if (!symbianElf.exists())
            throw GradleException("no $symbianElf: python3 tools/hosted/htest.py --arch a64 --rom nokia-808-rm807 --build-only kn_efile")
        if (!n95Elf.exists())
            throw GradleException("no $n95Elf: python3 tools/hosted/htest.py --arch a64 --rom $n95Rom --build-only kn_efile")
    }
    // arm64-v8a: the a64 program (translator) and the 32-bit one; armeabi-v7a (32-bit-only phones): the 32-bit one
    into(symbianJni)
    into("arm64-v8a") {
        from(symbianElf) { rename { "libsymbian.so" } }
        from(n95Elf) { rename { "libsymbian-n95.so" } }
        if (symbian32Elf.exists()) from(symbian32Elf) { rename { "libsymbian32.so" } }   // optional: arm64-only APKs work
        if (n95Elf32.exists()) from(n95Elf32) { rename { "libsymbian32-n95.so" } }
    }
    if (symbian32Elf.exists()) into("armeabi-v7a") { from(symbian32Elf) { rename { "libsymbian32.so" } } }
    if (n95Elf32.exists()) into("armeabi-v7a") { from(n95Elf32) { rename { "libsymbian32-n95.so" } } }
}

android {
    // a call above minSdk without a version check fails the release build (bug 2026-12-03: WindowInsets.Type, API 30,
    // crashed the app on Android 10 before its first frame); back is eaten on purpose (the phone screen), not a gesture bug
    lint {
        fatal += "NewApi"
        disable += "GestureBackNavigation"
    }
    namespace = "org.qembian.hosted"
    compileSdk = 36
    ndkVersion = "28.2.13676358"
    defaultConfig {
        applicationId = "org.qembian.hosted"
        minSdk = 29             // Android 10 (deps built at API 29: tools/hosted/android/gl_deps.sh)
        targetSdk = 36          // the newest installed platform: the release target (plan.md M1)
        versionCode = 2
        versionName = "0.1.0"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }   // one APK for both; 32-bit-only phones run native only
        externalNativeBuild { cmake { arguments += "-DANDROID_STL=none" } }
    }
    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("debug")   // local installs only
        }
    }
    externalNativeBuild { cmake { path("src/main/cpp/CMakeLists.txt") } }
    if (bundleRom != null) {
        if (!File(bundleRom, "nokia-808-rm807/manifest.json").exists())
            throw GradleException("-PbundleRom=$bundleRom: no nokia-808-rm807/manifest.json (python3 tools/hosted/android/firmware_pack.py)")
        sourceSets["main"].assets.srcDir(bundleRom)
        defaultConfig.versionNameSuffix = "-rom"
    }
    androidResources { noCompress += "qsp" }          // already compressed; streamed from the APK at import
    sourceSets["main"].jniLibs.srcDir(symbianJni)
    packaging {
        jniLibs {
            useLegacyPackaging = true                 // extracted at install: exec'd from nativeLibraryDir
            keepDebugSymbols += "**/libsymbian.so"    // never stripped: the kernel image is appended after the ELF
            keepDebugSymbols += "**/libsymbian32.so"
            keepDebugSymbols += "**/libsymbian-n95.so"
            keepDebugSymbols += "**/libsymbian32-n95.so"
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    testOptions { unitTests.isReturnDefaultValues = true }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20240303")   // the real org.json: Android's is a stub in unit tests
}

tasks.configureEach {
    if (name.startsWith("merge") && name.endsWith("JniLibFolders")) dependsOn(copySymbian)
}
