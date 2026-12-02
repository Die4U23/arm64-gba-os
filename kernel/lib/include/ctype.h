#ifndef KB_LIBC_CTYPE_H
#define KB_LIBC_CTYPE_H
int isspace(int);
int isdigit(int);
int isxdigit(int);
int isalpha(int);
int isalnum(int);
int islower(int);
int isupper(int);
int tolower(int);
int toupper(int);
const unsigned short **__ctype_b_loc(void);
#endif
