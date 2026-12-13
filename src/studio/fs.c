// MIT License

// Copyright (c) 2017 Vadim Grigoruk @nesbox // grigoruk@gmail.com

// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:

// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.

// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "studio/paths.h"
#include "studio/system.h"
#include "fs.h"
#include "fsmount.h"
#include "net.h"
#include "ext/json.h"
#include "cart.h"
#include "tools.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(TIC80_PRO)
#include "studio/project.h"
#endif

#if defined(BAREMETALPI)
#ifdef EN_DEBUG
#define dbg(...) printf(__VA_ARGS__)
#else
#define dbg(...)
#endif
#endif

#if defined(BAREMETALPI)
#include "../../circle-stdlib/libs/circle/addon/fatfs/ff.h"
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#endif

#if defined(__TIC_WINDOWS__)
#include <direct.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif

#if defined(__TIC_WINDOWS__)
#define SLASH_SYMBOL ('\\')
#else
#define SLASH_SYMBOL ('/')
#endif

#if defined(__TIC_MACOSX__)
#include <mach-o/dyld.h>
#endif

static const char* PublicDir = TIC_HOST;

// The shelf mount is a native-build and tic80.com-web-IDE feature: the web
// build authenticates with the site's session, the editorless export and the
// bare-metal build have no shelf. The web IDE's change owns its auth.
#if (defined(BUILD_EDITORS) || defined(BUILD_SURF)) && !defined(BAREMETALPI)
#define TIC_SHELF_MOUNT
#define TIC_SHELF_ROOT TIC_HOST "/" TIC_SHELF_DIR
#endif

// One entry of the site's last listing: the name, display title, fetch hash
// and the server's own id, which the caller sees as an opaque token.
typedef struct
{
    char name[TICNAME_MAX];
    char title[TICNAME_MAX];
    char hash[TICNAME_MAX];
    s32 id;
    bool dir;
} SiteEntry;

struct tic_fs
{
    char dir[TICNAME_MAX];
    char work[TICNAME_MAX];
    tic_net* net;

    const fs_mount_ops* mount; // the contract test's fake provider
    tic_fs_remote remote;      // the account the shelf mount reads

    struct
    {
        bool valid;
        char dir[TICNAME_MAX];
        SiteEntry* items;
        s32 count;
    } site;
};

#if defined(__EMSCRIPTEN__)
void syncfs()
{
    // clang-format off
    EM_ASM({Module.syncFSRequests++;});
    // clang-format on
}
#endif

const char* tic_fs_pathroot(tic_fs* fs, const char* name)
{
    static char path[TICNAME_MAX * 3];

    snprintf(path, sizeof path, "%s%s", fs->dir, name);

#if defined(__TIC_WINDOWS__)
    char* ptr = path;
    while(*ptr)
    {
        if(*ptr == '/') *ptr = SLASH_SYMBOL;
        ptr++;
    }
#endif

    return path;
}

const char* tic_fs_path(tic_fs* fs, const char* name)
{
    static char path[TICNAME_MAX * 2];

    if(*name == '/')
        snprintf(path, sizeof path, "%s", name + 1);
    else if(strlen(fs->work))
        snprintf(path, sizeof path, "%s/%s", fs->work, name);
    else
        snprintf(path, sizeof path, "%s", name);

    return tic_fs_pathroot(fs, path);
}

const char* tic_fs_savefile(tic_fs* fs, const char* name, const void* data, s32 size)
{
    const char* path = tic_fs_path(fs, name);

    if(fs_write(path, data, size))
        return path;

    // The working directory cannot take the file (a mount with no local
    // storage, a read-only folder): the app root does.
    path = tic_fs_pathroot(fs, name);

    return fs_write(path, data, size) ? path : NULL;
}

static bool isRoot(tic_fs* fs)
{
    return fs->work[0] == '\0';
}

bool tic_fs_isroot(tic_fs* fs)
{
    return isRoot(fs);
}

static bool isPublicRoot(tic_fs* fs)
{
    return strcmp(fs->work, PublicDir) == 0;
}

static bool isPublic(tic_fs* fs)
{
    const size_t len = strlen(PublicDir);

    return strncmp(fs->work, PublicDir, len) == 0 && (fs->work[len] == '\0' || fs->work[len] == '/');
}

#if defined(TIC_SHELF_MOUNT)
// The shelf is a flat store: its cwd is its nested root.
static bool isShelf(tic_fs* fs)
{
    return strcmp(fs->work, TIC_SHELF_ROOT) == 0;
}
#endif

bool tic_fs_signedin(tic_fs* fs)
{
    return fs->remote.signed_in && fs->remote.signed_in(fs->remote.data);
}

void tic_fs_set_remote(tic_fs* fs, const tic_fs_remote* remote)
{
    fs->remote = remote ? *remote : (tic_fs_remote){0};
}

const char* tic_fs_size_text(s64 bytes, char* out, s32 size)
{
    static const struct
    {
        s64 unit;
        const char* name;
    } Units[] = {
        {1024LL * 1024 * 1024, "GB"},
        {1024LL * 1024, "MB"},
        {1024LL, "KB"},
    };

    for(s32 i = 0; i < COUNT_OF(Units); i++)
    {
        if(bytes >= Units[i].unit)
        {
            if(bytes % Units[i].unit == 0)
                snprintf(out, size, "%lld %s", (long long)(bytes / Units[i].unit), Units[i].name);
            else
                snprintf(out, size, "%.1f %s", (double)bytes / Units[i].unit, Units[i].name);

            return out;
        }
    }

    snprintf(out, size, "%lld bytes", (long long)bytes);
    return out;
}

#if defined(__TIC_WINDOWS__)

typedef wchar_t FsString;

#define __FS_WIDE(x) L##x
#define FS_WIDE(x)   __FS_WIDE(x)

static const FsString* utf8ToString(const char* str)
{
    FsString* wstr = malloc(TICNAME_MAX * sizeof(FsString));

    MultiByteToWideChar(CP_UTF8, 0, str, TICNAME_MAX, wstr, TICNAME_MAX);

    return wstr;
}

static const char* stringToUtf8(const FsString* wstr)
{
    char* str = malloc(TICNAME_MAX * sizeof(char));

    WideCharToMultiByte(CP_UTF8, 0, wstr, TICNAME_MAX, str, TICNAME_MAX, 0, 0);

    return str;
}

#if defined(__TIC_WIN7__)

time_t FileTimeToTimeT(FILETIME* ft)
{
    ULARGE_INTEGER ull;
    ull.LowPart = ft->dwLowDateTime;
    ull.HighPart = ft->dwHighDateTime;
    return (time_t)((ull.QuadPart / 10000000ULL) - 11644473600ULL);
}

// There is a bug in the toolchain when compiling with v141_xp
// This shim is a workaround for that, using GetFileAttributesEx
// see https://stackoverflow.com/questions/32452777/visual-c-2015-express-stat-not-working-on-windows-xp
static int _wstat_win32_shim(const wchar_t* path, struct _stat* buffer)
{
    WIN32_FILE_ATTRIBUTE_DATA fileInfo;
    if(!GetFileAttributesExW(path, GetFileExInfoStandard, &fileInfo))
    {
        return -1;
    }

    memset(buffer, 0, sizeof(struct _stat));

    buffer->st_mode = _S_IREAD;
    if(!(fileInfo.dwFileAttributes & FILE_ATTRIBUTE_READONLY))
    {
        buffer->st_mode |= _S_IWRITE;
    }
    if(fileInfo.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
    {
        buffer->st_mode |= _S_IFDIR;
    }
    else
    {
        buffer->st_mode |= _S_IFREG;
    }

    // Set the file size
    buffer->st_size = ((_off_t)fileInfo.nFileSizeHigh << 32) | fileInfo.nFileSizeLow;

    // Set the file times
    buffer->st_mtime = FileTimeToTimeT(&fileInfo.ftLastWriteTime);
    buffer->st_atime = FileTimeToTimeT(&fileInfo.ftLastAccessTime);
    buffer->st_ctime = FileTimeToTimeT(&fileInfo.ftCreationTime);
    return 0;
}

#endif

#define freeString(S) free((void*)S)

#define TIC_DIR         _WDIR
#define tic_dirent      _wdirent
#define tic_stat_struct _stat

#define tic_opendir  _wopendir
#define tic_readdir  _wreaddir
#define tic_closedir _wclosedir
#define tic_rmdir    _wrmdir

// use the shim (see above) if we're targeting Windows XP
#if defined(__TIC_WIN7__)
#define tic_stat _wstat_win32_shim
#else
#define tic_stat _wstat
#endif
#define tic_remove      _wremove
#define tic_fopen       _wfopen
#define tic_mkdir(name) _wmkdir(name)
#define tic_strncpy     wcsncpy
#define tic_strncat     wcsncat
#define tic_strlen      wcslen

#else

typedef char FsString;

#define FS_WIDE(x) (x)

#define utf8ToString(S) (S)
#define stringToUtf8(S) (S)

#define freeString(S)

#define TIC_DIR         DIR
#define tic_dirent      dirent
#define tic_stat_struct stat

#define tic_opendir     opendir
#define tic_readdir     readdir
#define tic_closedir    closedir
#define tic_rmdir       rmdir
#define tic_stat        stat
#define tic_remove      remove
#define tic_fopen       fopen
#define tic_mkdir(name) mkdir(name, 0777)
#define tic_strncpy     strncpy
#define tic_strncat     strncat
#define tic_strlen      strlen

#endif

static const char* baseName(const char* path)
{
    const char* ptr = path + strlen(path);

    while(ptr > path && ptr[-1] != '/' && ptr[-1] != '\\')
        --ptr;

    return ptr;
}

static fs_result localError(fs_code code)
{
    switch(code)
    {
        case FS_NOT_FOUND: return (fs_result){code, "not found"};
        case FS_DENIED: return (fs_result){code, "access denied"};
        case FS_QUOTA: return (fs_result){code, "no space left"};
        case FS_UNSUPPORTED: return (fs_result){code, "not supported"};
        default: return (fs_result){code, "I/O error"};
    }
}

#if !defined(BAREMETALPI)
static fs_code errorCode(int error)
{
    switch(error)
    {
        case ENOENT: return FS_NOT_FOUND;
        case EACCES:
        case EPERM: return FS_DENIED;
        case ENOSPC: return FS_QUOTA;
        default: return FS_IO;
    }
}
#endif

// Bounded copies keep the compiler's truncation checks quiet and the result safe.
static void copyString(char* out, s32 size, const char* text)
{
    if(size <= 0)
        return;

    s32 len = (s32)strlen(text);

    if(len > size - 1)
        len = size - 1;

    memcpy(out, text, len);
    out[len] = '\0';
}

#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
static void appendString(char* out, s32 size, const char* text)
{
    s32 len = (s32)strlen(out);

    if(len > size)
        len = size;

    copyString(out + len, size - len, text);
}
#endif

// Every unified path is the mount's own: a host path never reaches outside it.
static const char* localPath(tic_fs* fs, const char* path)
{
    return tic_fs_path(fs, path);
}

static void* localRead(const char* path, s32* size, fs_result* result)
{
#if defined(BAREMETALPI)
    FILINFO info;
    FRESULT res = f_stat(path, &info);

    if(res != FR_OK)
    {
        *result = localError(FS_NOT_FOUND);
        return NULL;
    }

    FIL file;
    res = f_open(&file, path, FA_READ | FA_OPEN_EXISTING);

    if(res != FR_OK)
    {
        *result = localError(FS_IO);
        return NULL;
    }

    u8* buffer = malloc(info.fsize ? info.fsize : 1);
    UINT read = 0;

    if(buffer)
        res = f_read(&file, buffer, info.fsize, &read);

    f_close(&file);

    if(!buffer || res != FR_OK || read != info.fsize)
    {
        free(buffer);
        *result = localError(FS_IO);
        return NULL;
    }

    *size = (s32)info.fsize;
    *result = (fs_result){FS_OK, NULL};
    return buffer;
#else
    errno = 0;

    const FsString* pathString = utf8ToString(path);
    FILE* file = tic_fopen(pathString, FS_WIDE("rb"));
    freeString(pathString);

    if(!file)
    {
        *result = localError(errorCode(errno));
        return NULL;
    }

    void* buffer = NULL;
    long end = -1;

    if(fseek(file, 0, SEEK_END) == 0)
        end = ftell(file);

    if(end >= 0 && fseek(file, 0, SEEK_SET) == 0)
    {
        buffer = malloc(end ? (size_t)end : 1);

        if(buffer && end && fread(buffer, 1, (size_t)end, file) != (size_t)end)
        {
            free(buffer);
            buffer = NULL;
        }
    }

    fclose(file);

    if(!buffer)
    {
        *result = localError(errorCode(errno));
        return NULL;
    }

    *size = (s32)end;
    *result = (fs_result){FS_OK, NULL};
    return buffer;
#endif
}

static fs_result localWrite(const char* path, const void* bytes, s32 size)
{
#if defined(BAREMETALPI)
    FIL file;
    FRESULT res = f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS);

    if(res != FR_OK)
        return localError(FS_IO);

    UINT written = 0;
    res = f_write(&file, bytes, size, &written);
    f_close(&file);

    return res == FR_OK && written == (UINT)size ? (fs_result){FS_OK, NULL} : localError(FS_IO);
#else
    errno = 0;

    const FsString* pathString = utf8ToString(path);
    FILE* file = tic_fopen(pathString, FS_WIDE("wb"));
    freeString(pathString);

    if(!file)
        return localError(errorCode(errno));

    if(size > 0 && fwrite(bytes, 1, (size_t)size, file) != (size_t)size)
    {
        int error = errno;
        fclose(file);
        return localError(errorCode(error));
    }

    if(fclose(file) != 0)
        return localError(errorCode(errno));

#if defined(__EMSCRIPTEN__)
    syncfs();
#endif

    return (fs_result){FS_OK, NULL};
#endif
}

