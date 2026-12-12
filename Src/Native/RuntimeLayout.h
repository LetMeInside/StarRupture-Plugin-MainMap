#pragma once

// Central runtime field and structure descriptors used by MainMap's client
// integration. Required rows are resolved once during plugin hook loading;
// consumers then use the resolved offsets without repeating scanner work.

#include "SDK.hpp"
#include "version_map.generated.h"
#include "plugin_version_map.h"

namespace MainMapRuntimeLayout
{
    /** Owns the required Client SDK field descriptors for MainMap's native UI access. */
    class RuntimeLayout final
    {
    public:
        inline static auto MapMenuMapArea = SR_FIELD(decltype(SDK::UCrUW_MapMenu::MapMenuMapArea), UCrUW_MapMenu, MapMenuMapArea, PLUGIN_FIELD_FLAG_NONE);
        inline static auto MapMenuLegend = SR_FIELD(decltype(SDK::UCrUW_MapMenu::MapMenuLegend), UCrUW_MapMenu, MapMenuLegend, PLUGIN_FIELD_FLAG_NONE);
        inline static auto MapMenuZoomSlider = SR_FIELD(decltype(SDK::UCrUW_MapMenu::MapMenuZoomSlider), UCrUW_MapMenu, MapMenuZoomSlider, PLUGIN_FIELD_FLAG_NONE);
        inline static auto MapMenuTerrain = SR_FIELD(decltype(SDK::UCrUW_MapMenuMapArea::MapMenuTerrain), UCrUW_MapMenuMapArea, MapMenuTerrain, PLUGIN_FIELD_FLAG_NONE);
        inline static auto CanvasPanelMapArea = SR_FIELD(decltype(SDK::UCrUW_MapMenuMapArea::CanvasPanelMapArea), UCrUW_MapMenuMapArea, CanvasPanelMapArea, PLUGIN_FIELD_FLAG_NONE);
        inline static auto CanvasPanelTerrain = SR_FIELD(decltype(SDK::UCrUW_MapMenuTerrain::CanvasPanelTerrain), UCrUW_MapMenuTerrain, CanvasPanelTerrain, PLUGIN_FIELD_FLAG_NONE);
        inline static auto TerrainSegments = SR_FIELD(decltype(SDK::UCrUW_MapMenuTerrain::TerrainSegments), UCrUW_MapMenuTerrain, TerrainSegments, PLUGIN_FIELD_FLAG_NONE);
        inline static auto ImageTerrain = SR_FIELD(decltype(SDK::UCrUW_MapMenuTerrainSegment::ImageTerrain), UCrUW_MapMenuTerrainSegment, ImageTerrain, PLUGIN_FIELD_FLAG_NONE);
        inline static auto ImageFow = SR_FIELD(decltype(SDK::UCrUW_MapMenuTerrainSegment::ImageFow), UCrUW_MapMenuTerrainSegment, ImageFow, PLUGIN_FIELD_FLAG_NONE);
        inline static auto TerrainData = SR_FIELD(decltype(SDK::UCrMapMenuDevSettings::TerrainData), UCrMapMenuDevSettings, TerrainData, PLUGIN_FIELD_FLAG_NONE);
        inline static auto MapTerrainTopLeftPivotPoint = SR_FIELD(decltype(SDK::UCrMapMenuTerrainData::MapTerrainTopLeftPivotPoint), UCrMapMenuTerrainData, MapTerrainTopLeftPivotPoint, PLUGIN_FIELD_FLAG_NONE);
        inline static auto MapTerrainSegmentSize = SR_FIELD(decltype(SDK::UCrMapMenuTerrainData::MapTerrainSegmentSize), UCrMapMenuTerrainData, MapTerrainSegmentSize, PLUGIN_FIELD_FLAG_NONE);
        inline static auto TerrainSegmentsData = SR_FIELD(decltype(SDK::UCrMapMenuTerrainData::TerrainSegmentsData), UCrMapMenuTerrainData, TerrainSegmentsData, PLUGIN_FIELD_FLAG_NONE);
        inline static auto TerrainSegmentGridIndex = SR_FIELD(decltype(SDK::FCrTerrainSegmentData::TerrainSegmentGridIndex), FCrTerrainSegmentData, TerrainSegmentGridIndex, PLUGIN_FIELD_FLAG_NONE);
        inline static auto IntPointX = SR_FIELD(decltype(SDK::FIntPoint::X), FIntPoint, X, PLUGIN_FIELD_FLAG_NONE);
        inline static auto IntPointY = SR_FIELD(decltype(SDK::FIntPoint::Y), FIntPoint, Y, PLUGIN_FIELD_FLAG_NONE);
        inline static auto Vector3fX = SR_FIELD(decltype(SDK::FVector3f::X), FVector3f, X, PLUGIN_FIELD_FLAG_NONE);
        inline static auto Vector3fY = SR_FIELD(decltype(SDK::FVector3f::Y), FVector3f, Y, PLUGIN_FIELD_FLAG_NONE);

