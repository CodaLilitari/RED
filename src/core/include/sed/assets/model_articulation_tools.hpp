#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "sed/assets/3do.hpp"
#include "sed/assets/key.hpp"
#include "sed/assets/mat_palette_check.hpp"
#include "sed/assets/model_parsec_lint.hpp"
#include "sed/assets/pup.hpp"
#include "sed/level.hpp"

namespace sed::assets
{

inline constexpr std::size_t kRetailPuppetMaxHierarchyNodes = 64;

/** Paired animation filename and parsed KEY data for multi-clip rig analysis and companion splitting. */
struct NamedKeyFile
{
    std::string name{};
    KeyFile key{};
};

struct JointSeamAuditOptions
{
    /** Number of azimuthal viewing directions around each parent-child limb axis. */
    std::int32_t azimuthalRayCount{ 16 };
    /** Axial samples along the parent-to-child neighborhood per sightline column. */
    std::int32_t axialSampleCount{ 32 };
    /** Lateral columns across the joint cross-section per azimuth. */
    std::int32_t lateralColumnCount{ 5 };
    /** Frame step when scanning KEY timelines. */
    double frameStep{ 1.0 };
    /** Include the final wrap pose up to frame == FRAMES (catching end-of-cycle limb pull-out). */
    bool toEnd{ true };
    /** Also test the un-animated 3DO rest pose. */
    bool includeBindPose{ true };
    /** Minimum contiguous axial daylight opening (in JKU) flagged as a seam gap. */
    double minGapWidth{ 1e-3 };
};

struct JointSeamFinding
{
    std::int32_t parentNode{ -1 };
    std::int32_t childNode{ -1 };
    std::string parentNodeName{};
    std::string childNodeName{};
    std::string keyName{};
    double worstFrame{ 0.0 };
    double maxGapWidth{ 0.0 };
    std::int32_t openAzimuthCount{ 0 };
    TVector worstGapWorldPos{};
};

struct JointSeamAuditReport
{
    std::size_t jointsInspected{};
    std::size_t posesEvaluated{};
    std::vector<JointSeamFinding> findings{};

