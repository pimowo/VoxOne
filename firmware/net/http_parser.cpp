#include "net/http_parser.h"

#include <cstring>

namespace voxone::net {

const char* reasonPhrase(int status) {
  switch (status) {
    case 200:
      return "OK";
    case 201:
      return "Created";
    case 202:
      return "Accepted";
    case 204:
      return "No Content";
    case 302:
      return "Found";
    case 304:
      return "Not Modified";
    case 400:
      return "Bad Request";
    case 401:
      return "Unauthorized";
    case 403:
      return "Forbidden";
    case 404:
      return "Not Found";
    case 405:
      return "Method Not Allowed";
    case 408:
      return "Request Timeout";
    case 409:
      return "Conflict";
    case 411:
      return "Length Required";
    case 413:
      return "Content Too Large";
    case 414:
      return "URI Too Long";
    case 415:
      return "Unsupported Media Type";
    case 429:
      return "Too Many Requests";
    case 431:
      return "Request Header Fields Too Large";
    case 500:
      return "Internal Server Error";
    case 501:
      return "Not Implemented";
    case 503:
      return "Service Unavailable";
    case 505:
      return "HTTP Version Not Supported";
    default:
      return "Error";
  }
}

namespace {

bool isTchar(unsigned char c) {
  if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return true;
  return c != '\0' && std::strchr("!#$%&'*+-.^_`|~", c) != nullptr;
}

bool isValueChar(unsigned char c) { return c == '\t' || (c >= 0x20 && c != 0x7F); }

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

}  // namespace

size_t headEnd(const char* buf, size_t len) {
  for (size_t i = 3; i < len; ++i) {
    if (buf[i] == '\n' && buf[i - 1] == '\r' && buf[i - 2] == '\n' && buf[i - 3] == '\r') return i + 1;
  }
  return 0;
}

int parseHead(const char* head, size_t len, HttpRequest& out) {
  out = HttpRequest{};
  if (len > kMaxHeadBytes) return 431;
  if (len < 4 || std::memcmp(head + len - 4, "\r\n\r\n", 4) != 0) return 400;

  // Split into CRLF lines; a bare CR or LF anywhere is malformed.
  size_t pos = 0;
  auto nextLine = [&](const char*& s, size_t& n) -> bool {
    const size_t start = pos;
    while (pos + 1 < len && !(head[pos] == '\r' && head[pos + 1] == '\n')) {
      if (head[pos] == '\r' || head[pos] == '\n') return false;
      ++pos;
    }
    if (pos + 1 >= len) return false;
    s = head + start;
    n = pos - start;
    pos += 2;
    return true;
  };

  const char* line = nullptr;
  size_t n = 0;
  if (!nextLine(line, n) || n == 0) return 400;
  // request-line = method SP request-target SP HTTP-version
  const char* sp1 = static_cast<const char*>(std::memchr(line, ' ', n));
  if (sp1 == nullptr) return 400;
  const size_t mlen = static_cast<size_t>(sp1 - line);
  if (mlen == 0 || mlen > kMaxMethodBytes) return mlen == 0 ? 400 : 501;
  for (size_t i = 0; i < mlen; ++i) {
    if (line[i] < 'A' || line[i] > 'Z') return 400;
  }
  const char* tgt = sp1 + 1;
  const char* end = line + n;
  const char* sp2 = static_cast<const char*>(std::memchr(tgt, ' ', static_cast<size_t>(end - tgt)));
  if (sp2 == nullptr) return 400;
  const size_t tlen = static_cast<size_t>(sp2 - tgt);
  if (tlen == 0) return 400;
  if (tlen > kMaxTargetBytes) return 414;
  if (tgt[0] != '/') return 400;  // origin-form only
  for (size_t i = 0; i < tlen; ++i) {
    const unsigned char c = static_cast<unsigned char>(tgt[i]);
    if (c <= 0x20 || c >= 0x7F) return 400;
  }
  const std::string version(sp2 + 1, static_cast<size_t>(end - sp2 - 1));
  if (version.size() != 8 || version.compare(0, 5, "HTTP/") != 0) return 400;
  if (version != "HTTP/1.1" && version != "HTTP/1.0") return 505;

  out.method.assign(line, mlen);
  out.http10 = version == "HTTP/1.0";
  const std::string target(tgt, tlen);
  const size_t q = target.find('?');
  out.path = target.substr(0, q);
  if (q != std::string::npos) out.query = target.substr(q + 1);

  bool host = false;
  while (true) {
    if (!nextLine(line, n)) return 400;
    if (n == 0) break;  // blank line: end of head
    if (line[0] == ' ' || line[0] == '\t') return 400;  // obs-fold
    if (out.headers.size() >= kMaxHeaders) return 431;
    const char* colon = static_cast<const char*>(std::memchr(line, ':', n));
    if (colon == nullptr || colon == line) return 400;
    std::string name;
    for (const char* p = line; p < colon; ++p) {
      if (!isTchar(static_cast<unsigned char>(*p))) return 400;  // also: no space before ':'
      name.push_back(lower(*p));
    }
    const char* v = colon + 1;
    const char* ve = line + n;
    while (v < ve && (*v == ' ' || *v == '\t')) ++v;
    while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t')) --ve;
    for (const char* p = v; p < ve; ++p) {
      if (!isValueChar(static_cast<unsigned char>(*p))) return 400;
    }
    std::string value(v, static_cast<size_t>(ve - v));

    if (name == "transfer-encoding") return 501;
    if (name == "content-length") {
      if (value.empty() || value.size() > 9) return value.empty() ? 400 : 413;
      size_t cl = 0;
      for (char c : value) {
        if (c < '0' || c > '9') return 400;
        cl = cl * 10 + static_cast<size_t>(c - '0');
      }
      if (out.hasContentLength && out.contentLength != cl) return 400;
      out.hasContentLength = true;
      out.contentLength = cl;
    }
    if (name == "host") {
      if (host) return 400;
      host = true;
    }
    out.headers.emplace_back(std::move(name), std::move(value));
  }
  if (!host && version == "HTTP/1.1") return 400;
  return 0;
}

}  // namespace voxone::net
