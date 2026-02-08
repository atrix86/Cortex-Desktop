/* cmcp - Cortex MCP Control
 * Control panel for multiple MCP daemon instances
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>

#define WINDOW_WIDTH 350
#define WINDOW_HEIGHT 280
#define SERVERS_DIR "/tmp/cmcpd-servers"
#define DAEMON_PATH "/home/cortex/Cortex-Desktop/tools/cmcpd"
#define MAX_SERVERS 10

static Display *display;
static Window window;
static int screen;
static Visual *visual;
static int running = 1;

/* Server info */
typedef struct {
    int port;
    int pid;
    char id[16];
    char user[16];
    int active;
    int auth;  /* 1 if authentication required */
} ServerInfo;

static ServerInfo servers[MAX_SERVERS];
static int server_count = 0;
static int selected_server = -1;

/* Input fields for new server */
static char input_port[8] = "";
static char input_id[16] = "";
static char input_user[16] = "";
static char input_secret[32] = "";
static int input_focus = 0;  /* 0=port, 1=id, 2=user, 3=secret */

/* Column positions and widths */
#define COL_PORT_X   18
#define COL_PORT_W   47
#define COL_ID_X     70
#define COL_ID_W     70
#define COL_USER_X   145
#define COL_USER_W   50
#define COL_AUTH_X   200
#define COL_AUTH_W   75
#define COL_STATUS_X 280
#define COL_STATUS_W 45
#define ROW_HEIGHT   18

/* Button areas - all same size */
static struct { int x, y, w, h; } btn_apply = {20, 230, 80, 35};
static struct { int x, y, w, h; } btn_stop = {110, 230, 80, 35};
static struct { int x, y, w, h; } btn_close = {250, 230, 80, 35};

/* Track if editing existing server */
static int editing_server = -1;  /* -1 = new, >= 0 = index of server being edited */

/* Scan for active servers */
static void scan_servers(void) {
    server_count = 0;
    memset(servers, 0, sizeof(servers));

    DIR *dir = opendir(SERVERS_DIR);
    if (!dir) return;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && server_count < MAX_SERVERS) {
        if (entry->d_name[0] == '.') continue;

        char path[256];
        snprintf(path, sizeof(path), "%s/%s", SERVERS_DIR, entry->d_name);

        FILE *f = fopen(path, "r");
        if (!f) continue;

        char buf[256];
        if (fgets(buf, sizeof(buf), f)) {
            /* Parse JSON: {"id":"xxx","port":8081,"pid":1234} */
            ServerInfo *s = &servers[server_count];

            char *id_start = strstr(buf, "\"id\":");
            if (id_start) {
                id_start += 5;
                /* Skip space and opening quote */
                while (*id_start == ' ') id_start++;
                if (*id_start == '"') id_start++;
                char *id_end = strchr(id_start, '"');
                if (id_end) {
                    int len = id_end - id_start;
                    if (len > 15) len = 15;
                    strncpy(s->id, id_start, len);
                    s->id[len] = '\0';
                }
            }

            char *port_start = strstr(buf, "\"port\":");
            if (port_start) {
                port_start += 7;
                while (*port_start == ' ') port_start++;
                s->port = atoi(port_start);
            }

            char *pid_start = strstr(buf, "\"pid\":");
            if (pid_start) {
                pid_start += 6;
                while (*pid_start == ' ') pid_start++;
                s->pid = atoi(pid_start);
            }

            char *user_start = strstr(buf, "\"user\":");
            if (user_start) {
                user_start += 7;
                while (*user_start == ' ') user_start++;
                if (*user_start == '"') user_start++;
                char *user_end = strchr(user_start, '"');
                if (user_end) {
                    int len = user_end - user_start;
                    if (len > 15) len = 15;
                    strncpy(s->user, user_start, len);
                    s->user[len] = '\0';
                }
            }

            char *auth_start = strstr(buf, "\"auth\":");
            if (auth_start) {
                auth_start += 7;
                while (*auth_start == ' ') auth_start++;
                s->auth = (strncmp(auth_start, "true", 4) == 0) ? 1 : 0;
            }

            /* Check if process is still running */
            if (s->pid > 0 && kill(s->pid, 0) == 0) {
                s->active = 1;
                server_count++;
            } else {
                /* Clean up stale file */
                fclose(f);
                unlink(path);
                continue;
            }
        }
        fclose(f);
    }
    closedir(dir);
}

