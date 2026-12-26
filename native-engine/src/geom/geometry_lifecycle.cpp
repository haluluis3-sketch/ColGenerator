#include "colgen/geometry_lifecycle.hpp"

#include <array>
#include <bit>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace colgen::geometry {
namespace {

class Sha256 {
public:
    void update(const void* data, std::size_t size) {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        total_bytes_ += static_cast<std::uint64_t>(size);
        while (size > 0) {
            const std::size_t count = size < block_.size() - used_ ? size : block_.size() - used_;
            std::memcpy(block_.data() + used_, bytes, count);
            used_ += count;
            bytes += count;
            size -= count;
            if (used_ == block_.size()) {
                transform(block_.data());
                used_ = 0;
            }
        }
    }

    template <typename UInt>
    void integer(UInt value) {
        std::uint64_t bits = static_cast<std::uint64_t>(value);
        std::array<std::uint8_t, sizeof(UInt)> encoded{};
        for (std::size_t i = 0; i < encoded.size(); ++i) {
            encoded[i] = static_cast<std::uint8_t>(bits & 0xffu);
            bits >>= 8u;
        }
        update(encoded.data(), encoded.size());
    }

    void string(const std::string& value) {
        integer(static_cast<std::uint64_t>(value.size()));
        update(value.data(), value.size());
    }

    void real(double value) {
        integer(std::bit_cast<std::uint64_t>(value));
    }

    std::string finish() {
        const std::uint64_t bit_length = total_bytes_ * 8u;
        const std::uint8_t marker = 0x80u;
        update(&marker, 1);
        const std::uint8_t zero = 0;
        while (used_ != 56) update(&zero, 1);

        std::array<std::uint8_t, 8> encoded_length{};
        for (std::size_t i = 0; i < encoded_length.size(); ++i) {
            encoded_length[7 - i] = static_cast<std::uint8_t>((bit_length >> (i * 8u)) & 0xffu);
        }
        update(encoded_length.data(), encoded_length.size());

        char output[65]{};
        for (std::size_t i = 0; i < state_.size(); ++i) {
            std::snprintf(output + i * 8, 9, "%08x", state_[i]);
        }
        return output;
    }

private:
    static constexpr std::array<std::uint32_t, 64> k = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };

    static std::uint32_t rotate_right(std::uint32_t value, unsigned amount) {
        return (value >> amount) | (value << (32u - amount));
    }

    void transform(const std::uint8_t* block) {
        std::array<std::uint32_t, 64> words{};
        for (std::size_t i = 0; i < 16; ++i) {
            const std::size_t offset = i * 4;
            words[i] = (static_cast<std::uint32_t>(block[offset]) << 24u) |
                       (static_cast<std::uint32_t>(block[offset + 1]) << 16u) |
                       (static_cast<std::uint32_t>(block[offset + 2]) << 8u) |
                       static_cast<std::uint32_t>(block[offset + 3]);
        }
        for (std::size_t i = 16; i < words.size(); ++i) {
            const auto s0 = rotate_right(words[i - 15], 7) ^
                            rotate_right(words[i - 15], 18) ^ (words[i - 15] >> 3u);
            const auto s1 = rotate_right(words[i - 2], 17) ^
                            rotate_right(words[i - 2], 19) ^ (words[i - 2] >> 10u);
            words[i] = words[i - 16] + s0 + words[i - 7] + s1;
        }

        auto a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        auto e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (std::size_t i = 0; i < words.size(); ++i) {
            const auto s1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^ rotate_right(e, 25);
            const auto choice = (e & f) ^ (~e & g);
            const auto temp1 = h + s1 + choice + k[i] + words[i];
            const auto s0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^ rotate_right(a, 22);
            const auto majority = (a & b) ^ (a & c) ^ (b & c);
            const auto temp2 = s0 + majority;
            h = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }

        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }

    std::array<std::uint32_t, 8> state_ = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    std::array<std::uint8_t, 64> block_{};
    std::size_t used_ = 0;
    std::uint64_t total_bytes_ = 0;
};

void hash_vec3(Sha256& hash, const Vec3d& value) {
    hash.real(value.x);
    hash.real(value.y);
    hash.real(value.z);
}

