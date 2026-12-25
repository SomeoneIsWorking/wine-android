// Checks which minimized window wineandroid brings back: the last one, once nothing else is shown.
#include <stdio.h>

#include "minimized.h"

enum { kGame = 0x10020, kOther = 0x20030, kHelper = 0x30040, kLauncher = 0x40050 };

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        ++failures;
    }
}

int main(void) {
    static struct toplevel_list list;

    check(!toplevel_changed(&list, kHelper, 1, 0, 0, 0), "a helper without a size restores nothing");
    check(!toplevel_changed(&list, kGame, 1, 0, 1920, 1080), "the game shows");
    check(!toplevel_changed(&list, kOther, 1, 0, 400, 300), "another program's window opens");
    check(!toplevel_changed(&list, kGame, 1, 1, 160, 31), "the game minimizes itself behind it");
    check(toplevel_destroyed(&list, kOther) == kGame, "the other window goes: the game comes back");
    check(!toplevel_changed(&list, kGame, 1, 0, 1920, 1080), "the game is shown again");
    check(!toplevel_changed(&list, kGame, 1, 1, 160, 31), "a program that minimizes itself is left so");
    check(!toplevel_changed(&list, kGame, 1, 0, 1920, 1080), "the game is shown once more");

    toplevel_changed(&list, kOther, 1, 0, 400, 300);
    toplevel_changed(&list, kGame, 1, 1, 160, 31);
    check(toplevel_changed(&list, kOther, 0, 0, 400, 300) == kGame, "a window that hides brings the game back too");
    toplevel_changed(&list, kGame, 1, 0, 1920, 1080);

    toplevel_changed(&list, kLauncher, 1, 1, 160, 31);
    check(toplevel_destroyed(&list, kGame) == kLauncher, "a launcher comes back after its game");
    check(!toplevel_destroyed(&list, kHelper), "a helper's end restores nothing");
    check(!toplevel_destroyed(&list, 0x999), "an unknown window restores nothing");

    if (!failures) printf("ok\n");
    return failures != 0;
}
