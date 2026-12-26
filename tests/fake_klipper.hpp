#pragma once
#include <doctest/doctest.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "file_descriptor.hpp"

class FakeKlipper {
public:
    explicit FakeKlipper(std::function<std::vector<nlohmann::json>(const nlohmann::json&)> answer)
        : answer_(std::move(answer)), listener_(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)) {
        std::filesystem::remove(socket_file());
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::ranges::copy(socket_file().string(), address.sun_path);
        REQUIRE(::bind(listener_.get(), reinterpret_cast<const sockaddr*>(&address),
                       sizeof(address)) == 0);
        REQUIRE(::listen(listener_.get(), 1) == 0);
        server_ = std::jthread([this] { serve(); });
    }

    ~FakeKlipper() {
        ::shutdown(listener_.get(), SHUT_RDWR);
    }

    static std::filesystem::path socket_file() {
        return std::filesystem::temp_directory_path() / "shaketune_test_klippy.sock";
    }

private:
    void serve() {
        int descriptor = -1;
        while ((descriptor = ::accept(listener_.get(), nullptr, nullptr)) >= 0) {
            connections_.emplace_back(
                [this, descriptor] { serve_connection(shaketune::FileDescriptor(descriptor)); });
        }
    }

    void serve_connection(const shaketune::FileDescriptor& connection) {
        std::string received;
        std::array<char, 4096> chunk;
        ssize_t count = 0;
        while ((count = ::recv(connection.get(), chunk.data(), chunk.size(), 0)) > 0) {
            received.append(chunk.data(), static_cast<std::size_t>(count));
            const std::size_t end = received.find('\x03');
            if (end == std::string::npos) {
                continue;
            }
            nlohmann::json request = nlohmann::json::parse(received.substr(0, end));
            request["connection"] = connection.get();
            const std::vector<nlohmann::json> answers = answer_one_by_one(request);
            received.erase(0, end + 1);
            if (answers.empty()) {
                return;
            }
            for (const nlohmann::json& answer : answers) {
                send_in_two_parts(connection, answer.dump() + '\x03');
            }
        }
    }

    std::vector<nlohmann::json> answer_one_by_one(const nlohmann::json& request) {
        const std::scoped_lock lock(answering_);
        return answer_(request);
    }

    static void send_in_two_parts(const shaketune::FileDescriptor& connection,
                                  const std::string& text) {
        const std::size_t half = text.size() / 2;
        ::send(connection.get(), text.data(), half, MSG_NOSIGNAL);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        ::send(connection.get(), text.data() + half, text.size() - half, MSG_NOSIGNAL);
    }

    std::function<std::vector<nlohmann::json>(const nlohmann::json&)> answer_;
    shaketune::FileDescriptor listener_;
    std::mutex answering_;
    std::vector<std::jthread> connections_;
    std::jthread server_;
};

inline nlohmann::json success(const nlohmann::json& request, const nlohmann::json& result) {
    return {{"id", request["id"]}, {"result", result}};
}
