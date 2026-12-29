#include "EmulatorCore.h"

#include "PluginManagerHost.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>

#include "backends/HostDisplay.h"
#include "backends/HostGpio.h"
#include "backends/HostKeypad.h"
#include "backends/HostNet.h"
#include "backends/HostRtc.h"
#include "backends/HostSecureElement.h"
#include "backends/HostUart.h"
#include "backends/LockscreenView.h"
#include "backends/VirtualClock.h"

#include "cdc_core/EventBus.h"
#include "cdc_core/ModuleRegistry.h"
#include "cdc_core/TropicSlotMap.h"
#include "cdc_core/TropicStorage.h"
#include "cdc_os_ui/AlarmService.h"
#include "cdc_ui/A11yAnnouncer.h"
#include "cdc_ui/I18n.h"
#include "cdc_ui/TextCapture.h"
#include "cdc_ui/ViewStack.h"
#include "cdc_views/FrameSequencer.h"
#include "goodisplay/gdey029T94.h"
#include "plugin_manager/CapabilityChecker.h"
#include "plugin_manager/CmdReply.h"
#include "mod_2fa/OathStore.h"
#include "plugin_manager/GpioTrigger.h"
#include "plugin_manager/LockscreenRegistry.h"
#include "plugin_manager/Plugin.h"
#include "plugin_manager/PluginManager.h"
#include "plugin_manager/PluginManifest.h"
#include "plugin_manager/PluginStorage.h"
#include "plugin_manager/Prerequisites.h"
#include "plugin_manager/UartTrigger.h"
#include "plugin_manager/WamrImports.h"
#include "plugin_manager/host_api.h"
#include "tropic_slot_map.h"

extern "C" {
#include "wasm_export.h"
void plg_set_active_plugin(void* plugin);
}

/* cdc_log.h clashes with wasm_export.h over log_level_t (the same conflict
 * the firmware isolates via plugin_log_bridge); this file logs directly. */
#define LOG_E(tag, fmt, ...) fprintf(stderr, "E %s: " fmt "\n", tag, ##__VA_ARGS__)
#define LOG_W(tag, fmt, ...) fprintf(stderr, "W %s: " fmt "\n", tag, ##__VA_ARGS__)
#define LOG_I(tag, fmt, ...) fprintf(stderr, "I %s: " fmt "\n", tag, ##__VA_ARGS__)

namespace cdc::plugin_manager {
// Emulator-side hooks defined in PluginStorageHost.cpp.
void emulatorSetStorageBase(const std::string& dir);
void emulatorSetActiveBinary(const std::string& id, const std::string& wasmPath,
                             const std::string& langPath);
}  // namespace cdc::plugin_manager

extern "C" void plg_msg_on_unload(void* plugin);
extern "C" void plg_ext_feature_on_unload(void* plugin);
extern "C" void plg_net_on_unload(void* plugin);
extern "C" void plg_surface_on_unload(void* plugin);
extern "C" void plg_http_on_unload(void* plugin);
extern "C" void plg_socket_on_unload(void* plugin);
extern "C" void plg_event_on_unload(void* plugin);
extern "C" void plg_wifi_on_unload(void* plugin);
extern "C" void plg_uart_on_unload(void* plugin);
extern "C" void plg_spi_on_unload(void* plugin);
extern "C" void plg_gpio_on_unload(void* plugin);

namespace cdc::ui {
// Alert of the locked badge for a trigger event (TriggerAlertUi.cpp).
void triggerAlertProcess();
}  // namespace cdc::ui

