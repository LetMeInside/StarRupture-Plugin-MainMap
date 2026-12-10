// Owns native terrain admission, clipped world geometry, and composite-grid presentation ordering.
#include "BuildingLayer.h"
#include "Native/RuntimeLayout.h"
#if defined(_DEBUG)
        /** Holds borrowed identities and visibility predicates for one diagnostic sample only. */
        struct MenuLifecycleSample final
        {
            SDK::UObject* world = nullptr;
            SDK::UObject* terrain = nullptr;
            SDK::UObject* menu = nullptr;
            SDK::UObject* area = nullptr;
            SDK::UObject* menuTree = nullptr;
            SDK::UObject* terrainTree = nullptr;
            SDK::UObject* canvas = nullptr;
            unsigned predicateBits = 0;
            bool presentationEligible = false;
        };

#include "BuildingMapGeometryDiagnostics.h"
#endif
#include "BuildingMapRemote.h"
#include "BuildingMapTarget.h"
#include "BuildingMapPresentation.h"
#include "BuildingMapTimingDiagnostics.h"
#include "BuildingMapLayout.h"
#include "Config/Config.h"
#include "RenderingProof.h"
#include "Native/NativeApi.h"
#include "ChimeraUI_classes.hpp"
#include "WBP_MapMenuMapArea_classes.hpp"
#include "UMG_classes.hpp"
#include "SlateCore_structs.hpp"
#include "plugin_helpers.h"

#include <Windows.h>

#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <new>
#include <limits>

static_assert(sizeof(SDK::FGeometry)==0x38);
static_assert(sizeof(SDK::FAnchors)==0x20);
static_assert(sizeof(SDK::FMargin)==0x10);

namespace
{
    constexpr double kGeometryEpsilon=0.001;
    // Ignore 0.001% sampling noise while allowing gradual scale changes to accumulate.
    constexpr double kScaleChangeRelativeTolerance=1.0e-5;
    constexpr std::chrono::milliseconds kZoomSettleDuration{250};
    bool IsInstance(SDK::UObject* object);

    struct Session final
    {
        MainMapNative::StrongObjectLease terrain,world,canvas;
        MainMapNative::StrongObjectLease owningMenu;
        std::unique_ptr<MainMapBuildingLayout::BuildingMapLayout> layout;
        MainMapBuildingLayer::WorldRect providerWorld{};
        std::chrono::steady_clock::time_point lastScaleChange{};
        double observedViewportWidth=0.0;
        double observedViewportHeight=0.0;
        uint64_t epoch=0;
        bool closing=false;
        bool terrainDestructionStarted=false;
        bool presentationRetired=false;
        bool buildingLayerDisabled=false;
        bool hideFogEligibilityLogged=false;
        bool providerWorldValid=false;
        bool viewportScaleObserved=false;
        bool zoomSettlementPending=false;
        uint64_t diagnosticTickBlocks=0;
        uint64_t diagnosticContextRejections=0;
        uint64_t diagnosticCleanupDeferrals=0;
        const char* closingReason=nullptr;

#if defined(_DEBUG)
        /** Logs provider and first-image readiness changes against this native map area. */
        void ObserveBuildingReadiness(const MainMapBuildingMap::BuildingMapRemote& remote, bool opened)
        {
            const auto availability = remote.GetAvailability();
            const auto poll = remote.GetPollState();
            const bool hasImages = !remote.Images().empty();
            if (!opened && availability == _lastAvailability && poll == _lastPoll && hasImages == _hadImages)
                return;
            _lastAvailability = availability;
            _lastPoll = poll;
            _hadImages = hasImages;
            const auto* menu = static_cast<SDK::UCrUW_MapMenu*>(owningMenu.Get());
            LOG_INFO("MainMap: BuildingMap external readiness epoch=%llu world=%p menu=%p area=%p opened=%u availability=%u poll=%u images=%llu noImage=%llu sourceRevision=%llu",
                static_cast<unsigned long long>(epoch), static_cast<void*>(world.Get()),
                static_cast<const void*>(menu), static_cast<void*>(MainMapLayout::Read(MainMapLayout::MapMenuMapArea, menu)),
                static_cast<unsigned>(opened),
                static_cast<unsigned>(availability), static_cast<unsigned>(poll),
                static_cast<unsigned long long>(remote.Images().size()),
                static_cast<unsigned long long>(remote.NoImageSections().size()),
                static_cast<unsigned long long>(remote.GetSourceObservationRevision()));
        }

        /** Samples native menu identity and presentation predicates around original menu lifecycle calls. */
        void ReportMenuLifecycle(SDK::UObject* object, const char* phase, bool force)
        {
            MenuLifecycleSample sample{};
            if (!CaptureMenuLifecycleSample(object, sample)) return;
            const std::uint64_t identityHash = HashMenuLifecycleIdentities(sample);
            const bool changed = !_hasMenuLifecycleSample || identityHash != _menuLifecycleIdentityHash ||
                sample.predicateBits != _menuLifecyclePredicateBits;
            if (force || changed || _menuLifecycleSamples < 48) LogMenuLifecycleSample(sample, phase);
            if ((sample.predicateBits & 1u) != 0 && !_lastMenuActive)
            {
                ++_menuOpening;
                LOG_INFO("MainMap lifecycle: first active menu tick epoch=%llu opening=%llu menu=%p",
                    static_cast<unsigned long long>(epoch),
                    static_cast<unsigned long long>(_menuOpening), sample.menu);
            }
            _lastMenuActive = (sample.predicateBits & 1u) != 0;
            _menuLifecycleIdentityHash = identityHash;
            _menuLifecyclePredicateBits = sample.predicateBits;
            _hasMenuLifecycleSample = true;
            ++_menuLifecycleSamples;
        }

        /** Starts the next opening correlation after the original deactivation returns. */
        void MarkNativeMenuDeactivated() noexcept
        {
            _lastMenuActive = false;
        }

        /** Captures only already-admitted native objects and never retains a borrowed pointer. */
        bool CaptureMenuLifecycleSample(SDK::UObject* object, MenuLifecycleSample& sample)
        {
            if (!MainMapNative::IsGameThread() || !object || !IsInstance(object) ||
                !object->IsA(SDK::UCrUW_MapMenu::StaticClass())) return false;
            auto* menu = static_cast<SDK::UCrUW_MapMenu*>(object);
            auto* areaObject = MainMapLayout::Read(MainMapLayout::MapMenuMapArea, menu);
            auto* menuTreeObject = MainMapLayout::Read(MainMapLayout::UserWidgetTree, menu);
            auto* terrainObject = this->terrain.Get();
            auto* terrainWidget = terrainObject && IsInstance(terrainObject) &&
                terrainObject->IsA(SDK::UCrUW_MapMenuTerrain::StaticClass())
                ? static_cast<SDK::UCrUW_MapMenuTerrain*>(terrainObject) : nullptr;
            auto* terrainTreeObject = terrainWidget ? MainMapLayout::Read(MainMapLayout::UserWidgetTree, terrainWidget) : nullptr;
            auto* canvasObject = terrainWidget ? MainMapLayout::Read(MainMapLayout::CanvasPanelTerrain, terrainWidget) : nullptr;
            auto* canvas = canvasObject && IsInstance(canvasObject) &&
                canvasObject->IsA(SDK::UCanvasPanel::StaticClass())
                ? static_cast<SDK::UCanvasPanel*>(canvasObject) : nullptr;
            auto* area = areaObject && IsInstance(areaObject) &&
                areaObject->IsA(SDK::UCrUW_MapMenuMapArea::StaticClass())
                ? static_cast<SDK::UCrUW_MapMenuMapArea*>(areaObject) : nullptr;
            const bool active = menu->IsActivated();
            const bool menuVisible = menu->IsVisible();
            const bool menuRendered = menu->IsRendered();
            const bool areaVisible = area && area->IsVisible();
            const bool areaRendered = area && area->IsRendered();
            const bool terrainVisible = terrainWidget && terrainWidget->IsVisible();
            const bool terrainRendered = terrainWidget && terrainWidget->IsRendered();
            const bool canvasVisible = canvas && canvas->IsVisible();
            const bool canvasRendered = canvas && canvas->IsRendered();
            bool presentationEligible = false;
            if (owningMenu.Get() == object)
            {
                MainMapBuildingLayer::ConsumerContext context{};
                presentationEligible = MainMapBuildingLayer::TryGetConsumerContext(context);
            }
            sample = {world.Get(), terrainObject, object, areaObject, menuTreeObject,
                terrainTreeObject, canvasObject, 0, presentationEligible};
            sample.predicateBits = static_cast<unsigned>(active) |
                (static_cast<unsigned>(menuVisible) << 1) | (static_cast<unsigned>(menuRendered) << 2) |
                (static_cast<unsigned>(areaVisible) << 3) | (static_cast<unsigned>(areaRendered) << 4) |
                (static_cast<unsigned>(terrainVisible) << 5) | (static_cast<unsigned>(terrainRendered) << 6) |
                (static_cast<unsigned>(canvasVisible) << 7) | (static_cast<unsigned>(canvasRendered) << 8) |
                (static_cast<unsigned>(presentationEligible) << 9);
            return true;
        }

