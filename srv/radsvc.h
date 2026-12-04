/* The daemon's RADIUS client (issue #36): every PPP login of a port goes
 * to the server of [radius] first (srv/radius.h), without holding up the
 * line; the server's verdict, or the lack of one, goes back to the port's
 * PPP (srv_login_done), which then has the user list decide unless the
 * server accepted. Each decision is a line in the daemon's log ("login
 * "alice" (PAP): RADIUS rejected, local list accepted") and the call's own
 * log (status.h, ST_LOGIN_*). Daemon only, driven from its loop. */
#ifndef V90D_RADSVC_H
#define V90D_RADSVC_H
#include <stdint.h>
#include "srv.h"

/* port (0 or 1)'s logins go through here from its next call on */
void radsvc_attach(srv_t *s, int port);
/* [radius] as in force now (started, changed, stopped; logins in flight
 * when the server changes are left to the user list at once) */
void radsvc_apply(const cfg_t *c);
/* the box's LAN address for NAS-IP-Address, 0 = not known (not sent) */
void radsvc_set_nas(uint32_t lan_addr);
/* every block: what came from the server, what is due again, what is over */
void radsvc_poll(uint32_t now_ms);
/* at the end */
void radsvc_stop(void);

#endif