typedef struct
{
    char name[TICNAME_MAX];
    const char* title; // display title, NULL when the name is the title
    bool dir;
} LocalEntry;

typedef struct
{
    LocalEntry* items;
    s32 count;
} LocalListData;

static bool localListItem(const char* name, const char* title, const char* hash, s32 id, void* data, bool dir)
{
    (void)title;
    (void)hash;
    (void)id;

    LocalListData* list = data;

    list->items = realloc(list->items, sizeof(LocalEntry) * (list->count + 1));

    if(!list->items)
        return false;

    LocalEntry* entry = &list->items[list->count++];
    snprintf(entry->name, sizeof entry->name, "%s", name);
    entry->title = NULL;
    entry->dir = dir;

    return true;
}

static int localItemCmp(const void* a, const void* b)
{
    const LocalEntry* left = a;
    const LocalEntry* right = b;

    if(left->dir != right->dir)
        return left->dir ? -1 : 1;

    const char* l = left->name;
    const char* r = right->name;

    while(*l && *r)
    {
        int dl = tolower((u8)*l);
        int dr = tolower((u8)*r);

        if(dl != dr)
            return dl - dr;

        l++;
        r++;
    }

    return tolower((u8)*l) - tolower((u8)*r);
}

static void localList(tic_fs* fs, const char* path, fs_list_item_cb onItem, fs_list_done_cb onDone, void* data)
{
    // A copy: a callback starting another operation must not move the path being read.
    char resolved[TICNAME_MAX];
    copyString(resolved, sizeof resolved, localPath(fs, path));
    bool root = isRoot(fs) && (!*path || (path[0] == '/' && !path[1]));

    LocalListData list = {0};

#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
    if(root)
    {
        LocalEntry* items = realloc(list.items, sizeof(LocalEntry) * (list.count + 1));

        if(items)
        {
            list.items = items;
            snprintf(list.items[list.count].name, sizeof list.items[list.count].name, "%s", PublicDir);
            list.items[list.count].title = NULL;
            list.items[list.count++].dir = true;
        }
    }
#else
    (void)root;
#endif

    if(!fs_isdir(resolved))
    {
        free(list.items);
        onDone(NULL, localError(FS_NOT_FOUND), data);
        return;
    }

    fs_enum(resolved, localListItem, &list);

    if(list.count > 0)
        qsort(list.items, list.count, sizeof *list.items, localItemCmp);

    for(s32 i = 0; i < list.count; i++)
    {
        fs_item item = {list.items[i].name, list.items[i].title, list.items[i].dir, -1, 0, 0};

        if(!onItem(&item, data))
            break;
    }

    free(list.items);

    onDone(NULL, (fs_result){FS_OK, NULL}, data);
}

static void localLoad(tic_fs* fs, const char* path, s32 token, fs_load_done_cb onDone, void* data)
{
    (void)token;

    char resolved[TICNAME_MAX];
    copyString(resolved, sizeof resolved, localPath(fs, path));

    s32 size = 0;
    fs_result result;
    void* bytes = localRead(resolved, &size, &result);

    if(!bytes)
    {
        onDone(NULL, NULL, 0, result, data);
        return;
    }

    // The name as asked: a nested cart keeps its folder, so a save follows it.
    char name[TICNAME_MAX];
    copyString(name, sizeof name, path);

    onDone(name, bytes, size, (fs_result){FS_OK, NULL}, data);
    free(bytes);
}

static void localSave(tic_fs* fs, const char* path, const void* bytes, s32 size, fs_save_done_cb onDone, void* data)
{
    char resolved[TICNAME_MAX];
    copyString(resolved, sizeof resolved, localPath(fs, path));

    char name[TICNAME_MAX];
    copyString(name, sizeof name, baseName(path));

    onDone(name, localWrite(resolved, bytes, size), data);
}

static void localDelete(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    char resolved[TICNAME_MAX];
    copyString(resolved, sizeof resolved, localPath(fs, path));

    if(!fs_exists(resolved))
    {
        onDone(localError(FS_NOT_FOUND), data);
        return;
    }

    fs_result result = (fs_result){FS_OK, NULL};

#if defined(BAREMETALPI)
    if(f_unlink(resolved) != FR_OK)
        result = localError(FS_IO);
#else
    errno = 0;

#if defined(__TIC_WINDOWS__)
    const FsString* pathString = utf8ToString(resolved);
    int ret = fs_isdir(resolved) ? tic_rmdir(pathString) : tic_remove(pathString);
    freeString(pathString);
#else
    int ret = fs_isdir(resolved) ? tic_rmdir(resolved) : tic_remove(resolved);
#endif

    if(ret != 0)
        result = localError(errorCode(errno));

#if defined(__EMSCRIPTEN__)
    syncfs();
#endif
#endif

    onDone(result, data);
}

static void localMkdir(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    char resolved[TICNAME_MAX];
    copyString(resolved, sizeof resolved, localPath(fs, path));

    fs_result result = (fs_result){FS_OK, NULL};

#if defined(BAREMETALPI)
    if(f_mkdir(resolved) != FR_OK)
        result = localError(FS_IO);
#else
    errno = 0;

    const FsString* pathString = utf8ToString(resolved);
    int ret = tic_mkdir(pathString);
    int error = errno;
    freeString(pathString);

    if(ret != 0)
        result = error == EEXIST ? (fs_result){FS_IO, "the folder exists"} : localError(errorCode(error));

#if defined(__EMSCRIPTEN__)
    syncfs();
#endif
#endif

    onDone(result, data);
}

static void localOpen(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    tic_sys_open_path(localPath(fs, path));
    onDone((fs_result){FS_OK, NULL}, data);
}

static void localStat(tic_fs* fs, const char* path, fs_stat_done_cb onDone, void* data)
{
    char resolved[TICNAME_MAX];
    copyString(resolved, sizeof resolved, localPath(fs, path));

    if(!*path || (path[0] == '/' && !path[1]))
    {
        fs_item item = {"", NULL, true, -1, 0, 0};
        onDone(&item, (fs_result){FS_OK, NULL}, data);
        return;
    }

#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
    {
        // The site answers its name at the root and in the absolute form from
        // anywhere.
        const char* mount = *path == '/' ? path + 1 : path;

        if(strcmp(mount, PublicDir) == 0 && (*path == '/' || isRoot(fs)))
        {
            fs_item item = {PublicDir, NULL, true, -1, 0, 0};
            onDone(&item, (fs_result){FS_OK, NULL}, data);
            return;
        }
    }
#endif

#if defined(BAREMETALPI)
    FILINFO info;
    FRESULT res = f_stat(resolved, &info);

    if(res != FR_OK)
    {
        onDone(NULL, localError(FS_NOT_FOUND), data);
        return;
    }

    fs_item item = {baseName(path), NULL, (info.fattrib & AM_DIR) != 0, -1, 0, 0};
    onDone(&item, (fs_result){FS_OK, NULL}, data);
#else
    errno = 0;

    struct tic_stat_struct info;
    const FsString* pathString = utf8ToString(resolved);
    int ret = tic_stat(pathString, &info);
    int error = errno;
    freeString(pathString);

    if(ret != 0)
    {
        onDone(NULL, localError(errorCode(error)), data);
        return;
    }

    bool dir = S_ISDIR(info.st_mode);
    fs_item item = {baseName(path), NULL, dir, dir ? -1 : (s64)info.st_size, (s64)info.st_mtime, 0};
    onDone(&item, (fs_result){FS_OK, NULL}, data);
#endif
}

// A cover is a GIF: the site serves one, the local mount renders the cart's screen.
typedef struct
{
    u8* data;
    s32 size;
    s32 capacity;
} ByteBuffer;

