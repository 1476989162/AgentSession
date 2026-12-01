#include "http.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>

#include "json.h"
#include "util.h"

namespace sb {
namespace {

// Winsock 初始化（进程内一次）
struct WinsockInit {
    bool ok = false;
    WinsockInit() {
        WSADATA wsa;
        ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~WinsockInit() {
        if (ok) WSACleanup();
    }
};

WinsockInit& winsock() {
    static WinsockInit inst;
    return inst;
}

const char* statusText(int code) {
    switch (code) {
        case 200: return "OK";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 500: return "Internal Server Error";
        case 503: return "Service Unavailable";
        default: return "OK";
    }
}

// 读取完整 HTTP 请求（支持 Content-Length）
bool readRequest(SOCKET sock, HttpRequest& req, std::string& err) {
    std::string buf;
    buf.reserve(8192);
    char tmp[8192];
    size_t headerEnd = std::string::npos;

    while (true) {
        int n = recv(sock, tmp, sizeof(tmp), 0);
        if (n <= 0) {
            err = "连接关闭";
            return false;
        }
        buf.append(tmp, n);
        headerEnd = buf.find("\r\n\r\n");
        if (headerEnd != std::string::npos) break;
        if (buf.size() > 256 * 1024) {
            err = "请求头过大";
            return false;
        }
    }

    std::string head = buf.substr(0, headerEnd);
    std::string rest = buf.substr(headerEnd + 4);

    // 解析请求行
    size_t lineEnd = head.find("\r\n");
    std::string requestLine = (lineEnd == std::string::npos) ? head : head.substr(0, lineEnd);
    {
        size_t s1 = requestLine.find(' ');
        if (s1 == std::string::npos) {
            err = "请求行格式错误";
            return false;
        }
        size_t s2 = requestLine.find(' ', s1 + 1);
        req.method = requestLine.substr(0, s1);
        std::string target = requestLine.substr(s1 + 1, (s2 == std::string::npos ? requestLine.size() : s2) - s1 - 1);
        size_t q = target.find('?');
        if (q == std::string::npos) {
            req.path = urlDecode(target);
        } else {
            req.path = urlDecode(target.substr(0, q));
            req.rawQuery = target.substr(q + 1);
            for (const auto& kv : split(req.rawQuery, '&')) {
                if (kv.empty()) continue;
                size_t eq = kv.find('=');
                if (eq == std::string::npos) {
                    req.query.emplace_back(urlDecode(kv), std::string());
                } else {
                    req.query.emplace_back(urlDecode(kv.substr(0, eq)), urlDecode(kv.substr(eq + 1)));
                }
            }
        }
    }

    // 解析头部
    size_t pos = (lineEnd == std::string::npos) ? head.size() : lineEnd + 2;
    size_t contentLength = 0;
    while (pos < head.size()) {
        size_t e = head.find("\r\n", pos);
        std::string line = head.substr(pos, (e == std::string::npos ? head.size() : e) - pos);
        pos = (e == std::string::npos) ? head.size() : e + 2;
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string k = trim(line.substr(0, colon));
        std::string v = trim(line.substr(colon + 1));
        std::string kl = toLowerAscii(k);
        if (kl == "content-length") contentLength = static_cast<size_t>(std::atoll(v.c_str()));
        req.headers.emplace_back(k, v);
    }

    // 读取 body
    req.body = rest;
    while (req.body.size() < contentLength) {
        int n = recv(sock, tmp, static_cast<int>(std::min(sizeof(tmp), contentLength - req.body.size())), 0);
        if (n <= 0) break;
        req.body.append(tmp, n);
    }
    if (req.body.size() > contentLength) req.body.resize(contentLength);
    return true;
}

void sendAll(SOCKET sock, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        int n = send(sock, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (n <= 0) return;
        sent += static_cast<size_t>(n);
    }
}

}  // namespace

std::string urlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '+') {
            out.push_back(' ');
        } else if (c == '%' && i + 2 < s.size()) {
            auto hex = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                return -1;
            };
            int h1 = hex(s[i + 1]);
            int h2 = hex(s[i + 2]);
            if (h1 >= 0 && h2 >= 0) {
                out.push_back(static_cast<char>(h1 * 16 + h2));
                i += 2;
            } else {
                out.push_back(c);
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
            c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

std::string HttpRequest::getQuery(const std::string& key, const std::string& def) const {
    for (const auto& kv : query) {
        if (kv.first == key) return kv.second;
    }
    return def;
}

int HttpRequest::getQueryInt(const std::string& key, int def) const {
    std::string v = getQuery(key);
    if (v.empty()) return def;
    return std::atoi(v.c_str());
}

HttpResponse HttpResponse::json(const std::string& body, int status) {
    HttpResponse r;
    r.status = status;
    r.contentType = "application/json; charset=utf-8";
    r.body = body;
    return r;
}

HttpResponse HttpResponse::text(const std::string& body, const std::string& ct, int status) {
    HttpResponse r;
    r.status = status;
    r.contentType = ct;
    r.body = body;
    return r;
}

HttpServer::~HttpServer() { stop(); }

bool HttpServer::listen(const std::string& host, int port, std::string* err) {
    if (!winsock().ok) {
        if (err) *err = "Winsock 初始化失败";
        return false;
    }

    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        if (err) *err = "创建 socket 失败";
        return false;
    }

    int reuse = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    if (host.empty() || host == "0.0.0.0") {
        addr.sin_addr.s_addr = INADDR_ANY;
    } else {
        inet_pton(AF_INET, host.c_str(), &addr.sin_addr);
    }

    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        if (err) *err = "端口绑定失败（可能已被占用）: " + std::to_string(port);
        closesocket(s);
        return false;
    }
    if (::listen(s, SOMAXCONN) == SOCKET_ERROR) {
        if (err) *err = "listen 失败";
        closesocket(s);
        return false;
    }

