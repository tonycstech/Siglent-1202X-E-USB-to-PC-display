/* A pretend VISA library with one SDS1202X-E on USB, for tests. Goes in the test system folder as visa64.dll.
   FAKE_FRAMES: folder of f0.raw, f1.raw... (the bytes SCDP returns). FAKE_RATE: bytes per second.
   FAKE_BAD: every n-th SCDP is cut short. FAKE_CHUNK: end a message early after this many bytes. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static BYTE out[2000000]; static UINT32 len, pos; static int frame, nframes, count; static double due;
static double now(void){LARGE_INTEGER f,t;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&t);return (double)t.QuadPart/f.QuadPart;}
static int env(const char*k,int d){char b[64];return GetEnvironmentVariableA(k,b,64)?atoi(b):d;}
#define X __declspec(dllexport) INT32 WINAPI
X viOpenDefaultRM(UINT32*v){*v=1;return 0;}
X viClose(UINT32 v){return 0;}
X viClear(UINT32 v){len=pos=0;return 0;}
X viFindRsrc(UINT32 s,const char*e,UINT32*f,UINT32*n,char*d){if(env("FAKE_NONE",0))return 0xBFFF0011;*f=9;*n=2;strcpy(d,"USB0::0x1234::0x0001::XYZ::INSTR");return 0;}
X viFindNext(UINT32 f,char*d){strcpy(d,"USB0::0xF4EC::0xEE38::SDSMMEBX0R0000::INSTR");return 0;}
X viOpen(UINT32 s,const char*r,UINT32 m,UINT32 t,UINT32*v){*v=strstr(r,"F4EC")?2:3;return 0;}
X viSetAttribute(UINT32 v,UINT32 a,UINT_PTR x){return 0;}
X viGetAttribute(UINT32 v,UINT32 a,void*x){strcpy(x,"Fake VISA");return 0;}
X viWrite(UINT32 v,const BYTE*b,UINT32 n,UINT32*w){*w=n;
 if(pos<len)return 0; /* unread answer: the scope ignores new commands */
 pos=len=0;
 if(!strncmp((char*)b,"*IDN?",5)){len=sprintf((char*)out,v==2?"Siglent Technologies,SDS1202X-E,SDSMMEBX0R0000,1.3.27\n":"ACME,PSU1,1,1\n");}
 else if(!strncmp((char*)b,"SCDP",4)){char d[260],p[300];FILE*f;GetEnvironmentVariableA("FAKE_FRAMES",d,260);
  sprintf(p,"%s\\f%d.raw",d,frame);f=fopen(p,"rb");if(!f){frame=0;sprintf(p,"%s\\f0.raw",d);f=fopen(p,"rb");}
  if(!f)return 0xBFFF0015;len=fread(out,1,sizeof out,f);fclose(f);frame++;count++;
  if(env("FAKE_BAD",0)&&count%env("FAKE_BAD",0)==0)len=300000;}
 return 0;}
X viRead(UINT32 v,BYTE*b,UINT32 n,UINT32*r){UINT32 k=len-pos,c=env("FAKE_CHUNK",0);int e=0;
 if(!k){Sleep(700);*r=0;return 0xBFFF0015;}
 if(c&&k>c)k=c; else if(k>n){k=n;e=0x3FFF0006;}
 memcpy(b,out+pos,k);pos+=k;*r=k;Sleep((DWORD)(k*1000.0/env("FAKE_RATE",1000000)));return e;}
