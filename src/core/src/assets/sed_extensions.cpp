#include "sed/assets/sed_extensions.hpp"

#include "sed/assets/jkl.hpp"

#include <bit>
#include <sstream>
#include <utility>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace sed::assets
{
namespace
{

constexpr std::uint8_t kPayloadVersion = 1;

void appendU8(std::vector<std::byte>& out, const std::uint8_t value)
{
    out.push_back(static_cast<std::byte>(value));
}

void appendU32(std::vector<std::byte>& out, const std::uint32_t value)
{
    for (unsigned shift = 0; shift < 32; shift += 8)
    {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xffu));
    }
}

void appendI32(std::vector<std::byte>& out, const std::int32_t value)
{
    appendU32(out, static_cast<std::uint32_t>(value));
}

void appendU64(std::vector<std::byte>& out, const std::uint64_t value)
{
    for (unsigned shift = 0; shift < 64; shift += 8)
    {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xffu));
    }
}

void appendF32(std::vector<std::byte>& out, const float value)
{
    appendU32(out, std::bit_cast<std::uint32_t>(value));
}

void appendF64(std::vector<std::byte>& out, const double value)
{
    const auto bits = std::bit_cast<std::uint64_t>(value);
    for (unsigned shift = 0; shift < 64; shift += 8)
    {
        out.push_back(static_cast<std::byte>((bits >> shift) & 0xffu));
    }
}

void appendString(std::vector<std::byte>& out, const std::string& value)
{
    appendU32(out, static_cast<std::uint32_t>(value.size()));
    for (const char ch : value)
    {
        out.push_back(static_cast<std::byte>(ch));
    }
}

struct Reader
{
    std::span<const std::byte> bytes{};
    std::size_t offset{};

    [[nodiscard]] std::uint8_t u8(const char* what)
    {
        if (offset + 1 > bytes.size())
        {
            throw std::invalid_argument(
                std::string("Truncated SED extension payload at ") + what + ".");
        }
        return static_cast<std::uint8_t>(bytes[offset++]);
    }

    [[nodiscard]] std::uint32_t u32(const char* what)
    {
        std::uint32_t value{};
        for (unsigned shift = 0; shift < 32; shift += 8)
        {
            value |= static_cast<std::uint32_t>(u8(what)) << shift;
        }
        return value;
    }

    [[nodiscard]] std::int32_t i32(const char* what)
    {
        return static_cast<std::int32_t>(u32(what));
    }

    [[nodiscard]] std::uint64_t u64(const char* what)
    {
        std::uint64_t value{};
        for (unsigned shift = 0; shift < 64; shift += 8)
        {
            value |= static_cast<std::uint64_t>(u8(what)) << shift;
        }
        return value;
    }

    [[nodiscard]] float f32(const char* what)
    {
        return std::bit_cast<float>(u32(what));
    }

    [[nodiscard]] double f64(const char* what)
    {
        std::uint64_t bits{};
        for (unsigned shift = 0; shift < 64; shift += 8)
        {
            bits |= static_cast<std::uint64_t>(u8(what)) << shift;
        }
        return std::bit_cast<double>(bits);
    }

    [[nodiscard]] std::string string(const char* what)
    {
        const std::uint32_t size = u32(what);
        if (offset + size > bytes.size())
        {
            throw std::invalid_argument(
                std::string("Truncated SED extension payload at ") + what + ".");
        }
        std::string value{};
        value.resize(size);
        for (std::uint32_t i = 0; i < size; ++i)
        {
            value[i] = static_cast<char>(bytes[offset++]);
        }
        return value;
    }

    void expectEnd(const char* what) const
    {
        if (offset != bytes.size())
        {
            throw std::invalid_argument(
                std::string("Trailing bytes in SED extension payload at ") + what + ".");
        }
    }
};

const SedOptionalSection* findSection(
    const std::span<const SedOptionalSection> sections,
    const std::array<char, 4>& type, const char* label)
{
    const SedOptionalSection* found{};
    for (const SedOptionalSection& section : sections)
    {
        if (section.type == type)
        {
            if (found != nullptr)
            {
                throw std::invalid_argument(
                    std::string("Duplicate SED extension section: ") + label + ".");
            }
            found = &section;
        }
    }
    return found;
}

} // namespace

std::optional<SedOptionalSection> makeSedLightRgbSection(const Level& level)
{
    bool any{};
    for (const SedLight& light : level.lights)
    {
        if (light.rgbIntensity.has_value() || light.legacyRgbRange.has_value())
        {
            any = true;
        }
        if ((light.rgbIntensity.has_value() && !std::isfinite(*light.rgbIntensity))
            || (light.legacyRgbRange.has_value()
                && !std::isfinite(*light.legacyRgbRange)))
        {
            throw std::invalid_argument(
                "Non-finite source-light RGB value cannot be persisted.");
        }
    }
    if (!any)
    {
        return std::nullopt;
    }
    SedOptionalSection section{};
    section.type = SedLightRgbSectionType;
    appendU8(section.payload, kPayloadVersion);
    appendU32(section.payload,
        static_cast<std::uint32_t>(level.lights.size()));
    for (const SedLight& light : level.lights)
    {
        std::uint8_t presence{};
        if (light.rgbIntensity.has_value())
        {
            presence |= 0x1u;
        }
        if (light.legacyRgbRange.has_value())
        {
            presence |= 0x2u;
        }
        appendU8(section.payload, presence);
        if (light.rgbIntensity.has_value())
        {
            appendF64(section.payload, *light.rgbIntensity);
        }
        if (light.legacyRgbRange.has_value())
        {
            appendF64(section.payload, *light.legacyRgbRange);
        }
    }
    return section;
}

