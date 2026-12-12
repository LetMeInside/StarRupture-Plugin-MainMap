// Presents six retained composite assignments as cropped images inside native terrain segments.
// Segment associations control native fog visibility and remain leased through admitted withdrawal and retirement.
#include "BuildingMapPresentation.h"

#include "ChimeraUI_classes.hpp"
#include "Config/Config.h"
#include "CoreUObject_classes.hpp"
#include "Engine_classes.hpp"
#include "MaterialProof.h"
#include "SlateCore_structs.hpp"
#include "UMG_classes.hpp"
#include "plugin_helpers.h"

#include <cmath>
#include <limits>
#include <new>
#include <utility>
#include <algorithm>
#include "Native/RuntimeLayout.h"

namespace MainMapBuildingMap
{
    /** Returns a process-lifetime owner so rejected UObject releases remain retryable. */
    BuildingMapPresentation& BuildingMapPresentation::SharedOwner() noexcept
    {
        alignas(BuildingMapPresentation) static std::uint8_t storage[sizeof(BuildingMapPresentation)]{};
        static BuildingMapPresentation* presentation = ::new (storage) BuildingMapPresentation();
        return *presentation;
    }

    /** Withdraws stale grid publications before Stage 3D-C can clear or redraw their target textures. */
    bool BuildingMapPresentation::PrepareGridUpdateShared(std::uint64_t sessionEpoch,
        const std::array<BuildingMapGridPlanner::SlotAssignment,
            BuildingMapGridPlanner::kPhysicalSlotCount>& assignments,
        bool sourceSnapshotCurrent) noexcept
    {
        return SharedOwner().PrepareGridUpdate(sessionEpoch, assignments, sourceSnapshotCurrent);
    }

    /** Publishes eligible composites after reconciling changed segment and target bounds. */
    bool BuildingMapPresentation::UpdateGridShared(
        const MainMapBuildingLayer::ConsumerContext& context,
        SDK::UCanvasPanel* canvas,
        SDK::UWidgetTree* tree,
        const std::array<BuildingMapTarget::CompositeTargetInfo,
            BuildingMapGridPlanner::kPhysicalSlotCount>& targets,
        bool sourceSnapshotCurrent, bool materialResourcesReady)
    {
        return SharedOwner().UpdateGrid(context, canvas, tree, targets,
            sourceSnapshotCurrent, materialResourcesReady);
    }

    /** Maintains only the native fog preference while the building overlay is disabled. */
    bool BuildingMapPresentation::UpdateNativeFogShared(
        const MainMapBuildingLayer::ConsumerContext& context,
        SDK::UCanvasPanel* canvas, SDK::UWidgetTree* tree)
    {
        return SharedOwner().UpdateNativeFog(context, canvas, tree);
    }

#if defined(_DEBUG)
    /** Samples the process-lifetime presentation owner after native menu work. */
    void BuildingMapPresentation::ReportNativeFogStateShared(const char* phase) noexcept
    {
        if (!MainMapNative::CanOperate() || !MainMapNative::IsGameThread()) return;
        SharedOwner().ReportNativeFogState(phase, -1);
    }
#endif

    /** Detaches owned overlap images and releases the presentation owner through admitted operations. */
    bool BuildingMapPresentation::RetireShared(bool widgetDestructionStarted) noexcept
    {
        return SharedOwner().Retire(widgetDestructionStarted);
    }

    /** Creates or updates one retained UI presentation for the current terrain session. */
    bool BuildingMapPresentation::Update(const MainMapBuildingLayer::ConsumerContext& context,
        SDK::UCanvasPanel* canvas, SDK::UWidgetTree* tree, const SectionTargetInfo& targetInfo,
        bool targetReady, bool materialResourcesReady)
    {
        if (!MainMapNative::CanOperate() || !MainMapNative::IsGameThread() ||
            !context.world || !context.epoch) return false;
        if (epoch_ && epoch_ != context.epoch && !Retire(false)) return false;
        epoch_ = context.epoch;
        if (!targetReady || !targetInfo.Target || !materialResourcesReady)
            return WithdrawTarget();
        if (!canvas || !tree || !EnsureMaterial(context.world, materialResourcesReady) ||
            !EnsureImage(canvas, tree))
        {
            HideImage();
            return false;
        }
        if (!ValidateAttachment(canvas, tree))
        {
            HideImage();
            return false;
        }
        SDK::FVector2D position{};
        SDK::FVector2D size{};
        if (!MapSectionGeometry(context, canvas, targetInfo, position, size))
        {
            HideImage();
            return false;
        }
        return SynchronizeTarget(targetInfo, position, size);
    }

    /** Retires stale slots before composition and preserves matching clean publications. */
    bool BuildingMapPresentation::PrepareGridUpdate(std::uint64_t sessionEpoch,
        const std::array<BuildingMapGridPlanner::SlotAssignment,
            BuildingMapGridPlanner::kPhysicalSlotCount>& assignments,
        bool sourceSnapshotCurrent) noexcept
    {
        if (!MainMapNative::CanOperate() || !MainMapNative::IsGameThread() || !sessionEpoch) return false;
        if (epoch_ && epoch_ != sessionEpoch && !Retire(false)) return false;
        epoch_ = sessionEpoch;
        for (std::size_t slotIndex = 0; slotIndex < gridSlots_.size(); ++slotIndex)
        {
            const auto& assignment = assignments[slotIndex];
            if (!assignment.IsAssigned)
            {
                if (!WithdrawGridSlot(slotIndex)) return false;
                ReleaseGridSlotTargets(slotIndex);
                continue;
            }
            const GridPresentationSlot& slot = gridSlots_[slotIndex];
            const bool assignmentChanged = slot.HasPublication &&
                (slot.SessionEpoch != assignment.SessionEpoch ||
                    slot.AssignmentGeneration != assignment.AssignmentGeneration ||
                    slot.Tile.GroupingN != assignment.Tile.GroupingN ||
                    slot.Tile.X != assignment.Tile.X || slot.Tile.Y != assignment.Tile.Y);
            if (!sourceSnapshotCurrent || assignment.IsDirty || assignmentChanged)
            {
                if (!WithdrawGridSlot(slotIndex)) return false;
            }
        }
        return true;
    }

    /** Publishes clean composites after reconciling segment associations and changed target bounds. */
    bool BuildingMapPresentation::UpdateGrid(const MainMapBuildingLayer::ConsumerContext& context,
        SDK::UCanvasPanel* canvas,
        SDK::UWidgetTree* tree,
        const std::array<BuildingMapTarget::CompositeTargetInfo,
            BuildingMapGridPlanner::kPhysicalSlotCount>& targets,
        bool sourceSnapshotCurrent, bool materialResourcesReady)
    {
        if (!MainMapNative::CanOperate() || !MainMapNative::IsGameThread() ||
            !context.world || !context.epoch || !canvas || !tree) return false;
        if (epoch_ && epoch_ != context.epoch && !Retire(false)) return false;
        if (lastGridCanvasIdentity_ != 0 &&
            (lastGridCanvasIdentity_ != reinterpret_cast<std::uintptr_t>(canvas) ||
                lastGridTreeIdentity_ != reinterpret_cast<std::uintptr_t>(tree)))
        {
            if (!Retire(false)) return false;
        }
#if defined(_DEBUG)
        _diagnosticSourceSnapshotCurrent = sourceSnapshotCurrent;
#endif
        epoch_ = context.epoch;
        if (!ReconcilePresentationGeometry(context, canvas, tree, targets)) return false;
        if (!sourceSnapshotCurrent || !materialResourcesReady)
        {
            const bool withdrawn = WithdrawAllGridSlots();
            if (withdrawn) ReportGridConsumerCounts();
            return withdrawn;
        }
        if (!EnsureParentForEligibleTargets(context, targets, sourceSnapshotCurrent, materialResourcesReady))
            return false;
        bool succeeded = true;
        for (std::size_t slotIndex = 0; slotIndex < targets.size(); ++slotIndex)
        {
            succeeded = UpdateGridSlot(context, canvas, tree, targets[slotIndex],
                sourceSnapshotCurrent) && succeeded;
        }
        StoreGridAttachmentIdentity(canvas, tree);
        ReportGridConsumerCounts();
        return succeeded;
    }

    /** Validates the current native segment set and applies HideFoW without building work. */
    bool BuildingMapPresentation::UpdateNativeFog(
        const MainMapBuildingLayer::ConsumerContext& context,
        SDK::UCanvasPanel* canvas, SDK::UWidgetTree* tree)
    {
        if (!MainMapNative::CanOperate() || !MainMapNative::IsGameThread() ||
            !context.world || !context.epoch || !canvas || !tree) return false;
        if (epoch_ && epoch_ != context.epoch && !Retire(false)) return false;
        epoch_ = context.epoch;
        if (!ReconcileNativeSegments(context, canvas, tree))
        {
            RestoreNativeFogPresentation();
            return false;
        }
        StoreGridAttachmentIdentity(canvas, tree);
        return ApplyNativeFogPreference(Config::IsHideFoWEnabled());
    }

    /** Reconciles native and overlap geometry, reporting an invalid segment association once per failure period. */
    bool BuildingMapPresentation::ReconcilePresentationGeometry(
        const MainMapBuildingLayer::ConsumerContext& context, SDK::UCanvasPanel* canvas,
        SDK::UWidgetTree* tree,
        const std::array<BuildingMapTarget::CompositeTargetInfo,
            BuildingMapGridPlanner::kPhysicalSlotCount>& targets)
    {
        if (!ReconcileNativeSegments(context, canvas, tree))
        {
            RestoreNativeFogPresentation();
            if (!WithdrawAllGridSlots()) return false;
            if (!nativeAssociationFailureLogged_)
            {
                auto* terrainObject = MainMapLayout::Read(MainMapLayout::OuterPrivate, tree);
                std::int32_t count = -1;
                if (terrainObject && terrainObject->IsA(SDK::UCrUW_MapMenuTerrain::StaticClass()))
                    count = MainMapLayout::Read(MainMapLayout::TerrainSegments,
                        static_cast<SDK::UCrUW_MapMenuTerrain*>(terrainObject)).Num();
                LOG_ERROR("MainMap Building Map: native segment association rejected terrain=%p count=%d segment=%d",
                    terrainObject, count, rejectedSegmentIndex_);
                nativeAssociationFailureLogged_ = true;
            }
            return false;
        }
        nativeAssociationFailureLogged_ = false;
        ApplyNativeFogPreference(Config::IsHideFoWEnabled());
        return ReconcileOverlapGeometry(targets);
    }

    /** Hides and detaches every physical target's consumers before composition eligibility is lost. */
    bool BuildingMapPresentation::WithdrawAllGridSlots() noexcept
    {
        for (std::size_t slotIndex = 0; slotIndex < gridSlots_.size(); ++slotIndex)
            if (!WithdrawGridSlot(slotIndex)) return false;
        return true;
    }

    /** Loads the shared parent material only if a current committed target is eligible for display. */
    bool BuildingMapPresentation::EnsureParentForEligibleTargets(
        const MainMapBuildingLayer::ConsumerContext& context,
        const std::array<BuildingMapTarget::CompositeTargetInfo,
            BuildingMapGridPlanner::kPhysicalSlotCount>& targets,
        bool sourceSnapshotCurrent, bool materialResourcesReady)
    {
        bool hasEligibleTarget = false;
        for (const auto& targetInfo : targets)
            if (IsGridTargetEligible(context, targetInfo, sourceSnapshotCurrent)) hasEligibleTarget = true;
        if (!hasEligibleTarget || EnsureGridParentMaterial(context.world, materialResourcesReady)) return true;
#if defined(_DEBUG)
        for (std::size_t slotIndex = 0; slotIndex < targets.size(); ++slotIndex)
        {
            if (!IsGridTargetEligible(context, targets[slotIndex], sourceSnapshotCurrent)) continue;
            ReportGridFailure(slotIndex, targets[slotIndex].Assignment,
                targets[slotIndex], 7, "presentation-parent-material-failed");
            break;
        }
#endif
        return false;
    }

    /** Associates each live segment with terrain data and validates both untouched native image parents. */
    bool BuildingMapPresentation::ReconcileNativeSegments(
        const MainMapBuildingLayer::ConsumerContext& context,
        SDK::UCanvasPanel* terrainCanvas, SDK::UWidgetTree* terrainTree)
    {
        auto* terrainObject = terrainTree ? MainMapLayout::Read(MainMapLayout::OuterPrivate, terrainTree) : nullptr;
        auto* settings = SDK::UCrMapMenuDevSettings::GetDefaultObj();
        SDK::UCrMapMenuTerrainData* data = settings ? MainMapLayout::Read(MainMapLayout::TerrainData, settings).Get() : nullptr;
        if (!terrainObject || !terrainObject->IsA(SDK::UCrUW_MapMenuTerrain::StaticClass()) ||
            !data || !data->IsA(SDK::UCrMapMenuTerrainData::StaticClass())) return false;
        auto* terrain = static_cast<SDK::UCrUW_MapMenuTerrain*>(terrainObject);
        const auto& terrainOrigin = MainMapLayout::Read(MainMapLayout::MapTerrainTopLeftPivotPoint, data);
        const auto& terrainSize = MainMapLayout::Read(MainMapLayout::MapTerrainSegmentSize, data);
        const double originX = MainMapLayout::Read(MainMapLayout::Vector3fX, &terrainOrigin);
        const double originY = MainMapLayout::Read(MainMapLayout::Vector3fY, &terrainOrigin);
        const double segmentWidth = MainMapLayout::Read(MainMapLayout::Vector3fX, &terrainSize);
        const double segmentHeight = MainMapLayout::Read(MainMapLayout::Vector3fY, &terrainSize);
        if (MainMapLayout::Read(MainMapLayout::UserWidgetTree, terrain) != terrainTree || MainMapLayout::Read(MainMapLayout::CanvasPanelTerrain, terrain) != terrainCanvas ||
            MainMapLayout::Read(MainMapLayout::TerrainSegmentsData, data).Num() != MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain).Num() ||
            MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain).Num() <= 0 || MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain).Num() > 36 ||
            context.epoch != epoch_ || context.originX != originX || context.originY != originY ||
            !std::isfinite(originX) || !std::isfinite(originY) || segmentWidth <= 0 || segmentHeight <= 0)
            return false;
        if (AreNativeSegmentAssociationsCurrent(terrain, data, terrainTree, context,
            originX, originY, segmentWidth, segmentHeight))
        {
#if defined(_DEBUG)
            if (!_nativeAssociationReuseLogged)
            {
                LOG_INFO("MainMap diagnostics: native segment associations reused epoch=%llu count=%llu terrain=%p tree=%p canvas=%p",
                    static_cast<unsigned long long>(context.epoch),
                    static_cast<unsigned long long>(nativeSegments_.size()), terrain,
                    terrainTree, terrainCanvas);
                _nativeAssociationReuseLogged = true;
            }
#endif
            return true;
        }
#if defined(_DEBUG)
        _nativeAssociationReuseLogged = false;
