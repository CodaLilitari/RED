#include "sed/assets/resource_locator.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <limits>
#include <mutex>
#include <exception>
#include <stdexcept>
#include <system_error>
#include <unordered_map>
#include <utility>

#include "sed/assets/bounded_stream_reader.hpp"
#include "sed/text.hpp"

namespace sed::assets
{

namespace
{

std::uint64_t nextPreviewCacheIdentity() noexcept
{
    static std::atomic<std::uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}

#ifndef _WIN32
/** A folder's entry names, indexed by their ASCII-lowercase spelling. */
struct FolderListing
{
    std::filesystem::file_time_type modified{};
    // (lowercase name, name as stored), sorted: the spellings of one name are
    // adjacent and in byte order.
    std::vector<std::pair<std::string, std::string>> names{};
};

std::string asciiLower(const std::string_view text)
{
    std::string out(text);
    for ( char& ch : out )
    {
        if ( ch >= 'A' && ch <= 'Z' )
        {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

/**
 * The listing of one folder, or null when it cannot be read. Listings are
 * kept between lookups and reused while the folder's modification time is
 * unchanged, which adding, removing or renaming an entry always moves. A
 * folder modified within the last few seconds could change again inside one
 * timestamp step, so its listing is used once and not kept.
 */
std::shared_ptr<const FolderListing> folderListing(const std::filesystem::path& folder)
{
    static std::mutex mutex;
    static std::unordered_map<std::string, std::shared_ptr<const FolderListing>> kept;
    constexpr std::size_t kMaximumKept = 512;

    std::error_code ec;
    const std::filesystem::file_time_type modified = std::filesystem::last_write_time(folder, ec);
    if ( ec )
    {
        return nullptr;
    }
    const std::string& key = folder.native();
    {
        const std::lock_guard<std::mutex> lock(mutex);
        const auto found = kept.find(key);
        if ( found != kept.end() && found->second->modified == modified )
        {
            return found->second;
        }
    }

    auto listing = std::make_shared<FolderListing>();
    listing->modified = modified;
    for ( std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec) )
    {
        const std::string& entry = it->path().native();
        const std::size_t separator = entry.find_last_of('/');
        std::string name = entry.substr(separator == std::string::npos ? 0 : separator + 1);
        std::string lower = asciiLower(name);
        listing->names.emplace_back(std::move(lower), std::move(name));
    }
    if ( ec )
    {
        return nullptr;
    }
    std::sort(listing->names.begin(), listing->names.end());

    const std::filesystem::file_time_type after = std::filesystem::last_write_time(folder, ec);
    const bool settled = !ec && after == modified
        && modified + std::chrono::seconds(3) < std::filesystem::file_time_type::clock::now();
    const std::lock_guard<std::mutex> lock(mutex);
    if ( settled )
    {
        if ( kept.size() >= kMaximumKept )
        {
            kept.clear();
        }
        kept[key] = listing;
    }
    else
    {
        kept.erase(key);
    }
    return listing;
}
#endif

// Names have already been normalized to '/'. A GOB key can contain arbitrary
// bytes, so testing its prefix must not require decoding its full spelling.
bool isAbsoluteResourceName(const std::string_view name)
{
#ifdef _WIN32
    if ( name.empty() || (name.front() != '/' && (name.size() < 2 || name[1] != ':')) ) return false;
    // Widen bytes only for the native parser's drive/UNC syntax test.
    // This spelling is never passed to the filesystem.
    return std::filesystem::path(std::wstring(name.begin(), name.end())).is_absolute();
#else
    return name.starts_with('/');
#endif
}

std::optional<std::filesystem::path> exactDiskFile(const std::filesystem::path& root, const std::string& name)
{
#ifdef _WIN32
    std::filesystem::path nativeName;
    try
    {
        nativeName = std::filesystem::path(std::u8string(name.begin(), name.end()));
    }
    catch ( const std::system_error& )
    {
        // Legacy non-UTF-8 names may also name loose files in the system code
        // page. If neither conversion works, the original GOB key is still valid.
        try
        {
            nativeName = std::filesystem::path(name);
        }
        catch ( const std::system_error& )
        {
            return std::nullopt;
        }
    }
    const auto exact = root / nativeName;
#else
    const auto exact = root / name;
#endif
    std::error_code ec;
    if ( std::filesystem::is_regular_file(exact, ec) && !ec ) return exact;
    return std::nullopt;
}

std::string diskPathText(const std::filesystem::path& path)
{
#ifdef _WIN32
    try
    {
        const auto text = path.u8string();
        return {text.begin(), text.end()};
    }
    catch ( const std::system_error& )
    {
        return "<unrepresentable path>";
    }
#else
    return path.native();
#endif
}

/**
 * The regular file a root holds for one candidate name, or nullopt.
 *
 * Resource names are case-insensitive in the game and inside archives, and
 * a loose file must resolve the same way on a file system that distinguishes
 * case: an installation or an extracted archive copied from Windows keeps
 * spellings such as MISC/CogStrings.uni. The exact spelling is tried first
 * and costs one status query. Only when it is not a regular file is each
 * path component matched against its folder's entries without regard to
 * ASCII case, an exact component still winning, and among several spellings
 * the first in byte order, so the answer does not depend on directory order.
 * Windows resolves case itself and skips the search.
 */
std::optional<std::filesystem::path> looseFile(const std::filesystem::path& root, const std::string& candidate)
{
    if ( const auto exact = exactDiskFile(root, candidate) ) return exact;
#ifdef _WIN32
    return std::nullopt;
#else
    std::filesystem::path resolved = root;
    std::size_t begin = 0;
    while ( begin < candidate.size() )
    {
        const std::size_t slash = candidate.find('/', begin);
        const bool last = slash == std::string::npos;
        const std::string component = candidate.substr(begin, last ? std::string::npos : slash - begin);
        begin = last ? candidate.size() : slash + 1;
        if ( component.empty() )
        {
            if ( last )
            {
                return std::nullopt;
            }
            continue;
        }
        if ( component == "." || component == ".." )
        {
            return std::nullopt;
        }
        const auto wanted = [last](const std::filesystem::path& path)
        {
            std::error_code typeError;
            const bool matches = last ? std::filesystem::is_regular_file(path, typeError)
                                      : std::filesystem::is_directory(path, typeError);
            return matches && !typeError;
        };
        const std::filesystem::path sameSpelling = resolved / component;
        if ( wanted(sameSpelling) )
        {
            resolved = sameSpelling;
            continue;
        }
        const std::shared_ptr<const FolderListing> listing = folderListing(resolved);
        if ( !listing )
        {
            return std::nullopt;
        }
        const std::string lower = asciiLower(component);
        const auto firstSpelling = std::lower_bound(listing->names.begin(), listing->names.end(), lower,
            [](const std::pair<std::string, std::string>& entry, const std::string& value)
            {
                return entry.first < value;
            });
        std::optional<std::filesystem::path> chosen;
        for ( auto it = firstSpelling; it != listing->names.end() && it->first == lower; ++it )
        {
            std::filesystem::path spelled = resolved / it->second;
            if ( wanted(spelled) )
            {
                chosen = std::move(spelled);
                break;
            }
        }
        if ( !chosen )
        {
            return std::nullopt;
        }
        resolved = std::move(*chosen);
    }
    return resolved == root ? std::nullopt : std::optional<std::filesystem::path>(resolved);
#endif
}

std::vector<std::byte> readFileBinary(const std::filesystem::path& path)
{
    std::error_code ec;
    const std::uintmax_t fileSize = std::filesystem::file_size(path, ec);
    if (ec)
    {
        throw std::runtime_error("Failed to query file size: " + diskPathText(path));
    }

    if (fileSize > static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()))
    {
        throw std::runtime_error("File too large: " + diskPathText(path));
    }

    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        throw std::runtime_error("Failed to open file: " + diskPathText(path));
    }

    std::vector<std::byte> data;
    data.resize(static_cast<std::size_t>(fileSize));

    if (!data.empty())
    {
        in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!in)
        {
            throw std::runtime_error("Failed to read file: " + diskPathText(path));
        }
    }

