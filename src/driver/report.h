#ifndef LUDO_DRIVER_REPORT_H
#define LUDO_DRIVER_REPORT_H

#include "load.h"

/* One ch7 message a line, on stderr. False when there was no memory for one. */
bool print_diagnostics(const ludo_session *session, const ludo_diagnostic *diagnostics,
                       size_t count);

/* Loads a program and checks it, for an observer or NULL. 0 with *checked set, 1 when its mapping
   was refused, whose diagnostics are printed, 2 on a host failure. */
int load_and_check(const char *path, const load_observer *observer, loaded_program *program,
                   const ludo_checked_program **checked);

/* Says that the program is a tool, which no browser runs (ch5 1.8.1). The process's status. */
int report_browser_tool(const char *path);

#endif
