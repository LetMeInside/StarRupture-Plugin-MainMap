# MainMap Technical Architecture

## Overview

MainMap enhances StarRupture's existing in-game world map by displaying player-built structures using building-map imagery supplied by MiniMap. It integrates with the native map and preserves its terrain, markers, navigation, panning, zooming, and clipping.

## Features

- Player-built structures displayed on the world map using MiniMap's building imagery.
- Optional expanded native world map layout.
- Optional hiding of Fog of War presentation.
- Independent control over building-overlay visibility.
- Native map navigation, terrain, and markers retained.

Building visualization depends on the imagery available from MiniMap; this is not a guarantee that every building type is represented.

## Requirements and installation

- StarRupture.
- [AlienX Mod Loader](https://github.com/AlienXAXS/StarRupture-ModLoader) 1.25.0 or newer (plugin interface 78), required by the complete MainMap and MiniMap installation.
- [MiniMap](https://github.com/LetMeInside/StarRupture-Plugin-MiniMap) 1.3.4 or newer exporting [Building Map Service ABI v1](https://github.com/LetMeInside/StarRupture-Plugin-MiniMap/blob/main/Src/Services/Map/Buildings/BuildingMapServiceABI.h), required for building visualization. MiniMap 1.4.0 or newer is recommended for additional stability and shutdown improvements.

Download the latest compatible releases of [MainMap](https://github.com/LetMeInside/StarRupture-Plugin-MainMap/releases), MiniMap, and AlienX Mod Loader. Follow the [Mod Loader installation and plugin instructions](https://github.com/AlienXAXS/StarRupture-ModLoader#installation) and the instructions supplied with the MainMap and MiniMap releases.

MainMap declares its own minimum ModLoader interface through `PLUGIN_NEEDS_INTERFACE=73` in `Src/MainMap.props`; `PluginInfo` reports `PLUGIN_DECLARED_INTERFACE`. This MainMap interface requirement maps to ModLoader 1.23.0. MiniMap requires interface 78 (ModLoader 1.25.0), so the effective ModLoader requirement for the complete installation is 1.25.0 or newer. MainMap does not raise its own interface requirement to 78.

MiniMap 1.3.4 is the minimum compatible release because it guarantees completed CPU images remain immutable. MiniMap 1.4.0 or newer is recommended for additional stability and shutdown improvements. The shared SDK supplies the game build CL from the selected Client or Server Game-SDK `build_cl.txt`. MainMap's client uses mandatory required native scans for its supported game functions and does not currently use the SDK plugin version-map helpers.

`Src/resource.h` is the single source for MainMap's three-part plugin version. The resource script uses it for the DLL file and product versions, plugin metadata reports its string form, and the release workflow derives the GitHub tag, client ZIP name, and update manifest version from the same macros. Release notes are maintained in `RELEASE_NOTES.md` for the current release only.

## Configuration

MainMap registers these Boolean entries with ModLoader's configuration system:

| Entry | Default | Effect |
| --- | --- | --- |
| `Map.ExpandedMap` | `true` | Enables the expanded native world map layout. Set to `false` for the game's original layout. |
| `Map.HideFoW` | `false` | Hides native Fog of War presentation when enabled. |
| `Buildings.ShowLayer` | `true` | Shows the building overlay; disable it independently of the layout and fog preferences. |

`HideFoW` affects visual presentation only. It does not modify the game's exploration data. MainMap reads saved settings at startup and observes live configuration changes through ModLoader.

## Architecture

MiniMap owns building discovery, geometry generation, and Building Map Service image production and publication. MainMap consumes those completed images and integrates them into the native world map; it does not independently discover buildings or generate their geometry.

MainMap owns native map integration, terrain-session and viewport management, composite-grid preparation and rendering, presentation beneath native Fog of War, and native map layout and visibility preferences.

The active pipeline is:

1. [BuildingLayer](../Src/Map/BuildingLayer.cpp) observes native terrain lifecycle and map visibility, retains session objects, derives the clipped visible world rectangle, and coordinates viewport updates, rendering, layout, and cleanup.
2. [BuildingMapRemote](../Src/Map/BuildingMapRemote.h) discovers `MiniMap_GetBuildingMapServiceABI`, validates ABI version 1 and its contract discriminator, and manages opaque collector and viewport handles. It polls completed Section images and copies their RGBA8 pixels into MainMap-owned buffers; provider objects and scheduling remain in MiniMap. MainMap packages do not bundle MiniMap.
3. [BuildingMapTarget](../Src/Map/BuildingMapTarget.h), using [BuildingMapGridPlanner](../Src/Map/BuildingMapGridPlanner.h), imports source images and prepares a bounded composite grid with six physical target slots. MainMap owns these render targets and the source texture/material resources. Changed assignments and source observations drive recomposition; physical targets can be reused within the terrain session.
4. [BuildingMapPresentation](../Src/Map/BuildingMapPresentation.h) binds eligible composites to presentation materials and creates segment-local cropped images where composite bounds overlap native terrain segments. The images sit above terrain and beneath native Fog of War. Crops follow each composite's world bounds while native map transforms and clipping remain in control.

Presentation is withdrawn before dirty or reassigned targets are redrawn. Session changes and shutdown retire presentation, target resources, and provider viewport ownership through the existing lifecycle and UObject lease handling.

## Materials

Runtime material paths and texture parameters are:

| Role | Material path | Texture parameter |
| --- | --- | --- |
| Composite rendering | `/Game/Mods/MiniMap/Materials/M_BuildingCompose.M_BuildingCompose` | `SpriteAtlas` |
| Native map presentation | `/Game/Mods/MainMap/Materials/M_BuildingPresent.M_BuildingPresent` | `BuildingTarget` |

The composition material draws imported Section images into MainMap-owned composite render targets. Presentation uses those targets, with segment-local cropping supplied through image-brush UV regions. The materials are loaded from the mounted material content; cook/package history is separate from the active rendering architecture.

## Development documentation

The linked source headers above describe the current service consumer, grid, target ownership, and presentation responsibilities. Configuration is declared in [Config.h](../Src/Config/Config.h) and [Config.cpp](../Src/Config/Config.cpp); plugin initialization and shutdown are in [plugin.cpp](../Src/plugin.cpp).

The [material authoring and cook guide](../Src/Content/Cook/README.md) preserves historical BCT1 authoring, package inventory, and verification evidence. Its historical runtime descriptions do not describe the current Building Map Service pipeline.
