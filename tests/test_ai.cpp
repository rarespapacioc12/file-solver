#include "check.hpp"
#include "ai.hpp"
#include "json.hpp"
#include <winsock2.h>
#include <atomic>
#include <thread>

using namespace fsolve;

TEST(json_parses_and_quotes) {
    Json j;
    CHECK(json_parse(R"( {"a": [1, 2.5, -3e2], "s": "x\"y\u0103\ud83d\ude00", "t": true, "n": null, "o": {}} )", j));
    CHECK(j.get("a")->arr.size() == 3 && j.get("a")->arr[2].num == -300);
    CHECK_EQ(j.get("s")->str, std::string("x\"y\xC4\x83\xF0\x9F\x98\x80"));
    CHECK(j.get("t")->b);
    CHECK(j.get("n")->type == Json::Type::Null);
    CHECK(j.get("missing") == nullptr);
    std::string err;
    CHECK(!json_parse("{\"a\": }", j, &err));
    CHECK(!err.empty());
    CHECK(!json_parse("{} trailing", j));
    CHECK(!json_parse("\"unterminated", j));
    CHECK(!json_parse(std::string(100, '['), j));  // depth limit
    Json back;
    CHECK(json_parse(json_quote("tab\there \"q\" \\ \n\x01"), back));
    CHECK_EQ(back.str, std::string("tab\there \"q\" \\ \n\x01"));
}

namespace {
AiRequest req() {
    AiRequest r;
    r.file_name = "tema.pdf";
    r.excerpt = "grafuri si drumuri minime";
    r.candidates = {{"c1", "AF", 2, 1, false, {"graf", "drum"}}, {"c2", "SD", 1, 2, false, {"arbori"}}};
    return r;
}
}  // namespace

TEST(ai_answer_validation) {
    const AiRequest r = req();
    AiAnswer a = parse_answer(R"({"subject":"c1","confidence":0.9,"reason":"graph\nalgorithms"})", r);
    CHECK(a.ok && a.candidate_id == "c1" && a.confidence == 0.9);
    CHECK(a.reason.find('\n') == std::string::npos);
    a = parse_answer("Sure! ```json\n{\"subject\": \"AF\", \"confidence\": 7}\n```", r);  // label + fence + clamp
    CHECK(a.ok && a.candidate_id == "c1" && a.confidence == 1.0);
    a = parse_answer(R"({"subject":"none","confidence":0.2})", r);
    CHECK(a.ok && a.candidate_id.empty());
    a = parse_answer(R"({"subject":"Retele","confidence":0.9})", r);  // invented course
    CHECK(!a.ok);
    a = parse_answer(R"({"subject":"C:\\Windows\\System32","confidence":0.9})", r);  // a path
    CHECK(!a.ok);
    a = parse_answer(R"({"destination":"..\\..\\x"})", r);
    CHECK(!a.ok);
    CHECK(!parse_answer("I think it is AF.", r).ok);
    CHECK(!parse_answer("{\"subject\": 3}", r).ok);
}

TEST(ai_prompt_contains_candidates_not_paths) {
    const std::string u = build_user_prompt(req());
    CHECK(u.find("id c1: AF, year 2, semester 1") != std::string::npos);
    CHECK(u.find("grafuri si drumuri minime") != std::string::npos);
    CHECK(u.find("Semestrul") == std::string::npos);
    CHECK(build_system_prompt().find("JSON") != std::string::npos);
    OpenAiProvider p("http://localhost:1/v1/chat/completions", "m", "", 1000);
    Json body;
    CHECK(json_parse(p.request_body(req()), body));
    CHECK(body.get("model")->str == "m");
    CHECK(body.get("messages")->arr.size() == 2);
}

TEST(ai_mock_provider_and_unavailable) {
    MockProvider m;
    m.respond = [](const AiRequest&) { return std::string(R"({"subject":"c2","confidence":0.5,"reason":"trees"})"); };
    AiAnswer a = m.classify(req());
    CHECK(a.ok && a.candidate_id == "c2");
    m.fail = true;
    a = m.classify(req());
    CHECK(!a.ok && !a.error.empty());
    CHECK_EQ(m.calls, 2);
}

TEST(ai_remote_endpoints_need_explicit_permission) {
    CHECK(is_local_endpoint("http://localhost:11434/v1/chat/completions"));
    CHECK(is_local_endpoint("http://127.0.0.1:8080/x"));
    CHECK(is_local_endpoint("http://[::1]:8080/x"));
    CHECK(!is_local_endpoint("https://api.example.com/v1/chat/completions"));
    CHECK(!is_local_endpoint("http://localhost.evil.com/x"));
    Config cfg = parse_config("root = x\nai_provider = openai\nai_endpoint = https://api.example.com/v1/chat/completions\nai_model = m\n");
    std::string why;
    CHECK(make_provider(cfg, why) == nullptr);
    CHECK(why.find("ai_allow_remote") != std::string::npos);
    cfg.ai_allow_remote = true;
    CHECK(make_provider(cfg, why) != nullptr);
    cfg = parse_config("root = x\n");
    CHECK(make_provider(cfg, why) == nullptr);
}

