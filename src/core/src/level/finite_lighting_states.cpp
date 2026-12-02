#include "sed/level/finite_lighting_states.hpp"

#include "sed/assets/jkl.hpp"
#include "sed/level/lighting_layers.hpp"
#include "sed/text.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

std::string flexLit(const double v)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(5) << v;
    std::string s = oss.str();
    // Trim redundant trailing zeros while keeping at least one digit after '.'
    if ( const auto dot = s.find('.'); dot != std::string::npos )
    {
        while ( s.size() > dot + 2u && s.back() == '0' )
        {
            s.pop_back();
        }
    }
    if ( s == "-0.0" )
    {
        s = "0.0";
    }
    return s;
}

CogValue makeTypedCogValue(const std::string& name, const CogType ctype, const ValueType vtype, const std::int32_t iv, const double fv = 0.0)
{
    CogValue cv{};
    cv.name = name;
    cv.cogType = ctype;
    cv.type = vtype;
    cv.intValue = iv;
    cv.floatValue = fv;
    if ( vtype == ValueType::floating )
    {
        cv.stringValue = flexLit(fv);
    }
    else
    {
        cv.stringValue = std::to_string(iv);
    }
    return cv;
}

std::vector<std::string> normalizeTopologyWitnessLines(const std::vector<std::string>& rawLines)
{
    std::vector<std::string> out{};
    out.reserve(rawLines.size());
    std::string section{};
    bool inWorldSurfaces = false;
    std::int32_t remainingSurfaces = 0;

    for ( const std::string& line : rawLines )
    {
        const std::string_view trimmed = sed::text::trimView(line);
        if ( sed::text::istartsWithAscii(trimmed, "section:") )
        {
            section = sed::text::upperAscii(sed::text::trimView(trimmed.substr(8)));
            inWorldSurfaces = false;
            out.push_back(line);
            continue;
        }
        const auto words = sed::text::splitWords(trimmed);
        if ( section == "GEORESOURCE" && words.size() >= 3
            && sed::text::iequalsAscii(words[0], "WORLD")
            && sed::text::iequalsAscii(words[1], "SURFACES") )
        {
            inWorldSurfaces = true;
            remainingSurfaces = sed::text::parseInt<std::int32_t>(words[2]).value_or(0);
            out.push_back(line);
            continue;
        }
        if ( inWorldSurfaces && remainingSurfaces > 0 && !words.empty() )
        {
            // Surface row prefix in SerializedBakeCapture:
            // idx: nMat surfFlags faceFlags geo light tex nAdj extraLight nVerts v,tv...
            // Blank out token[8] (`extraLight`) so intentional SetSurfaceLight state changes pass topology check!
            if ( words.size() >= 10 && words[0].ends_with(':') )
            {
                std::ostringstream rebuilt;
                for ( std::size_t wi = 0; wi < words.size(); ++wi )
                {
                    if ( wi > 0 ) rebuilt << ' ';
                    if ( wi == 8u ) rebuilt << "<EL>";
                    else rebuilt << words[wi];
                }
                out.push_back(rebuilt.str());
                --remainingSurfaces;
                continue;
            }
        }
        if ( section == "SECTORS" && words.size() >= 2 )
        {
            // Normalize sector lighting fields (`AMBIENT LIGHT`, `EXTRA LIGHT`, `TINT`, `COLORMAP`)
            if ( (sed::text::iequalsAscii(words[0], "AMBIENT") && sed::text::iequalsAscii(words[1], "LIGHT"))
                || (sed::text::iequalsAscii(words[0], "EXTRA") && sed::text::iequalsAscii(words[1], "LIGHT")) )
            {
                out.push_back(sed::text::upperAscii(words[0]) + " LIGHT <L>");
                continue;
            }
            if ( sed::text::iequalsAscii(words[0], "TINT") )
            {
                out.push_back("TINT <T>");
                continue;
            }
        }
        out.push_back(line);
    }
    return out;
}

