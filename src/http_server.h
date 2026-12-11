/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_HTTP_SERVER_H
#define IG_HTTP_SERVER_H

/* Plain static file server for the live dashboard. It serves files under
   a root directory over HTTP on 127.0.0.1 and a chosen port: the dashboard
   page, styles and script, the fairy images, and run/status.json, which
   the demo program rewrites once per tick. Only GET is supported. Any
   request path containing ".." is rejected, so files outside the root
   directory are never served. One request at a time is enough for a
   local demo. Plain POSIX sockets, so it builds on QNX and Linux. */

/* Start the server in its own thread. Returns 0 on success, -1 on
   failure, for example when the port is already in use. On failure the
   server is not running and no thread is left behind. */
int ig_http_start(const char *root_dir, unsigned short port);

/* Shut the server down. Safe to call when the server was never started
   or is already stopped. */
void ig_http_stop(void);

#endif
