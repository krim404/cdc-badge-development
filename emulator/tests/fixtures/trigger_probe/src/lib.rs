//! Emulator test fixture: proves the triggers, the plugin UART, the pin watch
//! and the speech output.
//!
//! `plugin_on_enter` opens the UART on `RX_PIN` and watches `BUTTON_PIN`. Each
//! read logs `rx <hex>`, each watch action `pin <level> started=<bool>`.

#![no_std]

extern crate alloc;

use alloc::string::String;
use cdc_badge_plugin::{describe, gpio, log, plugin_main, uart, ui};
use core::fmt::Write;

plugin_main!();

const TAG: &str = "trigger_probe";
const RX_PIN: u8 = 3;
const BUTTON_PIN: u8 = 2;
const BAUD: u32 = 9600;
const ACTION_RX: u32 = 1;
const ACTION_PIN: u32 = 2;

fn log_received() {
    let mut buf = [0u8; 64];
    let read = uart::read(&mut buf, 0).unwrap_or(0);
    let mut line = String::from("rx");
    for byte in &buf[..read] {
        let _ = write!(line, " {:02X}", byte);
    }
    log::info(TAG, &line);
}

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
    log::if_err(
        TAG,
        uart::open(None, Some(RX_PIN), uart::Config::n81(BAUD), ACTION_RX),
    );
    log::if_err(TAG, gpio::set_pull(BUTTON_PIN, gpio::Pull::Up));
    log::if_err(
        TAG,
        gpio::watch(BUTTON_PIN, Some(gpio::Edge::Any), ACTION_PIN),
    );
    log::if_err(
        TAG,
        ui::ListBuilder::new("Trigger Probe")
            .item("waiting", 0, ui::UI_ICON_NONE)
            .push(),
    );
    log::if_err(TAG, describe::announce("probe ready"));
    0
}

#[no_mangle]
pub extern "C" fn plugin_on_exit() -> i32 {
    0
}

#[no_mangle]
pub extern "C" fn plugin_on_action(action_id: u32, _idx: u32, user_data: u32) -> i32 {
    match action_id {
        ACTION_RX => log_received(),
        ACTION_PIN => log::info(
            TAG,
            &alloc::format!(
                "pin {} started={}",
                user_data & !gpio::WATCH_STARTED,
                user_data & gpio::WATCH_STARTED != 0
            ),
        ),
        _ => {}
    }
    0
}
