#include "sed/assets/mat_recipe.hpp"

#include "sed/assets/mat.hpp"
#include "sed/text.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace sed::assets
{
namespace
{

std::string jsonEscape(const std::string_view s)
{
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for ( const char ch : s )
    {
        switch ( ch )
        {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(ch); break;
        }
    }
    out.push_back('"');
    return out;
}

class MiniJsonParser
{
public:
    explicit MiniJsonParser(const std::string_view src) noexcept : src_(src) {}

    void skipWs() noexcept
    {
        while ( pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_])) )
        {
            ++pos_;
        }
    }

    bool consume(const char expected) noexcept
    {
        skipWs();
        if ( pos_ < src_.size() && src_[pos_] == expected )
        {
            ++pos_;
            return true;
        }
        return false;
    }

    std::optional<std::string> parseString()
    {
        skipWs();
        if ( pos_ >= src_.size() || src_[pos_] != '"' )
        {
            return std::nullopt;
        }
        ++pos_;
        std::string out;
        while ( pos_ < src_.size() )
        {
            const char ch = src_[pos_++];
            if ( ch == '"' )
            {
                return out;
            }
            if ( ch == '\\' )
            {
                if ( pos_ >= src_.size() )
                {
                    return std::nullopt;
                }
                const char esc = src_[pos_++];
                switch ( esc )
                {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default: out.push_back(esc); break;
                }
            }
            else
            {
                out.push_back(ch);
            }
        }
        return std::nullopt;
    }

    std::optional<bool> parseBool() noexcept
    {
        skipWs();
        if ( src_.substr(pos_, 4) == "true" )
        {
            pos_ += 4;
            return true;
        }
        if ( src_.substr(pos_, 5) == "false" )
        {
            pos_ += 5;
            return false;
        }
        return std::nullopt;
    }

    std::optional<std::int64_t> parseInt()
    {
        skipWs();
        const std::size_t start = pos_;
        if ( pos_ < src_.size() && src_[pos_] == '-' )
        {
            ++pos_;
        }
        while ( pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])) )
        {
            ++pos_;
        }
        if ( pos_ == start )
        {
            return std::nullopt;
        }
        try
        {
            return std::stoll(std::string(src_.substr(start, pos_ - start)));
        }
        catch ( ... )
        {
            return std::nullopt;
        }
    }

    std::optional<std::vector<std::string>> parseStringArray()
    {
        if ( !consume('[') )
        {
            return std::nullopt;
        }
        std::vector<std::string> items{};
        if ( consume(']') )
        {
            return items;
        }
        for ( ;; )
        {
            auto s = parseString();
            if ( !s )
            {
                return std::nullopt;
            }
            items.push_back(std::move(*s));
            if ( consume(']') )
            {
                return items;
            }
            if ( !consume(',') )
            {
                return std::nullopt;
            }
        }
    }

    bool eof() noexcept
    {
        skipWs();
        return pos_ >= src_.size();
    }

private:
    std::string_view src_{};
    std::size_t pos_{};
};

} // namespace

std::string serializeMatRecipeJson(const MatMaterialRecipe& recipe)
{
    std::ostringstream out;
    out << "{\n";
    out << "  \"schemaVersion\": " << recipe.schemaVersion << ",\n";
    out << "  \"name\": " << jsonEscape(recipe.name) << ",\n";
    out << "  \"sourceImages\": [";
    for ( std::size_t i = 0; i < recipe.sourceImages.size(); ++i )
    {
        if ( i > 0 ) out << ", ";
        out << jsonEscape(recipe.sourceImages[i]);
    }
    out << "],\n";
    out << "  \"format\": "
        << jsonEscape(recipe.format == MatRecipeFormat::Rgb565 ? "rgb565" : "indexed8") << ",\n";
    out << "  \"colormap\": " << jsonEscape(recipe.colormap) << ",\n";
    out << "  \"mipmaps\": " << recipe.mipmaps << ",\n";
    out << "  \"dither\": " << (recipe.dither ? "true" : "false") << ",\n";
    out << "  \"colorKey\": " << (recipe.colorKey ? "true" : "false") << ",\n";
    out << "  \"neutralGreys\": " << (recipe.neutralGreys ? "true" : "false") << ",\n";
    out << "  \"resizeWidth\": " << recipe.resizeWidth << ",\n";
    out << "  \"resizeHeight\": " << recipe.resizeHeight << ",\n";
    out << "  \"guardEdges\": {"
        << "\"left\": " << (recipe.guardEdges.left ? "true" : "false") << ", "
        << "\"right\": " << (recipe.guardEdges.right ? "true" : "false") << ", "
        << "\"top\": " << (recipe.guardEdges.top ? "true" : "false") << ", "
        << "\"bottom\": " << (recipe.guardEdges.bottom ? "true" : "false") << "}\n";
    out << "}\n";
    return out.str();
}

