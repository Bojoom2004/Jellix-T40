#!/bin/bash
# Юнит-тест core/jx_libc.c на ПК. Имена переименовываются в jxt_*, чтобы не пересекаться с libc.
cd "$(dirname "$0")"
N="malloc free calloc realloc strlen strcmp strncmp tolower toupper isspace isdigit isalpha isalnum isupper islower isprint isxdigit strcasecmp strncasecmp strcpy strncpy strcat strncat strchr strrchr strstr strdup memchr abs labs strtol strtoul atoi atol qsort vsnprintf snprintf sprintf vsprintf bsearch srand rand time exit abort printf puts putchar sscanf sinf cosf tanf fopen fclose fread fwrite fseek ftell feof ferror fgets fflush fprintf vfprintf perror getenv remove rename gettimeofday round inflateInit2 inflate inflateEnd inflateReset gzopen gzread gzwrite gzeof gzseek gzclose gzsetparams gzerror gzfread sqrtf crc32 fabs ldexp errno __sdethread_errno_pointer"
D=""; for n in $N; do D="$D -D$n=jxt_$n"; done
gcc -O1 -w -std=gnu99 -fno-builtin $D -I../core -c ../core/jx_libc.c -o /tmp/jxt_libc.o && gcc -O1 -w -std=gnu99 test_libc.c /tmp/jxt_libc.o -lm -o /tmp/test_libc && /tmp/test_libc
