#include "test_common.hpp"

#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/cog_template_library.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// Who is alive in multiplayer. Every machine gives the other players' Things flag 0x100, and a respawn does not
// restore the health of a Thing that has it. So another player's health reads 0 from his first death to the end of
// the match, while his flags come back. Only the player on the script's own machine can be asked for his health.
// See "Is another player alive?" in docs/cog_templates.md.

namespace sed::tests
{
namespace
{

using namespace sed::assets;

constexpr std::uint32_t kDead = 0x200;
constexpr std::uint32_t kOtherPlayer = 0x100;

std::filesystem::path library()
{
    const auto found = findCogTemplateLibrary({ std::filesystem::path(__FILE__).parent_path() / ".." / ".." / ".." / ".." / "data" / "cog_templates",
        std::filesystem::current_path() / "data" / "cog_templates" });
    return found.value_or(std::filesystem::path{});
}

std::string read(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

/** The script's lines in lowercase, without comments and blanks. */
std::vector<std::string> plainLines(const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);)
    {
        line = line.substr(0, std::min(line.find('#'), line.find("//")));
        std::string plain;
        for (const unsigned char ch : line)
        {
            if (std::isspace(ch) == 0) plain += static_cast<char>(std::tolower(ch));
        }
        out.push_back(plain);
    }
    return out;
}

/** What the call that opens at `open` is asked about: the text up to its closing parenthesis. */
std::string argumentAt(const std::string& line, const std::size_t open)
{
    int depth = 0;
    for (std::size_t i = open; i < line.size(); ++i)
    {
        if (line[i] == '(') ++depth;
        if (line[i] == ')' && --depth == 0) return line.substr(open + 1, i - open - 1);
    }
    return line.substr(open + 1);
}

/** The part of the script that line `at` belongs to: from the label before it to the next one. */
std::string partAround(const std::vector<std::string>& lines, const std::size_t at)
{
    const auto isLabel = [](const std::string& line)
    {
        const std::size_t colon = line.find(':');
        return colon != std::string::npos && colon > 0
            && std::all_of(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(colon),
                [](const unsigned char ch) { return std::isalnum(ch) != 0 || ch == '_'; });
    };
    std::size_t first = at;
    while (first > 0 && !isLabel(lines[first])) --first;
    std::string part;
    for (std::size_t i = first; i < lines.size() && (i <= at || !isLabel(lines[i])); ++i) part += lines[i] + "\n";
    return part;
}

/** True when the script sets `who`, in any part, and never to anything but the player on this machine. */
bool isOnlyEverTheLocalPlayer(const std::string& script, const std::string& who)
{
    const std::string local = "getlocalplayerthing();";
    bool found = false;
    for (std::size_t at = script.find(who + "="); at != std::string::npos; at = script.find(who + "=", at + 1))
    {
        const unsigned char before = at > 0 ? static_cast<unsigned char>(script[at - 1]) : '\n';
        const std::size_t value = at + who.size() + 1;
        const bool otherName = std::isalnum(before) != 0 || before == '_';
        const bool comparison = value < script.size() && script[value] == '=';
        if (otherName || comparison) continue;
        if (script.compare(value, local.size(), local) != 0) return false;
        found = true;
    }
    return found;
}

/**
 * True when it is certain that `who` is the player on this machine, or no player at all: the same condition compares him
 * with the local player, or the same part of the script returns for anybody else, or the script never sets `who` to
 * anything but the local player. A look at another part proves nothing: `who` may be somebody else there.
 */
bool isLocalPlayerOrActor(const std::string& script, const std::string& part, const std::string& line, const std::string& who)
{
    const std::string local = "getlocalplayerthing()";
    const auto in = [](const std::string& text, const std::string& piece) { return text.find(piece) != std::string::npos; };
    return who == local || in(line, who + "==" + local) || in(line, who + "!=" + local)
        || in(part, "(" + who + "!=" + local + ")return;") || in(part, "(" + local + "!=" + who + ")return;")
        || in(part, "(getthingtype(" + who + ")!=2)return;")
        || isOnlyEverTheLocalPlayer(script, who)
        // The ride scripts keep the ride of the local player alone in this one.
        || who == "localrider";
}

/** The lines in which a script asks somebody else for his health, and how often it asks anybody. */
struct HealthQuestions
{
    std::size_t asked = 0;
    std::string wrong;
};

HealthQuestions healthQuestions(const std::string& text)
{
    const std::vector<std::string> lines = plainLines(text);
    std::string script = "\n";
    for (const std::string& line : lines) script += line + "\n";
    HealthQuestions result;
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        const std::string call = "getthinghealth(";
        for (std::size_t at = lines[i].find(call); at != std::string::npos; at = lines[i].find(call, at + 1))
        {
            ++result.asked;
            const std::string who = argumentAt(lines[i], at + call.size() - 1);
            if (!isLocalPlayerOrActor(script, partAround(lines, i), lines[i], who)) result.wrong += " " + std::to_string(i + 1) + " (" + who + ")";
        }
    }
    return result;
}