namespace emu {

// The nvs shim backend also needs the base dir (HostNvs.cpp).
void hostNvsSetBaseDir(const std::string& dir);
// Message-packet backend hooks (HostMessageTransfer.cpp).
void hostMsgSetBaseDir(const std::string& dir);
bool msgInject(const std::string& file, std::string& error);
// 64-bit-safe native overrides (WamrImports64.cpp).
bool registerHostImportOverrides();

namespace {

constexpr const char* TAG = "EmulatorCore";

/// Firmware plg_tick task cadence (PluginManager.cpp TICK_INTERVAL_MS).
constexpr int64_t kTickIntervalMs = 50;

/// Ticks after which the firmware's triggers listen on the pins a plugin gave
/// back: the port opens, the pull settles, the idle level is seen.
constexpr int64_t kTriggerSettleTicks = 3;

/// Status line buffer of `PLUGIN CMD` ("ERR handler -2147483648 truncated").
constexpr size_t kCmdStatusLineMax = 48;

/// Long-press threshold AppUi configures on the keypad.
constexpr uint32_t kLongPressThresholdMs = 800;

/// Starts each printed line of the speech output.
constexpr const char* kSpeechLinePrefix = "> ";

/// Reads "03 00 02" or "030002".
bool hexToBytes(const std::string& hex, std::string& out)
{
    std::string digits;
    for (const char c : hex) {
        if (c == ' ') {
            continue;
        }
        if (!isxdigit(static_cast<unsigned char>(c))) {
            return false;
        }
        digits += c;
    }
    if (digits.empty() || digits.size() % 2 != 0) {
        return false;
    }
    for (size_t i = 0; i < digits.size(); i += 2) {
        out += static_cast<char>(std::stoi(digits.substr(i, 2), nullptr, 16));
    }
    return true;
}

bool readWholeFile(const std::string& path, std::string& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    out = buf.str();
    return true;
}

/// Report capability families the emulator stubs (out of scope) or cannot
/// emulate (device residency semantics) so the developer is never misled
/// (FR-009, FR-037, T051).
void reportCapabilities(const cdc::plugin_manager::PluginManifest& mf)
{
    const auto& c = mf.capabilities;
    if (c.ble) {
        LOG_W(TAG, "capability 'ble' is declared but UNAVAILABLE off-device "
                   "(calls fail cleanly)");
    }
    if (!c.gpio_pins.empty() || !c.pwm_pins.empty() || !c.adc_pins.empty() ||
        !c.i2c_bus.empty() || c.sao || c.grove) {
        LOG_W(TAG, "gpio/pwm/adc/i2c/sao run on VIRTUAL pins off-device: "
                   "outputs are logged, inputs read their pull level, ADC "
                   "reads 0, the I2C bus is empty, no SAO is attached");
    }
    if (c.uart || c.uart_trigger) {
        LOG_I(TAG, "the plugin UART is a virtual line: feed it with the scan and "
                   "uart-in commands, or connect a scanner with --scanner");
    }
    if (c.spi) {
        LOG_W(TAG, "capability 'spi' runs on a bus without a device: reads give the level of the MISO pin");
    }
    if (c.key_access) {
        LOG_I(TAG, "key access asks on the emulator screen, the badge PIN is 123456; "
                   "there is no OpenPGP or FIDO2 key to list");
    }
    if (c.pixel_strip) {
        LOG_W(TAG, "capability 'pixel_strip' is declared but UNAVAILABLE off-device");
    }
    if (c.usb_cdc) {
        LOG_W(TAG, "capability 'usb_cdc' is declared but UNAVAILABLE off-device");
    }
    if (!c.message_types.empty()) {
        LOG_I(TAG, "badge-to-badge messaging is emulated via JSON packet "
                   "files: sends land in <data>/msg/out/, inject received "
                   "packets with --msg-in or the console's msg-in command");
    }
    if (c.background) {
        LOG_I(TAG, "capability 'background' is emulated (simplified): after "
                   "lifecycle::set_resident(true) the plugin stays loaded and "
                   "keeps ticking while locked (L / 'lock' / leaving the "
                   "plugin view)");
    }
    if (c.autoload || c.prevent_sleep) {
        LOG_W(TAG, "residency capabilities (autoload/prevent_sleep) are NOT "
                   "EMULATED - they depend on badge boot/power management");
    }
}

}  // namespace

namespace {

/// Feeds the text drawn on the panel to the speech output, as AppUi does.
void connectTextCapture()
{
    using cdc::ui::TextCapture;
    auto* gfx = static_cast<Gdey029T94*>(HostDisplay::instance().getNativeHandle());
    TextCapture::instance().setTarget(static_cast<const Adafruit_GFX*>(gfx));
    gfx_text_hook = &TextCapture::onText;
    gfx_fill_hook = &TextCapture::onFill;
}

/// Gives the firmware's 2FA store its slots of the secure element, as the
/// module registry does on the badge.
void initTotpStore()
{
    using cdc::core::TropicSlotMap;
    auto& storage = cdc::core::TropicStorage::instance();
    storage.setSecureElement(&HostSecureElement::instance());
    (void)storage.init();
    TropicSlotMap::SlotRange slots = {};
    if (!TropicSlotMap::instance().getRangeByModuleId(MODULE_ID_MOD_2FA, TropicSlotMap::SlotType::RMEM,
                                                      &slots)) {
        LOG_E(TAG, "no secure element slots for the 2FA store");
        return;
    }
    cdc::core::IModule::SlotRange range = {};
    range.hasRmem = true;
    range.rmemStart = slots.start;
    range.rmemEnd = slots.end;
    range.moduleId = MODULE_ID_MOD_2FA;
    cdc::mod_2fa::OathStore::instance().setSlotRange(range);
}

}  // namespace

struct EmulatorCore::ManifestHolder {
    cdc::plugin_manager::PluginManifest manifest;
};

namespace {

void unlockTrampoline(void* ctx)
{
    static_cast<EmulatorCore*>(ctx)->unlock();
}

void lockscreenTopTrampoline(void* ctx)
{
    // The plugin's last view popped off the root lockscreen - the user left
    // the plugin, whatever path popped it (N key, host_ui_pop from a tick,
    // a trapped view). Run the residency transition.
    static_cast<EmulatorCore*>(ctx)->pluginLeft();
}

}  // namespace

EmulatorCore::EmulatorCore(EmulatorOptions options)
    : options_(std::move(options)), manifest_(new ManifestHolder())
{
}

EmulatorCore::~EmulatorCore()
{
    shutdown();
}

const cdc::plugin_manager::PluginManifest& EmulatorCore::manifest() const
{
    return manifest_->manifest;
}

bool EmulatorCore::initRuntime()
{
    if (runtime_ready_) {
        return true;
    }
    if (!wasm_runtime_init()) {
        LOG_E(TAG, "WAMR runtime init failed");
        return false;
    }
    if (!cdc::plugin_manager::register_host_imports()) {
        LOG_E(TAG, "failed to register the \"cdc\" native table");
        wasm_runtime_destroy();
        return false;
    }
    // Shadow the struct-passing natives with 64-bit-safe wrappers; must come
    // AFTER the firmware table (WAMR resolves newest-first).
    if (!registerHostImportOverrides()) {
        LOG_E(TAG, "failed to register the 64-bit native overrides");
        wasm_runtime_destroy();
        return false;
    }
    runtime_ready_ = true;
    return true;
}

bool EmulatorCore::load()
{
    using namespace cdc::plugin_manager;

    // Wire the persistence backends to the chosen data dir before anything
    // reads them (NVS namespaces, vfat sandbox, SE store).
    emulatorSetStorageBase(options_.data_dir);
    hostNvsSetBaseDir(options_.data_dir);
    hostMsgSetBaseDir(options_.data_dir);
    HostSecureElement::instance().setBaseDir(options_.data_dir);
    HostWifi::setOffline(options_.offline);

    std::string metaJson;
    if (!readWholeFile(options_.meta_path, metaJson)) {
        LOG_E(TAG, "cannot read manifest %s", options_.meta_path.c_str());
        return false;
    }
    if (!PluginManifest::parse(metaJson.c_str(), metaJson.size(),
                               manifest_->manifest)) {
        LOG_E(TAG, "invalid meta.json (%s)", options_.meta_path.c_str());
        return false;
    }
    plugin_id_ = manifest_->manifest.id;

    const auto check = CapabilityChecker::validate(manifest_->manifest);
    if (!check.ok()) {
        LOG_E(TAG, "capability validation failed: %s", check.detail.c_str());
        return false;
    }
    reportCapabilities(manifest_->manifest);

    // Serve the resolved .wasm (and a sibling .lang, if any) through the
    // host PluginStorage so the reused Plugin::load works unchanged.
    std::string langPath;
    const size_t dot = options_.wasm_path.rfind(".wasm");
    if (dot != std::string::npos) {
        langPath = options_.wasm_path.substr(0, dot) + ".lang";
    }
    emulatorSetActiveBinary(plugin_id_, options_.wasm_path, langPath);
    SessionHooks hooks;
    hooks.ctx = this;
    hooks.activate = [](void* ctx) {
        // Wake the unloaded handler plugin headless (load + init +
        // prerequisites, no on_enter) - the badge's loadIntoBackground.
        auto* core = static_cast<EmulatorCore*>(ctx);
        if (!core->instantiatePlugin()) {
            return false;
        }
        int32_t rc = 0;
        if (!core->plugin_->callI("plugin_init", {}, &rc) || rc != 0) {
            return false;
        }
        core->residency_ = Residency::Background;
        return core->runPrerequisites();
    };
    hooks.release = [](void* ctx) { static_cast<EmulatorCore*>(ctx)->unloadPluginInstance(); };
    hooks.start = [](void* ctx) { return static_cast<EmulatorCore*>(ctx)->openPlugin(); };
    emulatorSetSession(manifest_->manifest, hooks);
    PluginStorage::mount();

    if (!initRuntime()) {
        return false;
    }

    // Bring the display/UI singletons up before the first host call.
    HostDisplay::instance().init();
    HostKeypad::instance().init();
    HostKeypad::instance().setLongPressEnabled(true, kLongPressThresholdMs);
    connectTextCapture();
    cdc::ui::I18n::instance().init();
    (void)cdc::core::EventBus::instance().init();
    (void)PluginManager::instance().init();  // plugin base depth = lockscreen root
    cdc::ui::AlarmService::instance().init(&HostRtc::instance(), nullptr);
    // The user starts a plugin on an unlocked badge; the unlock event is
    // delivered before the plugin can subscribe.
    cdc::core::ModuleRegistry::instance().dispatchUnlock();
    cdc::core::EventBus::instance().process();

    // The session plugin owns the triggers it declares, as an allowed plugin
    // does on the badge.
    const auto& caps = manifest_->manifest.capabilities;
    UartTrigger::instance().configure(caps.uart_trigger ? plugin_id_ : std::string(),
                                      caps.uart_trigger.value_or(UartTriggerSpec{}));
    GpioTrigger::instance().configure(caps.gpio_trigger ? plugin_id_ : std::string(),
                                      caps.gpio_trigger.value_or(GpioTriggerSpec{}));
    if (caps.key_access) {
        initTotpStore();
    }
    if (options_.scanner) {
        scannerConnect();
    }
    if (options_.speech) {
        setSpeech(true);
    }

    return instantiatePlugin();
}

bool EmulatorCore::instantiatePlugin()
{
    using cdc::plugin_manager::Plugin;
    plugin_.reset(new Plugin());
    cdc::plugin_manager::PluginImage image;
    image.manifest = manifest_->manifest;
    if (!readWholeFile(options_.wasm_path, image.binary)) {
        LOG_E(TAG, "cannot read %s", options_.wasm_path.c_str());
        plugin_.reset();
        return false;
    }
    if (!plugin_->load(plugin_id_, std::move(image))) {
        LOG_E(TAG, "wasm load/instantiate failed for %s", plugin_id_.c_str());
        plugin_.reset();
        return false;
    }
    plg_set_active_plugin(plugin_.get());
    cdc::plugin_manager::emulatorSetActivePlugin(plugin_.get());
    residency_ = Residency::Foreground;
    return validateExports();
}

void EmulatorCore::unloadPluginInstance()
{
    if (!plugin_) {
        return;
    }
    if (entered_) {
        (void)plugin_->callI("plugin_on_exit");
        entered_ = false;
    }
    cdc::plugin_manager::Prerequisites::release(*plugin_);
    (void)plugin_->callI("plugin_deinit");
    // Drop the plugin's lockscreen quick-action and message handlers so no
    // registry holds a dangling pointer (the firmware's teardownPlugin does
    // the same).
    cdc::plugin_manager::clearLockscreenRegistrationFor(plugin_.get());
    // Same hooks and order as the firmware's teardownPlugin (minus the ble
    // and pixel-strip sources the emulator does not compile). http/socket matter
    // since simulateDeepSleep(): without them adopted sockets and open HTTP
    // requests leak their fds and slot-pool entries across reload cycles.
    plg_msg_on_unload(plugin_.get());
    plg_ext_feature_on_unload(plugin_.get());
    plg_surface_on_unload(plugin_.get());
    plg_net_on_unload(plugin_.get());
    plg_uart_on_unload(plugin_.get());
    plg_spi_on_unload(plugin_.get());
    plg_gpio_on_unload(plugin_.get());
    plg_http_on_unload(plugin_.get());
    plg_socket_on_unload(plugin_.get());
    plg_event_on_unload(plugin_.get());
    plg_wifi_on_unload(plugin_.get());
    plg_set_active_plugin(nullptr);
    (void)cdc::plugin_manager::PluginManager::instance().stopActivePlugin();
    cdc::plugin_manager::emulatorSetActivePlugin(nullptr);
    plugin_.reset();
    residency_ = Residency::Unloaded;
}

bool EmulatorCore::validateExports()
{
    static const char* kRequired[] = {"plugin_required_api_major",
                                      "plugin_required_api_minor",
                                      "plugin_init",
                                      "plugin_deinit",
                                      "plugin_on_enter",
                                      "plugin_on_exit"};
    bool ok = true;
    for (const char* name : kRequired) {
        if (!plugin_->hasExport(name)) {
            LOG_E(TAG, "required export missing: %s", name);
            ok = false;
        }
    }
    if (!ok) {
        return false;
    }
    // Plugin::load() has checked the API level the plugin requires.
    LOG_I(TAG, "plugin %s loaded (emulator host API %s)", plugin_id_.c_str(), HOST_API_LEVEL_STR);
    return true;
}

bool EmulatorCore::start()
{
    // The fake lockscreen is the permanent root view (depth 1), mirroring
    // the badge's system UI below the plugin; plugin views stack above it
    // and popping the last one lands back here (residency transition).
    auto& stack = cdc::ui::ViewStack::instance();
    if (stack.depth() == 0) {
        if (!lockscreen_) {
            lockscreen_.reset(new LockscreenView());
            lockscreen_->setOnUnlock(unlockTrampoline, this);
            lockscreen_->setOnBecameTop(lockscreenTopTrampoline, this);
        }
        stack.push(lockscreen_.get());
    }

    int32_t rc = 0;
    if (!plugin_->callI("plugin_init", {}, &rc) || rc != 0) {
        LOG_E(TAG, "plugin_init failed (rc=%d, trap=%s)", (int)rc,
              plugin_->lastTrapMessage());
        return false;
    }
    if (!runPrerequisites()) {
        return false;
    }
    (void)cdc::plugin_manager::PluginManager::instance().startPlugin(plugin_id_);
    if (!plugin_->callI("plugin_on_enter", {}, &rc) || rc != 0) {
        LOG_E(TAG, "plugin_on_enter failed (rc=%d, trap=%s)", (int)rc,
              plugin_->lastTrapMessage());
        return false;
    }
    entered_ = true;
    next_tick_ms_ = VirtualClock::instance().nowMs() + kTickIntervalMs;
    renderIfNeeded(true);
    return true;
}

bool EmulatorCore::runPrerequisites()
{
    using namespace cdc::plugin_manager;

    // --fail-prereq: force a declared prerequisite to fail so its error path
    // is testable off-device (the host environment otherwise satisfies every
    // prerequisite). Honors the manifest's on_fail policy like the firmware:
    // "warn" continues, "callback" asks plugin_on_prerequisite_failed (index,
    // HOST_ERR_NOT_FOUND) and continues only on 0, anything else refuses.
    if (!options_.fail_prereq.empty()) {
        const auto& prereqs = manifest_->manifest.prerequisites;
        for (size_t i = 0; i < prereqs.size(); ++i) {
            const auto& spec = prereqs[i];
            if (spec.name != options_.fail_prereq) {
                continue;
            }
            const std::string onFail = spec.on_fail.empty() ? "abort" : spec.on_fail;
            LOG_W(TAG, "prerequisite '%s' failed (forced by --fail-prereq, "
                       "on_fail=%s)",
                  spec.name.c_str(), onFail.c_str());
            bool proceed = onFail == "warn";
            if (onFail == "callback") {
                int32_t cbRc = 0;
                proceed = plugin_->callI("plugin_on_prerequisite_failed",
                                         {static_cast<int32_t>(i), HOST_ERR_NOT_FOUND},
                                         &cbRc) &&
                          cbRc == 0;
            }
            if (!proceed) {
                LOG_E(TAG, "prerequisite '%s' aborted start of %s",
                      spec.name.c_str(), plugin_id_.c_str());
            }
            return proceed;
        }
        LOG_W(TAG, "--fail-prereq '%s' is not declared by %s - ignored",
              options_.fail_prereq.c_str(), plugin_id_.c_str());
    }

    std::string failedName;
    std::string onFail;
    const PrereqResult result = Prerequisites::walk(*plugin_, failedName, onFail);
    if (result == PrereqResult::HardFailed) {
        LOG_E(TAG, "prerequisite '%s' aborted start of %s", failedName.c_str(),
              plugin_id_.c_str());
        return false;
    }
    return true;
}

void EmulatorCore::renderIfNeeded(bool force)
{
    auto& stack = cdc::ui::ViewStack::instance();
    if (stack.needsRender()) {
        stack.render(true);  // synchronous flush -> HostDisplay captures
    } else if (force) {
        HostDisplay::instance().captureFrame();
    }
    printSpeech();
}

void EmulatorCore::injectKey(char key, bool longPress)
{
    auto& stack = cdc::ui::ViewStack::instance();
    auto& keypad = HostKeypad::instance();
    // Injected presses are released at once, so keys a prompt ignores until
    // release are already up when the next press arrives.
    (void)stack.drainIgnoredKeys(keypad);
    keypad.injectKey(key, longPress);
    // Same path AppUi::ui_process takes: short and long presses in buffer
    // order into the view stack, which publishes KEY_PRESSED/KEY_LONG_PRESS
    // on the EventBus; a long N cancels the top modal, owner or view.
    for (auto event = keypad.getNextEvent(); event.key != cdc::hal::Key::KEY_NONE;
         event = keypad.getNextEvent()) {
        const char next = static_cast<char>(event.key);
        if (event.longPress) {
            (void)stack.dispatchLongPress(next);
        } else {
            stack.dispatchKey(next);
        }
    }
    cdc::core::EventBus::instance().process();
    // Leaving the plugin (its last view popping onto the root lockscreen)
    // raises a deferred lock via the lockscreen's became-top hook; the WASM
    // frame that triggered the pop has unwound by now, so it is safe here.
    processPendingLeave();
    renderIfNeeded();
}

void EmulatorCore::lock()
{
    if (!locked_) {
        pending_leave_ = Leave::Lock;
    }
}

void EmulatorCore::closePlugin()
{
    if (!locked_ && !closed_) {
        pending_leave_ = Leave::Close;
    }
}

void EmulatorCore::pluginLeft()
{
    if (!locked_ && !closed_) {
        lock();
    }
}

void EmulatorCore::processPendingLeave()
{
    const Leave leave = pending_leave_;
    pending_leave_ = Leave::None;
    if (leave == Leave::None || locked_ || (closed_ && leave == Leave::Close)) {
        return;
    }
    locked_ = leave == Leave::Lock;
    closed_ = !locked_;
    LOG_I(TAG, "plugin left the foreground - %s", locked_ ? "fake lockscreen" : "badge stays unlocked");

    auto& stack = cdc::ui::ViewStack::instance();
    while (stack.hasModal()) {
        stack.hideModal();
    }
    // Collapse any remaining plugin views down to the lockscreen root.
    stack.popToDepth(1);

    if (plugin_) {
        if (manifest_->manifest.capabilities.background && plugin_->residentRequested()) {
            // Background resident (capability plus set_resident(true)): leave
            // the view (on_exit) but keep the instance loaded and ticking,
            // like the badge's background slot.
            if (entered_) {
                (void)plugin_->callI("plugin_on_exit");
                entered_ = false;
            }
            (void)cdc::plugin_manager::PluginManager::instance().stopActivePlugin();
            residency_ = Residency::Background;
        } else {
            // Foreground-only plugins go through the full unload cycle so
            // deinit/reload paths are testable off-device.
            unloadPluginInstance();
        }
    }

    if (locked_) {
        cdc::plugin_manager::emulatorCloseUiForLock();
        cdc::core::ModuleRegistry::instance().dispatchLock();
        cdc::core::EventBus::instance().process();
    }
    if (lockscreen_) {
        lockscreen_->setClosed(closed_);
    }
    renderIfNeeded(true);
}

void EmulatorCore::unlock()
{
    if (locked_) {
        locked_ = false;
        LOG_I(TAG, "unlocking - back into the plugin");
        cdc::core::ModuleRegistry::instance().dispatchUnlock();
        cdc::core::EventBus::instance().process();
    } else if (!closed_) {
        return;
    }
    (void)openPlugin();
}

bool EmulatorCore::openPlugin()
{
    closed_ = false;
    if (residency_ == Residency::Unloaded) {
        // Full reload, exactly like starting the plugin on the badge again.
        if (!instantiatePlugin() || !start()) {
            LOG_E(TAG, "reload of the plugin failed");
            closed_ = true;
            if (lockscreen_) {
                lockscreen_->setClosed(true);
            }
            return false;
        }
        return true;
    }
    residency_ = Residency::Foreground;
    (void)cdc::plugin_manager::PluginManager::instance().startPlugin(plugin_id_);
    int32_t rc = 0;
    if (plugin_ && (!plugin_->callI("plugin_on_enter", {}, &rc) || rc != 0)) {
        LOG_E(TAG, "plugin_on_enter failed (rc=%d)", (int)rc);
    }
    entered_ = true;
    renderIfNeeded(true);
    return true;
}

bool EmulatorCore::feedDevice(const std::string& spec)
{
    const size_t colon = spec.find(':');
    const std::string kind = spec.substr(0, colon);
    const std::string value = colon == std::string::npos ? "" : spec.substr(colon + 1);

    if (kind == "pin") {
        const size_t eq = value.find('=');
        const std::string level = eq == std::string::npos ? "" : value.substr(eq + 1);
        const bool valid = level == "0" || level == "1" || level == "z";
        const PinDrive drive = level == "0" ? PinDrive::Low : level == "1" ? PinDrive::High : PinDrive::None;
        char* end = nullptr;
        const long pin = strtol(value.c_str(), &end, 10);
        if (!valid || end != value.c_str() + eq || eq == 0 || !gpioDrive(static_cast<int>(pin), drive)) {
            LOG_E(TAG, "pin: expected <gpio>=<0|1|z>, got '%s'", value.c_str());
            return false;
        }
        advance(kTickIntervalMs);
        return true;
    }

    if (kind == "wait") {
        const long ms = strtol(value.c_str(), nullptr, 10);
        if (ms <= 0) {
            LOG_E(TAG, "wait: expected milliseconds, got '%s'", value.c_str());
            return false;
        }
        advance(ms);
        return true;
    }

    std::string bytes;
    if (kind == "scan") {
        if (scannerScan(value)) {
            finishUartInput();
            return true;
        }
        const auto& trigger = manifest_->manifest.capabilities.uart_trigger;
        if (!trigger) {
            LOG_E(TAG, "scan: the plugin has no uart_trigger and no scanner is connected (--scanner)");
            return false;
        }
        bytes = {static_cast<char>(trigger->heads.front()),
                 static_cast<char>((value.size() >> 8) & 0xFF), static_cast<char>(value.size() & 0xFF)};
        bytes += value;
    } else if (kind == "uart") {
        if (!hexToBytes(value, bytes)) {
            LOG_E(TAG, "uart: expected hex bytes, got '%s'", value.c_str());
            return false;
        }
    } else {
        LOG_E(TAG, "unknown device input '%s'", kind.c_str());
        return false;
    }
    uartSend(bytes);
    finishUartInput();
    return true;
}

void EmulatorCore::settleTriggers()
{
    advance(0);  // the transition
    advance(kTriggerSettleTicks * kTickIntervalMs);
}

void EmulatorCore::finishUartInput()
{
    while (uartLineBusy()) {
        advance(kTickIntervalMs);
    }
    // The tick that sees the last bytes, and one for the plugin's reaction.
    advance(2 * kTickIntervalMs);
}

void EmulatorCore::setSpeech(bool on)
{
    speech_ = on;
    cdc::ui::A11yAnnouncer::instance().setEnabled(on);
    renderIfNeeded();
}

void EmulatorCore::printSpeech()
{
    if (!speech_) {
        return;
    }
    static char text[cdc::ui::A11yAnnouncer::TEXT_CAP];
    if (cdc::ui::A11yAnnouncer::instance().take(text, sizeof(text)) == 0) {
        return;
    }
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        std::fprintf(options_.console_out, "%s%s\n", kSpeechLinePrefix, line.c_str());
    }
    std::fflush(options_.console_out);
}

