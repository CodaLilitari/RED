#include "agent_mots_jk.hpp"

#include "agent_workspace.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/model_lighting.hpp"
#include "sed/level.hpp"
#include "sed/level/mots_jk_lighting.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <span>
#include <sstream>
#include <string>
#include <string_view>

namespace sed_agent
{
namespace
{

using sed::level::MotsJkScalarProfile;

constexpr std::size_t kMaxLevelBytes = 64u * 1024u * 1024u;

[[noreturn]] void usage(const std::string& message)
{
    throw AgentError{ kExitUsage, message, "motsJkInvalidRequest" };
}

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](const unsigned char c)
    {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

MotsJkScalarProfile profileArgument(const std::string& value)
{
    const auto profile = sed::level::motsJkScalarProfile(value);
    if ( !profile )
    {
        usage("Light profile must be mono, luma or peak");
    }
    return *profile;
}

std::string expectedHash(const std::string& value)
{
    const std::string hash = lower(value);
    if ( hash.size() != 64 || !std::all_of(hash.begin(), hash.end(), [](const char c)
        { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }) )
    {
        usage("Expected output SHA-256 must be 64 hexadecimal characters");
    }
    return hash;
}

void requireExtension(const std::string& path, const std::string_view extension, const std::string_view command)
{
    if ( lower(std::filesystem::path(path).extension().string()) != extension )
    {
        usage(std::string(command) + " requires a " + std::string(extension) + " path");
    }
}

std::span<const std::byte> view(const std::string& bytes)
{
    return std::as_bytes(std::span(bytes.data(), bytes.size()));
}

Json count(const std::size_t value)
{
    return Json::makeNumber(static_cast<double>(value));
}

} // namespace

Json motsJkLight(const std::vector<std::string>& args)
{
    if ( args.size() != 2 && args.size() != 4 )
    {
        usage("mots-jk-light requires <level.jkl> <mono|luma|peak> [expected-output-sha256 new-output.jkl]");
    }
    const bool apply = args.size() == 4;
    requireExtension(args[0], ".jkl", "mots-jk-light");
    const MotsJkScalarProfile profile = profileArgument(args[1]);
    std::string expected;
    if ( apply )
    {
        expected = expectedHash(args[2]);
        requireExtension(args[3], ".jkl", "mots-jk-light output");
    }
    const std::string source = readFileBytes(args[0], kMaxLevelBytes);
    sed::level::MotsJkSurfaceLighting result;
    try
    {
        result = sed::level::reduceMotsSurfaceLightingForJk(source, profile, kMaxLevelBytes);
    }
    catch ( const std::exception& error )
    {
        throw AgentError{ kExitRefusal, error.what(), "motsJkLightRefused" };
    }
    const std::string outputHash = sha256Hex(result.text);
    if ( apply && expected != outputHash )
    {
        throw AgentError{ kExitConflict, "Reviewed world output does not match; plan again", "motsJkPlanMismatch" };
    }
    Json output = Json::makeObject();
    output.set("ok", Json::makeBool(true));
    output.set("command", Json::makeString("mots-jk-light"));
    output.set("profile", Json::makeString(std::string(sed::level::motsJkScalarProfileName(profile))));
    output.set("inputSha256", Json::makeString(sha256Hex(source)));
    output.set("outputSha256", Json::makeString(outputHash));
    output.set("surfaces", count(result.surfaces));
    output.set("corners", count(result.corners));
    output.set("cornersDifferingFromMono", count(result.cornersDifferingFromMono));
    output.set("scope", Json::makeString(
        "World surface rows only. Things, templates, ARCHLIGHTING and every other byte are unchanged."));
    output.set("runtimeVerified", Json::makeBool(false));
    if ( apply )
    {
        writeNewFileAtomic(args[3], result.text);
    }
    output.set("published", Json::makeBool(apply));
    return output;
}

Json modelArchBake(const std::vector<std::string>& args)
{
    if ( args.size() != 4 && args.size() != 6 )
    {
        usage("model-arch-bake requires <level.jkl> <thing-row> <input.3do> <mono|luma|peak> "
              "[expected-output-sha256 new-output.3do]");
    }
    const bool apply = args.size() == 6;
    requireExtension(args[0], ".jkl", "model-arch-bake");
    requireExtension(args[2], ".3do", "model-arch-bake model");
    const auto row = sed::text::parseInt<int>(args[1]);
    if ( !row || *row < 0 )
    {
        usage("Thing row must be a nonnegative integer");
    }
    const MotsJkScalarProfile profile = profileArgument(args[3]);
    std::string expected;
    if ( apply )
    {
        expected = expectedHash(args[4]);
        requireExtension(args[5], ".3do", "model-arch-bake output");
    }
    const std::string levelBytes = readFileBytes(args[0], kMaxLevelBytes);
    const std::string model = readFileBytes(args[2], sed::assets::ModelLightingLimits{}.sourceBytes);
    sed::Level level;
    try
    {
        std::istringstream in(levelBytes, std::ios::binary);
        level = sed::assets::loadFromJKL(in);
    }
    catch ( const std::exception& error )
    {
        throw AgentError{ kExitInput, std::string("Cannot load the MotS level: ") + error.what(), "motsJkLevelUnreadable" };
    }
    if ( level.kind != sed::ProjectType::MOTS )
    {
        throw AgentError{ kExitRefusal, "ARCH records exist only in MotS levels", "motsArchNotMots" };
    }
    if ( static_cast<std::size_t>(*row) >= level.things.size() )
    {
        throw AgentError{ kExitRefusal, "The level has no Thing at that row", "motsArchThingMissing" };
    }
    const sed::Thing& thing = level.things[static_cast<std::size_t>(*row)];
    if ( thing.archLightingIndex < 0 || static_cast<std::size_t>(thing.archLightingIndex) >= level.motsArchLighting.size() )
    {
        throw AgentError{ kExitRefusal, "That Thing has no ARCH record", "motsArchRecordMissing" };
    }
    const auto* value = sed::level::thingFindValue(level, thing, "model3d");
    const std::string thingModel = value ? lower(std::string(sed::text::trim(value->asString()))) : std::string{};
    if ( thingModel.empty() || lower(std::filesystem::path(args[2]).filename().string()) != thingModel )
    {
        throw AgentError{ kExitRefusal, "The input model is not the Thing's effective model3d (" + thingModel + ")",
            "motsArchModelMismatch" };
    }
    sed::assets::ModelLightingBakeResult result;
    try
    {
        result = sed::level::bakeMotsArchRecordIntoModel(view(model),
            level.motsArchLighting[static_cast<std::size_t>(thing.archLightingIndex)], profile);
    }
    catch ( const std::exception& error )
    {
        throw AgentError{ kExitRefusal, error.what(), "motsArchBakeRefused" };
    }
    const std::string outputHash = sha256Hex(result.text);
    if ( apply && expected != outputHash )
    {
        throw AgentError{ kExitConflict, "Reviewed model output does not match; plan again", "motsJkPlanMismatch" };
    }
    Json output = Json::makeObject();
    output.set("ok", Json::makeBool(true));
    output.set("command", Json::makeString("model-arch-bake"));
    output.set("profile", Json::makeString(std::string(sed::level::motsJkScalarProfileName(profile))));
    output.set("levelSha256", Json::makeString(sha256Hex(levelBytes)));
    output.set("inputSha256", Json::makeString(sha256Hex(model)));
    output.set("outputSha256", Json::makeString(outputHash));
    output.set("thingRow", count(static_cast<std::size_t>(*row)));
    output.set("thingTemplate", Json::makeString(thing.templateName));
    output.set("thingModel", Json::makeString(thingModel));
    output.set("archRecord", count(static_cast<std::size_t>(thing.archLightingIndex)));
    output.set("recordMeshes", count(level.motsArchLighting[static_cast<std::size_t>(thing.archLightingIndex)].meshes.size()));
    output.set("modelLods", count(result.after.geosets));
    output.set("changedVertices", count(result.changedVertices));
    output.set("scope", Json::makeString(
        "Stores the record as the model's scalar vertex light. Bind the new model to this placement only; "
        "other placements of the same model have their own records."));
    output.set("runtimeVerified", Json::makeBool(false));
    if ( apply )
    {
        writeNewFileAtomic(args[5], result.text);
    }
    output.set("published", Json::makeBool(apply));
    return output;
}

} // namespace sed_agent
