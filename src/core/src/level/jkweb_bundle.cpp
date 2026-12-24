#include "sed/level/jkweb_bundle.hpp"

#include "sed/assets/episode.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/models_dat.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

constexpr std::array<std::string_view, 10> kReservedRetailEpisodes = {
    "jk1", "jk1ctf", "jk1mp", "jk1demo", "jk1mpdem",
    "jk1mpdemo", "jkm", "jkm_kfy", "jkm_mp", "jkm_saber",
};

constexpr std::array<std::string_view, 13> kModResourceDirs = {
    "3do", "mat", "cog", "misc", "sound", "ui", "jkl",
    "ai", "voice", "cmp", "key", "snd", "pup",
};

constexpr std::array<std::string_view, 14> kExcludedExtensions = {
    "exe", "dll", "ico", "ini", "txt", "url", "pdf",
    "htm", "html", "zip", "rar", "7z", "bak", "tmp",
};

constexpr std::array<std::string_view, 3> kOptionalGraphicsPacks = {
    "jke.gob", "jkr.gob", "jk hd models.gob",
};

std::string shaHex(const std::string_view bytes)
{
    return sed::assets::jklSourceSha256Hex(bytes);
}

std::string normalizeForwardPath(std::string_view rel)
{
    std::string out(rel);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

std::string stripArchiveExt(std::string_view name)
{
    std::string trimmed = sed::text::trim(name);
    if ( trimmed.size() > 4u )
    {
        const std::string tail = sed::text::lowerAscii(std::string_view(trimmed).substr(trimmed.size() - 4u));
        if ( tail == ".gob" || tail == ".goo" )
        {
            trimmed.resize(trimmed.size() - 4u);
        }
    }
    return trimmed;
}

bool isForbiddenFilenameChar(const unsigned char ch) noexcept
{
    if ( ch < 0x20u || ch > 0x7Eu )
    {
        return true;
    }
    switch ( static_cast<char>(ch) )
    {
    case '/':
    case '\\':
    case ':':
    case '*':
    case '?':
    case '"':
    case '<':
    case '>':
    case '|':
        return true;
    default:
        return false;
    }
}

std::uint64_t estimateDeflateBlockBytes(const std::string_view block) noexcept
{
    if ( block.empty() )
    {
        return 0u;
    }
    // Fast deterministic LZ77 match counter (32 KiB window, 4096-bucket 3-byte hash)
    // + empirical Shannon entropy estimate for unmatched literals.
    constexpr std::size_t kHashBits = 12u;
    constexpr std::size_t kHashSize = 1u << kHashBits;
    constexpr std::size_t kWindow = 32768u;
    constexpr std::size_t kMaxMatch = 258u;

    std::array<std::int32_t, kHashSize> head{};
    head.fill(-1);
    std::array<std::uint64_t, 256u> literalFreq{};
    literalFreq.fill(0u);

    const std::size_t n = block.size();
    const auto* data = reinterpret_cast<const std::uint8_t*>(block.data());
    auto hash3 = [data](const std::size_t pos) noexcept -> std::size_t
    {
        const std::uint32_t v = (static_cast<std::uint32_t>(data[pos]) << 16u)
            | (static_cast<std::uint32_t>(data[pos + 1u]) << 8u)
            | static_cast<std::uint32_t>(data[pos + 2u]);
        return static_cast<std::size_t>((v * 2654435761u) >> (32u - kHashBits));
    };

    std::uint64_t literals = 0u;
    std::uint64_t matches = 0u;
    std::size_t i = 0u;
    while ( i < n )
    {
        if ( i + 3u <= n )
        {
            const std::size_t h = hash3(i);
            const std::int32_t prev = head[h];
            head[h] = static_cast<std::int32_t>(i);
            if ( prev >= 0 )
            {
                const std::size_t dist = i - static_cast<std::size_t>(prev);
                if ( dist > 0u && dist <= kWindow )
                {
                    std::size_t len = 0u;
                    const std::size_t maxLen = std::min<std::size_t>(kMaxMatch, n - i);
                    while ( len < maxLen && data[static_cast<std::size_t>(prev) + len] == data[i + len] )
                    {
                        ++len;
                    }
                    if ( len >= 3u )
                    {
                        ++matches;
                        i += len;
                        continue;
                    }
                }
            }
        }
        ++literalFreq[data[i]];
        ++literals;
        ++i;
    }

    double literalBits = 0.0;
    if ( literals > 0u )
    {
        const double invLit = 1.0 / static_cast<double>(literals);
        for ( const std::uint64_t freq : literalFreq )
        {
            if ( freq > 0u )
            {
                const double p = static_cast<double>(freq) * invLit;
                literalBits -= static_cast<double>(freq) * std::log2(p);
            }
        }
        // Account for fixed/dynamic Huffman symbol overhead (~0.5 bits/literal minimum).
        literalBits = std::max(literalBits, static_cast<double>(literals) * 1.5);
    }
    // Each LZ77 (length, distance) pair averages ~22 bits in DEFLATE (length code + extra + dist code + extra).
    const double totalBits = literalBits + static_cast<double>(matches) * 22.0 + 160.0;
    const auto deflated = static_cast<std::uint64_t>(std::ceil(totalBits / 8.0));
    const std::uint64_t storedCap = static_cast<std::uint64_t>(n) + 5u;
    return std::min(deflated, storedCap);
}

bool isTopLevelDirAllowed(const std::string_view topDir, const EngineProfileSpec& profile) noexcept
{
    for ( const std::string_view allowed : kModResourceDirs )
    {
        if ( sed::text::iequalsAscii(topDir, allowed) )
        {
            return true;
        }
    }
    if ( profile.supportsJkgmPbr && sed::text::iequalsAscii(topDir, "jkgm") )
    {
        return true;
    }
    return false;
}

bool isUnsupportedTargetAssetPath(const std::string_view lowerPath, const EngineProfileSpec& profile) noexcept
{
    if ( !profile.supportsLevelFogJson && lowerPath == "misc/fog.json" )
    {
        return true;
    }
    if ( !profile.supportsJkgmPbr && (lowerPath == "jkgm" || lowerPath.starts_with("jkgm/")) )
    {
        return true;
    }
    return false;
}

bool cogStringsContainsLevelName(const std::string_view uniText, const std::string_view levelFileName)
{
    try
    {
        std::istringstream in{ std::string(uniText) };
        const sed::assets::CogStringsFile file = sed::assets::loadFromCogStringsUni(in);
        const std::string levelUpper = sed::text::upperAscii(levelFileName);
        if ( file.find(levelUpper) != nullptr )
        {
            return true;
        }
        if ( levelUpper.ends_with(".JKL") )
        {
            const std::string stem = levelUpper.substr(0u, levelUpper.size() - 4u);
            if ( file.find(stem) != nullptr )
            {
                return true;
            }
        }
        // Also check generic "LEVEL_01" or non-empty table containing level filename substring.
        for ( const auto& e : file.entries )
        {
            if ( sed::text::iequalsAscii(e.key, levelFileName) )
            {
                return true;
            }
        }
    }
    catch ( const std::exception& )
    {
        return false;
    }
    return false;
}

std::string buildCanonicalManifestSha(const JkWebBundlePlan& plan)
{
    std::ostringstream oss;
    oss << "mode=" << (plan.mode == JkWebBundleMode::EpisodeArchive ? "episode" : "mod") << '\n'
        << "profile=" << plan.targetProfileName << '\n'
        << "basename=" << plan.normalizedBasename << '\n'
        << "ext=" << plan.archiveExtension << '\n'
        << "canBuild=" << (plan.canBuild ? "1" : "0") << '\n'
        << "outputSha=" << plan.outputSha256 << '\n'
        << "fingerprint=" << plan.fingerprintSha256 << '\n';
    for ( const auto& e : plan.entries )
    {
        oss << "E|" << e.path << '|' << e.bytes << '|' << e.sha256 << '\n';
    }
    for ( const auto& s : plan.strippedEntries )
    {
        oss << "S|" << s << '\n';
    }
    for ( const auto& i : plan.issues )
    {
        oss << "I|" << i.severity << '|' << i.code << '|' << i.reference << '\n';
    }
    return shaHex(oss.str());
}

} // namespace

