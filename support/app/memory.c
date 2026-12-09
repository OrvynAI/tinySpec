/* Minimal freestanding compiler support, shared by all native Apps.
 * Compile with -ffreestanding -fno-builtin to avoid recursive libc lowering.
 * Weak definitions allow an App to supply its own implementation. */
#include <stddef.h>
#include <stdint.h>
__attribute__((weak)) void *memset(void *dest,int value,size_t count)
{
 unsigned char *p=dest;
 for(size_t i=0;i<count;i++) p[i]=(unsigned char)value;
 return dest;
}
__attribute__((weak)) void *memcpy(void *dest,const void *source,size_t count)
{
 unsigned char *p=dest; const unsigned char *q=source;
 for(size_t i=0;i<count;i++) p[i]=q[i];
 return dest;
}
__attribute__((weak)) void *memmove(void *dest,const void *source,size_t count)
{
 unsigned char *p=dest; const unsigned char *q=source;
 if((uintptr_t)p<(uintptr_t)q) {for(size_t i=0;i<count;i++) p[i]=q[i];}
 else {while(count) {count--;p[count]=q[count];}}
 return dest;
}
__attribute__((weak)) int memcmp(const void *a,const void *b,size_t count)
{
 const unsigned char *p=a,*q=b;
 for(size_t i=0;i<count;i++) if(p[i]!=q[i]) return (int)p[i]-(int)q[i];
 return 0;
}