    return data;
}

std::optional<std::vector<std::byte>> tryReadFileBinaryWithinBudget(
    const std::filesystem::path& path,
    const std::size_t maxBytes,
    bool& exceededBudget)
{
    std::error_code ec;
    const std::uintmax_t fileSize = std::filesystem::file_size(path, ec);
    if ( ec )
    {
        throw std::runtime_error("Failed to query file size: " + diskPathText(path));
    }

    std::ifstream in(path, std::ios::binary);
    if ( !in )
    {
        throw std::runtime_error("Failed to open file: " + diskPathText(path));
    }

    const std::string failureMessage = "Failed to read file: " + diskPathText(path);
    const std::size_t sizeHint = fileSize > static_cast<std::uintmax_t>(maxBytes)
        ? maxBytes
        : static_cast<std::size_t>(fileSize);
    return detail::readBinaryStreamWithinBudget<std::vector<std::byte>>(
        in,
        maxBytes,
        sizeHint,
        exceededBudget,
        failureMessage);
}

} // namespace

struct ResourceLocator::Configuration
{
    std::vector<std::filesystem::path> roots;
    std::vector<GobArchive> gobs;
    bool archivesOnly{ false };
    bool droidWorks{};
};

struct ResourceLocator::PrimaryResourceOverride
{
    std::vector<std::string> aliases;
    PrimaryResourceReader reader;
    std::uint64_t revision{};
    std::once_flag materialized;
    std::optional<std::vector<std::byte>> bytes;
    std::exception_ptr error;
};

