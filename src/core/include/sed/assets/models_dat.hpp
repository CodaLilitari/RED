#pragma once

#include <filesystem>
#include <istream>
#include <span>
#include <string>
#include <vector>

namespace sed::assets
{

struct ModelsDatFile
{
    std::vector<std::string> snds;
    std::vector<std::string> a3dos;
};

/** One `misc/sabers.dat` 3-field row matching `jkGUIBuildMulti.c`: `<idx>: <BM> <sideMat> <tipMat>`. */
struct SaberDatEntry
{
    std::string bm{};
    std::string sideMat{};
    std::string tipMat{};
};

struct SabersDatFile
{
    std::vector<SaberDatEntry> sabers{};
};

ModelsDatFile loadFromModelsDat(std::istream& in);
ModelsDatFile loadFromModelsDat(const std::filesystem::path& path);

/** Serializes `models.dat` with `nummodels: <N>` header and `<idx>: <model> <snd>` rows. */
[[nodiscard]] std::string saveToModelsDatText(const ModelsDatFile& file, bool includeHeader = true);
void saveToModelsDat(const ModelsDatFile& file, const std::filesystem::path& path, bool includeHeader = true);

/**
 * Deterministic multi-mod merge matching JKWeb `mods.js`: deduplicates case-insensitively
 * by 3DO filename while preserving first-seen layer order.
 */
[[nodiscard]] ModelsDatFile mergeModelsDatFiles(std::span<const ModelsDatFile> layers);

SabersDatFile loadFromSabersDat(std::istream& in);
SabersDatFile loadFromSabersDat(const std::filesystem::path& path);

/** Serializes `sabers.dat` with `numsabers: <N>` header and `<idx>: <BM> <sideMat> <tipMat>` rows. */
[[nodiscard]] std::string saveToSabersDatText(const SabersDatFile& file, bool includeHeader = true);
void saveToSabersDat(const SabersDatFile& file, const std::filesystem::path& path, bool includeHeader = true);

/**
 * Deterministic multi-mod merge matching JKWeb `mods.js`: deduplicates case-insensitively
 * by `(bm, sideMat, tipMat)` while preserving first-seen layer order.
 */
[[nodiscard]] SabersDatFile mergeSabersDatFiles(std::span<const SabersDatFile> layers);

} // namespace sed::assets