std::optional<MatMaterialRecipe> parseMatRecipeJson(const std::string_view jsonText)
{
    MiniJsonParser p(jsonText);
    if ( !p.consume('{') )
    {
        return std::nullopt;
    }
    MatMaterialRecipe recipe{};
    if ( !p.consume('}') )
    {
        for ( ;; )
        {
            const auto key = p.parseString();
            if ( !key || !p.consume(':') )
            {
                return std::nullopt;
            }
            if ( *key == "schemaVersion" )
            {
                const auto v = p.parseInt();
                if ( !v || *v <= 0 ) return std::nullopt;
                recipe.schemaVersion = static_cast<std::uint32_t>(*v);
            }
            else if ( *key == "name" )
            {
                const auto s = p.parseString();
                if ( !s ) return std::nullopt;
                recipe.name = *s;
            }
            else if ( *key == "sourceImages" )
            {
                const auto arr = p.parseStringArray();
                if ( !arr ) return std::nullopt;
                recipe.sourceImages = *arr;
            }
            else if ( *key == "format" )
            {
                const auto s = p.parseString();
                if ( !s ) return std::nullopt;
                const std::string lower = sed::text::lowerAscii(*s);
                if ( lower == "rgb565" ) recipe.format = MatRecipeFormat::Rgb565;
                else if ( lower == "indexed8" ) recipe.format = MatRecipeFormat::Indexed8;
                else return std::nullopt;
            }
            else if ( *key == "colormap" )
            {
                const auto s = p.parseString();
                if ( !s ) return std::nullopt;
                recipe.colormap = *s;
            }
            else if ( *key == "mipmaps" )
            {
                const auto v = p.parseInt();
                if ( !v ) return std::nullopt;
                recipe.mipmaps = static_cast<std::int32_t>(*v);
            }
            else if ( *key == "dither" )
            {
                const auto b = p.parseBool();
                if ( !b ) return std::nullopt;
                recipe.dither = *b;
            }
            else if ( *key == "colorKey" )
            {
                const auto b = p.parseBool();
                if ( !b ) return std::nullopt;
                recipe.colorKey = *b;
            }
            else if ( *key == "neutralGreys" )
            {
                const auto b = p.parseBool();
                if ( !b ) return std::nullopt;
                recipe.neutralGreys = *b;
            }
            else if ( *key == "resizeWidth" )
            {
                const auto v = p.parseInt();
                if ( !v ) return std::nullopt;
                recipe.resizeWidth = static_cast<std::int32_t>(*v);
            }
            else if ( *key == "resizeHeight" )
            {
                const auto v = p.parseInt();
                if ( !v ) return std::nullopt;
                recipe.resizeHeight = static_cast<std::int32_t>(*v);
            }
            else if ( *key == "guardEdges" )
            {
                if ( !p.consume('{') ) return std::nullopt;
                if ( !p.consume('}') )
                {
                    for ( ;; )
                    {
                        const auto ek = p.parseString();
                        if ( !ek || !p.consume(':') ) return std::nullopt;
                        const auto bv = p.parseBool();
                        if ( !bv ) return std::nullopt;
                        if ( *ek == "left" ) recipe.guardEdges.left = *bv;
                        else if ( *ek == "right" ) recipe.guardEdges.right = *bv;
                        else if ( *ek == "top" ) recipe.guardEdges.top = *bv;
                        else if ( *ek == "bottom" ) recipe.guardEdges.bottom = *bv;
                        else return std::nullopt;
                        if ( p.consume('}') ) break;
                        if ( !p.consume(',') ) return std::nullopt;
                    }
                }
            }
            else
            {
                return std::nullopt;
            }
            if ( p.consume('}') )
            {
                break;
            }
            if ( !p.consume(',') )
            {
                return std::nullopt;
            }
        }
    }
    if ( !p.eof() )
    {
        return std::nullopt;
    }
    return recipe;
}