    listenSock_ = static_cast<uintptr_t>(s);
    running_ = true;
    return true;
}

void HttpServer::run(HttpHandler handler) {
    if (listenSock_ == ~0ull) return;
    SOCKET ls = static_cast<SOCKET>(listenSock_);

    while (running_) {
        sockaddr_in cli;
        int cliLen = sizeof(cli);
        SOCKET cs = accept(ls, reinterpret_cast<sockaddr*>(&cli), &cliLen);
        if (cs == INVALID_SOCKET) {
            if (!running_) break;
            continue;
        }

        std::thread([cs, handler]() {
            // 设置接收/发送超时，避免慢连接长期占用
            DWORD tv = 15000;
            setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
            setsockopt(cs, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));

            // 禁用 Nagle：小响应立即发出，减少浏览器侧等待与超时概率
            BOOL nodelay = TRUE;
            setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay),
                       sizeof(nodelay));

            HttpRequest req;
            std::string err;
            if (!readRequest(cs, req, err)) {
                closesocket(cs);
                return;
            }

            HttpResponse resp;
            try {
                resp = handler(req);
            } catch (const std::exception& e) {
                resp = HttpResponse::json(std::string("{\"error\":\"") + jsonEscape(e.what()) + "\"}", 500);
            } catch (...) {
                resp = HttpResponse::json("{\"error\":\"internal error\"}", 500);
            }

            std::string out;
            out.reserve(resp.body.size() + 256);
            out += "HTTP/1.1 " + std::to_string(resp.status) + " " + statusText(resp.status) + "\r\n";
            out += "Content-Type: " + resp.contentType + "\r\n";
            out += "Content-Length: " + std::to_string(resp.body.size()) + "\r\n";
            out += "Connection: close\r\n";
            out += "Cache-Control: no-store\r\n";
            for (const auto& h : resp.extraHeaders) {
                out += h.first + ": " + h.second + "\r\n";
            }
            out += "\r\n";
            out += resp.body;
            sendAll(cs, out);

            // 优雅关闭：先半关闭发送方向，再把客户端可能残留的数据读干净，
            // 最后才 close。否则内核会在还有未读数据时发 RST，
            // 浏览器会报 "Failed to fetch"（大响应时偶发）。
            shutdown(cs, SD_SEND);
            char drain[4096];
            DWORD drainTimeout = 1500;
            setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&drainTimeout),
                       sizeof(drainTimeout));
            int guard = 0;
            while (guard++ < 64) {
                int n = recv(cs, drain, sizeof(drain), 0);
                if (n <= 0) break;
            }
            closesocket(cs);
        }).detach();
    }
}

void HttpServer::stop() {
    running_ = false;
    if (listenSock_ != ~0ull) {
        closesocket(static_cast<SOCKET>(listenSock_));
        listenSock_ = ~0ull;
    }
}

}  // namespace sb
