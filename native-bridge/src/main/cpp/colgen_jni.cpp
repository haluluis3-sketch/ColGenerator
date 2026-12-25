#include <jni.h>

#include <cstdint>
#include <exception>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

#include "colgen/canonical_geometry.hpp"
#include "colgen/status_and_error.hpp"
#include "colgen/types.hpp"

namespace {

void throwJavaException(JNIEnv* env, const char* class_name, const char* message) noexcept {
    if (env == nullptr || env->ExceptionCheck()) {
        return;
    }

    jclass exception_class = env->FindClass(class_name);
    if (exception_class == nullptr) {
        return;
    }

    env->ThrowNew(exception_class, message);
    env->DeleteLocalRef(exception_class);
}

class ScopedUtfChars final {
public:
    ScopedUtfChars(JNIEnv* env, jstring value) noexcept
        : env_(env), value_(value) {
        if (env_ != nullptr && value_ != nullptr) {
            chars_ = env_->GetStringUTFChars(value_, nullptr);
        }
    }

    ~ScopedUtfChars() {
        if (env_ != nullptr && value_ != nullptr && chars_ != nullptr) {
            env_->ReleaseStringUTFChars(value_, chars_);
        }
    }

    ScopedUtfChars(const ScopedUtfChars&) = delete;
    ScopedUtfChars& operator=(const ScopedUtfChars&) = delete;

    const char* get() const noexcept {
        return chars_;
    }

private:
    JNIEnv* env_;
    jstring value_;
    const char* chars_ = nullptr;
};

}  // namespace

extern "C" {

JNIEXPORT jstring JNICALL
Java_com_colgenerator_nativebridge_NativeEngineBridge_nativeGetContractVersion(
    JNIEnv* env,
    jobject /* thiz */
) {
    if (env == nullptr) {
        return nullptr;
    }

    return env->NewStringUTF("colgen-contract-v0.1.0");
}

JNIEXPORT jboolean JNICALL
Java_com_colgenerator_nativebridge_NativeEngineBridge_nativeProbeCanonicalContract(
    JNIEnv* env,
    jobject /* thiz */,
    jstring j_model_name
) {
    if (env == nullptr || j_model_name == nullptr) {
        return JNI_FALSE;
    }

    ScopedUtfChars model_name_chars(env, j_model_name);
    if (model_name_chars.get() == nullptr || env->ExceptionCheck()) {
        return JNI_FALSE;
    }

    try {
        colgen::CanonicalGeometry geometry;
        geometry.model_name = model_name_chars.get();
        geometry.geometry_kind = colgen::GeometryKind::IncompleteGeometry;
        geometry.validation_status = colgen::ValidationStatus::Unsupported;
        geometry.validation_level = colgen::ValidationLevel::L1_BinaryIntegrity;

        return geometry.model_name.empty() ? JNI_FALSE : JNI_TRUE;
    } catch (const std::exception& error) {
        throwJavaException(env, "java/lang/IllegalStateException", error.what());
        return JNI_FALSE;
    } catch (...) {
        throwJavaException(env, "java/lang/IllegalStateException", "Unknown native contract probe failure.");
        return JNI_FALSE;
    }
}

JNIEXPORT jlongArray JNICALL
Java_com_colgenerator_nativebridge_NativeEngineBridge_nativeInspectPayload(
    JNIEnv* env,
    jobject /* thiz */,
    jbyteArray j_payload
) {
    if (env == nullptr || j_payload == nullptr) {
        return nullptr;
    }

    try {
        const jsize length = env->GetArrayLength(j_payload);
        if (env->ExceptionCheck()) {
            return nullptr;
        }

        std::vector<jbyte> bytes(static_cast<std::size_t>(length));
        if (length > 0) {
            env->GetByteArrayRegion(j_payload, 0, length, bytes.data());
            if (env->ExceptionCheck()) {
                return nullptr;
            }
        }

        // FNV-1a 32-bit. The byte conversion preserves unsigned byte values.
        std::uint32_t checksum = 2166136261U;
        for (const jbyte value : bytes) {
            checksum ^= static_cast<std::uint8_t>(value);
            checksum *= 16777619U;
        }

        const jlong empty_boundary_byte = -1;
        const jlong result_values[4] = {
            static_cast<jlong>(length),
            static_cast<jlong>(checksum),
            bytes.empty() ? empty_boundary_byte
                          : static_cast<jlong>(static_cast<std::uint8_t>(bytes.front())),
            bytes.empty() ? empty_boundary_byte
                          : static_cast<jlong>(static_cast<std::uint8_t>(bytes.back()))
        };

        jlongArray result = env->NewLongArray(4);
        if (result == nullptr || env->ExceptionCheck()) {
            return nullptr;
        }

        env->SetLongArrayRegion(result, 0, 4, result_values);
        if (env->ExceptionCheck()) {
            return nullptr;
        }

        return result;
    } catch (const std::bad_alloc&) {
        throwJavaException(env, "java/lang/OutOfMemoryError", "Unable to allocate native payload buffer.");
        return nullptr;
    } catch (const std::exception& error) {
        throwJavaException(env, "java/lang/IllegalStateException", error.what());
        return nullptr;
    } catch (...) {
        throwJavaException(env, "java/lang/IllegalStateException", "Unknown native payload inspection failure.");
        return nullptr;
    }
}

#ifdef COLGEN_JNI_HOST_TESTING
// This symbol exists only in the host-JVM test build. It deliberately forces
// the same C++ exception-to-Java translation used by the production JNI calls.
JNIEXPORT void JNICALL
Java_com_colgenerator_nativebridge_NativeEngineBridge_nativeThrowForTest(
    JNIEnv* env,
    jobject /* thiz */
) {
    try {
        throw std::runtime_error("controlled JNI exception translation test");
    } catch (const std::exception& error) {
        throwJavaException(env, "java/lang/IllegalStateException", error.what());
    } catch (...) {
        throwJavaException(env, "java/lang/IllegalStateException", "Unknown native test exception.");
    }
}
#endif

}  // extern "C"
