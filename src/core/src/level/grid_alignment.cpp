#include "sed/level/grid_alignment.hpp"

#include "sed/level/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace sed::level
{
namespace
{

constexpr double kMinAxisLengthSq = 1e-12;
constexpr double kDegToRad = std::numbers::pi / 180.0;
constexpr double kRadToDeg = 180.0 / std::numbers::pi;

bool isFiniteVec(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool orthonormalizeAxes(
    const TVector& aIn,
    const TVector& bIn,
    TVector& aOut,
    TVector& bOut,
    TVector& nOut) noexcept
{
    if ( !isFiniteVec(aIn) || !isFiniteVec(bIn) )
    {
        return false;
    }
    aOut = aIn;
    if ( aOut.lengthSqr() <= kMinAxisLengthSq || aOut.normalize() == 0.0 )
    {
        return false;
    }
    nOut = aOut.cross(bIn);
    if ( nOut.lengthSqr() <= kMinAxisLengthSq || nOut.normalize() == 0.0 )
    {
        return false;
    }
    bOut = nOut.cross(aOut);
    if ( bOut.lengthSqr() <= kMinAxisLengthSq || bOut.normalize() == 0.0 )
    {
        return false;
    }
    return isFiniteVec(aOut) && isFiniteVec(bOut) && isFiniteVec(nOut);
}

bool surfaceHasValidVertices(const Sector& sector, const Surface& surface) noexcept
{
    if ( surface.vertices.size() < 3 )
    {
        return false;
    }
    for ( const std::int32_t vi : surface.vertices )
    {
        if ( vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size() )
        {
            return false;
        }
        const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
        if ( !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) )
        {
            return false;
        }
    }
    return true;
}

TVector toVec(const Vertex& v) noexcept
{
    return { v.x, v.y, v.z };
}

bool findLowestEdge(
    const Sector& sector,
    const Surface& surface,
    const bool horizontalOnly,
    TVector& outStart,
    TVector& outEnd) noexcept
{
    const std::size_t n = surface.vertices.size();
    bool found = false;
    double bestAvgZ = std::numeric_limits<double>::infinity();
    double bestMaxZ = std::numeric_limits<double>::infinity();
    double bestLenSq = -1.0;

    for ( std::size_t i = 0; i < n; ++i )
    {
        const TVector a = toVec(sector.vertices[static_cast<std::size_t>(surface.vertices[i])]);
        const TVector b = toVec(sector.vertices[static_cast<std::size_t>(surface.vertices[(i + 1) % n])]);
        const TVector edge = b - a;
        const double lenSq = horizontalOnly ? (edge.x * edge.x + edge.y * edge.y) : edge.lengthSqr();
        if ( !(lenSq > kMinAxisLengthSq) )
        {
            continue;
        }
        const double avgZ = 0.5 * (a.z + b.z);
        const double maxZ = std::max(a.z, b.z);
        const bool better = !found
            || avgZ < bestAvgZ - 1e-5
            || (std::abs(avgZ - bestAvgZ) <= 1e-5 && maxZ < bestMaxZ - 1e-5)
            || (std::abs(avgZ - bestAvgZ) <= 1e-5 && std::abs(maxZ - bestMaxZ) <= 1e-5 && lenSq > bestLenSq + 1e-7);
        if ( better )
        {
            found = true;
            bestAvgZ = avgZ;
            bestMaxZ = maxZ;
            bestLenSq = lenSq;
            outStart = a;
            outEnd = b;
        }
    }
    return found;
}

} // namespace

bool gridAxesFromEulerDeg(
    const double yawDeg,
    const double pitchDeg,
    const double rollDeg,
    TVector& axisA,
    TVector& axisB,
    TVector& normal) noexcept
{
    if ( !std::isfinite(yawDeg) || !std::isfinite(pitchDeg) || !std::isfinite(rollDeg) )
    {
        return false;
    }
    const double yaw = yawDeg * kDegToRad;
    const double pitch = pitchDeg * kDegToRad;
    const double roll = rollDeg * kDegToRad;

    const double cy = std::cos(yaw);
    const double sy = std::sin(yaw);
    const double cp = std::cos(pitch);
    const double sp = std::sin(pitch);
    const double cr = std::cos(roll);
    const double sr = std::sin(roll);

    const TVector rawA{ cy * cp, sy * cp, -sp };
    const TVector rawB{
        cy * sp * sr - sy * cr,
        sy * sp * sr + cy * cr,
        cp * sr,
    };
    return orthonormalizeAxes(rawA, rawB, axisA, axisB, normal);
}

GridFrameResult computeGridFrameFromAxes(
    const TVector& origin,
    const TVector& axisAInput,
    const TVector& axisBInput) noexcept
{
    GridFrameResult out{};
    if ( !isFiniteVec(origin) )
    {
        return out;
    }
    if ( !orthonormalizeAxes(axisAInput, axisBInput, out.axisA, out.axisB, out.normal) )
    {
        return out;
    }

    const double horizontal = std::hypot(out.axisA.x, out.axisA.y);
    double yaw = 0.0;
    const double pitch = std::atan2(-out.axisA.z, horizontal);
    double roll = 0.0;

    if ( horizontal > 1e-5 )
    {
        yaw = std::atan2(out.axisA.y, out.axisA.x);
        const double cy = std::cos(yaw);
        const double sy = std::sin(yaw);
        const double cosRoll = -sy * out.axisB.x + cy * out.axisB.y;
        const double sinRoll = out.axisB.z / horizontal;
        roll = std::atan2(sinRoll, cosRoll);
    }
    else
    {
        // Vertical axisA pole (|pitch| == 90 deg): fix yaw = 0 and solve roll so
        // Rz(0) * Ry(pitch) * Rx(roll) * (0,1,0) == (-axisA.z * sin(roll), cos(roll), 0).
        yaw = 0.0;
        const double sinRoll = -out.axisB.x * out.axisA.z;
        const double cosRoll = out.axisB.y;
        roll = std::atan2(sinRoll, cosRoll);
    }

    out.valid = true;
    out.origin = origin;
    out.yawDeg = yaw * kRadToDeg;
    out.pitchDeg = pitch * kRadToDeg;
    out.rollDeg = roll * kRadToDeg;
    return out;
}

GridFrameResult computeGridFrameFromWallEdge(
    const Sector& sector,
    const Surface& surface) noexcept
{
    if ( !surfaceHasValidVertices(sector, surface) )
    {
        return {};
    }

    TVector normal = surfaceCalcNormalNewell(sector, surface);
    if ( normal.normalize() == 0.0 )
    {
        normal = surface.normal;
        if ( !isFiniteVec(normal) || normal.normalize() == 0.0 )
        {
            return {};
        }
    }

    TVector edgeStart{};
    TVector edgeEnd{};
    TVector axisA{};

    const double horizNormalLen = std::hypot(normal.x, normal.y);
    if ( horizNormalLen > 1e-4 )
    {
        // Horizontal run parallel to the wall face: normal rotated 90 deg in XY.
        axisA = TVector{ -normal.y / horizNormalLen, normal.x / horizNormalLen, 0.0 };
        if ( findLowestEdge(sector, surface, true, edgeStart, edgeEnd) )
        {
            const TVector edgeHoriz{ edgeEnd.x - edgeStart.x, edgeEnd.y - edgeStart.y, 0.0 };
            if ( edgeHoriz.dot(axisA) < 0.0 )
            {
                axisA = -axisA;
            }
        }
        else
        {
            edgeStart = toVec(sector.vertices[static_cast<std::size_t>(surface.vertices.front())]);
        }
    }
    else
    {
        // Horizontal floor/ceiling face: align to its longest/lowest XY edge.
        if ( !findLowestEdge(sector, surface, true, edgeStart, edgeEnd) )
        {
            return {};
        }
        axisA = TVector{ edgeEnd.x - edgeStart.x, edgeEnd.y - edgeStart.y, 0.0 };
        if ( axisA.normalize() == 0.0 )
        {
            return {};
        }
    }

    const TVector worldUp{ 0.0, 0.0, 1.0 };
    const TVector axisB = worldUp.cross(axisA);
    return computeGridFrameFromAxes(edgeStart, axisA, axisB);
}

GridFrameResult computeGridFrameFromSurfacePlane(
    const Sector& sector,
    const Surface& surface) noexcept
{
    if ( !surfaceHasValidVertices(sector, surface) )
    {
        return {};
    }

    TVector normal = surfaceCalcNormalNewell(sector, surface);
    if ( normal.normalize() == 0.0 )
    {
        normal = surface.normal;
        if ( !isFiniteVec(normal) || normal.normalize() == 0.0 )
        {
            return {};
        }
    }

    TVector edgeStart{};
    TVector edgeEnd{};
    if ( !findLowestEdge(sector, surface, false, edgeStart, edgeEnd) )
    {
        return {};
    }

    TVector edgeDir = edgeEnd - edgeStart;
    // Project edge strictly into the surface plane to eliminate numerical drift.
    edgeDir = edgeDir - normal * edgeDir.dot(normal);
    if ( edgeDir.lengthSqr() <= kMinAxisLengthSq || edgeDir.normalize() == 0.0 )
    {
        return {};
    }

    const TVector axisB = normal.cross(edgeDir);
    return computeGridFrameFromAxes(edgeStart, edgeDir, axisB);
}

GridFrameResult computeGridFrameFromVertexPair(
    const TVector& a,
    const TVector& b) noexcept
{
    if ( !isFiniteVec(a) || !isFiniteVec(b) )
    {
        return {};
    }
    TVector axisA = b - a;
    if ( axisA.lengthSqr() <= kMinAxisLengthSq || axisA.normalize() == 0.0 )
    {
        return {};
    }

    // Choose a clean reference normal: world +Z projected perpendicular to axisA,
    // falling back to world +X for vertical edges.
    const TVector refUp = (std::abs(axisA.z) < 0.99)
        ? TVector{ 0.0, 0.0, 1.0 }
        : TVector{ 1.0, 0.0, 0.0 };
    TVector normal = refUp - axisA * refUp.dot(axisA);
    if ( normal.lengthSqr() <= kMinAxisLengthSq || normal.normalize() == 0.0 )
    {
        return {};
    }
    const TVector axisB = normal.cross(axisA);
    return computeGridFrameFromAxes(a, axisA, axisB);
}

std::optional<TVector> computeGridOriginFromSelection(
    const std::span<const TVector> points) noexcept
{
    TVector sum{};
    std::size_t count = 0;
    for ( const TVector& p : points )
    {
        if ( !isFiniteVec(p) )
        {
            continue;
        }
        sum = sum + p;
        ++count;
    }
    if ( count == 0 )
    {
        return std::nullopt;
    }
    const double inv = 1.0 / static_cast<double>(count);
    return TVector{ sum.x * inv, sum.y * inv, sum.z * inv };
}

GridFrameResult worldAxesGridFrame() noexcept
{
    GridFrameResult out{};
    out.valid = true;
    out.origin = { 0.0, 0.0, 0.0 };
    out.axisA = { 1.0, 0.0, 0.0 };
    out.axisB = { 0.0, 1.0, 0.0 };
    out.normal = { 0.0, 0.0, 1.0 };
    out.yawDeg = 0.0;
    out.pitchDeg = 0.0;
    out.rollDeg = 0.0;
    return out;
}

} // namespace sed::level