bool levelsMatchTopology(const Level& a, const Level& b, std::string& detail)
{
    if ( a.kind != b.kind )
    {
        detail = "ProjectType differs between lighting states.";
        return false;
    }
    if ( a.sectors.size() != b.sectors.size() )
    {
        detail = "Sector count differs (" + std::to_string(a.sectors.size())
            + " vs " + std::to_string(b.sectors.size()) + ").";
        return false;
    }
    for ( std::size_t s = 0; s < a.sectors.size(); ++s )
    {
        const Sector& sa = a.sectors[s];
        const Sector& sb = b.sectors[s];
        if ( sa.vertices.size() != sb.vertices.size() || sa.surfaces.size() != sb.surfaces.size() )
        {
            detail = "Sector " + std::to_string(s) + " vertex or surface count differs.";
            return false;
        }
        for ( std::size_t v = 0; v < sa.vertices.size(); ++v )
        {
            if ( std::abs(sa.vertices[v].x - sb.vertices[v].x) > 1e-6
                || std::abs(sa.vertices[v].y - sb.vertices[v].y) > 1e-6
                || std::abs(sa.vertices[v].z - sb.vertices[v].z) > 1e-6 )
            {
                detail = "Sector " + std::to_string(s) + " vertex " + std::to_string(v) + " position differs.";
                return false;
            }
        }
        for ( std::size_t f = 0; f < sa.surfaces.size(); ++f )
        {
            const Surface& fa = sa.surfaces[f];
            const Surface& fb = sb.surfaces[f];
            if ( fa.vertices != fb.vertices
                || fa.texVertices.size() != fb.texVertices.size()
                || fa.geo != fb.geo
                || fa.light != fb.light
                || fa.adjoin.has_value() != fb.adjoin.has_value() )
            {
                detail = "Sector " + std::to_string(s) + " surface " + std::to_string(f) + " topology/mode differs.";
                return false;
            }
            if ( fa.adjoin.has_value()
                && (fa.adjoin->sector != fb.adjoin->sector || fa.adjoin->surface != fb.adjoin->surface) )
            {
                detail = "Sector " + std::to_string(s) + " surface " + std::to_string(f) + " adjoin mirror differs.";
                return false;
            }
        }
    }

    if ( a.kind == ProjectType::MOTS )
    {
        try
        {
            const auto builtA = assets::buildJklExport(a);
            const auto builtB = assets::buildJklExport(b);
            SerializedBakeCapture capA{}, capB{};
            const auto repA = evaluateDynamicVertexColorsSerialized(builtA.text, true, &capA);
            const auto repB = evaluateDynamicVertexColorsSerialized(builtB.text, true, &capB);
            if ( repA.status == "assessed" && repB.status == "assessed" )
            {
                if ( normalizeTopologyWitnessLines(capA.identityLines) != normalizeTopologyWitnessLines(capB.identityLines) )
                {
                    detail = "SerializedBakeCapture::identityLines witness differs outside lighting fields.";
                    return false;
                }
            }
        }
        catch ( const std::exception& ex )
        {
            detail = std::string("Failed JKL topology verification: ") + ex.what();
            return false;
        }
    }
    return true;
}

float effectiveSectorScalarLight(const Sector& sec) noexcept
{
    return std::clamp(sec.extraLight.intensity(), 0.0f, 1.0f);
}

bool sectorUsesAmbientFallback(const std::span<const NamedLightingState> states, const std::size_t sIdx) noexcept
{
    // If `extraLight` is identical across states while `ambient` differs, drive SetSectorLight from `ambient` delta
    // (or `ambient + extraLight`) so authors who adjust `sector.ambient` between states still get smooth transitions!
    const float e0 = states[0].level->sectors[sIdx].extraLight.intensity();
    bool extraDiff = false;
    bool ambDiff = false;
    const float a0 = states[0].level->sectors[sIdx].ambient.intensity();
    for ( std::size_t i = 1; i < states.size(); ++i )
    {
        if ( std::abs(states[i].level->sectors[sIdx].extraLight.intensity() - e0) > 1e-4f ) extraDiff = true;
        if ( std::abs(states[i].level->sectors[sIdx].ambient.intensity() - a0) > 1e-4f ) ambDiff = true;
    }
    return !extraDiff && ambDiff;
}

} // namespace