        /** Hashes borrowed identity values for bounded change detection without retaining UObject leases. */
        std::uint64_t HashMenuLifecycleIdentities(const MenuLifecycleSample& sample) const noexcept
        {
            const SDK::UObject* identities[] = {sample.world, sample.terrain, sample.menu,
                sample.area, sample.menuTree, sample.terrainTree, sample.canvas};
            std::uint64_t identityHash = 1469598103934665603ull;
            for (std::size_t index = 0; index < 7; ++index)
            {
                identityHash ^= reinterpret_cast<std::uintptr_t>(identities[index]);
                identityHash *= 1099511628211ull;
            }
            return identityHash;
        }

        /** Emits pointer identities and predicates for one selected lifecycle sample. */
        void LogMenuLifecycleSample(const MenuLifecycleSample& sample, const char* phase) const
        {
            const unsigned bits = sample.predicateBits;
            LOG_INFO("MainMap lifecycle: phase=%s epoch=%llu opening=%llu world=%p terrain=%p menu=%p area=%p menuTree=%p terrainTree=%p canvas=%p active=%u menuVisible=%u menuRendered=%u areaVisible=%u areaRendered=%u terrainVisible=%u terrainRendered=%u canvasVisible=%u canvasRendered=%u presentationEligible=%u sample=%llu",
                phase, static_cast<unsigned long long>(epoch),
                static_cast<unsigned long long>(_menuOpening), sample.world, sample.terrain,
                sample.menu, sample.area, sample.menuTree, sample.terrainTree, sample.canvas,
                bits & 1u, (bits >> 1) & 1u, (bits >> 2) & 1u, (bits >> 3) & 1u,
                (bits >> 4) & 1u, (bits >> 5) & 1u, (bits >> 6) & 1u,
                (bits >> 7) & 1u, (bits >> 8) & 1u, (bits >> 9) & 1u,
                static_cast<unsigned long long>(_menuLifecycleSamples));
        }

    private:
        MainMapBuildingMap::BuildingMapRemote::Availability _lastAvailability{};
        MainMapBuildingMap::BuildingMapRemote::PollState _lastPoll{};
        bool _hadImages = false;
        std::uint64_t _menuLifecycleIdentityHash = 0;
        unsigned _menuLifecyclePredicateBits = 0;
        std::uint64_t _menuLifecycleSamples = 0;
        std::uint64_t _menuOpening = 0;
        bool _hasMenuLifecycleSample = false;
        bool _lastMenuActive = false;

    public:
#endif
        /** Retires current presentation and preserves completion until a later presentation update begins. */
        bool RetirePresentation()
        {
            if (presentationRetired)
                return true;
            if (!MainMapBuildingMap::BuildingMapPresentation::RetireShared(terrainDestructionStarted))
                return false;
            presentationRetired = true;
            return true;
        }

        /** Restores and releases the optional layout while retaining its owner on failure. */
        bool RestoreLayoutAndRelease()
        {
            return !layout || layout->RestoreAndRelease();
        }

        /** Tracks significant viewport scale changes and clears zoom deferral after 250 ms of stability. */
        void ObserveViewportScale(double width, double height,
            std::chrono::steady_clock::time_point sampledAt)
        {
            if (!viewportScaleObserved)
            {
                observedViewportWidth=width;
                observedViewportHeight=height;
                viewportScaleObserved=true;
                return;
            }

            const double widthTolerance=(std::max)(std::abs(width),std::abs(observedViewportWidth)) *
                kScaleChangeRelativeTolerance;
            const double heightTolerance=(std::max)(std::abs(height),std::abs(observedViewportHeight)) *
                kScaleChangeRelativeTolerance;
            const bool widthChanged=std::abs(width-observedViewportWidth)>widthTolerance;
            const bool heightChanged=std::abs(height-observedViewportHeight)>heightTolerance;
            if (widthChanged || heightChanged)
            {
                observedViewportWidth=width;
                observedViewportHeight=height;
                lastScaleChange=sampledAt;
                zoomSettlementPending=true;
                return;
            }

            if (zoomSettlementPending && sampledAt-lastScaleChange>=kZoomSettleDuration)
            {
                zoomSettlementPending=false;
            }
        }

        /** Clears provider and zoom state when the associated viewport lifetime ends. */
        void ResetZoomObservationState()
        {
            lastScaleChange={};
            observedViewportWidth=0.0;
            observedViewportHeight=0.0;
            viewportScaleObserved=false;
            zoomSettlementPending=false;
        }

        /** Clears accepted provider bounds and zoom state when the viewport lifetime ends. */
        void ResetProviderViewportState()
        {
            providerWorld={};
            providerWorldValid=false;
            ResetZoomObservationState();
        }
    };

    struct Rect final { double minX=0,minY=0,maxX=0,maxY=0; };
    struct Point final { double x=0,y=0; };

    bool FinitePoint(const Point& p) { return std::isfinite(p.x)&&std::isfinite(p.y); }
    bool Positive(const Rect& r)
    { return std::isfinite(r.minX)&&std::isfinite(r.minY)&&std::isfinite(r.maxX)&&std::isfinite(r.maxY)&&r.maxX>r.minX&&r.maxY>r.minY; }
    bool GeometryRect(const SDK::FGeometry& geometry, Rect& out)
    {
        const auto size=SDK::USlateBlueprintLibrary::GetLocalSize(geometry);
        if(!std::isfinite(MainMapLayout::X(size))||!std::isfinite(MainMapLayout::Y(size))||MainMapLayout::X(size)<=0||MainMapLayout::Y(size)<=0) return false;
        const SDK::FVector2D local[4]={{0,0},{MainMapLayout::X(size),0},{MainMapLayout::X(size),MainMapLayout::Y(size)},{0,MainMapLayout::Y(size)}};
        Point corners[4]{};
        for(int i=0;i<4;++i)
        {
            const auto p=SDK::USlateBlueprintLibrary::LocalToAbsolute(geometry,local[i]);
            corners[i]={MainMapLayout::X(p),MainMapLayout::Y(p)};
            if(!FinitePoint(corners[i])) return false;
        }
        for(int i=0;i<4;++i)
        {
            const auto& a=corners[i]; const auto& b=corners[(i+1)%4];
            if(std::abs(a.x-b.x)>kGeometryEpsilon && std::abs(a.y-b.y)>kGeometryEpsilon) return false;
        }
        out={corners[0].x,corners[0].y,corners[0].x,corners[0].y};
        for(int i=1;i<4;++i)
        { out.minX=(std::min)(out.minX,corners[i].x); out.minY=(std::min)(out.minY,corners[i].y);
          out.maxX=(std::max)(out.maxX,corners[i].x); out.maxY=(std::max)(out.maxY,corners[i].y); }
        return Positive(out);
    }

