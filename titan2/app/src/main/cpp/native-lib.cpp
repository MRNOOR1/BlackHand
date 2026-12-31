#include <jni.h>

extern "C" JNIEXPORT jstring JNICALL
Java_com_blackhand_os_MainActivity_ping(JNIEnv* env, jobject /* this */) {
    return env->NewStringUTF("pong");
}
