#pragma once
#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

#include "file_descriptor.hpp"

namespace shaketune {

struct RemoteCall {
    std::string method;
    nlohmann::json parameters;
};

class KlipperClient {
public:
    explicit KlipperClient(const std::filesystem::path& socket_file);

    KlipperClient connect_again() const;
    nlohmann::json request(std::string_view method, const nlohmann::json& parameters);
    void run_gcode(std::string_view script);
    void subscribe(std::string_view source, const nlohmann::json& parameters,
                   std::function<void(const nlohmann::json&)> on_update);
    void subscribe_to_console(std::function<void(std::string_view)> on_console_line);
    void register_remote_method(std::string_view method);
    RemoteCall wait_for_remote_call();
    bool receive_update(std::chrono::milliseconds limit);
    void stop_when_readable(const FileDescriptor& stop);
    void set_silence_limit(std::chrono::milliseconds limit);

private:
    void send(const nlohmann::json& message);
    nlohmann::json receive();
    void read_available();
    bool handle_unrequested(const nlohmann::json& message);

    std::filesystem::path socket_file_;
    FileDescriptor socket_;
    ReadinessWaiter waiter_;
    std::string received_;
    std::deque<RemoteCall> pending_remote_calls_;
    int last_request_id_ = 0;
    std::chrono::milliseconds silence_limit_ = std::chrono::seconds(60);
    std::map<int, std::function<void(const nlohmann::json&)>> subscribers_;
};

}
