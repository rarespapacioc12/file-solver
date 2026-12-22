#include "ai.hpp"
#include "json.hpp"
#include "tsv.hpp"
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

namespace fsolve {
namespace {

std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string sanitize_line(std::string_view s, size_t max) {
    std::string o;
    for (char c : s) {
        if (o.size() >= max) break;
        o.push_back((c == '\n' || c == '\r' || c == '\t') ? ' ' : c);
    }
    return o;
}

struct WinHttpHandle {
    HINTERNET h = nullptr;
    ~WinHttpHandle() { if (h) WinHttpCloseHandle(h); }
};

}  // namespace

// ------------------------------------------------------------------ prompts

std::string build_system_prompt() {
    return "You sort a student's university documents into course folders. You get a document excerpt and a "
           "numbered list of candidate courses taken from the student's real folders. Choose the ONE candidate "
           "the document belongs to, or \"none\" if it fits none of them or you are unsure. Never invent a course "
           "and never answer with a path. Reply with JSON only: "
           "{\"subject\": \"<candidate id or none>\", \"confidence\": <0..1>, \"reason\": \"<one short sentence>\"}";
}

std::string build_user_prompt(const AiRequest& r) {
    std::string s = "Candidates:\n";
    for (const AiCandidate& c : r.candidates) {
        s += "- id " + c.id + ": " + c.label;
        if (c.year) s += ", year " + std::to_string(c.year);
        if (c.semester) s += ", semester " + std::to_string(c.semester);
        if (c.optional) s += ", optional course";
        if (!c.terms.empty()) {
            s += "; typical terms:";
            for (const std::string& t : c.terms) s += " " + t;
        }
        s += "\n";
    }
    s += "\nFile name: " + r.file_name + "\nDocument excerpt (lowercased, diacritics removed):\n" + r.excerpt + "\n";
    return s;
}

AiAnswer parse_answer(std::string_view content, const AiRequest& r) {
    AiAnswer a;
    // Some models wrap JSON in prose or code fences: take the outermost object.
    const size_t open = content.find('{'), close = content.rfind('}');
    if (open == std::string_view::npos || close == std::string_view::npos || close < open) {
        a.error = "answer is not JSON";
        return a;
    }
    Json j;
    std::string err;
    if (!json_parse(content.substr(open, close - open + 1), j, &err) || j.type != Json::Type::Object) {
        a.error = "invalid JSON: " + err;
        return a;
    }
    const Json* subject = j.get("subject");
    if (!subject || !subject->is_string()) {
        a.error = "missing \"subject\"";
        return a;
    }
    std::string id = subject->str;
    if (id == "none" || id.empty()) {
        id.clear();
    } else if (std::none_of(r.candidates.begin(), r.candidates.end(), [&](const AiCandidate& c) { return c.id == id; })) {
        // Accept the label too, but only if it names a candidate exactly.
        auto it = std::find_if(r.candidates.begin(), r.candidates.end(), [&](const AiCandidate& c) { return c.label == id; });
        if (it == r.candidates.end()) {
            a.error = "subject \"" + sanitize_line(id, 60) + "\" is not one of the candidates";
            return a;
        }
        id = it->id;
    }
    if (const Json* c = j.get("confidence"); c && c->is_number()) a.confidence = std::clamp(c->num, 0.0, 1.0);
    if (const Json* why = j.get("reason"); why && why->is_string()) a.reason = sanitize_line(why->str, 240);
    a.candidate_id = id;
    a.ok = true;
    return a;
}

AiAnswer MockProvider::classify(const AiRequest& r) {
    ++calls;
    if (fail || !respond) {
        AiAnswer a;
        a.error = "provider unavailable";
        return a;
    }
    return parse_answer(respond(r), r);
}

// --------------------------------------------------------------------- http

bool is_local_endpoint(std::string_view url) {
    const size_t p = url.find("://");
    std::string_view host = p == std::string_view::npos ? url : url.substr(p + 3);
    host = host.substr(0, host.find('/'));
    if (host.starts_with("[")) return host.starts_with("[::1]");
    host = host.substr(0, host.find(':'));
    std::string h(host);
    for (char& c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return h == "localhost" || h.starts_with("127.");
}

namespace {
// Lets the caller abort a blocking request from another thread (closing the
// request handle makes every pending WinHTTP call on it return at once).
struct Abort {
    std::mutex m;
    HINTERNET req = nullptr;
    bool aborted = false;
};

HttpResult http_post_blocking(const std::string& url, const std::string& body, const std::vector<std::string>& headers,
                              unsigned timeout_ms, Abort& ab) {
    HttpResult r;
    std::wstring wurl = widen(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    wchar_t host[256], path[2048];
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    wchar_t extra[1024];
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        r.error = "bad endpoint URL";
        return r;
    }
    const std::wstring object = std::wstring(path, uc.dwUrlPathLength) + std::wstring(extra, uc.dwExtraInfoLength);
    WinHttpHandle session, connect;
    struct Request {
        Abort& ab;
        HINTERNET h = nullptr;
        ~Request() {
            std::lock_guard<std::mutex> g(ab.m);
            if (h && !ab.aborted) WinHttpCloseHandle(h);
            ab.req = nullptr;
        }
    } request{ab};
    session.h = WinHttpOpen(L"FileSolver/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) { r.error = "WinHttpOpen failed"; return r; }
    const int t = static_cast<int>(timeout_ms);
    WinHttpSetTimeouts(session.h, t, t, t, t);
    connect.h = WinHttpConnect(session.h, std::wstring(host, uc.dwHostNameLength).c_str(), uc.nPort, 0);
    if (!connect.h) { r.error = "cannot connect"; return r; }
    request.h = WinHttpOpenRequest(connect.h, L"POST", object.c_str(), nullptr, WINHTTP_NO_REFERER,
                                   WINHTTP_DEFAULT_ACCEPT_TYPES, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!request.h) { r.error = "cannot open request"; return r; }
    {
        std::lock_guard<std::mutex> g(ab.m);
        if (ab.aborted) {
            WinHttpCloseHandle(request.h);
            request.h = nullptr;
            r.error = "timeout";
            return r;
        }
        ab.req = request.h;
    }
    // Waiting for the response headers has its own timeout (not covered by WinHttpSetTimeouts).
    DWORD rt = timeout_ms;
    WinHttpSetOption(request.h, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &rt, sizeof rt);
    std::wstring hdr = L"Content-Type: application/json\r\n";
    for (const std::string& h : headers) hdr += widen(h) + L"\r\n";
    if (!WinHttpSendRequest(request.h, hdr.c_str(), static_cast<DWORD>(-1), const_cast<char*>(body.data()),
                            static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        const DWORD e = GetLastError();
        r.error = e == ERROR_WINHTTP_TIMEOUT ? "timeout" : "request failed (WinHTTP error " + std::to_string(e) + ")";
        return r;
    }
    DWORD status = 0, len = sizeof status;
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &len, WINHTTP_NO_HEADER_INDEX);
    r.status = static_cast<int>(status);
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request.h, &avail) || avail == 0) break;
        const size_t at = r.body.size();
        r.body.resize(at + avail);
        DWORD got = 0;
        if (!WinHttpReadData(request.h, r.body.data() + at, avail, &got)) { r.body.resize(at); break; }
        r.body.resize(at + got);
        if (r.body.size() > (4u << 20)) { r.error = "response too large"; return r; }
    }
    r.ok = true;
    return r;
}
}  // namespace

