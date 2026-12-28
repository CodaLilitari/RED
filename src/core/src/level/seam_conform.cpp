#include "sed/level/seam_conform.hpp"

#include "sed/level/cleave.hpp"
#include "sed/level/shared_openings.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace sed::level
{

namespace
{

// An inserted corner is recognised again by its target surface and the
// donor's exact coordinates; the edge index is not part of the key because
// earlier insertions on the same surface shift it.
using AppliedKey = std::tuple<std::int32_t, std::int32_t, std::uint64_t, std::uint64_t, std::uint64_t>;

AppliedKey appliedKey(const SealedSeamInsertion& insertion) noexcept
{
    return { insertion.target.surface.sector, insertion.target.surface.surface,
        std::bit_cast<std::uint64_t>(insertion.point.x), std::bit_cast<std::uint64_t>(insertion.point.y),
        std::bit_cast<std::uint64_t>(insertion.point.z) };
}

bool sameBits(const Vertex& vertex, const TVector& point) noexcept
{
    return std::bit_cast<std::uint64_t>(vertex.x) == std::bit_cast<std::uint64_t>(point.x)
        && std::bit_cast<std::uint64_t>(vertex.y) == std::bit_cast<std::uint64_t>(point.y)
        && std::bit_cast<std::uint64_t>(vertex.z) == std::bit_cast<std::uint64_t>(point.z);
}

// The edge cleave computes the corner as a plane and line intersection, which
// can round a unit in the last place away from the donor even on an
// axis-aligned edge. Only adjust vertices appended by this cut. A stored
// coordinate elsewhere in the level can have the very same rounded bits.
void snapToDonor(Level& level, const std::vector<std::size_t>& firstNew,
    const TVector& computed, const TVector& donor) noexcept
{
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        auto& vertices = level.sectors[s].vertices;
        for ( std::size_t i = firstNew[s]; i < vertices.size(); ++i )
        {
            Vertex& vertex = vertices[i];
            if ( sameBits(vertex, computed) )
            {
                vertex.x = donor.x;
                vertex.y = donor.y;
                vertex.z = donor.z;
            }
        }
    }
}

// An edge cut can reuse an existing vertex. Rounding only a new copy
// on the far side must never turn a matching portal into two outlines.
// The completed inspections already checked every corner index.
bool mirroredOutline(const Level& level, const SurfaceRef a, const SurfaceRef b)
{
    const auto& left = level.sectors[static_cast<std::size_t>(a.sector)];
    const auto& right = level.sectors[static_cast<std::size_t>(b.sector)];
    const auto& first = left.surfaces[static_cast<std::size_t>(a.surface)].vertices;
    const auto& second = right.surfaces[static_cast<std::size_t>(b.surface)].vertices;
    if ( first.empty() || first.size() != second.size() )
    {
        return false;
    }
    const auto matches = [&](const std::size_t i, const std::size_t j)
    {
        const auto& p = left.vertices[static_cast<std::size_t>(first[i])];
        const auto& q = right.vertices[static_cast<std::size_t>(second[j])];
        return p.x == q.x && p.y == q.y && p.z == q.z;
    };
    std::size_t start = 0;
    while ( start < second.size() && !matches(0, start) )
    {
        ++start;
    }
    if ( start == second.size() )
    {
        return false;
    }
    for ( std::size_t i = 1; i < first.size(); ++i )
    {
        if ( !matches(i, (start + second.size() - i) % second.size()) )
        {
            return false;
        }
    }
    return true;
}

// Corner counts of every surface at the start of one inspection, with the
// surfaces an insertion has since changed marked. A candidate names its edge
// by corner index, so it is only still addressed correctly while its target
// surface has not gained a corner since the inspection that produced it.
class PassSurfaces
{
public:
    explicit PassSurfaces(const Level& level)
    {
        counts_.reserve(level.sectors.size());
        for ( const Sector& sector : level.sectors )
        {
            std::vector<std::size_t>& row = counts_.emplace_back();
            row.reserve(sector.surfaces.size());
            for ( const Surface& surface : sector.surfaces )
            {
                row.push_back(surface.vertices.size());
            }
        }
    }

    [[nodiscard]] bool changed(const SurfaceRef ref) const noexcept
    {
        return counts_[static_cast<std::size_t>(ref.sector)][static_cast<std::size_t>(ref.surface)] == kChanged;
    }

    // Marks every surface whose corner count differs from the inspected one.
    // False when a sector or surface was added or removed, which an edge
    // insertion never does.
    [[nodiscard]] bool update(const Level& level) noexcept
    {
        if ( level.sectors.size() != counts_.size() )
        {
            return false;
        }
        for ( std::size_t s = 0; s < counts_.size(); ++s )
        {
            const Sector& sector = level.sectors[s];
            std::vector<std::size_t>& row = counts_[s];
            if ( sector.surfaces.size() != row.size() )
            {
                return false;
            }
            for ( std::size_t f = 0; f < row.size(); ++f )
            {
                if ( row[f] != kChanged && sector.surfaces[f].vertices.size() != row[f] )
                {
                    row[f] = kChanged;
                }
            }
        }
        return true;
    }

private:
    static constexpr std::size_t kChanged = std::numeric_limits<std::size_t>::max();
    std::vector<std::vector<std::size_t>> counts_{};
};

} // namespace

