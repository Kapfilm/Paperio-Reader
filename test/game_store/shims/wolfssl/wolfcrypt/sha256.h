#pragma once
#include <cstddef>
#include <cstdint>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
struct wc_Sha256 {CC_SHA256_CTX context;};
inline int wc_InitSha256(wc_Sha256* p){return CC_SHA256_Init(&p->context)==1?0:-1;}
inline int wc_Sha256Update(wc_Sha256* p,const uint8_t* b,size_t n){return CC_SHA256_Update(&p->context,b,static_cast<CC_LONG>(n))==1?0:-1;}
inline int wc_Sha256Final(wc_Sha256* p,uint8_t* b){return CC_SHA256_Final(b,&p->context)==1?0:-1;}
#else
#include <openssl/sha.h>
struct wc_Sha256 {SHA256_CTX context;};
inline int wc_InitSha256(wc_Sha256* p){return SHA256_Init(&p->context)==1?0:-1;}
inline int wc_Sha256Update(wc_Sha256* p,const uint8_t* b,size_t n){return SHA256_Update(&p->context,b,n)==1?0:-1;}
inline int wc_Sha256Final(wc_Sha256* p,uint8_t* b){return SHA256_Final(b,&p->context)==1?0:-1;}
#endif
inline void wc_Sha256Free(wc_Sha256*){}
