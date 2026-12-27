#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

#include "account.h"
#include "json.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>

// Public Firebase Web API key of the Panategwa Hub project (the same key the
// website ships in website/auth/firebase-config.js). It is not a secret.
static const wchar_t* FIREBASE_API_KEY = L"AIzaSyCatgiEb0Z-y34QjFi6O2xMJhFnIdfA34E";
static const wchar_t* IDENTITY_HOST = L"identitytoolkit.googleapis.com";
static const wchar_t* TOKEN_HOST = L"securetoken.googleapis.com";
static const wchar_t* FIRESTORE_HOST = L"firestore.googleapis.com";
static const wchar_t* FIRESTORE_PROJECT = L"panategwa-hub";
static const wchar_t* HUB_ADDRESS = L"panategwa.github.io/panategwahub/website/";

static const size_t MAX_FRIENDS = 60;
static const size_t MAX_MESSAGES = 200;
static const float AUTO_SYNC_SECONDS = 60.0f;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

static std::wstring Utf8ToWide(const std::string& text)
{
    if (text.empty())
        return std::wstring();
    int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0);
    if (size <= 0)
        return std::wstring();
    std::wstring wide((size_t)size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), &wide[0], size);
    return wide;
}

static std::string WideToUtf8(const std::wstring& text)
{
    if (text.empty())
        return std::string();
    int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        return std::string();
    std::string narrow((size_t)size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &narrow[0], size, nullptr, nullptr);
    return narrow;
}

static std::wstring UrlEncodeWide(const std::string& text)
{
    std::wstring out;
    for (unsigned char c : text)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
        {
            out += (wchar_t)c;
        }
        else
        {
            wchar_t buf[4];
            swprintf(buf, 4, L"%%%02X", (unsigned int)c);
            out += buf;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// HTTPS requests (WinHTTP)
// ---------------------------------------------------------------------------

struct HttpResponse
{
    bool ok = false;    // true when a server answer was received (any status)
    int status = 0;
    std::string body;
    std::string error;  // network-level error text when ok == false
};

static HttpResponse HttpRequest(const wchar_t* method, const wchar_t* host, const std::wstring& path,
                                const std::string& body, const std::wstring& bearer, const wchar_t* contentType)
{
    HttpResponse result;

    HINTERNET session = WinHttpOpen(L"XenoTerra/1.0",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        session = WinHttpOpen(L"XenoTerra/1.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
    {
        result.error = "Could not start the network connection.";
        return result;
    }
    WinHttpSetTimeouts(session, 5000, 8000, 10000, 15000);

    HINTERNET connect = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connect)
    {
        result.error = "Could not reach Panategwa Hub. Check your internet connection.";
        WinHttpCloseHandle(session);
        return result;
    }

    HINTERNET request = WinHttpOpenRequest(connect, method, path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request)
    {
        result.error = "Could not start the network request.";
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return result;
    }

    std::wstring headers = L"Content-Type: ";
    headers += contentType;
    headers += L"\r\n";
    if (!bearer.empty())
    {
        headers += L"Authorization: Bearer ";
        headers += bearer;
        headers += L"\r\n";
    }

    BOOL sent = WinHttpSendRequest(request, headers.c_str(), (DWORD)-1L,
        body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(),
        (DWORD)body.size(), (DWORD)body.size(), 0);
    if (sent)
        sent = WinHttpReceiveResponse(request, nullptr);

    if (!sent)
    {
        result.error = "Could not reach Panategwa Hub. Check your internet connection.";
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return result;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    result.status = (int)status;

    for (;;)
    {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available) || available == 0)
            break;
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request, &chunk[0], available, &read) || read == 0)
            break;
        chunk.resize(read);
        result.body += chunk;
        if (result.body.size() > 8u * 1024u * 1024u)
            break;
    }
    result.ok = true;

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return result;
}

// ---------------------------------------------------------------------------
// Session file: refresh token, email and uid in %LOCALAPPDATA%\XenoTerra
// ---------------------------------------------------------------------------

static std::filesystem::path SessionFilePath()
{
    const char* local = std::getenv("LOCALAPPDATA");
    std::filesystem::path base = (local && *local) ? std::filesystem::path(local) : std::filesystem::current_path();
    return base / "XenoTerra" / "account.txt";
}

static void SaveSession(const Account& account)
{
    std::error_code error;
    std::filesystem::path path = SessionFilePath();
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream file(path, std::ios::trunc);
    if (!file.is_open())
        return;
    file << account.refreshToken << "\n" << account.email << "\n" << account.uid << "\n";
}

static bool LoadSession(Account& account)
{
    std::ifstream file(SessionFilePath());
    if (!file.is_open())
        return false;
    std::string token, mail, id;
    if (!std::getline(file, token))
        return false;
    std::getline(file, mail);
    std::getline(file, id);
    account.refreshToken = token;
    account.email = mail;
    account.uid = id;
    return !token.empty();
}

static void ClearSessionFile()
{
    std::error_code error;
    std::filesystem::remove(SessionFilePath(), error);
}

// ---------------------------------------------------------------------------
// Shared-state helpers
// ---------------------------------------------------------------------------

static void SetStatus(Account& account, const std::string& text)
{
    std::lock_guard<std::mutex> lock(account.mutex);
    account.status = text;
}

static void RunWork(Account& account, std::function<void()> job)
{
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        if (account.busy)
            return;
        account.busy = true;
        account.status.clear();
    }
    if (account.worker.joinable())
        account.worker.join();
    account.worker = std::thread([&account, job]() {
        job();
        std::lock_guard<std::mutex> lock(account.mutex);
        account.busy = false;
    });
}

// ---------------------------------------------------------------------------
// Firebase REST calls
// ---------------------------------------------------------------------------