#endif
        rejectedSegmentIndex_ = -1;
        if (!RetireNativeSegmentAssociations()) return false;
        nativeSegments_.reserve(static_cast<std::size_t>(MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain).Num()));
        for (std::int32_t i = 0; i < MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain).Num(); ++i)
        {
            auto* segment = MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain)[i];
            if (!segment || !TryAssociateNativeSegment(segment, terrainCanvas, data,
                originX, originY, segmentWidth, segmentHeight, nativeSegments_))
            {
                rejectedSegmentIndex_ = i;
                return false;
            }
        }
        for (auto& overlap : overlapImages_) overlap.geometryReady = false;
        nativeSegmentWidth_ = segmentWidth;
        nativeSegmentHeight_ = segmentHeight;
        overlapGeometryReady_ = false;
        rejectedSegmentIndex_ = -1;
        LOG_INFO("MainMap Building Map: native segment associations=%llu",
            static_cast<unsigned long long>(nativeSegments_.size()));
#if defined(_DEBUG)
        LOG_INFO("MainMap diagnostics: native segment associations replaced epoch=%llu count=%llu terrain=%p tree=%p canvas=%p",
            static_cast<unsigned long long>(context.epoch),
            static_cast<unsigned long long>(nativeSegments_.size()), terrain,
            terrainTree, terrainCanvas);
#endif
        return true;
    }

    /** Reuses the cached association only while every native segment and its two original images remain linked. */
    bool BuildingMapPresentation::AreNativeSegmentAssociationsCurrent(
        SDK::UCrUW_MapMenuTerrain* terrain, SDK::UCrMapMenuTerrainData* data,
        SDK::UWidgetTree* tree, const MainMapBuildingLayer::ConsumerContext& context,
        double originX, double originY, double segmentWidth, double segmentHeight) const
    {
        if (nativeSegments_.size() != static_cast<std::size_t>(MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain).Num()) ||
            lastGridTreeIdentity_ != reinterpret_cast<std::uintptr_t>(tree) ||
            context.originX != originX || context.originY != originY ||
            nativeSegmentWidth_ != segmentWidth || nativeSegmentHeight_ != segmentHeight) return false;
        for (std::int32_t i = 0; i < MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain).Num(); ++i)
        {
            auto* segment = MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain)[i];
            const NativeSegmentAssociation* associationForSegment = nullptr;
            for (const auto& association : nativeSegments_)
                if (association.segment.Get() == segment) associationForSegment = &association;
            if (!associationForSegment || !segment || !MainMapLayout::Read(MainMapLayout::ImageTerrain, segment) || !MainMapLayout::Read(MainMapLayout::ImageFow, segment) ||
                !MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)) || !MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageFow, segment)) ||
                !MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageTerrain, segment))->IsA(SDK::UCanvasPanelSlot::StaticClass()) ||
                !MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageFow, segment))->IsA(SDK::UCanvasPanelSlot::StaticClass()) ||
                MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)->GetParent() != MainMapLayout::Read(MainMapLayout::ImageFow, segment)->GetParent() ||
                !MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)->GetParent() ||
                !MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)->GetParent()->IsA(SDK::UCanvasPanel::StaticClass()) ||
                segment->GetParent() != MainMapLayout::Read(MainMapLayout::CanvasPanelTerrain, terrain)) return false;
            if (associationForSegment->canvas.Get() != MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)->GetParent()) return false;
            if (associationForSegment->terrainImage.Get() != MainMapLayout::Read(MainMapLayout::ImageTerrain, segment) ||
                associationForSegment->fogImage.Get() != MainMapLayout::Read(MainMapLayout::ImageFow, segment) ||
                associationForSegment->segmentTree.Get() != MainMapLayout::Read(MainMapLayout::UserWidgetTree, segment) ||
                associationForSegment->segmentSlot.Get() != MainMapLayout::Read(MainMapLayout::WidgetSlot, segment) ||
                associationForSegment->terrainImageSlot.Get() != MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)) ||
                associationForSegment->fogImageSlot.Get() != MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageFow, segment))) return false;
            if (!MainMapLayout::Read(MainMapLayout::WidgetSlot, segment) || !MainMapLayout::Read(MainMapLayout::WidgetSlot, segment)->IsA(SDK::UCanvasPanelSlot::StaticClass())) return false;
            auto* segmentSlot = static_cast<SDK::UCanvasPanelSlot*>(MainMapLayout::Read(MainMapLayout::WidgetSlot, segment));
            const auto position = segmentSlot->GetPosition();
            const auto size = segmentSlot->GetSize();
            const double gridX = associationForSegment->gridX * segmentWidth;
            const double gridY = associationForSegment->gridY * segmentHeight;
            const bool slotMatchesData = std::abs(MainMapLayout::X(position) - gridX) <= 0.01 &&
                std::abs(MainMapLayout::Y(position) - gridY) <= 0.01 &&
                std::abs(MainMapLayout::X(size) - segmentWidth) <= 0.01 &&
                std::abs(MainMapLayout::Y(size) - segmentHeight) <= 0.01;
            if (!slotMatchesData) return false;
        }
        return MainMapLayout::Read(MainMapLayout::TerrainSegmentsData, data).Num() == MainMapLayout::Read(MainMapLayout::TerrainSegments, terrain).Num();
    }

    /** Withdraws all target consumers and retires only owned images before a segment tree is replaced. */
    bool BuildingMapPresentation::RetireNativeSegmentAssociations() noexcept
    {
        if (nativeSegments_.empty()) return true;
        for (std::size_t slotIndex = 0; slotIndex < gridSlots_.size(); ++slotIndex)
            if (!WithdrawGridSlot(slotIndex)) return false;
        for (auto& overlap : overlapImages_)
        {
            auto* image = static_cast<SDK::UImage*>(overlap.image.Get());
            if (image)
            {
                image->SetVisibility(SDK::ESlateVisibility::Collapsed);
                image->SetBrushFromMaterial(nullptr);
                if (image->GetVisibility() != SDK::ESlateVisibility::Collapsed || MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))
                    return false;
                if (image->GetParent() && !image->GetParent()->RemoveChild(image)) return false;
                if (MainMapLayout::Read(MainMapLayout::WidgetSlot, image) || image->GetParent()) return false;
            }
            if (!overlap.image.Reset() || !overlap.outerTree.Reset() || !overlap.canvas.Reset()) return false;
        }
        if (!ReleaseNativeSegmentAssociations()) return false;
        for (auto& slot : gridSlots_) slot.overlapMembers.clear();
        overlapGeometryReady_ = false;
        return true;
    }

    /** Releases each retained native object explicitly so rejected releases stay retryable. */
    bool BuildingMapPresentation::ReleaseNativeSegmentAssociations() noexcept
    {
        if (!RestoreNativeFogPresentation()) return false;
        for (auto& association : nativeSegments_)
        {
            if (!association.terrainImage.Reset() || !association.fogImage.Reset() ||
                !association.terrainImageSlot.Reset() || !association.fogImageSlot.Reset() ||
                !association.segmentSlot.Reset() || !association.canvas.Reset() ||
                !association.segmentTree.Reset() ||
                !association.segment.Reset()) return false;
        }
        nativeSegments_.clear();
        nativeFogPreferenceObserved_ = false;
        return true;
    }

    /** Applies HideFoW to validated images and reconciles native visibility changes. */
    bool BuildingMapPresentation::ApplyNativeFogPreference(bool hideFog) noexcept
    {
        if (!MainMapNative::CanOperate() || !MainMapNative::IsGameThread()) return false;
        const bool preferenceWasApplied = nativeFogPreferenceObserved_ && nativeFogPreference_;
        if (nativeFogPreferenceObserved_ && !nativeFogPreference_ && !hideFog) return true;
        if (!hideFog)
        {
            if (!RestoreNativeFogPresentation()) return false;
            nativeFogPreference_ = false;
            nativeFogPreferenceObserved_ = true;
            return true;
        }

#if defined(_DEBUG)
        ReportNativeFogState("before-hide-application", -1);
#endif

        for (auto& association : nativeSegments_)
        {
            auto* object = association.fogImage.Get();
            if (!IsLiveNativeFogImage(object))
            {
#if defined(_DEBUG)
                ReportNativeFogState("hide-application-failed", 0);
#endif
                return false;
            }
            auto* image = static_cast<SDK::UImage*>(object);
            if (!association.hasOriginalFogVisibility)
            {
                association.originalFogVisibility = image->GetVisibility();
                association.hasOriginalFogVisibility = true;
            }
            if (image->GetVisibility() != SDK::ESlateVisibility::Hidden)
                image->SetVisibility(SDK::ESlateVisibility::Hidden);
            if (image->GetVisibility() != SDK::ESlateVisibility::Hidden)
            {
#if defined(_DEBUG)
                ReportNativeFogState("hide-application-failed", 0);
#endif
                return false;
            }
        }
        nativeFogPreference_ = true;
        nativeFogPreferenceObserved_ = true;
        if (!preferenceWasApplied)
        {
            LOG_INFO("MainMap: HideFoW=true applied to native fog images count=%llu",
                static_cast<unsigned long long>(nativeSegments_.size()));
        }
#if defined(_DEBUG)
        ReportNativeFogState("after-hide-application", 1);
#endif
        return true;
    }

#if defined(_DEBUG)
    /** Reports associated fog-image identities and visibility only after an observed change. */
    void BuildingMapPresentation::ReportNativeFogState(const char* phase, int applyResult) noexcept
    {
        std::uint64_t identityHash = 1469598103934665603ull;
        std::size_t visibleCount = 0;
        std::size_t hiddenCount = 0;
        for (const auto& association : nativeSegments_)
        {
            auto* object = association.fogImage.Get();
            const auto identity = reinterpret_cast<std::uintptr_t>(object);
            identityHash ^= static_cast<std::uint64_t>(identity);
            identityHash *= 1099511628211ull;
            if (!IsLiveNativeFogImage(object)) continue;
            const auto visibility = static_cast<SDK::UImage*>(object)->GetVisibility();
            if (visibility == SDK::ESlateVisibility::Hidden) ++hiddenCount;
            else ++visibleCount;
        }
        const bool visibilityChanged = !_hasFogDiagnosticSample || identityHash != _lastFogIdentityHash ||
            visibleCount != _lastFogVisibleCount || hiddenCount != _lastFogHiddenCount;
        const bool resultChanged = applyResult >= 0 &&
            (!_hasFogApplyResult || applyResult != _lastFogApplyResult);
        if (!visibilityChanged && !resultChanged) return;
        LOG_INFO("MainMap diagnostics: fog state phase=%s epoch=%llu segments=%llu identityHash=%016llX visible=%llu hidden=%llu hidePreference=%u applyResult=%d",
            phase, static_cast<unsigned long long>(epoch_),
            static_cast<unsigned long long>(nativeSegments_.size()),
            static_cast<unsigned long long>(identityHash),
            static_cast<unsigned long long>(visibleCount),
            static_cast<unsigned long long>(hiddenCount),
            static_cast<unsigned>(nativeFogPreference_), applyResult);
        for (std::size_t index = 0; index < nativeSegments_.size(); ++index)
        {
            const auto& association = nativeSegments_[index];
            auto* object = association.fogImage.Get();
            if (!IsLiveNativeFogImage(object)) continue;
            auto* image = static_cast<SDK::UImage*>(object);
            LOG_INFO("MainMap diagnostics: fog image index=%llu image=%p segment=%p visibility=%u originalRecorded=%u originalVisibility=%u",
                static_cast<unsigned long long>(index), object, association.segment.Get(),
                static_cast<unsigned>(image->GetVisibility()),
                static_cast<unsigned>(association.hasOriginalFogVisibility),
                static_cast<unsigned>(association.originalFogVisibility));
        }
        _lastFogIdentityHash = identityHash;
        _lastFogVisibleCount = visibleCount;
        _lastFogHiddenCount = hiddenCount;
        _hasFogDiagnosticSample = true;
        if (applyResult >= 0)
        {
            _lastFogApplyResult = applyResult;
            _hasFogApplyResult = true;
        }
    }
