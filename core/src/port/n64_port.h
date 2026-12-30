#ifndef N64_PORT_H
#define N64_PORT_H

#define SCREEN_W 320
#define SCREEN_H 240

void N64_audioPump(void);
void N64_setSkipPresent(int skip);
/* Show a message and stop. */
void N64_fatal(const char *title, const char *msg) __attribute__((noreturn));

#endif