static bool bufferByte(ByteBuffer* buffer, u8 byte)
{
    if(buffer->size >= buffer->capacity)
    {
        if(buffer->capacity > INT_MAX / 2)
            return false;

        s32 capacity = buffer->capacity ? buffer->capacity * 2 : 1024;

        if(capacity <= 0)
            return false;

        u8* data = realloc(buffer->data, (size_t)capacity);

        if(!data)
            return false;

        buffer->data = data;
        buffer->capacity = capacity;
    }

    buffer->data[buffer->size++] = byte;
    return true;
}

static bool bufferWord(ByteBuffer* buffer, s32 value)
{
    return bufferByte(buffer, (u8)(value & 0xff)) && bufferByte(buffer, (u8)((value >> 8) & 0xff));
}

typedef struct
{
    ByteBuffer* bytes;
    u32 bits;
    s32 count;
    bool ok;
} BitWriter;

static void bufferBits(BitWriter* writer, s32 code, s32 size)
{
    writer->bits |= (u32)code << writer->count;
    writer->count += size;

    while(writer->count >= 8)
    {
        if(!bufferByte(writer->bytes, (u8)(writer->bits & 0xff)))
            writer->ok = false;

        writer->bits >>= 8;
        writer->count -= 8;
    }
}

static u8* gifCover(const u8* screen, const tic_rgb* palette, s32* size)
{
    enum
    {
        MinCodeSize = 4,
        ClearCode = 1 << MinCodeSize,
        EndCode = ClearCode + 1,
        Pixels = TIC80_WIDTH * TIC80_HEIGHT,
    };

    ByteBuffer gif = {0};
    ByteBuffer lzw = {0};
    BitWriter writer = {&lzw, 0, 0, true};

    {
        static const char Header[] = "GIF89a";

        for(s32 i = 0; Header[i]; i++)
            if(!bufferByte(&gif, (u8)Header[i]))
                goto fail;
    }

    if(!bufferWord(&gif, TIC80_WIDTH) || !bufferWord(&gif, TIC80_HEIGHT))
        goto fail;

    // A global color table of 16 entries, 8 bits per primary.
    if(!bufferByte(&gif, 0xf3) || !bufferByte(&gif, 0) || !bufferByte(&gif, 0))
        goto fail;

    for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
        if(!bufferByte(&gif, palette[i].r) || !bufferByte(&gif, palette[i].g) || !bufferByte(&gif, palette[i].b))
            goto fail;

    // One image, no local table, not interlaced.
    if(!bufferByte(&gif, 0x2c) || !bufferWord(&gif, 0) || !bufferWord(&gif, 0) ||
       !bufferWord(&gif, TIC80_WIDTH) || !bufferWord(&gif, TIC80_HEIGHT) || !bufferByte(&gif, 0))
        goto fail;

    if(!bufferByte(&gif, MinCodeSize))
        goto fail;

    {
        s32 codeSize = MinCodeSize + 1;
        s32 next = ClearCode + 2;
        bool first = true;

        bufferBits(&writer, ClearCode, codeSize);

        for(s32 i = 0; i < Pixels; i++)
        {
            if(next >= 4096)
            {
                bufferBits(&writer, ClearCode, codeSize);
                codeSize = MinCodeSize + 1;
                next = ClearCode + 2;
                first = true;
            }

            bufferBits(&writer, tic_tool_peek4(screen, i), codeSize);

            if(first)
                first = false;
            else
                next++;

            if(next == (1 << codeSize) && codeSize < 12)
                codeSize++;
        }

        bufferBits(&writer, EndCode, codeSize);

        if(writer.count > 0 && !bufferByte(&lzw, (u8)(writer.bits & 0xff)))
            writer.ok = false;
    }

    if(!writer.ok)
        goto fail;

    for(s32 pos = 0; pos < lzw.size;)
    {
        s32 chunk = MIN(lzw.size - pos, 255);

        if(!bufferByte(&gif, (u8)chunk))
            goto fail;

        for(s32 i = 0; i < chunk; i++)
            if(!bufferByte(&gif, lzw.data[pos + i]))
                goto fail;

        pos += chunk;
    }

    if(!bufferByte(&gif, 0) || !bufferByte(&gif, 0x3b))
        goto fail;

    free(lzw.data);
    *size = gif.size;
    return gif.data;

fail:
    free(lzw.data);
    free(gif.data);
    return NULL;
}

static void localCover(tic_fs* fs, const char* path, s32 token, fs_cover_done_cb onDone, void* data)
{
    (void)token;

    char resolved[TICNAME_MAX];
    copyString(resolved, sizeof resolved, localPath(fs, path));

    s32 size = 0;
    fs_result result;
    void* bytes = localRead(resolved, &size, &result);

    if(!bytes)
    {
        onDone(NULL, 0, result, data);
        return;
    }

    tic_cartridge* cart = calloc(1, sizeof(tic_cartridge));
    bool loaded = false;

    if(cart)
    {
        if(tic_tool_has_ext(path, PNG_EXT))
        {
            tic_cartridge* png = loadPngCart((png_buffer){bytes, size});

            if(png)
            {
                memcpy(cart, png, sizeof(tic_cartridge));
                free(png);
                loaded = true;
            }
        }
#if defined(TIC80_PRO)
        else if(tic_tool_is_project(path))
            loaded = tic_project_load(path, bytes, size, cart);
#endif
        else
        {
            tic_cart_load(cart, bytes, size);
            loaded = true;
        }
    }

    free(bytes);

    if(!loaded || EMPTY(cart->bank0.screen.data) || EMPTY(cart->bank0.palette.vbank0.data))
    {
        free(cart);
        onDone(NULL, 0, localError(FS_NOT_FOUND), data);
        return;
    }

    s32 gifSize = 0;
    u8* gif = gifCover(cart->bank0.screen.data, cart->bank0.palette.vbank0.colors, &gifSize);
    free(cart);

    if(!gif)
    {
        onDone(NULL, 0, localError(FS_IO), data);
        return;
    }

    onDone(gif, gifSize, (fs_result){FS_OK, NULL}, data);
    free(gif);
}

static const fs_mount_ops LocalOps = {
    .list = localList,
    .load = localLoad,
    .save = localSave,
    .delete = localDelete,
    .stat = localStat,
    .mkdir = localMkdir,
    .openfolder = localOpen,
    .cover = localCover,
};

#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
// ---- the client API: the bearer request the site's likes and the shelf share ----

// One client request: the call owns the header value the transport keeps until
// the callback, and the trampoline frees it with the final answer.
typedef struct
{
    tic_fs* fs;
    net_request_callback callback;
    void* calldata;
    net_header header;
    char token[96];
    char authorization[128];
} ClientCall;

// clientAnswer watches the one status every handler shares: a 401 ends the
// session the request was sent with — the token travels with the call, so an
// answer to an old token cannot clear a newer one.
static void clientAnswer(const net_request_data* answer)
{
    ClientCall* call = answer->calldata;

    if(answer->type == net_request_done && answer->done.status == 401 &&
       call->token[0] && call->fs->remote.unauthorized)
        call->fs->remote.unauthorized(call->fs->remote.data, call->token);

    net_request_data out = *answer;
    out.calldata = call->calldata;
    call->callback(&out);

    if(answer->type != net_request_progress)
        free(call);
}

static void clientRequest(tic_fs* fs, net_method method, const char* path, const void* body, s32 bodySize, net_request_callback callback, void* calldata)
{
    ClientCall* call = calloc(1, sizeof(ClientCall));
    call->fs = fs;
    call->callback = callback;
    call->calldata = calldata;

    const char* token = fs->remote.token ? fs->remote.token(fs->remote.data) : "";
    snprintf(call->token, sizeof call->token, "%s", token ? token : "");

    // A mount with no token — the web IDE's site session — sends no header:
    // an empty bearer authenticates nothing and would hide the cookie.
    s32 headersCount = 0;
    net_header* headers = NULL;

    if(call->token[0])
    {
        snprintf(call->authorization, sizeof call->authorization, "Bearer %s", call->token);
        call->header = (net_header){"Authorization", call->authorization};
        headers = &call->header;
        headersCount = 1;
    }

    tic_net_request(fs->net, method, path, headers, headersCount, body, bodySize, clientAnswer, call);
}

static s32 clientStatus(const net_request_data* answer)
{
    return answer->type == net_request_done ? answer->done.status : 0;
}

// The server's own message when its body carries one, valid during the
// answer's callback.
static const char* clientMessage(const net_request_data* answer, char* buffer, s32 size)
{
    if(answer->type != net_request_done || answer->done.data == NULL)
        return NULL;

    if(!json_parse((const char*)answer->done.data, answer->done.size))
        return NULL;

    if(!json_has("error", 0) || !json_string("error", 0, buffer, size))
        return NULL;

    return buffer;
}

static fs_result clientFailure(s32 status, const char* message)
{
    switch(status)
    {
        case 401:
#if defined(__EMSCRIPTEN__)
            return (fs_result){FS_SESSION, "sign in on tic80.com"};
#else
            return (fs_result){FS_SESSION, "the session ended, use `login`"};
#endif
        case 403: return (fs_result){FS_DENIED, message ? message : "access denied"};
        case 404: return (fs_result){FS_NOT_FOUND, message ? message : "not found"};
        case 409:
        case 413: return (fs_result){FS_QUOTA, message ? message : "the limit refused it"};
        case 429: return (fs_result){FS_DENIED, message ? message : "too many requests"};
        case 0: return (fs_result){FS_OFFLINE, "no network"};
        default: return (fs_result){FS_IO, message ? message : "the request failed"};
    }
}

typedef struct
{
    fs_like_done_cb onDone;
    void* data;
} ClientLike;

static void onClientLike(const net_request_data* answer)
{
    if(answer->type == net_request_progress)
        return;

    ClientLike* like = answer->calldata;
    s32 status = clientStatus(answer);

    if(status == 200 && answer->done.data && answer->done.size > 0 &&
       json_parse((const char*)answer->done.data, answer->done.size))
    {
        like->onDone(json_bool("created", 0), json_int("rating", 0), (fs_result){FS_OK, NULL}, like->data);
    }
    else if(status == 200)
        like->onDone(false, 0, (fs_result){FS_IO, "the like answer could not be read"}, like->data);
    else
    {
        char error[256] = {0};
        const char* message = clientMessage(answer, error, sizeof error);

        like->onDone(false, 0, clientFailure(status, message), like->data);
    }

    free(like);
}

void tic_fs_like(tic_fs* fs, s32 cart, fs_like_done_cb onDone, void* data)
{
    if(!tic_fs_signedin(fs))
    {
        onDone(false, 0, (fs_result){FS_DENIED, "likes need a sign-in, use `login`"}, data);
        return;
    }

    ClientLike* like = calloc(1, sizeof(ClientLike));

    if(!like)
    {
        onDone(false, 0, (fs_result){FS_IO, "out of memory"}, data);
        return;
    }

    like->onDone = onDone;
    like->data = data;

    char url[64];
    snprintf(url, sizeof url, "/api/v1/client/like/%d", cart);

    clientRequest(fs, net_method_put, url, NULL, 0, onClientLike, like);
}

