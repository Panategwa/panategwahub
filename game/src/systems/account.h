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
    std::string kind;      // "direct-message", "friend-request", ...
    std::string fromUid;
    std::string fromName;
    std::string toUid;
    std::string body;
    std::string createdAt; // ISO time from Firestore, or empty
    bool incoming = false; // true when sent to this account
    bool unread = false;   // incoming direct message not yet read on the website
};

// Snapshot of the account state, safe to read from the UI thread.
struct AccountView
{
    bool busy = false;
    bool signedIn = false;
    bool verified = false;
    bool haveFriends = false;
    bool haveMessages = false;
    std::string uid;
    std::string email;
    std::string username;
    std::string status; // error or info text shown in the panel
    std::vector<AccountFriend> friends;
    std::vector<AccountMessage> messages;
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
    std::string uid;
    std::string email;
    std::string username;
    std::string status;
    std::vector<AccountFriend> friends;
    std::vector<AccountMessage> messages;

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
