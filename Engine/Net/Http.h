#pragma once

#include <future>
#include <string>

namespace pred
{
// One web request, off the game thread
struct HttpResult
{
    int status = 0;    // 0 when there was no answer at all
    std::string body;
    std::string error; // why there was no answer, in words
};

// `method` is "GET" or "POST"
std::future<HttpResult> HttpRequest(const std::string& method, const std::string& url, const std::string& body = {},
                                    int timeoutMs = 8000);

} // namespace pred