DynamicRgbPrepResult levelPrepareSurfacesForDynamicRgb(
    Level& level,
    const std::span<const SurfaceRef> surfaces,
    const float greenDelta)
{
    DynamicRgbPrepResult res{};
    if ( level.kind != ProjectType::MOTS )
    {
        res.errorCode = "unsupportedProjectType";
        res.error = "Dynamic 4N RGB vertex-color preparation applies only to Mysteries of the Sith (ProjectType::MOTS).";
        return res;
    }
    if ( !std::isfinite(greenDelta) || !(greenDelta > 0.0f) || greenDelta >= (1.0f / 64.0f) )
    {
        res.errorCode = "invalidGreenDelta";
        res.error = "greenDelta must be finite, > 0, and < 1/64.";
        return res;
    }

    // Deduplicate valid selected SurfaceRefs in deterministic order.
    std::set<std::pair<std::int32_t, std::int32_t>> uniqueRefs{};
    for ( const SurfaceRef ref : surfaces )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
        {
            res.errorCode = "surfaceOutOfRange";
            res.error = "SurfaceRef sector " + std::to_string(ref.sector) + " is out of range.";
            return res;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sec.surfaces.size() )
        {
            res.errorCode = "surfaceOutOfRange";
            res.error = "SurfaceRef (" + std::to_string(ref.sector) + ", " + std::to_string(ref.surface) + ") is out of range.";
            return res;
        }
        uniqueRefs.emplace(ref.sector, ref.surface);
    }
    res.selectedCount = uniqueRefs.size();

    const DynamicVertexColorReport initial = evaluateDynamicVertexColors(level);
    if ( initial.status != "assessed" )
    {
        res.errorCode = "readinessUnavailable";
        res.error = initial.detail;
        return res;
    }

    // Map (sector, surface) -> global row index in initial report.
    std::map<std::pair<std::int32_t, std::int32_t>, std::size_t> rowMap{};
    for ( std::size_t i = 0; i < initial.surfaces.size(); ++i )
    {
        rowMap.emplace(
            std::make_pair(initial.surfaces[i].sectorIndex, initial.surfaces[i].surfaceIndex),
            i);
    }

    // Candidate small green offsets (< 1/255 = 0.0039215f) starting with caller's `greenDelta`
    // and escalating slightly if JKL's 4-significant-digit formatting rounds the smallest delta away.
    const std::array<float, 5> stepMagnitudes{
        greenDelta,
        std::max(greenDelta, 0.0003f),
        std::max(greenDelta, 0.0006f),
        std::max(greenDelta, 0.0012f),
        std::max(greenDelta, 0.0025f),
    };

    struct PendingFace
    {
        SurfaceRef ref{};
        ColorF origCorner0{};
    };
    std::vector<PendingFace> toPrepare{};

    for ( const auto& [secIdx, surfIdx] : uniqueRefs )
    {
        Surface& surf = level.sectors[static_cast<std::size_t>(secIdx)].surfaces[static_cast<std::size_t>(surfIdx)];
        if ( surf.geo == 0 || surf.light == 0 || surf.texVertices.size() < 3u || surf.texVertices.size() > 24u )
        {
            ++res.skippedModeCount;
            continue;
        }
        const auto it = rowMap.find({ secIdx, surfIdx });
        if ( it == rowMap.end() )
        {
            continue;
        }
        const SurfaceVertexColorReadiness& row = initial.surfaces[it->second];
        if ( row.readiness == VertexColorReadiness::Ready )
        {
            ++res.alreadyReadyCount;
            continue;
        }
        if ( row.readiness == VertexColorReadiness::NotReady )
        {
            toPrepare.push_back({ SurfaceRef{ secIdx, surfIdx }, surf.texVertices[0].color });
        }
    }

    if ( toPrepare.empty() )
    {
        res.finalReport = initial;
        res.ok = true;
        return res;
    }

    for ( const float mag : stepMagnitudes )
    {
        for ( const PendingFace& pf : toPrepare )
        {
            Surface& surf = level.sectors[static_cast<std::size_t>(pf.ref.sector)].surfaces[static_cast<std::size_t>(pf.ref.surface)];
            const ColorF base = pf.origCorner0;
            // Choose sign so G_0 stays inside [0, 1] and separates from W_0 (`base.a`).
            float signedDelta = (base.g + mag <= 1.0f) ? mag : -mag;
            if ( std::abs((base.g + signedDelta) - base.a) < 1e-6f )
            {
                signedDelta = (base.g - mag >= 0.0f) ? -mag : (mag * 2.0f);
            }
            ColorF updated = base;
            updated.g = std::clamp(base.g + signedDelta, 0.0f, 1.0f);
            surf.texVertices[0].color = updated;
            (void)levelSetLightingAdjustment(
                level,
                pf.ref,
                0,
                ColorF{ 0.0f, updated.g - base.g, 0.0f, 0.0f },
                false);
        }

        res.finalReport = evaluateDynamicVertexColors(level);
        if ( res.finalReport.status != "assessed" )
        {
            res.errorCode = "readinessUnavailable";
            res.error = res.finalReport.detail;
            return res;
        }

        bool allReady = true;
        for ( const PendingFace& pf : toPrepare )
        {
            const auto it = rowMap.find({ pf.ref.sector, pf.ref.surface });
            if ( it != rowMap.end()
                && res.finalReport.surfaces[it->second].readiness != VertexColorReadiness::Ready )
            {
                allReady = false;
                break;
            }
        }
        if ( allReady )
        {
            res.preparedCount = toPrepare.size();
            res.ok = true;
            return res;
        }
    }

    res.errorCode = "prepDidNotReachReady";
    res.error = "Selected surface(s) remained NotReady/Unknown after sub-LSB green offset attempts.";
    return res;
}

