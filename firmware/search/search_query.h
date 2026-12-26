// Station search (M4d, VOX-GEN2-16): the administrator's query and the fixed upstream request.
// Pure C++ (host-tested, test/test_search).
//
// Query (GET /api/v2/stations/search?q=<text>[&country=<CC>]):
//   q        percent-encoded in the request target ('+' = space); after decoding valid UTF-8
//            without control characters (C0, DEL, C1); outer spaces trimmed, inner runs of
//            spaces collapsed to one; 1..kQueryMaxBytes bytes.
//   country  optional ISO 3166-1 alpha-2 code (letters, case-insensitive, sent upper-case);
//            absent, empty or "ALL" = every country.
//   Any other parameter, a repeated one or a bad %-escape is invalid (400 invalid_query).
// Poll (GET /api/v2/stations/search?id=<n>): only the decimal search id (1..4294967295).
//
// Upstream: only the path below goes to the fixed mirrors (search/search_client.h); the query is
// percent-encoded (unreserved characters only), nothing from the client chooses a host, a scheme
// or another path.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace voxone::search {

constexpr size_t kQueryMaxBytes = 80;
constexpr size_t kQueryStringMax = 512;  // the raw query string of the request
constexpr uint32_t kMaxResults = 20;      // asked from the directory and returned (no pagination)

struct Query {
  std::string text;     // normalised
  std::string country;  // "" = all, else two upper-case letters
  bool operator==(const Query& o) const { return text == o.text && country == o.country; }
};

enum class QueryError : uint8_t {
  None,
  Missing,     // no q (and no id)
  Empty,       // q is empty after trimming
  TooLong,     // more than kQueryMaxBytes
  BadUtf8,     // invalid UTF-8 or a control character
  BadCountry,  // not two letters / ALL
  BadSyntax,   // bad %-escape, unknown or repeated parameter, too long
};
const char* queryErrorId(QueryError e);

// What a GET on the search resource asks for.
struct SearchRequest {
  bool poll = false;  // id given: read that search
  uint32_t id = 0;
  Query query;
};

// Parses the raw query string (after '?', without it).
QueryError parseSearchRequest(const std::string& rawQuery, SearchRequest& out);
// Validates and normalises one decoded q value.
QueryError normaliseQuery(const std::string& decoded, std::string& out);
// Percent-encodes everything but ALPHA / DIGIT / "-" / "." / "_" / "~".
std::string urlEncode(const std::string& s);
// "/json/stations/search?name=...&limit=20&hidebroken=true&order=clickcount&reverse=true[&countrycode=CC]"
std::string upstreamPath(const Query& q);

// UTF-8 helpers shared by the result mapping.
bool validUtf8(const std::string& s);
// Longest prefix of at most maxBytes bytes that ends on a code point boundary.
size_t utf8Prefix(const std::string& s, size_t maxBytes);

}  // namespace voxone::search