    bool Intersect(Rect& a,const Rect& b)
    { a.minX=(std::max)(a.minX,b.minX); a.minY=(std::max)(a.minY,b.minY); a.maxX=(std::min)(a.maxX,b.maxX); a.maxY=(std::min)(a.maxY,b.maxY); return Positive(a); }
    // One owner, no replacement queue. Deleted only after every lease resets.
    // If final teardown rejects release, leave the bookkeeping intact and log
    // it rather than running lease destructors after native admission closes.
    Session* g_session=nullptr;
    uint64_t g_nextConsumerEpoch=1;
    std::atomic<const char*> g_cleanupRequestedReason{nullptr};
    std::atomic_bool g_stopping{false};
    // Lifecycle identity only; never dereferenced or used as a UObject lease.
    std::atomic<SDK::UWorld*> g_gameplayWorld{nullptr};
    uint64_t g_contextWithoutSession=0;
    uint64_t g_tickWithoutAdmission=0;
    MainMapBuildingMap::BuildingMapRemote g_buildingMapRemote;

    void RequestCleanup(const char* reason)
    {
        const char* expected=nullptr;
        g_cleanupRequestedReason.compare_exchange_strong(expected,reason);
    }

    void LogSessionGate(uint64_t& seen,unsigned gate,const char* category,
        const Session* session,const char* reason)
    {
        if(gate>=64)return;
        const uint64_t bit=uint64_t{1}<<gate;
        if(seen&bit)return;
        seen|=bit;
        LOG_INFO("MainMap diagnostics: %s epoch=%llu world=%p gate=%s",category,
            static_cast<unsigned long long>(session?session->epoch:0),
            session?session->world.Get():nullptr,reason);
    }