ResourceLocator::ResourceLocator(ResourceLocator&& source) noexcept
{
    configuration_.swap(source.configuration_);
    primaryOverride_.swap(source.primaryOverride_);
    previewCacheIdentity_ = std::exchange(source.previewCacheIdentity_, 0);
}

ResourceLocator& ResourceLocator::operator=(ResourceLocator replacement) noexcept
{
    configuration_.swap(replacement.configuration_);
    primaryOverride_.swap(replacement.primaryOverride_);
    std::swap(previewCacheIdentity_, replacement.previewCacheIdentity_);
    return *this;
}

std::shared_ptr<ResourceLocator::Configuration> ResourceLocator::writableConfiguration() const
{
    if (!configuration_) return std::make_shared<Configuration>();
    if (configuration_.use_count() == 1) return configuration_;
    return std::make_shared<Configuration>(*configuration_);
}

std::uint64_t ResourceLocator::previewCacheIdentity() const noexcept
{
    return previewCacheIdentity_;
}

void ResourceLocator::setPrimaryResourceOverride(const std::string_view name, PrimaryResourceReader reader)
{
    const auto normalized = normalizeRelative(name);
    if (normalized.empty() || !reader || isAbsoluteResourceName(normalized))
        throw std::invalid_argument("Primary resource override requires a relative name and reader.");
    auto replacement = std::make_shared<PrimaryResourceOverride>();
    replacement->aliases = candidates(name);
    for (auto& alias : replacement->aliases) alias = sed::text::upperAscii(alias);
    replacement->reader = std::move(reader);
    replacement->revision = nextPreviewCacheIdentity();
    primaryOverride_.swap(replacement);
    previewCacheIdentity_ = primaryOverride_->revision;
}

void ResourceLocator::clearPrimaryResourceOverride() noexcept
{
    if (!primaryOverride_) return;
    primaryOverride_.reset();
    previewCacheIdentity_ = nextPreviewCacheIdentity();
}

bool ResourceLocator::matchesPrimaryResourceOverride(const std::string_view name) const
{
    if (!primaryOverride_ || isAbsoluteResourceName(normalizeRelative(name))) return false;
    for (const auto& candidate : candidates(name))
    {
        const auto normalized = sed::text::upperAscii(candidate);
        if (std::find(primaryOverride_->aliases.begin(), primaryOverride_->aliases.end(), normalized)
            != primaryOverride_->aliases.end()) return true;
    }
    return false;
}

