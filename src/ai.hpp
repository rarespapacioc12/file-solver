#pragma once
#include "config.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fsolve {

// --- what the model sees and may answer -------------------------------------
// The model chooses among candidate IDS that the semantic stage took from the
// real folder tree. It never sees or returns a path: an answer naming anything
// else is rejected, and the destination is looked up from the id afterwards.
struct AiCandidate {
    std::string id;                  // short id ("c1", "c2", ...)
    std::string label;               // subject code / folder name
    int year = 0, semester = 0;
    bool optional = false;
    std::vector<std::string> terms;  // characteristic profile terms
};
struct AiRequest {
    std::string file_name;
    std::string excerpt;             // folded text, already cut to ai_max_input_chars
    std::vector<AiCandidate> candidates;
};
struct AiAnswer {
    bool ok = false;
    std::string error;               // why it is unusable (invalid JSON, unknown subject, timeout, ...)
    std::string candidate_id;        // one of the request's ids, or "" for "none of them"
    double confidence = 0;           // as stated by the model, clamped to [0,1]: NOT calibrated
    std::string reason;              // one line, sanitized
};

std::string build_system_prompt();
std::string build_user_prompt(const AiRequest& r);
// Validates the model's JSON content: {"subject": "<id>|none", "confidence": 0..1, "reason": "..."}.
AiAnswer parse_answer(std::string_view content, const AiRequest& r);

// --- providers ---------------------------------------------------------------
class AiProvider {
public:
    virtual ~AiProvider() = default;
    virtual std::string name() const = 0;      // provider/model, recorded with every answer
    virtual AiAnswer classify(const AiRequest& r) = 0;
};

// For tests and offline runs: `respond` plays the model (its raw reply is
// validated like a real one); fail = true simulates an unreachable provider.
class MockProvider : public AiProvider {
public:
    std::function<std::string(const AiRequest&)> respond;
    bool fail = false;  // simulate an unreachable provider
    int calls = 0;
    std::string name() const override { return "mock"; }
    AiAnswer classify(const AiRequest& r) override;
};

struct HttpResult {
    bool ok = false;         // a response arrived
    int status = 0;
    std::string body;
    std::string error;
};
// POST a JSON body (WinHTTP, http or https). Headers: "Name: value" lines.
HttpResult http_post_json(const std::string& url, const std::string& body, const std::vector<std::string>& headers,
                          unsigned timeout_ms);
bool is_local_endpoint(std::string_view url);  // localhost / 127.x / ::1

// Any OpenAI-compatible /chat/completions endpoint: Ollama, LM Studio,
// llama.cpp server (local), or a hosted API (remote: needs ai_allow_remote).
class OpenAiProvider : public AiProvider {
public:
    OpenAiProvider(std::string endpoint, std::string model, std::string key_env, unsigned timeout_ms);
    std::string name() const override { return "openai:" + model_; }
    AiAnswer classify(const AiRequest& r) override;
    std::string request_body(const AiRequest& r) const;  // exposed for tests

private:
    std::string endpoint_, model_, key_env_;
    unsigned timeout_ms_;
};

// nullptr when ai_provider = none, or when the config is not allowed to run
// (remote endpoint without ai_allow_remote = yes): `why` says which.
std::unique_ptr<AiProvider> make_provider(const Config& cfg, std::string& why);

// Answers already obtained, so the same document is never sent twice
// (key: content hash + provider/model + profile version + candidate labels).
class AiCache {
public:
    explicit AiCache(std::filesystem::path file = {});
    bool find(uint64_t key, AiAnswer& out) const;
    void put(uint64_t key, const AiAnswer& a);

private:
    std::filesystem::path file_;
    std::vector<std::pair<uint64_t, AiAnswer>> mem_;
};

}  // namespace fsolve