    bool IsInstance(SDK::UObject* object)
    {
        const auto forbidden=SDK::EObjectFlags::ClassDefaultObject | SDK::EObjectFlags::ArchetypeObject |
            SDK::EObjectFlags::InheritableComponentTemplate | SDK::EObjectFlags::BeginDestroyed |
            SDK::EObjectFlags::FinishDestroyed;
        for (int depth=0; object && depth<32; ++depth,object=MainMapLayout::Read(MainMapLayout::OuterPrivate, object))
            if ((static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::ObjectFlags, object)) & static_cast<unsigned>(forbidden))!=0) return false;
        return object==nullptr;
    }

    bool IsCurrentTerrainWorld(SDK::UCrUW_MapMenuTerrain* terrain,SDK::UWorld* world)
    {
        // GWorld is a context-dependent accessor, not the gameplay lifecycle.
        // All callers have native admission before following these typed links.
        if(!terrain || !world || world!=g_gameplayWorld.load() ||
            !IsInstance(world) || !IsInstance(terrain) ||
            !terrain->IsA(SDK::UCrUW_MapMenuTerrain::StaticClass()))return false;
        auto* player=terrain->GetOwningPlayer();
        if(!player || !IsInstance(player))return false;
        auto* level=player->GetLevel();
        return level && IsInstance(level) && level->OwningWorld==world;
    }

    // Correlates a native menu callback with the retained current terrain session.
    bool MatchMenuToSession(SDK::UObject* object, SDK::UCrUW_MapMenu*& menu,
        bool requireActivated)
    {
        menu = nullptr;
        if (!g_session || g_session->closing || g_stopping.load() || !object)
            return false;

        if (g_session->owningMenu.Get())
        {
            if (g_session->owningMenu.Get() != object ||
                g_session->world.Get() != g_gameplayWorld.load())
                return false;
            auto* candidate = static_cast<SDK::UCrUW_MapMenu*>(object);
            if (requireActivated)
            {
                const auto terminating = SDK::EObjectFlags::BeginDestroyed |
                    SDK::EObjectFlags::FinishDestroyed;
                if ((static_cast<unsigned>(MainMapLayout::Read(MainMapLayout::ObjectFlags, candidate)) &
                    static_cast<unsigned>(terminating)) != 0 || !candidate->bIsActive)
                    return false;
            }
            menu = candidate;
            return true;
        }

        if (!IsInstance(object) || !object->IsA(SDK::UCrUW_MapMenu::StaticClass()))
            return false;
        auto* candidate = static_cast<SDK::UCrUW_MapMenu*>(object);

        auto* terrain = static_cast<SDK::UCrUW_MapMenuTerrain*>(g_session->terrain.Get());
        auto* world = static_cast<SDK::UWorld*>(g_session->world.Get());
        if (!IsCurrentTerrainWorld(terrain, world))
            return false;

        auto* menuTree = MainMapLayout::Read(MainMapLayout::UserWidgetTree, candidate);
        auto* area = MainMapLayout::Read(MainMapLayout::MapMenuMapArea, candidate);
        auto* terrainTree = MainMapLayout::Read(MainMapLayout::UserWidgetTree, terrain);
        if (!menuTree || !area || !terrainTree || !IsInstance(menuTree) ||
            !IsInstance(area) || !IsInstance(terrainTree) ||
            MainMapLayout::Read(MainMapLayout::OuterPrivate, menuTree) != candidate || MainMapLayout::Read(MainMapLayout::OuterPrivate, area) != menuTree ||
            MainMapLayout::Read(MainMapLayout::OuterPrivate, terrainTree) != terrain || MainMapLayout::Read(MainMapLayout::MapMenuTerrain, area) != terrain ||
            (g_session->owningMenu.Get() && g_session->owningMenu.Get() != candidate))
            return false;

        if (requireActivated && !candidate->bIsActive)
            return false;
        if (!g_session->owningMenu.Get() && !g_session->owningMenu.Acquire(candidate))
            return false;
        menu = candidate;
        return true;
    }

    bool TryGetVisibleWorldRectImpl(MainMapBuildingLayer::WorldRect& out)
    {
        if(!MainMapNative::CanOperate()||!g_session||g_session->closing) return false;
        auto& session=*g_session;
        auto* terrain=static_cast<SDK::UCrUW_MapMenuTerrain*>(session.terrain.Get());
        auto* world=static_cast<SDK::UWorld*>(session.world.Get());
        if(!IsCurrentTerrainWorld(terrain,world)||
            !IsInstance(terrain)||!terrain->IsA(SDK::UCrUW_MapMenuTerrain::StaticClass())||
            !terrain->IsVisible()||!terrain->IsRendered()) return false;

        auto* treeObject=MainMapLayout::Read(MainMapLayout::OuterPrivate, terrain);
        if(!treeObject||!IsInstance(treeObject)||!treeObject->IsA(SDK::UWidgetTree::StaticClass())) return false;
        auto* tree=static_cast<SDK::UWidgetTree*>(treeObject);
        auto* areaObject=MainMapLayout::Read(MainMapLayout::OuterPrivate, tree);
        if(!areaObject||!IsInstance(areaObject)||!areaObject->IsA(SDK::UWBP_MapMenuMapArea_C::StaticClass())) return false;
        auto* area=static_cast<SDK::UCrUW_MapMenuMapArea*>(areaObject);
        if(MainMapLayout::Read(MainMapLayout::UserWidgetTree, area)!=tree||MainMapLayout::Read(MainMapLayout::MapMenuTerrain, area)!=terrain) return false;

        auto* canvas=MainMapLayout::Read(MainMapLayout::CanvasPanelMapArea, area);
        if(!canvas||!IsInstance(canvas)||!canvas->IsA(SDK::UCanvasPanel::StaticClass())||
            terrain->GetParent()!=canvas||!area->IsVisible()||!area->IsRendered()||
            !canvas->IsVisible()||!canvas->IsRendered()) return false;

        Rect effective{};
        if(!GeometryRect(canvas->GetPaintSpaceGeometry(),effective)) return false;
        for(auto* ancestor=static_cast<SDK::UWidget*>(canvas);ancestor;ancestor=ancestor->GetParent())
        {
            if(!IsInstance(ancestor)||!ancestor->IsVisible()||!ancestor->IsRendered()) return false;
            const auto clipping=ancestor->GetClipping();
            if(clipping==SDK::EWidgetClipping::Inherit) continue;
            if(clipping!=SDK::EWidgetClipping::ClipToBounds&&
                clipping!=SDK::EWidgetClipping::ClipToBoundsAlways) return false;
            Rect clip{};
            if(!GeometryRect(ancestor->GetPaintSpaceGeometry(),clip)||!Intersect(effective,clip)) return false;
        }

        Rect viewport{};
        if(!GeometryRect(SDK::UWidgetLayoutLibrary::GetViewportWidgetGeometry(world),viewport)||
            !Intersect(effective,viewport)) return false;

        const auto terrainGeometry=terrain->GetPaintSpaceGeometry();
        const Point absolute[4]={{effective.minX,effective.minY},{effective.maxX,effective.minY},
            {effective.maxX,effective.maxY},{effective.minX,effective.maxY}};
        Rect localBounds{};
        for(int i=0;i<4;++i)
        {
            const auto local=SDK::USlateBlueprintLibrary::AbsoluteToLocal(terrainGeometry,
                {static_cast<float>(absolute[i].x),static_cast<float>(absolute[i].y)});
            const Point point{MainMapLayout::X(local),MainMapLayout::Y(local)};
            if(!FinitePoint(point)) return false;
            if(i==0) localBounds={point.x,point.y,point.x,point.y};
            else
            {
                localBounds.minX=(std::min)(localBounds.minX,point.x);
                localBounds.minY=(std::min)(localBounds.minY,point.y);
                localBounds.maxX=(std::max)(localBounds.maxX,point.x);
                localBounds.maxY=(std::max)(localBounds.maxY,point.y);
            }
        }
        if(!Positive(localBounds)) return false;

        auto* settings=SDK::UCrMapMenuDevSettings::GetDefaultObj();
        SDK::UCrMapMenuTerrainData* terrainData=settings?MainMapLayout::Read(MainMapLayout::TerrainData, settings).Get():nullptr;
        if(!terrainData||!IsInstance(terrainData)||!terrainData->IsA(SDK::UCrMapMenuTerrainData::StaticClass())) return false;
        const auto& terrainOrigin = MainMapLayout::Read(MainMapLayout::MapTerrainTopLeftPivotPoint, terrainData);
        const double originX=MainMapLayout::Read(MainMapLayout::Vector3fX, &terrainOrigin);
        const double originY=MainMapLayout::Read(MainMapLayout::Vector3fY, &terrainOrigin);
        MainMapBuildingLayer::WorldRect result{originX+localBounds.minX*100.0,originY+localBounds.minY*100.0,
            originX+localBounds.maxX*100.0,originY+localBounds.maxY*100.0};
        if(!std::isfinite(result.minX)||!std::isfinite(result.minY)||
            !std::isfinite(result.maxX)||!std::isfinite(result.maxY)||
            result.maxX<=result.minX||result.maxY<=result.minY) return false;
        out=result;
        return true;
    }
    bool Cleanup()
    {
        if (!g_session) return true;
        auto& session=*g_session;
        auto* const worldIdentity=session.world.Get();
        if (!MainMapNative::CanOperate())
        {
            LogSessionGate(session.diagnosticCleanupDeferrals,0,"terrain session cleanup deferred",
                &session,"native-admission-closed");
            return false;
        }
        if (!session.RetirePresentation())
        {
            LogSessionGate(session.diagnosticCleanupDeferrals,3,"terrain session cleanup deferred",
                &session,"presentation-resource-release-rejected");
            return false;
        }
        if (!session.buildingLayerDisabled &&
            !MainMapBuildingMap::BuildingMapTarget::InvalidateGridPlanInputShared())
        {
            LogSessionGate(session.diagnosticCleanupDeferrals,2,"terrain session cleanup deferred",
                &session,"grid-resource-release-rejected");
            return false;
        }
        if (!session.buildingLayerDisabled && !MainMapBuildingMap::BuildingMapTarget::RetireShared())
        {
            LogSessionGate(session.diagnosticCleanupDeferrals,2,"terrain session cleanup deferred",
                &session,"composition-resource-release-rejected");
            return false;
        }
        if (!session.buildingLayerDisabled)
            g_buildingMapRemote.CloseViewport();
        session.ResetProviderViewportState();
        if (!session.RestoreLayoutAndRelease())
            return false;
        // Retire the Section composition before releasing terrain dependencies.
        // Preserve every terrain lease if any release is rejected.
        if (!session.owningMenu.Reset() || !session.canvas.Reset() ||
            !session.terrain.Reset() || !session.world.Reset())
        {
            LogSessionGate(session.diagnosticCleanupDeferrals,1,"terrain session cleanup deferred",
                &session,"strong-lease-release-rejected");
            return false;
        }
        LOG_INFO("MainMap diagnostics: terrain session cleanup completed epoch=%llu world=%p reason=%s",
            static_cast<unsigned long long>(session.epoch),worldIdentity,
            session.closingReason?session.closingReason:"unspecified");
        delete g_session; // Native C++ owner only; never delete a UObject.
        g_session=nullptr;
        return true;
    }

    void Close(const char* reason)
    {
        if (!MainMapNative::IsGameThread())
        {
            RequestCleanup(reason);
            LOG_WARN("MainMap A2.3B: cleanup requested off GT (%s); no UObject access",reason);
            return;
        }
        if (!g_session) return;
        if(!g_session->closing)
        {
            g_session->closingReason=reason;
            LOG_INFO("MainMap diagnostics: terrain session closing epoch=%llu world=%p reason=%s",
                static_cast<unsigned long long>(g_session->epoch),g_session->world.Get(),reason);
        }
        g_session->closing=true;
        Cleanup();
    }

    void Reject(const char* reason)
    {
        LOG_ERROR("MainMap: terrain session rejected (%s)",reason);
        Close(reason);
    }
}

