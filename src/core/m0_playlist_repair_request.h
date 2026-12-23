#pragma once
#include <cstddef>
#include <cstring>
namespace voxone { namespace m0_repair {
inline bool requestAllowed(bool post,bool websocket,size_t body,size_t parameters,
                           const char* host,bool origin,bool transferEncoding,
                           const unsigned (&headers)[5]) {
 if(!post || websocket || body || parameters || origin || transferEncoding ||
    !host || std::strcmp(host,"192.168.4.1"))return false;
 for(auto count:headers)if(count!=1)return false;
 return true;
}
} }
