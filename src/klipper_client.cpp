#include "klipper_client.hpp"

#include <fmt/format.h>
#include <sys/socket.h>
#include <sys/un.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <stdexcept>
#include <utility>

namespace shaketune {
namespace {

constexpr char kMessageEnd = '\x03';
constexpr const char* kSubscriptionKey = "subscription";
constexpr const char* kRemoteMethodKey = "remote_method";

int create_socket() {
    const int descriptor = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (descriptor < 0) {
        throw_system_error("cannot create a socket");
    }
    return descriptor;
}

sockaddr_un socket_address(const std::filesystem::path& socket_file) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::string path = socket_file.string();
    if (path.size() >= sizeof(address.sun_path)) {
        throw std::runtime_error(fmt::format("the socket path is too long: {}", path));
    }
    std::ranges::copy(path, address.sun_path);
    return address;
}

}

KlipperClient::KlipperClient(const std::filesystem::path& socket_file)
    : socket_file_(socket_file), socket_(create_socket()), waiter_(socket_) {
    const sockaddr_un address = socket_address(socket_file);
    if (::connect(socket_.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) !=
        0) {
        throw_system_error(
            fmt::format("cannot connect to Klipper at {}", socket_file.string()).c_str());
    }
}

KlipperClient KlipperClient::connect_again() const {
    return KlipperClient(socket_file_);
}

nlohmann::json KlipperClient::request(std::string_view method, const nlohmann::json& parameters) {
    const int id = ++last_request_id_;
    send({{"id", id}, {"method", method}, {"params", parameters}});
    while (true) {
        if (received_.find(kMessageEnd) == std::string::npos &&
            !waiter_.wait_until_readable(silence_limit_)) {
            throw std::runtime_error("Klipper does not answer");
        }
        const nlohmann::json message = receive();
        const bool is_response = !handle_unrequested(message) && message.value("id", 0) == id;
        if (is_response && message.contains("error")) {
            throw std::runtime_error(
                fmt::format("Klipper: {}", message["error"].value("message", "unknown error")));
        }
        if (is_response) {
            return message.at("result");
        }
    }
}

void KlipperClient::run_gcode(std::string_view script) {
    request("gcode/script", {{"script", script}});
}

void KlipperClient::subscribe(std::string_view source, const nlohmann::json& parameters,
                              std::function<void(const nlohmann::json&)> on_update) {
    const int subscription = static_cast<int>(subscribers_.size()) + 1;
    subscribers_[subscription] = std::move(on_update);
    nlohmann::json all_parameters = parameters;
    all_parameters["response_template"] = {{kSubscriptionKey, subscription}};
    request(source, all_parameters);
}

void KlipperClient::subscribe_to_console(std::function<void(std::string_view)> on_console_line) {
    subscribe("gcode/subscribe_output", nlohmann::json::object(),
              [on_console_line = std::move(on_console_line)](const nlohmann::json& update) {
                  on_console_line(update.at("response").get<std::string>());
              });
}

void KlipperClient::register_remote_method(std::string_view method) {
    request("register_remote_method",
            {{"remote_method", method}, {"response_template", {{kRemoteMethodKey, method}}}});
}

RemoteCall KlipperClient::wait_for_remote_call() {
    while (pending_remote_calls_.empty()) {
        if (received_.find(kMessageEnd) == std::string::npos) {
            waiter_.wait_until_readable();
        }
        handle_unrequested(receive());
    }
    RemoteCall call = std::move(pending_remote_calls_.front());
    pending_remote_calls_.pop_front();
    return call;
}

bool KlipperClient::receive_update(std::chrono::milliseconds limit) {
    if (received_.find(kMessageEnd) == std::string::npos && !waiter_.wait_until_readable(limit)) {
        return false;
    }
    handle_unrequested(receive());
    return true;
}

void KlipperClient::stop_when_readable(const FileDescriptor& stop) {
    waiter_.stop_when_readable(stop);
}

void KlipperClient::set_silence_limit(std::chrono::milliseconds limit) {
    silence_limit_ = limit;
}

void KlipperClient::send(const nlohmann::json& message) {
    const std::string text = message.dump() + kMessageEnd;
    std::string_view unsent = text;
    while (!unsent.empty()) {
        const ssize_t sent_count =
            ::send(socket_.get(), unsent.data(), unsent.size(), MSG_NOSIGNAL);
        if (sent_count >= 0) {
            unsent.remove_prefix(static_cast<std::size_t>(sent_count));
        } else if (errno != EINTR) {
            throw_system_error("cannot send to Klipper");
        }
    }
}

nlohmann::json KlipperClient::receive() {
    std::size_t message_end = received_.find(kMessageEnd);
    while (message_end == std::string::npos) {
        const std::size_t search_start = received_.size();
        read_available();
        message_end = received_.find(kMessageEnd, search_start);
    }
    const nlohmann::json message = nlohmann::json::parse(
        received_.begin(), received_.begin() + static_cast<std::ptrdiff_t>(message_end));
    received_.erase(0, message_end + 1);
    return message;
}

void KlipperClient::read_available() {
    std::array<char, 65536> chunk;
    const ssize_t received_count = ::recv(socket_.get(), chunk.data(), chunk.size(), 0);
    if (received_count == 0) {
        throw std::runtime_error("Klipper closed the connection");
    }
    if (received_count > 0) {
        received_.append(chunk.data(), static_cast<std::size_t>(received_count));
    } else if (errno != EINTR) {
        throw_system_error("cannot receive from Klipper");
    }
}

bool KlipperClient::handle_unrequested(const nlohmann::json& message) {
    if (message.contains(kSubscriptionKey)) {
        subscribers_.at(message.at(kSubscriptionKey).get<int>())(message.at("params"));
        return true;
    }
    if (message.contains(kRemoteMethodKey)) {
        pending_remote_calls_.push_back({.method = message.at(kRemoteMethodKey).get<std::string>(),
                                         .parameters = message.at("params")});
        return true;
    }
    return false;
}

}