/* Send command to control socket */
static int control_cmd(int port, const char *cmd, char *response, size_t resp_size) {
    char sock_path[64];
    snprintf(sock_path, sizeof(sock_path), "/tmp/cmcpd-%d.sock", port);

    int sock = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock < 0) return -1;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, sock_path, sizeof(addr.sun_path) - 1);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(sock);
        return -1;
    }

    write(sock, cmd, strlen(cmd));

    if (response && resp_size > 0) {
        ssize_t n = read(sock, response, resp_size - 1);
        if (n > 0) response[n] = '\0';
        else response[0] = '\0';
    }

    close(sock);
    return 0;
}

/* Start new daemon */
static void start_daemon(int port, const char *id, const char *secret) {
    /* Check if port already in use */
    for (int i = 0; i < server_count; i++) {
        if (servers[i].port == port && servers[i].active) {
            return;  /* Already running */
        }
    }

    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        freopen("/tmp/cmcpd.log", "a", stdout);
        freopen("/tmp/cmcpd.log", "a", stderr);

        char port_arg[16];
        snprintf(port_arg, sizeof(port_arg), "--port=%d", port);

        char id_arg[32] = "";
        if (id && strlen(id) > 0) {
            snprintf(id_arg, sizeof(id_arg), "--id=%s", id);
        }

        /* Start without secret - will be set via control socket */
        if (strlen(id_arg) > 0) {
            execlp("python3", "python3", DAEMON_PATH, port_arg, id_arg, NULL);
        } else {
            execlp("python3", "python3", DAEMON_PATH, port_arg, NULL);
        }
        perror("exec failed");
        exit(1);
    }

    usleep(500000);  /* Wait for server to start */
    scan_servers();

    char cmd[64];
    char resp[64];

    /* Set user via control socket if provided */
    if (strlen(input_user) > 0) {
        snprintf(cmd, sizeof(cmd), "set user %s", input_user);
        control_cmd(port, cmd, resp, sizeof(resp));
    }

    /* Set password via control socket if provided */
    if (secret && strlen(secret) > 0) {
        snprintf(cmd, sizeof(cmd), "set pass %s", secret);
        control_cmd(port, cmd, resp, sizeof(resp));
    }

    scan_servers();  /* Refresh to see status */
}

/* Stop daemon via control socket */
static void stop_daemon(int index) {
    if (index < 0 || index >= server_count) return;
    if (!servers[index].active) return;

    char resp[64];
    /* Try graceful shutdown via control socket */
    if (control_cmd(servers[index].port, "exit", resp, sizeof(resp)) < 0) {
        /* Fallback to SIGTERM if socket fails */
        kill(servers[index].pid, SIGTERM);
    }

    usleep(500000);  /* Wait for shutdown */
    scan_servers();
    selected_server = -1;
}