bool applySedLightRgbSection(
    Level& level, const std::span<const SedOptionalSection> sections)
{
    const SedOptionalSection* section = findSection(
        sections, SedLightRgbSectionType, "light RGB");
    if (section == nullptr)
    {
        return false;
    }
    Reader reader{ section->payload };
    if (reader.u8("version") != kPayloadVersion)
    {
        throw std::invalid_argument("Unsupported light-RGB SED extension version.");
    }
    const std::uint32_t count = reader.u32("light count");
    if (count != level.lights.size())
    {
        throw std::invalid_argument(
            "Light-RGB SED extension count does not match the level lights; "
            "the section was rejected, not applied.");
    }
    std::vector<SedLight> updated = level.lights;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::uint8_t presence = reader.u8("presence");
        if ((presence & ~0x3u) != 0)
        {
            throw std::invalid_argument("Unknown light-RGB presence bits.");
        }
        if ((presence & 0x1u) != 0)
        {
            updated[i].rgbIntensity = reader.f64("rgbIntensity");
        }
        if ((presence & 0x2u) != 0)
        {
            updated[i].legacyRgbRange = reader.f64("legacyRgbRange");
        }
    }
    reader.expectEnd("light RGB");
    level.lights = std::move(updated);
    return true;
}

std::optional<SedOptionalSection> makeSedArchAuthoringSection(const Level& level)
{
    if (level.motsArchAuthoring.empty())
    {
        return std::nullopt;
    }
    SedOptionalSection section{};
    section.type = SedArchAuthoringSectionType;
    appendU8(section.payload, kPayloadVersion);
    appendU32(section.payload,
        static_cast<std::uint32_t>(level.motsArchAuthoring.size()));
    for (const MotsArchAuthoringEntry& entry : level.motsArchAuthoring)
    {
        appendI32(section.payload, entry.thingIndex);
        appendU8(section.payload, static_cast<std::uint8_t>(entry.origin));
        appendString(section.payload, entry.modelName);
        appendString(section.payload, entry.modelEntrySha256Hex);
        appendString(section.payload, entry.bakeInputSha256Hex);
        appendString(section.payload, entry.sampleSha256Hex);
        appendString(section.payload, entry.bakeProfile);
    }
    return section;
}

bool applySedArchAuthoringSection(
    Level& level, const std::span<const SedOptionalSection> sections)
{
    const SedOptionalSection* section = findSection(
        sections, SedArchAuthoringSectionType, "ARCH authoring");
    if (section == nullptr)
    {
        return false;
    }
    Reader reader{ section->payload };
    if (reader.u8("version") != kPayloadVersion)
    {
        throw std::invalid_argument("Unsupported ARCH-authoring SED extension version.");
    }
    const std::uint32_t count = reader.u32("entry count");
    std::vector<MotsArchAuthoringEntry> entries{};
    entries.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        MotsArchAuthoringEntry entry{};
        entry.thingIndex = reader.i32("thingIndex");
        const std::uint8_t origin = reader.u8("origin");
        if (origin > static_cast<std::uint8_t>(MotsArchSampleOrigin::BakedRayGiV1))
        {
            throw std::invalid_argument("Unknown ARCH sample origin in SED extension.");
        }
        entry.origin = static_cast<MotsArchSampleOrigin>(origin);
        entry.modelName = reader.string("modelName");
        entry.modelEntrySha256Hex = reader.string("modelEntrySha256Hex");
        entry.bakeInputSha256Hex = reader.string("bakeInputSha256Hex");
        entry.sampleSha256Hex = reader.string("sampleSha256Hex");
        entry.bakeProfile = reader.string("bakeProfile");
        entries.push_back(std::move(entry));
    }
    reader.expectEnd("ARCH authoring");
    level.motsArchAuthoring = std::move(entries);
    return true;
}

