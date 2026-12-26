#pragma once

#include <algorithm>
#include <cstddef>
#include <cctype>
#include <optional>
#include <string_view>
#include <cstdint>
#include <string>
#include <vector>

#include "colgen/types.hpp"

namespace colgen {

// Named GTA SA surfinfo.dat entries. Unlisted IDs remain representable only
// through explicit extension work; this initial table covers common surfaces.
enum class GtaPhysicalSurfaceId : std::uint8_t {
    Default = 0,
    Tarmac = 1,
    TarmacDamaged = 2,
    TarmacReallyDamaged = 3,
    Pavement = 4,
    PavementDamaged = 5,
    Gravel = 6,
    ConcreteDamaged = 7,
    PaintedGround = 8,
    GrassShortLush = 9,
    WoodCrates = 42,
    WoodSolid = 43,
    WoodThin = 44,
    Glass = 45,
    GarageDoor = 50,
    ThickMetalPlate = 51,
    MetalGate = 54,
    MetalChainFence = 55,
    Girder = 56,
    Container = 58
};

struct RenderWareMaterialSurfaceOverride {
    std::uint32_t renderware_material_index = 0;
    GtaPhysicalSurfaceId physical_surface = GtaPhysicalSurfaceId::Default;
};

struct SurfaceClassificationConfig {
    ObjectCategory object_category = ObjectCategory::Unknown;
    GtaPhysicalSurfaceId default_surface = GtaPhysicalSurfaceId::Default;
    bool infer_from_texture_names = true;
    std::vector<RenderWareMaterialSurfaceOverride> material_overrides;
};

inline bool valid_physical_surface_id(GtaPhysicalSurfaceId id) noexcept {
    return static_cast<std::uint8_t>(id) <= 178U;
}

inline bool validate_surface_classification_config(
    const SurfaceClassificationConfig& config, std::string* reason = nullptr) {
    if (static_cast<std::uint8_t>(config.object_category) >
        static_cast<std::uint8_t>(ObjectCategory::Water)) {
        if (reason) *reason = "Object category value is outside the supported enum.";
        return false;
    }
    if (!valid_physical_surface_id(config.default_surface)) {
        if (reason) *reason = "Default GTA physical surface ID is outside surfinfo.dat range 0..178.";
        return false;
    }
    for (std::size_t i = 0; i < config.material_overrides.size(); ++i) {
        const auto& entry = config.material_overrides[i];
        if (!valid_physical_surface_id(entry.physical_surface)) {
            if (reason) *reason = "Material override contains a GTA physical surface ID outside 0..178.";
            return false;
        }
        for (std::size_t j = i + 1; j < config.material_overrides.size(); ++j) {
            if (entry.renderware_material_index ==
                config.material_overrides[j].renderware_material_index) {
                if (reason) *reason = "RenderWare material override keys must be unique.";
                return false;
            }
        }
    }
    return true;
}

inline std::optional<GtaPhysicalSurfaceId> infer_gta_physical_surface_from_texture(
    std::string_view texture_name, std::string_view texture_mask_name,
    ObjectCategory object_category) noexcept {
    const auto contains_ci = [](std::string_view value, std::string_view token) noexcept {
        if (token.empty() || value.size() < token.size()) return false;
        for (std::size_t start = 0; start + token.size() <= value.size(); ++start) {
            bool equal = true;
            for (std::size_t i = 0; i < token.size(); ++i) {
                const auto lhs = static_cast<unsigned char>(value[start + i]);
                const auto rhs = static_cast<unsigned char>(token[i]);
                if (std::tolower(lhs) != std::tolower(rhs)) {
                    equal = false;
                    break;
                }
            }
            if (equal) return true;
        }
        return false;
    };
    const auto has = [&](std::string_view token) noexcept {
        return contains_ci(texture_name, token) || contains_ci(texture_mask_name, token);
    };

    // Only high-signal texture tokens are inferred. Ambiguous names retain
    // the configured default surface; explicit material overrides always win.
    if (has("chainlink") || has("chain_link") ||
        (has("chain") && has("fence"))) return GtaPhysicalSurfaceId::MetalChainFence;
    if (has("metal_gate") || (has("gate") && (has("metal") || has("iron"))))
        return GtaPhysicalSurfaceId::MetalGate;
    if (has("wood_crate") || has("crate_wood") || has("wooden_crate"))
        return GtaPhysicalSurfaceId::WoodCrates;
    if (has("wood_thin") || has("thin_wood") || has("wood_plank") || has("plank"))
        return GtaPhysicalSurfaceId::WoodThin;
    if (has("glass") || has("window")) return GtaPhysicalSurfaceId::Glass;
    if (has("wood") || has("timber") || has("bark") || has("trunk"))
        return GtaPhysicalSurfaceId::WoodSolid;
    if (has("metal") || has("steel") || has("iron")) {
        return (has("fence") || object_category == ObjectCategory::Fence)
            ? GtaPhysicalSurfaceId::MetalChainFence
            : GtaPhysicalSurfaceId::ThickMetalPlate;
    }
    if (has("asphalt") || has("tarmac") || has("road"))
        return GtaPhysicalSurfaceId::Tarmac;
    if (has("pavement") || has("sidewalk")) return GtaPhysicalSurfaceId::Pavement;
    if (has("gravel")) return GtaPhysicalSurfaceId::Gravel;
    if (has("grass") || has("lawn")) return GtaPhysicalSurfaceId::GrassShortLush;
    if (has("concrete") || has("cement") || has("brick"))
        return GtaPhysicalSurfaceId::ConcreteDamaged;
    return std::nullopt;
}

inline GtaPhysicalSurfaceId resolve_gta_physical_surface(
    std::uint32_t renderware_material_index,
    const SurfaceClassificationConfig& config,
    std::string_view texture_name = {},
    std::string_view texture_mask_name = {}) noexcept {
    const auto found = std::find_if(
        config.material_overrides.begin(), config.material_overrides.end(),
        [renderware_material_index](const RenderWareMaterialSurfaceOverride& entry) {
            return entry.renderware_material_index == renderware_material_index;
        });
    if (found != config.material_overrides.end()) return found->physical_surface;
    if (config.infer_from_texture_names) {
        if (const auto inferred = infer_gta_physical_surface_from_texture(
                texture_name, texture_mask_name, config.object_category)) return *inferred;
    }
    return config.default_surface;
}

}  // namespace colgen
