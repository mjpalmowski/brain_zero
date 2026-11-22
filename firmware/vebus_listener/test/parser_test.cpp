// The HTTP parser runs before any password check, so it is tested like an attacker would: the
// published exploits, then 200,000 malformed requests. Build and run: security_check.py.
#include <Arduino.h>
#include <WebServer.h>

#ifdef VENDOR_ORIGINAL
#include <detail/mimetable.h>
namespace mime {
const Entry mimeTable[maxType] = {{".html", "text/html"}, {".htm", "text/html"}, {".css", "text/css"}, {".txt", "text/plain"}};
}
#endif
#include <new>
#include <random>

namespace host {
uint32_t now_ms = 100000;
}

namespace {
bool counting = false;
size_t live = 0, peak = 0;
const size_t HEADER = 16;
void *take(size_t n) {
    char *p = static_cast<char *>(malloc(n + HEADER));
    if (!p) return nullptr;
    size_t counted = counting ? n : 0;
    memcpy(p, &counted, sizeof counted);
    live += counted;
    if (live > peak) peak = live;
    return p + HEADER;
}
void give(void *q) {
    if (!q) return;
    char *p = static_cast<char *>(q) - HEADER;
    size_t counted;
    memcpy(&counted, p, sizeof counted);
    live = live > counted ? live - counted : 0;
    free(p);
}
}
void *operator new(size_t n) { if (void *p = take(n)) return p; throw std::bad_alloc(); }
void *operator new[](size_t n) { if (void *p = take(n)) return p; throw std::bad_alloc(); }
void *operator new(size_t n, const std::nothrow_t &) noexcept { return take(n); }
void *operator new[](size_t n, const std::nothrow_t &) noexcept { return take(n); }
void operator delete(void *p) noexcept { give(p); }
void operator delete[](void *p) noexcept { give(p); }
void operator delete(void *p, size_t) noexcept { give(p); }
void operator delete[](void *p, size_t) noexcept { give(p); }

WebServer::WebServer(int port)
    : _server(port), _currentMethod(HTTP_ANY), _currentHandler(nullptr), _firstHandler(nullptr), _lastHandler(nullptr),
      _currentArgCount(0), _currentArgs(nullptr), _postArgsLen(0), _postArgs(nullptr), _headerKeysCount(0),
      _currentHeaders(nullptr), _clientContentLength(0), _chunked(false) {}
WebServer::~WebServer() {
    delete[] _currentArgs;
    delete[] _postArgs;
    delete[] _currentHeaders;
}
void WebServer::begin() {}
void WebServer::begin(uint16_t) {}
void WebServer::handleClient() {}
void WebServer::close() {}
String WebServer::arg(String name) {
    for (int i = 0; i < _currentArgCount; ++i)
        if (_currentArgs[i].key == name) return _currentArgs[i].value;
    return String();
}
bool WebServer::hasArg(String name) {
    for (int i = 0; i < _currentArgCount; ++i)
        if (_currentArgs[i].key == name) return true;
    return false;
}

