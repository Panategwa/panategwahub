#pragma once
#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>

// One friend of the signed-in Panategwa Hub account.
struct AccountFriend
{
    std::string uid;
    std::string username;
};

// One message or notice from the Panategwa Hub messages collection.
struct AccountMessage
{
    std::string id;        // Firestore document id
    std::string kind;      // "direct-message", "friend-request", ...
    std::string fromUid;
    std::string fromName;
    std::string toUid;
    std::string toName;
    std::string title;
    std::string status;
    std::string requestId;
    std::string targetId;
    std::string body;
    std::string createdAt; // ISO time from Firestore, or empty
    bool incoming = false; // true when sent to this account
    bool unread = false;   // incoming direct message not yet read on the website
};

// One open shared world published by a host.
struct AccountLobby
{
    std::string ownerUid;
    std::string ownerName;
    std::string worldName;
    std::string ip;
    int port = 0;
    bool whitelistOnly = false;
    int players = 0;
    std::string updatedIso;
};

enum class AccountOp
{
    SendMessage,
    SendFriendRequest,
    AcceptRequest,
    DeclineRequest,
    Block,
    Unblock,
    RemoveFriend,
    MarkRead
};

// Snapshot of the account state, safe to read from the UI thread.
struct AccountView
{
    bool busy = false;
    bool signedIn = false;
    bool verified = false;
    bool haveFriends = false;
    bool haveMessages = false;
    bool haveBlocked = false;
    std::string uid;
    std::string email;
    std::string username;
    std::string status; // error or info text shown in the panel
    std::string publicIp;
    std::string lobbyStatus;
    std::vector<AccountFriend> friends;
    std::vector<AccountFriend> blocked;
    std::vector<AccountMessage> messages;
    std::vector<AccountLobby> lobbies;
};

// Account state and the background network worker.
// The game talks to Panategwa Hub (Firebase) with its REST API: sign in with
// email and password, then read the friends list and the messages.
struct Account
{
    Account();
    ~Account();
    Account(const Account&) = delete;
    Account& operator=(const Account&) = delete;

    std::thread worker;
    std::mutex mutex;

    // Shared state, guarded by mutex.
    bool busy = false;
    bool signedIn = false;
    bool verified = false;
    bool haveFriends = false;
    bool haveMessages = false;
    bool haveBlocked = false;
    std::string uid;
    std::string email;
    std::string username;
    std::string token;
    std::string status;
    std::string publicIp;
    std::string lobbyStatus;
    std::vector<AccountFriend> friends;
    std::vector<AccountFriend> blocked;
    std::vector<AccountMessage> messages;
    std::vector<AccountLobby> lobbies;

    // Worker-only state.
    std::string idToken;
    std::string refreshToken;
    bool startupDone = false;

    // Main-thread only.
    float autoSyncTimer = 0.0f;
};

// Starts once at program start: loads the saved session and syncs it if present.
void AccountStartup(Account& account);
void AccountSignIn(Account& account, const std::string& email, const std::string& password);
void AccountSignOut(Account& account);
void AccountSync(Account& account);
// Called every frame; syncs in the background every 60 seconds while signed in.
void AccountAutoSync(Account& account, float deltaTime);
void AccountShutdown(Account& account);

AccountView AccountGetView(Account& account);
bool AccountBusy(Account& account);

// Social actions (run on the account worker, then sync again).
void AccountRunOp(Account& account, AccountOp op, const std::string& arg1 = "", const std::string& arg2 = "");

// Shared worlds.
void AccountRefreshLobbies(Account& account);
void AccountPublishLobby(Account& account, const AccountLobby& lobby);
void AccountDeleteLobby(Account& account);

// Session / token helpers used by multiplayer.
bool AccountGetSession(Account& account, std::string& token, std::string& uid, std::string& username, bool& verified);
bool AccountVerifyToken(const std::string& idToken, std::string& uid, std::string& name, bool& verified);