/* Draw UI */
static void draw(void) {
    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, window, visual, WINDOW_WIDTH, WINDOW_HEIGHT
    );
    cairo_t *cr = cairo_create(surface);

    /* Background */
    cairo_set_source_rgb(cr, 0.12, 0.12, 0.12);
    cairo_paint(cr);

    /* Title */
    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 14);
    cairo_move_to(cr, 20, 25);
    cairo_show_text(cr, "MCP Servers");

    /* Server list header */
    cairo_set_font_size(cr, 10);
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_move_to(cr, 20, 50);
    cairo_show_text(cr, "PORT");
    cairo_move_to(cr, 70, 50);
    cairo_show_text(cr, "ID");
    cairo_move_to(cr, 145, 50);
    cairo_show_text(cr, "USER");
    cairo_move_to(cr, 200, 50);
    cairo_show_text(cr, "AUTH");
    cairo_move_to(cr, 280, 50);
    cairo_show_text(cr, "STATUS");

    /* Server list */
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);

    int y = 70;
    for (int i = 0; i < server_count && i < 5; i++) {
        int row_y = y - 12;

        /* Draw field boxes for this row */
        if (i == selected_server) {
            /* Selected row - highlighted boxes */
            cairo_set_source_rgb(cr, 0.2, 0.3, 0.4);
            cairo_rectangle(cr, COL_PORT_X, row_y, COL_PORT_W, ROW_HEIGHT);
            cairo_rectangle(cr, COL_ID_X, row_y, COL_ID_W, ROW_HEIGHT);
            cairo_rectangle(cr, COL_USER_X, row_y, COL_USER_W, ROW_HEIGHT);
            cairo_rectangle(cr, COL_AUTH_X, row_y, COL_AUTH_W, ROW_HEIGHT);
            cairo_rectangle(cr, COL_STATUS_X, row_y, COL_STATUS_W, ROW_HEIGHT);
            cairo_fill(cr);
        }

        /* Box outlines */
        cairo_set_source_rgb(cr, 0.3, 0.3, 0.3);
        cairo_rectangle(cr, COL_PORT_X, row_y, COL_PORT_W, ROW_HEIGHT);
        cairo_rectangle(cr, COL_ID_X, row_y, COL_ID_W, ROW_HEIGHT);
        cairo_rectangle(cr, COL_USER_X, row_y, COL_USER_W, ROW_HEIGHT);
        cairo_rectangle(cr, COL_AUTH_X, row_y, COL_AUTH_W, ROW_HEIGHT);
        cairo_rectangle(cr, COL_STATUS_X, row_y, COL_STATUS_W, ROW_HEIGHT);
        cairo_stroke(cr);

        /* Text content */
        cairo_set_source_rgb(cr, 0.8, 0.8, 0.8);

        char buf[32];
        snprintf(buf, sizeof(buf), "%d", servers[i].port);
        cairo_move_to(cr, COL_PORT_X + 3, y);
        cairo_show_text(cr, buf);

        cairo_move_to(cr, COL_ID_X + 3, y);
        cairo_show_text(cr, servers[i].id);

        cairo_move_to(cr, COL_USER_X + 3, y);
        cairo_show_text(cr, servers[i].user);

        /* Auth status - show ***** if password set, empty if not */
        if (servers[i].auth) {
            cairo_move_to(cr, COL_AUTH_X + 3, y);
            cairo_show_text(cr, "*****");
        }

        if (servers[i].active) {
            cairo_set_source_rgb(cr, 0.0, 0.8, 0.0);
            cairo_move_to(cr, COL_STATUS_X + 3, y);
            cairo_show_text(cr, "RUN");
        }

        y += 20;
    }

    if (server_count == 0) {
        cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
        cairo_move_to(cr, 20, 70);
        cairo_show_text(cr, "(no servers running)");
    }

    /* Input row - exactly same columns as header */
    int input_y = 70 + server_count * 20;
    if (input_y < 90) input_y = 90;
    if (input_y > 170) input_y = 170;
    int input_row_y = input_y - 12;

    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);

    /* Draw all input field boxes */
    cairo_set_source_rgb(cr, 0.3, 0.3, 0.3);
    cairo_rectangle(cr, COL_PORT_X, input_row_y, COL_PORT_W, ROW_HEIGHT);
    cairo_rectangle(cr, COL_ID_X, input_row_y, COL_ID_W, ROW_HEIGHT);
    cairo_rectangle(cr, COL_USER_X, input_row_y, COL_USER_W, ROW_HEIGHT);
    cairo_rectangle(cr, COL_AUTH_X, input_row_y, COL_AUTH_W, ROW_HEIGHT);
    cairo_stroke(cr);

    /* Highlight focused field */
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    if (input_focus == 0) {
        cairo_rectangle(cr, COL_PORT_X, input_row_y, COL_PORT_W, ROW_HEIGHT);
    } else if (input_focus == 1) {
        cairo_rectangle(cr, COL_ID_X, input_row_y, COL_ID_W, ROW_HEIGHT);
    } else if (input_focus == 2) {
        cairo_rectangle(cr, COL_USER_X, input_row_y, COL_USER_W, ROW_HEIGHT);
    } else {
        cairo_rectangle(cr, COL_AUTH_X, input_row_y, COL_AUTH_W, ROW_HEIGHT);
    }
    cairo_stroke(cr);

    /* PORT input with cursor */
    cairo_set_source_rgb(cr, 0.8, 0.8, 0.8);
    cairo_move_to(cr, COL_PORT_X + 3, input_y);
    cairo_show_text(cr, input_port);
    if (input_focus == 0) {
        /* Draw cursor | after text */
        cairo_text_extents_t ext;
        cairo_text_extents(cr, input_port, &ext);
        cairo_move_to(cr, COL_PORT_X + 3 + ext.x_advance, input_y);
        cairo_show_text(cr, "|");
    }

    /* ID input with cursor */
    cairo_move_to(cr, COL_ID_X + 3, input_y);
    cairo_show_text(cr, input_id);
    if (input_focus == 1) {
        cairo_text_extents_t ext;
        cairo_text_extents(cr, input_id, &ext);
        cairo_move_to(cr, COL_ID_X + 3 + ext.x_advance, input_y);
        cairo_show_text(cr, "|");
    }

    /* USER input with cursor */
    cairo_move_to(cr, COL_USER_X + 3, input_y);
    cairo_show_text(cr, input_user);
    if (input_focus == 2) {
        cairo_text_extents_t ext;
        cairo_text_extents(cr, input_user, &ext);
        cairo_move_to(cr, COL_USER_X + 3 + ext.x_advance, input_y);
        cairo_show_text(cr, "|");
    }

    /* SECRET input with cursor - show * for each character */
    cairo_move_to(cr, COL_AUTH_X + 3, input_y);
    int secret_len = strlen(input_secret);
    if (secret_len > 0) {
        char stars[32];
        int i;
        for (i = 0; i < secret_len && i < 31; i++) {
            stars[i] = '*';
        }
        stars[i] = '\0';
        cairo_show_text(cr, stars);
    }
    if (input_focus == 3) {
        cairo_text_extents_t ext;
        if (secret_len > 0) {
            char stars[32];
            int i;
            for (i = 0; i < secret_len && i < 31; i++) {
                stars[i] = '*';
            }
            stars[i] = '\0';
            cairo_text_extents(cr, stars, &ext);
        } else {
            ext.x_advance = 0;
        }
        cairo_move_to(cr, COL_AUTH_X + 3 + ext.x_advance, input_y);
        cairo_show_text(cr, "|");
    }

    /* Bottom buttons - all same size */
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 11);

    /* Apply button */
    cairo_set_source_rgb(cr, 0.0, 0.4, 0.0);
    cairo_rectangle(cr, 20, 230, 80, 35);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.0, 0.8, 0.0);
    cairo_rectangle(cr, 20, 230, 80, 35);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_move_to(cr, 35, 252);
    cairo_show_text(cr, "Apply");

    /* Stop button */
    int can_stop = (selected_server >= 0 && selected_server < server_count);
    if (can_stop) {
        cairo_set_source_rgb(cr, 0.5, 0.0, 0.0);
    } else {
        cairo_set_source_rgb(cr, 0.2, 0.2, 0.2);
    }
    cairo_rectangle(cr, 110, 230, 80, 35);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, can_stop ? 0.8 : 0.4, 0.0, 0.0);
    cairo_rectangle(cr, 110, 230, 80, 35);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, can_stop ? 1.0 : 0.5, can_stop ? 1.0 : 0.5, can_stop ? 1.0 : 0.5);
    cairo_move_to(cr, 132, 252);
    cairo_show_text(cr, "Stop");

    /* Close button */
    cairo_set_source_rgb(cr, 0.25, 0.25, 0.25);
    cairo_rectangle(cr, 250, 230, 80, 35);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_rectangle(cr, 250, 230, 80, 35);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_move_to(cr, 270, 252);
    cairo_show_text(cr, "Close");

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Check if point in rect */
static int in_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
}

