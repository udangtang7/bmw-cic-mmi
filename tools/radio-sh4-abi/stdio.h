#ifndef CIC_RADIO_STDIO_H
#define CIC_RADIO_STDIO_H
#include <stddef.h>
/* FILE is opaque: never allocate or inspect an OS FILE object. */
typedef struct cic_opaque_file FILE;
FILE *fopen(const char *,const char *);
int fclose(FILE *);
int fseek(FILE *,long,int);
long ftell(FILE *);
size_t fread(void *,size_t,size_t,FILE *);
int snprintf(char *,size_t,const char *,...);
#define SEEK_SET 0
#define SEEK_END 2
#endif