SeamConformResult levelConformSealedSeams(Level& level, const SeamConformOptions& options) noexcept
{
    SeamConformResult result;
    try
    {
        Level candidate = level;
        std::set<AppliedKey> applied;
        std::vector<std::size_t> firstNew(level.sectors.size());
        bool firstInspection = true;
        // Every refusal discards the candidate, so its insertions are only
        // counted, never listed as made.
        const auto stop = [&result](const SeamConformStatus status)
        {
            result.status = status;
            result.insertionsBeforeStop = result.insertions.size();
            result.insertions.clear();
            return result;
        };
        const auto refuseInsertion = [&result, &stop](const SealedSeamInsertion& insertion,
            const SeamConformStatus status)
        {
            result.hasBlockingIssue = true;
            result.blockingFirst = insertion.target.surface;
            result.blockingSecond = SurfaceRef{ insertion.donor.sector, -1 };
            return stop(status);
        };
        for ( ;; )
        {
            const SealedSeamReport report = inspectSealedSeams(candidate, options.limits);
            result.inspection = report.status;
            ++result.inspections;
            if ( report.status != SealedSeamStatus::Complete )
            {
                return stop(report.status == SealedSeamStatus::AllocationFailure
                    ? SeamConformStatus::AllocationFailure : SeamConformStatus::InspectionIncomplete);
            }
            if ( firstInspection )
            {
                result.issuesBefore = report.issues.size();
                firstInspection = false;
            }
            result.issuesRemaining = report.issues.size();

            // Admitted candidates are inserted in report order; the first
            // issue without one is what a strict pass stops on.
            std::vector<const SealedSeamInsertion*> admitted;
            const SealedSeamIssue* blocking = nullptr;
            result.ambiguousCandidates = 0;
            result.approximateCandidates = 0;
            for ( const SealedSeamIssue& issue : report.issues )
            {
                bool any = false;
                for ( const SealedSeamInsertion& insertion : issue.insertions )
                {
                    if ( insertion.kind == SealedSeamCandidateKind::Ambiguous )
                    {
                        ++result.ambiguousCandidates;
                        continue;
                    }
                    if ( insertion.kind == SealedSeamCandidateKind::ApproximateOnly && !options.allowApproximate )
                    {
                        ++result.approximateCandidates;
                        continue;
                    }
                    any = true;
                    admitted.push_back(&insertion);
                }
                if ( !any && blocking == nullptr )
                {
                    blocking = &issue;
                }
            }
            result.hasBlockingIssue = blocking != nullptr;
            if ( blocking != nullptr )
            {
                result.blockingFirst = blocking->first;
                result.blockingSecond = blocking->second;
            }
            if ( report.issues.empty() )
            {
                break;
            }
            if ( blocking != nullptr && !options.allowRemaining )
            {
                return stop(SeamConformStatus::Unconformable);
            }
            if ( admitted.empty() )
            {
                // allowRemaining: nothing admitted is left to insert.
                break;
            }

            // One inspection serves every candidate whose target surface is
            // still as inspected. The rest wait for the next inspection, which
            // also finds the junctions these insertions expose on neighbours.
            PassSurfaces surfaces(candidate);
            for ( const SealedSeamInsertion* const chosen : admitted )
            {
                // A complete report only names index-valid surfaces and edges.
                const SurfaceRef target = chosen->target.surface;
                if ( surfaces.changed(target) )
                {
                    continue;
                }
                if ( result.insertions.size() >= options.maxInsertions )
                {
                    return stop(SeamConformStatus::BudgetExceeded);
                }
                if ( !applied.insert(appliedKey(*chosen)).second )
                {
                    return refuseInsertion(*chosen, SeamConformStatus::NoProgress);
                }

                const std::size_t edge = chosen->target.edge;
                const TVector donor = chosen->point;
                const Sector& sector = candidate.sectors[static_cast<std::size_t>(target.sector)];
                const Surface& surface = sector.surfaces[static_cast<std::size_t>(target.surface)];
                const std::size_t corners = surface.vertices.size();
                if ( edge >= corners || corners < 3 )
                {
                    return refuseInsertion(*chosen, SeamConformStatus::InsertionFailed);
                }
                const Vertex& from = sector.vertices[static_cast<std::size_t>(surface.vertices[edge])];
                const Vertex& to = sector.vertices[static_cast<std::size_t>(surface.vertices[(edge + 1) % corners])];
                const TVector direction{ to.x - from.x, to.y - from.y, to.z - from.z };
                const double length = std::sqrt(direction.x * direction.x + direction.y * direction.y
                    + direction.z * direction.z);
                if ( !(length > 0.0) || !std::isfinite(length) )
                {
                    return refuseInsertion(*chosen, SeamConformStatus::InsertionFailed);
                }
                // The plane through the donor across the edge: for an
                // axis-aligned edge its normal is exactly a unit axis.
                const TVector normal{ direction.x / length, direction.y / length, direction.z / length };
                for ( std::size_t s = 0; s < candidate.sectors.size(); ++s )
                {
                    firstNew[s] = candidate.sectors[s].vertices.size();
                }
                if ( !levelCleaveEdge(candidate, target, static_cast<std::int32_t>(edge), normal,
                         donor.x, donor.y, donor.z) )
                {
                    return refuseInsertion(*chosen, SeamConformStatus::InsertionFailed);
                }
                if ( !surfaces.update(candidate) )
                {
                    return refuseInsertion(*chosen, SeamConformStatus::InsertionFailed);
                }
                Sector& changedSector = candidate.sectors[static_cast<std::size_t>(target.sector)];
                const Surface& changed = changedSector.surfaces[static_cast<std::size_t>(target.surface)];
                if ( changed.vertices.size() != corners + 1 )
                {
                    return refuseInsertion(*chosen, SeamConformStatus::InsertionFailed);
                }
                const std::int32_t insertedIndex = changed.vertices[edge + 1];
                if ( insertedIndex < 0 || static_cast<std::size_t>(insertedIndex) >= changedSector.vertices.size() )
                {
                    return refuseInsertion(*chosen, SeamConformStatus::InsertionFailed);
                }
                const Vertex computedVertex = changedSector.vertices[static_cast<std::size_t>(insertedIndex)];
                const TVector computed{ computedVertex.x, computedVertex.y, computedVertex.z };
                double deviation = std::sqrt((computed.x - donor.x) * (computed.x - donor.x)
                    + (computed.y - donor.y) * (computed.y - donor.y)
                    + (computed.z - donor.z) * (computed.z - donor.z));
                // Rounding-sized differences are removed so both sides of the
                // seam hold one coordinate. A certified candidate that lands
                // further away than rounding explains is not the insertion
                // that was certified, and is refused rather than reported as
                // exact.
                const double scale = std::max({ 1.0, std::abs(donor.x), std::abs(donor.y), std::abs(donor.z) });
                const bool appended = static_cast<std::size_t>(insertedIndex)
                    >= firstNew[static_cast<std::size_t>(target.sector)];
                if ( appended && deviation > 0.0 && deviation <= 1e-9 * scale )
                {
                    snapToDonor(candidate, firstNew, computed, donor);
                    deviation = 0.0;
                }
                if ( chosen->kind == SealedSeamCandidateKind::ExactOnEdge && deviation != 0.0 )
                {
                    return refuseInsertion(*chosen, SeamConformStatus::InsertionFailed);
                }
                result.insertions.push_back(SeamConformInsertion{
                    chosen->target, chosen->donor, donor, chosen->kind, deviation });
            }
        }
        if ( !result.insertions.empty() )
        {
            // A linked face can already have extra subdivisions. Preserve
            // exact agreement wherever the input had it, including cycles.
            for ( std::size_t s = 0; s < level.sectors.size(); ++s )
            {
                const auto& faces = level.sectors[s].surfaces;
                for ( std::size_t f = 0; f < faces.size(); ++f )
                {
                    const auto& face = faces[f];
                    if ( !face.adjoin || face.vertices.size() == candidate.sectors[s].surfaces[f].vertices.size() )
                    {
                        continue;
                    }
                    const SurfaceRef ref{static_cast<std::int32_t>(s), static_cast<std::int32_t>(f)};
                    if ( levelOpeningLink(level, ref) == OpeningLink::Paired && !openingStandsAlone(level, ref)
                        && mirroredOutline(level, ref, *face.adjoin) && !mirroredOutline(candidate, ref, *face.adjoin) )
                    {
                        result.hasBlockingIssue = true;
                        result.blockingFirst = ref;
                        result.blockingSecond = *face.adjoin;
                        return stop(SeamConformStatus::InsertionFailed);
                    }
                }
            }
            level = std::move(candidate);
        }
        result.status = SeamConformStatus::Complete;
        return result;
    }
    catch ( const std::bad_alloc& )
    {
        result.status = SeamConformStatus::AllocationFailure;
    }
    catch ( ... )
    {
        result.status = SeamConformStatus::InsertionFailed;
    }
    result.insertionsBeforeStop = result.insertions.size();
    result.insertions.clear();
    return result;
}

} // namespace sed::level
