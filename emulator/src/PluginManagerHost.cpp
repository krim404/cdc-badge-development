/**
 * \file PluginManagerHost.cpp
 * \brief Host definitions of the PluginManager members the reused sources
 *        reference. The firmware's PluginManager.cpp (tick task, storage
 *        discovery, background slots) is not compiled off-device; the
 *        emulator runs exactly one foreground plugin and EmulatorCore drives
 *        its lifecycle. Only the dispatch/cmd surface used by PluginUiState
 *        and the host_api_* families is provided here.
 */
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "PluginManagerHost.h"
#include "cdc_log.h"
#include "cdc_ui/A11yAnnouncer.h"
#include "cdc_ui/I18n.h"
#include "cdc_ui/ViewStack.h"
#include "cdc_core/ModuleRegistry.h"
#include "plugin_manager/PluginDescription.h"
#include "plugin_manager/PluginManager.h"
#include "plugin_manager/PluginTrigger.h"
#include "plugin_manager/PluginUiState.h"
#include "plugin_manager/host_api.h"

extern "C" void plg_msg_init(void);
extern "C" void plg_event_init(void);
extern "C" void plg_msg_pump(void);
extern "C" void plg_net_pump(void);
extern "C" void plg_http_pump(void);
extern "C" void plg_key_pump(void);
extern "C" void plg_key_main_pump(void);
extern "C" void plg_gpio_pump(void);
extern "C" void plg_uart_pump(void);
extern "C" void plg_ui_on_lock(void);
extern "C" void plg_lockscreen_on_lock(void);
extern "C" void plg_ext_feature_pump(void);
extern "C" bool plg_event_subscribed(const void* plugin, uint32_t event_type);