std::optional<std::uint64_t> ResourceLocator::primaryResourceOverrideRevision(const std::string_view name) const
{
    return matchesPrimaryResourceOverride(name)
        ? std::optional<std::uint64_t>(primaryOverride_->revision) : std::nullopt;
}

void ResourceLocator::clearRoots()
{
    if (roots().empty()) return;
    auto replacement = writableConfiguration();
    replacement->roots.clear();
    configuration_.swap(replacement);
    previewCacheIdentity_ = nextPreviewCacheIdentity();
}

void ResourceLocator::setArchivesOnly(const bool archivesOnly)
{
    if (this->archivesOnly() == archivesOnly && (!archivesOnly || roots().empty())) return;
    auto replacement = writableConfiguration();
    replacement->archivesOnly = archivesOnly;
    if (archivesOnly) replacement->roots.clear();
    configuration_.swap(replacement);
    previewCacheIdentity_ = nextPreviewCacheIdentity();
}

bool ResourceLocator::archivesOnly() const noexcept
{
    return configuration_ && configuration_->archivesOnly;
}

void ResourceLocator::setDroidWorksLayout(const bool enabled)
{
    if ( droidWorksLayout() == enabled )
    {
        return;
    }
    auto replacement = writableConfiguration();
    replacement->droidWorks = enabled;
    configuration_.swap(replacement);
    previewCacheIdentity_ = nextPreviewCacheIdentity();
}

bool ResourceLocator::droidWorksLayout() const noexcept
{
    return configuration_ && configuration_->droidWorks;
}

std::span<const std::string_view> ResourceLocator::additionalFolders(const std::string_view extension) const noexcept
{
    if ( !droidWorksLayout() )
    {
        return {};
    }
    // The mission and part libraries use separate trees. Keep these after
    // ordinary project overrides and share one order with the resource picker.
    static constexpr std::string_view materials[]{ "mission/mat", "mission/3do/mat", "parts/mat" };
    static constexpr std::string_view models[]{ "mission/3do", "parts/3do" };
    static constexpr std::string_view sounds[]{ "mission/sound", "mission/voice", "parts/sound" };
    static constexpr std::string_view keys[]{ "mission/key", "parts/key" };
    static constexpr std::string_view cmps[]{ "misc" };
    static constexpr std::string_view maps[]{ "mission" };
    static constexpr std::string_view cogs[]{ "mission/cog" };
    static constexpr std::string_view puppets[]{ "mission/pup" };
    static constexpr std::string_view classes[]{ "mission/snd" };
    static constexpr std::string_view sprites[]{ "mission/spr" };
    static constexpr std::string_view ai[]{ "mission/ai" };
    if ( extension == ".mat" ) return materials;
    if ( extension == ".3do" ) return models;
    if ( extension == ".wav" ) return sounds;
    if ( extension == ".key" ) return keys;
    if ( extension == ".cmp" ) return cmps;
    if ( extension == ".jkl" ) return maps;
    if ( extension == ".cog" ) return cogs;
    if ( extension == ".pup" ) return puppets;
    if ( extension == ".snd" ) return classes;
    if ( extension == ".spr" ) return sprites;
    if ( extension == ".ai" || extension == ".ai0" || extension == ".ai2" ) return ai;
    return {};
}

void ResourceLocator::addRoot(const std::filesystem::path& root)
{
    if (root.empty()) return;
    if (archivesOnly()) throw std::logic_error("An archive-only resource locator takes no loose-file roots.");
    auto replacement = writableConfiguration();
    replacement->roots.push_back(root);
    configuration_.swap(replacement);
    previewCacheIdentity_ = nextPreviewCacheIdentity();
}

const std::vector<std::filesystem::path>& ResourceLocator::roots() const noexcept
{
    static const std::vector<std::filesystem::path> empty;
    return configuration_ ? configuration_->roots : empty;
}