#endif

    /** Restores every still-live fog image without dereferencing destroyed UObjects. */
    bool BuildingMapPresentation::RestoreNativeFogPresentation() noexcept
    {
        if (!MainMapNative::CanOperate() || !MainMapNative::IsGameThread()) return false;
        for (auto& association : nativeSegments_)
        {
            if (!association.hasOriginalFogVisibility) continue;
            auto* object = association.fogImage.Get();
            if (!IsLiveNativeFogImage(object))
            {
                association.hasOriginalFogVisibility = false;
                continue;
            }
            auto* image = static_cast<SDK::UImage*>(object);
            if (image->GetVisibility() != association.originalFogVisibility)
                image->SetVisibility(association.originalFogVisibility);
            if (image->GetVisibility() != association.originalFogVisibility) return false;
            association.hasOriginalFogVisibility = false;
        }
        nativeFogPreference_ = false;
        nativeFogPreferenceObserved_ = false;
        return true;
    }

    /** Confirms a retained fog image is a live UImage before using its typed visibility API. */
    bool BuildingMapPresentation::IsLiveNativeFogImage(SDK::UObject* object) const noexcept
    {
        if (!object) return false;
        const auto invalid = SDK::EObjectFlags::ClassDefaultObject | SDK::EObjectFlags::ArchetypeObject |
            SDK::EObjectFlags::InheritableComponentTemplate | SDK::EObjectFlags::BeginDestroyed |
            SDK::EObjectFlags::FinishDestroyed;
        auto* current = object;
        for (int depth = 0; current && depth < 32; ++depth, current = MainMapLayout::Read(MainMapLayout::OuterPrivate, current))
            if ((static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::ObjectFlags, current)) & static_cast<unsigned>(invalid)) != 0)
                return false;
        if (current) return false;
        return object->IsA(SDK::UImage::StaticClass());
    }

    /** Matches one live segment's actual canvas slot against its native grid record without using array order. */
    bool BuildingMapPresentation::TryAssociateNativeSegment(
        SDK::UCrUW_MapMenuTerrainSegment* segment, SDK::UCanvasPanel* terrainCanvas,
        SDK::UCrMapMenuTerrainData* data, double originX, double originY,
        double segmentWidth, double segmentHeight,
        std::vector<NativeSegmentAssociation>& associations)
    {
        if (!segment->IsA(SDK::UCrUW_MapMenuTerrainSegment::StaticClass()) ||
            !MainMapLayout::Read(MainMapLayout::ImageTerrain, segment) || !MainMapLayout::Read(MainMapLayout::ImageFow, segment) || !MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)) ||
            !MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageFow, segment)) ||
            !MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageTerrain, segment))->IsA(SDK::UCanvasPanelSlot::StaticClass()) ||
            !MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageFow, segment))->IsA(SDK::UCanvasPanelSlot::StaticClass()) ||
            MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)->GetParent() != MainMapLayout::Read(MainMapLayout::ImageFow, segment)->GetParent() ||
            !MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)->GetParent() ||
            !MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)->GetParent()->IsA(SDK::UCanvasPanel::StaticClass()) ||
            segment->GetParent() != terrainCanvas || !MainMapLayout::Read(MainMapLayout::WidgetSlot, segment) ||
            !MainMapLayout::Read(MainMapLayout::WidgetSlot, segment)->IsA(SDK::UCanvasPanelSlot::StaticClass())) return false;
        auto* slot = static_cast<SDK::UCanvasPanelSlot*>(MainMapLayout::Read(MainMapLayout::WidgetSlot, segment));
        const auto position = slot->GetPosition();
        const auto size = slot->GetSize();
        for (std::int32_t i = 0; i < MainMapLayout::Read(MainMapLayout::TerrainSegmentsData, data).Num(); ++i)
        {
            const auto* segmentDataElement = PluginMap::ElementAt(
                MainMapLayout::Read(MainMapLayout::TerrainSegmentsData, data),
                i,
                MainMapLayout::TerrainSegmentDataSize);
            if (!segmentDataElement)
                return false;
            const auto& gridIndex = MainMapLayout::Read(
                MainMapLayout::TerrainSegmentGridIndex,
                segmentDataElement);
            const double expectedX = MainMapLayout::Read(MainMapLayout::IntPointX, &gridIndex) * segmentWidth;
            const double expectedY = MainMapLayout::Read(MainMapLayout::IntPointY, &gridIndex) * segmentHeight;
            if (std::abs(MainMapLayout::X(position) - expectedX) > 0.01 || std::abs(MainMapLayout::Y(position) - expectedY) > 0.01 ||
                std::abs(MainMapLayout::X(size) - segmentWidth) > 0.01 || std::abs(MainMapLayout::Y(size) - segmentHeight) > 0.01) continue;
            return StoreNativeSegmentAssociation(segment, MainMapLayout::Read(MainMapLayout::IntPointX, &gridIndex),
                MainMapLayout::Read(MainMapLayout::IntPointY, &gridIndex), originX, originY, expectedX, expectedY,
                segmentWidth, segmentHeight, associations);
        }
        return false;
    }

    /** Retains the matched native segment and stores its world rectangle from the loaded terrain data. */
    bool BuildingMapPresentation::StoreNativeSegmentAssociation(
        SDK::UCrUW_MapMenuTerrainSegment* segment, std::int32_t gridX, std::int32_t gridY,
        double originX, double originY, double expectedX, double expectedY,
        double segmentWidth, double segmentHeight,
        std::vector<NativeSegmentAssociation>& associations)
    {
        for (const auto& existing : associations)
            if (existing.gridX == gridX && existing.gridY == gridY) return false;
        associations.emplace_back();
        auto& association = associations.back();
        if (!association.segment.Acquire(segment) ||
            !association.segmentTree.Acquire(MainMapLayout::Read(MainMapLayout::UserWidgetTree, segment)) ||
            !association.terrainImage.Acquire(MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)) ||
            !association.fogImage.Acquire(MainMapLayout::Read(MainMapLayout::ImageFow, segment)) ||
            !association.segmentSlot.Acquire(MainMapLayout::Read(MainMapLayout::WidgetSlot, segment)) ||
            !association.terrainImageSlot.Acquire(MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageTerrain, segment))) ||
            !association.fogImageSlot.Acquire(MainMapLayout::Read(MainMapLayout::WidgetSlot, MainMapLayout::Read(MainMapLayout::ImageFow, segment))) ||
            !association.canvas.Acquire(MainMapLayout::Read(MainMapLayout::ImageTerrain, segment)->GetParent())) return false;
        association.gridX = gridX;
        association.gridY = gridY;
        association.bounds = {originX + expectedX * 100.0, originY + expectedY * 100.0,
            originX + (expectedX + segmentWidth) * 100.0,
            originY + (expectedY + segmentHeight) * 100.0};
        return true;
    }

    /** Rebuilds pooled overlap geometry only when segment associations or physical assignments change. */
    bool BuildingMapPresentation::ReconcileOverlapGeometry(
        const std::array<BuildingMapTarget::CompositeTargetInfo,
            BuildingMapGridPlanner::kPhysicalSlotCount>& targets)
    {
        bool changed = !overlapGeometryReady_;
        for (std::size_t slotIndex = 0; slotIndex < targets.size(); ++slotIndex)
        {
            const auto& assignment = targets[slotIndex].Assignment;
            if (assignment.IsAssigned && assignment.PhysicalSlotIndex != slotIndex) return false;
            const bool assigned = assignment.IsAssigned;
            const auto& bounds = assignment.Bounds;
            if (overlapTargetAssigned_[slotIndex] != assigned ||
                (assigned && (overlapTargetBounds_[slotIndex].MinX != bounds.MinX ||
                    overlapTargetBounds_[slotIndex].MinY != bounds.MinY ||
                    overlapTargetBounds_[slotIndex].MaxX != bounds.MaxX ||
                    overlapTargetBounds_[slotIndex].MaxY != bounds.MaxY))) changed = true;
        }
        if (!changed) return true;
        for (std::size_t slotIndex = 0; slotIndex < gridSlots_.size(); ++slotIndex)
            if (gridSlots_[slotIndex].HasPublication && !WithdrawGridSlot(slotIndex)) return false;
        for (auto& slot : gridSlots_) slot.overlapMembers.clear();
        for (auto& overlap : overlapImages_)
        {
            overlap.active = false;
            overlap.geometryReady = false;
            overlap.layoutApplied = false;
        }
        std::size_t poolIndex = 0;
        for (std::size_t slotIndex = 0; slotIndex < targets.size(); ++slotIndex)
        {
            const auto& assignment = targets[slotIndex].Assignment;
            if (assignment.IsAssigned && assignment.PhysicalSlotIndex != slotIndex) return false;
            if (!assignment.IsAssigned) continue;
            if (!AddTargetOverlapMembership(slotIndex, assignment, poolIndex)) return false;
            overlapTargetAssigned_[slotIndex] = true;
            overlapTargetBounds_[slotIndex] = assignment.Bounds;
        }
        for (std::size_t slotIndex = 0; slotIndex < targets.size(); ++slotIndex)
            if (!targets[slotIndex].Assignment.IsAssigned) overlapTargetAssigned_[slotIndex] = false;
        overlapGeometryReady_ = true;
        return true;
    }

    /** Adds each nonempty half-open intersection to the bounded pool and target membership list. */
    bool BuildingMapPresentation::AddTargetOverlapMembership(std::size_t slotIndex,
        const BuildingMapGridPlanner::SlotAssignment& assignment, std::size_t& poolIndex)
    {
        for (std::size_t segmentIndex = 0; segmentIndex < nativeSegments_.size(); ++segmentIndex)
        {
            const auto& segment = nativeSegments_[segmentIndex];
            const double minX = (std::max)(static_cast<double>(assignment.Bounds.MinX), segment.bounds.minX);
            const double minY = (std::max)(static_cast<double>(assignment.Bounds.MinY), segment.bounds.minY);
            const double maxX = (std::min)(static_cast<double>(assignment.Bounds.MaxX), segment.bounds.maxX);
            const double maxY = (std::min)(static_cast<double>(assignment.Bounds.MaxY), segment.bounds.maxY);
            if (maxX <= minX || maxY <= minY) continue;
            if (poolIndex == overlapImages_.size()) overlapImages_.emplace_back();
            auto& overlap = overlapImages_[poolIndex];
            if (overlap.targetSlot != slotIndex || overlap.segmentIndex != segmentIndex)
                overlap.geometryReady = false;
            overlap.targetSlot = slotIndex;
            overlap.segmentIndex = segmentIndex;
            overlap.active = true;
            gridSlots_[slotIndex].overlapMembers.push_back(poolIndex++);
        }
        return true;
    }

    /** Creates or reuses a MainMap image and applies the half-open world intersection's crop and anchors. */
    bool BuildingMapPresentation::ApplyOverlap(OverlapImage& overlap, GridPresentationSlot& targetSlot,
        const NativeSegmentAssociation& segment, const BuildingMapGridPlanner::WorldBounds& targetBounds,
        const char*& failureOperation)
    {
        failureOperation = nullptr;
        auto* segmentObject = static_cast<SDK::UCrUW_MapMenuTerrainSegment*>(segment.segment.Get());
        auto* segmentTree = segmentObject ? MainMapLayout::Read(MainMapLayout::UserWidgetTree, segmentObject) : nullptr;
        auto* canvas = static_cast<SDK::UCanvasPanel*>(segment.canvas.Get());
        if (!segmentObject || !segmentTree || !canvas || !targetSlot.materialInstance.Get() ||
            !EnsureOverlapImage(overlap, segmentTree, segment, failureOperation))
        {
            if (!failureOperation) failureOperation = "segment-widget-or-target-mid-validation";
            return false;
        }
        if (!CacheOverlapGeometry(overlap, segment, targetBounds))
        {
            failureOperation = "overlap-geometry-validation";
            return false;
        }
        auto* image = static_cast<SDK::UImage*>(overlap.image.Get());
        auto* slot = static_cast<SDK::UCanvasPanelSlot*>(MainMapLayout::Read(MainMapLayout::WidgetSlot, image));
        if (!ApplyOverlapLayout(overlap, slot, failureOperation)) return false;
        auto* material = targetSlot.materialInstance.Get();
        const bool consumerStateChanged = MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) != material ||
            image->GetVisibility() != SDK::ESlateVisibility::HitTestInvisible;
        if (!SetOverlapBrush(overlap, image, material))
        {
            failureOperation = "shared-mid-brush-or-uv-writeback";
            return false;
        }
        overlap.layoutApplied = true;
        image->SetVisibility(SDK::ESlateVisibility::HitTestInvisible);
        if (image->GetVisibility() != SDK::ESlateVisibility::HitTestInvisible)
        {
            failureOperation = "overlap-image-visibility";
            return false;
        }
        if (consumerStateChanged) consumerCountReportPending_ = true;
        failureOperation = nullptr;
        return true;
    }

    /** Applies and verifies the complete stretch layout expected for one segment overlap. */
    bool BuildingMapPresentation::ApplyOverlapLayout(OverlapImage& overlap,
        SDK::UCanvasPanelSlot* slot, const char*& failureOperation)
    {
        if (!overlap.layoutApplied)
        {
            slot->SetLayout({{}, {{overlap.anchorMinimumX, overlap.anchorMinimumY},
                {overlap.anchorMaximumX, overlap.anchorMaximumY}}, {0, 0}});
            slot->SetZOrder(0);
            slot->SetAutoSize(false);
            slot->SetAlignment({0, 0});
        }
        const auto anchors = slot->GetAnchors();
        const auto offsets = slot->GetOffsets();
        const auto alignment = slot->GetAlignment();
        if (slot->GetZOrder() == 0 && !slot->GetAutoSize() &&
            MainMapLayout::X(MainMapLayout::Read(MainMapLayout::AnchorsMinimum, &anchors)) == overlap.anchorMinimumX &&
            MainMapLayout::Y(MainMapLayout::Read(MainMapLayout::AnchorsMinimum, &anchors)) == overlap.anchorMinimumY &&
            MainMapLayout::X(MainMapLayout::Read(MainMapLayout::AnchorsMaximum, &anchors)) == overlap.anchorMaximumX &&
            MainMapLayout::Y(MainMapLayout::Read(MainMapLayout::AnchorsMaximum, &anchors)) == overlap.anchorMaximumY && MainMapLayout::Read(MainMapLayout::MarginLeft, &offsets) == 0 && MainMapLayout::Read(MainMapLayout::MarginTop, &offsets) == 0 &&
            MainMapLayout::Read(MainMapLayout::MarginRight, &offsets) == 0 && MainMapLayout::Read(MainMapLayout::MarginBottom, &offsets) == 0 && MainMapLayout::X(alignment) == 0 && MainMapLayout::Y(alignment) == 0)
            return true;
        failureOperation = "canvas-slot-layout-writeback";
        return false;
    }

    /** Sets a complete white image brush and verifies its shared MID and crop survived SetBrush. */
    bool BuildingMapPresentation::SetOverlapBrush(
        OverlapImage& overlap, SDK::UImage* image, SDK::UObject* material)
    {
        if (!image || !material || !overlap.geometryReady) return false;
        SDK::FBox2f uvRegion{};
        MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMin, &uvRegion) = {overlap.uvMinimumX, overlap.uvMinimumY};
        MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMax, &uvRegion) = {overlap.uvMaximumX, overlap.uvMaximumY};
        MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionValid, &uvRegion) = true;
        SDK::FSlateBrush brush = MainMapLayout::Read(MainMapLayout::ImageBrush, image);
        MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &brush) = material;
        MainMapLayout::Read(MainMapLayout::SlateBrushDrawAs, &brush) = SDK::ESlateBrushDrawType::Image;
        MainMapLayout::Read(MainMapLayout::SlateBrushTiling, &brush) = SDK::ESlateBrushTileType::NoTile;
        MainMapLayout::Read(MainMapLayout::SlateBrushMirroring, &brush) = SDK::ESlateBrushMirrorType::NoMirror;
        MainMapLayout::Read(MainMapLayout::SlateBrushImageType, &brush) = SDK::ESlateBrushImageType::FullColor;
        MainMapLayout::Read(MainMapLayout::Vector2DX, &MainMapLayout::Read(MainMapLayout::SlateBrushImageSize, &brush)) = 1024;
        MainMapLayout::Read(MainMapLayout::Vector2DY, &MainMapLayout::Read(MainMapLayout::SlateBrushImageSize, &brush)) = 1024;
        MainMapLayout::Read(MainMapLayout::SlateBrushMargin, &brush) = {};
        MainMapLayout::Read(MainMapLayout::SlateColorSpecifiedColor, &MainMapLayout::Read(MainMapLayout::SlateBrushTintColor, &brush)) = {1, 1, 1, 1};
        MainMapLayout::Read(MainMapLayout::SlateColorColorUseRule, &MainMapLayout::Read(MainMapLayout::SlateBrushTintColor, &brush)) = SDK::ESlateColorStylingMode::UseColor_Specified;
        MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &brush) = uvRegion;
        image->SetBrush(brush);
        image->SetColorAndOpacity({1, 1, 1, 1});
        return MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) == material && MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionValid, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image))) &&
            MainMapLayout::Read(MainMapLayout::Vector2fX, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMin, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))) == overlap.uvMinimumX &&
            MainMapLayout::Read(MainMapLayout::Vector2fY, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMin, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))) == overlap.uvMinimumY &&
            MainMapLayout::Read(MainMapLayout::Vector2fX, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMax, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))) == overlap.uvMaximumX &&
            MainMapLayout::Read(MainMapLayout::Vector2fY, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMax, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))) == overlap.uvMaximumY;
    }

    /** Caches normalized segment anchors and composite UV bounds for one half-open intersection. */
    bool BuildingMapPresentation::CacheOverlapGeometry(OverlapImage& overlap,
        const NativeSegmentAssociation& segment,
        const BuildingMapGridPlanner::WorldBounds& targetBounds)
    {
        if (overlap.geometryReady) return true;
        const double minX = (std::max)(static_cast<double>(targetBounds.MinX), segment.bounds.minX);
        const double minY = (std::max)(static_cast<double>(targetBounds.MinY), segment.bounds.minY);
        const double maxX = (std::min)(static_cast<double>(targetBounds.MaxX), segment.bounds.maxX);
        const double maxY = (std::min)(static_cast<double>(targetBounds.MaxY), segment.bounds.maxY);
        if (maxX <= minX || maxY <= minY || targetBounds.MaxX <= targetBounds.MinX ||
            targetBounds.MaxY <= targetBounds.MinY) return false;
        overlap.anchorMinimumX = static_cast<float>((minX - segment.bounds.minX) /
            (segment.bounds.maxX - segment.bounds.minX));
        overlap.anchorMinimumY = static_cast<float>((minY - segment.bounds.minY) /
            (segment.bounds.maxY - segment.bounds.minY));
        overlap.anchorMaximumX = static_cast<float>((maxX - segment.bounds.minX) /
            (segment.bounds.maxX - segment.bounds.minX));
        overlap.anchorMaximumY = static_cast<float>((maxY - segment.bounds.minY) /
            (segment.bounds.maxY - segment.bounds.minY));
        overlap.uvMinimumX = static_cast<float>((minX - targetBounds.MinX) /
            (static_cast<double>(targetBounds.MaxX) - targetBounds.MinX));
        overlap.uvMinimumY = static_cast<float>((minY - targetBounds.MinY) /
            (static_cast<double>(targetBounds.MaxY) - targetBounds.MinY));
        overlap.uvMaximumX = static_cast<float>((maxX - targetBounds.MinX) /
            (static_cast<double>(targetBounds.MaxX) - targetBounds.MinX));
        overlap.uvMaximumY = static_cast<float>((maxY - targetBounds.MinY) /
            (static_cast<double>(targetBounds.MaxY) - targetBounds.MinY));
        overlap.geometryReady = true;
        return true;
    }

    /** Retains a pooled UImage under the segment tree and appends it to the native child canvas. */
    bool BuildingMapPresentation::EnsureOverlapImage(OverlapImage& overlap, SDK::UWidgetTree* tree,
        const NativeSegmentAssociation& segment, const char*& failureOperation)
    {
        auto* canvasObject = segment.canvas.Get();
        if (!tree || tree != segment.segmentTree.Get() || !canvasObject ||
            !canvasObject->IsA(SDK::UCanvasPanel::StaticClass()))
        {
            failureOperation = "destination-segment-tree-or-canvas-validation";
            return false;
        }
        auto* canvas = static_cast<SDK::UCanvasPanel*>(canvasObject);
        if (!overlap.image.Get() && !CreateOverlapImage(overlap, tree, failureOperation)) return false;
        auto* image = static_cast<SDK::UImage*>(overlap.image.Get());
        auto* originalOuter = overlap.outerTree.Get();
        if (!originalOuter && MainMapLayout::Read(MainMapLayout::OuterPrivate, image) && MainMapLayout::Read(MainMapLayout::OuterPrivate, image)->IsA(SDK::UWidgetTree::StaticClass()))
        {
            if (!overlap.outerTree.Acquire(MainMapLayout::Read(MainMapLayout::OuterPrivate, image)))
            {
                failureOperation = "original-widget-tree-retention";
                return false;
            }
            originalOuter = overlap.outerTree.Get();
        }
        if (!originalOuter || MainMapLayout::Read(MainMapLayout::OuterPrivate, image) != originalOuter ||
            !originalOuter->IsA(SDK::UWidgetTree::StaticClass()))
        {
            failureOperation = "mainmap-image-outer-ownership-validation";
            return false;
        }
        return AttachOverlapImage(overlap, image, canvas, failureOperation);
    }

    /** Creates a pooled image once and retains its MainMap lease independently of segment attachment. */
    bool BuildingMapPresentation::CreateOverlapImage(OverlapImage& overlap, SDK::UWidgetTree* tree,
        const char*& failureOperation)
    {
        overlap.layoutApplied = false;
        auto* object = SDK::UGameplayStatics::SpawnObject(SDK::UImage::StaticClass(), tree);
        if (!object || !object->IsA(SDK::UImage::StaticClass()) || MainMapLayout::Read(MainMapLayout::OuterPrivate, object) != tree ||
            !overlap.image.Acquire(object))
        {
            failureOperation = "mainmap-image-creation-or-retention";
            return false;
        }
        auto* image = static_cast<SDK::UImage*>(object);
        image->SetColorAndOpacity({1, 1, 1, 1});
        image->SetVisibility(SDK::ESlateVisibility::Collapsed);
        return true;
    }

    /** Attaches a detached pooled image and transfers its retained canvas identity. */
    bool BuildingMapPresentation::AttachOverlapImage(OverlapImage& overlap, SDK::UImage* image,
        SDK::UCanvasPanel* canvas, const char*& failureOperation)
    {
        if (!MoveOverlapImageToCanvas(overlap, image, canvas, failureOperation)) return false;
        if (overlap.canvas.Get() != canvas)
        {
            if (overlap.canvas && !overlap.canvas.Reset())
            {
                failureOperation = "release-previous-canvas-lease";
                return false;
            }
            if (!overlap.canvas.Acquire(canvas))
            {
                failureOperation = "retain-destination-canvas";
                return false;
            }
        }
        if (image->GetParent() == canvas && MainMapLayout::Read(MainMapLayout::WidgetSlot, image) &&
            MainMapLayout::Read(MainMapLayout::WidgetSlot, image)->IsA(SDK::UCanvasPanelSlot::StaticClass())) return true;
        failureOperation = "destination-parent-and-slot-validation";
        return false;
    }

    /** Moves only a brush-detached image and verifies the new panel and slot identities. */
    bool BuildingMapPresentation::MoveOverlapImageToCanvas(OverlapImage& overlap, SDK::UImage* image,
        SDK::UCanvasPanel* canvas, const char*& failureOperation)
    {
        if (image->GetParent() == canvas) return true;
        if (MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))
        {
            failureOperation = "detach-shared-mid-before-reparent";
            return false;
        }
        image->SetVisibility(SDK::ESlateVisibility::Collapsed);
        if (image->GetVisibility() != SDK::ESlateVisibility::Collapsed)
        {
            failureOperation = "hide-before-reparent";
            return false;
        }
        auto* oldParent = image->GetParent();
        if (oldParent && !oldParent->RemoveChild(image))
        {
            failureOperation = "remove-from-previous-panel";
            return false;
        }
        if (image->GetParent() || MainMapLayout::Read(MainMapLayout::WidgetSlot, image))
        {
            failureOperation = "verify-previous-parent-and-slot-cleared";
            return false;
        }
        if (!canvas->AddChildToCanvas(image) || !MainMapLayout::Read(MainMapLayout::WidgetSlot, image) ||
            !MainMapLayout::Read(MainMapLayout::WidgetSlot, image)->IsA(SDK::UCanvasPanelSlot::StaticClass()))
        {
            failureOperation = "attach-to-destination-canvas";
            return false;
        }
        overlap.layoutApplied = false;
        return true;
    }

    /** Hides and clears all brush consumers before releasing a target MID. */
    bool BuildingMapPresentation::WithdrawOverlapImages(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        bool withdrawn = true;
        for (const auto index : gridSlots_[slotIndex].overlapMembers)
        {
            if (index >= overlapImages_.size()) { withdrawn = false; continue; }
            auto* imageObject = overlapImages_[index].image.Get();
            if (!imageObject || !imageObject->IsA(SDK::UImage::StaticClass())) continue;
            auto* image = static_cast<SDK::UImage*>(imageObject);
            if (image->GetVisibility() != SDK::ESlateVisibility::Collapsed || MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))
                consumerCountReportPending_ = true;
            image->SetVisibility(SDK::ESlateVisibility::Collapsed);
            image->SetBrushFromMaterial(nullptr);
            if (image->GetVisibility() != SDK::ESlateVisibility::Collapsed || MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))
                withdrawn = false;
        }
        return withdrawn;
    }

    /** Removes and releases only MainMap-owned overlap images before native segment destruction. */
    bool BuildingMapPresentation::RetireOverlapImages() noexcept
    {
        bool retired = true;
        for (auto& overlap : overlapImages_)
        {
            auto* image = static_cast<SDK::UImage*>(overlap.image.Get());
            if (image)
            {
                image->SetVisibility(SDK::ESlateVisibility::Collapsed);
                image->SetBrushFromMaterial(nullptr);
                if (image->GetVisibility() != SDK::ESlateVisibility::Collapsed) retired = false;
                auto* parent = image->GetParent();
                if (parent && !parent->RemoveChild(image)) retired = false;
                if (MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) || image->GetParent() || MainMapLayout::Read(MainMapLayout::WidgetSlot, image)) retired = false;
            }
            if (!retired) continue;
            if (!overlap.image.Reset() || !overlap.outerTree.Reset() || !overlap.canvas.Reset()) retired = false;
        }
        if (retired)
        {
            if (!ReleaseNativeSegmentAssociations()) return false;
            overlapImages_.clear();
            for (auto& slot : gridSlots_) slot.overlapMembers.clear();
            overlapGeometryReady_ = false;
            loggedActiveOverlapCount_ = 0;
            hasLoggedActiveOverlapCount_ = false;
            hasLoggedConsumerCount_.fill(false);
            consumerCountReportPending_ = false;
            nativeAssociationFailureLogged_ = false;
        }
        return retired;
    }

    /** Loads the packaged UI parent once without constructing the retired single-image MID. */
    bool BuildingMapPresentation::EnsureGridParentMaterial(SDK::UObject* worldContext,
        bool materialResourcesReady)
    {
        if (!worldContext || !materialResourcesReady) return false;
        if (parentMaterial_ && materialValidated_) return true;
        if (!parentMaterial_)
        {
            if (materialLoadAttempted_) return false;
            materialLoadAttempted_ = true;
            auto* parent = MainMapProof::LoadMaterial(
                "/Game/Mods/MainMap/Materials/M_BuildingPresent.M_BuildingPresent",
                SDK::EMaterialDomain::MD_UI, parentMaterial_);
            if (!parent) return false;
        }
        materialValidated_ = true;
        return true;
    }

    /** Updates one slot and hides its consumers if source or target publication checks fail. */
    bool BuildingMapPresentation::UpdateGridSlot(
        const MainMapBuildingLayer::ConsumerContext& context, SDK::UCanvasPanel* canvas,
        SDK::UWidgetTree* tree, const BuildingMapTarget::CompositeTargetInfo& targetInfo,
        bool sourceSnapshotCurrent)
    {
        const auto& assignment = targetInfo.Assignment;
        const std::size_t slotIndex = assignment.PhysicalSlotIndex;
        if (slotIndex >= gridSlots_.size()) return false;
        if (!IsGridTargetEligible(context, targetInfo, sourceSnapshotCurrent))
            return WithdrawGridSlot(slotIndex);
        if (gridSlots_[slotIndex].retiredTarget) ReleaseRetiredGridTarget(slotIndex);
        const bool alreadyPublished = MatchesGridPublication(slotIndex, targetInfo);
        if (alreadyPublished)
            return MaintainStationaryGridSlot(slotIndex, targetInfo);
        if (!EnsureGridSlotWidgets(slotIndex, canvas, tree, context.world, targetInfo)) return false;
        if (PublishGridSlot(slotIndex, targetInfo)) return true;
#if defined(_DEBUG)
        ReportGridFailure(slotIndex, assignment, targetInfo, 4, "target-binding-or-publication-failed");
#endif
        if (!WithdrawGridSlot(slotIndex)) return false;
        return false;
    }

    /** Rebinds only when necessary and retains a clean stationary slot without geometry writes. */
    bool BuildingMapPresentation::MaintainStationaryGridSlot(std::size_t slotIndex,
        const BuildingMapTarget::CompositeTargetInfo& targetInfo)
    {
        auto* target = static_cast<SDK::UTextureRenderTarget2D*>(targetInfo.Target);
        if (!IsGridTargetBound(slotIndex, target) && !BindGridTarget(slotIndex, target))
        {
#if defined(_DEBUG)
            ReportGridFailure(slotIndex, targetInfo.Assignment, targetInfo, 4, "target-binding-failed");
#endif
            WithdrawGridSlot(slotIndex);
            return false;
        }
        const bool bound = IsGridTargetBound(slotIndex, target);
#if defined(_DEBUG)
        auto& slot = gridSlots_[slotIndex];
        if (bound && slot._widgetSamplePending)
        {
            slot._widgetSamplePending = false;
            ReportGridWidgetState(slotIndex, "first-stationary", true);
        }
#endif
        return bound;
    }

    /** Caches native parent identities for terrain reconstruction detection. */
    void BuildingMapPresentation::StoreGridAttachmentIdentity(
        SDK::UCanvasPanel* canvas, SDK::UWidgetTree* tree) noexcept
    {
        lastGridCanvasIdentity_ = reinterpret_cast<std::uintptr_t>(canvas);
        lastGridTreeIdentity_ = reinterpret_cast<std::uintptr_t>(tree);
    }

    /** Creates or validates one stable MID and UImage for a physical composite slot. */
    bool BuildingMapPresentation::EnsureGridSlotWidgets(std::size_t slotIndex,
        SDK::UCanvasPanel* canvas, SDK::UWidgetTree* tree, SDK::UObject* worldContext,
        const BuildingMapTarget::CompositeTargetInfo& targetInfo)
    {
        if (slotIndex >= gridSlots_.size() || !canvas || !tree || !worldContext ||
            !parentMaterial_ || !materialValidated_) return false;
        GridPresentationSlot& slot = gridSlots_[slotIndex];
        if (!slot.materialInstance.Get())
        {
            auto* instance = SDK::UKismetMaterialLibrary::CreateDynamicMaterialInstance(
                worldContext, static_cast<SDK::UMaterialInterface*>(parentMaterial_.Get()), {},
                SDK::EMIDCreationFlags::None);
            if (!instance || !instance->IsA(SDK::UMaterialInstanceDynamic::StaticClass()) ||
                !slot.materialInstance.Acquire(instance)) return false;
        }
        auto* materialObject = slot.materialInstance.Get();
        if (!materialObject || !materialObject->IsA(SDK::UMaterialInstanceDynamic::StaticClass()))
            return false;
        auto* material = static_cast<SDK::UMaterialInstanceDynamic*>(materialObject);
        return material && slot.materialInstance.Get() == material && slot.materialInstance;
    }

    /** Binds one composite target to its slot MID and confirms the exact UObject readback. */
    bool BuildingMapPresentation::BindGridTarget(std::size_t slotIndex,
        SDK::UTextureRenderTarget2D* target)
    {
        if (slotIndex >= gridSlots_.size() || !target) return false;
        auto* materialObject = gridSlots_[slotIndex].materialInstance.Get();
        if (!materialObject || !materialObject->IsA(SDK::UMaterialInstanceDynamic::StaticClass())) return false;
        auto* material = static_cast<SDK::UMaterialInstanceDynamic*>(materialObject);
        const auto parameter = SDK::UKismetStringLibrary::Conv_StringToName(
            SDK::FString(L"BuildingTarget"));
        material->SetTextureParameterValue(parameter, target);
        return material->K2_GetTextureParameterValue(parameter) == target;
    }

    /** Reads the slot's BuildingTarget parameter without changing its binding. */
    bool BuildingMapPresentation::IsGridTargetBound(std::size_t slotIndex,
        SDK::UTextureRenderTarget2D* target) const noexcept
    {
        if (slotIndex >= gridSlots_.size() || !target) return false;
        auto* materialObject = gridSlots_[slotIndex].materialInstance.Get();
        if (!materialObject || !materialObject->IsA(SDK::UMaterialInstanceDynamic::StaticClass())) return false;
        auto* material = static_cast<SDK::UMaterialInstanceDynamic*>(materialObject);
        const auto parameter = SDK::UKismetStringLibrary::Conv_StringToName(
            SDK::FString(L"BuildingTarget"));
        return material->K2_GetTextureParameterValue(parameter) == target;
    }

    /** Hides one slot and detaches its material before target clear, reassignment, or retirement. */
    bool BuildingMapPresentation::WithdrawGridSlot(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        if (!HideGridSlotImage(slotIndex) || !DetachGridSlotMaterial(slotIndex)) return false;
        GridPresentationSlot& slot = gridSlots_[slotIndex];
        if (slot.HasPublication)
        {
            slot.HasPublication = false;
            slot.Tile = {};
            slot.Bounds = {};
            slot.SessionEpoch = 0;
            slot.AssignmentGeneration = 0;
            slot.ContentGeneration = 0;
        }
        return true;
    }

    /** Hides every overlap image for a physical slot and verifies the full consumer fan-out. */
    bool BuildingMapPresentation::HideGridSlotImage(std::size_t slotIndex) noexcept
    {
        if (WithdrawOverlapImages(slotIndex))
        {
            return true;
        }
#if defined(_DEBUG)
        ReportGridSlotEvent(slotIndex, 9, gridSlots_[slotIndex].target.Get(), "overlap-image-withdrawal-failed");
#endif
        return false;
    }

    /** Clears the active UImage brush and releases its MID before target redraw or retirement. */
    bool BuildingMapPresentation::DetachGridSlotMaterial(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        auto* previousMaterial = gridSlots_[slotIndex].materialInstance.Get();
        if (previousMaterial && !previousMaterial->IsA(SDK::UMaterialInstanceDynamic::StaticClass()))
        {
#if defined(_DEBUG)
            ReportGridSlotEvent(slotIndex, 10, previousMaterial,
                "presentation-material-validation-failed");
#endif
            return false;
        }
        if (!ClearGridSlotBrush(slotIndex) || !ReleaseGridSlotMaterial(slotIndex)) return false;
        return true;
    }

    /** Clears a slot image's material resource and reports whether an old target remained exposed. */
    bool BuildingMapPresentation::ClearGridSlotBrush(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
#if defined(_DEBUG)
        SDK::UObject* previousTarget = nullptr;
        auto* materialObject = gridSlots_[slotIndex].materialInstance.Get();
        if (materialObject && materialObject->IsA(SDK::UMaterialInstanceDynamic::StaticClass()))
        {
            auto* material = static_cast<SDK::UMaterialInstanceDynamic*>(materialObject);
            const auto parameter = SDK::UKismetStringLibrary::Conv_StringToName(
                SDK::FString(L"BuildingTarget"));
            auto* effectiveTarget = material->K2_GetTextureParameterValue(parameter);
            const auto& slot = gridSlots_[slotIndex];
            if (effectiveTarget == slot.target.Get() || effectiveTarget == slot.candidateTarget.Get() ||
                effectiveTarget == slot.retiredTarget.Get()) previousTarget = effectiveTarget;
        }
#endif
        if (WithdrawOverlapImages(slotIndex))
        {
            return true;
        }
#if defined(_DEBUG)
        ReportGridSlotEvent(slotIndex, 10,
            previousTarget ? previousTarget : nullptr,
            previousTarget ? "previous-target-still-effectively-bound" :
                "presentation-brush-withdrawal-failed");
#endif
        return false;
    }

    /** Releases a detached slot MID without discarding ownership after a rejected native release. */
    bool BuildingMapPresentation::ReleaseGridSlotMaterial(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        auto& materialInstance = gridSlots_[slotIndex].materialInstance;
        if (materialInstance.Reset()) return true;
#if defined(_DEBUG)
        ReportGridSlotEvent(slotIndex, 6, materialInstance.Get(), "material-release-deferred");
#endif
        return false;
    }

    /** Publishes an eligible target after preserving the old lease until its MID no longer uses it. */
    bool BuildingMapPresentation::PublishGridSlot(std::size_t slotIndex,
        const BuildingMapTarget::CompositeTargetInfo& targetInfo)
    {
        if (slotIndex >= gridSlots_.size() || !targetInfo.Target) return false;
        GridPresentationSlot& slot = gridSlots_[slotIndex];
        if (slot.retiredTarget && !slot.retiredTarget.Reset()) return false;
        auto* retainedTarget = static_cast<SDK::UTextureRenderTarget2D*>(slot.target.Get());
        auto* pendingTarget = static_cast<SDK::UTextureRenderTarget2D*>(slot.candidateTarget.Get());
        const bool targetAssignmentChanged = retainedTarget == targetInfo.Target &&
            slot.HasTargetIdentity && !MatchesGridTargetIdentity(slot, targetInfo.Assignment, false);
        if (targetAssignmentChanged && slot.HasPublication) return false;
        if (pendingTarget == targetInfo.Target && slot.HasCandidateIdentity &&
            !MatchesGridTargetIdentity(slot, targetInfo.Assignment, true)) return false;
        if (retainedTarget != targetInfo.Target && pendingTarget != targetInfo.Target)
        {
            if (slot.candidateTarget && !slot.candidateTarget.Reset()) return false;
            slot.HasCandidateIdentity = false;
            if (!slot.candidateTarget.Acquire(targetInfo.Target)) return false;
            StoreGridTargetIdentity(slot, targetInfo.Assignment, true);
        }
        if (!BindGridTarget(slotIndex, targetInfo.Target)) return false;
        if (retainedTarget != targetInfo.Target)
        {
            if (slot.target) slot.retiredTarget = std::move(slot.target);
            slot.target = std::move(slot.candidateTarget);
            StoreGridTargetIdentity(slot, targetInfo.Assignment, false);
            slot.HasCandidateIdentity = false;
        }
        else if (!slot.HasTargetIdentity || targetAssignmentChanged)
        {
            StoreGridTargetIdentity(slot, targetInfo.Assignment, false);
        }
        if (!BindGridOverlapConsumers(slotIndex, targetInfo) || !ShowGridImage(slotIndex)) return false;
        StoreGridPublication(slotIndex, targetInfo);
#if defined(_DEBUG)
        const bool firstAttachment = retainedTarget != targetInfo.Target || targetAssignmentChanged;
        if (firstAttachment)
            slot._widgetSamplePending = true;
        ReportGridWidgetState(slotIndex, firstAttachment ? "first-attachment" : "content-publication",
            firstAttachment);
#endif
        ReleaseRetiredGridTarget(slotIndex);
        return true;
    }

    /** Binds every overlap image to this slot MID after its new target publication is committed. */
    bool BuildingMapPresentation::BindGridOverlapConsumers(std::size_t slotIndex,
        const BuildingMapTarget::CompositeTargetInfo& targetInfo)
    {
        if (slotIndex >= gridSlots_.size()) return false;
        auto& slot = gridSlots_[slotIndex];
        for (const auto overlapIndex : slot.overlapMembers)
        {
            if (overlapIndex >= overlapImages_.size()) return false;
            auto& overlap = overlapImages_[overlapIndex];
            const auto segmentIndex = overlap.segmentIndex;
            if (segmentIndex >= nativeSegments_.size()) return false;
            const auto& segment = nativeSegments_[segmentIndex];
            const char* failureOperation = nullptr;
            if (!ApplyOverlap(overlap, slot, segment, targetInfo.Assignment.Bounds, failureOperation))
            {
                if (overlap.lastFailureSessionEpoch != targetInfo.Assignment.SessionEpoch ||
                    overlap.lastFailureAssignmentGeneration != targetInfo.Assignment.AssignmentGeneration ||
                    overlap.lastFailureSegmentX != segment.gridX ||
                    overlap.lastFailureSegmentY != segment.gridY ||
                    overlap.lastFailureOperation != failureOperation)
                {
                    LOG_ERROR("MainMap Building Map: overlap consumer failed target-slot=%llu segment-grid=(%d,%d) assignment=%llu operation=%s",
                        static_cast<unsigned long long>(slotIndex), segment.gridX, segment.gridY,
                        static_cast<unsigned long long>(targetInfo.Assignment.AssignmentGeneration),
                        failureOperation ? failureOperation : "unknown-overlap-operation");
                    overlap.lastFailureSessionEpoch = targetInfo.Assignment.SessionEpoch;
                    overlap.lastFailureAssignmentGeneration = targetInfo.Assignment.AssignmentGeneration;
                    overlap.lastFailureSegmentX = segment.gridX;
                    overlap.lastFailureSegmentY = segment.gridY;
                    overlap.lastFailureOperation = failureOperation;
                }
                return false;
            }
            overlap.lastFailureOperation = nullptr;
        }
        return !slot.overlapMembers.empty();
    }

    /** Reports consumer counts only after all target slots reach the update's final state. */
    void BuildingMapPresentation::ReportGridConsumerCounts() noexcept
    {
        if (!consumerCountReportPending_) return;
        for (std::size_t slotIndex = 0; slotIndex < gridSlots_.size(); ++slotIndex)
            ReportTargetConsumerCount(slotIndex);
        ReportActiveOverlapCount();
        consumerCountReportPending_ = false;
    }

    /** Logs the visible MainMap overlap image count only when it changes. */
    void BuildingMapPresentation::ReportActiveOverlapCount() noexcept
    {
        std::size_t activeCount = 0;
#if defined(_DEBUG)
        std::size_t geometricCount = 0;
#endif
        for (const auto& overlap : overlapImages_)
        {
#if defined(_DEBUG)
            if (overlap.geometryReady) ++geometricCount;
#endif
            auto* imageObject = overlap.image.Get();
            if (!overlap.active || !imageObject || !imageObject->IsA(SDK::UImage::StaticClass())) continue;
            auto* image = static_cast<SDK::UImage*>(imageObject);
            if (MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) && image->GetVisibility() == SDK::ESlateVisibility::HitTestInvisible)
                ++activeCount;
        }
        const bool activeCountChanged = !hasLoggedActiveOverlapCount_ ||
            loggedActiveOverlapCount_ != activeCount;
