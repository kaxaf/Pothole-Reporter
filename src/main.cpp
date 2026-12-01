// Pothole Reporter - GCC/MinGW Windows local desktop-style application.
// Backend: C++17 + WinSock. Frontend: HTML/CSS/JavaScript.
// Build: g++ -std=c++17 -O2 src/main.cpp -o PotholeReporter.exe -lws2_32 -lshell32 -lbcrypt
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cctype>
#include <bcrypt.h>
#include <iomanip>
#include <unordered_map>

#pragma comment(lib, "ws2_32.lib")
namespace fs = std::filesystem;
static const int PORT = 8081;
static const std::string DATA_FILE = "data/reports.json", USERS_FILE = "data/users.txt";

std::string readFile(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return "";
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

bool writeFileAtomic(const fs::path &p, const std::string &d) {
    try {
        fs::create_directories(p.parent_path());
        fs::path t = p;
        t += ".tmp";
        {
            std::ofstream o(t, std::ios::binary | std::ios::trunc);
            if (!o)
                return false;
            o.write(d.data(), (std::streamsize)d.size());
            o.flush();
            if (!o.good())
                return false;
        }
        std::error_code e;
        fs::rename(t, p, e);
        if (e) {
            fs::remove(p, e);
            e.clear();
            fs::rename(t, p, e);
        }
        return !e;
    } catch (...) {
        return false;
    }
}

std::string mimeType(const std::string &p) {
    auto d = p.find_last_of('.');
    std::string e = d == std::string::npos ? "" : p.substr(d);
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return (char)tolower(c); });
    if (e == ".html")
        return "text/html; charset=utf-8";
    if (e == ".css")
        return "text/css; charset=utf-8";
    if (e == ".js")
        return "application/javascript; charset=utf-8";
    if (e == ".json")
        return "application/json; charset=utf-8";
    if (e == ".png")
        return "image/png";
    if (e == ".jpg" || e == ".jpeg")
        return "image/jpeg";
    if (e == ".svg")
        return "image/svg+xml";
    return "application/octet-stream";
}

void sendResponse(SOCKET s, int code, const std::string &status, const std::string &type, const std::string &body) {
    std::ostringstream h;
    h << "HTTP/1.1 " << code << " " << status
      << "\r\nContent-Type: " << type
      << "\r\nContent-Length: " << body.size()
      << "\r\nAccess-Control-Allow-Origin: *"
      << "\r\nAccess-Control-Allow-Headers: Content-Type, Authorization"
      << "\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS"
      << "\r\nConnection: close\r\n\r\n";
    std::string p = h.str() + body;
    size_t n = 0;
    while (n < p.size()) {
        int x = send(s, p.data() + n, (int)std::min<size_t>(p.size() - n, 1u << 20), 0);
        if (x <= 0)
            break;
        n += (size_t)x;
    }
}

std::string lower(std::string x) {
    std::transform(x.begin(), x.end(), x.begin(), [](unsigned char c) { return (char)tolower(c); });
    return x;
}

std::string getHeader(const std::string &h, const std::string &k) {
    std::string a = lower(h), b = lower(k);
    size_t p = a.find(b + ":");
    if (p == std::string::npos)
        return "";
    p += b.size() + 1;
    while (p < h.size() && (h[p] == ' ' || h[p] == '\t'))
        p++;
    size_t e = h.find("\r\n", p);
    return h.substr(p, e == std::string::npos ? std::string::npos : e - p);
}

std::string jsonField(const std::string &j, const std::string &key) {
    std::string k = "\"" + key + "\"";
    size_t p = j.find(k);
    if (p == std::string::npos)
        return "";
    p = j.find(':', p + k.size());
    if (p == std::string::npos)
        return "";
    p = j.find_first_not_of(" \t\r\n", p + 1);
    if (p == std::string::npos || j[p] != '\"')
        return "";
    ++p;
    std::string o;
    bool esc = false;
    for (; p < j.size(); p++) {
        char c = j[p];
        if (esc) {
            if (c == 'n')
                o += '\n';
            else if (c == 'r')
                o += '\r';
            else if (c == 't')
                o += '\t';
            else
                o += c;
            esc = false;
        } else if (c == '\\')
            esc = true;
        else if (c == '\"')
            return o;
        else
            o += c;
    }
    return "";
}