std::string revision_id(std::uint64_t revision, const std::string& fingerprint,
                        CoordinateSpace coordinate_space, TransformState transform_state) {
    char prefix[24]{};
    std::snprintf(prefix, sizeof(prefix), "rev-%08llx-",
                  static_cast<unsigned long long>(revision));
    return std::string(prefix) + fingerprint + "-" +
           std::to_string(static_cast<unsigned>(coordinate_space)) + "-" +
           std::to_string(static_cast<unsigned>(transform_state));
}

class JsonParser {
public:
    explicit JsonParser(const std::string& input) : text_(input) {}

    bool parse_root_object() {
        skip();
        if (!parse_object(0)) return false;
        skip();
        return position_ == text_.size();
    }

private:
    void skip() {
        while (position_ < text_.size() &&
               (text_[position_] == ' ' || text_[position_] == '\n' ||
                text_[position_] == '\r' || text_[position_] == '\t')) {
            ++position_;
        }
    }

    bool consume(char expected) {
        skip();
        if (position_ >= text_.size() || text_[position_] != expected) return false;
        ++position_;
        return true;
    }

    bool parse_string() {
        if (!consume('"')) return false;
        while (position_ < text_.size()) {
            const auto ch = static_cast<unsigned char>(text_[position_++]);
            if (ch == '"') return true;
            if (ch < 0x20u) return false;
            if (ch == '\\') {
                if (position_ >= text_.size()) return false;
                const char escaped = text_[position_++];
                if (escaped == 'u') {
                    for (int i = 0; i < 4; ++i) {
                        if (position_ >= text_.size() ||
                            !std::isxdigit(static_cast<unsigned char>(text_[position_++]))) return false;
                    }
                } else if (escaped != '"' && escaped != '\\' && escaped != '/' &&
                           escaped != 'b' && escaped != 'f' && escaped != 'n' &&
                           escaped != 'r' && escaped != 't') {
                    return false;
                }
            }
        }
        return false;
    }

    bool parse_number() {
        if (position_ < text_.size() && text_[position_] == '-') ++position_;
        if (position_ >= text_.size()) return false;
        if (text_[position_] == '0') {
            ++position_;
        } else {
            if (text_[position_] < '1' || text_[position_] > '9') return false;
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') ++position_;
        }
        if (position_ < text_.size() && text_[position_] == '.') {
            ++position_;
            const auto digits = position_;
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') ++position_;
            if (digits == position_) return false;
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) ++position_;
            const auto digits = position_;
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') ++position_;
            if (digits == position_) return false;
        }
        return true;
    }

    bool parse_literal(const char* literal) {
        const std::size_t length = std::strlen(literal);
        if (text_.compare(position_, length, literal) != 0) return false;
        position_ += length;
        return true;
    }

    bool parse_value(unsigned depth) {
        if (depth > 128) return false;
        skip();
        if (position_ >= text_.size()) return false;
        const char ch = text_[position_];
        if (ch == '"') return parse_string();
        if (ch == '{') return parse_object(depth + 1);
        if (ch == '[') return parse_array(depth + 1);
        if (ch == 't') return parse_literal("true");
        if (ch == 'f') return parse_literal("false");
        if (ch == 'n') return parse_literal("null");
        if (ch == '-' || (ch >= '0' && ch <= '9')) return parse_number();
        return false;
    }

    bool parse_object(unsigned depth) {
        if (depth > 128 || !consume('{')) return false;
        skip();
        if (consume('}')) return true;
        do {
            if (!parse_string() || !consume(':') || !parse_value(depth + 1)) return false;
            skip();
            if (consume('}')) return true;
        } while (consume(','));
        return false;
    }

    bool parse_array(unsigned depth) {
        if (depth > 128 || !consume('[')) return false;
        skip();
        if (consume(']')) return true;
        do {
            if (!parse_value(depth + 1)) return false;
            skip();
            if (consume(']')) return true;
        } while (consume(','));
        return false;
    }

    const std::string& text_;
    std::size_t position_ = 0;
};

bool is_valid_sha256_hex(const std::string& digest) {
    if (digest.size() != 64) return false;
    for (const unsigned char ch : digest) {
        if (!std::isxdigit(ch)) return false;
    }
    return true;
}

bool is_valid_parameters_object(const std::string& json) {
    return JsonParser(json).parse_root_object();
}