static std::string ApiErrorCode(const JsonValue& root)
{
    const JsonValue* error = root.Find("error");
    if (!error)
        return "";
    if (error->type == JsonValue::Type::Object)
    {
        std::string message = error->GetString("message");
        size_t cut = message.find_first_of(" :");
        return cut == std::string::npos ? message : message.substr(0, cut);
    }
    if (error->type == JsonValue::Type::String)
        return error->stringValue;
    return "";
}

static std::string FriendlyAuthError(const std::string& code, int status)
{
    if (code == "INVALID_LOGIN_CREDENTIALS" || code == "EMAIL_NOT_FOUND" ||
        code == "INVALID_PASSWORD" || code == "INVALID_CREDENTIAL" || code == "USER_NOT_FOUND")
        return "That email or password is incorrect.";
    if (code == "INVALID_EMAIL" || code == "MISSING_EMAIL")
        return "That email address is not valid.";
    if (code == "MISSING_PASSWORD")
        return "Enter your password.";
    if (code == "TOO_MANY_ATTEMPTS_TRY_LATER")
        return "Too many attempts. Wait a moment and try again.";
    if (code == "USER_DISABLED")
        return "That account is disabled.";
    if (code == "OPERATION_NOT_ALLOWED" || code == "PASSWORD_LOGIN_DISABLED")
        return "Email and password sign-in is not enabled for panategwahub.";
    if (code == "API_KEY_INVALID" || code == "CONFIGURATION_NOT_FOUND")
        return "Panategwa Hub sign-in is not set up yet.";
    if (code == "NETWORK_ERROR" || status == 0)
        return "Could not reach Panategwa Hub. Check your internet connection.";
    return "Sign in failed (" + (code.empty() ? ("code " + std::to_string(status)) : code) + ").";
}

// Exchanges the long-lived refresh token for a fresh ID token.
static bool RefreshIdToken(Account& account, std::string& error)
{
    if (account.refreshToken.empty())
    {
        error = "Not signed in.";
        return false;
    }
    std::string body = "grant_type=refresh_token&refresh_token=" + WideToUtf8(UrlEncodeWide(account.refreshToken));
    HttpResponse response = HttpRequest(L"POST", TOKEN_HOST,
        std::wstring(L"/v1/token?key=") + FIREBASE_API_KEY, body, L"", L"application/x-www-form-urlencoded");
    if (!response.ok)
    {
        error = response.error;
        return false;
    }
    JsonValue root;
    if (!ParseJson(response.body, root))
    {
        error = "Unexpected answer from Panategwa Hub.";
        return false;
    }
    std::string token = root.GetString("access_token");
    if (token.empty() || response.status != 200)
    {
        error = "Your session has ended. Sign in again.";
        return false;
    }
    account.idToken = token;
    std::string newRefresh = root.GetString("refresh_token");
    if (!newRefresh.empty())
        account.refreshToken = newRefresh;
    std::string userId = root.GetString("user_id");
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        if (!userId.empty())
            account.uid = userId;
        account.token = token;
    }
    return true;
}

// Reads email, verified state and display name for the current ID token.
static bool LookupUser(Account& account, std::string& error)
{
    std::string body = "{\"idToken\":\"" + JsonEscape(account.idToken) + "\"}";
    HttpResponse response = HttpRequest(L"POST", IDENTITY_HOST,
        std::wstring(L"/v1/accounts:lookup?key=") + FIREBASE_API_KEY, body, L"", L"application/json");
    if (!response.ok)
    {
        error = response.error;
        return false;
    }
    JsonValue root;
    if (!ParseJson(response.body, root) || response.status != 200)
    {
        error = "Your session has ended. Sign in again.";
        return false;
    }
    const JsonValue* users = root.Find("users");
    if (!users || users->type != JsonValue::Type::Array || users->items.empty())
    {
        error = "Your account could not be read.";
        return false;
    }
    const JsonValue& user = users->items[0];
    std::string mail = user.GetString("email");
    std::string display = user.GetString("displayName");
    std::string localId = user.GetString("localId");
    bool verified = user.GetBool("emailVerified", false);

    std::lock_guard<std::mutex> lock(account.mutex);
    if (!mail.empty()) account.email = mail;
    if (!display.empty()) account.username = display;
    if (!localId.empty()) account.uid = localId;
    account.verified = verified;
    return true;
}

// --- Firestore value helpers ---

static std::string FsString(const JsonValue& fields, const std::string& name)
{
    const JsonValue* value = fields.Find(name);
    if (!value)
        return "";
    const JsonValue* text = value->Find("stringValue");
    return (text && text->type == JsonValue::Type::String) ? text->stringValue : "";
}

static std::vector<std::string> FsStringArray(const JsonValue& fields, const std::string& name)
{
    std::vector<std::string> out;
    const JsonValue* value = fields.Find(name);
    if (!value)
        return out;
    const JsonValue* array = value->Find("arrayValue");
    if (!array)
        return out;
    const JsonValue* values = array->Find("values");
    if (!values || values->type != JsonValue::Type::Array)
        return out;
    for (const JsonValue& item : values->items)
    {
        const JsonValue* text = item.Find("stringValue");
        if (text && text->type == JsonValue::Type::String && !text->stringValue.empty())
            out.push_back(text->stringValue);
    }
    return out;
}

static std::wstring FirestoreDocsPath()
{
    return std::wstring(L"/v1/projects/") + FIRESTORE_PROJECT + L"/databases/(default)/documents/";
}

