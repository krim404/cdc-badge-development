//! Emulator test fixture: proves the alarm and command-reply paths.
//!
//! `plugin_on_enter` replaces the plugin's alarms with one alarm that rings
//! `RING_AFTER_S` seconds later. `plugin_on_cmd` answers every command with
//! one reply line holding the number of alarms the plugin owns.

#![no_std]

extern crate alloc;

use cdc_badge_plugin::{alarm, cmd, log, plugin_main, time, ui};

plugin_main!();

const TAG: &str = "alarm_probe";
const RING_AFTER_S: i64 = 2;

#[no_mangle]
pub extern "C" fn plugin_init() -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn plugin_deinit() -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn plugin_on_enter() -> i32 {
    log::if_err(TAG, alarm::clear());
    log::if_err(TAG, alarm::add_once(time::unix_time() + RING_AFTER_S, "Probe").map(|_| ()));
    log::if_err(
        TAG,
        ui::ListBuilder::new("Alarm Probe")
            .item("alarm set", 0, ui::UI_ICON_NONE)
            .push(),
    );
    0
}

#[no_mangle]
pub extern "C" fn plugin_on_exit() -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn plugin_on_cmd(len: u32) -> i32 {
    cmd::handle(len, |_| {
        let count = alarm::list()?.len();
        cmd::reply_line(&alloc::format!("alarms={}", count))
    })
}
