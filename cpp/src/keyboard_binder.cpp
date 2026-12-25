#include "keyboard_binder.hpp"

#include <X11/X.h>
#include <iostream>

KeyboardBinder::KeyboardBinder() = default;

KeyboardBinder::~KeyboardBinder() {
    stop();
}

void KeyboardBinder::bind(int keycode, Callback onPress, Callback onRelease) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        bindings_[keycode] = Binding{std::move(onPress), std::move(onRelease)};
    }
    if (!started_) {
        start();
    }
}

void KeyboardBinder::unbind(int keycode) {
    std::lock_guard<std::mutex> lock(mutex_);
    bindings_.erase(keycode);
}

void KeyboardBinder::start() {
    recordDisplay_ = XOpenDisplay(nullptr);
    controlDisplay_ = XOpenDisplay(nullptr);
    if (!recordDisplay_ || !controlDisplay_) {
        std::cerr << "Unable to open X display for keyboard binder\n";
        return;
    }

    int major = 0;
    int minor = 0;
    if (!XRecordQueryVersion(recordDisplay_, &major, &minor)) {
        std::cerr << "XRecord extension is unavailable for keyboard binder\n";
        return;
    }

    XRecordRange *range = XRecordAllocRange();
    if (!range) {
        std::cerr << "Unable to allocate XRecord range for keyboard binder\n";
        return;
    }
    range->device_events.first = KeyPress;
    range->device_events.last = KeyRelease;

    XRecordClientSpec clients = XRecordAllClients;
    context_ = XRecordCreateContext(recordDisplay_, 0, &clients, 1, &range, 1);
    XFree(range);
    if (!context_) {
        std::cerr << "Unable to create XRecord context for keyboard binder\n";
        return;
    }

    running_.store(true);
    started_ = true;
    worker_ = std::thread(&KeyboardBinder::run, this);
}

void KeyboardBinder::run() {
    XRecordEnableContext(recordDisplay_, context_, &KeyboardBinder::recordCallback, reinterpret_cast<XPointer>(this));
}

void KeyboardBinder::stop() {
    if (!started_) {
        return;
    }
    running_.store(false);

    if (controlDisplay_ && context_) {
        XRecordDisableContext(controlDisplay_, context_);
        XFlush(controlDisplay_);
    }

    if (worker_.joinable()) {
        worker_.join();
    }

    if (recordDisplay_ && context_) {
        XRecordFreeContext(recordDisplay_, context_);
    }

    if (recordDisplay_) {
        XCloseDisplay(recordDisplay_);
        recordDisplay_ = nullptr;
    }
    if (controlDisplay_) {
        XCloseDisplay(controlDisplay_);
        controlDisplay_ = nullptr;
    }

    context_ = 0;
    started_ = false;
}

void KeyboardBinder::recordCallback(XPointer self, XRecordInterceptData *data) {
    auto *binder = reinterpret_cast<KeyboardBinder *>(self);
    if (binder) {
        binder->handleRecordData(data);
    }
    if (data) {
        XRecordFreeData(data);
    }
}

void KeyboardBinder::handleRecordData(XRecordInterceptData *data) {
    if (!running_.load()) {
        return;
    }
    if (!data || data->category != XRecordFromServer || !data->data || data->data_len < 2) {
        return;
    }

    // XRecordInterceptData::data_len counts 4-byte units; each X event is 32 bytes.
    const int totalBytes = static_cast<int>(data->data_len) * 4;
    const unsigned char *raw = reinterpret_cast<const unsigned char *>(data->data);
    for (int offset = 0; offset + 32 <= totalBytes; offset += 32) {
        const int eventType = raw[offset] & 0x7F;
        const int keycode = raw[offset + 1];

        Binding binding;
        bool found = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = bindings_.find(keycode);
            if (it != bindings_.end()) {
                binding = it->second;
                found = true;
            }
        }
        if (!found) {
            continue;
        }

        // Only bound keys are logged; logging every keystroke would leak typed text into logs.
        if (eventType == KeyPress || eventType == KeyRelease) {
            std::cerr << "XRecord key: " << (eventType == KeyPress ? "press" : "release") << " keycode " << keycode
                      << " (matched binding)\n";
        }

        if (eventType == KeyPress && binding.onPress) {
            binding.onPress(keycode);
        } else if (eventType == KeyRelease && binding.onRelease) {
            binding.onRelease(keycode);
        }
    }
}
