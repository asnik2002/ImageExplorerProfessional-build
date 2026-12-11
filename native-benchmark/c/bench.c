#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdint.h>
#include <time.h>
int main(int argc,char**argv){if(argc<2){fprintf(stderr,"usage: bench.exe FILE\\n");return 2;}FILE*f=fopen(argv[1],"rb");if(!f){perror("fopen");return 3;}uint64_t h=14695981039346656037ULL,n=0;unsigned char b[1<<20];clock_t t=clock();size_t k;while((k=fread(b,1,sizeof b,f))>0){for(size_t i=0;i<k;i++){h^=b[i];h*=1099511628211ULL;}n+=k;}int err=ferror(f);fclose(f);double ms=1000.0*(clock()-t)/CLOCKS_PER_SEC;if(err)return 4;printf("bytes=%llu hash=%016llx elapsed_ms=%.3f\\n",(unsigned long long)n,(unsigned long long)h,ms);return 0;}