std::string jsonEscape(const std::string &x) {
    std::string o;
    for (unsigned char c : x) {
        if (c == '"')
            o += "\\\"";
        else if (c == '\\')
            o += "\\\\";
        else if (c == '\n')
            o += "\\n";
        else if (c == '\r')
            o += "\\r";
        else if (c >= 32)
            o += (char)c;
    }
    return o;
}

void setJsonStringField(std::string &j, const std::string &key, const std::string &value) {
    std::string k = "\"" + key + "\"";
    size_t p = j.find(k);
    if (p != std::string::npos) {
        p = j.find(':', p + k.size());
        if (p == std::string::npos)
            return;
        p = j.find_first_not_of(" \t", p + 1);
        if (p == std::string::npos || j[p] != '"')
            return;
        size_t e = p + 1;
        bool esc = false;
        for (; e < j.size(); e++) {
            if (esc)
                esc = false;
            else if (j[e] == '\\')
                esc = true;
            else if (j[e] == '"')
                break;
        }
        if (e < j.size())
            j.replace(p, e - p + 1, "\"" + jsonEscape(value) + "\"");
    } else {
        size_t e = j.find_last_of('}');
        if (e != std::string::npos) {
            bool has = j.find_first_not_of("{ \t\r\n") != std::string::npos && j.find_first_not_of("{ \t\r\n") < e;
            j.insert(e, (has ? "," : "") + std::string("\"") + key + "\":\"" + jsonEscape(value) + "\"");
        }
    }
}

struct User {
    std::string name, email, salt, hash;
};

std::vector<User> loadUsers() {
    std::vector<User> v;
    std::ifstream f(USERS_FILE);
    std::string l;
    while (getline(f, l)) {
        std::istringstream z(l);
        User u;
        if (getline(z, u.name, '\t') && getline(z, u.email, '\t') && getline(z, u.salt, '\t') && getline(z, u.hash))
            v.push_back(u);
    }
    return v;
}

bool saveUsers(const std::vector<User> &v) {
    std::ostringstream o;
    for (auto &u : v)
        o << u.name << '\t' << u.email << '\t' << u.salt << '\t' << u.hash << '\n';
    return writeFileAtomic(USERS_FILE, o.str());
}

std::string toHex(const unsigned char *p, size_t n) {
    std::ostringstream o;
    o << std::hex << std::setfill('0');
    for (size_t i = 0; i < n; i++)
        o << std::setw(2) << (unsigned)p[i];
    return o.str();
}

std::vector<unsigned char> fromHex(const std::string &s) {
    std::vector<unsigned char> v;
    try {
        for (size_t i = 0; i + 1 < s.size(); i += 2)
            v.push_back((unsigned char)std::stoul(s.substr(i, 2), nullptr, 16));
    } catch (...) {
        v.clear();
    }
    return v;
}

bool passwordHash(const std::string &pw, const std::vector<unsigned char> &salt, std::vector<unsigned char> &hash) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (status < 0)
        return false;
    hash.resize(32);
    status = BCryptDeriveKeyPBKDF2(
        algorithm,
        reinterpret_cast<PUCHAR>(const_cast<char *>(pw.data())),
        static_cast<ULONG>(pw.size()),
        const_cast<PUCHAR>(salt.data()),
        static_cast<ULONG>(salt.size()),
        120000,
        hash.data(),
        static_cast<ULONG>(hash.size()),
        0);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) {
        hash.clear();
        return false;
    }
    return true;
}

bool verifyPassword(const User &u, const std::string &pw) {
    auto s = fromHex(u.salt), e = fromHex(u.hash);
    std::vector<unsigned char> a;
    return !s.empty() && !e.empty() && passwordHash(pw, s, a) && a == e;
}