#if defined(_DEBUG)
        if (!activeCountChanged && !_consumerDetailPending) return;
#else
        if (!activeCountChanged) return;
#endif
        if (activeCountChanged)
            LOG_INFO("MainMap Building Map: active overlap images=%llu",
                static_cast<unsigned long long>(activeCount));
#if defined(_DEBUG)
        ReportOverlapDiagnosticDetails(geometricCount, activeCount);
        _consumerDetailPending = false;
#endif
        if (activeCountChanged)
        {
            loggedActiveOverlapCount_ = activeCount;
            hasLoggedActiveOverlapCount_ = true;
        }
    }

#if defined(_DEBUG)
    /** Reports clipped bounds and six-slot assignment state after consumer counts change. */
    void BuildingMapPresentation::ReportOverlapDiagnosticDetails(
        std::size_t geometricCount, std::size_t visibleAttachedCount) noexcept
    {
        MainMapBuildingLayer::WorldRect visibleWorld{};
        const bool hasVisibleWorld = MainMapBuildingLayer::TryGetVisibleWorldRect(visibleWorld);
        LOG_INFO("MainMap diagnostics: overlap consumers changed epoch=%llu geometric=%llu visibleAttached=%llu sourceSnapshotCurrent=%u clippedWorldValid=%u clippedWorld=(%.3f,%.3f)-(%.3f,%.3f)",
            static_cast<unsigned long long>(epoch_),
            static_cast<unsigned long long>(geometricCount),
            static_cast<unsigned long long>(visibleAttachedCount),
            static_cast<unsigned>(_diagnosticSourceSnapshotCurrent),
            static_cast<unsigned>(hasVisibleWorld), visibleWorld.minX, visibleWorld.minY,
            visibleWorld.maxX, visibleWorld.maxY);
        for (std::size_t segmentIndex = 0; segmentIndex < nativeSegments_.size(); ++segmentIndex)
        {
            const auto& segment = nativeSegments_[segmentIndex];
            LOG_INFO("MainMap diagnostics: overlap native segment index=%llu segment=%p grid=(%d,%d) bounds=(%.3f,%.3f)-(%.3f,%.3f) size=(%.3f,%.3f)",
                static_cast<unsigned long long>(segmentIndex), segment.segment.Get(),
                segment.gridX, segment.gridY, segment.bounds.minX, segment.bounds.minY,
                segment.bounds.maxX, segment.bounds.maxY, nativeSegmentWidth_, nativeSegmentHeight_);
        }
        for (std::size_t slotIndex = 0; slotIndex < gridSlots_.size(); ++slotIndex)
        {
            const auto& slot = gridSlots_[slotIndex];
            LOG_INFO("MainMap diagnostics: overlap target slot=%llu assigned=%u bounds=(%lld,%lld)-(%lld,%lld) generation=%llu candidateAssigned=%u candidateBounds=(%lld,%lld)-(%lld,%lld) candidateGeneration=%llu geometric=%llu visibleAttached=%llu sourceSnapshotCurrent=%u",
                static_cast<unsigned long long>(slotIndex),
                static_cast<unsigned>(slot.HasTargetIdentity), slot.TargetBounds.MinX,
                slot.TargetBounds.MinY, slot.TargetBounds.MaxX, slot.TargetBounds.MaxY,
                static_cast<unsigned long long>(slot.TargetAssignmentGeneration),
                static_cast<unsigned>(slot.HasCandidateIdentity), slot.CandidateBounds.MinX,
                slot.CandidateBounds.MinY, slot.CandidateBounds.MaxX, slot.CandidateBounds.MaxY,
                static_cast<unsigned long long>(slot.CandidateAssignmentGeneration),
                static_cast<unsigned long long>(slot.overlapMembers.size()),
                static_cast<unsigned long long>(loggedConsumerCounts_[slotIndex]),
                static_cast<unsigned>(_diagnosticSourceSnapshotCurrent));
        }
    }