#define SITE_LIKES_DIR "likes"
#define SITE_LIKES_API "/api/v1/client/likes"

static void siteCacheClear(tic_fs* fs)
{
    free(fs->site.items);
    fs->site.items = NULL;
    fs->site.count = 0;
    fs->site.valid = false;
    fs->site.dir[0] = '\0';
}

static bool siteAddEntry(SiteEntry** items, s32* count, const SiteEntry* entry)
{
    SiteEntry* list = realloc(*items, sizeof(SiteEntry) * (*count + 1));

    if(!list)
        return false;

    *items = list;
    list[*count] = *entry;
    (*count)++;

    return true;
}

static bool siteParseListing(tic_fs* fs, const char* dir, const char* json, s32 size, SiteEntry** items, s32* count)
{
    *items = NULL;
    *count = 0;

    if(!json_parse((char*)json, size))
        return false;

    SiteEntry* list = NULL;
    s32 listCount = 0;
    bool ok = true;

    {
        s32 folders = json_array("folders", 0);

        for(s32 i = 0, n = json_array_size(folders); ok && i < n; i++)
        {
            char name[TICNAME_MAX];

            if(json_string("name", json_array_item(folders, i), name, sizeof name))
            {
                SiteEntry entry = {0};
                snprintf(entry.name, sizeof entry.name, "%s", name);
                snprintf(entry.title, sizeof entry.title, "%s", name);

                for(char* p = entry.name; *p; p++)
                    *p = (char)tolower((u8)*p);

                entry.dir = true;
                ok = siteAddEntry(&list, &listCount, &entry);
            }
        }
    }

#if defined(TIC_SHELF_MOUNT)
    if(ok && *dir == '\0')
    {
        // The site's root carries the shelf after the server's folders.
        SiteEntry entry = {0};
        snprintf(entry.name, sizeof entry.name, "%s", TIC_SHELF_DIR);
        snprintf(entry.title, sizeof entry.title, "%s", "Shelf");
        entry.dir = true;
        ok = siteAddEntry(&list, &listCount, &entry);
    }
#endif

    if(ok && *dir == '\0')
    {
        // The member's likes sit beside the shelf, signed in or out.
        SiteEntry entry = {0};
        snprintf(entry.name, sizeof entry.name, "%s", SITE_LIKES_DIR);
        snprintf(entry.title, sizeof entry.title, "%s", "Likes");
        entry.dir = true;
        ok = siteAddEntry(&list, &listCount, &entry);
    }

    {
        s32 files = json_array("files", 0);

        for(s32 i = 0, n = json_array_size(files); ok && i < n; i++)
        {
            char name[TICNAME_MAX];
            char hash[TICNAME_MAX];
            char filename[TICNAME_MAX];
            s32 item = json_array_item(files, i);

            if(json_string("name", item, name, sizeof name) && json_string("hash", item, hash, sizeof hash) &&
               json_string("filename", item, filename, sizeof filename))
            {
                SiteEntry entry = {0};
                snprintf(entry.name, sizeof entry.name, "%s", filename);
                snprintf(entry.title, sizeof entry.title, "%s", name);
                snprintf(entry.hash, sizeof entry.hash, "%s", hash);
                entry.id = json_int("id", item);
                ok = siteAddEntry(&list, &listCount, &entry);
            }
        }
    }

    if(!ok)
    {
        free(list);
        return false;
    }

    siteCacheClear(fs);
    fs->site.items = malloc(sizeof(SiteEntry) * (listCount ? listCount : 1));

    if(fs->site.items)
    {
        if(listCount)
            memcpy(fs->site.items, list, sizeof(SiteEntry) * listCount);

        fs->site.count = listCount;
        snprintf(fs->site.dir, sizeof fs->site.dir, "%s", dir);
        fs->site.valid = true;
    }

    *items = list;
    *count = listCount;

    return true;
}

static fs_result siteError(const net_get_data* netData)
{
    if(netData->type != net_get_error)
        return (fs_result){FS_IO, "the site did not answer"};

    s32 code = netData->error.code;

    switch(code)
    {
        case 401: return (fs_result){FS_SESSION, "the session ended"};
        case 403: return (fs_result){FS_DENIED, "access denied"};
        case 404: return (fs_result){FS_NOT_FOUND, "not found"};
        case 413: return (fs_result){FS_QUOTA, "the site's limit refused it"};
        default: return code <= 0 ? (fs_result){FS_OFFLINE, "no network"} : (fs_result){FS_IO, "the site did not answer"};
    }
}

// The directory a path names, relative to the site's root.
static void siteDirOf(tic_fs* fs, const char* path, char* out, s32 size)
{
    // A path through the site's own directory from the root starts at the
    // site's root, where the working directory is.
    const char* cwd = isPublic(fs) ? fs->work + strlen(PublicDir) : "";

    if(*cwd == '/')
        cwd++;

    char rel[TICNAME_MAX];
    copyString(rel, sizeof rel, path);

    const char* ptr = rel;

    while(*ptr == '/')
        ptr++;

    copyString(out, size, *cwd ? cwd : "");

    if(*cwd && *ptr)
        appendString(out, size, "/");

    appendString(out, size, ptr);
}

static void siteSplit(tic_fs* fs, const char* path, char* dir, s32 dirSize, char* name, s32 nameSize)
{
    const bool absolute = *path == '/';
    char rel[TICNAME_MAX];
    copyString(rel, sizeof rel, path);

    char* ptr = rel;

    while(*ptr == '/')
        ptr++;

    char* slash = strrchr(ptr, '/');

    if(slash)
    {
        *slash = '\0';

        // A leading slash is the site's root, as it is the local mount's: the
        // path's own folder, not the working directory's.
        if(absolute)
            copyString(dir, dirSize, ptr);
        else
            siteDirOf(fs, ptr, dir, dirSize);

        copyString(name, nameSize, slash + 1);
    }
    else
    {
        if(absolute)
            copyString(dir, dirSize, "");
        else
            siteDirOf(fs, "", dir, dirSize);

        copyString(name, nameSize, ptr);
    }
}

typedef void (*SiteListingDone)(tic_fs* fs, SiteEntry* items, s32 count, fs_result result, void* data);

typedef struct
{
    tic_fs* fs;
    char dir[TICNAME_MAX];
    SiteListingDone done;
    void* data;
} SiteListingRequest;

static void onSiteListing(const net_get_data* netData)
{
    SiteListingRequest* request = netData->calldata;

    if(netData->type == net_get_progress)
        return;

    SiteEntry* items = NULL;
    s32 count = 0;
    fs_result result;

    if(netData->type == net_get_done)
    {
        result = siteParseListing(request->fs, request->dir, (const char*)netData->done.data, netData->done.size, &items, &count)
                     ? (fs_result){FS_OK, NULL}
                     : (fs_result){FS_IO, "invalid listing"};
    }
    else
        result = siteError(netData);

    request->done(request->fs, items, count, result, request->data);
    free(request);
}

static void onSiteClientListing(const net_request_data* answer)
{
    SiteListingRequest* request = answer->calldata;

    if(answer->type == net_request_progress)
        return;

    SiteEntry* items = NULL;
    s32 count = 0;
    fs_result result;

    if(answer->type == net_request_done)
    {
        if(answer->done.status == 200)
        {
            result = siteParseListing(request->fs, request->dir, (const char*)answer->done.data, answer->done.size, &items, &count)
                         ? (fs_result){FS_OK, NULL}
                         : (fs_result){FS_IO, "invalid listing"};
        }
        else
        {
            char error[256] = {0};
            const char* message = clientMessage(answer, error, sizeof error);

            result = clientFailure(answer->done.status, message);
        }
    }
    else
        result = clientFailure(0, NULL);

    // A failed listing must not leave the previous likes rows loadable.
    if(result.code != FS_OK)
        siteCacheClear(request->fs);

    request->done(request->fs, items, count, result, request->data);
    free(request);
}

static void siteFetchListing(tic_fs* fs, const char* dir, SiteListingDone done, void* data)
{
    if(strcmp(dir, SITE_LIKES_DIR) == 0 && !tic_fs_signedin(fs))
    {
        siteCacheClear(fs);
        done(fs, NULL, 0, (fs_result){FS_DENIED, "likes need a sign-in, use `login`"}, data);
        return;
    }

    SiteListingRequest* request = calloc(1, sizeof(SiteListingRequest));

    if(!request)
    {
        done(fs, NULL, 0, (fs_result){FS_IO, "out of memory"}, data);
        return;
    }

    request->fs = fs;
    snprintf(request->dir, sizeof request->dir, "%s", dir);
    request->done = done;
    request->data = data;

    if(strcmp(dir, SITE_LIKES_DIR) == 0)
        clientRequest(fs, net_method_get, SITE_LIKES_API, NULL, 0, onSiteClientListing, request);
    else
    {
        char url[sizeof "/json?fn=dir&path=" + TICNAME_MAX];
        snprintf(url, sizeof url, "/json?fn=dir&path=%s", dir);

        tic_net_get(fs->net, url, onSiteListing, request);
    }
}

typedef struct
{
    tic_fs* fs;
    fs_list_item_cb onItem;
    fs_list_done_cb onDone;
    void* data;
} SiteListRequest;

static void onSiteList(tic_fs* fs, SiteEntry* items, s32 count, fs_result result, void* data)
{
    (void)fs;

    SiteListRequest* request = data;

    if(result.code == FS_OK)
    {
        for(s32 i = 0; i < count; i++)
        {
            fs_item item = {items[i].name, items[i].title[0] ? items[i].title : NULL, items[i].dir, -1, 0,
                            items[i].dir ? 0 : items[i].id};

            if(!request->onItem(&item, request->data))
                break;
        }
    }

    request->onDone(NULL, result, request->data);

    free(items);
    free(request);
}

static void siteList(tic_fs* fs, const char* path, fs_list_item_cb onItem, fs_list_done_cb onDone, void* data)
{
    SiteListRequest* request = calloc(1, sizeof(SiteListRequest));

    if(!request)
    {
        onDone(NULL, (fs_result){FS_IO, "out of memory"}, data);
        return;
    }

    request->fs = fs;
    request->onItem = onItem;
    request->onDone = onDone;
    request->data = data;

    char dir[TICNAME_MAX];
    siteDirOf(fs, path, dir, sizeof dir);

    siteFetchListing(fs, dir, onSiteList, request);
}

