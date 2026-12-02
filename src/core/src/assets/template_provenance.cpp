#include "sed/assets/template_provenance.hpp"

#include <algorithm>
#include <map>
#include <unordered_set>
#include <utility>

#include "sed/text.hpp"
#include "sed/values.hpp"

namespace sed::assets
{

namespace
{

bool isRootParentSentinel(const std::string_view name) noexcept
{
    const std::string_view trimmed = text::trimView(name);
    return trimmed.empty() || text::iequalsAscii(trimmed, "none");
}

const ThingTemplate* lookupTemplate(
    const Templates& baseTemplates,
    const std::span<const ThingTemplate> levelTemplates,
    const std::string_view name) noexcept
{
    const std::string_view key = text::trimView(name);
    if (key.empty())
    {
        return nullptr;
    }
    // Level-local templates override base templates of the same name; last definition wins.
    for (auto it = levelTemplates.rbegin(); it != levelTemplates.rend(); ++it)
    {
        if (text::iequalsAscii(text::trimView(it->name), key))
        {
            return &(*it);
        }
    }
    return baseTemplates.find(key);
}

struct CollapsedParam
{
    std::string lowerKey{};
    std::string valueText{};
};

// Within one template or Thing row, Sith Engine parses parameters left-to-right
// so the final occurrence of a scalar parameter in that row is effective.
std::vector<CollapsedParam> collapseRowValues(const std::span<const TplValue> values)
{
    std::vector<CollapsedParam> ordered;
    std::map<std::string, std::size_t> indexByKey;
    for (const TplValue& val : values)
    {
        const std::string_view rawName = text::trimView(val.name);
        if (rawName.empty())
        {
            continue;
        }
        const std::string key = text::lowerAscii(rawName);
        const std::string formatted = serializeTplValue(val);
        const auto it = indexByKey.find(key);
        if (it != indexByKey.end())
        {
            ordered[it->second].valueText = formatted;
        }
        else
        {
            indexByKey.emplace(key, ordered.size());
            ordered.push_back(CollapsedParam{ key, formatted });
        }
    }
    return ordered;
}

TemplateProvenanceReport resolveImpl(
    const Templates& baseTemplates,
    const std::span<const ThingTemplate> levelTemplates,
    const std::string_view requestedTemplateName,
    const Thing* const instance)
{
    TemplateProvenanceReport report{};

    std::string_view startName = text::trimView(requestedTemplateName);
    if (startName.empty() && instance != nullptr)
    {
        startName = text::trimView(instance->templateName);
    }

    std::vector<const ThingTemplate*> leafToRoot;
    std::unordered_set<std::string> visited;

    std::string_view current = startName;
    while (!isRootParentSentinel(current))
    {
        const std::string normRequested = text::lowerAscii(text::trimView(current));
        if (visited.contains(normRequested))
        {
            report.hasCycle = true;
            break;
        }

        const ThingTemplate* tpl = lookupTemplate(baseTemplates, levelTemplates, current);
        if (tpl == nullptr)
        {
            report.missingParent = std::string(text::trimView(current));
            break;
        }

        const std::string normActual = text::lowerAscii(text::trimView(tpl->name));
        if (!visited.insert(normActual).second)
        {
            report.hasCycle = true;
            break;
        }
        visited.insert(normRequested);

        leafToRoot.push_back(tpl);

        const std::string_view parent = text::trimView(tpl->parent);
        if (isRootParentSentinel(parent))
        {
            break;
        }
        if (visited.contains(text::lowerAscii(parent)))
        {
            report.hasCycle = true;
            break;
        }
        current = parent;
    }

    // Reverse into root-to-leaf inheritance order.
    std::reverse(leafToRoot.begin(), leafToRoot.end());
    report.chain.reserve(leafToRoot.size());

    std::map<std::string, TemplateFieldProvenance> mergedFields;
    for (const ThingTemplate* tpl : leafToRoot)
    {
        report.chain.push_back(tpl->name);
        const std::vector<CollapsedParam> params = collapseRowValues(tpl->values);
        for (const CollapsedParam& p : params)
        {
            const auto it = mergedFields.find(p.lowerKey);
            if (it == mergedFields.end())
            {
                mergedFields.emplace(
                    p.lowerKey,
                    TemplateFieldProvenance{
                        p.lowerKey,
                        p.valueText,
                        tpl->name,
                        std::nullopt
                    });
            }
            else
            {
                it->second.overriddenFrom = it->second.effectiveValue;
                it->second.effectiveValue = p.valueText;
                it->second.definingSource = tpl->name;
            }
        }
    }

    if (instance != nullptr)
    {
        const std::vector<CollapsedParam> instParams = collapseRowValues(instance->values);
        report.instanceOverrides.reserve(instParams.size());
        for (const CollapsedParam& p : instParams)
        {
            std::optional<std::string> prevValue;
            const auto it = mergedFields.find(p.lowerKey);
            if (it != mergedFields.end())
            {
                prevValue = it->second.effectiveValue;
                it->second.overriddenFrom = prevValue;
                it->second.effectiveValue = p.valueText;
                it->second.definingSource = "instance";
            }
            else
            {
                mergedFields.emplace(
                    p.lowerKey,
                    TemplateFieldProvenance{
                        p.lowerKey,
                        p.valueText,
                        "instance",
                        std::nullopt
                    });
            }

            report.instanceOverrides.push_back(TemplateFieldProvenance{
                p.lowerKey,
                p.valueText,
                "instance",
                prevValue
            });
        }

        std::sort(report.instanceOverrides.begin(), report.instanceOverrides.end(),
            [](const TemplateFieldProvenance& a, const TemplateFieldProvenance& b) noexcept
            {
                return a.name < b.name;
            });
    }

    report.fields.reserve(mergedFields.size());
    for (auto& [key, field] : mergedFields)
    {
        (void)key;
        report.fields.push_back(std::move(field));
    }

    return report;
}

} // namespace

TemplateProvenanceReport resolveTemplateProvenance(
    const Templates& templates,
    const std::string_view templateName,
    const Thing* const instance)
{
    return resolveImpl(templates, {}, templateName, instance);
}

TemplateProvenanceReport resolveTemplateProvenance(
    const Templates& baseTemplates,
    const std::span<const ThingTemplate> levelTemplates,
    const std::string_view templateName,
    const Thing* const instance)
{
    return resolveImpl(baseTemplates, levelTemplates, templateName, instance);
}

} // namespace sed::assets
