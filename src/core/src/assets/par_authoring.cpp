#include "sed/assets/par_authoring.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <numbers>
#include <sstream>
#include <utility>

#include "sed/assets/tpl.hpp"
#include "sed/text.hpp"

namespace sed::assets
{
namespace
{

[[nodiscard]] bool isFinite3(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] std::optional<double> parseFiniteDouble(const std::string_view token) noexcept
{
    const std::string s(token);
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || *end != '\0' || !std::isfinite(v))
    {
        return std::nullopt;
    }
    return v;
}

[[nodiscard]] std::optional<std::int32_t> parseFiniteInt(const std::string_view token) noexcept
{
    const std::string s(token);
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || *end != '\0')
    {
        return std::nullopt;
    }
    return static_cast<std::int32_t>(v);
}

[[nodiscard]] std::uint64_t splitMix64(std::uint64_t& state) noexcept
{
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
}

[[nodiscard]] double uniform01(std::uint64_t& state) noexcept
{
    return static_cast<double>(splitMix64(state) >> 11U) * (1.0 / 9007199254740992.0);
}

[[nodiscard]] std::string sanitizeStem(const std::string_view raw)
{
    std::string out;
    out.reserve(raw.size());
    for (const unsigned char ch : raw)
    {
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')
        {
            out.push_back(static_cast<char>(ch));
        }
        else if (ch >= 'A' && ch <= 'Z')
        {
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        }
        else if (ch == '-')
        {
            out.push_back('_');
        }
    }
    if (out.empty())
    {
        out = "starcloud";
    }
    return out;
}

} // namespace

Result<ParFile> parseParFile(const std::string_view text)
{
    ParFile par{};
    bool sawHeaderOrKeyword = false;
    std::optional<std::size_t> declaredVertices{};
    bool readingVertices = false;

    std::istringstream in{ std::string(text) };
    std::string rawLine;
    while (std::getline(in, rawLine))
    {
        sed::text::stripLineComments(rawLine);
        const std::string trimmed = sed::text::trim(rawLine);
        if (trimmed.empty())
        {
            continue;
        }

        const auto words = sed::text::splitWords(trimmed);
        if (words.empty())
        {
            continue;
        }

        if (sed::text::iequalsAscii(words[0], "SECTION:") || sed::text::iequalsAscii(words[0], "SECTION"))
        {
            sawHeaderOrKeyword = true;
            readingVertices = false;
            continue;
        }
        if ((sed::text::iequalsAscii(words[0], "PAR") || sed::text::iequalsAscii(words[0], "VERSION"))
            && words.size() >= 2)
        {
            const auto ver = parseFiniteDouble(words[1]);
            if (!ver.has_value() || *ver <= 0.0)
            {
                return Result<ParFile>::failure("Invalid PAR version token.");
            }
            par.version = *ver;
            sawHeaderOrKeyword = true;
            readingVertices = false;
            continue;
        }
        if (sed::text::iequalsAscii(words[0], "MATERIAL") && words.size() >= 2)
        {
            par.material = std::string(words[1]);
            sawHeaderOrKeyword = true;
            readingVertices = false;
            continue;
        }
        if (sed::text::iequalsAscii(words[0], "RADIUS") && words.size() >= 2)
        {
            const auto rad = parseFiniteDouble(words[1]);
            if (!rad.has_value() || *rad < 0.0)
            {
                return Result<ParFile>::failure("Invalid PAR RADIUS value.");
            }
            par.radius = *rad;
            sawHeaderOrKeyword = true;
            readingVertices = false;
            continue;
        }
        if (sed::text::iequalsAscii(words[0], "INSERT") && words.size() >= 5
            && sed::text::iequalsAscii(words[1], "OFFSET"))
        {
            const auto ox = parseFiniteDouble(words[2]);
            const auto oy = parseFiniteDouble(words[3]);
            const auto oz = parseFiniteDouble(words[4]);
            if (!ox || !oy || !oz)
            {
                return Result<ParFile>::failure("Invalid PAR INSERT OFFSET tuple.");
            }
            par.insertOffset = TVector{ *ox, *oy, *oz };
            sawHeaderOrKeyword = true;
            readingVertices = false;
            continue;
        }
        if (sed::text::iequalsAscii(words[0], "SIZE") && words.size() >= 2)
        {
            const auto sz = parseFiniteDouble(words[1]);
            if (!sz.has_value() || *sz <= 0.0)
            {
                return Result<ParFile>::failure("Invalid PAR SIZE value.");
            }
            par.size = *sz;
            sawHeaderOrKeyword = true;
            readingVertices = false;
            continue;
        }
        if (sed::text::iequalsAscii(words[0], "VERTICES") && words.size() >= 2)
        {
            const auto count = parseFiniteInt(words[1]);
            if (!count.has_value() || *count < 0 || static_cast<std::size_t>(*count) > kMaxParCloudVertices)
            {
                return Result<ParFile>::failure("PAR VERTICES count is invalid or exceeds 4096.");
            }
            declaredVertices = static_cast<std::size_t>(*count);
            par.vertices.reserve(*declaredVertices);
            sawHeaderOrKeyword = true;
            readingVertices = true;
            continue;
        }

        if (readingVertices)
        {
            std::size_t startCol = 0;
            if (!words[0].empty() && words[0].back() == ':')
            {
                startCol = 1;
            }
            if (words.size() < startCol + 4)
            {
                return Result<ParFile>::failure("Malformed PAR vertex row (expected x y z color [cel]).");
            }
            const auto vx = parseFiniteDouble(words[startCol]);
            const auto vy = parseFiniteDouble(words[startCol + 1]);
            const auto vz = parseFiniteDouble(words[startCol + 2]);
            const auto col = parseFiniteInt(words[startCol + 3]);
            const auto cel = (words.size() >= startCol + 5)
                ? parseFiniteInt(words[startCol + 4])
                : std::optional<std::int32_t>{ 0 };
            if (!vx || !vy || !vz || !col || !cel || *col < 0 || *col > 255 || *cel < 0)
            {
                return Result<ParFile>::failure("Invalid numeric values in PAR vertex row.");
            }
            par.vertices.push_back(ParVertex{
                .x = *vx,
                .y = *vy,
                .z = *vz,
                .paletteIndex = static_cast<std::uint8_t>(*col),
                .cel = *cel,
            });
            if (declaredVertices.has_value() && par.vertices.size() == *declaredVertices)
            {
                readingVertices = false;
            }
        }
    }

    if (!sawHeaderOrKeyword)
    {
        return Result<ParFile>::failure("Input does not contain a valid Sith PAR definition.");
    }
    if (declaredVertices.has_value() && par.vertices.size() != *declaredVertices)
    {
        return Result<ParFile>::failure("PAR VERTICES row count does not match declared count.");
    }
    return Result<ParFile>::success(std::move(par));
}