MatRecipeCompileResult compileMatRecipe(
    const MatMaterialRecipe& recipe,
    const std::span<const RgbaImage> celImages,
    const CmpPalette* palette)
{
    MatRecipeCompileResult out{};
    if ( celImages.empty() )
    {
        out.error = "MAT recipe requires at least one decoded RGBA cel image.";
        return out;
    }

    try
    {
        std::vector<RgbaImage> prepared{};
        prepared.reserve(celImages.size());
        for ( const RgbaImage& img : celImages )
        {
            if ( recipe.resizeWidth > 0 && recipe.resizeHeight > 0
                && (img.width != recipe.resizeWidth || img.height != recipe.resizeHeight) )
            {
                prepared.push_back(resizeRgbaArea(img, recipe.resizeWidth, recipe.resizeHeight, recipe.colorKey));
            }
            else
            {
                prepared.push_back(img);
            }
        }

        if ( recipe.format == MatRecipeFormat::Rgb565 )
        {
            Rgb565MatOptions opts{};
            opts.mipmaps = recipe.mipmaps;
            opts.neutralGreys = recipe.neutralGreys;
            out.mat = buildRgb565Mat(prepared, opts);
        }
        else
        {
            if ( palette == nullptr )
            {
                out.error = "Indexed8 MAT recipe requires a target CMP palette.";
                return out;
            }
            IndexedMatOptions opts{};
            opts.mipmaps = recipe.mipmaps;
            opts.dither = recipe.dither;
            opts.colorKey = recipe.colorKey;
            opts.guardEdges = recipe.guardEdges;
            out.mat = buildIndexedMat(prepared, *palette, opts);
        }

        out.outputSha256Hex = sed::update::sha256Hex(out.mat.bytes);
        out.ok = true;
    }
    catch ( const std::exception& ex )
    {
        out.error = ex.what();
    }
    return out;
}

MatColormapRemapResult remapMatToColormap(
    const std::span<const std::byte> mat,
    const CmpFile& source,
    const CmpFile& target)
{
    MatColormapRemapResult result{};
    try
    {
        const MatFile parsed = MatFile::parse(std::vector<std::byte>(mat.begin(), mat.end()), &source.palette);
        if ( parsed.bitsPerPixel() != 8 && !parsed.isColor() )
        {
            result.error = "Only an 8-bit MAT draws palette entries; this one stores "
                + std::to_string(parsed.bitsPerPixel()) + "-bit colour.";
            return result;
        }
        const CmpTranslation table = cmpIndexTable(source, target, parsed.hasColorKey());
        const std::array<std::size_t, 256> counts = matPaletteHistogram(mat);
        const std::array<bool, 256> glowsBefore = cmpFullbrightIndices(source);
        const std::array<bool, 256> glowsAfter = cmpFullbrightIndices(target);
        double errorSum = 0.0;
        for ( std::size_t index = 0; index < counts.size(); ++index )
        {
            const std::size_t count = counts[index];
            if ( count == 0 )
            {
                continue;
            }
            const std::uint8_t moved = table[index];
            result.texels += count;
            result.changedTexels += moved != index ? count : 0u;
            result.fullbrightTexelsBefore += glowsBefore[index] ? count : 0u;
            result.fullbrightTexelsAfter += glowsAfter[moved] ? count : 0u;
            const CmpColor& before = source.palette[index];
            const CmpColor& after = target.palette[moved];
            errorSum += static_cast<double>(count)
                * (std::abs(before.r - after.r) + std::abs(before.g - after.g) + std::abs(before.b - after.b)) / 3.0;
        }
        result.meanError = result.texels != 0 ? errorSum / static_cast<double>(result.texels) : 0.0;
        const std::vector<std::byte> moved = remapMatPaletteIndices(mat, table);
        result.matBytes.assign(reinterpret_cast<const char*>(moved.data()), moved.size());
        result.ok = true;
    }
    catch ( const std::exception& ex )
    {
        result.error = ex.what();
    }
    return result;
}

std::vector<BatchCmpConvertItem> batchConvertMatsToColormap(
    const std::span<const std::pair<std::string, std::vector<std::byte>>> inputs,
    const CmpPalette& sourcePalette,
    const CmpPalette& targetPalette,
    const IndexedMatOptions& options)
{
    std::vector<BatchCmpConvertItem> results{};
    results.reserve(inputs.size());

    for ( const auto& [name, bytes] : inputs )
    {
        BatchCmpConvertItem item{};
        item.name = name;
        try
        {
            const MatFile parsed = MatFile::parse(bytes, &sourcePalette);
            if ( parsed.isColor() || parsed.celCount() <= 0 )
            {
                item.error = "Input MAT has no texture cels to convert.";
                results.push_back(std::move(item));
                continue;
            }

            std::vector<RgbaImage> cels{};
            cels.reserve(static_cast<std::size_t>(parsed.celCount()));
            for ( std::int32_t ci = 0; ci < parsed.celCount(); ++ci )
            {
                const sed::Rgba8Image decoded = parsed.decodeCelRgba8(ci);
                RgbaImage img{};
                img.width = static_cast<std::int32_t>(decoded.width);
                img.height = static_cast<std::int32_t>(decoded.height);
                img.rgba = decoded.rgba;
                cels.push_back(std::move(img));
            }

            IndexedMatOptions effOpts = options;
            if ( parsed.hasColorKey() )
            {
                effOpts.colorKey = true;
            }
            if ( parsed.storedMipLevels() > 0 && effOpts.mipmaps > parsed.storedMipLevels() )
            {
                effOpts.mipmaps = std::min(parsed.storedMipLevels(), kRetailMatMipLevels);
            }

            const IndexedMatResult built = buildIndexedMat(cels, targetPalette, effOpts);
            item.matBytes = built.bytes;
            item.meanError = built.report.meanError;
            item.ok = true;
        }
        catch ( const std::exception& ex )
        {
            item.error = ex.what();
        }
        results.push_back(std::move(item));
    }

    return results;
}