std::optional<SedOptionalSection> makeSedLogicalCogSection(const Level& level)
{
    std::vector<std::pair<std::int32_t, std::uint64_t>> sectorIds{};
    std::vector<std::tuple<std::int32_t, std::int32_t, std::uint64_t>> surfaceIds{};
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        const Sector& sector = level.sectors[s];
        if ( sector.logicalId != 0u )
        {
            sectorIds.emplace_back(static_cast<std::int32_t>(s), sector.logicalId);
        }
        for ( std::size_t f = 0; f < sector.surfaces.size(); ++f )
        {
            if ( sector.surfaces[f].logicalId != 0u )
            {
                surfaceIds.emplace_back(
                    static_cast<std::int32_t>(s),
                    static_cast<std::int32_t>(f),
                    sector.surfaces[f].logicalId);
            }
        }
    }
    if ( sectorIds.empty() && surfaceIds.empty() && level.cogLogicalBindings.empty() )
    {
        return std::nullopt;
    }
    SedOptionalSection section{};
    section.type = SedLogicalCogSectionType;
    appendU8(section.payload, kPayloadVersion);
    appendU64(section.payload, level.nextLogicalId);
    appendU32(section.payload, static_cast<std::uint32_t>(sectorIds.size()));
    for ( const auto& [sectorIndex, lid] : sectorIds )
    {
        appendI32(section.payload, sectorIndex);
        appendU64(section.payload, lid);
    }
    appendU32(section.payload, static_cast<std::uint32_t>(surfaceIds.size()));
    for ( const auto& [sectorIndex, surfaceIndex, lid] : surfaceIds )
    {
        appendI32(section.payload, sectorIndex);
        appendI32(section.payload, surfaceIndex);
        appendU64(section.payload, lid);
    }
    appendU32(section.payload, static_cast<std::uint32_t>(level.cogLogicalBindings.size()));
    for ( const CogLogicalBinding& binding : level.cogLogicalBindings )
    {
        appendI32(section.payload, binding.cogId);
        appendU32(section.payload, static_cast<std::uint32_t>(binding.parameterIndex));
        appendI32(section.payload, static_cast<std::int32_t>(binding.targetType));
        appendU64(section.payload, binding.logicalId);
        appendU8(section.payload, static_cast<std::uint8_t>(binding.policy));
    }
    return section;
}

bool applySedLogicalCogSection(
    Level& level, const std::span<const SedOptionalSection> sections)
{
    const SedOptionalSection* section = findSection(
        sections, SedLogicalCogSectionType, "logical COG bindings");
    if ( section == nullptr )
    {
        return false;
    }
    Reader reader{ section->payload };
    if ( reader.u8("version") != kPayloadVersion )
    {
        throw std::invalid_argument("Unsupported logical-COG SED extension version.");
    }
    const std::uint64_t nextLogicalId = reader.u64("nextLogicalId");
    const std::uint32_t sectorCount = reader.u32("sectorLogicalCount");
    std::vector<std::pair<std::int32_t, std::uint64_t>> sectorIds{};
    sectorIds.reserve(sectorCount);
    for ( std::uint32_t i = 0; i < sectorCount; ++i )
    {
        const std::int32_t sec = reader.i32("sectorIndex");
        const std::uint64_t lid = reader.u64("sectorLogicalId");
        if ( sec < 0 || static_cast<std::size_t>(sec) >= level.sectors.size() )
        {
            throw std::invalid_argument("Logical-COG sector index out of range.");
        }
        sectorIds.emplace_back(sec, lid);
    }
    const std::uint32_t surfaceCount = reader.u32("surfaceLogicalCount");
    std::vector<std::tuple<std::int32_t, std::int32_t, std::uint64_t>> surfaceIds{};
    surfaceIds.reserve(surfaceCount);
    for ( std::uint32_t i = 0; i < surfaceCount; ++i )
    {
        const std::int32_t sec = reader.i32("surfaceSectorIndex");
        const std::int32_t surf = reader.i32("surfaceIndex");
        const std::uint64_t lid = reader.u64("surfaceLogicalId");
        if ( sec < 0 || static_cast<std::size_t>(sec) >= level.sectors.size()
            || surf < 0 || static_cast<std::size_t>(surf) >= level.sectors[static_cast<std::size_t>(sec)].surfaces.size() )
        {
            throw std::invalid_argument("Logical-COG surface index out of range.");
        }
        surfaceIds.emplace_back(sec, surf, lid);
    }
    const std::uint32_t bindingCount = reader.u32("bindingCount");
    std::vector<CogLogicalBinding> bindings{};
    bindings.reserve(bindingCount);
    for ( std::uint32_t i = 0; i < bindingCount; ++i )
    {
        CogLogicalBinding b{};
        b.cogId = reader.i32("cogId");
        b.parameterIndex = reader.u32("parameterIndex");
        b.targetType = static_cast<CogType>(reader.i32("targetType"));
        b.logicalId = reader.u64("logicalId");
        const std::uint8_t pol = reader.u8("policy");
        if ( pol > static_cast<std::uint8_t>(CogSplitPolicy::PrimaryOnly) )
        {
            throw std::invalid_argument("Unknown CogSplitPolicy in SED extension.");
        }
        b.policy = static_cast<CogSplitPolicy>(pol);
        bindings.push_back(b);
    }
    reader.expectEnd("logical COG bindings");

    level.nextLogicalId = std::max<std::uint64_t>(1u, nextLogicalId);
    for ( const auto& [sec, lid] : sectorIds )
    {
        level.sectors[static_cast<std::size_t>(sec)].logicalId = lid;
    }
    for ( const auto& [sec, surf, lid] : surfaceIds )
    {
        level.sectors[static_cast<std::size_t>(sec)].surfaces[static_cast<std::size_t>(surf)].logicalId = lid;
    }
    level.cogLogicalBindings = std::move(bindings);
    return true;
}

