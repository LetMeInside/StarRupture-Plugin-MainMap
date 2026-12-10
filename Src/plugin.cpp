#include "plugin.h"
#include "plugin_helpers.h"
#include "SDK.hpp"
#include "plugin_map.h"
#include "Config/Config.h"
#include "resource.h"
#ifdef MODLOADER_CLIENT_BUILD
#include "Native/Fingerprints.h"
#include "Native/NativeApi.h"
#include "Native/RuntimeLayout.h"
#include "Map/RenderingProof.h"
#endif

IPluginSelf* g_self = nullptr;
IPluginSelf* GetSelf() { return g_self; }

#ifdef MODLOADER_CLIENT_BUILD
namespace
{
    MainMapFingerprints::ResolvedAddresses g_nativeAddresses{};
    bool g_requiredBindingsReady = false;
    bool g_shutdownCallbackRegistered = false;
    bool g_engineShutdownSeen = false;

    void OnEngineShutdown()
    {
        g_engineShutdownSeen = true;
        MainMapRenderingProof::Shutdown(true);
        MainMapNative::BeginShutdown(true);
        if (!MainMapNative::Shutdown())
            LOG_ERROR("MainMap: UObject leases remained at engine shutdown");
    }

    void UnregisterEngineShutdownCallback()
    {
        if (!g_shutdownCallbackRegistered || g_engineShutdownSeen || !g_self ||
            !g_self->hooks || !g_self->hooks->Engine ||
            !g_self->hooks->Engine->UnregisterOnShutdown)
            return;
        g_self->hooks->Engine->UnregisterOnShutdown(OnEngineShutdown);
        g_shutdownCallbackRegistered = false;
    }
}
#endif

#ifdef MODLOADER_SERVER_BUILD
#define MAINMAP_EXPORTS_TARGET PLUGIN_TARGET_SERVER
#else
#define MAINMAP_EXPORTS_TARGET PLUGIN_TARGET_CLIENT
#endif

static PluginInfo s_pluginInfo = {
    "MainMap",
    MAINMAP_VERSION_STRING,
    "Kian369",
    "Adds MiniMap building imagery to the in-game world map.",
    PLUGIN_DECLARED_INTERFACE,
    MAINMAP_EXPORTS_TARGET,
    PLUGIN_GAME_BUILT_CL,
    PluginLoadSetting(PluginReload::RESTART) | PluginUnloadSetting(PluginReload::RESTART)
};

extern "C" __declspec(dllexport)
void OnPluginLoadHooks(IPluginSelf* self, IPluginHookScanner* scanner)
{
#ifdef MODLOADER_CLIENT_BUILD
    g_requiredBindingsReady = false;
    g_nativeAddresses = {};
    MainMapFingerprints::ResolvedAddresses resolvedAddresses{};
    if (!MainMapFingerprints::Resolve(self, scanner, resolvedAddresses))
    {
        LOG_ERROR("MainMap: mandatory native lifecycle fingerprint resolution failed");
        return;
    }
    if (!MainMapRuntimeLayout::RuntimeLayout::ResolveRequired(self, scanner))
    {
        LOG_ERROR("MainMap: mandatory runtime field or structure layout resolution failed");
        return;
    }
    g_nativeAddresses = resolvedAddresses;
    g_requiredBindingsReady = true;
#else
    (void)self;
    (void)scanner;
#endif
}

extern "C"
{
    __declspec(dllexport)
    PluginInfo* GetPluginInfo()
    {
        return &s_pluginInfo;
    }

    __declspec(dllexport)
    bool PluginInit(IPluginSelf* self)
    {
        if (!PluginSdkRuntime::Init(self ? self->hooks : nullptr))
            return false;

#ifdef MODLOADER_CLIENT_BUILD
        if (!g_requiredBindingsReady)
        {
            LOG_ERROR("MainMap: required native and runtime layout resolution did not complete");
            return false;
        }
#endif

        g_self = self;
        if (g_self == nullptr || g_self->hooks == nullptr)
        {
            g_self = nullptr;
            return false;
        }

#ifdef MODLOADER_CLIENT_BUILD
        if (!MainMapNative::Initialize(g_nativeAddresses))
        {
            LOG_ERROR("MainMap: native lifetime API initialization failed");
            g_self = nullptr;
            return false;
        }
        g_nativeAddresses = {};

        if (!g_self->hooks->Engine || !g_self->hooks->Engine->RegisterOnShutdown ||
            !g_self->hooks->Engine->UnregisterOnShutdown)
        {
            LOG_ERROR("MainMap: required early engine-shutdown callback is unavailable");
            MainMapNative::Shutdown();
            g_self = nullptr;
            return false;
        }
        g_engineShutdownSeen = false;
        g_self->hooks->Engine->RegisterOnShutdown(OnEngineShutdown);
        g_shutdownCallbackRegistered = true;
#endif

#ifdef MODLOADER_CLIENT_BUILD
        if (!MainMapRenderingProof::Initialize())
        {
            UnregisterEngineShutdownCallback();
            MainMapNative::Shutdown();
            g_self = nullptr;
            return false;
        }
#endif
        Config::Initialize();
        return true;
    }

    __declspec(dllexport)
    void PluginShutdown()
    {
        Config::Shutdown();
#ifdef MODLOADER_CLIENT_BUILD
        MainMapRenderingProof::Shutdown();
        UnregisterEngineShutdownCallback();
        MainMapNative::BeginShutdown(false);
        if (!MainMapNative::Shutdown())
            LOG_ERROR("MainMap: native API remains unavailable because UObject leases were not released");
#endif
        g_self = nullptr;
    }
}
