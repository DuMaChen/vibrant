allprojects {
    repositories {
        google()
        mavenCentral()
        flatDir {
            dirs(rootProject.file("unityLibrary/libs"))
        }
    }
}

// 统一所有子项目 Kotlin JVM Target，不覆盖 JavaCompile（让各插件自行管理 Java 版本）
// 排除 unityLibrary（纯 Java 库，无 Kotlin 编译任务）
subprojects {
    if (project.name != "unityLibrary") {
        afterEvaluate {
            tasks.withType<org.jetbrains.kotlin.gradle.tasks.KotlinCompile>().configureEach {
                kotlinOptions {
                    // 与各插件 Java sourceCompatibility 保持一致，避免不一致报错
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