/** The search for such questions, on scripts small enough to judge by eye. */
void testTheSearchForHealthQuestions()
{
    const auto accepted = [](const std::string& code)
    {
        const HealthQuestions found = healthQuestions("symbols\nthing who=-1 local\nend\ncode\n" + code + "end\n");
        return found.asked == 1 && found.wrong.empty();
    };
    const std::string asks = "    if (GetThingHealth(who) <= 0) return;\n    return;\n";
    check(accepted("pulse:\n    if (GetThingHealth(GetLocalPlayerThing()) <= 0) return;\n    return;\n"),
        "COG templates: the local player himself may be asked for his health");
    check(accepted("pulse:\n    if ((who == GetLocalPlayerThing()) && (GetThingHealth(who) <= 0)) return;\n    return;\n"),
        "COG templates: a condition that compares him with the local player may ask");
    check(accepted("timer:\n    who = GetLocalPlayerThing();\n    return;\npulse:\n    who = GetLocalPlayerThing();\n" + asks),
        "COG templates: a script may look up the local player in several places");
    check(!accepted("pulse:\n    who = GetPlayerThing(3);\n" + asks),
        "COG templates: any other player may not be asked");
    check(!accepted("timer:\n    who = GetLocalPlayerThing();\n    return;\npulse:\n    who = GetPlayerThing(3);\n" + asks),
        "COG templates: the local player in another part of the script proves nothing");
    check(!accepted("pulse:\n    who = GetLocalPlayerThing();\n    if (GetSenderId() == 1) who = GetPlayerThing(3);\n" + asks),
        "COG templates: another player set behind a condition is found, too");
}

void testOnlyTheLocalPlayersHealthCounts()
{
    const std::filesystem::path lib = library();
    std::size_t asked = 0;
    for (const CogTemplateSet& set : cogTemplateCatalog())
    {
        if (set.modes.find("multiplayer") == std::string::npos) continue;
        for (const CogTemplateScript& file : set.scripts)
        {
            const HealthQuestions found = healthQuestions(read(lib / file.file));
            asked += found.asked;
            check(found.wrong.empty(),
                ("COG templates: " + file.file + " asks another player for his health, which stays 0 after his first death, in line" + found.wrong).c_str());
        }
    }
    check(asked > 20, "COG templates: the multiplayer scripts were searched for questions about health");
}

/**
 * The runtime has no other players, so the script gets their answers as arithmetic: player n is Thing n + 1, this
 * machine is the host of two, and everybody stands on the ground and is a player by type.
 */
std::string withTwoPlayers(std::string text)
{
    const std::vector<std::pair<std::string, std::string>> answers{
        { "GetPlayerThing(", "(1 + " },
        { "GetPlayerNum(", "(-1 + " },
        { "GetThingType(", "(10 + 0 * " },
        { "GetThingSignature(", "(100 + " },
        { "GetPhysicsFlags(", "(0x43 + 0 * " },
        { "GetFlexGameTime()", "GetLevelTime()" },
        { "GetMaxPlayers()", "2" },
        { "IsMulti()", "1" },
        { "IsServer()", "1" },
    };
    for (const auto& [question, answer] : answers)
    {
        for (std::size_t at = text.find(question); at != std::string::npos; at = text.find(question, at + answer.size()))
            text.replace(at, question.size(), answer);
    }
    return text;
}

/** A parked swoop with RED's scripts, on the host's machine: the host stands beside it, and so does a joiner. */
class HostWithSwoop
{
public:
    static constexpr std::int32_t kBike = 0;
    static constexpr std::int32_t kHost = 1;
    static constexpr std::int32_t kJoiner = 2;

    HostWithSwoop(const double hostHealth, const double joinerHealth, const std::uint32_t joinerFlags)
        : runtime_(world(hostHealth, joinerHealth, joinerFlags), CogPreflightTarget::jk)
    {
        const std::filesystem::path lib = library();
        fleet_ = add("swp_fleet.cog", withTwoPlayers(read(lib / "swp_fleet.cog")), {});
        const std::int32_t helper = add("helper.cog", "symbols\nmessage user0\nend\ncode\nuser0:\n  return;\nend\n", {});
        ride_ = add("swp_ride.cog", withTwoPlayers(read(lib / "swp_ride.cog")),
            { { "bike0", CogRuntimeValue::ofInt(kBike) }, { "fleet", CogRuntimeValue::ofInt(fleet_) },
                { "helper", CogRuntimeValue::ofInt(helper) } });
        runtime_.startup();
    }

