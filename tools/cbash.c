/* cbash - Cortex Bash Client
 * Sends commands to cbashd and returns output
 *
 * Usage: cbash --id=SERVER_ID --cmd="command"
 *        cbash --id=SERVER_ID -c "command"
 *
 * If cbashd is not running for this ID, it will be started.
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

#define SOCKET_PATH_FMT "/tmp/cbash-%s.sock"
#define PID_PATH_FMT "/tmp/cbash-%s.pid"
#define CBASHD_PATH "/home/cortex/Cortex-Desktop/tools/cbashd"
#define MAX_OUTPUT 65536

static char server_id[32] = "";
static char command[4096] = "";
static char socket_path[128] = "";
static char pid_path[128] = "";

/* Check if cbashd is running for this ID */
static int is_daemon_running(void) {
    FILE *f = fopen(pid_path, "r");
    if (!f) return 0;

    int pid;
    if (fscanf(f, "%d", &pid) != 1) {
        fclose(f);
        return 0;
    }
    fclose(f);

    /* Check if process exists */
    if (kill(pid, 0) == 0) {
        return 1;
    }

    /* Clean up stale files */
    unlink(pid_path);
    unlink(socket_path);
    return 0;
}

/* Start cbashd */
static int start_daemon(void) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        /* Child - start cbashd */
        setsid();

        /* Redirect output */
        freopen("/tmp/cbashd.log", "a", stdout);
        freopen("/tmp/cbashd.log", "a", stderr);

        char id_arg[64];
        snprintf(id_arg, sizeof(id_arg), "--id=%s", server_id);

        execlp(CBASHD_PATH, "cbashd", id_arg, NULL);
        perror("exec cbashd");
        exit(1);
    }

    /* Parent - wait for daemon to start */
    for (int i = 0; i < 20; i++) {  /* Wait up to 2 seconds */
        usleep(100000);
        if (is_daemon_running()) {
            return 0;
        }
    }

    fprintf(stderr, "Failed to start cbashd\n");
    return -1;
}

/* Send command and get output */
static char* send_command(void) {
    static char output[MAX_OUTPUT];
    output[0] = '\0';

    int sock = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock < 0) {
        snprintf(output, sizeof(output), "Error: socket: %s", strerror(errno));
        return output;
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, socket_path, sizeof(addr.sun_path) - 1);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        snprintf(output, sizeof(output), "Error: connect: %s", strerror(errno));
        close(sock);
        return output;
    }

    /* Send command */
    write(sock, command, strlen(command));

    /* Receive output - use memcpy instead of strcat for O(n) performance */
    int total = 0;
    char buf[4096];
    int n;

    while ((n = read(sock, buf, sizeof(buf))) > 0) {
        /* Truncate if necessary to prevent overflow */
        if (total + n >= MAX_OUTPUT - 1) {
            n = MAX_OUTPUT - 1 - total;
            if (n <= 0) break;
        }
        memcpy(output + total, buf, n);
        total += n;
        output[total] = '\0';
    }

    close(sock);
    return output;
}

static void usage(void) {
    fprintf(stderr, "Usage: cbash --id=SERVER_ID --cmd=\"command\"\n");
    fprintf(stderr, "       cbash --id=SERVER_ID -c \"command\"\n");
}

int main(int argc, char *argv[]) {
    /* Parse arguments */
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--id=", 5) == 0) {
            strncpy(server_id, argv[i] + 5, sizeof(server_id) - 1);
        } else if (strncmp(argv[i], "--cmd=", 6) == 0) {
            strncpy(command, argv[i] + 6, sizeof(command) - 1);
        } else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            strncpy(command, argv[++i], sizeof(command) - 1);
        }
    }

    if (strlen(server_id) == 0 || strlen(command) == 0) {
        usage();
        return 1;
    }

    /* Setup paths */
    snprintf(socket_path, sizeof(socket_path), SOCKET_PATH_FMT, server_id);
    snprintf(pid_path, sizeof(pid_path), PID_PATH_FMT, server_id);

    /* Start daemon if not running */
    if (!is_daemon_running()) {
        if (start_daemon() < 0) {
            return 1;
        }
    }

    /* Send command */
    char *output = send_command();
    printf("%s", output);

    return 0;
}
