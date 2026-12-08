#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "sed/assets/model_lighting.hpp"
#include "sed/level.hpp"

namespace sed::level
{

// How one Jedi Knight scalar is chosen from one MotS W/R/G/B light sample.
// Mono is MotS's own white channel, unchanged: what the unaccelerated MotS
// renderer and the JK-mode engines display. Luma and Peak are derived from the
// clamped RGB that the accelerated MotS renderer displays.
enum class MotsJkScalarProfile
{
    Mono,
    Luma,
    Peak,
};

// Exact lower-case names: "mono", "luma" and "peak".
std::optional<MotsJkScalarProfile> motsJkScalarProfile(std::string_view name) noexcept;
std::string_view motsJkScalarProfileName(MotsJkScalarProfile profile) noexcept;

// Mono is not clamped: the engines read the white channel as authored.
// Luma (0.299/0.587/0.114) and Peak clamp each RGB channel to [0,1] first.
float motsJkScalar(const MotsArchLightVertex& sample, MotsJkScalarProfile profile) noexcept;

struct MotsJkSurfaceLighting
{
    std::string text;
    std::size_t surfaces{};
    std::size_t corners{};
    std::size_t cornersDifferingFromMono{};
};

// Text-preserving reduction of a version-one MotS world's `World surfaces`
// rows from four interleaved W,R,G,B values per corner to Jedi Knight's one
// scalar per corner. Every other byte, including each row's prefix spacing,
// trailing comment and line ending, is retained. Mono keeps the white token's
// original text; Luma and Peak write the shortest round-trip float. Refuses
// scalar rows, malformed or nonsequential rows, and truncated tables.
MotsJkSurfaceLighting reduceMotsSurfaceLightingForJk(std::string_view jkl, MotsJkScalarProfile profile,
    std::size_t maximumBytes = 64u * 1024u * 1024u);

// Stores one MotS ARCHLIGHTING record as a classic 2.1 model's scalar vertex
// light, so an engine without ARCH support shows what the JK-mode engines show
// when they apply that record to a level-geometry Thing. Admission is the
// engines' own: one to four LODs, every LOD's mesh j reads record mesh j, and a
// record mesh may hold more vertices than the model mesh (a vertex prefix).
// Only lighting tokens change; see bakeModelArchLight.
sed::assets::ModelLightingBakeResult bakeMotsArchRecordIntoModel(std::span<const std::byte> model,
    const MotsArchLightObject& record, MotsJkScalarProfile profile,
    const sed::assets::ModelLightingLimits& limits = {});

} // namespace sed::level
