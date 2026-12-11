#include <array>
#include <cstdint>
#include <cstdio>
#include <ctime>
int main(int argc,char**argv){if(argc<2){std::fprintf(stderr,"usage: bench.exe FILE\\n");return 2;}auto*f=std::fopen(argv[1],"rb");if(!f){std::perror("fopen");return 3;}std::array<unsigned char,1<<20>b{};std::uint64_t h=14695981039346656037ull,n=0;auto t=std::clock();std::size_t k;while((k=std::fread(b.data(),1,b.size(),f))>0){for(std::size_t i=0;i<k;i++){h^=b[i];h*=1099511628211ull;}n+=k;}int err=std::ferror(f);std::fclose(f);double ms=1000.0*(std::clock()-t)/CLOCKS_PER_SEC;if(err)return 4;std::printf("bytes=%llu hash=%016llx elapsed_ms=%.3f\\n",(unsigned long long)n,(unsigned long long)h,ms);return 0;}