std::string operation_id_for(const WorkingGeometry& working, const OperationRecord& record,
                             std::uint64_t sequence) {
    Sha256 hash;
    hash.string(working.source_id);
    hash.integer(sequence);
    hash.integer(static_cast<std::uint8_t>(record.kind));
    hash.string(record.operation_name);
    hash.string(record.parameters_json);
    hash.string(record.input_fingerprint);
    hash.string(record.output_fingerprint);
    hash.integer(static_cast<std::uint8_t>(record.coordinate_space_before));
    hash.integer(static_cast<std::uint8_t>(record.transform_state_before));
    hash.integer(static_cast<std::uint8_t>(record.coordinate_space_after));
    hash.integer(static_cast<std::uint8_t>(record.transform_state_after));
    hash.integer(static_cast<std::uint8_t>(record.validation_status));
    hash.integer(static_cast<std::uint8_t>(record.validation_level));
    return "op-" + hash.finish();
}

bool valid_provenance_chain(const WorkingGeometry& working) {
    if (static_cast<std::uint8_t>(working.coordinate_space) > static_cast<std::uint8_t>(CoordinateSpace::CollisionLocal) ||
        static_cast<std::uint8_t>(working.transform_state) > static_cast<std::uint8_t>(TransformState::MirroredApplied) ||
        working.source_id.empty() || working.revision_id.empty() ||
        working.content_fingerprint.empty() ||
        compute_geometry_fingerprint(working.geometry) != working.content_fingerprint) {
        return false;
    }

    if (working.operation_history.empty()) {
        return working.revision_id == revision_id(0, working.content_fingerprint,
            working.coordinate_space, working.transform_state);
    }

    std::string expected_fingerprint = working.operation_history.front().input_fingerprint;
    CoordinateSpace expected_space = working.operation_history.front().coordinate_space_before;
    TransformState expected_transform = working.operation_history.front().transform_state_before;
    if (expected_fingerprint.empty()) return false;
    std::string expected_revision = revision_id(0, expected_fingerprint, expected_space, expected_transform);

    for (std::size_t i = 0; i < working.operation_history.size(); ++i) {
        const auto& record = working.operation_history[i];
        const auto sequence = static_cast<std::uint64_t>(i) + 1u;
        if (static_cast<std::uint8_t>(record.coordinate_space_before) > static_cast<std::uint8_t>(CoordinateSpace::CollisionLocal) ||
            static_cast<std::uint8_t>(record.coordinate_space_after) > static_cast<std::uint8_t>(CoordinateSpace::CollisionLocal) ||
            static_cast<std::uint8_t>(record.transform_state_before) > static_cast<std::uint8_t>(TransformState::MirroredApplied) ||
            static_cast<std::uint8_t>(record.transform_state_after) > static_cast<std::uint8_t>(TransformState::MirroredApplied) ||
            static_cast<std::uint8_t>(record.kind) > static_cast<std::uint8_t>(OperationKind::CollisionBuild) ||
            static_cast<std::uint8_t>(record.validation_status) > static_cast<std::uint8_t>(ValidationStatus::EngineVerified) ||
            static_cast<std::uint8_t>(record.validation_level) > static_cast<std::uint8_t>(ValidationLevel::L5_RuntimeCompatibility) ||
            record.operation_name.empty() || !is_valid_parameters_object(record.parameters_json) ||
            record.input_fingerprint != expected_fingerprint ||
            record.revision_before != expected_revision ||
            record.coordinate_space_before != expected_space ||
            record.transform_state_before != expected_transform ||
            record.operation_id != operation_id_for(working, record, sequence) ||
            record.revision_after != revision_id(sequence, record.output_fingerprint,
                record.coordinate_space_after, record.transform_state_after)) {
            return false;
        }
        expected_fingerprint = record.output_fingerprint;
        expected_revision = record.revision_after;
        expected_space = record.coordinate_space_after;
        expected_transform = record.transform_state_after;
    }

    return expected_fingerprint == working.content_fingerprint &&
           expected_revision == working.revision_id &&
           expected_space == working.coordinate_space &&
           expected_transform == working.transform_state;
}

}  // namespace

SourceGeometry::SourceGeometry(std::shared_ptr<const CanonicalGeometry> geometry,
                               SourceDescriptor descriptor,
                               std::string source_id,
                               std::string content_fingerprint)
    : geometry_(std::move(geometry)),
      descriptor_(std::move(descriptor)),
      source_id_(std::move(source_id)),
      content_fingerprint_(std::move(content_fingerprint)) {}