namespace MainMapBuildingLayer
{
    bool TryGetConsumerContext(ConsumerContext& out)
    {
        out={};
        if(!MainMapNative::CanOperate())
        {
            LogSessionGate(g_contextWithoutSession,0,"consumer context rejected",nullptr,"native-admission-closed");
            return false;
        }
        if(!g_session)
        {
            LogSessionGate(g_contextWithoutSession,1,"consumer context rejected",nullptr,"no-terrain-session");
            return false;
        }
        auto& session=*g_session;
        if(session.closing)
        {
            LogSessionGate(session.diagnosticContextRejections,0,"consumer context rejected",&session,"session-closing");
            return false;
        }
        if(g_stopping.load())
        {
            LogSessionGate(session.diagnosticContextRejections,1,"consumer context rejected",&session,"shutdown-started");
            return false;
        }
        if(g_cleanupRequestedReason.load())
        {
            LogSessionGate(session.diagnosticContextRejections,2,"consumer context rejected",&session,"cleanup-request-pending");
            return false;
        }
        auto* terrain=static_cast<SDK::UCrUW_MapMenuTerrain*>(session.terrain.Get());
        auto* world=static_cast<SDK::UWorld*>(session.world.Get());
        if(!IsCurrentTerrainWorld(terrain,world))
        { LogSessionGate(session.diagnosticContextRejections,3,"consumer context rejected",&session,"world-missing-or-replaced");return false; }
        if(!IsInstance(world) || !IsInstance(terrain))
        { LogSessionGate(session.diagnosticContextRejections,4,"consumer context rejected",&session,"world-or-terrain-instance-invalid");return false; }
        auto* treeObject=MainMapLayout::Read(MainMapLayout::OuterPrivate, terrain);
        if(!treeObject || !IsInstance(treeObject) || !treeObject->IsA(SDK::UWidgetTree::StaticClass()))
        { LogSessionGate(session.diagnosticContextRejections,5,"consumer context rejected",&session,"terrain-outer-not-live-widget-tree");return false; }
        auto* tree=static_cast<SDK::UWidgetTree*>(treeObject);
        auto* areaObject=MainMapLayout::Read(MainMapLayout::OuterPrivate, tree);
        if(!areaObject || !IsInstance(areaObject) || !areaObject->IsA(SDK::UWBP_MapMenuMapArea_C::StaticClass()))
        { LogSessionGate(session.diagnosticContextRejections,6,"consumer context rejected",&session,"tree-outer-not-live-map-area");return false; }
        auto* area=static_cast<SDK::UCrUW_MapMenuMapArea*>(areaObject);
        if(MainMapLayout::Read(MainMapLayout::UserWidgetTree, area)!=tree || MainMapLayout::Read(MainMapLayout::MapMenuTerrain, area)!=terrain ||
            !MainMapLayout::Read(MainMapLayout::CanvasPanelMapArea, area) || !IsInstance(MainMapLayout::Read(MainMapLayout::CanvasPanelMapArea, area)) ||
            !MainMapLayout::Read(MainMapLayout::CanvasPanelMapArea, area)->IsA(SDK::UCanvasPanel::StaticClass()) ||
            terrain->GetParent()!=MainMapLayout::Read(MainMapLayout::CanvasPanelMapArea, area))
        { LogSessionGate(session.diagnosticContextRejections,7,"consumer context rejected",&session,"map-area-widget-links");return false; }
        auto* menuTreeObject=MainMapLayout::Read(MainMapLayout::OuterPrivate, area);
        if(!menuTreeObject || !IsInstance(menuTreeObject) || !menuTreeObject->IsA(SDK::UWidgetTree::StaticClass()))
        { LogSessionGate(session.diagnosticContextRejections,8,"consumer context rejected",&session,"area-outer-not-live-menu-tree");return false; }
        auto* menuTree=static_cast<SDK::UWidgetTree*>(menuTreeObject);
        auto* menuObject=MainMapLayout::Read(MainMapLayout::OuterPrivate, menuTree);
        if(!menuObject || !IsInstance(menuObject) || !menuObject->IsA(SDK::UCrUW_MapMenu::StaticClass()))
        { LogSessionGate(session.diagnosticContextRejections,9,"consumer context rejected",&session,"menu-tree-outer-not-live-menu");return false; }
        auto* menu=static_cast<SDK::UCrUW_MapMenu*>(menuObject);
        if(MainMapLayout::Read(MainMapLayout::UserWidgetTree, menu)!=menuTree || MainMapLayout::Read(MainMapLayout::MapMenuMapArea, menu)!=area)
        { LogSessionGate(session.diagnosticContextRejections,10,"consumer context rejected",&session,"menu-widget-links");return false; }
        if(session.owningMenu.Get() && session.owningMenu.Get()!=menu)
        { LogSessionGate(session.diagnosticContextRejections,11,"consumer context rejected",&session,"owning-menu-mismatch");return false; }
        if(!session.owningMenu.Get() && !session.owningMenu.Acquire(menu))
        { LogSessionGate(session.diagnosticContextRejections,12,"consumer context rejected",&session,"owning-menu-retention");return false; }
        if(!menu->IsActivated())
        { LogSessionGate(session.diagnosticContextRejections,13,"consumer context rejected",&session,"menu-not-activated");return false; }
        // Activation is separate from layout availability. Phase 1 opens only
        // metadata ownership; Phase 2 must also validate clipped geometry/materials.
        for(auto* widget=static_cast<SDK::UWidget*>(terrain);widget;widget=widget->GetParent())
            if(!IsInstance(widget) || !widget->IsVisible() || !widget->IsRendered())
            { LogSessionGate(session.diagnosticContextRejections,14,"consumer context rejected",&session,"terrain-widget-ancestor-not-live-visible-rendered");return false; }
        if(!menu->IsVisible() || !menu->IsRendered() || !area->IsVisible() || !area->IsRendered())
        { LogSessionGate(session.diagnosticContextRejections,15,"consumer context rejected",&session,"menu-or-area-not-visible-rendered");return false; }
        auto* settings=SDK::UCrMapMenuDevSettings::GetDefaultObj();
        SDK::UCrMapMenuTerrainData* data=settings?MainMapLayout::Read(MainMapLayout::TerrainData, settings).Get():nullptr;
        if(!data || !IsInstance(data) || !data->IsA(SDK::UCrMapMenuTerrainData::StaticClass()))
        { LogSessionGate(session.diagnosticContextRejections,16,"consumer context rejected",&session,"terrain-data-invalid");return false; }
        const auto& terrainOrigin = MainMapLayout::Read(MainMapLayout::MapTerrainTopLeftPivotPoint, data);
        const double x=MainMapLayout::Read(MainMapLayout::Vector3fX, &terrainOrigin);
        const double y=MainMapLayout::Read(MainMapLayout::Vector3fY, &terrainOrigin);
        if(!std::isfinite(x) || !std::isfinite(y))
        { LogSessionGate(session.diagnosticContextRejections,17,"consumer context rejected",&session,"terrain-origin-non-finite");return false; }
        out={world,session.epoch,x,y};
        return true;
    }

    bool TryGetTilePresentationContext(SDK::UCanvasPanel*& canvas,SDK::UWidgetTree*& tree)
    {
        canvas=nullptr;tree=nullptr;
        if(!MainMapNative::CanOperate()||!g_session||g_session->closing)return false;
        auto* terrain=static_cast<SDK::UCrUW_MapMenuTerrain*>(g_session->terrain.Get());
        if(!terrain||!IsInstance(terrain)||!terrain->IsA(SDK::UCrUW_MapMenuTerrain::StaticClass()))return false;
        auto* treeObject=MainMapLayout::Read(MainMapLayout::UserWidgetTree, terrain);
        auto* canvasObject=MainMapLayout::Read(MainMapLayout::CanvasPanelTerrain, terrain);
        if(!treeObject||!canvasObject||!IsInstance(treeObject)||!IsInstance(canvasObject)||
            !treeObject->IsA(SDK::UWidgetTree::StaticClass())||!canvasObject->IsA(SDK::UCanvasPanel::StaticClass())||
            MainMapLayout::Read(MainMapLayout::OuterPrivate, treeObject)!=terrain||MainMapLayout::Read(MainMapLayout::OuterPrivate, canvasObject)!=treeObject)return false;
        canvas=static_cast<SDK::UCanvasPanel*>(canvasObject);
        tree=static_cast<SDK::UWidgetTree*>(treeObject);
        return true;
    }

    bool TryGetVisibleWorldRect(WorldRect& out)
    {
        return TryGetVisibleWorldRectImpl(out);
    }

    /** Exposes the terrain owner's remote data to presentation without duplicating its image cache. */
    MainMapBuildingMap::BuildingMapRemote& GetBuildingMapRemote() noexcept
    {
        return g_buildingMapRemote;
    }