std::optional<SedOptionalSection> makeSedLightingMetaSection(const Level& level)
{
    bool anySpot = false;
    for ( const SedLight& light : level.lights )
    {
        if ( light.spotDirection.has_value() )
        {
            anySpot = true;
            if ( !std::isfinite(light.spotDirection->x) || !std::isfinite(light.spotDirection->y)
                || !std::isfinite(light.spotDirection->z)
                || !std::isfinite(light.spotInnerConeDeg) || !std::isfinite(light.spotOuterConeDeg) )
            {
                throw std::invalid_argument("Non-finite spotlight value cannot be persisted.");
            }
        }
    }
    if ( !anySpot && level.lightingAdjustments.empty()
        && level.emissiveMaterialOverrides.empty() && !level.extendedRgbLightingForJk
        && !level.lastLightingBake.has_value() )
    {
        return std::nullopt;
    }
    SedOptionalSection section{};
    section.type = SedLightingMetaSectionType;
    const std::uint8_t payloadVersion = level.lastLightingBake.has_value() ? 2u : kPayloadVersion;
    appendU8(section.payload, payloadVersion);
    appendU8(section.payload, level.extendedRgbLightingForJk ? 1u : 0u);
    appendU32(section.payload, static_cast<std::uint32_t>(level.lights.size()));
    for ( const SedLight& light : level.lights )
    {
        appendU8(section.payload, light.spotDirection.has_value() ? 1u : 0u);
        if ( light.spotDirection.has_value() )
        {
            appendF64(section.payload, light.spotDirection->x);
            appendF64(section.payload, light.spotDirection->y);
            appendF64(section.payload, light.spotDirection->z);
            appendF64(section.payload, light.spotInnerConeDeg);
            appendF64(section.payload, light.spotOuterConeDeg);
        }
    }
    appendU32(section.payload, static_cast<std::uint32_t>(level.lightingAdjustments.size()));
    for ( const LightingAdjustmentEntry& adj : level.lightingAdjustments )
    {
        appendI32(section.payload, adj.sector);
        appendI32(section.payload, adj.surface);
        appendI32(section.payload, adj.corner);
        appendF32(section.payload, adj.delta.r);
        appendF32(section.payload, adj.delta.g);
        appendF32(section.payload, adj.delta.b);
        appendF32(section.payload, adj.delta.a);
        appendU8(section.payload, adj.overrideMode ? 1u : 0u);
    }
    appendU32(section.payload, static_cast<std::uint32_t>(level.emissiveMaterialOverrides.size()));
    for ( const EmissiveMaterialOverride& ov : level.emissiveMaterialOverrides )
    {
        appendString(section.payload, ov.material);
        appendU8(section.payload, ov.enabled ? 1u : 0u);
        appendF32(section.payload, ov.emission.r);
        appendF32(section.payload, ov.emission.g);
        appendF32(section.payload, ov.emission.b);
        appendF32(section.payload, ov.emission.a);
        appendF64(section.payload, ov.intensity);
        appendF64(section.payload, ov.range);
    }
    if ( level.lastLightingBake.has_value() )
    {
        const LastLightingBakeParameters& b = *level.lastLightingBake;
        appendU8(section.payload, b.rayTransport ? 1u : 0u);
        appendU8(section.payload, b.angleShading ? 1u : 0u);
        appendU8(section.payload, b.waterAbsorption ? 1u : 0u);
        appendF64(section.payload, b.emissiveIntensity);
        appendF64(section.payload, b.emissiveRange);
        appendF64(section.payload, b.bounceStrength);
        appendF64(section.payload, b.bounceRange);
        appendF64(section.payload, b.skyIntensity);
        appendF64(section.payload, b.skyRange);
        appendF32(section.payload, b.skyColor.r);
        appendF32(section.payload, b.skyColor.g);
        appendF32(section.payload, b.skyColor.b);
        appendF32(section.payload, b.skyColor.a);
        appendF64(section.payload, b.mirrorReflectivity);
        appendU8(section.payload, b.hasLightLimits ? 1u : 0u);
        appendF64(section.payload, b.lightFloor);
        appendF64(section.payload, b.lightCap);
        appendU32(section.payload, b.raySamples);
        appendU32(section.payload, b.rayBounces);
        appendF64(section.payload, b.rayReflectivity);
    }
    return section;
}