std::string compute_sha256_hex(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr && size != 0) return {};
    Sha256 hash;
    if (size != 0) hash.update(data, size);
    return hash.finish();
}

std::string compute_geometry_fingerprint(const CanonicalGeometry& geometry) {
    Sha256 hash;
    hash.string(geometry.model_name);
    hash.integer(static_cast<std::uint8_t>(geometry.geometry_kind));
    hash.integer(static_cast<std::uint8_t>(geometry.object_category));
    hash.integer(static_cast<std::uint8_t>(geometry.validation_status));
    hash.integer(static_cast<std::uint8_t>(geometry.validation_level));

    hash.integer(static_cast<std::uint64_t>(geometry.vertices.size()));
    for (const auto& vertex : geometry.vertices) hash_vec3(hash, vertex);
    hash.integer(static_cast<std::uint64_t>(geometry.normals.size()));
    for (const auto& normal : geometry.normals) hash_vec3(hash, normal);

    hash.integer(static_cast<std::uint64_t>(geometry.uv_sets.size()));
    for (const auto& uv_set : geometry.uv_sets) {
        hash.integer(static_cast<std::uint64_t>(uv_set.size()));
        for (const float value : uv_set) hash.real(value);
    }
    hash.integer(static_cast<std::uint64_t>(geometry.vertex_colors_rgba.size()));
    for (const std::uint8_t value : geometry.vertex_colors_rgba) hash.integer(value);

    hash.integer(static_cast<std::uint64_t>(geometry.triangles.size()));
    for (const auto& triangle : geometry.triangles) {
        hash.integer(triangle.i0);
        hash.integer(triangle.i1);
        hash.integer(triangle.i2);
    }
    hash.integer(static_cast<std::uint64_t>(geometry.triangle_material_indices.size()));
    for (const auto material : geometry.triangle_material_indices) hash.integer(material);
    hash.integer(static_cast<std::uint64_t>(geometry.triangle_component_ids.size()));
    for (const auto component : geometry.triangle_component_ids) hash.integer(component);

    hash.integer(static_cast<std::uint64_t>(geometry.frames.size()));
    for (const auto& frame : geometry.frames) {
        hash.integer(frame.frame_id);
        hash.integer(frame.parent_frame_id);
        hash.string(frame.name);
        for (const double value : frame.local_transform.m) hash.real(value);
        for (const double value : frame.world_transform.m) hash.real(value);
        hash.integer(static_cast<std::uint8_t>(frame.negative_determinant));
        hash.integer(frame.source_flags);
        for (const std::uint32_t bits : frame.source_transform_bits) hash.integer(bits);
        hash.integer(static_cast<std::uint8_t>(frame.source_transform_finite));
        hash.integer(frame.first_non_finite_component);
        hash.integer(frame.first_non_finite_bits);
    }

    hash.integer(static_cast<std::uint64_t>(geometry.geometries.size()));
    for (const auto& geometry_ref : geometry.geometries) {
        hash.integer(geometry_ref.geometry_index);
        hash.integer(geometry_ref.first_vertex);
        hash.integer(geometry_ref.vertex_count);
        hash.integer(geometry_ref.first_triangle);
        hash.integer(geometry_ref.triangle_count);
        hash.integer(geometry_ref.source_chunk_offset);
        hash.integer(geometry_ref.first_source_plugin);
        hash.integer(geometry_ref.source_plugin_count);
        hash.integer(geometry_ref.renderware_flags);
        hash.integer(geometry_ref.first_uv_set);
        hash.integer(geometry_ref.first_color_byte);
        hash.integer(geometry_ref.color_byte_count);
        hash.integer(geometry_ref.first_material);
        hash.integer(geometry_ref.material_count);
        hash.integer(geometry_ref.first_material_slot);
        hash.integer(geometry_ref.material_slot_count);
        hash.integer(geometry_ref.first_struct_triangle);
        hash.integer(geometry_ref.struct_triangle_count);
        hash.integer(geometry_ref.first_bin_mesh_triangle);
        hash.integer(geometry_ref.bin_mesh_triangle_count);
        hash.integer(geometry_ref.first_bin_mesh_split);
        hash.integer(geometry_ref.bin_mesh_split_count);
        hash.integer(geometry_ref.bin_mesh_face_type);
        hash.integer(geometry_ref.morph_target_count);
        for (const double value : geometry_ref.morph_target_sphere) hash.real(value);
        hash.integer(static_cast<std::uint8_t>(geometry_ref.has_positions));
        hash.integer(static_cast<std::uint8_t>(geometry_ref.has_normals));
        hash.integer(static_cast<std::uint8_t>(geometry_ref.has_bin_mesh));
        hash.integer(static_cast<std::uint8_t>(geometry_ref.bin_mesh_indices_present));
        hash.integer(geometry_ref.uv_set_count);
        hash.integer(static_cast<std::uint8_t>(geometry_ref.has_vertex_colors));
    }

    hash.integer(static_cast<std::uint64_t>(geometry.source_plugins.size()));
    for (const auto& plugin : geometry.source_plugins) {
        hash.integer(plugin.geometry_index);
        hash.integer(plugin.plugin_id);
        hash.integer(plugin.source_chunk_offset);
        hash.integer(plugin.payload_size);
        hash.integer(static_cast<std::uint8_t>(plugin.decode_state));
        hash.string(plugin.payload_sha256);
    }

    hash.integer(static_cast<std::uint64_t>(geometry.atomics.size()));
    for (const auto& atomic : geometry.atomics) {
        hash.integer(atomic.atomic_index);
        hash.integer(atomic.frame_id);
        hash.integer(atomic.geometry_index);
        hash.integer(atomic.source_flags);
        hash.integer(atomic.source_reserved);
    }

    hash.integer(static_cast<std::uint64_t>(geometry.materials.size()));
    for (const auto& material : geometry.materials) {
        hash.integer(material.material_index);
        hash.integer(material.source_geometry_index);
        hash.integer(material.source_definition_index);
        hash.integer(material.renderware_flags);
        hash.integer(material.source_reserved);
        hash.integer(material.textured_marker);
        for (const std::uint8_t value : material.color_rgba) hash.integer(value);
        hash.integer(static_cast<std::uint8_t>(material.textured));
        hash.real(material.ambient);
        hash.real(material.specular);
        hash.real(material.diffuse);
        hash.string(material.texture_name);
        hash.integer(static_cast<std::uint8_t>(material.has_alpha));
    }

    hash.integer(static_cast<std::uint64_t>(geometry.material_slot_to_definition.size()));
    for (const std::uint32_t value : geometry.material_slot_to_definition) hash.integer(value);

    const auto hash_source_triangles = [&hash](const std::vector<SourceTriangleRef>& triangles) {
        hash.integer(static_cast<std::uint64_t>(triangles.size()));
        for (const auto& triangle : triangles) {
            hash.integer(triangle.geometry_index);
            hash.integer(triangle.vertex0);
            hash.integer(triangle.vertex1);
            hash.integer(triangle.vertex2);
            hash.integer(triangle.material_slot);
            hash.integer(triangle.material_definition);
        }
    };
    hash_source_triangles(geometry.source_struct_triangles);
    hash_source_triangles(geometry.source_bin_mesh_triangles);

    hash.integer(static_cast<std::uint64_t>(geometry.triangle_material_slots.size()));
    for (const std::uint32_t value : geometry.triangle_material_slots) hash.integer(value);
    hash.integer(static_cast<std::uint64_t>(geometry.triangle_material_local_definitions.size()));
    for (const std::uint32_t value : geometry.triangle_material_local_definitions) hash.integer(value);
    hash.integer(static_cast<std::uint64_t>(geometry.bin_mesh_indices.size()));
    for (const std::uint32_t value : geometry.bin_mesh_indices) hash.integer(value);
    hash.integer(static_cast<std::uint64_t>(geometry.bin_mesh_splits.size()));
    for (const auto& split : geometry.bin_mesh_splits) {
        hash.integer(split.geometry_index);
        hash.integer(split.material_slot);
        hash.integer(split.material_definition);
        hash.integer(split.face_type);
        hash.integer(split.first_index);
        hash.integer(split.index_count);
        hash.integer(split.declared_index_count);
    }

    hash.integer(static_cast<std::uint8_t>(geometry.bounds_aabb.valid));
    if (geometry.bounds_aabb.valid) {
        hash_vec3(hash, geometry.bounds_aabb.min);
        hash_vec3(hash, geometry.bounds_aabb.max);
    }
    hash.integer(static_cast<std::uint8_t>(geometry.bounds_sphere.valid));
    if (geometry.bounds_sphere.valid) {
        hash_vec3(hash, geometry.bounds_sphere.center);
        hash.real(geometry.bounds_sphere.radius);
    }

    const auto& topology = geometry.topology;
    hash.integer(static_cast<std::uint8_t>(topology.has_degenerate_triangles));
    hash.integer(static_cast<std::uint8_t>(topology.has_invalid_indices));
    hash.integer(static_cast<std::uint8_t>(topology.has_duplicate_vertices));
    hash.integer(static_cast<std::uint8_t>(topology.has_open_boundaries));
    hash.integer(static_cast<std::uint8_t>(topology.has_non_manifold_edges));
    hash.integer(static_cast<std::uint8_t>(topology.has_self_intersections));
    hash.integer(topology.connected_component_count);
    hash.integer(static_cast<std::uint64_t>(topology.protected_openings.size()));
    for (const auto& opening : topology.protected_openings) {
        hash.string(opening.opening_id);
        hash.integer(static_cast<std::uint8_t>(opening.bounds.valid));
        if (opening.bounds.valid) {
            hash_vec3(hash, opening.bounds.min);
            hash_vec3(hash, opening.bounds.max);
        }
        hash.real(opening.min_clearance);
        hash.integer(static_cast<std::uint8_t>(opening.ambiguous));
        hash.integer(static_cast<std::uint8_t>(opening.status));
    }

    hash.integer(static_cast<std::uint64_t>(geometry.geometric_facts.size()));
    for (const auto& fact : geometry.geometric_facts) {
        hash.string(fact.fact_id);
        hash.string(fact.description);
    }
    hash.integer(static_cast<std::uint64_t>(geometry.functional_inferences.size()));
    for (const auto& inference : geometry.functional_inferences) {
        hash.string(inference.inference_id);
        hash.real(inference.confidence);
        hash.string(inference.rationale);
    }

    hash.string(geometry.traceability.source_name);
    hash.integer(geometry.traceability.rw_version);
    hash.integer(geometry.traceability.chunk_offset);
    hash.string(geometry.traceability.decision_note);
    return hash.finish();
}