    bool TryGetGroupedTilePixelSpan(double& out)
    {
        out=0;
        if(!MainMapNative::CanOperate() || !g_session || g_session->closing)return false;
        auto* terrain=static_cast<SDK::UCrUW_MapMenuTerrain*>(g_session->terrain.Get());
        auto* world=static_cast<SDK::UWorld*>(g_session->world.Get());
        if(!IsCurrentTerrainWorld(terrain,world))return false;
        const auto geometry=terrain->GetPaintSpaceGeometry();
        Rect supported{};
        if(!GeometryRect(geometry,supported))return false;
        // Verify the live viewport root convention instead of treating Slate
        // absolute units as pixels or assuming a retained design resolution.
        const auto root=SDK::UWidgetLayoutLibrary::GetViewportWidgetGeometry(world);
        const auto rootSize=SDK::USlateBlueprintLibrary::GetLocalSize(root);
        const auto outputSize=SDK::UWidgetLayoutLibrary::GetViewportSize(world);
        SDK::FVector2D rootMin{},rootMax{},unused{};
        SDK::USlateBlueprintLibrary::LocalToViewport(world,root,{0,0},&rootMin,&unused);
        SDK::USlateBlueprintLibrary::LocalToViewport(world,root,rootSize,&rootMax,&unused);
        if(!std::isfinite(MainMapLayout::X(rootSize))||!std::isfinite(MainMapLayout::Y(rootSize))||MainMapLayout::X(rootSize)<=0||MainMapLayout::Y(rootSize)<=0||
            !std::isfinite(MainMapLayout::X(outputSize))||!std::isfinite(MainMapLayout::Y(outputSize))||MainMapLayout::X(outputSize)<=0||MainMapLayout::Y(outputSize)<=0||
            !std::isfinite(MainMapLayout::X(rootMin))||!std::isfinite(MainMapLayout::Y(rootMin))||!std::isfinite(MainMapLayout::X(rootMax))||!std::isfinite(MainMapLayout::Y(rootMax))||
            std::abs(MainMapLayout::X(rootMin))>kGeometryEpsilon||std::abs(MainMapLayout::Y(rootMin))>kGeometryEpsilon||
            std::abs(MainMapLayout::X(rootMax)-MainMapLayout::X(outputSize))>kGeometryEpsilon*MainMapLayout::X(outputSize)||
            std::abs(MainMapLayout::Y(rootMax)-MainMapLayout::Y(outputSize))>kGeometryEpsilon*MainMapLayout::Y(outputSize))return false;
        // PixelPosition is viewport output pixels; ViewportPosition is widget
        // space. Do not multiply by a second viewport/DPI scale.
        SDK::FVector2D pixels[4]{},viewport{};
        const SDK::FVector2D local[4]={{0,0},{500,0},{0,500},{500,500}};
        for(int i=0;i<4;++i)
        {
            SDK::USlateBlueprintLibrary::LocalToViewport(world,geometry,local[i],&pixels[i],&viewport);
            if(!std::isfinite(MainMapLayout::X(pixels[i]))||!std::isfinite(MainMapLayout::Y(pixels[i])))return false;
        }
        const double xx=MainMapLayout::X(pixels[1])-MainMapLayout::X(pixels[0]),xy=MainMapLayout::Y(pixels[1])-MainMapLayout::Y(pixels[0]);
        const double yx=MainMapLayout::X(pixels[2])-MainMapLayout::X(pixels[0]),yy=MainMapLayout::Y(pixels[2])-MainMapLayout::Y(pixels[0]);
        const double x=std::hypot(xx,xy),y=std::hypot(yx,yy);
        if(!std::isfinite(x)||!std::isfinite(y)||x<=0||y<=0 ||
            std::abs(x-y)>kGeometryEpsilon*(std::max)(x,y) ||
            std::abs(xx*yx+xy*yy)>kGeometryEpsilon*x*y ||
            std::abs(MainMapLayout::X(pixels[3])-MainMapLayout::X(pixels[0])-xx-yx)>kGeometryEpsilon ||
            std::abs(MainMapLayout::Y(pixels[3])-MainMapLayout::Y(pixels[0])-xy-yy)>kGeometryEpsilon)return false;
        out=(std::max)(x,y);
        return true;
    }

    bool HasActiveTerrainSession()
    {
        return g_session && !g_session->closing && !g_stopping.load();
    }

    bool IsMainMapVisible()
    {
        ConsumerContext context{};
        return TryGetConsumerContext(context);
    }

    void TerrainConstruct(SDK::UObject* object)
    {
        if (g_stopping.load() || !MainMapNative::CanOperate()) return;
        if (const char* reason=g_cleanupRequestedReason.exchange(nullptr)) Close(reason);
        if (g_session)
        {
            if (g_session->closing) Cleanup();
        }
        if (g_session)
        {
            LOG_WARN("MainMap: terrain construct receiver=%p ignored while an existing session owns terrain=%p",
                object,g_session->terrain.Get());
            return;
        }
        if (!object || !IsInstance(object) || !object->IsA(SDK::UCrUW_MapMenuTerrain::StaticClass()))
        {
            LOG_ERROR("MainMap A2.3B: terrain receiver=%p rejected by instance gate",object);
            return;
        }
        auto* terrain=static_cast<SDK::UCrUW_MapMenuTerrain*>(object);
        auto* tree=MainMapLayout::Read(MainMapLayout::UserWidgetTree, terrain);
        auto* canvas=MainMapLayout::Read(MainMapLayout::CanvasPanelTerrain, terrain);
        auto* player=terrain->GetOwningPlayer();
        auto* level=player?player->GetLevel():nullptr;
        auto* world=level?level->OwningWorld:nullptr;
        if (!tree || !canvas || !world || !IsInstance(tree) || !IsInstance(canvas) || !IsInstance(world) ||
            !tree->IsA(SDK::UWidgetTree::StaticClass()) || !canvas->IsA(SDK::UCanvasPanel::StaticClass()) ||
            MainMapLayout::Read(MainMapLayout::OuterPrivate, tree)!=terrain || MainMapLayout::Read(MainMapLayout::OuterPrivate, canvas)!=tree)
        {
            LOG_ERROR("MainMap A2.3B: terrain=%p tree/canvas/owning-player world validation FAILED",terrain);
            return;
        }
        if(g_nextConsumerEpoch==(std::numeric_limits<uint64_t>::max)())return;
        g_session=new(std::nothrow) Session;
        if (!g_session)
        {
            LOG_ERROR("MainMap A2.3B: session allocation failed");
            return;
        }
        auto& session=*g_session;
        session.epoch=g_nextConsumerEpoch++;
        session.layout.reset(new (std::nothrow) MainMapBuildingLayout::BuildingMapLayout);
        if (!session.layout)
            LOG_WARN("MainMap: ExpandedMap state allocation failed; native map and Building Map continue");
        LOG_INFO("MainMap diagnostics: terrain session created epoch=%llu world=%p terrain=%p",
            static_cast<unsigned long long>(session.epoch),world,terrain);
        if (!session.terrain.Acquire(terrain) || !session.world.Acquire(world) || !session.canvas.Acquire(canvas))
        {
            Reject("terrain/world/canvas retention");
            return;
        }
        // BCT1 owns its per-tile image and material leases. This service owns
        // only the terrain session and its geometry/admission context.
    }

    bool TerrainDestruct(SDK::UObject* terrain,bool admitted)
    {
        if (!admitted)
        {
            // May be called off GT. No receiver dereference or owner access.
            RequestCleanup("terrain destruct admission rejected");
            return false;
        }
        if (g_session && g_session->terrain.Get()==terrain)
        {
            Close("terrain destruct before original");
            if (g_session && g_session->terrain.Get()==terrain)
                g_session->terrainDestructionStarted=true;
            return true;
        }
        return false;
    }