bool EmulatorCore::injectEvent(const std::string& spec)
{
    using cdc::core::EventType;

    // "name" or "name:value" - names mirror cdc_core/EventBus.h EventType.
    static const struct {
        const char* name;
        EventType   type;
    } kEvents[] = {
        {"key_pressed", EventType::KEY_PRESSED},
        {"key_released", EventType::KEY_RELEASED},
        {"key_long_press", EventType::KEY_LONG_PRESS},
        {"usb_connected", EventType::POWER_USB_CONNECTED},
        {"usb_disconnected", EventType::POWER_USB_DISCONNECTED},
        {"charging", EventType::POWER_CHARGING},
        {"battery_low", EventType::POWER_BATTERY_LOW},
        {"battery_critical", EventType::POWER_BATTERY_CRITICAL},
        {"unlock", EventType::SYSTEM_UNLOCK},
        {"lock", EventType::SYSTEM_LOCK},
        {"sleep", EventType::SYSTEM_SLEEP},
        {"wake", EventType::SYSTEM_WAKE},
        {"sleep_incoming", EventType::SYSTEM_SLEEP_INCOMING},
        {"ble_connected", EventType::BLE_CONNECTED},
        {"ble_disconnected", EventType::BLE_DISCONNECTED},
        {"display_refresh", EventType::DISPLAY_REFRESH},  // value: 1 begin, 0 end
        {"module_event", EventType::MODULE_EVENT},  // value: sub-type bits 0-7, data bits 8-31
    };

    std::string name = spec;
    uint32_t    value = 0;
    const size_t colon = spec.find(':');
    if (colon != std::string::npos) {
        name = spec.substr(0, colon);
        value = static_cast<uint32_t>(strtoul(spec.c_str() + colon + 1, nullptr, 0));
    }
    for (const auto& entry : kEvents) {
        if (name == entry.name) {
            LOG_I(TAG, "injecting event %s (value=%u)", entry.name, (unsigned)value);
            cdc::core::EventBus::instance().publish(entry.type, value);
            cdc::core::EventBus::instance().process();
            renderIfNeeded();
            return true;
        }
    }
    LOG_E(TAG, "unknown event '%s' (see EventBus.h for names)", name.c_str());
    return false;
}