bool applySedLightingMetaSection(
    Level& level, const std::span<const SedOptionalSection> sections)
{
    const SedOptionalSection* section = findSection(
        sections, SedLightingMetaSectionType, "lighting metadata");
    if ( section == nullptr )
    {
        return false;
    }
    Reader reader{ section->payload };
    const std::uint8_t version = reader.u8("version");
    if ( version != kPayloadVersion && version != 2u )
    {
        throw std::invalid_argument("Unsupported lighting-metadata SED extension version.");
    }
    const bool extendedRgb = reader.u8("extendedRgbLightingForJk") != 0u;
    const std::uint32_t lightCount = reader.u32("lightCount");
    if ( lightCount != level.lights.size() )
    {
        throw std::invalid_argument("Lighting-metadata light count mismatch.");
    }
    std::vector<SedLight> lightsCopy = level.lights;
    for ( std::uint32_t i = 0; i < lightCount; ++i )
    {
        if ( reader.u8("hasSpot") != 0u )
        {
            const double dx = reader.f64("spotX");
            const double dy = reader.f64("spotY");
            const double dz = reader.f64("spotZ");
            const double inner = reader.f64("spotInner");
            const double outer = reader.f64("spotOuter");
            lightsCopy[i].spotDirection = TVector{ dx, dy, dz };
            lightsCopy[i].spotInnerConeDeg = inner;
            lightsCopy[i].spotOuterConeDeg = outer;
        }
    }
    const std::uint32_t adjCount = reader.u32("adjustmentCount");
    std::vector<LightingAdjustmentEntry> adjustments{};
    adjustments.reserve(adjCount);
    for ( std::uint32_t i = 0; i < adjCount; ++i )
    {
        LightingAdjustmentEntry e{};
        e.sector = reader.i32("adjSector");
        e.surface = reader.i32("adjSurface");
        e.corner = reader.i32("adjCorner");
        e.delta.r = reader.f32("adjR");
        e.delta.g = reader.f32("adjG");
        e.delta.b = reader.f32("adjB");
        e.delta.a = reader.f32("adjA");
        e.overrideMode = reader.u8("adjOverride") != 0u;
        adjustments.push_back(e);
    }
    const std::uint32_t ovCount = reader.u32("emissiveOverrideCount");
    std::vector<EmissiveMaterialOverride> overrides{};
    overrides.reserve(ovCount);
    for ( std::uint32_t i = 0; i < ovCount; ++i )
    {
        EmissiveMaterialOverride ov{};
        ov.material = reader.string("ovMaterial");
        ov.enabled = reader.u8("ovEnabled") != 0u;
        ov.emission.r = reader.f32("ovR");
        ov.emission.g = reader.f32("ovG");
        ov.emission.b = reader.f32("ovB");
        ov.emission.a = reader.f32("ovA");
        ov.intensity = reader.f64("ovIntensity");
        ov.range = reader.f64("ovRange");
        overrides.push_back(std::move(ov));
    }
    std::optional<LastLightingBakeParameters> lastBake{};
    if ( version == 2u )
    {
        LastLightingBakeParameters b{};
        b.rayTransport = reader.u8("lastBakeRayTransport") != 0u;
        b.angleShading = reader.u8("lastBakeAngleShading") != 0u;
        b.waterAbsorption = reader.u8("lastBakeWaterAbsorption") != 0u;
        b.emissiveIntensity = reader.f64("lastBakeEmissiveIntensity");
        b.emissiveRange = reader.f64("lastBakeEmissiveRange");
        b.bounceStrength = reader.f64("lastBakeBounceStrength");
        b.bounceRange = reader.f64("lastBakeBounceRange");
        b.skyIntensity = reader.f64("lastBakeSkyIntensity");
        b.skyRange = reader.f64("lastBakeSkyRange");
        b.skyColor.r = reader.f32("lastBakeSkyR");
        b.skyColor.g = reader.f32("lastBakeSkyG");
        b.skyColor.b = reader.f32("lastBakeSkyB");
        b.skyColor.a = reader.f32("lastBakeSkyA");
        b.mirrorReflectivity = reader.f64("lastBakeMirrorReflectivity");
        b.hasLightLimits = reader.u8("lastBakeHasLimits") != 0u;
        b.lightFloor = reader.f64("lastBakeLightFloor");
        b.lightCap = reader.f64("lastBakeLightCap");
        b.raySamples = reader.u32("lastBakeRaySamples");
        b.rayBounces = reader.u32("lastBakeRayBounces");
        b.rayReflectivity = reader.f64("lastBakeRayReflectivity");
        lastBake = b;
    }
    reader.expectEnd("lighting metadata");

    level.extendedRgbLightingForJk = extendedRgb;
    level.lights = std::move(lightsCopy);
    level.lightingAdjustments = std::move(adjustments);
    level.emissiveMaterialOverrides = std::move(overrides);
    level.lastLightingBake = lastBake;
    return true;
}

