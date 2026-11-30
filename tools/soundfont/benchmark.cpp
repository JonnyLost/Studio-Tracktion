// SPDX-License-Identifier: GPL-3.0-or-later
#include "SoundFontEngine.h"
#include <chrono>
#include <vector>
#include <array>
#include <memory>
#include <algorithm>
#include <iostream>
#include <sys/resource.h>
using namespace studio::soundfont;
int main(int argc,char** argv)
{
 if(argc!=2)return 2;
 std::cout<<"rate,frames,instances,voices,p95_us,p99_us,peak_us,deadline_misses,process_maxrss_kib\n";
 for(double rate:{44100.,48000.,96000.})for(int block:{64,128,256,512,1024})for(int count:{1,4,8,16,32})
 {
  std::vector<std::unique_ptr<Engine>> engines;Options o;o.rate=rate;
  for(int i=0;i<count;++i){auto e=std::make_unique<Engine>(argv[1],o);e->select(0,1);for(unsigned n=48;n<56;++n)e->midi(0x90,n,100);engines.push_back(std::move(e));}
  std::array<float,1024> l{},r{};std::vector<double> times;int misses=0,voices=0;
  for(int warm=0;warm<32;++warm)for(auto& e:engines)e->render(l.data(),r.data(),block);
  for(int i=0;i<256;++i){auto start=std::chrono::steady_clock::now();for(auto& e:engines)e->render(l.data(),r.data(),block);double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();times.push_back(us);if(us>1e6*block/rate)++misses;}
  for(auto& e:engines)voices+=e->voices();std::sort(times.begin(),times.end());rusage usage{};getrusage(RUSAGE_SELF,&usage);
  long maxrssKiB=usage.ru_maxrss;
#ifdef __APPLE__
  maxrssKiB/=1024;
#endif
  std::cout<<rate<<','<<block<<','<<count<<','<<voices<<','<<times[243]<<','<<times[253]<<','<<times.back()<<','<<misses<<','<<maxrssKiB<<'\n';
 }
}