// A request resolves a name to its listing entry, then loads, stats or covers it.
typedef struct SiteRequest
{
    tic_fs* fs;
    char dir[TICNAME_MAX];
    char name[TICNAME_MAX];
    char hash[TICNAME_MAX];
    char title[TICNAME_MAX];
    s32 token;
    bool dirEntry;
    bool allowDir;

    fs_load_done_cb loadDone;
    fs_cover_done_cb coverDone;
    fs_stat_done_cb statDone;
    void* data;
} SiteRequest;

typedef struct
{
    SiteRequest* request;
    void (*found)(SiteRequest* request, fs_result result);
} SiteResolve;

static void siteTake(SiteRequest* request, const SiteEntry* entry)
{
    snprintf(request->hash, sizeof request->hash, "%s", entry->hash);
    snprintf(request->title, sizeof request->title, "%s", entry->title);
    request->dirEntry = entry->dir;
}

static bool siteFindEntry(const SiteEntry* items, s32 count, const char* name, bool allowDir, SiteEntry* entry)
{
    for(s32 i = 0; i < count; i++)
    {
        if(strcmp(items[i].name, name) == 0 && (allowDir || !items[i].dir))
        {
            *entry = items[i];
            return true;
        }
    }

    return false;
}

static bool siteFindToken(const SiteEntry* items, s32 count, s32 token, SiteEntry* entry)
{
    for(s32 i = 0; i < count; i++)
    {
        if(!items[i].dir && items[i].id == token)
        {
            *entry = items[i];
            return true;
        }
    }

    return false;
}

static bool siteFind(SiteRequest* request, const SiteEntry* items, s32 count, SiteEntry* entry)
{
    return request->token
               ? siteFindToken(items, count, request->token, entry)
               : siteFindEntry(items, count, request->name, request->allowDir, entry);
}

static void onSiteResolve(tic_fs* fs, SiteEntry* items, s32 count, fs_result result, void* data)
{
    (void)fs;

    SiteResolve* resolve = data;
    SiteRequest* request = resolve->request;

    if(result.code == FS_OK)
    {
        SiteEntry entry;

        if(siteFind(request, items, count, &entry))
        {
            siteTake(request, &entry);
            result = (fs_result){FS_OK, NULL};
        }
        else
            result = (fs_result){FS_NOT_FOUND, "not found"};
    }

    resolve->found(request, result);

    free(items);
    free(resolve);
}

static void siteResolve(SiteRequest* request, void (*found)(SiteRequest*, fs_result))
{
    if(request->fs->site.valid && strcmp(request->fs->site.dir, request->dir) == 0)
    {
        SiteEntry entry;

        if(siteFind(request, request->fs->site.items, request->fs->site.count, &entry))
        {
            siteTake(request, &entry);

            // A load consumes the listing it resolved from: the next load
            // lists again, so an update the last listing predates is seen.
            if(request->loadDone)
                siteCacheClear(request->fs);

            found(request, (fs_result){FS_OK, NULL});
            return;
        }

        // A name or token the cache predates: list again before refusing.
    }

    SiteResolve* resolve = calloc(1, sizeof(SiteResolve));

    if(!resolve)
    {
        found(request, (fs_result){FS_IO, "out of memory"});
        return;
    }

    resolve->request = request;
    resolve->found = found;

    siteFetchListing(request->fs, request->dir, onSiteResolve, resolve);
}

static void siteStatFound(SiteRequest* request, fs_result result)
{
    if(result.code == FS_OK)
    {
        fs_item item = {request->name, NULL, request->dirEntry, -1, 0, 0};
        request->statDone(&item, result, request->data);
    }
    else
        request->statDone(NULL, result, request->data);

    free(request);
}

// The provider owns its cache, the directory included. Root-relative on
// purpose: the provider runs under the public dir, whose .local is not the app's.
static void siteCacheSave(tic_fs* fs, const char* path, const void* data, s32 size)
{
    tic_fs_makedir(fs, "/" TIC_LOCAL);
    tic_fs_makedir(fs, "/" TIC_CACHE);

    tic_fs_saveroot(fs, path, data, size, false);
}

static void onSiteCart(const net_get_data* netData)
{
    SiteRequest* request = netData->calldata;

    if(netData->type == net_get_progress)
        return;

    if(netData->type == net_get_done)
    {
        char cachePath[TICNAME_MAX + 32];
        snprintf(cachePath, sizeof cachePath, TIC_CACHE "%s.tic", request->hash);

        siteCacheSave(request->fs, cachePath, netData->done.data, netData->done.size);

        request->loadDone(request->name, netData->done.data, netData->done.size, (fs_result){FS_OK, NULL}, request->data);
    }
    else
        request->loadDone(NULL, NULL, 0, siteError(netData), request->data);

    free(request);
}

static void siteLoadFound(SiteRequest* request, fs_result result)
{
    if(result.code != FS_OK)
    {
        request->loadDone(NULL, NULL, 0, result, request->data);
        free(request);
        return;
    }

    char cachePath[TICNAME_MAX + 32];
    snprintf(cachePath, sizeof cachePath, TIC_CACHE "%s.tic", request->hash);

    s32 size = 0;
    void* cached = tic_fs_loadroot(request->fs, cachePath, &size);

    if(cached)
    {
        request->loadDone(request->name, cached, size, (fs_result){FS_OK, NULL}, request->data);
        free(cached);
        free(request);
        return;
    }

    char url[TICNAME_MAX * 3];
    snprintf(url, sizeof url, "/cart/%s/%s", request->hash, request->name);

    tic_net_get(request->fs->net, url, onSiteCart, request);
}

static void onSiteCover(const net_get_data* netData)
{
    SiteRequest* request = netData->calldata;

    if(netData->type == net_get_progress)
        return;

    if(netData->type == net_get_done)
    {
        char cachePath[TICNAME_MAX + 32];
        snprintf(cachePath, sizeof cachePath, TIC_CACHE "%s.gif", request->hash);

        siteCacheSave(request->fs, cachePath, netData->done.data, netData->done.size);

        request->coverDone(netData->done.data, netData->done.size, (fs_result){FS_OK, NULL}, request->data);
    }
    else
        request->coverDone(NULL, 0, siteError(netData), request->data);

    free(request);
}

static void siteCoverFound(SiteRequest* request, fs_result result)
{
    if(result.code != FS_OK)
    {
        request->coverDone(NULL, 0, result, request->data);
        free(request);
        return;
    }

    char cachePath[TICNAME_MAX + 32];
    snprintf(cachePath, sizeof cachePath, TIC_CACHE "%s.gif", request->hash);

    s32 size = 0;
    void* cached = tic_fs_loadroot(request->fs, cachePath, &size);

    if(cached)
    {
        request->coverDone(cached, size, (fs_result){FS_OK, NULL}, request->data);
        free(cached);
        free(request);
        return;
    }

    char url[TICNAME_MAX * 2];
    snprintf(url, sizeof url, "/cart/%s/cover.gif", request->hash);

    tic_net_get(request->fs->net, url, onSiteCover, request);
}

static void siteLoad(tic_fs* fs, const char* path, s32 token, fs_load_done_cb onDone, void* data)
{
    SiteRequest* request = calloc(1, sizeof(SiteRequest));

    if(!request)
    {
        onDone(NULL, NULL, 0, (fs_result){FS_IO, "out of memory"}, data);
        return;
    }

    request->fs = fs;
    request->token = token;
    request->loadDone = onDone;
    request->data = data;

    siteSplit(fs, path, request->dir, sizeof request->dir, request->name, sizeof request->name);
    siteResolve(request, siteLoadFound);
}

static void siteCover(tic_fs* fs, const char* path, s32 token, fs_cover_done_cb onDone, void* data)
{
    SiteRequest* request = calloc(1, sizeof(SiteRequest));

    if(!request)
    {
        onDone(NULL, 0, (fs_result){FS_IO, "out of memory"}, data);
        return;
    }

    request->fs = fs;
    request->token = token;
    request->coverDone = onDone;
    request->data = data;

    siteSplit(fs, path, request->dir, sizeof request->dir, request->name, sizeof request->name);
    siteResolve(request, siteCoverFound);
}

static void siteStat(tic_fs* fs, const char* path, fs_stat_done_cb onDone, void* data)
{
    // The working directory is a directory on every mount.
    if(!*path)
    {
        fs_item item = {"", NULL, true, -1, 0, 0};
        onDone(&item, (fs_result){FS_OK, NULL}, data);
        return;
    }

    SiteRequest* request = calloc(1, sizeof(SiteRequest));

    if(!request)
    {
        onDone(NULL, (fs_result){FS_IO, "out of memory"}, data);
        return;
    }

    request->fs = fs;
    request->allowDir = true;
    request->statDone = onDone;
    request->data = data;

    siteSplit(fs, path, request->dir, sizeof request->dir, request->name, sizeof request->name);
    siteResolve(request, siteStatFound);
}

static void siteSave(tic_fs* fs, const char* path, const void* bytes, s32 size, fs_save_done_cb onDone, void* data)
{
    (void)fs;
    (void)path;
    (void)bytes;
    (void)size;

    onDone(NULL, (fs_result){FS_DENIED, "access denied"}, data);
}

static void siteDelete(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    (void)fs;
    (void)path;

    onDone((fs_result){FS_DENIED, "access denied"}, data);
}

static void siteMkdir(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    (void)fs;
    (void)path;

    onDone((fs_result){FS_UNSUPPORTED, "not supported on the site"}, data);
}

static void siteOpen(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    (void)fs;
    (void)path;

    onDone((fs_result){FS_UNSUPPORTED, "not supported on the site"}, data);
}

static const fs_mount_ops SiteOps = {
    .list = siteList,
    .load = siteLoad,
    .save = siteSave,
    .delete = siteDelete,
    .stat = siteStat,
    .mkdir = siteMkdir,
    .openfolder = siteOpen,
    .cover = siteCover,
};
#endif

// ---- the shelf: the account's remote mount ----

#if defined(TIC_SHELF_MOUNT)
static bool shelfSignedIn(tic_fs* fs)
{
    return tic_fs_signedin(fs);
}

#define SHELF_API "/api/v1/client/shelf"

static const fs_result ShelfRefused = {FS_DENIED, "the shelf is not signed in, use `login`"};

