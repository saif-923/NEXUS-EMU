#include <jni.h>
#include <string>

extern "C" JNIEXPORT jstring JNICALL
Java_com_nexus_emu_EmulatorBridge_nativeVersion(JNIEnv *env, jobject) {
    return env->NewStringUTF("NEXUS Native Bridge 0.1.0");
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_nexus_emu_EmulatorBridge_coreStatus(JNIEnv *env, jobject) {
    return env->NewStringUTF("PCSX-ReARMed Libretro core: pending integration");
}
