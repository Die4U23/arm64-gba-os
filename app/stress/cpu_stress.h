#ifndef KERNBOY_CPU_STRESS_H
#define KERNBOY_CPU_STRESS_H
#include <stdbool.h>

bool stress_init(void);
bool stress_active(void);
const char *stress_toggle(void);
void stress_report(const char *reason);
#endif