std::span<const std::string_view> reservedRetailEpisodeNames() noexcept
{
    return kReservedRetailEpisodes;
}

bool isReservedRetailEpisodeName(const std::string_view nameOrFileName) noexcept
{
    const std::string stem = sed::text::lowerAscii(stripArchiveExt(nameOrFileName));
    for ( const std::string_view reserved : kReservedRetailEpisodes )
    {
        if ( stem == reserved )
        {
            return true;
        }
    }
    return false;
}

bool isValidJkWebEpisodeBasename(const std::string_view basename) noexcept
{
    if ( basename.empty() || basename.size() > kJkWebMaxEpisodeBasenameLen )
    {
        return false;
    }
    if ( basename.front() == '.' || basename.find("..") != std::string_view::npos )
    {
        return false;
    }
    for ( const char ch : basename )
    {
        if ( isForbiddenFilenameChar(static_cast<unsigned char>(ch)) )
        {
            return false;
        }
    }
    return true;
}

std::span<const std::string_view> jkWebModResourceDirs() noexcept
{
    return kModResourceDirs;
}

std::span<const std::string_view> jkWebExcludedExtensions() noexcept
{
    return kExcludedExtensions;
}

bool isJkWebExcludedExtension(std::string_view extension) noexcept
{
    if ( !extension.empty() && extension.front() == '.' )
    {
        extension.remove_prefix(1);
    }
    for ( const std::string_view ex : kExcludedExtensions )
    {
        if ( sed::text::iequalsAscii(extension, ex) )
        {
            return true;
        }
    }
    return false;
}

std::span<const std::string_view> jkWebOptionalLocalGraphicsPacks() noexcept
{
    return kOptionalGraphicsPacks;
}

