// http.h - 极简 HTTP/1.1 服务器（WinSock2，零第三方依赖）
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace sb {

struct HttpRequest {
    std::string method;
    std::string path;                                    // 不含查询串
    std::string rawQuery;                                // 原始查询串
    std::vector<std::pair<std::string, std::string>> headers;
    std::vector<std::pair<std::string, std::string>> query;  // 解析后的查询参数
    std::string body;

    std::string getQuery(const std::string& key, const std::string& def = std::string()) const;
    int getQueryInt(const std::string& key, int def) const;
};

struct HttpResponse {
    int status = 200;
    std::string contentType = "application/json; charset=utf-8";
    std::string body;
    std::vector<std::pair<std::string, std::string>> extraHeaders;

    static HttpResponse json(const std::string& body, int status = 200);
    static HttpResponse text(const std::string& body, const std::string& ct = "text/plain; charset=utf-8",
                             int status = 200);
};

using HttpHandler = std::function<HttpResponse(const HttpRequest&)>;

class HttpServer {
public:
    HttpServer() = default;
    ~HttpServer();

    // 绑定并开始监听；失败返回 false 并填 err
    bool listen(const std::string& host, int port, std::string* err);
    // 阻塞运行事件循环（多线程处理连接）
    void run(HttpHandler handler);
    void stop();

private:
    uintptr_t listenSock_ = ~0ull;
    bool running_ = false;
};

// URL 解码（%XX 与 '+'）
std::string urlDecode(const std::string& s);
// URL 编码
std::string urlEncode(const std::string& s);

}  // namespace sb
