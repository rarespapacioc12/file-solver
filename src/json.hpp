#pragma once
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fsolve {

// Minimal JSON (RFC 8259) for talking to model servers: parse into a tree,
// quote strings for building requests. Depth and size limited.
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;

    const Json* get(const std::string& key) const;  // object member or nullptr
    bool is_string() const { return type == Type::String; }
    bool is_number() const { return type == Type::Number; }
};

// Returns false (with a message) on malformed input or trailing garbage.
bool json_parse(std::string_view text, Json& out, std::string* error = nullptr);
// "..." with all required escapes; non-ASCII UTF-8 passes through.
std::string json_quote(std::string_view s);

}  // namespace fsolve