#endif

    /** Counts images that visibly reference one physical slot's shared presentation MID. */
    void BuildingMapPresentation::ReportTargetConsumerCount(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return;
        std::size_t consumerCount = 0;
        auto* material = gridSlots_[slotIndex].materialInstance.Get();
        for (const auto index : gridSlots_[slotIndex].overlapMembers)
        {
            if (index >= overlapImages_.size()) continue;
            auto* imageObject = overlapImages_[index].image.Get();
            if (!imageObject || !imageObject->IsA(SDK::UImage::StaticClass())) continue;
            auto* image = static_cast<SDK::UImage*>(imageObject);
            if (material && MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) == material &&
                image->GetVisibility() == SDK::ESlateVisibility::HitTestInvisible) ++consumerCount;
        }
        if (hasLoggedConsumerCount_[slotIndex] && loggedConsumerCounts_[slotIndex] == consumerCount) return;
#if defined(_DEBUG)
        _consumerDetailPending = true;
#endif
        LOG_INFO("MainMap Building Map: target slot=%llu attached consumers=%llu",
            static_cast<unsigned long long>(slotIndex), static_cast<unsigned long long>(consumerCount));
        loggedConsumerCounts_[slotIndex] = consumerCount;
        hasLoggedConsumerCount_[slotIndex] = true;
    }

    /** Releases every unbound target lease for a slot without losing rejected ownership records. */
    bool BuildingMapPresentation::ReleaseGridSlotTargets(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        GridPresentationSlot& slot = gridSlots_[slotIndex];
        if (!slot.candidateTarget.Reset())
        {
#if defined(_DEBUG)
            ReportGridSlotEvent(slotIndex, 5, slot.candidateTarget.Get(),
                "candidate-target-release-deferred");
#endif
            return false;
        }
        slot.HasCandidateIdentity = false;
        if (!slot.retiredTarget.Reset())
        {
#if defined(_DEBUG)
            ReportGridSlotEvent(slotIndex, 8, slot.retiredTarget.Get(), "retired-target-release-deferred");
#endif
            return false;
        }
        if (!slot.target.Reset())
        {
#if defined(_DEBUG)
            ReportGridSlotEvent(slotIndex, 11, slot.target.Get(), "target-lease-release-deferred");
#endif
            return false;
        }
        slot.HasTargetIdentity = false;
#if defined(_DEBUG)
        gridSlots_[slotIndex].HasLastFailure = false;
#endif
        return true;
    }

    /** Releases an old target lease once its MID has been rebound to a different target. */
    bool BuildingMapPresentation::ReleaseRetiredGridTarget(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        if (gridSlots_[slotIndex].retiredTarget.Reset()) return true;
#if defined(_DEBUG)
        BuildingMapGridPlanner::SlotAssignment assignment{};
        assignment.PhysicalSlotIndex = static_cast<std::uint32_t>(slotIndex);
        assignment.SessionEpoch = gridSlots_[slotIndex].SessionEpoch;
        assignment.Tile = gridSlots_[slotIndex].Tile;
        assignment.Bounds = gridSlots_[slotIndex].Bounds;
        assignment.AssignmentGeneration = gridSlots_[slotIndex].AssignmentGeneration;
        if (ShouldLogGridFailure(slotIndex, assignment, 8))
            LogGridSlotEvent(slotIndex, assignment, gridSlots_[slotIndex].ContentGeneration,
                gridSlots_[slotIndex].target.Get(), "retired-target-release-deferred");
#endif
        return false;
    }

    /** Detaches one slot and releases its resources only after every UI reference is cleared. */
    bool BuildingMapPresentation::RetireGridSlot(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        GridPresentationSlot& slot = gridSlots_[slotIndex];
        if (!WithdrawGridSlot(slotIndex)) return false;
        if (slot.materialInstance && !slot.materialInstance.Reset())
        {
#if defined(_DEBUG)
            ReportGridSlotEvent(slotIndex, 6, slot.materialInstance.Get(), "material-release-deferred");
#endif
            return false;
        }
        if (!ReleaseGridSlotTargets(slotIndex)) return false;
        return true;
    }

    /** Retires every presentation slot before the shared parent material can be released. */
    bool BuildingMapPresentation::RetireGridSlots() noexcept
    {
        bool withdrawn = true;
        for (std::size_t slotIndex = 0; slotIndex < gridSlots_.size(); ++slotIndex)
            if (!WithdrawGridSlot(slotIndex)) withdrawn = false;
        if (!withdrawn || !RetireOverlapImages()) return false;
        bool retired = true;
        for (std::size_t slotIndex = 0; slotIndex < gridSlots_.size(); ++slotIndex)
        {
            if (!RetireGridSlot(slotIndex)) retired = false;
        }
        return retired;
    }

    /** Verifies assignment, world bounds, accepted commit state, and the target's allocation contract. */
    bool BuildingMapPresentation::IsGridTargetEligible(
        const MainMapBuildingLayer::ConsumerContext& context,
        const BuildingMapTarget::CompositeTargetInfo& targetInfo,
        bool sourceSnapshotCurrent) const noexcept
    {
        const auto& assignment = targetInfo.Assignment;
        auto* target = targetInfo.Target;
        if (!sourceSnapshotCurrent || !assignment.IsAssigned || assignment.PhysicalSlotIndex >= gridSlots_.size() ||
            assignment.SessionEpoch != context.epoch || !assignment.HasCommittedContent || assignment.IsDirty ||
            !targetInfo.TargetMatchesAssignment || !target ||
            !target->IsA(SDK::UTextureRenderTarget2D::StaticClass())) return false;
        return MainMapLayout::Read(MainMapLayout::RenderTargetSizeX, target) == 1024 && MainMapLayout::Read(MainMapLayout::RenderTargetSizeY, target) == 1024 &&
            MainMapLayout::Read(MainMapLayout::RenderTargetFormat, target) == SDK::ETextureRenderTargetFormat::RTF_RGBA16f &&
            MainMapLayout::Read(MainMapLayout::RenderTargetForceLinearGamma, target) != 0 && MainMapLayout::Read(MainMapLayout::RenderTargetAutoGenerateMips, target) == 0 &&
            MainMapLayout::Read(MainMapLayout::LinearColorRed, &MainMapLayout::Read(MainMapLayout::RenderTargetClearColor, target)) == 0.0f && MainMapLayout::Read(MainMapLayout::LinearColorGreen, &MainMapLayout::Read(MainMapLayout::RenderTargetClearColor, target)) == 0.0f &&
            MainMapLayout::Read(MainMapLayout::LinearColorBlue, &MainMapLayout::Read(MainMapLayout::RenderTargetClearColor, target)) == 0.0f && MainMapLayout::Read(MainMapLayout::LinearColorAlpha, &MainMapLayout::Read(MainMapLayout::RenderTargetClearColor, target)) == 1.0f &&
            assignment.Bounds.MaxX > assignment.Bounds.MinX &&
            assignment.Bounds.MaxY > assignment.Bounds.MinY;
    }

    /** Matches the published world key and CPU content identity to one current target record. */
    bool BuildingMapPresentation::MatchesGridPublication(std::size_t slotIndex,
        const BuildingMapTarget::CompositeTargetInfo& targetInfo) const noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        const auto& slot = gridSlots_[slotIndex];
        const auto& assignment = targetInfo.Assignment;
        return slot.HasPublication && slot.SessionEpoch == assignment.SessionEpoch &&
            slot.AssignmentGeneration == assignment.AssignmentGeneration &&
            slot.ContentGeneration == assignment.CommittedContentGeneration &&
            slot.Tile.GroupingN == assignment.Tile.GroupingN &&
            slot.Tile.X == assignment.Tile.X && slot.Tile.Y == assignment.Tile.Y &&
            slot.Bounds.MinX == assignment.Bounds.MinX && slot.Bounds.MinY == assignment.Bounds.MinY &&
            slot.Bounds.MaxX == assignment.Bounds.MaxX && slot.Bounds.MaxY == assignment.Bounds.MaxY &&
            slot.target.Get() == targetInfo.Target && slot.HasTargetIdentity &&
            MatchesGridTargetIdentity(slot, assignment, false);
    }

    /** Compares the world/session identity associated with a retained target lease. */
    bool BuildingMapPresentation::MatchesGridTargetIdentity(const GridPresentationSlot& slot,
        const BuildingMapGridPlanner::SlotAssignment& assignment,
        bool candidateTarget) const noexcept
    {
        const auto& tile = candidateTarget ? slot.CandidateTile : slot.TargetTile;
        const auto& bounds = candidateTarget ? slot.CandidateBounds : slot.TargetBounds;
        const std::uint64_t epoch = candidateTarget ? slot.CandidateSessionEpoch : slot.TargetSessionEpoch;
        const std::uint64_t generation = candidateTarget
            ? slot.CandidateAssignmentGeneration : slot.TargetAssignmentGeneration;
        return epoch == assignment.SessionEpoch && generation == assignment.AssignmentGeneration &&
            tile.GroupingN == assignment.Tile.GroupingN && tile.X == assignment.Tile.X &&
            tile.Y == assignment.Tile.Y && bounds.MinX == assignment.Bounds.MinX &&
            bounds.MinY == assignment.Bounds.MinY && bounds.MaxX == assignment.Bounds.MaxX &&
            bounds.MaxY == assignment.Bounds.MaxY;
    }

    /** Records the separate assignment identity owned by a current or candidate target lease. */
    void BuildingMapPresentation::StoreGridTargetIdentity(GridPresentationSlot& slot,
        const BuildingMapGridPlanner::SlotAssignment& assignment, bool candidateTarget) noexcept
    {
        if (candidateTarget)
        {
            slot.CandidateTile = assignment.Tile;
            slot.CandidateBounds = assignment.Bounds;
            slot.CandidateSessionEpoch = assignment.SessionEpoch;
            slot.CandidateAssignmentGeneration = assignment.AssignmentGeneration;
            slot.HasCandidateIdentity = true;
            return;
        }
        slot.TargetTile = assignment.Tile;
        slot.TargetBounds = assignment.Bounds;
        slot.TargetSessionEpoch = assignment.SessionEpoch;
        slot.TargetAssignmentGeneration = assignment.AssignmentGeneration;
        slot.HasTargetIdentity = true;
    }

    /** Sets HitTestInvisible on a slot image and confirms Slate accepted the visible state. */
    bool BuildingMapPresentation::ShowGridImage(std::size_t slotIndex) noexcept
    {
        if (slotIndex >= gridSlots_.size() || gridSlots_[slotIndex].overlapMembers.empty()) return false;
        for (const auto index : gridSlots_[slotIndex].overlapMembers)
        {
            if (index >= overlapImages_.size()) return false;
            auto* imageObject = overlapImages_[index].image.Get();
            if (!imageObject || !imageObject->IsA(SDK::UImage::StaticClass())) return false;
            auto* image = static_cast<SDK::UImage*>(imageObject);
            if (MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) != gridSlots_[slotIndex].materialInstance.Get()) return false;
            image->SetVisibility(SDK::ESlateVisibility::HitTestInvisible);
            if (image->GetVisibility() != SDK::ESlateVisibility::HitTestInvisible) return false;
        }
        return true;
    }

    /** Stores the exact published assignment and content identity after the slot becomes visible. */
    void BuildingMapPresentation::StoreGridPublication(std::size_t slotIndex,
        const BuildingMapTarget::CompositeTargetInfo& targetInfo) noexcept
    {
        GridPresentationSlot& slot = gridSlots_[slotIndex];
        const auto& assignment = targetInfo.Assignment;
        slot.Tile = assignment.Tile;
        slot.Bounds = assignment.Bounds;
        slot.SessionEpoch = assignment.SessionEpoch;
        slot.AssignmentGeneration = assignment.AssignmentGeneration;
        slot.ContentGeneration = assignment.CommittedContentGeneration;
        slot.HasPublication = true;
#if defined(_DEBUG)
        if (!firstGridCompositeLogged_)
        {
            LogGridSlotEvent(slotIndex, assignment, assignment.CommittedContentGeneration,
                slot.target.Get(), "first-visible-composite");
            firstGridCompositeLogged_ = true;
        }
        gridSlots_[slotIndex].HasLastFailure = false;
#endif
    }