    /** The player asks for the swoop, as his own machine does when he uses it. */
    void ask(const std::int32_t player)
    {
        constexpr std::int32_t kThingSender = 3;
        constexpr std::int32_t kRequest = 62001;
        runtime_.sendMessage(ride_, "trigger", kThingSender, player, 0, kRequest);
    }

    void wait(const double seconds) { runtime_.advance(seconds); }

    /** The Thing the swoop is ridden by, or -1. */
    [[nodiscard]] std::int32_t rider() const
    {
        const auto phase = runtime_.symbolValue(ride_, "phase0");
        const auto owner = runtime_.symbolValue(ride_, "owner0");
        return phase && owner && number(*phase) == 1 ? number(*owner) + 1 : -1;
    }

    /** What the fleet script answers when the ride script claims (user0) or shows (user2) this player's ride. */
    [[nodiscard]] bool fleetTakes(const std::string& message, const std::int32_t player)
    {
        constexpr std::int32_t kCogSender = 9;
        return runtime_.sendMessage(fleet_, message, kCogSender, ride_, 0, -1, { static_cast<float>(player - 1), 7.0f, 0.0f, 0.0f }) == 1.0f;
    }

private:
    static CogWorld world(const double hostHealth, const double joinerHealth, const std::uint32_t joinerFlags)
    {
        CogWorld world;
        world.things.resize(3);
        world.things[kHost].health = hostHealth;
        world.things[kJoiner].health = joinerHealth;
        world.things[kJoiner].flags = joinerFlags;
        world.player = kHost;
        return world;
    }

    static std::int32_t number(const CogRuntimeValue& value)
    {
        return value.type == CogRuntimeValue::Type::Flex ? static_cast<std::int32_t>(value.f) : value.i;
    }

    std::int32_t add(const std::string& name, const std::string& text, const std::vector<CogRuntimeBinding>& bindings)
    {
        std::string error;
        const std::int32_t index = runtime_.addCog(compileCog(name, text, CogPreflightTarget::jk), name, bindings, error);
        check(index >= 0, ("swoop on a host: " + name + " loads (" + error + ")").c_str());
        return index;
    }

    CogRuntime runtime_;
    std::int32_t fleet_{ -1 };
    std::int32_t ride_{ -1 };
};

void testRidingAgainAfterARespawn()
{
    HostWithSwoop fresh(100, 100, kOtherPlayer);
    fresh.ask(HostWithSwoop::kJoiner);
    check(fresh.rider() == HostWithSwoop::kJoiner, "swoop on a host: a joiner who asks gets the swoop");

    HostWithSwoop back(100, 0, kOtherPlayer);
    back.ask(HostWithSwoop::kJoiner);
    check(back.rider() == HostWithSwoop::kJoiner, "swoop on a host: a joiner who came back from the dead gets the swoop");
    back.wait(0.5);
    check(back.rider() == HostWithSwoop::kJoiner, "swoop on a host: and the host does not take him for a wreck while he rides");

    HostWithSwoop dead(100, 0, kOtherPlayer | kDead);
    dead.ask(HostWithSwoop::kJoiner);
    check(dead.rider() == -1, "swoop on a host: a dead joiner does not get the swoop");

    HostWithSwoop deadHost(0, 100, kOtherPlayer);
    deadHost.ask(HostWithSwoop::kHost);
    check(deadHost.rider() == -1, "swoop on a host: the host's own health still counts");
}

void testFleetClaimsNeedALivingPlayer()
{
    for (const std::string message : { "user0", "user2" })
    {
        check(HostWithSwoop(100, 0, kOtherPlayer).fleetTakes(message, HostWithSwoop::kJoiner),
            ("swoop fleet: " + message + " takes a joiner who came back from the dead").c_str());
        check(!HostWithSwoop(100, 0, kOtherPlayer | kDead).fleetTakes(message, HostWithSwoop::kJoiner),
            ("swoop fleet: " + message + " refuses a dead joiner").c_str());
        check(!HostWithSwoop(0, 100, kOtherPlayer).fleetTakes(message, HostWithSwoop::kHost),
            ("swoop fleet: " + message + " refuses the player on this machine when his health is gone").c_str());
        check(HostWithSwoop(100, 100, kOtherPlayer).fleetTakes(message, HostWithSwoop::kHost),
            ("swoop fleet: " + message + " takes the player on this machine").c_str());
    }
}

} // namespace

void runCogTemplateMultiplayerTests()
{
    testTheSearchForHealthQuestions();
    testOnlyTheLocalPlayersHealthCounts();
    testRidingAgainAfterARespawn();
    testFleetClaimsNeedALivingPlayer();
}

} // namespace sed::tests
