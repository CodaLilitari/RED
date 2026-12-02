// mat-fullbright and mat-batch-cmp through the agent's command interface, on a colormap and a
// texture made here: no game data is read.
#include "../agent_workspace.hpp"

#include "sed/assets/cmp.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using sed_agent::Json;
int failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void writeBytes(const fs::path& path, const std::string& bytes)
{
    std::ofstream output(path, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if ( !output )
    {
        throw std::runtime_error("cannot write a fixture");
    }
}

struct Entry
{
    std::size_t index;
    sed::assets::CmpColor colour;
    bool fullbright;
};

// A whole CMP: header, palette and the 64 light tables. Every entry not listed is black and maps
// to entry 0 at every level; a listed lit entry maps to itself only at full light.
std::string makeCmp(const std::vector<Entry>& entries)
{
    std::string bytes(64 + 256 * 3 + 64 * 256, '\0');
    std::memcpy(bytes.data(), "CMP ", 4);
    const std::uint32_t version = 0x1E;
    std::memcpy(bytes.data() + 4, &version, 4);
    for ( const Entry& entry : entries )
    {
        bytes[64 + entry.index * 3 + 0] = static_cast<char>(entry.colour.r);
        bytes[64 + entry.index * 3 + 1] = static_cast<char>(entry.colour.g);
        bytes[64 + entry.index * 3 + 2] = static_cast<char>(entry.colour.b);
        for ( std::size_t level = 0; level < 64; ++level )
        {
            if ( entry.fullbright || level == 63 )
            {
                bytes[64 + 768 + level * 256 + entry.index] = static_cast<char>(entry.index);
            }
        }
    }
    return bytes;
}

std::string bound(const fs::path& path)
{
    return "{\"path\":" + sed_agent::toJsonString(Json::makeString(path.string())) + ",\"sha256\":\""
        + sed_agent::sha256Hex(sed_agent::readFileBytes(path)) + "\"}";
}

std::string boundWithOutput(const fs::path& path, const fs::path& output)
{
    std::string text = bound(path);
    text.pop_back();
    return text + ",\"output\":" + sed_agent::toJsonString(Json::makeString(output.string())) + "}";
}

fs::path writeRequest(const fs::path& root, const std::string& name, const std::string& text)
{
    const fs::path path = root / name;
    writeBytes(path, text);
    return path;
}

double number(const Json& row, const char* name)
{
    const Json* value = row.find(name);
    return value && value->type == Json::Type::Number ? value->number : -1.0;
}

std::string refusalOf(const std::string& command, const std::vector<std::string>& args)
{
    try
    {
        (void)sed_agent::runCommand(command, args);
    }
    catch ( const sed_agent::AgentError& error )
    {
        return error.message;
    }
    return {};
}

void runTests(const fs::path& root)
{
    using sed::assets::CmpColor;
    // White twice in the source: entry 7 glows, entry 200 is lit. The lower index wins when a
    // texture is built from an image, so the white texels land on the glowing entry.
    const fs::path source = root / "source.cmp";
    const fs::path target = root / "target.cmp";
    writeBytes(source, makeCmp({ { 7, CmpColor{ 255, 255, 255 }, true }, { 200, CmpColor{ 255, 255, 255 }, false },
                                 { 9, CmpColor{ 10, 200, 10 }, false } }));
    writeBytes(target, makeCmp({ { 20, CmpColor{ 250, 250, 250 }, true }, { 200, CmpColor{ 255, 255, 255 }, false },
                                 { 7, CmpColor{ 255, 255, 255 }, false }, { 30, CmpColor{ 12, 198, 12 }, false } }));

    const std::string sourceBytes = sed_agent::readFileBytes(source);
    const auto palette = sed::assets::parseCmpPalette(std::as_bytes(std::span(sourceBytes.data(), sourceBytes.size())));
    check(palette.has_value(), "the fixture colormap parses");
    std::vector<sed::assets::RgbaImage> cels(1);
    cels[0].width = 8;
    cels[0].height = 8;
    cels[0].rgba.assign(8 * 8 * 4, 255);
    for ( std::size_t i = 0; i < 16; ++i )
    {
        cels[0].rgba[i * 4] = 10;
        cels[0].rgba[i * 4 + 1] = 200;
        cels[0].rgba[i * 4 + 2] = 10;
    }
    sed::assets::IndexedMatOptions options{};
    options.dither = false;
    const fs::path wall = root / "wall.mat";
    writeBytes(wall, sed::assets::buildIndexedMat(cels, *palette, options).bytes);

    // mat-fullbright: the colormap's glowing entries and what the texture draws of them.
    const Json scan = sed_agent::runCommand("mat-fullbright", { source.string(), wall.string() });
    const Json* glowing = scan.find("colormapFullbrightIndices");
    check(glowing && glowing->array.size() == 1 && glowing->array[0].number == 7,
        "mat-fullbright lists the colormap's fullbright entries");
    const Json* materials = scan.find("materials");
    const bool oneRow = materials && materials->array.size() == 1;
    check(oneRow && number(materials->array[0], "texels") == 64 && number(materials->array[0], "fullbrightTexels") == 48
            && number(materials->array[0], "fullbrightShare") == 0.75 && number(scan, "materialsWithFullbright") == 1,
        "mat-fullbright counts the texels a texture draws on fullbright entries");
    const Json* indices = oneRow ? materials->array[0].find("fullbrightIndices") : nullptr;
    check(indices && indices->array.size() == 1 && number(indices->array[0], "index") == 7
            && number(indices->array[0], "texels") == 48 && indices->array[0].find("rgb")->array[0].number == 255,
        "mat-fullbright names each fullbright entry with its colour and count");
    check(!refusalOf("mat-fullbright", { wall.string(), wall.string() }).empty(), "mat-fullbright refuses a file that is not a CMP");

    // mat-batch-cmp, default method: glowing white stays glowing, green goes to the nearest lit green.
    const fs::path moved = root / "wall-target.mat";
    const std::string palettes = "\"sourcePalette\":" + bound(source) + ",\"targetPalette\":" + bound(target);
    const Json batch = sed_agent::runCommand("mat-batch-cmp", { writeRequest(root, "batch.json",
        "{" + palettes + ",\"inputs\":[" + boundWithOutput(wall, moved) + "]}").string() });
    const Json* results = batch.find("results");
    const bool oneResult = results && results->array.size() == 1 && fs::exists(moved);
    check(oneResult && batch.find("method")->str == "indexTable" && results->array[0].find("ok")->boolean
            && number(results->array[0], "texels") == 64 && number(results->array[0], "changedTexels") == 64
            && number(results->array[0], "fullbrightTexelsBefore") == 48 && number(results->array[0], "fullbrightTexelsAfter") == 48,
        "mat-batch-cmp moves a texture by index table and reports what glows before and after");
    if ( oneResult )
    {
        const std::string movedBytes = sed_agent::readFileBytes(moved);
        const auto counts = sed::assets::matPaletteHistogram(std::as_bytes(std::span(movedBytes.data(), movedBytes.size())));
        check(counts[20] == 48 && counts[30] == 16 && movedBytes.size() == sed_agent::readFileBytes(wall).size(),
            "the moved texture draws the target's fullbright white and lit green, at the same size");
        const Json after = sed_agent::runCommand("mat-fullbright", { target.string(), moved.string() });
        check(number(after.find("materials")->array[0], "fullbrightTexels") == 48, "mat-fullbright agrees on the moved texture");
    }

    // requantize rebuilds from colour while keeping lit and fullbright separated via CMP light tables:
    // glowing white lands on the target's fullbright white (20), lit green lands on lit green (30).
    const fs::path rebuilt = root / "wall-requantized.mat";
    const Json requantized = sed_agent::runCommand("mat-batch-cmp", { writeRequest(root, "requantize.json",
        "{" + palettes + ",\"method\":\"requantize\",\"dither\":false,\"inputs\":[" + boundWithOutput(wall, rebuilt) + "]}").string() });
    const Json* reqResults = requantized.find("results");
    check(requantized.find("method")->str == "requantize" && fs::exists(rebuilt)
            && reqResults && reqResults->array.size() == 1 && reqResults->array[0].find("ok")->boolean
            && number(reqResults->array[0], "fullbrightTexelsBefore") == 48
            && number(reqResults->array[0], "fullbrightTexelsAfter") == 48,
        "mat-batch-cmp requantize preserves lit vs fullbright separation using CMP light tables");
    if ( fs::exists(rebuilt) )
    {
        const std::string reqBytes = sed_agent::readFileBytes(rebuilt);
        const auto counts = sed::assets::matPaletteHistogram(std::as_bytes(std::span(reqBytes.data(), reqBytes.size())));
        check(counts[20] == 48 && counts[30] == 16,
            "mat-batch-cmp requantize puts fullbright white on target fullbright 20 and lit green on lit 30");
    }
    // Also verify a purely lit texture with white never leaks onto target's fullbright white (20) when requantized.
    const fs::path litOnly = root / "lit-only.mat";
    {
        std::vector<std::uint8_t> idx(64, 30); // lit green in source
        // Add a lit white in source? Use target CMP as source (where index 7 is lit white, 20 is fullbright white)
        // and remap to target CMP with requantize+dither: lit white (7) must stay on lit white (7), never 20!
        std::fill(idx.begin(), idx.begin() + 32, 7);
        const std::string targetBytes = sed_agent::readFileBytes(target);
        const auto tCmp = sed::assets::parseCmp(std::as_bytes(std::span(targetBytes.data(), targetBytes.size())));
        sed::assets::RgbaImage img{ 8, 8, std::vector<std::uint8_t>(64 * 4, 255) };
        for ( std::size_t p = 0; p < 64; ++p )
        {
            const auto& c = tCmp->palette[idx[p]];
            img.rgba[p * 4 + 0] = c.r;
            img.rgba[p * 4 + 1] = c.g;
            img.rgba[p * 4 + 2] = c.b;
        }
        sed::assets::IndexedMatOptions opts{};
        opts.dither = false;
        opts.mipmaps = 1;
        opts.allowed[20] = false; // ensure source lit-only MAT uses lit white (7)
        const auto builtLit = sed::assets::buildIndexedMat({ img }, tCmp->palette, opts);
        std::ofstream out(litOnly, std::ios::binary);
        out.write(builtLit.bytes.data(), static_cast<std::streamsize>(builtLit.bytes.size()));
    }
    const fs::path litRebuilt = root / "lit-only-requantized.mat";
    const Json litReq = sed_agent::runCommand("mat-batch-cmp", { writeRequest(root, "lit-requantize.json",
        "{\"sourcePalette\":" + bound(target) + ",\"targetPalette\":" + bound(target)
        + ",\"method\":\"requantize\",\"dither\":true,\"inputs\":[" + boundWithOutput(litOnly, litRebuilt) + "]}").string() });
    check(litReq.find("results") && litReq.find("results")->array[0].find("ok")->boolean
            && number(litReq.find("results")->array[0], "fullbrightTexelsBefore") == 0
            && number(litReq.find("results")->array[0], "fullbrightTexelsAfter") == 0,
        "mat-batch-cmp requantize with dither never leaks lit texels onto glowing fullbright indices");

    // Requests that cannot mean anything are refused before any file is written.
    const fs::path never = root / "never.mat";
    check(refusalOf("mat-batch-cmp", { writeRequest(root, "dither.json",
            "{" + palettes + ",\"dither\":true,\"inputs\":[" + boundWithOutput(wall, never) + "]}").string() })
            .find("requantize") != std::string::npos,
        "mat-batch-cmp refuses dither with the index-table method");
    check(refusalOf("mat-batch-cmp", { writeRequest(root, "twice.json",
            "{" + palettes + ",\"inputs\":[" + boundWithOutput(wall, never) + "," + boundWithOutput(wall, never) + "]}").string() })
            .find("more than once") != std::string::npos,
        "mat-batch-cmp refuses two inputs writing one output");
    check(!refusalOf("mat-batch-cmp", { writeRequest(root, "unknown.json",
            "{" + palettes + ",\"ditherr\":true,\"inputs\":[" + boundWithOutput(wall, never) + "]}").string() }).empty(),
        "mat-batch-cmp refuses a field it does not know");
    check(!fs::exists(never), "a refused mat-batch-cmp writes nothing");
}
} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("red-palette-commands-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(root);
    try
    {
        runTests(root);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(false, "unexpected agent error: " + error.message);
    }
    catch ( const std::exception& error )
    {
        check(false, std::string("unexpected error: ") + error.what());
    }
    fs::remove_all(root);
    std::cout << "palette command failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