void ResourceLocator::clearGobs()
{
    if (gobs().empty()) return;
    auto replacement = writableConfiguration();
    replacement->gobs.clear();
    configuration_.swap(replacement);
    previewCacheIdentity_ = nextPreviewCacheIdentity();
}

void ResourceLocator::mountGob(const std::filesystem::path& path)
{
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec) && !ec;
    if (exists)
    {
        for (const GobArchive& existing : gobs())
        {
            // An identity check can allocate in libc++. Allow allocation failure
            // to reach the caller before publishing a new mount.
            try
            {
                if ( std::filesystem::equivalent(existing.path(), path) )
                {
                    return;
                }
            }
            catch ( const std::filesystem::filesystem_error& )
            {
                // A stale or inaccessible mount cannot identify a duplicate.
            }
        }
    }
    mountGob(GobArchive::open(path));
}

void ResourceLocator::mountGob(GobArchive archive)
{
    auto replacement = writableConfiguration();
    replacement->gobs.push_back(std::move(archive));
    configuration_.swap(replacement);
    previewCacheIdentity_ = nextPreviewCacheIdentity();
}

void ResourceLocator::reloadGobs()
{
    if (gobs().empty()) return;
    std::vector<GobArchive> reloaded;
    reloaded.reserve(gobs().size());
    for (const GobArchive& archive : gobs()) reloaded.push_back(GobArchive::open(archive.path()));
    auto replacement = writableConfiguration();
    replacement->gobs.swap(reloaded);
    configuration_.swap(replacement);
    previewCacheIdentity_ = nextPreviewCacheIdentity();
}

const std::vector<GobArchive>& ResourceLocator::gobs() const noexcept
{
    static const std::vector<GobArchive> empty;
    return configuration_ ? configuration_->gobs : empty;
}

std::vector<std::string> ResourceLocator::candidates(const std::string_view name) const
{
    std::vector<std::string> out;

    const std::string rel = normalizeRelative(name);
    if (rel.empty())
    {
        return out;
    }

    out.push_back(rel);

    const std::string ext = extensionLower(rel);
    const std::string base = basename(rel);

    auto addUnique = [&](const std::string_view v)
    {
        const std::string s = normalizeRelative(v);
        if (s.empty())
        {
            return;
        }
        if (std::find(out.begin(), out.end(), s) != out.end())
        {
            return;
        }
        out.push_back(s);
    };

    if (ext == ".wav")
    {
        addUnique("sound/" + base);
        addUnique("voice/" + base);
        addUnique("voiceuu/" + base);
    }
    else if (ext == ".mat")
    {
        addUnique("mat/" + base);
        addUnique("3do/mat/" + base);
    }
    else if (ext == ".dat")
    {
        addUnique("misc/" + base);
    }
    else if (ext == ".3do")
    {
        addUnique("3do/" + base);
        addUnique("hi3do/" + base);
    }
    else if (ext == ".key")
    {
        addUnique("3do/key/" + base);
    }
    else if (ext == ".ai" || ext == ".ai0" || ext == ".ai2")
    {
        addUnique("misc/ai/" + base);
    }
    else if (ext == ".cmp")
    {
        addUnique("misc/cmp/" + base);
    }
    else if (ext == ".par")
    {
        addUnique("misc/par/" + base);
    }
    else if (ext == ".per")
    {
        addUnique("misc/per/" + base);
    }
    else if (ext == ".pup")
    {
        addUnique("misc/pup/" + base);
    }
    else if (ext == ".snd")
    {
        addUnique("misc/snd/" + base);
    }
    else if (ext == ".spr")
    {
        addUnique("misc/spr/" + base);
    }
    else if (ext == ".cog")
    {
        addUnique("cog/" + base);
    }
    else if (ext == ".tpl")
    {
        addUnique("misc/" + base);
    }
    else if (ext == ".uni")
    {
        addUnique("misc/" + base);
        addUnique("ui/" + base);
    }
    for ( const auto folder : additionalFolders(ext) )
    {
        addUnique(std::string(folder) + "/" + base);
    }

    return out;
}