/* Get input row Y position */
static int get_input_y(void) {
    int input_y = 70 + server_count * 20;
    if (input_y < 90) input_y = 90;
    if (input_y > 150) input_y = 150;
    return input_y;
}

/* Handle click */
static void handle_click(int x, int y) {
    int input_y = get_input_y();
    int input_row_y = input_y - 12;

    /* Check server list clicks - any column selects whole row */
    if (y >= 58 && y < 58 + server_count * 20) {
        int row = (y - 58) / 20;
        if (row >= 0 && row < server_count) {
            selected_server = row;
            editing_server = row;
            /* Load server values into input fields */
            snprintf(input_port, sizeof(input_port), "%d", servers[row].port);
            strncpy(input_id, servers[row].id, sizeof(input_id) - 1);
            strncpy(input_user, servers[row].user, sizeof(input_user) - 1);
            memset(input_secret, 0, sizeof(input_secret));  /* Don't show old password */
            draw();
            return;
        }
    }

    /* Click outside server list and input row - deselect and clear for new */
    if (y < 58 || y > input_row_y + ROW_HEIGHT) {
        if (y < 230) {  /* Above buttons */
            selected_server = -1;
            editing_server = -1;
            memset(input_port, 0, sizeof(input_port));
            memset(input_id, 0, sizeof(input_id));
            memset(input_user, 0, sizeof(input_user));
            memset(input_secret, 0, sizeof(input_secret));
            draw();
            return;
        }
    }

    /* Input row clicks */
    if (y >= input_row_y && y <= input_row_y + ROW_HEIGHT) {
        /* Port field */
        if (x >= COL_PORT_X && x < COL_PORT_X + COL_PORT_W) {
            input_focus = 0;
            draw();
            return;
        }
        /* ID field */
        if (x >= COL_ID_X && x < COL_ID_X + COL_ID_W) {
            input_focus = 1;
            draw();
            return;
        }
        /* User field */
        if (x >= COL_USER_X && x < COL_USER_X + COL_USER_W) {
            input_focus = 2;
            draw();
            return;
        }
        /* Secret field - at AUTH column */
        if (x >= COL_AUTH_X && x < COL_AUTH_X + COL_AUTH_W) {
            input_focus = 3;
            draw();
            return;
        }
    }

    /* Apply button */
    if (in_rect(x, y, btn_apply.x, btn_apply.y, btn_apply.w, btn_apply.h)) {
        int port = atoi(input_port);
        if (port > 0 && port < 65536) {
            if (editing_server >= 0 && editing_server < server_count) {
                /* Editing existing server - send set commands */
                int srv_port = servers[editing_server].port;
                char cmd[64];
                char resp[64];

                /* Set ID if changed */
                if (strlen(input_id) > 0 && strcmp(input_id, servers[editing_server].id) != 0) {
                    snprintf(cmd, sizeof(cmd), "set id %s", input_id);
                    control_cmd(srv_port, cmd, resp, sizeof(resp));
                }

                /* Set user if changed */
                if (strcmp(input_user, servers[editing_server].user) != 0) {
                    snprintf(cmd, sizeof(cmd), "set user %s", input_user);
                    control_cmd(srv_port, cmd, resp, sizeof(resp));
                }

                /* Set password if entered */
                if (strlen(input_secret) > 0) {
                    snprintf(cmd, sizeof(cmd), "set pass %s", input_secret);
                    control_cmd(srv_port, cmd, resp, sizeof(resp));
                }

                memset(input_secret, 0, sizeof(input_secret));
                scan_servers();
            } else {
                /* New server - start it */
                start_daemon(port, input_id, input_secret);
                memset(input_secret, 0, sizeof(input_secret));
            }
            draw();
        }
        return;
    }

    /* Stop button */
    if (in_rect(x, y, btn_stop.x, btn_stop.y, btn_stop.w, btn_stop.h)) {
        if (selected_server >= 0) {
            stop_daemon(selected_server);
            editing_server = -1;
            memset(input_port, 0, sizeof(input_port));
            memset(input_id, 0, sizeof(input_id));
            memset(input_user, 0, sizeof(input_user));
            memset(input_secret, 0, sizeof(input_secret));
            draw();
        }
        return;
    }

    /* Close button */
    if (in_rect(x, y, btn_close.x, btn_close.y, btn_close.w, btn_close.h)) {
        running = 0;
    }
}