bool ensureAdminAccount() {
    auto users = loadUsers();
    for (const auto &u : users)
        if (u.email == "admin@potholereporter.local")
            return true;
    std::vector<unsigned char> salt(16), hash;
    const std::string initialPassword = "admin123";
    if (BCryptGenRandom(nullptr, salt.data(), static_cast<ULONG>(salt.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0 || !passwordHash(initialPassword, salt, hash))
        return false;
    users.push_back({"Administrator", "admin@potholereporter.local", toHex(salt.data(), salt.size()), toHex(hash.data(), hash.size())});
    return saveUsers(users);
}

struct Session {
    std::string email, role, name;
};
std::unordered_map<std::string, Session> sessions;

std::string newToken() {
    unsigned char b[32];
    if (BCryptGenRandom(nullptr, b, sizeof(b), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        return "";
    return toHex(b, sizeof(b));
}

Session *authenticate(const std::string &headers) {
    std::string a = getHeader(headers, "Authorization");
    if (a.rfind("Bearer ", 0) != 0)
        return nullptr;
    auto i = sessions.find(a.substr(7));
    return i == sessions.end() ? nullptr : &i->second;
}

std::vector<std::string> splitObjects(const std::string &j) {
    std::vector<std::string> v;
    bool in = false, esc = false;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i < j.size(); i++) {
        char c = j[i];
        if (in) {
            if (esc)
                esc = false;
            else if (c == '\\')
                esc = true;
            else if (c == '"')
                in = false;
            continue;
        }
        if (c == '"') {
            in = true;
            continue;
        }
        if (c == '{') {
            if (depth++ == 0)
                start = i;
        } else if (c == '}' && depth > 0 && --depth == 0)
            v.push_back(j.substr(start, i - start + 1));
    }
    return v;
}

std::string arrayOf(const std::vector<std::string> &v) {
    std::string o = "[";
    for (size_t i = 0; i < v.size(); i++) {
        if (i)
            o += ",";
        o += v[i];
    }
    return o + "]";
}

std::string userJson(const Session &s) {
    return "{\"name\":\"" + jsonEscape(s.name) + "\",\"email\":\"" + jsonEscape(s.email) + "\",\"role\":\"" + s.role + "\"}";
}

void handleClient(SOCKET c) {
    std::string raw;
    char buf[8192];
    size_t he = std::string::npos, cl = 0;
    while (true) {
        int n = recv(c, buf, sizeof(buf), 0);
        if (n <= 0)
            break;
        raw.append(buf, n);
        if (he == std::string::npos) {
            he = raw.find("\r\n\r\n");
            if (he != std::string::npos) {
                auto x = getHeader(raw.substr(0, he), "Content-Length");
                if (!x.empty())
                    try {
                        cl = std::stoul(x);
                    } catch (...) {
                    }
            }
        }
        if (he != std::string::npos && raw.size() >= he + 4 + cl)
            break;
        if (raw.size() > 20 * 1024 * 1024)
            break;
    }
    if (he == std::string::npos) {
        sendResponse(c, 400, "Bad Request", "text/plain", "Bad request");
        closesocket(c);
        return;
    }
    std::string headers = raw.substr(0, he), body = raw.substr(he + 4);
    std::istringstream f(headers);
    std::string method, target, version;
    f >> method >> target >> version;
    size_t q = target.find('?');
    if (q != std::string::npos)
        target.resize(q);
    auto reply = [&](int code, const std::string &status, const std::string &b) {
        sendResponse(c, code, status, "application/json; charset=utf-8", b);
    };

    if (method == "OPTIONS")
        sendResponse(c, 204, "No Content", "text/plain", "");

    else if (method == "POST" && target == "/api/signup") {
        std::string name = jsonField(body, "name"), email = lower(jsonField(body, "email")), pw = jsonField(body, "password");
        bool valid = email.find('@') != std::string::npos && email.find('.', email.find('@')) != std::string::npos && email.find_first_of(" \t\r\n") == std::string::npos;
        if (name.empty() || name.find_first_of("\t\r\n") != std::string::npos || !valid || email == "admin@potholereporter.local" || pw.size() < 8)
            reply(400, "Bad Request", "{\"ok\":false,\"error\":\"Enter your name, a valid email and a password of at least 8 characters.\"}");
        else {
            auto us = loadUsers();
            bool exists = false;
            for (auto &u : us)
                if (u.email == email)
                    exists = true;
            if (exists)
                reply(409, "Conflict", "{\"ok\":false,\"error\":\"This email is already registered.\"}");
            else {
                std::vector<unsigned char> s(16), h;
                if (BCryptGenRandom(nullptr, s.data(), (ULONG)s.size(), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0 || !passwordHash(pw, s, h))
                    reply(500, "Server Error", "{\"ok\":false,\"error\":\"Password security operation failed.\"}");
                else {
                    us.push_back({name, email, toHex(s.data(), s.size()), toHex(h.data(), h.size())});
                    bool saved = saveUsers(us);
                    reply(saved ? 201 : 500, saved ? "Created" : "Server Error", saved ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Could not save account.\"}");
                }
            }
        }
    }

    else if (method == "POST" && target == "/api/login") {
        std::string email = lower(jsonField(body, "email")), pw = jsonField(body, "password");
        Session s;
        bool ok = false;
        for (const auto &u : loadUsers())
            if (u.email == email && verifyPassword(u, pw)) {
                s = {u.email, u.email == "admin@potholereporter.local" ? "admin" : "citizen", u.name};
                ok = true;
                break;
            }
        if (!ok)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Invalid email or password.\"}");
        else {
            std::string t = newToken();
            if (t.empty())
                reply(500, "Server Error", "{\"ok\":false,\"error\":\"Could not create secure session.\"}");
            else {
                sessions[t] = s;
                reply(200, "OK", "{\"ok\":true,\"token\":\"" + t + "\",\"user\":" + userJson(s) + "}");
            }
        }
    }

    else if (method == "GET" && target == "/api/reports") {
        Session *s = authenticate(headers);
        if (!s)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Please sign in again.\"}");
        else {
            auto objects = splitObjects(readFile(DATA_FILE));
            std::vector<std::string> out;
            for (auto &o : objects)
                if (s->role == "admin" || lower(jsonField(o, "reporter")) == lower(s->email))
                    out.push_back(o);
            reply(200, "OK", arrayOf(out));
        }
    }

    else if (method == "POST" && target == "/api/reports") {
        Session *s = authenticate(headers);
        if (!s)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Please sign in again.\"}");
        else if (s->role != "citizen")
            reply(403, "Forbidden", "{\"ok\":false,\"error\":\"Only citizens can submit reports.\"}");
        else if (body.empty() || body.front() != '{' || body.back() != '}')
            reply(400, "Bad Request", "{\"ok\":false,\"error\":\"Expected a report object.\"}");
        else {
            std::string id = jsonField(body, "id");
            if (id.empty())
                reply(400, "Bad Request", "{\"ok\":false,\"error\":\"Invalid report.\"}");
            else {
                auto v = splitObjects(readFile(DATA_FILE));
                for (auto &o : v)
                    if (jsonField(o, "id") == id) {
                        id = "";
                        break;
                    }
                if (id.empty())
                    reply(409, "Conflict", "{\"ok\":false,\"error\":\"Report ID already exists.\"}");
                else {
                    std::string report = body;
                    setJsonStringField(report, "reporter", s->email);
                    setJsonStringField(report, "status", "Pending");
                    int score = (jsonField(report, "severity") == "High" ? 3 : jsonField(report, "severity") == "Medium" ? 2 : 1)
                              + (jsonField(report, "traffic") == "High" ? 3 : jsonField(report, "traffic") == "Medium" ? 2 : 1)
                              + (jsonField(report, "important") == "Yes" ? 2 : 0);
                    setJsonStringField(report, "priority", score >= 6 ? "High" : score >= 4 ? "Medium" : "Low");
                    v.push_back(report);
                    bool saved = writeFileAtomic(DATA_FILE, arrayOf(v));
                    reply(saved ? 201 : 500, saved ? "Created" : "Server Error", saved ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Could not save report.\"}");
                }
            }
        }
    }

    else if (method == "POST" && target == "/api/reports/update") {
        Session *s = authenticate(headers);
        if (!s)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Please sign in again.\"}");
        else if (s->role != "admin")
            reply(403, "Forbidden", "{\"ok\":false,\"error\":\"Administrator permission required.\"}");
        else {
            std::string id = jsonField(body, "id"), st = jsonField(body, "status"), pr = jsonField(body, "priority");
            auto v = splitObjects(readFile(DATA_FILE));
            bool found = false;
            for (auto &o : v)
                if (jsonField(o, "id") == id) {
                    auto replace = [&](const std::string &key, const std::string &val) {
                        std::string k = "\"" + key + "\"";
                        size_t p = o.find(k);
                        if (p == std::string::npos)
                            return;
                        p = o.find(':', p) + 1;
                        size_t a = o.find_first_not_of(" \t", p), b = o.find('"', a + 1);
                        if (a != std::string::npos && o[a] == '"' && b != std::string::npos)
                            o.replace(a, b - a + 1, "\"" + jsonEscape(val) + "\"");
                    };
                    if (st == "Pending" || st == "In Progress" || st == "Resolved")
                        replace("status", st);
                    if (pr == "Low" || pr == "Medium" || pr == "High")
                        replace("priority", pr);
                    found = true;
                    break;
                }
            bool saved = found && writeFileAtomic(DATA_FILE, arrayOf(v));
            reply(saved ? 200 : (found ? 500 : 404),
                  saved ? "OK" : (found ? "Server Error" : "Not Found"),
                  saved ? "{\"ok\":true}" : (found ? "{\"ok\":false,\"error\":\"Could not save report update.\"}" : "{\"ok\":false,\"error\":\"Report not found.\"}"));
        }
    }

    else if (method == "POST" && target == "/api/reports/delete") {
        Session *s = authenticate(headers);
        if (!s)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Please sign in again.\"}");
        else if (s->role != "admin")
            reply(403, "Forbidden", "{\"ok\":false,\"error\":\"Administrator permission required.\"}");
        else {
            std::string id = jsonField(body, "id");
            if (id.empty())
                reply(400, "Bad Request", "{\"ok\":false,\"error\":\"Report ID is required.\"}");
            else {
                auto v = splitObjects(readFile(DATA_FILE));
                size_t before = v.size();
                v.erase(std::remove_if(v.begin(), v.end(), [&](const std::string &o) { return jsonField(o, "id") == id; }), v.end());
                if (v.size() == before)
                    reply(404, "Not Found", "{\"ok\":false,\"error\":\"Report not found.\"}");
                else if (writeFileAtomic(DATA_FILE, arrayOf(v)))
                    reply(200, "OK", "{\"ok\":true}");
                else
                    reply(500, "Server Error", "{\"ok\":false,\"error\":\"Could not delete report.\"}");
            }
        }
    }

    else if (method == "POST" && target == "/api/settings/profile") {
        Session *s = authenticate(headers);
        if (!s)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Please sign in again.\"}");
        else if (s->role != "citizen")
            reply(403, "Forbidden", "{\"ok\":false,\"error\":\"Admin profile is fixed in this demo.\"}");
        else {
            std::string name = jsonField(body, "name"), email = lower(jsonField(body, "email")), pw = jsonField(body, "password");
            auto us = loadUsers();
            bool ok = false, duplicate = false;
            for (auto &u : us)
                if (u.email == s->email && verifyPassword(u, pw)) {
                    ok = true;
                    for (auto &x : us)
                        if (x.email == email && x.email != s->email)
                            duplicate = true;
                    if (ok && !duplicate) {
                        u.name = name;
                        u.email = email;
                        break;
                    }
                }
            if (name.empty() || email.find('@') == std::string::npos || !ok || duplicate)
                reply(400, "Bad Request", "{\"ok\":false,\"error\":\"Check your name, email, and current password. Email may already be registered.\"}");
            else if (saveUsers(us)) {
                std::string old = s->email;
                s->email = email;
                s->name = name;
                auto v = splitObjects(readFile(DATA_FILE));
                for (auto &o : v) {
                    if (lower(jsonField(o, "reporter")) == lower(old)) {
                        size_t p = o.find("\"reporter\"");
                        if (p != std::string::npos) {
                            p = o.find(':', p) + 1;
                            size_t a = o.find_first_not_of(" \t", p), b = o.find('"', a + 1);
                            if (a != std::string::npos && b != std::string::npos)
                                o.replace(a, b - a + 1, "\"" + jsonEscape(email) + "\"");
                        }
                    }
                }
                writeFileAtomic(DATA_FILE, arrayOf(v));
                reply(200, "OK", "{\"ok\":true,\"user\":" + userJson(*s) + "}");
            } else
                reply(500, "Server Error", "{\"ok\":false,\"error\":\"Could not update profile.\"}");
        }
    }

    else if (method == "POST" && target == "/api/settings/password") {
        Session *s = authenticate(headers);
        if (!s)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Please sign in again.\"}");
        else {
            std::string old = jsonField(body, "currentPassword"), nw = jsonField(body, "newPassword");
            auto us = loadUsers();
            bool changed = false;
            if (nw.size() >= 8) {
                for (auto &u : us)
                    if (u.email == s->email && verifyPassword(u, old)) {
                        std::vector<unsigned char> salt(16), hash;
                        if (BCryptGenRandom(nullptr, salt.data(), static_cast<ULONG>(salt.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 && passwordHash(nw, salt, hash)) {
                            u.salt = toHex(salt.data(), salt.size());
                            u.hash = toHex(hash.data(), hash.size());
                            changed = true;
                        }
                        break;
                    }
            }
            bool saved = changed && saveUsers(us);
            reply(saved ? 200 : 400, saved ? "OK" : "Bad Request", saved ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Current password is incorrect or new password is shorter than 8 characters.\"}");
        }
    }

    else if (method == "POST" && target == "/api/settings/delete-account") {
        Session *s = authenticate(headers);
        if (!s)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Please sign in again.\"}");
        else if (s->role != "citizen")
            reply(403, "Forbidden", "{\"ok\":false,\"error\":\"Administrator account cannot be deleted here.\"}");
        else {
            std::string pw = jsonField(body, "password");
            auto us = loadUsers();
            bool valid = false;
            for (auto &u : us)
                if (u.email == s->email && verifyPassword(u, pw))
                    valid = true;
            if (!valid)
                reply(400, "Bad Request", "{\"ok\":false,\"error\":\"Current password is incorrect.\"}");
            else {
                us.erase(std::remove_if(us.begin(), us.end(), [&](const User &u) { return u.email == s->email; }), us.end());
                auto v = splitObjects(readFile(DATA_FILE));
                std::vector<std::string> kept;
                for (auto &o : v)
                    if (lower(jsonField(o, "reporter")) != lower(s->email))
                        kept.push_back(o);
                if (saveUsers(us) && writeFileAtomic(DATA_FILE, arrayOf(kept))) {
                    std::string token = getHeader(headers, "Authorization").substr(7);
                    sessions.erase(token);
                    reply(200, "OK", "{\"ok\":true}");
                } else
                    reply(500, "Server Error", "{\"ok\":false,\"error\":\"Could not complete account deletion.\"}");
            }
        }
    }

    else if (method == "POST" && target == "/api/logout") {
        std::string auth = getHeader(headers, "Authorization");
        Session *s = authenticate(headers);
        if (!s)
            reply(401, "Unauthorized", "{\"ok\":false,\"error\":\"Session already ended.\"}");
        else {
            sessions.erase(auth.substr(7));
            reply(200, "OK", "{\"ok\":true}");
        }
    }

    else if (method == "GET") {
        std::string rel = target == "/" ? "/ui/index.html" : target;
        if (rel.find("..") != std::string::npos || rel.find('\\') != std::string::npos)
            sendResponse(c, 403, "Forbidden", "text/plain", "Forbidden");
        else {
            fs::path file = fs::path(".") / rel.substr(1);
            std::string content = readFile(file);
            if (content.empty() && !fs::exists(file))
                sendResponse(c, 404, "Not Found", "text/plain", "Not found");
            else
                sendResponse(c, 200, "OK", mimeType(file.string()), content);
        }
    }

    else
        reply(404, "Not Found", "{\"ok\":false,\"error\":\"Not found.\"}");

    closesocket(c);
}