std::optional<std::filesystem::path> ResourceLocator::findOnDisk(const std::string_view name) const
{
    const std::string rel = normalizeRelative(name);
    if (rel.empty())
    {
        return std::nullopt;
    }

    if ( isAbsoluteResourceName(rel) )
    {
        return archivesOnly() ? std::nullopt : exactDiskFile({}, rel);
    }

    for (const std::string& candidate : candidates(rel))
    {
        for (auto it = roots().rbegin(); it != roots().rend(); ++it)
        {
            if (const auto p = looseFile(*it, candidate))
            {
                return p;
            }
        }
    }

    return std::nullopt;
}

std::optional<std::filesystem::path> ResourceLocator::findSelectedOnDisk(
    const std::string_view name) const
{
    const std::string rel = normalizeRelative(name);
    if ( rel.empty() )
    {
        return std::nullopt;
    }

    if ( isAbsoluteResourceName(rel) )
    {
        return archivesOnly() ? std::nullopt : exactDiskFile({}, rel);
    }

    if ( matchesPrimaryResourceOverride(rel) )
    {
        return std::nullopt;
    }

    for ( const std::string& candidate : candidates(rel) )
    {
        for ( auto it = roots().rbegin(); it != roots().rend(); ++it )
        {
            if ( const auto path = looseFile(*it, candidate) )
            {
                return path;
            }
        }

        for ( auto it = gobs().rbegin(); it != gobs().rend(); ++it )
        {
            if ( it->contains(candidate) )
            {
                return std::nullopt;
            }
        }
    }

    return std::nullopt;
}

std::optional<GobEntry> ResourceLocator::findInGobs(const std::string_view name) const
{
    const std::string rel = normalizeRelative(name);
    if (rel.empty())
    {
        return std::nullopt;
    }

    for (const std::string& candidate : candidates(rel))
    {
        for (auto it = gobs().rbegin(); it != gobs().rend(); ++it)
        {
            if (const auto entry = it->find(candidate))
            {
                return entry;
            }
        }
    }

    return std::nullopt;
}

std::optional<std::vector<std::byte>> ResourceLocator::tryReadBinary(const std::string_view name) const
{
    if (matchesPrimaryResourceOverride(name))
    {
        const auto owner = primaryOverride_;
        std::call_once(owner->materialized, [&]()
        {
            try { owner->bytes = owner->reader(); }
            catch (...) { owner->error = std::current_exception(); }
            owner->reader = {};
        });
        if (owner->error) std::rethrow_exception(owner->error);
        return owner->bytes;
    }

    const std::string rel = normalizeRelative(name);
    if (rel.empty())
    {
        return std::nullopt;
    }

    if ( isAbsoluteResourceName(rel) )
    {
        if ( !archivesOnly() )
        {
            if ( const auto file = exactDiskFile({}, rel) ) return readFileBinary(*file);
        }
        return std::nullopt;
    }

    for (const std::string& candidate : candidates(rel))
    {
        for (auto it = roots().rbegin(); it != roots().rend(); ++it)
        {
            if (const auto p = looseFile(*it, candidate))
            {
                return readFileBinary(*p);
            }
        }

        for (auto it = gobs().rbegin(); it != gobs().rend(); ++it)
        {
            if (it->contains(candidate))
            {
                return it->read(candidate);
            }
        }
    }

    return std::nullopt;
}

std::vector<std::byte> ResourceLocator::readBinary(const std::string_view name) const
{
    const auto data = tryReadBinary(name);
    if (!data)
    {
        throw std::runtime_error("Resource not found: " + std::string(name));
    }
    return *data;
}

std::optional<std::vector<std::byte>> ResourceLocator::tryReadBinary(
    const std::string_view name,
    const std::size_t maxBytes) const
{
    bool exceededBudget = false;
    return tryReadBinary(name, maxBytes, exceededBudget);
}

