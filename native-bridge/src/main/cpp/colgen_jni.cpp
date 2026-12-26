#include <jni.h>

#include <cstdint>
#include <limits>
#include <exception>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

#include "colgen/canonical_geometry.hpp"
#include "colgen/geometry_reconstruction.hpp"
#include "colgen/structural_analysis.hpp"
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

JNIEXPORT jdoubleArray JNICALL
Java_com_colgenerator_nativebridge_NativeEngineBridge_nativeAnalyzeGeometry(
    JNIEnv* env,
    jobject /* thiz */,
    jstring j_model_name,
    jdoubleArray j_vertices,
    jintArray j_triangle_indices
) {
    if (env == nullptr) {
        return nullptr;
    }
    if (j_model_name == nullptr || j_vertices == nullptr || j_triangle_indices == nullptr) {
        throwJavaException(env, "java/lang/IllegalArgumentException",
                           "Geometry name, vertices, and triangle indices must not be null.");
        return nullptr;
    }

    ScopedUtfChars model_name_chars(env, j_model_name);
    if (model_name_chars.get() == nullptr || env->ExceptionCheck()) {
        return nullptr;
    }
    if (model_name_chars.get()[0] == '\\0') {
        throwJavaException(env, "java/lang/IllegalArgumentException", "Geometry model name must not be blank.");
        return nullptr;
    }

    try {
        const jsize vertex_value_count = env->GetArrayLength(j_vertices);
        const jsize index_count = env->GetArrayLength(j_triangle_indices);
        if (env->ExceptionCheck()) return nullptr;

        if (vertex_value_count % 3 != 0 || index_count % 3 != 0) {
            throwJavaException(env, "java/lang/IllegalArgumentException",
                               "Vertex and triangle arrays must contain complete XYZ and index triples.");
            return nullptr;
        }
        if (vertex_value_count > 3'000'000 || index_count > 6'000'000) {
            throwJavaException(env, "java/lang/IllegalArgumentException",
                               "Geometry input exceeds the JNI safety limits.");
            return nullptr;
        }

        std::vector<jdouble> coordinates(static_cast<std::size_t>(vertex_value_count));
        std::vector<jint> indices(static_cast<std::size_t>(index_count));
        if (vertex_value_count > 0) {
            env->GetDoubleArrayRegion(j_vertices, 0, vertex_value_count, coordinates.data());
            if (env->ExceptionCheck()) return nullptr;
        }
        if (index_count > 0) {
            env->GetIntArrayRegion(j_triangle_indices, 0, index_count, indices.data());
            if (env->ExceptionCheck()) return nullptr;
        }

        colgen::CanonicalGeometry input{};
        input.model_name = model_name_chars.get();
        input.geometry_kind = colgen::GeometryKind::StandardGeometry;
        input.vertices.reserve(coordinates.size() / 3);
        for (std::size_t i = 0; i < coordinates.size(); i += 3) {
            input.vertices.push_back({coordinates[i], coordinates[i + 1], coordinates[i + 2]});
        }
        input.triangles.reserve(indices.size() / 3);
        for (std::size_t i = 0; i < indices.size(); i += 3) {
            if (indices[i] < 0 || indices[i + 1] < 0 || indices[i + 2] < 0) {
                throwJavaException(env, "java/lang/IllegalArgumentException",
                                   "Triangle indices must be non-negative.");
                return nullptr;
            }
            input.triangles.push_back({
                static_cast<std::uint32_t>(indices[i]),
                static_cast<std::uint32_t>(indices[i + 1]),
                static_cast<std::uint32_t>(indices[i + 2])
            });
        }

        const auto reconstruction = colgen::geom::reconstruct_geometry(input);
        colgen::spatial::StructuralAnalysisResult structural{};
        if (reconstruction.reconstructed_ok) {
            structural = colgen::spatial::analyze_structural_geometry(reconstruction.geometry);
        }

        constexpr jsize result_size = 27;
        const auto& bounds = reconstruction.geometry.bounds_aabb;
        double min_clearance = -1.0;
        double max_clearance = -1.0;
        for (const auto& opening : structural.protected_regions) {
            if (min_clearance < 0.0 || opening.min_clearance < min_clearance) {
                min_clearance = opening.min_clearance;
            }
            if (max_clearance < 0.0 || opening.min_clearance > max_clearance) {
                max_clearance = opening.min_clearance;
            }
        }

        const double result_values[result_size] = {
            1.0, // result schema version
            static_cast<double>(coordinates.size() / 3),
            static_cast<double>(indices.size() / 3),
            static_cast<double>(reconstruction.geometry.vertices.size()),
            static_cast<double>(reconstruction.valid_triangle_count),
            static_cast<double>(reconstruction.invalid_index_triangle_count),
            static_cast<double>(reconstruction.degenerate_triangle_count),
            static_cast<double>(reconstruction.zero_area_triangle_count),
            static_cast<double>(reconstruction.duplicate_vertex_count),
            static_cast<double>(reconstruction.boundary_edge_count),
            static_cast<double>(reconstruction.non_manifold_edge_count),
            static_cast<double>(reconstruction.geometry.topology.connected_component_count),
            static_cast<double>(structural.protected_regions.size()),
            static_cast<double>(reconstruction.diagnostics.status),
            static_cast<double>(reconstruction.diagnostics.level),
            reconstruction.reconstructed_ok && structural.ok ? 1.0 : 0.0,
            static_cast<double>(structural.diagnostics.status),
            bounds.valid ? 1.0 : 0.0,
            bounds.valid ? bounds.min.x : 0.0,
            bounds.valid ? bounds.min.y : 0.0,
            bounds.valid ? bounds.min.z : 0.0,
            bounds.valid ? bounds.max.x : 0.0,
            bounds.valid ? bounds.max.y : 0.0,
            bounds.valid ? bounds.max.z : 0.0,
            min_clearance,
            max_clearance,
            static_cast<double>(reconstruction.diagnostics.errors.size() +
                                structural.diagnostics.errors.size())
        };

        jdoubleArray result = env->NewDoubleArray(result_size);
        if (result == nullptr || env->ExceptionCheck()) return nullptr;
        env->SetDoubleArrayRegion(result, 0, result_size, result_values);
        if (env->ExceptionCheck()) return nullptr;
        return result;
    } catch (const std::bad_alloc&) {
        throwJavaException(env, "java/lang/OutOfMemoryError", "Unable to allocate native geometry buffers.");
        return nullptr;
    } catch (const std::exception& error) {
        throwJavaException(env, "java/lang/IllegalStateException", error.what());
        return nullptr;
    } catch (...) {
        throwJavaException(env, "java/lang/IllegalStateException", "Unknown native geometry analysis failure.");
        return nullptr;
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
