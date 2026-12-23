#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
// Narrow, restartable M0 maintenance transaction. No NVS, journal, GC or
// automatic invocation. The caller must authorize each attempt separately.
namespace voxone { namespace m0_repair {
constexpr const char* csv="/data/stations.tsv";
constexpr const char* tmp="/data/stations.tmp";
constexpr const char* idx="/data/stations.idx";
constexpr const char* idxTmp="/data/stations.idx.tmp";
constexpr const char header[]="#VOXONE_STATIONS\t1\n";
static_assert(sizeof(header)-1==19,"empty playlist format");
enum class Result { Disabled, Queued, Running, Complete, Blocked, IoError };
enum class Stage { Inspect, RemoveCorruptTmp, WriteCsv, VerifyCsv, CreateIndex,
                   PromoteCsv, PromoteIndex, VerifyFinal };
struct Status { Result result=Result::Disabled; Stage stage=Stage::Inspect; };
// size(): -1 absent, -2 I/O error; all mutations return success only after
// close/readback. readEquals reads the complete file, never accepts a prefix.
template<class Store> Status execute(Store& s, bool discardKnownCorruptTmp) {
  Status out; out.result=Result::Blocked;
  if(s.size("/data/stations.bak")!=-1 || s.size("/data/stations.idx.bak")!=-1 ||
     s.size("/data/playlist.csv")!=-1 || s.size("/data/index.dat")!=-1)return out;
  const auto cs=s.size(csv), ts=s.size(tmp), is=s.size(idx), its=s.size(idxTmp);
  if(cs < -1 || ts < -1 || is < -1 || its < -1 || is>0 || its>0)return out;
  if(cs>=0 && (cs!=19 || !s.readEquals(csv,header,19) || ts!=-1))return out;
  if(cs<0 && is>=0)return out; // unexplained active index: fail closed
  if(cs<0) {
    if(ts>=0 && (ts!=19 || !s.readEquals(tmp,header,19))) {
      // Only the exact pre-HIL dump authorizes removal of its corrupt tmp.
      // Unknown/torn states require a new analysis, never a wildcard cleanup.
      if(!discardKnownCorruptTmp)return out;
      out.stage=Stage::RemoveCorruptTmp;
      if(!s.remove(tmp)){out.result=Result::IoError;return out;}
    }
    if(s.size(tmp)==-1) {
      out.stage=Stage::WriteCsv;
      if(!s.create(tmp,header,19)){out.result=Result::IoError;return out;}
    }
    out.stage=Stage::VerifyCsv;
    if(!s.readEquals(tmp,header,19)){out.result=Result::IoError;return out;}
  }
  if(is<0 && its<0) {
    out.stage=Stage::CreateIndex;
    if(!s.create(idxTmp,"",0)){out.result=Result::IoError;return out;}
  }
  if(is<0 && !s.readEquals(idxTmp,"",0)){out.result=Result::IoError;return out;}
  if(cs<0) {
    out.stage=Stage::PromoteCsv;
    if(!s.rename(tmp,csv)){out.result=Result::IoError;return out;}
  }
  if(is<0) {
    out.stage=Stage::PromoteIndex;
    if(!s.rename(idxTmp,idx)){out.result=Result::IoError;return out;}
  }
  out.stage=Stage::VerifyFinal;
  out.result=s.readEquals(csv,header,19) && s.readEquals(idx,"",0) &&
      s.size(tmp)==-1 && s.size(idxTmp)==-1 ? Result::Complete : Result::IoError;
  return out;
}
} }