    /** Advances the admitted terrain session and overlay, with automatic geometry sampling in Client Debug. */
    void Tick()
    {
#if defined(_DEBUG)
        static std::uint64_t timingTick = 0;
        MainMapBuildingMap::BuildingMapTimingDiagnostics::Context timingContext{};
        timingContext.Tick = ++timingTick;
        MainMapBuildingMap::BuildingMapTimingDiagnostics::SetContext(timingContext);
        MainMapBuildingMap::BuildingMapTimingDiagnostics::Scope tickTiming("building-layer.tick");
#endif
        if (!MainMapNative::CanOperate())
        {
            LogSessionGate(g_tickWithoutAdmission,0,"terrain Tick blocked",nullptr,"native-admission-closed");
            return;
        }
        if (const char* reason=g_cleanupRequestedReason.exchange(nullptr)) Close(reason);
        if (!g_session) return;
        if (g_session->closing) { Cleanup(); return; }
        auto& session=*g_session;
        if (g_stopping.load())
        { LogSessionGate(session.diagnosticTickBlocks,1,"terrain Tick blocked",&session,"shutdown-started");return; }
        if(!IsCurrentTerrainWorld(static_cast<SDK::UCrUW_MapMenuTerrain*>(session.terrain.Get()),
            static_cast<SDK::UWorld*>(session.world.Get())))
        { LogSessionGate(session.diagnosticTickBlocks,8,"terrain Tick blocked",&session,"world-replaced");Close("world replacement");return; }
        auto* terrain=static_cast<SDK::UCrUW_MapMenuTerrain*>(session.terrain.Get());
        auto* canvas=static_cast<SDK::UCanvasPanel*>(session.canvas.Get());
        if (!IsInstance(terrain) || !IsInstance(canvas) || MainMapLayout::Read(MainMapLayout::CanvasPanelTerrain, terrain)!=canvas)
        {
            LogSessionGate(session.diagnosticTickBlocks,9,"terrain Tick blocked",&session,"session-terrain-or-canvas-invalid");
            Close("session terrain/canvas changed");
            return;
        }

        if (!Config::IsBuildingLayerEnabled())
        {
            if (!session.buildingLayerDisabled)
            {
                if (!session.RetirePresentation()) return;
                if (!MainMapBuildingMap::BuildingMapTarget::InvalidateGridPlanInputShared()) return;
                if (!MainMapBuildingMap::BuildingMapTarget::RetireShared()) return;
                g_buildingMapRemote.CloseViewport();
                session.ResetProviderViewportState();
                session.buildingLayerDisabled=true;
            }

            MainMapBuildingLayer::ConsumerContext fogContext{};
            SDK::UCanvasPanel* fogCanvas=nullptr;
            SDK::UWidgetTree* fogTree=nullptr;
            if (TryGetConsumerContext(fogContext) &&
                TryGetTilePresentationContext(fogCanvas, fogTree))
            {
                if (!session.hideFogEligibilityLogged)
                {
                    LOG_INFO("MainMap: terrain session eligible for presentation epoch=%llu HideFoW=%s",
                        static_cast<unsigned long long>(session.epoch),
                        Config::IsHideFoWEnabled() ? "true" : "false");
                    session.hideFogEligibilityLogged=true;
                }
                session.presentationRetired=false;
                MainMapBuildingMap::BuildingMapPresentation::UpdateNativeFogShared(
                    fogContext, fogCanvas, fogTree);
            }
            else if (!session.presentationRetired && !session.RetirePresentation())
            {
                return;
            }
            return;
        }

        session.buildingLayerDisabled=false;
        MainMapBuildingLayer::ConsumerContext context{};
        SDK::UCanvasPanel* presentationCanvas=nullptr;
        SDK::UWidgetTree* presentationTree=nullptr;
        if (!TryGetConsumerContext(context) || !TryGetTilePresentationContext(presentationCanvas,presentationTree))
        {
            if (!MainMapBuildingMap::BuildingMapPresentation::RetireShared()) return;
            MainMapBuildingMap::BuildingMapTarget::InvalidateGridPlanInputShared();
            if (!MainMapBuildingMap::BuildingMapTarget::RetireShared()) return;
            g_buildingMapRemote.CloseViewport();
            session.ResetProviderViewportState();
            return;
        }
        if (!session.hideFogEligibilityLogged)
        {
            LOG_INFO("MainMap: terrain session eligible for presentation epoch=%llu HideFoW=%s",
                static_cast<unsigned long long>(session.epoch),
                Config::IsHideFoWEnabled() ? "true" : "false");
            session.hideFogEligibilityLogged=true;
        }
        MainMapBuildingLayer::WorldRect visibleWorld{};
        if (!TryGetVisibleWorldRect(visibleWorld))
        {
            if (!MainMapBuildingMap::BuildingMapPresentation::RetireShared()) return;
            MainMapBuildingMap::BuildingMapTarget::InvalidateGridPlanInputShared();
            if (!MainMapBuildingMap::BuildingMapTarget::RetireShared()) return;
            g_buildingMapRemote.CloseViewport();
            session.ResetProviderViewportState();
            return;
        }
        const double visibleWidth=visibleWorld.maxX-visibleWorld.minX;
        const double visibleHeight=visibleWorld.maxY-visibleWorld.minY;
        session.ObserveViewportScale(visibleWidth,visibleHeight,std::chrono::steady_clock::now());
        const bool leftButtonHeld=(GetAsyncKeyState(VK_LBUTTON)&0x8000)!=0;
        const bool providerMovementDeferred=leftButtonHeld||session.zoomSettlementPending;
        const WorldRect requestedWorld=providerMovementDeferred&&session.providerWorldValid
            ?session.providerWorld:visibleWorld;
#if defined(_DEBUG)
        timingContext.ZoomPending = session.zoomSettlementPending;
        timingContext.LeftButtonHeld = leftButtonHeld;
        timingContext.RequestedBoundsChanged = !session.providerWorldValid ||
            requestedWorld.minX != session.providerWorld.minX ||
            requestedWorld.minY != session.providerWorld.minY ||
            requestedWorld.maxX != session.providerWorld.maxX ||
            requestedWorld.maxY != session.providerWorld.maxY;
        timingContext.Images = g_buildingMapRemote.Images().size();
        MainMapBuildingMap::BuildingMapTimingDiagnostics::SetContext(timingContext);
        const auto providerStarted = std::chrono::steady_clock::now();
#endif
        const auto viewportUpdate=g_buildingMapRemote.UpdateViewport(requestedWorld.minX,requestedWorld.minY,
            requestedWorld.maxX-requestedWorld.minX,requestedWorld.maxY-requestedWorld.minY,
            BUILDING_MAP_ABI_SCHEDULING_PREFERENCE_INTERACTIVE);
#if defined(_DEBUG)
        MainMapBuildingMap::BuildingMapTimingDiagnostics::Record("building-map.remote-update", providerStarted);
        session.ObserveBuildingReadiness(g_buildingMapRemote,
            viewportUpdate == MainMapBuildingMap::BuildingMapRemote::ViewportUpdateResult::Opened);
#endif
        if (viewportUpdate==MainMapBuildingMap::BuildingMapRemote::ViewportUpdateResult::Opened ||
            viewportUpdate==MainMapBuildingMap::BuildingMapRemote::ViewportUpdateResult::Updated)
        {
            session.providerWorld=requestedWorld;
            session.providerWorldValid=true;
            if (viewportUpdate==MainMapBuildingMap::BuildingMapRemote::ViewportUpdateResult::Opened)
            {
                session.ResetZoomObservationState();
            }
        }
        else if (viewportUpdate==MainMapBuildingMap::BuildingMapRemote::ViewportUpdateResult::NoViewport)
        {
            session.ResetProviderViewportState();
        }
        const WorldRect gridPlanningWorld=session.zoomSettlementPending && session.providerWorldValid
            ?session.providerWorld:visibleWorld;
        const bool gridPlanCurrent = MainMapBuildingMap::BuildingMapTarget::UpdateGridPlanShared(
            gridPlanningWorld, session.epoch);
        if (gridPlanCurrent)
        {
            MainMapBuildingMap::BuildingMapTarget::ReconcileGridSourcesShared(
                g_buildingMapRemote, session.epoch);
        }
        const auto& gridPlanner = MainMapBuildingMap::BuildingMapTarget::GetGridPlannerShared();
#if defined(_DEBUG)
        timingContext.GroupingN = gridPlanner.CurrentPlan().IsValid
            ? gridPlanner.CurrentPlan().GroupingN : 0;
        timingContext.Sources = MainMapBuildingMap::BuildingMapTarget::GetGridSourcesShared().size();
        timingContext.Images = g_buildingMapRemote.Images().size();
        MainMapBuildingMap::BuildingMapTimingDiagnostics::SetContext(timingContext);
#endif
        const bool sourceSnapshotCurrent =
            g_buildingMapRemote.GetPollState() == MainMapBuildingMap::BuildingMapRemote::PollState::Complete &&
            MainMapBuildingMap::BuildingMapTarget::HasCurrentGridSourcesShared();
        const bool presentationPrepared =
            MainMapBuildingMap::BuildingMapPresentation::PrepareGridUpdateShared(
                session.epoch, gridPlanner.Assignments(), sourceSnapshotCurrent);
        if (gridPlanCurrent && presentationPrepared)
        {
            MainMapBuildingMap::BuildingMapTarget::PrepareGridCompositesShared(
                static_cast<SDK::UObject*>(session.world.Get()), g_buildingMapRemote,
                session.epoch, MainMapRenderingProof::RenderingProof::IsMaterialContainerReady());
        }
        if (!gridPlanCurrent && presentationPrepared)
            MainMapBuildingMap::BuildingMapTarget::RetireShared();
#if defined(_DEBUG)
        MainMapBuildingMap::BuildingMapGeometryDiagnostics::Sample(terrain,context,visibleWorld);
#endif
        if (!presentationPrepared && sourceSnapshotCurrent)
        {
            return;
        }
        const auto compositeTargets = MainMapBuildingMap::BuildingMapTarget::GetCompositeTargetInfosShared();
        // The update can recreate some presentation owners before reporting failure.
        session.presentationRetired = false;
#if defined(_DEBUG)
        const auto presentationStarted = std::chrono::steady_clock::now();
#endif
        const bool presentationUpdated = MainMapBuildingMap::BuildingMapPresentation::UpdateGridShared(context,
            presentationCanvas, presentationTree, compositeTargets, sourceSnapshotCurrent,
            MainMapRenderingProof::RenderingProof::IsMaterialContainerReady());
#if defined(_DEBUG)
        MainMapBuildingMap::BuildingMapTimingDiagnostics::Record(
            "building-map.presentation-update", presentationStarted);
#endif
        if (!presentationUpdated)
            LogSessionGate(session.diagnosticTickBlocks,10,"Building Map presentation update failed",
                &session,"resource-or-geometry-update-rejected");
    }

