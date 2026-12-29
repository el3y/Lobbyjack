#ifndef LP_WEB_H
#define LP_WEB_H
#include <stdint.h>
#define LP_WEB_PORT 9040
extern int lp_web_port;
extern char up_latest[32];
extern const char *lp_port_file; /* file we write the live menu port to, so the app follows a fallback */
extern uint32_t lp_home_ip; /* this console on the home network, network order */
extern volatile int lp_tv_views; /* tests run several copies on one machine */
/* Serves the menu page until *quit is set. arg: volatile int *quit */
void *lp_web_thread(void *arg);
extern const char *lp_log_dir;
#include <time.h>
extern volatile time_t lp_web_busy; /* when the request being answered came in, 0 when idle */
extern char lp_web_busy_what[48];
#endif
