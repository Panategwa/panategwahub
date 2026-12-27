#pragma once
#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>

// Access rules for a hosted world.
struct NetPolicy
{
    bool whitelistOnly = false;
    std::string hostUid;
    std::vector<std::string> whitelist; // uids
    std::vector<std::string> banned;    // uids
};

// Percent-encoding for text fields inside line-based network messages.
std::string NetEncode(const std::string& text);
std::string NetDecode(const std::string& text);
// Splits a line into fields at '|'.
std::vector<std::string> NetSplit(const std::string& line);

// Small TCP server/client for shared worlds. All network work runs on one
// background thread; the main thread reads lines with TakeInbox() and sends
// lines with Send().
class NetSession
{
public:
    NetSession();
    ~NetSession();

    bool StartHost(int port, const std::string& hostUid, const std::string& hostName,
        const std::string& worldText, const NetPolicy& policy);
    bool StartJoin(const std::string& hostIp, int port, const std::string& token, const std::string& username);
    void Stop();

    bool IsHost() const { return hosting; }
    bool IsActive() const { return active; }
    bool IsConnected() const { return connected; }

    void SetPolicy(const NetPolicy& policy);
    void SetHostWorldText(const std::string& text);
    void Kick(const std::string& uid, const std::string& reason);
    void Send(const std::string& line);

    // Host only: give the host role to another connected player when this
    // host stops. The chosen player receives the world text and becomes the
    // new host; the others are told to reconnect to that player.
    // Pass an empty uid to choose the first connected player.
    void Handoff(const std::string& newHostUid, const std::string& worldName, const std::string& worldText);
    std::vector<std::string> TakeInbox();
    std::string TakeStatus();

private:
    void HostLoop(int port, std::string hostUid, std::string hostName, std::string worldText);
    void ClientLoop(std::string hostIp, int port, std::string token, std::string username);
    void PushInbox(const std::string& line);
    void SetStatus(const std::string& text);
    void EnqueueOut(const std::string& line);
    NetPolicy PolicyCopy();
    std::string HostWorldTextCopy();
    std::string hostWorldText;

    std::thread worker;
    std::atomic<bool> active{ false };
    std::atomic<bool> hosting{ false };
    std::atomic<bool> connected{ false };
    std::atomic<bool> stopRequested{ false };
    std::atomic<unsigned long long> sessionId{ 0 };

    std::mutex mutex;
    NetPolicy policy;
    std::vector<std::string> inbox;
    std::vector<std::string> outbox;
    std::vector<std::pair<std::string, std::string>> kicks;
    std::string status;

    bool handoffPending = false;
    std::string handoffUid;
    std::string handoffWorldName;
    std::string handoffWorldText;
};

// Test helper: when on, the host accepts the token "localdev" from 127.0.0.1
// (used by the automated local multiplayer test only).
void NetSetDevLocal(bool on);
