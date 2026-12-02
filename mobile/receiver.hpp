#pragma once
#include "../common/audio.hpp"
#include <mutex>
#include <string>
#include <thread>

namespace wt {
class Receiver {
    std::atomic<bool> stopping_{false};
    std::thread worker_;
    mutable std::mutex mutex_;
    std::string status_="未连接";
    void report(const std::string& text);
    void usb();
    void wifi(std::string host, std::string pin);
public:
    Playback audio;
    ~Receiver() {stop();}
    void start(bool wireless, const std::string& host, const std::string& pin);
    void stop();
    std::string status() const;
};
}