SourceGeometry make_source_geometry(CanonicalGeometry geometry, SourceDescriptor descriptor) {
    if (!descriptor.source_content_sha256.empty() && !is_valid_sha256_hex(descriptor.source_content_sha256)) {
        throw std::invalid_argument("Source content SHA-256 must be empty or exactly 64 hexadecimal characters");
    }
    for (char& ch : descriptor.source_content_sha256) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    const std::string fingerprint = compute_geometry_fingerprint(geometry);
    Sha256 identity;
    identity.string(fingerprint);
    identity.string(descriptor.source_name);
    identity.string(descriptor.source_content_sha256);
    identity.integer(descriptor.source_byte_size);
    identity.integer(descriptor.rw_version);
    const std::string source_id = "src-" + identity.finish();

    auto immutable = std::make_shared<const CanonicalGeometry>(std::move(geometry));
    return SourceGeometry(std::move(immutable), std::move(descriptor), source_id, fingerprint);
}

WorkingGeometry make_working_geometry(const SourceGeometry& source, CoordinateSpace coordinate_space) {
    WorkingGeometry working{};
    working.geometry = source.geometry();
    working.source_id = source.source_id();
    working.content_fingerprint = source.content_fingerprint();
    working.coordinate_space = coordinate_space;
    working.transform_state = TransformState::Unresolved;
    working.revision_id = revision_id(0, working.content_fingerprint,
                                      working.coordinate_space, working.transform_state);
    working.latest_validation.status = working.geometry.validation_status;
    working.latest_validation.level = working.geometry.validation_level;
    return working;
}

