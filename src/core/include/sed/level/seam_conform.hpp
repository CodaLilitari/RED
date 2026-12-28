#pragma once

#include <cstddef>
#include <vector>

#include "sed/level.hpp"
#include "sed/level/sealed_seams.hpp"

namespace sed::level
{

/** Why a conform pass stopped. Only Complete changes the Level. */
enum class SeamConformStatus
{
    /** Every insertion was made; with `allowRemaining` issues may be left. */
    Complete,
    /** The inspector could not finish; nothing it found is acted on. */
    InspectionIncomplete,
    /** An issue is left that no admitted insertion candidate resolves. */
    Unconformable,
    /** More insertions were needed than `maxInsertions` allows. */
    BudgetExceeded,
    /** The core edge insertion refused a candidate. */
    InsertionFailed,
    /** An inserted candidate was reported again: the pass would not end. */
    NoProgress,
    AllocationFailure,
};

struct SeamConformOptions
{
    /** Edge vertices one call may insert. */
    std::size_t maxInsertions{ 1024 };
    /**
     * Admit candidates the inspector could not certify as lying exactly on
     * their target edge (edges that are not axis-aligned). Their vertex is
     * placed at the foot of the donor on the edge, so the donor and the new
     * corner can differ by up to the inspector's 0.002 contact distance.
     */
    bool allowApproximate{ false };
    /**
     * Make the admitted insertions and report what is left instead of
     * refusing the whole pass when some issue cannot be resolved.
     */
    bool allowRemaining{ false };
    SealedSeamLimits limits{};
};

struct SeamConformInsertion
{
    /** The surface and directed edge that received the corner. */
    SealedSeamEdge target{};
    /** The donor corner whose position the new corner takes. */
    VertexRef donor{};
    TVector point{};
    SealedSeamCandidateKind kind{ SealedSeamCandidateKind::ExactOnEdge };
    /** Distance between the donor and the inserted corner (0 when exact). */
    double deviation{};
};

struct SeamConformResult
{
    SeamConformStatus status{ SeamConformStatus::Complete };
    SealedSeamStatus inspection{ SealedSeamStatus::NotImplemented };
    /** The corners inserted; empty unless the pass completed. */
    std::vector<SeamConformInsertion> insertions{};
    /** Insertions a refused pass had made on its discarded working copy. */
    std::size_t insertionsBeforeStop{};
    /** Sealed-seam inspections the pass ran, the last one included. */
    std::size_t inspections{};
    /** Sealed-seam issues before the pass and when it stopped. */
    std::size_t issuesBefore{};
    std::size_t issuesRemaining{};
    /** Candidates that were not admitted, by reason, when it stopped. */
    std::size_t ambiguousCandidates{};
    std::size_t approximateCandidates{};
    /** The first issue that stopped the pass, when one did. */
    bool hasBlockingIssue{ false };
    SurfaceRef blockingFirst{};
    SurfaceRef blockingSecond{};

    [[nodiscard]] bool succeeded() const noexcept
    {
        return status == SeamConformStatus::Complete;
    }
};

/**
 * Resolves sealed-seam T-junctions by giving each target edge the corner its
 * neighbour already has there.
 *
 * Each pass calls inspectSealedSeams and inserts each admitted candidate, in report order,
 * whose target surface has not gained a corner since that inspection. The
 * insertion is levelCleaveEdge, which also gives the corner to the same-sector
 * faces sharing the edge and to all connected mirrors. Each face interpolates
 * its own texture coordinates and baked light. The next inspection accounts
 * for newly exposed contacts. No surface is split or renumbered, so placed
 * COGs keep their targets. An exact insertion takes the donor's coordinates
 * bit for bit. An approximate one (only with `allowApproximate`) projects
 * the donor onto the edge. Only newly created vertices can be rounded to
 * the donor. The pass refuses to separate previously matching portal
 * outlines and never uses ambiguous candidates.
 *
 * Failure-atomic: unless the result is Complete the Level is unchanged. A
 * Complete result leaves no sealed-seam issue, except with `allowRemaining`,
 * where `issuesRemaining` counts what the admitted candidates could not fix.
 * Like the inspector, this certifies nothing about closure, convexity or
 * engine behaviour; callers run their usual validation afterwards.
 */
[[nodiscard]] SeamConformResult levelConformSealedSeams(
    Level& level, const SeamConformOptions& options = {}) noexcept;

} // namespace sed::level
