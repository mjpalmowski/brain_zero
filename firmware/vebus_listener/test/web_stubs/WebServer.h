// The dispatch rules of Arduino-ESP32 2.0.17's WebServer: first route with the same path and method
// wins; a route's upload handler sees the body before its main handler runs; Authorization is always
// collected, other headers only when asked for.
#pragma once
#include "host.h"

enum HTTPMethod { HTTP_ANY, HTTP_GET, HTTP_HEAD, HTTP_POST, HTTP_PUT, HTTP_PATCH, HTTP_DELETE, HTTP_OPTIONS };
enum HTTPUploadStatus { UPLOAD_FILE_START, UPLOAD_FILE_WRITE, UPLOAD_FILE_END, UPLOAD_FILE_ABORTED };
#define CONTENT_LENGTH_UNKNOWN ((size_t)-1)

struct HTTPUpload {
    HTTPUploadStatus status = UPLOAD_FILE_START;
    String filename, name, type;
    size_t totalSize = 0, currentSize = 0;
    uint8_t buf[1436] = {};
};

class WiFiClient {
  public:
    bool connected() { return true; }
    size_t write(const void *, size_t n) { return n; }
    size_t write(uint8_t) { return 1; }
    void setNoDelay(bool) {}
    void setTimeout(uint32_t) {}
    void flush() {}
    void stop() {}
    IPAddress remoteIP() const { return IPAddress(host::remote_ip); }
    IPAddress localIP() const { return IPAddress(host::local_ip); }
};

class WebServer {
  public:
    typedef std::function<void()> THandlerFunction;
    struct Route {
        std::string path;
        HTTPMethod method;
        THandlerFunction main, upload;
    };
    struct Reply {
        int code = 0;
        std::string type, body;
        std::map<std::string, std::string> headers;
        std::vector<std::string> cookies;
    };

    static WebServer *instance;
    std::vector<Route> routes;
    std::vector<std::string> wanted;
    std::map<std::string, std::string> request_args, request_headers;
    std::string request_uri, request_host;
    HTTPMethod request_method = HTTP_GET;
    HTTPUpload current_upload;
    THandlerFunction missing;
    WiFiClient connection;
    Reply reply;

    explicit WebServer(int = 80) { instance = this; }

    void on(const char *p, HTTPMethod m, THandlerFunction f) { routes.push_back(Route{p, m, f, {}}); }
    void on(const char *p, HTTPMethod m, THandlerFunction f, THandlerFunction u) { routes.push_back(Route{p, m, f, u}); }
    void onNotFound(THandlerFunction f) { missing = f; }
    std::function<bool()> upload_gate;  // asked before a multipart body is read
    void onUploadRequest(std::function<bool()> f) { upload_gate = f; }
    void collectHeaders(const char *keys[], size_t n) {
        wanted.assign(1, "Authorization");
        for (size_t i = 0; i < n; ++i) wanted.push_back(keys[i]);
    }
    String uri() const { return request_uri; }
    HTTPMethod method() const { return request_method; }
    String hostHeader() const { return request_host; }
    String header(const char *name) const {
        for (const auto &w : wanted)
            if (!strcasecmp(w.c_str(), name)) {
                for (const auto &h : request_headers)
                    if (!strcasecmp(h.first.c_str(), name)) return h.second;
            }
        return String();
    }
    String header(const String &name) const { return header(name.c_str()); }
    bool hasHeader(const char *name) const { return header(name).length() != 0; }
    bool hasArg(const char *name) const { return request_args.count(name) != 0; }
    bool hasArg(const String &name) const { return hasArg(name.c_str()); }
    String arg(const char *name) const {
        const auto it = request_args.find(name);
        return it == request_args.end() ? String() : String(it->second);
    }
    String arg(const String &name) const { return arg(name.c_str()); }
    String arg(int i) const { auto it = request_args.begin(); std::advance(it, i); return it->second; }
    String argName(int i) const { auto it = request_args.begin(); std::advance(it, i); return it->first; }
    int args() const { return int(request_args.size()); }
    int clientContentLength() const { return int(arg("plain").length()); }
    unsigned upload_reads = 0;  // every upload handler starts by taking the chunk
    HTTPUpload &upload() { ++upload_reads; return current_upload; }
    WiFiClient &client() { return connection; }
    void sendHeader(const char *k, const String &v, bool = false) {
        if (!strcmp(k, "Set-Cookie")) reply.cookies.push_back(v.s);
        reply.headers[k] = v.s;
    }
    void send(int code, const char *type = "", const String &body = String()) {
        reply.code = code; reply.type = type ? type : ""; reply.body = body.s;
    }
    void send_P(int code, const char *type, const char *body) { send(code, type, body); }
    void send_P(int code, const char *type, const char *body, size_t n) {
        reply.code = code; reply.type = type; reply.body.assign(body, n);
    }
    void sendContent(const String &body) { reply.body += body.s; }
    void sendContent(const char *body, size_t n) { reply.body.append(body, n); }
    void sendContent_P(const char *body) { reply.body += body; }
    void sendContent_P(const char *body, size_t n) { reply.body.append(body, n); }
    void setContentLength(size_t) {}
    void begin() {}
    void stop() {}
    void handleClient() {}
};