HttpResult http_post_json(const std::string& url, const std::string& body, const std::vector<std::string>& headers,
                          unsigned timeout_ms) {
    // WinHTTP's own timeouts apply per phase and add up; this enforces one overall deadline.
    auto ab = std::make_shared<Abort>();
    auto result = std::make_shared<HttpResult>();
    auto done = std::make_shared<std::promise<void>>();
    std::future<void> fut = done->get_future();
    std::thread worker([=] {
        *result = http_post_blocking(url, body, headers, timeout_ms, *ab);
        done->set_value();
    });
    if (fut.wait_for(std::chrono::milliseconds(timeout_ms + 250)) == std::future_status::timeout) {
        {
            std::lock_guard<std::mutex> g(ab->m);
            ab->aborted = true;
            if (ab->req) WinHttpCloseHandle(ab->req);
        }
        worker.join();
        HttpResult t;
        t.error = "timeout";
        return t;
    }
    worker.join();
    return *result;
}

// -------------------------------------------------------------- providers

OpenAiProvider::OpenAiProvider(std::string endpoint, std::string model, std::string key_env, unsigned timeout_ms)
    : endpoint_(std::move(endpoint)), model_(std::move(model)), key_env_(std::move(key_env)), timeout_ms_(timeout_ms) {}

std::string OpenAiProvider::request_body(const AiRequest& r) const {
    return "{\"model\":" + json_quote(model_) + ",\"temperature\":0,\"response_format\":{\"type\":\"json_object\"}," +
           "\"messages\":[{\"role\":\"system\",\"content\":" + json_quote(build_system_prompt()) +
           "},{\"role\":\"user\",\"content\":" + json_quote(build_user_prompt(r)) + "}]}";
}