        inline static PluginField<decltype(SDK::UObject::Flags)> ObjectFlags{
            { "UObject::ObjectFlags", "UObject", "ObjectFlags", PLUGIN_FIELD_NATIVE,
                sizeof(decltype(SDK::UObject::Flags)), static_cast<int32_t>(offsetof(SDK::UObject, Flags)) } };
        inline static PluginField<decltype(SDK::UObject::Outer)> OuterPrivate{
            { "UObject::OuterPrivate", "UObject", "OuterPrivate", PLUGIN_FIELD_NATIVE,
                sizeof(decltype(SDK::UObject::Outer)), static_cast<int32_t>(offsetof(SDK::UObject, Outer)) } };

        inline static auto WidgetSlot = SR_FIELD(decltype(SDK::UWidget::Slot), UWidget, Slot, PLUGIN_FIELD_FLAG_NONE);
        inline static auto UserWidgetTree = SR_FIELD(decltype(SDK::UUserWidget::WidgetTree), UUserWidget, WidgetTree, PLUGIN_FIELD_FLAG_NONE);
        inline static auto WidgetTreeRootWidget = SR_FIELD(decltype(SDK::UWidgetTree::RootWidget), UWidgetTree, RootWidget, PLUGIN_FIELD_FLAG_NONE);
        inline static auto PanelSlotParent = SR_FIELD(decltype(SDK::UPanelSlot::Parent), UPanelSlot, Parent, PLUGIN_FIELD_FLAG_NONE);
        inline static auto PanelSlotContent = SR_FIELD(decltype(SDK::UPanelSlot::Content), UPanelSlot, Content, PLUGIN_FIELD_FLAG_NONE);
        inline static auto OverlaySlotHorizontalAlignment = SR_FIELD(decltype(SDK::UOverlaySlot::HorizontalAlignment), UOverlaySlot, HorizontalAlignment, PLUGIN_FIELD_FLAG_NONE);
        inline static auto OverlaySlotVerticalAlignment = SR_FIELD(decltype(SDK::UOverlaySlot::VerticalAlignment), UOverlaySlot, VerticalAlignment, PLUGIN_FIELD_FLAG_NONE);
        inline static auto ImageBrush = SR_FIELD(decltype(SDK::UImage::Brush), UImage, Brush, PLUGIN_FIELD_FLAG_NONE);
        inline static auto ImageColorAndOpacity = SR_FIELD(decltype(SDK::UImage::ColorAndOpacity), UImage, ColorAndOpacity, PLUGIN_FIELD_FLAG_NONE);
        inline static auto SlateBrushDrawAs = SR_FIELD(decltype(SDK::FSlateBrush::DrawAs), FSlateBrush, DrawAs, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushTiling = SR_FIELD(decltype(SDK::FSlateBrush::Tiling), FSlateBrush, Tiling, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushMirroring = SR_FIELD(decltype(SDK::FSlateBrush::Mirroring), FSlateBrush, Mirroring, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushImageType = SR_FIELD(decltype(SDK::FSlateBrush::ImageType), FSlateBrush, ImageType, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushImageSize = SR_FIELD(decltype(SDK::FSlateBrush::ImageSize), FSlateBrush, ImageSize, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushMargin = SR_FIELD(decltype(SDK::FSlateBrush::Margin), FSlateBrush, Margin, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushResourceObject = SR_FIELD(decltype(SDK::FSlateBrush::ResourceObject), FSlateBrush, ResourceObject, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushUVRegion = SR_FIELD(decltype(SDK::FSlateBrush::UVRegion), FSlateBrush, UVRegion, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushTintColor = SR_FIELD(decltype(SDK::FSlateBrush::TintColor), FSlateBrush, TintColor, PLUGIN_FIELD_CHECK);
        inline static auto SlateColorSpecifiedColor = SR_FIELD(decltype(SDK::FSlateColor::SpecifiedColor), FSlateColor, SpecifiedColor, PLUGIN_FIELD_CHECK);
        inline static auto SlateColorColorUseRule = SR_FIELD(decltype(SDK::FSlateColor::ColorUseRule), FSlateColor, ColorUseRule, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushUVRegionValid = SR_FIELD(decltype(SDK::FBox2f::bIsValid), FBox2f, bIsValid, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushUVRegionMin = SR_FIELD(decltype(SDK::FBox2f::Min), FBox2f, Min, PLUGIN_FIELD_CHECK);
        inline static auto SlateBrushUVRegionMax = SR_FIELD(decltype(SDK::FBox2f::Max), FBox2f, Max, PLUGIN_FIELD_CHECK);
        inline static auto Vector2fX = SR_FIELD(decltype(SDK::FVector2f::X), FVector2f, X, PLUGIN_FIELD_CHECK);
        inline static auto Vector2fY = SR_FIELD(decltype(SDK::FVector2f::Y), FVector2f, Y, PLUGIN_FIELD_CHECK);
        inline static auto Vector2DX = SR_FIELD(decltype(SDK::FVector2D::X), FVector2D, X, PLUGIN_FIELD_CHECK);
        inline static auto Vector2DY = SR_FIELD(decltype(SDK::FVector2D::Y), FVector2D, Y, PLUGIN_FIELD_CHECK);
        inline static auto AnchorsMinimum = SR_FIELD(decltype(SDK::FAnchors::Minimum), FAnchors, Minimum, PLUGIN_FIELD_CHECK);
        inline static auto AnchorsMaximum = SR_FIELD(decltype(SDK::FAnchors::Maximum), FAnchors, Maximum, PLUGIN_FIELD_CHECK);
        inline static auto AnchorDataOffsets = SR_FIELD(decltype(SDK::FAnchorData::Offsets), FAnchorData, Offsets, PLUGIN_FIELD_CHECK);
        inline static auto AnchorDataAlignment = SR_FIELD(decltype(SDK::FAnchorData::Alignment), FAnchorData, Alignment, PLUGIN_FIELD_CHECK);
        inline static auto MarginLeft = SR_FIELD(decltype(SDK::FMargin::Left), FMargin, Left, PLUGIN_FIELD_CHECK);
        inline static auto MarginTop = SR_FIELD(decltype(SDK::FMargin::Top), FMargin, Top, PLUGIN_FIELD_CHECK);
        inline static auto MarginRight = SR_FIELD(decltype(SDK::FMargin::Right), FMargin, Right, PLUGIN_FIELD_CHECK);
        inline static auto MarginBottom = SR_FIELD(decltype(SDK::FMargin::Bottom), FMargin, Bottom, PLUGIN_FIELD_CHECK);
        inline static auto LinearColorAlpha = SR_FIELD(decltype(SDK::FLinearColor::A), FLinearColor, A, PLUGIN_FIELD_CHECK);
        inline static auto LinearColorRed = SR_FIELD(decltype(SDK::FLinearColor::R), FLinearColor, R, PLUGIN_FIELD_CHECK);
        inline static auto LinearColorGreen = SR_FIELD(decltype(SDK::FLinearColor::G), FLinearColor, G, PLUGIN_FIELD_CHECK);
        inline static auto LinearColorBlue = SR_FIELD(decltype(SDK::FLinearColor::B), FLinearColor, B, PLUGIN_FIELD_CHECK);
        inline static auto DrawContextRenderTarget = SR_FIELD(decltype(SDK::FDrawToRenderTargetContext::RenderTarget), FDrawToRenderTargetContext, RenderTarget, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV0Position = SR_FIELD(decltype(SDK::FCanvasUVTri::V0_Pos), FCanvasUVTri, V0_Pos, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV0UV = SR_FIELD(decltype(SDK::FCanvasUVTri::V0_UV), FCanvasUVTri, V0_UV, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV0Color = SR_FIELD(decltype(SDK::FCanvasUVTri::V0_Color), FCanvasUVTri, V0_Color, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV1Position = SR_FIELD(decltype(SDK::FCanvasUVTri::V1_Pos), FCanvasUVTri, V1_Pos, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV1UV = SR_FIELD(decltype(SDK::FCanvasUVTri::V1_UV), FCanvasUVTri, V1_UV, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV1Color = SR_FIELD(decltype(SDK::FCanvasUVTri::V1_Color), FCanvasUVTri, V1_Color, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV2Position = SR_FIELD(decltype(SDK::FCanvasUVTri::V2_Pos), FCanvasUVTri, V2_Pos, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV2UV = SR_FIELD(decltype(SDK::FCanvasUVTri::V2_UV), FCanvasUVTri, V2_UV, PLUGIN_FIELD_CHECK);
        inline static auto CanvasUVTriV2Color = SR_FIELD(decltype(SDK::FCanvasUVTri::V2_Color), FCanvasUVTri, V2_Color, PLUGIN_FIELD_CHECK);
        inline static auto TextureSRGB = SR_BITFIELD(UTexture, SRGB);
        inline static auto RenderTargetSizeX = SR_FIELD(decltype(SDK::UTextureRenderTarget2D::SizeX), UTextureRenderTarget2D, SizeX, PLUGIN_FIELD_FLAG_NONE);
        inline static auto RenderTargetSizeY = SR_FIELD(decltype(SDK::UTextureRenderTarget2D::SizeY), UTextureRenderTarget2D, SizeY, PLUGIN_FIELD_FLAG_NONE);
        inline static auto RenderTargetFormat = SR_FIELD(decltype(SDK::UTextureRenderTarget2D::RenderTargetFormat), UTextureRenderTarget2D, RenderTargetFormat, PLUGIN_FIELD_FLAG_NONE);
        inline static auto RenderTargetForceLinearGamma = SR_BITFIELD(UTextureRenderTarget2D, bForceLinearGamma);
        inline static auto RenderTargetAutoGenerateMips = SR_BITFIELD(UTextureRenderTarget2D, bAutoGenerateMips);
        inline static auto RenderTargetClearColor = SR_FIELD(decltype(SDK::UTextureRenderTarget2D::ClearColor), UTextureRenderTarget2D, ClearColor, PLUGIN_FIELD_FLAG_NONE);
        inline static PluginFieldSpec TerrainSegmentDataSize = SR_SIZE(FCrTerrainSegmentData);
        inline static PluginFieldSpec SlateBrushSize = SR_SIZE_CHECK(FSlateBrush);
        inline static PluginFieldSpec Box2fSize = SR_SIZE_CHECK(FBox2f);
        inline static PluginFieldSpec Vector2fSize = SR_SIZE_CHECK(FVector2f);
        inline static PluginFieldSpec LinearColorSize = SR_SIZE_CHECK(FLinearColor);
        inline static PluginFieldSpec Vector2DSize = SR_SIZE_CHECK(FVector2D);
        inline static PluginFieldSpec MarginSize = SR_SIZE_CHECK(FMargin);
        inline static PluginFieldSpec IntPointSize = SR_SIZE_CHECK(FIntPoint);
        inline static PluginFieldSpec GeometrySize = SR_SIZE_CHECK(FGeometry);
        inline static PluginFieldSpec CanvasUVTriSize = SR_SIZE_CHECK(FCanvasUVTri);
        inline static PluginFieldSpec DrawContextSize = SR_SIZE_CHECK(FDrawToRenderTargetContext);
        inline static PluginFieldSpec AnchorsSize = SR_SIZE_CHECK(FAnchors);
        inline static PluginFieldSpec AnchorDataSize = SR_SIZE_CHECK(FAnchorData);

        /** Resolves every required field and the runtime Terrain segment element size. */
        static bool ResolveRequired(IPluginSelf* self, IPluginHookScanner* scanner);

        /** Reads a field after required initialization and the caller's object checks succeed. */
        template <class Value, class Object>
            requires (!std::is_const_v<Object>)
        static Value& Read(PluginField<Value>& field, Object* object)
        {
            return *field.In(object);
        }

        /** Reads a field through a const object after required initialization. */
        template <class Value, class Object>
        static const Value& Read(const PluginField<Value>& field, const Object* object)
        {
            return *field.In(object);
        }

        /** Reads a reflected bool bitfield after required initialization. */
        static bool Read(const PluginBitField& field, const void* object)
        {
            return field.Get(object);
        }

        /** Reads the live X coordinate of a reflected two-dimensional vector. */
        static double X(const SDK::FVector2D& value)
        {
            return Read(Vector2DX, &value);
        }

        /** Reads the live Y coordinate of a reflected two-dimensional vector. */
        static double Y(const SDK::FVector2D& value)
        {
            return Read(Vector2DY, &value);
        }

        /** Reads the live X coordinate of a reflected single-precision vector. */
        static float X(const SDK::FVector2f& value)
        {
            return Read(Vector2fX, &value);
        }

        /** Reads the live Y coordinate of a reflected single-precision vector. */
        static float Y(const SDK::FVector2f& value)
        {
            return Read(Vector2fY, &value);
        }

        /** Reads the live X coordinate of a reflected three-dimensional vector. */
        static float X(const SDK::FVector3f& value)
        {
            return Read(Vector3fX, &value);
        }

        /** Reads the live Y coordinate of a reflected three-dimensional vector. */
        static float Y(const SDK::FVector3f& value)
        {
            return Read(Vector3fY, &value);
        }

        /** Reads the live X coordinate of a reflected terrain-grid index. */
        static int32_t X(const SDK::FIntPoint& value)
        {
            return Read(IntPointX, &value);
        }

        /** Reads the live Y coordinate of a reflected terrain-grid index. */
        static int32_t Y(const SDK::FIntPoint& value)
        {
            return Read(IntPointY, &value);
        }

        /** Reads one live color channel from a reflected linear color. */
        static float Red(const SDK::FLinearColor& value)
        {
            return Read(LinearColorRed, &value);
        }

        /** Reads one live color channel from a reflected linear color. */
        static float Green(const SDK::FLinearColor& value)
        {
            return Read(LinearColorGreen, &value);
        }

        /** Reads one live color channel from a reflected linear color. */
        static float Blue(const SDK::FLinearColor& value)
        {
            return Read(LinearColorBlue, &value);
        }

        /** Reads one live color channel from a reflected linear color. */
        static float Alpha(const SDK::FLinearColor& value)
        {
            return Read(LinearColorAlpha, &value);
        }

    private:
        inline static PluginFieldSpec* _requiredFields[] = {
            &MapMenuMapArea,
            &MapMenuLegend,
            &MapMenuZoomSlider,
            &MapMenuTerrain,
            &CanvasPanelMapArea,
            &CanvasPanelTerrain,
            &TerrainSegments,
            &ImageTerrain,
            &ImageFow,
            &TerrainData,
            &MapTerrainTopLeftPivotPoint,
            &MapTerrainSegmentSize,
            &TerrainSegmentsData,
            &TerrainSegmentGridIndex,
            &IntPointX,
            &IntPointY,
            &Vector3fX,
            &Vector3fY,
            &ObjectFlags,
            &OuterPrivate,
            &WidgetSlot,
            &UserWidgetTree,
            &WidgetTreeRootWidget,
            &PanelSlotParent,
            &PanelSlotContent,
            &OverlaySlotHorizontalAlignment,
            &OverlaySlotVerticalAlignment,
            &ImageBrush,
            &ImageColorAndOpacity,
            &SlateBrushDrawAs,
            &SlateBrushTiling,
            &SlateBrushMirroring,
            &SlateBrushImageType,
            &SlateBrushImageSize,
            &SlateBrushMargin,
            &SlateBrushResourceObject,
            &SlateBrushUVRegion,
            &SlateBrushTintColor,
            &SlateColorSpecifiedColor,
            &SlateColorColorUseRule,
            &SlateBrushUVRegionValid,
            &SlateBrushUVRegionMin,
            &SlateBrushUVRegionMax,
            &Vector2fX,
            &Vector2fY,
            &Vector2DX,
            &Vector2DY,
            &AnchorsMinimum,
            &AnchorsMaximum,
            &AnchorDataOffsets,
            &AnchorDataAlignment,
            &MarginLeft,
            &MarginTop,
            &MarginRight,
            &MarginBottom,
            &LinearColorAlpha,
            &LinearColorRed,
            &LinearColorGreen,
            &LinearColorBlue,
            &DrawContextRenderTarget,
            &CanvasUVTriV0Position,
            &CanvasUVTriV0UV,
            &CanvasUVTriV0Color,
            &CanvasUVTriV1Position,
            &CanvasUVTriV1UV,
            &CanvasUVTriV1Color,
            &CanvasUVTriV2Position,
            &CanvasUVTriV2UV,
            &CanvasUVTriV2Color,
            &TextureSRGB,
            &RenderTargetSizeX,
            &RenderTargetSizeY,
            &RenderTargetFormat,
            &RenderTargetForceLinearGamma,
            &RenderTargetAutoGenerateMips,
            &RenderTargetClearColor };
        inline static PluginFieldSpec* _requiredSizes[] = {
            &TerrainSegmentDataSize,
            &SlateBrushSize,
            &Box2fSize,
            &Vector2fSize,
            &LinearColorSize,
            &Vector2DSize,
            &MarginSize,
            &IntPointSize,
            &GeometrySize,
            &CanvasUVTriSize,
            &DrawContextSize,
            &AnchorsSize,
            &AnchorDataSize };
    };
}

using MainMapLayout = MainMapRuntimeLayout::RuntimeLayout;
