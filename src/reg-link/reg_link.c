/* Makes one registry key under HKCU a symbolic link to another.
 *
 * usage: reg_link KEY TARGET     both under HKCU, such as Software\Vendor\Game
 *
 * A plain KEY is merged into TARGET first: values and subkeys TARGET lacks move over, and those it
 * has stay as they are. A KEY that is already a link to TARGET is left alone. Exits 0 once KEY
 * links to TARGET, 1 on a registry error and 2 on a bad command line. */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_KEY_NAME 256
#define MAX_VALUE_NAME 16384
#define KEY_NAME_INFORMATION_CLASS 3 /* KeyNameInformation */

struct key_name
{
    ULONG length; /* in bytes */
    WCHAR name[4096];
};

NTSTATUS NTAPI NtQueryKey(HANDLE key, int info_class, void *info, ULONG size, ULONG *needed);
NTSTATUS NTAPI NtDeleteKey(HANDLE key);

static const WCHAR link_value[] = L"SymbolicLinkValue";

static int fail(const char *what, LONG error)
{
    fprintf(stderr, "reg_link: %s: error %ld\n", what, error);
    return 1;
}

static LONG merge_values(HKEY from, HKEY to)
{
    WCHAR *name = malloc(MAX_VALUE_NAME * sizeof(*name));
    LONG error = name ? ERROR_SUCCESS : ERROR_OUTOFMEMORY;

    for (DWORD i = 0; !error; i++)
    {
        DWORD name_len = MAX_VALUE_NAME, type, size = 0;
        BYTE *data;

        if ((error = RegEnumValueW(from, i, name, &name_len, NULL, &type, NULL, &size)))
        {
            break;
        }
        if (RegQueryValueExW(to, name, NULL, NULL, NULL, NULL) != ERROR_FILE_NOT_FOUND)
        {
            continue;
        }
        if (!(data = malloc(size + 1)))
        {
            error = ERROR_OUTOFMEMORY;
            break;
        }
        if (!(error = RegQueryValueExW(from, name, NULL, &type, data, &size)))
        {
            error = RegSetValueExW(to, name, 0, type, data, size);
        }
        free(data);
    }
    free(name);
    return error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : error;
}

static LONG merge_key(HKEY from, HKEY to)
{
    WCHAR name[MAX_KEY_NAME];
    LONG error = merge_values(from, to);

    for (DWORD i = 0; !error; i++)
    {
        DWORD name_len = MAX_KEY_NAME;
        HKEY from_child, to_child;

        if ((error = RegEnumKeyExW(from, i, name, &name_len, NULL, NULL, NULL, NULL)))
        {
            break;
        }
        if ((error = RegOpenKeyExW(from, name, 0, KEY_READ, &from_child)))
        {
            break;
        }
        if (!(error = RegCreateKeyExW(to, name, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &to_child, NULL)))
        {
            error = merge_key(from_child, to_child);
            RegCloseKey(to_child);
        }
        RegCloseKey(from_child);
    }
    return error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : error;
}

/* 1 when KEY is a link to path, 0 when it is absent or a plain key, -1 when it links elsewhere */
static int links_to(const WCHAR *key, const struct key_name *path)
{
    WCHAR current[ARRAYSIZE(path->name)];
    DWORD type, size = sizeof(current);
    LONG error;
    HKEY link;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, key, REG_OPTION_OPEN_LINK, KEY_READ, &link))
    {
        return 0;
    }
    error = RegQueryValueExW(link, link_value, NULL, &type, (BYTE *)current, &size);
    RegCloseKey(link);
    if (error || type != REG_LINK)
    {
        return 0;
    }
    return size == path->length && !_wcsnicmp(current, path->name, size / sizeof(WCHAR)) ? 1 : -1;
}

static LONG create_link(const WCHAR *key, const struct key_name *path)
{
    LONG error;
    HKEY link;

    if ((error = RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, REG_OPTION_CREATE_LINK,
                                 KEY_ALL_ACCESS, NULL, &link, NULL)))
    {
        return error;
    }
    if ((error = RegSetValueExW(link, link_value, 0, REG_LINK, (const BYTE *)path->name, path->length)))
    {
        NtDeleteKey(link); /* a link without a target would hide the key from the game */
    }
    RegCloseKey(link);
    return error;
}

int wmain(int argc, WCHAR **argv)
{
    static struct key_name path;
    HKEY source, target;
    NTSTATUS status;
    ULONG needed;
    LONG error;

    if (argc == 2 && (!wcscmp(argv[1], L"--help") || !wcscmp(argv[1], L"/?")))
    {
        puts("usage: reg_link KEY TARGET\nMakes HKCU\\KEY a registry link to HKCU\\TARGET, "
             "keeping the values KEY has and TARGET lacks.");
        return 0;
    }
    if (argc != 3 || !_wcsicmp(argv[1], argv[2]))
    {
        fputs("usage: reg_link KEY TARGET\n", stderr);
        return 2;
    }

    if ((error = RegCreateKeyExW(HKEY_CURRENT_USER, argv[2], 0, NULL, 0, KEY_ALL_ACCESS, NULL, &target, NULL)))
    {
        return fail("cannot open the target", error);
    }
    if ((status = NtQueryKey(target, KEY_NAME_INFORMATION_CLASS, &path, sizeof(path), &needed)))
    {
        return fail("cannot read the target's path", RtlNtStatusToDosError(status));
    }
    switch (links_to(argv[1], &path))
    {
    case 1:
        return 0;
    case -1:
        return fail("the key links elsewhere", ERROR_ALREADY_EXISTS);
    }

    if (!(error = RegOpenKeyExW(HKEY_CURRENT_USER, argv[1], 0, KEY_READ, &source)))
    {
        error = merge_key(source, target);
        RegCloseKey(source);
        if (error)
        {
            return fail("cannot merge the key into the target", error);
        }
        if ((error = RegDeleteTreeW(HKEY_CURRENT_USER, argv[1])))
        {
            return fail("cannot remove the merged key", error);
        }
    }
    else if (error != ERROR_FILE_NOT_FOUND)
    {
        return fail("cannot open the key", error);
    }
    if ((error = create_link(argv[1], &path)))
    {
        return fail("cannot create the link", error);
    }
    return 0;
}
