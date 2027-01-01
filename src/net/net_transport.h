#pragma once

// Small non-blocking length-prefixed TCP transport used by the scripting
// multiplayer layer. Messages are independent frames; ordering and delivery
// are guaranteed by TCP. The runtime polls it once per frame on the main
// thread, so no background networking threads are needed.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace intro::net {

bool InitializeSockets();
void ShutdownSockets();

struct TcpServer {
    struct Impl;
    Impl* impl = nullptr;

    TcpServer();
    ~TcpServer();
    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    bool Start(std::uint16_t port, int maxConnections, std::string* error);
    void Stop();
    bool Running() const;
    std::uint16_t Port() const;

    // Accepts new connections, reads complete frames and flushes pending
    // outgoing bytes. `connected` / `disconnected` receive client ids that
    // changed during this poll.
    void Poll(std::vector<int>& connected, std::vector<int>& disconnected,
              std::vector<std::pair<int, std::vector<std::uint8_t>>>& messages);

    bool Send(int clientId, const void* data, std::size_t size);
    void Broadcast(const void* data, std::size_t size, int exceptClientId = -1);
    void Disconnect(int clientId);
    bool IsClientConnected(int clientId) const;
    std::vector<int> Clients() const;
};

struct TcpClient {
    struct Impl;
    Impl* impl = nullptr;

    TcpClient();
    ~TcpClient();
    TcpClient(const TcpClient&) = delete;
    TcpClient& operator=(const TcpClient&) = delete;

    // Connects synchronously with a short timeout (the call is normally made
    // from a script menu action, so a refusal should fail immediately).
    bool Connect(const char* host, std::uint16_t port, std::string* error);
    void Disconnect();
    bool Connected() const;

    // Reads complete frames. `disconnected` becomes true once the peer closed
    // the connection or a socket error occurred.
    void Poll(std::vector<std::vector<std::uint8_t>>& messages, bool& disconnected);
    bool Send(const void* data, std::size_t size);
};

} // namespace intro::net
