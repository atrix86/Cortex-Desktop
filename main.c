/* Cortex Window Manager - Main Entry Point */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include "wm.h"
#include "window.h"
#include "ui.h"

/* Spawn a program */
static void spawn(const char *cmd) {
    printf("Spawning: %s\n", cmd);
    if (fork() == 0) {
        setsid();
        execlp("/bin/sh", "sh", "-c", cmd, NULL);
        perror("execlp failed");
        exit(1);
    }
}

/* Signal handler for SIGCHLD to reap zombie processes */
static void sigchld_handler(int sig) {
    (void)sig;
    while (waitpid(-1, NULL, WNOHANG) > 0);
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    printf("=== Cortex Window Manager (C) ===\n");
    printf("With proper FOCUS management!\n\n");

    /* Set up signal handler */
    struct sigaction sa;
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    sigaction(SIGCHLD, &sa, NULL);

    /* Initialize WM */
    if (wm_init() < 0) {
        fprintf(stderr, "Failed to initialize WM\n");
        return 1;
    }

    /* Become the window manager */
    if (wm_become_wm() < 0) {
        fprintf(stderr, "Failed to become window manager\n");
        wm_cleanup();
        return 1;
    }

    /* Get screen size */
    int screen_w, screen_h;
    wm_get_screen_size(&screen_w, &screen_h);

    /* Initialize window management */
    window_init(wm_get_display());

    /* Initialize UI */
    ui_init(wm_get_display(), screen_w, screen_h);

    /* Spawn programs after a short delay */
    sleep(1);

    /* Spawn xterm instances */
    spawn("xterm -title 'Terminal 1' -geometry 80x24+100+100");
    spawn("xterm -title 'Terminal 2' -geometry 80x24+300+200");

    /* Optionally spawn Firefox (commented out by default) */
    /* spawn("firefox --new-window about:blank"); */

    printf("\n=== Starting event loop ===\n");
    printf("Click on windows to focus them.\n");
    printf("Drag titlebars to move windows.\n");
    printf("Click [X] to close windows.\n\n");

    /* Start event loop */
    wm_event_loop();

    /* Cleanup */
    ui_cleanup();
    wm_cleanup();

    printf("Cortex WM exited.\n");
    return 0;
}
