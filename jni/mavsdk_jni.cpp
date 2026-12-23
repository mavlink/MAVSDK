#include <jni.h>
#include <limits>
#include <memory>
#include <utility>
#include <vector>
#include "cmavsdk/mavsdk.h"
#include "jni_utils.h"

using namespace mavsdk::jni;

struct NewSystemCallbackWrapper {
    GlobalRefHolder callback;
    jmethodID invoke_method;

    NewSystemCallbackWrapper(JNIEnv* env, jobject callback_obj)
        : callback(env, callback_obj), invoke_method(nullptr) {
        if (callback.isValid()) {
            jclass callback_class = env->GetObjectClass(callback_obj);
            invoke_method = env->GetMethodID(callback_class, "invoke", "()V");
            env->DeleteLocalRef(callback_class);
        }
    }

    void operator()() const {
        if (!callback.isValid() || !invoke_method || !g_jvm) return;

        JavaVMAttacher attacher(g_jvm);
        JNIEnv* env = attacher.getEnv();
        if (!env) return;

        env->CallVoidMethod(callback.get(), invoke_method);

        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
    }
};

struct RawBytesSubscription {
    GlobalRefHolder callback;
    jmethodID invoke_method;
    mavsdk_raw_bytes_handle_t subscription = nullptr;

    RawBytesSubscription(JNIEnv* env, jobject obj, jmethodID method)
        : callback(env, obj), invoke_method(method) {}

    static void send(const uint8_t* bytes, size_t length, void* user_data) {
        if (!bytes || length == 0 || length > std::numeric_limits<jsize>::max()) return;
        auto& self = *static_cast<RawBytesSubscription*>(user_data);
        JavaVMAttacher attacher(g_jvm);
        JNIEnv* env = attacher.getEnv();
        if (!env) return;

        // The MAVLink buffer only lives for this call. Give the transport its own copy.
        const auto size = static_cast<jsize>(length);
        jbyteArray data = env->NewByteArray(size);
        if (data) {
            env->SetByteArrayRegion(data, 0, size, reinterpret_cast<const jbyte*>(bytes));
            if (!env->ExceptionCheck()) {
                env->CallVoidMethod(self.callback.get(), self.invoke_method, data);
            }
            env->DeleteLocalRef(data);
        }
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        }
    }
};

