#include <jni.h>

#include "colgen/dff/dff_collision_pipeline.hpp"

#include <cstdint>
#include <exception>
#include <limits>
#include <new>
#include <string>
#include <vector>

namespace {

void throwJavaException(JNIEnv* env, const char* class_name, const char* message) noexcept {
    if (env == nullptr || env->ExceptionCheck()) return;
    jclass exception_class = env->FindClass(class_name);
    if (exception_class == nullptr) return;
    env->ThrowNew(exception_class, message);
    env->DeleteLocalRef(exception_class);
}

class ScopedUtfChars final {
public:
    ScopedUtfChars(JNIEnv* env, jstring value) : env_(env), value_(value) {
        if (env_ != nullptr && value_ != nullptr) chars_ = env_->GetStringUTFChars(value_, nullptr);
    }
    ~ScopedUtfChars() {
        if (env_ != nullptr && value_ != nullptr && chars_ != nullptr) {
            env_->ReleaseStringUTFChars(value_, chars_);
        }
    }
    ScopedUtfChars(const ScopedUtfChars&) = delete;
    ScopedUtfChars& operator=(const ScopedUtfChars&) = delete;
    const char* get() const noexcept { return chars_; }
private:
    JNIEnv* env_;
    jstring value_;
    const char* chars_ = nullptr;
};

void append_u32(std::vector<jbyte>& output, std::uint32_t value) {
    output.push_back(static_cast<jbyte>(value & 0xffU));
    output.push_back(static_cast<jbyte>((value >> 8U) & 0xffU));
    output.push_back(static_cast<jbyte>((value >> 16U) & 0xffU));
    output.push_back(static_cast<jbyte>((value >> 24U) & 0xffU));
}

}  // namespace

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_colgenerator_nativebridge_NativeEngineBridge_nativeProcessDff(
    JNIEnv* env, jobject /* thiz */, jbyteArray j_payload,
    jstring j_model_name, jint j_model_id) {
    if (env == nullptr) return nullptr;
    if (j_payload == nullptr || j_model_name == nullptr) {
        throwJavaException(env, "java/lang/IllegalArgumentException",
                           "DFF payload and model name must not be null.");
        return nullptr;
    }
    if (j_model_id < 0 || j_model_id > 65535) {
        throwJavaException(env, "java/lang/IllegalArgumentException",
                           "COL model ID must be in the range 0..65535.");
        return nullptr;
    }

    ScopedUtfChars model_name(env, j_model_name);
    if (model_name.get() == nullptr || env->ExceptionCheck()) return nullptr;
    if (model_name.get()[0] == '\0') {
        throwJavaException(env, "java/lang/IllegalArgumentException", "Model name must not be blank.");
        return nullptr;
    }

    try {
        const jsize length = env->GetArrayLength(j_payload);
        if (env->ExceptionCheck()) return nullptr;
        constexpr jsize kMaxInputBytes = 256 * 1024 * 1024;
        if (length <= 0 || length > kMaxInputBytes) {
            throwJavaException(env, "java/lang/IllegalArgumentException",
                               "DFF input must contain 1..256 MiB.");
            return nullptr;
        }

        std::vector<jbyte> raw(static_cast<std::size_t>(length));
        env->GetByteArrayRegion(j_payload, 0, length, raw.data());
        if (env->ExceptionCheck()) return nullptr;

        std::vector<std::uint8_t> bytes;
        bytes.reserve(raw.size());
        for (const jbyte value : raw) bytes.push_back(static_cast<std::uint8_t>(value));

        const auto result = colgen::dff::generate_col_from_dff(
            bytes, model_name.get(), static_cast<std::uint16_t>(j_model_id));
        if (!result.ok) {
            throwJavaException(env, "java/lang/IllegalArgumentException",
                               result.error.empty() ? "DFF collision pipeline rejected the input."
                                                    : result.error.c_str());
            return nullptr;
        }

        constexpr std::size_t kPacketHeaderBytes = 48U;
        if (result.col_bytes.size() >
            static_cast<std::size_t>(std::numeric_limits<jsize>::max()) - kPacketHeaderBytes) {
            throwJavaException(env, "java/lang/IllegalStateException",
                               "Generated COL packet exceeds the JNI byte-array limit.");
            return nullptr;
        }

        std::vector<jbyte> packet;
        packet.reserve(kPacketHeaderBytes + result.col_bytes.size());
        packet.push_back(static_cast<jbyte>('C'));
        packet.push_back(static_cast<jbyte>('G'));
        packet.push_back(static_cast<jbyte>('D'));
        packet.push_back(static_cast<jbyte>('1'));
        append_u32(packet, 1U);
        append_u32(packet, result.input_vertices);
        append_u32(packet, result.input_triangles);
        append_u32(packet, result.generated_spheres);
        append_u32(packet, result.generated_boxes);
        append_u32(packet, result.generated_faces);
        append_u32(packet, static_cast<std::uint32_t>(result.col_bytes.size()));
        append_u32(packet, result.geometry_count);
        append_u32(packet, result.atomic_count);
        append_u32(packet, result.validation_level);
        append_u32(packet, result.validation_status);
        for (const std::uint8_t value : result.col_bytes) {
            packet.push_back(static_cast<jbyte>(value));
        }

        jbyteArray output = env->NewByteArray(static_cast<jsize>(packet.size()));
        if (output == nullptr || env->ExceptionCheck()) return nullptr;
        env->SetByteArrayRegion(output, 0, static_cast<jsize>(packet.size()), packet.data());
        if (env->ExceptionCheck()) return nullptr;
        return output;
    } catch (const std::bad_alloc&) {
        throwJavaException(env, "java/lang/OutOfMemoryError",
                           "Unable to allocate DFF processing buffers.");
        return nullptr;
    } catch (const std::exception& error) {
        throwJavaException(env, "java/lang/IllegalStateException", error.what());
        return nullptr;
    } catch (...) {
        throwJavaException(env, "java/lang/IllegalStateException",
                           "Unknown DFF processing failure.");
        return nullptr;
    }
}