std::optional<SedOptionalSection> makeSedWorkspaceMetaSection(const Level& level)
{
    std::vector<std::pair<std::int32_t, std::uint32_t>> sectorFlags{};
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        if ( level.sectors[i].editorFlags != 0u )
        {
            sectorFlags.emplace_back(static_cast<std::int32_t>(i), level.sectors[i].editorFlags);
        }
    }
    std::vector<std::pair<std::int32_t, std::uint32_t>> thingFlags{};
    for ( std::size_t i = 0; i < level.things.size(); ++i )
    {
        if ( level.things[i].editorFlags != 0u )
        {
            thingFlags.emplace_back(static_cast<std::int32_t>(i), level.things[i].editorFlags);
        }
    }
    if ( sectorFlags.empty() && thingFlags.empty() && level.selectionSets.empty()
        && level.linkedPrefabDefinitions.empty() && level.linkedPrefabInstances.empty() )
    {
        return std::nullopt;
    }
    SedOptionalSection section{};
    section.type = SedWorkspaceMetaSectionType;
    appendU8(section.payload, kPayloadVersion);
    appendU32(section.payload, static_cast<std::uint32_t>(sectorFlags.size()));
    for ( const auto& [idx, fl] : sectorFlags )
    {
        appendI32(section.payload, idx);
        appendU32(section.payload, fl);
    }
    appendU32(section.payload, static_cast<std::uint32_t>(thingFlags.size()));
    for ( const auto& [idx, fl] : thingFlags )
    {
        appendI32(section.payload, idx);
        appendU32(section.payload, fl);
    }
    appendU32(section.payload, static_cast<std::uint32_t>(level.selectionSets.size()));
    for ( const SelectionSet& set : level.selectionSets )
    {
        appendString(section.payload, set.name);
        appendU32(section.payload, static_cast<std::uint32_t>(set.sectors.size()));
        for ( const std::int32_t s : set.sectors ) appendI32(section.payload, s);
        appendU32(section.payload, static_cast<std::uint32_t>(set.surfaces.size()));
        for ( const SurfaceRef r : set.surfaces )
        {
            appendI32(section.payload, r.sector);
            appendI32(section.payload, r.surface);
        }
        appendU32(section.payload, static_cast<std::uint32_t>(set.things.size()));
        for ( const std::int32_t t : set.things ) appendI32(section.payload, t);
        appendU32(section.payload, static_cast<std::uint32_t>(set.lights.size()));
        for ( const std::int32_t l : set.lights ) appendI32(section.payload, l);
    }
    appendU32(section.payload, static_cast<std::uint32_t>(level.linkedPrefabDefinitions.size()));
    for ( const LinkedPrefabDefinition& def : level.linkedPrefabDefinitions )
    {
        appendString(section.payload, def.id);
        appendString(section.payload, def.name);
        appendString(section.payload, def.serializedPrefabText);
        appendString(section.payload, def.contentSha256Hex);
    }
    appendU32(section.payload, static_cast<std::uint32_t>(level.linkedPrefabInstances.size()));
    for ( const LinkedPrefabInstance& inst : level.linkedPrefabInstances )
    {
        appendString(section.payload, inst.instanceId);
        appendString(section.payload, inst.definitionId);
        appendF64(section.payload, inst.origin.x);
        appendF64(section.payload, inst.origin.y);
        appendF64(section.payload, inst.origin.z);
        appendF64(section.payload, inst.rotation.x);
        appendF64(section.payload, inst.rotation.y);
        appendF64(section.payload, inst.rotation.z);
        appendU32(section.payload, static_cast<std::uint32_t>(inst.sectorIds.size()));
        for ( const std::int32_t sid : inst.sectorIds ) appendI32(section.payload, sid);
        appendU32(section.payload, static_cast<std::uint32_t>(inst.materialOverrides.size()));
        for ( const auto& [fromMat, toMat] : inst.materialOverrides )
        {
            appendString(section.payload, fromMat);
            appendString(section.payload, toMat);
        }
    }
    return section;
}

