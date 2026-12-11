/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Exact G7 SHA-256 constants/compression with an incremental byte wrapper. */
#include "sha256.h"
#include <string.h>
static const uint32_t K[64] = {
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
static uint32_t R (uint32_t X, unsigned N) { return (X >> N) | (X << (32-N)); }
static void Block (uint32_t H[8], const uint8_t B[64]) {
  uint32_t W[64], A,C,D,E,F,G,J,L,T1,T2;
  unsigned I;
  for (I=0; I<16; I++) W[I]=((uint32_t)B[I*4]<<24)|((uint32_t)B[I*4+1]<<16)|((uint32_t)B[I*4+2]<<8)|B[I*4+3];
  for (I=16; I<64; I++) W[I]=W[I-16]+(R(W[I-15],7)^R(W[I-15],18)^(W[I-15]>>3))+W[I-7]+(R(W[I-2],17)^R(W[I-2],19)^(W[I-2]>>10));
  A=H[0]; C=H[1]; D=H[2]; E=H[3]; F=H[4]; G=H[5]; J=H[6]; L=H[7];
  for (I=0; I<64; I++) {
    T1=L+(R(F,6)^R(F,11)^R(F,25))+((F&G)^(~F&J))+K[I]+W[I];
    T2=(R(A,2)^R(A,13)^R(A,22))+((A&C)^(A&D)^(C&D));
    L=J; J=G; G=F; F=E+T1; E=D; D=C; C=A; A=T1+T2;
  }
  H[0]+=A; H[1]+=C; H[2]+=D; H[3]+=E; H[4]+=F; H[5]+=G; H[6]+=J; H[7]+=L;
}

void g36_sha_init(struct g36_sha*s){
 static const uint32_t h[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
 memcpy(s->h,h,sizeof(h));s->bytes=0;s->used=0;
}
void g36_sha_update(struct g36_sha*s,const void*ptr,size_t n){
 const uint8_t*p=ptr;s->bytes+=n;
 while(n){size_t part=64-s->used;if(part>n)part=n;memcpy(s->tail+s->used,p,part);s->used+=(unsigned)part;p+=part;n-=part;
  if(s->used==64){Block(s->h,s->tail);s->used=0;}}
}
void g36_sha_final(struct g36_sha*s,uint8_t out[32]){
 uint64_t bits=s->bytes*8;uint8_t end[128]={0};unsigned n=s->used<56?64:128;
 memcpy(end,s->tail,s->used);end[s->used]=0x80;for(unsigned i=0;i<8;i++)end[n-1-i]=(uint8_t)(bits>>(8*i));
 Block(s->h,end);if(n==128)Block(s->h,end+64);for(unsigned i=0;i<32;i++)out[i]=(uint8_t)(s->h[i/4]>>(24-8*(i%4)));
 memset(s,0,sizeof(*s));
}
void g36_sha256(const void*p,size_t n,uint8_t out[32]){struct g36_sha s;g36_sha_init(&s);g36_sha_update(&s,p,n);g36_sha_final(&s,out);}