namespace
{

enum class TargetKind : std::uint8_t
{
    SectorLight = 0,
    SurfaceLight = 1,
    WallCel = 2,
    VertexRgb = 3,
    VertexScalar = 4,
};

struct StateChannelTarget
{
    TargetKind kind{ TargetKind::SectorLight };
    std::int32_t objectIndex{ -1 }; // sector index OR global surface index
    std::int32_t cornerIndex{ 0 };
    std::vector<float> scalarStates{};
    std::vector<std::int32_t> celStates{};
    std::vector<std::array<float, 3>> rgbStates{};
};

struct WorkerChunkSpec
{
    std::vector<std::int32_t> sectors{};
    std::vector<std::int32_t> surfaces{};
    std::vector<StateChannelTarget> targets{};
};

std::string buildWeightedLinearExpr(const std::vector<float>& vals)
{
    std::ostringstream oss;
    for ( std::size_t s = 0; s < vals.size(); ++s )
    {
        if ( s > 0 )
        {
            oss << " + ";
        }
        oss << flexLit(vals[s]) << " * w" << s;
    }
    return oss.str();
}

std::string buildWeightedChannelExpr(const std::vector<std::array<float, 3>>& vals, const std::size_t ch)
{
    std::ostringstream oss;
    for ( std::size_t s = 0; s < vals.size(); ++s )
    {
        if ( s > 0 )
        {
            oss << " + ";
        }
        oss << flexLit(vals[s][ch]) << " * w" << s;
    }
    return oss.str();
}

GeneratedLightingCog buildWorkerOrStandaloneCog(
    const std::string& fileName,
    const bool isStandaloneMaster,
    const std::size_t stateCount,
    const WorkerChunkSpec& chunk,
    const FiniteLightingCompileOptions& options,
    const std::int32_t globalTriggerSurf,
    const assets::CogPreflightTarget target)
{
    GeneratedLightingCog outCog{};
    outCog.fileName = fileName;
    outCog.isMaster = isStandaloneMaster;

    std::unordered_map<std::int32_t, std::string> secSym{};
    std::unordered_map<std::int32_t, std::string> surfSym{};

    std::ostringstream src;
    src << "# " << fileName << "\n";
    src << "# Generated by RED finite_lighting_states compiler.\n\n";
    src << "symbols\n";
    src << "message startup\n";
    src << "message pulse\n";
    src << "message user0\n";
    if ( isStandaloneMaster && globalTriggerSurf >= 0 )
    {
        src << "message activated\n";
    }
    if ( isStandaloneMaster && options.triggerSector.has_value() )
    {
        src << "message entered\n";
    }

    outCog.placedCog.name = fileName;

    if ( isStandaloneMaster && globalTriggerSurf >= 0 )
    {
        src << "surface trig_surf linkid=1 mask=0x448\n";
        outCog.placedCog.values.push_back(makeTypedCogValue("trig_surf", CogType::surface, ValueType::ptr, globalTriggerSurf));
        outCog.runtimeBindings.push_back({ "trig_surf", assets::CogRuntimeValue::ofInt(globalTriggerSurf) });
    }
    if ( isStandaloneMaster && options.triggerSector.has_value() )
    {
        src << "sector trig_sec linkid=2 mask=0x400\n";
        outCog.placedCog.values.push_back(makeTypedCogValue("trig_sec", CogType::sec, ValueType::ptr, *options.triggerSector));
        outCog.runtimeBindings.push_back({ "trig_sec", assets::CogRuntimeValue::ofInt(*options.triggerSector) });
    }

    const double defDur = std::max(0.0, options.defaultTransitionSeconds);
    const double defStep = std::clamp(options.pulseIntervalSeconds, 0.01, 1.0);
    src << "flex fade_sec=" << flexLit(defDur) << "\n";
    outCog.placedCog.values.push_back(makeTypedCogValue("fade_sec", CogType::float_, ValueType::floating, 0, defDur));
    outCog.runtimeBindings.push_back({ "fade_sec", assets::CogRuntimeValue::ofFlex(static_cast<float>(defDur)) });

    src << "flex pulse_dt=" << flexLit(defStep) << "\n";
    outCog.placedCog.values.push_back(makeTypedCogValue("pulse_dt", CogType::float_, ValueType::floating, 0, defStep));
    outCog.runtimeBindings.push_back({ "pulse_dt", assets::CogRuntimeValue::ofFlex(static_cast<float>(defStep)) });

    for ( std::size_t i = 0; i < chunk.sectors.size(); ++i )
    {
        const std::string sym = "sec" + std::to_string(i);
        secSym.emplace(chunk.sectors[i], sym);
        src << "sector " << sym << " nolink\n";
        outCog.placedCog.values.push_back(makeTypedCogValue(sym, CogType::sec, ValueType::ptr, chunk.sectors[i]));
        outCog.runtimeBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(chunk.sectors[i]) });
    }
    for ( std::size_t i = 0; i < chunk.surfaces.size(); ++i )
    {
        const std::string sym = "srf" + std::to_string(i);
        surfSym.emplace(chunk.surfaces[i], sym);
        src << "surface " << sym << " nolink\n";
        outCog.placedCog.values.push_back(makeTypedCogValue(sym, CogType::surface, ValueType::ptr, chunk.surfaces[i]));
        outCog.runtimeBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(chunk.surfaces[i]) });
    }

    bool hasCel = false;
    for ( const auto& t : chunk.targets )
    {
        if ( t.kind == TargetKind::WallCel ) hasCel = true;
    }

    src << "int cur_state=0 local\n";
    src << "int from_state=0 local\n";
    src << "int req_state=0 local\n";
    src << "flex active_dur=0.0 local\n";
    src << "flex elapsed=0.0 local\n";
    src << "flex blend_t=1.0 local\n";
    for ( std::size_t s = 0; s < stateCount; ++s )
    {
        src << "flex w" << s << "=0.0 local\n";
    }
    if ( hasCel )
    {
        src << "int dummy_cel=0 local\n";
    }
    src << "end\n\n";

    src << "code\n";
    src << "startup:\n";
    src << "   cur_state = 0;\n";
    src << "   from_state = 0;\n";
    src << "   blend_t = 1.0;\n";
    src << "   call apply_blend;\n";
    src << "   return;\n\n";

    if ( isStandaloneMaster && globalTriggerSurf >= 0 )
    {
        src << "activated:\n";
        src << "   if (GetSenderId() != 1) return;\n";
        src << "   req_state = cur_state + 1;\n";
        src << "   if (req_state >= " << stateCount << ") req_state = 0;\n";
        src << "   active_dur = fade_sec;\n";
        src << "   call begin_transition;\n";
        src << "   return;\n\n";
    }
    if ( isStandaloneMaster && options.triggerSector.has_value() )
    {
        src << "entered:\n";
        src << "   if (GetSenderId() != 2) return;\n";
        src << "   req_state = cur_state + 1;\n";
        src << "   if (req_state >= " << stateCount << ") req_state = 0;\n";
        src << "   active_dur = fade_sec;\n";
        src << "   call begin_transition;\n";
        src << "   return;\n\n";
    }

    src << "user0:\n";
    src << "   req_state = GetParam(0);\n";
    src << "   active_dur = GetParam(1);\n";
    src << "   if (active_dur < 0.0) active_dur = fade_sec;\n";
    src << "   call begin_transition;\n";
    src << "   return;\n\n";

    src << "begin_transition:\n";
    src << "   if (req_state < 0) req_state = 0;\n";
    src << "   if (req_state >= " << stateCount << ") req_state = " << (stateCount - 1u) << ";\n";
    src << "   from_state = cur_state;\n";
    src << "   cur_state = req_state;\n";
    src << "   if (active_dur <= 0.001) {\n";
    src << "      SetPulse(0.0);\n";
    src << "      blend_t = 1.0;\n";
    src << "      call apply_blend;\n";
    src << "      return;\n";
    src << "   }\n";
    src << "   elapsed = 0.0;\n";
    src << "   blend_t = 0.0;\n";
    src << "   call apply_blend;\n";
    src << "   SetPulse(pulse_dt);\n";
    src << "   return;\n\n";

    src << "pulse:\n";
    src << "   elapsed = elapsed + pulse_dt;\n";
    src << "   if (elapsed >= active_dur) {\n";
    src << "      SetPulse(0.0);\n";
    src << "      blend_t = 1.0;\n";
    src << "      call apply_blend;\n";
    src << "      return;\n";
    src << "   }\n";
    src << "   blend_t = elapsed / active_dur;\n";
    src << "   call apply_blend;\n";
    src << "   return;\n\n";

    src << "apply_blend:\n";
    for ( std::size_t s = 0; s < stateCount; ++s )
    {
        src << "   w" << s << " = 0.0;\n";
    }
    for ( std::size_t s = 0; s < stateCount; ++s )
    {
        src << "   " << (s == 0 ? "if (" : "else if (") << "from_state == " << s
            << ") w" << s << " = 1.0 - blend_t;\n";
    }
    for ( std::size_t s = 0; s < stateCount; ++s )
    {
        src << "   " << (s == 0 ? "if (" : "else if (") << "cur_state == " << s
            << ") w" << s << " = w" << s << " + blend_t;\n";
    }
    for ( const StateChannelTarget& t : chunk.targets )
    {
        if ( t.kind == TargetKind::SectorLight )
        {
            const std::string& sym = secSym.at(t.objectIndex);
            src << "   SetSectorLight(" << sym << ", " << buildWeightedLinearExpr(t.scalarStates) << ", 0.0);\n";
        }
        else if ( t.kind == TargetKind::SurfaceLight )
        {
            const std::string& sym = surfSym.at(t.objectIndex);
            src << "   SetSurfaceLight(" << sym << ", " << buildWeightedLinearExpr(t.scalarStates) << ", 0.0);\n";
        }
        else if ( t.kind == TargetKind::WallCel )
        {
            const std::string& sym = surfSym.at(t.objectIndex);
            src << "   if (blend_t >= 0.5) {\n";
            for ( std::size_t s = 0; s < t.celStates.size(); ++s )
            {
                src << "      " << (s == 0 ? "if (" : "else if (") << "cur_state == " << s
                    << ") dummy_cel = SetWallCel(" << sym << ", " << t.celStates[s] << ");\n";
            }
            src << "   }\n";
        }
        else if ( t.kind == TargetKind::VertexScalar )
        {
            const std::string& sym = surfSym.at(t.objectIndex);
            src << "   SetSurfaceVertexLight(" << sym << ", " << t.cornerIndex
                << ", " << buildWeightedLinearExpr(t.scalarStates) << ");\n";
        }
        else if ( t.kind == TargetKind::VertexRgb )
        {
            const std::string& sym = surfSym.at(t.objectIndex);
            src << "   SetSurfaceVertexLightRGB(" << sym << ", " << t.cornerIndex
                << ", VectorSet(" << buildWeightedChannelExpr(t.rgbStates, 0)
                << ", " << buildWeightedChannelExpr(t.rgbStates, 1)
                << ", " << buildWeightedChannelExpr(t.rgbStates, 2) << "));\n";
        }
    }
    src << "   return;\n";
    src << "end\n";

    outCog.sourceText = src.str();
    outCog.compileResult = assets::compileCog(outCog.fileName, outCog.sourceText, target);
    outCog.symbolCount = outCog.compileResult.symbols.size();
    return outCog;
}