std::vector<BatchCmpConvertItem> batchConvertMatsToColormap(
    const std::span<const std::pair<std::string, std::vector<std::byte>>> inputs,
    const CmpFile& sourceCmp,
    const CmpFile& targetCmp,
    const IndexedMatOptions& options)
{
    const std::array<bool, 256> sourceFullbright = cmpFullbrightIndices(sourceCmp);
    const std::array<bool, 256> targetFullbright = cmpFullbrightIndices(targetCmp);

    std::vector<BatchCmpConvertItem> results{};
    results.reserve(inputs.size());

    for ( const auto& [name, bytes] : inputs )
    {
        BatchCmpConvertItem item{};
        item.name = name;
        try
        {
            const MatFile parsed = MatFile::parse(bytes, &sourceCmp.palette);
            if ( parsed.isColor() || parsed.celCount() <= 0 )
            {
                item.error = "Input MAT has no texture cels to convert.";
                results.push_back(std::move(item));
                continue;
            }

            std::vector<RgbaImage> cels{};
            cels.reserve(static_cast<std::size_t>(parsed.celCount()));
            for ( std::int32_t ci = 0; ci < parsed.celCount(); ++ci )
            {
                const sed::Rgba8Image decoded = parsed.decodeCelRgba8(ci);
                RgbaImage img{};
                img.width = static_cast<std::int32_t>(decoded.width);
                img.height = static_cast<std::int32_t>(decoded.height);
                img.rgba = decoded.rgba;
                cels.push_back(std::move(img));
            }

            const std::vector<std::vector<std::uint8_t>> rawCels = matCelMip0Indices(bytes);
            std::vector<std::vector<std::uint8_t>> fbMasks{};
            fbMasks.reserve(cels.size());
            std::size_t fbBefore = 0;
            for ( std::size_t ci = 0; ci < cels.size(); ++ci )
            {
                const std::size_t pixelCount = static_cast<std::size_t>(cels[ci].width)
                    * static_cast<std::size_t>(cels[ci].height);
                std::vector<std::uint8_t> mask(pixelCount, 0u);
                if ( ci < rawCels.size() && rawCels[ci].size() == pixelCount )
                {
                    for ( std::size_t p = 0; p < pixelCount; ++p )
                    {
                        if ( sourceFullbright[rawCels[ci][p]] )
                        {
                            mask[p] = 1u;
                            ++fbBefore;
                        }
                    }
                }
                fbMasks.push_back(std::move(mask));
            }

            IndexedMatOptions effOpts = options;
            if ( parsed.hasColorKey() )
            {
                effOpts.colorKey = true;
            }
            if ( parsed.storedMipLevels() > 0 && effOpts.mipmaps > parsed.storedMipLevels() )
            {
                effOpts.mipmaps = std::min(parsed.storedMipLevels(), kRetailMatMipLevels);
            }

            const IndexedMatResult built = buildIndexedMatSplitFullbright(
                cels, targetCmp.palette, targetFullbright, fbMasks, effOpts);
            item.matBytes = built.bytes;
            item.meanError = built.report.meanError;
            item.fullbrightTexelsBefore = fbBefore;
            const auto outHist = matPaletteHistogram(
                std::as_bytes(std::span(built.bytes.data(), built.bytes.size())));
            std::size_t fbAfter = 0;
            for ( std::size_t i = 0; i < 256; ++i )
            {
                if ( targetFullbright[i] ) fbAfter += outHist[i];
            }
            item.fullbrightTexelsAfter = fbAfter;
            item.ok = true;
        }
        catch ( const std::exception& ex )
        {
            item.error = ex.what();
        }
        results.push_back(std::move(item));
    }

    return results;
}

} // namespace sed::assets