bool append_operation(WorkingGeometry& working, OperationKind kind,
                      const std::string& operation_name, const std::string& parameters_json,
                      CanonicalGeometry output_geometry, const DiagnosticLog& validation,
                      std::string* error, std::optional<CoordinateSpace> coordinate_space_after,
                      std::optional<TransformState> transform_state_after) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };

    if (static_cast<std::uint8_t>(kind) > static_cast<std::uint8_t>(OperationKind::CollisionBuild)) {
        return fail("Operation kind is outside the supported enum range");
    }
    if (operation_name.empty() || operation_name.size() > 256) return fail("Operation name must contain 1..256 bytes");
    if (parameters_json.size() > 65536) return fail("Operation parameters exceed the 64 KiB limit");
    if (!is_valid_parameters_object(parameters_json)) {
        return fail("Operation parameters must be a valid JSON object");
    }
    if (!valid_provenance_chain(working)) {
        return fail("Working geometry provenance or revision chain is inconsistent");
    }
    if (validation.status != output_geometry.validation_status ||
        validation.level != output_geometry.validation_level) {
        return fail("Validation summary does not match output geometry validation metadata");
    }

    const CoordinateSpace next_coordinate_space = coordinate_space_after.value_or(working.coordinate_space);
    const TransformState next_transform_state = transform_state_after.value_or(working.transform_state);
    if (static_cast<std::uint8_t>(next_coordinate_space) > static_cast<std::uint8_t>(CoordinateSpace::CollisionLocal) ||
        static_cast<std::uint8_t>(next_transform_state) > static_cast<std::uint8_t>(TransformState::MirroredApplied)) {
        return fail("Processing state is outside the supported enum range");
    }
    DiagnosticLog next_validation = validation;
    const std::string output_fingerprint = compute_geometry_fingerprint(output_geometry);
    const auto sequence = static_cast<std::uint64_t>(working.operation_history.size()) + 1u;

    OperationRecord record{};
    record.kind = kind;
    record.operation_name = operation_name;
    record.parameters_json = parameters_json;
    record.input_fingerprint = working.content_fingerprint;
    record.output_fingerprint = output_fingerprint;
    record.revision_before = working.revision_id;
    record.revision_after = revision_id(sequence, output_fingerprint,
                                        next_coordinate_space, next_transform_state);
    record.validation_status = validation.status;
    record.validation_level = validation.level;
    record.coordinate_space_before = working.coordinate_space;
    record.transform_state_before = working.transform_state;
    record.coordinate_space_after = next_coordinate_space;
    record.transform_state_after = next_transform_state;
    record.operation_id = operation_id_for(working, record, sequence);

    try {
        working.operation_history.reserve(working.operation_history.size() + 1);
    } catch (...) {
        return fail("Unable to reserve operation history storage");
    }

    working.geometry = std::move(output_geometry);
    working.content_fingerprint = output_fingerprint;
    working.revision_id = record.revision_after;
    working.latest_validation = std::move(next_validation);
    working.coordinate_space = next_coordinate_space;
    working.transform_state = next_transform_state;
    working.operation_history.push_back(std::move(record));
    if (error != nullptr) error->clear();
    return true;
}