GeneratedLightingCog buildSplitMasterControllerCog(
    const std::string& fileName,
    const std::size_t stateCount,
    const std::size_t workerCount,
    const FiniteLightingCompileOptions& options,
    const std::int32_t globalTriggerSurf,
    const assets::CogPreflightTarget target)
{
    GeneratedLightingCog master{};
    master.fileName = fileName;
    master.isMaster = true;
    master.placedCog.name = fileName;

    std::ostringstream src;
    src << "# " << fileName << "\n";
    src << "# Master state controller for chunked finite_lighting_states workers.\n\n";
    src << "symbols\n";
    src << "message startup\n";
    src << "message user0\n";
    if ( globalTriggerSurf >= 0 )
    {
        src << "message activated\n";
    }
    if ( options.triggerSector.has_value() )
    {
        src << "message entered\n";
    }

    if ( globalTriggerSurf >= 0 )
    {
        src << "surface trig_surf linkid=1 mask=0x448\n";
        master.placedCog.values.push_back(makeTypedCogValue("trig_surf", CogType::surface, ValueType::ptr, globalTriggerSurf));
        master.runtimeBindings.push_back({ "trig_surf", assets::CogRuntimeValue::ofInt(globalTriggerSurf) });
    }
    if ( options.triggerSector.has_value() )
    {
        src << "sector trig_sec linkid=2 mask=0x400\n";
        master.placedCog.values.push_back(makeTypedCogValue("trig_sec", CogType::sec, ValueType::ptr, *options.triggerSector));
        master.runtimeBindings.push_back({ "trig_sec", assets::CogRuntimeValue::ofInt(*options.triggerSector) });
    }

    const double defDur = std::max(0.0, options.defaultTransitionSeconds);
    src << "flex fade_sec=" << flexLit(defDur) << "\n";
    master.placedCog.values.push_back(makeTypedCogValue("fade_sec", CogType::float_, ValueType::floating, 0, defDur));
    master.runtimeBindings.push_back({ "fade_sec", assets::CogRuntimeValue::ofFlex(static_cast<float>(defDur)) });

    // Worker COGs follow master at relative indices 1..workerCount (when master is placed at index 0).
    for ( std::size_t w = 0; w < workerCount; ++w )
    {
        const std::string sym = "worker" + std::to_string(w);
        const auto workerSlot = static_cast<std::int32_t>(w + 1u);
        src << "cog " << sym << "\n";
        master.placedCog.values.push_back(makeTypedCogValue(sym, CogType::cog, ValueType::ptr, workerSlot));
        master.runtimeBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(workerSlot) });
    }

    src << "int cur_state=0 local\n";
    src << "int req_state=0 local\n";
    src << "flex req_dur=0.0 local\n";
    src << "flex msg_ret=0.0 local\n";
    src << "end\n\n";

    src << "code\n";
    src << "startup:\n";
    src << "   cur_state = 0;\n";
    src << "   return;\n\n";

    if ( globalTriggerSurf >= 0 )
    {
        src << "activated:\n";
        src << "   if (GetSenderId() != 1) return;\n";
        src << "   req_state = cur_state + 1;\n";
        src << "   if (req_state >= " << stateCount << ") req_state = 0;\n";
        src << "   req_dur = fade_sec;\n";
        src << "   call broadcast_state;\n";
        src << "   return;\n\n";
    }
    if ( options.triggerSector.has_value() )
    {
        src << "entered:\n";
        src << "   if (GetSenderId() != 2) return;\n";
        src << "   req_state = cur_state + 1;\n";
        src << "   if (req_state >= " << stateCount << ") req_state = 0;\n";
        src << "   req_dur = fade_sec;\n";
        src << "   call broadcast_state;\n";
        src << "   return;\n\n";
    }

    src << "user0:\n";
    src << "   req_state = GetParam(0);\n";
    src << "   req_dur = GetParam(1);\n";
    src << "   if (req_dur < 0.0) req_dur = fade_sec;\n";
    src << "   call broadcast_state;\n";
    src << "   return;\n\n";

    src << "broadcast_state:\n";
    src << "   if (req_state < 0) req_state = 0;\n";
    src << "   if (req_state >= " << stateCount << ") req_state = " << (stateCount - 1u) << ";\n";
    src << "   cur_state = req_state;\n";
    for ( std::size_t w = 0; w < workerCount; ++w )
    {
        src << "   if (worker" << w << " >= 0) msg_ret = SendMessageEx(worker" << w
            << ", user0, cur_state, req_dur, 0.0, 0.0);\n";
    }
    src << "   return;\n";
    src << "end\n";

    master.sourceText = src.str();
    master.compileResult = assets::compileCog(master.fileName, master.sourceText, target);
    master.symbolCount = master.compileResult.symbols.size();
    return master;
}

} // namespace