void EmulatorCore::sendCmd(const std::string& payload)
{
    using namespace cdc::plugin_manager;
    // Same output as the badge's `PLUGIN CMD`: one framed line per reply
    // line, then the status line.
    std::vector<char> buffer(CMD_REPLY_MAX);
    CmdReply reply(buffer.data(), buffer.size());
    const CmdResult result = PluginManager::instance().dispatchCmd(
        plugin_id_, payload.c_str(), payload.size(), reply);
    FILE* out = options_.console_out;
    reply.forEachLine([out](const char* line, size_t len) {
        std::fprintf(out, "%s%.*s\n", CMD_REPLY_LINE_PREFIX, static_cast<int>(len), line);
    });
    char status[kCmdStatusLineMax];
    formatCmdStatus(result, reply.truncated(), status, sizeof(status));
    std::fprintf(out, "%s\n", status);
    std::fflush(out);
    processPendingLeave();
    renderIfNeeded();
}

void EmulatorCore::tickOnce(uint64_t uptimeMs)
{
    auto& manager = cdc::plugin_manager::PluginManager::instance();
    manager.dispatchTick(uptimeMs);
    manager.processMainTask();
    cdc::ui::triggerAlertProcess();
    cdc::ui::AlarmService::instance().poll(static_cast<uint32_t>(uptimeMs));
    cdc::ui::ViewStack::instance().dispatchTick(static_cast<uint32_t>(uptimeMs));
}

