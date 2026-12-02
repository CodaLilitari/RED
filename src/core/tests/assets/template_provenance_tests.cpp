#include "sed/assets/template_provenance.hpp"

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "sed/values.hpp"

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if (!condition)
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

const sed::assets::TemplateFieldProvenance* findField(
    const std::vector<sed::assets::TemplateFieldProvenance>& fields,
    const std::string& name)
{
    for (const auto& f : fields)
    {
        if (f.name == name)
        {
            return &f;
        }
    }
    return nullptr;
}

void testFourLevelChainAndInstanceOverrides()
{
    std::istringstream tplStream(
        "_actor           none         type=actor collide=1 move=physics mass=80.0 maxvel=0.40 health=100.0\n"
        "_humanactor      _actor       size=0.065 movesize=0.065 maxvel=0.70 puppet=ky.pup\n"
        "reeyeesgun       _humanactor  model3d=ry.3do weapon=+bryarbolt health=60.0 aiclass=rydefault.ai\n"
        "reeyeesbhgun     reeyeesgun   weapon=+thermaldet health=90.0 thingflags=0x404\n");

    const sed::assets::Templates templates = sed::assets::loadTemplates(tplStream);

    sed::Thing bossInstance{};
    bossInstance.templateName = "reeyeesbhgun";
    bossInstance.values.push_back(sed::deserializeTplValue("health", "250"));
    bossInstance.values.push_back(sed::deserializeTplValue("cog", "boss_ry.cog"));

    const auto report = sed::assets::resolveTemplateProvenance(templates, "reeyeesbhgun", &bossInstance);

    const std::vector<std::string> expectedChain{
        "_actor", "_humanactor", "reeyeesgun", "reeyeesbhgun"
    };
    check(report.chain == expectedChain, "ordered root-to-leaf chain matches _actor -> _humanactor -> reeyeesgun -> reeyeesbhgun");
    check(!report.missingParent.has_value(), "no missingParent on complete hierarchy");
    check(!report.hasCycle, "no cycle on valid hierarchy");

    // Verify fields are lexicographically sorted by name
    bool sorted = true;
    for (std::size_t i = 1; i < report.fields.size(); ++i)
    {
        if (report.fields[i - 1].name > report.fields[i].name)
        {
            sorted = false;
        }
    }
    check(sorted && report.fields.size() >= 10, "fields are lexicographically sorted");

    // Root-defined field never overridden: collide=1 from _actor
    const auto* collide = findField(report.fields, "collide");
    check(collide != nullptr && collide->effectiveValue == "1"
        && collide->definingSource == "_actor" && !collide->overriddenFrom.has_value(),
        "collide inherited from root _actor with no override");

    // Mid-chain override: maxvel overridden in _humanactor (0.40 -> 0.70)
    const auto* maxvel = findField(report.fields, "maxvel");
    check(maxvel != nullptr && maxvel->definingSource == "_humanactor"
        && maxvel->overriddenFrom.has_value()
        && std::stod(maxvel->effectiveValue) == 0.70
        && std::stod(*maxvel->overriddenFrom) == 0.40,
        "maxvel records _humanactor override from _actor's 0.40");

    // Leaf template override: weapon overridden in reeyeesbhgun (+bryarbolt -> +thermaldet)
    const auto* weapon = findField(report.fields, "weapon");
    check(weapon != nullptr && weapon->effectiveValue == "+thermaldet"
        && weapon->definingSource == "reeyeesbhgun"
        && weapon->overriddenFrom == std::optional<std::string>{ "+bryarbolt" },
        "weapon records reeyeesbhgun override from reeyeesgun's +bryarbolt");

    // Placed Thing instance override: health overridden on instance (90 -> 250)
    const auto* health = findField(report.fields, "health");
    check(health != nullptr && std::stod(health->effectiveValue) == 250.0
        && health->definingSource == "instance"
        && health->overriddenFrom.has_value() && std::stod(*health->overriddenFrom) == 90.0,
        "health records placed Thing 'instance' override from reeyeesbhgun's 90.0");

    // Placed Thing novel parameter: cog=boss_ry.cog
    const auto* cog = findField(report.fields, "cog");
    check(cog != nullptr && cog->effectiveValue == "boss_ry.cog"
        && cog->definingSource == "instance" && !cog->overriddenFrom.has_value(),
        "cog defined directly on placed Thing instance");

    check(report.instanceOverrides.size() == 2
        && report.instanceOverrides[0].name == "cog"
        && report.instanceOverrides[1].name == "health"
        && report.instanceOverrides[1].overriddenFrom.has_value(),
        "instanceOverrides lists sorted explicit Thing overrides with overriddenFrom metadata");
}

void testCycleAndMissingParentSafety()
{
    sed::assets::Templates cyclicTemplates;
    {
        sed::ThingTemplate a{};
        a.name = "alpha_tpl";
        a.parent = "beta_tpl";
        a.values.push_back(sed::deserializeTplValue("mass", "50"));
        cyclicTemplates.addOrUpdate(a);

        sed::ThingTemplate b{};
        b.name = "beta_tpl";
        b.parent = "alpha_tpl"; // 2-node cycle!
        b.values.push_back(sed::deserializeTplValue("mass", "25"));
        b.values.push_back(sed::deserializeTplValue("size", "0.1"));
        cyclicTemplates.addOrUpdate(b);
    }

    const auto cycleReport = sed::assets::resolveTemplateProvenance(cyclicTemplates, "alpha_tpl");
    check(cycleReport.hasCycle, "2-node inheritance cycle detected cleanly without infinite loop");
    check(!cycleReport.missingParent.has_value(), "cyclic templates do not report missingParent");
    check(cycleReport.chain.size() == 2
        && cycleReport.chain[0] == "beta_tpl" && cycleReport.chain[1] == "alpha_tpl",
        "broken cycle still preserves unique visited chain");
    const auto* mass = findField(cycleReport.fields, "mass");
    check(mass != nullptr && std::stod(mass->effectiveValue) == 50.0
        && mass->definingSource == "alpha_tpl",
        "child template value wins over cyclic ancestor");

    // Self-cycle check
    sed::assets::Templates selfCycle;
    {
        sed::ThingTemplate s{};
        s.name = "ouroboros";
        s.parent = "ouroboros";
        s.values.push_back(sed::deserializeTplValue("collide", "3"));
        selfCycle.addOrUpdate(s);
    }
    const auto selfReport = sed::assets::resolveTemplateProvenance(selfCycle, "ouroboros");
    check(selfReport.hasCycle && selfReport.chain == std::vector<std::string>{ "ouroboros" },
        "self-parenting template detected and terminated in 1 hop");

    // Missing parent check
    sed::assets::Templates brokenParent;
    {
        sed::ThingTemplate child{};
        child.name = "custom_guard";
        child.parent = "_missing_base";
        child.values.push_back(sed::deserializeTplValue("health", "120"));
        brokenParent.addOrUpdate(child);
    }
    const auto missingReport = sed::assets::resolveTemplateProvenance(brokenParent, "custom_guard");
    check(!missingReport.hasCycle
        && missingReport.missingParent == std::optional<std::string>{ "_missing_base" }
        && missingReport.chain == std::vector<std::string>{ "custom_guard" },
        "missing ancestor reported in missingParent while retaining resolvable leaf fields");
}

} // namespace

int main()
{
    testFourLevelChainAndInstanceOverrides();
    testCycleAndMissingParentSafety();
    std::cout << "template_provenance tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
