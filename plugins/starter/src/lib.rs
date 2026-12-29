//! Starter plugin for the CDC Badge.
//!
//! This file is written for newcomers, so it is commented generously to explain
//! WHAT each part does (see code-quality.md - learning code is commented more
//! heavily than production code on purpose).
//!
//! How it is organised:
//!   * "Pure logic" at the top: ordinary Rust with no hardware calls. Because it
//!     touches no badge APIs, we can unit-test it on a normal computer.
//!   * "Plugin glue" in the `plugin` module: the lifecycle hooks the badge calls.
//!     It is compiled ONLY for the badge (wasm) and calls the pure logic.
//!   * "Tests" at the bottom: run with `badge test starter` (i.e. `cargo test`).

// On the badge (wasm) we run without the standard library (`no_std`). On a normal
// computer we keep `std`, so host builds and `cargo test` work without a custom
// panic handler. Gating on the target (not on `test`) is important: `cargo test`
// also compiles the cdylib target without the `test` cfg.
#![cfg_attr(target_arch = "wasm32", no_std)]

/// The highest number the counter shows.
pub const COUNT_MAX: u32 = 999;

/// The new counter value after a key press.
///
/// This is a plain function with no badge dependencies, which is exactly why it
/// can be tested on your computer. Keep your testable logic in functions like
/// this one.
///
/// \param count The value shown now.
/// \param key   The pressed key as an ASCII character, e.g. `b'6'`.
/// \return The new value, or `None` when the key does not change it.
pub fn next_count(count: u32, key: u8) -> Option<u32> {
    let next = match key {
        b'2' | b'6' => (count + 1).min(COUNT_MAX), // up or right: count up
        b'8' | b'4' => count.saturating_sub(1),    // down or left: count down, never below 0
        b'0' => 0,                                 // reset
        _ => return None,
    };
    // "No change" lets the caller skip a slow e-paper refresh.
    (next != count).then_some(next)
}

// --- Plugin glue: compiled only for the badge (wasm) ------------------------
#[cfg(target_arch = "wasm32")]
mod plugin {
    extern crate alloc;

    use cdc_badge_plugin::{canvas, i18n, log, nvs, plugin_main, ui, Result};
    use core::cell::Cell;

    // Generates the API-level exports the firmware checks when it loads the plugin.
    plugin_main!();

    // A short tag that prefixes this plugin's log lines.
    const TAG: &str = "starter";
    // The number the badge hands back to `plugin_on_action` for a key press.
    const ACT_KEY: u32 = 1;
    // The name under which the counter is stored on the badge.
    const NVS_COUNT: &str = "count";
    // Where the big number is drawn, in pixels below the title bar.
    const NUMBER_Y: i16 = 40;

    // The badge calls the functions below one at a time, so a value that has to
    // live between two calls sits in this small wrapper around a `Cell`.
    struct Shared(Cell<u32>);
    // SAFETY: a plugin runs on a single thread.
    unsafe impl Sync for Shared {}
    static COUNT: Shared = Shared(Cell::new(0));

    /// Draw the whole screen. Nothing is visible before `commit`.
    fn draw(full_refresh: bool) -> Result<()> {
        let (width, _height) = canvas::body_size()?;
        canvas::clear()?;
        canvas::set_font(canvas::FONT_BOLD_24PT)?;
        let text = alloc::format!("{}", COUNT.0.get());
        canvas::draw_text_aligned(0, NUMBER_Y, width as i16, &text, canvas::ALIGN_CENTER)?;
        canvas::commit(full_refresh)
    }

    /// Load the stored value, open the screen and draw it once.
    fn open() -> Result<()> {
        COUNT.0.set(nvs::get_u32(NVS_COUNT)?.unwrap_or(0));
        // The texts come from "i18n" in meta.json, in the language of the badge.
        canvas::push(i18n::tr_key("title"), ACT_KEY, 0)?;
        canvas::set_footer(i18n::tr_key("keys"))?;
        draw(true)
    }

    /// React to one key press.
    fn on_key(key: u8) -> Result<()> {
        // A canvas receives every key, so leaving with N is our job.
        if key == b'N' {
            return ui::pop();
        }
        if let Some(count) = crate::next_count(COUNT.0.get(), key) {
            COUNT.0.set(count);
            draw(false)?; // a partial refresh: quick, without the black flash
        }
        Ok(())
    }

    /// Runs once when the plugin is loaded onto the badge.
    #[no_mangle]
    pub extern "C" fn plugin_init() -> i32 {
        log::info(TAG, "init");
        0
    }

    /// Runs once when the plugin is unloaded from the badge.
    #[no_mangle]
    pub extern "C" fn plugin_deinit() -> i32 {
        0
    }

    /// Runs every time the user opens the plugin.
    #[no_mangle]
    pub extern "C" fn plugin_on_enter() -> i32 {
        // `if_err` writes a line to the serial log when something failed.
        log::if_err(TAG, open());
        0
    }

    /// Runs when the user leaves the plugin. Storing here instead of on every
    /// key press spares the flash memory.
    #[no_mangle]
    pub extern "C" fn plugin_on_exit() -> i32 {
        log::if_err(TAG, nvs::set_u32(NVS_COUNT, COUNT.0.get()));
        0
    }

    /// Runs for everything the user does in our views. For a canvas key,
    /// `user_data` is the ASCII code of the key.
    #[no_mangle]
    pub extern "C" fn plugin_on_action(action_id: u32, _idx: u32, user_data: u32) -> i32 {
        if action_id == ACT_KEY {
            log::if_err(TAG, on_key(user_data as u8));
        }
        0
    }
}

// --- Host-side unit tests: this is the Test-Driven Development loop ----------
// Write a test first, watch it fail, then make it pass. Run them with:
//   badge test starter
#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn up_and_down_change_the_count() {
        assert_eq!(next_count(5, b'2'), Some(6));
        assert_eq!(next_count(5, b'8'), Some(4));
    }

    #[test]
    fn the_count_stays_in_its_range() {
        assert_eq!(next_count(0, b'8'), None);
        assert_eq!(next_count(COUNT_MAX, b'2'), None);
    }

    #[test]
    fn zero_resets_and_other_keys_do_nothing() {
        assert_eq!(next_count(7, b'0'), Some(0));
        assert_eq!(next_count(7, b'Y'), None);
    }
}
