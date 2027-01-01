#include "net/net_transport.h"

#include "core/i18n.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>

namespace intro::net {
namespace {

constexpr std::uint32_t kMaxFrameBytes = 16u * 1024u * 1024u;
constexpr std::size_t kMaxPendingSendBytes = 32u * 1024u * 1024u;

std::mutex g_socketMutex;
int g_socketUsers = 0;

std::string SocketErrorText(const char* what) {
    const int code = WSAGetLastError();
    return std::string(Tr(what)) + " (Winsock " + std::to_string(code) + ")";
}

void SetNonBlocking(SOCKET socket) {
    u_long mode = 1;
    ioctlsocket(socket, FIONBIO, &mode);
}

bool SendAllBlocking(SOCKET socket, const char* data, std::size_t size) {
    std::size_t sent = 0;
    while (sent < size) {
        const int chunk = send(socket, data + sent,
                               static_cast<int>(std::min<std::size_t>(size - sent, 1u << 20)), 0);
        if (chunk <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(chunk);
    }
    return true;
}

void AppendFrame(std::vector<std::uint8_t>& out, const void* data, std::size_t size) {
    const std::uint32_t length = static_cast<std::uint32_t>(size);
    const std::size_t offset = out.size();
    out.resize(offset + 4 + size);
    out[offset + 0] = static_cast<std::uint8_t>(length & 0xFF);
    out[offset + 1] = static_cast<std::uint8_t>((length >> 8) & 0xFF);
    out[offset + 2] = static_cast<std::uint8_t>((length >> 16) & 0xFF);
    out[offset + 3] = static_cast<std::uint8_t>((length >> 24) & 0xFF);
    if (size > 0) {
        std::memcpy(out.data() + offset + 4, data, size);
    }
}

struct Connection {
    SOCKET socket = INVALID_SOCKET;
    std::vector<std::uint8_t> in;
    std::vector<std::uint8_t> out;
    std::size_t outOffset = 0;
    bool dead = false;

    bool Flush() {
        while (outOffset < out.size()) {
            const int chunk = send(socket, reinterpret_cast<const char*>(out.data() + outOffset),
                                   static_cast<int>(std::min<std::size_t>(out.size() - outOffset,
                                                                          1u << 20)),
                                   0);
            if (chunk > 0) {
                outOffset += static_cast<std::size_t>(chunk);
                continue;
            }
            const int error = WSAGetLastError();
            if (error == WSAEWOULDBLOCK) {
                break;
            }
            dead = true;
            return false;
        }
        if (outOffset == out.size()) {
            out.clear();
            outOffset = 0;
        } else if (outOffset > 64u * 1024u) {
            out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(outOffset));
            outOffset = 0;
        }
        return true;
    }

    void Read(std::vector<std::vector<std::uint8_t>>& messages) {
        char buffer[16384];
        for (;;) {
            const int got = recv(socket, buffer, sizeof(buffer), 0);
            if (got > 0) {
                in.insert(in.end(), buffer, buffer + got);
                if (in.size() > kMaxFrameBytes + 4) {
                    dead = true;
                    return;
                }
                continue;
            }
            if (got == 0) {
                dead = true;
                return;
            }
            const int error = WSAGetLastError();
            if (error == WSAEWOULDBLOCK) {
                break;
            }
            if (error == WSAEINTR) {
                continue;
            }
            dead = true;
            return;
        }
        std::size_t consumed = 0;
        while (in.size() - consumed >= 4) {
            const std::uint32_t length = static_cast<std::uint32_t>(in[consumed + 0]) |
                                         (static_cast<std::uint32_t>(in[consumed + 1]) << 8) |
                                         (static_cast<std::uint32_t>(in[consumed + 2]) << 16) |
                                         (static_cast<std::uint32_t>(in[consumed + 3]) << 24);
            if (length > kMaxFrameBytes) {
                dead = true;
                return;
            }
            if (in.size() - consumed < 4 + length) {
                break;
            }
            messages.emplace_back(in.begin() + static_cast<std::ptrdiff_t>(consumed + 4),
                                  in.begin() + static_cast<std::ptrdiff_t>(consumed + 4 + length));
            consumed += 4 + length;
        }
        if (consumed > 0) {
            in.erase(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(consumed));
        }
    }
};

void CloseSocket(SOCKET& socket) {
    if (socket != INVALID_SOCKET) {
        closesocket(socket);
        socket = INVALID_SOCKET;
    }
}

} // namespace

bool InitializeSockets() {
    std::lock_guard<std::mutex> lock(g_socketMutex);
    if (g_socketUsers++ > 0) {
        return true;
    }
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        --g_socketUsers;
        return false;
    }
    return true;
}

void ShutdownSockets() {
    std::lock_guard<std::mutex> lock(g_socketMutex);
    if (g_socketUsers <= 0) {
        return;
    }
    if (--g_socketUsers == 0) {
        WSACleanup();
    }
}

