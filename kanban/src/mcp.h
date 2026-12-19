/* mcp.h - MCP server: tools over newline-delimited JSON-RPC 2.0 (stdio, optional loopback TCP) */
#ifndef KANBAN_MCP_H
#define KANBAN_MCP_H

#include "json.h"

/* One JSON-RPC line in, the malloc'd response line out (NULL for notifications). */
char *mcp_handle(const char *line);

/* Runs a tool; returns malloc'd compact JSON text. *is_error is set for {"error":...} results. */
char *mcp_call(const char *name, const JVal *args, int *is_error);

void mcp_serve_stdio(void);     /* blocks until stdin closes */
int  mcp_listen_tcp(int port);  /* 127.0.0.1 only; serves in background threads; 0 on failure */

#endif