// Reads the signed-in user's private profile (friends list) and, when the
// email is verified, the names of those friends and the messages.
static bool SyncData(Account& account, std::string& error)
{
    std::wstring bearer = Utf8ToWide(account.idToken);
    std::string uid = account.uid;
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        if (uid.empty()) uid = account.uid;
    }
    if (uid.empty())
    {
        error = "Your account could not be read.";
        return false;
    }
    std::wstring docs = FirestoreDocsPath();
    std::wstring uidWide = Utf8ToWide(uid);

    bool verified = false;
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        verified = account.verified;
    }

    // 1. Own private profile: username and friend uid list.
    std::string ownName;
    std::vector<std::string> friendIds;
    std::vector<std::string> blockedIds;
    HttpResponse profile = HttpRequest(L"GET", FIRESTORE_HOST, docs + L"privateUsers/" + uidWide,
        "", bearer, L"application/json");
    if (profile.ok && profile.status == 200)
    {
        JsonValue root;
        if (ParseJson(profile.body, root))
        {
            const JsonValue* fields = root.Find("fields");
            if (fields)
            {
                ownName = FsString(*fields, "username");
                friendIds = FsStringArray(*fields, "friends");
                blockedIds = FsStringArray(*fields, "blocked");
            }
        }
    }
    else if (!profile.ok)
    {
        error = profile.error;
        return false;
    }
    else if (profile.status != 404)
    {
        error = "Could not load your profile (code " + std::to_string(profile.status) + ").";
        return false;
    }

    // 2. Friend names (the users/{uid} directory needs a verified account).
    std::vector<AccountFriend> friends;
    if (verified)
    {
        std::set<std::string> seen;
        for (const std::string& friendId : friendIds)
        {
            if (friendId.empty() || friendId == uid || seen.count(friendId))
                continue;
            seen.insert(friendId);
            if (friends.size() >= MAX_FRIENDS)
                break;

            AccountFriend entry;
            entry.uid = friendId;
            HttpResponse dir = HttpRequest(L"GET", FIRESTORE_HOST, docs + L"users/" + Utf8ToWide(friendId),
                "", bearer, L"application/json");
            if (dir.ok && dir.status == 200)
            {
                JsonValue root;
                if (ParseJson(dir.body, root))
                {
                    const JsonValue* fields = root.Find("fields");
                    if (fields)
                        entry.username = FsString(*fields, "username");
                }
            }
            if (entry.username.empty())
                entry.username = "(hidden profile)";
            friends.push_back(entry);
        }
    }

    // 2b. Blocked accounts (names need a verified account).
    std::vector<AccountFriend> blocked;
    if (verified)
    {
        std::set<std::string> seenBlocked;
        for (const std::string& blockedId : blockedIds)
        {
            if (blockedId.empty() || blockedId == uid || seenBlocked.count(blockedId))
                continue;
            seenBlocked.insert(blockedId);
            if (blocked.size() >= MAX_FRIENDS)
                break;
            AccountFriend entry;
            entry.uid = blockedId;
            HttpResponse dir = HttpRequest(L"GET", FIRESTORE_HOST, docs + L"users/" + Utf8ToWide(blockedId),
                "", bearer, L"application/json");
            if (dir.ok && dir.status == 200)
            {
                JsonValue root;
                if (ParseJson(dir.body, root))
                {
                    const JsonValue* fields = root.Find("fields");
                    if (fields)
                        entry.username = FsString(*fields, "username");
                }
            }
            if (entry.username.empty())
                entry.username = "(hidden profile)";
            blocked.push_back(entry);
        }
    }

    // 3. Messages that include this account as a participant.
    std::vector<AccountMessage> messages;
    std::string messageError;
    if (verified)
    {
        std::string query =
            "{\"structuredQuery\":{\"from\":[{\"collectionId\":\"messages\"}],"
            "\"where\":{\"fieldFilter\":{\"field\":{\"fieldPath\":\"participants\"},"
            "\"op\":\"ARRAY_CONTAINS\",\"value\":{\"stringValue\":\"" + JsonEscape(uid) + "\"}}},"
            "\"limit\":" + std::to_string(MAX_MESSAGES) + "}}";
        HttpResponse answer = HttpRequest(L"POST", FIRESTORE_HOST,
            std::wstring(L"/v1/projects/") + FIRESTORE_PROJECT + L"/databases/(default)/documents:runQuery",
            query, bearer, L"application/json");
        if (!answer.ok)
        {
            error = answer.error;
            return false;
        }
        if (answer.status != 200)
        {
            if (answer.status == 403 || answer.status == 401)
                messageError = "Messages are blocked by the server. Publish website/firestore.rules in Firebase.";
            else
                messageError = "Could not load messages (code " + std::to_string(answer.status) + ").";
        }
        else
        {
            JsonValue root;
            if (ParseJson(answer.body, root) && root.type == JsonValue::Type::Array)
            {
                for (const JsonValue& row : root.items)
                {
                    const JsonValue* document = row.Find("document");
                    if (!document)
                        continue;
                    const JsonValue* fields = document->Find("fields");
                    if (!fields)
                        continue;

                    AccountMessage message;
                    std::string fullName = document->GetString("name");
                    size_t slash = fullName.find_last_of('/');
                    if (slash != std::string::npos)
                        message.id = fullName.substr(slash + 1);
                    message.kind = FsString(*fields, "kind");
                    message.fromUid = FsString(*fields, "fromUid");
                    message.fromName = FsString(*fields, "fromName");
                    message.toUid = FsString(*fields, "toUid");
                    message.toName = FsString(*fields, "toName");
                    message.title = FsString(*fields, "title");
                    message.status = FsString(*fields, "status");
                    message.requestId = FsString(*fields, "requestId");
                    message.targetId = FsString(*fields, "targetId");
                    message.body = FsString(*fields, "body");
                    if (message.fromName.empty())
                        message.fromName = "Player";

                    const JsonValue* created = fields->Find("createdAt");
                    if (created)
                    {
                        const JsonValue* time = created->Find("timestampValue");
                        if (time && time->type == JsonValue::Type::String)
                            message.createdAt = time->stringValue;
                    }

                    // Hidden by this account, or only a read receipt?
                    std::vector<std::string> deletedFor = FsStringArray(*fields, "deletedFor");
                    if (std::find(deletedFor.begin(), deletedFor.end(), uid) != deletedFor.end())
                        continue;
                    std::vector<std::string> readBy = FsStringArray(*fields, "readBy");

                    message.incoming = (message.toUid == uid);
                    bool read = std::find(readBy.begin(), readBy.end(), uid) != readBy.end();
                    message.unread = message.incoming && message.kind == "direct-message" && !read;
                    messages.push_back(message);
                }
            }
            // Newest first. ISO timestamps sort in time order as text.
            std::sort(messages.begin(), messages.end(),
                [](const AccountMessage& a, const AccountMessage& b) { return a.createdAt > b.createdAt; });
        }
    }

    // 4. Publish the result.
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        account.signedIn = true;
        account.verified = verified;
        if (!ownName.empty())
            account.username = ownName;
        account.uid = uid;
        account.haveFriends = true;
        account.friends = std::move(friends);
        account.haveBlocked = true;
        account.blocked = std::move(blocked);
        account.haveMessages = verified && messageError.empty();
        account.messages = std::move(messages);
        account.status = messageError;
    }
    return true;
}