bool isJkWebOptionalGraphicsPack(const std::string_view fileName) noexcept
{
    const std::string low = sed::text::lowerAscii(sed::text::trim(fileName));
    for ( const std::string_view pack : kOptionalGraphicsPacks )
    {
        if ( low == pack )
        {
            return true;
        }
    }
    return false;
}

bool isValidJkWebRelativePath(const std::string_view relPath, std::string* reasonOut)
{
    if ( relPath.empty() || relPath.size() > kJkWebMaxPathLen )
    {
        if ( reasonOut )
        {
            *reasonOut = relPath.empty()
                ? "Relative path is empty."
                : "Relative path exceeds JKWeb MAX_PATH (127 bytes).";
        }
        return false;
    }
    for ( const char ch : relPath )
    {
        const auto uc = static_cast<unsigned char>(ch);
        if ( uc < 0x20u || uc > 0x7Eu )
        {
            if ( reasonOut )
            {
                *reasonOut = "Relative path contains non-ASCII or control characters.";
            }
            return false;
        }
    }

    std::size_t start = 0u;
    std::size_t partCount = 0u;
    while ( start <= relPath.size() )
    {
        const std::size_t slash = relPath.find('/', start);
        const std::string_view part = (slash == std::string_view::npos)
            ? relPath.substr(start)
            : relPath.substr(start, slash - start);
        ++partCount;
        if ( partCount > kJkWebMaxDepth + 1u )
        {
            if ( reasonOut )
            {
                *reasonOut = "Relative path exceeds JKWeb MAX_DEPTH (8 directories).";
            }
            return false;
        }
        if ( part.empty() || part == "." || part == ".." )
        {
            if ( reasonOut )
            {
                *reasonOut = "Relative path contains empty or dot path component.";
            }
            return false;
        }
        if ( part.back() == ' ' || part.back() == '.' )
        {
            if ( reasonOut )
            {
                *reasonOut = "Path component ends with space or dot.";
            }
            return false;
        }
        for ( const char ch : part )
        {
            if ( ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"'
                || ch == '<' || ch == '>' || ch == '|' )
            {
                if ( reasonOut )
                {
                    *reasonOut = "Path component contains illegal Windows/GOB character.";
                }
                return false;
            }
        }
        if ( slash == std::string_view::npos )
        {
            break;
        }
        start = slash + 1u;
    }
    return true;
}

bool isJkWebPackableModPath(const std::string_view relPath) noexcept
{
    if ( relPath.empty() )
    {
        return false;
    }
    std::size_t start = 0u;
    std::string_view lastPart{};
    while ( start <= relPath.size() )
    {
        const std::size_t slash = relPath.find_first_of("/\\", start);
        const std::string_view part = (slash == std::string_view::npos)
            ? relPath.substr(start)
            : relPath.substr(start, slash - start);
        if ( part.empty() || part.front() == '.' || sed::text::iequalsAscii(part, "__macosx") )
        {
            return false;
        }
        lastPart = part;
        if ( slash == std::string_view::npos )
        {
            break;
        }
        start = slash + 1u;
    }

    if ( sed::text::iequalsAscii(lastPart, "thumbs.db")
        || sed::text::iequalsAscii(lastPart, "desktop.ini") )
    {
        return false;
    }
    const std::size_t dot = lastPart.rfind('.');
    if ( dot != std::string_view::npos && dot + 1u < lastPart.size() )
    {
        if ( isJkWebExcludedExtension(lastPart.substr(dot + 1u)) )
        {
            return false;
        }
    }
    return true;
}

bool isHostableEpisodeType(const int episodeType, const ProjectType game) noexcept
{
    if ( episodeType <= 0 )
    {
        return false;
    }
    const int mask = (game == ProjectType::MOTS) ? kJkWebHostTypesMots : kJkWebHostTypesJk1;
    return (episodeType & mask) != 0;
}

WireTransferEstimate estimateJkWebWireTransfer(const std::string_view payloadBytes) noexcept
{
    WireTransferEstimate est{};
    est.rawBytes = payloadBytes.size();
    if ( payloadBytes.empty() )
    {
        return est;
    }
    std::size_t offset = 0u;
    while ( offset < payloadBytes.size() )
    {
        const std::size_t len = std::min<std::size_t>(kJkWebDeflateBlockBytes, payloadBytes.size() - offset);
        est.estimatedDeflateWireBytes += estimateDeflateBlockBytes(payloadBytes.substr(offset, len));
        ++est.blockCount;
        offset += len;
    }
    est.compressionRatio = static_cast<double>(est.estimatedDeflateWireBytes) / static_cast<double>(est.rawBytes);
    est.estimatedP2pSeconds = static_cast<double>(est.estimatedDeflateWireBytes) / kJkWebDirectTransferBytesPerSec;
    est.estimatedRelaySeconds = static_cast<double>(est.estimatedDeflateWireBytes) / kJkWebRelayTransferBytesPerSec;
    return est;
}

bool JkWebBundlePlan::hasErrors() const noexcept
{
    for ( const auto& issue : issues )
    {
        if ( issue.severity == "error" )
        {
            return true;
        }
    }
    return false;
}

