#pragma once
#include "file_drop.h"
#include <ole2.h>

// OLE exposes Explorer file drops before release, so the highlight and copy
// cursor follow the same bounds. Never request a move or virtual-file data.
static struct {
    IDropTarget target;
    LONG references;
    int64_t editor;
    bool started, registered;
} file_target;

static HRESULT STDMETHODCALLTYPE drop_query(IDropTarget *self, REFIID iid, void **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDropTarget)) return E_NOINTERFACE;
    *out = self;
    IDropTarget_AddRef(self);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE drop_ref(IDropTarget *self) {
    (void)self;
    return (ULONG)InterlockedIncrement(&file_target.references);
}
static ULONG STDMETHODCALLTYPE drop_unref(IDropTarget *self) {
    (void)self;
    return (ULONG)InterlockedDecrement(&file_target.references);
}

static bool file_position(POINTL point) {
    POINT client = {point.x, point.y};
    return ScreenToClient(bm_hwnd, &client) && drop_inside(logical(client.x), logical(client.y));
}

static HRESULT STDMETHODCALLTYPE drop_over(IDropTarget *self, DWORD keys, POINTL point, DWORD *effect) {
    (void)self; (void)keys;
    bool yes = file_target.editor == drop_zone.editor && (*effect & DROPEFFECT_COPY) && file_position(point);
    if (drop_highlight(yes)) notify();
    *effect = yes ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    return S_OK;
}

static FORMATETC shell_files(void) {
    return (FORMATETC){.cfFormat=CF_HDROP, .dwAspect=DVASPECT_CONTENT, .lindex=-1, .tymed=TYMED_HGLOBAL};
}

static HRESULT STDMETHODCALLTYPE drop_enter(IDropTarget *self, IDataObject *data, DWORD keys, POINTL point, DWORD *effect) {
    FORMATETC format = shell_files();
    file_target.editor = data && IDataObject_QueryGetData(data, &format) == S_OK ? drop_zone.editor : 0;
    return drop_over(self, keys, point, effect);
}

static HRESULT STDMETHODCALLTYPE drop_leave(IDropTarget *self) {
    (void)self;
    file_target.editor = 0;
    if (drop_highlight(false)) notify();
    return S_OK;
}

static bool shell_paths(HDROP handle) {
    LocalFiles files = {0};
    UINT n = DragQueryFileW(handle, 0xffffffffu, NULL, 0);
    if (n > DROP_LIMIT) files.count = DROP_LIMIT + 1;
    bool valid = n && n <= DROP_LIMIT;
    for (UINT i = 0; valid && i < n; ++i) {
        UINT len = DragQueryFileW(handle, i, NULL, 0);
        if (len < 4 || len > 32767) { valid = false; break; }
        wchar_t *path = calloc(len + 1, sizeof(*path));
        char *bytes = malloc(32768);
        // Reject network shares, device paths and alternate data streams.
        valid = path && bytes && DragQueryFileW(handle, i, path, len + 1) == len &&
            ((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) &&
            path[1] == L':' && path[2] == L'\\' && !wcschr(path + 2, L':');
        if (valid) {
            int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, (int)len, bytes, 32767, NULL, NULL);
            valid = size > 0 && drop_append(&files, (Bytes)bytes, (size_t)size);
        }
        free(path);
        free(bytes);
    }
    drop_submit(files, valid);
    notify();
    return valid;
}

static HRESULT STDMETHODCALLTYPE drop_receive(IDropTarget *self, IDataObject *data, DWORD keys, POINTL point, DWORD *effect) {
    drop_over(self, keys, point, effect);
    bool accepted = false;
    if (*effect == DROPEFFECT_COPY && data) {
        STGMEDIUM medium = {0};
        FORMATETC format = shell_files();
        if (SUCCEEDED(IDataObject_GetData(data, &format, &medium))) {
            if (medium.tymed == TYMED_HGLOBAL && medium.hGlobal && file_target.editor == drop_zone.editor)
                accepted = shell_paths((HDROP)medium.hGlobal);
            ReleaseStgMedium(&medium);
        }
    }
    *effect = accepted ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    return drop_leave(self);
}

static void start_file_drops(void) {
    if (file_target.started || !drop_zone.editor) return;
    file_target.started = true;
    static IDropTargetVtbl methods = {drop_query, drop_ref, drop_unref, drop_enter, drop_over, drop_leave, drop_receive};
    file_target.target.lpVtbl = &methods;
    file_target.references = 1;
    if (SUCCEEDED(OleInitialize(NULL))) {
        if (SUCCEEDED(RegisterDragDrop(bm_hwnd, &file_target.target))) {
            file_target.registered = true;
            return;
        }
        OleUninitialize();
    }
    DragAcceptFiles(bm_hwnd, TRUE);
}

static void stop_file_drops(void) {
    if (file_target.registered) {
        RevokeDragDrop(bm_hwnd);
        OleUninitialize();
    } else if (file_target.started) DragAcceptFiles(bm_hwnd, FALSE);
    bm_drop_zone(0, 0, 0, 0, 0);
}
