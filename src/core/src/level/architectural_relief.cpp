#include "sed/level/architectural_relief.hpp"

#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/text.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <tuple>
#include <unordered_map>

namespace sed::level
{
namespace
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kEps = 1e-7;
constexpr std::size_t kMaxMeshVerts = 500;
constexpr std::size_t kMaxMeshTexVerts = 700;
constexpr std::size_t kMaxMeshFaces = 500;

struct LocalPt
{
    double d{}; // depth from wall into room
    double y{}; // along wall tangent [-W, +W]
    double z{}; // world Z
};

struct ReliefFace
{
    std::string material{};
    std::string meshName{ "relief" };
    std::vector<TVector> worldPts{};
    std::vector<std::array<float, 2>> uvs{};
    TVector normal{};
    float light{ 0.5f };
    std::int32_t lightMode{ 3 };
};

enum class FaceLightKind
{
    front,
    side,
    top,
    under,
    field,
    slopeUp,
    slopeDown
};

double lightForKind(const FaceLightKind kind) noexcept
{
    switch ( kind )
    {
        case FaceLightKind::front: return 0.50;
        case FaceLightKind::side: return 0.33;
        case FaceLightKind::top: return 0.62;
        case FaceLightKind::under: return 0.24;
        case FaceLightKind::field: return 0.43;
        case FaceLightKind::slopeUp: return 0.56;
        case FaceLightKind::slopeDown: return 0.30;
    }
    return 0.50;
}

TVector newellNormal(const std::vector<TVector>& pts) noexcept
{
    TVector n{};
    const std::size_t count = pts.size();
    for ( std::size_t i = 0; i < count; ++i )
    {
        const TVector& a = pts[i];
        const TVector& b = pts[(i + 1) % count];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    (void)n.Normalize();
    return n;
}

TVector computeSurfaceNewell(const Sector& sector, const Surface& surface) noexcept
{
    TVector n{};
    const std::size_t count = surface.vertices.size();
    for ( std::size_t i = 0; i < count; ++i )
    {
        const std::int32_t ia = surface.vertices[i];
        const std::int32_t ib = surface.vertices[(i + 1) % count];
        if ( ia < 0 || ib < 0
            || static_cast<std::size_t>(ia) >= sector.vertices.size()
            || static_cast<std::size_t>(ib) >= sector.vertices.size() )
        {
            return {};
        }
        const Vertex& a = sector.vertices[static_cast<std::size_t>(ia)];
        const Vertex& b = sector.vertices[static_cast<std::size_t>(ib)];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    (void)n.Normalize();
    return n;
}

TVector computeSectorCentroid(const Sector& sector) noexcept
{
    if ( sector.vertices.empty() )
    {
        return {};
    }
    TVector sum{};
    for ( const Vertex& v : sector.vertices )
    {
        sum.x += v.x;
        sum.y += v.y;
        sum.z += v.z;
    }
    const double inv = 1.0 / static_cast<double>(sector.vertices.size());
    return { sum.x * inv, sum.y * inv, sum.z * inv };
}

TVector computeSurfaceCentroid(const Sector& sector, const Surface& surface) noexcept
{
    if ( surface.vertices.empty() )
    {
        return {};
    }
    TVector sum{};
    for ( const std::int32_t vi : surface.vertices )
    {
        const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
        sum.x += v.x;
        sum.y += v.y;
        sum.z += v.z;
    }
    const double inv = 1.0 / static_cast<double>(surface.vertices.size());
    return { sum.x * inv, sum.y * inv, sum.z * inv };
}

std::string sanitizeToken(std::string_view input, const std::size_t maxLen)
{
    std::string out;
    out.reserve(std::min(input.size(), maxLen));
    for ( const char ch : input )
    {
        if ( (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
            || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' )
        {
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
            if ( out.size() >= maxLen )
            {
                break;
            }
        }
    }
    if ( out.empty() )
    {
        out = "red_relief";
    }
    return out;
}

std::string formatDecimal(const double value)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4) << value;
    std::string s = oss.str();
    while ( s.size() > 1 && s.back() == '0' )
    {
        s.pop_back();
    }
    if ( !s.empty() && s.back() == '.' )
    {
        s.push_back('0');
    }
    return s;
}

void upsertReliefTemplate(
    Level& level,
    const std::string& templateName,
    const std::string& modelFileName,
    const double radius)
{
    const double safeRadius = std::max(0.05, std::ceil(radius * 100.0) / 100.0);
    const std::string radiusStr = formatDecimal(safeRadius);

    auto makeParam = [](const std::string& key, const std::string& val) -> TplValue {
        TplValue tv{};
        tv.name = key;
        tv.type = ValueType::str;
        tv.stringValue = val;
        return tv;
    };

    ThingTemplate* existing = nullptr;
    for ( ThingTemplate& tpl : level.templates )
    {
        if ( text::iequalsAscii(tpl.name, templateName) )
        {
            existing = &tpl;
            break;
        }
    }
    // In retail JK (DF2), 0x4000048 marks static LEVELGEO; in MotS and JKWeb extended
    // lighting mode, bit 0x8 (kArchFlag) requests an external ARCHLIGHTING record, so
    // omit 0x8 and let the 3DO's baked vertex light drive shading.
    const std::string flagsStr = level.usesMotsStyleLighting() ? "0x4000040" : "0x4000048";

    if ( existing == nullptr )
    {
        ThingTemplate tpl{};
        tpl.name = templateName;
        tpl.parent = "_decor";
        tpl.values.push_back(makeParam("model3d", modelFileName));
        tpl.values.push_back(makeParam("thingflags", flagsStr));
        tpl.values.push_back(makeParam("size", radiusStr));
        tpl.values.push_back(makeParam("movesize", radiusStr));
        level.templates.push_back(std::move(tpl));
        return;
    }

    auto setParam = [&](const std::string& key, const std::string& val) {
        for ( TplValue& kv : existing->values )
        {
            if ( text::iequalsAscii(kv.name, key) )
            {
                kv.type = ValueType::str;
                kv.stringValue = val;
                return;
            }
        }
        existing->values.push_back(makeParam(key, val));
    };
    setParam("model3d", modelFileName);
    setParam("thingflags", flagsStr);
    setParam("size", radiusStr);
    setParam("movesize", radiusStr);
}

struct BayBuilder
{
    TVector wallBaseCenter{};
    TVector hIn{};   // into room
    TVector tangent{}; // along wall (-hIn x tangent = +Z)
    double halfWidth{};
    double z0{};
    double z1{};
    double tanMitre{};
    double texelsPerUnit{ 128.0 };
    double lightGain{ 1.0 };
    std::string stoneMat{};
    std::string darkMat{};
    std::string fieldMat{};
    std::string trimMat{};
    std::vector<ReliefFace> faces{};

    // Pilaster & plinth dimensions matching Lumen Stage AA relief.py (scaled down gracefully on narrow/short bays).
    double PW{ 0.13 };
    double PD{ 0.07 };
    double BW{ 0.16 };
    double BD{ 0.10 };
    double BH{ 0.14 };
    double CW{ 0.17 };
    double CD{ 0.14 };
    double CH{ 0.15 };
    double AH{ 0.06 };
    double PLH{ 0.11 };
    double PLD{ 0.035 };

    [[nodiscard]] double ylim(const double d) const noexcept
    {
        return std::max(0.0, halfWidth - d * tanMitre);
    }

    [[nodiscard]] TVector toWorld(const LocalPt& p) const noexcept
    {
        return {
            wallBaseCenter.x + hIn.x * p.d + tangent.x * p.y,
            wallBaseCenter.y + hIn.y * p.d + tangent.y * p.y,
            p.z
        };
    }

    [[nodiscard]] TVector wantWorldDir(const FaceLightKind kind) const noexcept
    {
        switch ( kind )
        {
            case FaceLightKind::front:
            case FaceLightKind::field:
                return hIn;
            case FaceLightKind::top:
                return { 0.0, 0.0, 1.0 };
            case FaceLightKind::under:
                return { 0.0, 0.0, -1.0 };
            case FaceLightKind::slopeUp:
                return { hIn.x, hIn.y, 1.0 };
            case FaceLightKind::slopeDown:
                return { hIn.x, hIn.y, -1.0 };
            case FaceLightKind::side:
                return {};
        }
        return {};
    }

    void addFace(
        const std::string& mat,
        const std::vector<LocalPt>& pts,
        const FaceLightKind kind,
        const std::string& meshName,
        const bool fullbright = false,
        const std::vector<std::array<float, 2>>* explicitUv = nullptr,
        const std::optional<TVector>& explicitWantDir = std::nullopt)
    {
        if ( pts.size() < 3 )
        {
            return;
        }
        std::vector<TVector> wpts;
        wpts.reserve(pts.size());
        for ( const LocalPt& lp : pts )
        {
            wpts.push_back(toWorld(lp));
        }

        TVector n = newellNormal(wpts);
        if ( n.Length() < 1e-9 )
        {
            return;
        }
        std::vector<std::array<float, 2>> uvs;
        if ( explicitUv != nullptr && explicitUv->size() == wpts.size() )
        {
            uvs = *explicitUv;
        }

        const TVector want = explicitWantDir.has_value() ? *explicitWantDir : wantWorldDir(kind);
        if ( want.Length() > 1e-9 && n.Dot(want) < 0.0 )
        {
            std::reverse(wpts.begin(), wpts.end());
            if ( !uvs.empty() )
            {
                std::reverse(uvs.begin(), uvs.end());
            }
            n = newellNormal(wpts);
        }

        if ( uvs.empty() )
        {
            const double fl = std::hypot(n.x, n.y);
            TVector a{};
            TVector u{};
            if ( fl > 1e-6 )
            {
                a = { -n.y / fl, n.x / fl, 0.0 };
                u = n.Cross(a);
            }
            else
            {
                a = { 1.0, 0.0, 0.0 };
                u = { 0.0, 1.0, 0.0 };
            }
            uvs.reserve(wpts.size());
            for ( const TVector& p : wpts )
            {
                const TVector rel = p.Sub(wallBaseCenter);
                const float su = static_cast<float>(rel.Dot(a) * texelsPerUnit);
                const float sv = static_cast<float>(-rel.Dot(u) * texelsPerUnit);
                uvs.push_back({ su, sv });
            }
        }

        ReliefFace f{};
        f.material = mat;
        f.meshName = meshName;
        f.worldPts = std::move(wpts);
        f.uvs = std::move(uvs);
        f.normal = n;
        f.light = static_cast<float>(std::clamp(lightForKind(kind) * lightGain, 0.0, 1.0));
        f.lightMode = fullbright ? 0 : 3;
        faces.push_back(std::move(f));
    }

    void addSide(
        const std::string& mat,
        const double d0,
        const double d1,
        const double y,
        const double zlo,
        const double zhi,
        const double towardsSign,
        const std::string& meshName)
    {
        if ( d1 - d0 < 1e-6 || zhi - zlo < 1e-6 )
        {
            return;
        }
        const TVector want{ tangent.x * towardsSign, tangent.y * towardsSign, 0.0 };
        addFace(
            mat,
            { { d0, y, zlo }, { d1, y, zlo }, { d1, y, zhi }, { d0, y, zhi } },
            FaceLightKind::side,
            meshName,
            false,
            nullptr,
            want);
    }

    void addBlock(
        const std::string& mat,
        const double y0,
        const double y1,
        const double zlo,
        const double zhi,
        const double d,
        const double d0 = 0.0,
        const bool sideLeft = true,
        const bool sideRight = true,
        const bool top = true,
        const bool under = false,
        const std::string& meshName = "relief")
    {
        if ( y1 - y0 < 1e-5 || zhi - zlo < 1e-5 || d - d0 < 1e-6 )
        {
            return;
        }
        addFace(mat, { { d, y0, zlo }, { d, y1, zlo }, { d, y1, zhi }, { d, y0, zhi } },
            FaceLightKind::front, meshName);
        if ( sideLeft )
        {
            addSide(mat, d0, d, y0, zlo, zhi, -1.0, meshName);
        }
        if ( sideRight )
        {
            addSide(mat, d0, d, y1, zlo, zhi, +1.0, meshName);
        }
        if ( top )
        {
            addFace(mat, { { d0, y0, zhi }, { d, y0, zhi }, { d, y1, zhi }, { d0, y1, zhi } },
                FaceLightKind::top, meshName);
        }
        if ( under )
        {
            addFace(mat, { { d0, y0, zlo }, { d, y0, zlo }, { d, y1, zlo }, { d0, y1, zlo } },
                FaceLightKind::under, meshName);
        }
    }

    void buildPilasters(const bool left, const bool right)
    {
        const double h = z1 - z0;
        if ( h < BH + CH + AH + 0.04 || halfWidth < CW + 0.04 )
        {
            return;
        }
        const double zs = z0 + BH;
        const double zc = z1 - AH - CH;
        const double za = z1 - AH;
        const std::array<std::pair<bool, double>, 2> ends{ { { left, -1.0 }, { right, +1.0 } } };
        for ( const auto& [enabled, e] : ends )
        {
            if ( !enabled )
            {
                continue;
            }
            const auto yPos = [&](const double inner, const double d) -> double {
                return inner > 0.0 ? e * (halfWidth - inner) : e * ylim(d);
            };
            const std::string m = "pil";
            // Base
            addFace(darkMat,
                { { BD, yPos(BW, 0), z0 }, { BD, yPos(0, BD), z0 }, { BD, yPos(0, BD), zs }, { BD, yPos(BW, 0), zs } },
                FaceLightKind::front, m);
            addSide(darkMat, 0.0, BD, e * (halfWidth - BW), z0, zs, -e, m);
            addFace(darkMat,
                { { PD, yPos(BW, 0), zs }, { BD, yPos(BW, 0), zs }, { BD, yPos(0, BD), zs }, { PD, yPos(0, PD), zs } },
                FaceLightKind::top, m);
            addFace(darkMat,
                { { 0.0, yPos(BW, 0), zs }, { PD, yPos(BW, 0), zs }, { PD, yPos(PW, 0), zs }, { 0.0, yPos(PW, 0), zs } },
                FaceLightKind::top, m);
            // Shaft
            addFace(stoneMat,
                { { PD, yPos(PW, 0), zs }, { PD, yPos(0, PD), zs }, { PD, yPos(0, PD), zc }, { PD, yPos(PW, 0), zc } },
                FaceLightKind::front, m);
            addSide(stoneMat, 0.0, PD, e * (halfWidth - PW), zs, zc, -e, m);
            // Corbel (front + leaning inner side)
            addFace(stoneMat,
                { { PD, yPos(PW, 0), zc }, { PD, yPos(0, PD), zc }, { CD, yPos(0, CD), za }, { CD, yPos(CW, 0), za } },
                FaceLightKind::slopeDown, m);
            const TVector sideWant{ tangent.x * (-e), tangent.y * (-e), 0.0 };
            addFace(stoneMat,
                { { 0.0, e * (halfWidth - PW), zc }, { PD, e * (halfWidth - PW), zc },
                  { CD, e * (halfWidth - CW), za }, { 0.0, e * (halfWidth - CW), za } },
                FaceLightKind::slopeDown, m, false, nullptr, sideWant);
            // Abacus
            addFace(darkMat,
                { { CD, yPos(CW, 0), za }, { CD, yPos(0, CD), za }, { CD, yPos(0, CD), z1 }, { CD, yPos(CW, 0), z1 } },
                FaceLightKind::front, m);
            addSide(darkMat, 0.0, CD, e * (halfWidth - CW), za, z1, -e, m);
        }
    }

    void buildPlinthSpan(const double y0, const double y1)
    {
        if ( y1 - y0 < 0.02 || z1 - z0 < PLH + 0.02 )
        {
            return;
        }
        addFace(darkMat,
            { { PLD, y0, z0 }, { PLD, y1, z0 }, { PLD, y1, z0 + PLH - 0.025 }, { PLD, y0, z0 + PLH - 0.025 } },
            FaceLightKind::front, "course");
        addFace(darkMat,
            { { PLD, y0, z0 + PLH - 0.025 }, { PLD, y1, z0 + PLH - 0.025 }, { 0.0, y1, z0 + PLH }, { 0.0, y0, z0 + PLH } },
            FaceLightKind::slopeUp, "course");
    }

    void buildCornice(const double y0, const double y1)
    {
        if ( y1 - y0 < 0.02 || z1 - z0 < 0.16 )
        {
            return;
        }
        struct Step { double zlo; double zhi; double d; double d0; };
        const std::array<Step, 2> steps{ {
            { z1 - 0.13, z1 - 0.07, 0.025, 0.0 },
            { z1 - 0.07, z1,        0.055, 0.025 }
        } };
        for ( const Step& st : steps )
        {
            addFace(stoneMat,
                { { st.d, y0, st.zlo }, { st.d, y1, st.zlo }, { st.d, y1, st.zhi }, { st.d, y0, st.zhi } },
                FaceLightKind::front, "course");
            addFace(stoneMat,
                { { st.d0, y0, st.zlo }, { st.d, y0, st.zlo }, { st.d, y1, st.zlo }, { st.d0, y1, st.zlo } },
                FaceLightKind::under, "course");
        }
    }

    void buildArch(const ReliefArchSpec& spec)
    {
        const double zf = z0 + PLH;
        const double zs = z0 + spec.springHeight;
        const double ao = spec.halfWidth;
        const double ai = ao - spec.bandWidth;
        if ( ai <= spec.chamfer + 0.01 || spec.bandWidth <= 0.01 || zs <= zf + 0.02 )
        {
            return;
        }
        const double k = spec.bandWidth * std::tan(22.5 * kPi / 180.0);
        const double yc = spec.centerY;
        const std::array<std::pair<double, double>, 6> inner{ {
            { yc - ai, zf },
            { yc - ai, zs },
            { yc - ai + spec.chamfer, zs + spec.chamfer },
            { yc + ai - spec.chamfer, zs + spec.chamfer },
            { yc + ai, zs },
            { yc + ai, zf }
        } };
        const std::array<std::pair<double, double>, 6> outer{ {
            { yc - ao, zf },
            { yc - ao, zs + k },
            { yc - ai + spec.chamfer - k, zs + spec.chamfer + spec.bandWidth },
            { yc + ai - spec.chamfer + k, zs + spec.chamfer + spec.bandWidth },
            { yc + ao, zs + k },
            { yc + ao, zf }
        } };
        const std::array<FaceLightKind, 5> kindsIn{ {
            FaceLightKind::side, FaceLightKind::slopeDown, FaceLightKind::under,
            FaceLightKind::slopeDown, FaceLightKind::side
        } };
        const std::array<FaceLightKind, 5> kindsOut{ {
            FaceLightKind::side, FaceLightKind::slopeUp, FaceLightKind::top,
            FaceLightKind::slopeUp, FaceLightKind::side
        } };
        const double midZ = 0.5 * (zf + zs + spec.chamfer);

        for ( std::size_t i = 0; i < 5; ++i )
        {
            const auto [y0, za0] = inner[i];
            const auto [y1, za1] = inner[i + 1];
            const auto [Y0, Zo0] = outer[i];
            const auto [Y1, Zo1] = outer[i + 1];
            addFace(stoneMat,
                { { spec.depth, y0, za0 }, { spec.depth, y1, za1 }, { spec.depth, Y1, Zo1 }, { spec.depth, Y0, Zo0 } },
                FaceLightKind::front, "arch");

            // Inner reveal looks inward toward (yc, midZ); outer reveal looks outward away from (yc, midZ).
            const auto addReveal = [&](const double ya, const double za, const double yb, const double zb,
                                       const double sign, const FaceLightKind lk) {
                const double midY = 0.5 * (ya + yb) - yc;
                const double midDz = 0.5 * (za + zb) - midZ;
                const TVector radialWorld{
                    tangent.x * midY,
                    tangent.y * midY,
                    midDz
                };
                const TVector want{
                    radialWorld.x * (-sign),
                    radialWorld.y * (-sign),
                    radialWorld.z * (-sign)
                };
                addFace(stoneMat,
                    { { 0.0, ya, za }, { spec.depth, ya, za }, { spec.depth, yb, zb }, { 0.0, yb, zb } },
                    lk, "arch", false, nullptr, want);
            };
            addReveal(y0, za0, y1, za1, +1.0, kindsIn[i]);
            addReveal(Y0, Zo0, Y1, Zo1, -1.0, kindsOut[i]);
        }

        if ( spec.includeField )
        {
            std::vector<LocalPt> fieldPts;
            fieldPts.reserve(inner.size());
            for ( const auto& [y, z] : inner )
            {
                fieldPts.push_back({ 0.006, y, z });
            }
            addFace(fieldMat, fieldPts, FaceLightKind::field, "arch");
        }
        if ( spec.includeImposts )
        {
            for ( const double e : { -1.0, +1.0 } )
            {
                const double a = yc + e * (ai - 0.012);
                const double b = yc + e * (ao + 0.012);
                addBlock(darkMat, std::min(a, b), std::max(a, b), zs - 0.035, zs + 0.025,
                    spec.depth + 0.02, 0.0, true, true, true, true, "arch");
            }
        }
        if ( spec.includeKeystone )
        {
            const double zt = zs + spec.chamfer;
            addBlock(darkMat, yc - 0.055, yc + 0.055, zt - 0.03, zt + spec.bandWidth + 0.035,
                spec.depth + 0.025, 0.0, true, true, true, true, "arch");
        }
    }

    void buildPortal(const ReliefPortalSpec& spec)
    {
        constexpr double JW = 0.07;
        constexpr double JD = 0.055;
        const double lim = std::max(0.05, halfWidth - BW - 0.004);
        const double y0 = std::clamp(spec.y0, -lim, lim);
        const double y1 = std::clamp(spec.y1, -lim, lim);
        if ( y1 - y0 < 0.08 || spec.height < 0.10 )
        {
            return;
        }
        const std::string m = "portal";
        if ( spec.jambLeft )
        {
            addBlock(stoneMat, std::max(-lim, y0 - JW), y0, z0, z0 + spec.height, JD, 0.0, true, true, false, false, m);
        }
        if ( spec.jambRight )
        {
            addBlock(stoneMat, y1, std::min(lim, y1 + JW), z0, z0 + spec.height, JD, 0.0, true, true, false, false, m);
        }
        const double a = std::max(-lim, y0 - JW - 0.02);
        const double b = std::min(lim, y1 + JW + 0.02);
        const double zl = z0 + spec.height;
        // Lintel
        addBlock(darkMat, a, b, zl, zl + 0.09, 0.075, 0.0, true, true, true, true, m);
        // Transom block + trim surround + fullbright lit bar
        const double ta = y0 + 0.03;
        const double tb = y1 - 0.03;
        if ( tb - ta > 0.04 && zl + 0.30 <= z1 + kEps )
        {
            addBlock(stoneMat, ta - 0.03, tb + 0.03, zl + 0.09, zl + 0.25, 0.03, 0.0, true, true, false, false, m);
            const std::vector<std::array<float, 2>> trimUv{
                { 0.0f, 14.0f }, { 32.0f, 14.0f }, { 32.0f, 0.0f }, { 0.0f, 0.0f }
            };
            addFace(trimMat,
                { { 0.034, ta, zl + 0.115 }, { 0.034, tb, zl + 0.115 },
                  { 0.034, tb, zl + 0.225 }, { 0.034, ta, zl + 0.225 } },
                FaceLightKind::field, m, false, &trimUv);
            const double mid = 0.5 * (ta + tb);
            const double lw = std::min(0.36, std::max(0.04, (tb - ta) - 0.08));
            const std::vector<std::array<float, 2>> litUv{
                { 4.0f, 60.0f }, { 60.0f, 60.0f }, { 60.0f, 4.0f }, { 4.0f, 4.0f }
            };
            const std::string& litMat = spec.litMaterial.empty() ? stoneMat : spec.litMaterial;
            addFace(litMat,
                { { 0.038, mid - 0.5 * lw, zl + 0.14 }, { 0.038, mid + 0.5 * lw, zl + 0.14 },
                  { 0.038, mid + 0.5 * lw, zl + 0.20 }, { 0.038, mid - 0.5 * lw, zl + 0.20 } },
                FaceLightKind::field, m, true, &litUv);
            // Stepped hood
            const double ha = (a - 0.02 > -lim) ? (a - 0.02) : a;
            const double hb = (b + 0.02 < lim) ? (b + 0.02) : b;
            addBlock(darkMat, ha, hb, zl + 0.25, zl + 0.30, 0.095, 0.0, true, true, true, true, m);
        }
    }

    void buildPanel(const ReliefPanelSpec& spec)
    {
        if ( spec.y1 - spec.y0 < 3.0 * spec.bandWidth || spec.z1 - spec.z0 < 3.0 * spec.bandWidth )
        {
            return;
        }
        const double pz0 = z0 + spec.z0;
        const double pz1 = z0 + spec.z1;
        const double bw = spec.bandWidth;
        const double d = spec.depth;
        const std::string m = "panel";
        addBlock(stoneMat, spec.y0, spec.y0 + bw, pz0, pz1, d, 0.0, true, true, false, false, m);
        addBlock(stoneMat, spec.y1 - bw, spec.y1, pz0, pz1, d, 0.0, true, true, false, false, m);
        addBlock(stoneMat, spec.y0 + bw, spec.y1 - bw, pz1 - bw, pz1, d, 0.0, false, false, false, true, m);
        addBlock(stoneMat, spec.y0 + bw, spec.y1 - bw, pz0, pz0 + bw, d, 0.0, false, false, true, false, m);
        addFace(stoneMat,
            { { 0.0, spec.y0, pz1 }, { d, spec.y0, pz1 }, { d, spec.y1, pz1 }, { 0.0, spec.y1, pz1 } },
            FaceLightKind::top, m);
        addFace(fieldMat,
            { { 0.006, spec.y0 + bw, pz0 + bw }, { 0.006, spec.y1 - bw, pz0 + bw },
              { 0.006, spec.y1 - bw, pz1 - bw }, { 0.006, spec.y0 + bw, pz1 - bw } },
            FaceLightKind::field, m);

        if ( spec.includeGrille )
        {
            const double yc = 0.5 * (spec.y0 + spec.y1);
            const double zc = 0.5 * (pz0 + pz1);
            const double gw = std::min(0.13, std::max(0.04, (spec.y1 - spec.y0) - 2.5 * bw));
            const double gh = std::min(0.26, std::max(0.06, (pz1 - pz0) - 2.5 * bw));
            constexpr double gd = 0.012;
            const std::vector<std::array<float, 2>> frameUv{
                { 0.0f, 32.0f }, { 32.0f, 32.0f }, { 32.0f, 0.0f }, { 0.0f, 0.0f }
            };
            addFace(trimMat,
                { { gd, yc - 0.5 * gw - 0.02, zc - 0.5 * gh - 0.02 },
                  { gd, yc + 0.5 * gw + 0.02, zc - 0.5 * gh - 0.02 },
                  { gd, yc + 0.5 * gw + 0.02, zc + 0.5 * gh + 0.02 },
                  { gd, yc - 0.5 * gw - 0.02, zc + 0.5 * gh + 0.02 } },
                FaceLightKind::field, m, false, &frameUv);
            const std::vector<std::array<float, 2>> grilleUv{
                { 0.0f, 64.0f }, { 32.0f, 64.0f }, { 32.0f, 0.0f }, { 0.0f, 0.0f }
            };
            const std::string& gMat = spec.grilleMaterial.empty() ? trimMat : spec.grilleMaterial;
            addFace(gMat,
                { { gd + 0.004, yc - 0.5 * gw, zc - 0.5 * gh },
                  { gd + 0.004, yc + 0.5 * gw, zc - 0.5 * gh },
                  { gd + 0.004, yc + 0.5 * gw, zc + 0.5 * gh },
                  { gd + 0.004, yc - 0.5 * gw, zc + 0.5 * gh } },
                FaceLightKind::field, m, spec.grilleFullbright, &grilleUv);
        }
    }
};

assets::Model3do buildReliefModel(const std::vector<ReliefFace>& faces, const TVector& origin)
{
    assets::Model3do model{};
    model.version = 2.1;
    model.geosetCount = 1;
    model.hierarchyTransformsApplied = false;

    std::unordered_map<std::string, std::int32_t> matLookup;
    auto internMaterial = [&](const std::string& matName) -> std::int32_t {
        if ( matName.empty() )
        {
            return -1;
        }
        auto it = matLookup.find(matName);
        if ( it != matLookup.end() )
        {
            return it->second;
        }
        const auto idx = static_cast<std::int32_t>(model.materials.size());
        model.materials.push_back(matName);
        matLookup.emplace(matName, idx);
        return idx;
    };

    std::vector<std::string> groupOrder;
    std::map<std::string, std::vector<const ReliefFace*>> groups;
    for ( const ReliefFace& f : faces )
    {
        if ( groups.find(f.meshName) == groups.end() )
        {
            groupOrder.push_back(f.meshName);
        }
        groups[f.meshName].push_back(&f);
    }

    using VertKey = std::tuple<std::int64_t, std::int64_t, std::int64_t, std::int32_t>;
    using TexKey = std::tuple<std::int64_t, std::int64_t>;
    auto makeVertKey = [](const TVector& p, const float l) -> VertKey {
        return {
            static_cast<std::int64_t>(std::llround(p.x * 1e6)),
            static_cast<std::int64_t>(std::llround(p.y * 1e6)),
            static_cast<std::int64_t>(std::llround(p.z * 1e6)),
            static_cast<std::int32_t>(std::lround(l * 1e4f))
        };
    };
    auto makeTexKey = [](const float u, const float v) -> TexKey {
        return {
            static_cast<std::int64_t>(std::llround(static_cast<double>(u) * 1e4)),
            static_cast<std::int64_t>(std::llround(static_cast<double>(v) * 1e4))
        };
    };

    double maxModelRadius = 0.0;
    for ( const std::string& groupName : groupOrder )
    {
        const auto& groupFaces = groups[groupName];
        std::size_t partIdx = 0;

        auto makeFreshMesh = [&](const std::size_t part) {
            assets::Model3doMesh m{};
            m.name = part == 0 ? groupName : (groupName.substr(0, 20) + "_" + std::to_string(part));
            m.geo = 4;
            m.light = 3;
            m.tex = 1;
            return m;
        };

        assets::Model3doMesh mesh = makeFreshMesh(0);
        std::map<VertKey, std::int32_t> vertMap;
        std::map<TexKey, std::int32_t> texMap;

        auto flushMesh = [&]() {
            if ( mesh.faces.empty() )
            {
                return;
            }
            double meshRad = 0.0;
            for ( const assets::Model3doVertex& v : mesh.vertices )
            {
                meshRad = std::max(meshRad, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
            }
            mesh.radius = meshRad;
            mesh.authoredRadius = meshRad;
            maxModelRadius = std::max(maxModelRadius, meshRad);
            model.meshes.push_back(std::move(mesh));
            vertMap.clear();
            texMap.clear();
        };

        for ( const ReliefFace* fp : groupFaces )
        {
            const std::size_t n = fp->worldPts.size();
            if ( mesh.vertices.size() + n > kMaxMeshVerts
                || mesh.texVertices.size() + n > kMaxMeshTexVerts
                || mesh.faces.size() + 1 > kMaxMeshFaces )
            {
                flushMesh();
                ++partIdx;
                mesh = makeFreshMesh(partIdx);
            }

            assets::Model3doFace mf{};
            mf.material = internMaterial(fp->material);
            mf.faceFlags = 0;
            mf.geo = 4;
            mf.light = fp->lightMode;
            mf.tex = 1;
            mf.extraLight = ColorF{ 0.0f, 0.0f, 0.0f, 1.0f };
            mf.vertices.reserve(n);
            mf.texVertices.reserve(n);

            for ( std::size_t i = 0; i < n; ++i )
            {
                const TVector local = fp->worldPts[i].Sub(origin);
                const VertKey vk = makeVertKey(local, fp->light);
                auto vit = vertMap.find(vk);
                std::int32_t vi = 0;
                if ( vit == vertMap.end() )
                {
                    vi = static_cast<std::int32_t>(mesh.vertices.size());
                    assets::Model3doVertex mv{};
                    mv.x = local.x;
                    mv.y = local.y;
                    mv.z = local.z;
                    mv.color = ColorF{ fp->light, fp->light, fp->light, 1.0f };
                    mesh.vertices.push_back(mv);
                    mesh.vertexNormals.push_back(fp->normal);
                    vertMap.emplace(vk, vi);
                }
                else
                {
                    vi = vit->second;
                }
                mf.vertices.push_back(vi);

                const TexKey tk = makeTexKey(fp->uvs[i][0], fp->uvs[i][1]);
                auto tit = texMap.find(tk);
                std::int32_t ti = 0;
                if ( tit == texMap.end() )
                {
                    ti = static_cast<std::int32_t>(mesh.texVertices.size());
                    mesh.texVertices.push_back({ fp->uvs[i][0], fp->uvs[i][1] });
                    texMap.emplace(tk, ti);
                }
                else
                {
                    ti = tit->second;
                }
                mf.texVertices.push_back(ti);
            }
            mesh.faces.push_back(std::move(mf));
            mesh.faceNormals.push_back(fp->normal);
        }
        flushMesh();
    }

    model.radius = maxModelRadius;
    model.authoredModelRadius = maxModelRadius;
    model.nodes.reserve(model.meshes.size());
    model.meshSourceIndices.reserve(model.meshes.size());
    for ( std::size_t i = 0; i < model.meshes.size(); ++i )
    {
        assets::Model3doNode node{};
        node.id = static_cast<std::int32_t>(i);
        node.mesh = static_cast<std::int32_t>(i);
        node.parent = i == 0 ? -1 : 0;
        node.name = model.meshes[i].name;
        model.nodes.push_back(std::move(node));
        model.meshSourceIndices.push_back(static_cast<std::int32_t>(i));
    }
    return model;
}

struct AffineUvPlane
{
    bool valid{ false };
    double u0{};
    double duDa{};
    double duDz{};
    double v0{};
    double dvDa{};
    double dvDz{};
};

AffineUvPlane fitAffineUvPlane(
    const Sector& sector,
    const Surface& surface,
    const TVector& origin,
    const TVector& tangent) noexcept
{
    AffineUvPlane out{};
    if ( surface.vertices.size() < 3 || surface.texVertices.size() != surface.vertices.size() )
    {
        return out;
    }
    const auto toAZ = [&](const std::size_t i) -> std::pair<double, double> {
        const Vertex& v = sector.vertices[static_cast<std::size_t>(surface.vertices[i])];
        const TVector rel{ v.x - origin.x, v.y - origin.y, v.z - origin.z };
        return { rel.Dot(tangent), rel.z };
    };
    const auto [a0, z0] = toAZ(0);
    const double u_0 = surface.texVertices[0].u;
    const double v_0 = surface.texVertices[0].v;

    // Pick two corners (i, j) with maximal 2D determinant in (a, z) for numerical stability.
    double bestDet = 0.0;
    std::size_t bestI = 0;
    std::size_t bestJ = 0;
    for ( std::size_t i = 1; i < surface.vertices.size(); ++i )
    {
        const auto [ai, zi] = toAZ(i);
        for ( std::size_t j = i + 1; j < surface.vertices.size(); ++j )
        {
            const auto [aj, zj] = toAZ(j);
            const double det = std::abs((ai - a0) * (zj - z0) - (aj - a0) * (zi - z0));
            if ( det > bestDet )
            {
                bestDet = det;
                bestI = i;
                bestJ = j;
            }
        }
    }
    if ( bestDet < 1e-10 )
    {
        return out;
    }
    const auto [a1, z1] = toAZ(bestI);
    const auto [a2, z2] = toAZ(bestJ);
    const double da1 = a1 - a0;
    const double dz1 = z1 - z0;
    const double da2 = a2 - a0;
    const double dz2 = z2 - z0;
    const double det = da1 * dz2 - da2 * dz1;
    const double du1 = surface.texVertices[bestI].u - u_0;
    const double du2 = surface.texVertices[bestJ].u - u_0;
    const double dv1 = surface.texVertices[bestI].v - v_0;
    const double dv2 = surface.texVertices[bestJ].v - v_0;

    out.duDa = (du1 * dz2 - du2 * dz1) / det;
    out.duDz = (da1 * du2 - da2 * du1) / det;
    out.dvDa = (dv1 * dz2 - dv2 * dz1) / det;
    out.dvDz = (da1 * dv2 - da2 * dv1) / det;
    out.u0 = u_0 - out.duDa * a0 - out.duDz * z0;
    out.v0 = v_0 - out.dvDa * a0 - out.dvDz * z0;
    out.valid = true;
    return out;
}

} // namespace

ArchitecturalReliefResult levelBuildArchitecturalRelief(
    Level& level,
    const ArchitecturalReliefOptions& options)
{
    ArchitecturalReliefResult out{};
    if ( options.sector < 0 || static_cast<std::size_t>(options.sector) >= level.sectors.size() )
    {
        out.error = "sector index out of range";
        return out;
    }
    const Sector& sector = level.sectors[static_cast<std::size_t>(options.sector)];
    if ( options.surface < 0 || static_cast<std::size_t>(options.surface) >= sector.surfaces.size() )
    {
        out.error = "surface index out of range";
        return out;
    }
    const Surface& wall = sector.surfaces[static_cast<std::size_t>(options.surface)];
    if ( wall.vertices.size() < 3 )
    {
        out.error = "target wall surface has fewer than 3 vertices";
        return out;
    }

    TVector nIn = computeSurfaceNewell(sector, wall);
    if ( nIn.Length() < 1e-6 )
    {
        out.error = "target wall surface has degenerate normal";
        return out;
    }
    const TVector secCenter = computeSectorCentroid(sector);
    const TVector surfCenter = computeSurfaceCentroid(sector, wall);
    if ( secCenter.Sub(surfCenter).Dot(nIn) < 0.0 )
    {
        nIn = { -nIn.x, -nIn.y, -nIn.z };
    }
    if ( std::abs(nIn.z) >= 0.5 )
    {
        out.error = "target surface must be a wall (|normal.z| < 0.5)";
        return out;
    }

    TVector hIn{ nIn.x, nIn.y, 0.0 };
    if ( hIn.Normalize() < 1e-6 )
    {
        out.error = "target wall surface has degenerate horizontal normal";
        return out;
    }
    // Right-handed frame matching Stage AA relief.py: (-hIn) x tangent = +Z.
    const TVector tangent{ hIn.y, -hIn.x, 0.0 };

    double tMin = std::numeric_limits<double>::infinity();
    double tMax = -std::numeric_limits<double>::infinity();
    double zMin = std::numeric_limits<double>::infinity();
    double zMax = -std::numeric_limits<double>::infinity();
    double planeDistSum = 0.0;
    for ( const std::int32_t vi : wall.vertices )
    {
        const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
        const TVector p{ v.x, v.y, v.z };
        const double t = p.Dot(tangent);
        tMin = std::min(tMin, t);
        tMax = std::max(tMax, t);
        zMin = std::min(zMin, v.z);
        zMax = std::max(zMax, v.z);
        planeDistSum += p.Dot(hIn);
    }
    const double halfWidth = 0.5 * (tMax - tMin);
    const double height = zMax - zMin;
    if ( halfWidth < 0.05 || height < 0.15 )
    {
        out.error = "target wall surface is too small for architectural relief";
        return out;
    }

    const double tMid = 0.5 * (tMin + tMax);
    const double planeDist = planeDistSum / static_cast<double>(wall.vertices.size());
    const TVector wallBaseCenter{
        hIn.x * planeDist + tangent.x * tMid,
        hIn.y * planeDist + tangent.y * tMid,
        zMin
    };

    BayBuilder bay{};
    bay.wallBaseCenter = wallBaseCenter;
    bay.hIn = hIn;
    bay.tangent = tangent;
    bay.halfWidth = halfWidth;
    bay.z0 = zMin;
    bay.z1 = zMax;
    bay.tanMitre = std::tan(std::clamp(options.mitreAngleDeg, 0.0, 60.0) * kPi / 180.0);
    bay.texelsPerUnit = options.texelsPerUnit > 1e-3 ? options.texelsPerUnit : 128.0;
    bay.lightGain = std::clamp(options.lightGain, 0.05, 3.0);
    bay.stoneMat = options.stoneMaterial.empty() ? "dflt.mat" : options.stoneMaterial;
    bay.darkMat = options.darkMaterial.empty() ? bay.stoneMat : options.darkMaterial;
    bay.fieldMat = options.fieldMaterial.empty() ? bay.stoneMat : options.fieldMaterial;
    bay.trimMat = options.trimMaterial.empty() ? bay.darkMat : options.trimMaterial;

    if ( options.pilasters )
    {
        bay.buildPilasters(options.pilasterLeft, options.pilasterRight);
    }

    const double plinthLeft = (options.pilasters && options.pilasterLeft) ? -(halfWidth - bay.BW) : -halfWidth;
    const double plinthRight = (options.pilasters && options.pilasterRight) ? (halfWidth - bay.BW) : halfWidth;
    if ( options.plinth )
    {
        if ( options.portal.has_value() )
        {
            const double jw = 0.07;
            const double py0 = options.portal->jambLeft ? (options.portal->y0 - jw) : options.portal->y0;
            const double py1 = options.portal->jambRight ? (options.portal->y1 + jw) : options.portal->y1;
            bay.buildPlinthSpan(plinthLeft, std::min(plinthRight, py0));
            bay.buildPlinthSpan(std::max(plinthLeft, py1), plinthRight);
        }
        else
        {
            bay.buildPlinthSpan(plinthLeft, plinthRight);
        }
    }

    if ( options.cornice )
    {
        const double cy0 = (options.pilasters && options.pilasterLeft) ? -(halfWidth - bay.CW) : -halfWidth;
        const double cy1 = (options.pilasters && options.pilasterRight) ? (halfWidth - bay.CW) : halfWidth;
        bay.buildCornice(cy0, cy1);
    }

    if ( options.arch.has_value() )
    {
        bay.buildArch(*options.arch);
    }
    if ( options.portal.has_value() )
    {
        bay.buildPortal(*options.portal);
    }
    for ( const ReliefPanelSpec& panel : options.panels )
    {
        bay.buildPanel(panel);
    }

    if ( bay.faces.empty() )
    {
        out.error = "no architectural relief faces were generated for the requested options";
        return out;
    }

    TVector lo{ std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity() };
    TVector hi{ -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() };
    for ( const ReliefFace& f : bay.faces )
    {
        for ( const TVector& p : f.worldPts )
        {
            lo.x = std::min(lo.x, p.x);
            lo.y = std::min(lo.y, p.y);
            lo.z = std::min(lo.z, p.z);
            hi.x = std::max(hi.x, p.x);
            hi.y = std::max(hi.y, p.y);
            hi.z = std::max(hi.z, p.z);
        }
    }
    // Thing origin sits at the relief bounding midpoint (strictly inside the owning sector).
    const TVector origin{
        0.5 * (lo.x + hi.x),
        0.5 * (lo.y + hi.y),
        0.5 * (lo.z + hi.z)
    };

    assets::Model3do model = buildReliefModel(bay.faces, origin);
    const std::string prefix = sanitizeToken(options.namePrefix, 16);
    const std::string stem = prefix + "_s" + std::to_string(options.sector) + "_f" + std::to_string(options.surface);

    out.sector = options.sector;
    out.origin = origin;
    out.modelName = stem + ".3do";
    out.templateName = stem;
    out.radius = model.radius;
    out.meshes = model.meshes.size();
    for ( const assets::Model3doMesh& m : model.meshes )
    {
        out.faces += m.faces.size();
    }
    out.model3doText = assets::saveTo3DO(model);
    out.model = std::move(model);

    if ( options.placeThing )
    {
        upsertReliefTemplate(level, out.templateName, out.modelName, out.radius);
        Thing& thing = level.newThing();
        thing.name = out.templateName;
        thing.templateName = out.templateName;
        thing.sector = options.sector;
        thing.x = origin.x;
        thing.y = origin.y;
        thing.z = origin.z;
        thing.layer = sector.layer;
        out.thingIndex = static_cast<std::int32_t>(level.things.size() - 1);
    }

    out.ok = true;
    return out;
}

CarveWallFixtureResult levelCarveWallFixture(
    Level& level,
    const CarveWallFixtureOptions& options)
{
    CarveWallFixtureResult out{};
    if ( options.sector < 0 || static_cast<std::size_t>(options.sector) >= level.sectors.size() )
    {
        out.error = "sector index out of range";
        return out;
    }
    const Sector& origSector = level.sectors[static_cast<std::size_t>(options.sector)];
    if ( options.surface < 0 || static_cast<std::size_t>(options.surface) >= origSector.surfaces.size() )
    {
        out.error = "surface index out of range";
        return out;
    }
    const Surface& origWall = origSector.surfaces[static_cast<std::size_t>(options.surface)];
    if ( origWall.adjoin.has_value() )
    {
        out.error = "cannot carve wall fixture into an adjoined portal surface";
        return out;
    }
    if ( origWall.vertices.size() < 3 )
    {
        out.error = "target wall surface has fewer than 3 vertices";
        return out;
    }
    if ( !(options.width > 1e-6) || !(options.height > 1e-6) )
    {
        out.error = "fixture width and height must be positive";
        return out;
    }
    if ( options.materialIndex.has_value()
        && (*options.materialIndex < 0 || static_cast<std::size_t>(*options.materialIndex) >= level.materials.size()) )
    {
        out.error = "materialIndex out of range";
        return out;
    }
    if ( options.lightMode.has_value() && (*options.lightMode < 0 || *options.lightMode > 3) )
    {
        out.error = "lightMode must be in 0..3";
        return out;
    }
    if ( options.uvSize.has_value()
        && (level.uvCoordinateSpace != UvCoordinateSpace::TexturePixels
            || !((*options.uvSize)[0] > 1e-3) || !((*options.uvSize)[1] > 1e-3)) )
    {
        out.error = "uvSize requires positive texel dimensions on a pixel-space document";
        return out;
    }

    TVector nIn = computeSurfaceNewell(origSector, origWall);
    if ( nIn.Length() < 1e-6 )
    {
        out.error = "target wall surface has degenerate normal";
        return out;
    }
    const TVector secCenter = computeSectorCentroid(origSector);
    const TVector wallCenter = computeSurfaceCentroid(origSector, origWall);
    if ( secCenter.Sub(wallCenter).Dot(nIn) < 0.0 )
    {
        nIn = { -nIn.x, -nIn.y, -nIn.z };
    }
    if ( std::abs(nIn.z) >= 0.5 )
    {
        out.error = "target surface must be a wall (|normal.z| < 0.5)";
        return out;
    }

    TVector hIn{ nIn.x, nIn.y, 0.0 };
    if ( hIn.Normalize() < 1e-6 )
    {
        out.error = "target wall surface has degenerate horizontal normal";
        return out;
    }
    const TVector tangent{ hIn.y, -hIn.x, 0.0 };

    // Wall plane: p . nIn = wallPlaneD.
    const double wallPlaneD = wallCenter.Dot(nIn);
    double aMin = std::numeric_limits<double>::infinity();
    double aMax = -std::numeric_limits<double>::infinity();
    double zMin = std::numeric_limits<double>::infinity();
    double zMax = -std::numeric_limits<double>::infinity();
    for ( const std::int32_t vi : origWall.vertices )
    {
        const Vertex& v = origSector.vertices[static_cast<std::size_t>(vi)];
        const TVector rel{ v.x - wallCenter.x, v.y - wallCenter.y, v.z - wallCenter.z };
        const double a = rel.Dot(tangent);
        aMin = std::min(aMin, a);
        aMax = std::max(aMax, a);
        zMin = std::min(zMin, v.z);
        zMax = std::max(zMax, v.z);
    }

    const double faCenter = options.offsetAlong;
    const double fzCenter = options.centerZ.value_or(0.5 * (zMin + zMax));
    const double fa0 = faCenter - 0.5 * options.width;
    const double fa1 = faCenter + 0.5 * options.width;
    const double fz0 = fzCenter - 0.5 * options.height;
    const double fz1 = fzCenter + 0.5 * options.height;

    if ( std::min(aMax, fa1) - std::max(aMin, fa0) <= kEps
        || std::min(zMax, fz1) - std::max(zMin, fz0) <= kEps )
    {
        out.error = "fixture rectangle does not intersect the target wall surface";
        return out;
    }

    // Preserve parent surface's affine UV plane & extraLight BEFORE cleaving.
    const AffineUvPlane parentUv = fitAffineUvPlane(origSector, origWall, wallCenter, tangent);
    const ColorF parentExtraLight = origWall.extraLight;
    const std::string parentMaterial = origWall.material;
    const std::int32_t parentNMat = origWall.nMat;

    Level candidate = level;
    const auto secIdx = static_cast<std::size_t>(options.sector);

    struct Extent { double a0; double a1; double z0; double z1; };
    const auto onWallPlane = [&](const Sector& sector, const Surface& surf, Extent& ext) -> bool {
        if ( surf.adjoin.has_value() || surf.vertices.size() < 3 )
        {
            return false;
        }
        ext = {
            std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()
        };
        for ( const std::int32_t vi : surf.vertices )
        {
            const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
            const TVector p{ v.x, v.y, v.z };
            if ( std::abs(p.Dot(nIn) - wallPlaneD) > 1e-5 )
            {
                return false;
            }
            const TVector rel = p.Sub(wallCenter);
            const double a = rel.Dot(tangent);
            ext.a0 = std::min(ext.a0, a);
            ext.a1 = std::max(ext.a1, a);
            ext.z0 = std::min(ext.z0, v.z);
            ext.z1 = std::max(ext.z1, v.z);
        }
        return true;
    };

    const auto overlapsFixture = [&](const Extent& e) -> bool {
        return std::min(e.a1, fa1) - std::max(e.a0, fa0) > kEps
            && std::min(e.z1, fz1) - std::max(e.z0, fz0) > kEps;
    };

    // Horizontal-first cleaving: cleave z = fz1 and z = fz0 on every overlapping wall face FIRST,
    // and only THEN cleave along = fa1 and along = fa0 on faces inside the horizontal band.
    // Because the top/bottom wall strips are already separated before any vertical cut,
    // floor and ceiling polygons NEVER receive extra vertices along their wall edges!
    std::size_t cuts = 0;
    for ( ;; )
    {
        Sector& sector = candidate.sectors[secIdx];
        bool didCut = false;
        for ( std::size_t s = 0; s < sector.surfaces.size() && !didCut; ++s )
        {
            Extent e{};
            if ( !onWallPlane(sector, sector.surfaces[s], e) || !overlapsFixture(e) )
            {
                continue;
            }
            TVector cutNormal{};
            TVector cutPoint{};
            bool needCut = false;
            if ( e.z0 + kEps < fz1 && fz1 < e.z1 - kEps )
            {
                cutNormal = { 0.0, 0.0, 1.0 };
                cutPoint = { 0.0, 0.0, fz1 };
                needCut = true;
            }
            else if ( e.z0 + kEps < fz0 && fz0 < e.z1 - kEps )
            {
                cutNormal = { 0.0, 0.0, 1.0 };
                cutPoint = { 0.0, 0.0, fz0 };
                needCut = true;
            }
            else if ( e.a0 + kEps < fa1 && fa1 < e.a1 - kEps )
            {
                cutNormal = tangent;
                cutPoint = {
                    wallCenter.x + tangent.x * fa1,
                    wallCenter.y + tangent.y * fa1,
                    wallCenter.z
                };
                needCut = true;
            }
            else if ( e.a0 + kEps < fa0 && fa0 < e.a1 - kEps )
            {
                cutNormal = tangent;
                cutPoint = {
                    wallCenter.x + tangent.x * fa0,
                    wallCenter.y + tangent.y * fa0,
                    wallCenter.z
                };
                needCut = true;
            }
            if ( !needCut )
            {
                continue;
            }
            if ( ++cuts > 512 )
            {
                out.error = "fixture carve exceeded 512 cuts";
                return out;
            }
            const std::size_t before = sector.surfaces.size();
            const SurfaceRef ref{ options.sector, static_cast<std::int32_t>(s) };
            if ( !levelCleaveSurface(candidate, ref, cutNormal, cutPoint.x, cutPoint.y, cutPoint.z)
                || candidate.sectors[secIdx].surfaces.size() != before + 1 )
            {
                out.error = "cleave plane failed to split wall surface";
                return out;
            }
            didCut = true;
        }
        if ( !didCut )
        {
            break;
        }
    }

    Sector& sector = candidate.sectors[secIdx];
    std::size_t maxCorners = 0;
    for ( const Surface& s : sector.surfaces )
    {
        maxCorners = std::max(maxCorners, s.vertices.size());
    }
    if ( maxCorners > 24 )
    {
        out.error = "carve would produce a surface exceeding the 24-corner JK engine limit";
        return out;
    }

    for ( std::size_t s = 0; s < sector.surfaces.size(); ++s )
    {
        Extent e{};
        if ( !onWallPlane(sector, sector.surfaces[s], e) )
        {
            continue;
        }
        Surface& surf = sector.surfaces[s];
        const bool isFixture = e.a0 >= fa0 - kEps && e.a1 <= fa1 + kEps
            && e.z0 >= fz0 - kEps && e.z1 <= fz1 + kEps;
        if ( isFixture )
        {
            if ( options.materialIndex.has_value() )
            {
                surf.nMat = *options.materialIndex;
                surf.material = candidate.materials[static_cast<std::size_t>(*options.materialIndex)];
            }
            if ( options.lightMode.has_value() )
            {
                surf.light = *options.lightMode;
            }
            surf.extraLight = options.fixtureExtraLight.value_or(parentExtraLight);

            if ( options.uvSize.has_value() && surf.texVertices.size() == surf.vertices.size() )
            {
                const bool flipU = parentUv.valid && parentUv.duDa < 0.0;
                const bool flipV = parentUv.valid && parentUv.dvDz < 0.0;
                for ( std::size_t i = 0; i < surf.vertices.size(); ++i )
                {
                    const Vertex& v = sector.vertices[static_cast<std::size_t>(surf.vertices[i])];
                    const TVector rel{ v.x - wallCenter.x, v.y - wallCenter.y, v.z - wallCenter.z };
                    const double fa = (rel.Dot(tangent) - fa0) / (fa1 - fa0);
                    const double fz = (v.z - fz0) / (fz1 - fz0);
                    surf.texVertices[i].u = static_cast<float>((flipU ? 1.0 - fa : fa) * (*options.uvSize)[0]);
                    surf.texVertices[i].v = static_cast<float>((flipV ? 1.0 - fz : fz) * (*options.uvSize)[1]);
                }
            }
            out.fixtureSurfaces.push_back(static_cast<std::int32_t>(s));
        }
        else
        {
            // Preserve surrounding wall pieces' UV plane continuity and extraLight when they share
            // the parent wall's material (leaves any previously carved adjacent fixtures untouched).
            if ( surf.nMat == parentNMat && surf.material == parentMaterial )
            {
                surf.extraLight = parentExtraLight;
                if ( parentUv.valid && surf.texVertices.size() == surf.vertices.size() )
                {
                    for ( std::size_t i = 0; i < surf.vertices.size(); ++i )
                    {
                        const Vertex& v = sector.vertices[static_cast<std::size_t>(surf.vertices[i])];
                        const TVector rel{ v.x - wallCenter.x, v.y - wallCenter.y, v.z - wallCenter.z };
                        const double a = rel.Dot(tangent);
                        surf.texVertices[i].u = static_cast<float>(parentUv.u0 + parentUv.duDa * a + parentUv.duDz * rel.z);
                        surf.texVertices[i].v = static_cast<float>(parentUv.v0 + parentUv.dvDa * a + parentUv.dvDz * rel.z);
                    }
                }
            }
            out.surroundingSurfaces.push_back(static_cast<std::int32_t>(s));
        }
    }

    if ( out.fixtureSurfaces.empty() )
    {
        out.error = "fixture rectangle produced no carved surface pieces";
        return out;
    }

    if ( options.addPointLight )
    {
        SedLight light{};
        light.position = {
            wallCenter.x + tangent.x * faCenter + hIn.x * options.lightOffsetFromWall,
            wallCenter.y + tangent.y * faCenter + hIn.y * options.lightOffsetFromWall,
            fzCenter
        };
        light.intensity = options.lightIntensity;
        light.range = options.lightRange;
        light.color = options.lightColor;
        light.layer = sector.layer;
        candidate.lights.push_back(std::move(light));
        out.addedLightIndex = static_cast<std::int32_t>(candidate.lights.size() - 1);
    }

    level = std::move(candidate);
    out.ok = true;
    out.sector = options.sector;
    out.cuts = cuts;
    out.maxNeighborCorners = maxCorners;
    return out;
}

} // namespace sed::level