static void DoSignIn(Account& account, std::string email, std::string password)
{
    std::string body = "{\"email\":\"" + JsonEscape(email) + "\",\"password\":\"" + JsonEscape(password) +
        "\",\"returnSecureToken\":true}";
    HttpResponse response = HttpRequest(L"POST", IDENTITY_HOST,
        std::wstring(L"/v1/accounts:signInWithPassword?key=") + FIREBASE_API_KEY, body, L"", L"application/json");
    if (!response.ok)
    {
        SetStatus(account, response.error);
        return;
    }
    JsonValue root;
    if (!ParseJson(response.body, root))
    {
        SetStatus(account, "Unexpected answer from Panategwa Hub.");
        return;
    }
    if (response.status != 200)
    {
        SetStatus(account, FriendlyAuthError(ApiErrorCode(root), response.status));
        return;
    }

    account.idToken = root.GetString("idToken");
    account.refreshToken = root.GetString("refreshToken");
    if (account.idToken.empty() || account.refreshToken.empty())
    {
        SetStatus(account, "Unexpected answer from Panategwa Hub.");
        return;
    }
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        account.token = account.idToken;
    }
    std::string mail = root.GetString("email", email);
    std::string display = root.GetString("displayName");
    std::string localId = root.GetString("localId");
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        account.uid = localId;
        account.email = mail;
        if (!display.empty())
            account.username = display;
    }

    std::string error;
    if (!LookupUser(account, error))
    {
        SetStatus(account, error);
        return;
    }
    SaveSession(account);

    if (!SyncData(account, error))
        SetStatus(account, error);
}

static void DoRefreshAndSync(Account& account)
{
    std::string error;
    if (!RefreshIdToken(account, error))
    {
        // A rejected refresh token means the session is gone for good.
        if (account.refreshToken.empty() || error.rfind("Your session", 0) == 0)
        {
            account.refreshToken.clear();
            account.idToken.clear();
            ClearSessionFile();
            std::lock_guard<std::mutex> lock(account.mutex);
            account.signedIn = false;
            account.token.clear();
            account.friends.clear();
            account.blocked.clear();
            account.messages.clear();
            account.haveFriends = false;
            account.haveBlocked = false;
            account.haveMessages = false;
        }
        SetStatus(account, error);
        return;
    }
    if (!LookupUser(account, error))
    {
        SetStatus(account, error);
        return;
    }
    SaveSession(account);
    if (!SyncData(account, error))
        SetStatus(account, error);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

Account::Account() = default;

Account::~Account()
{
    if (worker.joinable())
        worker.join();
}

AccountView AccountGetView(Account& account)
{
    std::lock_guard<std::mutex> lock(account.mutex);
    AccountView view;
    view.busy = account.busy;
    view.signedIn = account.signedIn;
    view.verified = account.verified;
    view.haveFriends = account.haveFriends;
    view.haveMessages = account.haveMessages;
    view.haveBlocked = account.haveBlocked;
    view.uid = account.uid;
    view.email = account.email;
    view.username = account.username;
    view.status = account.status;
    view.publicIp = account.publicIp;
    view.lobbyStatus = account.lobbyStatus;
    view.friends = account.friends;
    view.blocked = account.blocked;
    view.messages = account.messages;
    view.lobbies = account.lobbies;
    return view;
}

bool AccountBusy(Account& account)
{
    std::lock_guard<std::mutex> lock(account.mutex);
    return account.busy;
}

void AccountStartup(Account& account)
{
    if (account.startupDone)
        return;
    account.startupDone = true;
    if (!LoadSession(account))
        return;
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        account.email = account.email; // email and uid were filled by LoadSession
        account.username = "Player";
    }
    RunWork(account, [&account]() { DoRefreshAndSync(account); });
}

void AccountSignIn(Account& account, const std::string& email, const std::string& password)
{
    RunWork(account, [&account, email, password]() { DoSignIn(account, email, password); });
}

void AccountSignOut(Account& account)
{
    if (account.worker.joinable())
        account.worker.join();
    account.idToken.clear();
    account.refreshToken.clear();
    ClearSessionFile();
    std::lock_guard<std::mutex> lock(account.mutex);
    account.busy = false;
    account.signedIn = false;
    account.verified = false;
    account.haveFriends = false;
    account.haveMessages = false;
    account.haveBlocked = false;
    account.uid.clear();
    account.email.clear();
    account.username.clear();
    account.token.clear();
    account.status.clear();
    account.friends.clear();
    account.blocked.clear();
    account.messages.clear();
}

void AccountSync(Account& account)
{
    bool signedIn = false;
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        signedIn = account.signedIn;
    }
    if (!signedIn && account.refreshToken.empty())
        return;
    RunWork(account, [&account]() { DoRefreshAndSync(account); });
}

