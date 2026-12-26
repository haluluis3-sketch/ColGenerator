#include "colgen/dff/dff_chunk_parser.hpp"

#include <limits>
#include <utility>

namespace colgen::dff {
namespace {

constexpr std::uint32_t kChunkExtension = 3;
constexpr std::uint32_t kChunkTexture = 6;
constexpr std::uint32_t kChunkMaterial = 7;
constexpr std::uint32_t kChunkMaterialList = 8;
constexpr std::uint32_t kChunkFrameList = 14;
constexpr std::uint32_t kChunkGeometry = 15;
constexpr std::uint32_t kChunkClump = 16;
constexpr std::uint32_t kChunkAtomic = 20;
constexpr std::uint32_t kChunkGeometryList = 26;
constexpr std::size_t kHeaderSize = 12;

bool is_container(std::uint32_t type) noexcept {
    switch (type) {
        case kChunkExtension:
        case kChunkTexture:
        case kChunkMaterial:
        case kChunkMaterialList:
        case kChunkFrameList:
        case kChunkGeometry:
        case kChunkClump:
        case kChunkAtomic:
        case kChunkGeometryList:
            return true;
        default:
            return false;
    }
}

std::uint32_t read_u32_le(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
}

struct Parser {
    std::span<const std::uint8_t> bytes;
    const ParseLimits& limits;
    ParseResult result;
    std::size_t chunk_count = 0;

    bool fail(ParseError error, std::size_t offset, const char* message) {
        result.error = error;
        result.error_offset = offset;
        result.message = message;
        return false;
    }

    bool parse_range(std::size_t begin, std::size_t end, std::size_t depth,
                     std::vector<Chunk>& output) {
        if (depth > limits.max_depth) {
            return fail(ParseError::NestingTooDeep, begin, "RenderWare chunk nesting limit exceeded.");
        }

        std::size_t cursor = begin;
        while (cursor < end) {
            const std::size_t remaining = end - cursor;
            if (remaining < kHeaderSize) {
                return fail(ParseError::TruncatedHeader, cursor, "Incomplete RenderWare chunk header.");
            }
            if (chunk_count >= limits.max_chunks) {
                return fail(ParseError::TooManyChunks, cursor, "RenderWare chunk count limit exceeded.");
            }

            const std::uint32_t type = read_u32_le(bytes, cursor);
            const std::uint32_t length = read_u32_le(bytes, cursor + 4);
            const std::uint32_t library_id = read_u32_le(bytes, cursor + 8);
            const std::size_t payload = cursor + kHeaderSize;

            // Compare the declared payload length with the enclosing boundary
            // before adding it, avoiding integer wraparound and out-of-range reads.
            if (static_cast<std::uint64_t>(length) >
                static_cast<std::uint64_t>(end - payload)) {
                return fail(ParseError::ChunkOutOfBounds, cursor,
                            "RenderWare chunk payload exceeds its enclosing boundary.");
            }

            const std::size_t chunk_end = payload + static_cast<std::size_t>(length);
            Chunk chunk;
            chunk.type = type;
            chunk.length = length;
            chunk.library_id = library_id;
            chunk.header_offset = cursor;
            chunk.payload_offset = payload;
            chunk.end_offset = chunk_end;
            ++chunk_count;

            if (is_container(type) &&
                !parse_range(payload, chunk_end, depth + 1U, chunk.children)) {
                return false;
            }

            output.push_back(std::move(chunk));
            cursor = chunk_end;
        }
        return cursor == end;
    }
};

}  // namespace

ParseResult parse_dff_chunks(std::span<const std::uint8_t> bytes, const ParseLimits& limits) {
    ParseResult empty;
    if (bytes.empty()) {
        empty.error = ParseError::EmptyInput;
        empty.message = "DFF input is empty.";
        return empty;
    }
    if (bytes.size() > limits.max_file_bytes) {
        empty.error = ParseError::FileTooLarge;
        empty.message = "DFF input exceeds the configured file-size limit.";
        return empty;
    }
    if (limits.max_chunks == 0U || limits.max_depth == 0U) {
        empty.error = ParseError::InvalidLimits;
        empty.message = "Parser limits must allow at least one chunk and one nesting level.";
        return empty;
    }

    Parser parser{bytes, limits, {}, 0U};
    if (!parser.parse_range(0U, bytes.size(), 0U, parser.result.roots)) {
        return std::move(parser.result);
    }

    std::size_t clump_count = 0;
    for (const Chunk& root : parser.result.roots) {
        if (root.type == kChunkClump) ++clump_count;
    }
    if (clump_count == 0U) {
        parser.result.error = ParseError::MissingClump;
        parser.result.message = "No top-level RenderWare CLUMP chunk was found.";
    } else if (clump_count > 1U) {
        parser.result.error = ParseError::MultipleClumps;
        parser.result.message = "More than one top-level RenderWare CLUMP chunk was found.";
    }
    return std::move(parser.result);
}

const char* to_string(ParseError error) noexcept {
    switch (error) {
        case ParseError::None: return "None";
        case ParseError::EmptyInput: return "EmptyInput";
        case ParseError::FileTooLarge: return "FileTooLarge";
        case ParseError::TruncatedHeader: return "TruncatedHeader";
        case ParseError::ChunkOutOfBounds: return "ChunkOutOfBounds";
        case ParseError::TooManyChunks: return "TooManyChunks";
        case ParseError::NestingTooDeep: return "NestingTooDeep";
        case ParseError::MissingClump: return "MissingClump";
        case ParseError::MultipleClumps: return "MultipleClumps";
        case ParseError::InvalidLimits: return "InvalidLimits";
    }
    return "Unknown";
}

}  // namespace colgen::dff
