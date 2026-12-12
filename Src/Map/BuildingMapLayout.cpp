/**
 * Implements the reversible, optional layout of the five native map-menu
 * siblings. Discovery and snapshots occur once; later ticks only observe the
 * menu, configuration and live root dimensions until a layout change is needed.
 */
#include "BuildingMapLayout.h"

#include "plugin_helpers.h"

#include <algorithm>
#include <cmath>
#include "Native/RuntimeLayout.h"

namespace MainMapBuildingLayout
{
    namespace
    {
        constexpr float kTolerance = 0.05f;
        constexpr double kOuterMargin = 32.0;
        constexpr double kPanelGap = 24.0;
        constexpr double kLegendWidth = 360.0;
        constexpr double kLegendHeight = 720.0;
        constexpr double kFrameAspect = 1696.3378 / 977.04803;
        constexpr double kFrameMapLeft = 20.0;
        constexpr double kFrameMapTop = 52.0;
        constexpr double kFrameMapRight = 25.2864;
        constexpr double kFrameMapBottom = 24.766;
        constexpr std::chrono::milliseconds kSlateSettlement{500};
    }

    /** Rejects invalid and terminating UObject outer chains before typed access. */
    bool BuildingMapLayout::IsLiveObject(SDK::UObject* object)
    {
        if (!object)
            return false;

        const auto forbidden = SDK::EObjectFlags::ClassDefaultObject | SDK::EObjectFlags::ArchetypeObject |
            SDK::EObjectFlags::InheritableComponentTemplate | SDK::EObjectFlags::BeginDestroyed |
            SDK::EObjectFlags::FinishDestroyed;
        for (int depth = 0; object && depth < 32; ++depth, object = MainMapLayout::Read(MainMapLayout::OuterPrivate, object))
        {
            if ((static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::ObjectFlags, object)) & static_cast<unsigned>(forbidden)) != 0)
                return false;
        }

        return object == nullptr;
    }

    /** Detects irreversible destruction without invoking methods on the slot. */
    bool BuildingMapLayout::IsBeingDestroyed(SDK::UObject* object)
    {
        const auto destroyed = SDK::EObjectFlags::BeginDestroyed | SDK::EObjectFlags::FinishDestroyed;
        for (int depth = 0; object && depth < 32; ++depth, object = MainMapLayout::Read(MainMapLayout::OuterPrivate, object))
        {
            if ((static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::ObjectFlags, object)) & static_cast<unsigned>(destroyed)) != 0)
                return true;
        }
        return false;
    }

    /** Names a missing object, terminating outer, or invalid outer chain for failure logs. */
    const char* BuildingMapLayout::GetObjectFailure(SDK::UObject* object)
    {
        if (!object)
            return "unavailable";

        const auto forbidden = SDK::EObjectFlags::ClassDefaultObject | SDK::EObjectFlags::ArchetypeObject |
            SDK::EObjectFlags::InheritableComponentTemplate | SDK::EObjectFlags::BeginDestroyed |
            SDK::EObjectFlags::FinishDestroyed;
        for (int depth = 0; object && depth < 32; ++depth, object = MainMapLayout::Read(MainMapLayout::OuterPrivate, object))
        {
            if ((static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::ObjectFlags, object)) & static_cast<unsigned>(forbidden)) != 0)
                return "terminating-or-non-instance";
        }

        return object == nullptr ? "available" : "invalid-outer-chain";
    }

    /** Compares finite points using a small tolerance for Slate float readback. */
    bool BuildingMapLayout::SamePoint(const SDK::FVector2D& left, const SDK::FVector2D& right)
    {
        return std::isfinite(MainMapLayout::X(left)) && std::isfinite(MainMapLayout::Y(left)) &&
            std::abs(MainMapLayout::X(left) - MainMapLayout::X(right)) <= kTolerance &&
            std::abs(MainMapLayout::Y(left) - MainMapLayout::Y(right)) <= kTolerance;
    }

    /** Checks a direct panel child and its exact canvas slot before caching it. */
    bool BuildingMapLayout::FindChild(SDK::UPanelWidget* parent, const char* name,
        SDK::UClass* type, SDK::UWidget*& child) const
    {
        child = nullptr;
        if (!IsLiveObject(parent) || !name || !type)
            return false;

        const int32_t count = parent->GetChildrenCount();
        if (count < 0 || count > 16)
            return false;

        for (int32_t index = 0; index < count; ++index)
        {
            auto* candidate = parent->GetChildAt(index);
            if (!IsLiveObject(candidate) || candidate->GetParent() != parent)
                return false;

            auto* slot = MainMapLayout::Read(MainMapLayout::WidgetSlot, candidate);
            if (!IsLiveObject(slot) || MainMapLayout::Read(MainMapLayout::PanelSlotContent, slot) != candidate || MainMapLayout::Read(MainMapLayout::PanelSlotParent, slot) != parent)
                return false;

            if (candidate->GetName() != name)
                continue;

            if (child || !candidate->IsA(type))
                return false;

            child = candidate;
        }

        return child != nullptr;
    }

    /** Validates a widget's current canvas slot without changing native state. */
    bool BuildingMapLayout::ValidateCanvasSlot(SDK::UWidget* widget,
        SDK::UPanelWidget* parent, SDK::UCanvasPanelSlot*& slot) const
    {
        slot = nullptr;
        if (!IsLiveObject(widget) || !IsLiveObject(parent) || widget->GetParent() != parent)
            return false;

        auto* candidate = MainMapLayout::Read(MainMapLayout::WidgetSlot, widget);
        if (!IsLiveObject(candidate) || !candidate->IsA(SDK::UCanvasPanelSlot::StaticClass()))
            return false;

        auto* canvasSlot = static_cast<SDK::UCanvasPanelSlot*>(candidate);
        if (MainMapLayout::Read(MainMapLayout::PanelSlotParent, canvasSlot) != parent || MainMapLayout::Read(MainMapLayout::PanelSlotContent, canvasSlot) != widget)
            return false;

        slot = canvasSlot;
        return true;
    }

    /** Discovers the named native siblings and validates only their required relationships. */
    bool BuildingMapLayout::Discover(SDK::UCrUW_MapMenu* menu, Widgets& widgets)
    {
        if (!IsLiveObject(menu) || !menu->IsA(SDK::UCrUW_MapMenu::StaticClass()))
            return false;

        widgets.tree = MainMapLayout::Read(MainMapLayout::UserWidgetTree, menu);
        if (!IsLiveObject(widgets.tree) || MainMapLayout::Read(MainMapLayout::OuterPrivate, widgets.tree) != menu)
            return false;

        auto* rootWidget = MainMapLayout::Read(MainMapLayout::WidgetTreeRootWidget, widgets.tree);
        if (!IsLiveObject(rootWidget) || !rootWidget->IsA(SDK::UOverlay::StaticClass()) ||
            MainMapLayout::Read(MainMapLayout::OuterPrivate, rootWidget) != widgets.tree || rootWidget->GetParent())
            return false;

        widgets.root = static_cast<SDK::UOverlay*>(rootWidget);
        SDK::UWidget* canvasWidget = nullptr;
        if (!FindChild(widgets.root, "CanvasPanel_32", SDK::UCanvasPanel::StaticClass(), canvasWidget))
            return false;

        widgets.canvas = static_cast<SDK::UCanvasPanel*>(canvasWidget);
        auto* rootSlot = MainMapLayout::Read(MainMapLayout::WidgetSlot, widgets.canvas);
        if (MainMapLayout::Read(MainMapLayout::OuterPrivate, widgets.canvas) != widgets.tree || !IsLiveObject(rootSlot) ||
            !rootSlot->IsA(SDK::UOverlaySlot::StaticClass()))
            return false;
        widgets.canvasRootSlot = static_cast<SDK::UOverlaySlot*>(rootSlot);
        if (MainMapLayout::Read(MainMapLayout::PanelSlotParent, widgets.canvasRootSlot) != widgets.root ||
            MainMapLayout::Read(MainMapLayout::PanelSlotContent, widgets.canvasRootSlot) != widgets.canvas)
            return false;

        SDK::UWidget* legendWidget = nullptr;
        SDK::UWidget* zoomWidget = nullptr;
        SDK::UWidget* frameWidget = nullptr;
        SDK::UWidget* mapWidget = nullptr;
        SDK::UWidget* buttonsWidget = nullptr;
        if (!FindChild(widgets.canvas, "MapMenuLegend", SDK::UCrUW_MapMenuLegend::StaticClass(), legendWidget) ||
            !FindChild(widgets.canvas, "MapMenuZoomSlider", SDK::UCrUW_MapMenuZoomSlider::StaticClass(), zoomWidget) ||
            !FindChild(widgets.canvas, "MapAreaFrame", SDK::UOverlay::StaticClass(), frameWidget) ||
            !FindChild(widgets.canvas, "MapMenuMapArea", SDK::UCrUW_MapMenuMapArea::StaticClass(), mapWidget) ||
            !FindChild(widgets.canvas, "CP_Buttons", SDK::UCanvasPanel::StaticClass(), buttonsWidget))
            return false;

        if (legendWidget != MainMapLayout::Read(MainMapLayout::MapMenuLegend, menu) || zoomWidget != MainMapLayout::Read(MainMapLayout::MapMenuZoomSlider, menu) ||
            mapWidget != MainMapLayout::Read(MainMapLayout::MapMenuMapArea, menu))
            return false;

        return ValidateCanvasSlot(static_cast<SDK::UWidget*>(legendWidget), widgets.canvas, widgets.legendSlot) &&
            ValidateCanvasSlot(static_cast<SDK::UWidget*>(zoomWidget), widgets.canvas, widgets.zoomSlot) &&
            ValidateCanvasSlot(frameWidget, widgets.canvas, widgets.frameSlot) &&
            ValidateCanvasSlot(mapWidget, widgets.canvas, widgets.mapSlot) &&
            ValidateCanvasSlot(buttonsWidget, widgets.canvas, widgets.buttonsSlot);
    }

    /** Captures original properties and retains the five widgets, five slots and root slot. */
    bool BuildingMapLayout::Capture(SDK::UCrUW_MapMenu* menu, const Widgets& widgets)
    {
        if (!menu_.Acquire(menu) || !canvasRootSlot_.Acquire(widgets.canvasRootSlot))
            return false;

        originalHorizontal_ = MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, widgets.canvasRootSlot);
        originalVertical_ = MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, widgets.canvasRootSlot);
        if (originalHorizontal_ != SDK::EHorizontalAlignment::HAlign_Center ||
            originalVertical_ != SDK::EVerticalAlignment::VAlign_Center)
            return false;

        SlotState* states[] = {&legend_, &zoom_, &frame_, &map_, &buttons_};
        SDK::UWidget* widgetList[] = {
            MainMapLayout::Read(MainMapLayout::MapMenuLegend, menu), MainMapLayout::Read(MainMapLayout::MapMenuZoomSlider, menu), MainMapLayout::Read(MainMapLayout::PanelSlotContent, widgets.frameSlot),
            MainMapLayout::Read(MainMapLayout::MapMenuMapArea, menu), MainMapLayout::Read(MainMapLayout::PanelSlotContent, widgets.buttonsSlot)};
        SDK::UCanvasPanelSlot* slotList[] = {
            widgets.legendSlot, widgets.zoomSlot, widgets.frameSlot, widgets.mapSlot, widgets.buttonsSlot};
        const SDK::FVector2D expectedAlignments[] = {
            {1.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}};

        for (int index = 0; index < 5; ++index)
        {
            const auto anchors = slotList[index]->GetAnchors();
            const auto alignment = slotList[index]->GetAlignment();
            const auto size = slotList[index]->GetSize();
            const auto layout = slotList[index]->GetLayout();
            if (!SamePoint(MainMapLayout::Read(MainMapLayout::AnchorsMinimum, &anchors), {0.0f, 0.0f}) ||
                !SamePoint(MainMapLayout::Read(MainMapLayout::AnchorsMaximum, &anchors), {0.0f, 0.0f}) ||
                !SamePoint(alignment, expectedAlignments[index]) || slotList[index]->GetAutoSize() ||
                !std::isfinite(MainMapLayout::X(size)) || !std::isfinite(MainMapLayout::Y(size)) || MainMapLayout::X(size) <= 0 || MainMapLayout::Y(size) <= 0 ||
                !std::isfinite(MainMapLayout::Read(MainMapLayout::MarginLeft, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))) || !std::isfinite(MainMapLayout::Read(MainMapLayout::MarginTop, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))) ||
                !std::isfinite(MainMapLayout::Read(MainMapLayout::MarginRight, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))) || !std::isfinite(MainMapLayout::Read(MainMapLayout::MarginBottom, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))))
                return false;

            states[index]->name = index == 0 ? "legend" : index == 1 ? "zoom" :
                index == 2 ? "frame" : index == 3 ? "map" : "buttons";
            if (!states[index]->slot.Acquire(slotList[index]))
                return false;

            states[index]->widget = widgetList[index];
            states[index]->original.position = {MainMapLayout::Read(MainMapLayout::MarginLeft, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginTop, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))};
            states[index]->original.size = {MainMapLayout::Read(MainMapLayout::MarginRight, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginBottom, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))};
            states[index]->original.alignment = MainMapLayout::Read(MainMapLayout::AnchorDataAlignment, &layout);
            states[index]->applied = states[index]->original;
        }

        capturedWidgets_ = widgets;
        captured_ = true;
        restored_ = true;
        return true;
    }

    /** Measures native outer control roots only when expansion or available size changes. */
    bool BuildingMapLayout::MeasureControlSizes(SDK::FVector2D& legendSize,
        SDK::FVector2D& zoomSize, SDK::FVector2D& buttonsSize) const
    {
        const auto legendDesired = legend_.widget->GetDesiredSize();
        const auto zoomDesired = zoom_.widget->GetDesiredSize();
        const auto buttonsDesired = buttons_.widget->GetDesiredSize();
        const auto legendOriginal = legend_.original.size;
        const auto zoomOriginal = zoom_.original.size;
        const auto buttonsOriginal = buttons_.original.size;
        if (!std::isfinite(MainMapLayout::X(legendDesired)) || !std::isfinite(MainMapLayout::Y(legendDesired)) ||
            !std::isfinite(MainMapLayout::X(zoomDesired)) || !std::isfinite(MainMapLayout::Y(zoomDesired)) ||
            !std::isfinite(MainMapLayout::X(buttonsDesired)) || !std::isfinite(MainMapLayout::Y(buttonsDesired)))
            return false;

        legendSize = {static_cast<float>((std::max)({kLegendWidth, static_cast<double>(MainMapLayout::X(legendOriginal)),
                static_cast<double>(MainMapLayout::X(legendDesired))})),
            static_cast<float>((std::max)({kLegendHeight, static_cast<double>(MainMapLayout::Y(legendOriginal)),
                static_cast<double>(MainMapLayout::Y(legendDesired))}))};
        zoomSize = {static_cast<float>((std::max)(static_cast<double>(MainMapLayout::X(zoomOriginal)),
                static_cast<double>(MainMapLayout::X(zoomDesired)))),
            static_cast<float>((std::max)(static_cast<double>(MainMapLayout::Y(zoomOriginal)),
                static_cast<double>(MainMapLayout::Y(zoomDesired))))};
        buttonsSize = {static_cast<float>((std::max)(static_cast<double>(MainMapLayout::X(buttonsOriginal)),
                static_cast<double>(MainMapLayout::X(buttonsDesired)))),
            static_cast<float>((std::max)(static_cast<double>(MainMapLayout::Y(buttonsOriginal)),
                static_cast<double>(MainMapLayout::Y(buttonsDesired))))};
        return MainMapLayout::X(zoomSize) > 0 && MainMapLayout::Y(zoomSize) > 0 && MainMapLayout::X(buttonsSize) > 0 && MainMapLayout::Y(buttonsSize) > 0;
    }

    /** Computes the proposed margins and frame-fit layout from live root geometry. */
    bool BuildingMapLayout::Calculate(const SDK::FVector2D& rootSize, Plan& plan) const
    {
        if (!std::isfinite(MainMapLayout::X(rootSize)) || !std::isfinite(MainMapLayout::Y(rootSize)) || MainMapLayout::X(rootSize) <= 0 || MainMapLayout::Y(rootSize) <= 0)
            return false;

        SDK::FVector2D legendSize{};
        SDK::FVector2D zoomSize{};
        SDK::FVector2D buttonsSize{};
        if (!MeasureControlSizes(legendSize, zoomSize, buttonsSize))
            return false;

        plan.available = rootSize;
        const double frameLeft = kOuterMargin + MainMapLayout::X(legendSize) + kPanelGap;
        const double frameRight = MainMapLayout::X(rootSize) - kOuterMargin - MainMapLayout::X(zoomSize) - kPanelGap;
        const double frameBottom = MainMapLayout::Y(rootSize) - kOuterMargin - MainMapLayout::Y(buttonsSize) - kPanelGap;
        const double availableWidth = frameRight - frameLeft;
        const double availableHeight = frameBottom - kOuterMargin;
        if (!std::isfinite(availableWidth) || !std::isfinite(availableHeight) ||
            availableWidth <= kFrameMapLeft + kFrameMapRight ||
            availableHeight <= kFrameMapTop + kFrameMapBottom ||
            MainMapLayout::Y(legendSize) + 2.0 * kOuterMargin > MainMapLayout::Y(rootSize))
            return false;

        const double scale = (std::min)(availableWidth / 1696.3378, availableHeight / 977.04803);
        const double frameWidth = 1696.3378 * scale;
        const double frameHeight = 977.04803 * scale;
        if (!std::isfinite(scale) || scale <= 0 || std::abs(frameWidth / frameHeight - kFrameAspect) > 0.001)
            return false;

        plan.legendPosition = {static_cast<float>(kOuterMargin), static_cast<float>(kOuterMargin)};
        plan.framePosition = {static_cast<float>(frameLeft + (availableWidth - frameWidth) * 0.5),
            static_cast<float>(kOuterMargin)};
        plan.frameSize = {static_cast<float>(frameWidth), static_cast<float>(frameHeight)};
        plan.mapPosition = {MainMapLayout::X(plan.framePosition) + static_cast<float>(kFrameMapLeft),
            MainMapLayout::Y(plan.framePosition) + static_cast<float>(kFrameMapTop)};
        plan.mapSize = {MainMapLayout::X(plan.frameSize) - static_cast<float>(kFrameMapLeft + kFrameMapRight),
            MainMapLayout::Y(plan.frameSize) - static_cast<float>(kFrameMapTop + kFrameMapBottom)};
        plan.zoomPosition = {MainMapLayout::X(plan.framePosition) + MainMapLayout::X(plan.frameSize) + static_cast<float>(kPanelGap),
            MainMapLayout::Y(plan.framePosition) + static_cast<float>(kFrameMapTop)};
        plan.buttonsSize = buttonsSize;
        plan.buttonsPosition = {MainMapLayout::X(rootSize) - static_cast<float>(kOuterMargin) - MainMapLayout::X(plan.buttonsSize),
            MainMapLayout::Y(rootSize) - static_cast<float>(kOuterMargin) - MainMapLayout::Y(plan.buttonsSize)};
        return std::isfinite(MainMapLayout::X(plan.mapSize)) && std::isfinite(MainMapLayout::Y(plan.mapSize)) &&
            MainMapLayout::X(plan.mapSize) > 0 && MainMapLayout::Y(plan.mapSize) > 0;
    }

    /** Writes a requested position only when live slot values differ and verifies native readback. */
    bool BuildingMapLayout::WritePosition(SDK::UCanvasPanelSlot* slot, SlotState& state,
        const SDK::FVector2D& value)
    {
        auto layout = slot->GetLayout();
        const SDK::FVector2D current{MainMapLayout::Read(MainMapLayout::MarginLeft, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginTop, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))};
        state.applied.position = value;
        state.positionOwned = true;
        if (!SamePoint(current, value))
        {
            slot->SetPosition(value);
            layout = slot->GetLayout();
        }
        return SamePoint({MainMapLayout::Read(MainMapLayout::MarginLeft, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginTop, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))}, value);
    }

    /** Writes a requested size only when live slot values differ and verifies native readback. */
    bool BuildingMapLayout::WriteSize(SDK::UCanvasPanelSlot* slot, SlotState& state,
        const SDK::FVector2D& value)
    {
        auto layout = slot->GetLayout();
        const SDK::FVector2D current{MainMapLayout::Read(MainMapLayout::MarginRight, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginBottom, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))};
        state.applied.size = value;
        state.sizeOwned = true;
        if (!SamePoint(current, value))
        {
            slot->SetSize(value);
            layout = slot->GetLayout();
        }
        return SamePoint({MainMapLayout::Read(MainMapLayout::MarginRight, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginBottom, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))}, value);
    }

    /** Sets a slot alignment and verifies the native readback. */
    bool BuildingMapLayout::WriteAlignment(SDK::UCanvasPanelSlot* slot, SlotState& state,
        const SDK::FVector2D& value)
    {
        if (!SamePoint(slot->GetAlignment(), value))
        {
            state.applied.alignment = value;
            state.alignmentOwned = true;
            slot->SetAlignment(value);
        }
        else
        {
            state.applied.alignment = value;
            state.alignmentOwned = true;
        }

        return SamePoint(slot->GetAlignment(), value);
    }

    /** Applies the root fill and the five planned point-slot changes in a fixed order. */
    bool BuildingMapLayout::Apply(const Widgets& widgets, const Plan& plan)
    {
        if (MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, widgets.canvasRootSlot) != originalHorizontal_ &&
            MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, widgets.canvasRootSlot) != SDK::EHorizontalAlignment::HAlign_Fill)
            return false;
        if (MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, widgets.canvasRootSlot) != originalVertical_ &&
            MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, widgets.canvasRootSlot) != SDK::EVerticalAlignment::VAlign_Fill)
            return false;

        SlotState* states[] = {&legend_, &frame_, &map_, &zoom_, &buttons_};
        SDK::UCanvasPanelSlot* slots[] = {
            widgets.legendSlot, widgets.frameSlot, widgets.mapSlot, widgets.zoomSlot, widgets.buttonsSlot};
        for (int index = 0; index < 5; ++index)
        {
            const auto layout = slots[index]->GetLayout();
            const auto& expected = expanded_ ? states[index]->applied : states[index]->original;
            if (!SamePoint({MainMapLayout::Read(MainMapLayout::MarginLeft, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginTop, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))}, expected.position) ||
                ((index == 1 || index == 2 || index == 4) &&
                    !SamePoint({MainMapLayout::Read(MainMapLayout::MarginRight, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginBottom, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))}, expected.size)))
                return false;
        }
        if (!SamePoint(widgets.legendSlot->GetAlignment(),
                expanded_ ? legend_.applied.alignment : legend_.original.alignment))
            return false;

        if (MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, widgets.canvasRootSlot) != SDK::EHorizontalAlignment::HAlign_Fill)
            widgets.canvasRootSlot->SetHorizontalAlignment(SDK::EHorizontalAlignment::HAlign_Fill);
        if (MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, widgets.canvasRootSlot) != SDK::EVerticalAlignment::VAlign_Fill)
            widgets.canvasRootSlot->SetVerticalAlignment(SDK::EVerticalAlignment::VAlign_Fill);
        if (MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, widgets.canvasRootSlot) != SDK::EHorizontalAlignment::HAlign_Fill ||
            MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, widgets.canvasRootSlot) != SDK::EVerticalAlignment::VAlign_Fill)
            return false;

        return WritePosition(widgets.legendSlot, legend_, plan.legendPosition) &&
            WriteAlignment(widgets.legendSlot, legend_, {0.0f, 0.0f}) &&
            WritePosition(widgets.frameSlot, frame_, plan.framePosition) &&
            WriteSize(widgets.frameSlot, frame_, plan.frameSize) &&
            WritePosition(widgets.mapSlot, map_, plan.mapPosition) &&
            WriteSize(widgets.mapSlot, map_, plan.mapSize) &&
            WritePosition(widgets.zoomSlot, zoom_, plan.zoomPosition) &&
            WritePosition(widgets.buttonsSlot, buttons_, plan.buttonsPosition) &&
            WriteSize(widgets.buttonsSlot, buttons_, plan.buttonsSize);
    }

    /** Restores live slot fields. Destroying slots have no layout left to restore. */
    bool BuildingMapLayout::RestoreSlot(SDK::UCanvasPanelSlot* slot, SlotState& state)
    {
        if (IsBeingDestroyed(slot))
            return true;
        if (!IsLiveObject(slot) || !IsLiveObject(state.widget) || MainMapLayout::Read(MainMapLayout::PanelSlotContent, slot) != state.widget)
        {
            if (reportRestoreDiagnostics_)
                LOG_WARN("MainMap ExpandedMap restore failure slot=%s validation=slot-widget-relationship slotState=%s widgetState=%s slot=%p widget=%p",
                    state.name ? state.name : "unknown", GetObjectFailure(slot),
                    GetObjectFailure(state.widget), slot, state.widget);
            return false;
        }
        bool restored = RestorePosition(slot, state);
        restored = RestoreSize(slot, state) && restored;
        restored = RestoreAlignment(slot, state) && restored;
        return restored;
    }

    /** Restores one owned position while preserving intervening external writes. */
    bool BuildingMapLayout::RestorePosition(SDK::UCanvasPanelSlot* slot, SlotState& state)
    {
        if (!state.positionOwned)
            return true;

        auto layout = slot->GetLayout();
        const SDK::FVector2D current{MainMapLayout::Read(MainMapLayout::MarginLeft, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginTop, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))};
        if (SamePoint(current, state.applied.position))
        {
            slot->SetPosition(state.original.position);
            layout = slot->GetLayout();
        }
        const SDK::FVector2D readback{MainMapLayout::Read(MainMapLayout::MarginLeft, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginTop, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))};
        if (!SamePoint(readback, state.original.position))
        {
            if (reportRestoreDiagnostics_)
                LOG_WARN("MainMap ExpandedMap restore failure slot=%s property=position objectState=available validation=%s current=(%.3f,%.3f) original=(%.3f,%.3f) lastApplied=(%.3f,%.3f)",
                    state.name, SamePoint(current, state.applied.position) ? "setter-readback-differs-from-original" : "current-conflicts-with-last-write",
                    MainMapLayout::X(readback), MainMapLayout::Y(readback), MainMapLayout::X(state.original.position), MainMapLayout::Y(state.original.position),
                    MainMapLayout::X(state.applied.position), MainMapLayout::Y(state.applied.position));
            return false;
        }
        state.applied.position = state.original.position;
        state.positionOwned = false;
        return true;
    }

    /** Restores one owned size while preserving intervening external writes. */
    bool BuildingMapLayout::RestoreSize(SDK::UCanvasPanelSlot* slot, SlotState& state)
    {
        if (!state.sizeOwned)
            return true;

        auto layout = slot->GetLayout();
        const SDK::FVector2D current{MainMapLayout::Read(MainMapLayout::MarginRight, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginBottom, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))};
        if (SamePoint(current, state.applied.size))
        {
            slot->SetSize(state.original.size);
            layout = slot->GetLayout();
        }
        const SDK::FVector2D readback{MainMapLayout::Read(MainMapLayout::MarginRight, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout)), MainMapLayout::Read(MainMapLayout::MarginBottom, &MainMapLayout::Read(MainMapLayout::AnchorDataOffsets, &layout))};
        if (!SamePoint(readback, state.original.size))
        {
            if (reportRestoreDiagnostics_)
                LOG_WARN("MainMap ExpandedMap restore failure slot=%s property=size objectState=available validation=%s current=(%.3f,%.3f) original=(%.3f,%.3f) lastApplied=(%.3f,%.3f)",
                    state.name, SamePoint(current, state.applied.size) ? "setter-readback-differs-from-original" : "current-conflicts-with-last-write",
                    MainMapLayout::X(readback), MainMapLayout::Y(readback), MainMapLayout::X(state.original.size), MainMapLayout::Y(state.original.size),
                    MainMapLayout::X(state.applied.size), MainMapLayout::Y(state.applied.size));
            return false;
        }
        state.applied.size = state.original.size;
        state.sizeOwned = false;
        return true;
    }

    /** Restores one owned alignment while preserving intervening external writes. */
    bool BuildingMapLayout::RestoreAlignment(SDK::UCanvasPanelSlot* slot, SlotState& state)
    {
        if (!state.alignmentOwned)
            return true;

        const auto current = slot->GetAlignment();
        if (SamePoint(current, state.applied.alignment))
            slot->SetAlignment(state.original.alignment);
        const auto readback = slot->GetAlignment();
        if (!SamePoint(readback, state.original.alignment))
        {
            if (reportRestoreDiagnostics_)
                LOG_WARN("MainMap ExpandedMap restore failure slot=%s property=alignment objectState=available validation=%s current=(%.3f,%.3f) original=(%.3f,%.3f) lastApplied=(%.3f,%.3f)",
                    state.name, SamePoint(current, state.applied.alignment) ? "setter-readback-differs-from-original" : "current-conflicts-with-last-write",
                    MainMapLayout::X(readback), MainMapLayout::Y(readback), MainMapLayout::X(state.original.alignment), MainMapLayout::Y(state.original.alignment),
                    MainMapLayout::X(state.applied.alignment), MainMapLayout::Y(state.applied.alignment));
            return false;
        }
        state.alignmentOwned = false;
        return true;
    }

    /** Restores each slot and the root allocation, preserving any external changes. */
    bool BuildingMapLayout::Restore()
    {
        reportRestoreDiagnostics_ = !restoreDiagnosticsReported_;
        if (!captured_)
            return !captured_;
        if (!MainMapNative::CanOperate())
            return false;
        restoreDiagnosticsReported_ = true;

        bool restored = true;
        SlotState* states[] = {&legend_, &zoom_, &frame_, &map_, &buttons_};
        for (auto* state : states)
        {
            auto* slot = static_cast<SDK::UCanvasPanelSlot*>(state->slot.Get());
            if (!RestoreSlot(slot, *state))
                restored = false;
        }

        if (!RestoreRootAlignment())
            restored = false;

        restored_ = restored;
        return restored;
    }

    /** Restores live root alignments and reports conflicts or setter readback failures. */
    bool BuildingMapLayout::RestoreRootAlignment()
    {
        auto* rootSlot = static_cast<SDK::UOverlaySlot*>(canvasRootSlot_.Get());
        if (IsBeingDestroyed(rootSlot))
            return true;
        if (!IsLiveObject(rootSlot))
        {
            if (reportRestoreDiagnostics_)
                LOG_WARN("MainMap ExpandedMap restore failure root property=alignment validation=root-slot-unavailable objectState=%s slot=%p",
                    GetObjectFailure(canvasRootSlot_.Get()), canvasRootSlot_.Get());
            return false;
        }
        if (MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, rootSlot) == SDK::EHorizontalAlignment::HAlign_Fill)
        {
            rootSlot->SetHorizontalAlignment(originalHorizontal_);
            if (MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, rootSlot) != originalHorizontal_ && reportRestoreDiagnostics_)
                LOG_WARN("MainMap ExpandedMap restore failure root property=horizontal-alignment objectState=available validation=setter-readback-differs-from-original current=%u original=%u lastApplied=%u",
                    static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, rootSlot)), static_cast<unsigned>(originalHorizontal_),
                    static_cast<unsigned>(SDK::EHorizontalAlignment::HAlign_Fill));
        }
        if (MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, rootSlot) == SDK::EVerticalAlignment::VAlign_Fill)
        {
            rootSlot->SetVerticalAlignment(originalVertical_);
            if (MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, rootSlot) != originalVertical_ && reportRestoreDiagnostics_)
                LOG_WARN("MainMap ExpandedMap restore failure root property=vertical-alignment objectState=available validation=setter-readback-differs-from-original current=%u original=%u lastApplied=%u",
                    static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, rootSlot)), static_cast<unsigned>(originalVertical_),
                    static_cast<unsigned>(SDK::EVerticalAlignment::VAlign_Fill));
        }
        const bool restored = MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, rootSlot) == originalHorizontal_ &&
            MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, rootSlot) == originalVertical_;
        if (!restored)
        {
            if (reportRestoreDiagnostics_)
                LOG_WARN("MainMap ExpandedMap restore failure root property=alignment objectState=available validation=current-conflicts-with-last-write horizontal=%u originalHorizontal=%u lastHorizontal=%u vertical=%u originalVertical=%u lastVertical=%u",
                    static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, rootSlot)), static_cast<unsigned>(originalHorizontal_),
                    static_cast<unsigned>(SDK::EHorizontalAlignment::HAlign_Fill),
                    static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, rootSlot)), static_cast<unsigned>(originalVertical_),
                    static_cast<unsigned>(SDK::EVerticalAlignment::VAlign_Fill));
        }

        return restored;
    }

    /** Releases retained objects in slot-before-widget order and preserves rejected leases. */
    bool BuildingMapLayout::ReleaseLeases()
    {
        reportLeaseDiagnostics_ = !leaseDiagnosticsReported_;
        leaseDiagnosticsReported_ = true;
        bool released = true;
        SlotState* states[] = {&legend_, &zoom_, &frame_, &map_, &buttons_};
        for (auto* state : states)
        {
            if (state->slot.Reset())
                state->widget = nullptr;
            else
            {
                released = false;
                if (reportLeaseDiagnostics_)
                    LOG_WARN("MainMap ExpandedMap lease release failure slot=%s layoutRestoration=%s object=%p nativeAdmission=%s release=retained-for-retry",
                        state->name ? state->name : "unknown", restored_ ? "complete-or-not-required" : "incomplete",
                        state->slot.Get(),
                        MainMapNative::CanOperate() ? "available" : "unavailable");
            }
        }
        if (!canvasRootSlot_.Reset())
        {
            released = false;
            if (reportLeaseDiagnostics_)
                LOG_WARN("MainMap ExpandedMap lease release failure slot=root layoutRestoration=%s object=%p nativeAdmission=%s release=retained-for-retry",
                    restored_ ? "complete-or-not-required" : "incomplete", canvasRootSlot_.Get(),
                    MainMapNative::CanOperate() ? "available" : "unavailable");
        }
        if (released && !menu_.Reset())
        {
            released = false;
            if (reportLeaseDiagnostics_)
                LOG_WARN("MainMap ExpandedMap lease release failure slot=menu layoutRestoration=%s object=%p nativeAdmission=%s release=retained-for-retry",
                    restored_ ? "complete-or-not-required" : "incomplete", menu_.Get(),
                    MainMapNative::CanOperate() ? "available" : "unavailable");
        }
        return released;
    }

    /** Clears cached identities only after verified restoration and successful lease release. */
    void BuildingMapLayout::Clear()
    {
        capturedWidgets_ = {};
        lastAvailable_ = {};
        settlingSize_ = {};
        captured_ = false;
        restored_ = true;
        expanded_ = false;
        waitingForSlate_ = false;
        reportRestoreDiagnostics_ = false;
        restoreDiagnosticsReported_ = false;
        admissionDiagnosticsReported_ = false;
        reportLeaseDiagnostics_ = false;
        leaseDiagnosticsReported_ = false;
        failedMenu_ = nullptr;
    }

    /** Restores the original menu layout and releases every retained native object. */
    bool BuildingMapLayout::RestoreAndRelease()
    {
        if (!captured_)
        {
            if (!ReleaseLeases())
                return false;
            Clear();
            return true;
        }
        if ((!restored_ && !Restore()) || !ReleaseLeases())
        {
            if (!admissionDiagnosticsReported_ && !MainMapNative::CanOperate())
            {
                LOG_WARN("MainMap ExpandedMap restore failure native-operation=unavailable validation=admission-rejected; captured layout owner retained");
                admissionDiagnosticsReported_ = true;
            }
            return false;
        }
        Clear();
        return true;
    }

    /** Checks the expected resized map geometry and completes or rolls back Slate settlement. */
    BuildingMapLayout::UpdateResult BuildingMapLayout::WaitForSlate(
        SDK::UCrUW_MapMenu* menu, const SDK::FVector2D& liveSize)
    {
        if (!SamePoint(liveSize, settlingSize_))
        {
            expanded_ = true;
            return ApplyForSize(menu, liveSize);
        }

        const auto mapSize = SDK::USlateBlueprintLibrary::GetLocalSize(
            static_cast<SDK::UWidget*>(MainMapLayout::Read(MainMapLayout::PanelSlotContent, capturedWidgets_.mapSlot))->GetCachedGeometry());
        const SDK::FVector2D expectedMapSize = map_.applied.size;
        if (SamePoint(liveSize, settlingSize_) && SamePoint(mapSize, expectedMapSize))
        {
#if defined(_DEBUG)
            LOG_INFO("MainMap expanded layout: event=settled menu=%p map-size=(%.2f,%.2f)",
                static_cast<void*>(menu), MainMapLayout::X(mapSize), MainMapLayout::Y(mapSize));
#endif
            waitingForSlate_ = false;
            lastAvailable_ = liveSize;
            expanded_ = true;
            return UpdateResult::Ready;
        }
        if (std::chrono::steady_clock::now() < settlementDeadline_)
            return UpdateResult::WaitingForSlate;

        failedMenu_ = menu;
        const bool restored = Restore();
#if defined(_DEBUG)
        LOG_INFO("MainMap expanded layout: event=settlement-timeout menu=%p map-size=(%.2f,%.2f) expected=(%.2f,%.2f) restored=%u",
            static_cast<void*>(menu), MainMapLayout::X(mapSize), MainMapLayout::Y(mapSize), MainMapLayout::X(expectedMapSize), MainMapLayout::Y(expectedMapSize),
            restored ? 1u : 0u);
#endif
        expanded_ = false;
        waitingForSlate_ = false;
        if (!restored)
            LOG_WARN("MainMap: ExpandedMap Slate settlement failed; rollback is incomplete for this menu");
        return UpdateResult::Ready;
    }

    /** Applies a changed dimension plan and starts the bounded Slate settle window. */
    BuildingMapLayout::UpdateResult BuildingMapLayout::ApplyForSize(
        SDK::UCrUW_MapMenu* menu, const SDK::FVector2D& liveSize)
    {
        if (!expanded_ &&
            (MainMapLayout::Read(MainMapLayout::OverlaySlotHorizontalAlignment, capturedWidgets_.canvasRootSlot) != originalHorizontal_ ||
                MainMapLayout::Read(MainMapLayout::OverlaySlotVerticalAlignment, capturedWidgets_.canvasRootSlot) != originalVertical_))
        {
            failedMenu_ = menu;
            return UpdateResult::Ready;
        }

        Plan plan{};
        if (!Calculate(liveSize, plan))
        {
            failedMenu_ = menu;
            if (!Restore())
                LOG_WARN("MainMap: ExpandedMap application failed; rollback is incomplete for this menu");
            expanded_ = false;
            waitingForSlate_ = false;
            return UpdateResult::Ready;
        }

        const bool settlementAlreadyPending = waitingForSlate_;
        restored_ = false;
        if (!Apply(capturedWidgets_, plan))
        {
            failedMenu_ = menu;
            if (!Restore())
                LOG_WARN("MainMap: ExpandedMap application failed; rollback is incomplete for this menu");
            expanded_ = false;
            waitingForSlate_ = false;
            return UpdateResult::Ready;
        }

        settlingSize_ = plan.available;
#if defined(_DEBUG)
        LOG_INFO("MainMap expanded layout: event=applied menu=%p allotted=(%.2f,%.2f) expected-map=(%.2f,%.2f)",
            static_cast<void*>(menu), MainMapLayout::X(liveSize), MainMapLayout::Y(liveSize), MainMapLayout::X(plan.mapSize), MainMapLayout::Y(plan.mapSize));
#endif
        if (!settlementAlreadyPending)
            settlementDeadline_ = std::chrono::steady_clock::now() + kSlateSettlement;
        waitingForSlate_ = true;
        return UpdateResult::WaitingForSlate;
    }

    /** Runs configuration, settlement and responsive-size decisions on the captured menu. */
    BuildingMapLayout::UpdateResult BuildingMapLayout::UpdateCaptured(
        SDK::UCrUW_MapMenu* menu, bool expanded, const SDK::FVector2D& liveSize)
    {
        if (!expanded)
        {
            const bool hadPendingLayout = waitingForSlate_;
            waitingForSlate_ = false;
            if ((expanded_ || hadPendingLayout || !restored_) && !Restore())
            {
                failedMenu_ = menu;
                LOG_WARN("MainMap: ExpandedMap disable could not verify complete native layout restoration");
                return UpdateResult::Ready;
            }
            expanded_ = false;
            lastAvailable_ = {};
            failedMenu_ = nullptr;
            return UpdateResult::Ready;
        }

        if (!std::isfinite(MainMapLayout::X(liveSize)) || !std::isfinite(MainMapLayout::Y(liveSize)) || MainMapLayout::X(liveSize) <= 0 || MainMapLayout::Y(liveSize) <= 0)
            return UpdateResult::Ready;
        if (waitingForSlate_)
            return WaitForSlate(menu, liveSize);
        if (expanded_ && SamePoint(liveSize, lastAvailable_))
            return UpdateResult::Ready;
        return ApplyForSize(menu, liveSize);
    }

    /** Discovers once, handles menu replacement, and forwards current config to the captured layout. */
    BuildingMapLayout::UpdateResult BuildingMapLayout::Update(SDK::UCrUW_MapMenu* menu,
        bool expanded, const SDK::FVector2D& allottedSize)
    {
        if (!MainMapNative::CanOperate() || !menu)
            return UpdateResult::Ready;

        if (captured_ && expanded && expanded_ && !waitingForSlate_ &&
            SamePoint(allottedSize, lastAvailable_))
            return UpdateResult::Ready;

        if (!expanded && !captured_)
        {
            const bool hasOutstandingLeases = menu_ || canvasRootSlot_ || legend_.slot || zoom_.slot ||
                frame_.slot || map_.slot || buttons_.slot;
            if (hasOutstandingLeases && !ReleaseLeases())
                return UpdateResult::Ready;
            failedMenu_ = nullptr;
            return UpdateResult::Ready;
        }

        if (expanded && failedMenu_ == menu)
            return UpdateResult::Ready;

        if (captured_ && (MainMapLayout::Read(MainMapLayout::OuterPrivate, capturedWidgets_.tree) != menu || MainMapLayout::Read(MainMapLayout::UserWidgetTree, menu) != capturedWidgets_.tree ||
            MainMapLayout::Read(MainMapLayout::MapMenuLegend, menu) != legend_.widget || MainMapLayout::Read(MainMapLayout::MapMenuZoomSlider, menu) != zoom_.widget ||
            MainMapLayout::Read(MainMapLayout::MapMenuMapArea, menu) != map_.widget))
        {
            if (!RestoreAndRelease())
            {
                LOG_WARN("MainMap: ExpandedMap menu identity changed; original layout restoration is incomplete");
                return UpdateResult::Ready;
            }
        }

        if (!captured_)
        {
            Widgets discovered{};
            if (!Discover(menu, discovered) || !Capture(menu, discovered))
            {
                failedMenu_ = menu;
                ReleaseLeases();
                LOG_WARN("MainMap: ExpandedMap native widget validation failed; expansion disabled for this menu");
                return UpdateResult::Ready;
            }
            capturedWidgets_ = discovered;
        }

        return UpdateCaptured(menu, expanded, allottedSize);
    }
}