void AccountAutoSync(Account& account, float deltaTime)
{
    account.autoSyncTimer += deltaTime;
    if (account.autoSyncTimer < AUTO_SYNC_SECONDS)
        return;
    account.autoSyncTimer = 0.0f;
    AccountSync(account);
}

void AccountShutdown(Account& account)
{
    if (account.worker.joinable())
        account.worker.join();
}

// ---------------------------------------------------------------------------
// Social actions, open-world lobbies and token helpers
// ---------------------------------------------------------------------------

bool AccountGetSession(Account& account, std::string& token, std::string& uid, std::string& username, bool& verified)
{
    std::lock_guard<std::mutex> lock(account.mutex);
    token = account.token;
    uid = account.uid;
    username = account.username;
    verified = account.verified;
    return account.signedIn && !token.empty() && !uid.empty();
}

bool AccountVerifyToken(const std::string& idToken, std::string& uid, std::string& name, bool& verified)
{
    uid.clear();
    name.clear();
    verified = false;
    if (idToken.empty())
        return false;
    std::string body = "{\"idToken\":\"" + JsonEscape(idToken) + "\"}";
    HttpResponse response = HttpRequest(L"POST", IDENTITY_HOST,
        std::wstring(L"/v1/accounts:lookup?key=") + FIREBASE_API_KEY, body, L"", L"application/json");
    if (!response.ok || response.status != 200)
        return false;
    JsonValue root;
    if (!ParseJson(response.body, root))
        return false;
    const JsonValue* users = root.Find("users");
    if (!users || users->type != JsonValue::Type::Array || users->items.empty())
        return false;
    const JsonValue& user = users->items[0];
    uid = user.GetString("localId");
    name = user.GetString("displayName");
    std::string phone = user.GetString("phoneNumber");
    verified = user.GetBool("emailVerified", false) || !phone.empty();
    return !uid.empty();
}

static std::string IsoNow()
{
    time_t now = std::time(nullptr);
    tm parts{};
    gmtime_s(&parts, &now);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &parts);
    return buf;
}

static std::wstring FsDocPathW(const std::string& path)
{
    return FirestoreDocsPath() + Utf8ToWide(path);
}

static std::string FsStrField(const std::string& value)
{
    return "{\"stringValue\":\"" + JsonEscape(value) + "\"}";
}

static std::string FsStrArrayField(const std::vector<std::string>& values)
{
    std::string out = "{\"arrayValue\":{\"values\":[";
    for (size_t i = 0; i < values.size(); i++)
    {
        if (i) out += ",";
        out += FsStrField(values[i]);
    }
    out += "]}}";
    return out;
}

static bool FsGetFields(const std::string& token, const std::string& path, JsonValue& fieldsOut, int& statusOut)
{
    HttpResponse answer = HttpRequest(L"GET", FIRESTORE_HOST, FsDocPathW(path), "", Utf8ToWide(token), L"application/json");
    statusOut = answer.ok ? answer.status : 0;
    if (!answer.ok || answer.status != 200)
        return false;
    JsonValue root;
    if (!ParseJson(answer.body, root))
        return false;
    const JsonValue* fields = root.Find("fields");
    if (!fields)
        return false;
    fieldsOut = *fields;
    return true;
}

static bool FsPatchFields(const std::string& token, const std::string& path,
    const std::string& mask, const std::string& fieldsJson, int& statusOut)
{
    std::wstring url = FsDocPathW(path) + L"?" + Utf8ToWide(mask);
    std::string body = "{\"fields\":{" + fieldsJson + "}}";
    HttpResponse answer = HttpRequest(L"PATCH", FIRESTORE_HOST, url, body, Utf8ToWide(token), L"application/json");
    statusOut = answer.ok ? answer.status : 0;
    return answer.ok && answer.status == 200;
}

static bool FsCreateMessage(const std::string& token, const std::string& fieldsJson, int& statusOut)
{
    std::string body = "{\"fields\":{" + fieldsJson + "}}";
    HttpResponse answer = HttpRequest(L"POST", FIRESTORE_HOST, FsDocPathW("messages"), body,
        Utf8ToWide(token), L"application/json");
    statusOut = answer.ok ? answer.status : 0;
    return answer.ok && answer.status == 200;
}

static bool FsReadUser(const std::string& token, const std::string& uid, std::string& username, JsonValue* fieldsOut = nullptr)
{
    JsonValue fields;
    int status = 0;
    if (!FsGetFields(token, "users/" + uid, fields, status))
        return false;
    username = FsString(fields, "username");
    if (fieldsOut) *fieldsOut = fields;
    return !username.empty();
}

static std::string FsBuildMessageFields(const std::string& fromUid, const std::string& toUid,
    const std::string& fromName, const std::string& toName, const std::string& kind,
    const std::string& title, const std::string& body, const std::string& readBy,
    const std::string& extra)
{
    std::string now = IsoNow();
    std::string out;
    out += "\"participants\":" + FsStrArrayField({ fromUid, toUid });
    out += ",\"fromUid\":" + FsStrField(fromUid);
    out += ",\"toUid\":" + FsStrField(toUid);
    out += ",\"fromName\":" + FsStrField(fromName);
    out += ",\"toName\":" + FsStrField(toName);
    out += ",\"kind\":" + FsStrField(kind);
    out += ",\"title\":" + FsStrField(title);
    out += ",\"body\":" + FsStrField(body);
    out += ",\"readBy\":" + FsStrArrayField({ readBy });
    if (!extra.empty()) out += "," + extra;
    out += ",\"createdAt\":{\"timestampValue\":\"" + now + "\"}";
    out += ",\"updatedAt\":{\"timestampValue\":\"" + now + "\"}";
    return out;
}

static std::string OpErrorText(int status, const std::string& text)
{
    if (status == 0) return "Could not reach Panategwa Hub. Check your internet connection.";
    if (status == 403 || status == 401)
        return text.empty() ? "Panategwa Hub blocked this action. Check that your email is verified." : text;
    if (status == 404) return "That player or message was not found.";
    return "Action failed (code " + std::to_string(status) + ").";
}

