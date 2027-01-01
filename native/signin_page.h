#pragma once

// The listener receives the browser request before Blood verifies the state
// and exchanges the code. Give neutral instructions, never claim success or
// echo a request parameter. Only the exact URL cleanup script may run.
static const char return_to_app[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: text/html; charset=utf-8\r\n"
    "Cache-Control: no-store\r\n"
    "Referrer-Policy: no-referrer\r\n"
    "X-Content-Type-Options: nosniff\r\n"
    "Content-Security-Policy: default-src 'none'; base-uri 'none'; frame-ancestors 'none'; "
    "form-action 'none'; img-src data:; style-src 'unsafe-inline'; "
    "script-src 'sha256-4yQlCA6sut83myo/n+J0YG9sdFWm5qA32W2S+0f011U='\r\n"
    "Connection: close\r\n\r\n"
    "<!doctype html><html lang=en><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width, initial-scale=1\">"
    "<title>Return to Boltmail</title><link rel=icon href=\"data:,\">"
    "<script>history.replaceState(null,\"\",\"/\")</script>"
    "<style>"
    ":root{color-scheme:light dark;background:#fafafa;color:#141414;font:16px/1.5 system-ui,sans-serif}"
    "body{margin:0;min-height:100vh;display:grid;place-items:center;text-align:center}"
    "main{padding:24px}img{display:block;margin:auto}"
    "h1{font-size:clamp(25px,4vw,32px);font-weight:600;letter-spacing:-.035em;margin:16px 0 4px}"
    "p{margin:0;color:#646464}"
    "@media(prefers-color-scheme:dark){:root{background:#141414;color:#fff}p{color:#bababa}}"
    "</style><main><img width=96 height=96 alt=\"\" src=\"data:image/png;base64,"
#include "../assets/return-mark.inc"
    "\"><h1>Return to Boltmail</h1><p>You can close this tab and continue in the app.</p></main></html>";
