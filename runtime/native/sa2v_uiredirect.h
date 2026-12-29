#ifndef SA2V_UIREDIRECT_H
#define SA2V_UIREDIRECT_H

void sa2v_uiredirect_init(void (*log)(const char *line));
int  sa2v_uiredirect_pack(const char *dir);

#endif
