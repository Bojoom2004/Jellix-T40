#ifndef JXBS_H
#define JXBS_H
static inline unsigned short jx_bs16(unsigned short x){ return (unsigned short)((x>>8)|(x<<8)); }
static inline unsigned int jx_bs32(unsigned int x){ return (x>>24)|((x>>8)&0xff00u)|((x<<8)&0xff0000u)|(x<<24); }
#define __builtin_bswap16(x) jx_bs16(x)
#define __builtin_bswap32(x) jx_bs32(x)
#endif
#ifndef __BYTE_ORDER__
#define __ORDER_LITTLE_ENDIAN__ 1234
#define __ORDER_BIG_ENDIAN__ 4321
#define __BYTE_ORDER__ __ORDER_LITTLE_ENDIAN__
#endif
