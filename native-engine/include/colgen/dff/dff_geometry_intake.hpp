#pragma once

#include "colgen/geometry_lifecycle.hpp"
#include "colgen/dff/dff_document_model.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace colgen::dff {

struct DffGeometryIntakeResult {
    bool ok = false;
    std::string error;
    std::shared_ptr<const geometry::SourceGeometry> source;
    // Keep only lightweight scene metadata here. The decoded Geometry payloads
    // are projected into SourceGeometry and are not duplicated in this result.
    std::vector<Frame> frames;
    std::vector<Atomic> atomics;
    std::uint32_t geometry_count = 0;
    std::uint32_t atomic_count = 0;
};

// Creates the immutable M1 source snapshot directly from the bounded DFF
// decoder. Geometry vertices remain in RenderWare Geometry-local space;
// GeometryRef and AtomicRef preserve source indices and range ownership.
[[nodiscard]] DffGeometryIntakeResult intake_dff_geometry(
    std::span<const std::uint8_t> bytes,
    const std::string& source_name,
    const ParseLimits& parse_limits = {},
    const GeometryLimits& geometry_limits = {},
    const DocumentLimits& document_limits = {}
);

}  // namespace colgen::dff