bool applySedWorkspaceMetaSection(
    Level& level, const std::span<const SedOptionalSection> sections)
{
    const SedOptionalSection* section = findSection(
        sections, SedWorkspaceMetaSectionType, "workspace metadata");
    if ( section == nullptr )
    {
        return false;
    }
    Reader reader{ section->payload };
    if ( reader.u8("version") != kPayloadVersion )
    {
        throw std::invalid_argument("Unsupported workspace-metadata SED extension version.");
    }
    const std::uint32_t secFlagCount = reader.u32("sectorFlagCount");
    std::vector<std::pair<std::int32_t, std::uint32_t>> secFlags{};
    secFlags.reserve(secFlagCount);
    for ( std::uint32_t i = 0; i < secFlagCount; ++i )
    {
        const std::int32_t idx = reader.i32("sectorIdx");
        const std::uint32_t fl = reader.u32("sectorFlags");
        if ( idx < 0 || static_cast<std::size_t>(idx) >= level.sectors.size() )
        {
            throw std::invalid_argument("Workspace-metadata sector index out of range.");
        }
        secFlags.emplace_back(idx, fl);
    }
    const std::uint32_t thingFlagCount = reader.u32("thingFlagCount");
    std::vector<std::pair<std::int32_t, std::uint32_t>> tFlags{};
    tFlags.reserve(thingFlagCount);
    for ( std::uint32_t i = 0; i < thingFlagCount; ++i )
    {
        const std::int32_t idx = reader.i32("thingIdx");
        const std::uint32_t fl = reader.u32("thingFlags");
        if ( idx < 0 || static_cast<std::size_t>(idx) >= level.things.size() )
        {
            throw std::invalid_argument("Workspace-metadata thing index out of range.");
        }
        tFlags.emplace_back(idx, fl);
    }
    const std::uint32_t setCount = reader.u32("selectionSetCount");
    std::vector<SelectionSet> sets{};
    sets.reserve(setCount);
    for ( std::uint32_t i = 0; i < setCount; ++i )
    {
        SelectionSet set{};
        set.name = reader.string("setName");
        const std::uint32_t sc = reader.u32("setSectors");
        set.sectors.reserve(sc);
        for ( std::uint32_t j = 0; j < sc; ++j ) set.sectors.push_back(reader.i32("s"));
        const std::uint32_t fc = reader.u32("setSurfaces");
        set.surfaces.reserve(fc);
        for ( std::uint32_t j = 0; j < fc; ++j )
        {
            const std::int32_t s = reader.i32("rs");
            const std::int32_t f = reader.i32("rf");
            set.surfaces.push_back(SurfaceRef{ s, f });
        }
        const std::uint32_t tc = reader.u32("setThings");
        set.things.reserve(tc);
        for ( std::uint32_t j = 0; j < tc; ++j ) set.things.push_back(reader.i32("t"));
        const std::uint32_t lc = reader.u32("setLights");
        set.lights.reserve(lc);
        for ( std::uint32_t j = 0; j < lc; ++j ) set.lights.push_back(reader.i32("l"));
        sets.push_back(std::move(set));
    }
    const std::uint32_t defCount = reader.u32("prefabDefCount");
    std::vector<LinkedPrefabDefinition> defs{};
    defs.reserve(defCount);
    for ( std::uint32_t i = 0; i < defCount; ++i )
    {
        LinkedPrefabDefinition def{};
        def.id = reader.string("defId");
        def.name = reader.string("defName");
        def.serializedPrefabText = reader.string("defText");
        def.contentSha256Hex = reader.string("defSha");
        defs.push_back(std::move(def));
    }
    const std::uint32_t instCount = reader.u32("prefabInstCount");
    std::vector<LinkedPrefabInstance> insts{};
    insts.reserve(instCount);
    for ( std::uint32_t i = 0; i < instCount; ++i )
    {
        LinkedPrefabInstance inst{};
        inst.instanceId = reader.string("instId");
        inst.definitionId = reader.string("instDefId");
        inst.origin.x = reader.f64("ox");
        inst.origin.y = reader.f64("oy");
        inst.origin.z = reader.f64("oz");
        inst.rotation.x = reader.f64("rx");
        inst.rotation.y = reader.f64("ry");
        inst.rotation.z = reader.f64("rz");
        const std::uint32_t sidCount = reader.u32("sidCount");
        inst.sectorIds.reserve(sidCount);
        for ( std::uint32_t j = 0; j < sidCount; ++j ) inst.sectorIds.push_back(reader.i32("sid"));
        const std::uint32_t ovCount = reader.u32("matOvCount");
        inst.materialOverrides.reserve(ovCount);
        for ( std::uint32_t j = 0; j < ovCount; ++j )
        {
            std::string from = reader.string("matFrom");
            std::string to = reader.string("matTo");
            inst.materialOverrides.emplace_back(std::move(from), std::move(to));
        }
        insts.push_back(std::move(inst));
    }
    reader.expectEnd("workspace metadata");

    for ( const auto& [idx, fl] : secFlags )
    {
        level.sectors[static_cast<std::size_t>(idx)].editorFlags = fl;
    }
    for ( const auto& [idx, fl] : tFlags )
    {
        level.things[static_cast<std::size_t>(idx)].editorFlags = fl;
    }
    level.selectionSets = std::move(sets);
    level.linkedPrefabDefinitions = std::move(defs);
    level.linkedPrefabInstances = std::move(insts);
    return true;
}

namespace
{

// The optional section is a source baseline. Current geometry, templates,
// COGs and project settings always come from the editable native Level.
constexpr std::size_t kSourceHashLength = 64;
constexpr std::size_t kSourceOverhead = 9 + kSourceHashLength;

std::size_t sourceLimit(const ProjectType kind)
{
    return (kind == ProjectType::IJIM ? 32u : 8u) * 1024u * 1024u;
}

void checkLevelSource(const ProjectType kind, const std::string& text, const std::string& digest)
{
    if ( text.empty() || text.size() > sourceLimit(kind) || text.find('\0') != std::string::npos
        || digest.size() != kSourceHashLength || jklSourceSha256Hex(text) != digest )
    {
        throw std::invalid_argument("Invalid or changed JKL/NDY source in the native project.");
    }
}

} // namespace

