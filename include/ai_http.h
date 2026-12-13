#pragma once

#include "ai_checker.h"
#include <optional>

namespace quickdns::ai_http {

// Large Gemini headers must not consume the HTML sample budget.
inline constexpr size_t max_header_bytes = 128 * 1024;
inline constexpr size_t max_body_bytes = 64 * 1024;
inline constexpr size_t script_sample_bytes = 4096;
inline constexpr size_t max_response_bytes = max_header_bytes + max_body_bytes;

struct Script {
    std::string host;
    std::string path;
};

struct Decision {
    AiAccessStatus status;
    std::wstring detail;
    bool follow_copilot = false;
    std::optional<Script> script{};
};

Decision evaluate(AiService service, const std::string& raw, const std::string& page_host = {});
Decision evaluate_script(const std::string& raw, bool retried);
bool should_retry(const std::string& raw, bool transport_interrupted);

} // namespace quickdns::ai_http