#if defined(_DEBUG)
    /** Logs binding identity and samples each affected segment once at this lifecycle event. */
    void BuildingMapPresentation::ReportGridWidgetState(
        std::size_t slotIndex, const char* event, bool sampleOverlaps) noexcept
    {
        const auto& publication = gridSlots_[slotIndex];
        auto* target = static_cast<SDK::UTextureRenderTarget2D*>(publication.target.Get());
        LOG_INFO("MainMap grid binding: event=%s epoch=%llu slot=%llu assignment=%llu content=%llu target=%p mid=%p mid-target-matches=%u slate-paint=unobserved",
            event, static_cast<unsigned long long>(publication.SessionEpoch),
            static_cast<unsigned long long>(slotIndex),
            static_cast<unsigned long long>(publication.AssignmentGeneration),
            static_cast<unsigned long long>(publication.ContentGeneration), static_cast<void*>(target),
            static_cast<void*>(publication.materialInstance.Get()),
            IsGridTargetBound(slotIndex, target) ? 1u : 0u);
        if (!sampleOverlaps) return;
        for (const auto overlapIndex : publication.overlapMembers)
            if (overlapIndex < overlapImages_.size())
                ReportOverlapWidgetState(publication, overlapImages_[overlapIndex], event);
    }

    /** Reads cached widget geometry and native sibling order without invalidating Slate. */
    void BuildingMapPresentation::ReportOverlapWidgetState(const GridPresentationSlot& publication,
        const OverlapImage& overlap, const char* event) const noexcept
    {
        if (overlap.segmentIndex >= nativeSegments_.size()) return;
        const auto& segment = nativeSegments_[overlap.segmentIndex];
        auto* image = static_cast<SDK::UImage*>(overlap.image.Get());
        auto* canvas = static_cast<SDK::UCanvasPanel*>(overlap.canvas.Get());
        if (!image || !canvas || !MainMapLayout::Read(MainMapLayout::WidgetSlot, image) || !MainMapLayout::Read(MainMapLayout::WidgetSlot, image)->IsA(SDK::UCanvasPanelSlot::StaticClass()))
            return;
        const auto* slot = static_cast<SDK::UCanvasPanelSlot*>(MainMapLayout::Read(MainMapLayout::WidgetSlot, image));
        const auto* terrainSlot = static_cast<SDK::UCanvasPanelSlot*>(segment.terrainImageSlot.Get());
        const auto* fogSlot = static_cast<SDK::UCanvasPanelSlot*>(segment.fogImageSlot.Get());
        const auto geometry = image->GetCachedGeometry();
        const auto size = SDK::USlateBlueprintLibrary::GetLocalSize(geometry);
        const auto origin = SDK::USlateBlueprintLibrary::LocalToAbsolute(geometry, {0, 0});
        LOG_INFO("MainMap grid widget: event=%s epoch=%llu slot=%llu segment=%d,%d image=%p canvas=%p parent-matches=%u brush=%p visibility=%u rendered-predicate=%u opacity=%.3f image-alpha=%.3f tint-alpha=%.3f canvas-visibility=%u canvas-opacity=%.3f clipping=%u,%u cached=(%.2f,%.2f,%.2f,%.2f) order=(%d,%d,%d) z=(%d,%d,%d) uv=(%.4f,%.4f,%.4f,%.4f)",
            event, static_cast<unsigned long long>(publication.SessionEpoch),
            static_cast<unsigned long long>(overlap.targetSlot), segment.gridX, segment.gridY,
            static_cast<void*>(image), static_cast<void*>(canvas), image->GetParent() == canvas ? 1u : 0u,
            static_cast<void*>(MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image))), static_cast<unsigned>(image->GetVisibility()),
            image->IsRendered() ? 1u : 0u, image->GetRenderOpacity(), MainMapLayout::Read(MainMapLayout::LinearColorAlpha, &MainMapLayout::Read(MainMapLayout::ImageColorAndOpacity, image)),
            MainMapLayout::Read(MainMapLayout::LinearColorAlpha, &MainMapLayout::Read(MainMapLayout::SlateColorSpecifiedColor, &MainMapLayout::Read(MainMapLayout::SlateBrushTintColor, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))),
            static_cast<unsigned>(canvas->GetVisibility()), canvas->GetRenderOpacity(),
            static_cast<unsigned>(image->GetClipping()), static_cast<unsigned>(canvas->GetClipping()),
            MainMapLayout::X(origin), MainMapLayout::Y(origin), MainMapLayout::X(size), MainMapLayout::Y(size), canvas->GetChildIndex(image),
            canvas->GetChildIndex(static_cast<SDK::UWidget*>(segment.terrainImage.Get())),
            canvas->GetChildIndex(static_cast<SDK::UWidget*>(segment.fogImage.Get())),
            slot->GetZOrder(), terrainSlot ? terrainSlot->GetZOrder() : 0,
            fogSlot ? fogSlot->GetZOrder() : 0, MainMapLayout::Read(MainMapLayout::Vector2fX, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMin, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))),
            MainMapLayout::Read(MainMapLayout::Vector2fY, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMin, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))), MainMapLayout::Read(MainMapLayout::Vector2fX, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMax, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))), MainMapLayout::Read(MainMapLayout::Vector2fY, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegionMax, &MainMapLayout::Read(MainMapLayout::SlateBrushUVRegion, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))));
    }

    /** Logs a source-independent presentation failure only when its slot identity changes. */
    void BuildingMapPresentation::ReportGridFailure(std::size_t slotIndex,
        const BuildingMapGridPlanner::SlotAssignment& assignment,
        const BuildingMapTarget::CompositeTargetInfo& targetInfo,
        std::uint8_t failureKind, const char* event) noexcept
    {
        if (!ShouldLogGridFailure(slotIndex, assignment, failureKind)) return;
        LogGridSlotEvent(slotIndex, assignment, assignment.CommittedContentGeneration,
            targetInfo.Target, event);
    }

    /** Suppresses a repeated failure for the same physical assignment and failure category. */
    bool BuildingMapPresentation::ShouldLogGridFailure(std::size_t slotIndex,
        const BuildingMapGridPlanner::SlotAssignment& assignment,
        std::uint8_t failureKind) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return false;
        auto& slot = gridSlots_[slotIndex];
        if (slot.HasLastFailure &&
            slot.LastFailureAssignmentGeneration == assignment.AssignmentGeneration &&
            slot.LastFailureKind == failureKind) return false;
        slot.LastFailureAssignmentGeneration = assignment.AssignmentGeneration;
        slot.LastFailureKind = failureKind;
        slot.HasLastFailure = true;
        return true;
    }

    /** Logs a bounded slot transition with whichever publication or target identity remains retained. */
    void BuildingMapPresentation::ReportGridSlotEvent(std::size_t slotIndex,
        std::uint8_t failureKind, SDK::UObject* target, const char* event) noexcept
    {
        if (slotIndex >= gridSlots_.size()) return;
        const GridPresentationSlot& slot = gridSlots_[slotIndex];
        BuildingMapGridPlanner::SlotAssignment assignment{};
        assignment.PhysicalSlotIndex = static_cast<std::uint32_t>(slotIndex);
        if (slot.HasPublication)
        {
            assignment.IsAssigned = true;
            assignment.Tile = slot.Tile;
            assignment.Bounds = slot.Bounds;
            assignment.SessionEpoch = slot.SessionEpoch;
            assignment.AssignmentGeneration = slot.AssignmentGeneration;
            assignment.CommittedContentGeneration = slot.ContentGeneration;
        }
        else if (slot.HasTargetIdentity)
        {
            assignment.IsAssigned = true;
            assignment.Tile = slot.TargetTile;
            assignment.Bounds = slot.TargetBounds;
            assignment.SessionEpoch = slot.TargetSessionEpoch;
            assignment.AssignmentGeneration = slot.TargetAssignmentGeneration;
        }
        else if (slot.HasCandidateIdentity)
        {
            assignment.IsAssigned = true;
            assignment.Tile = slot.CandidateTile;
            assignment.Bounds = slot.CandidateBounds;
            assignment.SessionEpoch = slot.CandidateSessionEpoch;
            assignment.AssignmentGeneration = slot.CandidateAssignmentGeneration;
        }
        if (failureKind != 0 && !ShouldLogGridFailure(slotIndex, assignment, failureKind)) return;
        LogGridSlotEvent(slotIndex, assignment, assignment.CommittedContentGeneration, target, event);
    }

    /** Emits presentation identity and bounds for an existing slot event. */
    void BuildingMapPresentation::LogGridSlotEvent(std::size_t slotIndex,
        const BuildingMapGridPlanner::SlotAssignment& assignment,
        std::uint64_t contentGeneration, SDK::UObject* target, const char* event) noexcept
    {
        LOG_INFO("MainMap grid presentation: event=%s epoch=%llu slot=%u N=%lld tile=%lld,%lld assignment=%llu content=%llu target=%p bounds-cm=%lld,%lld,%lld,%lld",
            event ? event : "state", static_cast<unsigned long long>(assignment.SessionEpoch),
            static_cast<unsigned int>(slotIndex), static_cast<long long>(assignment.Tile.GroupingN),
            static_cast<long long>(assignment.Tile.X), static_cast<long long>(assignment.Tile.Y),
            static_cast<unsigned long long>(assignment.AssignmentGeneration),
            static_cast<unsigned long long>(contentGeneration), static_cast<void*>(target),
            static_cast<long long>(assignment.Bounds.MinX),
            static_cast<long long>(assignment.Bounds.MinY),
            static_cast<long long>(assignment.Bounds.MaxX),
            static_cast<long long>(assignment.Bounds.MaxY));
    }

