#include "test_common.hpp"

#include "render/mesh/render_lighting_utils.hpp"
#include "ui/cog/cog_gui_wiring_utils.hpp"
#include "ui/cog/cog_script_language_utils.hpp"

namespace sed::app_tests
{

void runGuiWiringUtilsTests()
{
    using namespace sed::ui::cog;

    // Completion correction: non-working statements are recognised, and
    // the built completion list no longer presents them.
    check(cogCompletionWordIsNonWorkingStatement("break"),
        "break is a non-working statement for completion");
    check(cogCompletionWordIsNonWorkingStatement("Continue"),
        "continue matching folds case");
    check(cogCompletionWordIsNonWorkingStatement("switch"),
        "switch is a non-working statement for completion");
    check(!cogCompletionWordIsNonWorkingStatement("while"),
        "while stays a working statement");
    const QStringList completion = buildCogScriptCompletionWords(
        QStringLiteral("symbols\nend\ncode\n"), QStringList{});
    check(!completion.contains(QStringLiteral("break")),
        "completion omits break");
    check(!completion.contains(QStringLiteral("continue")),
        "completion omits continue");
    check(!completion.contains(QStringLiteral("switch")),
        "completion omits switch");
    check(completion.contains(QStringLiteral("while")),
        "completion keeps while");
    check(cogScriptKeywordWords().contains(QStringLiteral("break")),
        "keyword list keeps break for highlighting/diagnostics");

    const auto wordsFor = [](const ProjectType project)
    {
        return buildCogScriptCompletionWords(QString{}, cogScriptProjectMessageWords(project), project);
    };
    const auto indyNames = wordsFor(ProjectType::IJIM);
    const auto droidNames = wordsFor(ProjectType::DroidWorks);
    const auto jkNames = wordsFor(ProjectType::JKDF2);
    check(indyNames.contains(QStringLiteral("statechange")) && indyNames.contains(QStringLiteral("healthdisplayoff"))
            && !indyNames.contains(QStringLiteral("dwenableescape")) && !indyNames.contains(QStringLiteral("laserhit")),
        "Indy completions use only the measured game vocabulary");
    check(droidNames.contains(QStringLiteral("laserhit")) && droidNames.contains(QStringLiteral("dwenableescape"))
            && !droidNames.contains(QStringLiteral("statechange")) && !droidNames.contains(QStringLiteral("healthdisplayoff")),
        "DroidWorks completions use only the measured game vocabulary");
    check(!jkNames.contains(QStringLiteral("dwenableescape")) && !jkNames.contains(QStringLiteral("healthdisplayoff")),
        "new profiles do not alter classic completions");

    // Positional fallback: a missing schema never yields typed rows.
    level::CogBindingDescription missing{};
    missing.scriptName = "gone.cog";
    missing.scriptStatus = level::CogScriptStatus::missing;
    check(placedCogRowMode(missing) == PlacedCogRowMode::positionalFallback,
        "missing schema stays positional");
    check(placedCogFallbackNote(missing).find(
              "editing values positionally without guessed types") == 0,
        "fallback note carries the exact positional label");

    // Typed rows require a complete schema with an exact count.
    level::CogBindingDescription typed{};
    typed.scriptName = "door.cog";
    typed.scriptStatus = level::CogScriptStatus::complete;
    typed.schemaComplete = true;
    typed.parameterCountMatches = true;
    check(placedCogRowMode(typed) == PlacedCogRowMode::typed,
        "complete exact schema yields typed rows");
    check(placedCogFallbackNote(typed).empty(),
        "typed mode has no fallback note");

    // Preflight lines always lead with the not-a-compiler qualifier, and
    // IJIM carries its measured retail identity.
    const assets::CogPreflightResult ijim = assets::runCogPreflight(
        "x.cog", "symbols\nend\ncode\n", assets::CogPreflightTarget::ijim, {});
    const std::vector<std::string> ijimLines = formatCogPreflightLines(ijim);
    check(!ijimLines.empty()
            && ijimLines.front().find("not-a-compiler") != std::string::npos,
        "preflight lines carry the not-a-compiler qualifier");
    bool sawHash = false;
    for (const std::string& line : ijimLines)
        sawHash = sawHash || line.find("3fbaf8cd401b4af8") != std::string::npos;
    check(sawHash && ijim.measured, "IJIM preflight identifies the actual measured executable");
    const auto droid = cogPreflightTargetForProject(ProjectType::DroidWorks);
    check(assets::cogPreflightTargetName(droid) == "droidworks", "DroidWorks has a dedicated target");
    const auto shared = formatCogCompileLines(assets::compileCog("droid.cog",
        "symbols\nmessage used\nend\ncode\nused: DWEnableEscape(); return;\nend\n", droid));
    check(!shared.empty() && shared.front().find("DroidWorks") != std::string::npos
            && shared.front().find("shared grammar") != std::string::npos,
        "DroidWorks review explains what was checked");

    const assets::CogCompileResult broken = assets::compileCog("x.cog",
        "symbols\nmessage startup\nend\ncode\nstartup:\n  Sleep(1)\n  return;\nend\n", assets::CogPreflightTarget::jk);
    const std::vector<std::string> brokenLines = formatCogCompileLines(broken);
    check(!brokenLines.empty() && brokenLines.front().find("refuses to load") != std::string::npos
            && brokenLines.size() >= 2 && brokenLines[1].rfind("line 7: error: Syntax error", 0) == 0,
        "compile lines lead with the engine's verdict, then each finding with its line");
    const assets::CogCompileResult clean = assets::compileCog("x.cog",
        "symbols\nmessage startup\nend\ncode\nstartup:\n  Sleep(1);\n  return;\nend\n", assets::CogPreflightTarget::jk);
    const std::vector<std::string> cleanLines = formatCogCompileLines(clean, true);
    bool sawCode = false;
    for (const std::string& line : cleanLines) sawCode = sawCode || line.find("callfunc") != std::string::npos;
    check(cleanLines.front() == "Compiler: JK loads this script; 0 errors, 0 warnings." && sawCode,
        "a clean compile says so and lists its code on request");
    check(cogPreflightTargetForProject(ProjectType::IJIM)
            == assets::CogPreflightTarget::ijim,
        "IJIM projects map to the measured Indy registry");
    check(cogPreflightTargetForProject(ProjectType::MOTS)
            == assets::CogPreflightTarget::mots,
        "MotS projects map to the mots registry");

    // Refusals display the stable code first.
    check(formatCogMutationRefusal({ "invalidCogTarget", "bad target" })
            == "invalidCogTarget: bad target",
        "refusal text leads with the stable code");

    // F-03(a): white and RGB channels stay independent; absent RGB
    // inherits white, explicit zero stays zero.
    SedLight inherit{};
    inherit.intensity = 4.0;
    inherit.color = ColorF{ 1.0f, 0.5f, 0.0f, 1.0f };
    const render::SourceLightChannels inherited =
        render::sourceLightChannels(inherit);
    check(!inherited.rgbExplicit && inherited.white == 4.0f
            && inherited.rgb.r == 4.0f && inherited.rgb.g == 2.0f,
        "absent RGB inherits the white intensity");
    SedLight explicitZero = inherit;
    explicitZero.rgbIntensity = 0.0;
    const render::SourceLightChannels zeroed =
        render::sourceLightChannels(explicitZero);
    check(zeroed.rgbExplicit && zeroed.rgb.r == 0.0f && zeroed.white == 4.0f,
        "explicit zero RGB stays zero while white is unchanged");
}

} // namespace sed::app_tests