std::optional<SedOptionalSection> makeSedLevelImportSection(const Level& level)
{
    if ( (level.kind != ProjectType::DroidWorks && level.kind != ProjectType::IJIM)
        || (level.retainedJklSourceText.empty() && level.retainedJklSourceHash.empty()) )
    {
        return std::nullopt;
    }
    checkLevelSource(level.kind, level.retainedJklSourceText, level.retainedJklSourceHash);
    SedOptionalSection section{};
    section.type = level.kind == ProjectType::IJIM ? SedIjimImportSectionType : SedDroidWorksImportSectionType;
    section.payload.reserve(kSourceOverhead + level.retainedJklSourceText.size());
    appendU8(section.payload, kPayloadVersion);
    appendString(section.payload, level.retainedJklSourceHash);
    appendString(section.payload, level.retainedJklSourceText);
    return section;
}

bool applySedLevelImportSection(Level& level, const std::span<const SedOptionalSection> sections)
{
    const auto* dw = findSection(sections, SedDroidWorksImportSectionType, "DroidWorks JKL baseline");
    const auto* indy = findSection(sections, SedIjimImportSectionType, "Indy NDY baseline");
    const auto* section = indy != nullptr ? indy : dw;
    if ( section == nullptr )
    {
        return false;
    }
    const auto kind = indy != nullptr ? ProjectType::IJIM : ProjectType::DroidWorks;
    const auto validVersion = [kind](const auto version)
    {
        return kind == ProjectType::IJIM ? version == 2 || version == 3 : version == 1;
    };
    Reader reader{ section->payload };
    if ( (dw != nullptr && indy != nullptr) || level.kind != kind || !validVersion(level.header.version)
        || section->payload.size() > sourceLimit(kind) + kSourceOverhead
        || reader.u8("level import version") != kPayloadVersion )
    {
        throw std::invalid_argument("Invalid JKL/NDY baseline version, project or size.");
    }
    const auto hash = reader.string("level import SHA-256");
    const auto source = reader.string("level import source");
    reader.expectEnd("level import");
    checkLevelSource(kind, source, hash);

    Level baseline{};
    try
    {
        // Reconstruct derived indices with the real reader, without external
        // resource lookups. A static resource bank has no SECTORS section.
        std::istringstream input(source);
        JklLoadOptions load{};
        load.projectType = kind;
        load.requireSectionHeader = true;
        load.requireLevelIdentity = true;
        baseline = loadFromJKL(input, load);
    }
    catch ( const std::runtime_error& e )
    {
        throw std::invalid_argument(std::string("Invalid JKL/NDY baseline: ") + e.what());
    }
    if ( baseline.kind != kind || !validVersion(baseline.header.version)
        || baseline.retainedJklSourceHash != hash )
    {
        throw std::invalid_argument("The retained JKL/NDY does not match its project.");
    }

    // The current scene can legitimately be very different from its source.
    // The exporter's topology and slot checks decide which entries to reuse.
    level.retainedJklSourceText = std::move(baseline.retainedJklSourceText);
    level.retainedJklSourceHash = std::move(baseline.retainedJklSourceHash);
    level.retainedJklUnknownSections = std::move(baseline.retainedJklUnknownSections);
    level.retainedJklHeaderUnknownLines = std::move(baseline.retainedJklHeaderUnknownLines);
    level.retainedJklSectorUnknownLines = std::move(baseline.retainedJklSectorUnknownLines);
    level.importedGeoWorldVertices = std::move(baseline.importedGeoWorldVertices);
    level.importedGeoWorldTexVertices = std::move(baseline.importedGeoWorldTexVertices);
    level.importedGeoAdjoinFlags = std::move(baseline.importedGeoAdjoinFlags);
    level.importedGeoAdjoinMirrors = std::move(baseline.importedGeoAdjoinMirrors);
    level.importedGeoVertexIndices = std::move(baseline.importedGeoVertexIndices);
    level.importedGeoSurfaceIndices = std::move(baseline.importedGeoSurfaceIndices);
    level.importedGeoTexVertexIndices = std::move(baseline.importedGeoTexVertexIndices);
    level.importedGeoAdjoinIndices = std::move(baseline.importedGeoAdjoinIndices);
    level.importedGeoMaterialIndices = std::move(baseline.importedGeoMaterialIndices);
    level.importedGeoSurfaceCount = baseline.importedGeoSurfaceCount;
    level.importedGeoAdjoinCount = baseline.importedGeoAdjoinCount;
    return true;
}

void appendSedExtendedSections(
    const Level& level, std::vector<SedOptionalSection>& out)
{
    if ( auto source = makeSedLevelImportSection(level) )
    {
        out.push_back(std::move(*source));
    }
    if ( const auto s = makeSedLogicalCogSection(level) )
    {
        out.push_back(*s);
    }
    if ( const auto s = makeSedLightingMetaSection(level) )
    {
        out.push_back(*s);
    }
    if ( const auto s = makeSedWorkspaceMetaSection(level) )
    {
        out.push_back(*s);
    }
}

void applySedExtendedSections(
    Level& level, const std::span<const SedOptionalSection> sections)
{
    (void)applySedLevelImportSection(level, sections);
    (void)applySedLogicalCogSection(level, sections);
    (void)applySedLightingMetaSection(level, sections);
    (void)applySedWorkspaceMetaSection(level, sections);
}

} // namespace sed::assets
