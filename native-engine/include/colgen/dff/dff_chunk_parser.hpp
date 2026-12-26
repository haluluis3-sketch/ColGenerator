#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace colgen::dff {

enum class ParseError {
    None,
    EmptyInput,
    FileTooLarge,
    TruncatedHeader,
    ChunkOutOfBounds,
    TooManyChunks,
    NestingTooDeep,
    MissingClump,
    MultipleClumps,
    InvalidLimits
};

struct Chunk {
    std::uint32_t type = 0;
    std::uint32_t length = 0;
    std::uint32_t library_id = 0;
    std::size_t header_offset = 0;
    std::size_t payload_offset = 0;
    std::size_t end_offset = 0;
    std::vector<Chunk> children;
};

struct ParseLimits {
    std::size_t max_file_bytes = 256U * 1024U * 1024U;
    std::size_t max_chunks = 1'000'000U;
    std::size_t max_depth = 64U;
};

struct ParseResult {
    ParseError error = ParseError::None;
    std::size_t error_offset = 0;
    std::string message;
    std::vector<Chunk> roots;

    [[nodiscard]] bool ok() const noexcept { return error == ParseError::None; }
};

// Reads the RenderWare chunk tree without interpreting STRUCT payload layouts.
// Unknown chunk types are retained as opaque leaf nodes. All offsets are relative
// to the beginning of the supplied byte span.
[[nodiscard]] ParseResult parse_dff_chunks(
    std::span<const std::uint8_t> bytes,
    const ParseLimits& limits = {}
);

[[nodiscard]] const char* to_string(ParseError error) noexcept;

}  // namespace colgen::dff