void EmulatorCore::advance(int64_t ms)
{
    auto&         clock = VirtualClock::instance();
    const int64_t target = clock.nowMs() + ms;
    while (clock.nowMs() < target) {
        const int64_t step =
            (next_tick_ms_ - clock.nowMs()) < (target - clock.nowMs())
                ? (next_tick_ms_ - clock.nowMs())
                : (target - clock.nowMs());
        if (step > 0) {
            clock.advanceMs(step);
        }
        const int64_t now = clock.nowMs();
        if (now >= next_tick_ms_) {
            next_tick_ms_ += kTickIntervalMs;
            // Foreground AND background residents keep ticking; only an
            // unloaded (locked, non-background) plugin gets no ticks.
            tickOnce(static_cast<uint64_t>(now));
            auto& stack = cdc::ui::ViewStack::instance();
            // Same as AppUi::ui_process: fire the registered inactivity
            // action once the plugin-configured timeout elapses.
            if (stack.depth() > 0) {
                stack.checkInactivity(static_cast<uint32_t>(now));
            }
            cdc::core::EventBus::instance().process();
            processPendingLeave();
            // A frame sequence steps only after its current frame was drawn,
            // so every tick renders while one plays.
            if (cdc::ui::FrameSequencer::anyRunning()) {
                renderIfNeeded();
            }
        }
    }
    processPendingLeave();
    renderIfNeeded();
    // Deliver a frame that was coalesced during the emulated panel-busy
    // window (realtime refresh mode; no-op otherwise).
    HostDisplay::instance().pump();
}