extern "C" {

JNIEXPORT jlong JNICALL
Java_io_mavsdk_jni_NativeMavsdk_create(
    JNIEnv* env,
    jobject,
    jlong configuration_handle) {

    if (!requireHandle(env, configuration_handle, "configuration")) return 0;
    const auto handle = mavsdk_create(
        reinterpret_cast<mavsdk_configuration_t>(configuration_handle));
    if (!handle) {
        throwMavsdkError(env, "Failed to create MAVSDK instance");
        return 0;
    }
    return reinterpret_cast<jlong>(handle);
}

JNIEXPORT jstring JNICALL
Java_io_mavsdk_jni_NativeMavsdk_version(
    JNIEnv* env,
    jobject,
    jlong handle) {

    if (!requireHandle(env, handle, "MAVSDK")) return nullptr;
    return toJavaString(env, mavsdk_version(reinterpret_cast<mavsdk_t>(handle)));
}

JNIEXPORT jlong JNICALL
Java_io_mavsdk_jni_NativeMavsdk_serverComponentHandle(
    JNIEnv* env,
    jobject,
    jlong handle,
    jint instance) {

    if (!requireHandle(env, handle, "MAVSDK")) return 0;
    return reinterpret_cast<jlong>(mavsdk_server_component(
        reinterpret_cast<mavsdk_t>(handle),
        static_cast<unsigned int>(instance)));
}

JNIEXPORT void JNICALL
Java_io_mavsdk_jni_NativeMavsdk_destroyServerComponent(
    JNIEnv*,
    jobject,
    jlong handle) {

    if (handle) {
        mavsdk_server_component_destroy(
            reinterpret_cast<mavsdk_server_component_t>(handle));
    }
}

JNIEXPORT jint JNICALL
Java_io_mavsdk_jni_NativeMavsdk_addAnyConnection(
    JNIEnv* env,
    jobject,
    jlong handle,
    jstring connection_url) {

    if (!requireHandle(env, handle, "MAVSDK")) return -1;
    JStringHolder url(env, connection_url);
    return static_cast<jint>(mavsdk_add_any_connection(
        reinterpret_cast<mavsdk_t>(handle),
        url.c_str()));
}

JNIEXPORT jlongArray JNICALL
Java_io_mavsdk_jni_NativeMavsdk_addAnyConnectionWithHandle(
    JNIEnv* env,
    jobject,
    jlong handle,
    jstring connection_url) {

    if (!requireHandle(env, handle, "MAVSDK")) return nullptr;
    JStringHolder url(env, connection_url);
    if (!url.c_str()) return nullptr;
    jlongArray result = env->NewLongArray(2);
    if (!result) return nullptr;
    const auto native_result = mavsdk_add_any_connection_with_handle(
        reinterpret_cast<mavsdk_t>(handle),
        url.c_str());

    const jlong values[] = {
        static_cast<jlong>(native_result.result),
        reinterpret_cast<jlong>(native_result.handle),
    };
    env->SetLongArrayRegion(result, 0, 2, values);
    return result;
}

JNIEXPORT void JNICALL
Java_io_mavsdk_jni_NativeMavsdk_removeConnection(
    JNIEnv* env,
    jobject,
    jlong handle,
    jlong connection_handle) {

    if (!requireHandle(env, handle, "MAVSDK")) return;
    mavsdk_remove_connection(
        reinterpret_cast<mavsdk_t>(handle),
        reinterpret_cast<mavsdk_connection_handle_t>(connection_handle));
}

JNIEXPORT void JNICALL
Java_io_mavsdk_jni_NativeMavsdk_passReceivedRawBytes(
    JNIEnv* env, jclass, jlong handle, jbyteArray data) {

    if (!requireHandle(env, handle, "MAVSDK") || !data) return;
    const jsize size = env->GetArrayLength(data);
    if (size == 0) return;
    jbyte* bytes = env->GetByteArrayElements(data, nullptr);
    if (!bytes) return;
    try {
        // RawConnection::receive copies the bytes before posting to the native IO thread.
        mavsdk_pass_received_raw_bytes(
            reinterpret_cast<mavsdk_t>(handle),
            reinterpret_cast<const uint8_t*>(bytes),
            static_cast<size_t>(size));
    } catch (...) {
        throwMavsdkError(env, "Failed to pass received raw bytes");
    }
    env->ReleaseByteArrayElements(data, bytes, JNI_ABORT);
}

JNIEXPORT jlong JNICALL
Java_io_mavsdk_jni_NativeMavsdk_subscribeRawBytesToBeSent(
    JNIEnv* env, jclass, jlong handle, jobject callback) {

    if (!requireHandle(env, handle, "MAVSDK") || !callback) return 0;
    jclass cls = env->GetObjectClass(callback);
    if (!cls) return 0;
    jmethodID method = env->GetMethodID(cls, "invoke", "([B)V");
    env->DeleteLocalRef(cls);
    if (!method) return 0;

    try {
        auto sub = std::make_unique<RawBytesSubscription>(env, callback, method);
        if (!sub->callback.isValid()) return 0;
        sub->subscription = mavsdk_subscribe_raw_bytes_to_be_sent(
            reinterpret_cast<mavsdk_t>(handle), RawBytesSubscription::send, sub.get());
        if (!sub->subscription) return 0;
        return reinterpret_cast<jlong>(sub.release());
    } catch (...) {
        throwMavsdkError(env, "Failed to subscribe to outgoing raw bytes");
        return 0;
    }
}

JNIEXPORT void JNICALL
Java_io_mavsdk_jni_NativeMavsdk_unsubscribeRawBytesToBeSent(
    JNIEnv* env, jclass, jlong handle, jlong subscription_handle) {

    if (!requireHandle(env, handle, "MAVSDK") || !subscription_handle) return;
    auto* sub = reinterpret_cast<RawBytesSubscription*>(subscription_handle);
    // Native unsubscribe waits for in-flight callbacks before the global ref can be freed.
    mavsdk_unsubscribe_raw_bytes_to_be_sent(reinterpret_cast<mavsdk_t>(handle), sub->subscription);
    delete sub;
}

JNIEXPORT jint JNICALL
Java_io_mavsdk_jni_NativeMavsdk_systemCount(
    JNIEnv* env,
    jobject,
    jlong handle) {

    if (!requireHandle(env, handle, "MAVSDK")) return 0;
    return static_cast<jint>(
        mavsdk_system_count(reinterpret_cast<mavsdk_t>(handle)));
}

JNIEXPORT jlongArray JNICALL
Java_io_mavsdk_jni_NativeMavsdk_getSystems(
    JNIEnv* env,
    jobject,
    jlong handle) {

    if (!requireHandle(env, handle, "MAVSDK")) return nullptr;

    size_t count = 0;
    mavsdk_system_t* systems =
        mavsdk_get_systems(reinterpret_cast<mavsdk_t>(handle), &count);
    jlongArray result = env->NewLongArray(static_cast<jsize>(count));
    if (result && count > 0) {
        std::vector<jlong> values(count);
        for (size_t i = 0; i < count; ++i) {
            values[i] = reinterpret_cast<jlong>(systems[i]);
        }
        env->SetLongArrayRegion(
            result, 0, static_cast<jsize>(count), values.data());
    }
    mavsdk_free_systems_array(systems);
    return result;
}

JNIEXPORT jlong JNICALL
Java_io_mavsdk_jni_NativeMavsdk_firstAutopilot(
    JNIEnv* env,
    jobject,
    jlong handle,
    jdouble timeout_seconds) {

    if (!requireHandle(env, handle, "MAVSDK")) return 0;
    return reinterpret_cast<jlong>(mavsdk_first_autopilot(
        reinterpret_cast<mavsdk_t>(handle),
        timeout_seconds));
}

JNIEXPORT void JNICALL
Java_io_mavsdk_jni_NativeMavsdk_destroy(
    JNIEnv*,
    jobject,
    jlong handle) {

    if (handle) {
        mavsdk_destroy(reinterpret_cast<mavsdk_t>(handle));
    }
}

JNIEXPORT void JNICALL
Java_io_mavsdk_jni_NativeMavsdk_enableSigning(
    JNIEnv* env,
    jobject,
    jlong handle,
    jbyteArray secret_key) {

    if (!requireHandle(env, handle, "MAVSDK")) return;
    if (!secret_key || env->GetArrayLength(secret_key) != MAVSDK_SIGNING_KEY_LENGTH) {
        throwException(env, "java/lang/IllegalArgumentException",
            "Signing key must be 32 bytes");
        return;
    }
    uint8_t key[MAVSDK_SIGNING_KEY_LENGTH];
    env->GetByteArrayRegion(
        secret_key, 0, MAVSDK_SIGNING_KEY_LENGTH, reinterpret_cast<jbyte*>(key));
    mavsdk_enable_signing(reinterpret_cast<mavsdk_t>(handle), key);
}

JNIEXPORT void JNICALL
Java_io_mavsdk_jni_NativeMavsdk_disableSigning(
    JNIEnv* env,
    jobject,
    jlong handle) {

    if (!requireHandle(env, handle, "MAVSDK")) return;
    mavsdk_disable_signing(reinterpret_cast<mavsdk_t>(handle));
}

JNIEXPORT jboolean JNICALL
Java_io_mavsdk_jni_NativeMavsdk_isSigningEnabled(
    JNIEnv* env,
    jobject,
    jlong handle) {

    if (!requireHandle(env, handle, "MAVSDK")) return JNI_FALSE;
    return mavsdk_is_signing_enabled(reinterpret_cast<mavsdk_t>(handle)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jlong JNICALL
Java_io_mavsdk_jni_NativeMavsdk_subscribeOnNewSystem(
    JNIEnv* env,
    jobject,
    jlong handle,
    jobject callback) {

    if (!requireHandle(env, handle, "MAVSDK") || !callback) return 0;
    auto* wrapper = new NewSystemCallbackWrapper(env, callback);
    const auto subscription_handle = mavsdk_subscribe_on_new_system(
        reinterpret_cast<mavsdk_t>(handle),
        [](void* user_data) {
            (*static_cast<NewSystemCallbackWrapper*>(user_data))();
        },
        wrapper);
    auto* pair = new std::pair<mavsdk_new_system_handle_t, NewSystemCallbackWrapper*>(
        subscription_handle, wrapper);
    return reinterpret_cast<jlong>(pair);
}

JNIEXPORT void JNICALL
Java_io_mavsdk_jni_NativeMavsdk_unsubscribeOnNewSystem(
    JNIEnv* env,
    jobject,
    jlong handle,
    jlong subscription_handle) {

    if (!requireHandle(env, handle, "MAVSDK") || !subscription_handle) return;
    auto* pair = reinterpret_cast<
        std::pair<mavsdk_new_system_handle_t, NewSystemCallbackWrapper*>*>(
        subscription_handle);
    mavsdk_unsubscribe_on_new_system(
        reinterpret_cast<mavsdk_t>(handle), pair->first);
    delete pair->second;
    delete pair;
}

} // extern "C"