/* Handle key */
static void handle_key(XKeyEvent *ev) {
    char buf[8];
    KeySym keysym;
    int len = XLookupString(ev, buf, sizeof(buf), &keysym, NULL);

    if (keysym == XK_Escape) {
        running = 0;
        return;
    }

    if (keysym == XK_Tab) {
        input_focus = (input_focus + 1) % 4;
        draw();
        return;
    }

    if (keysym == XK_Return) {
        int port = atoi(input_port);
        if (port > 0 && port < 65536) {
            start_daemon(port, input_id, input_secret);
            memset(input_secret, 0, sizeof(input_secret));
            draw();
        }
        return;
    }

    if (keysym == XK_BackSpace) {
        char *field = NULL;
        if (input_focus == 0) field = input_port;
        else if (input_focus == 1) field = input_id;
        else if (input_focus == 2) field = input_user;
        else field = input_secret;

        int flen = strlen(field);
        if (flen > 0) {
            field[flen - 1] = '\0';
            draw();
        }
        return;
    }

    /* Character input */
    if (len > 0 && buf[0] >= 32 && buf[0] < 127) {
        if (input_focus == 0) {
            /* Port: only numbers, max 5 chars */
            if (buf[0] >= '0' && buf[0] <= '9') {
                int plen = strlen(input_port);
                if (plen < 5) {
                    input_port[plen] = buf[0];
                    input_port[plen + 1] = '\0';
                    draw();
                }
            }
        } else if (input_focus == 1) {
            /* ID: alphanumeric, max 12 chars */
            if ((buf[0] >= 'a' && buf[0] <= 'z') ||
                (buf[0] >= 'A' && buf[0] <= 'Z') ||
                (buf[0] >= '0' && buf[0] <= '9') ||
                buf[0] == '_' || buf[0] == '-') {
                int ilen = strlen(input_id);
                if (ilen < 12) {
                    input_id[ilen] = buf[0];
                    input_id[ilen + 1] = '\0';
                    draw();
                }
            }
        } else if (input_focus == 2) {
            /* User: alphanumeric, max 12 chars */
            if ((buf[0] >= 'a' && buf[0] <= 'z') ||
                (buf[0] >= 'A' && buf[0] <= 'Z') ||
                (buf[0] >= '0' && buf[0] <= '9') ||
                buf[0] == '_' || buf[0] == '-') {
                int ulen = strlen(input_user);
                if (ulen < 12) {
                    input_user[ulen] = buf[0];
                    input_user[ulen + 1] = '\0';
                    draw();
                }
            }
        } else {
            /* Secret: any printable, max 20 chars */
            int slen = strlen(input_secret);
            if (slen < 20) {
                input_secret[slen] = buf[0];
                input_secret[slen + 1] = '\0';
                draw();
            }
        }
    }
}