static std::vector<std::string> Without(const std::vector<std::string>& list, const std::string& value)
{
    std::vector<std::string> out;
    for (const std::string& item : list)
        if (item != value) out.push_back(item);
    return out;
}

static std::vector<std::string> WithAdded(const std::vector<std::string>& list, const std::string& value)
{
    std::vector<std::string> out = list;
    if (std::find(out.begin(), out.end(), value) == out.end())
        out.push_back(value);
    return out;
}

// Updates friends / blocked on the signed-in user's private profile.
static bool PatchOwnLists(const std::string& token, const std::string& uid,
    const std::vector<std::string>& addFriends, const std::vector<std::string>& removeFriends,
    const std::vector<std::string>& addBlocked, const std::vector<std::string>& removeBlocked, int& statusOut)
{
    JsonValue fields;
    if (!FsGetFields(token, "privateUsers/" + uid, fields, statusOut))
        return false;
    std::vector<std::string> friends = FsStringArray(fields, "friends");
    std::vector<std::string> blocked = FsStringArray(fields, "blocked");
    for (const std::string& id : addFriends) friends = WithAdded(friends, id);
    for (const std::string& id : removeFriends) friends = Without(friends, id);
    for (const std::string& id : addBlocked) blocked = WithAdded(blocked, id);
    for (const std::string& id : removeBlocked) blocked = Without(blocked, id);
    std::string body = "\"friends\":" + FsStrArrayField(friends) +
        ",\"blocked\":" + FsStrArrayField(blocked) +
        ",\"updatedAt\":{\"timestampValue\":\"" + IsoNow() + "\"}";
    return FsPatchFields(token, "privateUsers/" + uid,
        "updateMask.fieldPaths=friends&updateMask.fieldPaths=blocked&updateMask.fieldPaths=updatedAt", body, statusOut);
}

