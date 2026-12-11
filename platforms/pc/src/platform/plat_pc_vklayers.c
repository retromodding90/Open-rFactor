/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The Vulkan layers the loader adds to every Vulkan program by itself, its implicit layers: the overlays of other
   programs (Steam's, OBS's, RivaTuner's, Discord's, ReShade's...) and the graphics driver's own. They are read here as
   the loader reads them, written to log.txt before Vulkan starts, turned off for this program alone when rfpc.ini asks
   it (NoOverlays=1, the launcher's "Start without overlays"), and named by the crash report when a crash falls in one
   of their libraries (docs/PORTING_PC.md, "The start's safety: Vulkan's layers, the exclusive full screen and the safe
   start"). Where the loader finds them on Windows (its documentation, "Layer Discovery"): the values of the registry's
   key SOFTWARE\Khronos\Vulkan\ImplicitLayers in HKEY_LOCAL_MACHINE and in HKEY_CURRENT_USER (each value's name is a
   manifest, its data 0 when the layer is on), the display adapters' drivers (their value VulkanImplicitLayers), and the
   folders or files VK_ADD_IMPLICIT_LAYER_PATH adds (VK_IMPLICIT_LAYER_PATH instead of all of these). A manifest is a
   JSON file naming one layer ("layer") or several ("layers"). Nothing here writes the registry. */
#include "common.h"
#include "pc.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <windows.h>

#include <cfgmgr32.h>

/* One implicit layer, as its manifest describes it. */
typedef struct ImplicitLayer {
    char name[128], description[192], api_version[32], version[32];
    char manifest[PATH_CAP];
    char library[PATH_CAP];       /* a full path, or a bare file name the system's search finds */
    wchar_t library_w[MAX_PATH]; /* the same in UTF-16, for the crash report */
    char disable_var[96], disable_value[64], enable_var[96], enable_value[64];
    const char *from;     /* where it was found */
    int registry_off;     /* the registry's value is not 0: the loader leaves the manifest */
    int loaded;           /* the loader will load it */
    const char *why_off;  /* why it will not, when it will not */
} ImplicitLayer;

static ImplicitLayer *g_layers;
static int g_nlayers, g_layers_cap;
static wchar_t g_loader_path[MAX_PATH]; /* vulkan-1.dll as the program loads it */

/* ---- the manifests (JSON) ----
   A small reader for what a manifest holds: objects, arrays, strings, numbers and words. Only a layer's own keys are
   kept; every other value is skipped whole. */

typedef struct Json {
    const char *p, *end;
} Json;

static void json_space(Json *j) {
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\r' || *j->p == '\n')) j->p++;
}

/* The character c next (spaces skipped): taken, 1; else 0 and nothing taken. */
static int json_take(Json *j, char c) {
    json_space(j);
    if (j->p >= j->end || *j->p != c) return 0;
    j->p++;
    return 1;
}

/* The character c next (spaces skipped), not taken. */
static int json_at(Json *j, char c) {
    json_space(j);
    return j->p < j->end && *j->p == c;
}

static unsigned hex_value(char c) {
    if (c >= '0' && c <= '9') return (unsigned)(c - '0');
    if (c >= 'a' && c <= 'f') return (unsigned)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (unsigned)(c - 'A' + 10);
    return 0;
}

/* The escape after a backslash (j->p at its letter): the character it stands for ("é" a character beyond ASCII:
   '?', a name or a path of a manifest is ASCII in practice). */
static char json_escape(Json *j) {
    char c = *j->p++;
    unsigned v = 0;
    int k;
    switch (c) {
    case 'n': return '\n';
    case 't': return '\t';
    case 'r': return '\r';
    case 'b':
    case 'f': return ' ';
    case 'u':
        for (k = 0; k < 4 && j->p < j->end; k++) v = v * 16 + hex_value(*j->p++);
        return v < 128 ? (char)v : '?';
    default: return c; /* \" \\ \/ */
    }
}

/* A string (its opening quote next) into out (out 0: skipped); 0 when the text ends first. */
static int json_string(Json *j, char *out, size_t cap) {
    size_t n = 0;
    if (!json_at(j, '"')) return 0;
    j->p++;
    while (j->p < j->end && *j->p != '"') {
        char c = *j->p++;
        if (c == '\\' && j->p < j->end) c = json_escape(j);
        if (out && n + 1 < cap) out[n++] = c;
    }
    if (out && cap) out[n] = 0;
    if (j->p >= j->end) return 0;
    j->p++;
    return 1;
}

/* Any value skipped whole (an object or an array with all they hold); 0 when the text ends first. */
static int json_skip(Json *j) {
    int depth = 0;
    json_space(j);
    while (j->p < j->end) {
        char c = *j->p;
        if (c == '"') {
            if (!json_string(j, 0, 0)) return 0;
            if (depth == 0) return 1;
        } else if (c == '{' || c == '[') {
            depth++;
            j->p++;
        } else if (c == '}' || c == ']') {
            if (depth == 0) return 1; /* a number or a word ends where its object or array ends */
            depth--;
            j->p++;
            if (depth == 0) return 1;
        } else if (c == ',' && depth == 0) {
            return 1;
        } else {
            j->p++;
        }
    }
    return 0;
}

/* The members of an object, one by one: the next key into key and j->p at its value, 1; 0 at the object's end. *first
   is 1 before the first member. */
static int json_member(Json *j, char *key, size_t cap, int *first) {
    if (*first) {
        *first = 0;
        if (!json_take(j, '{') || json_take(j, '}')) return 0;
    } else if (!json_take(j, ',')) {
        json_take(j, '}');
        return 0;
    }
    return json_string(j, key, cap) && json_take(j, ':');
}

/* A manifest's "enable_environment" or "disable_environment": an object of one variable's name and its value. */
static void json_environment(Json *j, char *var, size_t var_cap, char *value, size_t value_cap) {
    char key[96];
    int first = 1;
    while (json_member(j, key, sizeof(key), &first)) {
        char v[64] = "";
        if (json_at(j, '"')) json_string(j, v, sizeof(v));
        else json_skip(j);
        if (!var[0]) {
            str_copy(var, var_cap, key);
            str_copy(value, value_cap, v);
        }
    }
}

/* The text field of a layer a manifest's key names, 0 for any other key. */
static char *layer_text_field(ImplicitLayer *l, const char *key, size_t *cap) {
    if (!strcmp(key, "name")) {
        *cap = sizeof(l->name);
        return l->name;
    }
    if (!strcmp(key, "description")) {
        *cap = sizeof(l->description);
        return l->description;
    }
    if (!strcmp(key, "api_version")) {
        *cap = sizeof(l->api_version);
        return l->api_version;
    }
    if (!strcmp(key, "implementation_version")) {
        *cap = sizeof(l->version);
        return l->version;
    }
    if (!strcmp(key, "library_path")) {
        *cap = sizeof(l->library);
        return l->library;
    }
    return 0;
}

/* A layer's object of a manifest, read into l. */
static void json_layer(Json *j, ImplicitLayer *l) {
    char key[64];
    int first = 1;
    while (json_member(j, key, sizeof(key), &first)) {
        size_t cap = 0;
        char *field = layer_text_field(l, key, &cap);
        if (!strcmp(key, "disable_environment"))
            json_environment(j, l->disable_var, sizeof(l->disable_var), l->disable_value, sizeof(l->disable_value));
        else if (!strcmp(key, "enable_environment"))
            json_environment(j, l->enable_var, sizeof(l->enable_var), l->enable_value, sizeof(l->enable_value));
        else if (field && json_at(j, '"')) json_string(j, field, cap);
        else json_skip(j);
    }
}

/* ---- the list ---- */

static int layer_known(const char *name) {
    int i;
    for (i = 0; i < g_nlayers; i++) {
        if (!strcmp(g_layers[i].name, name)) return 1;
    }
    return 0;
}

/* The layer's library as the loader loads it: a path with a folder is relative to its manifest's folder (unless it is
   absolute); a bare file name is found by the system's search. */
static void library_resolve(ImplicitLayer *l, const wchar_t *manifest) {
    wchar_t lib[MAX_PATH], joined[MAX_PATH * 2];
    const wchar_t *slash = wcsrchr(manifest, L'\\');
    if (!MultiByteToWideChar(CP_UTF8, 0, l->library, -1, lib, MAX_PATH)) return;
    if (!wcschr(lib, L'\\') && !wcschr(lib, L'/')) {
        wcsncpy(l->library_w, lib, MAX_PATH - 1);
        return;
    }
    if ((lib[0] && lib[1] == L':') || (lib[0] == L'\\' && lib[1] == L'\\') || !slash)
        swprintf(joined, MAX_PATH * 2, L"%ls", lib);
    else swprintf(joined, MAX_PATH * 2, L"%.*ls\\%ls", (int)(slash - manifest), manifest, lib);
    if (!GetFullPathNameW(joined, MAX_PATH, l->library_w, 0)) wcsncpy(l->library_w, joined, MAX_PATH - 1);
    pc_utf8(l->library_w, l->library, sizeof(l->library));
}

/* One layer's object of a manifest added to the list; a meta layer (it names other layers and has no library of its
   own) and a name already found are left out, as the loader leaves the second of two layers of one name. */
static void layer_add(Json *j, const wchar_t *manifest, const char *from, int registry_off) {
    ImplicitLayer l;
    memset(&l, 0, sizeof(l));
    if (!json_at(j, '{')) {
        json_skip(j);
        return;
    }
    json_layer(j, &l);
    if (!l.name[0] || !l.library[0] || layer_known(l.name)) return;
    pc_utf8(manifest, l.manifest, sizeof(l.manifest));
    library_resolve(&l, manifest);
    l.from = from;
    l.registry_off = registry_off;
    if (!LIST_ROOM(g_layers, g_layers_cap, g_nlayers + 1)) return;
    g_layers[g_nlayers++] = l;
}

/* A manifest's layers added to the list. */
static void layer_manifest_read(const wchar_t *path, const char *from, int registry_off) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    char *text;
    DWORD size, got = 0;
    Json j;
    char key[32];
    int first = 1;
    if (f == INVALID_HANDLE_VALUE) return;
    size = GetFileSize(f, 0);
    text = size != INVALID_FILE_SIZE && size < (1u << 20) ? malloc(size + 1) : 0;
    if (text && !ReadFile(f, text, size, &got, 0)) got = 0;
    CloseHandle(f);
    if (!text) return;
    j.p = text;
    j.end = text + got;
    while (json_member(&j, key, sizeof(key), &first)) {
        if (!strcmp(key, "layer")) {
            layer_add(&j, path, from, registry_off);
        } else if (!strcmp(key, "layers") && json_take(&j, '[')) {
            if (!json_take(&j, ']')) {
                do layer_add(&j, path, from, registry_off);
                while (json_take(&j, ','));
                json_take(&j, ']');
            }
        } else {
            json_skip(&j);
        }
    }
    free(text);
}

/* ---- where the loader finds them ---- */

/* The registry's list of implicit layers in HKEY_LOCAL_MACHINE or HKEY_CURRENT_USER, read only. */
static void registry_layers_read(HKEY root, const char *from) {
    HKEY k;
    DWORD i;
    if (RegOpenKeyExW(root, L"SOFTWARE\\Khronos\\Vulkan\\ImplicitLayers", 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    for (i = 0;; i++) {
        wchar_t name[MAX_PATH * 2];
        DWORD name_n = MAX_PATH * 2, type = 0, data = 0, data_n = sizeof(data);
        LONG r = RegEnumValueW(k, i, name, &name_n, 0, &type, (BYTE *)&data, &data_n);
        if (r == ERROR_NO_MORE_ITEMS) break;
        if (r != ERROR_SUCCESS || type != REG_DWORD) continue;
        layer_manifest_read(name, from, data != 0);
    }
    RegCloseKey(k);
}

/* A display adapter's (or its software component's) own implicit layers: VulkanImplicitLayers of its driver's key,
   one path or several. */
static void device_layers_read(DEVINST dev) {
    HKEY k;
    wchar_t paths[4096], *p;
    DWORD type = 0, size = sizeof(paths) - sizeof(wchar_t) * 2;
    CONFIGRET opened =
        CM_Open_DevNode_Key(dev, KEY_QUERY_VALUE, 0, RegDisposition_OpenExisting, &k, CM_REGISTRY_SOFTWARE);
    if (opened != CR_SUCCESS) return;
    memset(paths, 0, sizeof(paths));
    if (RegQueryValueExW(k, L"VulkanImplicitLayers", 0, &type, (BYTE *)paths, &size) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_MULTI_SZ)) {
        for (p = paths; *p; p += wcslen(p) + 1) layer_manifest_read(p, "the graphics driver", 0);
    }
    RegCloseKey(k);
}

/* A device of the class of software components (where a driver may also place its layers). */
static int is_software_component(DEVINST dev) {
    wchar_t guid[64];
    ULONG size = sizeof(guid);
    if (CM_Get_DevNode_Registry_PropertyW(dev, CM_DRP_CLASSGUID, 0, guid, &size, 0) != CR_SUCCESS) return 0;
    return !_wcsicmp(guid, L"{5c4c3332-344d-483c-8739-259e934c9cc8}");
}

/* The display adapters present and their software components, as the loader looks through them. */
static void driver_layers_read(void) {
    static const wchar_t display_class[] = L"{4d36e968-e325-11ce-bfc1-08002be10318}";
    const ULONG flags = CM_GETIDLIST_FILTER_CLASS | CM_GETIDLIST_FILTER_PRESENT;
    ULONG size = 0;
    wchar_t *ids, *id;
    if (CM_Get_Device_ID_List_SizeW(&size, display_class, flags) != CR_SUCCESS || !size) return;
    ids = calloc(size, sizeof(wchar_t));
    if (!ids || CM_Get_Device_ID_ListW(display_class, ids, size, flags) != CR_SUCCESS) {
        free(ids);
        return;
    }
    for (id = ids; *id; id += wcslen(id) + 1) {
        DEVINST dev, child;
        if (CM_Locate_DevNodeW(&dev, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) continue;
        device_layers_read(dev);
        if (CM_Get_Child(&child, dev, 0) != CR_SUCCESS) continue;
        do {
            if (is_software_component(child)) device_layers_read(child);
        } while (CM_Get_Sibling(&child, child, 0) == CR_SUCCESS);
    }
    free(ids);
}

/* The manifests of an environment variable's list of folders or files separated by ';' (VK_ADD_IMPLICIT_LAYER_PATH,
   VK_IMPLICIT_LAYER_PATH): a folder's *.json. */
static void path_layers_read(const char *var) {
    wchar_t name[64], list[4096], *item, *next;
    DWORD n;
    if (!MultiByteToWideChar(CP_UTF8, 0, var, -1, name, 64)) return;
    n = GetEnvironmentVariableW(name, list, 4096);
    if (!n || n >= 4096) return;
    for (item = list; item && *item; item = next) {
        WIN32_FIND_DATAW fd;
        wchar_t pattern[MAX_PATH + 8], file[MAX_PATH * 2];
        HANDLE h;
        DWORD attr;
        next = wcschr(item, L';');
        if (next) *next++ = 0;
        attr = GetFileAttributesW(item);
        if (attr == INVALID_FILE_ATTRIBUTES) continue;
        if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            layer_manifest_read(item, var, 0);
            continue;
        }
        swprintf(pattern, MAX_PATH + 8, L"%ls\\*.json", item);
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            swprintf(file, MAX_PATH * 2, L"%ls\\%ls", item, fd.cFileName);
            layer_manifest_read(file, var, 0);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

/* The program runs as an administrator: the loader then reads neither HKEY_CURRENT_USER's layers nor the paths of
   the environment. */
static int running_elevated(void) {
    HANDLE t;
    TOKEN_ELEVATION e;
    DWORD n = 0;
    int up = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return 0;
    if (GetTokenInformation(t, TokenElevation, &e, sizeof(e), &n)) up = e.TokenIsElevated != 0;
    CloseHandle(t);
    return up;
}

/* ---- the loader's rules ---- */

static int contains_ci(const char *text, const char *part, size_t n) {
    for (; *text; text++) {
        if (!_strnicmp(text, part, n)) return 1;
    }
    return n == 0;
}

/* A name of a layer against one item of VK_LOADER_LAYERS_ENABLE or _DISABLE: the name, or a part of it with '*' at
   its start, its end or both. */
static int name_matches(const char *pattern, const char *name) {
    size_t n = strlen(pattern), m = strlen(name);
    int head = n > 0 && pattern[0] == '*';
    int tail = n > (size_t)head && pattern[n - 1] == '*';
    size_t core = n - (size_t)head - (size_t)tail;
    const char *part = pattern + head;
    if (head && tail) return contains_ci(name, part, core);
    if (head) return m >= core && !_strnicmp(name + m - core, part, core);
    if (tail) return m >= core && !_strnicmp(name, part, core);
    return !_stricmp(pattern, name);
}

/* An environment variable's list of layers (VK_LOADER_LAYERS_ENABLE or _DISABLE, separated by ',') names this
   implicit layer: by its name, or ~all~ or ~implicit~. */
static int filter_names(const char *var, const char *name) {
    char list[1024], *item, *next;
    DWORD n = GetEnvironmentVariableA(var, list, sizeof(list));
    if (!n || n >= sizeof(list)) return 0;
    for (item = list; item; item = next) {
        next = strchr(item, ',');
        if (next) *next++ = 0;
        while (*item == ' ') item++;
        if (!strcmp(item, "~all~") || !strcmp(item, "~implicit~") || (item[0] && name_matches(item, name))) return 1;
    }
    return 0;
}

static int environment_is(const char *var, const char *value) {
    char now[256];
    DWORD n = GetEnvironmentVariableA(var, now, sizeof(now));
    return n && n < sizeof(now) && !_stricmp(now, value);
}

/* Whether the loader will load a layer, by its rules (its documentation, "Layer Filtering" and "Implicit Layers"):
   VK_LOADER_LAYERS_ENABLE first, then VK_LOADER_LAYERS_DISABLE, then the registry's value (not 0: off), the layer's
   disable_environment (set: off) and its enable_environment (only when it holds its value). The settings file of the
   Vulkan Configurator is not read. */
static void layer_state(ImplicitLayer *l) {
    l->loaded = 0;
    if (filter_names("VK_LOADER_LAYERS_ENABLE", l->name)) l->loaded = 1;
    else if (filter_names("VK_LOADER_LAYERS_DISABLE", l->name)) l->why_off = "off by VK_LOADER_LAYERS_DISABLE";
    else if (l->registry_off) l->why_off = "off in the registry";
    else if (l->disable_var[0] && GetEnvironmentVariableA(l->disable_var, 0, 0)) l->why_off = "off by its variable";
    else if (l->enable_var[0] && !environment_is(l->enable_var, l->enable_value)) l->why_off = "only with its variable";
    else l->loaded = 1;
}

/* ---- the option NoOverlays ---- */

/* Option NoOverlays (rfpc.ini, the launcher's "Start without overlays"; off by default): the implicit layers turned off
   for this program alone, in its own environment, which the loader reads when Vulkan starts (never the registry, never
   another program): VK_LOADER_LAYERS_DISABLE=~implicit~ for the loaders that read it (1.3.234 and later), and each
   layer's own disable_environment for the older ones. */
static void overlays_off(void) {
    char before[512], value[600], said[1024];
    size_t n;
    int i;
    DWORD had = GetEnvironmentVariableA("VK_LOADER_LAYERS_DISABLE", before, sizeof(before));
    if (had && had < sizeof(before) && !strstr(before, "~implicit~"))
        snprintf(value, sizeof(value), "%s,~implicit~", before);
    else str_copy(value, sizeof(value), "~implicit~");
    SetEnvironmentVariableA("VK_LOADER_LAYERS_DISABLE", value);
    n = (size_t)snprintf(said, sizeof(said), "VK_LOADER_LAYERS_DISABLE=%s", value);
    for (i = 0; i < g_nlayers; i++) {
        ImplicitLayer *l = &g_layers[i];
        const char *v = l->disable_value[0] ? l->disable_value : "1";
        if (l->disable_var[0]) {
            SetEnvironmentVariableA(l->disable_var, v);
            if (n < sizeof(said)) n += (size_t)snprintf(said + n, sizeof(said) - n, ", %s=%s", l->disable_var, v);
        }
        if (l->loaded) l->why_off = "off (NoOverlays)";
        l->loaded = 0;
    }
    pc_log("vulkan: NoOverlays 1 (the launcher's \"Start without overlays\"): the implicit layers turned off for this "
           "program alone: %s",
           said);
}

/* ---- the loader ---- */

/* The Vulkan loader the program will use (vulkan-1.dll as SDL loads it: the program's folder first, then the system's)
   and its file's version; 0 when there is none. It stays loaded: SDL takes it next. */
static int loader_read(char *version, size_t cap) {
    HMODULE m = LoadLibraryW(L"vulkan-1.dll");
    HRSRC r;
    const unsigned char *p = 0;
    DWORD size = 0, k;
    str_copy(version, cap, "unknown");
    if (!m) return 0;
    if (!GetModuleFileNameW(m, g_loader_path, MAX_PATH)) g_loader_path[0] = 0;
    r = FindResourceW(m, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16) /* RT_VERSION */);
    if (r) {
        HGLOBAL g = LoadResource(m, r);
        p = g ? (const unsigned char *)LockResource(g) : 0;
        size = SizeofResource(m, r);
    }
    /* the file's version: the fixed part of the version resource, found by its signature */
    for (k = 0; p && k + sizeof(VS_FIXEDFILEINFO) <= size; k += 4) {
        const VS_FIXEDFILEINFO *f = (const VS_FIXEDFILEINFO *)(p + k);
        if (f->dwSignature != 0xFEEF04BDu) continue;
        snprintf(version, cap, "%u.%u.%u.%u", (unsigned)HIWORD(f->dwFileVersionMS),
                 (unsigned)LOWORD(f->dwFileVersionMS), (unsigned)HIWORD(f->dwFileVersionLS),
                 (unsigned)LOWORD(f->dwFileVersionLS));
        break;
    }
    return 1;
}

/* ---- the start ---- */

static void layers_log(const char *loader_version, int elevated) {
    char path[PATH_CAP];
    int i, on = 0;
    for (i = 0; i < g_nlayers; i++) on += g_layers[i].loaded;
    pc_utf8(g_loader_path, path, sizeof(path));
    pc_log("vulkan: the loader %s, version %s; %d implicit layer%s found, %d loaded%s", path[0] ? path : "vulkan-1.dll",
           loader_version, g_nlayers, g_nlayers == 1 ? "" : "s", on,
           elevated ? " (the program runs as an administrator: HKEY_CURRENT_USER's layers and the paths of the "
                      "environment are not read, as the loader does)"
                    : "");
    for (i = 0; i < g_nlayers; i++) {
        const ImplicitLayer *l = &g_layers[i];
        char off[160] = "";
        const char *value = l->disable_value[0] ? l->disable_value : "1";
        if (l->disable_var[0]) snprintf(off, sizeof(off), " (%s=%s turns it off)", l->disable_var, value);
        pc_log("vulkan: implicit layer %s (\"%s\"), version %s, Vulkan %s, its library %s, from %s %s: %s%s", l->name,
               l->description, l->version[0] ? l->version : "?", l->api_version[0] ? l->api_version : "?", l->library,
               l->from, l->manifest, l->loaded ? "loaded" : l->why_off, off);
    }
}

void pc_vk_layers_start(void) {
    char version[48];
    int elevated = running_elevated(), i;
    g_nlayers = 0;
    if (!elevated && GetEnvironmentVariableW(L"VK_IMPLICIT_LAYER_PATH", 0, 0)) {
        path_layers_read("VK_IMPLICIT_LAYER_PATH");
    } else {
        if (!elevated) path_layers_read("VK_ADD_IMPLICIT_LAYER_PATH");
        registry_layers_read(HKEY_LOCAL_MACHINE, "HKLM");
        if (!elevated) registry_layers_read(HKEY_CURRENT_USER, "HKCU");
        driver_layers_read();
    }
    for (i = 0; i < g_nlayers; i++) layer_state(&g_layers[i]);
    if (pc_setting_int("NoOverlays", 0)) overlays_off();
    /* the loader loaded once the environment is the program's for good */
    loader_read(version, sizeof(version));
    layers_log(version, elevated);
}

/* ---- the crash report ---- */

static const wchar_t *file_name_of(const wchar_t *path) {
    const wchar_t *s = wcsrchr(path, L'\\');
    return s ? s + 1 : path;
}

int pc_vk_module_named(const wchar_t *path, char *out, size_t cap) {
    char p[PATH_CAP];
    int i;
    for (i = 0; i < g_nlayers; i++) {
        const ImplicitLayer *l = &g_layers[i];
        int bare = !wcschr(l->library_w, L'\\');
        if (!l->library_w[0] || _wcsicmp(bare ? file_name_of(path) : path, l->library_w)) continue;
        snprintf(out, cap, "the Vulkan layer %s (\"%s\"), its library %s", l->name, l->description, l->library);
        return 1;
    }
    if (g_loader_path[0] && !_wcsicmp(path, g_loader_path)) {
        pc_utf8(g_loader_path, p, sizeof(p));
        snprintf(out, cap, "the Vulkan loader, %s", p);
        return 2;
    }
    return 0;
}
