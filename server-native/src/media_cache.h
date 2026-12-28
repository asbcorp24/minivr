#pragma once
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <map>
#include <list>
#include <string>
#include <stdexcept>
#include <cstdint>
#include <algorithm>
#include <openssl/sha.h>

class MediaCache {
 using Path=std::filesystem::path;
 struct Stamp {
  std::uintmax_t size;
  std::filesystem::file_time_type time;
  bool operator==(const Stamp&)const=default;
 };
 struct Entry {
  Stamp stamp;
  std::shared_ptr<const std::string> data;
  std::string etag;
  std::list<Path>::iterator position;
 };
 std::mutex mutex;
 std::map<Path,Entry> entries;
 std::list<Path> lru;
 std::uintmax_t used=0,limit=0,maxFile=0,hits=0,misses=0,evictions=0,bypasses=0,validated=0;
 static Stamp stamp(const Path&p){return {std::filesystem::file_size(p),std::filesystem::last_write_time(p)};}
 void erase(std::map<Path,Entry>::iterator i){used-=i->second.stamp.size;lru.erase(i->second.position);entries.erase(i);}
 static std::string digest(const std::string&s){
  unsigned char bytes[SHA256_DIGEST_LENGTH];SHA256(reinterpret_cast<const unsigned char*>(s.data()),s.size(),bytes);
  std::string out="\"";for(auto c:bytes){out+="0123456789abcdef"[c>>4];out+="0123456789abcdef"[c&15];}return out+"\"";
 }
public:
 struct Result {std::shared_ptr<const std::string> data;std::string etag;};
 struct Stats {std::uintmax_t used,limit,files,hits,misses,evictions,bypasses,validated;};
 void configure(std::uintmax_t bytes,std::uintmax_t maxBytes){std::lock_guard lock(mutex);entries.clear();lru.clear();used=0;limit=bytes;maxFile=std::min(bytes,maxBytes);}
 // One lock coalesces concurrent cold reads; large objects bypass the cache.
 Result get(const Path&p,bool warm=false){
  std::unique_lock lock(mutex);auto before=stamp(p);
  auto i=entries.find(p);
  if(i!=entries.end()){
   if(i->second.stamp==before){lru.splice(lru.begin(),lru,i->second.position);if(!warm)++hits;return {i->second.data,i->second.etag};}
   erase(i);
  }
  if(!limit||before.size>maxFile||before.size==0){if(!warm)++bypasses;return {};}
  if(!warm)++misses;
  // Preloading never evicts active request data.
  if(warm&&(before.size>limit-used||entries.size()>=8192))return {};
  while((before.size>limit-used||entries.size()>=8192)&&!lru.empty()){erase(entries.find(lru.back()));++evictions;}
  std::ifstream in(p,std::ios::binary);if(!in)throw std::runtime_error("Media open failed");
  auto data=std::make_shared<std::string>(static_cast<std::size_t>(before.size),'\0');
  if(!in.read(data->data(),static_cast<std::streamsize>(data->size()))||!(stamp(p)==before))throw std::runtime_error("Media changed during read");
  auto etag=digest(*data);
  lru.push_front(p);try{entries.emplace(p,Entry{before,data,etag,lru.begin()});}catch(...){lru.pop_front();throw;}
  used+=before.size;return {data,etag};
 }
 void clear(){std::lock_guard lock(mutex);entries.clear();lru.clear();used=0;}
 void notModified(){std::lock_guard lock(mutex);++validated;}
 Stats stats(){std::lock_guard lock(mutex);return {used,limit,entries.size(),hits,misses,evictions,bypasses,validated};}

};
