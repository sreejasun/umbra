#include "server/http_client.hpp"

#include <cctype>
#include <cstdlib>
#include <stdexcept>

#include "umbra/http_types.hpp"

#if UMBRA_HAS_LIBCURL
#include <curl/curl.h>
#endif

namespace umbra::server {

#if UMBRA_HAS_LIBCURL

namespace {

constexpr std::size_t kMaxBodyBytes = 4 * 1024 * 1024;  // a 7-day hourly forecast is ~30 KB

/// Where a response goes: into a string (GET) or, for a 2xx status, to a callback (streaming POST).
struct Sink {
  CURL* curl = nullptr;
  std::string body;
  const std::function<bool(std::string_view)>* on_data = nullptr;
  bool stopped = false;  ///< on_data asked to stop: not an error
  int retry_after_s = 0;
};

std::size_t receive(char* data, std::size_t size, std::size_t count, void* user) {
  auto* sink = static_cast<Sink*>(user);
  const std::size_t bytes = size * count;
  long status = 0;
  curl_easy_getinfo(sink->curl, CURLINFO_RESPONSE_CODE, &status);
  if (sink->on_data != nullptr && status >= 200 && status < 300) {
    if ((*sink->on_data)(std::string_view(data, bytes))) return bytes;
    sink->stopped = true;
    return 0;  // abort the transfer
  }
  if (sink->body.size() + bytes > kMaxBodyBytes) return 0;  // abort the transfer
  sink->body.append(data, bytes);
  return bytes;
}

std::size_t header(char* data, std::size_t size, std::size_t count, void* user) {
  const std::size_t bytes = size * count;
  std::string line(data, bytes);
  for (char& c : line) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (line.rfind("retry-after:", 0) == 0) static_cast<Sink*>(user)->retry_after_s = std::atoi(line.c_str() + 12);
  return bytes;
}

/// Shared by GET and POST: perform the request; a non-2xx status throws HttpStatusError.
void perform(const std::string& url, std::chrono::seconds timeout, const std::string* post_body,
             const std::vector<std::string>& headers, Sink& sink) {
  CURL* curl = curl_easy_init();
  if (curl == nullptr) throw std::runtime_error("curl_easy_init failed");
  sink.curl = curl;

  curl_slist* header_list = nullptr;
  for (const std::string& h : headers) header_list = curl_slist_append(header_list, h.c_str());

  char error[CURL_ERROR_SIZE] = {};
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
  curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header);
  curl_easy_setopt(curl, CURLOPT_HEADERDATA, &sink);
  curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(timeout.count()));
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);  // required for timeouts in multi-threaded programs
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, "umbra/1.0 (open-source routing demo)");
  curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");  // accept any encoding curl supports
  if (header_list != nullptr) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);
  if (post_body != nullptr) {
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_body->c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(post_body->size()));
  }

  const CURLcode code = curl_easy_perform(curl);
  long status = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_cleanup(curl);
  curl_slist_free_all(header_list);

  // Never put the URL in errors: it can carry an API key (HERE uses ?apiKey=).
  if (status != 0 && (status < 200 || status >= 300)) {
    throw HttpStatusError(static_cast<int>(status), sink.retry_after_s);
  }
  if (code != CURLE_OK && !sink.stopped) {
    throw std::runtime_error(std::string("HTTP request failed: ") + (error[0] ? error : curl_easy_strerror(code)));
  }
}

}  // namespace

bool http_client_available() noexcept { return true; }

void http_client_global_init() { curl_global_init(CURL_GLOBAL_DEFAULT); }
void http_client_global_cleanup() { curl_global_cleanup(); }

std::string http_get(const std::string& url, std::chrono::seconds timeout) {
  Sink sink;
  perform(url, timeout, nullptr, {}, sink);
  return std::move(sink.body);
}

void http_post_stream(const std::string& url, const std::string& body, const std::vector<std::string>& headers,
                      const std::function<bool(std::string_view)>& on_data, std::chrono::seconds timeout) {
  Sink sink;
  sink.on_data = &on_data;
  perform(url, timeout, &body, headers, sink);
}

#else  // built without libcurl

bool http_client_available() noexcept { return false; }
void http_client_global_init() {}
void http_client_global_cleanup() {}

std::string http_get(const std::string&, std::chrono::seconds) {
  throw std::runtime_error("this build has no HTTP client (libcurl was not found at configure time)");
}

void http_post_stream(const std::string&, const std::string&, const std::vector<std::string>&,
                      const std::function<bool(std::string_view)>&, std::chrono::seconds) {
  throw std::runtime_error("this build has no HTTP client (libcurl was not found at configure time)");
}

#endif

}  // namespace umbra::server
