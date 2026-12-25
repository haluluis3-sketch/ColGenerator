#include <jni.h>
#include <string>

#include "colgen/canonical_geometry.hpp"
#include "colgen/status_and_error.hpp"
#include "colgen/types.hpp"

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
    jstring jModelName
) {
    if (env == nullptr || jModelName == nullptr) {
        return JNI_FALSE;
    }

    const char* rawChars = env->GetStringUTFChars(jModelName, nullptr);
    if (rawChars == nullptr) {
        return JNI_FALSE;
    }

    colgen::CanonicalGeometry geom;
    geom.model_name = rawChars;
    geom.geometry_kind = colgen::GeometryKind::IncompleteGeometry;
    geom.validation_status = colgen::ValidationStatus::Unsupported;
    geom.validation_level = colgen::ValidationLevel::L1_BinaryIntegrity;

    env->ReleaseStringUTFChars(jModelName, rawChars);

    if (env->ExceptionCheck()) {
        return JNI_FALSE;
    }

    return geom.model_name.empty() ? JNI_FALSE : JNI_TRUE;
}

}  // extern "C"