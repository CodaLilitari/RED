#include "sed/assets/models_dat.hpp"

#include "sed/text.hpp"

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_set>

namespace sed::assets
{
namespace
{

using sed::text::lowerAscii;
using sed::text::splitWords;
using sed::text::stripLineComments;
using sed::text::trim;

bool isHeaderKeyword(const std::string_view word, const std::string_view keyword) noexcept
{
    std::string_view clean = word;
    if ( !clean.empty() && clean.back() == ':' )
    {
        clean.remove_suffix(1);
    }
    return sed::text::iequalsAscii(clean, keyword);
}

void validateDatToken(const std::string_view token, const char* label)
{
    if ( token.empty() || token.size() > 31u )
    {
        throw std::invalid_argument(std::string(label) + " must be 1 to 31 printable ASCII characters.");
    }
    for ( const char ch : token )
    {
        const auto uc = static_cast<unsigned char>(ch);
        if ( uc <= 0x20u || uc > 0x7Eu )
        {
            throw std::invalid_argument(std::string(label) + " must not contain whitespace or control characters.");
        }
    }
}

} // namespace

ModelsDatFile loadFromModelsDat(std::istream& in)
{
    ModelsDatFile file{};

    std::string line;
    while ( std::getline(in, line) )
    {
        stripLineComments(line);
        const std::string trimmed = trim(line);
        if ( trimmed.empty() )
        {
            continue;
        }

        const auto words = splitWords(trimmed);
        if ( words.empty() )
        {
            continue;
        }
        if ( isHeaderKeyword(words[0], "nummodels") )
        {
            continue;
        }
        if ( words.size() >= 2u )
        {
            file.a3dos.emplace_back(words[1]);
        }
        if ( words.size() >= 3u )
        {
            file.snds.emplace_back(words[2]);
        }
    }

    if ( in.bad() || (in.fail() && !in.eof()) )
    {
        throw std::runtime_error("Failed to read MODELS.DAT.");
    }

    return file;
}

ModelsDatFile loadFromModelsDat(const std::filesystem::path& path)
{
    std::ifstream in(path);
    if ( !in )
    {
        throw std::runtime_error("Failed to open MODELS.DAT: " + path.string());
    }

    return loadFromModelsDat(in);
}

std::string saveToModelsDatText(const ModelsDatFile& file, const bool includeHeader)
{
    std::ostringstream out;
    if ( includeHeader )
    {
        out << "nummodels: " << file.a3dos.size() << '\n';
    }
    for ( std::size_t i = 0; i < file.a3dos.size(); ++i )
    {
        validateDatToken(file.a3dos[i], "MODELS.DAT model entry");
        out << i << ": " << file.a3dos[i];
        if ( i < file.snds.size() && !file.snds[i].empty() )
        {
            validateDatToken(file.snds[i], "MODELS.DAT sound entry");
            out << ' ' << file.snds[i];
        }
        out << '\n';
    }
    return out.str();
}

void saveToModelsDat(const ModelsDatFile& file, const std::filesystem::path& path, const bool includeHeader)
{
    const std::string text = saveToModelsDatText(file, includeHeader);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if ( !out )
    {
        throw std::runtime_error("Failed to open MODELS.DAT for writing: " + path.string());
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if ( !out )
    {
        throw std::runtime_error("Failed to write MODELS.DAT: " + path.string());
    }
}

ModelsDatFile mergeModelsDatFiles(const std::span<const ModelsDatFile> layers)
{
    ModelsDatFile merged{};
    std::unordered_set<std::string> seenModels{};
    for ( const ModelsDatFile& layer : layers )
    {
        for ( std::size_t i = 0; i < layer.a3dos.size(); ++i )
        {
            const std::string model = trim(layer.a3dos[i]);
            if ( model.empty() )
            {
                continue;
            }
            const std::string key = lowerAscii(model);
            if ( !seenModels.insert(key).second )
            {
                continue;
            }
            merged.a3dos.push_back(model);
            if ( i < layer.snds.size() && !trim(layer.snds[i]).empty() )
            {
                merged.snds.push_back(trim(layer.snds[i]));
            }
            else
            {
                merged.snds.emplace_back("ky.snd");
            }
        }
    }
    return merged;
}

SabersDatFile loadFromSabersDat(std::istream& in)
{
    SabersDatFile file{};

    std::string line;
    while ( std::getline(in, line) )
    {
        stripLineComments(line);
        const std::string trimmed = trim(line);
        if ( trimmed.empty() )
        {
            continue;
        }
        const auto words = splitWords(trimmed);
        if ( words.empty() || isHeaderKeyword(words[0], "numsabers") )
        {
            continue;
        }
        if ( words.size() >= 4u )
        {
            file.sabers.push_back(SaberDatEntry{
                .bm = std::string(words[1]),
                .sideMat = std::string(words[2]),
                .tipMat = std::string(words[3]),
            });
        }
    }

    if ( in.bad() || (in.fail() && !in.eof()) )
    {
        throw std::runtime_error("Failed to read SABERS.DAT.");
    }

    return file;
}

SabersDatFile loadFromSabersDat(const std::filesystem::path& path)
{
    std::ifstream in(path);
    if ( !in )
    {
        throw std::runtime_error("Failed to open SABERS.DAT: " + path.string());
    }
    return loadFromSabersDat(in);
}

std::string saveToSabersDatText(const SabersDatFile& file, const bool includeHeader)
{
    std::ostringstream out;
    if ( includeHeader )
    {
        out << "numsabers: " << file.sabers.size() << '\n';
    }
    for ( std::size_t i = 0; i < file.sabers.size(); ++i )
    {
        const SaberDatEntry& entry = file.sabers[i];
        validateDatToken(entry.bm, "SABERS.DAT bitmap entry");
        validateDatToken(entry.sideMat, "SABERS.DAT sideMat entry");
        validateDatToken(entry.tipMat, "SABERS.DAT tipMat entry");
        out << i << ": " << entry.bm << ' ' << entry.sideMat << ' ' << entry.tipMat << '\n';
    }
    return out.str();
}

void saveToSabersDat(const SabersDatFile& file, const std::filesystem::path& path, const bool includeHeader)
{
    const std::string text = saveToSabersDatText(file, includeHeader);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if ( !out )
    {
        throw std::runtime_error("Failed to open SABERS.DAT for writing: " + path.string());
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if ( !out )
    {
        throw std::runtime_error("Failed to write SABERS.DAT: " + path.string());
    }
}

SabersDatFile mergeSabersDatFiles(const std::span<const SabersDatFile> layers)
{
    SabersDatFile merged{};
    std::unordered_set<std::string> seen{};
    for ( const SabersDatFile& layer : layers )
    {
        for ( const SaberDatEntry& entry : layer.sabers )
        {
            const std::string bm = trim(entry.bm);
            const std::string side = trim(entry.sideMat);
            const std::string tip = trim(entry.tipMat);
            if ( bm.empty() || side.empty() || tip.empty() )
            {
                continue;
            }
            const std::string key = lowerAscii(bm) + '\0' + lowerAscii(side) + '\0' + lowerAscii(tip);
            if ( !seen.insert(key).second )
            {
                continue;
            }
            merged.sabers.push_back(SaberDatEntry{ bm, side, tip });
        }
    }
    return merged;
}

} // namespace sed::assets