int main(void) {
    /* Initial scan */
    scan_servers();

    /* Open display */
    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "Cannot open display\n");
        return 1;
    }

    screen = DefaultScreen(display);
    visual = DefaultVisual(display, screen);
    Window root = RootWindow(display, screen);

    /* Center window */
    int screen_w = DisplayWidth(display, screen);
    int screen_h = DisplayHeight(display, screen);
    int win_x = (screen_w - WINDOW_WIDTH) / 2;
    int win_y = (screen_h - WINDOW_HEIGHT) / 2 - 50;

    /* Create window */
    window = XCreateSimpleWindow(
        display, root,
        win_x, win_y,
        WINDOW_WIDTH, WINDOW_HEIGHT,
        0,
        BlackPixel(display, screen),
        0x1e1e1e
    );

    XStoreName(display, window, "MCP Control");

    /* Fixed size */
    XSizeHints *hints = XAllocSizeHints();
    hints->flags = PMinSize | PMaxSize;
    hints->min_width = hints->max_width = WINDOW_WIDTH;
    hints->min_height = hints->max_height = WINDOW_HEIGHT;
    XSetWMNormalHints(display, window, hints);
    XFree(hints);

    /* Mark as dialog */
    Atom atom_type = XInternAtom(display, "_CORTEX_WINDOW_TYPE", False);
    long win_type = 1;
    XChangeProperty(display, window, atom_type, XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char*)&win_type, 1);

    XSelectInput(display, window, ExposureMask | KeyPressMask | ButtonPressMask);
    XMapWindow(display, window);

    XEvent ev;
    while (running) {
        XNextEvent(display, &ev);

        switch (ev.type) {
            case Expose:
                if (ev.xexpose.count == 0) draw();
                break;
            case KeyPress:
                handle_key(&ev.xkey);
                break;
            case ButtonPress:
                if (ev.xbutton.button == Button1) {
                    handle_click(ev.xbutton.x, ev.xbutton.y);
                }
                break;
        }
    }

    XDestroyWindow(display, window);
    XCloseDisplay(display);
    return 0;
}