int main() {
    if (!fs::exists("ui/index.html")) {
        std::cerr << "Project files not found. Open terminal in the Pothole Reporter folder.\n";
        system("pause");
        return 1;
    }
    if (!ensureAdminAccount()) {
        std::cerr << "Could not initialize the administrator account.\\n";
        system("pause");
        return 1;
    }
    WSADATA w{};
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0)
        return 1;
    SOCKET server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server == INVALID_SOCKET) {
        WSACleanup();
        return 1;
    }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int reuse = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
    if (bind(server, (sockaddr *)&a, sizeof(a)) == SOCKET_ERROR || listen(server, SOMAXCONN) == SOCKET_ERROR) {
        std::cerr << "Could not start server on port " << PORT << ".\n";
        closesocket(server);
        WSACleanup();
        system("pause");
        return 1;
    }
    std::cout << "Pothole Reporter running at http://127.0.0.1:8081\nKeep this window open. Ctrl+C to stop.\n";
    ShellExecuteA(nullptr, "open", "msedge.exe", "--app=http://127.0.0.1:8081", nullptr, SW_SHOWNORMAL);
    while (true) {
        SOCKET client = accept(server, nullptr, nullptr);
        if (client != INVALID_SOCKET)
            handleClient(client);
    }
    closesocket(server);
    WSACleanup();
    return 0;
}