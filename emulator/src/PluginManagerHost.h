/**
 * \file PluginManagerHost.h
 * \brief What EmulatorCore tells the host side of the plugin manager about the
 *        one plugin of the session.
 */
#pragma once

namespace cdc::plugin_manager {

class Plugin;
struct PluginManifest;

/// EmulatorCore's lifecycle steps the plugin manager asks for.
struct SessionHooks {
    bool (*activate)(void* ctx) = nullptr;  ///< load the unloaded plugin headless for a message
    void (*release)(void* ctx) = nullptr;   ///< unload the plugin a message loaded
    bool (*start)(void* ctx) = nullptr;     ///< open the plugin for a trigger event
    void* ctx = nullptr;
};

/// The session plugin, known also while no instance of it is loaded.
void emulatorSetSession(const PluginManifest& manifest, const SessionHooks& hooks);

/// The loaded instance, nullptr for none.
void emulatorSetActivePlugin(Plugin* plugin);

/// The badge locks: ends the host API's own screens and the plugin's alert.
void emulatorCloseUiForLock();

}  // namespace cdc::plugin_manager
