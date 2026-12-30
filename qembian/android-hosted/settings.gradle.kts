// SymDroid (android-hosted/README.md): Nokia 808 and N95 on the hosted kernel, no QEMU
pluginManagement {
    repositories { google(); mavenCentral(); gradlePluginPortal() }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories { google(); mavenCentral() }
}
rootProject.name = "SymDroid"
include(":app")
