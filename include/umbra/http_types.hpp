#pragma once

#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace umbra {

/// Performs an HTTP GET and returns the body of a 2xx response; throws on any failure.
/// Services take it as a parameter, so the core library has no network code.
using HttpGet = std::function<std::string(const std::string& url)>;

/// The server answered with a non-2xx status.
class HttpStatusError : public std::runtime_error {
 public:
  HttpStatusError(int http_status, int retry_after_seconds)
      : std::runtime_error("HTTP request failed with status " + std::to_string(http_status)),
        status(http_status),
        retry_after_s(retry_after_seconds) {}
  int status;
  int retry_after_s;  ///< from a Retry-After header, else 0
};

/// Performs an HTTP POST of a JSON body with extra headers ("Name: value") and
/// passes the body of a 2xx response to `on_data` piece by piece as it arrives
/// (server-sent events); `on_data` returns false to stop reading. Throws
/// HttpStatusError for a non-2xx status and std::runtime_error for other failures.
using HttpPostStream = std::function<void(const std::string& url, const std::string& json_body,
                                          const std::vector<std::string>& headers,
                                          const std::function<bool(std::string_view)>& on_data)>;

}  // namespace umbra
