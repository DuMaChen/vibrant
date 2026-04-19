allprojects {
    repositories {
        google()
        mavenCentral()
    }
}

subprojects {
    afterEvaluate {
        tasks.withType<org.jetbrains.kotlin.gradle.tasks.KotlinCompile>().configureEach {
            kotlinOptions {
                val javaTarget = tasks.withType<JavaCompile>().firstOrNull()
                    ?.let { it.sourceCompatibility } ?: "11"
                jvmTarget = if (javaTarget == "1.8") "1.8" else javaTarget
            }
        }
        tasks.withType<org.jetbrains.kotlin.gradle.tasks.KaptGenerateStubs>().configureEach {
            kotlinOptions {
                val javaTarget = tasks.withType<JavaCompile>().firstOrNull()
                    ?.let { it.sourceCompatibility } ?: "11"
                jvmTarget = if (javaTarget == "1.8") "1.8" else javaTarget
            }
        }
    }
}

val newBuildDir: Directory =
    rootProject.layout.buildDirectory
        .dir("../../build")
        .get()
rootProject.layout.buildDirectory.value(newBuildDir)

subprojects {
    val newSubprojectBuildDir: Directory = newBuildDir.dir(project.name)
    project.layout.buildDirectory.value(newSubprojectBuildDir)
}
subprojects {
    project.evaluationDependsOn(":app")
}

tasks.register<Delete>("clean") {
    delete(rootProject.layout.buildDirectory)
}