static void DoOp(Account& account, AccountOp op, std::string arg1, std::string arg2)
{
    std::string error;
    if (!RefreshIdToken(account, error)) { SetStatus(account, error); return; }
    if (!LookupUser(account, error)) { SetStatus(account, error); return; }
    if (!SyncData(account, error)) { SetStatus(account, error); return; }

    std::string token = account.idToken;
    std::string uid, myName;
    bool verified = false;
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        uid = account.uid;
        myName = account.username;
        verified = account.verified;
    }
    if (!verified)
    {
        SetStatus(account, "Verify your email on panategwahub to use friends and messages.");
        return;
    }

    std::string resultText;
    std::string errorText;
    int status = 0;
    int lastStatus = 0;

    auto trim = [](std::string s) {
        size_t a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return std::string();
        size_t b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    };

    if (op == AccountOp::SendMessage)
    {
        std::string target = trim(arg1);
        std::string text = trim(arg2);
        std::string targetName;
        if (target.empty() || target == uid) errorText = "Choose a friend to message.";
        else if (text.empty()) errorText = "Write a message first.";
        else if (text.size() > 2000) errorText = "Messages can be up to 2,000 characters.";
        else if (!FsReadUser(token, target, targetName)) errorText = "That player could not be found.";
        else
        {
            std::string ownName = myName; std::string dirName;
            if (FsReadUser(token, uid, dirName) && !dirName.empty()) ownName = dirName;
            std::string fields = FsBuildMessageFields(uid, target, ownName, targetName,
                "direct-message", "Message", text, uid, "\"status\":" + FsStrField("sent"));
            if (FsCreateMessage(token, fields, status)) resultText = "Message sent.";
            else errorText = status == 403 ? "You can message friends only, and both accounts must be verified."
                : OpErrorText(status, "The message was blocked. Publish website/firestore.rules in Firebase.");
        }
    }
    else if (op == AccountOp::SendFriendRequest)
    {
        std::string target = trim(arg1);
        std::string targetName;
        JsonValue targetFields;
        if (target.empty() || target == uid) errorText = "Enter a valid player ID.";
        else if (!FsReadUser(token, target, targetName, &targetFields)) errorText = "That player was not found or is not verified.";
        else
        {
            std::string ownName = myName; std::string dirName;
            if (FsReadUser(token, uid, dirName) && !dirName.empty()) ownName = dirName;
            std::string fields = FsBuildMessageFields(uid, target, ownName, targetName,
                "friend-request", "Friend request", ownName + " sent you a friend request.", uid,
                "\"status\":" + FsStrField("pending") + ",\"targetSection\":" + FsStrField("messages") +
                ",\"targetSubSection\":" + FsStrField("requests"));
            if (FsCreateMessage(token, fields, status)) resultText = "Friend request sent.";
            else errorText = status == 403 ? "That player is not accepting friend requests right now."
                : OpErrorText(status, "Friend requests are blocked. Publish website/firestore.rules in Firebase.");
        }
    }
    else if (op == AccountOp::AcceptRequest || op == AccountOp::DeclineRequest)
    {
        std::string requestId = trim(arg1);
        JsonValue reqFields;
        if (requestId.empty() || !FsGetFields(token, "messages/" + requestId, reqFields, lastStatus))
            errorText = "That request was not found.";
        else if (FsString(reqFields, "kind") != "friend-request" || FsString(reqFields, "toUid") != uid)
            errorText = "You cannot edit this request.";
        else if (!FsString(reqFields, "status").empty() && FsString(reqFields, "status") != "pending")
            errorText = "That request is no longer pending.";
        else
        {
            bool accept = (op == AccountOp::AcceptRequest);
            std::string fromUid = FsString(reqFields, "fromUid");
            std::string fromName = FsString(reqFields, "fromName");
            std::string targetFromName; std::string dirName;
            if (FsReadUser(token, fromUid, targetFromName) && !targetFromName.empty()) fromName = targetFromName;
            std::string ownName = myName;
            if (FsReadUser(token, uid, dirName) && !dirName.empty()) ownName = dirName;
            std::string now = IsoNow();
            std::vector<std::string> readBy = FsStringArray(reqFields, "readBy");
            readBy = WithAdded(readBy, uid);
            std::string patch = "\"status\":" + FsStrField(accept ? "accepted" : "declined") +
                ",\"readBy\":" + FsStrArrayField(readBy) +
                ",\"updatedAt\":{\"timestampValue\":\"" + now + "\"}";
            if (!FsPatchFields(token, "messages/" + requestId,
                "updateMask.fieldPaths=status&updateMask.fieldPaths=readBy&updateMask.fieldPaths=updatedAt", patch, status))
            {
                errorText = OpErrorText(status, "Could not answer the request. Publish website/firestore.rules in Firebase.");
            }
            else
            {
                std::string extra = "\"requestId\":" + FsStrField(requestId) +
                    ",\"targetId\":" + FsStrField(uid) +
                    ",\"targetSection\":" + FsStrField("messages") +
                    ",\"targetSubSection\":" + FsStrField("requests");
                std::string noteBody = accept ? (ownName + " accepted your friend request.")
                    : (ownName + " declined your friend request.");
                std::string fields = FsBuildMessageFields(uid, fromUid, ownName, fromName,
                    accept ? "friend-accepted" : "friend-declined",
                    accept ? "Friend request accepted" : "Friend request declined", noteBody, uid, extra);
                int noteStatus = 0;
                FsCreateMessage(token, fields, noteStatus);
                if (accept)
                {
                    if (!PatchOwnLists(token, uid, { fromUid }, {}, {}, { fromUid }, status))
                        errorText = OpErrorText(status, "Could not add the friend.");
                    else
                        resultText = "Friend request accepted.";
                }
                else
                {
                    resultText = "Friend request declined.";
                }
            }
        }
    }
    else if (op == AccountOp::Block)
    {
        std::string target = trim(arg1);
        std::string targetName;
        if (target.empty() || target == uid) errorText = "Enter a valid player ID.";
        else if (!PatchOwnLists(token, uid, {}, { target }, { target }, {}, status))
            errorText = OpErrorText(status, "Could not block that player.");
        else
        {
            if (FsReadUser(token, target, targetName))
            {
                std::string ownName = myName; std::string dirName;
                if (FsReadUser(token, uid, dirName) && !dirName.empty()) ownName = dirName;
                std::string extra = "\"targetId\":" + FsStrField(uid) +
                    ",\"targetSection\":" + FsStrField("messages") +
                    ",\"targetSubSection\":" + FsStrField("blocked");
                std::string fields = FsBuildMessageFields(uid, target, ownName, targetName,
                    "friend-blocked", "Blocked", ownName + " blocked you.", uid, extra);
                int noteStatus = 0;
                FsCreateMessage(token, fields, noteStatus);
            }
            resultText = "Player blocked.";
        }
    }
    else if (op == AccountOp::Unblock)
    {
        std::string target = trim(arg1);
        if (target.empty()) errorText = "Player not found.";
        else if (!PatchOwnLists(token, uid, {}, {}, {}, { target }, status))
            errorText = OpErrorText(status, "Could not unblock that player.");
        else resultText = "Player unblocked.";
    }
    else if (op == AccountOp::RemoveFriend)
    {
        std::string target = trim(arg1);
        std::string targetName;
        if (target.empty()) errorText = "Player not found.";
        else
        {
            if (FsReadUser(token, target, targetName))
            {
                std::string ownName = myName; std::string dirName;
                if (FsReadUser(token, uid, dirName) && !dirName.empty()) ownName = dirName;
                std::string extra = "\"targetId\":" + FsStrField(uid) +
                    ",\"targetSection\":" + FsStrField("messages") +
                    ",\"targetSubSection\":" + FsStrField("friends");
                std::string fields = FsBuildMessageFields(uid, target, ownName, targetName,
                    "friend-removed", "Friend removed", ownName + " removed you from their friends list.", uid, extra);
                int noteStatus = 0;
                FsCreateMessage(token, fields, noteStatus);
            }
            if (!PatchOwnLists(token, uid, {}, { target }, {}, {}, status))
                errorText = OpErrorText(status, "Could not remove that friend.");
            else resultText = "Friend removed.";
        }
    }
    else if (op == AccountOp::MarkRead)
    {
        std::string messageId = trim(arg1);
        JsonValue msgFields;
        if (messageId.empty() || !FsGetFields(token, "messages/" + messageId, msgFields, lastStatus))
            errorText = "Message not found.";
        else if (FsString(msgFields, "toUid") != uid)
            errorText = "You cannot change that message.";
        else
        {
            std::vector<std::string> readBy = FsStringArray(msgFields, "readBy");
            readBy = WithAdded(readBy, uid);
            std::string patch = "\"readBy\":" + FsStrArrayField(readBy) +
                ",\"readAt\":{\"timestampValue\":\"" + IsoNow() + "\"}" +
                ",\"updatedAt\":{\"timestampValue\":\"" + IsoNow() + "\"}";
            if (!FsPatchFields(token, "messages/" + messageId,
                "updateMask.fieldPaths=readBy&updateMask.fieldPaths=readAt&updateMask.fieldPaths=updatedAt", patch, status))
                errorText = OpErrorText(status, "Could not mark the message as read.");
            else resultText = "Marked as read.";
        }
    }

    std::string syncError;
    SyncData(account, syncError);
    if (!errorText.empty()) SetStatus(account, errorText);
    else if (!resultText.empty()) SetStatus(account, resultText);
}

void AccountRunOp(Account& account, AccountOp op, const std::string& arg1, const std::string& arg2)
{
    RunWork(account, [&account, op, arg1, arg2]() { DoOp(account, op, arg1, arg2); });
}

