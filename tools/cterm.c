/* cterm - Cortex Shared Terminal Client
 * Communicates with ctermd to open/read/write shared terminals
 *
 * Usage:
 *   cterm --id=ID open [command]  - Open terminal with command (default: bash)
 *   cterm --id=ID read            - Read screen content
 *   cterm --id=ID write "text"    - Send input to terminal
 *   cterm --id=ID cursor          - Get cursor position
 *   cterm --id=ID close           - Close terminal
 *   cterm --id=ID status          - Check if terminal is running
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <signal.h>
#include <errno.h>

#define SOCKET_PATH_FMT "/tmp/cterm-%s.sock"
#define PID_PATH_FMT "/tmp/cterm-%s.pid"
#define CTERMD_PATH "/home/cortex/Cortex-Desktop/tools/ctermd"
#define MAX_RESPONSE 65536

static char server_id[32] = "";
static char socket_path[128] = "";
static char pid_path[128] = "";

/* Check if ctermd is running for this ID */
static int is_daemon_running(void) {
    FILE *f = fopen(pid_path, "r");
    if (!f) return 0;

    int pid;
    if (fscanf(f, "%d", &pid) != 1) {
        fclose(f);
        return 0;
    }
    fclose(f);

    if (kill(pid, 0) == 0) {
        return 1;
    }

    /* Clean up stale files */
    unlink(pid_path);
    unlink(socket_path);
    return 0;
}

/* Start ctermd with specified command */
static int start_daemon(const char *cmd) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        /* Child - start ctermd */
        setsid();

        /* Redirect output */
        freopen("/tmp/ctermd.log", "a", stdout);
        freopen("/tmp/ctermd.log", "a", stderr);

        char id_arg[64];
        snprintf(id_arg, sizeof(id_arg), "--id=%s", server_id);

        if (cmd && strlen(cmd) > 0) {
            char cmd_arg[512];
            snprintf(cmd_arg, sizeof(cmd_arg), "--cmd=%s", cmd);
            execlp(CTERMD_PATH, "ctermd", id_arg, cmd_arg, NULL);
        } else {
            execlp(CTERMD_PATH, "ctermd", id_arg, NULL);
        }
        perror("exec ctermd");
        exit(1);
    }

    /* Parent - wait for daemon to start */
    for (int i = 0; i < 30; i++) { /* Wait up to 3 seconds */
        usleep(100000);
        if (is_daemon_running()) {
            return 0;
        }
    }

    fprintf(stderr, "Failed to start ctermd\n");
    return -1;
}

/* Send command to ctermd and get response */
static char* send_command(const char *cmd) {
    static char response[MAX_RESPONSE];
    response[0] = '\0';

    int sock = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock < 0) {
        snprintf(response, sizeof(response), "ERROR:socket: %s", strerror(errno));
        return response;
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, socket_path, sizeof(addr.sun_path) - 1);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        snprintf(response, sizeof(response), "ERROR:connect: %s", strerror(errno));
        close(sock);
        return response;
    }

    /* Send command */
    write(sock, cmd, strlen(cmd));
    write(sock, "\n", 1);

    /* Receive response */
    int total = 0;
    char buf[4096];
    int n;

    while ((n = read(sock, buf, sizeof(buf) - 1)) > 0) {
        buf[n] = '\0';
        if (total + n < MAX_RESPONSE - 1) {
            strcat(response, buf);
            total += n;
        }
    }

    close(sock);
    return response;
}

/* Escape special characters for WRITE command */
static void escape_string(const char *input, char *output, int max_len) {
    char *out = output;
    const char *in = input;
    int len = 0;

    while (*in && len < max_len - 2) {
        switch (*in) {
            case '\n':
                *out++ = '\\';
                *out++ = 'n';
                len += 2;
                break;
            case '\r':
                *out++ = '\\';
                *out++ = 'r';
                len += 2;
                break;
            case '\t':
                *out++ = '\\';
                *out++ = 't';
                len += 2;
                break;
            case '\033':
                *out++ = '\\';
                *out++ = 'e';
                len += 2;
                break;
            case '\\':
                *out++ = '\\';
                *out++ = '\\';
                len += 2;
                break;
            default:
                *out++ = *in;
                len++;
                break;
        }
        in++;
    }
    *out = '\0';
}

static void usage(void) {
    fprintf(stderr, "Usage:\n");
    fprintf(stderr, "  cterm --id=ID open [command]  - Open terminal\n");
    fprintf(stderr, "  cterm --id=ID read            - Read screen\n");
    fprintf(stderr, "  cterm --id=ID write \"text\"    - Send input\n");
    fprintf(stderr, "  cterm --id=ID cursor          - Get cursor\n");
    fprintf(stderr, "  cterm --id=ID close           - Close terminal\n");
    fprintf(stderr, "  cterm --id=ID status          - Check status\n");
}

int main(int argc, char *argv[]) {
    char *action = NULL;
    char *extra_arg = NULL;

    /* Parse arguments */
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--id=", 5) == 0) {
            strncpy(server_id, argv[i] + 5, sizeof(server_id) - 1);
        } else if (!action) {
            action = argv[i];
        } else if (!extra_arg) {
            extra_arg = argv[i];
        }
    }

    if (strlen(server_id) == 0 || !action) {
        usage();
        return 1;
    }

    /* Setup paths */
    snprintf(socket_path, sizeof(socket_path), SOCKET_PATH_FMT, server_id);
    snprintf(pid_path, sizeof(pid_path), PID_PATH_FMT, server_id);

    /* Handle actions */
    if (strcmp(action, "open") == 0) {
        if (is_daemon_running()) {
            printf("ALREADY_RUNNING\n");
            return 0;
        }
        if (start_daemon(extra_arg) < 0) {
            return 1;
        }
        printf("OK:started\n");
        return 0;
    }

    if (strcmp(action, "status") == 0) {
        if (is_daemon_running()) {
            printf("RUNNING\n");
        } else {
            printf("STOPPED\n");
        }
        return 0;
    }

    /* All other commands require daemon to be running */
    if (!is_daemon_running()) {
        fprintf(stderr, "ERROR:terminal not running (use 'open' first)\n");
        return 1;
    }

    if (strcmp(action, "read") == 0) {
        char *response = send_command("READ");
        printf("%s", response);
        return 0;
    }

    if (strcmp(action, "write") == 0) {
        if (!extra_arg) {
            fprintf(stderr, "ERROR:write requires text argument\n");
            return 1;
        }
        char cmd[8192];
        char escaped[4096];
        escape_string(extra_arg, escaped, sizeof(escaped));
        snprintf(cmd, sizeof(cmd), "WRITE:%s", escaped);
        char *response = send_command(cmd);
        printf("%s", response);
        return 0;
    }

    if (strcmp(action, "cursor") == 0) {
        char *response = send_command("CURSOR");
        printf("%s", response);
        return 0;
    }

    if (strcmp(action, "close") == 0) {
        char *response = send_command("CLOSE");
        printf("%s", response);
        return 0;
    }

    fprintf(stderr, "Unknown action: %s\n", action);
    usage();
    return 1;
}
