#include <chrono>
#include "../src/media_cache.h"
#include <cassert>
#include <thread>
#include <vector>
#include <iostream>
int main(){
 namespace fs=std::filesystem;
 auto dir=fs::temp_directory_path()/("minivr-cache-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 fs::create_directories(dir);
 struct Cleanup{fs::path path;~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}} cleanup{dir};
 auto a=dir/"a",b=dir/"b",c=dir/"c";
 auto put=[](const fs::path&p,const std::string&s){std::ofstream f(p,std::ios::binary);f<<s;};
 put(a,"aaaa");put(b,"bbbb");put(c,"cccccccccccc");
 MediaCache cache;cache.configure(8,8);
 std::vector<std::thread> workers;
 std::vector<MediaCache::Result> results(10);
 for(size_t i=0;i<results.size();++i)workers.emplace_back([&,i]{results[i]=cache.get(a);});
 for(auto&t:workers)t.join();
 for(auto&r:results)assert(r.data==results[0].data&&*r.data=="aaaa");
 assert(cache.stats().misses==1&&cache.stats().hits==9);
 auto old=results[0];
 assert(cache.get(b).data);
 assert(!cache.get(c).data);
 put(a,"AAAAA");
 auto fresh=cache.get(a);
 assert(*fresh.data=="AAAAA"&&fresh.etag!=old.etag&&*old.data=="aaaa");
 assert(cache.stats().used<=8&&cache.stats().evictions==1);
 cache.notModified();assert(cache.stats().validated==1);
 cache.configure(0,8);assert(!cache.get(a).data&&cache.stats().used==0);
 std::cout<<"Media cache tests OK\n";
}