bool EmulatorCore::injectMessage(const std::string& file)
{
    std::string error;
    if (!msgInject(file, error)) {
        LOG_E(TAG, "msg-in %s failed: %s", file.c_str(), error.c_str());
        return false;
    }
    // The delivery stash is drained by plg_msg_pump on the next tick.
    advance(kTickIntervalMs);
    return true;
}

int EmulatorCore::runScripted()
{
    if (!start()) {
        return 3;
    }
    if (!options_.cmd.empty()) {
        sendCmd(options_.cmd);
    }
    if (!options_.msg_in.empty()) {
        (void)injectMessage(options_.msg_in);
    }
    if (!options_.keys.empty()) {
        std::stringstream keys(options_.keys);
        std::string       token;
        while (std::getline(keys, token, ',')) {
            if (token.empty()) {
                continue;
            }
            if (token[0] == '@') {
                // "@usb_disconnected" etc.: publish an EventBus event at this
                // point in the sequence instead of pressing a key.
                (void)injectEvent(token.substr(1));
            } else if (token == "L") {
                lock();  // not a badge key: scripted fake-lockscreen entry
                settleTriggers();
            } else if (token == "U") {
                unlock();
            } else if (token == "C") {
                closePlugin();
                settleTriggers();
            } else if (isDeviceInput(token)) {
                (void)feedDevice(token);
            } else {
                const bool longPress = token.size() > 1 && token[1] == '!';
                injectKey(token[0], longPress);
            }
            // Small settle window between steps, as a human would produce.
            advance(kTickIntervalMs);
        }
    }
    if (options_.run_ticks > 0) {
        advance(options_.run_ticks * kTickIntervalMs);
    }
    if (options_.run_seconds > 0) {
        advance(options_.run_seconds * 1000);
    }
    if (options_.serve_seconds > 0) {
        serveWallclock(options_.serve_seconds);
    }
    renderIfNeeded(true);
    shutdown();
    return 0;
}

