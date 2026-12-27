#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "net.h"
#include "account.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#pragma comment(lib, "ws2_32.lib")

static const size_t MAX_LINE = 4u * 1024u * 1024u;
static bool g_devLocal = false;

void NetSetDevLocal(bool on)
{
    g_devLocal = on;
}

std::string NetEncode(const std::string& text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
        {
            out += (char)c;
        }
        else
        {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", (unsigned int)c);
            out += buf;
        }
    }
    return out;
}

std::string NetDecode(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++)
    {
        if (text[i] == '%' && i + 2 < text.size())
        {
            char hex[3] = { text[i + 1], text[i + 2], 0 };
            char* end = nullptr;
            long value = std::strtol(hex, &end, 16);
            if (end && *end == 0)
            {
                out += (char)value;
                i += 2;
                continue;
            }
        }
        out += text[i];
    }
    return out;
}

std::vector<std::string> NetSplit(const std::string& line)
{
    std::vector<std::string> fields;
    size_t start = 0;
    for (;;)
    {
        size_t pos = line.find('|', start);
        if (pos == std::string::npos)
        {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return fields;
}

static bool EnsureWinsock()
{
    static bool ready = false;
    if (!ready)
    {
        WSADATA data;
        ready = (WSAStartup(MAKEWORD(2, 2), &data) == 0);
    }
    return ready;
}

static bool SendAll(SOCKET sock, const std::string& data)
{
    size_t sent = 0;
    while (sent < data.size())
    {
        int n = send(sock, data.data() + sent, (int)(data.size() - sent), 0);
        if (n <= 0)
            return false;
        sent += (size_t)n;
    }
    return true;
}

static SOCKET ConnectWithTimeout(const std::string& ip, int port, int timeoutMs)
{
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    std::string portText = std::to_string(port);
    if (getaddrinfo(ip.c_str(), portText.c_str(), &hints, &result) != 0 || !result)
        return INVALID_SOCKET;

    SOCKET sock = socket(result->ai_family, result->ai_socktype, result->ai_protocol);
    if (sock == INVALID_SOCKET)
    {
        freeaddrinfo(result);
        return INVALID_SOCKET;
    }

    u_long nonBlocking = 1;
    ioctlsocket(sock, FIONBIO, &nonBlocking);
    int rc = connect(sock, result->ai_addr, (int)result->ai_addrlen);
    freeaddrinfo(result);

    if (rc != 0)
    {
        fd_set writeSet;
        FD_ZERO(&writeSet);
        FD_SET(sock, &writeSet);
        timeval tv{ timeoutMs / 1000, (timeoutMs % 1000) * 1000 };
        int sel = select(0, nullptr, &writeSet, nullptr, &tv);
        if (sel <= 0)
        {
            closesocket(sock);
            return INVALID_SOCKET;
        }
        int err = 0;
        int len = sizeof(err);
        getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
        if (err != 0)
        {
            closesocket(sock);
            return INVALID_SOCKET;
        }
    }
    return sock;
}

NetSession::NetSession() = default;

NetSession::~NetSession()
{
    Stop();
}

void NetSession::PushInbox(const std::string& line)
{
    std::lock_guard<std::mutex> lock(mutex);
    inbox.push_back(line);
}

std::vector<std::string> NetSession::TakeInbox()
{
    std::lock_guard<std::mutex> lock(mutex);
    std::vector<std::string> out;
    out.swap(inbox);
    return out;
}

void NetSession::SetStatus(const std::string& text)
{
    std::lock_guard<std::mutex> lock(mutex);
    status = text;
}

std::string NetSession::TakeStatus()
{
    std::lock_guard<std::mutex> lock(mutex);
    std::string out = status;
    status.clear();
    return out;
}

void NetSession::EnqueueOut(const std::string& line)
{
    std::lock_guard<std::mutex> lock(mutex);
    outbox.push_back(line);
}

void NetSession::Send(const std::string& line)
{
    if (!active)
        return;
    EnqueueOut(line);
}

void NetSession::SetPolicy(const NetPolicy& newPolicy)
{
    std::lock_guard<std::mutex> lock(mutex);
    policy = newPolicy;
}

NetPolicy NetSession::PolicyCopy()
{
    std::lock_guard<std::mutex> lock(mutex);
    return policy;
}

void NetSession::SetHostWorldText(const std::string& text)
{
    std::lock_guard<std::mutex> lock(mutex);
    hostWorldText = text;
}

std::string NetSession::HostWorldTextCopy()
{
    std::lock_guard<std::mutex> lock(mutex);
    return hostWorldText;
}

void NetSession::Kick(const std::string& uid, const std::string& reason)
{
    std::lock_guard<std::mutex> lock(mutex);
    kicks.push_back({ uid, reason });
}

void NetSession::Handoff(const std::string& newHostUid, const std::string& worldName, const std::string& worldText)
{
    std::lock_guard<std::mutex> lock(mutex);
    handoffPending = true;
    handoffUid = newHostUid;
    handoffWorldName = worldName;
    handoffWorldText = worldText;
}

void NetSession::Stop()
{
    stopRequested = true;
    if (worker.joinable())
        worker.join();
    active = false;
    hosting = false;
    connected = false;
    stopRequested = false;
    std::lock_guard<std::mutex> lock(mutex);
    outbox.clear();
    kicks.clear();
    policy = NetPolicy();
    handoffPending = false;
    handoffUid.clear();
    handoffWorldName.clear();
    handoffWorldText.clear();
}

bool NetSession::StartHost(int port, const std::string& hostUid, const std::string& hostName,
    const std::string& worldText, const NetPolicy& startPolicy)
{
    Stop();
    if (!EnsureWinsock())
        return false;
    SetPolicy(startPolicy);
    SetHostWorldText(worldText);
    stopRequested = false;
    active = true;
    hosting = true;
    worker = std::thread([this, port, hostUid, hostName, worldText]() {
        HostLoop(port, hostUid, hostName, worldText);
    });
    return true;
}

bool NetSession::StartJoin(const std::string& hostIp, int port, const std::string& token, const std::string& username)
{
    Stop();
    if (!EnsureWinsock())
        return false;
    stopRequested = false;
    active = true;
    hosting = false;
    worker = std::thread([this, hostIp, port, token, username]() {
        ClientLoop(hostIp, port, token, username);
    });
    return true;
}

struct HostClient
{
    SOCKET sock = INVALID_SOCKET;
    std::string buf;
    bool authed = false;
    std::string uid;
    std::string name;
    std::string lastP;
    std::string peerIp; // address this client connects from, as seen by the host
};

void NetSession::HostLoop(int port, std::string hostUid, std::string hostName, std::string worldText)
{
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET)
    {
        SetStatus("Could not start hosting.");
        active = false;
        hosting = false;
        return;
    }
    int reuse = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons((u_short)port);
    if (bind(listener, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(listener, 16) != 0)
    {
        SetStatus("Could not open port " + std::to_string(port) + ". Another program may use it.");
        closesocket(listener);
        active = false;
        hosting = false;
        return;
    }
    u_long nonBlocking = 1;
    ioctlsocket(listener, FIONBIO, &nonBlocking);
    SetStatus("Hosting on port " + std::to_string(port));

    std::vector<HostClient> clients;
    bool closed = false;
    bool handoffDone = false;
    (void)worldText;
    while (!closed)
    {
        // Handoff requested by the main thread: pass the world to one player
        // and tell every client to reconnect to that player as the new host.
        // It is handled before the stop flag, so leaving the world can still
        // hand it over.
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (handoffPending)
            {
                handoffPending = false;
                HostClient* target = nullptr;
                for (auto& c : clients)
                {
                    if (c.sock == INVALID_SOCKET || !c.authed) continue;
                    if (!handoffUid.empty() && c.uid != handoffUid) continue;
                    target = &c;
                    break;
                }
                if (target)
                {
                    std::string line = "MIGRATE|" + NetEncode(target->uid) + "|" + NetEncode(target->name) + "|" +
                        NetEncode(target->peerIp) + "|" + std::to_string(port) + "|" +
                        NetEncode(handoffWorldName) + "|" + NetEncode(handoffWorldText);
                    for (auto& c : clients)
                        if (c.sock != INVALID_SOCKET && c.authed)
                            SendAll(c.sock, line + "\n");
                    handoffDone = true;
                    closed = true;
                }
            }
        }
        if (closed)
            break;
        if (stopRequested)
            break;

        // Kicks requested by the main thread.
        std::vector<std::pair<std::string, std::string>> pendingKicks;
        std::vector<std::string> outgoing;
        {
            std::lock_guard<std::mutex> lock(mutex);
            pendingKicks.swap(kicks);
            outgoing.swap(outbox);
        }
        for (const auto& kick : pendingKicks)
        {
            for (auto& client : clients)
            {
                if (client.sock != INVALID_SOCKET && client.authed && client.uid == kick.first)
                {
                    SendAll(client.sock, "KICK|" + NetEncode(kick.second) + "\n");
                    closesocket(client.sock);
                    client.sock = INVALID_SOCKET;
                    PushInbox("LEAVE|" + client.uid);
                    std::string leave = "LEAVE|" + NetEncode(client.uid) + "\n";
                    for (auto& other : clients)
                        if (other.sock != INVALID_SOCKET && other.authed && other.uid != client.uid)
                            SendAll(other.sock, leave);
                }
            }
        }
        for (const std::string& line : outgoing)
        {
            std::string wire = line + "\n";
            for (auto& client : clients)
                if (client.sock != INVALID_SOCKET && client.authed)
                    SendAll(client.sock, wire);
        }

        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(listener, &readSet);
        SOCKET maxSock = listener;
        for (auto& client : clients)
        {
            if (client.sock == INVALID_SOCKET) continue;
            FD_SET(client.sock, &readSet);
            if (client.sock > maxSock) maxSock = client.sock;
        }
        timeval tv{ 0, 5000 };
        int ready = select(0, &readSet, nullptr, nullptr, &tv);
        if (ready < 0)
            break;

        if (ready > 0 && FD_ISSET(listener, &readSet))
        {
            sockaddr_in peer{};
            int peerLen = sizeof(peer);
            SOCKET incoming = accept(listener, (sockaddr*)&peer, &peerLen);
            if (incoming != INVALID_SOCKET)
            {
                u_long nb = 1;
                ioctlsocket(incoming, FIONBIO, &nb);
                HostClient client;
                client.sock = incoming;
                char ipText[64] = "";
                if (inet_ntop(AF_INET, &peer.sin_addr, ipText, sizeof(ipText)))
                    client.peerIp = ipText;
                clients.push_back(client);
            }
        }

        for (size_t index = 0; index < clients.size(); index++)
        {
            HostClient& client = clients[index];
            if (client.sock == INVALID_SOCKET || !FD_ISSET(client.sock, &readSet))
                continue;
            char chunk[4096];
            int n = recv(client.sock, chunk, sizeof(chunk), 0);
            if (n <= 0)
            {
                bool wasAuthed = client.authed;
                std::string uid = client.uid;
                closesocket(client.sock);
                client.sock = INVALID_SOCKET;
                if (wasAuthed)
                {
                    PushInbox("LEAVE|" + uid);
                    std::string leave = "LEAVE|" + NetEncode(uid) + "\n";
                    for (auto& other : clients)
                        if (other.sock != INVALID_SOCKET && other.authed && other.uid != uid)
                            SendAll(other.sock, leave);
                }
                continue;
            }
            client.buf.append(chunk, (size_t)n);
            if (client.buf.size() > MAX_LINE)
            {
                closesocket(client.sock);
                client.sock = INVALID_SOCKET;
                continue;
            }
            for (;;)
            {
                size_t nl = client.buf.find('\n');
                if (nl == std::string::npos) break;
                std::string line = client.buf.substr(0, nl);
                client.buf.erase(0, nl + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;

                if (!client.authed)
                {
                    std::vector<std::string> f = NetSplit(line);
                    if (f.size() < 3 || f[0] != "HELLO")
                        continue;
                    std::string token = NetDecode(f[1]);
                    std::string wantedName = NetDecode(f[2]);
                    std::string uid, verifyName;
                    bool verified = false;
                    std::string reason;
                    bool devAccepted = false;
                    if (g_devLocal && client.peerIp == "127.0.0.1" && token == "localdev")
                    {
                        // Local automated test only: two game windows on one PC.
                        verifyName = wantedName.empty() ? std::string("Tester") : wantedName;
                        uid = "dev-" + verifyName;
                        verified = true;
                        devAccepted = true;
                    }
                    if (!devAccepted && (!AccountVerifyToken(token, uid, verifyName, verified) || uid.empty()))
                    {
                        reason = "Could not verify your Panategwa Hub account. Sign in again.";
                    }
                    else if (!verified)
                    {
                        reason = "Verify your email on panategwahub to play multiplayer.";
                    }
                    else
                    {
                        NetPolicy pol = PolicyCopy();
                        if (std::find(pol.banned.begin(), pol.banned.end(), uid) != pol.banned.end())
                            reason = "You are banned from this world.";
                        else if (pol.whitelistOnly && uid != hostUid &&
                            std::find(pol.whitelist.begin(), pol.whitelist.end(), uid) == pol.whitelist.end())
                            reason = "This world is whitelisted. Ask the host to allow you.";
                    }
                    if (!reason.empty())
                    {
                        SendAll(client.sock, "DENIED|" + NetEncode(reason) + "\n");
                        closesocket(client.sock);
                        client.sock = INVALID_SOCKET;
                        continue;
                    }
                    client.authed = true;
                    client.uid = uid;
                    client.name = !verifyName.empty() ? verifyName : (wantedName.empty() ? std::string("Player") : wantedName);
                    std::string welcome = "WELCOME|" + NetEncode(uid) + "|" + NetEncode(hostUid) + "|" +
                        NetEncode(hostName) + "|" + NetEncode(HostWorldTextCopy()) + "\n";
                    SendAll(client.sock, welcome);
                    for (auto& other : clients)
                    {
                        if (&other == &client || other.sock == INVALID_SOCKET || !other.authed)
                            continue;
                        if (!other.lastP.empty())
                            SendAll(client.sock, other.lastP + "\n");
                        SendAll(other.sock, "JOIN|" + NetEncode(client.uid) + "|" + NetEncode(client.name) + "\n");
                    }
                    std::string joinLine = "JOIN|" + NetEncode(client.uid) + "|" + NetEncode(client.name);
                    PushInbox(joinLine);
                    continue;
                }

                if (line.rfind("P|", 0) == 0)
                {
                    std::string canonical = "P|" + NetEncode(client.uid) + "|" + NetEncode(client.name) + "|" + line.substr(2);
                    client.lastP = canonical;
                    PushInbox(canonical);
                    for (auto& other : clients)
                        if (&other != &client && other.sock != INVALID_SOCKET && other.authed)
                            SendAll(other.sock, canonical + "\n");
                }
                else if (line.rfind("REQ|", 0) == 0)
                {
                    PushInbox("REQ|" + NetEncode(client.uid) + "|" + line.substr(4));
                }
                else if (line.rfind("CHAT|", 0) == 0)
                {
                    std::string chatLine = "CHAT|" + NetEncode(client.uid) + "|" + NetEncode(client.name) + "|" + line.substr(5);
                    PushInbox(chatLine);
                    for (auto& other : clients)
                        if (&other != &client && other.sock != INVALID_SOCKET && other.authed)
                            SendAll(other.sock, chatLine + "\n");
                }
            }
        }
    }

    for (auto& client : clients)
    {
        if (client.sock == INVALID_SOCKET) continue;
        if (client.authed && !handoffDone)
            SendAll(client.sock, "KICK|" + NetEncode("Host closed the world.") + "\n");
        closesocket(client.sock);
    }
    closesocket(listener);
    if (handoffDone)
    {
        std::string note = "MP: host handed over to " + handoffUid + "\n";
        std::fputs(note.c_str(), stderr);
        OutputDebugStringA(note.c_str());
    }
    active = false;
    hosting = false;
    connected = false;
}

void NetSession::ClientLoop(std::string hostIp, int port, std::string token, std::string username)
{
    SOCKET sock = ConnectWithTimeout(hostIp, port, 8000);
    if (sock == INVALID_SOCKET)
    {
        SetStatus("Could not connect to " + hostIp + ":" + std::to_string(port) + ". Check the address and the host's port.");
        active = false;
        connected = false;
        return;
    }
    u_long nonBlocking = 1;
    ioctlsocket(sock, FIONBIO, &nonBlocking);
    connected = true;
    SetStatus("Connected. Signing in...");
    SendAll(sock, "HELLO|" + NetEncode(token) + "|" + NetEncode(username) + "\n");

    std::string buf;
    bool kicked = false;
    while (!stopRequested)
    {
        std::vector<std::string> outgoing;
        {
            std::lock_guard<std::mutex> lock(mutex);
            outgoing.swap(outbox);
        }
        for (const std::string& line : outgoing)
        {
            if (!SendAll(sock, line + "\n"))
            {
                stopRequested = true;
                break;
            }
        }

        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(sock, &readSet);
        timeval tv{ 0, 5000 };
        int ready = select(0, &readSet, nullptr, nullptr, &tv);
        if (ready < 0)
            break;
        if (ready > 0 && FD_ISSET(sock, &readSet))
        {
            char chunk[4096];
            int n = recv(sock, chunk, sizeof(chunk), 0);
            if (n <= 0)
            {
                if (!stopRequested)
                    PushInbox("NET|Connection to the host was lost.");
                break;
            }
            buf.append(chunk, (size_t)n);
            if (buf.size() > MAX_LINE)
                break;
            for (;;)
            {
                size_t nl = buf.find('\n');
                if (nl == std::string::npos) break;
                std::string line = buf.substr(0, nl);
                buf.erase(0, nl + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                if (line.rfind("KICK|", 0) == 0)
                {
                    PushInbox("KICK|" + line.substr(5));
                    kicked = true;
                    stopRequested = true;
                    break;
                }
                PushInbox(line);
            }
        }
    }
    closesocket(sock);
    active = false;
    connected = false;
    hosting = false;
    if (!kicked && !stopRequested.exchange(false))
    {
    }
}