#endif

    /** Loads the packaged UI material once after the existing embedded mount is accepted. */
    bool BuildingMapPresentation::EnsureMaterial(SDK::UObject* worldContext, bool materialResourcesReady)
    {
        if (!materialResourcesReady) return false;
        if (materialInstance_ && materialInstanceDetached_)
        {
            if (!materialInstance_.Reset())
            {
                LogRetirementFailure("withdraw-material-instance-lease-release");
                return false;
            }
            materialInstanceDetached_ = false;
            materialInstanceAttempted_ = false;
            retirementFailureStage_ = nullptr;
        }
        if (materialValidated_ && parentMaterial_ && materialInstance_) return true;
        if (!parentMaterial_)
        {
            if (materialLoadAttempted_) return false;
            materialLoadAttempted_ = true;
            auto* parent = MainMapProof::LoadMaterial(
                "/Game/Mods/MainMap/Materials/M_BuildingPresent.M_BuildingPresent",
                SDK::EMaterialDomain::MD_UI, parentMaterial_);
            if (!parent) return false;
        }
        if (materialInstanceAttempted_) return false;
        materialInstanceAttempted_ = true;
        auto* instance = SDK::UKismetMaterialLibrary::CreateDynamicMaterialInstance(
            worldContext, static_cast<SDK::UMaterialInterface*>(parentMaterial_.Get()), {},
            SDK::EMIDCreationFlags::None);
        if (!instance || !instance->IsA(SDK::UMaterialInstanceDynamic::StaticClass()) ||
            !materialInstance_.Acquire(instance)) return false;
        materialInstanceDetached_ = false;
        materialValidated_ = true;
        return true;
    }

    /** Creates the one retained UImage with the terrain WidgetTree as its Outer and attaches it. */
    bool BuildingMapPresentation::EnsureImage(SDK::UCanvasPanel* canvas, SDK::UWidgetTree* tree)
    {
        auto* image = Image();
        if (image)
        {
            if (MainMapLayout::Read(MainMapLayout::OuterPrivate, image) != tree) return false;
            if (image->GetParent() == canvas)
            {
                auto* material = MaterialInstance();
                if (!material) return false;
                if (MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) != material) image->SetBrushFromMaterial(material);
                return ValidateAttachment(canvas, tree);
            }
            if (image->GetParent() || MainMapLayout::Read(MainMapLayout::WidgetSlot, image)) return false;
        }
        else
        {
            auto* object = SDK::UGameplayStatics::SpawnObject(SDK::UImage::StaticClass(), tree);
            if (!object || !object->IsA(SDK::UImage::StaticClass()) || MainMapLayout::Read(MainMapLayout::OuterPrivate, object) != tree ||
                !image_.Acquire(object)) return false;
            image = static_cast<SDK::UImage*>(object);
            image->SetVisibility(SDK::ESlateVisibility::Collapsed);
            image->SetColorAndOpacity({1, 1, 1, 1});
        }
        auto* material = MaterialInstance();
        if (!material) return false;
        image->SetBrushFromMaterial(material);
        if (MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) != material) return false;
        auto* slot = canvas->AddChildToCanvas(image);
        if (!slot || !slot->IsA(SDK::UCanvasPanelSlot::StaticClass()) || MainMapLayout::Read(MainMapLayout::WidgetSlot, image) != slot) return false;
        const bool attached = ValidateAttachment(canvas, tree);
        if (attached && !firstAttachmentLogged_)
        {
            LOG_INFO("MainMap diagnostics: first presentation attachment established");
            firstAttachmentLogged_ = true;
        }
        return attached;
    }

    /** Confirms WidgetTree Outer, UImage type, parent, CanvasPanelSlot, and material brush identity. */
    bool BuildingMapPresentation::ValidateAttachment(SDK::UCanvasPanel* canvas,
        SDK::UWidgetTree* tree) const noexcept
    {
        auto* image = Image();
        auto* material = MaterialInstance();
        if (!canvas || !tree || !image || !material || !image->IsA(SDK::UImage::StaticClass()) ||
            MainMapLayout::Read(MainMapLayout::OuterPrivate, image) != tree || image->GetParent() != canvas || !MainMapLayout::Read(MainMapLayout::WidgetSlot, image) ||
            !MainMapLayout::Read(MainMapLayout::WidgetSlot, image)->IsA(SDK::UCanvasPanelSlot::StaticClass()) || MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)) != material)
            return false;
        auto* slot = static_cast<SDK::UCanvasPanelSlot*>(MainMapLayout::Read(MainMapLayout::WidgetSlot, image));
        return MainMapLayout::Read(MainMapLayout::PanelSlotParent, slot) == canvas && MainMapLayout::Read(MainMapLayout::PanelSlotContent, slot) == image;
    }

    /** Converts terrain-local Section bounds to CanvasPanelTerrain-local coordinates with Slate geometry. */
    bool BuildingMapPresentation::MapSectionGeometry(const MainMapBuildingLayer::ConsumerContext& context,
        SDK::UCanvasPanel* canvas, const SectionTargetInfo& targetInfo,
        SDK::FVector2D& position, SDK::FVector2D& size) const
    {
        if (!canvas || !std::isfinite(context.originX) || !std::isfinite(context.originY) ||
            !std::isfinite(targetInfo.XMapUnits) || !std::isfinite(targetInfo.YMapUnits) ||
            !std::isfinite(targetInfo.SectionSizeMapUnits) || targetInfo.SectionSizeMapUnits <= 0.0)
            return false;
        if (!MainMapLayout::Read(MainMapLayout::OuterPrivate, canvas) || !MainMapLayout::Read(MainMapLayout::OuterPrivate, canvas)->IsA(SDK::UWidgetTree::StaticClass())) return false;
        auto* tree = static_cast<SDK::UWidgetTree*>(MainMapLayout::Read(MainMapLayout::OuterPrivate, canvas));
        auto* terrainObject = tree ? MainMapLayout::Read(MainMapLayout::OuterPrivate, tree) : nullptr;
        if (!terrainObject || !terrainObject->IsA(SDK::UCrUW_MapMenuTerrain::StaticClass())) return false;
        auto* terrain = static_cast<SDK::UCrUW_MapMenuTerrain*>(terrainObject);
        if (MainMapLayout::Read(MainMapLayout::UserWidgetTree, terrain) != tree || MainMapLayout::Read(MainMapLayout::CanvasPanelTerrain, terrain) != canvas) return false;
        const auto terrainGeometry = terrain->GetPaintSpaceGeometry();
        const auto canvasGeometry = canvas->GetPaintSpaceGeometry();
        const double localX = (targetInfo.XMapUnits - context.originX) / 100.0;
        const double localY = (targetInfo.YMapUnits - context.originY) / 100.0;
        const double localSize = targetInfo.SectionSizeMapUnits / 100.0;
        if (!std::isfinite(localX) || !std::isfinite(localY) || !std::isfinite(localSize) || localSize <= 0.0)
            return false;
        return MapAbsoluteBoundsToCanvas(canvasGeometry, terrainGeometry, localX, localY,
            localSize, localSize, position, size);
    }

    /** Converts both world-rectangle corners between Slate geometries and rejects invalid float slot values. */
    bool BuildingMapPresentation::MapAbsoluteBoundsToCanvas(const SDK::FGeometry& canvasGeometry,
        const SDK::FGeometry& terrainGeometry, double localX, double localY,
        double localWidth, double localHeight,
        SDK::FVector2D& position, SDK::FVector2D& size) const
    {
        const double limit = (std::numeric_limits<float>::max)();
        if (!std::isfinite(localX + localWidth) || !std::isfinite(localY + localHeight) ||
            std::abs(localX) > limit || std::abs(localY) > limit ||
            std::abs(localX + localWidth) > limit || std::abs(localY + localHeight) > limit)
            return false;
        const auto absoluteTopLeft = SDK::USlateBlueprintLibrary::LocalToAbsolute(terrainGeometry,
            {static_cast<float>(localX), static_cast<float>(localY)});
        const auto absoluteBottomRight = SDK::USlateBlueprintLibrary::LocalToAbsolute(terrainGeometry,
            {static_cast<float>(localX + localWidth), static_cast<float>(localY + localHeight)});
        const auto canvasTopLeft = SDK::USlateBlueprintLibrary::AbsoluteToLocal(canvasGeometry, absoluteTopLeft);
        const auto canvasBottomRight = SDK::USlateBlueprintLibrary::AbsoluteToLocal(canvasGeometry, absoluteBottomRight);
        const double width = static_cast<double>(MainMapLayout::X(canvasBottomRight)) - MainMapLayout::X(canvasTopLeft);
        const double height = static_cast<double>(MainMapLayout::Y(canvasBottomRight)) - MainMapLayout::Y(canvasTopLeft);
        const float slotWidth = static_cast<float>(width);
        const float slotHeight = static_cast<float>(height);
        if (!std::isfinite(MainMapLayout::X(canvasTopLeft)) || !std::isfinite(MainMapLayout::Y(canvasTopLeft)) ||
            !std::isfinite(width) || !std::isfinite(height) || width <= 0.0 || height <= 0.0 ||
            std::abs(static_cast<double>(MainMapLayout::X(canvasTopLeft))) > limit ||
            std::abs(static_cast<double>(MainMapLayout::Y(canvasTopLeft))) > limit || width > limit || height > limit ||
            !std::isfinite(slotWidth) || !std::isfinite(slotHeight) || slotWidth <= 0.0f || slotHeight <= 0.0f)
            return false;
        position = {MainMapLayout::X(canvasTopLeft), MainMapLayout::Y(canvasTopLeft)};
        size = {slotWidth, slotHeight};
        return true;
    }

    /** Sets top-left anchors, zero alignment, explicit position/size, and the chosen canvas Z order. */
    bool BuildingMapPresentation::ApplyGeometry(const SDK::FVector2D& position, const SDK::FVector2D& size)
    {
        auto* image = Image();
        if (!image || !MainMapLayout::Read(MainMapLayout::WidgetSlot, image) || !MainMapLayout::Read(MainMapLayout::WidgetSlot, image)->IsA(SDK::UCanvasPanelSlot::StaticClass())) return false;
        auto* slot = static_cast<SDK::UCanvasPanelSlot*>(MainMapLayout::Read(MainMapLayout::WidgetSlot, image));
        const auto currentPosition = slot->GetPosition();
        const auto currentSize = slot->GetSize();
        const auto currentAnchors = slot->GetAnchors();
        const auto currentAlignment = slot->GetAlignment();
        if (!slot->GetAutoSize() && slot->GetZOrder() == 1 &&
            MainMapLayout::X(MainMapLayout::Read(MainMapLayout::AnchorsMinimum, &currentAnchors)) == 0.0f && MainMapLayout::Y(MainMapLayout::Read(MainMapLayout::AnchorsMinimum, &currentAnchors)) == 0.0f &&
            MainMapLayout::X(MainMapLayout::Read(MainMapLayout::AnchorsMaximum, &currentAnchors)) == 0.0f && MainMapLayout::Y(MainMapLayout::Read(MainMapLayout::AnchorsMaximum, &currentAnchors)) == 0.0f &&
            MainMapLayout::X(currentAlignment) == 0.0f && MainMapLayout::Y(currentAlignment) == 0.0f &&
            MainMapLayout::X(currentPosition) == MainMapLayout::X(position) && MainMapLayout::Y(currentPosition) == MainMapLayout::Y(position) &&
            MainMapLayout::X(currentSize) == MainMapLayout::X(size) && MainMapLayout::Y(currentSize) == MainMapLayout::Y(size)) return true;
        slot->SetAutoSize(false);
        slot->SetAnchors({{0, 0}, {0, 0}});
        slot->SetAlignment({0, 0});
        slot->SetPosition(position);
        slot->SetSize(size);
        slot->SetZOrder(1);
        const auto actualPosition = slot->GetPosition();
        const auto actualSize = slot->GetSize();
        const auto anchors = slot->GetAnchors();
        const auto alignment = slot->GetAlignment();
        return slot->GetAutoSize() == false && slot->GetZOrder() == 1 &&
            MainMapLayout::X(MainMapLayout::Read(MainMapLayout::AnchorsMinimum, &anchors)) == 0.0f && MainMapLayout::Y(MainMapLayout::Read(MainMapLayout::AnchorsMinimum, &anchors)) == 0.0f &&
            MainMapLayout::X(MainMapLayout::Read(MainMapLayout::AnchorsMaximum, &anchors)) == 0.0f && MainMapLayout::Y(MainMapLayout::Read(MainMapLayout::AnchorsMaximum, &anchors)) == 0.0f &&
            MainMapLayout::X(alignment) == 0.0f && MainMapLayout::Y(alignment) == 0.0f &&
            MainMapLayout::X(actualPosition) == MainMapLayout::X(position) && MainMapLayout::Y(actualPosition) == MainMapLayout::Y(position) &&
            MainMapLayout::X(actualSize) == MainMapLayout::X(size) && MainMapLayout::Y(actualSize) == MainMapLayout::Y(size);
    }

    /** Binds BuildingTarget and validates the dynamic material's observable texture readback. */
    bool BuildingMapPresentation::BindTarget(SDK::UTextureRenderTarget2D* target)
    {
        auto* material = MaterialInstance();
        if (!material || !target) return false;
        const auto parameter = SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"BuildingTarget"));
        material->SetTextureParameterValue(parameter, target);
        return material->K2_GetTextureParameterValue(parameter) == target;
    }

    /** Reads back the active BuildingTarget without rewriting an unchanged material parameter. */
    bool BuildingMapPresentation::IsTargetBound(SDK::UTextureRenderTarget2D* target) const noexcept
    {
        auto* material = MaterialInstance();
        if (!material) return false;
        const auto parameter = SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"BuildingTarget"));
        return material->K2_GetTextureParameterValue(parameter) == target;
    }

    /** Rebinds the last valid target after a candidate parameter update fails. */
    bool BuildingMapPresentation::RestoreCurrentTarget() noexcept
    {
        auto* material = MaterialInstance();
        if (!material || !presentedTargetValid_) return false;
        auto* target = static_cast<SDK::UTextureRenderTarget2D*>(target_.Get());
        if (!target) return false;
        const auto parameter = SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"BuildingTarget"));
        material->SetTextureParameterValue(parameter, target);
        return material->K2_GetTextureParameterValue(parameter) == target;
    }

    /** Reuses a target identity or transactionally changes the MID binding while retaining both sides. */
    bool BuildingMapPresentation::SynchronizeTarget(const SectionTargetInfo& targetInfo,
        const SDK::FVector2D& position, const SDK::FVector2D& size)
    {
        auto* image = Image();
        auto* candidate = static_cast<SDK::UTextureRenderTarget2D*>(targetInfo.Target);
        if (!image || !candidate || !candidate->IsA(SDK::UTextureRenderTarget2D::StaticClass()) ||
            targetInfo.Width <= 0 || targetInfo.Height <= 0 || MainMapLayout::Read(MainMapLayout::RenderTargetSizeX, candidate) != targetInfo.Width ||
            MainMapLayout::Read(MainMapLayout::RenderTargetSizeY, candidate) != targetInfo.Height ||
            MainMapLayout::Read(MainMapLayout::RenderTargetFormat, candidate) != SDK::ETextureRenderTargetFormat::RTF_RGBA16f ||
            MainMapLayout::Read(MainMapLayout::RenderTargetForceLinearGamma, candidate) == 0) return false;
        if (candidateTarget_)
        {
            if (!presentedTargetValid_)
            {
                WithdrawTarget();
                return false;
            }
            if (!RestoreCurrentTarget())
            {
                HideImage();
                return false;
            }
            if (!candidateTarget_.Reset())
            {
                LogRetirementFailure("candidate-target-lease-release");
                return false;
            }
            retirementFailureStage_ = nullptr;
        }
        if (retiredTarget_) RetryRetiredTarget();
        if (candidate == target_.Get())
        {
            if (presentedTargetValid_ &&
                (targetInfo.GridX != presentedInfo_.GridX || targetInfo.GridY != presentedInfo_.GridY ||
                 targetInfo.XMapUnits != presentedInfo_.XMapUnits ||
                 targetInfo.YMapUnits != presentedInfo_.YMapUnits ||
                 targetInfo.SectionSizeMapUnits != presentedInfo_.SectionSizeMapUnits ||
                 targetInfo.Width != presentedInfo_.Width || targetInfo.Height != presentedInfo_.Height))
                return false;
            if (!IsTargetBound(candidate) && !BindTarget(candidate))
            {
                const bool restored = RestoreCurrentTarget();
                if (restored && presentedTargetValid_) ShowImage();
                else HideImage();
                return false;
            }
            if (!ApplyGeometry(position, size))
            {
                const bool restored = presentedTargetValid_ && RestoreDisplayedGeometry();
                if (restored) ShowImage();
                else HideImage();
                return false;
            }
            presentedInfo_ = targetInfo;
            presentedTargetValid_ = true;
            return ShowImage();
        }
        if (candidateTarget_ || retiredTarget_ || !candidateTarget_.Acquire(candidate)) return false;
        if (!BindTarget(candidate) || !ApplyGeometry(position, size))
        {
            const bool restored = RestoreCurrentTarget() &&
                (!presentedTargetValid_ || RestoreDisplayedGeometry());
            if (restored && presentedTargetValid_)
                image->SetVisibility(SDK::ESlateVisibility::HitTestInvisible);
            else
                HideImage();
            if (!restored && !presentedTargetValid_)
            {
                WithdrawTarget();
                return false;
            }
            if (restored)
            {
                if (!candidateTarget_.Reset())
                    LogRetirementFailure("candidate-target-lease-release");
                else
                    retirementFailureStage_ = nullptr;
            }
            return false;
        }
        const SectionTargetInfo oldInfo = presentedInfo_;
        const bool hadOldTarget = presentedTargetValid_;
        if (target_) retiredTarget_ = std::move(target_);
        target_ = std::move(candidateTarget_);
        presentedInfo_ = targetInfo;
        presentedTargetValid_ = true;
        if (hadOldTarget)
        {
            LOG_INFO("MainMap diagnostics: presentation target changed old=%lld,%lld revision=%llu new=%lld,%lld revision=%llu",
                static_cast<long long>(oldInfo.GridX), static_cast<long long>(oldInfo.GridY),
                static_cast<unsigned long long>(oldInfo.Revision),
                static_cast<long long>(targetInfo.GridX), static_cast<long long>(targetInfo.GridY),
                static_cast<unsigned long long>(targetInfo.Revision));
        }
        else
        {
            LOG_INFO("MainMap diagnostics: presentation target bound grid=%lld,%lld revision=%llu",
                static_cast<long long>(targetInfo.GridX), static_cast<long long>(targetInfo.GridY),
                static_cast<unsigned long long>(targetInfo.Revision));
        }
        if (!ShowImage()) return false;
        RetryRetiredTarget();
        return true;
    }

    /** Restores the previous Section's canvas rectangle after an uncommitted candidate update. */
    bool BuildingMapPresentation::RestoreDisplayedGeometry()
    {
        if (!presentedTargetValid_) return false;
        MainMapBuildingLayer::ConsumerContext context{};
        if (!MainMapBuildingLayer::TryGetConsumerContext(context) || !context.epoch || context.epoch != epoch_)
            return false;
        SDK::UCanvasPanel* canvas = nullptr;
        SDK::UWidgetTree* tree = nullptr;
        if (!MainMapBuildingLayer::TryGetTilePresentationContext(canvas, tree) ||
            !ValidateAttachment(canvas, tree)) return false;
        SDK::FVector2D position{};
        SDK::FVector2D size{};
        return MapSectionGeometry(context, canvas, presentedInfo_, position, size) && ApplyGeometry(position, size);
    }

    /** Hides the image and clears the material target before releasing the current target lease. */
    bool BuildingMapPresentation::WithdrawTarget() noexcept
    {
        HideImage();
        auto* image = Image();
        if (image)
        {
            image->SetBrushFromMaterial(nullptr);
            if (MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))
            {
                LogRetirementFailure("withdraw-image-brush-still-bound");
                return false;
            }
        }
        materialInstanceDetached_ = true;
        if (materialInstance_ && !materialInstance_.Reset())
        {
            LogRetirementFailure("withdraw-material-instance-lease-release");
            return false;
        }
        materialInstanceDetached_ = false;
        materialInstanceAttempted_ = false;
        materialValidated_ = false;
        presentedTargetValid_ = false;
        presentedInfo_ = {};
        const bool released = ReleaseDetachedResources(false);
        if (released) retirementFailureStage_ = nullptr;
        return released;
    }

    /** Retries release of a target whose material binding has already been replaced or cleared. */
    bool BuildingMapPresentation::RetryRetiredTarget() noexcept
    {
        if (retiredTarget_.Reset())
        {
            retirementFailureStage_ = nullptr;
            return true;
        }
        LogRetirementFailure("retired-target-lease-release");
        return false;
    }

    /** Collapses the image without releasing any object that may still be referenced by Slate. */
    void BuildingMapPresentation::HideImage() noexcept
    {
        auto* image = Image();
        if (!image || image->GetVisibility() == SDK::ESlateVisibility::Collapsed) return;
        image->SetVisibility(SDK::ESlateVisibility::Collapsed);
        LOG_INFO("MainMap diagnostics: presentation hidden or withdrawn");
    }

    /** Sets HitTestInvisible only when needed and confirms the widget accepted visibility. */
    bool BuildingMapPresentation::ShowImage() noexcept
    {
        auto* image = Image();
        if (!image) return false;
        const bool becomingVisible = image->GetVisibility() != SDK::ESlateVisibility::HitTestInvisible;
        if (becomingVisible)
            image->SetVisibility(SDK::ESlateVisibility::HitTestInvisible);
        const bool visible = image->GetVisibility() == SDK::ESlateVisibility::HitTestInvisible;
        if (visible && becomingVisible)
        {
            LOG_INFO("MainMap diagnostics: presentation became visible grid=%lld,%lld revision=%llu",
                static_cast<long long>(presentedInfo_.GridX), static_cast<long long>(presentedInfo_.GridY),
                static_cast<unsigned long long>(presentedInfo_.Revision));
        }
        return visible;
    }

    /** Returns the retained dynamic material instance, if available. */
    SDK::UMaterialInstanceDynamic* BuildingMapPresentation::MaterialInstance() const noexcept
    {
        auto* object = materialInstance_.Get();
        return object && object->IsA(SDK::UMaterialInstanceDynamic::StaticClass())
            ? static_cast<SDK::UMaterialInstanceDynamic*>(object) : nullptr;
    }

    /** Returns the retained image widget, if available. */
    SDK::UImage* BuildingMapPresentation::Image() const noexcept
    {
        auto* object = image_.Get();
        return object && object->IsA(SDK::UImage::StaticClass()) ? static_cast<SDK::UImage*>(object) : nullptr;
    }

    /** Logs a changed retirement failure stage once and suppresses identical retry messages. */
    void BuildingMapPresentation::LogRetirementFailure(const char* stage) noexcept
    {
        if (retirementFailureStage_ == stage) return;
        retirementFailureStage_ = stage;
        LOG_WARN("MainMap diagnostics: presentation retirement failed stage=%s epoch=%llu section=%d grid=%lld,%lld revision=%llu",
            stage, static_cast<unsigned long long>(epoch_), presentedTargetValid_ ? 1 : 0,
            static_cast<long long>(presentedInfo_.GridX), static_cast<long long>(presentedInfo_.GridY),
            static_cast<unsigned long long>(presentedInfo_.Revision));
    }

    /** Releases the MID before target leases after its brush reference has been removed. */
    bool BuildingMapPresentation::ReleaseDetachedResources(bool fullRetirement) noexcept
    {
        if (materialInstance_ && !materialInstance_.Reset())
        {
            LogRetirementFailure("material-instance-lease-release");
            return false;
        }
        materialInstanceDetached_ = false;
        retirementFailureStage_ = nullptr;
        if (!target_.Reset())
        {
            LogRetirementFailure("current-target-lease-release");
            return false;
        }
        retirementFailureStage_ = nullptr;
        if (!candidateTarget_.Reset())
        {
            LogRetirementFailure("candidate-target-lease-release");
            return false;
        }
        retirementFailureStage_ = nullptr;
        if (!retiredTarget_.Reset())
        {
            LogRetirementFailure("retired-target-lease-release");
            return false;
        }
        retirementFailureStage_ = nullptr;
        if (fullRetirement && !image_.Reset())
        {
            LogRetirementFailure("image-lease-release");
            return false;
        }
        retirementFailureStage_ = nullptr;
        if (fullRetirement && !parentMaterial_.Reset())
        {
            LogRetirementFailure("parent-material-lease-release");
            return false;
        }
        retirementFailureStage_ = nullptr;
        return true;
    }

    /** Detaches widgets before releasing leases and retains retry state after any failed release. */
    bool BuildingMapPresentation::Retire(bool widgetDestructionStarted) noexcept
    {
        if (!MainMapNative::CanOperate() || !MainMapNative::IsGameThread())
        {
            LogRetirementFailure("native-admission-or-game-thread");
            return false;
        }
        if (!RetireGridSlots())
        {
            return false;
        }
        if (!RetireLegacySingleSection(widgetDestructionStarted)) return false;
        ResetPresentationSession();
#if defined(_DEBUG)
        BuildingMapGridPlanner::SlotAssignment assignment{};
        LogGridSlotEvent(gridSlots_.size(), assignment, 0, nullptr, "cleanup-complete");
#endif
        return true;
    }

    /** Detaches and releases the inactive single-image resource set after grid UI withdrawal. */
    bool BuildingMapPresentation::RetireLegacySingleSection(bool widgetDestructionStarted) noexcept
    {
        if (!widgetDetached_ && widgetDestructionStarted)
        {
            LogRetirementFailure("widget-destruction-started-before-detachment");
            return false;
        }
        if (!widgetDetached_)
        {
            HideImage();
            auto* image = Image();
            if (image)
            {
                image->RemoveFromParent();
                if (image->GetParent())
                {
                    LogRetirementFailure("image-parent-not-cleared-after-remove");
                    return false;
                }
                if (MainMapLayout::Read(MainMapLayout::WidgetSlot, image))
                {
                    LogRetirementFailure("image-slot-not-cleared-after-remove");
                    return false;
                }
                image->SetBrushFromMaterial(nullptr);
                if (MainMapLayout::Read(MainMapLayout::SlateBrushResourceObject, &MainMapLayout::Read(MainMapLayout::ImageBrush, image)))
                {
                    LogRetirementFailure("image-brush-still-references-material");
                    return false;
                }
            }
            widgetDetached_ = true;
            materialInstanceDetached_ = true;
        }
        return ReleaseDetachedResources(true);
    }

    /** Clears cached session and geometry identities after all presentation leases are released. */
    void BuildingMapPresentation::ResetPresentationSession() noexcept
    {
        presentedInfo_ = {};
        epoch_ = 0;
        materialLoadAttempted_ = false;
        materialInstanceAttempted_ = false;
        materialValidated_ = false;
        presentedTargetValid_ = false;
        widgetDetached_ = false;
        materialInstanceDetached_ = false;
        retirementFailureStage_ = nullptr;
        lastGridCanvasIdentity_ = 0;
        lastGridTreeIdentity_ = 0;
    }
}