namespace cdc::plugin_manager {

namespace {

/// The one foreground plugin, owned by EmulatorCore (raw view here).
Plugin* g_active = nullptr;

/// The session plugin and EmulatorCore's lifecycle steps for it.
PluginManifest g_session;
SessionHooks   g_hooks;

}  // namespace

void emulatorSetActivePlugin(Plugin* plugin)
{
    g_active = plugin;
}

void emulatorSetSession(const PluginManifest& manifest, const SessionHooks& hooks)
{
    g_session = manifest;
    g_hooks = hooks;
}

void emulatorCloseUiForLock()
{
    plg_ui_on_lock();
    plg_lockscreen_on_lock();
}

bool PluginManager::messageTypeInstalled(const char* mime) const
{
    if (!mime) {
        return false;
    }
    for (const auto& type : g_session.capabilities.message_types) {
        if (type == mime) {
            return true;
        }
    }
    return false;
}

bool PluginManager::featureInstalled(const char* feature) const
{
    return !featureProviderId(feature).empty();
}

std::string PluginManager::featureProviderId(const char* feature) const
{
    // Single-plugin emulator: the loaded plugin is the only candidate
    // provider. Cross-plugin feature calls need the badge.
    if (!feature || !g_active) {
        return {};
    }
    for (const auto& name : g_active->manifest().capabilities.provides) {
        if (name == feature) {
            return g_active->id();
        }
    }
    return {};
}

StartResult PluginManager::startPlugin(const std::string& id)
{
    // Brings the session plugin to the foreground (EmulatorCore before
    // plugin_on_enter, the ext-feature pump for a provider). EmulatorCore owns
    // the instance, so active_ stays empty and the foreground mark is the
    // raw entering_ pointer that isForeground() reads.
    if (g_active && g_active->id() == id) {
        entering_ = g_active;
        PluginDescription::instance().nameLayer(nullptr, displayName(id).c_str());
        return StartResult::Ok;
    }
    return StartResult::ManifestMissing;
}

bool PluginManager::stopActivePlugin()
{
    // The session plugin leaves the foreground; EmulatorCore unloads it or
    // keeps it resident.
    const bool wasForeground = entering_ != nullptr;
    entering_ = nullptr;
    return wasForeground;
}

std::string PluginManager::activePluginId() const
{
    return g_active ? g_active->id() : std::string{};
}

bool PluginManager::isLoaded(const std::string& id) const
{
    return g_active && g_active->id() == id;
}

std::string PluginManager::localizedName(const PluginManifest& mf)
{
    return mf.displayName(cdc::ui::I18n::instance().getLanguageCode(), {});
}

std::string PluginManager::displayName(const std::string& id) const
{
    return id == g_session.id ? localizedName(g_session) : id;
}

bool PluginManager::messageTypeOwner(const char* mime, char* id, size_t idSize, char* name,
                                     size_t nameSize, bool* confirmed) const
{
    if (!messageTypeInstalled(mime)) {
        return false;
    }
    std::snprintf(id, idSize, "%s", g_session.id.c_str());
    std::snprintf(name, nameSize, "%s", localizedName(g_session).c_str());
    *confirmed = true;
    return true;
}

bool PluginManager::releaseCommandLoad(const std::string& id)
{
    if (!g_active || g_active->id() != id) {
        return false;
    }
    const auto& caps = g_active->manifest().capabilities;
    if (g_active->residentRequested() && (caps.background || caps.autoload)) {
        return false;
    }
    if (g_hooks.release) {
        g_hooks.release(g_hooks.ctx);
    }
    return true;
}

bool PluginManager::activateForMessage(const std::string& id)
{
    if (id != g_session.id) {
        return false;
    }
    if (g_active) {
        return true;  // already loaded (foreground or background resident)
    }
    // Wake the unloaded handler plugin headless, like loadIntoBackground.
    return g_hooks.activate && g_hooks.activate(g_hooks.ctx);
}

PluginManager::PluginManager() = default;
PluginManager::~PluginManager() = default;

PluginManager& PluginManager::instance() noexcept
{
    static PluginManager manager;
    return manager;
}

bool PluginManager::init()
{
    // The emulator's fake lockscreen is the permanent root view (depth 1),
    // mirroring the badge's system UI below the plugin. Plugin views start
    // at pluginBaseDepth() + 1, which host_ui_pop_to_plugin relies on.
    plugin_base_depth_ = 1;
    plg_msg_init();  // wire the deferred message-handler resolver (as on device)
    plg_event_init();  // EventBus fan-out to plugin_on_button and subscriptions
    cdc::ui::A11yAnnouncer::instance().setPluginNameOf(&PluginDescription::nameOf);
    initialised_ = true;
    return true;
}

void PluginManager::dispatchAction(uint32_t action_id, uint32_t idx,
                                   uint32_t user_data)
{
    if (!g_active) {
        return;
    }
    if (!g_active->callI("plugin_on_action",
                         {static_cast<int32_t>(action_id),
                          static_cast<int32_t>(idx),
                          static_cast<int32_t>(user_data)})) {
        if (g_active->lastCallTrapped()) {
            LOG_E("PluginMgr", "plugin_on_action trapped: %s",
                  g_active->lastTrapMessage());
        }
    }
}

void PluginManager::dispatchButton(uint32_t button_code)
{
    if (!g_active || !g_active->hasExport("plugin_on_button")) {
        return;
    }
    if (!g_active->callI("plugin_on_button", {static_cast<int32_t>(button_code)}) &&
        g_active->lastCallTrapped()) {
        LOG_E("PluginMgr", "plugin_on_button trapped: %s", g_active->lastTrapMessage());
    }
}

void PluginManager::dispatchTick(uint64_t uptime_ms)
{
    // Same order as the firmware's plugin tick: queued UI actions and
    // buttons, plugin_on_tick, then the host API pumps.
    const auto actions = PluginUiState::instance().takeActions();
    for (size_t i = 0; i < actions.count; ++i) {
        const PluginAction& a = actions.items[i];
        if (a.button) {
            dispatchButton(a.id);
        } else {
            // Every action of a run is delivered; the canvas is not shown between them.
            auto& ui = PluginUiState::instance();
            const bool more = actions.repeats(i);
            ui.holdCanvasCommits(more);
            dispatchAction(a.id, a.idx, a.data);
            if (!more) {
                ui.showHeldCanvas();
            }
        }
    }
    if (g_active &&
        !g_active->callI("plugin_on_tick",
                         {static_cast<int32_t>(uptime_ms & 0xFFFFFFFFu),
                          static_cast<int32_t>(uptime_ms >> 32)}) &&
        g_active->lastCallTrapped()) {
        LOG_E("PluginMgr", "plugin_on_tick trapped: %s", g_active->lastTrapMessage());
    }
    plg_msg_pump();
    plg_net_pump();
    plg_http_pump();
    plg_key_pump();
    plg_gpio_pump();
    plg_uart_pump();
}

void PluginManager::processMainTask()
{
    plg_ext_feature_pump();
    plg_key_main_pump();
    startByTrigger();
}

void PluginManager::startByTrigger()
{
    if (cdc::core::ModuleRegistry::instance().isLocked()) {
        return;
    }
    for (PluginTrigger* trigger : PluginTrigger::all()) {
        const std::string id = trigger->pending() ? trigger->pendingStart() : std::string();
        if (id.empty()) {
            continue;
        }
        if (entering_ && entering_->id() == id) {
            trigger->startDone();
            continue;
        }
        auto& stack = cdc::ui::ViewStack::instance();
        if (stack.hasModal() || stack.exclusiveOwner()) {
            return;
        }
        LOG_I("PluginMgr", "trigger event starts %s", id.c_str());
        const bool started = g_hooks.start && g_hooks.start(g_hooks.ctx);
        trigger->startDone();
        if (!started) {
            trigger->discard();
        }
        return;
    }
}


void PluginManager::dispatchActionTo(Plugin* plugin, uint32_t action_id,
                                     uint32_t idx, uint32_t user_data)
{
    // Single-plugin emulator: only the foreground plugin can be a target.
    if (plugin && plugin == g_active) {
        dispatchAction(action_id, idx, user_data);
    }
}

void PluginManager::dispatchEventAll(uint32_t event_type, uint32_t value)
{
    // Single-plugin emulator: the session plugin, foreground or resident.
    if (!g_active || !plg_event_subscribed(g_active, event_type) ||
        !g_active->hasExport("plugin_on_event")) {
        return;
    }
    if (!g_active->callI("plugin_on_event", {static_cast<int32_t>(event_type),
                                             static_cast<int32_t>(value)}) &&
        g_active->lastCallTrapped()) {
        LOG_E("PluginMgr", "plugin_on_event trapped: %s", g_active->lastTrapMessage());
    }
}

int PluginManager::consumeCmd(const void* caller, char* out, size_t out_size)
{
    if (!cmd_reply_ || !cmd_reply_->isBoundTo(caller)) {
        return HOST_ERR_BUSY;
    }
    if (!out || out_size == 0) {
        return HOST_ERR_INVALID_ARG;
    }
    const size_t n =
        pending_cmd_.size() < out_size - 1 ? pending_cmd_.size() : out_size - 1;
    std::memcpy(out, pending_cmd_.data(), n);
    out[n] = '\0';
    pending_cmd_.clear();
    return static_cast<int>(n);
}

int PluginManager::replyCmd(const void* caller, const char* data, size_t len)
{
    return cmd_reply_ ? cmd_reply_->append(caller, data, len) : HOST_ERR_BUSY;
}

std::vector<std::string> PluginManager::listInstalledIds() const
{
    std::vector<std::string> ids;
    if (g_active) {
        ids.push_back(g_active->id());
    }
    return ids;
}

std::optional<PluginManifest> PluginManager::getManifest(const std::string& id) const
{
    if (g_active && g_active->id() == id) {
        return g_active->manifest();
    }
    return std::nullopt;
}

CmdResult PluginManager::dispatchCmd(const std::string& id, const char* cmd,
                                     size_t len, CmdReply& reply)
{
    CmdResult result;
    if (!g_active || g_active->id() != id || !g_active->hasExport("plugin_on_cmd")) {
        return result;
    }
    pending_cmd_.assign(cmd ? cmd : "", len);
    reply.bind(g_active);
    cmd_reply_ = &reply;
    const bool returned =
        g_active->callI("plugin_on_cmd", {static_cast<int32_t>(len)}, &result.rc);
    cmd_reply_ = nullptr;
    reply.unbind();
    pending_cmd_.clear();
    result.outcome = returned ? CmdOutcome::Returned : CmdOutcome::Trapped;
    if (g_active->lastCallTrapped()) {
        LOG_E("PluginMgr", "plugin_on_cmd trapped: %s", g_active->lastTrapMessage());
    }
    return result;
}

}  // namespace cdc::plugin_manager