std::string writeParFile(const ParFile& par)
{
    std::ostringstream out;
    out << std::setprecision(9);
    out << "# Sith Engine Particle Cloud\n";
    out << "SECTION: HEADER\n";
    out << "VERSION " << par.version << "\n\n";
    out << "SECTION: GEOMETRYDEF\n";
    out << "RADIUS " << par.radius << "\n";
    out << "INSERT OFFSET " << par.insertOffset.x << " " << par.insertOffset.y << " " << par.insertOffset.z << "\n";
    out << "MATERIAL " << (par.material.empty() ? "dflt.mat" : par.material) << "\n";
    out << "SIZE " << par.size << "\n";
    out << "VERTICES " << par.vertices.size() << "\n";
    out << "# num: x y z color cel\n";
    for (std::size_t i = 0; i < par.vertices.size(); ++i)
    {
        const ParVertex& v = par.vertices[i];
        out << i << ": " << v.x << " " << v.y << " " << v.z << " "
            << static_cast<int>(v.paletteIndex) << " " << v.cel << "\n";
    }
    return out.str();
}

Result<ParCloudAssetBundle> buildParticleCloudFromPoints(
    const std::span<const TVector> worldPoints,
    const ParCloudBuildOptions& options)
{
    if (!std::isfinite(options.particleSize) || options.particleSize <= 0.0)
    {
        return Result<ParCloudAssetBundle>::failure("particleSize must be finite and positive.");
    }
    if (!isFinite3(options.insertOffset))
    {
        return Result<ParCloudAssetBundle>::failure("insertOffset must be finite.");
    }

    std::vector<TVector> points;
    if (!worldPoints.empty())
    {
        if (worldPoints.size() > kMaxParCloudVertices)
        {
            return Result<ParCloudAssetBundle>::failure("worldPoints count exceeds 4096-particle cap.");
        }
        points.assign(worldPoints.begin(), worldPoints.end());
        for (const TVector& p : points)
        {
            if (!isFinite3(p))
            {
                return Result<ParCloudAssetBundle>::failure("worldPoints contains non-finite coordinates.");
            }
        }
    }
    else
    {
        if (options.shape == ParCloudShape::VertexSet)
        {
            return Result<ParCloudAssetBundle>::failure("VertexSet cloud requires at least 1 input point.");
        }
        if (options.generatedCount < 1 || options.generatedCount > kMaxParCloudVertices)
        {
            return Result<ParCloudAssetBundle>::failure("generatedCount must be between 1 and 4096.");
        }
        const double r = std::max(1e-4, options.shapeRadius);
        const double h = std::max(1e-4, options.coneHeight);
        std::uint64_t rng = options.seed;
        points.reserve(options.generatedCount);

        for (std::size_t i = 0; i < options.generatedCount; ++i)
        {
            if (options.shape == ParCloudShape::Sphere)
            {
                const double z = 2.0 * uniform01(rng) - 1.0;
                const double phi = 2.0 * std::numbers::pi * uniform01(rng);
                const double radScale = r * std::cbrt(uniform01(rng));
                const double xy = std::sqrt(std::max(0.0, 1.0 - z * z));
                points.push_back(TVector{ radScale * xy * std::cos(phi), radScale * xy * std::sin(phi), radScale * z });
            }
            else if (options.shape == ParCloudShape::Ring)
            {
                const double phi = 2.0 * std::numbers::pi * uniform01(rng);
                const double jitter = r * (0.85 + 0.15 * uniform01(rng));
                points.push_back(TVector{ jitter * std::cos(phi), jitter * std::sin(phi), 0.0 });
            }
            else
            {
                // Cone along +Z from apex (0,0,0) to base radius r at z = h.
                const double u = std::cbrt(uniform01(rng));
                const double z = u * h;
                const double localR = u * r * std::sqrt(uniform01(rng));
                const double phi = 2.0 * std::numbers::pi * uniform01(rng);
                points.push_back(TVector{ localR * std::cos(phi), localR * std::sin(phi), z });
            }
        }
    }

    TVector pivot{};
    if (options.customPivot.has_value())
    {
        if (!isFinite3(*options.customPivot))
        {
            return Result<ParCloudAssetBundle>::failure("customPivot must be finite.");
        }
        pivot = *options.customPivot;
    }
    else
    {
        for (const TVector& p : points)
        {
            pivot = pivot + p;
        }
        pivot = pivot * (1.0 / static_cast<double>(points.size()));
    }

    ParFile par{};
    par.version = 1.0;
    par.material = options.material.empty() ? "dflt.mat" : options.material;
    par.insertOffset = options.insertOffset;
    par.size = options.particleSize;
    par.vertices.reserve(points.size());

    const std::int32_t cels = std::max<std::int32_t>(1, options.celCount);
    double maxDist = 0.0;
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const TVector rel = points[i] - pivot;
        maxDist = std::max(maxDist, rel.Length());
        const std::uint8_t col = options.paletteCycle.empty()
            ? options.defaultPaletteIndex
            : options.paletteCycle[i % options.paletteCycle.size()];
        par.vertices.push_back(ParVertex{
            .x = rel.x,
            .y = rel.y,
            .z = rel.z,
            .paletteIndex = col,
            .cel = static_cast<std::int32_t>(i % static_cast<std::size_t>(cels)),
        });
    }
    par.radius = maxDist + 0.5 * options.particleSize;

    const std::string stem = sanitizeStem(options.assetStem);
    ParCloudAssetBundle bundle{};
    bundle.parFileName = stem + ".par";
    bundle.parText = writeParFile(par);
    bundle.par = std::move(par);
    bundle.pivotWorldPos = pivot;

    ThingTemplate tpl{};
    tpl.name = "+" + stem;
    tpl.parent = "+particle";
    auto pushField = [&](std::string name, std::string val, const ValueType vt = ValueType::str, const AdjType adj = AdjType::unk) {
        TplValue v{};
        v.name = std::move(name);
        v.type = vt;
        v.adjType = adj;
        if (vt == ValueType::floating)
        {
            v.floatValue = std::strtod(val.c_str(), nullptr);
        }
        v.stringValue = std::move(val);
        tpl.values.push_back(std::move(v));
    };
    pushField("type", "particle");
    pushField("par", bundle.parFileName, ValueType::str, AdjType::par);
    {
        std::ostringstream rs;
        rs << std::setprecision(8) << bundle.par.radius;
        pushField("size", rs.str(), ValueType::floating);
        pushField("movesize", rs.str(), ValueType::floating);
    }

    Templates catalog;
    catalog.addOrUpdate(tpl);
    std::ostringstream tplStream;
    saveTemplates(tplStream, catalog);
    bundle.particleTemplate = std::move(tpl);
    bundle.templateText = tplStream.str();

    return Result<ParCloudAssetBundle>::success(std::move(bundle));
}

} // namespace sed::assets