std::optional<std::vector<std::byte>> ResourceLocator::tryReadBinary(
    const std::string_view name,
    const std::size_t maxBytes,
    bool& exceededBudget) const
{
    return tryReadBinaryWithBudget(name, maxBytes, exceededBudget, nullptr);
}

std::optional<std::vector<std::byte>> ResourceLocator::tryReadBinary(
    const std::string_view name,
    const std::size_t maxBytes,
    std::filesystem::path* diskSource) const
{
    bool exceededBudget = false;
    return tryReadBinaryWithBudget(name, maxBytes, exceededBudget, diskSource);
}

std::optional<std::vector<std::byte>> ResourceLocator::tryReadCurrentBinary(
    const std::string_view name,
    const std::size_t maxBytes,
    ResourceReadOrigin& origin) const
{
    bool exceededBudget = false;
    return tryReadBinaryWithBudget(name, maxBytes, exceededBudget, nullptr, &origin);
}

std::vector<std::byte> ResourceLocator::readBinary(
    const std::string_view name,
    const std::size_t maxBytes) const
{
    bool exceededBudget = false;
    const auto data = tryReadBinaryWithBudget(name, maxBytes, exceededBudget, nullptr);
    if ( !data )
    {
        if ( exceededBudget )
        {
            throw std::runtime_error("Resource exceeds byte budget: " + std::string(name));
        }
        throw std::runtime_error("Resource not found: " + std::string(name));
    }
    return *data;
}

std::optional<std::vector<std::byte>> ResourceLocator::tryReadBinaryWithBudget(
    const std::string_view name,
    const std::size_t maxBytes,
    bool& exceededBudget,
    std::filesystem::path* diskSource,
    ResourceReadOrigin* currentOrigin) const
{
    exceededBudget = false;
    try
    {
        // The requested spelling may be borrowed from a previous origin.
        const auto rel = normalizeRelative(name);
        if ( diskSource ) diskSource->clear();
        if ( currentOrigin ) *currentOrigin = {};
        if ( matchesPrimaryResourceOverride(rel) )
        {
            const auto owner = primaryOverride_;
            std::call_once(owner->materialized, [&]()
            {
                try
                {
                    owner->bytes = owner->reader();
                }
                catch (...)
                {
                    owner->error = std::current_exception();
                }
                owner->reader = {};
            });
            if ( owner->error )
            {
                std::rethrow_exception(owner->error);
            }
            if ( owner->bytes && owner->bytes->size() > maxBytes )
            {
                exceededBudget = true;
                return std::nullopt;
            }
            if ( owner->bytes && currentOrigin )
            {
                currentOrigin->kind = ResourceReadOrigin::Kind::PrimaryOverride;
                currentOrigin->overrideRevision = owner->revision;
            }
            return owner->bytes;
        }

        if ( rel.empty() )
        {
            return std::nullopt;
        }

        const auto readLoose = [&](const std::filesystem::path& path)
        {
            auto data = tryReadFileBinaryWithinBudget(path, maxBytes, exceededBudget);
            if ( data && diskSource ) *diskSource = path;
            if ( data && currentOrigin )
            {
                currentOrigin->kind = ResourceReadOrigin::Kind::LooseFile;
                currentOrigin->path = path;
            }
            return data;
        };
        if ( isAbsoluteResourceName(rel) )
        {
            if ( archivesOnly() ) return std::nullopt;
            const auto file = exactDiskFile({}, rel);
            if ( !file ) return std::nullopt;
            return readLoose(*file);
        }

        std::vector<std::optional<GobArchive>> reopened;
        const auto archiveAt = [&](const std::size_t index) -> const GobArchive&
        {
            const auto& mounted = gobs()[index];
            if ( !currentOrigin || mounted.capturedBytes() ) return mounted;
            if ( reopened.empty() ) reopened.resize(gobs().size());
            auto& fresh = reopened[index];
            if ( !fresh ) fresh = GobArchive::open(mounted.path());
            return *fresh;
        };

        for ( const std::string& candidate : candidates(rel) )
        {
            for ( auto it = roots().rbegin(); it != roots().rend(); ++it )
            {
                if ( const auto p = looseFile(*it, candidate) )
                {
                    return readLoose(*p);
                }
            }

            for ( std::size_t remaining = gobs().size(); remaining > 0; --remaining )
            {
                const auto index = remaining - 1;
                const auto& archive = archiveAt(index);
                if ( const auto entry = archive.find(candidate) )
                {
                    if ( static_cast<std::uintmax_t>(entry->size)
                        > static_cast<std::uintmax_t>(maxBytes) )
                    {
                        exceededBudget = true;
                        return std::nullopt;
                    }
                    auto data = archive.read(candidate);
                    if ( currentOrigin )
                    {
                        currentOrigin->kind = ResourceReadOrigin::Kind::Archive;
                        currentOrigin->path = archive.path();
                        currentOrigin->archiveEntry = entry->name;
                        currentOrigin->archiveIndex = index;
                        currentOrigin->capturedArchive = archive.capturedBytes().has_value();
                    }
                    return data;
                }
            }
        }

        return std::nullopt;
    }
    catch (...)
    {
        if ( diskSource )
        {
            diskSource->clear();
        }
        if ( currentOrigin ) *currentOrigin = {};
        throw;
    }
}