namespace {

bool allowed = true, null_upload = false, bad_chunk = false;
unsigned raw_calls = 0, upload_calls = 0, ended = 0;
std::string uploaded;

struct Route : RequestHandler {
    std::string path;
    bool takes_files;
    Route(const char *p, bool files) : path(p), takes_files(files) {}
    bool canHandle(HTTPMethod, String uri) override { return uri == path.c_str(); }
    bool canUpload(String uri) override { return takes_files && uri == path.c_str(); }
    bool canRaw(String) override { return takes_files; }
    void raw(WebServer &, String, HTTPRaw &) override { ++raw_calls; }
    void upload(WebServer &, String, HTTPUpload &u) override {
        ++upload_calls;
        if (!&u) { null_upload = true; return; }
        if (u.currentSize > sizeof u.buf) { bad_chunk = true; return; }
        if (u.status == UPLOAD_FILE_START) uploaded.clear();
        if (u.status == UPLOAD_FILE_WRITE) uploaded.append(reinterpret_cast<const char *>(u.buf), u.currentSize);
        if (u.status == UPLOAD_FILE_END) ++ended;
    }
};

struct Probe : WebServer {
    Route plain, files;
    Probe() : WebServer(80), plain("/api/ess", false), files("/api/upload", true) {
        plain.next(&files);
        _firstHandler = &plain;
        _headerKeysCount = 3;
        _currentHeaders = new RequestArgument[3];
        _currentHeaders[0].key = "Authorization";
        _currentHeaders[1].key = "Cookie";
        _currentHeaders[2].key = "Origin";
#ifndef VENDOR_ORIGINAL
        onUploadRequest([] { return allowed; });
#endif
    }
    bool parse(WiFiClient &c) { return _parseRequest(c); }
    std::string value(const char *key) { return arg(String(key)).s; }
    std::string cookie() { return _currentHeaders[1].value.s; }
    std::string host_header() { return _hostHeader.s; }
};

struct Run {
    bool returned, accepted;
    uint32_t took;
    size_t memory;
};

unsigned checks = 0, failures = 0;
void check(bool ok, const char *what) {
    ++checks;
    if (ok) return;
    ++failures;
    printf("FAIL %s\n", what);
}

Run run(Probe &p, const std::string &bytes, bool closes = true) {
    WiFiClient c;
    c.in = bytes;
    c.closes = closes;
    const uint32_t from = host::now_ms;
    live = peak = 0;
    uploaded.clear();
    raw_calls = upload_calls = ended = 0;
    Run r = {true, false, 0, 0};
    counting = true;
    try {
        r.accepted = p.parse(c);
    } catch (const std::exception &) {
        r.returned = false;
    }
    counting = false;
    r.took = host::now_ms - from;
    r.memory = peak;
    return r;
}

std::string post(const std::string &path, const std::string &type, const std::string &body) {
    return "POST " + path + " HTTP/1.1\r\nHost: brain-zero.local\r\nContent-Type: " + type + "\r\nContent-Length: " +
           std::to_string(body.size()) + "\r\n\r\n" + body;
}
std::string form(const std::string &b, const std::string &data) {
    return "--" + b + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"set.rvsc\"\r\n"
           "Content-Type: application/octet-stream\r\n\r\n" + data + "\r\n--" + b + "--\r\n";
}

void good_requests(Probe &p) {
    Run r = run(p, "GET /api/ess?a=1&b=two%20words HTTP/1.1\r\nHost: brain-zero.local\r\nCookie: bz_session=x\r\n\r\n");
    check(r.accepted && p.value("a") == "1" && p.value("b") == "two words" && p.cookie() == "bz_session=x", "GET works");

    r = run(p, post("/api/ess?q=1", "application/x-www-form-urlencoded", "setpoint=50&name=a+b"));
    check(r.accepted && p.value("setpoint") == "50" && p.value("name") == "a b" && p.value("q") == "1", "form POST works");

    r = run(p, post("/api/ess", "application/json", "{\"id\":1}"));
    check(r.accepted && p.value("plain") == "{\"id\":1}", "JSON POST works");

    std::string data;
    for (int i = 0; i < 12000; ++i) data += char(i * 37 + i / 251);
    data += "\r\n--not the boundary\r\n\r\r\n-";
    const std::string b = "----WebKitFormBoundary7MA4YWxkTrZu0gW";
    allowed = true;
    r = run(p, post("/api/upload", "multipart/form-data; boundary=" + b, form(b, data)));
    check(r.accepted && ended == 1 && uploaded == data, "a file upload arrives byte for byte");

    const std::string two = "--" + b + "\r\nContent-Disposition: form-data; name=\"note\"\r\n\r\nhello\r\n" + form(b, "RVSC");
    r = run(p, post("/api/upload", "multipart/form-data; boundary=" + b, two));
    check(r.accepted && uploaded == "RVSC" && p.value("note") == "hello", "a field beside a file works");

    run(p, "GET /api/ess HTTP/1.1\r\n\r\n");
    check(p.cookie().empty() && p.host_header().empty(), "no header outlives its request");
}

void attacks(Probe &p) {
    allowed = true;
    const std::string huge(12000, 'A');
    Run r = run(p, post("/api/upload", "multipart/form-data; boundary=" + huge, form(huge, "x")));
    check(r.returned && !r.accepted && !upload_calls, "CVE-2026-42854: a 12,000-byte boundary is refused");
    const std::string just_over(71, 'B');
    r = run(p, post("/api/upload", "multipart/form-data; boundary=" + just_over, form(just_over, "x")));
    check(r.returned && !r.accepted, "a 71-byte boundary is refused");

    allowed = false;
    r = run(p, post("/api/upload", "multipart/form-data; boundary=abc", form("abc", "secret")));
    check(r.returned && !upload_calls, "no upload byte is read without permission");
    allowed = true;

    r = run(p, post("/api/upload", "application/octet-stream", "not multipart"));
    check(r.returned && !raw_calls, "a raw POST never reaches an upload handler");

    r = run(p, post("/api/ess", "application/x-www-form-urlencoded", std::string(6000, '&')));
    check(r.returned && r.memory < 65536, "6,000 separators do not exhaust memory");
    r = run(p, post("/api/ess", "text/plain", std::string(200000, 'x')));
    check(r.returned && !r.accepted && r.memory < 65536, "a 200 KB body is refused");
    r = run(p, "GET /" + std::string(100000, 'u') + " HTTP/1.1\r\n\r\n");
    check(r.returned && !r.accepted && r.memory < 65536, "a 100 KB request line is refused");
    std::string many = "GET /api/ess HTTP/1.1\r\n";
    for (int i = 0; i < 500; ++i) many += "X-H: 1\r\n";
    r = run(p, many + "\r\n");
    check(r.returned && !r.accepted, "500 headers are refused");

    r = run(p, "GET /api/ess HTTP/1.1\r\nHost: brain", false);
    check(r.returned && !r.accepted && r.took <= 5100, "a stalled header ends within 5 s");
    r = run(p, "POST /api/ess HTTP/1.1\r\nContent-Length: 50\r\n\r\nabc", false);
    check(r.returned && !r.accepted && r.took <= 5100, "a stalled body ends within 5 s");
    const std::string whole = post("/api/upload", "multipart/form-data; boundary=abc", form("abc", "0123456789"));
    r = run(p, whole.substr(0, whole.size() - 12), false);
    check(r.returned && !r.accepted && r.took <= 5100, "a stalled upload ends within 5 s");
    const std::string field = "--abc\r\nContent-Disposition: form-data; name=\"a\"\r\n\r\nendless";
    r = run(p, post("/api/upload", "multipart/form-data; boundary=abc", field));
    check(r.returned && !r.accepted, "a cut-off form field cannot loop for ever");
}

#ifndef VENDOR_ORIGINAL
void fuzz(Probe &p) {
    std::mt19937 random(18031);
    const std::string seeds[] = {
        "GET /api/ess?a=1&b=2 HTTP/1.1\r\nHost: brain-zero.local\r\nCookie: bz_session=0\r\n\r\n",
        post("/api/ess", "application/x-www-form-urlencoded", "enabled=1&setpoint=-50"),
        post("/api/ess", "application/json", "{\"jsonrpc\":\"2.0\",\"id\":1}"),
        post("/api/upload", "multipart/form-data; boundary=abc", form("abc", "0123456789")),
    };
    const char *const pieces[] = {"\r\n", "\r", "\n", "--abc", "--", "&", "=", "%", "\"", ";", ":", " name=\"", "boundary=",
                                  " filename=\"", "Content-Length: 99999999\r\n", "\xff", "Host: x\r\n", "%00"};
    unsigned accepted = 0, reached = 0, hung = 0, slow = 0, large = 0, sneaked = 0;
    for (int i = 0; i < 200000; ++i) {
        std::string s = seeds[random() % 4];
        for (unsigned n = random() % 8 + 1; n--;) {
            if (s.empty()) break;
            const size_t at = random() % s.size();
            switch (random() % 7) {
            case 0: s[at] = char(random()); break;
            case 1: s.erase(at, random() % 20 + 1); break;
            case 2: s.insert(at, pieces[random() % (sizeof pieces / sizeof *pieces)]); break;
            case 3: s.insert(at, s.substr(at, random() % 120)); break;
            case 4: s.resize(at); break;
            case 5: s.insert(at, random() % 200, char(random())); break;
            default: s.insert(at, 1, '\0');
            }
        }
        allowed = random() % 2;
        const Run r = run(p, s, random() % 16 != 0);
        accepted += r.accepted;
        reached += upload_calls != 0;
        hung += !r.returned;
        slow += r.took > 15100;
        large += r.memory > 65536;
        sneaked += !allowed && upload_calls;
    }
    check(accepted > 2000 && reached > 1000, "fuzz: mutations reach deep into the parser");
    check(!hung, "fuzz: every request returns");
    check(!slow, "fuzz: every request ends within its deadlines");
    check(!large, "fuzz: memory stays below 64 KB");
    check(!sneaked, "fuzz: no upload without permission");
    check(!bad_chunk && !null_upload, "fuzz: every upload chunk is valid");
    printf("fuzz: 200000 requests, seed 18031, %u parsed, %u reached an upload\n", accepted, reached);
}
#endif

}  // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    Probe p;
    good_requests(p);
    attacks(p);
#ifndef VENDOR_ORIGINAL
    fuzz(p);
#endif
    printf("parser: %u checks, %u failed\n", checks, failures);
    return failures ? 1 : 0;
}