FiniteLightingCompileResult compileFiniteLightingStates(
    const std::span<const NamedLightingState> states,
    const FiniteLightingCompileOptions& options)
{
    FiniteLightingCompileResult res{};
    if ( states.size() < 2u || states.size() > 16u )
    {
        res.errorCode = "invalidStateCount";
        res.error = "compileFiniteLightingStates requires between 2 and 16 lighting states.";
        return res;
    }
    for ( std::size_t i = 0; i < states.size(); ++i )
    {
        if ( states[i].level == nullptr )
        {
            res.errorCode = "nullStateLevel";
            res.error = "Lighting state " + std::to_string(i) + " has a null Level pointer.";
            return res;
        }
    }
    const std::size_t maxSyms = std::clamp<std::size_t>(options.maxSymbolsPerCog, 36u, 480u);

    const Level& base = *states[0].level;
    for ( std::size_t i = 1; i < states.size(); ++i )
    {
        std::string topoErr{};
        if ( !levelsMatchTopology(base, *states[i].level, topoErr) )
        {
            res.errorCode = "topologyMismatch";
            res.error = "State 0 ('" + states[0].name + "') vs State " + std::to_string(i)
                + " ('" + states[i].name + "'): " + topoErr;
            return res;
        }
    }

    // Build SurfaceRef -> global surface index table matching JKL & cogWorldFromLevel order.
    std::map<std::pair<std::int32_t, std::int32_t>, std::int32_t> surfToGlobal{};
    std::int32_t nextGlobalSurf = 0;
    for ( std::size_t s = 0; s < base.sectors.size(); ++s )
    {
        for ( std::size_t f = 0; f < base.sectors[s].surfaces.size(); ++f )
        {
            surfToGlobal.emplace(
                std::make_pair(static_cast<std::int32_t>(s), static_cast<std::int32_t>(f)),
                nextGlobalSurf++);
        }
    }

    std::int32_t globalTriggerSurf = -1;
    if ( options.triggerSwitchSurface.has_value() )
    {
        const auto it = surfToGlobal.find({ options.triggerSwitchSurface->sector, options.triggerSwitchSurface->surface });
        if ( it == surfToGlobal.end() )
        {
            res.errorCode = "triggerSurfaceOutOfRange";
            res.error = "triggerSwitchSurface is outside the level's sector/surface bounds.";
            return res;
        }
        globalTriggerSurf = it->second;
    }
    if ( options.triggerSector.has_value()
        && (*options.triggerSector < 0 || static_cast<std::size_t>(*options.triggerSector) >= base.sectors.size()) )
    {
        res.errorCode = "triggerSectorOutOfRange";
        res.error = "triggerSector is outside the level's sector bounds.";
        return res;
    }

    const bool isMots = (base.kind == ProjectType::MOTS);
    res.target = isMots ? assets::CogPreflightTarget::mots : assets::CogPreflightTarget::jk;
    res.stateCount = states.size();

    DynamicVertexColorReport motsReadiness{};
    if ( isMots && options.includeVertexColors )
    {
        motsReadiness = evaluateDynamicVertexColors(base);
    }

    std::vector<StateChannelTarget> allTargets{};

    // 1. Diff SectorLight across states.
    for ( std::size_t s = 0; s < base.sectors.size(); ++s )
    {
        const bool useAmb = sectorUsesAmbientFallback(states, s);
        std::vector<float> vals(states.size(), 0.0f);
        for ( std::size_t k = 0; k < states.size(); ++k )
        {
            const Sector& sec = states[k].level->sectors[s];
            vals[k] = useAmb ? std::clamp(sec.ambient.intensity(), 0.0f, 1.0f) : effectiveSectorScalarLight(sec);
        }
        bool differs = false;
        for ( std::size_t k = 1; k < vals.size(); ++k )
        {
            if ( std::abs(vals[k] - vals[0]) > 1e-4f )
            {
                differs = true;
                break;
            }
        }
        if ( differs )
        {
            allTargets.push_back({
                .kind = TargetKind::SectorLight,
                .objectIndex = static_cast<std::int32_t>(s),
                .scalarStates = std::move(vals),
            });
            ++res.sectorLightTargets;
        }
    }

    // 2. Diff WallCel overrides across states.
    {
        std::set<std::pair<std::int32_t, std::int32_t>> celSurfs{};
        for ( const auto& st : states )
        {
            for ( const auto& ov : st.wallCels )
            {
                if ( surfToGlobal.contains({ ov.surface.sector, ov.surface.surface }) )
                {
                    celSurfs.emplace(ov.surface.sector, ov.surface.surface);
                }
            }
        }
        for ( const auto& key : celSurfs )
        {
            std::vector<std::int32_t> cels(states.size(), 0);
            for ( std::size_t k = 0; k < states.size(); ++k )
            {
                for ( const auto& ov : states[k].wallCels )
                {
                    if ( ov.surface.sector == key.first && ov.surface.surface == key.second )
                    {
                        cels[k] = ov.cel;
                    }
                }
            }
            bool differs = false;
            for ( std::size_t k = 1; k < cels.size(); ++k )
            {
                if ( cels[k] != cels[0] )
                {
                    differs = true;
                    break;
                }
            }
            if ( differs )
            {
                allTargets.push_back({
                    .kind = TargetKind::WallCel,
                    .objectIndex = surfToGlobal.at(key),
                    .celStates = std::move(cels),
                });
                ++res.wallCelTargets;
            }
        }
    }

    // 3. Diff SetSurfaceLight and dynamic corner colors across states.
    for ( std::size_t s = 0; s < base.sectors.size(); ++s )
    {
        for ( std::size_t f = 0; f < base.sectors[s].surfaces.size(); ++f )
        {
            const std::int32_t gSurf = surfToGlobal.at({ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) });
            std::vector<float> elVals(states.size(), 0.0f);
            for ( std::size_t k = 0; k < states.size(); ++k )
            {
                elVals[k] = states[k].level->sectors[s].surfaces[f].extraLight.intensity();
            }
            bool elDiff = false;
            for ( std::size_t k = 1; k < elVals.size(); ++k )
            {
                if ( std::abs(elVals[k] - elVals[0]) > 1e-4f )
                {
                    elDiff = true;
                    break;
                }
            }
            if ( elDiff )
            {
                allTargets.push_back({
                    .kind = TargetKind::SurfaceLight,
                    .objectIndex = gSurf,
                    .scalarStates = std::move(elVals),
                });
                ++res.surfaceLightTargets;
            }

            const Surface& baseSurf = base.sectors[s].surfaces[f];
            if ( !options.includeVertexColors || baseSurf.geo == 0 || baseSurf.light == 0 )
            {
                continue;
            }

            bool warnedNotReady = false;
            for ( std::size_t c = 0; c < baseSurf.texVertices.size(); ++c )
            {
                if ( isMots )
                {
                    std::vector<std::array<float, 3>> rgbs(states.size());
                    for ( std::size_t k = 0; k < states.size(); ++k )
                    {
                        const ColorF& col = states[k].level->sectors[s].surfaces[f].texVertices[c].color;
                        rgbs[k] = { col.r, col.g, col.b };
                    }
                    bool rgbDiff = false;
                    for ( std::size_t k = 1; k < rgbs.size(); ++k )
                    {
                        if ( std::abs(rgbs[k][0] - rgbs[0][0]) > 1e-4f
                            || std::abs(rgbs[k][1] - rgbs[0][1]) > 1e-4f
                            || std::abs(rgbs[k][2] - rgbs[0][2]) > 1e-4f )
                        {
                            rgbDiff = true;
                            break;
                        }
                    }
                    if ( rgbDiff )
                    {
                        if ( !warnedNotReady
                            && motsReadiness.status == "assessed"
                            && static_cast<std::size_t>(gSurf) < motsReadiness.surfaces.size()
                            && motsReadiness.surfaces[static_cast<std::size_t>(gSurf)].readiness != VertexColorReadiness::Ready )
                        {
                            warnedNotReady = true;
                            res.warnings.push_back(
                                "Surface (" + std::to_string(s) + ", " + std::to_string(f)
                                + ") is NotReady in State 0; run levelPrepareSurfacesForDynamicRgb so retail JKM.EXE retains 4N RGB storage.");
                        }
                        allTargets.push_back({
                            .kind = TargetKind::VertexRgb,
                            .objectIndex = gSurf,
                            .cornerIndex = static_cast<std::int32_t>(c),
                            .rgbStates = std::move(rgbs),
                        });
                        ++res.vertexColorTargets;
                    }
                }
                else
                {
                    std::vector<float> ws(states.size(), 0.0f);
                    for ( std::size_t k = 0; k < states.size(); ++k )
                    {
                        ws[k] = states[k].level->sectors[s].surfaces[f].texVertices[c].color.intensity();
                    }
                    bool wDiff = false;
                    for ( std::size_t k = 1; k < ws.size(); ++k )
                    {
                        if ( std::abs(ws[k] - ws[0]) > 1e-4f )
                        {
                            wDiff = true;
                            break;
                        }
                    }
                    if ( wDiff )
                    {
                        allTargets.push_back({
                            .kind = TargetKind::VertexScalar,
                            .objectIndex = gSurf,
                            .cornerIndex = static_cast<std::int32_t>(c),
                            .scalarStates = std::move(ws),
                        });
                        ++res.vertexColorTargets;
                    }
                }
            }
        }
    }

    if ( allTargets.empty() )
    {
        res.errorCode = "noLightingDifferences";
        res.error = "All supplied lighting states have identical sector, surface, cel, and vertex lighting.";
        return res;
    }

    // Reserve fixed symbol overhead (messages + fade params + locals + state weights <= 16 + optional triggers)
    // AND honor retail SithCogScript::aSymRefs 128-link ceiling (`<= 112` links per worker)!
    const std::size_t fixedOverhead = 18u + states.size();
    const std::size_t maxLinksPerWorker = std::min<std::size_t>(
        maxSyms > fixedOverhead ? (maxSyms - fixedOverhead) : 12u,
        112u);

    std::vector<WorkerChunkSpec> chunks{};
    WorkerChunkSpec curChunk{};
    std::unordered_set<std::int32_t> curSecs{};
    std::unordered_set<std::int32_t> curSurfs{};

    auto flushChunk = [&]() {
        if ( !curChunk.targets.empty() )
        {
            chunks.push_back(std::move(curChunk));
            curChunk = WorkerChunkSpec{};
            curSecs.clear();
            curSurfs.clear();
        }
    };

    for ( const StateChannelTarget& t : allTargets )
    {
        const bool isSec = (t.kind == TargetKind::SectorLight);
        const bool alreadyLinked = isSec ? curSecs.contains(t.objectIndex) : curSurfs.contains(t.objectIndex);
        const std::size_t neededNewLinks = alreadyLinked ? 0u : 1u;
        if ( curSecs.size() + curSurfs.size() + neededNewLinks > maxLinksPerWorker )
        {
            flushChunk();
        }
        if ( isSec )
        {
            if ( curSecs.insert(t.objectIndex).second )
            {
                curChunk.sectors.push_back(t.objectIndex);
            }
        }
        else
        {
            if ( curSurfs.insert(t.objectIndex).second )
            {
                curChunk.surfaces.push_back(t.objectIndex);
            }
        }
        curChunk.targets.push_back(t);
    }
    flushChunk();

    std::string prefix = options.cogNamePrefix.empty() ? "red_lstate" : sed::text::lowerAscii(options.cogNamePrefix);
    if ( chunks.size() == 1u )
    {
        GeneratedLightingCog single = buildWorkerOrStandaloneCog(
            prefix + ".cog",
            true,
            states.size(),
            chunks[0],
            options,
            globalTriggerSurf,
            res.target);
        if ( !single.compileResult.loads || !single.compileResult.diagnostics.empty() )
        {
            res.errorCode = "cogCompileFailed";
            res.error = "Generated standalone lighting COG reported compile diagnostics.";
            return res;
        }
        res.cogs.push_back(std::move(single));
    }
    else
    {
        if ( chunks.size() + 14u > maxSyms )
        {
            res.errorCode = "tooManyWorkerChunks";
            res.error = "Worker chunk count exceeds master symbol budget.";
            return res;
        }
        GeneratedLightingCog master = buildSplitMasterControllerCog(
            prefix + "_master.cog",
            states.size(),
            chunks.size(),
            options,
            globalTriggerSurf,
            res.target);
        if ( !master.compileResult.loads || !master.compileResult.diagnostics.empty() )
        {
            res.errorCode = "cogCompileFailed";
            res.error = "Generated master lighting COG reported compile diagnostics.";
            return res;
        }
        res.cogs.push_back(std::move(master));

        for ( std::size_t w = 0; w < chunks.size(); ++w )
        {
            GeneratedLightingCog worker = buildWorkerOrStandaloneCog(
                prefix + "_w" + std::to_string(w) + ".cog",
                false,
                states.size(),
                chunks[w],
                options,
                -1,
                res.target);
            if ( !worker.compileResult.loads || !worker.compileResult.diagnostics.empty() )
            {
                res.errorCode = "cogCompileFailed";
                res.error = "Generated worker lighting COG " + std::to_string(w) + " reported compile diagnostics.";
                return res;
            }
            res.cogs.push_back(std::move(worker));
        }
    }

    res.ok = true;
    return res;
}

} // namespace sed::level