std::optional<std::vector<std::byte>> ResourceLocator::tryReadBinaryWithExt(
    const std::string_view name,
    const std::string_view ext) const
{
    const std::string_view trimmed = sed::text::trimView(name);
    if (trimmed.empty())
    {
        return std::nullopt;
    }

    if (const auto data = tryReadBinary(trimmed))
    {
        return data;
    }

    if (sed::text::iendsWithAscii(trimmed, ext))
    {
        return std::nullopt;
    }

    std::string withExt(trimmed);
    withExt += ext;
    return tryReadBinary(withExt);
}

std::optional<std::string> ResourceLocator::tryReadText(const std::string_view name) const
{
    const auto data = tryReadBinary(name);
    if (!data)
    {
        return std::nullopt;
    }

    std::string text;
    text.resize(data->size());
    if (!text.empty())
    {
        std::memcpy(text.data(), data->data(), data->size());
    }

    return text;
}

std::string ResourceLocator::readText(const std::string_view name) const
{
    const auto text = tryReadText(name);
    if (!text)
    {
        throw std::runtime_error("Resource not found: " + std::string(name));
    }
    return *text;
}

std::optional<std::string> ResourceLocator::tryReadTextWithExt(const std::string_view name, const std::string_view ext) const
{
    const std::string_view trimmed = sed::text::trimView(name);
    if (trimmed.empty())
    {
        return std::nullopt;
    }

    if (const auto text = tryReadText(trimmed))
    {
        return text;
    }

    if (sed::text::iendsWithAscii(trimmed, ext))
    {
        return std::nullopt;
    }

    std::string withExt(trimmed);
    withExt += ext;
    return tryReadText(withExt);
}

std::string ResourceLocator::normalizeRelative(const std::string_view path)
{
    const std::string_view trimmed = sed::text::trimView(path);
    if (trimmed.empty())
    {
        return {};
    }

    std::string out;
    out.reserve(trimmed.size());
    for (const char ch : trimmed)
    {
        out.push_back((ch == '\\') ? '/' : ch);
    }
    return out;
}

std::string ResourceLocator::extensionLower(const std::string_view name)
{
    const std::string normalized = normalizeRelative(name);

    const std::size_t slash = normalized.find_last_of('/');
    const std::size_t dot = normalized.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
    {
        return {};
    }

    std::string ext(normalized.substr(dot));
    for (char& ch : ext)
    {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return ext;
}

std::string ResourceLocator::basename(const std::string_view name)
{
    const std::string rel = normalizeRelative(name);
    if (rel.empty())
    {
        return {};
    }

    const std::size_t slash = rel.find_last_of('/');
    if (slash == std::string::npos)
    {
        return rel;
    }
    return rel.substr(slash + 1);
}

} // namespace sed::assets
