#include "colgen/dff/dff_chunk_parser.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xffU));
}

std::vector<std::uint8_t> chunk(std::uint32_t type, const std::vector<std::uint8_t>& payload) {
    std::vector<std::uint8_t> out;
    append_u32(out, type);
    append_u32(out, static_cast<std::uint32_t>(payload.size()));
    append_u32(out, 0x1803ffffU);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

void append(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& value) {
    out.insert(out.end(), value.begin(), value.end());
}

bool expect(bool condition, const char* message) {
    if (!condition) std::cerr << "FAIL: " << message << '\n';
    return condition;
}

}  // namespace

int main() {
    bool ok = true;

    const auto structure = chunk(1U, {1U, 2U, 3U, 4U});
    const auto extension = chunk(3U, {});
    std::vector<std::uint8_t> clump_payload;
    append(clump_payload, structure);
    append(clump_payload, extension);
    const auto clump = chunk(16U, clump_payload);

    const auto parsed = colgen::dff::parse_dff_chunks(clump);
    ok &= expect(parsed.ok(), "valid CLUMP should parse");
    ok &= expect(parsed.roots.size() == 1U, "one root chunk expected");
    ok &= expect(parsed.roots[0].type == 16U, "root must be CLUMP");
    ok &= expect(parsed.roots[0].children.size() == 2U, "CLUMP children should be exposed");
    ok &= expect(parsed.roots[0].children[0].type == 1U, "STRUCT remains an opaque leaf");

    // TextureNative (0x15) and TextureDictionary (0x16) are nested sections.
    // Unknown plugin IDs remain opaque; their payload is never guessed as chunks.
    const auto texture_native = chunk(21U, chunk(1U, {1U, 2U, 3U}));
    std::vector<std::uint8_t> dictionary_payload;
    append(dictionary_payload, chunk(1U, {0U, 0U, 0U, 0U}));
    append(dictionary_payload, texture_native);
    const auto dictionary = chunk(22U, dictionary_payload);
    const auto opaque_unknown = chunk(0x7f00U, chunk(1U, {9U, 8U, 7U}));
    std::vector<std::uint8_t> extension_payload;
    append(extension_payload, dictionary);
    append(extension_payload, opaque_unknown);
    const auto nested_texture_sections = chunk(16U, chunk(3U, extension_payload));
    const auto nested_parsed = colgen::dff::parse_dff_chunks(nested_texture_sections);
    ok &= expect(nested_parsed.ok(), "nested TextureDictionary and TextureNative sections parse");
    if (nested_parsed.ok()) {
        const auto& extension_node = nested_parsed.roots[0].children[0];
        ok &= expect(extension_node.children.size() == 2U,
                     "extension exposes dictionary and unknown plugin child");
        ok &= expect(extension_node.children[0].type == 22U &&
                     extension_node.children[0].children.size() == 2U &&
                     extension_node.children[0].children[1].type == 21U &&
                     extension_node.children[0].children[1].children.size() == 1U,
                     "TextureDictionary and TextureNative children are recursively scanned");
        ok &= expect(extension_node.children[1].type == 0x7f00U &&
                     extension_node.children[1].children.empty(),
                     "unknown vendor payload is preserved as an opaque leaf");
    }

    const std::vector<std::uint8_t> empty;
    ok &= expect(colgen::dff::parse_dff_chunks(empty).error ==
                     colgen::dff::ParseError::EmptyInput,
                 "empty input must be rejected");

    auto truncated = clump;
    truncated.resize(7U);
    ok &= expect(colgen::dff::parse_dff_chunks(truncated).error ==
                     colgen::dff::ParseError::TruncatedHeader,
                 "truncated header must be rejected");

    auto oversized = clump;
    oversized[4] = 0xffU;
    oversized[5] = 0xffU;
    oversized[6] = 0xffU;
    oversized[7] = 0x7fU;
    ok &= expect(colgen::dff::parse_dff_chunks(oversized).error ==
                     colgen::dff::ParseError::ChunkOutOfBounds,
                 "out-of-bounds payload must be rejected");

    std::vector<std::uint8_t> missing_clump = structure;
    ok &= expect(colgen::dff::parse_dff_chunks(missing_clump).error ==
                     colgen::dff::ParseError::MissingClump,
                 "missing CLUMP must be rejected");

    auto two_clumps = clump;
    append(two_clumps, clump);
    ok &= expect(colgen::dff::parse_dff_chunks(two_clumps).error ==
                     colgen::dff::ParseError::MultipleClumps,
                 "multiple top-level CLUMPs must be rejected");

    colgen::dff::ParseLimits size_limits;
    size_limits.max_file_bytes = clump.size() - 1U;
    ok &= expect(colgen::dff::parse_dff_chunks(clump, size_limits).error ==
                     colgen::dff::ParseError::FileTooLarge,
                 "file-size limit must be enforced");

    colgen::dff::ParseLimits invalid_limits;
    invalid_limits.max_depth = 0U;
    ok &= expect(colgen::dff::parse_dff_chunks(clump, invalid_limits).error ==
                     colgen::dff::ParseError::InvalidLimits,
                 "invalid parser limits must be rejected");

    colgen::dff::ParseLimits tiny_limits;
    tiny_limits.max_chunks = 1U;
    ok &= expect(colgen::dff::parse_dff_chunks(clump, tiny_limits).error ==
                     colgen::dff::ParseError::TooManyChunks,
                 "chunk-count limit must be enforced");

    colgen::dff::ParseLimits shallow_limits;
    shallow_limits.max_depth = 1U;
    const auto nested = chunk(16U, chunk(3U, structure));
    ok &= expect(colgen::dff::parse_dff_chunks(nested, shallow_limits).error ==
                     colgen::dff::ParseError::NestingTooDeep,
                 "nesting-depth limit must be enforced");

    if (!ok) return EXIT_FAILURE;
    std::cout << "DFF chunk parser tests passed\n";
    return EXIT_SUCCESS;
}