// ---------------------------------------------------------------------------
// TcpServer
// ---------------------------------------------------------------------------

struct TcpServer::Impl {
    SOCKET listenSocket = INVALID_SOCKET;
    std::uint16_t port = 0;
    int maxConnections = 16;
    int nextClientId = 1;
    std::map<int, Connection> clients;
};

TcpServer::TcpServer() : impl(new Impl()) {}
TcpServer::~TcpServer() {
    Stop();
    delete impl;
}

bool TcpServer::Start(std::uint16_t requestedPort, int maxConnections, std::string* error) {
    Stop();
    if (!InitializeSockets()) {
        if (error) *error = Tr("无法初始化 Winsock");
        return false;
    }
    impl->maxConnections = std::max(1, maxConnections);
    impl->nextClientId = 1;
    SOCKET socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket == INVALID_SOCKET) {
        if (error) *error = SocketErrorText("无法创建监听套接字");
        ShutdownSockets();
        return false;
    }
    BOOL reuse = TRUE;
    setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse),
               sizeof(reuse));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(requestedPort);
    if (bind(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) ==
        SOCKET_ERROR) {
        if (error) *error = SocketErrorText("端口已被占用或无法绑定");
        CloseSocket(socket);
        ShutdownSockets();
        return false;
    }
    if (listen(socket, SOMAXCONN) == SOCKET_ERROR) {
        if (error) *error = SocketErrorText("监听失败");
        CloseSocket(socket);
        ShutdownSockets();
        return false;
    }
    sockaddr_in bound{};
    int boundLength = sizeof(bound);
    if (getsockname(socket, reinterpret_cast<sockaddr*>(&bound), &boundLength) == 0) {
        impl->port = ntohs(bound.sin_port);
    } else {
        impl->port = requestedPort;
    }
    SetNonBlocking(socket);
    impl->listenSocket = socket;
    return true;
}

void TcpServer::Stop() {
    if (impl == nullptr) {
        return;
    }
    for (auto& entry : impl->clients) {
        CloseSocket(entry.second.socket);
    }
    impl->clients.clear();
    if (impl->listenSocket != INVALID_SOCKET) {
        CloseSocket(impl->listenSocket);
        ShutdownSockets();
    }
    impl->port = 0;
}

bool TcpServer::Running() const { return impl != nullptr && impl->listenSocket != INVALID_SOCKET; }
std::uint16_t TcpServer::Port() const { return impl != nullptr ? impl->port : 0; }

void TcpServer::Poll(std::vector<int>& connected, std::vector<int>& disconnected,
                     std::vector<std::pair<int, std::vector<std::uint8_t>>>& messages) {
    if (!Running()) {
        return;
    }
    for (;;) {
        sockaddr_in peer{};
        int peerLength = sizeof(peer);
        SOCKET accepted = accept(impl->listenSocket, reinterpret_cast<sockaddr*>(&peer),
                                 &peerLength);
        if (accepted == INVALID_SOCKET) {
            break;
        }
        if (static_cast<int>(impl->clients.size()) >= impl->maxConnections) {
            CloseSocket(accepted);
            continue;
        }
        SetNonBlocking(accepted);
        const int clientId = impl->nextClientId++;
        Connection connection;
        connection.socket = accepted;
        impl->clients.emplace(clientId, std::move(connection));
        connected.push_back(clientId);
    }

    if (impl->clients.empty()) {
        return;
    }
    // Read loop: one temporary frame list per client, tagging each frame.
    for (auto it = impl->clients.begin(); it != impl->clients.end();) {
        Connection& connection = it->second;
        std::vector<std::vector<std::uint8_t>> frames;
        connection.Read(frames);
        for (auto& frame : frames) {
            messages.emplace_back(it->first, std::move(frame));
        }
        connection.Flush();
        if (connection.dead) {
            disconnected.push_back(it->first);
            CloseSocket(connection.socket);
            it = impl->clients.erase(it);
        } else {
            ++it;
        }
    }
}

bool TcpServer::Send(int clientId, const void* data, std::size_t size) {
    if (impl == nullptr || size > kMaxFrameBytes) {
        return false;
    }
    auto it = impl->clients.find(clientId);
    if (it == impl->clients.end() || it->second.dead) {
        return false;
    }
    Connection& connection = it->second;
    if (connection.out.size() - connection.outOffset + size + 4 > kMaxPendingSendBytes) {
        connection.dead = true;
        return false;
    }
    AppendFrame(connection.out, data, size);
    return connection.Flush();
}

void TcpServer::Broadcast(const void* data, std::size_t size, int exceptClientId) {
    for (const auto& entry : impl->clients) {
        if (entry.first != exceptClientId) {
            Send(entry.first, data, size);
        }
    }
}