std::optional<CollisionGeometry> make_collision_geometry(
    const WorkingGeometry& working, ValidationStatus validation_status,
    ValidationLevel validation_level) {
    if (!valid_provenance_chain(working) || working.geometry.vertices.empty() ||
        working.geometry.triangles.empty() || working.operation_history.empty() ||
        working.coordinate_space != CoordinateSpace::ModelLocal ||
        (working.transform_state != TransformState::Applied &&
         working.transform_state != TransformState::MirroredApplied)) {
        return std::nullopt;
    }

    const auto& final_operation = working.operation_history.back();
    if (final_operation.kind != OperationKind::Validation ||
        final_operation.validation_status != validation_status ||
        final_operation.validation_level != validation_level ||
        final_operation.input_fingerprint != working.content_fingerprint ||
        final_operation.output_fingerprint != working.content_fingerprint) {
        return std::nullopt;
    }
    if (validation_status != working.latest_validation.status ||
        validation_level != working.latest_validation.level ||
        validation_status != working.geometry.validation_status ||
        validation_level != working.geometry.validation_level) {
        return std::nullopt;
    }
    if (validation_status != ValidationStatus::Valid &&
        validation_status != ValidationStatus::ValidWithWarnings &&
        validation_status != ValidationStatus::EngineVerified) {
        return std::nullopt;
    }

    return CollisionGeometry{
        working.geometry,
        working.source_id,
        working.revision_id,
        working.content_fingerprint,
        validation_status,
        validation_level,
        working.coordinate_space,
        working.transform_state,
        working.operation_history
    };
}

}  // namespace colgen::geometry
