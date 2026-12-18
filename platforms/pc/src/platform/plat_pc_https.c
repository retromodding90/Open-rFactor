/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A small text read over HTTPS on the PC (plat.h, plat_https_start): Windows' own WinHTTP, whose certificates and
   proxy are the system's, on a thread of its own so that no frame waits for it. docs/PORTING_PC.md, "The network
   (multiplayer)". */
#include "plat.h"

#include "pc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>
#include <winhttp.h>

#define STEP_MS 5000 /* each step: the name, the connection, the question, each piece of the answer */

typedef struct HttpsRead {
    wchar_t address[512], host[256], path[512];
    URL_COMPONENTS parts;
    HINTERNET session, connection, request;
    char *data;
    int most, size;
    char why[160];
} HttpsRead;

static HttpsRead *s_read; /* the one under way, its thread's until s_over */
static volatile LONG s_over;

static int failed(HttpsRead *r, const char *what) {
    snprintf(r->why, sizeof(r->why), "%s (error %lu)", what, GetLastError());
    return 0;
}

static int on_this_machine(const HttpsRead *r) {
    return wcscmp(r->host, L"127.0.0.1") == 0;
}

static int address_split(HttpsRead *r) {
    r->parts.dwStructSize = sizeof(r->parts);
    r->parts.lpszHostName = r->host;
    r->parts.dwHostNameLength = sizeof(r->host) / sizeof(r->host[0]);
    r->parts.lpszUrlPath = r->path;
    r->parts.dwUrlPathLength = sizeof(r->path) / sizeof(r->path[0]);
    if (!WinHttpCrackUrl(r->address, 0, 0, &r->parts)) return failed(r, "not an address");
    if (r->parts.nScheme == INTERNET_SCHEME_HTTPS || on_this_machine(r)) return 1;
    snprintf(r->why, sizeof(r->why), "not an HTTPS address");
    return 0;
}

static int session_open(HttpsRead *r) {
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    DWORD proxy = on_this_machine(r) ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;
    r->session = WinHttpOpen(L"Open-rFactor", proxy, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!r->session) return failed(r, "WinHTTP does not start");
    WinHttpSetTimeouts(r->session, STEP_MS, STEP_MS, STEP_MS, STEP_MS);
    if (!WinHttpSetOption(r->session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
        /* (a Windows without TLS 1.3) */
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(r->session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
    return 1;
}

static int question_send(HttpsRead *r) {
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD without = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD flags = WINHTTP_FLAG_REFRESH | (r->parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    DWORD code = 0, size = sizeof(code);
    r->connection = WinHttpConnect(r->session, r->host, r->parts.nPort, 0);
    if (r->connection)
        r->request = WinHttpOpenRequest(r->connection, L"GET", r->path, 0, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!r->request) return failed(r, "no connection");
    WinHttpSetOption(r->request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
    WinHttpSetOption(r->request, WINHTTP_OPTION_DISABLE_FEATURE, &without, sizeof(without));
    if (!WinHttpSendRequest(r->request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(r->request, 0))
        return failed(r, "no answer");
    if (!WinHttpQueryHeaders(r->request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX))
        return failed(r, "an answer without a code");
    if (code == 200) return 1;
    snprintf(r->why, sizeof(r->why), "the site answered %lu", code);
    return 0;
}

/* The answer's bytes: one more than the most allowed is asked, so that a longer one shows itself. */
static int answer_read(HttpsRead *r) {
    ULONGLONG until = GetTickCount64() + STEP_MS;
    DWORD got = 1;
    while (got) {
        if (!WinHttpReadData(r->request, r->data + r->size, (DWORD)(r->most + 1 - r->size), &got))
            return failed(r, "the answer was cut");
        r->size += (int)got;
        if (r->size > r->most) {
            snprintf(r->why, sizeof(r->why), "an answer of more than %d bytes", r->most);
            return 0;
        }
        if (GetTickCount64() > until) {
            snprintf(r->why, sizeof(r->why), "too slow an answer");
            return 0;
        }
    }
    if (!r->size) snprintf(r->why, sizeof(r->why), "an empty answer");
    return r->size > 0;
}

static DWORD WINAPI read_thread(void *context) {
    HttpsRead *r = context;
    if (!address_split(r) || !session_open(r) || !question_send(r) || !answer_read(r)) r->size = -1;
    if (r->request) WinHttpCloseHandle(r->request);
    if (r->connection) WinHttpCloseHandle(r->connection);
    if (r->session) WinHttpCloseHandle(r->session);
    InterlockedExchange(&s_over, 1);
    return 0;
}

int plat_https_start(const char *address, int most) {
    HttpsRead *r;
    HANDLE thread;
    if (s_read || !address || most <= 0) return 0;
    r = calloc(1, sizeof(*r));
    if (r) r->data = malloc((size_t)most + 1);
    if (!r || !r->data || !MultiByteToWideChar(CP_UTF8, 0, address, -1, r->address, sizeof(r->address) / sizeof(r->address[0]))) {
        if (r) free(r->data);
        free(r);
        return 0;
    }
    r->most = most;
    s_over = 0;
    s_read = r;
    thread = CreateThread(0, 0, read_thread, r, 0, 0);
    if (!thread) {
        s_read = 0;
        free(r->data);
        free(r);
        return 0;
    }
    CloseHandle(thread);
    pc_net_address_asked();
    return 1;
}

int plat_https_take(void *out, int cap, char *why, size_t why_cap) {
    HttpsRead *r = s_read;
    int size;
    if (!r || !InterlockedCompareExchange(&s_over, 0, 0)) return 0;
    size = r->size;
    if (size > cap) {
        snprintf(why, why_cap, "no room for %d bytes", size);
        size = -1;
    } else if (size > 0) {
        memcpy(out, r->data, (size_t)size);
    } else {
        snprintf(why, why_cap, "%s", r->why);
    }
    free(r->data);
    free(r);
    s_read = 0;
    return size;
}