    void MapMenuNativeTick(SDK::UObject* object, const SDK::FGeometry& geometry,
        float deltaTime)
    {
        (void)deltaTime;
        SDK::UCrUW_MapMenu* menu = nullptr;
        if (!MatchMenuToSession(object, menu, true))
            return;

        auto& session = *g_session;
        if (!session.layout)
            return;

        const bool expanded = Config::IsExpandedMapEnabled();
        const SDK::FVector2D allottedSize = expanded
            ? SDK::USlateBlueprintLibrary::GetLocalSize(geometry)
            : SDK::FVector2D{};
        session.layout->Update(menu, expanded, allottedSize);
    }

    /** Samples state immediately before the original menu tick, after MainMap's existing callback. */
    void MapMenuNativeTickBeforeOriginal(SDK::UObject* object)
    {
#if defined(_DEBUG)
        if (MainMapNative::IsGameThread() && g_session && !g_session->closing)
            g_session->ReportMenuLifecycle(object, "before-native-tick", false);
        MainMapBuildingMap::BuildingMapPresentation::ReportNativeFogStateShared(
            "before-native-menu-tick");
#else
        (void)object;
#endif
    }

    /** Samples native menu state after the original tick without changing presentation. */
    void MapMenuNativeTickAfter(SDK::UObject* object)
    {
#if defined(_DEBUG)
        if (MainMapNative::IsGameThread() && g_session && !g_session->closing)
            g_session->ReportMenuLifecycle(object, "after-native-tick", false);
        MainMapBuildingMap::BuildingMapPresentation::ReportNativeFogStateShared(
            "after-native-menu-tick");
#else
        (void)object;
#endif
    }

    void MapMenuNativeOnDeactivated(SDK::UObject* object)
    {
#if defined(_DEBUG)
        if (MainMapNative::IsGameThread() && g_session && !g_session->closing)
            g_session->ReportMenuLifecycle(object, "before-native-deactivation", true);
#endif
        SDK::UCrUW_MapMenu* menu = nullptr;
        if (!MatchMenuToSession(object, menu, false))
            return;
        (void)menu;

        auto& session = *g_session;
        if (!session.RetirePresentation())
        {
            LOG_WARN("MainMap: map-menu deactivation deferred; presentation owners retained");
            return;
        }
        if (!session.buildingLayerDisabled &&
            !MainMapBuildingMap::BuildingMapTarget::InvalidateGridPlanInputShared())
        {
            LOG_WARN("MainMap: map-menu deactivation deferred; grid-input owners retained");
            return;
        }
        if (!session.buildingLayerDisabled && !MainMapBuildingMap::BuildingMapTarget::RetireShared())
        {
            LOG_WARN("MainMap: map-menu deactivation deferred; composition owners retained");
            return;
        }
        if (!session.buildingLayerDisabled)
            g_buildingMapRemote.CloseViewport();
        session.ResetProviderViewportState();
        if (session.layout && !session.layout->RestoreAndRelease())
            LOG_WARN("MainMap: map-menu deactivation deferred; native layout owners retained");
    }

    /** Records state after the original native deactivation has successfully returned. */
    void MapMenuNativeOnDeactivatedAfter(SDK::UObject* object)
    {
#if defined(_DEBUG)
        if (MainMapNative::IsGameThread())
        {
            LOG_INFO("MainMap lifecycle: native menu deactivation returned epoch=%llu menu=%p",
                static_cast<unsigned long long>(g_session ? g_session->epoch : 0), object);
        }
        if (MainMapNative::IsGameThread() && g_session && !g_session->closing)
            g_session->ReportMenuLifecycle(object, "deactivation-return", true);
        if (MainMapNative::IsGameThread() && g_session &&
            g_session->owningMenu.Get() == object)
            g_session->MarkNativeMenuDeactivated();
        MainMapBuildingMap::BuildingMapPresentation::ReportNativeFogStateShared(
            "after-native-deactivation");
#else
        (void)object;
#endif
    }

    void WorldBeginPlay(SDK::UWorld* world)
    {
        g_gameplayWorld.store(world);
    }

    bool BeforeWorldEnd(SDK::UWorld* world)
    {
        auto* expected=world;
        g_gameplayWorld.compare_exchange_strong(expected,nullptr);
        if (!MainMapNative::IsGameThread())
        {
            RequestCleanup("world end callback off game thread");
            LOG_WARN("MainMap A2.3B: world-end cleanup deferred off GT");
            return false;
        }
        if (g_session && g_session->world.Get()==world)
        {
            Close("world end");
            return true;
        }
        return false;
    }

    void Shutdown()
    {
        if (g_stopping.exchange(true)) return;
        Close("shutdown");
        const bool presentationRetired = g_session ? g_session->RetirePresentation() :
            MainMapBuildingMap::BuildingMapPresentation::RetireShared();
        if (presentationRetired && MainMapBuildingMap::BuildingMapTarget::RetireShared() && g_session)
            Cleanup();
        g_buildingMapRemote.Shutdown();
        if (g_session) g_session->ResetProviderViewportState();
        const auto outstanding=MainMapNative::OutstandingLeaseCount();
        if (outstanding!=0)
            LOG_ERROR("MainMap A2.3B: shutdown cleanup incomplete; lease bookkeeping retained, no unsafe release attempted");
    }
}