    [[nodiscard]] bool hasGaps() const noexcept { return !findings.empty(); }
};

struct JointPlugOptions
{
    /** Radial polygon sides for the convex socket filler cap (4..16). */
    std::int32_t sides{ 8 };
    /** Radial socket cap radius in JKU; <= 0 auto-estimates from child cap cross-section. */
    double radius{ 0.0 };
    /** Axial half-extent in JKU bridging parent socket into child cap; <= 0 auto-estimates. */
    double halfDepth{ 0.0 };
    /** Optional material slot on the model; -1 reuses parent mesh's dominant material. */
    std::int32_t materialIndex{ -1 };
};

struct JointPlugReceipt
{
    std::int32_t parentNode{ -1 };
    std::int32_t childNode{ -1 };
    std::int32_t meshIndex{ -1 };
    std::size_t addedVertices{};
    std::size_t addedFaces{};
    TVector localCenter{};
    double radius{};
    double halfDepth{};
};

struct ActorStanceReceipt
{
    double previousInsertOffsetZ{};
    double newInsertOffsetZ{};
    double rootShiftZ{};
    std::size_t shiftedRootNodes{};
    std::size_t shiftedKeyEntries{};
};

struct CompanionSplitOptions
{
    /** Retail sithPuppet hard limit is 64 HNodes per animated 3DO. */
    std::size_t maxNodesPerPart{ kRetailPuppetMaxHierarchyNodes };
    /** Base stem used to name primary/companion 3DO, PUP, TPL, and sync COG assets. */
    std::string baseName{ "actor" };
    /** Parent template inherited by generated primary and companion templates. */
    std::string primaryTemplateParent{ "_actor" };
    std::string companionTemplateParent{ "_decor" };
    /** AttachThingToThingEx flags (0x8 syncs physics/orientation without double-moving). */
    std::uint32_t attachFlags{ 0x8u };
    /** Optional 24-cube-turn Euler rest-frame stabilization for near-90-deg pitch tracks. */
    bool stabilizeGimbalLock{ false };
    double minGimbalClearanceDeg{ 5.0 };
};

struct SerializedKeyAsset
{
    std::string name{};
    KeyFile key{};
    std::string keyText{};
};

struct CompanionModelPart
{
    std::string modelName{};
    std::string pupName{};
    std::string templateName{};
    Model3do model{};
    std::string model3doText{};
    PupFile pup{};
    std::string pupText{};
    std::vector<SerializedKeyAsset> keys{};
    /** Maps original model node index -> node index in `model.nodes`, or -1 if absent. */
    std::vector<std::int32_t> originalToPartNode{};
    /** Original node indices whose meshes are owned and drawn by this part. */
    std::vector<std::int32_t> ownedOriginalNodes{};
};

struct CompanionModelBundle
{
    CompanionModelPart primary{};
    std::vector<CompanionModelPart> companions{};
    std::vector<ThingTemplate> templates{};
    std::string templatesText{};
    std::string syncCogName{};
    std::string syncCogText{};
    double minPitchClearanceFromGimbalDeg{ 90.0 };
    std::size_t stabilizedNodes{};
};

/** Evaluates posed HNode joint transforms (Rz(yaw)*Rx(pitch)*Ry(roll)) at `frame`. */
[[nodiscard]] std::vector<TMatrix43> evaluatePosedModelMeshMatrices(
    const Model3do& model,
    const KeyFile* key = nullptr,
    double frame = 0.0,
    bool loopWrap = false);

/**
 * Scans every articulated parent-child mesh joint across bind pose and `keys`
 * (including `toEnd` wrap frames) with azimuthal orthographic sightline rays to
 * detect daylight slits where child motion pulls a limb cap clear of its socket.
 */
[[nodiscard]] JointSeamAuditReport auditModelJointSeams(
    const Model3do& model,
    std::span<const NamedKeyFile> keys,
    const JointSeamAuditOptions& options = {});

/**
 * Appends a low-poly convex socket filler cap to `parentNode`'s mesh centered on
 * `childNode`'s joint pivot, refusing cleanly if `rdModel3_Load`'s hard <= 512
 * vertices or <= 512 faces per mesh cap would be exceeded.
 */
[[nodiscard]] Result<JointPlugReceipt> insertJointSeatFillerPlug(
    Model3do& model,
    std::int32_t parentNode,
    std::int32_t childNode,
    const JointPlugOptions& options = {});

/**
 * Sets `model.insertOffset.z = standHeight` and shifts root HNodes and root KEY
 * track entries by `-deltaZ` so world-space posed vertices remain invariant while
 * actor feet contact the floor cleanly.
 */
[[nodiscard]] Result<ActorStanceReceipt> reanchorActorOriginToFloor(
    Model3do& model,
    std::span<KeyFile> keys,
    double standHeight);

/**
 * Audits 3DO HIERARCHYDEF link integrity (root invariants, parent bounds/cycles,
 * firstChild/nextSibling/numChildren reconstruction consistency, >64-node retail
 * puppet ceiling, and gimbal-lock proximity).
 */
[[nodiscard]] std::vector<ModelParsecIssue> auditModel3doHierarchyLinks(
    const Model3do& model);

/**
 * Splits a >64-HNode articulated 3DO into a primary body (<=64 nodes, retaining
 * KEY markers) plus companion 3DOs (<=64 nodes each, duplicating ancestor carrier
 * HNodes and exact KEY tracks), emitting synchronized `.pup`, `.tpl`, and a
 * `compileCog`-verified `AttachThingToThingEx` composite `.cog`.
 */
[[nodiscard]] Result<CompanionModelBundle> splitCompanionModel3do(
    const Model3do& model,
    const PupFile* pup,
    std::span<const NamedKeyFile> keys,
    const CompanionSplitOptions& options = {});

} // namespace sed::assets