AiAnswer OpenAiProvider::classify(const AiRequest& r) {
    AiAnswer a;
    std::vector<std::string> headers;
    if (!key_env_.empty()) {
        const char* key = std::getenv(key_env_.c_str());
        if (!key || !*key) {
            a.error = "environment variable " + key_env_ + " is not set";
            return a;
        }
        headers.push_back(std::string("Authorization: Bearer ") + key);  // never logged
    }
    const HttpResult h = http_post_json(endpoint_, request_body(r), headers, timeout_ms_);
    if (!h.ok) { a.error = h.error; return a; }
    if (h.status != 200) { a.error = "HTTP " + std::to_string(h.status); return a; }
    Json j;
    std::string err;
    if (!json_parse(h.body, j, &err)) { a.error = "invalid response JSON: " + err; return a; }
    const Json* choices = j.get("choices");
    if (!choices || choices->type != Json::Type::Array || choices->arr.empty()) { a.error = "response has no choices"; return a; }
    const Json* msg = choices->arr[0].get("message");
    const Json* content = msg ? msg->get("content") : nullptr;
    if (!content || !content->is_string()) { a.error = "response has no message content"; return a; }
    return parse_answer(content->str, r);
}

std::unique_ptr<AiProvider> make_provider(const Config& cfg, std::string& why) {
    why.clear();
    if (cfg.ai_provider == "none") { why = "ai_provider = none"; return nullptr; }
    if (!is_local_endpoint(cfg.ai_endpoint) && !cfg.ai_allow_remote) {
        why = "ai_endpoint is not on this machine: documents would leave it; set ai_allow_remote = yes to allow";
        return nullptr;
    }
    return std::make_unique<OpenAiProvider>(cfg.ai_endpoint, cfg.ai_model, cfg.ai_api_key_env, cfg.ai_timeout_ms);
}

// ------------------------------------------------------------------- cache

AiCache::AiCache(std::filesystem::path file) : file_(std::move(file)) {
    if (file_.empty()) return;
    for (const auto& r : tsv_read(file_)) {
        if (r.size() != 5) continue;
        AiAnswer a;
        a.ok = true;
        a.candidate_id = r[1];
        a.confidence = std::strtod(r[2].c_str(), nullptr);
        a.reason = r[3];
        mem_.emplace_back(std::strtoull(r[0].c_str(), nullptr, 16), std::move(a));
    }
}

bool AiCache::find(uint64_t key, AiAnswer& out) const {
    for (auto it = mem_.rbegin(); it != mem_.rend(); ++it)
        if (it->first == key) { out = it->second; return true; }
    return false;
}

void AiCache::put(uint64_t key, const AiAnswer& a) {
    if (!a.ok) return;  // errors are not cached: the next run may succeed
    mem_.emplace_back(key, a);
    char k[24];
    std::snprintf(k, sizeof k, "%016llx", static_cast<unsigned long long>(key));
    if (!file_.empty()) tsv_append(file_, {k, a.candidate_id, std::to_string(a.confidence), a.reason, now_stamp()});
}

}  // namespace fsolve
