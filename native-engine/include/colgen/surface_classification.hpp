#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace colgen {

// Describes the object's geometric/functional role. It is not a GTA surface ID
// and is never used as an implicit material-to-surface mapping.
enum class ObjectCategory : std::uint8_t {
    Unknown = 0,
    Ground,
    Road,
    Wall,
    Fence,
    Tree,
    Building,
    Prop,
    Vehicle,
    Water
};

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

inline GtaPhysicalSurfaceId resolve_gta_physical_surface(
    std::uint32_t renderware_material_index,
    const SurfaceClassificationConfig& config) noexcept {
    const auto found = std::find_if(
        config.material_overrides.begin(), config.material_overrides.end(),
        [renderware_material_index](const RenderWareMaterialSurfaceOverride& entry) {
            return entry.renderware_material_index == renderware_material_index;
        });
    return found == config.material_overrides.end()
        ? config.default_surface : found->physical_surface;
}

}  // namespace colgen
