#include "HostKeypad.h"

namespace emu {

HostKeypad& HostKeypad::instance()
{
    static HostKeypad keypad;
    return keypad;
}

bool HostKeypad::init()
{
    state_ = cdc::core::ServiceState::INITIALIZED;
    return true;
}

void HostKeypad::injectKey(char key, bool longPress)
{
    using cdc::hal::Key;
    const cdc::hal::KeyEvent event{static_cast<Key>(key), longPress && longPressEnabled_};
    if (!event.longPress && callback_) {
        callback_(event.key, true);
        callback_(event.key, false);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    buffer_.push_back(event);
}

bool HostKeypad::isKeyPressed(cdc::hal::Key key) const
{
    (void)key;  // injected keys are instantaneous press+release
    return false;
}

cdc::hal::Key HostKeypad::getNextKey()
{
    std::lock_guard<std::mutex> lock(mutex_);
    // A long press stays buffered for getNextEvent().
    if (buffer_.empty() || buffer_.front().longPress) {
        return cdc::hal::Key::KEY_NONE;
    }
    const cdc::hal::Key key = buffer_.front().key;
    buffer_.pop_front();
    return key;
}

cdc::hal::KeyEvent HostKeypad::getNextEvent()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (buffer_.empty()) {
        return {};
    }
    const cdc::hal::KeyEvent event = buffer_.front();
    buffer_.pop_front();
    return event;
}

bool HostKeypad::hasKey() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return !buffer_.empty();
}

void HostKeypad::setLongPressEnabled(bool enabled, uint32_t thresholdMs)
{
    (void)thresholdMs;
    longPressEnabled_ = enabled;
}

void HostKeypad::clearBuffer()
{
    std::lock_guard<std::mutex> lock(mutex_);
    buffer_.clear();
}

}  // namespace emu

namespace cdc::hal {

IKeypad* getKeypadInstance()
{
    return &emu::HostKeypad::instance();
}

}  // namespace cdc::hal
