// The web page's API: other players join the party from a browser. Platform code (main/web.c on the board,
// host/ on a PC) runs the HTTP server, takes the game lock and calls webapi_handle().
#pragma once
#include <stdbool.h>

typedef struct {
    int status;                 // HTTP status
    const char *ctype;          // content type
    char *body;                 // the reply (in the buffer given), or NULL with file set
    int len;
    const char *file;           // send this file from the card instead (full path)
    char disposition[96];       // "attachment; filename=..." when it is a download
    bool reload;                // a saved game was uploaded: the screen should restart it
} WebResp;

// path without the query; query without '?'; body for POST (may be NULL)
void webapi_handle(const char *method, const char *path, const char *query, const char *body, int body_len,
                   char *out, int outmax, WebResp *r);
bool ui_running(void);
void ui_reloaded(void);         // tell the screen a new world was loaded