void TcpServer::Disconnect(int clientId) {
    auto it = impl->clients.find(clientId);
    if (it == impl->clients.end()) {
        return;
    }
    CloseSocket(it->second.socket);
    impl->clients.erase(it);
}

bool TcpServer::IsClientConnected(int clientId) const {
    return impl != nullptr && impl->clients.find(clientId) != impl->clients.end() &&
           !impl->clients.at(clientId).dead;
}

std::vector<int> TcpServer::Clients() const {
    std::vector<int> ids;
    for (const auto& entry : impl->clients) {
        if (!entry.second.dead) {
            ids.push_back(entry.first);
        }
    }
    return ids;
}

// ---------------------------------------------------------------------------
// TcpClient
// ---------------------------------------------------------------------------

struct TcpClient::Impl {
    SOCKET socket = INVALID_SOCKET;
    Connection connection;
};

TcpClient::TcpClient() : impl(new Impl()) {}
TcpClient::~TcpClient() {
    Disconnect();
    delete impl;
}

bool TcpClient::Connect(const char* host, std::uint16_t port, std::string* error) {
    Disconnect();
    if (!InitializeSockets()) {
        if (error) *error = Tr("无法初始化 Winsock");
        return false;
    }
    if (host == nullptr || host[0] == '\0') {
        host = "127.0.0.1";
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* result = nullptr;
    const std::string portText = std::to_string(port);
    if (getaddrinfo(host, portText.c_str(), &hints, &result) != 0 || result == nullptr) {
        if (error) *error = std::string(Tr("无法解析服务器地址：")) + host;
        ShutdownSockets();
        return false;
    }
    SOCKET socket = INVALID_SOCKET;
    bool connected = false;
    std::string lastError;
    for (addrinfo* address = result; address != nullptr && !connected; address = address->ai_next) {
        socket = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (socket == INVALID_SOCKET) {
            lastError = SocketErrorText("无法创建套接字");
            continue;
        }
        SetNonBlocking(socket);
        const int rc = connect(socket, address->ai_addr, static_cast<int>(address->ai_addrlen));
        if (rc == 0) {
            connected = true;
            break;
        }
        const int code = WSAGetLastError();
        if (code != WSAEWOULDBLOCK && code != WSAEINPROGRESS) {
            lastError = std::string(Tr("连接被拒绝 (Winsock ")) + std::to_string(code) + ")";
            CloseSocket(socket);
            continue;
        }
        fd_set writeSet;
        fd_set errorSet;
        FD_ZERO(&writeSet);
        FD_ZERO(&errorSet);
        FD_SET(socket, &writeSet);
        FD_SET(socket, &errorSet);
        timeval timeout{};
        timeout.tv_sec = 2;
        timeout.tv_usec = 0;
        const int ready = select(0, nullptr, &writeSet, &errorSet, &timeout);
        if (ready > 0 && FD_ISSET(socket, &writeSet) && !FD_ISSET(socket, &errorSet)) {
            int soError = 0;
            int soLength = sizeof(soError);
            getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soError), &soLength);
            if (soError == 0) {
                connected = true;
                break;
            }
            lastError = std::string(Tr("连接失败 (Winsock ")) + std::to_string(soError) + ")";
        } else {
            lastError = ready == 0 ? Tr("连接超时") : Tr("连接失败");
        }
        CloseSocket(socket);
    }
    freeaddrinfo(result);
    if (!connected) {
        if (error) *error = lastError.empty() ? std::string(Tr("连接服务器失败")) : lastError;
        ShutdownSockets();
        return false;
    }
    impl->socket = socket;
    impl->connection = Connection{};
    impl->connection.socket = socket;
    return true;
}

void TcpClient::Disconnect() {
    if (impl == nullptr) {
        return;
    }
    if (impl->socket != INVALID_SOCKET) {
        CloseSocket(impl->socket);
        impl->connection.socket = INVALID_SOCKET;
        impl->connection = Connection{};
        ShutdownSockets();
    }
}

bool TcpClient::Connected() const {
    return impl != nullptr && impl->socket != INVALID_SOCKET && !impl->connection.dead;
}

void TcpClient::Poll(std::vector<std::vector<std::uint8_t>>& messages, bool& disconnected) {
    if (!Connected()) {
        disconnected = true;
        return;
    }
    impl->connection.Read(messages);
    impl->connection.Flush();
    if (impl->connection.dead) {
        disconnected = true;
    }
}

bool TcpClient::Send(const void* data, std::size_t size) {
    if (!Connected() || size > kMaxFrameBytes) {
        return false;
    }
    Connection& connection = impl->connection;
    if (connection.out.size() - connection.outOffset + size + 4 > kMaxPendingSendBytes) {
        connection.dead = true;
        return false;
    }
    AppendFrame(connection.out, data, size);
    return connection.Flush();
}

} // namespace intro::net