int EmulatorCore::serveWallclock(int64_t seconds)
{
    using clk = std::chrono::steady_clock;
    auto& vclock = VirtualClock::instance();
    const auto deadline = clk::now() + std::chrono::seconds(seconds);
    const auto midpoint = clk::now() + std::chrono::seconds(seconds / 2);
    bool sleep_done = false;
    std::printf("[emu] serving in real time for %llds\n", static_cast<long long>(seconds));

    while (clk::now() < deadline) {
        // Optional mid-run sleep simulation, once.
        if (!sleep_done && clk::now() >= midpoint &&
            (options_.sim_light_sleep || options_.sim_deep_sleep)) {
            sleep_done = true;
            if (options_.sim_deep_sleep) simulateDeepSleep();
            else simulateLightSleep();
        }

        vclock.advanceMs(kTickIntervalMs);
        tickOnce(static_cast<uint64_t>(vclock.nowMs()));
        cdc::core::EventBus::instance().process();
        processPendingLeave();
        std::this_thread::sleep_for(std::chrono::milliseconds(kTickIntervalMs));
    }
    return 0;
}

void EmulatorCore::simulateLightSleep()
{
    // The badge pauses tasks during light sleep and resumes on wake. A non-
    // blocking listener simply keeps accepting in the pump afterward; this
    // marks the boundary and lets the plugin observe a wake tick.
    std::printf("[emu] --- light sleep --- (listener should survive)\n");
    tickOnce(static_cast<uint64_t>(VirtualClock::instance().nowMs()));
}

void EmulatorCore::simulateDeepSleep()
{
    // Deep sleep is a reboot: tear the plugin down and reload it. autoload +
    // set_resident(true) in plugin_init bring a resident service back up.
    std::printf("[emu] --- deep sleep (reboot) --- reloading plugin\n");
    unloadPluginInstance();
    if (load() && start()) {
        std::printf("[emu] plugin reloaded after deep sleep\n");
    } else {
        std::printf("[emu] plugin failed to reload after deep sleep\n");
    }
}

void EmulatorCore::shutdown()
{
    unloadPluginInstance();
    if (runtime_ready_) {
        cdc::plugin_manager::unregister_host_imports();
        wasm_runtime_destroy();
        runtime_ready_ = false;
    }
}

}  // namespace emu