bool JkWebBundlePlan::hasIssue(const std::string_view code) const noexcept
{
    for ( const auto& issue : issues )
    {
        if ( issue.code == code )
        {
            return true;
        }
    }
    return false;
}

JkWebBundlePlan planJkWebBundle(const JkWebBundleRequest& request)
{
    const EngineProfileSpec& profile = engineProfileSpec(request.targetProfile);

    JkWebBundlePlan plan{};
    plan.mode = request.mode;
    plan.targetProfile = request.targetProfile;
    plan.targetProfileName = std::string(profile.name);

    auto addIssue = [&](const char* severity, std::string code, std::string reference, std::string message)
    {
        plan.issues.push_back(JkWebBundleIssue{
            .severity = severity,
            .code = std::move(code),
            .reference = std::move(reference),
            .message = std::move(message),
        });
    };

    if ( request.mode == JkWebBundleMode::EpisodeArchive )
    {
        const std::string expectedExt = (request.game == ProjectType::MOTS) ? ".goo" : ".gob";
        std::string ext = sed::text::lowerAscii(request.archiveExtension.empty() ? expectedExt : request.archiveExtension);
        if ( ext != ".gob" && ext != ".goo" )
        {
            addIssue("error", "InvalidArchiveExtension", ext,
                "Episode archive extension must be '.gob' (JKDF2) or '.goo' (MotS).");
            ext = expectedExt;
        }
        else if ( ext != expectedExt )
        {
            addIssue("warning", "ArchiveExtensionGameMismatch", ext,
                "Expected '" + expectedExt + "' for selected game; JKWeb filters episodes strictly by game extension.");
        }
        plan.archiveExtension = ext;

        const std::string stem = stripArchiveExt(request.outputBasename);
        plan.normalizedBasename = stem;
        if ( stem.empty() || !isValidJkWebEpisodeBasename(stem) )
        {
            addIssue("error", "InvalidEpisodeBasename", request.outputBasename,
                "Episode basename must be 1..31 valid filename characters with no leading dot or '..'.");
        }
        if ( isReservedRetailEpisodeName(stem) )
        {
            addIssue("error", "ReservedRetailEpisodeName", stem,
                "Episode basename '" + stem + "' matches a reserved retail episode (never transferred over JKMT).");
        }

        // Validate episode.jk TYPE against HOST_TYPES / Online Co-op.
        const int epType = static_cast<int>(request.packageRequest.episodeType);
        if ( request.targetProfile == EngineProfileId::JkWeb )
        {
            if ( epType == 1 )
            {
                if ( request.requireHostableMultiplayer )
                {
                    addIssue("error", "EpisodeTypeNotHostable", request.packageRequest.levelFileName,
                        "TYPE 1 single-player episode is not in JKWeb HOST_TYPES (requires 2|4|8 for JK1 or 2|4|8|16 for MotS).");
                }
                else
                {
                    addIssue("warning", "EpisodeTypeSinglePlayerRequiresCoopToggle", request.packageRequest.levelFileName,
                        "TYPE 1 single-player episode requires JKWeb's Experimental Co-op toggle to appear on Host screen.");
                }
            }
            else if ( !isHostableEpisodeType(epType, request.game) )
            {
                addIssue("error", "EpisodeTypeNotHostable", request.packageRequest.levelFileName,
                    "episode.jk TYPE " + std::to_string(epType) + " does not match JKWeb HOST_TYPES.");
            }
        }
        else if ( request.targetProfile == EngineProfileId::OpenJkdf2MotsFixes )
        {
            if ( epType != 1 && !isHostableEpisodeType(epType, request.game) )
            {
                addIssue("warning", "EpisodeTypeUnusual", request.packageRequest.levelFileName,
                    "episode.jk TYPE " + std::to_string(epType) + " is neither Co-op (1) nor standard MP HOST_TYPES.");
            }
        }

        // Run shared deterministic core package planner for the base episode + JKL + resolved dependencies.
        PackageRequest pkgReq = request.packageRequest;
        pkgReq.archiveExtension = ext;
        pkgReq.engineProfile = std::nullopt; // Bundler performs complete target-profile checks directly.
        if ( !request.additionalEntries.empty() )
        {
            PackageArchiveInput additionalArchive{};
            additionalArchive.label = "bundle:additional";
            additionalArchive.stock = false;
            for ( const auto& extra : request.additionalEntries )
            {
                const std::string fwd = normalizeForwardPath(extra.relativePath);
                if ( !isValidJkWebRelativePath(fwd) )
                {
                    continue;
                }
                const std::string low = sed::text::lowerAscii(fwd);
                if ( request.stripUnsupported && isUnsupportedTargetAssetPath(low, profile) )
                {
                    continue;
                }
                additionalArchive.entries.emplace_back(low, extra.bytes);
            }
            if ( !additionalArchive.entries.empty() )
            {
                pkgReq.archives.insert(pkgReq.archives.begin(), std::move(additionalArchive));
            }
        }

        PackagePlan basePlan{};
        try
        {
            basePlan = planLevelPackage(pkgReq);
        }
        catch ( const std::exception& ex )
        {
            addIssue("error", "BasePackageValidationFailed", pkgReq.levelFileName, ex.what());
        }

        for ( const auto& issue : basePlan.issues )
        {
            addIssue(issue.severity.c_str(), issue.code, issue.reference, issue.message);
        }
        plan.stockOmissions = basePlan.stockOmissions;
        plan.unverifiedScopes = basePlan.unverifiedScopes;

        // Collect all archive entries from the base plan (preserving GOB entry bytes).
        std::map<std::string, std::pair<std::string, std::string>> entryMap; // lowerPath -> (bytes, source)
        if ( basePlan.canBuild && !basePlan.outputData.empty() )
        {
            std::vector<std::byte> raw(basePlan.outputData.size());
            std::memcpy(raw.data(), basePlan.outputData.data(), basePlan.outputData.size());
            const auto baseGob = sed::assets::GobArchive::fromBytes(std::move(raw));
            for ( const auto& e : basePlan.entries )
            {
                const std::string low = sed::text::lowerAscii(normalizeForwardPath(e.path));
                const auto bytes = baseGob.read(e.path);
                entryMap[low] = {
                    std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()),
                    e.source,
                };
            }
        }

        // Handle additional entries (e.g., models.dat, sabers.dat, cogstrings.uni).
        for ( const auto& extra : request.additionalEntries )
        {
            const std::string fwd = normalizeForwardPath(extra.relativePath);
            std::string reason;
            if ( !isValidJkWebRelativePath(fwd, &reason) )
            {
                addIssue("error", "InvalidBundleEntryPath", extra.relativePath, reason);
                continue;
            }
            const std::string low = sed::text::lowerAscii(fwd);
            if ( isUnsupportedTargetAssetPath(low, profile) )
            {
                if ( request.stripUnsupported )
                {
                    plan.strippedEntries.push_back(low);
                    addIssue("info", "StrippedUnsupportedTargetAsset", low,
                        "Stripped '" + low + "' because " + std::string(profile.name) + " does not load it.");
                    continue;
                }
                addIssue("warning", "UnsupportedAssetForTargetProfile", low,
                    "Asset '" + low + "' is not supported by target profile '" + std::string(profile.name) + "'.");
            }
            entryMap[low] = { extra.bytes, extra.source.empty() ? "bundle:extra" : extra.source };
        }

        // Target-aware misc/fog.json handling.
        if ( request.fogJsonBytes.has_value() )
        {
            if ( profile.supportsLevelFogJson )
            {
                entryMap["misc/fog.json"] = { *request.fogJsonBytes, "bundle:fog" };
                plan.fogJsonIncluded = true;
            }
            else if ( request.stripUnsupported )
            {
                plan.strippedEntries.push_back("misc/fog.json");
                addIssue("info", "StrippedUnsupportedTargetAsset", "misc/fog.json",
                    "Stripped misc/fog.json because target profile '" + std::string(profile.name)
                        + "' does not support OpenJKDF2-MotS-Fixes Level Fog.");
            }
            else
            {
                entryMap["misc/fog.json"] = { *request.fogJsonBytes, "bundle:fog" };
                plan.fogJsonIncluded = true;
                addIssue("warning", "UnsupportedAssetForTargetProfile", "misc/fog.json",
                    "Target profile '" + std::string(profile.name)
                        + "' ignores misc/fog.json; pass stripUnsupported=true to omit it.");
            }
        }

        // Target-aware jkgm/ PBR sidecar handling.
        for ( const auto& jf : request.jkgmFiles )
        {
            const std::string fwd = normalizeForwardPath(jf.relativePath);
            std::string reason;
            if ( !isValidJkWebRelativePath(fwd, &reason) )
            {
                addIssue("error", "InvalidBundleEntryPath", jf.relativePath, reason);
                continue;
            }
            const std::string low = sed::text::lowerAscii(fwd);
            if ( !low.starts_with("jkgm/") )
            {
                addIssue("error", "InvalidJkgmPath", jf.relativePath,
                    "JKGM PBR files must reside under 'jkgm/...'.");
                continue;
            }
            if ( profile.supportsJkgmPbr )
            {
                entryMap[low] = { jf.bytes, jf.source.empty() ? "bundle:jkgm" : jf.source };
                ++plan.jkgmFilesIncluded;
            }
            else if ( request.stripUnsupported )
            {
                plan.strippedEntries.push_back(low);
                addIssue("info", "StrippedUnsupportedTargetAsset", low,
                    "Stripped '" + low + "' because target profile '" + std::string(profile.name)
                        + "' does not mount general jkgm/ PBR folders.");
            }
            else
            {
                entryMap[low] = { jf.bytes, jf.source.empty() ? "bundle:jkgm" : jf.source };
                ++plan.jkgmFilesIncluded;
                addIssue("warning", "UnsupportedAssetForTargetProfile", low,
                    "Target profile '" + std::string(profile.name)
                        + "' does not mount general jkgm/ PBR folders; pass stripUnsupported=true to omit it.");
            }
        }

        // Verify or auto-generate misc/cogstrings.uni level name entry.
        plan.cogStringsChecked = true;
        auto uniIt = entryMap.find("misc/cogstrings.uni");
        if ( uniIt != entryMap.end() )
        {
            plan.cogStringsHasLevelName = cogStringsContainsLevelName(
                uniIt->second.first, request.packageRequest.levelFileName);
            if ( !plan.cogStringsHasLevelName )
            {
                addIssue("warning", "MissingCogStringsLevelName", "misc/cogstrings.uni",
                    "misc/cogstrings.uni does not declare a display name for '"
                        + request.packageRequest.levelFileName + "'.");
            }
        }
        else if ( request.autoGenerateCogStrings && !request.packageRequest.levelFileName.empty() )
        {
            sed::assets::CogStringsFile uni{};
            const std::string displayName = request.levelDisplayName.has_value() && !request.levelDisplayName->empty()
                ? *request.levelDisplayName
                : request.packageRequest.episodeTitle;
            uni.set(sed::text::upperAscii(request.packageRequest.levelFileName), displayName);
            const std::string uniBytes = sed::assets::saveToCogStringsUniText(uni);
            entryMap["misc/cogstrings.uni"] = { uniBytes, "generated:cogstrings" };
            plan.cogStringsHasLevelName = true;
        }
        else
        {
            plan.cogStringsHasLevelName = false;
            addIssue("warning", "MissingCogStringsLevelName", "misc/cogstrings.uni",
                "Episode archive lacks misc/cogstrings.uni level names ('Names of Levels' on JKWeb Host screen).");
        }

        // Validate every entry path against JKWeb MAX_PATH / MAX_DEPTH and assemble final GOB.
        std::vector<std::pair<std::string, std::string>> gobFiles;
        gobFiles.reserve(entryMap.size());
        for ( const auto& [lowPath, payload] : entryMap )
        {
            std::string reason;
            if ( !isValidJkWebRelativePath(lowPath, &reason) )
            {
                addIssue("error", "InvalidBundleEntryPath", lowPath, reason);
                continue;
            }
            gobFiles.emplace_back(lowPath, payload.first);
            plan.entries.push_back(PackageEntry{
                .path = lowPath,
                .source = payload.second,
                .bytes = payload.first.size(),
                .sha256 = shaHex(payload.first),
                .omittedStock = false,
            });
        }

        if ( !plan.hasErrors() && !gobFiles.empty() )
        {
            std::string built = sed::assets::buildGobBytes(gobFiles);
            if ( request.targetProfile == EngineProfileId::JkWeb && built.size() > kJkWebMaxMapBytes )
            {
                addIssue("error", "MapExceedsJkWeb1GiBLimit", stem,
                    "Built episode archive exceeds JKWeb MAX_MAP_BYTES (1 GiB).");
                built.clear();
            }
            else if ( request.targetProfile == EngineProfileId::JkWeb
                && request.existingStoredIndexedDbBytes + built.size() > kJkWebMaxIndexedDbBytes )
            {
                addIssue("error", "IndexedDbQuotaExceeded", stem,
                    "Episode archive plus existing stored data exceeds JKWeb 2 GiB IndexedDB cap.");
                built.clear();
            }
            if ( !built.empty() )
            {
                plan.outputBytes = built.size();
                plan.outputSha256 = shaHex(built);
                plan.fingerprintSha256 = plan.outputSha256;
                plan.wireTransfer = estimateJkWebWireTransfer(built);
                plan.outputData = std::move(built);
                plan.canBuild = true;
            }
        }
    }
    else
    {
        // PathModPack (`-path` mod pack matching JKWeb `mods.js`).
        plan.archiveExtension = ".gob";
        std::string modName = sed::text::trim(request.outputBasename);
        if ( modName.empty() )
        {
            modName = "mod";
        }
        if ( modName.size() > kJkWebMaxModNameLen )
        {
            addIssue("error", "ModNameTooLong", modName,
                "JKWeb JKMD mod name must be <= 63 printable ASCII bytes.");
        }
        plan.normalizedBasename = modName;

        // Validate optional local graphics packs (kept local in mods/, never tainting fingerprint).
        for ( const std::string& optPack : request.optionalGraphicsPacks )
        {
            const std::string low = sed::text::lowerAscii(sed::text::trim(optPack));
            if ( request.game == ProjectType::MOTS )
            {
                addIssue("warning", "OptionalGraphicsPackMotsUnsupported", optPack,
                    "JKWeb OPTIONAL_PACKS apply to JK1 .gob only (none for MotS .goo).");
            }
            else if ( !isJkWebOptionalGraphicsPack(low) )
            {
                addIssue("warning", "UnrecognizedOptionalGraphicsPack", optPack,
                    "'" + optPack + "' is not in JKWeb OPTIONAL_PACKS (jke.gob, jkr.gob, jk hd models.gob) and would taint the mod fingerprint if mounted.");
            }
            else
            {
                plan.optionalLocalPacks.push_back(low);
            }
        }
        std::sort(plan.optionalLocalPacks.begin(), plan.optionalLocalPacks.end());

        std::map<std::string, std::pair<std::string, std::string>> modEntries;
        std::set<std::string> lowerPathsSeen;

        auto admitModEntry = [&](const std::string& rawRel, const std::string& bytes, const std::string& source)
        {
            const std::string fwd = normalizeForwardPath(rawRel);
            std::string reason;
            if ( !isValidJkWebRelativePath(fwd, &reason) )
            {
                addIssue("error", "InvalidModRelativePath", rawRel, reason);
                return;
            }
            if ( !isJkWebPackableModPath(fwd) )
            {
                addIssue("error", "ExcludedModFile", rawRel,
                    "Mod file '" + rawRel + "' has an excluded extension or non-packable filename (mods.js packable rule).");
                return;
            }
            const std::string low = sed::text::lowerAscii(fwd);
            const std::size_t slash = low.find('/');
            if ( slash != std::string::npos )
            {
                const std::string_view topDir = std::string_view(low).substr(0u, slash);
                if ( isUnsupportedTargetAssetPath(low, profile) )
                {
                    if ( request.stripUnsupported )
                    {
                        plan.strippedEntries.push_back(low);
                        addIssue("info", "StrippedUnsupportedTargetAsset", low,
                            "Stripped '" + low + "' for target profile '" + std::string(profile.name) + "'.");
                        return;
                    }
                    addIssue("warning", "UnsupportedAssetForTargetProfile", low,
                        "Asset '" + low + "' is unsupported by target profile '" + std::string(profile.name) + "'.");
                }
                else if ( !isTopLevelDirAllowed(topDir, profile) )
                {
                    addIssue("error", "UnsupportedModResourceDir", rawRel,
                        "Top-level mod directory '" + std::string(topDir)
                            + "' is outside JKWeb MOD_RESOURCE_DIRS.");
                    return;
                }
            }
            if ( !lowerPathsSeen.insert(low).second )
            {
                addIssue("error", "DuplicateModPath", rawRel,
                    "Case-colliding duplicate relative path in mod pack: '" + low + "'.");
                return;
            }
            modEntries[low] = { bytes, source };
        };

        for ( const auto& entry : request.modFiles )
        {
            admitModEntry(entry.relativePath, entry.bytes, entry.source.empty() ? "mod:file" : entry.source);
        }

        // Deterministic multi-mod merge for misc/models.dat.
        if ( !request.modelsDatLayers.empty() )
        {
            std::vector<sed::assets::ModelsDatFile> parsed;
            parsed.reserve(request.modelsDatLayers.size());
            for ( std::size_t i = 0; i < request.modelsDatLayers.size(); ++i )
            {
                try
                {
                    std::istringstream in(request.modelsDatLayers[i]);
                    parsed.push_back(sed::assets::loadFromModelsDat(in));
                }
                catch ( const std::exception& ex )
                {
                    addIssue("error", "InvalidModelsDatLayer", "misc/models.dat#" + std::to_string(i), ex.what());
                }
            }
            if ( !parsed.empty() )
            {
                const sed::assets::ModelsDatFile merged = sed::assets::mergeModelsDatFiles(parsed);
                plan.mergedModelsCount = merged.a3dos.size();
                try
                {
                    const std::string text = sed::assets::saveToModelsDatText(merged);
                    modEntries["misc/models.dat"] = { text, "merged:models.dat" };
                    lowerPathsSeen.insert("misc/models.dat");
                }
                catch ( const std::exception& ex )
                {
                    addIssue("error", "InvalidMergedModelsDat", "misc/models.dat", ex.what());
                }
            }
        }

        // Deterministic multi-mod merge for misc/sabers.dat.
        if ( !request.sabersDatLayers.empty() )
        {
            std::vector<sed::assets::SabersDatFile> parsed;
            parsed.reserve(request.sabersDatLayers.size());
            for ( std::size_t i = 0; i < request.sabersDatLayers.size(); ++i )
            {
                try
                {
                    std::istringstream in(request.sabersDatLayers[i]);
                    parsed.push_back(sed::assets::loadFromSabersDat(in));
                }
                catch ( const std::exception& ex )
                {
                    addIssue("error", "InvalidSabersDatLayer", "misc/sabers.dat#" + std::to_string(i), ex.what());
                }
            }
            if ( !parsed.empty() )
            {
                const sed::assets::SabersDatFile merged = sed::assets::mergeSabersDatFiles(parsed);
                plan.mergedSabersCount = merged.sabers.size();
                try
                {
                    const std::string text = sed::assets::saveToSabersDatText(merged);
                    modEntries["misc/sabers.dat"] = { text, "merged:sabers.dat" };
                    lowerPathsSeen.insert("misc/sabers.dat");
                }
                catch ( const std::exception& ex )
                {
                    addIssue("error", "InvalidMergedSabersDat", "misc/sabers.dat", ex.what());
                }
            }
        }

        // Deterministic multi-mod merge for ui/jkstrings.uni.
        if ( !request.jkStringsUniLayers.empty() )
        {
            sed::assets::CogStringsFile mergedUni{};
            bool anyOk = false;
            for ( std::size_t i = 0; i < request.jkStringsUniLayers.size(); ++i )
            {
                try
                {
                    std::istringstream in(request.jkStringsUniLayers[i]);
                    const auto layer = sed::assets::loadFromCogStringsUni(in);
                    mergedUni = anyOk ? sed::assets::mergeCogStrings(layer, mergedUni) : layer;
                    anyOk = true;
                }
                catch ( const std::exception& ex )
                {
                    addIssue("error", "InvalidJkStringsUniLayer", "ui/jkstrings.uni#" + std::to_string(i), ex.what());
                }
            }
            if ( anyOk )
            {
                const std::string text = sed::assets::saveToCogStringsUniText(mergedUni);
                modEntries["ui/jkstrings.uni"] = { text, "merged:jkstrings.uni" };
                lowerPathsSeen.insert("ui/jkstrings.uni");
            }
        }

        // Check file-vs-directory prefix collisions (exact `mods.js` check).
        for ( const auto& [lowPath, payload] : modEntries )
        {
            (void)payload;
            std::size_t slash = lowPath.find('/');
            while ( slash != std::string::npos )
            {
                const std::string prefix = lowPath.substr(0u, slash);
                if ( modEntries.contains(prefix) )
                {
                    addIssue("error", "ModPathPrefixCollision", lowPath,
                        "Path '" + lowPath + "' collides with file entry '" + prefix + "'.");
                }
                slash = lowPath.find('/', slash + 1u);
            }
        }

        // Check MAX_MOD_FILES (50,000) and MAX_MOD_BYTES (1 GiB) & IndexedDB (2 GiB).
        if ( modEntries.size() > kJkWebMaxModFiles )
        {
            addIssue("error", "ModFileCountExceeded", modName,
                "Mod pack contains " + std::to_string(modEntries.size())
                    + " files (> JKWeb MAX_MOD_FILES = 50,000).");
        }

        std::uint64_t totalRawModBytes = 0u;
        std::ostringstream fpStream;
        std::vector<std::pair<std::string, std::string>> gobFiles;
        gobFiles.reserve(modEntries.size());
        for ( const auto& [lowPath, payload] : modEntries )
        {
            totalRawModBytes += payload.first.size();
            const std::string entrySha = shaHex(payload.first);
            fpStream << lowPath << '\0' << payload.first.size() << '\0' << entrySha << '\n';
            gobFiles.emplace_back(lowPath, payload.first);
            plan.entries.push_back(PackageEntry{
                .path = lowPath,
                .source = payload.second,
                .bytes = payload.first.size(),
                .sha256 = entrySha,
                .omittedStock = false,
            });
        }
        plan.fingerprintSha256 = shaHex(fpStream.str());

        if ( totalRawModBytes > kJkWebMaxModBytes )
        {
            addIssue("error", "ModExceedsJkWeb1GiBLimit", modName,
                "Mod files total " + std::to_string(totalRawModBytes) + " bytes (> JKWeb MAX_MOD_BYTES = 1 GiB).");
        }
        if ( request.existingStoredIndexedDbBytes + totalRawModBytes > kJkWebMaxIndexedDbBytes )
        {
            addIssue("error", "IndexedDbQuotaExceeded", modName,
                "Mod pack plus existing stored data exceeds JKWeb 2 GiB IndexedDB cap.");
        }

        if ( !plan.hasErrors() )
        {
            if ( request.buildArchiveBytes && !gobFiles.empty() )
            {
                std::string built = sed::assets::buildGobBytes(gobFiles);
                if ( built.size() > kJkWebMaxPackBytes )
                {
                    addIssue("error", "ModPackExceeds2047MiBLimit", modName,
                        "Built mod GOB pack exceeds JKWeb MAX_PACK_BYTES (2047 MiB).");
                    built.clear();
                }
                else
                {
                    plan.outputBytes = built.size();
                    plan.outputSha256 = shaHex(built);
                    plan.wireTransfer = estimateJkWebWireTransfer(built);
                    plan.outputData = std::move(built);
                    plan.canBuild = true;
                }
            }
            else
            {
                plan.outputBytes = static_cast<std::size_t>(totalRawModBytes);
                plan.outputSha256 = plan.fingerprintSha256;
                std::string combined;
                combined.reserve(static_cast<std::size_t>(totalRawModBytes));
                for ( const auto& [p, bytes] : gobFiles )
                {
                    (void)p;
                    combined.append(bytes);
                }
                plan.wireTransfer = estimateJkWebWireTransfer(combined);
                plan.canBuild = true;
            }
        }
    }

    std::sort(plan.strippedEntries.begin(), plan.strippedEntries.end());
    plan.manifestSha256 = buildCanonicalManifestSha(plan);
    return plan;
}

} // namespace sed::level
