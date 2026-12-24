// Strict HTTP/1.x request head parser (M2c). The server buffers at most kMaxHeadBytes until the
// blank line and hands the head here; the body is read only after the router accepted the head.
// Anything outside the small subset VoxOne needs is rejected with a status code:
//   400 malformed line / header / Content-Length, obs-fold, too many headers
//   414 target longer than kMaxTargetBytes        431 head longer than kMaxHeadBytes (server)
//   501 Transfer-Encoding (no chunked bodies)     505 not HTTP/1.0 or HTTP/1.1
#pragma once

#include <cstddef>
#include <string>

#include "net/http_message.h"

namespace voxone::net {

constexpr size_t kMaxHeadBytes = 2048;  // request line + headers + blank line
constexpr size_t kMaxTargetBytes = 512;
constexpr size_t kMaxHeaders = 24;
constexpr size_t kMaxMethodBytes = 8;

// Index just past "\r\n\r\n" in buf, or 0 if the head is not complete yet.
size_t headEnd(const char* buf, size_t len);

// head: the bytes up to and including the blank line. Returns 0 on success, else a status code.
int parseHead(const char* head, size_t len, HttpRequest& out);

}  // namespace voxone::net