TEST(ai_config_never_takes_a_key) {
    bool threw = false;
    try { parse_config("root = x\nai_api_key = sk-123\n"); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { parse_config("root = x\nai_provider = openai\n"); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);  // endpoint and model required
}

TEST(ai_cache_remembers_answers_not_errors) {
    tst::TempDir t("aicache");
    {
        AiCache c(t.path / "ai.tsv");
        AiAnswer a;
        a.ok = true;
        a.candidate_id = "c1";
        a.confidence = 0.7;
        a.reason = "r";
        c.put(42, a);
        AiAnswer bad;
        bad.error = "timeout";
        c.put(43, bad);
    }
    AiCache c(t.path / "ai.tsv");
    AiAnswer got;
    CHECK(c.find(42, got) && got.candidate_id == "c1" && got.ok);
    CHECK(!c.find(43, got));
}

namespace {
// A one-shot HTTP server on 127.0.0.1 that answers with `response` (or never answers).
struct FakeServer {
    SOCKET ls = INVALID_SOCKET;
    int port = 0;
    std::thread th;
    std::string received;
    explicit FakeServer(std::string response, bool hang = false) {
        WSADATA w;
        WSAStartup(MAKEWORD(2, 2), &w);
        ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof a);
        int len = sizeof a;
        getsockname(ls, reinterpret_cast<sockaddr*>(&a), &len);
        port = ntohs(a.sin_port);
        listen(ls, 1);
        th = std::thread([this, response, hang] {
            SOCKET c = accept(ls, nullptr, nullptr);
            if (c == INVALID_SOCKET) return;
            char buf[8192];
            for (;;) {  // read headers + body (Content-Length)
                const int n = recv(c, buf, sizeof buf, 0);
                if (n <= 0) break;
                received.append(buf, n);
                const size_t he = received.find("\r\n\r\n");
                if (he == std::string::npos) continue;
                const size_t cl = received.find("Content-Length: ");
                const size_t want = cl == std::string::npos ? 0 : std::stoul(received.substr(cl + 16));
                if (received.size() >= he + 4 + want) break;
            }
            if (hang) Sleep(3000);
            else send(c, response.data(), static_cast<int>(response.size()), 0);
            closesocket(c);
        });
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port) + "/v1/chat/completions"; }
    ~FakeServer() {
        closesocket(ls);
        if (th.joinable()) th.join();
        WSACleanup();
    }
};
std::string http_ok(const std::string& body) {
    return "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\nConnection: close\r\n\r\n" + body;
}
}  // namespace

TEST(ai_openai_provider_round_trip_with_local_server) {
    FakeServer s(http_ok(R"({"choices":[{"message":{"role":"assistant","content":"{\"subject\":\"c1\",\"confidence\":0.8,\"reason\":\"graphs\"}"}}]})"));
    _putenv_s("FSOLVE_TEST_KEY", "secret-123");
    OpenAiProvider p(s.url(), "test-model", "FSOLVE_TEST_KEY", 5000);
    const AiAnswer a = p.classify(req());
    CHECK(a.ok);
    CHECK_EQ(a.candidate_id, std::string("c1"));
    CHECK(s.received.find("POST /v1/chat/completions") != std::string::npos);
    CHECK(s.received.find("Authorization: Bearer secret-123") != std::string::npos);
    CHECK(s.received.find("test-model") != std::string::npos);
}

TEST(ai_openai_provider_errors_are_reported_not_thrown) {
    {
        FakeServer s("HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        OpenAiProvider p(s.url(), "m", "", 5000);
        const AiAnswer a = p.classify(req());
        CHECK(!a.ok && a.error == "HTTP 500");
    }
    {
        FakeServer s(http_ok("not json"));
        OpenAiProvider p(s.url(), "m", "", 5000);
        CHECK(!p.classify(req()).ok);
    }
    {
        FakeServer s(http_ok(R"({"choices":[{"message":{"content":"{\"subject\":\"Retele\"}"}}]})"));
        OpenAiProvider p(s.url(), "m", "", 5000);
        const AiAnswer a = p.classify(req());
        CHECK(!a.ok && a.error.find("not one of the candidates") != std::string::npos);
    }
    {
        FakeServer s("", true);  // never answers
        OpenAiProvider p(s.url(), "m", "", 1000);
        const ULONGLONG t0 = GetTickCount64();
        const AiAnswer a = p.classify(req());
        CHECK(!a.ok && a.error == "timeout");
        CHECK(GetTickCount64() - t0 < 2500);  // one overall deadline, not one per phase
    }
    OpenAiProvider missing_key("http://127.0.0.1:1/x", "m", "FSOLVE_UNSET_VAR_XYZ", 1000);
    CHECK(missing_key.classify(req()).error.find("not set") != std::string::npos);
}