static void DoRefreshLobbies(Account& account)
{
    std::string error;
    if (!RefreshIdToken(account, error))
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        account.lobbyStatus = error;
        return;
    }
    std::string token = account.idToken;
    HttpResponse answer = HttpRequest(L"GET", FIRESTORE_HOST, FsDocPathW("multiplayerLobbies?pageSize=50"), "",
        Utf8ToWide(token), L"application/json");
    if (!answer.ok || answer.status != 200)
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        if (!answer.ok)
            account.lobbyStatus = answer.error;
        else if (answer.status == 403 || answer.status == 401)
            account.lobbyStatus = "Open worlds are blocked. Publish website/firestore.rules in Firebase.";
        else
            account.lobbyStatus = "Could not load open worlds (code " + std::to_string(answer.status) + ").";
        account.lobbies.clear();
        return;
    }
    JsonValue root;
    std::vector<AccountLobby> lobbies;
    if (ParseJson(answer.body, root))
    {
        const JsonValue* docs = root.Find("documents");
        if (docs && docs->type == JsonValue::Type::Array)
        {
            for (const JsonValue& doc : docs->items)
            {
                const JsonValue* fields = doc.Find("fields");
                if (!fields) continue;
                AccountLobby lobby;
                lobby.ownerUid = FsString(*fields, "ownerUid");
                lobby.ownerName = FsString(*fields, "ownerName");
                lobby.worldName = FsString(*fields, "worldName");
                lobby.ip = FsString(*fields, "ip");
                const JsonValue* port = fields->Find("port");
                if (port) lobby.port = std::atoi(port->GetString("integerValue").c_str());
                const JsonValue* whitelist = fields->Find("whitelistOnly");
                if (whitelist) lobby.whitelistOnly = whitelist->GetBool("booleanValue", false);
                const JsonValue* players = fields->Find("players");
                if (players) lobby.players = std::atoi(players->GetString("integerValue").c_str());
                const JsonValue* updated = fields->Find("updatedAt");
                if (updated) lobby.updatedIso = updated->GetString("timestampValue");
                if (!lobby.ownerUid.empty() && !lobby.ip.empty() && lobby.port > 0)
                    lobbies.push_back(lobby);
            }
        }
    }
    std::lock_guard<std::mutex> lock(account.mutex);
    account.lobbies = std::move(lobbies);
    account.lobbyStatus.clear();
}

void AccountRefreshLobbies(Account& account)
{
    RunWork(account, [&account]() { DoRefreshLobbies(account); });
}

static void DoPublishLobby(Account& account, AccountLobby lobby, bool removeOnly)
{
    std::string error;
    if (!RefreshIdToken(account, error))
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        account.lobbyStatus = error;
        return;
    }
    std::string token = account.idToken;
    std::string uid;
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        uid = account.uid;
    }
    if (uid.empty())
        return;

    if (removeOnly)
    {
        HttpResponse answer = HttpRequest(L"DELETE", FIRESTORE_HOST, FsDocPathW("multiplayerLobbies/" + uid), "",
            Utf8ToWide(token), L"application/json");
        (void)answer;
        return;
    }

    std::string ip;
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        ip = account.publicIp;
    }
    if (ip.empty())
    {
        HttpResponse ipAnswer = HttpRequest(L"GET", L"api.ipify.org", L"/", "", L"", L"text/plain");
        if (ipAnswer.ok && ipAnswer.status == 200)
        {
            ip = ipAnswer.body;
            while (!ip.empty() && (ip.back() == '\n' || ip.back() == '\r' || ip.back() == ' ')) ip.pop_back();
        }
        if (ip.empty())
        {
            std::lock_guard<std::mutex> lock(account.mutex);
            account.lobbyStatus = "Could not find your public IP address for the open-world list. Players can still join with your IP.";
        }
        else
        {
            std::lock_guard<std::mutex> lock(account.mutex);
            account.publicIp = ip;
        }
    }

    std::string fields;
    fields += "\"ownerUid\":" + FsStrField(uid);
    fields += ",\"ownerName\":" + FsStrField(lobby.ownerName);
    fields += ",\"worldName\":" + FsStrField(lobby.worldName);
    fields += ",\"ip\":" + FsStrField(ip);
    fields += ",\"port\":{\"integerValue\":\"" + std::to_string(lobby.port) + "\"}";
    fields += ",\"whitelistOnly\":{\"booleanValue\":" + std::string(lobby.whitelistOnly ? "true" : "false") + "}";
    fields += ",\"players\":{\"integerValue\":\"" + std::to_string(lobby.players) + "\"}";
    fields += ",\"updatedAt\":{\"timestampValue\":\"" + IsoNow() + "\"}";
    int status = 0;
    if (!FsPatchFields(token, "multiplayerLobbies/" + uid,
        "updateMask.fieldPaths=ownerUid&updateMask.fieldPaths=ownerName&updateMask.fieldPaths=worldName&updateMask.fieldPaths=ip&updateMask.fieldPaths=port&updateMask.fieldPaths=whitelistOnly&updateMask.fieldPaths=players&updateMask.fieldPaths=updatedAt",
        fields, status))
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        account.lobbyStatus = (status == 403 || status == 401)
            ? "Publishing open worlds is blocked. Publish website/firestore.rules in Firebase."
            : "Could not publish the open world (code " + std::to_string(status) + ").";
    }
    else
    {
        std::lock_guard<std::mutex> lock(account.mutex);
        account.lobbyStatus.clear();
    }
}

void AccountPublishLobby(Account& account, const AccountLobby& lobby)
{
    RunWork(account, [&account, lobby]() { DoPublishLobby(account, lobby, false); });
}

void AccountDeleteLobby(Account& account)
{
    AccountLobby empty;
    RunWork(account, [&account, empty]() { DoPublishLobby(account, empty, true); });
}