// Percent-encodes a key for a path segment so no key can name another
// endpoint.
static void shelfEncode(char* out, s32 size, const char* in)
{
    static const char Hex[] = "0123456789ABCDEF";
    s32 o = 0;

    for(const char* p = in; *p && o < size - 3; p++)
    {
        u8 c = (u8)*p;

        if((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '_' || c == '.' || c == '~')
        {
            out[o++] = (char)c;
        }
        else
        {
            out[o++] = '%';
            out[o++] = Hex[c >> 4];
            out[o++] = Hex[c & 0xf];
        }
    }

    out[o] = '\0';
}

static void shelfPath(char* out, s32 size, const char* key, const char* suffix)
{
    char encoded[128];
    shelfEncode(encoded, sizeof encoded, key);

    snprintf(out, size, SHELF_API "/%s%s", encoded, suffix);
}

// The name a path names inside the shelf: the last component without a cart
// extension, so the listing's "key.tic" and a typed "key" are one cart.
static const char* shelfStem(const char* path, char* out, s32 size)
{
    const char* name = strrchr(path, '/');
    name = name ? name + 1 : path;

    snprintf(out, size, "%s", name);

    s32 len = (s32)strlen(out);
    s32 ext = (s32)strlen(CART_EXT);

    if(len > ext && tic_tool_has_ext(out, CART_EXT))
        out[len - ext] = '\0';

    return out;
}

// The key the server accepts, derived from the file name: runs of invalid
// characters become one dash, the dashes trim, and the whole stops at 32.
static const char* shelfKey(const char* path, char* out, s32 size)
{
    char name[TICNAME_MAX];
    shelfStem(path, name, sizeof name);

    s32 o = 0;
    bool dash = false;

    for(const char* p = name; *p && o < size - 1 && o < 32; p++)
    {
        u8 c = (u8)*p;
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-';

        if(ok)
        {
            out[o++] = (char)c;
            dash = false;
        }
        else if(o > 0 && !dash)
        {
            out[o++] = '-';
            dash = true;
        }
    }

    while(o > 0 && out[o - 1] == '-')
        o--;

    out[o] = '\0';
    return out;
}

typedef struct
{
    fs_list_item_cb onItem;
    fs_list_done_cb onDone;
    void* data;
} ShelfList;

// The shelf's own fallback texts; a body the server sent still wins.
static fs_result shelfFailure(s32 status, const char* message)
{
    switch(status)
    {
        case 401: return clientFailure(status, message);
        case 404: return (fs_result){FS_NOT_FOUND, message ? message : "no such cart"};
        case 409:
        case 413: return (fs_result){FS_QUOTA, message ? message : "the shelf is full"};
        case 0: return (fs_result){FS_OFFLINE, "the shelf needs a network"};
        default: return (fs_result){FS_IO, message ? message : "the shelf request failed"};
    }
}

static void onShelfList(const net_request_data* answer)
{
    // A progress tick is not an answer: the request is still the transport's.
    if(answer->type == net_request_progress)
        return;

    ShelfList* list = answer->calldata;
    s32 status = clientStatus(answer);
    char error[256] = {0};
    const char* message = clientMessage(answer, error, sizeof error);

    fs_usage usage = {0};
    fs_result result = (fs_result){FS_OK, NULL};

    if(status != 200)
        result = shelfFailure(status, message);
    else if(answer->done.data == NULL || !json_parse((const char*)answer->done.data, answer->done.size))
        result = (fs_result){FS_IO, "the shelf answer could not be read"};
    else
    {
        s32 carts = json_array("carts", 0);
        s32 count = carts ? json_array_size(carts) : 0;

        if(json_has("count", 0))
        {
            usage.has_usage = true;
            usage.count = json_int("count", 0);
            usage.bytes = json_long("bytes", 0);
            usage.max_count = json_int("max_count", 0);
            usage.max_bytes = json_long("max_bytes", 0);
        }

        for(s32 i = 0; i < count; i++)
        {
            s32 item = json_array_item(carts, i);
            char key[TICNAME_MAX] = {0};

            if(!json_has("key", item) || !json_string("key", item, key, sizeof key))
                continue;

            char name[TICNAME_MAX + sizeof CART_EXT];
            snprintf(name, sizeof name, "%s" CART_EXT, key);

            // The key is the file name; a title belongs to the site's carts.
            fs_item entry = {name, NULL, false, json_int("size", item), json_long("updated", item), 0};

            if(!list->onItem(&entry, list->data))
                break;
        }
    }

    list->onDone(&usage, result, list->data);
    free(list);
}

static void shelfList(tic_fs* fs, const char* path, fs_list_item_cb onItem, fs_list_done_cb onDone, void* data)
{
    (void)path;

    if(!shelfSignedIn(fs))
    {
        onDone(NULL, ShelfRefused, data);
        return;
    }

    ShelfList* list = calloc(1, sizeof(ShelfList));
    list->onItem = onItem;
    list->onDone = onDone;
    list->data = data;

    clientRequest(fs, net_method_get, SHELF_API, NULL, 0, onShelfList, list);
}

typedef struct
{
    fs_load_done_cb onDone;
    void* data;
    char name[TICNAME_MAX + sizeof CART_EXT];
} ShelfLoad;

static void onShelfLoad(const net_request_data* answer)
{
    if(answer->type == net_request_progress)
        return;

    ShelfLoad* load = answer->calldata;
    s32 status = clientStatus(answer);
    char error[256] = {0};
    const char* message = clientMessage(answer, error, sizeof error);

    if(status == 200)
        load->onDone(load->name, answer->done.data, answer->done.size, (fs_result){FS_OK, NULL}, load->data);
    else
        load->onDone(load->name, NULL, 0, shelfFailure(status, message), load->data);

    free(load);
}

static void shelfLoad(tic_fs* fs, const char* path, s32 token, fs_load_done_cb onDone, void* data)
{
    (void)token;

    if(!shelfSignedIn(fs))
    {
        onDone(NULL, NULL, 0, ShelfRefused, data);
        return;
    }

    char key[TICNAME_MAX];
    shelfStem(path, key, sizeof key);

    char url[TICNAME_MAX * 2];
    shelfPath(url, sizeof url, key, "/cart.tic");

    // The listing's file name is the identity the one loader accepts.
    ShelfLoad* load = calloc(1, sizeof(ShelfLoad));
    load->onDone = onDone;
    load->data = data;
    snprintf(load->name, sizeof load->name, "%s" CART_EXT, key);

    clientRequest(fs, net_method_get, url, NULL, 0, onShelfLoad, load);
}

typedef struct
{
    fs_save_done_cb onDone;
    void* data;
    char key[TICNAME_MAX];
    u8* bytes; // the caller's bytes are only valid during the call
} ShelfSave;

static void onShelfSave(const net_request_data* answer)
{
    if(answer->type == net_request_progress)
        return;

    ShelfSave* save = answer->calldata;
    s32 status = clientStatus(answer);
    char error[256] = {0};
    const char* message = clientMessage(answer, error, sizeof error);

    char key[TICNAME_MAX] = {0};
    s32 count = 0, maxCount = 0;
    s64 bytes = 0, maxBytes = 0;

    if(answer->type == net_request_done && answer->done.data &&
       json_parse((const char*)answer->done.data, answer->done.size))
    {
        if(json_has("key", 0))
            json_string("key", 0, key, sizeof key);

        count = json_int("count", 0);
        bytes = json_long("bytes", 0);
        maxCount = json_int("max_count", 0);
        maxBytes = json_long("max_bytes", 0);
    }

    if(status == 200 || status == 201)
    {
        // The server answers the key it stored, and the account's usage.
        char text[160];
        char used[32], limit[32];
        snprintf(text, sizeof text, "%s on the shelf, %d/%d carts, %s/%s",
                 status == 201 ? "created" : "replaced", count, maxCount,
                 tic_fs_size_text(bytes, used, sizeof used),
                 tic_fs_size_text(maxBytes, limit, sizeof limit));

        save->onDone(key[0] ? key : save->key, (fs_result){FS_OK, text}, save->data);
    }
    else
        save->onDone(NULL, shelfFailure(status, message), save->data);

    free(save->bytes);
    free(save);
}

static void shelfSave(tic_fs* fs, const char* path, const void* bytes, s32 size, fs_save_done_cb onDone, void* data)
{
    if(!shelfSignedIn(fs))
    {
        onDone(NULL, ShelfRefused, data);
        return;
    }

    // The shelf is a flat store and a save uploads one cart: a path with a
    // directory is another operation (the autosave's /downloads case).
    if(strchr(path, '/'))
    {
        onDone(NULL, (fs_result){FS_UNSUPPORTED, "a shelf save takes a file name, not a path"}, data);
        return;
    }

    char key[TICNAME_MAX];
    shelfKey(path, key, sizeof key);

    if(!key[0])
    {
        char stem[TICNAME_MAX];
        shelfStem(path, stem, sizeof stem);

        onDone(NULL, (fs_result){FS_IO, stem[0] ? "the shelf key is unusable" : "the cart has no name"}, data);
        return;
    }

    char url[TICNAME_MAX * 2];
    shelfPath(url, sizeof url, key, "");

    ShelfSave* save = calloc(1, sizeof(ShelfSave));
    save->onDone = onDone;
    save->data = data;
    snprintf(save->key, sizeof save->key, "%s", key);

    // The request outlives the call: keep a copy of the bytes for it.
    if(size > 0 && (save->bytes = malloc(size)))
        memcpy(save->bytes, bytes, size);

    if(size > 0 && !save->bytes)
    {
        free(save);
        onDone(NULL, (fs_result){FS_IO, "out of memory"}, data);
        return;
    }

    clientRequest(fs, net_method_put, url, save->bytes, size, onShelfSave, save);
}

typedef struct
{
    fs_done_cb onDone;
    void* data;
} ShelfDelete;

static void onShelfDelete(const net_request_data* answer)
{
    if(answer->type == net_request_progress)
        return;

    ShelfDelete* del = answer->calldata;
    s32 status = clientStatus(answer);
    char error[256] = {0};
    const char* message = clientMessage(answer, error, sizeof error);

    s32 count = 0, maxCount = 0;
    s64 bytes = 0, maxBytes = 0;

    if(answer->type == net_request_done && answer->done.data &&
       json_parse((const char*)answer->done.data, answer->done.size))
    {
        count = json_int("count", 0);
        bytes = json_long("bytes", 0);
        maxCount = json_int("max_count", 0);
        maxBytes = json_long("max_bytes", 0);
    }

    if(status == 200)
    {
        char text[128];
        char used[32], limit[32];
        snprintf(text, sizeof text, "%d/%d carts, %s/%s", count, maxCount,
                 tic_fs_size_text(bytes, used, sizeof used),
                 tic_fs_size_text(maxBytes, limit, sizeof limit));
        del->onDone((fs_result){FS_OK, text}, del->data);
    }
    else
        del->onDone(shelfFailure(status, message), del->data);

    free(del);
}

static void shelfDelete(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    if(!shelfSignedIn(fs))
    {
        onDone(ShelfRefused, data);
        return;
    }

    char key[TICNAME_MAX];
    shelfStem(path, key, sizeof key);

    char url[TICNAME_MAX * 2];
    shelfPath(url, sizeof url, key, "");

    ShelfDelete* del = calloc(1, sizeof(ShelfDelete));
    del->onDone = onDone;
    del->data = data;

    clientRequest(fs, net_method_delete, url, NULL, 0, onShelfDelete, del);
}

static void shelfStat(tic_fs* fs, const char* path, fs_stat_done_cb onDone, void* data)
{
    (void)fs;

    if(!*path || (path[0] == '/' && !path[1]))
    {
        fs_item item = {"", NULL, true, -1, 0, 0};
        onDone(&item, (fs_result){FS_OK, NULL}, data);
        return;
    }

    // The shelf cannot stat a cart without a request: a mount without the
    // operation, not a missing file.
    onDone(NULL, (fs_result){FS_UNSUPPORTED, "the shelf cannot stat a cart"}, data);
}

static void shelfMkdir(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    (void)fs;
    (void)path;
    onDone((fs_result){FS_UNSUPPORTED, "not supported on the shelf"}, data);
}

static void shelfOpen(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    (void)fs;
    (void)path;
    onDone((fs_result){FS_UNSUPPORTED, "not supported on the shelf"}, data);
}

typedef struct
{
    fs_cover_done_cb onDone;
    void* data;
} ShelfCover;

// The server draws the cover from the cart it stores: one small GET, no cart
// download and no cart parsing here.
static void onShelfCover(const net_request_data* answer)
{
    if(answer->type == net_request_progress)
        return;

    ShelfCover* cover = answer->calldata;
    s32 status = clientStatus(answer);
    char error[256] = {0};
    const char* message = clientMessage(answer, error, sizeof error);

    if(status == 200)
    {
        if(answer->done.data && answer->done.size > 0)
            cover->onDone(answer->done.data, answer->done.size, (fs_result){FS_OK, NULL}, cover->data);
        else
            cover->onDone(NULL, 0, (fs_result){FS_NOT_FOUND, "no cover"}, cover->data);
    }
    else
        cover->onDone(NULL, 0, shelfFailure(status, message), cover->data);

    free(cover);
}

static void shelfCover(tic_fs* fs, const char* path, s32 token, fs_cover_done_cb onDone, void* data)
{
    (void)token;

    if(!shelfSignedIn(fs))
    {
        onDone(NULL, 0, ShelfRefused, data);
        return;
    }

    char key[TICNAME_MAX];
    shelfStem(path, key, sizeof key);

    char url[TICNAME_MAX * 2];
    shelfPath(url, sizeof url, key, "/cover.gif");

    ShelfCover* cover = calloc(1, sizeof(ShelfCover));

    if(!cover)
    {
        onDone(NULL, 0, (fs_result){FS_IO, "out of memory"}, data);
        return;
    }

    cover->onDone = onDone;
    cover->data = data;

    clientRequest(fs, net_method_get, url, NULL, 0, onShelfCover, cover);
}

static const fs_mount_ops ShelfOps = {
    .list = shelfList,
    .load = shelfLoad,
    .save = shelfSave,
    .delete = shelfDelete,
    .stat = shelfStat,
    .mkdir = shelfMkdir,
    .openfolder = shelfOpen,
    .cover = shelfCover,
};

#endif // TIC_SHELF_MOUNT

static const fs_mount_ops* fsMount(tic_fs* fs)
{
    if(fs->mount)
        return fs->mount;

#if defined(TIC_SHELF_MOUNT)
    if(isShelf(fs))
        return &ShelfOps;
#endif

#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
    if(isPublic(fs))
        return &SiteOps;
#endif

    return &LocalOps;
}

void tic_fs_set_mount(tic_fs* fs, const fs_mount_ops* mount)
{
    fs->mount = mount;
}

void tic_fs_list(tic_fs* fs, const char* path, fs_list_item_cb onItem, fs_list_done_cb onDone, void* data)
{
    fsMount(fs)->list(fs, path, onItem, onDone, data);
}

void tic_fs_load(tic_fs* fs, const char* path, fs_load_done_cb onDone, void* data)
{
    tic_fs_load_token(fs, path, 0, onDone, data);
}

#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
// The site-root path when `path` names the site through the host: "host/cart"
// from the root, "/host/cart" from anywhere; NULL for a local path (#2433).
static const char* sitePath(tic_fs* fs, const char* path)
{
    if(fs->mount)
        return NULL;

    const bool absolute = *path == '/';

    if(absolute)
        path++;
    else if(!isRoot(fs))
        return NULL;

    const size_t len = strlen(PublicDir);

    if(strncmp(path, PublicDir, len) == 0 && path[len] == '/')
        return path + len; // the leading slash keeps it at the site's root

    return NULL;
}
#endif

void tic_fs_load_token(tic_fs* fs, const char* path, s32 token, fs_load_done_cb onDone, void* data)
{
#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
    const char* site = sitePath(fs, path);

    if(site)
    {
        SiteOps.load(fs, site, token, onDone, data);
        return;
    }
#endif

    fsMount(fs)->load(fs, path, token, onDone, data);
}

void tic_fs_save(tic_fs* fs, const char* path, const void* bytes, s32 size, fs_save_done_cb onDone, void* data)
{
    fsMount(fs)->save(fs, path, bytes, size, onDone, data);
}

void tic_fs_delete(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    fsMount(fs)->delete(fs, path, onDone, data);
}

void tic_fs_stat(tic_fs* fs, const char* path, fs_stat_done_cb onDone, void* data)
{
    fsMount(fs)->stat(fs, path, onDone, data);
}

void tic_fs_mkdir(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    fsMount(fs)->mkdir(fs, path, onDone, data);
}

void tic_fs_openfolder(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    fsMount(fs)->openfolder(fs, path, onDone, data);
}

void tic_fs_cover(tic_fs* fs, const char* path, fs_cover_done_cb onDone, void* data)
{
    tic_fs_cover_token(fs, path, 0, onDone, data);
}

void tic_fs_cover_token(tic_fs* fs, const char* path, s32 token, fs_cover_done_cb onDone, void* data)
{
    fsMount(fs)->cover(fs, path, token, onDone, data);
}

#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
typedef struct
{
    fs_list_callback item;
    fs_done_callback done;
    void* data;
} SiteLegacy;

// The legacy listing replays the parsed listing, so both listings cannot diverge.
static void onSiteLegacyListing(tic_fs* fs, SiteEntry* items, s32 count, fs_result result, void* data)
{
    (void)fs;

    SiteLegacy* legacy = data;

    if(result.code == FS_OK)
    {
        for(s32 i = 0; i < count; i++)
        {
            SiteEntry* entry = &items[i];

            if(!legacy->item(entry->name, entry->title[0] ? entry->title : NULL,
                             entry->dir ? NULL : entry->hash, entry->dir ? 0 : entry->id,
                             legacy->data, entry->dir))
                break;
        }
    }

    legacy->done(legacy->data);
    free(items);
    free(legacy);
}
#endif

void fs_enum(const char* path, fs_list_callback callback, void* data)
{
#if defined(BAREMETALPI)
    dbg("fs_enum %s", path);

    if(path && *path)
    {
        // ok
    }
    else
    {
        return;
    }

    static char path2[TICNAME_MAX];
    strncpy(path2, path, sizeof path2);

    if(path2[strlen(path2) - 1] == '/') // one character
        path2[strlen(path2) - 1] = 0;

    dbg("fs_enum Real %s", path2);

    DIR Directory;
    FILINFO FileInfo;
    FRESULT Result = f_findfirst(&Directory, &FileInfo, path2, "*");
    dbg("enumFilesRes %d", Result);

    for(unsigned i = 0; Result == FR_OK && FileInfo.fname[0]; i++)
    {
        if(!(FileInfo.fattrib & (AM_HID | AM_SYS)))
        {
            bool result = callback(FileInfo.fname, NULL, NULL, 0, data, FileInfo.fattrib & AM_DIR);

            if(!result)
            {
                break;
            }
        }

        Result = f_findnext(&Directory, &FileInfo);
    }

#else
    TIC_DIR* dir = NULL;
    struct tic_dirent* ent = NULL;

    const FsString* pathString = utf8ToString(path);

    if((dir = tic_opendir(pathString)) != NULL)
    {
        FsString fullPath[TICNAME_MAX] = {0};
        struct tic_stat_struct s;

        while((ent = tic_readdir(dir)) != NULL)
        {
            if(*ent->d_name != FS_WIDE('.'))
            {
                size_t pathLen = tic_strlen(pathString);
                size_t nameLen = tic_strlen(ent->d_name);

                if(pathLen + nameLen < COUNT_OF(fullPath))
                {
                    tic_strncpy(fullPath, pathString, COUNT_OF(fullPath));
                    tic_strncpy(fullPath + pathLen, ent->d_name, nameLen + 1);
                }

                if(tic_stat(fullPath, &s) == 0)
                {
                    const char* name = stringToUtf8(ent->d_name);
                    bool result = callback(name, NULL, NULL, 0, data, S_ISDIR(s.st_mode));
                    freeString(name);

                    if(!result) break;
                }
            }
        }

        tic_closedir(dir);
    }

    freeString(pathString);
#endif
}

#if defined(TIC_SHELF_MOUNT)
// The old listing shape over the shelf's unified one, for tab completion.
typedef struct
{
    fs_list_callback item;
    fs_done_callback done;
    void* data;
} ShelfLegacy;

static bool shelfLegacyItem(const fs_item* item, void* data)
{
    ShelfLegacy* legacy = data;

    return legacy->item(item->name, NULL, NULL, 0, legacy->data, item->dir);
}

static void shelfLegacyDone(const fs_usage* usage, fs_result result, void* data)
{
    (void)usage;
    (void)result;

    ShelfLegacy* legacy = data;
    legacy->done(legacy->data);
    free(legacy);
}
#endif

void tic_fs_enum(tic_fs* fs, fs_list_callback onItem, fs_done_callback onDone, void* data)
{
#ifndef BAREMETALPI
    if(isRoot(fs) && !onItem(PublicDir, NULL, NULL, 0, data, true))
    {
        onDone(data);
        return;
    }

#if defined(TIC_SHELF_MOUNT)
    if(isShelf(fs))
    {
        ShelfLegacy* legacy = calloc(1, sizeof(ShelfLegacy));
        legacy->item = onItem;
        legacy->done = onDone;
        legacy->data = data;

        shelfList(fs, "", shelfLegacyItem, shelfLegacyDone, legacy);

        return;
    }
#endif

#if defined(BUILD_EDITORS) || defined(BUILD_SURF)
    if(isPublic(fs))
    {
        // An old-style listing still invalidates the hash cache it could contradict.
        siteCacheClear(fs);

        SiteLegacy* legacy = calloc(1, sizeof(SiteLegacy));
        legacy->item = onItem;
        legacy->done = onDone;
        legacy->data = data;

        char dir[TICNAME_MAX];
        siteDirOf(fs, "", dir, sizeof dir);

        siteFetchListing(fs, dir, onSiteLegacyListing, legacy);

        return;
    }
#endif

#endif

    fs_enum(tic_fs_path(fs, ""), onItem, data);
    onDone(data);
}

bool tic_fs_deldir(tic_fs* fs, const char* name)
{
#if defined(BAREMETALPI)
    const char* path = tic_fs_path(fs, name);
    const FsString* pathString = utf8ToString(path);
    bool result = (f_unlink(pathString) != FR_OK);
    freeString(pathString);

    return result;
#else
#if defined(__TIC_WINDOWS__)
    const char* path = tic_fs_path(fs, name);

    const FsString* pathString = utf8ToString(path);
    bool result = tic_rmdir(pathString);
    freeString(pathString);

#else
    bool result = rmdir(tic_fs_path(fs, name));
#endif

#if defined(__EMSCRIPTEN__)
    syncfs();
#endif

    return result;
#endif
}

bool tic_fs_delfile(tic_fs* fs, const char* name)
{
    const char* path = tic_fs_path(fs, name);

    const FsString* pathString = utf8ToString(path);
#if defined(BAREMETALPI)
    bool result = (f_unlink(pathString) != FR_OK);
#else
    bool result = tic_remove(pathString);
#endif
    freeString(pathString);

#if defined(__EMSCRIPTEN__)
    syncfs();
#endif

    return result;
}

void tic_fs_homedir(tic_fs* fs)
{
    memset(fs->work, 0, sizeof fs->work);
}

void tic_fs_dirback(tic_fs* fs)
{
    if(isPublicRoot(fs))
    {
        tic_fs_homedir(fs);
        return;
    }

    char* start = fs->work;
    char* ptr = start + strlen(fs->work);

    while(ptr > start && *ptr != '/')
        ptr--;
    while(*ptr)
        *ptr++ = '\0';
}

void tic_fs_dir(tic_fs* fs, char* dir)
{
    snprintf(dir, TICNAME_MAX, "%s", fs->work);
}

void tic_fs_changedir(tic_fs* fs, const char* dir)
{
    char temp[TICNAME_MAX + 1];

    if(strlen(fs->work) > 0)
    {
        snprintf(temp, TICNAME_MAX + 1, "%s/%s", fs->work, dir);
    }
    else
    {
        snprintf(temp, TICNAME_MAX, "%s", dir);
    }

    snprintf(fs->work, sizeof fs->work, "%.*s", (int)(sizeof fs->work - 1), temp);

#if defined(__TIC_WINDOWS__)
    for(char *ptr = fs->work, *end = ptr + strlen(ptr); ptr < end; ptr++)
        if(*ptr == SLASH_SYMBOL)
            *ptr = '/';
#endif
}

typedef struct
{
    char* name;
    bool found;
    fs_isdir_callback done;
    void* data;

} EnumPublicDirsData;

static bool onEnumPublicDirs(const char* name, const char* title, const char* hash, s32 id, void* data, bool dir)
{
    (void)dir;
    (void)hash;
    (void)id;
    (void)title;
    EnumPublicDirsData* enumPublicDirsData = (EnumPublicDirsData*)data;

    if(strcmp(name, enumPublicDirsData->name) == 0)
    {
        enumPublicDirsData->found = true;
        return false;
    }

    return true;
}

static void onEnumPublicDirsDone(void* data)
{
    EnumPublicDirsData* enumPublicDirsData = data;
    enumPublicDirsData->done(enumPublicDirsData->found, enumPublicDirsData->data);
    free(enumPublicDirsData->name);
    free(enumPublicDirsData);
}

bool fs_isdir(const char* path)
{
#if defined(BAREMETALPI)
    FILINFO s;
    FRESULT res = f_stat(path, &s);
    if(res != FR_OK) return false;
    return s.fattrib & AM_DIR;
#else
    struct tic_stat_struct s;
    const FsString* pathString = utf8ToString(path);
    bool isdir = tic_stat(pathString, &s) == 0 && S_ISDIR(s.st_mode);
    freeString(pathString);
    return isdir;
#endif
}

bool tic_fs_isdir(tic_fs* fs, const char* name)
{
    if(*name == '.') return false;
    if(isRoot(fs) && strcmp(name, PublicDir) == 0) return true;

#if defined(BAREMETALPI)
    dbg("fsIsDirSync %s\n", name);
    FILINFO s;
    const char* path = tic_fs_path(fs, name);
    FRESULT res = f_stat(path, &s);
    if(res != FR_OK) return false;

    return s.fattrib & AM_DIR;
#else
    return fs_isdir(tic_fs_path(fs, name));
#endif
}

void tic_fs_isdir_async(tic_fs* fs, const char* name, fs_isdir_callback callback, void* data)
{
    if(isPublic(fs))
    {
        EnumPublicDirsData enumPublicDirsData = {strdup(name), false, callback, data};
        tic_fs_enum(fs, onEnumPublicDirs, onEnumPublicDirsDone, MOVE(enumPublicDirsData));
        return;
    }

    callback(tic_fs_isdir(fs, name), data);
}

bool fs_write(const char* name, const void* buffer, s32 size)
{
#if defined(BAREMETALPI)
    dbg("fs_write %s\n", name);
    FIL File;
    FRESULT res = f_open(&File, name, FA_WRITE | FA_CREATE_ALWAYS);
    if(res != FR_OK)
    {
        return false;
    }

    UINT written = 0;

    res = f_write(&File, buffer, size, &written);

    f_close(&File);
    if(res != FR_OK)
    {
        return false;
    }
    if(written != size)
    {
        dbg("Write size diff %d %d", size, written);
        return false;
    }
    return true;
#else
    const FsString* pathString = utf8ToString(name);
    FILE* file = tic_fopen(pathString, FS_WIDE("wb"));
    freeString(pathString);

    if(file)
    {
        const bool written = fwrite(buffer, 1, size, file) == (size_t)size;
        const bool closed = fclose(file) == 0;

#if defined(__EMSCRIPTEN__)
        syncfs();
#endif

        return written && closed;
    }

    return false;
#endif
}

void* fs_read(const char* path, s32* size)
{
#if defined(BAREMETALPI)
    dbg("fs_read %s\n", path);
    FILINFO fi;
    FRESULT res = f_stat(path, &fi);
    if(res != FR_OK) return NULL;
    FIL file;
    res = f_open(&file, path, FA_READ | FA_OPEN_EXISTING);
    if(res != FR_OK) return NULL;
    *size = fi.fsize; // size is in output!
    void* buffer = malloc(*size);
    UINT read = 0;
    res = f_read(&file, buffer, fi.fsize, &read);

    f_close(&file);
    if(read != (*size)) return NULL;

    return buffer;

#else
    const FsString* pathString = utf8ToString(path);
    FILE* file = tic_fopen(pathString, FS_WIDE("rb"));
    freeString(pathString);

    void* buffer = NULL;

    if(file)
    {

        fseek(file, 0, SEEK_END);
        *size = ftell(file);
        fseek(file, 0, SEEK_SET);

        if((buffer = malloc(*size)) && fread(buffer, *size, 1, file))
        {
        }

        fclose(file);
    }

    return buffer;

#endif
}

bool fs_exists(const char* name)
{
#if defined(BAREMETALPI)
    dbg("fs_exists %s\n", name);
    FILINFO s;

    FRESULT res = f_stat(name, &s);
    return res == FR_OK;
#else
    struct tic_stat_struct s;

    const FsString* pathString = utf8ToString(name);
    bool ret = tic_stat(pathString, &s) == 0;
    freeString(pathString);

    return ret;
#endif
}

bool tic_fs_exists(tic_fs* fs, const char* name)
{
    return fs_exists(tic_fs_path(fs, name));
}

u64 fs_date(const char* path)
{
#if defined(BAREMETALPI)
    dbg("fs_date %s\n", path);
    // TODO BAREMETALPI
    return 0;
#else
    struct tic_stat_struct s;

    const FsString* pathString = utf8ToString(path);
    s32 ret = tic_stat(pathString, &s);
    freeString(pathString);

    if(ret == 0 && S_ISREG(s.st_mode))
    {
        return s.st_mtime;
    }

    return 0;
#endif
}

bool tic_fs_saveroot(tic_fs* fs, const char* name, const void* data, s32 size, bool overwrite)
{
    const char* path = tic_fs_pathroot(fs, name);

    if(!overwrite)
    {
        if(fs_exists(path))
            return false;
    }

    return fs_write(path, data, size);
}

void* tic_fs_loadroot(tic_fs* fs, const char* name, s32* size)
{
    return fs_read(tic_fs_pathroot(fs, name), size);
}

bool tic_fs_makedir(tic_fs* fs, const char* name)
{
#if defined(BAREMETALPI)
    // TODO BAREMETALPI
    dbg("makeDir %s\n", name);

    const FsString* pathString = tic_fs_path(fs, name);
    char* path = strdup(pathString);
    if(path && *path)
    {                                     // make sure result has at least
        if(path[strlen(path) - 1] == '/') // one character
            path[strlen(path) - 1] = 0;
    }

    FRESULT res = f_mkdir(path);
    if(res != FR_OK)
    {
        dbg("Could not mkdir %s\n", name);
    }
    free(path);
    return (res != FR_OK);
#else

    const FsString* pathString = utf8ToString(tic_fs_path(fs, name));
    int result = tic_mkdir(pathString);
    freeString(pathString);

#if defined(__EMSCRIPTEN__)
    syncfs();
#endif
    return result;
#endif
}

#if defined(__TIC_WINDOWS__)
#define SEP "\\"
#else
#define SEP "/"
#endif

tic_fs* tic_fs_create(const char* path, tic_net* net)
{
    tic_fs* fs = (tic_fs*)calloc(1, sizeof(tic_fs));

    snprintf(fs->dir, sizeof fs->dir, "%s", path);

    if(path[strlen(path) - 1] != SEP[0])
        strcat(fs->dir, SEP);

    fs->net = net;

    return fs;
}

const char* fs_apppath()
{
    static char apppath[TICNAME_MAX];

#if defined(__TIC_WINDOWS__)
    {
        wchar_t wideAppPath[TICNAME_MAX];
        GetModuleFileNameW(NULL, wideAppPath, sizeof wideAppPath);
        WideCharToMultiByte(CP_UTF8, 0, wideAppPath, COUNT_OF(wideAppPath), apppath, COUNT_OF(apppath), 0, 0);
    }
#elif defined(__TIC_LINUX__)
    s32 size = readlink("/proc/self/exe", apppath, sizeof apppath);
    apppath[size] = '\0';
#elif defined(__TIC_MACOSX__)
    u32 size = sizeof apppath;
    _NSGetExecutablePath(apppath, &size);
#endif

    return apppath;
}

const char* fs_appfolder()
{
    static char appfolder[TICNAME_MAX];
    strcpy(appfolder, fs_apppath());

    char* pos = strrchr(appfolder, SLASH_SYMBOL);

    if(pos && pos[1])
        pos[1] = '\0';

    return appfolder;
}
