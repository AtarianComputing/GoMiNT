/*
 * GoMiNT - a taskbar for FreeMiNT in the spirit of Action GoMac.
 *
 *  +---------+---------------------------------------------+----------+
 *  |[#]Start | [=]QED  [=]TeraDesk  [=]Aniplayer            | 6:55 PM  |
 *  +---------+---------------------------------------------+----------+
 *
 *  - Start opens a Platinum-style cascading menu with a vertical
 *    "GoMiNT" banner.  Entries come from GOMINT.CNF and may be programs,
 *    documents, folders (browsed live as submenus), groups, the list of
 *    drives, recently launched items, or built-in actions such as
 *    Hide Others and Shut Down.
 *  - One button per running GEM application.  The app owning the top
 *    window is pressed in; hidden apps are dimmed.
 *      left click   bring to front (showing it if hidden);
 *                   on the front app: hide it
 *      right click  Bring to Front / Hide / Hide Others / Quit
 *  - A clock in a sunken tray at the right; click it for the date.
 *
 * Requires XaAES: appl_search, appl_control, WF_OWNER.
 * Documents and folders are opened through the AV protocol, so a
 * desktop such as TeraDesk, Thing or jinnee must be running for those.
 *
 * Copyright (C) 2026 AtarianComputing
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <gem.h>
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/time.h>
#include <signal.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <mint/cookie.h>
#include <mint/ssystem.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sockios.h>

#ifdef GOMAC_COPY
#include "gomac_copy.h"      /* "Start" bitmap and clock font */
#endif
#include "gomint_art.h"      /* own pixel art */

/* ---- constants that older gemlib headers may lack -------------------- */
#ifndef APP_SYSTEM
#define APP_SYSTEM      0x01
#define APP_APPLICATION 0x02
#define APP_ACCESSORY   0x04
#define APP_SHELL       0x08
#endif
#ifndef APP_FIRST
#define APP_FIRST 0
#define APP_NEXT  1
#endif
#ifndef APC_HIDE
#define APC_HIDE    10
#define APC_SHOW    11
#define APC_TOP     12
#define APC_HIDENOT 13
#define APC_INFO    14
#endif
#ifndef APCI_HIDDEN
#define APCI_HIDDEN 0x01
#endif
#ifndef WF_OWNER
#define WF_OWNER 20
#endif
#ifndef WF_BEVENT
#define WF_BEVENT 24
#endif
#ifndef AP_TERM
#define AP_TERM 50
#endif
#ifndef SHUT_COMPLETED
#define SHUT_COMPLETED 60
#endif
#ifndef WF_TOPMOST
#define WF_TOPMOST 232
#endif
#ifndef S_ONLY
#define S_ONLY 3
#endif

/* VDI pens (standard GEM palette indices) */
enum {
    C_WHITE = 0, C_BLACK, C_RED, C_GREEN, C_BLUE, C_CYAN, C_YELLOW, C_MAGENTA,
    C_LWHITE, C_LBLACK, C_LRED, C_LGREEN, C_LBLUE, C_LCYAN, C_LYELLOW, C_LMAGENTA
};

/* AV protocol */
#define AV_PROTOKOLL 0x4700
#define AV_XWIND     0x4720
#define AV_STARTPROG 0x4722

#define MAX_TASKS   32
#define MAX_RECENT  12
#define MAX_GROUPS  16
#define MAX_DEPTH   8
#define LABEL_LEN   40
#define NAME_LEN    9
#define CFG_NAME    "gomint.cnf"
#define CFG_OLD     "gomint.inf"                /* read if no gomint.cnf */
#define REC_NAME    "gomint.rec"
#define DOC_NAME    "gomint.doc"
#define MAX_DOCS    30
#define HIST_N      48          /* CPU history: seconds */

/* ---- menu model ------------------------------------------------------ */
enum { K_SEP, K_RUN, K_FILE, K_FOLDER, K_DRIVES, K_RECENT, K_GROUP,
       K_ACTION, K_INFO,
       K_DOCS, K_DOC,                   /* documents submenu, one document */
       K_STAT, K_METER, K_GRAPH };      /* live panels: text, bar, history */
enum { IC_NONE, IC_FOLDER, IC_APP, IC_DOC, IC_DRIVE, IC_RECENT, IC_SHUT, IC_GEAR,
       IC_INFO, IC_CHECK, IC_CROSS, IC_TASKMAN };
enum { A_NONE, A_HIDEOTHERS, A_SHOWALL, A_ABOUT, A_QUIT, A_SHUTDOWN,
       A_TFRONT, A_THIDE, A_THIDEOTHERS, A_TQUIT, A_CLEARDOCS,
       A_SETTINGS, A_AUTOHIDE, A_TKILL, A_TNOSHOW, A_TASKMAN };

typedef struct {
    char  label[LABEL_LEN];
    short kind, icon, action, disabled;
    char *path;         /* program, document, folder or group name */
    char *args;         /* arguments; for K_DOC the program that opened it */
} MITEM;

typedef struct {
    short  n, cap;
    MITEM *it;
} MLIST;

typedef struct {
    char  name[LABEL_LEN];
    MLIST list;
} GROUP;

typedef struct {
    short id, type, hidden;
    short icon;                         /* art index for the task button */
    char  name[NAME_LEN];               /* AES name (appl_find, Do not show) */
    char  label[LABEL_LEN];             /* shown: the menu_register name */
} TASK;

/* ---- state ----------------------------------------------------------- */
static short ap_id, vh, win = -1;
static short wchar, hchar, wbox, hbox;
static short scr_w, scr_h, planes;
static short bx, by, bw, bh;            /* bar rectangle */
static short hide_hold;                  /* auto-hide at start: shown 2 s whatever */
static short bar_hidden, hide_ticks;     /* auto-hide: down to a strip; ticks until it goes */
static short can_rotate;                /* VDI can draw 90 degree text */

static TASK  tasks[MAX_TASKS];
static short ntasks;
static short active_id = -1;
static short dd_flash = -1;              /* task button pressed by a drop */

static MLIST start_list;
static GROUP groups[MAX_GROUPS];
static short ngroups;
static MLIST recent;                    /* programs */
static char  rec_file[256];
static MLIST docs;                      /* documents, newest first */
static char  doc_file[256];
static short opt_ndocs = 15;

static int   opt_top = 0, opt_acc = 0, opt_24h = 0, opt_ontop = 1, opt_autohide = 0;
static long  opt_hidedelay = 500;        /* ms the bar stays after the mouse leaves */
#define HIDE_TICKS ((short)((opt_hidedelay + 124) / 125))   /* 125 ms ticks */
static char  opt_label[16] = "Go!";       /* Start button text */
static char  opt_leaf[16] = "mint";     /* Start button leaf: mint or sage */
static char  opt_font[128] = "JIBO09.FNT";        /* normal text: Jinnee Bold 9 */
static char  opt_font_small[128] = "JINN08.FNT";  /* small text: Jinnee 8 */
static char  cfg_path[256];                       /* gomint.cnf itself */
static char  self_path[256];                      /* GOMINT.APP, as run lines name it */
static char  cfg_dir[256];                        /* folder gomint.cnf came from */

/* appicon = program | icon: which icon a running program's task button
 * gets.  program is a file name (QED.APP), a name without extension (QED)
 * or a full path. */
#define MAX_APPICONS 64
static struct { char prog[64]; char icon[16]; } appicons[MAX_APPICONS];
static short nappicons;
static short icon_find(const char *name);
static short uicon_find(const char *name);
static char  quick_icon[16][16];          /* quick launch icon names */
static char  opt_appicons[4][128];        /* appicons = resource files */
static short nappiconfiles;
static const char *const builtin_appicons[][2] = {  /* used when nothing else matches */
    { "TOSWIN2.APP", "terminal" }, { "QED.APP", "editor" },
};
static char  opt_banner[24] = "GoMiNT";
static char  opt_noshow[256];             /* programs without a task button: A;B */
#define GOMINT_VERSION "0.9.2"
static char  opt_manage[80];              /* config pages GoMiNT may edit */

static short start_down, shutdown_mode = -1;
static char  clock_txt[12];

static short av_id = -1;
static char *av_buf;                    /* global memory for AV strings */

static GRECT r_start, r_tray, r_task[MAX_TASKS];
static GRECT win_outer;

/* ======================================================================
 * helpers
 * ==================================================================== */
static int in_rect(short x, short y, const GRECT *r)
{
    return x >= r->g_x && y >= r->g_y &&
           x < r->g_x + r->g_w && y < r->g_y + r->g_h;
}

static int clip_rect(const GRECT *a, GRECT *b)
{
    short x1 = a->g_x > b->g_x ? a->g_x : b->g_x;
    short y1 = a->g_y > b->g_y ? a->g_y : b->g_y;
    short x2 = (a->g_x + a->g_w < b->g_x + b->g_w) ? a->g_x + a->g_w : b->g_x + b->g_w;
    short y2 = (a->g_y + a->g_h < b->g_y + b->g_h) ? a->g_y + a->g_h : b->g_y + b->g_h;
    b->g_x = x1; b->g_y = y1; b->g_w = x2 - x1; b->g_h = y2 - y1;
    return x2 > x1 && y2 > y1;
}

static char *xstrdup(const char *s)
{
    char *p;
    if (!s) return NULL;
    if ((p = malloc(strlen(s) + 1)) != NULL) strcpy(p, s);
    return p;
}

static char *trim(char *s)
{
    char *e;
    while (*s && isspace((unsigned char)*s)) s++;
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

static const char *base_name(const char *p)
{
    const char *a = strrchr(p, '\\'), *b = strrchr(p, '/');
    if (b > a) a = b;
    return a ? a + 1 : p;
}

static int is_exec(const char *name)
{
    static const char *ext[] = { ".PRG", ".APP", ".GTP", ".TOS", ".TTP", ".ACC", ".ACX", NULL };
    const char *dot = strrchr(name, '.');
    int i;
    if (!dot) return 0;
    for (i = 0; ext[i]; i++)
        if (!strcasecmp(dot, ext[i])) return 1;
    return 0;
}

static int ends_with_sep(const char *p)
{
    size_t l = strlen(p);
    return l && (p[l - 1] == '\\' || p[l - 1] == '/');
}

/* ---- MLIST ----------------------------------------------------------- */
static MITEM *ml_add(MLIST *m, const char *label, short kind, short icon)
{
    MITEM *it;
    if (m->n == m->cap) {
        short nc = m->cap ? m->cap * 2 : 16;
        MITEM *ni = realloc(m->it, nc * sizeof(MITEM));
        if (!ni) return NULL;
        m->it = ni; m->cap = nc;
    }
    it = &m->it[m->n++];
    memset(it, 0, sizeof *it);
    strncpy(it->label, label, LABEL_LEN - 1);
    it->kind = kind;
    it->icon = icon;
    return it;
}

static void ml_free(MLIST *m)
{
    short i;
    for (i = 0; i < m->n; i++) { free(m->it[i].path); free(m->it[i].args); }
    free(m->it);
    m->it = NULL; m->n = m->cap = 0;
}

static void ml_sep(MLIST *m) { ml_add(m, "", K_SEP, IC_NONE); }

static void ml_action(MLIST *m, const char *label, short action, short icon)
{
    MITEM *it = ml_add(m, label, K_ACTION, icon);
    if (it) it->action = action;
}

static void ml_info(MLIST *m, const char *label)
{
    MITEM *it = ml_add(m, label, K_INFO, IC_NONE);
    if (it) it->disabled = 1;
}

/* panel rows: K_STAT text, K_METER text + bar (value 0..100, -1 none),
 * K_GRAPH history; none of them can be chosen */
static void ml_row(MLIST *m, short kind, short value, const char *fmt, ...)
{
    char buf[LABEL_LEN];
    va_list ap;
    MITEM *it;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    it = ml_add(m, buf, kind, IC_NONE);
    if (it) { it->disabled = 1; it->action = value; }
}

static MLIST *find_group(const char *name, int create)
{
    short i;
    for (i = 0; i < ngroups; i++)
        if (!strcasecmp(groups[i].name, name)) return &groups[i].list;
    if (!create || ngroups == MAX_GROUPS) return NULL;
    strncpy(groups[ngroups].name, name, LABEL_LEN - 1);
    return &groups[ngroups++].list;
}

/* ======================================================================
 * configuration
 * ==================================================================== */
/* a file named in any case: on a case-sensitive filesystem (ext2, the
 * RAM disk u:\ram) the zip's GOMINT.CNF isn't found as gomint.cnf.  When
 * path doesn't exist, look in its folder for the name in another case and
 * put the real name into path.  Returns 1 if the file exists. */
static int ci_resolve(char *path, size_t len)
{
    struct stat sb;
    char dir[256];
    const char *base = base_name(path);
    size_t dl = (size_t)(base - path);
    DIR *dp;
    struct dirent *de;
    int found = 0;

    if (stat(path, &sb) == 0) return 1;
    if (!*base || dl >= sizeof dir) return 0;
    memcpy(dir, path, dl);
    dir[dl] = 0;
    if ((dp = opendir(dl ? dir : ".")) == NULL) return 0;
    while ((de = readdir(dp)) != NULL)
        if (!strcasecmp(de->d_name, base) && dl + strlen(de->d_name) < len) {
            strcpy(path + dl, de->d_name);
            found = 1;
            break;
        }
    closedir(dp);
    return found;
}

static char self_dir[256];                   /* folder GOMINT.APP was started from */

static FILE *open_cfg(char *dir, size_t dlen)
{
    /* "@" is the folder GOMINT.APP was started from */
    static const char *tries[] = { ".", "@", "$HOME/.", "$HOME/", "u:/etc/", NULL };
    char buf[256], self[256], tail[128];
    const char *home = getenv("HOME");
    static const char *names[] = { CFG_NAME, CFG_OLD };
    FILE *f;
    int i, k;

    self[0] = 0;
    if (shel_read(self, tail) && self[0] && (self[1] == ':' || self[0] == '/' || self[0] == '\\'))
        *(char *)base_name(self) = 0;
    else
        self[0] = 0;
    strcpy(self_dir, self);

    for (i = 0; tries[i]; i++) for (k = 0; k < 2; k++) {
        const char *nm = names[k];
        if (!strncmp(tries[i], "$HOME", 5)) {
            if (!home) continue;
            snprintf(buf, sizeof buf, "%s%s%s", home, tries[i] + 5, nm);
        } else if (!strcmp(tries[i], "@")) {
            if (!self[0]) continue;
            snprintf(buf, sizeof buf, "%s%s", self, nm);
        } else if (!strcmp(tries[i], "."))
            snprintf(buf, sizeof buf, "%s", nm);
        else
            snprintf(buf, sizeof buf, "%s%s", tries[i], nm);
        if (ci_resolve(buf, sizeof buf) && (f = fopen(buf, "r")) != NULL) {
            strncpy(cfg_path, buf, sizeof cfg_path - 1);
            strncpy(dir, buf, dlen - 1);
            dir[dlen - 1] = 0;
            *(char *)base_name(dir) = 0;    /* keep the folder part */
            return f;
        }
    }
    return NULL;
}

/*
 * item = Label | target | arguments
 *   target  C:\APP\FOO.PRG   run a program (with optional arguments)
 *           C:\DOCS\X.TXT    open a document through the desktop (AV)
 *           C:\GAMES\        browse a folder as a submenu
 *           @Name            submenu built from the [Name] section
 *           #drives #documents #apps (#recent = #apps)
 *           #hideothers #showall #settings #about #quit #shutdown
 *   item = -                 separator
 */
static void add_cfg_item(MLIST *m, char *val)
{
    static const struct { const char *kw; short kind, action, icon; } special[] = {
        { "#drives",     K_DRIVES, A_NONE,       IC_DRIVE  },
        { "#documents",  K_DOCS,   A_NONE,       IC_DOC    },
        { "#apps",       K_RECENT, A_NONE,       IC_RECENT },
        { "#recent",     K_RECENT, A_NONE,       IC_RECENT },
        { "#hideothers", K_ACTION, A_HIDEOTHERS, IC_NONE   },
        { "#showall",    K_ACTION, A_SHOWALL,    IC_NONE   },
        { "#settings",   K_ACTION, A_SETTINGS,   IC_GEAR   },
        { "#about",      K_ACTION, A_ABOUT,      IC_INFO   },
    { "#taskman",    K_ACTION, A_TASKMAN,    IC_TASKMAN },
        { "#quit",       K_ACTION, A_QUIT,       IC_NONE   },
        { "#shutdown",   K_ACTION, A_SHUTDOWN,   IC_SHUT   },
        { NULL, 0, 0, 0 }
    };
    char *label = val, *target = NULL, *args = NULL, *p;
    MITEM *it;
    int i;

    if (!strcmp(trim(val), "-")) { ml_sep(m); return; }
    if ((p = strchr(label, '|')) != NULL) {
        *p = 0; target = p + 1;
        if ((p = strchr(target, '|')) != NULL) { *p = 0; args = trim(p + 1); }
        target = trim(target);
    }
    label = trim(label);
    if (!*label || !target || !*target) return;

    if (*target == '#') {
        for (i = 0; special[i].kw; i++)
            if (!strcasecmp(target, special[i].kw)) {
                it = ml_add(m, label, special[i].kind, special[i].icon);
                if (it) it->action = special[i].action;
                return;
            }
        return;
    }
    if (*target == '@') {
        find_group(target + 1, 1);          /* make sure it exists */
        it = ml_add(m, label, K_GROUP, IC_FOLDER);
    } else if (ends_with_sep(target))
        it = ml_add(m, label, K_FOLDER, IC_FOLDER);
    else if (is_exec(target))
        it = ml_add(m, label, K_RUN, IC_APP);
    else
        it = ml_add(m, label, K_FILE, IC_DOC);
    if (!it) return;
    it->path = xstrdup(*target == '@' ? target + 1 : target);
    if (args && *args) it->args = xstrdup(args);
}

static MLIST quick;                          /* quick launch; icon = art index */
static short art_find(const char *name);

/* quick = icon | Label | target | arguments   (target as for item =) */
static void add_quick(char *val)
{
    char *bar = strchr(val, '|');
    short art;
    if (!bar) return;
    *bar = 0;
    art = art_find(trim(val));
    add_cfg_item(&quick, bar + 1);
    if (quick.n) {                           /* resolved again after the RSCs */
        quick.it[quick.n - 1].icon = art >= 0 ? art : art_find("app");
        if (quick.n <= 16) strncpy(quick_icon[quick.n - 1], trim(val), 15);
    }
}

static void default_start_menu(void)
{
    MITEM *it;
    it = ml_add(&start_list, "Drives", K_DRIVES, IC_DRIVE);
    it = ml_add(&start_list, "Documents", K_DOCS, IC_DOC);
    it = ml_add(&start_list, "Recent Apps", K_RECENT, IC_RECENT);
    (void)it;
    ml_sep(&start_list);
    ml_action(&start_list, "Hide Others", A_HIDEOTHERS, IC_NONE);
    ml_action(&start_list, "Show All", A_SHOWALL, IC_NONE);
    ml_action(&start_list, "About GoMiNT...", A_ABOUT, IC_INFO);
    ml_action(&start_list, "Quit GoMiNT", A_QUIT, IC_NONE);
    ml_sep(&start_list);
    ml_action(&start_list, "GoMiNT Settings...", A_SETTINGS, IC_GEAR);
    ml_action(&start_list, "Shut Down...", A_SHUTDOWN, IC_SHUT);
}

static void add_appicon(char *val)
{
    char *bar = strchr(val, '|');
    if (!bar || nappicons >= MAX_APPICONS) return;
    *bar = 0;
    strncpy(appicons[nappicons].prog, trim(val), sizeof appicons[0].prog - 1);
    strncpy(appicons[nappicons].icon, trim(bar + 1), sizeof appicons[0].icon - 1);
    nappicons++;
}

static void load_config(void)
{
    char line[512], dir[256];
    MLIST *cur = &start_list;
    FILE *f = open_cfg(dir, sizeof dir);

    if (f) {
        strncpy(cfg_dir, dir, sizeof cfg_dir - 1);
        while (fgets(line, sizeof line, f)) {
            char *key = trim(line), *val, *eq;

            if (!*key || *key == '#' || *key == ';') continue;
            if (*key == '[') {
                char *e = strchr(key, ']');
                if (e) *e = 0;
                key = trim(key + 1);
                cur = !strcasecmp(key, "Start") ? &start_list : find_group(key, 1);
                if (!cur) cur = &start_list;
                continue;
            }
            if ((eq = strchr(key, '=')) == NULL) continue;
            *eq = 0;
            key = trim(key);
            val = trim(eq + 1);
            if (strcasecmp(key, "item") && strcasecmp(key, "quick")) { /* inline comments */
                char *h = strchr(val, '#');
                if (h) { *h = 0; val = trim(val); }
            }

            if (!strcasecmp(key, "position"))      opt_top = !strcasecmp(val, "top");
            else if (!strcasecmp(key, "accessories")) opt_acc = atoi(val) != 0;
            else if (!strcasecmp(key, "clock"))    opt_24h = atoi(val) == 24;
            else if (!strcasecmp(key, "label"))    strncpy(opt_label, val, sizeof opt_label - 1);
            else if (!strcasecmp(key, "leaf"))     strncpy(opt_leaf, val, sizeof opt_leaf - 1);
            else if (!strcasecmp(key, "font"))     strncpy(opt_font, val, sizeof opt_font - 1);
            else if (!strcasecmp(key, "appicon"))  add_appicon(val);
            else if (!strcasecmp(key, "appicons")) {
                if (nappiconfiles < 4) strncpy(opt_appicons[nappiconfiles++], val, 127);
            }
            else if (!strcasecmp(key, "font_small")) strncpy(opt_font_small, val, sizeof opt_font_small - 1);
            else if (!strcasecmp(key, "banner"))   strncpy(opt_banner, val, sizeof opt_banner - 1);
            else if (!strcasecmp(key, "ontop"))    opt_ontop = atoi(val) != 0;
            else if (!strcasecmp(key, "autohide")) opt_autohide = atoi(val) != 0;
            else if (!strcasecmp(key, "hidedelay")) {   /* seconds: 2, 0.5, 0.25 */
                long ms = atol(val) * 1000, f = 100;
                const char *d = strchr(val, '.');
                if (d) for (d++; isdigit((unsigned char)*d) && f; d++, f /= 10) ms += (*d - '0') * f;
                opt_hidedelay = ms < 125 ? 125 : ms > 30000 ? 30000 : ms;
            }
            else if (!strcasecmp(key, "manage")) {   /* "MiNT; XaAES" */
                char *c;
                snprintf(opt_manage, sizeof opt_manage, "%s", val);
                for (c = opt_manage; *c; c++) if (*c == ',') *c = ';';
            }
            else if (!strcasecmp(key, "noshow")) {   /* "THING; XAAESNAP" */
                char *c;
                snprintf(opt_noshow, sizeof opt_noshow, "%s", val);
                for (c = opt_noshow; *c; c++) if (*c == ',') *c = ';';
            }
            else if (!strcasecmp(key, "documents")) {
                opt_ndocs = (short)atoi(val);
                if (opt_ndocs < 1) opt_ndocs = 1;
                if (opt_ndocs > MAX_DOCS) opt_ndocs = MAX_DOCS;
            }
            else if (!strcasecmp(key, "item"))     add_cfg_item(cur, val);
            else if (!strcasecmp(key, "quick"))    add_quick(val);
        }
        fclose(f);
    } else if (self_dir[0]) {
        /* no gomint.cnf anywhere: GoMiNT's own folder, where the first
         * save (Do not show, settings) creates one */
        strncpy(dir, self_dir, sizeof dir - 1);
        dir[sizeof dir - 1] = 0;
        strncpy(cfg_dir, self_dir, sizeof cfg_dir - 1);
        snprintf(cfg_path, sizeof cfg_path, "%s%s", self_dir, CFG_NAME);
    } else
        dir[0] = 0;

    if (!start_list.n) default_start_menu();
    snprintf(rec_file, sizeof rec_file, "%s%s", dir, REC_NAME);
    snprintf(doc_file, sizeof doc_file, "%s%s", dir, DOC_NAME);
    ci_resolve(rec_file, sizeof rec_file);   /* GOMINT.REC from a FAT drive */
    ci_resolve(doc_file, sizeof doc_file);
}

/* ---- recent items ------------------------------------------------------
 * Two lists, newest first: programs (gomint.rec, "path|args") and
 * documents (gomint.doc, "document|program that opened it").  Documents
 * come from GoMiNT itself, from the command lines of programs the desktop
 * starts (scan_tasks), and from DHST messages sent by the programs. */
static void save_recent(void)
{
    FILE *f = fopen(rec_file, "w");
    short i;
    if (f) {
        for (i = 0; i < recent.n; i++)
            fprintf(f, "%s|%s\n", recent.it[i].path, recent.it[i].args ? recent.it[i].args : "");
        fclose(f);
    }
    if ((f = fopen(doc_file, "w")) != NULL) {
        for (i = 0; i < docs.n; i++)
            fprintf(f, "%s|%s\n", docs.it[i].path, docs.it[i].args ? docs.it[i].args : "");
        fclose(f);
    }
}

/* put a copy of src at the top of list m, dropping an older copy of the
 * same path (keep_old: keeping its args if src has none) and the oldest
 * if full */
static void list_push(MLIST *m, short max, const MITEM *src, int keep_old)
{
    MITEM keep;
    char *old_args = NULL;
    char *path = xstrdup(src->path), *args = src->args && *src->args ? xstrdup(src->args) : NULL;
    short i;

    if (!path) { free(args); return; }     /* (src may point into m) */
    for (i = 0; i < m->n; i++)
        if (!strcasecmp(m->it[i].path, path)) {
            free(m->it[i].path);
            old_args = m->it[i].args;
            memmove(&m->it[i], &m->it[i + 1], (m->n - i - 1) * sizeof(MITEM));
            m->n--;
            break;
        }
    while (m->n >= max) {
        m->n--;
        free(m->it[m->n].path); free(m->it[m->n].args);
    }
    memset(&keep, 0, sizeof keep);
    strncpy(keep.label, base_name(path), LABEL_LEN - 1);
    keep.kind = src->kind;
    keep.icon = src->icon;
    keep.path = path;
    if (args || !keep_old) { keep.args = args; free(old_args); }
    else keep.args = old_args;
    if (!ml_add(m, "", 0, 0)) { free(keep.path); free(keep.args); return; }
    memmove(&m->it[1], &m->it[0], (m->n - 1) * sizeof(MITEM));
    m->it[0] = keep;
}

/* doc was opened, by program app if known (NULL: through the desktop) */
static void add_doc(const char *doc, const char *app)
{
    MITEM t;
    if (!doc || !*doc) return;
    memset(&t, 0, sizeof t);
    t.kind = K_DOC; t.icon = IC_DOC;
    t.path = (char *)doc; t.args = (char *)app;
    list_push(&docs, opt_ndocs, &t, 1);     /* keep a known program */
    save_recent();
}

static int doc_arg(const char *a);

static void add_recent(const MITEM *src)
{
    MITEM t;
    if (!src->path) return;
    if (!is_exec(src->path)) { add_doc(src->path, NULL); return; }
    t = *src;
    t.kind = K_RUN; t.icon = IC_APP;
    if (doc_arg(t.args)) t.args = NULL;     /* that's in Documents */
    list_push(&recent, MAX_RECENT, &t, 0);
    save_recent();
}

static void load_list(const char *file, int want_docs)
{
    FILE *f = fopen(file, "r");
    char line[600];
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *path = trim(line), *args = strchr(path, '|');
        int doc;
        MLIST *m;
        MITEM *it;
        if (args) *args++ = 0;
        if (!*path) continue;
        doc = want_docs || !is_exec(path);   /* old gomint.rec held both */
        m = doc ? &docs : &recent;
        if (m->n >= (doc ? opt_ndocs : MAX_RECENT)) continue;
        it = ml_add(m, base_name(path), doc ? K_DOC : K_RUN, doc ? IC_DOC : IC_APP);
        if (!it) break;
        it->path = xstrdup(path);
        if (args && *args) it->args = xstrdup(args);
    }
    fclose(f);
}

static void load_recent(void)
{
    load_list(doc_file, 1);
    load_list(rec_file, 0);
}

static void clear_docs(void)
{
    ml_free(&docs);
    save_recent();
}

/* ---- documents on command lines -----------------------------------------
 * A path as the kernel or a shell writes it, in TOS form, case kept:
 * "/c/data/x.txt" and "u:\c\data\x.txt" become "c:\data\x.txt". */
static void tos_path(const char *src, char *dst, size_t n)
{
    size_t i = 0;
    if (*src == '/' && n > 3) { dst[i++] = 'u'; dst[i++] = ':'; }
    for (; i + 1 < n && *src; src++) dst[i++] = *src == '/' ? '\\' : *src;
    dst[i] = 0;
    if ((dst[0] == 'u' || dst[0] == 'U') && dst[1] == ':' && dst[2] == '\\' &&
        isalpha((unsigned char)dst[3]) && dst[4] == '\\') {
        dst[0] = dst[3];
        memmove(dst + 2, dst + 4, strlen(dst + 4) + 1);
    }
}

/* is a (TOS form) an existing document: absolute, a file, not a program? */
static int doc_arg(const char *a)
{
    long at;
    if (!a || !isalpha((unsigned char)a[0]) || a[1] != ':' || a[2] != '\\') return 0;
    if (is_exec(a) || ends_with_sep(a)) return 0;
    if (toupper((unsigned char)a[0]) <= 'B') return 0;   /* don't wake the floppy */
    at = Fattrib(a, 0, 0);
    return at >= 0 && !(at & 0x10);         /* not a folder */
}

/* same program name, ignoring folder, case and extension */
static int same_prog(const char *a, const char *b)
{
    const char *x = base_name(a), *y = base_name(b);
    while (*x && *x != '.' && *y && *y != '.' &&
           toupper((unsigned char)*x) == toupper((unsigned char)*y)) x++, y++;
    return (!*x || *x == '.') && (!*y || *y == '.');
}

static long read_kern(const char *name, char *buf, long size);

/* a program just appeared: note the documents on its command line (how a
 * desktop opens a document: it starts the program with the path) */
static void task_docs(short id)
{
    char raw[256], app[256], cmd[1024], sub[24], doc[256], *p, *end;
    long n;

    snprintf(sub, sizeof sub, "%d\\fname", id);
    if (read_kern(sub, raw, sizeof raw) <= 0) return;
    tos_path(trim(raw), app, sizeof app);
    snprintf(sub, sizeof sub, "%d\\cmdline", id);
    if ((n = read_kern(sub, cmd, sizeof cmd)) <= 0) return;
    end = cmd + n;
    /* without a command line of its own the kernel shows the parent's */
    if (!same_prog(cmd, app)) return;
    for (p = cmd + strlen(cmd) + 1; p < end; p += strlen(p) + 1) {
        tos_path(p, doc, sizeof doc);
        if (doc_arg(doc)) add_doc(doc, app);
    }
}

/* ---- DHST: the Document History protocol ----------------------------------
 * Programs that support it (QED, CAB, Papyrus, Texel, ST-Guide, HypView...)
 * look up the 'DHST' cookie, which holds the AES id of a server, and send
 * it DHST_ADD with a DHSTINFO each time they open a document.  The server
 * copies the strings and answers DHST_ACK; the sender then frees the
 * memory.  Setting a cookie needs root, as Shutdown() does. */
#define DHST_ADD 0xdadd
#define DHST_ACK 0xdade
#ifndef C_DHST
#define C_DHST   0x44485354L
#endif

typedef struct { char *appname, *apppath, *docname, *docpath; } DHSTINFO;

/* ---- other programs' memory ---------------------------------------------
 * AV and DHST messages carry pointers into the sender's memory.  If the
 * sender didn't make that memory global, reading it is a memory violation
 * and MiNT would kill us, so ask first (Maccess, in MiNT since 1.16). */
static int can_read(const void *p, long size)
{
    long e;
    if (!p) return 0;
    e = Maccess(p, size, 1);
    return e == 0 || e == -32;              /* ENOSYS: no such call, no protection */
}

/* copy a string from another program; -1: may not read it, 0: too long, 1: ok */
static int get_foreign(const char *src, char *dst, size_t n)
{
    size_t i, ok = 0;                        /* src[0..ok-1] may be read */
    for (i = 0; i < n; i++) {
        if (i >= ok) {
            if (can_read(src + i, 64)) ok = i + 64;
            else if (can_read(src + i, 1)) ok = i + 1;   /* near the end of its block */
            else { dst[0] = 0; return -1; }
        }
        if (!(dst[i] = src[i])) return 1;
    }
    dst[0] = 0;
    return 0;
}

/* memory other programs may read, for what we send them */
static char *shared_alloc(long size)
{
    long p = Mxalloc(size, 0x22);            /* global, any RAM */
    if (p == -32) p = (long)Malloc(size);    /* no Mxalloc: nothing is protected */
    return p > 0 ? (char *)p : NULL;
}

static int dhst_mine;

static int app_alive(short id)
{
    short type, i, mode = APP_FIRST;
    char  name[NAME_LEN + 8];
    while (appl_search(mode, name, &type, &i)) {
        mode = APP_NEXT;
        if (i == id) return 1;
    }
    return 0;
}

static void dhst_init(void)
{
    long v;
    if (Getcookie(C_DHST, &v) == C_FOUND && (short)v != ap_id && app_alive((short)v))
        return;                              /* another server is running */
    dhst_mine = Ssystem(S_SETCOOKIE, C_DHST, (long)ap_id) == 0;
}

static void dhst_exit(void)
{
    long v;
    if (dhst_mine && Getcookie(C_DHST, &v) == C_FOUND && (short)v == ap_id)
        Ssystem(S_DELCOOKIE, C_DHST, 0L);
    dhst_mine = 0;
}

static void dhst_add(const short *msg)
{
    const DHSTINFO *d = (const DHSTINFO *)(((unsigned long)(unsigned short)msg[3] << 16) |
                               (unsigned short)msg[4]);
    char doc[256], app[256], raw[256];
    short ack[8];
    int ok = 0;

    if (can_read(d, sizeof *d) && get_foreign(d->docpath, raw, sizeof raw) == 1 && *raw) {
        tos_path(raw, doc, sizeof doc);
        if (get_foreign(d->apppath, raw, sizeof raw) == 1) tos_path(raw, app, sizeof app);
        else app[0] = 0;
        add_doc(doc, *app ? app : NULL);
        ok = 1;
    }
    memset(ack, 0, sizeof ack);
    ack[0] = DHST_ACK; ack[1] = ap_id;
    ack[3] = msg[3]; ack[4] = msg[4];
    ack[7] = ok;
    appl_write(msg[1], 16, ack);
}

/* ======================================================================
 * tasks
 * ==================================================================== */
static short top_owner(void)
{
    short h, owner, d;
    if (!wind_get(0, WF_TOP, &h, &owner, &d, &d) || h <= 0) return -1;
    if (wind_get(h, WF_OWNER, &owner, &d, &d, &d)) return owner;
    return -1;
}

/* ---- task icons --------------------------------------------------------
 * Under XaAES an application's AES id is its MiNT pid, and the kernel shows
 * each process's program file in u:\kern\<pid>\fname. */
static long read_kern(const char *name, char *buf, long size);

static void norm_path(const char *src, char *dst, size_t n)
{
    size_t i;
    for (i = 0; i + 1 < n && src[i]; i++)
        dst[i] = src[i] == '/' ? '\\' : (char)tolower((unsigned char)src[i]);
    dst[i] = 0;
    /* u:\c\x -> c:\x */
    if (dst[0] == 'u' && dst[1] == ':' && dst[2] == '\\' && dst[3] && dst[4] == '\\') {
        dst[0] = dst[3];
        memmove(dst + 2, dst + 4, strlen(dst + 4) + 1);
    }
}

/* does pattern (file name, name without extension or full path) match? */
static int prog_match(const char *pat, const char *path, const char *aes_name)
{
    char p[256];
    const char *b = base_name(path), *dot = strrchr(b, '.');
    norm_path(pat, p, sizeof p);
    if (strchr(p, '\\')) return !strcmp(p, path);
    if (!strcmp(p, b)) return 1;
    if (dot && (size_t)(dot - b) == strlen(p) && !strncmp(p, b, dot - b)) return 1;
    return !strcasecmp(pat, aes_name);
}

static short task_icon(short id, short type, const char *aes_name)
{
    char raw[256], path[256], q[256], sub[16];
    short i, a;

    snprintf(sub, sizeof sub, "%d\\fname", id);
    if (read_kern(sub, raw, sizeof raw) <= 0) raw[0] = 0;
    norm_path(trim(raw), path, sizeof path);

    for (i = 0; i < nappicons; i++)          /* 1. appicon = in gomint.cnf */
        if (prog_match(appicons[i].prog, path, aes_name) &&
            (a = icon_find(appicons[i].icon)) >= 0) return a;
    if (*path)                               /* 2. a quick launch item for it */
        for (i = 0; i < quick.n; i++) {
            if (!quick.it[i].path) continue;     /* #about and other actions */
            norm_path(quick.it[i].path, q, sizeof q);
            if (!strcmp(q, path) || !strcmp(base_name(q), base_name(path)))
                return quick.it[i].icon;
        }
    /* 3. an icon in the resource files named after the program */
    if ((a = uicon_find(aes_name)) >= 0) return a;
    if (*path) {
        char stem[16], *dot;
        strncpy(stem, base_name(path), 15); stem[15] = 0;
        if ((dot = strrchr(stem, '.')) != NULL) *dot = 0;
        if ((a = uicon_find(stem)) >= 0) return a;
    }
    for (i = 0; i < (short)(sizeof builtin_appicons / sizeof *builtin_appicons); i++)
        if (prog_match(builtin_appicons[i][0], path, aes_name) &&
            (a = icon_find(builtin_appicons[i][1])) >= 0) return a;
    /* 4. the generic icon: *.ACC / *.APP from the resource files, or ours */
    if ((type & APP_ACCESSORY) && (a = uicon_find("*.ACC")) >= 0) return a;
    return icon_find("app");
}

static int scanned_once;
static int cp_inlist(const char *list, const char *word);

/* the name a program registered with menu_register ("TosWin2" rather than
 * TOSWIN2): XaAES's appl_search with a negative pid.  Other AESes don't
 * know that call, so the reply only counts if it names the same process;
 * otherwise, or for a program that never registered one, the AES name. */
static void task_label(short id, const char *name, char *label)
{
    char buf[80];
    short type = 0, rid = -1;
    const char *s = buf;
    memset(buf, 0, sizeof buf);
    if (id > 0 && appl_search(-id, buf, &type, &rid) && rid == id) {
        buf[sizeof buf - 1] = 0;
        while (*s == ' ') s++;
    } else
        s = "";
    if (!*s) s = name;
    strncpy(label, s, LABEL_LEN - 1);
    label[LABEL_LEN - 1] = 0;
    {   /* trailing blanks */
        size_t l = strlen(label);
        while (l && label[l - 1] == ' ') label[--l] = 0;
    }
}

static int scan_tasks(void)
{
    TASK  nt[MAX_TASKS];
    short n = 0, type, id, mode = APP_FIRST, owner;
    char  name[NAME_LEN + 8];
    int   changed = 0;

    while (n < MAX_TASKS && appl_search(mode, name, &type, &id)) {
        short flags = 0;
        mode = APP_NEXT;
        if (id == ap_id || (type & APP_SYSTEM)) continue;
        if ((type & APP_ACCESSORY) && !opt_acc) continue;
        name[NAME_LEN - 1] = 0;
        memset(&nt[n], 0, sizeof(TASK));
        strcpy(nt[n].name, trim(name));
        if (!nt[n].name[0]) continue;
        if (!strcasecmp(nt[n].name, "XASYS") || !strcasecmp(nt[n].name, "XAAES"))
            continue;                       /* the AES itself */
        if (*opt_noshow && cp_inlist(opt_noshow, nt[n].name))
            continue;                       /* "Do not show" */
        nt[n].id = id;
        nt[n].type = type;
        {   /* the icon: kept from the last scan, worked out for new tasks */
            short k;
            nt[n].icon = -1;
            for (k = 0; k < ntasks; k++)
                if (tasks[k].id == id && !strcmp(tasks[k].name, nt[n].name)) {
                    nt[n].icon = tasks[k].icon;
                    strcpy(nt[n].label, tasks[k].label);
                    /* no nice name yet: menu_register may come later */
                    if (!strcmp(nt[n].label, nt[n].name))
                        task_label(id, nt[n].name, nt[n].label);
                    break;
                }
            if (nt[n].icon < 0) {            /* new since the last scan */
                task_label(id, nt[n].name, nt[n].label);
                nt[n].icon = task_icon(id, type, nt[n].name);
                if (scanned_once) task_docs(id);
            }
        }
        if (appl_control(id, APC_INFO, &flags) && (flags & APCI_HIDDEN))
            nt[n].hidden = 1;
        n++;
    }

    owner = top_owner();
    if (owner >= 0 && owner != ap_id && owner != active_id) {
        active_id = owner;
        changed = 1;
    }
    if (n != ntasks || memcmp(nt, tasks, n * sizeof(TASK)) != 0) changed = 1;
    memcpy(tasks, nt, n * sizeof(TASK));
    ntasks = n;
    scanned_once = 1;                       /* tasks found at start: not new */
    return changed;
}

/* ======================================================================
 * VDI drawing primitives
 * ==================================================================== */
/* NVDI 256-colour palette: 6x6x6 cube at 15 + 36r + 6g + b (0..5 each) */
#define NVDI_RGB(r, g, b) (15 + 36 * (r) + 6 * (g) + (b))

static short pen(short c)                     /* colour, or b/w fallback */
{
    if (planes >= 8) {
        /* pens 8-15 are dark in the NVDI palette; use the cube instead */
        if (c == C_BLUE)  return NVDI_RGB(1, 2, 4);   /* #3366CC selection */
        if (c == C_LBLUE) return NVDI_RGB(4, 4, 5);   /* #CCCCFF folders   */
        return c;
    }
    if (planes >= 4) return c;
    return c == C_BLACK || c == C_LBLACK || c == C_BLUE ? C_BLACK : C_WHITE;
}

static void fill(short x, short y, short w, short h, short c)
{
    short p[4];
    if (w <= 0 || h <= 0) return;
    vsf_color(vh, pen(c));
    p[0] = x; p[1] = y; p[2] = x + w - 1; p[3] = y + h - 1;
    v_bar(vh, p);
}

static void line(short x1, short y1, short x2, short y2, short c)
{
    short p[4];
    vsl_color(vh, pen(c));
    p[0] = x1; p[1] = y1; p[2] = x2; p[3] = y2;
    v_pline(vh, 2, p);
}

static void frame(short x, short y, short w, short h, short c)
{
    short p[10];
    vsl_color(vh, pen(c));
    p[0] = x; p[1] = y; p[2] = x + w - 1; p[3] = y;
    p[4] = x + w - 1; p[5] = y + h - 1; p[6] = x; p[7] = y + h - 1;
    p[8] = x; p[9] = y;
    v_pline(vh, 5, p);
}

/* raised or sunken 3D edge (Platinum style) */
static void bevel(const GRECT *r, int sunken)
{
    short x1 = r->g_x, y1 = r->g_y;
    short x2 = r->g_x + r->g_w - 1, y2 = r->g_y + r->g_h - 1;

    if (planes < 4) { frame(r->g_x, r->g_y, r->g_w, r->g_h, C_BLACK); return; }
    if (sunken) {
        line(x1, y1, x2, y1, C_LBLACK);  line(x1, y1, x1, y2, C_LBLACK);
        line(x1, y2, x2, y2, C_WHITE);   line(x2, y1, x2, y2, C_WHITE);
    } else {
        frame(x1, y1, r->g_w, r->g_h, C_BLACK);
        line(x1 + 1, y1 + 1, x2 - 1, y1 + 1, C_WHITE);
        line(x1 + 1, y1 + 1, x1 + 1, y2 - 1, C_WHITE);
        line(x1 + 1, y2 - 1, x2 - 1, y2 - 1, C_LBLACK);
        line(x2 - 1, y1 + 1, x2 - 1, y2 - 1, C_LBLACK);
    }
}

/* ---- text: GEM bitmap fonts (.FNT) loaded from disk -------------------
 * Two fonts: normal (menus, buttons) and small (panel detail lines), set by
 * font = and font_small = in gomint.cnf.  GoMiNT reads the GDOS font file
 * itself, so no GDOS is needed; each glyph is one transparent blit
 * (vrt_cpyfm) from the font strip.  If a font can't be loaded, the system font is
 * used through v_gtext.  Callers pass y as the top of a system-font line
 * (hchar high); the font's cap height is centred on it. */
typedef struct {
    short first, last, h, fw;              /* chars, cell height, bytes per row */
    short cap, base;                       /* rows of the H: cap top and baseline */
    unsigned short *offs;                  /* last-first+2 x offsets into the strip */
    unsigned char  *data;                  /* h rows of fw bytes, bit 7 = left */
    MFDB fm;                               /* the strip, for vrt_cpyfm */
} GFONT;

/* the clip rectangle, kept here too: blits ignore the VDI's */
static short clip_on, clip_xy[4];
static void set_clip(short on, short *xy)
{
    vs_clip(vh, on, xy);
    clip_on = on;
    if (on) memcpy(clip_xy, xy, sizeof clip_xy);
}

#ifdef SHOTS
static long vdi_calls;                     /* test builds: text drawing calls */
#define VDI_COUNT() (vdi_calls++)
#else
#define VDI_COUNT() ((void)0)
#endif

static GFONT  font_normal, font_small;
static GFONT *cur_font = &font_normal;

static unsigned short rd16(const unsigned char *p, int le)
{
    return le ? (unsigned short)(p[0] | p[1] << 8) : (unsigned short)(p[0] << 8 | p[1]);
}

static unsigned long rd32(const unsigned char *p, int le)
{
    return le ? ((unsigned long)rd16(p + 2, 1) << 16) | rd16(p, 1)
              : ((unsigned long)rd16(p, 0) << 16) | rd16(p + 2, 0);
}

static int glyph_of(const GFONT *f, unsigned char ch)
{
    if (ch < f->first || ch > f->last) ch = '?';
    if (ch < f->first || ch > f->last) ch = (unsigned char)f->first;
    return ch - f->first;
}

/* load a GEM font file; both Motorola and Intel (PC) byte order */
static int font_load(GFONT *f, const char *path)
{
    unsigned char *buf;
    long fd, len, off, dat;
    short first, last, fw, fh, i, n;
    int le;

    if ((fd = Fopen(path, 0)) < 0) return 0;
    len = Fseek(0, (short)fd, 2); Fseek(0, (short)fd, 0);
    if (len < 88 || len > 65536L || !(buf = malloc(len))) { Fclose((short)fd); return 0; }
    if (Fread((short)fd, len, buf) != len) { Fclose((short)fd); free(buf); return 0; }
    Fclose((short)fd);

    for (le = 0; le < 2; le++) {           /* pick the byte order that makes sense */
        first = (short)rd16(buf + 36, le); last = (short)rd16(buf + 38, le);
        fw = (short)rd16(buf + 80, le);    fh = (short)rd16(buf + 82, le);
        off = (long)rd32(buf + 72, le);    dat = (long)rd32(buf + 76, le);
        if (first >= 0 && first <= last && last <= 255 && fw > 0 && fh > 0 && fh < 64
            && off + 2L * (last - first + 2) <= len && dat + (long)fw * fh <= len)
            break;
    }
    if (le == 2) { free(buf); return 0; }

    n = last - first + 2;
    for (i = 0; i < n; i++) {              /* offsets to native order, in place */
        unsigned short v = rd16(buf + off + 2 * i, le);
        buf[off + 2 * i] = (unsigned char)(v >> 8); buf[off + 2 * i + 1] = (unsigned char)v;
    }
    f->first = first; f->last = last; f->h = fh;
    f->offs = (unsigned short *)(buf + off);   /* even offset in practice */
    {   /* the strip, rows padded to whole words, word aligned, for blits */
        short fw2 = (fw + 1) & ~1, r;
        unsigned char *d = malloc((long)fw2 * fh);
        if (!d) { free(buf); f->data = NULL; return 0; }
        for (r = 0; r < fh; r++) {
            memcpy(d + (long)r * fw2, buf + dat + (long)r * fw, fw);
            if (fw2 > fw) d[(long)r * fw2 + fw] = 0;
        }
        f->data = d;
        f->fw = fw2;
        memset(&f->fm, 0, sizeof f->fm);
        f->fm.fd_addr = d;
        f->fm.fd_w = fw2 * 8;
        f->fm.fd_h = fh;
        f->fm.fd_wdwidth = fw2 / 2;
        f->fm.fd_stand = 0;
        f->fm.fd_nplanes = 1;
    }
    if (off & 1) {                          /* odd: copy to an aligned table */
        unsigned short *t = malloc(2L * n);
        if (!t) { free(buf); f->data = NULL; return 0; }
        for (i = 0; i < n; i++) t[i] = rd16(buf + off + 2 * i, 0);
        f->offs = t;
    }
    {   /* measure the capital H: its first and last inked rows */
        int g = glyph_of(f, 'H');
        short x0 = f->offs[g], w = f->offs[g + 1] - x0, r, b;
        f->cap = -1; f->base = f->h - 1;
        for (r = 0; r < f->h; r++)
            for (b = 0; b < w; b++)
                if (f->data[(long)r * f->fw + ((x0 + b) >> 3)] & (0x80 >> ((x0 + b) & 7))) {
                    if (f->cap < 0) f->cap = r;
                    f->base = r;
                    break;
                }
        if (f->cap < 0) f->cap = 0;
    }
    return 1;
}

/* a font named in gomint.cnf: a full path, or a name looked up next to
 * gomint.cnf and then in C:\GEMSYS */
static void font_find(GFONT *f, const char *name)
{
    char p[300];
    if (!*name) return;
    if (strchr(name, ':') || strchr(name, '\\') || strchr(name, '/')) { font_load(f, name); return; }
    snprintf(p, sizeof p, "%s%s", cfg_dir, name);
    if (ci_resolve(p, sizeof p) && font_load(f, p)) return;
    snprintf(p, sizeof p, "c:\\gemsys\\%s", name);
    ci_resolve(p, sizeof p);
    font_load(f, p);
}

static short text_width_n(const char *s, short n)
{
    short w = 0, i;
    if (!cur_font->data) return (short)(strlen(s) < (size_t)n ? strlen(s) : (size_t)n) * wchar;
    for (i = 0; i < n && s[i]; i++) {
        int g = glyph_of(cur_font, (unsigned char)s[i]);
        w += cur_font->offs[g + 1] - cur_font->offs[g];
    }
    return w;
}

static short text_width(const char *s) { return text_width_n(s, (short)strlen(s)); }

/* top of the font cell so that its capitals sit centred on an hchar line */
static short text_top(short y)
{
    const GFONT *f = cur_font;
    short cap = f->base - f->cap + 1;
    return y + (hchar - cap) / 2 - f->cap;
}

static short font_draw(short x, short y, const char *s, short n, short p)
{
    GFONT *f = cur_font;
    short i, w, x0, cx0, cy0, cx1, cy1, cols[2], pxy[8];
    MFDB scr;

    if (!f->data) {                          /* fallback: the system font */
        char t[128];
        if (n > 127) n = 127;
        strncpy(t, s, n); t[n] = 0;
        vst_color(vh, p);
        v_gtext(vh, x, y, t);
        return x + (short)strlen(t) * wchar;
    }
    y = text_top(y);
    memset(&scr, 0, sizeof scr);
    cols[0] = p; cols[1] = 0;
    /* blits are not clipped by the VDI: clip to the clip rectangle, or to
     * the screen */
    if (clip_on) { cx0 = clip_xy[0]; cy0 = clip_xy[1]; cx1 = clip_xy[2]; cy1 = clip_xy[3]; }
    else { cx0 = 0; cy0 = 0; cx1 = scr_w - 1; cy1 = scr_h - 1; }
    for (i = 0; i < n && s[i]; i++) {
        int g = glyph_of(f, (unsigned char)s[i]);
        short sx, sy = 0, dx = x, dy = y, ww, hh = f->h;
        x0 = f->offs[g]; w = f->offs[g + 1] - x0;
        sx = x0; ww = w;
        if (dx < cx0) { sx += cx0 - dx; ww -= cx0 - dx; dx = cx0; }
        if (dy < cy0) { sy += cy0 - dy; hh -= cy0 - dy; dy = cy0; }
        if (dx + ww - 1 > cx1) ww = cx1 - dx + 1;
        if (dy + hh - 1 > cy1) hh = cy1 - dy + 1;
        if (ww > 0 && hh > 0) {
            pxy[0] = sx; pxy[1] = sy; pxy[2] = sx + ww - 1; pxy[3] = sy + hh - 1;
            pxy[4] = dx; pxy[5] = dy; pxy[6] = dx + ww - 1; pxy[7] = dy + hh - 1;
            vrt_cpyfm(vh, MD_TRANS, pxy, &f->fm, &scr, cols);
            VDI_COUNT();
        }
        x += w;
    }
    return x;
}

static void gtext(short x, short y, const char *s, short c, int bold)
{
    (void)bold;
    font_draw(x, y, s, (short)strlen(s), pen(c));
}

/* text clipped to maxw pixels, ending in "..." when cut */
static void gtext_fit(short x, short y, const char *s, short maxw, short c, int bold)
{
    short n = (short)strlen(s), dots = text_width("...");
    (void)bold;
    if (maxw <= 0) return;
    if (text_width(s) <= maxw) { font_draw(x, y, s, n, pen(c)); return; }
    while (n > 0 && text_width_n(s, n) + dots > maxw) n--;
    x = font_draw(x, y, s, n, pen(c));
    font_draw(x, y, "...", 3, pen(c));
}

/* ---- 12x12 icons, drawn with VDI ------------------------------------ */
static void rect_pen(short x, short y, short w, short h, short p);
static short art_pen(char ch);

/* the Shut Down power symbol: 12x13, anti-aliased in three greys
 * (3 #333, 6 #666, 9 #999), drawn from one row above the icon box */
static const char *const power_bits[13] = {
    ".....33.....",
    "...6.33.6...",
    "..33.33.33..",
    ".333.33.333.",
    "633..33..336",
    "639..66..936",
    "33........33",
    "63........36",
    "669......966",
    "963......369",
    ".9639..9369.",
    "..96333369..",
    "....9669....",
};

/* GoMiNT Settings: an 8-tooth gear in the same greys */
static const char *const gear_bits[13] = {   /* 12 wide, centred like the power symbol */
    "............",
    ".....33.....",
    "..6..33..6..",
    ".6333333336.",
    "..33366333..",
    "..33....33..",
    "3336....6333",
    "3336....6333",
    "..33....33..",
    "..33366333..",
    ".6333333336.",
    "..6..33..6..",
    ".....33.....",
};

/* the GoMac menu folder (Mac OS 8 small folder), its blues turned into
 * the MiNT greens: #CCCCFF -> #CCFFCC, #9999FF -> #99FF99,
 * #6666CC -> #66CC66, the inside #003300.  15x16, fills the item row */
static const char *const folder_bits[16] = {
    "..##...........",
    "#Omm##..##.....",
    "#qOOmm##mq##...",
    "#qqqOOmmmmqm#..",
    "#qqqqqOOmmmm#..",
    "#qqqqqqqOOmm#..",
    "#qqqqqqqqq#m#..",
    "#qqqqqqqqm#M#..",
    "#qqqqqqqqm#M#..",
    "#qqqqqqqqm#M#..",
    "#Mmqqqqqqm#M#..",
    ".##Mmqqqqm#M#..",
    "...##Mmqqm#M#3.",
    ".....##Mmm#M#33",
    ".......##M#M#33",
    ".........###33.",
};

/* About GoMiNT: an i in the power symbol's ring -- its round bottom half
 * (rows 7-12), mirrored for the top -- centred both ways */
static const char *const info_bits[13] = {
    "............",
    "....9669....",
    "..96333369..",
    ".9639..9369.",
    "963..33..369",
    "669......966",
    "33...33...33",
    "63...33...36",
    "669..33..966",
    "963.3333.369",
    ".9639..9369.",
    "..96333369..",
    "....9669....",
};

/* Task Manager: a box with a jagged graph in it */
static const char *const taskman_bits[13] = {
    "............",
    "633333333336",
    "3..........3",
    "3.......3..3",
    "3......33..3",
    "3..3...3.3.3",
    "3.33..3..3.3",
    "33.3..3..333",
    "3...333....3",
    "3....3.....3",
    "3..........3",
    "633333333336",
    "............",
};

/* not there: a cross in the same greys */
static const char *const cross_bits[13] = {
    "............",
    "............",
    "..63....36..",
    "..333..333..",
    "...333333...",
    "....3333....",
    "....3333....",
    "...333333...",
    "..333..333..",
    "..63....36..",
    "............",
    "............",
    "............",
};

/* a check mark for menu items that are on */
static const char *const check_bits[13] = {
    "............",
    "............",
    "..........3.",
    ".........33.",
    "........33..",
    ".3.....33...",
    ".33...33....",
    "..33.33.....",
    "...333......",
    "....3.......",
    "............",
    "............",
    "............",
};

/* pixel art in the art_pal letters, '.' clear */
static void draw_artbits(const char *const *bits, short h, short x, short y)
{
    short r, c, run;
    for (r = 0; r < h; r++)
        for (c = 0; bits[r][c]; c++) {
            char ch = bits[r][c];
            if (ch == '.') continue;
            for (run = 1; bits[r][c + run] == ch; run++) ;
            rect_pen(x + c, y + r, run, 1, art_pen(ch));
            c += run - 1;
        }
}

/* a grey symbol, from one row above the icon box; highlighted: white,
 * without the faintest grey (as on mono screens) */
static void draw_grey(const char *const *bits, short w, short x, short y, int hilite)
{
    short r, c;
    for (r = 0; r < 13; r++)
        for (c = 0; c < w; c++) {
            char ch = bits[r][c];
            if (ch == '.' || (ch == '9' && (hilite || planes < 4))) continue;
            rect_pen(x + c, y - 1 + r, 1, 1, hilite ? pen(C_WHITE) : art_pen(ch));
        }
}

static void draw_icon(short icon, short x, short y, int hilite)
{
    short p[8];
    short ink = hilite && planes < 4 ? C_WHITE : C_BLACK;

    switch (icon) {
    case IC_FOLDER:
        if (planes >= 4) {                   /* colour: the GoMac folder */
            draw_artbits(folder_bits, 16, x - 1, y - 2);
            break;
        }
        fill(x, y + 3, 13, 9, C_LBLUE);
        fill(x + 1, y + 1, 5, 2, C_LBLUE);
        frame(x, y + 3, 13, 9, ink);
        line(x, y + 3, x + 1, y + 1, ink);
        line(x + 1, y + 1, x + 5, y + 1, ink);
        line(x + 5, y + 1, x + 6, y + 3, ink);
        if (planes >= 4) line(x + 1, y + 4, x + 11, y + 4, C_WHITE);
        break;
    case IC_APP:
        fill(x, y + 1, 13, 11, C_WHITE);
        fill(x, y + 1, 13, 3, C_BLUE);
        frame(x, y + 1, 13, 11, ink);
        if (planes < 4) line(x, y + 3, x + 12, y + 3, ink);
        break;
    case IC_DOC:
        fill(x + 2, y, 9, 12, C_WHITE);
        frame(x + 2, y, 9, 12, ink);
        line(x + 4, y + 4, x + 8, y + 4, C_LBLACK);
        line(x + 4, y + 6, x + 8, y + 6, C_LBLACK);
        line(x + 4, y + 8, x + 8, y + 8, C_LBLACK);
        break;
    case IC_DRIVE:
        fill(x, y + 3, 13, 7, C_LWHITE);
        frame(x, y + 3, 13, 7, ink);
        line(x + 2, y + 7, x + 6, y + 7, ink);
        fill(x + 9, y + 6, 2, 2, C_GREEN);
        break;
    case IC_RECENT:                              /* little clock face */
        vsf_color(vh, pen(C_WHITE));
        vsl_color(vh, pen(ink));
        v_circle(vh, x + 6, y + 6, 5);
        v_arc(vh, x + 6, y + 6, 5, 0, 3600);   /* the rim, whatever the fill mode */
        line(x + 6, y + 6, x + 6, y + 2, ink);
        line(x + 6, y + 6, x + 9, y + 6, ink);
        break;
    case IC_SHUT:                                /* power symbol */
        draw_grey(power_bits, 12, x, y, hilite);
        break;
    case IC_GEAR:                                /* settings gear */
        draw_grey(gear_bits, 12, x, y, hilite);
        break;
    case IC_INFO:                                /* About GoMiNT */
        draw_grey(info_bits, 12, x, y, hilite);
        break;
    case IC_CHECK:                               /* an option that is on */
        draw_grey(check_bits, 12, x, y, hilite);
        break;
    case IC_TASKMAN:                             /* Task Manager */
        draw_grey(taskman_bits, 12, x, y, hilite);
        break;
    case IC_CROSS:                               /* not there */
        draw_grey(cross_bits, 12, x, y, hilite);
        break;
    case 100:                                    /* Start logo: 4 tiles */
        fill(x, y, 6, 6, C_RED);       fill(x + 7, y, 6, 6, C_GREEN);
        fill(x, y + 7, 6, 6, C_BLUE);  fill(x + 7, y + 7, 6, 6, C_YELLOW);
        if (planes < 4) { frame(x, y, 13, 13, C_BLACK); line(x + 6, y, x + 6, y + 12, C_BLACK); line(x, y + 6, x + 12, y + 6, C_BLACK); }
        break;
    }
    (void)p;
}

/* ======================================================================
 * cascading menu engine
 * ==================================================================== */
typedef struct {
    MLIST *m;
    int    dyn;         /* list was built for this menu: free on close */
    GRECT  r;
    MFDB   save;
    short  sel, banner;
} OPENMENU;

static OPENMENU om[MAX_DEPTH];
static short depth;

#define ITEM_H 16                    /* Mac OS 8 menu item height */
#define SEP_H  8
#define ICON_W 20
#define ARROW_W 18
#define GRAPH_H 36
#define METER_W 64

static short item_h(const MITEM *it)
{
    return it->kind == K_SEP ? SEP_H : it->kind == K_GRAPH ? GRAPH_H : ITEM_H;
}

/* ======================================================================
 * system statistics, read from FreeMiNT's kernfs (u:\kern\...)
 *   uptime   "uptime idle" in seconds with milliseconds: the load is the
 *            share of the time pid 0 (the idle loop) didn't get
 *   stat     "cpu  usr nice sys idle": only the ratio of usr to sys is
 *            used (milliseconds on stock kernels, jiffies on kernels with
 *            the old CPU patch); with the kernel patch in kernel/ also
 *            "disk" and "file": reads KB writes KB
 *   meminfo  MemTotal, MemFree, FastTotal, ... in kB
 *   loadavg  1, 5 and 15 minute load, running/total processes
 * and SIOCGIFSTATS packet counters for the network interfaces.
 * ==================================================================== */
typedef struct { unsigned long rreq, rkb, wreq, wkb; } IOCNT;

static struct {
    short have_stat;                 /* u:\kern\stat readable */
    short have_load;                 /* u:\kern\uptime has the idle time */
    short have_disk;                 /* kernel patch: disk and file counters */
    unsigned long up_ms, idle_ms;    /* from u:\kern\uptime, last second */
    short have_mem, net_n, net_sock;
    unsigned long cpu_now[4], cpu[4];        /* usr nice sys idle */
    short load, usr, sys;            /* percent over the last second */
    short hist[HIST_N], nhist;
    char  avg[3][8];
    short running, nproc;
    unsigned long uptime;            /* seconds */
    IOCNT disk, file, disk0, file0;
    short io_led;                    /* bit 0 read, bit 1 write */
    unsigned long mem_total, mem_free, core_total, core_free,
                  fast_total, fast_free, largest;          /* KB */
    char  net_names[4][16];
    unsigned long rx, tx, rx_err, tx_err, rx0, tx0;
    short net_led;                   /* bit 0 in, bit 1 out */
    short ticks;
} st;

/* interface request, laid out as FreeMiNT's inet4 struct ifreq (36 bytes) */
struct gm_ifstat { unsigned long in_packets, in_errors, out_packets, out_errors, collisions; };
struct gm_ifreq  { char name[16]; union { struct gm_ifstat stats; short flags; char pad[20]; } u; };
struct gm_ifconf { short len; void *buf; };

static long read_kern(const char *name, char *buf, long size)
{
    char path[32];
    long fd, n;
    snprintf(path, sizeof path, "u:\\kern\\%s", name);
    fd = Fopen(path, 0);
    if (fd < 0) return -1;
    n = Fread((short)fd, size - 1, buf);
    Fclose((short)fd);
    if (n < 0) n = 0;
    buf[n] = 0;
    return n;
}

/* the kernel patch kernel/apply-procio.py: u:\kern\<pid>\io */
static int have_procio(void)
{
    static short known = -1;
    if (known < 0) {
        char n[24], b[160];
        snprintf(n, sizeof n, "%d\\io", Pgetpid());
        known = read_kern(n, b, sizeof b) > 0;
    }
    return known;
}

static int kv(const char *buf, const char *key, unsigned long *v)
{
    const char *p = strstr(buf, key);
    if (!p) return 0;
    p += strlen(key);
    while (*p == ':' || *p == ' ' || *p == '\t') p++;
    *v = strtoul(p, NULL, 10);
    return 1;
}

static int line4(const char *buf, const char *key, unsigned long v[4])
{
    const char *p = buf;
    size_t l = strlen(key);
    while (p && *p) {
        if (!strncmp(p, key, l))
            return sscanf(p + l, "%lu %lu %lu %lu", &v[0], &v[1], &v[2], &v[3]) == 4;
        p = strchr(p, '\n');
        if (p) p++;
    }
    return 0;
}

static void net_init(void)
{
    struct gm_ifreq req[8];
    struct gm_ifconf ifc;
    short i, j, n;
    long s;

    st.net_sock = -1;
    s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return;
    ifc.len = sizeof req;
    ifc.buf = req;
    if (ioctl((int)s, SIOCGIFCONF, &ifc) < 0) { close((int)s); return; }
    n = ifc.len / (short)sizeof(struct gm_ifreq);
    for (i = 0; i < n && st.net_n < 4; i++) {
        req[i].name[15] = 0;
        if (!req[i].name[0] || !strncmp(req[i].name, "lo", 2)) continue;
        for (j = 0; j < st.net_n; j++)
            if (!strcmp(st.net_names[j], req[i].name)) break;
        if (j == st.net_n) strcpy(st.net_names[st.net_n++], req[i].name);
    }
    if (st.net_n) st.net_sock = (short)s;
    else close((int)s);
}

static void sample_net(void)
{
    struct gm_ifreq r;
    unsigned long rx = 0, tx = 0, re = 0, te = 0;
    short i;
    if (st.net_sock < 0) return;
    for (i = 0; i < st.net_n; i++) {
        memset(&r, 0, sizeof r);
        strcpy(r.name, st.net_names[i]);
        if (ioctl(st.net_sock, SIOCGIFSTATS, &r) < 0) continue;
        rx += r.u.stats.in_packets;  re += r.u.stats.in_errors;
        tx += r.u.stats.out_packets; te += r.u.stats.out_errors;
    }
    st.net_led = (rx != st.rx ? 1 : 0) | (tx != st.tx ? 2 : 0);
    st.rx = rx; st.tx = tx; st.rx_err = re; st.tx_err = te;
}

/* every tick (250 ms): activity lights */
static void sample_fast(void)
{
    char buf[256];
    unsigned long v[4];
    IOCNT d = st.disk, f = st.file;

    if (read_kern("stat", buf, sizeof buf) > 0) {
        st.have_stat = 1;
        line4(buf, "cpu", st.cpu_now);
        if (line4(buf, "disk", v)) {
            st.have_disk = 1;
            d.rreq = v[0]; d.rkb = v[1]; d.wreq = v[2]; d.wkb = v[3];
        }
        if (line4(buf, "file", v)) {
            f.rreq = v[0]; f.rkb = v[1]; f.wreq = v[2]; f.wkb = v[3];
        }
    }
    st.io_led = (d.rreq != st.disk.rreq || f.rreq != st.file.rreq ? 1 : 0) |
                (d.wreq != st.disk.wreq || f.wreq != st.file.wreq ? 2 : 0);
    st.disk = d; st.file = f;
    sample_net();
}

/* every second: CPU load, load average, memory */
static void sample_slow(void)
{
    char buf[512];
    unsigned long a[3][2];
    long du, ds, di, tot;
    short i;

    /* user and system: their ratio only (a process that ended takes its
     * time with it, so a delta can go negative) */
    du = (long)(st.cpu_now[0] - st.cpu[0]) + (long)(st.cpu_now[1] - st.cpu[1]);
    ds = (long)(st.cpu_now[2] - st.cpu[2]);
    if (du < 0) du = 0;
    if (ds < 0) ds = 0;
    memcpy(st.cpu, st.cpu_now, sizeof st.cpu);

    /* the load: 1 - idle time / time, both from u:\kern\uptime */
    di = tot = -1;
    if (read_kern("uptime", buf, sizeof buf) > 0) {
        unsigned long us, uf, is, ifr;
        if (sscanf(buf, "%lu.%lu %lu.%lu", &us, &uf, &is, &ifr) == 4) {
            unsigned long up = us * 1000 + uf, idle = is * 1000 + ifr;
            if (st.have_load && up > st.up_ms) {
                tot = (long)(up - st.up_ms);
                di = idle >= st.idle_ms ? (long)(idle - st.idle_ms) : 0;
                if (di > tot) di = tot;
            }
            st.up_ms = up; st.idle_ms = idle;
            st.have_load = 1;
        }
        st.uptime = strtoul(buf, NULL, 10);
    }

    if (read_kern("loadavg", buf, sizeof buf) > 0 &&
        sscanf(buf, "%lu.%lu %lu.%lu %lu.%lu %hd/%hd", &a[0][0], &a[0][1], &a[1][0],
               &a[1][1], &a[2][0], &a[2][1], &st.running, &st.nproc) == 8)
        for (i = 0; i < 3; i++)
            snprintf(st.avg[i], sizeof st.avg[i], "%lu.%02lu", a[i][0], a[i][1] % 100);
    else
        strcpy(st.avg[0], "?");

    if (st.have_load && tot > 0) {
        st.load = (short)(((tot - di) * 100 + tot / 2) / tot);
        if (du + ds > 0) {
            st.usr = (short)((st.load * du + (du + ds) / 2) / (du + ds));
            st.sys = st.load - st.usr;
        } else {
            st.usr = st.load; st.sys = 0;
        }
    } else if (st.have_load) {
        /* the first second: no interval yet */
    } else if (st.avg[0][0] != '?') {
        /* old kernel: no idle time, use the 1 minute load average */
        long l = atol(st.avg[0]) * 100 + atol(strchr(st.avg[0], '.') + 1);
        st.load = (short)(l > 100 ? 100 : l);
        st.usr = st.sys = -1;
    } else
        st.load = -1;

    if (st.load >= 0) {
        if (st.nhist < HIST_N) st.hist[st.nhist++] = st.load;
        else {
            memmove(st.hist, st.hist + 1, (HIST_N - 1) * sizeof(short));
            st.hist[HIST_N - 1] = st.load;
        }
    }

    st.largest = (unsigned long)Malloc(-1L) / 1024;
    st.have_mem = read_kern("meminfo", buf, sizeof buf) > 0 &&
                  kv(buf, "MemTotal", &st.mem_total) && kv(buf, "MemFree", &st.mem_free);
    if (st.have_mem) {
        kv(buf, "CoreTotal", &st.core_total); kv(buf, "CoreFree", &st.core_free);
        kv(buf, "FastTotal", &st.fast_total); kv(buf, "FastFree", &st.fast_free);
    }
}

static void stats_tick(void)
{
    sample_fast();
    if (++st.ticks >= 4) { st.ticks = 0; sample_slow(); }
}

static void stats_init(void)
{
    memset(&st, 0, sizeof st);
    st.load = -1;
    net_init();
    sample_fast();
    st.disk0 = st.disk; st.file0 = st.file;
    st.rx0 = st.rx; st.tx0 = st.tx;
    st.io_led = st.net_led = 0;
    sample_slow();
    st.nhist = 0;                    /* the first delta is since boot */
}

static short mem_pct(unsigned long total, unsigned long fr)
{
    return total ? (short)((total - fr) * 100 / total) : -1;
}

static void fmt_kb(char *b, size_t n, unsigned long kb)
{
    if (kb >= 10240) snprintf(b, n, "%lu MB", kb / 1024);
    else snprintf(b, n, "%lu KB", kb);
}

static short banner_w(void)
{
    return (font_normal.data ? font_normal.h : hchar) + 8;
}

static int has_sub(const MITEM *it)
{
    return it->kind == K_FOLDER || it->kind == K_DRIVES ||
           it->kind == K_RECENT || it->kind == K_DOCS || it->kind == K_GROUP;
}

static short menu_floor(void) { return opt_top ? scr_h : by; }
static short menu_ceil(void)  { return opt_top ? by + bh : 0; }

/* how many items fit between the bar and the far edge of the screen */
static short max_items(void)
{
    return (menu_floor() - menu_ceil() - 8) / ITEM_H;
}

static void item_rect(const OPENMENU *o, short i, GRECT *r)
{
    short k, y = o->r.g_y + 3;
    for (k = 0; k < i; k++)
        y += item_h(&o->m->it[k]);
    r->g_x = o->r.g_x + 3 + (o->banner ? banner_w() : 0);
    r->g_y = y;
    r->g_w = o->r.g_w - 6 - (o->banner ? banner_w() : 0);
    r->g_h = item_h(&o->m->it[i]);
}

static short item_at(const OPENMENU *o, short mx, short my)
{
    GRECT r;
    short i;
    for (i = 0; i < o->m->n; i++) {
        item_rect(o, i, &r);
        if (in_rect(mx, my, &r)) return i;
    }
    return -1;
}

static void menu_size(OPENMENU *o)
{
    short i, maxw = 4 * wchar, h = 6;
    for (i = 0; i < o->m->n; i++) {
        const MITEM *it = &o->m->it[i];
        short l;
        cur_font = it->kind == K_STAT || it->kind == K_INFO || it->kind == K_METER
                   ? &font_small : &font_normal;
        l = text_width(it->label);
        cur_font = &font_normal;
        if (it->kind == K_METER) l += METER_W + 12;
        if (it->kind == K_GRAPH) l = HIST_N * 2 + 4;
        if (l > maxw) maxw = l;
        h += item_h(it);
    }
    o->r.g_w = 6 + (o->banner ? banner_w() : 0) + ICON_W + maxw + ARROW_W + 4;
    o->r.g_h = h;
    if (o->banner) {                         /* tall enough for the banner */
        short need = (font_normal.data ? text_width(opt_banner) : (short)strlen(opt_banner) * wchar) + 16;
        if (o->r.g_h < need) o->r.g_h = need;
    }
}

/* live panel rows: a bar meter or the CPU history */
static void well(short x, short y, short w, short h)
{
    line(x, y, x + w - 1, y, C_LBLACK);
    line(x, y, x, y + h - 1, C_LBLACK);
    line(x + 1, y + h - 1, x + w - 1, y + h - 1, C_WHITE);
    line(x + w - 1, y + 1, x + w - 1, y + h - 1, C_WHITE);
    fill(x + 1, y + 1, w - 2, h - 2, C_WHITE);
}

static void draw_panel_row(const MITEM *it, const GRECT *r)
{
    fill(r->g_x, r->g_y, r->g_w, r->g_h, C_LWHITE);
    if (it->kind == K_METER && !it->label[0]) {   /* bar only: lines up with the graph */
        short x = r->g_x + 4 + ICON_W, y = r->g_y + (r->g_h - 10) / 2;
        short bw2 = r->g_w - 8 - ICON_W;
        if (bw2 > HIST_N * 2 + 2) bw2 = HIST_N * 2 + 2;
        well(x, y, bw2, 10);
        if (it->action >= 0)
            fill(x + 1, y + 1, (short)((long)(bw2 - 2) * it->action / 100), 8,
                 it->action >= 90 ? C_RED : C_BLUE);
    } else if (it->kind == K_METER) {
        short bw2 = METER_W, x = r->g_x + r->g_w - 8 - bw2, y = r->g_y + (r->g_h - 10) / 2;
        cur_font = &font_small;              /* panel details: the small font */
        gtext_fit(r->g_x + 4 + ICON_W, r->g_y + (r->g_h - hchar) / 2, it->label,
                  x - r->g_x - 8 - ICON_W, C_BLACK, 1);
        cur_font = &font_normal;
        well(x, y, bw2, 10);
        if (it->action >= 0)
            fill(x + 1, y + 1, (short)((long)(bw2 - 2) * it->action / 100), 8,
                 it->action >= 90 ? C_RED : C_BLUE);
    } else {                                  /* K_GRAPH: one bar per second */
        short gx = r->g_x + 4 + ICON_W, gy = r->g_y + 2, gh = r->g_h - 4;
        short gw = r->g_w - 8 - ICON_W, i, n = st.nhist, slot = 2;
        if (gw > HIST_N * slot + 2) gw = HIST_N * slot + 2;
        well(gx, gy, gw, gh);
        line(gx + 1, gy + gh / 2, gx + gw - 2, gy + gh / 2, C_LWHITE);    /* 50% */
        for (i = 0; i < n; i++) {
            short v = st.hist[i], bh2 = (short)((long)(gh - 2) * v / 100);
            short x = gx + gw - 1 - (n - i) * slot;
            if (x <= gx) continue;
            if (bh2) fill(x, gy + gh - 1 - bh2, slot, bh2, v >= 90 ? C_RED : C_BLUE);
        }
    }
}

static void draw_item(const OPENMENU *o, short i)
{
    const MITEM *it = &o->m->it[i];
    GRECT r;
    int hi = (i == o->sel);
    short tc, ty;

    item_rect(o, i, &r);
    if (it->kind == K_SEP) {
        fill(r.g_x, r.g_y, r.g_w, r.g_h, C_LWHITE);
        line(r.g_x + 2, r.g_y + 3, r.g_x + r.g_w - 3, r.g_y + 3, C_LBLACK);
        if (planes >= 4) line(r.g_x + 2, r.g_y + 4, r.g_x + r.g_w - 3, r.g_y + 4, C_WHITE);
        return;
    }
    if (it->kind == K_GRAPH || it->kind == K_METER) {
        draw_panel_row(it, &r);
        return;
    }
    fill(r.g_x, r.g_y, r.g_w, r.g_h, hi ? C_BLUE : C_LWHITE);
    if (it->icon != IC_NONE)
        draw_icon(it->icon, r.g_x + 4, r.g_y + (r.g_h - 12) / 2, hi);

    tc = hi ? C_WHITE : (it->disabled && it->kind != K_STAT ? C_LBLACK : C_BLACK);
    cur_font = it->kind == K_STAT || it->kind == K_INFO ? &font_small : &font_normal;
    if (it->disabled && planes < 4) vst_effects(vh, 2);
    ty = r.g_y + (r.g_h - hchar) / 2;
    gtext_fit(r.g_x + 4 + ICON_W, ty, it->label,
              r.g_w - ICON_W - ARROW_W - 4, tc, 1);
    cur_font = &font_normal;

    if (has_sub(it)) {                       /* submenu triangle */
        short p[6], ax = r.g_x + r.g_w - 12, ay = r.g_y + r.g_h / 2;
        p[0] = ax; p[1] = ay - 4; p[2] = ax + 4; p[3] = ay; p[4] = ax; p[5] = ay + 4;
        vsf_color(vh, pen(hi ? C_WHITE : C_BLACK));
        v_fillarea(vh, 3, p);
    }
}

static void rect_pen(short x, short y, short w, short h, short p);

/* text turned 90 degrees, reading bottom to top, in the loaded font:
 * glyph row r lands in column x + r, glyph column b at y - b */
static short font_draw_up(short x, short y, const char *s, short p)
{
    const GFONT *f = cur_font;
    short i, r, b, run, w, x0, xy[4];
    vsf_color(vh, p);
    for (i = 0; s[i]; i++) {
        int g = glyph_of(f, (unsigned char)s[i]);
        x0 = f->offs[g]; w = f->offs[g + 1] - x0;
        for (r = 0; r < f->h; r++) {
            const unsigned char *row = f->data + (long)r * f->fw;
            for (b = 0; b < w; b++) {
                short bit = x0 + b;
                if (!(row[bit >> 3] & (0x80 >> (bit & 7)))) continue;
                for (run = 1; b + run < w; run++) {
                    bit = x0 + b + run;
                    if (!(row[bit >> 3] & (0x80 >> (bit & 7)))) break;
                }
                xy[0] = x + r; xy[1] = y - b - run + 1; xy[2] = x + r; xy[3] = y - b;
                vr_recfl(vh, xy);
                b += run;
            }
        }
        y -= w;
    }
    return y;
}

/* the Start menu's vertical banner: "GoMiNT" on a MiNT green stripe */
static void draw_banner(const OPENMENU *o)
{
    short x = o->r.g_x + 3, y = o->r.g_y + 3;
    short w = banner_w(), h = o->r.g_h - 6, d, len = (short)strlen(opt_banner);
    short split = len > 2 ? 2 : len;         /* "Go" + "MiNT" two-tone */
    short green = planes >= 8 ? NVDI_RGB(1, 3, 1) : planes >= 4 ? C_GREEN : C_BLACK;
    short light = planes >= 8 ? NVDI_RGB(2, 4, 2) : green;     /* #66CC66 */
    short dark  = planes >= 8 ? NVDI_RGB(0, 2, 1) : green;     /* #006633 */
    short go    = planes >= 8 ? NVDI_RGB(4, 5, 3) : C_WHITE;   /* #CCFF99 */
    char first[8], rest[24];

    rect_pen(x, y, w, h, green);
    if (planes >= 8) {                       /* soft edges */
        rect_pen(x, y, 1, h, light);
        rect_pen(x + w - 1, y, 1, h, dark);
    }
    strncpy(first, opt_banner, split); first[split] = 0;
    strcpy(rest, opt_banner + split);

    cur_font = &font_normal;
    if (cur_font->data) {                    /* the bitmap font, turned */
        short tx = x + (w - cur_font->h) / 2, ty = y + h - 6;
        ty = font_draw_up(tx, ty, first, go);
        font_draw_up(tx, ty, rest, C_WHITE);
        return;
    }
    vst_effects(vh, 1);
    if (can_rotate) {
        /* text reads bottom-to-top, starting near the bottom */
        short tx = x + (w + hchar) / 2 - 3, ty = y + h - 6;
        vst_rotation(vh, 900);
        vst_alignment(vh, 0, 0, &d, &d);     /* left / baseline */
        vst_color(vh, go);
        v_gtext(vh, tx, ty, first);
        vst_color(vh, pen(C_WHITE));
        v_gtext(vh, tx, ty - split * wchar, rest);
        vst_rotation(vh, 0);
    } else {
        /* stacked letters from the bottom up, read top-down */
        short i, ly = y + h - 4 - len * hchar;
        char c[2] = { 0, 0 };
        vst_alignment(vh, 0, 5, &d, &d);
        for (i = 0; i < len; i++) {
            c[0] = opt_banner[i];
            vst_color(vh, i < split ? go : pen(C_WHITE));
            v_gtext(vh, x + (w - wchar) / 2, ly + i * hchar, c);
        }
    }
    vst_effects(vh, 0);
    vst_alignment(vh, 0, 5, &d, &d);
}

static void draw_menu(const OPENMENU *o)
{
    short i;
    GRECT in = o->r;

    graf_mouse(M_OFF, NULL);
    fill(o->r.g_x, o->r.g_y, o->r.g_w, o->r.g_h, C_LWHITE);
    bevel(&in, 0);
    if (o->banner) draw_banner(o);
    for (i = 0; i < o->m->n; i++) draw_item(o, i);
    graf_mouse(M_ON, NULL);
}

static int save_bg(OPENMENU *o)
{
    MFDB scr;
    short p[8];
    short wd = (o->r.g_w + 15) / 16;

    memset(&scr, 0, sizeof scr);
    memset(&o->save, 0, sizeof o->save);
    o->save.fd_addr = malloc((long)wd * 2L * o->r.g_h * planes);
    if (!o->save.fd_addr) return 0;
    o->save.fd_w = wd * 16;
    o->save.fd_h = o->r.g_h;
    o->save.fd_wdwidth = wd;
    o->save.fd_nplanes = planes;
    p[0] = o->r.g_x; p[1] = o->r.g_y;
    p[2] = o->r.g_x + o->r.g_w - 1; p[3] = o->r.g_y + o->r.g_h - 1;
    p[4] = 0; p[5] = 0; p[6] = o->r.g_w - 1; p[7] = o->r.g_h - 1;
    graf_mouse(M_OFF, NULL);
    vro_cpyfm(vh, S_ONLY, p, &scr, &o->save);
    graf_mouse(M_ON, NULL);
    return 1;
}

static void restore_bg(OPENMENU *o)
{
    MFDB scr;
    short p[8];

    if (!o->save.fd_addr) return;
    memset(&scr, 0, sizeof scr);
    p[0] = 0; p[1] = 0; p[2] = o->r.g_w - 1; p[3] = o->r.g_h - 1;
    p[4] = o->r.g_x; p[5] = o->r.g_y;
    p[6] = o->r.g_x + o->r.g_w - 1; p[7] = o->r.g_y + o->r.g_h - 1;
    graf_mouse(M_OFF, NULL);
    vro_cpyfm(vh, S_ONLY, p, &o->save, &scr);
    graf_mouse(M_ON, NULL);
    free(o->save.fd_addr);
    o->save.fd_addr = NULL;
}

static int open_menu(MLIST *m, int dyn, short x, short y, int banner)
{
    OPENMENU *o;
    short lo = menu_ceil(), hi = menu_floor();

    if (depth == MAX_DEPTH) { if (dyn) { ml_free(m); free(m); } return 0; }
    o = &om[depth];
    memset(o, 0, sizeof *o);
    o->m = m; o->dyn = dyn; o->sel = -1; o->banner = banner;
    menu_size(o);

    if (x + o->r.g_w > scr_w) x = scr_w - o->r.g_w;
    if (x < 0) x = 0;
    if (y + o->r.g_h > hi) y = hi - o->r.g_h;
    if (y < lo) y = lo;
    o->r.g_x = x; o->r.g_y = y;

    if (!save_bg(o)) { if (dyn) { ml_free(m); free(m); } return 0; }
    depth++;
    draw_menu(o);
    return 1;
}

static void close_from(short level)
{
    while (depth > level) {
        OPENMENU *o = &om[--depth];
        restore_bg(o);
        if (o->dyn) { ml_free(o->m); free(o->m); }
    }
}

static void set_sel(short level, short i)
{
    OPENMENU *o = &om[level];
    short old = o->sel;
    if (old == i) return;
    o->sel = i;
    graf_mouse(M_OFF, NULL);
    if (old >= 0) draw_item(o, old);
    if (i >= 0) draw_item(o, i);
    graf_mouse(M_ON, NULL);
}

/* ---- dynamic submenu contents ---------------------------------------- */
static int cmp_items(const void *a, const void *b)
{
    const MITEM *x = a, *y = b;
    int fx = x->kind == K_FOLDER, fy = y->kind == K_FOLDER;
    if (fx != fy) return fy - fx;            /* folders first */
    return strcasecmp(x->label, y->label);
}

static MLIST *list_folder(const char *dir)
{
    MLIST *m = calloc(1, sizeof(MLIST));
    DIR *d;
    struct dirent *e;
    char path[300];
    const char *sep = strchr(dir, '/') ? "/" : "\\";
    short limit = max_items();

    if (!m) return NULL;
    if ((d = opendir(dir)) != NULL) {
        while ((e = readdir(d)) != NULL) {
            struct stat st;
            MITEM *it;
            if (e->d_name[0] == '.') continue;
            if (m->n >= limit - 1) {
                MITEM *more = ml_add(m, "(more...)", K_INFO, IC_NONE);
                if (more) more->disabled = 1;
                break;
            }
            snprintf(path, sizeof path, "%s%s%s", dir, ends_with_sep(dir) ? "" : sep, e->d_name);
            if (stat(path, &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) {
                strcat(path, sep);
                it = ml_add(m, e->d_name, K_FOLDER, IC_FOLDER);
            } else if (is_exec(e->d_name))
                it = ml_add(m, e->d_name, K_RUN, IC_APP);
            else
                it = ml_add(m, e->d_name, K_FILE, IC_DOC);
            if (it) it->path = xstrdup(path);
        }
        closedir(d);
    }
    /* keep "(more...)" at the end */
    if (m->n && m->it[m->n - 1].kind == K_INFO)
        qsort(m->it, m->n - 1, sizeof(MITEM), cmp_items);
    else
        qsort(m->it, m->n, sizeof(MITEM), cmp_items);
    if (!m->n) ml_info(m, "(empty)");
    return m;
}

static MLIST *list_drives(void)
{
    MLIST *m = calloc(1, sizeof(MLIST));
    long map = Drvmap();
    short i;
    if (!m) return NULL;
    for (i = 0; i < 32; i++) {
        char label[16], path[4];
        MITEM *it;
        if (!(map & (1L << i))) continue;
        snprintf(label, sizeof label, "Drive %c:", 'A' + i);
        snprintf(path, sizeof path, "%c:\\", 'A' + i);
        if ((it = ml_add(m, label, K_FOLDER, IC_DRIVE)) != NULL)
            it->path = xstrdup(path);
    }
    if (!m->n) ml_info(m, "(no drives)");
    return m;
}

static MLIST *list_recent(void)
{
    MLIST *m = calloc(1, sizeof(MLIST));
    short i;
    if (!m) return NULL;
    for (i = 0; i < recent.n; i++) {
        MITEM *it = ml_add(m, recent.it[i].label, recent.it[i].kind, recent.it[i].icon);
        if (!it) break;
        it->path = xstrdup(recent.it[i].path);
        it->args = xstrdup(recent.it[i].args);
    }
    if (!m->n) ml_info(m, "(no programs yet)");
    return m;
}

static MLIST *list_docs(void)
{
    MLIST *m = calloc(1, sizeof(MLIST));
    short i;
    if (!m) return NULL;
    for (i = 0; i < docs.n; i++) {
        MITEM *it = ml_add(m, docs.it[i].label, K_DOC, IC_DOC);
        if (!it) break;
        it->path = xstrdup(docs.it[i].path);
        it->args = xstrdup(docs.it[i].args);
    }
    if (!m->n) ml_info(m, "(no documents yet)");
    else { ml_sep(m); ml_action(m, "Clear Documents", A_CLEARDOCS, IC_NONE); }
    return m;
}

static void open_sub(short level, short i)
{
    MITEM *it = &om[level].m->it[i];
    MLIST *m = NULL;
    int dyn = 1;
    GRECT r;
    short x, y;

    switch (it->kind) {
    case K_FOLDER: m = list_folder(it->path); break;
    case K_DRIVES: m = list_drives(); break;
    case K_RECENT: m = list_recent(); break;
    case K_DOCS:   m = list_docs(); break;
    case K_GROUP:
        m = find_group(it->path, 0);
        dyn = 0;
        if (m && !m->n) m = NULL;
        break;
    }
    if (!m) return;

    item_rect(&om[level], i, &r);
    x = om[level].r.g_x + om[level].r.g_w - 4;
    y = r.g_y - 3;
    if (!open_menu(m, dyn, x, y, 0)) return;
    /* no room on the right: flip to the left of the parent */
    if (om[depth - 1].r.g_x < om[level].r.g_x + om[level].r.g_w - 4) {
        OPENMENU *o = &om[depth - 1];
        short nx = om[level].r.g_x - o->r.g_w + 4;
        if (nx >= 0 && nx != o->r.g_x) {
            MLIST *keep = o->m;
            int kdyn = o->dyn;
            o->dyn = 0;                      /* don't free while moving */
            close_from(depth - 1);
            open_menu(keep, kdyn, nx, y, 0);
        }
    }
}

/*
 * Run a menu until the user picks something or clicks outside.
 * On success the chosen item is copied to *out (caller frees path/args).
 */
static short sub_first = -1;          /* run_menu: open this item's submenu first */
#ifdef SHOTS
static short shot_close;              /* test builds: close menu after n polls */
static short shot_pclose;             /* test builds: close the panel after n ticks */
static short shot_net = -1;          /* test builds: forced network lights */
static short shot_io = -1;           /* test builds: forced drive light */
#endif

/* a live panel: run_menu rebuilds it every 250 ms and redraws what changed */
static void (*panel_build)(MLIST *m);

static void refresh_panel(void)
{
    MLIST t;
    MLIST *m = om[0].m;
    short i;

    memset(&t, 0, sizeof t);
    panel_build(&t);
    if (t.n == m->n) {
        graf_mouse(M_OFF, NULL);
        for (i = 0; i < m->n; i++) {
            MITEM *a = &m->it[i], *b = &t.it[i];
            if (a->kind != b->kind || !a->disabled) continue;
            if (strcmp(a->label, b->label) || a->action != b->action || a->kind == K_GRAPH) {
                strcpy(a->label, b->label);
                a->action = b->action;
                draw_item(&om[0], i);
            }
        }
        graf_mouse(M_ON, NULL);
    }
    ml_free(&t);
}

static int run_menu(MLIST *root, short x, short y, int banner, MITEM *out)
{
    short ev, mx, my, mb, ks, kr, nc, msg[8], live = 0, ex, ey, eb;
    int   prev_down = 0, chosen = 0, done = 0;

    wind_update(BEG_UPDATE);
    wind_update(BEG_MCTRL);
    depth = 0;
    if (!open_menu(root, 0, x, y, banner)) {
        wind_update(END_MCTRL);
        wind_update(END_UPDATE);
        return 0;
    }

    if (sub_first >= 0 && sub_first < root->n && has_sub(&root->it[sub_first])) {
        set_sel(0, sub_first);
        open_sub(0, sub_first);
    }
    sub_first = -1;
    while (!done) {
        short level = -1, i, L;

        /* MU_BUTTON as well as polling: a click that went down and up
         * while a panel was refreshing is still seen */
        ev = evnt_multi(MU_KEYBD | MU_TIMER | MU_BUTTON, 0x101, 3, 0,
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msg, 20L, &ex, &ey, &eb, &ks, &kr, &nc);
        if ((ev & MU_KEYBD) && (kr & 0xff) == 27) break;
#ifdef SHOTS
        if (shot_close && --shot_close == 0) break;
#endif
        if (panel_build && ++live >= 12) {   /* about 250 ms */
            live = 0;
            stats_tick();
            refresh_panel();
        }

        graf_mkstate(&mx, &my, &mb, &ks);
        if ((ev & MU_BUTTON) && (eb & 3)) {  /* where it went down */
            mx = ex; my = ey; mb |= eb & 3;
        }
        for (L = depth - 1; L >= 0; L--)
            if (in_rect(mx, my, &om[L].r)) { level = L; break; }

        if (level >= 0) {
            OPENMENU *o = &om[level];
            i = item_at(o, mx, my);
            if (i >= 0 && (o->m->it[i].kind == K_SEP || o->m->it[i].disabled))
                i = -1;
            if (i != o->sel) {
                close_from(level + 1);
                set_sel(level, i);
                if (i >= 0 && has_sub(&o->m->it[i]))
                    open_sub(level, i);
            }
        }

        if ((mb & 1) && !prev_down) {
            if (level >= 0 && om[level].sel >= 0) {
                MITEM *it = &om[level].m->it[om[level].sel];
                *out = *it;
                out->path = xstrdup(it->path);
                out->args = xstrdup(it->args);
                chosen = 1;
            }
            done = 1;
        }
        prev_down = mb & 1;
    }

    do graf_mkstate(&mx, &my, &mb, &ks); while (mb & 3);
    close_from(0);
    wind_update(END_MCTRL);
    wind_update(END_UPDATE);
    return chosen;
}

/* ======================================================================
 * taskbar drawing - geometry measured pixel for pixel from GoMac 2.1.1
 *
 *   row 0  black line            rows 2..25  face #CCCCCC
 *   row 1  #EEEEEE highlight     buttons     y+4, 20 high
 *
 *   [Start] 2 groove 2 grip 4 [quick icons, 18 apart] 2 groove 2 grip 4
 *   [task buttons ...]                      groove 2 [tray: icons | clock] 2
 * ==================================================================== */
#define BAR_H      26
#define BTN_Y      4                 /* button top, from bar top */
#define BTN_H      20
#define ICON_Y     6                 /* 16x16 icons in quick launch / tray */
#define START_X    2
#define START_WID  54                 /* with the "Start" bitmap */
static short start_wid(void);
#define QUICK_STEP 18
#define TRAY_STEP  19
#define TASK_MAXW  150
#define TASK_GAP   3

static void update_clock_text(void);

/* bar colours: Mac greys mapped to the nearest stock NVDI pens */
enum { BC_FACE, BC_HI, BC_SHADOW, BC_WHITE, BC_BLACK };

static short bar_pen(short c)
{
    static const short p256[] = { NVDI_RGB(4, 4, 4), 250, 9, 0, 1 };  /* CC, F2, 80 */
    static const short p16[]  = { C_LWHITE, C_WHITE, C_LBLACK, C_WHITE, C_BLACK };
    if (planes >= 8) return p256[c];
    if (planes >= 4) return p16[c];
    return c == BC_BLACK || c == BC_SHADOW ? C_BLACK : C_WHITE;
}

static void rect_pen(short x, short y, short w, short h, short p)
{
    short xy[4];
    if (w <= 0 || h <= 0) return;
    vsf_color(vh, p);
    xy[0] = x; xy[1] = y; xy[2] = x + w - 1; xy[3] = y + h - 1;
    vr_recfl(vh, xy);
}

static void hl(short x1, short x2, short y, short c) { rect_pen(x1, y, x2 - x1 + 1, 1, bar_pen(c)); }
static void vl(short x, short y1, short y2, short c) { rect_pen(x, y1, 1, y2 - y1 + 1, bar_pen(c)); }

/* GoMac button edge.  Pressed is copied from the screenshot; raised is
 * its mirror image. */
static void btn_edge(short x, short y, short w, short h, int down)
{
    short o1 = down ? BC_BLACK : BC_WHITE, i1 = down ? BC_SHADOW : BC_HI;
    short i2 = down ? BC_HI : BC_SHADOW,   o2 = down ? BC_WHITE : BC_BLACK;

    rect_pen(x + 2, y + 2, w - 4, h - 4, bar_pen(BC_FACE));
    hl(x, x + w - 2, y, o1);         vl(x, y, y + h - 2, o1);
    hl(x + 1, x + w - 3, y + 1, i1); vl(x + 1, y + 1, y + h - 3, i1);
    hl(x + 1, x + w - 2, y + h - 2, i2); vl(x + w - 2, y + 1, y + h - 2, i2);
    hl(x, x + w - 1, y + h - 1, o2); vl(x + w - 1, y, y + h - 1, o2);
}

static void groove(short x)                  /* 2 px, full button height */
{
    vl(x, by + BTN_Y, by + BTN_Y + BTN_H - 1, BC_SHADOW);
    vl(x + 1, by + BTN_Y, by + BTN_Y + BTN_H - 1, BC_WHITE);
}

static void grip(short x)                    /* raised 3x16 handle */
{
    short y1 = by + ICON_Y, y2 = y1 + 15;
    vl(x, y1, y2 - 1, BC_WHITE);
    hl(x, x + 1, y1, BC_WHITE);
    vl(x + 2, y1, y2, BC_SHADOW);
    hl(x, x + 2, y2, BC_SHADOW);
}

/* a 1-bit bitmap ('#' set) in one pen, drawn as horizontal runs */
static void draw_bits(const char *const *rows, short h, short x, short y, short p)
{
    short r, c, run;
    for (r = 0; r < h; r++)
        for (c = 0; rows[r][c]; c++) {
            if (rows[r][c] != '#') continue;
            for (run = 1; rows[r][c + run] == '#'; run++) ;
            rect_pen(x + c, y + r, run, 1, p);
            c += run - 1;
        }
}

static short art_pen(char ch)
{
    short i;
    for (i = 0; art_pal[i].ch; i++)
        if (art_pal[i].ch == ch) {
            if (planes >= 8) return art_pal[i].pen256;
            if (planes >= 4) return art_pal[i].pen16;
            return ch == 'w' || ch == 'e' || ch == 'f' || ch == 'y' || ch == 'v' || ch == 'q' ? C_WHITE : C_BLACK;
        }
    return C_BLACK;
}

/* ---- task icons from resource files (appicons = FILE.RSC) ---------------
 * GoMiNT reads the RSC itself (no rsrc_load, which would clash with other
 * resources) and keeps its 16x16 icons: colour icons (G_CICON, from the
 * extended RSC format) and mono ones (G_ICON).  Each is named by its icon
 * text.  The best version for the screen is decoded once to VDI pens:
 * the icon data holds colour register numbers, and the standard tables
 * say which register each pen uses. */
#define UICON_BASE 1000                  /* art index of the first one */
#define MAX_UICONS 512

typedef struct {
    char name[13];
    unsigned short mask[16];
    unsigned char pen[16][16];
} UICON;

static UICON *uicons;
static short nuicons;

static const unsigned char reg2pen16[16] = { 0, 2, 3, 6, 4, 7, 5, 8, 9, 10, 11, 14, 12, 15, 13, 1 };
static const unsigned char reg2pen4[4] = { 0, 2, 3, 1 };

static unsigned short ube16(const unsigned char *b) { return (unsigned short)(b[0] << 8 | b[1]); }
static unsigned long  ube32(const unsigned char *b)
{
    return (unsigned long)b[0] << 24 | (unsigned long)b[1] << 16 | (unsigned long)b[2] << 8 | b[3];
}

static unsigned char reg2pen(short planes, unsigned short reg)
{
    if (planes == 8) {                       /* 16..254 are the same */
        if (reg == 255) return 1;
        if (reg == 15) return 255;
        return reg < 16 ? reg2pen16[reg] : (unsigned char)reg;
    }
    if (planes == 4) return reg2pen16[reg & 15];
    return reg2pen4[reg & 3];
}

static short uicon_find(const char *name)
{
    short i;
    if (!name || !*name) return -1;
    for (i = 0; i < nuicons; i++)
        if (!strcasecmp(uicons[i].name, name)) return UICON_BASE + i;
    return -1;
}

/* one icon: w x h (16 x <=16), mono data/mask, and colour data (planes
 * whole planes one after another, then its mask) or NULL */
static void uicon_add(const char *name, short h, const unsigned char *mdata,
                      const unsigned char *mmask, short planes,
                      const unsigned char *cdata, const unsigned char *cmask)
{
    UICON *u;
    short y, x, p, top;
    char n[13];
    strncpy(n, name, 12); n[12] = 0;
    if (!*trim(n) || nuicons >= MAX_UICONS || uicon_find(trim(n)) >= 0) return;
    u = &uicons[nuicons++];
    memset(u, 0, sizeof *u);
    strcpy(u->name, trim(n));
    top = (16 - h) / 2;
    for (y = 0; y < h; y++) {
        const unsigned char *mk = cdata ? cmask : mmask;
        unsigned short m = ube16(mk + y * 2);
        u->mask[top + y] = m;
        for (x = 0; x < 16; x++) {
            unsigned short bit = 0x8000 >> x, reg = 0;
            if (!(m & bit)) continue;
            if (cdata) {
                for (p = 0; p < planes; p++)
                    if (ube16(cdata + (long)p * 2 * h + y * 2) & bit) reg |= 1 << p;
                u->pen[top + y][x] = reg2pen(planes, reg);
            } else
                u->pen[top + y][x] = (ube16(mdata + y * 2) & bit) ? 1 : 0;
        }
    }
}

static void uicons_load(const char *path)
{
    long fd, size;
    unsigned char *b;
    unsigned short vrsn, o_obj, nobs, rssize, i;
    unsigned long *blk = NULL, ncic = 0;

    if ((fd = Fopen(path, 0)) < 0) return;
    size = Fseek(0L, (short)fd, 2);
    Fseek(0L, (short)fd, 0);
    if (size < 36 || (b = malloc(size)) == NULL) { Fclose((short)fd); return; }
    if (Fread((short)fd, size, b) != size) { Fclose((short)fd); free(b); return; }
    Fclose((short)fd);
    if (!uicons && (uicons = malloc(MAX_UICONS * sizeof(UICON))) == NULL) { free(b); return; }

    vrsn = ube16(b); o_obj = ube16(b + 2); nobs = ube16(b + 20); rssize = ube16(b + 34);
    if ((vrsn & 4) && rssize + 8L <= size) {  /* colour icons: find each block */
        unsigned long tab = ube32(b + rssize + 4), o;
        while (tab + ncic * 4 + 4 <= (unsigned long)size && ube32(b + tab + ncic * 4) != 0xFFFFFFFFUL)
            ncic++;
        if (ncic && (blk = malloc(ncic * sizeof(long))) != NULL) {
            o = tab + ncic * 4 + 4;
            for (i = 0; i < ncic && o + 38 <= (unsigned long)size; i++) {
                short w = (short)ube16(b + o + 22), h = (short)ube16(b + o + 24);
                unsigned long nres = ube32(b + o + 34), sz = (unsigned long)((w + 15) / 16 * 2) * h, r;
                blk[i] = o;
                o += 38 + 2 * sz + 12;
                for (r = 0; r < nres && o + 22 <= (unsigned long)size; r++) {
                    short pl = (short)ube16(b + o);
                    int sel = ube32(b + o + 10) != 0;
                    o += 22 + sz * pl + sz;
                    if (sel) o += sz * pl + sz;
                }
            }
            if (i < ncic) ncic = i;
        }
    }
    for (i = 0; i < nobs && o_obj + (i + 1) * 24L <= size; i++) {
        const unsigned char *ob = b + o_obj + i * 24L;
        unsigned short type = ube16(ob + 6) & 0xff;
        unsigned long spec = ube32(ob + 12);
        if (type == 33 && blk && spec < ncic) {           /* G_CICON */
            const unsigned char *c = b + blk[spec];
            short w = (short)ube16(c + 22), h = (short)ube16(c + 24), want, best = 0;
            unsigned long nres = ube32(c + 34), sz = (unsigned long)((w + 15) / 16 * 2) * h, r;
            const unsigned char *mono = c + 38, *res = c + 38 + 2 * sz + 12, *bd = NULL, *bm = NULL;
            if (w != 16 || h > 16 || h <= 0) continue;
            want = planes >= 8 ? 8 : planes >= 4 ? 4 : 0;
            for (r = 0; r < nres; r++) {   /* the deepest that fits the screen */
                short pl = (short)ube16(res);
                int sel = ube32(res + 10) != 0;
                if (pl <= want && pl > best && (pl == 4 || pl == 8 || pl == 2)) {
                    best = pl; bd = res + 22; bm = bd + sz * pl;
                }
                res += 22 + sz * pl + sz;
                if (sel) res += sz * pl + sz;
            }
            uicon_add((const char *)mono + 2 * sz, h, mono, mono + sz, best, bd, bm);
        } else if (type == 31) {                          /* G_ICON */
            const unsigned char *ib = b + spec;
            short w, h;
            if (spec + 34 > (unsigned long)size) continue;
            w = (short)ube16(ib + 22); h = (short)ube16(ib + 24);
            if (w != 16 || h > 16 || h <= 0) continue;
            if (ube32(ib + 8) < (unsigned long)size)
                uicon_add((const char *)b + ube32(ib + 8), h, b + ube32(ib + 4), b + ube32(ib), 0, NULL, NULL);
        }
    }
    free(blk);
    free(b);
}

/* appicons = lines (or GMICONS.RSC): next to gomint.cnf, then C:\GEMSYS */
static void uicons_init(void)
{
    static const char *dflt = "GMICONS.RSC";
    short k, n = nappiconfiles ? nappiconfiles : 1;
    for (k = 0; k < n; k++) {
        const char *name = nappiconfiles ? opt_appicons[k] : dflt;
        char p[300];
        long before = nuicons;
        if (strchr(name, ':') || strchr(name, '\\') || strchr(name, '/')) uicons_load(name);
        else {
            snprintf(p, sizeof p, "%s%s", cfg_dir, name);
            ci_resolve(p, sizeof p);
            uicons_load(p);
            if (nuicons == before) {
                snprintf(p, sizeof p, "c:\\gemsys\\%s", name);
                ci_resolve(p, sizeof p);
                uicons_load(p);
            }
        }
    }
}

static void draw_uicon(short i, short x, short y, short nrows)
{
    const UICON *u = &uicons[i];
    short r, c, run;
    for (r = 0; r < nrows && r < 16; r++) {
        unsigned short m = u->mask[r];
        for (c = 0; c < 16; c++) {
            if (!(m & (0x8000 >> c))) continue;
            for (run = 1; c + run < 16 && (m & (0x8000 >> (c + run))) &&
                          u->pen[r][c + run] == u->pen[r][c]; run++) ;
            rect_pen(x + c, y + r, run, 1, u->pen[r][c]);
            c += run - 1;
        }
    }
}

static short art_find(const char *name)
{
    short i;
    for (i = 0; i < ART_NICONS; i++)
        if (!strcasecmp(art_icons[i].name, name)) return i;
    return -1;
}

/* a 16x16 colour icon from gomint_art.h, as runs of equal colour */
static void draw_art_rows(short idx, short x, short y, short nrows)
{
    short r, c, run;
    if (idx >= UICON_BASE && idx < UICON_BASE + nuicons) {
        draw_uicon(idx - UICON_BASE, x, y, nrows);
        return;
    }
    if (idx < 0 || idx >= ART_NICONS) return;
    for (r = 0; r < nrows && r < 16; r++) {
        const char *row = art_icons[idx].rows[r];
        for (c = 0; c < 16; c++) {
            if (row[c] == '.') continue;
            for (run = 1; c + run < 16 && row[c + run] == row[c]; run++) ;
            rect_pen(x + c, y + r, run, 1, art_pen(row[c]));
            c += run - 1;
        }
    }
}

static void draw_art(short idx, short x, short y) { draw_art_rows(idx, x, y, 16); }

/* an icon by name: GoMiNT's own art first, then the resource files.
 * "app" and "terminal" prefer the resource files' *.APP and VT52. */
static short icon_find(const char *name)
{
    short a = -1;
    if (!strcasecmp(name, "app")) a = uicon_find("*.APP");
    else if (!strcasecmp(name, "terminal")) a = uicon_find("VT52");
    if (a < 0) a = art_find(name);
    return a >= 0 ? a : uicon_find(name);
}

/* ---- clock text in the GoMac tray font -------------------------------- */
#ifdef GOMAC_COPY
static const CLKGLYPH *clk_glyph(char ch)
{
    short i;
    for (i = 0; i < CLK_NGLYPHS; i++)
        if (clk_font[i].ch == ch) return &clk_font[i];
    return NULL;
}

static short clock_width(const char *s)
{
    short w = 0;
    for (; *s; s++) {
        const CLKGLYPH *g = clk_glyph(*s);
        if (*s == ' ') { w += CLK_SPACE; continue; }
        if (!g) continue;
        if (*s == ':') w += CLK_COLGAP;
        w += g->w + CLK_GAP;
    }
    return w ? w - CLK_GAP : 0;
}

static void draw_clock_text(const char *s, short x, short y)
{
    for (; *s; s++) {
        const CLKGLYPH *g = clk_glyph(*s);
        if (*s == ' ') { x += CLK_SPACE; continue; }
        if (!g) continue;
        if (*s == ':') x += CLK_COLGAP;
        draw_bits(g->rows, CLK_H, x, y, bar_pen(BC_BLACK));
        x += g->w + CLK_GAP;
    }
}

#else
static short clock_width(const char *s) { return text_width(s); }
#endif

/* ---- tray placeholders --------------------------------------------- */
enum { TR_DRIVE, TR_CPU, TR_MEMORY, TR_NETWORK, TR_N };
static short tray_art[TR_N];
static GRECT r_tslot[TR_N];
#define MEMBAR_W 26
static const short tslot_w[TR_N] = { 16, 16, MEMBAR_W, 16 };
static char  cpu_txt[4] = "???";

/* 3x5 digits for the CPU label */
static const char *const tiny_digits[10][5] = {
    { "###", "#.#", "#.#", "#.#", "###" }, { ".#.", "##.", ".#.", ".#.", "###" },
    { "###", "..#", "###", "#..", "###" }, { "###", "..#", ".##", "..#", "###" },
    { "#.#", "#.#", "###", "..#", "..#" }, { "###", "#..", "###", "..#", "###" },
    { "###", "#..", "###", "#.#", "###" }, { "###", "..#", "..#", ".#.", ".#." },
    { "###", "#.#", "###", "#.#", "###" }, { "###", "#.#", "###", "..#", "###" },
};

static void init_tray(void)
{
    long cpu = -1;
    tray_art[TR_DRIVE]   = art_find("drive");
    tray_art[TR_CPU]     = -1;                   /* drawn as a label */
    tray_art[TR_MEMORY]  = art_find("memory");
    tray_art[TR_NETWORK] = art_find("network");
    if (Getcookie(0x5F435055L /* _CPU */, &cpu) == C_FOUND && cpu >= 0 && cpu < 100)
        snprintf(cpu_txt, sizeof cpu_txt, "0%02ld", cpu % 100);
}

/* CPU chip: 15x15 square like a 68040/060 ceramic package, solid body,
 * off-white digits */
#define CPU_BODY NVDI_RGB(3, 2, 3)                 /* #996699, pen 138 */
static void draw_cpu_label(short x, short y)
{
    short i;
    short rim  = planes >= 8 ? NVDI_RGB(2, 1, 2) : C_BLACK;   /* #663366, pen 95 */
    short body = planes >= 8 ? CPU_BODY : (planes >= 4 ? C_LBLACK : C_BLACK);
    short ink  = planes >= 8 ? 250 : C_WHITE;               /* #F2F2F2 */
    x += 1; y += 1;
    rect_pen(x, y, 15, 15, rim);                  /* 13x13 inside: digits  */
    rect_pen(x + 1, y + 1, 13, 13, body);         /* 11x5 with 1/1 and 4/4 */
    for (i = 0; i < 3 && cpu_txt[i]; i++)
        if (cpu_txt[i] >= '0' && cpu_txt[i] <= '9')
            draw_bits(tiny_digits[cpu_txt[i] - '0'], 5, x + 2 + i * 4, y + 5, ink);
}

/* activity lights: drive light (green on any disk access), network screens */
static short led_off = NVDI_RGB(1, 2, 1);       /* drive LED off */

static short led_pen(int on, short r, short g, short b, short c16)
{
    if (planes >= 8) return on ? NVDI_RGB(r, g, b) : led_off;
    if (planes >= 4) return on ? c16 : C_LBLACK;
    return on ? C_BLACK : C_WHITE;
}

static void draw_mem_bar(short x, short y)
{
    short w = MEMBAR_W, h = 10, pct = mem_pct(st.mem_total, st.mem_free), fw;
    y += 3;
    hl(x, x + w - 2, y, BC_SHADOW);  vl(x, y, y + h - 2, BC_SHADOW);
    hl(x, x + w - 1, y + h - 1, BC_WHITE); vl(x + w - 1, y, y + h - 1, BC_WHITE);
    rect_pen(x + 1, y + 1, w - 2, h - 2, bar_pen(BC_BLACK));
    rect_pen(x + 2, y + 2, w - 4, h - 4, planes >= 8 ? 0 : C_WHITE);
    if (pct < 0) return;
    fw = (short)((long)(w - 4) * pct / 100);
    if (fw < 1 && pct > 0) fw = 1;
    rect_pen(x + 2, y + 2, fw, h - 4,
             planes >= 8 ? (pct >= 90 ? NVDI_RGB(4, 1, 1) : NVDI_RGB(1, 2, 4))
                         : (planes >= 4 ? (pct >= 90 ? C_RED : C_BLUE) : C_BLACK));
}

/* a lit network screen: white on mono, where the screens are black */
static short screen_pen(short r, short g, short b, short c16)
{
    return planes >= 4 ? led_pen(1, r, g, b, c16) : C_WHITE;
}

static void draw_tray_slot(short i)
{
    short x = r_tslot[i].g_x, y = r_tslot[i].g_y;
    switch (i) {
    case TR_CPU:
        draw_cpu_label(x, y);
        break;
    case TR_MEMORY:
        if (st.have_mem) draw_mem_bar(x, y);
        else draw_art(tray_art[i], x + (MEMBAR_W - 16) / 2, y);
        break;
    case TR_DRIVE:
        /* the light: dark green in the art, bright green on read or write */
        draw_art(tray_art[i], x, y);
        if (st.io_led && tray_art[i] >= 0)
            rect_pen(x + 11, y + 6, 2, 2, screen_pen(0, 5, 0, C_GREEN));
        break;
    default:
        /* two monitors: the back (left) screen lights green while packets
         * come in, the front (right) one orange while they go out */
        draw_art(tray_art[i], x, y);
        if (tray_art[i] < 0) break;
        if (st.net_led & 1) rect_pen(x + 3, y + 2, 5, 3, screen_pen(0, 5, 0, C_GREEN));
        if (st.net_led & 2) rect_pen(x + 8, y + 7, 5, 4, screen_pen(5, 3, 0, C_YELLOW));
        break;
    }
}

/* ---- layout ---------------------------------------------------------- */
static GRECT r_quick[16];
static short quick_down = -1;
static short groove2_x = -1;                 /* second groove, or -1 */

static void layout(void)
{
    short x, x2, i, right, avail, each, n;

    r_start.g_x = bx + START_X;
    r_start.g_y = by + BTN_Y;
    r_start.g_w = start_wid();
    r_start.g_h = BTN_H;

    /* after Start: 2 gap, groove (2), 2 gap, grip (3), 4 gap */
    x = r_start.g_x + r_start.g_w + 2 + 2 + 2 + 3 + 4;
    n = quick.n < 16 ? quick.n : 16;
    for (i = 0; i < n; i++) {
        r_quick[i].g_x = x + i * QUICK_STEP;
        r_quick[i].g_y = by + ICON_Y;
        r_quick[i].g_w = r_quick[i].g_h = 16;
    }
    if (n) {
        groove2_x = r_quick[n - 1].g_x + 16 + 2;
        x = groove2_x + 2 + 2 + 3 + 4;
    } else
        groove2_x = -1;

    /* tray, right aligned: icons from +4, 19 apart, 16 px gap, clock, 6 px,
     * then the white edge and 2 px of bar */
    update_clock_text();
    r_tray.g_y = by + BTN_Y;
    r_tray.g_h = BTN_H;
    r_tray.g_w = 4 + 16 + clock_width(clock_txt) + 6 + 1;
    for (i = 0; i < TR_N; i++)
        r_tray.g_w += tslot_w[i] + (i ? TRAY_STEP - 16 : 0);
    right = bx + bw - 2;                     /* exclusive */
    r_tray.g_x = right - r_tray.g_w;
    for (i = 0, x2 = r_tray.g_x + 4; i < TR_N; i++) {
        r_tslot[i].g_x = x2;
        r_tslot[i].g_y = by + ICON_Y;
        r_tslot[i].g_w = tslot_w[i];
        r_tslot[i].g_h = 16;
        x2 += tslot_w[i] + TRAY_STEP - 16;
    }

    /* task buttons fill what is left, up to the tray's groove: all as wide
     * as TASK_MAXW while they fit; when they don't, each is held to what
     * its name needs (icon, text, edges), so only the long names are cut,
     * at the widest cap that still fits everything */
    avail = (r_tray.g_x - 4 - 4) - x;
    if (ntasks) {
        short need[MAX_TASKS], cap = 0, lo = 24, hi = TASK_MAXW;
        for (i = 0; i < ntasks; i++) {
            need[i] = 3 + 18 + text_width(tasks[i].label) + 4 + 1;
            if (need[i] > TASK_MAXW) need[i] = TASK_MAXW;
        }
        int roomy = ntasks * (TASK_MAXW + TASK_GAP) - TASK_GAP <= avail;
        if (!roomy) {
            while (lo <= hi) {               /* widest cap that fits */
                short c = (lo + hi) / 2, tot = -TASK_GAP;
                for (i = 0; i < ntasks; i++) tot += (need[i] < c ? need[i] : c) + TASK_GAP;
                if (tot <= avail) { cap = c; lo = c + 1; } else hi = c - 1;
            }
        }
        each = (avail + TASK_GAP) / ntasks;  /* nothing fits: equal shares */
        for (i = 0; i < ntasks; i++) {
            short w = roomy ? TASK_MAXW
                    : cap ? (need[i] < cap ? need[i] : cap) : each - TASK_GAP;
            r_task[i].g_x = x;
            r_task[i].g_y = by + BTN_Y;
            r_task[i].g_w = w;
            r_task[i].g_h = BTN_H;
            x += w + TASK_GAP;
        }
    }
}

static void update_clock_text(void)
{
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    if (opt_24h)
        snprintf(clock_txt, sizeof clock_txt, "%d:%02d", tm->tm_hour, tm->tm_min);
    else {
        int h = tm->tm_hour % 12;
        snprintf(clock_txt, sizeof clock_txt, "%d:%02d %s",
                 h ? h : 12, tm->tm_min, tm->tm_hour < 12 ? "AM" : "PM");
    }
}

/* "Go!" for the Start button: bold italic with speed stripes, original
 * pixel art, 37 x 10.  '#' = black, '.' = transparent. */
#define GO_W 37
#define GO_H 10
static const char *const go_bits[GO_H] = {
    "..................#####...........###",
    ".................#######..........###",
    "...............###...##..........###.",
    ".......######..###........###....###.",
    "..............###.####..#####...###..",
    "..#########...###.####.###.###...#...",
    ".............###...##.###.###........",
    "......####...###...##.###.###........",
    ".............#######..#####...###....",
    "..............#####....###....###....",
};

/* "Start" is a bitmap (with GOMAC_COPY); other labels are text */
static int start_bitmap(void)
{
#ifdef GOMAC_COPY
    return !strcmp(opt_label, "Start");
#else
    return 0;
#endif
}

static short start_wid(void)
{
    short w;
    if (start_bitmap()) return START_WID;
    if (!strcmp(opt_label, "Go!")) return 21 + GO_W + 5;
    cur_font = &font_normal;
    w = 21 + text_width(opt_label) + 7;
    return w < 36 ? 36 : w > 120 ? 120 : w;
}

static void draw_start(void)
{
    short x = r_start.g_x, y = r_start.g_y, o = start_down ? 1 : 0;

    btn_edge(x, y, r_start.g_w, r_start.g_h, start_down);
    /* leaf at y+2; pressed, its stem's last row would land on the inner
     * bottom edge, so stop one row short */
    draw_art_rows(art_find(strcasecmp(opt_leaf, "sage") ? "leaf" : "leaf-sage"),
                  x + 3 + o, y + 2 + o, 16 - o);
#ifdef GOMAC_COPY
    if (start_bitmap()) {
        draw_bits(start_bits, START_H, x + 21 + o, y + 5 + o, bar_pen(BC_BLACK));
        return;
    }
#endif
    if (!strcmp(opt_label, "Go!")) {         /* the stylised one */
        draw_bits(go_bits, GO_H, x + 20 + o, y + (BTN_H - GO_H) / 2 + o, bar_pen(BC_BLACK));
        return;
    }
    cur_font = &font_normal;
    gtext(x + 21 + o, y + (BTN_H - hchar) / 2 + o, opt_label, C_BLACK, 1);
}

static void draw_task(short i)
{
    const GRECT *r = &r_task[i];
    int down = (tasks[i].id == active_id && !tasks[i].hidden) || i == dd_flash;
    short o = down ? 1 : 0, tx;

    if (r->g_w < 8) return;
    btn_edge(r->g_x, r->g_y, r->g_w, r->g_h, down);
    tx = r->g_x + 3 + o;
    if (r->g_w >= 24) {
        draw_art(tasks[i].icon >= 0 ? tasks[i].icon : icon_find("app"), tx, r->g_y + 1 + o);
        tx += 18;
    }
    gtext_fit(tx, r->g_y + (r->g_h - hchar) / 2 + o, tasks[i].label,
              r->g_x + r->g_w - 4 - tx,
              tasks[i].hidden ? C_LBLACK : C_BLACK, 0);
}

static void draw_bar(void)
{
    short i, n = quick.n < 16 ? quick.n : 16;

    /* body */
    rect_pen(bx, by + 2, bw, bh - 2, bar_pen(BC_FACE));
    hl(bx, bx + bw - 1, opt_top ? by + bh - 1 : by, BC_BLACK);
    hl(bx, bx + bw - 1, opt_top ? by : by + 1, BC_HI);

    draw_start();
    groove(r_start.g_x + r_start.g_w + 2);
    grip(r_start.g_x + r_start.g_w + 2 + 2 + 2);

    for (i = 0; i < n; i++) {
        if (i == quick_down)
            btn_edge(r_quick[i].g_x - 2, by + BTN_Y, 20, BTN_H, 1);
        draw_art(quick.it[i].icon, r_quick[i].g_x + (i == quick_down),
                 r_quick[i].g_y + (i == quick_down));
    }
    if (groove2_x >= 0) {
        groove(groove2_x);
        grip(groove2_x + 4);
    }

    for (i = 0; i < ntasks; i++) draw_task(i);

    /* tray: groove, then a 1 px well (#777 top-left, white bottom-right) */
    groove(r_tray.g_x - 4);
    hl(r_tray.g_x, r_tray.g_x + r_tray.g_w - 2, r_tray.g_y, BC_SHADOW);
    vl(r_tray.g_x, r_tray.g_y, r_tray.g_y + r_tray.g_h - 2, BC_SHADOW);
    hl(r_tray.g_x, r_tray.g_x + r_tray.g_w - 1, r_tray.g_y + r_tray.g_h - 1, BC_WHITE);
    vl(r_tray.g_x + r_tray.g_w - 1, r_tray.g_y, r_tray.g_y + r_tray.g_h - 1, BC_WHITE);

    for (i = 0; i < TR_N; i++) draw_tray_slot(i);

#ifdef GOMAC_COPY
    draw_clock_text(clock_txt, r_tray.g_x + r_tray.g_w - 1 - 6 - clock_width(clock_txt),
                    by + 9);
#else
    gtext(r_tray.g_x + r_tray.g_w - 7 - text_width(clock_txt),
          r_tray.g_y + (BTN_H - hchar) / 2, clock_txt, C_BLACK, 0);
#endif
}

static void redraw(const GRECT *area)
{
    GRECT r, scr;
    short clip[4];

    if (win < 0) return;
    scr.g_x = scr.g_y = 0; scr.g_w = scr_w; scr.g_h = scr_h;

    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get(win, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w > 0 && r.g_h > 0) {
        if (clip_rect(area, &r) && clip_rect(&scr, &r)) {
            clip[0] = r.g_x; clip[1] = r.g_y;
            clip[2] = r.g_x + r.g_w - 1; clip[3] = r.g_y + r.g_h - 1;
            set_clip(1, clip);
            draw_bar();
        }
        wind_get(win, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
    set_clip(0, clip);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

static void redraw_all(void)
{
    GRECT r;
    r.g_x = bx; r.g_y = by; r.g_w = bw; r.g_h = bh;
    layout();
    redraw(&r);
}

/* one tray slot only. The activity lights change up to four times a
 * second; redrawing the whole bar for each change cost CPU and held the
 * screen (BEG_UPDATE, mouse off) long enough to lose quick clicks. */
static void redraw_slot(short i)
{
    const GRECT *area = &r_tslot[i];
    GRECT r, scr;
    short clip[4], mx, my, mb, ks, hide;

    if (win < 0 || bar_hidden) return;
    scr.g_x = scr.g_y = 0; scr.g_w = scr_w; scr.g_h = scr_h;
    graf_mkstate(&mx, &my, &mb, &ks);        /* hide the mouse only if near */
    hide = mx + 16 >= area->g_x && mx - 16 < area->g_x + area->g_w &&
           my + 16 >= area->g_y && my - 16 < area->g_y + area->g_h;

    wind_update(BEG_UPDATE);
    if (hide) graf_mouse(M_OFF, NULL);
    wind_get(win, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w > 0 && r.g_h > 0) {
        if (clip_rect(area, &r) && clip_rect(&scr, &r)) {
            clip[0] = r.g_x; clip[1] = r.g_y;
            clip[2] = r.g_x + r.g_w - 1; clip[3] = r.g_y + r.g_h - 1;
            set_clip(1, clip);
            rect_pen(area->g_x, area->g_y, area->g_w, area->g_h, bar_pen(BC_FACE));
            draw_tray_slot(i);
        }
        wind_get(win, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
    set_clip(0, clip);
    if (hide) graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

/* ======================================================================
 * actions
 * ==================================================================== */
static void av_init(void)
{
    const char *names[] = { getenv("AVSERVER"), "DESKTOP", "THING", "JINNEE",
                            "GEMINI", "MAGXDESK", NULL };
    short i, msg[8];

    for (i = 0; i < (short)(sizeof names / sizeof *names) && av_id < 0; i++) {
        char n[9];
        short k, id;
        if (!names[i]) continue;
        memset(n, ' ', 8); n[8] = 0;
        for (k = 0; k < 8 && names[i][k]; k++) n[k] = toupper((unsigned char)names[i][k]);
        id = appl_find(n);
        if (id >= 0 && id != ap_id) av_id = id;
    }
    if (av_id < 0) return;

    if (!(av_buf = shared_alloc(1024))) { av_id = -1; return; }

    strcpy(av_buf + 1000, "GOMINT  ");
    memset(msg, 0, sizeof msg);
    msg[0] = AV_PROTOKOLL; msg[1] = ap_id; msg[3] = 0;
    msg[6] = (short)((long)(av_buf + 1000) >> 16);
    msg[7] = (short)(long)(av_buf + 1000);
    appl_write(av_id, 16, msg);
}

static void av_path(const char *src, char *dst, size_t n)
{
    size_t i;
    for (i = 0; i + 1 < n && src[i]; i++) dst[i] = src[i] == '/' ? '\\' : src[i];
    dst[i] = 0;
}

static int av_send(short what, const char *path, const char *extra)
{
    short msg[8];
    if (av_id < 0) {
        form_alert(1, "[1][No desktop with AV support|is running, so GoMiNT can't|"
                      "open documents or folders.][ OK ]");
        return 0;
    }
    av_path(path, av_buf, 480);
    av_path(extra ? extra : "", av_buf + 500, 480);
    memset(msg, 0, sizeof msg);
    msg[0] = what; msg[1] = ap_id;
    msg[3] = (short)((long)av_buf >> 16);
    msg[4] = (short)(long)av_buf;
    msg[5] = (short)((long)(av_buf + 500) >> 16);
    msg[6] = (short)(long)(av_buf + 500);
    if (what == AV_XWIND) { strcpy(av_buf + 500, "*"); msg[7] = 0; }
    return appl_write(av_id, 16, msg);
}

#ifndef VA_START
#define VA_START 0x4711
#endif
#define VA_DRAGACCWIND 0x4725
#define AV_STARTED     0x4738
#define DD_MAXARGS     8192                 /* dropped file names, quoted */

/* the AES id of a running copy of program path, or -1 */
static short running_id(const char *path)
{
    char n[9];
    const char *b = base_name(path);
    short k, id;
    memset(n, ' ', 8); n[8] = 0;
    for (k = 0; k < 8 && b[k] && b[k] != '.'; k++) n[k] = toupper((unsigned char)b[k]);
    id = appl_find(n);
    return id == ap_id ? -1 : id;
}

/* VA_START: hand a command line to a program that's already running, the
 * way a desktop does (TosWin2 opens a new shell window for "-l") */
static int va_start(short id, const char *args)
{
    static char *buf;
    short msg[8];
    if (!buf && !(buf = shared_alloc(DD_MAXARGS))) return 0;
    strncpy(buf, args, DD_MAXARGS - 1); buf[DD_MAXARGS - 1] = 0;
    memset(msg, 0, sizeof msg);
    msg[0] = VA_START; msg[1] = ap_id;
    msg[3] = (short)((long)buf >> 16);
    msg[4] = (short)(long)buf;
    return appl_write(id, 16, msg);
}

static void bring_front(short id);

/* the next name on a dropped command line, without its quotes; 0: no more.
 * Names with spaces are in single quotes, a quote inside is doubled. */
static int dd_next(const char **pp, char *out, size_t n)
{
    const char *a = *pp;
    size_t k = 0;
    while (*a == ' ') a++;
    if (!*a) return 0;
    if (*a == '\'') {
        for (a++; *a; a++) {
            if (*a == '\'') { if (a[1] != '\'') { a++; break; } a++; }
            if (k + 1 < n) out[k++] = *a;
        }
    } else
        for (; *a && *a != ' '; a++) if (k + 1 < n) out[k++] = *a;
    out[k] = 0;
    *pp = a;
    return 1;
}

/* remember dropped files under Documents; app: the program, if known */
static void dd_docs(const char *args, const char *app)
{
    char name[256];
    while (dd_next(&args, name, sizeof name))
        if (doc_arg(name)) add_doc(name, app);
}

/* our environment plus ARGV, the MiNT way to pass names with spaces and
 * long command lines: "ARGV=", then each argument, all 0-terminated.
 * (XaAES can build one itself, but loses quoted names.) */
static char *argv_env(const char *prog, const char *args)
{
    extern char **environ;
    char **e, *env, *p;
    size_t len = 6 + strlen(prog) + 1 + strlen(args) + 3;

    for (e = environ; e && *e; e++) len += strlen(*e) + 1;
    if (!(env = p = malloc(len))) return NULL;
    for (e = environ; e && *e; e++)
        if (strncmp(*e, "ARGV=", 5)) { strcpy(p, *e); p += strlen(p) + 1; }
    strcpy(p, "ARGV="); p += 6;
    strcpy(p, prog);    p += strlen(p) + 1;
    while (dd_next(&args, p, env + len - p - 1)) p += strlen(p) + 1;
    *p = 0;
    return env;
}

/* drop: files dropped on the program's icon, in place of its own arguments */
static void launch_with(const MITEM *it, const char *drop)
{
    char tail[128], olddir[256], dir[256], *p;
    size_t len;
    const char *args = drop ? drop : it->args;
    char *env = NULL;
    int   acc, ok;
    short id;

    /* already running: pass the arguments on (VA_START), or just bring it
     * to the front; a second copy of a GEM program is rarely wanted */
    if ((id = running_id(it->path)) >= 0) {
        if (args && *args) va_start(id, args);
        bring_front(id);
        add_recent(it);
        if (drop) dd_docs(drop, it->path);
        else if (doc_arg(it->args)) add_doc(it->args, it->path);
        return;
    }

    len = args ? strlen(args) : 0;
    if (drop && (len > 124 || strchr(drop, '\'')) && (env = argv_env(it->path, drop)) != NULL) {
        tail[0] = 0x7f; tail[1] = 0;         /* "look in ARGV" */
    } else {
        if (len > 124) len = 124;
        tail[0] = (char)len;
        if (len) memcpy(tail + 1, args, len);
        tail[len + 1] = 0;
    }

    /* most GEM programs expect to start in their own folder */
    olddir[0] = 0;
    getcwd(olddir, sizeof olddir);
    strncpy(dir, it->path, sizeof dir - 1);
    dir[sizeof dir - 1] = 0;
    p = (char *)base_name(dir);
    if (p > dir) { p[-1] = 0; if (*dir) chdir(dir); }

    len = strlen(it->path);
    acc = len > 4 && (!strcasecmp(it->path + len - 4, ".ACC") ||
                      !strcasecmp(it->path + len - 4, ".ACX"));
#ifdef SHOTS
    {   /* test builds: record each launch in C:\gomint\launch.log */
        FILE *lf = fopen("c:\\gomint\\launch.log", "a");
        if (lf) {
            fprintf(lf, "path=%s args=%s cwd=%s attrib=%ld running=%d\n", it->path,
                    args ? args : "", dir, (long)Fattrib(it->path, 0, 0),
                    running_id(it->path));
            fclose(lf);
        }
    }
#endif
    if (env) {
        SHELW sw;
        memset(&sw, 0, sizeof sw);
        sw.newcmd = it->path;
        sw.env = env;
        ok = shel_write((acc ? SWM_LAUNCHACC : SWM_LAUNCH) | SW_ENVIRON, 1, 0, (char *)&sw, tail);
        free(env);
    } else
        ok = shel_write(acc ? SWM_LAUNCHACC : SWM_LAUNCH, 1, 0, it->path, tail);
    if (!ok) {
        char alert[200];
        snprintf(alert, sizeof alert, "[3][GoMiNT could not start| %.30s][ OK ]",
                 base_name(it->path));
        form_alert(1, alert);
    } else {
        add_recent(it);
        if (drop) dd_docs(drop, it->path);
        else if (doc_arg(it->args)) add_doc(it->args, it->path);
    }
    if (olddir[0]) chdir(olddir);
}

static void launch(const MITEM *it) { launch_with(it, NULL); }

static void bring_front(short id) { appl_control(id, APC_SHOW, NULL); appl_control(id, APC_TOP, NULL); }
static void hide_app(short id)    { appl_control(id, APC_HIDE, NULL); }
static void hide_others(short id) { if (id >= 0) appl_control(id, APC_HIDENOT, NULL); }

/* ======================================================================
 * drag and drop: files dropped on the bar from a desktop
 *
 * A desktop (Thing, jinnee, TeraDesk) drops files on another program's
 * window with the GEM drag & drop protocol: it sends AP_DRAGDROP with the
 * mouse position and the name of a pipe, U:\PIPE\DRAGDROP.xx, and offers
 * the files there as "ARGS", a command line with names that hold spaces in
 * single quotes.  Some desktops fall back to VA_START or VA_DRAGACCWIND.
 *   - on a task button: the files go to that program (VA_START), which
 *     then comes to the front;
 *   - on a quick launch icon for a program: it starts with the files, or
 *     gets them if it is already running.
 * Anywhere else the drop is refused, so the desktop can tell.
 * ==================================================================== */
#define AP_DRAGDROP 63
#define DD_OK   0
#define DD_NAK  1
#define DD_EXT  2

/* what is at x,y: 1 = task button *i, 2 = quick launch program *i, 0 none */
static int dd_target(short x, short y, short *i)
{
    for (*i = 0; *i < ntasks; (*i)++)
        if (in_rect(x, y, &r_task[*i])) return 1;
    for (*i = 0; *i < quick.n && *i < 16; (*i)++)
        if (in_rect(x, y, &r_quick[*i]))
            return quick.it[*i].kind == K_RUN && quick.it[*i].path ? 2 : 0;
    return 0;
}

static void dd_deliver(int what, short i, char *args)
{
    while (*args == ' ') args++;
    if (!*args) return;
    if (what == 1) {
        short id = tasks[i].id;
        dd_flash = i; redraw_all();
        va_start(id, args);
        bring_front(id);
        active_id = id;
        dd_docs(args, NULL);
        evnt_timer(120L);
        dd_flash = -1;
        scan_tasks();
        redraw_all();
    } else if (what == 2) {
        MITEM it = quick.it[i];
        quick_down = i; redraw_all();
        evnt_timer(120L);
        quick_down = -1; redraw_all();
        launch_with(&it, args);
    }
}

/* read exactly n bytes from the pipe; a desktop that stops answering must
 * not hang the bar, so wait at most 3 s for each part */
static int dd_read(short fd, void *buf, long n)
{
    char *p = buf;
    while (n > 0) {
        long got, ready = 1L << fd;
        if (Fselect(3000, &ready, 0L, 0L) <= 0) return 0;
        got = Fread(fd, n, p);
        if (got <= 0) return 0;
        p += got; n -= got;
    }
    return 1;
}

static char dd_data[DD_MAXARGS];

static void dd_receive(const short *msg)
{
    char pipe[] = "U:\\PIPE\\DRAGDROP.AA", exts[32], hdr[128], c;
    void (*old)(int);
    short fd, tries, i;
    int what = dd_target(msg[4], msg[5], &i), got = 0;
    long fdl;

    pipe[17] = (char)(msg[7] >> 8);
    pipe[18] = (char)msg[7];
    if ((fdl = Fopen(pipe, 2)) < 0) return;
    fd = (short)fdl;
    old = signal(SIGPIPE, SIG_IGN);      /* the desktop may hang up first */

    if (!what) {                         /* not on a button: no thanks */
        c = DD_NAK;
        Fwrite(fd, 1, &c);
    } else {
        c = DD_OK;
        memset(exts, 0, sizeof exts);
        memcpy(exts, "ARGS", 4);         /* the only kind we take */
        Fwrite(fd, 1, &c);
        Fwrite(fd, sizeof exts, exts);
        for (tries = 0; tries < 8 && !got; tries++) {
            unsigned short hlen;
            long dlen;
            if (!dd_read(fd, &hlen, 2) || hlen < 9) break;
            if (!dd_read(fd, hdr, hlen > sizeof hdr ? (long)sizeof hdr : hlen)) break;
            if (hlen > sizeof hdr) {     /* skip the rest of a long header */
                long left = hlen - (long)sizeof hdr;
                char skip[64];
                while (left > 0) {
                    long k = left > (long)sizeof skip ? (long)sizeof skip : left;
                    if (!dd_read(fd, skip, k)) break;
                    left -= k;
                }
            }
            memcpy(&dlen, hdr + 4, 4);
            if (memcmp(hdr, "ARGS", 4) || dlen <= 0 || dlen >= DD_MAXARGS) {
                c = DD_EXT;              /* offer something else */
                Fwrite(fd, 1, &c);
                continue;
            }
            c = DD_OK;
            Fwrite(fd, 1, &c);
            if (!dd_read(fd, dd_data, dlen)) break;
            dd_data[dlen] = 0;
            got = 1;
        }
    }
    Fclose(fd);
    signal(SIGPIPE, old);
    if (got) dd_deliver(what, i, dd_data);
}

/* the AV way: a command line in program from's memory, dropped at x,y */
static void dd_av(short from, const char *args, short x, short y)
{
    short i;
    int what = dd_target(x, y, &i), got;
    if (!what || !args) return;
    got = get_foreign(args, dd_data, sizeof dd_data);
    if (got == 1) dd_deliver(what, i, dd_data);
    else if (got < 0) {
        char label[LABEL_LEN], a[240];
        short k;
        strcpy(label, "A program");
        for (k = 0; k < ntasks; k++)
            if (tasks[k].id == from) strcpy(label, tasks[k].label);
        snprintf(a, sizeof a, "[1][%.24s dropped files, but|GoMiNT may not read their names:|"
                 "they are in protected memory.|Setting that program's Readable|"
                 "flag can help.][ OK ]", label);
        form_alert(1, a);
    }
}

static void show_all(void)
{
    short i;
    for (i = 0; i < ntasks; i++)
        if (tasks[i].hidden) appl_control(tasks[i].id, APC_SHOW, NULL);
}

static void quit_app(short id)
{
    short msg[8];
    memset(msg, 0, sizeof msg);
    msg[0] = AP_TERM; msg[1] = ap_id; msg[5] = AP_TERM;
    appl_write(id, 16, msg);
}

static short task_index(short id)
{
    short i;
    for (i = 0; i < ntasks; i++) if (tasks[i].id == id) return i;
    return -1;
}

/* Kill: SIGKILL to the program's process, for one that hangs.  The AES
 * gives the MiNT pid of an AES id (appl_find 0xFFFE; XaAES uses the pid
 * as the AES id anyway) */
static void kill_app(short id)
{
    short i = task_index(id);
    long pid = appl_find((const char *)(0xFFFE0000UL | (unsigned short)id));
    char a[120];
    if (pid <= 1 || pid == Pgetpid() || Pkill((short)pid, SIGKILL) < 0) {
        snprintf(a, sizeof a, "[3][GoMiNT could not stop|%.24s.][ OK ]", i >= 0 ? tasks[i].label : "it");
        form_alert(1, a);
    }
}

static int cfg_write_keys(const char *const *keys, const char *const *vals, short n, int keep_bak);
static short swin;

/* Do not show: no task button for this program from now on (noshow =) */
static void no_show(short id)
{
    const char *key = "noshow", *val = opt_noshow;
    short i = task_index(id);
    char a[160];
    if (i < 0) return;
    if (strlen(opt_noshow) + strlen(tasks[i].name) + 2 > sizeof opt_noshow) {
        form_alert(1, "[1][The list of hidden|programs is full.][ OK ]");
        return;
    }
    if (*opt_noshow) strcat(opt_noshow, ";");
    strcat(opt_noshow, tasks[i].name);
    if (!cfg_write_keys(&key, &val, 1, 0))
        form_alert(1, "[3][GoMiNT could not save|this in gomint.cnf.][ OK ]");
    snprintf(a, sizeof a, "[1][%s now has no task|button. To bring it back:|GoMiNT Settings, GoMiNT|"
             "tab, Hidden programs.][ OK ]", tasks[i].name);
    form_alert(1, a);
}

static void reserve_desk(int on);
static int workarea_ok(void);
static void bar_place(int hide);

/* Hide automatically, from the bar's menu: now and in gomint.cnf */
static void toggle_autohide(void)
{
    const char *key = "autohide", *val;
    opt_autohide = !opt_autohide;
    val = opt_autohide ? "1" : "0";
    if (!cfg_write_keys(&key, &val, 1, 0))
        form_alert(1, "[3][GoMiNT could not save|this in gomint.cnf.][ OK ]");
    if (opt_autohide) {
        reserve_desk(0);                     /* windows may use the whole screen */
        hide_ticks = HIDE_TICKS;             /* gone after the delay */
    } else {
        if (bar_hidden) bar_place(0);
        hide_ticks = 0;
        reserve_desk(1);
    }
}

/* ---- Shut Down / Restart -------------------------------------------------
 * 1. shel_write(SWM_SHUTDOWN) makes the AES send AP_TERM to every other
 *    application, so each one can save its work (and ask the user).
 * 2. GoMiNT waits, once a second, until no applications are left.  If none
 *    quits for SD_STALL seconds, it asks: wait longer, go ahead, or cancel.
 *    (XaAES never sends SHUT_COMPLETED, so we can't wait for that.)
 * 3. Shutdown() in the kernel: SIGTERM to the remaining processes, close
 *    all files, sync and unmount the file systems, then power off (halt if
 *    the hardware can't) or reboot.  Only root may do this. */
#define SHUT_POWER  0                     /* kernel Shutdown() modes */
#define SHUT_BOOT   1
#define SHUT_COLD   2
#define SD_STALL   15                     /* seconds without progress */

static short sd_left = -1, sd_wait;      /* apps last seen, seconds stalled */
#ifdef SHOTS
static short shot_force;                  /* test builds: skip the stall alert */
#endif

/* applications still running; accessories and the AES don't count */
static short apps_left(char *names, short size)
{
    short n = 0, type, id, mode = APP_FIRST;
    char  name[NAME_LEN + 8];
    if (names) *names = 0;
    while (appl_search(mode, name, &type, &id)) {
        mode = APP_NEXT;
        if (id == ap_id || (type & (APP_SYSTEM | APP_ACCESSORY))) continue;
        name[NAME_LEN - 1] = 0;
        if (!*trim(name) || !strcasecmp(trim(name), "XASYS") || !strcasecmp(trim(name), "XAAES"))
            continue;
        if (names && strlen(names) + strlen(trim(name)) + 3 < (size_t)size) {
            if (*names) strcat(names, ", ");
            strcat(names, trim(name));
        }
        n++;
    }
    return n;
}

/* the point of no return: GoMiNT saves its own state, then the kernel
 * stops everything and turns off or restarts the machine */
static void power_down(void)
{
    long r;
    char a[160];
    save_recent();
    Sync();
    r = Shutdown((long)shutdown_mode);       /* returns only on failure */
    snprintf(a, sizeof a, "[3][MiNT refused to %s (error %ld).|"
             "Only root may shut the|system down.][ OK ]",
             shutdown_mode == SHUT_POWER ? "shut down" : "restart", r);
    shutdown_mode = -1;
    sd_left = -1;
    form_alert(1, a);
}

static void begin_shutdown(short mode)
{
    shutdown_mode = mode;
    sd_wait = 0;
    sd_left = apps_left(NULL, 0);
    if (sd_left == 0) { power_down(); return; }
    if (!shel_write(SWM_SHUTDOWN, 0, 2, NULL, NULL)   /* full shutdown */) {
        shutdown_mode = -1; sd_left = -1;
        form_alert(1, "[3][The AES refused to ask the|applications to quit.|"
                      "Shut down cancelled.][ OK ]");
    }
}

/* once a second while shutting down */
static void shutdown_tick(void)
{
    char names[96], a[200];
    short n, r;
    if (shutdown_mode < 0) return;
    n = apps_left(names, sizeof names);
    if (n == 0) { power_down(); return; }
    if (n < sd_left) sd_wait = 0;            /* progress: keep waiting */
    sd_left = n;
    if (++sd_wait < SD_STALL) return;
#ifdef SHOTS
    if (shot_force) { power_down(); return; }   /* test: answer "go ahead" */
#endif
    snprintf(a, sizeof a, "[2][%s did not quit:|%.30s%s|"
             "Unsaved work in %s will be lost.]"
             "[Wait|%s|Cancel]", n == 1 ? "This application" : "These applications",
             names, strlen(names) > 30 ? "..." : "", n == 1 ? "it" : "them",
             shutdown_mode == SHUT_POWER ? "Shut Down" : "Restart");
    r = form_alert(1, a);
    if (r == 1) sd_wait = 0;
    else if (r == 2) power_down();
    else { shutdown_mode = -1; sd_left = -1; }
}

static void shut_down(void)
{
    short r, d, ks;
    if (shutdown_mode >= 0) return;          /* already under way */
    r = form_alert(1, "[2][Shut down the computer?|"
                      "All applications will be asked|to quit first, "
                      "so they can|save their work.]"
                      "[Shut Down|Restart|Cancel]");
    if (r == 3) return;
    graf_mkstate(&d, &d, &d, &ks);           /* Shift + Restart: cold boot */
    begin_shutdown(r == 1 ? SHUT_POWER : (ks & 3) ? SHUT_COLD : SHUT_BOOT);
}

/* ======================================================================
 * Settings window: build the Start menu
 * ----------------------------------------------------------------------
 * The window edits copies of the Start menu ([Start]) and its sections
 * ([Name] groups).  The outline shows the Start menu with the sections it
 * opens indented below their entries (click the triangle to open one).
 * New items go after the selected one, or into the selected section when
 * that is open.  Save writes the menu back into gomint.cnf - only the
 * [Start]/[Name] sections and item = lines; every other line is kept -
 * and the new menu is used straight away.
 * ==================================================================== */
#define S_MAXROWS 200
#define S_ROW     ITEM_H
#define S_M       8                  /* margin */
#define S_LISTW   330
#define S_SBW     14                 /* scroll bar */
#define S_BTNW    112
#define S_INDENT  14

typedef struct { short sec, idx, depth; } SROW;   /* sec -1: [Start] */

enum { SB_PROG, SB_DOC, SB_FOLDER, SB_SECTION, SB_BUILTIN, SB_SEP,
       SB_RENAME, SB_REMOVE, SB_UP, SB_DOWN, SB_CANCEL, SB_SAVE, SB_N };
static const char *const s_btn_label[SB_N] = {
    "Add Program...", "Add Document...", "Add Folder...", "New Section",
    "Add Built-in", "Add Separator", "Rename...", "Remove", "Move Up",
    "Move Down", "Cancel", "Save"
};

static short swin = -1;

static void s_text(short x, short y, const char *t, short c, int bold)
{
    (void)bold;
    font_draw(x, y, t, (short)strlen(t), pen(c));
}

static GRECT swork, s_list_r, s_btn[SB_N], s_status_r;
static MLIST s_start;
static GROUP s_groups[MAX_GROUPS];
static short s_ngroups;
static char  s_open[MAX_GROUPS];
static SROW  srows[S_MAXROWS];
static short nsrows, s_sel = -1, s_top, s_dirty;
static short s_vis = 14;                 /* rows visible in the outline */
static char  s_title[] = " GoMiNT Settings ";
static char  s_lastdir[256] = "C:\\*.*";

static const struct { const char *label, *kw; short icon; } s_builtins[] = {
    { "Drives",             "#drives",     IC_DRIVE  },
    { "Documents",          "#documents",  IC_DOC    },
    { "Recent Apps",        "#apps",       IC_RECENT },
    { "Hide Others",        "#hideothers", IC_NONE   },
    { "Show All",           "#showall",    IC_NONE   },
    { "GoMiNT Settings...", "#settings",   IC_GEAR   },
    { "About GoMiNT...",    "#about",      IC_INFO   },
    { "Task Manager...",    "#taskman",    IC_TASKMAN },
    { "Quit GoMiNT",        "#quit",       IC_NONE   },
    { "Shut Down...",       "#shutdown",   IC_SHUT   },
};
#define S_NBUILTIN ((short)(sizeof s_builtins / sizeof *s_builtins))

static MLIST *s_list(short sec) { return sec < 0 ? &s_start : &s_groups[sec].list; }

static short s_group(const char *name)
{
    short i;
    if (!name) return -1;
    for (i = 0; i < s_ngroups; i++)
        if (!strcasecmp(s_groups[i].name, name)) return i;
    return -1;
}

static void ml_copy(MLIST *dst, const MLIST *src)
{
    short i;
    memset(dst, 0, sizeof *dst);
    for (i = 0; i < src->n; i++) {
        MITEM *it = ml_add(dst, src->it[i].label, src->it[i].kind, src->it[i].icon);
        if (!it) break;
        it->action = src->it[i].action;
        it->path = xstrdup(src->it[i].path);
        it->args = xstrdup(src->it[i].args);
    }
}

/* put *it (its strings now owned by m) at position pos of m */
static int ml_insert(MLIST *m, short pos, const MITEM *it)
{
    if (!ml_add(m, "", 0, 0)) return 0;
    if (pos < 0 || pos > m->n - 1) pos = m->n - 1;
    memmove(&m->it[pos + 1], &m->it[pos], (m->n - 1 - pos) * sizeof(MITEM));
    m->it[pos] = *it;
    return 1;
}

static void ml_take(MLIST *m, short pos, MITEM *out)
{
    *out = m->it[pos];
    memmove(&m->it[pos], &m->it[pos + 1], (m->n - pos - 1) * sizeof(MITEM));
    m->n--;
}

/* ---- config file pages: mint.cnf, xaaes.cnf, ... ------------------------
 * Every CNF\*.CAT next to gomint.cnf adds a page to the settings window.
 * A catalog names a config file and the options GoMiNT knows in it (see
 * CNF\MINT.CAT).  The file is kept as lines; an option is "on" when a line
 * sets it, "off" when that line is commented out with # or missing.  A
 * yes/no option's box shows its value.  Lines no option covers are listed
 * under "Other lines".  Saving writes the lines back (comments, order and
 * unknown lines untouched) and keeps the old file as .BAK. */
#define CP_MAX     6
#define CP_MAXOPT  96
#define CP_MAXSEC  16
#define CP_MAXLINE 1200
#define CP_MAXROWS 400
#define CP_BOX     11                    /* checkbox */

enum { CT_BOOL, CT_NUM, CT_CHOICE, CT_TEXT, CT_PATH, CT_DRIVES, CT_SELF, CT_LIST };
enum { CR_HEAD, CR_OPT, CR_LINE };

typedef struct {
    char *key, *def, *label, *help, *choices;
    char on[8], off[8];
    long lo, hi;
    char type, sec;
} COPT;

typedef struct {
    char title[16], files[300], path[256], insert[100], other[300];
    char found, spaced, crlf, dirty, self;    /* self: gomint.cnf */
    char *sec[CP_MAXSEC];
    short nsec;
    COPT opt[CP_MAXOPT];
    short nopt;
    char *line[CP_MAXLINE];
    short nline;
    short sel, top;
} CPAGE;

typedef struct { char kind; short ref; } CROW;   /* head ref: section, -1 Other */

static CPAGE *cpage[CP_MAX];
static short ncpage, s_page;             /* s_page 0: Start menu */
static CROW  crow[CP_MAXROWS];
static short ncrow, cp_restart;
#ifdef SHOTS
static short cp_quiet;                   /* test builds: no restart question */
#endif

static CPAGE *cp_cur(void) { return s_page > 0 && s_page <= ncpage ? cpage[s_page - 1] : NULL; }

/* is word in the ';' separated list? (case ignored) */
static int cp_inlist(const char *list, const char *word)
{
    size_t n = strlen(word);
    while (*list) {
        const char *e = strchr(list, ';');
        size_t l = e ? (size_t)(e - list) : strlen(list);
        while (l && *list == ' ') { list++; l--; }
        while (l && list[l - 1] == ' ') l--;
        if (l == n && !strncasecmp(list, word, n)) return 1;
        if (!e) break;
        list = e + 1;
    }
    return 0;
}

#define CP_ID(c) (isalnum((unsigned char)(c)) || (c) == '_')

/* what a line holds: 0 nothing GoMiNT edits (blank, prose comment),
 * 1 "key = value", 2 "command args"; *off: commented out with # */
static int cp_parse(const char *s, int *off, char *key, size_t kn, const char **val)
{
    const char *e;
    size_t k = 0;
    *off = 0; *val = ""; *key = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '#') { *off = 1; s++; }
    if (!CP_ID(*s)) return 0;
    while (CP_ID(*s) && k < kn - 1) key[k++] = *s++;
    key[k] = 0;
    if (CP_ID(*s)) return 0;
    e = s;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '=') {
        s++;
        while (*s == ' ' || *s == '\t') s++;
        *val = s;
        return 1;
    }
    if (*s && s == e) return 0;              /* "word:" and such */
    *val = s;
    return 2;
}

/* a value without a trailing "# comment", trimmed */
static void cp_value(const char *val, char *out, size_t n)
{
    char *h, *t;
    snprintf(out, n, "%s", val);
    for (h = out; (h = strchr(h, '#')) != NULL; h++)
        if (h > out && (h[-1] == ' ' || h[-1] == '\t')) { *h = 0; break; }
    t = trim(out);
    memmove(out, t, strlen(t) + 1);
}

static short cp_opt(const CPAGE *p, const char *key)
{
    short o;
    for (o = 0; o < p->nopt; o++)
        if (!strcasecmp(p->opt[o].key, key)) return o;
    return -1;
}

/* the last line that sets option o, and the first that has it commented out */
static void cp_find(const CPAGE *p, short o, short *act, short *com)
{
    short i;
    int off;
    char key[32];
    const char *v;
    *act = *com = -1;
    for (i = 0; i < p->nline; i++)
        if (cp_parse(p->line[i], &off, key, sizeof key, &v) == 1 &&
            !strcasecmp(key, p->opt[o].key)) {
            if (!off) *act = i;
            else if (*com < 0) *com = i;
        }
}

static int cp_get(const CPAGE *p, short o, char *out, size_t n)
{
    short a, c;
    int off;
    char key[32];
    const char *v;
    cp_find(p, o, &a, &c);
    *out = 0;
    if (a < 0) return 0;
    cp_parse(p->line[a], &off, key, sizeof key, &v);
    cp_value(v, out, n);
    return 1;
}

static int cp_truthy(const char *v)
{
    return !strcasecmp(v, "yes") || !strcasecmp(v, "y") || !strcasecmp(v, "true") ||
           !strcasecmp(v, "on") || strtol(v, NULL, 0) != 0;
}

static int cp_self_on(const CPAGE *p, short o);

/* the box: a yes/no option's value, else whether the file sets it */
static int cp_is_on(const CPAGE *p, short o)
{
    char v[200];
    int set;
    if (p->opt[o].type == CT_SELF) return cp_self_on(p, o);
    set = cp_get(p, o, v, sizeof v);
    if (p->opt[o].type == CT_BOOL) return cp_truthy(set ? v : p->opt[o].def);
    return set;
}

/* "self KEYWORD" options: a "KEYWORD path" line that starts GoMiNT itself,
 * such as xaaes.cnf's "run c:\gomint\gomint.app". act: the first one in
 * use, com: the first commented out (any folder, by file name) */
static CPAGE *cp_self_page(const CPAGE *p, short o);

static void cp_self_find(const CPAGE *p, short o, short *act, short *com)
{
    short i;
    int off;
    char key[32], v[256], *e;
    const char *val, *kw = p->opt[o].on;
    *act = *com = -1;
    if ((p = cp_self_page(p, o)) == NULL || !p->found) return;
    for (i = 0; i < p->nline; i++) {
        if (!cp_parse(p->line[i], &off, key, sizeof key, &val) ||
            strcasecmp(key, kw)) continue;
        cp_value(val, v, sizeof v);
        if ((e = strpbrk(v, " \t")) != NULL) *e = 0;     /* the path, not its arguments */
        if (strcasecmp(base_name(v), base_name(self_path))) continue;
        if (!off) { if (*act < 0) *act = i; }
        else if (*com < 0) *com = i;
    }
}

static int cp_self_on(const CPAGE *p, short o)
{
    short a, c;
    cp_self_find(p, o, &a, &c);
    return a >= 0;
}

static int cp_insert(CPAGE *p, short at, const char *text);
static void cp_replace(CPAGE *p, short i, const char *text);
static void cp_comment(CPAGE *p, short i, int out);
static short cp_anchor(const CPAGE *p);

/* on: the old line comes back with this copy's path, or a new one goes in
 * front of the others; off: every such line is commented out */
static int cp_managed(const CPAGE *p);
static void cp_manage_toggle(CPAGE *p);

static void cp_self_toggle(CPAGE *p, short o)
{
    char t[300];
    short a, c;
    CPAGE *q = cp_self_page(p, o);
    if (!q) return;
    if (!cp_managed(q)) {            /* from another tab: that file isn't ours yet */
        snprintf(t, sizeof t, "[2][This box changes the file of|the %.15s tab. Let GoMiNT|edit that file?][Allow|Cancel]", q->title);
        if (form_alert(1, t) != 1) return;
        cp_manage_toggle(q);
    }
    if (!q->found) {
        form_alert(1, "[1][GoMiNT can't find that file.|See its tab.][ OK ]");
        return;
    }
    cp_self_find(p, o, &a, &c);
    if (a >= 0) {
        do { cp_comment(q, a, 1); cp_self_find(p, o, &a, &c); } while (a >= 0);
        return;
    }
    snprintf(t, sizeof t, "%s %s", p->opt[o].on, self_path);
    if (c >= 0) cp_replace(q, c, t);
    else cp_insert(q, cp_anchor(q), t);
}

/* ---- editing the lines ---------------------------------------------------- */
static int cp_insert(CPAGE *p, short at, const char *text)
{
    char *t;
    if (p->nline >= CP_MAXLINE || (t = xstrdup(text)) == NULL) return 0;
    if (at < 0 || at > p->nline) at = p->nline;
    memmove(&p->line[at + 1], &p->line[at], (p->nline - at) * sizeof(char *));
    p->line[at] = t;
    p->nline++;
    p->dirty = 1;
    return 1;
}

static void cp_replace(CPAGE *p, short i, const char *text)
{
    char *t = xstrdup(text);
    if (!t) return;
    free(p->line[i]);
    p->line[i] = t;
    p->dirty = 1;
}

static void cp_delete(CPAGE *p, short i)
{
    free(p->line[i]);
    memmove(&p->line[i], &p->line[i + 1], (p->nline - i - 1) * sizeof(char *));
    p->nline--;
    p->dirty = 1;
}

/* comment a line out, or back in */
static void cp_comment(CPAGE *p, short i, int out)
{
    char t[600];
    const char *s = p->line[i] + strspn(p->line[i], " \t");
    if (out && *s != '#') { snprintf(t, sizeof t, "#%s", s); cp_replace(p, i, t); }
    else if (!out && *s == '#') { snprintf(t, sizeof t, "%s", s + 1); cp_replace(p, i, t); }
}

/* where new lines go: in front of the first "insert =" keyword, else at the
 * end (before trailing blank lines) */
/* gomint.cnf: the first [section] line; what follows is the Start menu's */
static short cp_menu_start(const CPAGE *p)
{
    short i;
    if (!p->self) return p->nline;
    for (i = 0; i < p->nline; i++)
        if (p->line[i][strspn(p->line[i], " \t")] == '[') return i;
    return p->nline;
}

static short cp_anchor(const CPAGE *p)
{
    short i;
    int off;
    char key[32];
    const char *v;
    if (p->self) {           /* before the menu and the comment above it */
        i = cp_menu_start(p);
        while (i > 0 && p->line[i - 1][strspn(p->line[i - 1], " \t")] == '#') i--;
        while (i > 0 && !p->line[i - 1][strspn(p->line[i - 1], " \t")]) i--;
        return i;
    }
    for (i = 0; i < p->nline; i++)
        if (cp_parse(p->line[i], &off, key, sizeof key, &v) && !off && cp_inlist(p->insert, key))
            return i;
    i = p->nline;
    while (i > 0 && !p->line[i - 1][strspn(p->line[i - 1], " \t")]) i--;
    return i;
}

static void cp_set(CPAGE *p, short o, const char *val)
{
    char t[300];
    short a, c;
    const COPT *op = &p->opt[o];
    snprintf(t, sizeof t, p->spaced ? "%s = %s" : "%s=%s", op->key, val);
    cp_find(p, o, &a, &c);
    if (a >= 0) cp_replace(p, a, t);
    else if (c >= 0) cp_replace(p, c, t);
    else cp_insert(p, cp_anchor(p), t);
}

/* back to the default: comment out every line that sets it */
static void cp_unset(CPAGE *p, short o)
{
    short a, c;
    for (;;) {
        cp_find(p, o, &a, &c);
        if (a < 0) break;
        cp_comment(p, a, 1);
    }
}

/* ---- catalogs and files --------------------------------------------------- */
/* expand ${NAME} and $NAME; 0 if a variable isn't set */
static int cp_expand(const char *in, char *out, size_t n)
{
    size_t o = 0;
    while (*in && o < n - 1) {
        if (*in == '$') {
            char name[32];
            size_t k = 0;
            const char *v;
            int br = in[1] == '{';
            in += br ? 2 : 1;
            while (CP_ID(*in) && k < sizeof name - 1) name[k++] = *in++;
            name[k] = 0;
            if (br && *in == '}') in++;
            if ((v = getenv(name)) == NULL || !*v) return 0;
            while (*v && o < n - 1) out[o++] = *v++;
            if (o && out[o - 1] != '\\' && out[o - 1] != '/' && CP_ID(*in) && o < n - 1)
                out[o++] = '\\';
        } else
            out[o++] = *in++;
    }
    out[o] = 0;
    return 1;
}

static void cp_free(CPAGE *p)
{
    short i;
    if (!p) return;
    for (i = 0; i < p->nsec; i++) free(p->sec[i]);
    for (i = 0; i < p->nopt; i++) {
        free(p->opt[i].key); free(p->opt[i].def); free(p->opt[i].label);
        free(p->opt[i].help); free(p->opt[i].choices);
    }
    for (i = 0; i < p->nline; i++) free(p->line[i]);
    free(p);
}

/* one option: "KEY = type args | default | label | help" */
static void cp_add_opt(CPAGE *p, char *key, char *spec)
{
    COPT *op;
    char *f[4], *s = spec, *w;
    short i;
    if (p->nopt >= CP_MAXOPT || !p->nsec) return;
    for (i = 0; i < 4; i++) {
        f[i] = s;
        if (s && (s = strchr(s, '|')) != NULL) *s++ = 0;
    }
    if (!f[3]) return;
    op = &p->opt[p->nopt];
    memset(op, 0, sizeof *op);
    op->sec = (char)(p->nsec - 1);
    w = trim(f[0]);
    op->lo = 0; op->hi = 0x7fffffffL;
    if (!strncmp(w, "bool", 4)) {
        op->type = CT_BOOL;
        strcpy(op->on, "YES"); strcpy(op->off, "NO");
        sscanf(w + 4, "%7s %7s", op->on, op->off);
    } else if (!strncmp(w, "num", 3)) {
        op->type = CT_NUM;
        sscanf(w + 3, "%ld %ld", &op->lo, &op->hi);
    } else if (!strncmp(w, "choice", 6)) {
        op->type = CT_CHOICE;
        op->choices = xstrdup(trim(w + 6));
    } else if (!strncmp(w, "self", 4)) {   /* "self run": a line that starts GoMiNT */
        op->type = CT_SELF;
        char tab[16] = "";
        strcpy(op->on, "run");
        sscanf(w + 4, "%7s %15s", op->on, tab);
        if (*tab) op->choices = xstrdup(tab);   /* "self run XaAES": that tab's file */
    } else if (!strncmp(w, "list", 4)) op->type = CT_LIST;   /* A;B, emptied one by one */
    else if (!strncmp(w, "path", 4)) op->type = CT_PATH;
    else if (!strncmp(w, "drives", 6)) op->type = CT_DRIVES;
    else op->type = CT_TEXT;
    op->key = xstrdup(key);
    op->def = xstrdup(trim(f[1]));
    op->label = xstrdup(trim(f[2]));
    op->help = xstrdup(trim(f[3]));
    if (op->key && op->def && op->label && op->help) p->nopt++;
}

static void cp_read_file(CPAGE *p)
{
    char cand[300], path[256], buf[1024], *c, *e;
    FILE *f = NULL;
    if (p->self) snprintf(cand, sizeof cand, "%s", cfg_path);
    else snprintf(cand, sizeof cand, "%s", p->files);
    for (c = cand; c && *c; c = e) {
        if ((e = strchr(c, ';')) != NULL) *e++ = 0;
        if (cp_expand(trim(c), path, sizeof path) && (f = fopen(path, "rb")) != NULL) break;
    }
    if (!f && p->self && *cfg_path) {        /* no gomint.cnf yet: saving makes one */
        snprintf(p->path, sizeof p->path, "%s", cfg_path);
        p->found = 1;
        return;
    }
    if (!f) return;
    snprintf(p->path, sizeof p->path, "%s", path);
    p->found = 1;
    while (fgets(buf, sizeof buf, f) && p->nline < CP_MAXLINE) {
        size_t l = strlen(buf);
        if (l && buf[l - 1] == '\n') buf[--l] = 0;
        if (l && buf[l - 1] == '\r') { buf[--l] = 0; p->crlf = 1; }
        if ((p->line[p->nline] = xstrdup(buf)) == NULL) break;
        p->nline++;
    }
    fclose(f);
}

static CPAGE *cp_load_cat(const char *file)
{
    FILE *f = fopen(file, "r");
    char ln[700];
    CPAGE *p;
    if (!f) return NULL;
    if ((p = calloc(1, sizeof *p)) == NULL) { fclose(f); return NULL; }
    while (fgets(ln, sizeof ln, f)) {
        char *s = trim(ln), *eq, *key, *val;
        if (!*s || *s == '#') continue;
        if (*s == '[') {
            char *r = strchr(s, ']');
            if (r) *r = 0;
            if (p->nsec < CP_MAXSEC && (p->sec[p->nsec] = xstrdup(trim(s + 1))) != NULL) p->nsec++;
            continue;
        }
        if ((eq = strchr(s, '=')) == NULL) continue;
        *eq = 0;
        key = trim(s); val = trim(eq + 1);
        if (!strcasecmp(key, "title"))       snprintf(p->title, sizeof p->title, "%s", val);
        else if (!strcasecmp(key, "file"))   {
            snprintf(p->files, sizeof p->files, "%s", val);
            p->self = !strcasecmp(val, "@self");     /* GoMiNT's own file */
        }
        else if (!strcasecmp(key, "style"))  p->spaced = strstr(val, " = ") != NULL;
        else if (!strcasecmp(key, "insert")) snprintf(p->insert, sizeof p->insert, "%s", val);
        else if (!strcasecmp(key, "other"))  snprintf(p->other, sizeof p->other, "%s", val);
        else cp_add_opt(p, key, val);
    }
    fclose(f);
    if (!*p->title) { cp_free(p); return NULL; }
    if (p->self || cp_inlist(opt_manage, p->title)) cp_read_file(p);   /* opted in */
    return p;
}

/* every CNF\*.CAT, sorted by file name */
static void cp_load_all(void)
{
    static const char *dirs[] = { "CNF", "cnf" };
    char dir[300], names[CP_MAX][40], file[350];
    short n = 0, d, i, j;
    for (d = 0; d < 2 && !n; d++) {
        DIR *dp;
        struct dirent *de;
        snprintf(dir, sizeof dir, "%s%s", cfg_dir, dirs[d]);
        ci_resolve(dir, sizeof dir);
        if ((dp = opendir(dir)) == NULL) continue;
        while ((de = readdir(dp)) != NULL && n < CP_MAX) {
            size_t l = strlen(de->d_name);
            if (l > 4 && l < sizeof names[0] && !strcasecmp(de->d_name + l - 4, ".cat"))
                strcpy(names[n++], de->d_name);
        }
        closedir(dp);
    }
    for (i = 1; i < n; i++)                  /* a handful: insertion sort */
        for (j = i; j > 0 && strcasecmp(names[j - 1], names[j]) > 0; j--) {
            char t[40];
            strcpy(t, names[j]); strcpy(names[j], names[j - 1]); strcpy(names[j - 1], t);
        }
    ncpage = 0;
    for (i = 0; i < n; i++) {
        snprintf(file, sizeof file, "%s\\%s", dir, names[i]);
        if ((cpage[ncpage] = cp_load_cat(file)) != NULL) ncpage++;
    }
}

static void cp_free_all(void)
{
    short i;
    for (i = 0; i < ncpage; i++) { cp_free(cpage[i]); cpage[i] = NULL; }
    ncpage = 0;
    s_page = 0;
}

static int cp_managed(const CPAGE *p) { return p->self || cp_inlist(opt_manage, p->title); }

/* the page whose file a "self" option changes: its own, or the tab it names */
static CPAGE *cp_self_page(const CPAGE *p, short o)
{
    short k;
    if (!p->opt[o].choices) return (CPAGE *)p;
    for (k = 0; k < ncpage; k++)
        if (!strcasecmp(cpage[k]->title, p->opt[o].choices)) return cpage[k];
    return NULL;
}

static CPAGE *cp_self(void)              /* the GoMiNT tab, if it has one */
{
    short k;
    for (k = 0; k < ncpage; k++) if (cpage[k]->self && cpage[k]->found) return cpage[k];
    return NULL;
}
static short s_manage_touched;           /* manage = changed in this window */
static short restart_me;                 /* GoMiNT settings saved: restart */
static short s_keep_bak;                 /* gomint.bak already holds the original */

/* the config file's name, from the first place the catalog lists */
static void cp_fname(const CPAGE *p, char *b, size_t n)
{
    char t[300], *e;
    snprintf(t, sizeof t, "%s", p->files);
    if ((e = strchr(t, ';')) != NULL) *e = 0;
    e = strrchr(t, '}');                     /* ${SYSDIR}mint.cnf */
    snprintf(b, n, "%s", base_name(e ? e + 1 : t));
}

static short s_manage_dirty;             /* manage = changed: save it */

/* opt a page in or out: GoMiNT reads the file only when opted in */
static void cp_manage_toggle(CPAGE *p)
{
    char t[80], *c, *e;
    short i;
    if (cp_managed(p)) {
        if (p->dirty && form_alert(2, "[2][Forget your changes|to this file?][Forget|Cancel]") != 1)
            return;
        t[0] = 0;                            /* the list without this page */
        for (c = opt_manage; *c; c = e ? e + 1 : c + strlen(c)) {
            char w[24];
            size_t l;
            e = strchr(c, ';');
            l = e ? (size_t)(e - c) : strlen(c);
            if (l >= sizeof w) l = sizeof w - 1;
            memcpy(w, c, l); w[l] = 0;
            if (!*trim(w) || !strcasecmp(trim(w), p->title)) continue;
            if (*t && strlen(t) + 2 < sizeof t) strcat(t, "; ");
            if (strlen(t) + strlen(trim(w)) < sizeof t) strcat(t, trim(w));
        }
        snprintf(opt_manage, sizeof opt_manage, "%s", t);
        for (i = 0; i < p->nline; i++) free(p->line[i]);
        p->nline = 0; p->found = 0; p->dirty = 0; p->crlf = 0; p->path[0] = 0;
    } else {
        if (*opt_manage && strlen(opt_manage) + 2 < sizeof opt_manage) strcat(opt_manage, "; ");
        if (strlen(opt_manage) + strlen(p->title) < sizeof opt_manage) strcat(opt_manage, p->title);
        cp_read_file(p);
    }
    p->sel = -1; p->top = 0;
    s_manage_touched = 1;
    {
        CPAGE *g = cp_self();
        short o = g ? cp_opt(g, "manage") : -1;
        if (o >= 0) { if (*opt_manage) cp_set(g, o, opt_manage); else cp_unset(g, o); }
        else s_manage_dirty = 1;
    }
}

/* write "manage = ..." into gomint.cnf: the old line, or before the first
 * [section] (gomint.cnf -> gomint.tmp, old kept as gomint.bak) */
/* write manage = into gomint.cnf (when there is no GoMiNT tab): the old
 * line keeps its place and its # comment, else before the first [section].
 * keep_bak: the Start menu was just saved, so gomint.bak is the original */
/* set keys in gomint.cnf: each one's line keeps its place and comment,
 * a new one goes before the first [section]; the old file becomes
 * gomint.bak (keep_bak: gomint.bak already holds the original) */
static int cfg_write_keys(const char *const *keys, const char *const *vals, short n, int keep_bak)
{
    struct { const char *key; const char *val; int done; } k[4];
    char tmp[260], bak[260], line[512], *b;
    FILE *in, *out;
    short i;
    if (n > 4) n = 4;
    for (i = 0; i < n; i++) { k[i].key = keys[i]; k[i].val = vals[i]; k[i].done = 0; }
    if (!*cfg_path) return 0;
    snprintf(tmp, sizeof tmp, "%s", cfg_path);
    b = (char *)base_name(tmp); strcpy(b, "gomint.tmp");
    snprintf(bak, sizeof bak, "%s", cfg_path);
    b = (char *)base_name(bak); strcpy(b, "gomint.bak");
    in = fopen(cfg_path, "r");               /* none yet: a new file */
    if ((out = fopen(tmp, "w")) == NULL) { if (in) fclose(in); return 0; }
    while (in && fgets(line, sizeof line, in)) {
        char key[16], *t = line, *eq;
        int hit = -1;
        while (*t == ' ' || *t == '\t') t++;
        if (*t == '[') {
            int any = 0;
            for (i = 0; i < n; i++) if (!k[i].done) { fprintf(out, "%-11s = %s\n", k[i].key, k[i].val); k[i].done = any = 1; }
            if (any) fputs("\n", out);
        }
        if ((eq = strchr(t, '=')) != NULL && *t != '#' && (size_t)(eq - t) < sizeof key) {
            memcpy(key, t, eq - t); key[eq - t] = 0;
            for (i = 0; i < n; i++) if (!strcasecmp(trim(key), k[i].key)) hit = i;
        }
        if (hit >= 0) {
            const char *c = strstr(eq, " #");
            if (k[hit].done) continue;           /* a second copy: drop it */
            if (c) {
                char l[300];
                size_t w = (size_t)(c - line);
                snprintf(l, sizeof l, "%.*s= %s", (int)(eq - line), line, k[hit].val);
                fprintf(out, "%-*s%s", (int)w, l, c);   /* comment stays in its column */
            } else
                fprintf(out, "%.*s= %s\n", (int)(eq - line), line, k[hit].val);
            k[hit].done = 1;
            continue;
        }
        fputs(line, out);
    }
    for (i = 0; i < n; i++) if (!k[i].done) fprintf(out, "%s = %s\n", k[i].key, k[i].val);
    if (fclose(out) != 0) { if (in) fclose(in); remove(tmp); return 0; }
    if (!in) return rename(tmp, cfg_path) == 0;
    fclose(in);
    if (keep_bak) remove(cfg_path);
    else { remove(bak); rename(cfg_path, bak); }
    if (rename(tmp, cfg_path) != 0) { if (!keep_bak) rename(bak, cfg_path); return 0; }
    return 1;
}

static int s_save_opts(int keep_bak)
{
    const char *key = "manage", *val = opt_manage;
    if (!s_manage_dirty) return 1;
    if (!cfg_write_keys(&key, &val, 1, keep_bak)) return 0;
    s_manage_dirty = 0;
    return 1;
}

static int cp_any_dirty(void)
{
    short i;
    for (i = 0; i < ncpage; i++) if (cpage[i]->dirty) return 1;
    return 0;
}

/* mint.cnf -> mint.tmp, mint.bak */
static void cp_ext(const char *path, const char *ext, char *out, size_t n)
{
    char *dot;
    snprintf(out, n, "%s", path);
    dot = strrchr(out, '.');
    if (dot && dot > base_name(out)) *dot = 0;
    if (strlen(out) + strlen(ext) < n) strcat(out, ext);
}

static int cp_save(CPAGE *p)
{
    char tmp[260], bak[260], a[200];
    FILE *f;
    short i;
    int ok;
    cp_ext(p->path, ".tmp", tmp, sizeof tmp);
    cp_ext(p->path, ".bak", bak, sizeof bak);
    if ((f = fopen(tmp, "wb")) == NULL) ok = 0;
    else {
        for (i = 0; i < p->nline; i++) { fputs(p->line[i], f); fputs(p->crlf ? "\r\n" : "\n", f); }
        ok = fclose(f) == 0;
    }
    if (ok) {
        remove(bak);
        rename(p->path, bak);
        if (rename(tmp, p->path) != 0) { rename(bak, p->path); ok = 0; }
    } else
        remove(tmp);
    if (!ok) {
        snprintf(a, sizeof a, "[3][GoMiNT could not write|%.30s.][ OK ]", base_name(p->path));
        form_alert(1, a);
        return 0;
    }
    p->dirty = 0;
    return 1;
}

/* ---- the rows of a page ---------------------------------------------------- */
static void cp_add_row(char kind, short ref)
{
    if (ncrow < CP_MAXROWS) { crow[ncrow].kind = kind; crow[ncrow].ref = ref; ncrow++; }
}

static void cp_rows(const CPAGE *p)
{
    short s, o, i;
    int off, t;
    char key[32];
    const char *v;
    ncrow = 0;
    if (!p) return;
    for (s = 0; s < p->nsec; s++) {
        cp_add_row(CR_HEAD, s);
        for (o = 0; o < p->nopt; o++) if (p->opt[o].sec == s) cp_add_row(CR_OPT, o);
    }
    cp_add_row(CR_HEAD, -1);
    for (i = 0; i < cp_menu_start(p); i++) {
        if (!(t = cp_parse(p->line[i], &off, key, sizeof key, &v))) continue;
        if (t == 1 && cp_opt(p, key) >= 0) continue;
        if (off && !cp_inlist(p->other, key)) continue;   /* prose, examples */
        cp_add_row(CR_LINE, i);
    }
}

static CROW *cp_selrow(void)
{
    CPAGE *p = cp_cur();
    return p && p->sel >= 0 && p->sel < ncrow ? &crow[p->sel] : NULL;
}

static void cp_select_line(CPAGE *p, short line)
{
    short r;
    cp_rows(p);
    for (r = 0; r < ncrow; r++)
        if (crow[r].kind == CR_LINE && crow[r].ref == line) { p->sel = r; break; }
}

static void cp_scroll_to(CPAGE *p)
{
    if (p->sel < 0) return;
    if (p->sel < p->top) p->top = p->sel;
    if (p->sel >= p->top + s_vis) p->top = p->sel - s_vis + 1;
    if (p->top > ncrow - s_vis) p->top = ncrow - s_vis;
    if (p->top < 0) p->top = 0;
}

/* the text shown at the right of an option */
static void cp_shown(const CPAGE *p, short o, char *b, size_t n, int *set)
{
    const COPT *op = &p->opt[o];
    char v[200];
    if (op->type == CT_SELF) { *set = cp_self_on(p, o); snprintf(b, n, "%s", *set ? "Yes" : "No"); return; }
    *set = cp_get(p, o, v, sizeof v);
    if (op->type == CT_LIST) {               /* "A;B" -> "A, B" */
        char *c, *d = b;
        if (!*set || !*trim(v)) { *set = 0; snprintf(b, n, "None"); return; }
        for (c = v; *c && d < b + n - 3; c++) {
            if (*c == ';') { *d++ = ','; *d++ = ' '; while (c[1] == ' ') c++; }
            else *d++ = *c;
        }
        *d = 0;
        return;
    }
    if (!*set) snprintf(v, sizeof v, "%s", op->def);
    if (op->type == CT_BOOL) { snprintf(b, n, "%s", cp_truthy(v) ? "Yes" : "No"); return; }
    if (op->type == CT_CHOICE && op->choices) {
        const char *c = op->choices;
        size_t l = strlen(v);
        while (*c) {                     /* "v=Label;v=Label" */
            const char *e = strchr(c, ';'), *q = strchr(c, '=');
            if (q && (!e || q < e) && (size_t)(q - c) == l && !strncasecmp(c, v, l)) {
                size_t k = e ? (size_t)(e - q - 1) : strlen(q + 1);
                if (k >= n) k = n - 1;
                memcpy(b, q + 1, k); b[k] = 0;
                return;
            }
            if (!e) break;
            c = e + 1;
        }
    }
    snprintf(b, n, "%s", *v ? v : "-");
}

/* ---- dialogs ---------------------------------------------------------------- */
/* one line of text in an AES dialog; 1 on OK */
static int s_ask(const char *title, const char *prompt, char *buf, short maxlen)
{
    static char tmpl[100], valid[80], text[80], head[64];
    static char s_ok[] = "OK", s_cancel[] = "Cancel";
    static TEDINFO te;
    static OBJECT tree[5];
    short x, y, w, h, i, r, fw, pw = (short)strlen(prompt), bw;
    if (maxlen > 70) maxlen = 70;
    snprintf(head, sizeof head, "%s", title);
    snprintf(tmpl, sizeof tmpl, "%s", prompt);
    for (i = 0; i < maxlen; i++) { tmpl[pw + i] = '_'; valid[i] = 'X'; }
    tmpl[pw + maxlen] = 0; valid[maxlen] = 0;
    snprintf(text, sizeof text, "%.*s", maxlen, buf);
    memset(&te, 0, sizeof te);
    te.te_ptext = text; te.te_ptmplt = tmpl; te.te_pvalid = valid;
    te.te_font = IBM; te.te_just = TE_LEFT; te.te_color = 0x1180;
    te.te_txtlen = maxlen + 1; te.te_tmplen = pw + maxlen + 1;
    fw = pw + maxlen;
    bw = fw + 4;
    if (bw < (short)strlen(head) + 4) bw = (short)strlen(head) + 4;
    if (bw < 28) bw = 28;
    memset(tree, 0, sizeof tree);
    for (i = 0; i < 5; i++) { tree[i].ob_next = i + 1; tree[i].ob_head = tree[i].ob_tail = -1; }
    tree[0].ob_next = -1; tree[0].ob_head = 1; tree[0].ob_tail = 4; tree[4].ob_next = 0;
    tree[0].ob_type = G_BOX; tree[0].ob_flags = OF_FL3DBAK; tree[0].ob_state = OS_OUTLINED;
    tree[0].ob_spec.index = 0x00021100L;
    tree[0].ob_width = bw; tree[0].ob_height = 7;
    tree[1].ob_type = G_STRING; tree[1].ob_spec.free_string = head;
    tree[1].ob_x = 2; tree[1].ob_y = 1; tree[1].ob_width = (short)strlen(head); tree[1].ob_height = 1;
    tree[2].ob_type = G_FTEXT; tree[2].ob_flags = OF_EDITABLE; tree[2].ob_spec.tedinfo = &te;
    tree[2].ob_x = 2; tree[2].ob_y = 3; tree[2].ob_width = fw; tree[2].ob_height = 1;
    tree[3].ob_type = G_BUTTON; tree[3].ob_flags = OF_SELECTABLE | OF_EXIT | OF_FL3DACT;
    tree[3].ob_spec.free_string = s_cancel;
    tree[3].ob_x = bw - 24; tree[3].ob_y = 5; tree[3].ob_width = 10; tree[3].ob_height = 1;
    tree[4].ob_type = G_BUTTON;
    tree[4].ob_flags = OF_SELECTABLE | OF_DEFAULT | OF_EXIT | OF_LASTOB | OF_FL3DACT;
    tree[4].ob_spec.free_string = s_ok;
    tree[4].ob_x = bw - 12; tree[4].ob_y = 5; tree[4].ob_width = 10; tree[4].ob_height = 1;
    for (i = 0; i < 5; i++) rsrc_obfix(tree, i);
    wind_update(BEG_UPDATE);
    form_center(tree, &x, &y, &w, &h);
    form_dial(FMD_START, 0, 0, 0, 0, x, y, w, h);
    objc_draw(tree, 0, 8, x, y, w, h);
    r = form_do(tree, 2) & 0x7fff;
    tree[r].ob_state &= ~OS_SELECTED;
    form_dial(FMD_FINISH, 0, 0, 0, 0, x, y, w, h);
    wind_update(END_UPDATE);
    if (r != 4) return 0;
    strcpy(buf, text);
    return 1;
}

static void cp_toggle_opt(CPAGE *p, short o);

/* a list option: pick a name to take it out, or all of them */
static void cp_list_change(CPAGE *p, short o, short mx, short my)
{
    char v[256], t[256], keep[256], *c, *e;
    MLIST *m;
    MITEM pick, *it;
    if (!cp_get(p, o, v, sizeof v) || !*trim(v)) {
        form_alert(1, "[1][No programs are hidden.|Right-click a task button|"
                      "and choose Do not show.][ OK ]");
        return;
    }
    if ((m = calloc(1, sizeof(MLIST))) == NULL) return;
    snprintf(t, sizeof t, "%s", v);
    for (c = t; c && *c; c = e) {
        char lab[LABEL_LEN];
        if ((e = strchr(c, ';')) != NULL) *e++ = 0;
        c = trim(c);
        if (!*c) continue;
        snprintf(lab, sizeof lab, "Show %.20s again", c);
        if ((it = ml_add(m, lab, K_ACTION, IC_NONE)) != NULL) it->path = xstrdup(c);
    }
    ml_sep(m);
    if ((it = ml_add(m, "Show them all again", K_ACTION, IC_NONE)) != NULL) it->path = xstrdup("*");
    memset(&pick, 0, sizeof pick);
    if (run_menu(m, mx, my, 0, &pick) && pick.path) {
        keep[0] = 0;
        if (strcmp(pick.path, "*")) {
            snprintf(t, sizeof t, "%s", v);
            for (c = t; c && *c; c = e) {
                if ((e = strchr(c, ';')) != NULL) *e++ = 0;
                c = trim(c);
                if (!*c || !strcasecmp(c, pick.path)) continue;
                if (*keep) strcat(keep, ";");
                strcat(keep, c);
            }
        }
        if (*keep) cp_set(p, o, keep);
        else cp_unset(p, o);
    }
    free(pick.path); free(pick.args);
    ml_free(m);
    free(m);
}

/* change an option's value: flip, pick from a menu, or type it */
static void cp_change(CPAGE *p, short o, short mx, short my)
{
    COPT *op = &p->opt[o];
    char v[200], title[64], a[120];
    if (op->type == CT_BOOL || op->type == CT_SELF) { cp_toggle_opt(p, o); return; }
    if (op->type == CT_LIST) { cp_list_change(p, o, mx, my); return; }
    if (!cp_get(p, o, v, sizeof v)) snprintf(v, sizeof v, "%s", op->def);
    if (op->type == CT_CHOICE && op->choices) {
        MLIST *m = calloc(1, sizeof(MLIST));
        MITEM pick;
        const char *c = op->choices;
        if (!m) return;
        while (*c) {
            const char *e = strchr(c, ';'), *q = strchr(c, '=');
            if (q && (!e || q < e)) {
                char val[40], lab[LABEL_LEN];
                size_t vl = (size_t)(q - c), ll = e ? (size_t)(e - q - 1) : strlen(q + 1);
                MITEM *it;
                if (vl >= sizeof val) vl = sizeof val - 1;
                if (ll >= sizeof lab) ll = sizeof lab - 1;
                memcpy(val, c, vl); val[vl] = 0;
                memcpy(lab, q + 1, ll); lab[ll] = 0;
                if ((it = ml_add(m, lab, K_ACTION, IC_NONE)) != NULL) it->path = xstrdup(val);
            }
            if (!e) break;
            c = e + 1;
        }
        memset(&pick, 0, sizeof pick);
        if (run_menu(m, mx, my, 0, &pick) && pick.path) {
            if (strcmp(pick.path, "*")) cp_set(p, o, pick.path);
            else {                           /* "*=Other...": your own text */
                char t[72];
                snprintf(t, sizeof t, "%s", v);
                if (s_ask(op->label, "Text:", t, 20) && *trim(t)) cp_set(p, o, trim(t));
            }
        }
        free(pick.path); free(pick.args);
        ml_free(m);
        free(m);
        return;
    }
    if (op->type == CT_NUM) snprintf(title, sizeof title, "%.40s (%ld to %ld)", op->label, op->lo, op->hi);
    else if (op->type == CT_DRIVES) snprintf(title, sizeof title, "%.40s (letters)", op->label);
    else snprintf(title, sizeof title, "%.60s", op->label);
    if (!s_ask(title, op->type == CT_NUM ? "Value: " : "", v,
               op->type == CT_NUM ? 12 : op->type == CT_DRIVES ? 30 : 60)) return;
    {
        char *t = trim(v);
        if (op->type == CT_NUM) {
            char *e;
            long n = strtol(t, &e, 0);
            if (!*t || *trim(e) || n < op->lo || n > op->hi) {
                snprintf(a, sizeof a, "[1][Please enter a number|from %ld to %ld.][ OK ]", op->lo, op->hi);
                form_alert(1, a);
                return;
            }
        } else if (op->type == CT_DRIVES) {   /* "c d,e" -> "C,D,E" */
            char d[60];
            short k = 0;
            for (; *t; t++)
                if (isalpha((unsigned char)*t) && k < (short)sizeof d - 3) {
                    if (k) d[k++] = ',';
                    d[k++] = (char)toupper((unsigned char)*t);
                }
            d[k] = 0;
            strcpy(v, d);
            t = v;
        }
        if (*t) cp_set(p, o, t);
        else cp_unset(p, o);
    }
}

static void cp_toggle_opt(CPAGE *p, short o)
{
    COPT *op = &p->opt[o];
    short a, c;
    if (op->type == CT_SELF) { cp_self_toggle(p, o); return; }
    if (op->type == CT_LIST) {               /* the box: same as Change */
        cp_list_change(p, o, s_btn[SB_DOC].g_x, s_btn[SB_DOC].g_y + s_btn[SB_DOC].g_h);
        return;
    }
    if (op->type == CT_BOOL) {
        int now = !cp_is_on(p, o);
        if (*op->def && cp_truthy(op->def) == now) cp_unset(p, o);   /* the default */
        else cp_set(p, o, now ? op->on : op->off);
        return;
    }
    if (cp_is_on(p, o)) { cp_unset(p, o); return; }
    cp_find(p, o, &a, &c);
    if (c >= 0) { cp_comment(p, c, 0); return; }   /* the line it had */
    if (*op->def) { cp_set(p, o, op->def); return; }
    cp_change(p, o, s_btn[SB_DOC].g_x, s_btn[SB_DOC].g_y + s_btn[SB_DOC].g_h);
}

static void cp_edit_line(CPAGE *p, short i)
{
    char t[600];
    int off = p->line[i][strspn(p->line[i], " \t")] == '#';
    snprintf(t, sizeof t, "%s", p->line[i] + strspn(p->line[i], " \t#"));
    if (strlen(t) > 70) {
        form_alert(1, "[1][This line is too long|to edit here.  Edit the|file in a text editor.][ OK ]");
        return;
    }
    if (!s_ask("Edit the line:", "", t, 70) || !*trim(t)) return;
    if (off) { char u[600]; snprintf(u, sizeof u, "#%s", trim(t)); cp_replace(p, i, u); }
    else cp_replace(p, i, trim(t));
}

static void cp_add_line(CPAGE *p)
{
    char t[100] = "", title[64];
    CROW *r = cp_selrow();
    short at;
    snprintf(title, sizeof title, "Add a line to %.30s:", base_name(p->path));
    if (!s_ask(title, "", t, 70) || !*trim(t)) return;
    at = r && r->kind == CR_LINE ? r->ref + 1 : cp_anchor(p);
    if (cp_insert(p, at, trim(t))) cp_select_line(p, at);
}

static void cp_remove_line(CPAGE *p)
{
    CROW *r = cp_selrow();
    char a[160];
    if (!r || r->kind != CR_LINE) return;
    snprintf(a, sizeof a, "[2][Remove this line?|%.30s%s][Remove|Cancel]",
             p->line[r->ref] + strspn(p->line[r->ref], " \t"),
             strlen(p->line[r->ref]) > 30 ? "..." : "");
    if (form_alert(2, a) != 1) return;
    cp_delete(p, r->ref);
    cp_rows(p);
    if (p->sel >= ncrow) p->sel = ncrow - 1;
}

/* toggle the selected row */
static void cp_toggle(CPAGE *p)
{
    CROW *r = cp_selrow();
    if (!r || !p->found) return;
    if (r->kind == CR_OPT) cp_toggle_opt(p, r->ref);
    else if (r->kind == CR_LINE)
        cp_comment(p, r->ref, p->line[r->ref][strspn(p->line[r->ref], " \t")] != '#');
}

static void cp_change_sel(CPAGE *p, short mx, short my)
{
    CROW *r = cp_selrow();
    if (!r || !p->found) return;
    if (r->kind == CR_OPT) cp_change(p, r->ref, mx, my);
    else if (r->kind == CR_LINE) cp_edit_line(p, r->ref);
}

static GRECT s_tab[CP_MAX + 1];          /* the page tabs */
static GRECT s_manage_r;                 /* "Edit with GoMiNT" box */
static char  s_manage_orig[80];          /* manage = when the window opened */
static const char s_manage_lab[] = "Edit with GoMiNT";
static void cp_draw_list(void);
static void s_draw_tabs(void);
static short s_small_h(void);
static void s_refresh(void);

/* ---- the outline ------------------------------------------------------ */
static void s_walk(short sec, short depth, unsigned long seen)
{
    MLIST *m = s_list(sec);
    short i, g;
    for (i = 0; i < m->n && nsrows < S_MAXROWS; i++) {
        SROW *r = &srows[nsrows++];
        r->sec = sec; r->idx = i; r->depth = depth;
        if (m->it[i].kind == K_GROUP && (g = s_group(m->it[i].path)) >= 0 &&
            s_open[g] && !(seen & (1UL << g)) && depth < MAX_DEPTH - 1)
            s_walk(g, depth + 1, seen | (1UL << g));
    }
}

static void s_rows(void) { nsrows = 0; s_walk(-1, 0, 0); }

static MITEM *s_item(short row)
{
    if (row < 0 || row >= nsrows) return NULL;
    return &s_list(srows[row].sec)->it[srows[row].idx];
}

static void s_scroll_to(short row)
{
    if (row < 0) return;
    if (row < s_top) s_top = row;
    if (row >= s_top + s_vis) s_top = row - s_vis + 1;
}

static void s_clamp_top(void)
{
    if (s_top > nsrows - s_vis) s_top = nsrows - s_vis;
    if (s_top < 0) s_top = 0;
}

/* rebuild the rows and select item idx of section sec (-2: keep none) */
static void s_select(short sec, short idx)
{
    short i;
    s_rows();
    s_sel = -1;
    for (i = 0; i < nsrows; i++)
        if (srows[i].sec == sec && srows[i].idx == idx) { s_sel = i; break; }
    s_clamp_top();
    s_scroll_to(s_sel);
}

/* does section h (transitively) open section g? */
static int s_reaches(short h, short g, short depth)
{
    MLIST *m;
    short i, k;
    if (h == g) return 1;
    if (depth > MAX_GROUPS) return 0;
    m = s_list(h);
    for (i = 0; i < m->n; i++)
        if (m->it[i].kind == K_GROUP && (k = s_group(m->it[i].path)) >= 0 &&
            s_reaches(k, g, depth + 1)) return 1;
    return 0;
}

/* may item it go into section g? (a section can't go inside itself) */
static int s_fits(const MITEM *it, short g)
{
    short h;
    if (g < 0 || it->kind != K_GROUP || (h = s_group(it->path)) < 0) return 1;
    return !s_reaches(h, g, 0);
}

/* the row of the section entry that row r sits in, or -1 */
static short s_parent(short r)
{
    short d = srows[r].depth, i;
    for (i = r - 1; i >= 0; i--)
        if (srows[i].depth == d - 1) return i;
    return -1;
}

/* ---- drawing ------------------------------------------------------------ */
#define S_TABH (hchar + 6)
static short s_status_h(void) { return 2 * (s_small_h() + 1) + 4; }

static void s_layout(void)
{
    short bh = hchar + 7, i, y = swork.g_y + S_M + S_TABH + 8, tx = swork.g_x + S_M;
    for (i = 0; i <= ncpage; i++) {          /* the tabs */
        cur_font = &font_normal;
        s_tab[i].g_x = tx; s_tab[i].g_y = swork.g_y + S_M;
        s_tab[i].g_w = text_width(i ? cpage[i - 1]->title : "Start Menu") + 24;
        s_tab[i].g_h = S_TABH;
        tx += s_tab[i].g_w + 4;
    }
    s_manage_r.g_w = CP_BOX + 6 + text_width(s_manage_lab);
    if (!s_page || cp_cur()->self) s_manage_r.g_w = 0;   /* no box there */
    s_manage_r.g_h = S_TABH;
    s_manage_r.g_x = swork.g_x + swork.g_w - S_M - s_manage_r.g_w;
    s_manage_r.g_y = swork.g_y + S_M;
    s_list_r.g_x = swork.g_x + S_M;
    s_list_r.g_y = y;
    s_list_r.g_w = S_LISTW;
    s_list_r.g_h = s_vis * S_ROW + 4;
    for (i = 0; i < SB_CANCEL; i++) {
        if (i == SB_RENAME) y += 8;
        s_btn[i].g_x = s_list_r.g_x + S_LISTW + 10;
        s_btn[i].g_y = y;
        s_btn[i].g_w = S_BTNW;
        s_btn[i].g_h = bh;
        y += bh + 4;
    }
    s_status_r.g_x = s_list_r.g_x;
    s_status_r.g_y = s_list_r.g_y + s_list_r.g_h + 4;
    s_status_r.g_w = S_LISTW + 10 + S_BTNW;
    s_status_r.g_h = s_status_h();
    for (i = SB_CANCEL; i <= SB_SAVE; i++) {
        s_btn[i].g_w = 76;
        s_btn[i].g_h = bh;
        s_btn[i].g_y = s_status_r.g_y + s_status_r.g_h + 6;
    }
    s_btn[SB_SAVE].g_x = s_btn[SB_PROG].g_x + S_BTNW - 76;
    s_btn[SB_CANCEL].g_x = s_btn[SB_SAVE].g_x - 76 - 10;
}

static short s_work_w(void) { return S_M + S_LISTW + 10 + S_BTNW + S_M; }

/* as many outline rows as the button column is tall */
static void s_fit_rows(void)
{
    short bh = hchar + 7, col = SB_CANCEL * (bh + 4) - 4 + 8;
    s_vis = (col - 4 + S_ROW - 1) / S_ROW;
    if (s_vis < 10) s_vis = 10;
}
static short s_work_h(void)
{
    return S_M + S_TABH + 8 + s_vis * S_ROW + 4 + 4 + s_status_h() + 6 + hchar + 7 + S_M;
}

/* the config pages use the first five buttons for their own commands */
static const char *const cp_btn_label[5] = {
    "Turn On/Off", "Change...", "Use Default", "Add Line...", "Remove Line"
};
static const char *s_label(short b)
{
    if (!s_page || b >= SB_CANCEL) return s_btn_label[b];
    return b < 5 ? cp_btn_label[b] : NULL;
}

static int s_enabled(short b)
{
    MITEM *it = s_item(s_sel);
    if (!s_label(b)) return 0;
    if (s_page && b < SB_CANCEL) {
        CPAGE *p = cp_cur();
        CROW *r = cp_selrow();
        short a, c;
        if (!p->found) return 0;
        switch (b) {
        case SB_PROG: case SB_DOC: return r && r->kind != CR_HEAD;
        case SB_FOLDER:
            if (!r || r->kind != CR_OPT) return 0;
            cp_find(p, r->ref, &a, &c);
            return a >= 0;
        case SB_BUILTIN: return r && r->kind == CR_LINE;
        }
        return 1;
    }
    switch (b) {
    case SB_RENAME: return it && it->kind != K_SEP;
    case SB_REMOVE: case SB_UP: case SB_DOWN: return it != NULL;
    }
    return 1;
}

static void s_draw_button(short b, int down)
{
    GRECT r = s_btn[b];
    int en = s_enabled(b);
    const char *lab = s_label(b);
    short tw, c = en ? (down ? C_WHITE : C_BLACK) : C_LBLACK;
    if (!lab) { fill(r.g_x - 1, r.g_y - 1, r.g_w + 2, r.g_h + 2, C_LWHITE); return; }
    fill(r.g_x + 1, r.g_y + 1, r.g_w - 2, r.g_h - 2, down ? C_LBLACK : C_LWHITE);
    bevel(&r, down);
    if (b == SB_SAVE) frame(r.g_x - 1, r.g_y - 1, r.g_w + 2, r.g_h + 2, C_BLACK);
    cur_font = &font_normal;
    tw = text_width(lab);
    if (b == SB_BUILTIN && !s_page) {                   /* pop-up: triangle at the right */
        short p[6], ax = r.g_x + r.g_w - 10, ay = r.g_y + r.g_h / 2;
        p[0] = ax - 3; p[1] = ay - 2; p[2] = ax + 3; p[3] = ay - 2; p[4] = ax; p[5] = ay + 2;
        vsf_color(vh, pen(c));
        v_fillarea(vh, 3, p);
        s_text(r.g_x + (r.g_w - 10 - tw) / 2, r.g_y + (r.g_h - hchar) / 2, lab, c, 1);
    } else
        s_text(r.g_x + (r.g_w - tw) / 2, r.g_y + (r.g_h - hchar) / 2, lab, c, 1);
}

static void s_target_text(const MITEM *it, char *b, size_t n)
{
    short g;
    switch (it->kind) {
    case K_SEP:    snprintf(b, n, "Separator line"); break;
    case K_RUN:    snprintf(b, n, "%s%s%s", it->path, it->args ? "  " : "",
                            it->args ? it->args : ""); break;
    case K_FILE:   snprintf(b, n, "Document: %s", it->path); break;
    case K_FOLDER: snprintf(b, n, "Folder: %s", it->path); break;
    case K_GROUP:
        g = s_group(it->path);
        snprintf(b, n, "Section with %d item%s", g >= 0 ? s_groups[g].list.n : 0,
                 g >= 0 && s_groups[g].list.n == 1 ? "" : "s");
        break;
    case K_DRIVES: snprintf(b, n, "Built-in: the drives"); break;
    case K_DOCS:   snprintf(b, n, "Built-in: recently opened documents"); break;
    case K_RECENT: snprintf(b, n, "Built-in: recently used programs"); break;
    default:       snprintf(b, n, "Built-in command"); break;
    }
}

static void s_draw_list(void)
{
    GRECT r = s_list_r;
    if (s_page) { cp_draw_list(); return; }
    short i, x0 = r.g_x + 2, w = r.g_w - 4 - S_SBW;
    short sx = r.g_x + r.g_w - 2 - S_SBW, sy = r.g_y + 2, sh = r.g_h - 4;
    char st[300];

    bevel(&r, 1);
    if (planes >= 4) frame(r.g_x + 1, r.g_y + 1, r.g_w - 2, r.g_h - 2, C_BLACK);
    fill(x0, r.g_y + 2, w, sh, C_WHITE);
    for (i = 0; i < s_vis && s_top + i < nsrows; i++) {
        short row = s_top + i, y = r.g_y + 2 + i * S_ROW;
        short x = x0 + 4 + srows[row].depth * S_INDENT, g;
        MITEM *it = s_item(row);
        int hi = row == s_sel;
        if (hi) fill(x0, y, w, S_ROW, C_BLUE);
        if (it->kind == K_SEP) {
            line(x + 12, y + S_ROW / 2, x0 + w - 8, y + S_ROW / 2, hi ? C_WHITE : C_LBLACK);
            continue;
        }
        if (it->kind == K_GROUP && (g = s_group(it->path)) >= 0) {   /* triangle */
            short p[6], ax = x + 2, ay = y + S_ROW / 2;
            if (s_open[g]) { p[0] = ax - 1; p[1] = ay - 2; p[2] = ax + 7; p[3] = ay - 2; p[4] = ax + 3; p[5] = ay + 2; }
            else { p[0] = ax + 1; p[1] = ay - 4; p[2] = ax + 5; p[3] = ay; p[4] = ax + 1; p[5] = ay + 4; }
            vsf_color(vh, pen(hi ? C_WHITE : C_BLACK));
            v_fillarea(vh, 3, p);
        }
        if (it->icon != IC_NONE) draw_icon(it->icon, x + 12, y + (S_ROW - 12) / 2, hi);
        gtext_fit(x + 12 + ICON_W, y + (S_ROW - hchar) / 2, it->label,
                  x0 + w - (x + 12 + ICON_W) - 4, hi ? C_WHITE : C_BLACK, 1);
    }
    if (!nsrows)
        s_text(x0 + 8, r.g_y + 6, "(the Start menu is empty)", C_LBLACK, 1);

    /* scroll bar: arrows at both ends, a thumb in between */
    fill(sx, sy, S_SBW, sh, C_LWHITE);
    line(sx, sy, sx, sy + sh - 1, C_BLACK);
    {
        short p[6], cx = sx + S_SBW / 2;
        vsf_color(vh, pen(nsrows > s_vis ? C_BLACK : C_LBLACK));
        p[0] = cx - 4; p[1] = sy + 9; p[2] = cx + 4; p[3] = sy + 9; p[4] = cx; p[5] = sy + 4;
        v_fillarea(vh, 3, p);
        p[0] = cx - 4; p[1] = sy + sh - 10; p[2] = cx + 4; p[3] = sy + sh - 10; p[4] = cx; p[5] = sy + sh - 5;
        v_fillarea(vh, 3, p);
        line(sx, sy + S_SBW, sx + S_SBW - 1, sy + S_SBW, C_BLACK);
        line(sx, sy + sh - S_SBW - 1, sx + S_SBW - 1, sy + sh - S_SBW - 1, C_BLACK);
        if (nsrows > s_vis) {
            short track = sh - 2 * S_SBW - 2, th = track * s_vis / nsrows, ty;
            if (th < 8) th = 8;
            ty = sy + S_SBW + 1 + (track - th) * s_top / (nsrows - s_vis);
            {
                GRECT t;
                t.g_x = sx + 1; t.g_y = ty; t.g_w = S_SBW - 1; t.g_h = th;
                fill(t.g_x, t.g_y, t.g_w, t.g_h, C_LWHITE);
                bevel(&t, 0);
            }
        }
    }

    /* the status line: what the selected entry does */
    fill(s_status_r.g_x, s_status_r.g_y, s_status_r.g_w, s_status_r.g_h, C_LWHITE);
    if (s_item(s_sel)) s_target_text(s_item(s_sel), st, sizeof st);
    else snprintf(st, sizeof st, "Select an entry, or add one. Changes apply when you save.");
    cur_font = &font_small;
    gtext_fit(s_status_r.g_x + 2, s_status_r.g_y + 2, st, s_status_r.g_w - 4, C_BLACK, 0);
    cur_font = &font_normal;
}

static void s_draw_all(void)
{
    short i;
    fill(swork.g_x, swork.g_y, swork.g_w, swork.g_h, C_LWHITE);
    s_draw_tabs();
    s_draw_list();
    for (i = 0; i < SB_N; i++) s_draw_button(i, 0);
}

/* draw (part of) the window through its rectangle list */
static void s_redraw_area(const GRECT *area, void (*draw)(void))
{
    GRECT r, scr;
    short clip[4];
    if (swin < 0) return;
    scr.g_x = scr.g_y = 0; scr.g_w = scr_w; scr.g_h = scr_h;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get(swin, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w > 0 && r.g_h > 0) {
        if (clip_rect(area, &r) && clip_rect(&scr, &r)) {
            clip[0] = r.g_x; clip[1] = r.g_y;
            clip[2] = r.g_x + r.g_w - 1; clip[3] = r.g_y + r.g_h - 1;
            set_clip(1, clip);
            draw();
        }
        wind_get(swin, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
    set_clip(0, clip);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

static void s_draw_buttons(void) { short i; for (i = 0; i < SB_N; i++) s_draw_button(i, 0); }

/* after a change: the outline, status line and the buttons that depend on
 * the selection */
static void s_refresh(void)
{
    GRECT a;
    a.g_x = s_list_r.g_x; a.g_y = s_list_r.g_y;
    a.g_w = s_status_r.g_w; a.g_h = s_status_r.g_y + s_status_r.g_h - a.g_y;
    s_redraw_area(&a, s_draw_list);
    a = s_btn[SB_PROG];
    a.g_h = s_btn[SB_DOWN].g_y + s_btn[SB_DOWN].g_h - a.g_y;
    s_redraw_area(&a, s_draw_buttons);
}

/* ---- config pages: drawing and input ------------------------------------ */
static short s_small_h(void) { return font_small.data ? font_small.h : hchar; }

/* text wrapped into lines of width w, at most maxl lines */
static void s_wrap(short x, short y, short w, const char *t, short maxl, short lh, short c)
{
    char ln[200];
    short n = 0;
    while (*t && n < maxl) {
        short k = 0, brk = -1;
        while (t[k] && k < (short)sizeof ln - 1) {
            ln[k] = t[k];
            ln[k + 1] = 0;
            if (text_width(ln) > w) break;
            if (t[k] == ' ') brk = k;
            k++;
        }
        if (t[k] && brk > 0) k = brk;
        ln[k] = 0;
        if (n == maxl - 1 && t[k]) gtext_fit(x, y + n * lh, t, w, c, 0);
        else gtext_fit(x, y + n * lh, ln, w, c, 0);
        t += k;
        while (*t == ' ') t++;
        n++;
    }
}

static void sb_draw(const GRECT *lr, short vis, short n, short top)
{
    GRECT r = *lr;
    short s_vis = vis;
    short sx = r.g_x + r.g_w - 2 - S_SBW, sy = r.g_y + 2, sh = r.g_h - 4;
    short p[6], cx = sx + S_SBW / 2;
    fill(sx, sy, S_SBW, sh, C_LWHITE);
    line(sx, sy, sx, sy + sh - 1, C_BLACK);
    vsf_color(vh, pen(n > s_vis ? C_BLACK : C_LBLACK));
    p[0] = cx - 4; p[1] = sy + 9; p[2] = cx + 4; p[3] = sy + 9; p[4] = cx; p[5] = sy + 4;
    v_fillarea(vh, 3, p);
    p[0] = cx - 4; p[1] = sy + sh - 10; p[2] = cx + 4; p[3] = sy + sh - 10; p[4] = cx; p[5] = sy + sh - 5;
    v_fillarea(vh, 3, p);
    line(sx, sy + S_SBW, sx + S_SBW - 1, sy + S_SBW, C_BLACK);
    line(sx, sy + sh - S_SBW - 1, sx + S_SBW - 1, sy + sh - S_SBW - 1, C_BLACK);
    if (n > s_vis) {
        short track = sh - 2 * S_SBW - 2, th = track * s_vis / n;
        GRECT t;
        if (th < 8) th = 8;
        t.g_x = sx + 1; t.g_y = sy + S_SBW + 1 + (track - th) * top / (n - s_vis);
        t.g_w = S_SBW - 1; t.g_h = th;
        fill(t.g_x, t.g_y, t.g_w, t.g_h, C_LWHITE);
        bevel(&t, 0);
    }
}

static void s_draw_sb(short n, short top) { sb_draw(&s_list_r, s_vis, n, top); }

/* a press in a scroll bar, followed until the button comes up: the arrows
 * step a line and repeat while held, the thumb drags, the track pages
 * toward the mouse (stopping when the thumb reaches it).  *top changes;
 * refresh() redraws after each change. */
static void sb_track(const GRECT *lr, short vis, short n, short *top, short my,
                     void (*refresh)(void))
{
    short sy = lr->g_y + 2, sh = lr->g_h - 4;
    short track = sh - 2 * S_SBW - 2, t0 = sy + S_SBW + 1;
    short th, max = n - vis, mx, mb, ks, grab = -1, dir = 0, first = 1;

    if (max <= 0) {                           /* nothing to scroll */
        do graf_mkstate(&mx, &my, &mb, &ks); while (mb & 1);
        return;
    }
    th = track * vis / n;
    if (th < 8) th = 8;
    if (my < sy + S_SBW) dir = -1;
    else if (my >= sy + sh - S_SBW) dir = 1;
    else {
        short ty = t0 + (track - th) * *top / max;
        if (my >= ty && my < ty + th) grab = my - ty;   /* on the thumb */
    }
    for (;;) {
        short old = *top;
        if (grab >= 0) {
            long pos = my - grab - t0;
            if (track > th) *top = (short)((pos * max + (track - th) / 2) / (track - th));
        } else if (dir) {
            *top += dir;
        } else {                              /* the track: a page at a time */
            short ty = t0 + (track - th) * *top / max;
            if (my < ty) *top -= vis - 1;
            else if (my >= ty + th) *top += vis - 1;
        }
        if (*top > max) *top = max;
        if (*top < 0) *top = 0;
        if (*top != old) refresh();
        evnt_timer(grab >= 0 ? 20 : first ? 300 : dir ? 50 : 120);
        first = 0;
        graf_mkstate(&mx, &my, &mb, &ks);
        if (!(mb & 1)) break;
    }
}

static void cp_draw_box(short x, short y, int on, int hi)
{
    GRECT b;
    b.g_x = x; b.g_y = y; b.g_w = CP_BOX; b.g_h = CP_BOX;
    fill(x, y, CP_BOX, CP_BOX, C_WHITE);
    frame(x, y, CP_BOX, CP_BOX, hi ? C_WHITE : C_BLACK);
    if (hi) frame(x + 1, y + 1, CP_BOX - 2, CP_BOX - 2, C_BLACK);
    if (on) {                                /* a check mark */
        short c = C_BLACK;
        line(x + 2, y + 5, x + 4, y + 7, c); line(x + 2, y + 6, x + 4, y + 8, c);
        line(x + 4, y + 7, x + 8, y + 3, c); line(x + 4, y + 8, x + 8, y + 4, c);
    }
    (void)b;
}

static void cp_draw_list(void)
{
    CPAGE *p = cp_cur();
    GRECT r = s_list_r;
    short i, x0 = r.g_x + 2, w = r.g_w - 4 - S_SBW, sh = r.g_h - 4, lh = s_small_h() + 1;
    char v[200];

    bevel(&r, 1);
    if (planes >= 4) frame(r.g_x + 1, r.g_y + 1, r.g_w - 2, r.g_h - 2, C_BLACK);
    fill(x0, r.g_y + 2, w, sh, C_WHITE);
    cur_font = &font_normal;
    if (!cp_managed(p)) {
        char fn[40], t[400];
        cp_fname(p, fn, sizeof fn);
        snprintf(t, sizeof t, "GoMiNT can show the settings in %s as a list of options "
                 "to switch on and off.", fn);
        s_wrap(x0 + 8, r.g_y + 8, w - 16, t, 3, hchar + 2, C_BLACK);
        snprintf(t, sizeof t, "This is off. Tick \"%s\" above to let GoMiNT read and change "
                 "%s. It keeps every line it doesn't change, and the old file as a .BAK "
                 "copy.", s_manage_lab, fn);
        s_wrap(x0 + 8, r.g_y + 14 + 3 * (hchar + 2), w - 16, t, 5, hchar + 2, C_BLACK);
    } else if (!p->found) {
        s_text(x0 + 8, r.g_y + 6, "The file was not found:", C_BLACK, 1);
        cur_font = &font_small;
        s_wrap(x0 + 8, r.g_y + 8 + hchar, w - 16, p->files, 6, lh, C_LBLACK);
        cur_font = &font_normal;
    } else for (i = 0; i < s_vis && p->top + i < ncrow; i++) {
        short row = p->top + i, y = r.g_y + 2 + i * S_ROW, ty = y + (S_ROW - hchar) / 2;
        CROW *cr = &crow[row];
        int hi = row == p->sel;
        short fg = hi ? C_WHITE : C_BLACK;
        if (cr->kind == CR_HEAD) {
            fill(x0, y, w, S_ROW, C_LWHITE);
            line(x0, y + S_ROW - 1, x0 + w - 1, y + S_ROW - 1, C_LBLACK);
            s_text(x0 + 4, ty, cr->ref >= 0 ? p->sec[cr->ref] : "Other lines", C_BLACK, 1);
            continue;
        }
        if (hi) fill(x0, y, w, S_ROW, C_BLUE);
        if (cr->kind == CR_OPT) {
            short vw, lx = x0 + 6 + CP_BOX + 6;
            int set;
            cp_draw_box(x0 + 6, y + (S_ROW - CP_BOX) / 2, cp_is_on(p, cr->ref), hi);
            cp_shown(p, cr->ref, v, sizeof v, &set);
            cur_font = &font_small;
            vw = text_width(v);
            if (vw > w / 2 - 8) vw = w / 2 - 8;
            if (p->opt[cr->ref].type != CT_BOOL && p->opt[cr->ref].type != CT_SELF)
                gtext_fit(x0 + w - 4 - vw, y + (S_ROW - s_small_h()) / 2, v, vw,
                          hi ? C_WHITE : set ? C_BLACK : C_LBLACK, 0);
            else vw = 0;
            cur_font = &font_normal;
            gtext_fit(lx, ty, p->opt[cr->ref].label, x0 + w - 12 - vw - lx, fg, 1);
        } else {
            const char *t = p->line[cr->ref] + strspn(p->line[cr->ref], " \t");
            int off = *t == '#';
            cp_draw_box(x0 + 6, y + (S_ROW - CP_BOX) / 2, !off, hi);
            if (off) t++;
            cur_font = &font_small;
            gtext_fit(x0 + 6 + CP_BOX + 6, y + (S_ROW - s_small_h()) / 2, t,
                      w - CP_BOX - 18, hi ? C_WHITE : off ? C_LBLACK : C_BLACK, 0);
            cur_font = &font_normal;
        }
    }
    s_draw_sb(p->found ? ncrow : 0, p->top);

    /* help for the selected row */
    fill(s_status_r.g_x, s_status_r.g_y, s_status_r.g_w, s_status_r.g_h, C_LWHITE);
    cur_font = &font_small;
    {
        CROW *cr = cp_selrow();
        char st[300];
        if (!cp_managed(p)) snprintf(st, sizeof st, "Off: GoMiNT leaves this file alone.");
        else if (!p->found) snprintf(st, sizeof st, "Add the file's location to the file = line of the catalog in GoMiNT's CNF folder.");
        else if (cr && cr->kind == CR_OPT) {
            const COPT *op = &p->opt[cr->ref];
            if (op->type == CT_SELF)
            {
                CPAGE *q = cp_self_page(p, cr->ref);
                snprintf(st, sizeof st, "%s  This copy: %s%s", op->help, self_path,
                         !q ? "  (No such tab.)" : cp_managed(q) ? "" : "  Ticking it lets GoMiNT edit that file.");
            }
            else
            snprintf(st, sizeof st, "%s%s%s%s", op->help, *op->def ? "  Default: " : "",
                     op->type == CT_BOOL ? (cp_truthy(op->def) ? "Yes." : "No.") : op->def,
                     *op->def && op->type != CT_BOOL ? "." : "");
        } else if (cr && cr->kind == CR_LINE)
            snprintf(st, sizeof st, "A line of %s that GoMiNT shows as it is. The box switches it "
                     "on and off (#); Change edits it.", base_name(p->path));
        else
            snprintf(st, sizeof st, "%s - changes are written when you save and take effect "
                     "when the computer restarts.", p->path);
        s_wrap(s_status_r.g_x + 2, s_status_r.g_y + 2, s_status_r.g_w - 4, st, 2, lh, C_BLACK);
    }
    cur_font = &font_normal;
}

/* tabs: Start Menu, then one per catalog */

static const char *s_tab_label(short k) { return k ? cpage[k - 1]->title : "Start Menu"; }

static void s_draw_tabs(void)
{
    short k, y = s_tab[0].g_y + s_tab[0].g_h;
    fill(swork.g_x, swork.g_y, swork.g_w, y + 4 - swork.g_y, C_LWHITE);
    for (k = 0; k <= ncpage; k++) {
        GRECT r = s_tab[k];
        int on = k == s_page;
        short tw;
        fill(r.g_x + 1, r.g_y + 1, r.g_w - 2, r.g_h - 2, on ? C_BLUE : C_LWHITE);
        bevel(&r, on);
        cur_font = &font_normal;
        tw = text_width(s_tab_label(k));
        s_text(r.g_x + (r.g_w - tw) / 2, r.g_y + (r.g_h - hchar) / 2, s_tab_label(k),
               on ? C_WHITE : C_BLACK, 1);
    }
    line(swork.g_x + S_M, y + 3, swork.g_x + swork.g_w - S_M - 1, y + 3, C_LBLACK);
    if (s_page && !cp_cur()->self) {        /* the opt-in box */
        GRECT m = s_manage_r;
        cp_draw_box(m.g_x, m.g_y + (m.g_h - CP_BOX) / 2, cp_managed(cp_cur()), 0);
        cur_font = &font_normal;
        s_text(m.g_x + CP_BOX + 6, m.g_y + (m.g_h - hchar) / 2, s_manage_lab, C_BLACK, 1);
    }
}

static void s_draw_all(void);

static void s_switch_page(short k)
{
    if (k == s_page || k < 0 || k > ncpage) return;
    s_page = k;
    if (k) cp_rows(cp_cur());
    s_layout();                              /* the box on the tab row */
    s_redraw_area(&swork, s_draw_all);
}

static void cp_list_click(short mx, short my)
{
    CPAGE *p = cp_cur();
    short sx = s_list_r.g_x + s_list_r.g_w - 2 - S_SBW, sy = s_list_r.g_y + 2;
    short row, mb, ks;
    if (!p->found) return;
    if (mx >= sx) {
        sb_track(&s_list_r, s_vis, ncrow, &p->top, my, s_refresh);
        return;
    }
    row = p->top + (my - sy) / S_ROW;
    if (row >= ncrow || crow[row].kind == CR_HEAD) return;
    p->sel = row;
    if (mx < s_list_r.g_x + 2 + 6 + CP_BOX + 3) {    /* the box */
        cp_toggle(p);
        cp_rows(p);
        s_refresh();
        do graf_mkstate(&mx, &my, &mb, &ks); while (mb & 1);
        return;
    }
    s_refresh();
    do graf_mkstate(&mx, &my, &mb, &ks); while (mb & 1);
    {   /* a second click soon after: change */
        short mx2, my2, br, kr2, ev, msgd[8];
        ev = evnt_multi(MU_BUTTON | MU_TIMER, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msgd, 250L, &mx2, &my2, &mb, &ks, &kr2, &br);
        if ((ev & MU_BUTTON) && in_rect(mx2, my2, &s_list_r) &&
            p->top + (my2 - sy) / S_ROW == p->sel) {
            do graf_mkstate(&mx2, &my2, &mb, &ks); while (mb & 1);
            cp_change_sel(p, mx2, my2);
            cp_rows(p);
            s_refresh();
        }
    }
}

static void cp_button(short b)
{
    CPAGE *p = cp_cur();
    CROW *r = cp_selrow();
    switch (b) {
    case SB_PROG: cp_toggle(p); break;
    case SB_DOC:  cp_change_sel(p, s_btn[b].g_x, s_btn[b].g_y + s_btn[b].g_h); break;
    case SB_FOLDER:
        if (r && r->kind == CR_OPT) {
            if (p->opt[r->ref].type == CT_SELF) { if (cp_self_on(p, r->ref)) cp_self_toggle(p, r->ref); }
            else cp_unset(p, r->ref);
        }
        break;
    case SB_SECTION: cp_add_line(p); break;
    case SB_BUILTIN: cp_remove_line(p); break;
    }
    cp_rows(p);
    cp_scroll_to(p);
}

static void cp_key(short kr)
{
    CPAGE *p = cp_cur();
    short scan = (kr >> 8) & 0xff, ch = kr & 0xff, s = p->sel, d = 0;
    if (scan == 0x48) d = -1;
    else if (scan == 0x50) d = 1;
    if (d) {                                 /* skip the headings */
        do s += d; while (s >= 0 && s < ncrow && crow[s].kind == CR_HEAD);
        if (s >= 0 && s < ncrow) { p->sel = s; cp_scroll_to(p); s_refresh(); }
        return;
    }
    if (ch == ' ') cp_toggle(p);
    else if (ch == 13 || scan == 0x72) cp_change_sel(p, s_btn[SB_DOC].g_x, s_btn[SB_DOC].g_y + s_btn[SB_DOC].g_h);
    else if (scan == 0x53) cp_remove_line(p);
    else return;
    cp_rows(p);
    cp_scroll_to(p);
    s_refresh();
}

/* ---- dialogs ------------------------------------------------------------ */
static void s_strip_bars(char *s)
{
    for (; *s; s++) if (*s == '|') *s = '/';
}

/* edit the label (and a program's arguments) in an AES dialog */
static int s_edit(MITEM *it, const char *title)
{
    static char t_name[] = "Name:      ______________________________";
    static char t_args[] = "Arguments: ______________________________";
    static char valid[] = "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXX";
    static char name[31], args[31];
    static char s_ok[] = "OK", s_cancel[] = "Cancel";
    static char head[40];
    static TEDINFO te[2];
    static OBJECT tree[6];
    int prog = it->kind == K_RUN;
    short x, y, w, h, i, r, rows = prog ? 8 : 7;

    strncpy(head, title, sizeof head - 1);
    strncpy(name, it->label, 30); name[30] = 0;
    strncpy(args, it->args ? it->args : "", 30); args[30] = 0;
    memset(te, 0, sizeof te);
    te[0].te_ptext = name; te[0].te_ptmplt = t_name; te[0].te_pvalid = valid;
    te[1].te_ptext = args; te[1].te_ptmplt = t_args; te[1].te_pvalid = valid;
    for (i = 0; i < 2; i++) {
        te[i].te_font = IBM; te[i].te_just = TE_LEFT; te[i].te_color = 0x1180;
        te[i].te_txtlen = 31; te[i].te_tmplen = (short)strlen(t_name) + 1;
    }
    memset(tree, 0, sizeof tree);
    for (i = 0; i < 6; i++) { tree[i].ob_next = i + 1; tree[i].ob_head = tree[i].ob_tail = -1; }
    tree[0].ob_next = -1; tree[0].ob_head = 1; tree[0].ob_tail = 5; tree[5].ob_next = 0;
    tree[0].ob_type = G_BOX; tree[0].ob_flags = OF_FL3DBAK; tree[0].ob_state = OS_OUTLINED;
    tree[0].ob_spec.index = 0x00021100L;
    tree[0].ob_x = 0; tree[0].ob_y = 0; tree[0].ob_width = 46; tree[0].ob_height = rows;
    tree[1].ob_type = G_STRING; tree[1].ob_spec.free_string = head;
    tree[1].ob_x = 2; tree[1].ob_y = 1; tree[1].ob_width = (short)strlen(head); tree[1].ob_height = 1;
    tree[2].ob_type = G_FTEXT; tree[2].ob_flags = OF_EDITABLE; tree[2].ob_spec.tedinfo = &te[0];
    tree[2].ob_x = 2; tree[2].ob_y = 3; tree[2].ob_width = 41; tree[2].ob_height = 1;
    tree[3].ob_type = G_FTEXT; tree[3].ob_flags = prog ? OF_EDITABLE : OF_HIDETREE;
    tree[3].ob_spec.tedinfo = &te[1];
    tree[3].ob_x = 2; tree[3].ob_y = 4; tree[3].ob_width = 41; tree[3].ob_height = 1;
    tree[4].ob_type = G_BUTTON; tree[4].ob_flags = OF_SELECTABLE | OF_EXIT | OF_FL3DACT;
    tree[4].ob_spec.free_string = s_cancel;
    tree[4].ob_x = 22; tree[4].ob_y = rows - 2; tree[4].ob_width = 10; tree[4].ob_height = 1;
    tree[5].ob_type = G_BUTTON;
    tree[5].ob_flags = OF_SELECTABLE | OF_DEFAULT | OF_EXIT | OF_LASTOB | OF_FL3DACT;
    tree[5].ob_spec.free_string = s_ok;
    tree[5].ob_x = 34; tree[5].ob_y = rows - 2; tree[5].ob_width = 10; tree[5].ob_height = 1;
    for (i = 0; i < 6; i++) rsrc_obfix(tree, i);

    wind_update(BEG_UPDATE);
    form_center(tree, &x, &y, &w, &h);
    form_dial(FMD_START, 0, 0, 0, 0, x, y, w, h);
    objc_draw(tree, 0, 8, x, y, w, h);
    r = form_do(tree, 2) & 0x7fff;
    tree[r].ob_state &= ~OS_SELECTED;
    form_dial(FMD_FINISH, 0, 0, 0, 0, x, y, w, h);
    wind_update(END_UPDATE);
    if (r != 5) return 0;

    s_strip_bars(name); s_strip_bars(args);
    if (*trim(name)) strncpy(it->label, trim(name), LABEL_LEN - 1);
    if (prog) { free(it->args); it->args = *trim(args) ? xstrdup(trim(args)) : NULL; }
    return 1;
}

/* the file selector; folder: give back the folder that was open */
static int s_fsel(const char *title, char *out, size_t n, int folder)
{
    char path[256], file[64] = "", *p;
    short btn = 0;
    strncpy(path, s_lastdir, sizeof path - 1);
    path[sizeof path - 1] = 0;
    if (!fsel_exinput(path, file, &btn, (char *)title) || !btn) return 0;
    strncpy(s_lastdir, path, sizeof s_lastdir - 1);
    if ((p = strrchr(path, '\\')) != NULL) p[1] = 0;   /* drop the mask */
    if (folder) snprintf(out, n, "%s", path);
    else {
        if (!*file) return 0;
        snprintf(out, n, "%s%s", path, file);
    }
    return 1;
}

/* ---- editing ------------------------------------------------------------ */
static void s_where(short *sec, short *pos)
{
    MITEM *it = s_item(s_sel);
    short g;
    if (!it) { *sec = -1; *pos = s_start.n; return; }
    if (it->kind == K_GROUP && (g = s_group(it->path)) >= 0 && s_open[g]) {
        *sec = g; *pos = s_groups[g].list.n; return;
    }
    *sec = srows[s_sel].sec;
    *pos = srows[s_sel].idx + 1;
}

/* add an entry "label | target" (as in gomint.cnf) where the user wants it */
static MITEM *s_add(const char *label, const char *target)
{
    MLIST tmp;
    char buf[400];
    short sec, pos;
    memset(&tmp, 0, sizeof tmp);
    snprintf(buf, sizeof buf, "%s | %s", label, target);
    add_cfg_item(&tmp, buf);
    if (!tmp.n) { free(tmp.it); return NULL; }
    s_where(&sec, &pos);
    if (!s_fits(&tmp.it[0], sec)) { ml_free(&tmp); return NULL; }
    if (!ml_insert(s_list(sec), pos, &tmp.it[0])) { ml_free(&tmp); return NULL; }
    free(tmp.it);
    s_dirty = 1;
    s_select(sec, pos);
    return s_item(s_sel);
}

static void s_add_sep(void)
{
    MITEM it;
    short sec, pos;
    memset(&it, 0, sizeof it);
    it.kind = K_SEP;
    s_where(&sec, &pos);
    if (ml_insert(s_list(sec), pos, &it)) { s_dirty = 1; s_select(sec, pos); }
}

static void s_stem(const char *path, char *label, size_t n)
{
    char *dot;
    snprintf(label, n, "%s", base_name(path));
    if ((dot = strrchr(label, '.')) != NULL && dot != label) *dot = 0;
}

static void s_add_file(int doc)
{
    char path[256], label[LABEL_LEN];
    if (!s_fsel(doc ? "Add a document to the menu" : "Add a program to the menu",
                path, sizeof path, 0)) return;
    if (!doc && !is_exec(path) &&
        form_alert(1, "[2][That file isn't a program.|Add it as a document?][Add|Cancel]") != 1)
        return;
    s_stem(path, label, sizeof label);
    s_add(label, path);
}

static void s_add_folder(void)
{
    char path[256], label[LABEL_LEN], *e;
    if (!s_fsel("Open the folder, then click OK", path, sizeof path, 1)) return;
    if (strlen(path) <= 3) snprintf(label, sizeof label, "Drive %c", toupper((unsigned char)path[0]));
    else {
        path[strlen(path) - 1] = 0;          /* name of the last folder */
        snprintf(label, sizeof label, "%s", base_name(path));
        e = path + strlen(path); e[0] = '\\'; e[1] = 0;
    }
    s_add(label, path);
}

static void s_new_section(const char *name, int ask)
{
    char n[LABEL_LEN], tgt[LABEL_LEN + 2];
    short k = 1, g;
    MITEM *it;
    if (s_ngroups == MAX_GROUPS) {
        form_alert(1, "[1][There's no room for more|sections (16 at most).][ OK ]");
        return;
    }
    snprintf(n, sizeof n, "%s", name);
    while (s_group(n) >= 0 || !strcasecmp(n, "Start"))
        snprintf(n, sizeof n, "%s %d", name, ++k);
    g = s_ngroups++;
    memset(&s_groups[g], 0, sizeof s_groups[g]);
    strncpy(s_groups[g].name, n, LABEL_LEN - 1);
    s_open[g] = 1;
    snprintf(tgt, sizeof tgt, "@%s", n);
    if ((it = s_add(n, tgt)) == NULL) { s_ngroups--; return; }
    if (ask) { s_refresh(); s_edit(it, "Name the new section:"); }
}

static void s_builtin_menu(void)
{
    MLIST *m = calloc(1, sizeof(MLIST));
    MITEM pick;
    short i;
    if (!m) return;
    for (i = 0; i < S_NBUILTIN; i++) {
        MITEM *it = ml_add(m, s_builtins[i].label, K_ACTION, s_builtins[i].icon);
        if (it) it->action = i;
    }
    memset(&pick, 0, sizeof pick);
    if (run_menu(m, s_btn[SB_BUILTIN].g_x, s_btn[SB_BUILTIN].g_y + s_btn[SB_BUILTIN].g_h, 0, &pick)) {
        i = pick.action;
        free(pick.path); free(pick.args);
        if (i >= 0 && i < S_NBUILTIN) s_add(s_builtins[i].label, s_builtins[i].kw);
    }
    ml_free(m);
    free(m);
}

static void s_remove(void)
{
    MITEM *it = s_item(s_sel), gone;
    short sec, idx, g;
    char a[160];
    if (!it) return;
    if (it->kind == K_GROUP && (g = s_group(it->path)) >= 0 && s_groups[g].list.n) {
        snprintf(a, sizeof a, "[2][Remove the section|\"%.24s\"|and everything in it?][Remove|Cancel]",
                 it->label);
        if (form_alert(2, a) != 1) return;
    }
    sec = srows[s_sel].sec; idx = srows[s_sel].idx;
    ml_take(s_list(sec), idx, &gone);
    free(gone.path); free(gone.args);
    s_dirty = 1;
    if (idx >= s_list(sec)->n) idx = s_list(sec)->n - 1;
    if (idx >= 0) s_select(sec, idx);
    else if (sec >= 0) {                     /* emptied a section: select it */
        short p = s_parent(s_sel);
        s_rows();
        s_sel = p < nsrows ? p : -1;
        s_clamp_top();
    } else { s_rows(); s_sel = -1; }
}

/* move the selected entry up (dir -1) or down (+1): past its neighbour,
 * into an open section next to it, or out of the section it's in */
static int s_move(short dir)
{
    MITEM *it = s_item(s_sel), moving;
    MLIST *m;
    short sec, idx, g, p, to_sec, to_pos;
    if (!it) return 0;
    sec = srows[s_sel].sec; idx = srows[s_sel].idx;
    m = s_list(sec);
    if (idx + dir >= 0 && idx + dir < m->n) {
        MITEM *nb = &m->it[idx + dir];
        if (nb->kind == K_GROUP && (g = s_group(nb->path)) >= 0 && s_open[g] && s_fits(it, g)) {
            to_sec = g;                      /* into the open section */
            to_pos = dir < 0 ? s_groups[g].list.n : 0;
        } else {                             /* swap with the neighbour */
            MITEM t = m->it[idx];
            m->it[idx] = m->it[idx + dir];
            m->it[idx + dir] = t;
            s_dirty = 1;
            s_select(sec, idx + dir);
            return 1;
        }
    } else {
        if (sec < 0 || (p = s_parent(s_sel)) < 0) return 0;   /* top of the menu */
        to_sec = srows[p].sec;               /* out, next to the section */
        to_pos = srows[p].idx + (dir > 0);
    }
    ml_take(m, idx, &moving);
    if (!ml_insert(s_list(to_sec), to_pos, &moving)) {
        ml_insert(m, idx, &moving);
        return 0;
    }
    s_dirty = 1;
    s_select(to_sec, to_pos);
    return 1;
}

static void s_toggle(short row)
{
    MITEM *it = s_item(row);
    short g, sec, idx;
    if (!it || it->kind != K_GROUP || (g = s_group(it->path)) < 0) return;
    sec = srows[row].sec; idx = srows[row].idx;
    s_open[g] = !s_open[g];
    s_select(sec, idx);
}

static void s_rename(void)
{
    MITEM *it = s_item(s_sel);
    if (it && it->kind != K_SEP && s_edit(it, "Rename the menu entry:")) s_dirty = 1;
}

/* ---- saving ------------------------------------------------------------- */
static const char *s_keyword(const MITEM *it)
{
    static const struct { short action; const char *kw; } acts[] = {
        { A_HIDEOTHERS, "#hideothers" }, { A_SHOWALL, "#showall" },
        { A_SETTINGS, "#settings" }, { A_ABOUT, "#about" },
        { A_QUIT, "#quit" }, { A_SHUTDOWN, "#shutdown" },
    };
    short i;
    if (it->kind == K_DRIVES) return "#drives";
    if (it->kind == K_DOCS) return "#documents";
    if (it->kind == K_RECENT) return "#apps";
    for (i = 0; i < (short)(sizeof acts / sizeof *acts); i++)
        if (acts[i].action == it->action) return acts[i].kw;
    return "#about";
}

static void s_write_items(FILE *f, const MLIST *m)
{
    short i;
    for (i = 0; i < m->n; i++) {
        const MITEM *it = &m->it[i];
        if (it->kind == K_SEP) { fprintf(f, "item = -\n"); continue; }
        fprintf(f, "item = %-16s | ", it->label);
        if (it->kind == K_GROUP) fprintf(f, "@%s\n", it->path);
        else if (it->kind == K_RUN || it->kind == K_FILE || it->kind == K_FOLDER)
            fprintf(f, "%s%s%s\n", it->path, it->args ? " | " : "", it->args ? it->args : "");
        else fprintf(f, "%s\n", s_keyword(it));
    }
}

/* name the sections after their entries ("Programs", "Programs 2"...),
 * keep only the ones the menu can reach, and order them as they appear */
static short s_tidy(short order[MAX_GROUPS])
{
    char names[MAX_GROUPS][LABEL_LEN];
    short n = 0, i, k, q, sec, g;
    char seen[MAX_GROUPS];
    MLIST *m;

    memset(seen, 0, sizeof seen);
    for (q = -1; q < n; q++) {               /* breadth first from [Start] */
        sec = q < 0 ? -1 : order[q];
        m = s_list(sec);
        for (i = 0; i < m->n; i++) {
            if (m->it[i].kind != K_GROUP || (g = s_group(m->it[i].path)) < 0 || seen[g])
                continue;
            seen[g] = 1;
            order[n] = g;
            snprintf(names[n], LABEL_LEN, "%s", m->it[i].label);
            s_strip_bars(names[n]);
            for (k = 0; names[n][k]; k++) if (names[n][k] == ']' || names[n][k] == '[') names[n][k] = ' ';
            {
                char base[LABEL_LEN];
                short j, c = 1, clash;
                snprintf(base, sizeof base, "%s", trim(names[n]));
                if (!*base) snprintf(base, sizeof base, "Section");
                snprintf(names[n], LABEL_LEN, "%s", base);
                do {
                    clash = !strcasecmp(names[n], "Start");
                    for (j = 0; j < n && !clash; j++) clash = !strcasecmp(names[j], names[n]);
                    if (clash) snprintf(names[n], LABEL_LEN, "%.30s %d", base, ++c);
                } while (clash);
            }
            n++;
        }
    }
    /* point every section entry at the new name, then rename */
    for (sec = -1; sec < s_ngroups; sec++) {
        m = s_list(sec);
        for (i = 0; i < m->n; i++)
            if (m->it[i].kind == K_GROUP && (g = s_group(m->it[i].path)) >= 0)
                for (k = 0; k < n; k++)
                    if (order[k] == g) {
                        free(m->it[i].path);
                        m->it[i].path = xstrdup(names[k]);
                        break;
                    }
    }
    /* (two passes: s_group() above still had to find the old names) */
    for (k = 0; k < n; k++) {
        memset(s_groups[order[k]].name, 0, LABEL_LEN);
        strncpy(s_groups[order[k]].name, names[k], LABEL_LEN - 1);
    }
    return n;
}

static int s_save(void)
{
    char path[256], src[256], tmp[256], bak[256], line[512], *b;
    short order[MAX_GROUPS], n, k, i;
    FILE *in, *out;
    long pending = 0;                        /* blank lines not yet written */

    /* sections are renamed after their entries; s_tidy needs every entry
     * to still find its section by the old name, so it runs first */
    n = s_tidy(order);

    /* read the file GoMiNT started with; write gomint.cnf next to it (an
     * old gomint.cnf becomes gomint.bak) */
    if (*cfg_path) snprintf(src, sizeof src, "%s", cfg_path);
    else snprintf(src, sizeof src, "%s%s", cfg_dir, CFG_NAME);
    snprintf(path, sizeof path, "%s", src);
    b = (char *)base_name(path);
    if (strcasecmp(b, CFG_NAME)) strcpy(b, CFG_NAME);   /* keep GOMINT.CNF's case */
    snprintf(tmp, sizeof tmp, "%s", path);
    b = (char *)base_name(tmp); strcpy(b, "gomint.tmp");
    snprintf(bak, sizeof bak, "%s", path);
    b = (char *)base_name(bak); strcpy(b, "gomint.bak");

    if ((out = fopen(tmp, "w")) == NULL) {
        form_alert(1, "[3][GoMiNT could not write|its settings file.][ OK ]");
        return 0;
    }
    if ((in = fopen(src, "r")) != NULL) {    /* keep every non-menu line */
        while (fgets(line, sizeof line, in)) {
            char key[16], *t = line, *eq;
            size_t l;
            while (*t == ' ' || *t == '\t') t++;
            if (*t == '[') continue;
            if ((eq = strchr(t, '=')) != NULL && *t != '#' && *t != ';') {
                l = (size_t)(eq - t);
                if (l >= sizeof key) l = sizeof key - 1;
                memcpy(key, t, l); key[l] = 0;
                if (!strcasecmp(trim(key), "item")) continue;
            }
            if (!*trim(t)) { pending++; continue; }
            while (pending > 0) { fputc('\n', out); pending--; }
            fputs(line, out);
            if (line[strlen(line) - 1] != '\n') fputc('\n', out);
        }
        fclose(in);
    }
    fprintf(out, "\n# Start menu (written by GoMiNT Settings)\n[Start]\n");
    s_write_items(out, &s_start);
    for (k = 0; k < n; k++) {
        fprintf(out, "\n[%s]\n", s_groups[order[k]].name);
        s_write_items(out, &s_groups[order[k]].list);
    }
    if (fclose(out) != 0) {
        remove(tmp);
        form_alert(1, "[3][GoMiNT could not write|its settings file.][ OK ]");
        return 0;
    }
    if (s_keep_bak && !strcmp(src, path)) remove(src);
    else { remove(bak); rename(src, bak); }
    if (rename(tmp, path) != 0) {
        if (!s_keep_bak) rename(bak, src);
        form_alert(1, "[3][GoMiNT could not replace|its settings file.][ OK ]");
        return 0;
    }

    snprintf(cfg_path, sizeof cfg_path, "%s", path);
    /* use the new menu now: the reachable sections, in order */
    ml_free(&start_list);
    for (i = 0; i < ngroups; i++) ml_free(&groups[i].list);
    start_list = s_start;
    memset(&s_start, 0, sizeof s_start);
    for (k = 0; k < n; k++) {
        groups[k] = s_groups[order[k]];
        memset(&s_groups[order[k]], 0, sizeof s_groups[0]);
    }
    for (i = 0; i < s_ngroups; i++) ml_free(&s_groups[i].list);   /* unreachable */
    ngroups = n;
    s_ngroups = 0;
    if (!start_list.n) default_start_menu();
    s_dirty = 0;
    return 1;
}

/* save every page that changed; a changed config file asks to restart */
static int s_save_all(void)
{
    short k;
    int any = 0;
    CPAGE *g = cp_self();
    int mine = g && g->dirty;
    s_keep_bak = 0;
    if (mine) {                              /* GoMiNT's own settings first */
        if (!cp_save(g)) return 0;
        s_keep_bak = 1;
    }
    if (s_dirty && !s_save()) { s_keep_bak = 0; return 0; }
    if (!s_save_opts(s_keep_bak || mine))
        form_alert(1, "[3][GoMiNT could not write|its settings file.][ OK ]");
    s_keep_bak = 0;
    s_manage_touched = 0;
    if (mine) restart_me = 1;                /* fonts, bar, icons: start afresh */
    for (k = 0; k < ncpage; k++)
        if (cpage[k]->dirty && !cpage[k]->self) {
            if (!cp_save(cpage[k])) return 0;
            any = 1;
        }
    cp_restart = 0;
#ifdef SHOTS
    if (cp_quiet) return 1;
#endif
    if (any && form_alert(1, "[2][The new settings take effect|when the computer restarts.]"
                             "[Restart Now|Later]") == 1) cp_restart = 1;
    return 1;
}

/* ---- the window ----------------------------------------------------------- */
static void s_free_copy(void)
{
    short i;
    cp_free_all();
    ml_free(&s_start);
    for (i = 0; i < s_ngroups; i++) ml_free(&s_groups[i].list);
    s_ngroups = 0;
}

static void settings_close(int ask)
{
    if (swin < 0) return;
    cp_restart = 0;
    if (ask && (s_dirty || s_manage_dirty || cp_any_dirty())) {
        short r = form_alert(1, "[2][Save your changes?][Save|Don't Save|Cancel]");
        if (r == 3) return;
        if (r == 1 && !s_save_all()) return;
    }
    wind_close(swin);
    wind_delete(swin);
    swin = -1;
    s_free_copy();
    if (s_manage_dirty || s_manage_touched) {   /* not saved: as it was */
        snprintf(opt_manage, sizeof opt_manage, "%s", s_manage_orig);
        s_manage_dirty = s_manage_touched = 0;
    }
    if (cp_restart) { cp_restart = 0; begin_shutdown(SHUT_BOOT); }
}

static void settings_open(void)
{
    short i, kind = NAME | CLOSER | MOVER, ox, oy, ow, oh, x, y;
    if (swin >= 0) { wind_set(swin, WF_TOP, 0, 0, 0, 0); return; }

    ml_copy(&s_start, &start_list);
    for (i = 0; i < ngroups; i++) {
        memset(&s_groups[i], 0, sizeof s_groups[i]);
        strncpy(s_groups[i].name, groups[i].name, LABEL_LEN - 1);
        ml_copy(&s_groups[i].list, &groups[i].list);
    }
    s_ngroups = ngroups;
    memset(s_open, 0, sizeof s_open);
    s_sel = -1; s_top = 0; s_dirty = 0;
    s_rows();
    snprintf(s_manage_orig, sizeof s_manage_orig, "%s", opt_manage);
    s_manage_dirty = 0;
    cp_load_all();                           /* the config file pages */
    s_page = 0;

    s_fit_rows();
    swork.g_w = s_work_w(); swork.g_h = s_work_h();
    x = (scr_w - swork.g_w) / 2;
    y = menu_ceil() + (menu_floor() - menu_ceil() - swork.g_h) / 2;
    if (y < hbox + 24) y = hbox + 24;
    wind_calc(WC_BORDER, kind, x, y, swork.g_w, swork.g_h, &ox, &oy, &ow, &oh);
    if (oy < hbox + 1) { y += hbox + 1 - oy; oy = hbox + 1; }
    swin = wind_create(kind, ox, oy, ow, oh);
    if (swin < 0) {
        form_alert(1, "[3][GoMiNT: no window available|for the settings.][ OK ]");
        s_free_copy();
        return;
    }
    wind_set_str(swin, WF_NAME, s_title);
    wind_open(swin, ox, oy, ow, oh);
    wind_get(swin, WF_WORKXYWH, &swork.g_x, &swork.g_y, &swork.g_w, &swork.g_h);
    s_layout();
}

static void settings_moved(const short *msg)
{
    wind_set(swin, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
    wind_get(swin, WF_WORKXYWH, &swork.g_x, &swork.g_y, &swork.g_w, &swork.g_h);
    s_layout();
}

/* returns 1 when the button was released over it */
static int s_press(short b)
{
    short mx, my, mb, ks, in = 1, was = -1;
    if (!s_enabled(b)) return 0;
    wind_update(BEG_MCTRL);
    do {
        graf_mkstate(&mx, &my, &mb, &ks);
        in = in_rect(mx, my, &s_btn[b]);
        if (in != was) {
            was = in;
            graf_mouse(M_OFF, NULL); s_draw_button(b, in); graf_mouse(M_ON, NULL);
        }
        if (mb & 1) evnt_timer(20);
    } while (mb & 1);
    if (in) { graf_mouse(M_OFF, NULL); s_draw_button(b, 0); graf_mouse(M_ON, NULL); }
    wind_update(END_MCTRL);
    return in;
}

static void s_button(short b)
{
    if (s_page && b < SB_CANCEL) { cp_button(b); s_refresh(); return; }
    switch (b) {
    case SB_PROG:    s_add_file(0); break;
    case SB_DOC:     s_add_file(1); break;
    case SB_FOLDER:  s_add_folder(); break;
    case SB_SECTION: s_new_section("New Section", 1); break;
    case SB_BUILTIN: s_builtin_menu(); break;
    case SB_SEP:     s_add_sep(); break;
    case SB_RENAME:  s_rename(); break;
    case SB_REMOVE:  s_remove(); break;
    case SB_UP:      s_move(-1); break;
    case SB_DOWN:    s_move(1); break;
    case SB_CANCEL:  settings_close(0); return;
    case SB_SAVE:
        if (s_save_all()) {
            short rs = cp_restart;
            s_dirty = 0;
            { short k; for (k = 0; k < ncpage; k++) cpage[k]->dirty = 0; }
            settings_close(0);
            if (rs) begin_shutdown(SHUT_BOOT);
        }
        return;
    }
    s_refresh();
}

/* a click in the outline: select, open/close a section, drag to move,
 * double click to rename; the scroll bar scrolls */
static void s_list_click(short mx, short my)
{
    short sx = s_list_r.g_x + s_list_r.g_w - 2 - S_SBW, sy = s_list_r.g_y + 2;
    short row, mb, ks;

    if (mx >= sx) {                          /* scroll bar */
        sb_track(&s_list_r, s_vis, nsrows, &s_top, my, s_refresh);
        s_clamp_top();
        return;
    }
    row = s_top + (my - sy) / S_ROW;
    if (row >= nsrows) {                     /* below the entries */
        if (s_sel >= 0) { s_sel = -1; s_refresh(); }
        return;
    }
    {   /* the triangle of a section */
        MITEM *it = s_item(row);
        short tx = s_list_r.g_x + 2 + 4 + srows[row].depth * S_INDENT;
        if (it->kind == K_GROUP && mx >= tx - 2 && mx < tx + 10) {
            s_toggle(row);
            s_refresh();
            return;
        }
    }
    if (row != s_sel) { s_sel = row; s_refresh(); }

    /* drag: step the entry up or down while the pointer is held */
    wind_update(BEG_MCTRL);
    {
        int moved = 0;
        do {
            short r;
            graf_mkstate(&mx, &my, &mb, &ks);
            r = s_top + (my - sy) / S_ROW;
            if (my < sy) r = s_top - 1;
            if (r < 0) r = 0;
            if (r >= nsrows) r = nsrows - 1;
            if (r != s_sel && (mb & 1)) {
                if (s_move(r < s_sel ? -1 : 1)) { moved = 1; s_refresh(); }
                else evnt_timer(40);
            } else if (mb & 1) evnt_timer(20);
        } while (mb & 1);
        wind_update(END_MCTRL);
        if (moved) return;
    }
    /* a second click soon after: rename */
    {
        short mx2, my2, br, kr2, ev, msgd[8];
        ev = evnt_multi(MU_BUTTON | MU_TIMER, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msgd, 250L, &mx2, &my2, &mb, &ks, &kr2, &br);
        if ((ev & MU_BUTTON) && in_rect(mx2, my2, &s_list_r) &&
            s_top + (my2 - sy) / S_ROW == s_sel) {
            do graf_mkstate(&mx2, &my2, &mb, &ks); while (mb & 1);
            s_rename();
            s_refresh();
        }
    }
}

static void settings_click(short mx, short my)
{
    short b;
    for (b = 0; b <= ncpage; b++)
        if (in_rect(mx, my, &s_tab[b])) { s_switch_page(b); return; }
    if (s_page && !cp_cur()->self && in_rect(mx, my, &s_manage_r)) {
        short mb, ks;
        cp_manage_toggle(cp_cur());
        cp_rows(cp_cur());
        s_redraw_area(&swork, s_draw_all);
        do graf_mkstate(&mx, &my, &mb, &ks); while (mb & 1);
        return;
    }
    if (in_rect(mx, my, &s_list_r)) {
        if (s_page) cp_list_click(mx, my); else s_list_click(mx, my);
        return;
    }
    for (b = 0; b < SB_N; b++)
        if (in_rect(mx, my, &s_btn[b])) {
            if (s_press(b)) s_button(b);
            return;
        }
}

/* keys while the settings window is in front */
static void settings_key(short kr)
{
    short scan = (kr >> 8) & 0xff, ch = kr & 0xff;
    if (ch == 27) { settings_close(1); return; }
    if (ch == 9) {                           /* Tab: the next page */
        s_switch_page(s_page < ncpage ? s_page + 1 : 0);
        return;
    }
    if (s_page) { cp_key(kr); return; }
    if (scan == 0x48 && s_sel > 0) { s_sel--; s_scroll_to(s_sel); s_refresh(); }
    else if (scan == 0x48 && s_sel < 0 && nsrows) { s_sel = 0; s_refresh(); }
    else if (scan == 0x50 && s_sel < nsrows - 1) { s_sel++; s_scroll_to(s_sel); s_refresh(); }
    else if (scan == 0x53 && s_sel >= 0) { s_remove(); s_refresh(); }      /* Delete */
    else if ((ch == 13 || scan == 0x72) && s_sel >= 0) { s_rename(); s_refresh(); }
    else if (scan == 0x4d && s_item(s_sel) && s_item(s_sel)->kind == K_GROUP) { /* right */
        short g = s_group(s_item(s_sel)->path);
        if (g >= 0 && !s_open[g]) { s_toggle(s_sel); s_refresh(); }
    } else if (scan == 0x4b && s_item(s_sel) && s_item(s_sel)->kind == K_GROUP) { /* left */
        short g = s_group(s_item(s_sel)->path);
        if (g >= 0 && s_open[g]) { s_toggle(s_sel); s_refresh(); }
    } else if (ch == 27) settings_close(1);
}

#ifdef SHOTS
/* test builds: run the commands in C:\gomint\set.txt on the open window
 *   sel N | open | prog PATH | doc PATH | folder PATH | section NAME |
 *   builtin N | sep | rename LABEL | remove | up | down | dialog | save
 * and on the config pages:  page N | cmanage | ckey KEY | cline TEXT | ctoggle |
 *   cset VALUE | cdefault | caddline TEXT | cremove | cchange */
static void settings_test(void)
{
    FILE *f = fopen("c:\\gomint\\set.txt", "r"), *lg;
    char line[300];
    if (!f) return;
    if (swin < 0) settings_open();
    lg = fopen("c:\\gomint\\set.log", "a");
    while (fgets(line, sizeof line, f)) {
        char *c = trim(line), *a = strchr(c, ' ');
        char label[LABEL_LEN];
        if (a) { *a++ = 0; a = trim(a); } else a = c + strlen(c);
        if (!strcmp(c, "sel")) { s_sel = (short)atoi(a); s_scroll_to(s_sel); }
        else if (!strcmp(c, "open")) s_toggle(s_sel);
        else if (!strcmp(c, "prog") || !strcmp(c, "doc")) { s_stem(a, label, sizeof label); s_add(label, a); }
        else if (!strcmp(c, "folder")) {
            char p[256];
            snprintf(p, sizeof p, "%s", a);
            p[strlen(p) - 1] = 0;
            snprintf(label, sizeof label, "%s", base_name(p));
            s_add(label, a);
        }
        else if (!strcmp(c, "section")) s_new_section(a, 0);
        else if (!strcmp(c, "builtin")) { short i = (short)atoi(a);
            if (i >= 0 && i < S_NBUILTIN) s_add(s_builtins[i].label, s_builtins[i].kw); }
        else if (!strcmp(c, "sep")) s_add_sep();
        else if (!strcmp(c, "rename") && s_item(s_sel)) {
            strncpy(s_item(s_sel)->label, a, LABEL_LEN - 1); s_dirty = 1; }
        else if (!strcmp(c, "remove")) s_remove();
        else if (!strcmp(c, "up")) s_move(-1);
        else if (!strcmp(c, "down")) s_move(1);
        else if (!strcmp(c, "dialog")) { s_refresh(); s_rename(); }
        else if (!strcmp(c, "save")) {
            cp_quiet = 1;
            if (s_save_all()) { s_dirty = 0; settings_close(0); }
            cp_quiet = 0;
        }
        else if (!strcmp(c, "page")) s_switch_page((short)atoi(a));
        else if (cp_cur() && c[0] == 'c') {
            CPAGE *p = cp_cur();
            short r;
            if (!strcmp(c, "ckey") || !strcmp(c, "cline")) {
                for (r = 0; r < ncrow; r++)
                    if ((c[1] == 'k' && crow[r].kind == CR_OPT && !strcasecmp(p->opt[crow[r].ref].key, a)) ||
                        (c[1] == 'l' && crow[r].kind == CR_LINE && strstr(p->line[crow[r].ref], a))) {
                        p->sel = r; cp_scroll_to(p); break;
                    }
            }
            else if (!strcmp(c, "ctoggle")) cp_toggle(p);
            else if (!strcmp(c, "cmanage")) { cp_manage_toggle(p); cp_rows(p); s_redraw_area(&swork, s_draw_all); }
            else if (!strcmp(c, "cset") && cp_selrow() && cp_selrow()->kind == CR_OPT) cp_set(p, cp_selrow()->ref, a);
            else if (!strcmp(c, "cdefault")) cp_button(SB_FOLDER);
            else if (!strcmp(c, "caddline")) {
                CROW *cr = cp_selrow();
                short at = cr && cr->kind == CR_LINE ? cr->ref + 1 : cp_anchor(p);
                if (cp_insert(p, at, a)) cp_select_line(p, at);
            }
            else if (!strcmp(c, "cremove") && cp_selrow() && cp_selrow()->kind == CR_LINE) {
                cp_delete(p, cp_selrow()->ref);
            }
            else if (!strcmp(c, "cchange")) { s_refresh(); cp_change_sel(p, s_btn[SB_DOC].g_x, s_btn[SB_DOC].g_y + s_btn[SB_DOC].g_h); }
            cp_rows(p);
            if (lg) fprintf(lg, "%s %s -> page %d sel %d of %d rows, %d lines%s\n", c, a, s_page,
                            p->sel, ncrow, p->nline, p->dirty ? ", changed" : "");
            if (swin >= 0) s_refresh();
            continue;
        }
        if (lg) fprintf(lg, "%s %s -> sel %d of %d rows\n", c, a, s_sel, nsrows);
        if (swin >= 0) s_refresh();
    }
    fclose(f);
    if (lg) fclose(lg);
    Fdelete("c:\\gomint\\set.txt");
}
#endif

/* a document from the Documents list: back to the program that opened it
 * (VA_START if it's running), else let the desktop pick one */
static void open_doc(const MITEM *it)
{
    char a[200];
    if (Fattrib(it->path, 0, 0) < 0) {
        snprintf(a, sizeof a, "[1][%.30s|can't be found.|It may have been moved,|"
                 "renamed or deleted.][ OK ]", base_name(it->path));
        form_alert(1, a);
        return;
    }
    if (it->args && *it->args && Fattrib(it->args, 0, 0) >= 0) {
        MITEM t;
        char q[520], *o = q;
        const char *s = it->path;
        int quote = strpbrk(s, " '") != NULL;
        memset(&t, 0, sizeof t);
        t.kind = K_RUN; t.path = it->args;
        if (quote) *o++ = '\'';              /* a name with spaces, as in a drop */
        for (; *s && o < q + sizeof q - 3; s++) {
            if (*s == '\'') *o++ = '\'';
            *o++ = *s;
        }
        if (quote) *o++ = '\'';
        *o = 0;
        launch_with(&t, q);                  /* adds both to their lists */
        return;
    }
    if (av_send(AV_STARTPROG, it->path, NULL)) add_doc(it->path, NULL);
    else {
        snprintf(a, sizeof a, "[1][No desktop is running to|open %.30s.][ OK ]",
                 base_name(it->path));
        form_alert(1, a);
    }
}

static void ab_open(void);
static void tm_open(void);

/* returns non-zero to quit GoMiNT */
static int do_item(MITEM *it, short task)
{
    switch (it->kind) {
    case K_RUN:    launch(it); break;
    case K_FILE:   if (av_send(AV_STARTPROG, it->path, it->args)) add_recent(it); break;
    case K_DOC:    open_doc(it); break;
    case K_FOLDER: av_send(AV_XWIND, it->path, NULL); break;
    case K_ACTION:
        switch (it->action) {
        case A_HIDEOTHERS:  hide_others(active_id); break;
        case A_SHOWALL:     show_all(); break;
        case A_ABOUT:       ab_open(); break;
        case A_AUTOHIDE:    toggle_autohide(); break;
        case A_TKILL:       kill_app(task); break;
        case A_TNOSHOW:     no_show(task); break;
        case A_TASKMAN:     tm_open(); break;
        case A_QUIT:        return 1;
        case A_SHUTDOWN:    shut_down(); break;
        case A_TFRONT:      bring_front(task); break;
        case A_THIDE:       hide_app(task); break;
        case A_THIDEOTHERS: bring_front(task); hide_others(task); break;
        case A_TQUIT:       quit_app(task); break;
        case A_CLEARDOCS:   clear_docs(); break;
        case A_SETTINGS:    settings_open(); break;
        }
        break;
    }
    return 0;
}

static short menu_y(short h_guess) { (void)h_guess; return opt_top ? by + bh : by; }

static int start_menu(void)
{
    MITEM pick;
    int quit = 0;

    start_down = 1;
    redraw_all();
    memset(&pick, 0, sizeof pick);
    /* y is clamped by open_menu so the menu sits flush on the bar */
    if (run_menu(&start_list, r_start.g_x, menu_y(scr_h), 1, &pick)) {
        start_down = 0;
        redraw_all();
        quit = do_item(&pick, -1);
        free(pick.path); free(pick.args);
    }
    start_down = 0;
    redraw_all();
    return quit;
}

/* right click on the Start button or empty bar */
static int bar_menu(short x)
{
    MLIST m;
    MITEM pick;
    int quit = 0;

    memset(&m, 0, sizeof m);
    ml_action(&m, "Hide automatically", A_AUTOHIDE, opt_autohide ? IC_CHECK : IC_NONE);
    if (swin >= 0 && m.n) m.it[m.n - 1].disabled = 1;   /* the settings own gomint.cnf */
    ml_sep(&m);
    ml_action(&m, "Task Manager...", A_TASKMAN, IC_TASKMAN);
    ml_action(&m, "GoMiNT Settings...", A_SETTINGS, IC_GEAR);
    ml_action(&m, "About GoMiNT...", A_ABOUT, IC_INFO);
    ml_sep(&m);
    ml_action(&m, "Quit GoMiNT", A_QUIT, IC_NONE);

    memset(&pick, 0, sizeof pick);
    if (run_menu(&m, x, menu_y(scr_h), 0, &pick)) {
        quit = do_item(&pick, -1);
        free(pick.path); free(pick.args);
    }
    ml_free(&m);
    redraw_all();
    return quit;
}

/* About GoMiNT: what it is and how to use it, as a panel by the Start button */
static void task_menu(short i)
{
    MLIST m;
    MITEM pick;
    short id = tasks[i].id;

    memset(&m, 0, sizeof m);
    ml_action(&m, "Bring to Front", A_TFRONT, IC_NONE);
    ml_action(&m, tasks[i].hidden ? "Show" : "Hide", tasks[i].hidden ? A_TFRONT : A_THIDE, IC_NONE);
    ml_action(&m, "Hide Others", A_THIDEOTHERS, IC_NONE);
    ml_sep(&m);
    ml_action(&m, "Quit", A_TQUIT, IC_NONE);
    ml_action(&m, "Kill", A_TKILL, IC_NONE);
    ml_sep(&m);
    ml_action(&m, "Do not show", A_TNOSHOW, IC_NONE);
    if (swin >= 0 && m.n) m.it[m.n - 1].disabled = 1;   /* the settings own gomint.cnf */

    memset(&pick, 0, sizeof pick);
    if (run_menu(&m, r_task[i].g_x, menu_y(scr_h), 0, &pick)) {
        if (pick.action == A_TQUIT) {
            char alert[120];
            snprintf(alert, sizeof alert, "[2][Ask %.24s to quit?][Quit|Cancel]", tasks[i].label);
            if (form_alert(2, alert) == 1) do_item(&pick, id);
        } else if (pick.action == A_TKILL) {
            char alert[160];
            snprintf(alert, sizeof alert, "[3][Kill %.24s now?|It cannot save its work.|"
                     "Use this for a program|that does not respond.][Kill|Cancel]", tasks[i].label);
            if (form_alert(2, alert) == 1) do_item(&pick, id);
        } else
            do_item(&pick, id);
        free(pick.path); free(pick.args);
    }
    ml_free(&m);
}

static void clock_menu(void)
{
    MLIST m;
    MITEM pick;
    char date[40];
    time_t t = time(NULL);

    memset(&m, 0, sizeof m);
    strftime(date, sizeof date, "%A, %d %B %Y", localtime(&t));
    ml_info(&m, date);
    if (run_menu(&m, r_tray.g_x, menu_y(scr_h), 0, &pick)) {
        free(pick.path); free(pick.args);
    }
    ml_free(&m);
}

/* tray panels: live while open (see refresh_panel) */
/* temperatures, in degrees C (0: no reading).  The 'Temp' cookie points
 * at the sensor data: byte 0 is the Eiffel's (on the Raven: the board
 * sensor).  On a Raven (a 'RAVN' cookie) the data goes on: byte 6 is the
 * CPU core, 0 on boards without that sensor.  Without 'RAVN' only byte 0
 * may be read.  The data needn't be in our memory, so it's read in
 * supervisor mode. */
static volatile unsigned char *temp_data;
static volatile unsigned char temp_val[2];
static int temp_raven;

static long temp_peek(void)
{
    temp_val[0] = temp_data[0];
    temp_val[1] = temp_raven ? temp_data[6] : 0;
    return 0;
}

static int temp_read(short *board, short *core)
{
    long v = 0, r = 0;
    *board = *core = 0;
#ifdef SHOTS
    {   /* test builds: C:\gomint\temp.txt "board core [R]" stands in for the sensors */
        static unsigned char fake[8];
        FILE *f = fopen("c:\\gomint\\temp.txt", "r");
        if (f) {
            int b = 0, c = 0; char rv = 0;
            if (fscanf(f, "%d %d %c", &b, &c, &rv) >= 1) {
                memset(fake, 0, sizeof fake);
                fake[0] = (unsigned char)b; fake[6] = (unsigned char)c;
                temp_data = fake; temp_raven = rv == 'R';
                fclose(f);
                goto peek;
            }
            fclose(f);
        }
    }
#endif
    if (Getcookie(0x54656D70L /* Temp */, &v) != C_FOUND || !v || (v & 0xff000000L) == 0xff000000L)
        return 0;
    temp_data = (volatile unsigned char *)v;
    temp_raven = Getcookie(0x5241564EL /* RAVN */, &r) == C_FOUND;
#ifdef SHOTS
peek:
#endif
    temp_val[0] = temp_val[1] = 0;
    Supexec(temp_peek);
    *board = (signed char)temp_val[0];
    *core = temp_raven ? (signed char)temp_val[1] : 0;
    return 1;
}

static void cpu_panel(MLIST *m)
{
    unsigned long u = st.uptime;
    short tb, tc;
    ml_row(m, K_STAT, 0, "Processor: 68%s", cpu_txt);
    if (!st.have_load) ml_row(m, K_STAT, 0, "Load: N/A (no u:\\kern\\uptime)");
    else if (st.load >= 0) ml_row(m, K_STAT, 0, "Load: %d%%", st.load);
    else ml_row(m, K_STAT, 0, "Load: unknown");
    ml_row(m, K_METER, st.load, "%s", "");   /* now, then the last 48 s */
    ml_row(m, K_GRAPH, 0, "%s", "");
    if (st.usr >= 0) ml_row(m, K_STAT, 0, "User %d%%, system %d%%", st.usr, st.sys);
    else ml_row(m, K_STAT, 0, "Meter and graph: load average,");
    if (st.usr < 0) ml_row(m, K_STAT, 0, " see GoMiNT's README");
    ml_sep(m);
    ml_row(m, K_STAT, 0, "Load average: %s %s %s", st.avg[0], st.avg[1], st.avg[2]);
    ml_row(m, K_STAT, 0, "Processes: %d running of %d", st.running, st.nproc);
    ml_row(m, K_STAT, 0, "Up %lu:%02lu:%02lu", u / 3600, u / 60 % 60, u % 60);
    if (temp_read(&tb, &tc) && (tb > 0 || tc > 0)) {
        ml_sep(m);
        if (!temp_raven) ml_row(m, K_STAT, 0, "Temperature: %d\xF8""C", tb);
        else {
            if (tb > 0) ml_row(m, K_STAT, 0, "Board temperature: %d\xF8""C", tb);
            if (tc > 0) ml_row(m, K_STAT, 0, "CPU temperature: %d\xF8""C", tc);
        }
    }
}

static void mem_panel(MLIST *m)
{
    char a[16], b[16], c[16];
    if (!st.have_mem) {
        fmt_kb(a, sizeof a, st.largest);
        ml_row(m, K_STAT, 0, "Largest free block: %s", a);
        ml_row(m, K_STAT, 0, "(u:\\kern\\meminfo not found)");
        return;
    }
    fmt_kb(a, sizeof a, st.mem_total - st.mem_free);
    fmt_kb(b, sizeof b, st.mem_total);
    ml_row(m, K_METER, mem_pct(st.mem_total, st.mem_free), "Used: %s of %s", a, b);
    fmt_kb(a, sizeof a, st.mem_free);
    fmt_kb(c, sizeof c, st.largest);
    ml_row(m, K_STAT, 0, "Free: %s, largest block %s", a, c);
    ml_sep(m);
    fmt_kb(a, sizeof a, st.core_total - st.core_free);
    fmt_kb(b, sizeof b, st.core_total);
    ml_row(m, K_METER, mem_pct(st.core_total, st.core_free), "ST-RAM: %s of %s", a, b);
    if (st.fast_total) {
        fmt_kb(a, sizeof a, st.fast_total - st.fast_free);
        fmt_kb(b, sizeof b, st.fast_total);
        ml_row(m, K_METER, mem_pct(st.fast_total, st.fast_free), "Fast RAM: %s of %s", a, b);
    } else
        ml_row(m, K_STAT, 0, "Fast RAM: none");
}

static const char *now_txt(short led, const char *in, const char *out)
{
    return led == 3 ? "both" : led == 2 ? out : led == 1 ? in : "idle";
}

static void disk_panel(MLIST *m)
{
    char a[16], b[16];
    ml_add(m, "Drives", K_DRIVES, IC_DRIVE);
    ml_sep(m);
    if (!st.have_disk) {
        ml_row(m, K_STAT, 0, "Activity: N/A, it needs GoMiNT's");
        ml_row(m, K_STAT, 0, "kernel patch (see README)");
        return;
    }
    ml_row(m, K_STAT, 0, "Now: %s", now_txt(st.io_led, "reading", "writing"));
    fmt_kb(a, sizeof a, st.file.rkb - st.file0.rkb);
    fmt_kb(b, sizeof b, st.file.wkb - st.file0.wkb);
    ml_row(m, K_STAT, 0, "Files read: %s", a);
    ml_row(m, K_STAT, 0, "Files written: %s", b);
    fmt_kb(a, sizeof a, st.disk.rkb - st.disk0.rkb);
    fmt_kb(b, sizeof b, st.disk.wkb - st.disk0.wkb);
    ml_row(m, K_STAT, 0, "Disk blocks read: %s", a);
    ml_row(m, K_STAT, 0, "Disk blocks written: %s", b);
}

static void net_panel(MLIST *m)
{
    if (!st.net_n) {
        ml_row(m, K_STAT, 0, "No network interface");
        ml_row(m, K_STAT, 0, "(no .xif driver loaded)");
        return;
    }
    ml_row(m, K_STAT, 0, "Interface: %s%s%s", st.net_names[0],
           st.net_n > 1 ? ", " : "", st.net_n > 1 ? st.net_names[1] : "");
    ml_row(m, K_STAT, 0, "Now: %s", now_txt(st.net_led, "receiving", "sending"));
    ml_row(m, K_STAT, 0, "Packets in: %lu", st.rx - st.rx0);
    ml_row(m, K_STAT, 0, "Packets out: %lu", st.tx - st.tx0);
    ml_row(m, K_STAT, 0, "Errors: %lu in, %lu out", st.rx_err, st.tx_err);
}

static void tray_menu(short slot)
{
    static void (*const build[TR_N])(MLIST *) = { disk_panel, cpu_panel, mem_panel, net_panel };
    MLIST m;
    MITEM pick;

    memset(&m, 0, sizeof m);
    memset(&pick, 0, sizeof pick);
    build[slot](&m);
    panel_build = build[slot];
    if (run_menu(&m, r_tslot[slot].g_x, menu_y(scr_h), 0, &pick)) {
        panel_build = NULL;
        do_item(&pick, -1);
        free(pick.path); free(pick.args);
    }
    panel_build = NULL;
    ml_free(&m);
}

/* ---- tray panels in a window ------------------------------------------
 * run_menu holds XaAES's screen and mouse locks while it is open, which is
 * fine for a menu but froze every other program for as long as a panel
 * stayed up.  A panel is now a small window: it updates from the main
 * loop and the rest of the system keeps running.  A click outside it,
 * Esc or its tray icon closes it; Drives opens the menu for its submenu. */
static short pwin = -1, pslot = -1, pwin_item;
static OPENMENU pom;                     /* the panel's list and place */
static MLIST pm;
static void (*const panel_builders[TR_N])(MLIST *) = { disk_panel, cpu_panel, mem_panel, net_panel };

/* draw through the window's rectangle list, as tm_redraw_area does */
static void win_paint(short w, const GRECT *area, void (*draw)(void))
{
    GRECT r, scr;
    short clip[4];
    scr.g_x = scr.g_y = 0; scr.g_w = scr_w; scr.g_h = scr_h;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get(w, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w > 0 && r.g_h > 0) {
        if (clip_rect(area, &r) && clip_rect(&scr, &r)) {
            clip[0] = r.g_x; clip[1] = r.g_y;
            clip[2] = r.g_x + r.g_w - 1; clip[3] = r.g_y + r.g_h - 1;
            set_clip(1, clip);
            draw();
        }
        wind_get(w, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
    set_clip(0, clip);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

static void pwin_draw_all(void) { draw_menu(&pom); }
static void pwin_draw_one(void) { draw_item(&pom, pwin_item); }

static void pwin_redraw_item(short i)
{
    GRECT r;
    if (i < 0) return;
    item_rect(&pom, i, &r);
    pwin_item = i;
    win_paint(pwin, &r, pwin_draw_one);
}

static void panel_close(void)
{
    if (pwin < 0) return;
    wind_close(pwin);
    wind_delete(pwin);
    pwin = pslot = -1;
    ml_free(&pm);
}

static int panel_open(short slot)
{
    short x, y, lo = menu_ceil(), hi = menu_floor(), ox, oy, ow, oh;

    memset(&pm, 0, sizeof pm);
    panel_builders[slot](&pm);
    memset(&pom, 0, sizeof pom);
    pom.m = &pm;
    pom.sel = -1;
    menu_size(&pom);
    x = r_tslot[slot].g_x;                   /* placed as open_menu does */
    y = menu_y(scr_h);
    if (x + pom.r.g_w > scr_w) x = scr_w - pom.r.g_w;
    if (x < 0) x = 0;
    if (y + pom.r.g_h > hi) y = hi - pom.r.g_h;
    if (y < lo) y = lo;
    pom.r.g_x = x; pom.r.g_y = y;

    if (!wind_calc(WC_BORDER, 0, x, y, pom.r.g_w, pom.r.g_h, &ox, &oy, &ow, &oh) || ow <= 0) {
        ox = x; oy = y; ow = pom.r.g_w; oh = pom.r.g_h;
    }
    pwin = wind_create(0, ox, oy, ow, oh);
    if (pwin < 0) { ml_free(&pm); return 0; }
    wind_set(pwin, WF_BEVENT, 1, 0, 0, 0);   /* clicks without taking the focus */
    wind_set(pwin, WF_TOPMOST, 1, 0, 0, 0);  /* XaAES: above the other windows */
    wind_open(pwin, ox, oy, ow, oh);
    pslot = slot;
    return 1;
}

/* a tray icon: open its panel, or close it when it is already open */
static void tray_click(short slot)
{
    short was = pslot;
    panel_close();
    if (was == slot) return;
    if (!panel_open(slot)) tray_menu(slot);  /* no window to be had: as a menu */
}

/* every 250 ms: rebuild the rows and redraw the ones that changed */
static void panel_refresh(void)
{
    MLIST t;
    short i;

    memset(&t, 0, sizeof t);
    panel_builders[pslot](&t);
    if (t.n != pm.n) {                       /* rows came or went: open it again */
        short s = pslot;
        ml_free(&t);
        panel_close();
        panel_open(s);
        return;
    }
    for (i = 0; i < pm.n; i++) {
        MITEM *a = &pm.it[i], *b = &t.it[i];
        if (a->kind != b->kind || !a->disabled) continue;
        if (strcmp(a->label, b->label) || a->action != b->action || a->kind == K_GRAPH) {
            strcpy(a->label, b->label);
            a->action = b->action;
            pwin_redraw_item(i);
        }
    }
    ml_free(&t);
}

/* while a panel is open, every 50 ms: highlight under the mouse, and a
 * button down anywhere but the panel and the bar closes it (clicks on
 * other programs' windows never reach GoMiNT as events) */
static void panel_poll(void)
{
    short mx, my, mb, i = -1, old;

    /* the VDI's view of the mouse: XaAES's graf_mkstate leaves out
     * buttons pressed over another program's window */
    vq_mouse(vh, &mb, &mx, &my);
    if (in_rect(mx, my, &pom.r)) {
        i = item_at(&pom, mx, my);
        if (i >= 0 && (pm.it[i].kind == K_SEP || pm.it[i].disabled)) i = -1;
    } else if ((mb & 3) && !(mx >= bx && mx < bx + bw && my >= by && my < by + bh)) {
        panel_close();
        return;
    }
    if (i != pom.sel) {
        old = pom.sel;
        pom.sel = i;
        pwin_redraw_item(old);
        pwin_redraw_item(i);
    }
}

static void panel_click(short mx, short my)
{
    short i = item_at(&pom, mx, my), slot = pslot;
    if (i >= 0 && has_sub(&pm.it[i])) {      /* Drives: the menu, submenu open */
        panel_close();
        sub_first = i;
        tray_menu(slot);
    }
}

static void quick_click(short i)
{
    MITEM it = quick.it[i];

    quick_down = i;                      /* press feedback */
    redraw_all();
    evnt_timer(120L);
    quick_down = -1;
    redraw_all();
    do_item(&it, -1);
}

static int click(short mx, short my, short buttons)
{
    short i;

    for (i = 0; i < TR_N; i++)
        if (in_rect(mx, my, &r_tslot[i])) { tray_click(i); return 0; }
    panel_close();                           /* anything else on the bar */
    if (in_rect(mx, my, &r_start)) return (buttons & 2) ? bar_menu(r_start.g_x) : start_menu();
    if (in_rect(mx, my, &r_tray)) { clock_menu(); return 0; }
    for (i = 0; i < quick.n && i < 16; i++)
        if (in_rect(mx, my, &r_quick[i])) { quick_click(i); return 0; }
    for (i = 0; i < ntasks; i++) {
        if (!in_rect(mx, my, &r_task[i])) continue;
        if (buttons & 2)
            task_menu(i);
        else if (tasks[i].id == active_id && !tasks[i].hidden)
            hide_app(tasks[i].id);
        else {
            bring_front(tasks[i].id);
            active_id = tasks[i].id;
        }
        scan_tasks();
        redraw_all();
        return 0;
    }
    if (buttons & 2) return bar_menu(mx);    /* empty bar */
    return 0;
}

/* ======================================================================
 * Task Manager: every process with its share of the CPU over the last
 * second, as in Windows.  u:\kern\<pid>\stat gives each process's system
 * and user time in ms (the 5 ms timer charges each tick to the process
 * that was running); what a process used between two samples, over the
 * time between them, is its share.  The total is the tray's CPU load.
 * ==================================================================== */
#define TM_MAX   96
#define TM_ROWS  16
#define TM_HEAD  16                      /* column headings */
enum { TB_SWITCH, TB_END, TB_KILL, TB_N };
static const char *const tm_btn_label[TB_N] = { "Switch To", "End Task", "Kill" };

typedef struct {
    short pid, app;                      /* app: AES id, -1 none */
    char  name[16];
    unsigned long ms, kb;                /* CPU time so far, memory */
    unsigned long disk, net;             /* bytes read + written so far */
    long dps, nps;                       /* bytes a second, -1 not known */
    short pct;                           /* last second, -1 not known yet */
    short has_io;                        /* the kernel has /kern/<pid>/io */
} TMPROC;

static TMPROC tmv[TM_MAX], tm_new[TM_MAX];
static short  ntmv, tm_top, tm_sel = -1;                 /* tm_sel: a pid */
static long   tm_when;                                    /* ms, last sample */
static short  tmwin = -1;
static GRECT  tmwork, tm_list_r, tm_btn[TB_N], tm_status_r;
static char   tm_title[] = " Task Manager ";

/* "pid (name) S ppid pgrp sid tty flags 0 0 0 0 stime utime ..." */
static int tm_parse(const char *buf, TMPROC *t)
{
    const char *o = strchr(buf, '('), *c = strrchr(buf, ')');
    unsigned long f[20];
    short n = 0, l;
    char *e;
    if (!o || !c || c < o) return 0;
    t->pid = (short)atoi(buf);
    l = (short)(c - o - 1);
    if (l > 15) l = 15;
    memcpy(t->name, o + 1, l); t->name[l] = 0;
    e = (char *)c + 1;
    while (*e == ' ') e++;
    if (*e) e++;                         /* the state */
    while (n < 20) {
        unsigned long v;
        char *p = e;
        while (*p == ' ') p++;
        if (!*p || *p == '\n') break;
        v = (unsigned long)strtol(p, &e, 10);
        if (e == p) break;
        f[n++] = v;
    }
    if (n < 20) return 0;
    t->ms = f[9] + f[10];                /* system + user time */
    t->kb = f[19] / 1024;                /* memory used */
    return 1;
}

/* sorting: by the column whose heading was clicked, again: reversed.
 * Ties go by process id. */
enum { TS_NAME, TS_PID, TS_CPU, TS_MEM, TS_DISK, TS_NET, TS_N };
static short tm_sort = TS_PID, tm_desc;

#define TM_CMPV(a, b) ((a) < (b) ? -1 : (a) > (b) ? 1 : 0)
static int tm_cmp(const TMPROC *a, const TMPROC *b)
{
    int d = 0;
    switch (tm_sort) {
    case TS_NAME: d = strcasecmp(a->name, b->name); break;
    case TS_CPU:  d = TM_CMPV(a->pct, b->pct); break;
    case TS_MEM:  d = TM_CMPV(a->kb, b->kb); break;
    case TS_DISK: d = TM_CMPV(a->dps, b->dps); break;
    case TS_NET:  d = TM_CMPV(a->nps, b->nps); break;
    }
    if (tm_desc) d = -d;
    return d ? d : a->pid - b->pid;
}

static void tm_sort_list(TMPROC *v, short n)
{
    short i, k;
    for (i = 1; i < n; i++)                  /* insertion sort: a few dozen */
        for (k = i; k > 0 && tm_cmp(&v[k - 1], &v[k]) > 0; k--) {
            TMPROC t = v[k]; v[k] = v[k - 1]; v[k - 1] = t;
        }
}

/* what is known about each process between samples: its stat file, kept
 * open (re-reading an open file costs a third of opening it again), and
 * whether it is a GEM program.  At most TM_KEEP files stay open; the
 * others are opened each time. */
#define TM_KEEP 40
typedef struct { short pid, app, seen; long fd; char name[16]; } TMKNOWN;
static TMKNOWN tmk[TM_MAX];
static short ntmk, tmk_open, tm_ticks;

static TMKNOWN *tm_known(short pid)
{
    short i;
    for (i = 0; i < ntmk; i++) if (tmk[i].pid == pid) return &tmk[i];
    if (ntmk >= TM_MAX) return NULL;
    memset(&tmk[ntmk], 0, sizeof tmk[ntmk]);
    tmk[ntmk].pid = pid; tmk[ntmk].app = -2; tmk[ntmk].fd = -1;
    if (tmk_open < TM_KEEP) {
        char path[32];
        snprintf(path, sizeof path, "u:\\kern\\%d\\stat", pid);
        if ((tmk[ntmk].fd = Fopen(path, 0)) >= 0) tmk_open++;
        else tmk[ntmk].fd = -1;
    }
    return &tmk[ntmk++];
}

static void tm_forget(TMKNOWN *k)
{
    if (k->fd >= 0) { Fclose((short)k->fd); tmk_open--; }
    *k = tmk[--ntmk];
}

static void tm_forget_all(void)
{
    while (ntmk) tm_forget(&tmk[ntmk - 1]);
}

/* a process's stat line, from its kept file if it has one */
static long tm_read_stat(TMKNOWN *k, char *buf, long size)
{
    char name[24];
    if (k && k->fd >= 0) {
        long n;
        Fseek(0, (short)k->fd, 0);
        n = Fread((short)k->fd, size - 1, buf);
        if (n > 0) { buf[n] = 0; return n; }
        Fclose((short)k->fd); tmk_open--;      /* gone, or not readable again */
        k->fd = -1;
    }
    snprintf(name, sizeof name, "%d\\stat", k ? k->pid : 0);
    return read_kern(name, buf, size);
}

static void tm_sample(void)
{
    unsigned long d;
    struct timeval tv;
    long now, span;
    short n = 0, i, k;
    DIR *dp = opendir("u:\\kern");
    struct dirent *de;
    char buf[600], name[24];

    if (dp) {
        while ((de = readdir(dp)) != NULL && n < TM_MAX) {
            TMKNOWN *kp;
            if (!isdigit((unsigned char)de->d_name[0])) continue;
            kp = tm_known((short)atoi(de->d_name));
            if (tm_read_stat(kp, buf, sizeof buf) > 0 && tm_parse(buf, &tm_new[n])) {
                TMPROC *t = &tm_new[n++];
                unsigned long r, w, rx, tx;
                if (kp) {
                    kp->seen = 1;
                    if (strcmp(kp->name, t->name)) {    /* new, or the pid reused */
                        strcpy(kp->name, t->name);
                        kp->app = -2;
                    }
                    /* a program becomes a GEM one after it starts: ask again
                     * every few seconds while it is not */
                    if (kp->app == -2 || (kp->app < 0 && tm_ticks % 4 == 0)) {
                        kp->app = t->pid > 0 ? appl_find((const char *)(0xFFFF0000UL | (unsigned short)t->pid)) : -1;
                        if (kp->app < 0) kp->app = -1;
                    }
                    t->app = kp->app;
                } else t->app = -1;
                t->has_io = 0;
                if (have_procio()) {
                    snprintf(name, sizeof name, "%.8s\\io", de->d_name);
                    t->has_io = read_kern(name, buf, sizeof buf) > 0 &&
                                kv(buf, "read_bytes", &r) && kv(buf, "write_bytes", &w) &&
                                kv(buf, "net_rx_bytes", &rx) && kv(buf, "net_tx_bytes", &tx);
                }
                t->disk = t->has_io ? r + w : 0;
                t->net = t->has_io ? rx + tx : 0;
            }
        }
        closedir(dp);
    }
    for (i = ntmk - 1; i >= 0; i--) {        /* processes that ended */
        if (!tmk[i].seen) tm_forget(&tmk[i]);
        else tmk[i].seen = 0;
    }
    tm_ticks++;
    gettimeofday(&tv, NULL);
    now = tv.tv_sec * 1000L + tv.tv_usec / 1000;
    span = ntmv ? now - tm_when : 0;
    tm_when = now;
    for (i = 0; i < n; i++) {
        TMPROC *t = &tm_new[i];
        t->pct = -1;
        t->dps = t->nps = -1;
        for (k = 0; span > 0 && k < ntmv; k++)
            if (tmv[k].pid == t->pid && !strcmp(tmv[k].name, t->name)) {
                d = t->ms >= tmv[k].ms ? t->ms - tmv[k].ms : 0;
                t->pct = (short)((d * 100 + span / 2) / span);
                if (t->pct > 100) t->pct = 100;
                if (t->has_io && tmv[k].has_io) {
                    d = t->disk >= tmv[k].disk ? t->disk - tmv[k].disk : 0;
                    t->dps = (long)((unsigned long long)d * 1000 / span);
                    d = t->net >= tmv[k].net ? t->net - tmv[k].net : 0;
                    t->nps = (long)((unsigned long long)d * 1000 / span);
                }
                break;
            }
    }
    tm_sort_list(tm_new, n);
    memcpy(tmv, tm_new, n * sizeof(TMPROC));
    ntmv = n;
    for (i = 0; i < n && tmv[i].pid != tm_sel; i++) ;
    if (i == n) tm_sel = -1;                 /* it ended */
    if (tm_top > ntmv - TM_ROWS) tm_top = ntmv - TM_ROWS;
    if (tm_top < 0) tm_top = 0;
}

static TMPROC *tm_selp(void)
{
    short i;
    for (i = 0; i < ntmv; i++) if (tmv[i].pid == tm_sel) return &tmv[i];
    return NULL;
}

/* processes that must not be stopped from here */
static int tm_vital(const TMPROC *t)
{
    static const char *const vital[] = { "AESSYS", "XaAES", "XaSYS", "aesthred", "MiNT" };
    short i;
    if (t->pid <= 1 || t->pid == Pgetpid()) return 1;     /* 1: init or XaAES's loader */
    for (i = 0; i < (short)(sizeof vital / sizeof *vital); i++)
        if (!strcasecmp(t->name, vital[i])) return 1;
    return 0;
}

static int tm_enabled(short b)
{
    TMPROC *t = tm_selp();
    if (!t) return 0;
    if (b == TB_SWITCH) return t->app >= 0 && t->app != ap_id && !tm_vital(t);
    return !tm_vital(t);
}

/* ---- drawing ---- */
#define TM_X_NAME 24
#define TM_X_PID  (TM_X_NAME + 116)      /* right edges of the number columns */
#define TM_X_CPU  (TM_X_PID + 44)
#define TM_X_MEM  (TM_X_CPU + 72)
#define TM_X_DISK (TM_X_MEM + 78)
#define TM_X_NET  (TM_X_DISK + 78)

/* memory: KB up to a megabyte, then MB */
static void tm_fmt_mem(char *b, size_t n, unsigned long kb)
{
    if (kb < 1024) snprintf(b, n, "%lu KB", kb);
    else if (kb < 10240) snprintf(b, n, "%lu.%lu MB", kb / 1024, kb % 1024 * 10 / 1024);
    else snprintf(b, n, "%lu MB", kb / 1024);
}

/* bytes a second as KB/s or MB/s */
static void tm_fmt_rate(char *b, size_t n, long bps)
{
    unsigned long v = (unsigned long)bps;
    if (bps < 0) snprintf(b, n, "-");
    else if (v == 0) snprintf(b, n, "0 KB/s");
    else if (v < 10240) snprintf(b, n, "%lu.%lu KB/s", v / 1024, v % 1024 * 10 / 1024);
    else if (v < 1048576) snprintf(b, n, "%lu KB/s", v / 1024);
    else snprintf(b, n, "%lu.%lu MB/s", v / 1048576, v % 1048576 * 10 / 1048576);
}

static void tm_rtext(short right, short y, const char *t, short c)
{
    s_text(right - text_width(t), y, t, c, 0);
}

/* the left edges of the column headings, and the right edge of the last */
static void tm_cols(short *e)
{
    short x0 = tm_list_r.g_x + 2;
    e[0] = tm_list_r.g_x;
    e[1] = x0 + TM_X_PID - 34;
    e[2] = x0 + TM_X_PID + 6;
    e[3] = x0 + TM_X_CPU + 6;
    e[4] = x0 + TM_X_MEM + 6;
    e[5] = x0 + TM_X_DISK + 6;
    e[6] = tm_list_r.g_x + tm_list_r.g_w;
}

/* a column heading from x1 to x2, its text in the middle; the sorted
 * column has an arrow: up ascending, down descending */
static void tm_head(short x1, short x2, const char *t, int sorted)
{
    GRECT r;
    short tw, tx, p[6], ay;
    r.g_x = x1; r.g_y = tm_list_r.g_y - TM_HEAD; r.g_w = x2 - x1; r.g_h = TM_HEAD;
    fill(r.g_x + 1, r.g_y + 1, r.g_w - 2, r.g_h - 2, C_LWHITE);
    bevel(&r, 0);
    cur_font = &font_small;
    tw = text_width(t);
    tx = x1 + (r.g_w - tw - (sorted ? 9 : 0)) / 2;
    /* font_draw centres capitals on an hchar line */
    s_text(tx, r.g_y + (TM_HEAD - hchar) / 2, t, C_BLACK, 0);
    if (sorted) {
        short ax = tx + tw + 6;
        ay = r.g_y + TM_HEAD / 2;
        vsf_color(vh, pen(C_BLACK));
        if (tm_desc) { p[0] = ax - 3; p[1] = ay - 1; p[2] = ax + 3; p[3] = ay - 1; p[4] = ax; p[5] = ay + 2; }
        else         { p[0] = ax - 3; p[1] = ay + 2; p[2] = ax + 3; p[3] = ay + 2; p[4] = ax; p[5] = ay - 1; }
        v_fillarea(vh, 3, p);
    }
    cur_font = &font_normal;
}

/* sort by column c: the same column again reverses it; numbers start with
 * the biggest */
static void tm_set_sort(short c)
{
    short i;
    if (c == tm_sort) tm_desc = !tm_desc;
    else { tm_sort = c; tm_desc = c >= TS_CPU; }
    tm_sort_list(tmv, ntmv);
    for (i = 0; i < ntmv && tmv[i].pid != tm_sel; i++) ;
    if (i < ntmv) {                          /* keep the selection in view */
        if (i < tm_top) tm_top = i;
        if (i >= tm_top + TM_ROWS) tm_top = i - TM_ROWS + 1;
    }
}

/* what a row or the status line shows, as text: a tick redraws only the
 * ones whose text changed */
static char tm_shown[TM_ROWS][40], tm_shown_cell[TM_ROWS][4][16], tm_shown_status[120];

/* a row's fixed part (selection, icon, name, pid) and its four numbers */
static int tm_row_texts(short i, char *k, size_t n, char cell[4][16])
{
    const TMPROC *t;
    short c;
    if (tm_top + i >= ntmv) {
        *k = 0;
        for (c = 0; c < 4; c++) cell[c][0] = 0;
        return 0;
    }
    t = &tmv[tm_top + i];
    snprintf(k, n, "%c%c%.15s|%d", t->pid == tm_sel ? 'S' : '-', t->app >= 0 ? 'A' : '-', t->name, t->pid);
    if (t->pct >= 0) snprintf(cell[0], 16, "%d%%", t->pct); else strcpy(cell[0], "-");
    tm_fmt_mem(cell[1], 16, t->kb);
    if (t->has_io) { tm_fmt_rate(cell[2], 16, t->dps); tm_fmt_rate(cell[3], 16, t->nps); }
    else { strcpy(cell[2], "N/A"); strcpy(cell[3], "N/A"); }
    return 1;
}

static void tm_row_rect(short i, GRECT *g)
{
    g->g_x = tm_list_r.g_x + 2;
    g->g_y = tm_list_r.g_y + 2 + i * S_ROW;
    g->g_w = tm_list_r.g_w - 4 - S_SBW;
    g->g_h = S_ROW;
}

/* the right edges of the four number columns, from the row's left */
static const short tm_num_x[4] = { TM_X_CPU, TM_X_MEM, TM_X_DISK, TM_X_NET };

static void tm_draw_row(short i)
{
    GRECT g;
    const TMPROC *t;
    char b[32];
    int hi;
    short fg, ty, x0, c;
    tm_row_rect(i, &g);
    tm_row_texts(i, tm_shown[i], sizeof tm_shown[i], tm_shown_cell[i]);
    if (tm_top + i >= ntmv) { fill(g.g_x, g.g_y, g.g_w, g.g_h, C_WHITE); return; }
    t = &tmv[tm_top + i];
    hi = t->pid == tm_sel;
    fg = hi ? C_WHITE : C_BLACK;
    x0 = g.g_x;
    ty = g.g_y + (S_ROW - hchar) / 2;
    fill(g.g_x, g.g_y, g.g_w, g.g_h, hi ? C_BLUE : C_WHITE);
    if (t->app >= 0) draw_icon(IC_APP, x0 + 4, g.g_y + 2, hi);
    cur_font = &font_normal;
    gtext_fit(x0 + TM_X_NAME, ty, t->name, TM_X_PID - 38 - TM_X_NAME, fg, 0);
    snprintf(b, sizeof b, "%d", t->pid);
    tm_rtext(x0 + TM_X_PID, ty, b, fg);
    for (c = 0; c < 4; c++) tm_rtext(x0 + tm_num_x[c], ty, tm_shown_cell[i][c], fg);
}

/* one number cell of a row: from the previous column's right edge */
static void tm_cell_rect(short i, short c, GRECT *g)
{
    GRECT r;
    short left = c ? tm_num_x[c - 1] : TM_X_PID;
    tm_row_rect(i, &r);
    g->g_x = r.g_x + left + 2;
    g->g_y = r.g_y;
    g->g_w = tm_num_x[c] - left;
    g->g_h = r.g_h;
}

static short tm_cell_row, tm_cell_col;
static void tm_draw_cell(void)
{
    GRECT g;
    short i = tm_cell_row, c = tm_cell_col, hi;
    if (tm_top + i >= ntmv) return;
    hi = tmv[tm_top + i].pid == tm_sel;
    tm_cell_rect(i, c, &g);
    fill(g.g_x, g.g_y, g.g_w, g.g_h, hi ? C_BLUE : C_WHITE);
    cur_font = &font_normal;
    tm_rtext(tm_list_r.g_x + 2 + tm_num_x[c], g.g_y + (S_ROW - hchar) / 2, tm_shown_cell[i][c],
             hi ? C_WHITE : C_BLACK);
}

static void tm_status_text(char *line, size_t n)
{
    char a[16];
    short busy = st.load, k;
    unsigned long fr = st.have_mem ? st.mem_free : st.largest;
    if (!st.have_load) {                     /* no idle time: add the processes up */
        busy = -1;
        for (k = 0; k < ntmv; k++)
            if (tmv[k].pct >= 0) busy = (busy < 0 ? 0 : busy) + tmv[k].pct;
        if (busy > 100) busy = 100;
    }
    fmt_kb(a, sizeof a, fr);
    if (busy >= 0)
        snprintf(line, n, "Processes: %d     CPU usage: %d%%     Free memory: %s", ntmv, busy, a);
    else
        snprintf(line, n, "Processes: %d     CPU usage: -     Free memory: %s", ntmv, a);
}

static void tm_draw_status(void)
{
    short lh = s_small_h() + 2, y0 = tm_status_r.g_y + 2 + lh / 2 - hchar / 2;
    tm_status_text(tm_shown_status, sizeof tm_shown_status);
    fill(tm_status_r.g_x, tm_status_r.g_y, tm_status_r.g_w, tm_status_r.g_h, C_LWHITE);
    cur_font = &font_small;
    /* font_draw centres capitals on an hchar line */
    s_text(tm_status_r.g_x + 2, y0, tm_shown_status, C_BLACK, 0);
    if (!have_procio())
        s_text(tm_status_r.g_x + 2, y0 + lh,
               "Disk and Network: N/A, they need GoMiNT's kernel patch (see README).",
               C_BLACK, 0);
    cur_font = &font_normal;
}

static void tm_draw_list(void)
{
    GRECT r = tm_list_r;
    short i, x0 = r.g_x + 2, w = r.g_w - 4 - S_SBW, y;
    char b[32];
    short busy = st.load;
    if (!st.have_load) {                     /* no idle time: add the processes up */
        short k;
        busy = -1;
        for (k = 0; k < ntmv; k++)
            if (tmv[k].pct >= 0) busy = (busy < 0 ? 0 : busy) + tmv[k].pct;
        if (busy > 100) busy = 100;
    }
    unsigned long fr = st.have_mem ? st.mem_free : st.largest;

    {
        static const char *const head[TS_N] = { "Process", "PID", "CPU", "Memory", "Disk", "Network" };
        short e[TS_N + 1], c;
        tm_cols(e);
        for (c = 0; c < TS_N; c++) tm_head(e[c], e[c + 1], head[c], c == tm_sort);
    }

    frame(r.g_x, r.g_y, r.g_w, r.g_h, C_BLACK);
    fill(r.g_x + 1, r.g_y + 1, r.g_w - 2, r.g_h - 2, C_WHITE);
    for (i = 0; i < TM_ROWS; i++) tm_draw_row(i);
    sb_draw(&tm_list_r, TM_ROWS, ntmv, tm_top);
    (void)x0; (void)w; (void)y; (void)b; (void)busy; (void)fr;
    tm_draw_status();
}

static void tm_draw_button(short b, int down)
{
    GRECT r = tm_btn[b];
    int en = tm_enabled(b);
    short tw, c = en ? (down ? C_WHITE : C_BLACK) : C_LBLACK;
    fill(r.g_x + 1, r.g_y + 1, r.g_w - 2, r.g_h - 2, down ? C_LBLACK : C_LWHITE);
    bevel(&r, down);
    cur_font = &font_normal;
    tw = text_width(tm_btn_label[b]);
    s_text(r.g_x + (r.g_w - tw) / 2, r.g_y + (r.g_h - hchar) / 2, tm_btn_label[b], c, 1);
}

static void tm_draw_buttons(void) { short b; for (b = 0; b < TB_N; b++) tm_draw_button(b, 0); }

static void tm_draw_all(void)
{
    fill(tmwork.g_x, tmwork.g_y, tmwork.g_w, tmwork.g_h, C_LWHITE);
    tm_draw_list();
    tm_draw_buttons();
}

static void tm_redraw_area(const GRECT *area, void (*draw)(void))
{
    GRECT r, scr;
    short clip[4];
    if (tmwin < 0) return;
    scr.g_x = scr.g_y = 0; scr.g_w = scr_w; scr.g_h = scr_h;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get(tmwin, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w > 0 && r.g_h > 0) {
        if (clip_rect(area, &r) && clip_rect(&scr, &r)) {
            clip[0] = r.g_x; clip[1] = r.g_y;
            clip[2] = r.g_x + r.g_w - 1; clip[3] = r.g_y + r.g_h - 1;
            set_clip(1, clip);
            draw();
        }
        wind_get(tmwin, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
    set_clip(0, clip);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

/* the list, status line and buttons (they follow the selection) */
static void tm_refresh(void)
{
    GRECT a = tmwork;
    tm_redraw_area(&a, tm_draw_all);
}

/* ---- the window ---- */
/* the status line, and a second one when Disk and Network are N/A */
static short tm_status_h(void) { return (have_procio() ? 1 : 2) * (s_small_h() + 2) + 2; }

static void tm_layout(void)
{
    short bh = hchar + 7, i, bw = 96;
    tm_list_r.g_x = tmwork.g_x + S_M;
    tm_list_r.g_y = tmwork.g_y + S_M + TM_HEAD;
    tm_list_r.g_w = tmwork.g_w - 2 * S_M;
    tm_list_r.g_h = TM_ROWS * S_ROW + 4;
    tm_status_r.g_x = tm_list_r.g_x;
    tm_status_r.g_y = tm_list_r.g_y + tm_list_r.g_h + 4;
    tm_status_r.g_w = tm_list_r.g_w;
    tm_status_r.g_h = tm_status_h();
    for (i = 0; i < TB_N; i++) {
        tm_btn[i].g_w = bw; tm_btn[i].g_h = bh;
        tm_btn[i].g_y = tm_status_r.g_y + tm_status_r.g_h + 6;
        tm_btn[i].g_x = tm_list_r.g_x + tm_list_r.g_w - (TB_N - i) * (bw + 8) + 8;
    }
}

static short tm_work_w(void) { return S_M + TM_X_NET + 8 + S_SBW + 4 + S_M; }
static short tm_work_h(void)
{
    return S_M + TM_HEAD + TM_ROWS * S_ROW + 4 + 4 + tm_status_h() + 6 + hchar + 7 + S_M;
}

static void tm_close(void)
{
    if (tmwin < 0) return;
    wind_close(tmwin);
    wind_delete(tmwin);
    tmwin = -1;
    tm_forget_all();
}

static void tm_open(void)
{
    short kind = NAME | CLOSER | MOVER, ox, oy, ow, oh, x, y;
    if (tmwin >= 0) { wind_set(tmwin, WF_TOP, 0, 0, 0, 0); return; }
    ntmv = 0; tm_top = 0; tm_sel = -1;
    tm_sample();                             /* CPU shares from the next one */
    tmwork.g_w = tm_work_w(); tmwork.g_h = tm_work_h();
    x = (scr_w - tmwork.g_w) / 2;
    y = menu_ceil() + (menu_floor() - menu_ceil() - tmwork.g_h) / 2;
    if (y < hbox + 24) y = hbox + 24;
    wind_calc(WC_BORDER, kind, x, y, tmwork.g_w, tmwork.g_h, &ox, &oy, &ow, &oh);
    if (oy < hbox + 1) { y += hbox + 1 - oy; oy = hbox + 1; }
    tmwin = wind_create(kind, ox, oy, ow, oh);
    if (tmwin < 0) {
        form_alert(1, "[3][GoMiNT: no window available|for the Task Manager.][ OK ]");
        return;
    }
    wind_set_str(tmwin, WF_NAME, tm_title);
    wind_open(tmwin, ox, oy, ow, oh);
    wind_get(tmwin, WF_WORKXYWH, &tmwork.g_x, &tmwork.g_y, &tmwork.g_w, &tmwork.g_h);
    tm_layout();
}

static void tm_moved(const short *msg)
{
    wind_set(tmwin, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
    wind_get(tmwin, WF_WORKXYWH, &tmwork.g_x, &tmwork.g_y, &tmwork.g_w, &tmwork.g_h);
    tm_layout();
}

/* once a second while it is open: only the rows and the status line whose
 * text changed are drawn again; a process starting or ending, or the
 * selection going, redraws it all */
static short tm_row_now;
static void tm_draw_row_now(void) { tm_draw_row(tm_row_now); }

static void tm_tick(void)
{
    short n = ntmv, sel = tm_sel, top = tm_top, i, c;
    char k[40], cell[4][16], line[120];
#ifdef SHOTS
    long c0 = vdi_calls;
    struct timeval ta, tb;
    gettimeofday(&ta, NULL);
#endif
    tm_sample();
    if (ntmv != n || tm_sel != sel || tm_top != top) tm_refresh();
    else {
        GRECT g;
        for (i = 0; i < TM_ROWS; i++) {
            tm_row_texts(i, k, sizeof k, cell);
            if (strcmp(k, tm_shown[i])) {          /* another process: the row */
                tm_row_now = i;
                tm_row_rect(i, &g);
                tm_redraw_area(&g, tm_draw_row_now);
                continue;
            }
            for (c = 0; c < 4; c++)                /* else only changed numbers */
                if (strcmp(cell[c], tm_shown_cell[i][c])) {
                    strcpy(tm_shown_cell[i][c], cell[c]);
                    tm_cell_row = i; tm_cell_col = c;
                    tm_cell_rect(i, c, &g);
                    tm_redraw_area(&g, tm_draw_cell);
                }
        }
        tm_status_text(line, sizeof line);
        if (strcmp(line, tm_shown_status)) tm_redraw_area(&tm_status_r, tm_draw_status);
    }
#ifdef SHOTS
    {
        static short logged;
        FILE *lf;
        gettimeofday(&tb, NULL);
        if (logged < 20 && (lf = fopen("c:\\gomint\\launch.log", "a")) != NULL) {
            fprintf(lf, "tm tick: %ld text blits, %ld ms\n", vdi_calls - c0,
                    (tb.tv_sec - ta.tv_sec) * 1000L + (tb.tv_usec - ta.tv_usec) / 1000);
            fclose(lf);
            logged++;
        }
    }
#endif
}

static int tm_press(short b)
{
    short mx, my, mb, ks, in = 1, was = -1;
    if (!tm_enabled(b)) return 0;
    wind_update(BEG_MCTRL);
    do {
        graf_mkstate(&mx, &my, &mb, &ks);
        in = in_rect(mx, my, &tm_btn[b]);
        if (in != was) {
            was = in;
            graf_mouse(M_OFF, NULL); tm_draw_button(b, in); graf_mouse(M_ON, NULL);
        }
    } while (mb & 1);
    wind_update(END_MCTRL);
    graf_mouse(M_OFF, NULL); tm_draw_button(b, 0); graf_mouse(M_ON, NULL);
    return in;
}

static void tm_button(short b)
{
    TMPROC *p = tm_selp(), t;
    char a[200];
    if (!p) return;
    t = *p;
    switch (b) {
    case TB_SWITCH:
        bring_front(t.app);
        active_id = t.app;
        break;
    case TB_END:
        if (t.app >= 0) { quit_app(t.app); break; }       /* asked to quit, as Quit does */
        snprintf(a, sizeof a, "[2][End %s (process %d)?|It is asked to stop and|"
                 "may not save its work.][End|Cancel]", t.name, t.pid);
        if (form_alert(2, a) == 1 && Pkill(t.pid, SIGTERM) < 0)
            form_alert(1, "[3][GoMiNT could not end|that process.][ OK ]");
        break;
    case TB_KILL:
        snprintf(a, sizeof a, "[3][Kill %s (process %d) now?|It cannot save its work.|"
                 "Use this for a program|that does not respond.][Kill|Cancel]", t.name, t.pid);
        if (form_alert(2, a) == 1 && Pkill(t.pid, SIGKILL) < 0)
            form_alert(1, "[3][GoMiNT could not kill|that process.][ OK ]");
        break;
    }
    tm_sample();
    tm_refresh();
}

static void tm_click(short mx, short my)
{
    short b, mb, ks;
    if (my >= tm_list_r.g_y - TM_HEAD && my < tm_list_r.g_y &&
        mx >= tm_list_r.g_x && mx < tm_list_r.g_x + tm_list_r.g_w) {   /* a heading */
        short e[TS_N + 1], c;
        tm_cols(e);
        for (c = 0; c < TS_N; c++)
            if (mx >= e[c] && mx < e[c + 1]) {
                tm_set_sort(c);
                tm_refresh();
                break;
            }
        do graf_mkstate(&mx, &my, &mb, &ks); while (mb & 1);
        return;
    }
    if (in_rect(mx, my, &tm_list_r)) {
        if (mx >= tm_list_r.g_x + tm_list_r.g_w - 2 - S_SBW) {
            sb_track(&tm_list_r, TM_ROWS, ntmv, &tm_top, my, tm_refresh);
            return;
        } else {
            short row = (my - tm_list_r.g_y - 2) / S_ROW + tm_top;
            if (row >= 0 && row < ntmv) tm_sel = tmv[row].pid;
        }
        tm_refresh();
        do graf_mkstate(&mx, &my, &mb, &ks); while (mb & 1);
        return;
    }
    for (b = 0; b < TB_N; b++)
        if (in_rect(mx, my, &tm_btn[b])) {
            if (tm_press(b)) tm_button(b);
            return;
        }
}

static void tm_key(short kr)
{
    short scan = (kr >> 8) & 0xff, ch = kr & 0xff, i;
    if (ch == 27) { tm_close(); return; }
    for (i = 0; i < ntmv && tmv[i].pid != tm_sel; i++) ;
    if (scan == 0x48) i = i < ntmv && i > 0 ? i - 1 : 0;                 /* up */
    else if (scan == 0x50) i = i < ntmv - 1 ? i + 1 : ntmv - 1;          /* down; none: the first */
    else if (scan == 0x53) { if (tm_enabled(TB_END)) tm_button(TB_END); return; }   /* Delete */
    else if (ch == 13 || scan == 0x72) { if (tm_enabled(TB_SWITCH)) tm_button(TB_SWITCH); return; }
    else return;
    if (i < 0 || i >= ntmv) return;
    if (i == ntmv - 1 && tm_sel < 0) i = 0;
    tm_sel = tmv[i].pid;
    if (i < tm_top) tm_top = i;
    if (i >= tm_top + TM_ROWS) tm_top = i - TM_ROWS + 1;
    tm_refresh();
}

/* ======================================================================
 * About GoMiNT: a classic about box in its own window -- a mint green
 * band with the leaf and the name, what GoMiNT is, how to use it and
 * which optional patches are installed, and an OK button.
 * ==================================================================== */
#define AB_W     372                     /* work area width */
#define AB_BAND  64                      /* the green band at the top */
#define AB_M     12                      /* margin */
#define AB_NUSE  5                       /* entries of the usage guide */

/* How to use: a name in the normal font, one or two lines in the small */
static const struct { const char *name, *l1, *l2; } ab_use[AB_NUSE] = {
    { NULL,              "Opens the Start menu.",            NULL },
    { "Task button",     "Brings a program to the front;",   "click it again to hide it." },
    { "Right-click it",  "Hide, Quit, Kill or Do not show.", NULL },
    { "Right-click bar", "Also on the Start button: hide",   "automatically, Task Manager, Settings." },
    { "Tray",            "Drive, CPU, memory and network:",  "click one for details, the clock for the date." },
};

static short abwin = -1;
static GRECT abwork, ab_ok;
static char  ab_title[] = " About GoMiNT ";
/* offsets from the top of the work area */
static short ab_y_text, ab_y_use, ab_h_use, ab_y_pat, ab_h_pat, ab_y_ok;

static short ab_lh(void) { return s_small_h() + 3; }   /* small text line */
static short ab_ph(void) { return hchar + 2; }         /* patch line */

static int ab_patch(short i)
{
    return i == 0 ? st.have_disk : i == 1 ? have_procio() : workarea_ok();
}

static const char *const ab_patch_name[3] = {
    "Kernel disk counters", "Kernel per-process I/O", "XaAES work area"
};
static const char *const ab_patch_miss[3] = {
    "Drive activity: N/A",
    "Task Manager Disk and Network: N/A",
    "Full-size windows can cover the bar"
};

static void ab_measure(void)
{
    short sh = s_small_h(), i, miss = 0;
    for (i = 0; i < 3; i++) if (!ab_patch(i)) miss++;
    ab_y_text = AB_BAND + 10;
    ab_y_use = ab_y_text + 2 * hchar + ab_lh() + 14;
    ab_h_use = sh / 2 + 6 + 6;
    for (i = 0; i < AB_NUSE; i++)
        ab_h_use += hchar + 2 + (ab_use[i].l2 ? ab_lh() : 0);
    ab_y_pat = ab_y_use + ab_h_use + 14;
    ab_h_pat = sh / 2 + 6 + 3 * ab_ph() + miss * ab_lh() + 6;
    ab_y_ok = ab_y_pat + ab_h_pat + 10;
}

static short ab_work_h(void) { return ab_y_ok + hchar + 7 + AB_M; }

/* the leaf, k times its size */
static void draw_art_scaled(short idx, short x, short y, short k)
{
    short r, c, run;
    if (idx < 0 || idx >= ART_NICONS) return;
    for (r = 0; r < 16; r++) {
        const char *row = art_icons[idx].rows[r];
        for (c = 0; c < 16; c++) {
            if (row[c] == '.') continue;
            for (run = 1; c + run < 16 && row[c + run] == row[c]; run++) ;
            rect_pen(x + c * k, y + r * k, run * k, k, art_pen(row[c]));
            c += run - 1;
        }
    }
}

/* the normal bitmap font, k times its size; y is the top of the capitals.
 * Returns the x after the text. */
static short font_draw_k(short x, short y, const char *s, short k, short p)
{
    const GFONT *f = &font_normal;
    short i, r, b, run, w, x0;
    if (!f->data) {
        cur_font = &font_normal;
        return font_draw(x, y, s, (short)strlen(s), p);
    }
    y -= f->cap * k;
    for (i = 0; s[i]; i++) {
        int g = glyph_of(f, (unsigned char)s[i]);
        x0 = f->offs[g]; w = f->offs[g + 1] - x0;
        for (r = 0; r < f->h; r++) {
            const unsigned char *row = f->data + (long)r * f->fw;
            for (b = 0; b < w; b++) {
                short bit = x0 + b;
                if (!(row[bit >> 3] & (0x80 >> (bit & 7)))) continue;
                for (run = 1; b + run < w; run++) {
                    bit = x0 + b + run;
                    if (!(row[bit >> 3] & (0x80 >> (bit & 7)))) break;
                }
                rect_pen(x + b * k, y + r * k, run * k, k, p);
                b += run;
            }
        }
        x += w * k;
    }
    return x;
}

static short font_cap_h(void)
{
    const GFONT *f = &font_normal;
    return f->data ? f->base - f->cap + 1 : hchar;
}

/* an etched group box with its title in the top line */
static void ab_group(short x, short y, short w, short h, const char *t)
{
    short tw, sh = s_small_h();
    line(x, y, x + w - 2, y, C_LBLACK);       line(x, y, x, y + h - 2, C_LBLACK);
    line(x + w - 2, y, x + w - 2, y + h - 2, C_LBLACK);
    line(x, y + h - 2, x + w - 2, y + h - 2, C_LBLACK);
    line(x + 1, y + 1, x + w - 3, y + 1, C_WHITE); line(x + 1, y + 1, x + 1, y + h - 3, C_WHITE);
    line(x + w - 1, y, x + w - 1, y + h - 1, C_WHITE);
    line(x, y + h - 1, x + w - 1, y + h - 1, C_WHITE);
    cur_font = &font_small;
    tw = text_width(t);
    fill(x + 8, y - sh / 2 - 1, tw + 8, sh + 2, C_LWHITE);
    s_text(x + 12, y - hchar / 2, t, C_BLACK, 0);
    cur_font = &font_normal;
}

static void ab_draw_ok(int down)
{
    GRECT r = ab_ok;
    short tw;
    fill(r.g_x + 1, r.g_y + 1, r.g_w - 2, r.g_h - 2, down ? C_LBLACK : C_LWHITE);
    bevel(&r, down);
    frame(r.g_x - 1, r.g_y - 1, r.g_w + 2, r.g_h + 2, C_BLACK);   /* the default */
    cur_font = &font_normal;
    tw = text_width("OK");
    s_text(r.g_x + (r.g_w - tw) / 2, r.g_y + (r.g_h - hchar) / 2, "OK", down ? C_WHITE : C_BLACK, 1);
}

static void ab_draw_all(void)
{
    short x = abwork.g_x, y = abwork.g_y, w = abwork.g_w, i, ty, tx;
    short green = planes >= 8 ? NVDI_RGB(1, 3, 1) : planes >= 4 ? C_GREEN : C_BLACK;
    short light = planes >= 8 ? NVDI_RGB(2, 4, 2) : green;     /* #66CC66 */
    short dark  = planes >= 8 ? NVDI_RGB(0, 2, 1) : green;     /* #006633 */
    short go    = planes >= 8 ? NVDI_RGB(4, 5, 3) : pen(C_WHITE);   /* #CCFF99 */
    short sh = s_small_h(), lh = ab_lh(), k = 2, cap = font_cap_h();
    char b[64];
    GRECT tile;

    fill(x, y, w, abwork.g_h, C_LWHITE);

    /* the band: GoMiNT's menu banner green, lit at the top */
    rect_pen(x, y, w, AB_BAND, green);
    rect_pen(x, y, w, 2, light);
    rect_pen(x, y + AB_BAND - 2, w, 2, dark);
    tile.g_x = x + AB_M; tile.g_y = y + (AB_BAND - 56) / 2; tile.g_w = 56; tile.g_h = 56;
    fill(tile.g_x + 1, tile.g_y + 1, 54, 54, C_WHITE);
    bevel(&tile, 0);
    draw_art_scaled(art_find(strcasecmp(opt_leaf, "sage") ? "leaf" : "leaf-sage"),
                    tile.g_x + 4, tile.g_y + 4, 3);

    tx = tile.g_x + tile.g_w + 14;
    ty = y + 14;
    font_draw_k(tx + 2, ty + 2, "GoMiNT", k, dark);           /* shadow */
    tx = font_draw_k(tx, ty, "Go", k, go);
    font_draw_k(tx, ty, "MiNT", k, pen(C_WHITE));
    cur_font = &font_normal;
    snprintf(b, sizeof b, "Version %s", GOMINT_VERSION);
    font_draw(tile.g_x + tile.g_w + 14, ty + cap * k + 14 - (hchar - cap) / 2 + 1, b,
              (short)strlen(b), pen(C_WHITE));

    /* what it is */
    ty = y + ab_y_text;
    s_text(x + AB_M, ty, "A taskbar for FreeMiNT and XaAES,", C_BLACK, 0);
    s_text(x + AB_M, ty + hchar, "in the spirit of ACTION GoMac.", C_BLACK, 0);
    cur_font = &font_small;
    s_text(x + AB_M, ty + 2 * hchar + (lh - hchar) / 2 + 2,
           "Made by AtarianComputing, 2026.", C_LBLACK, 0);

    /* how to use it */
    ab_group(x + AB_M, y + ab_y_use, w - 2 * AB_M, ab_h_use, "How to use");
    ty = y + ab_y_use + sh / 2 + 6;
    {
        short nx = x + AB_M + 10, dx, nw = 0, c;
        char lab[24];
        snprintf(lab, sizeof lab, "%.15s button", opt_label);
        cur_font = &font_normal;
        for (i = 0; i < AB_NUSE; i++) {
            short tw = text_width(ab_use[i].name ? ab_use[i].name : lab);
            if (tw > nw) nw = tw;
        }
        dx = nx + nw + 10;
        for (i = 0; i < AB_NUSE; i++) {
            c = ty + (hchar + 2) / 2;            /* the centre of the first line */
            cur_font = &font_normal;
            s_text(nx, c - hchar / 2, ab_use[i].name ? ab_use[i].name : lab, C_BLACK, 0);
            cur_font = &font_small;
            s_text(dx, c - hchar / 2, ab_use[i].l1, C_BLACK, 0);
            if (ab_use[i].l2) s_text(dx, c + ab_lh() - hchar / 2, ab_use[i].l2, C_BLACK, 0);
            ty += hchar + 2 + (ab_use[i].l2 ? ab_lh() : 0);
        }
    }

    /* the optional patches */
    ab_group(x + AB_M, y + ab_y_pat, w - 2 * AB_M, ab_h_pat, "Optional patches (see the README)");
    ty = y + ab_y_pat + sh / 2 + 6;
    for (i = 0; i < 3; i++) {
        int on = ab_patch(i);
        const char *st_txt = on ? "Installed" : "N/A";
        draw_icon(on ? IC_CHECK : IC_CROSS, x + AB_M + 8, ty + (ab_ph() - 12) / 2, 0);
        cur_font = &font_normal;
        s_text(x + AB_M + 26, ty + (ab_ph() - hchar) / 2, ab_patch_name[i], C_BLACK, 0);
        s_text(x + w - AB_M - 10 - text_width(st_txt), ty + (ab_ph() - hchar) / 2, st_txt,
               on ? C_BLACK : C_LBLACK, 0);
        ty += ab_ph();
        if (!on) {
            cur_font = &font_small;
            s_text(x + AB_M + 26, ty + (lh - hchar) / 2, ab_patch_miss[i], C_LBLACK, 0);
            ty += lh;
        }
    }
    cur_font = &font_normal;
    ab_draw_ok(0);
}

static void ab_layout(void)
{
    ab_ok.g_w = 80; ab_ok.g_h = hchar + 7;
    ab_ok.g_x = abwork.g_x + abwork.g_w - AB_M - ab_ok.g_w;
    ab_ok.g_y = abwork.g_y + ab_y_ok;
}

static void ab_redraw_area(const GRECT *area)
{
    GRECT r, scr;
    short clip[4];
    if (abwin < 0) return;
    scr.g_x = scr.g_y = 0; scr.g_w = scr_w; scr.g_h = scr_h;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get(abwin, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    while (r.g_w > 0 && r.g_h > 0) {
        if (clip_rect(area, &r) && clip_rect(&scr, &r)) {
            clip[0] = r.g_x; clip[1] = r.g_y;
            clip[2] = r.g_x + r.g_w - 1; clip[3] = r.g_y + r.g_h - 1;
            set_clip(1, clip);
            ab_draw_all();
        }
        wind_get(abwin, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
    }
    set_clip(0, clip);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

static void ab_close(void)
{
    if (abwin < 0) return;
    wind_close(abwin);
    wind_delete(abwin);
    abwin = -1;
}

static void ab_open(void)
{
    short kind = NAME | CLOSER | MOVER, ox, oy, ow, oh, x, y;
    if (abwin >= 0) { wind_set(abwin, WF_TOP, 0, 0, 0, 0); return; }
    ab_measure();
    abwork.g_w = AB_W; abwork.g_h = ab_work_h();
    x = (scr_w - abwork.g_w) / 2;
    y = menu_ceil() + (menu_floor() - menu_ceil() - abwork.g_h) / 2;
    if (y < hbox + 24) y = hbox + 24;
    wind_calc(WC_BORDER, kind, x, y, abwork.g_w, abwork.g_h, &ox, &oy, &ow, &oh);
    if (oy < hbox + 1) { y += hbox + 1 - oy; oy = hbox + 1; }
    abwin = wind_create(kind, ox, oy, ow, oh);
    if (abwin < 0) {
        form_alert(1, "[1][GoMiNT " GOMINT_VERSION "|A taskbar for FreeMiNT and XaAES.][ OK ]");
        return;
    }
    wind_set_str(abwin, WF_NAME, ab_title);
    wind_open(abwin, ox, oy, ow, oh);
    wind_get(abwin, WF_WORKXYWH, &abwork.g_x, &abwork.g_y, &abwork.g_w, &abwork.g_h);
    ab_layout();
}

static void ab_moved(const short *msg)
{
    wind_set(abwin, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
    wind_get(abwin, WF_WORKXYWH, &abwork.g_x, &abwork.g_y, &abwork.g_w, &abwork.g_h);
    ab_layout();
}

static void ab_click(short mx, short my)
{
    short mb, ks, in = 1, was = -1;
    if (!in_rect(mx, my, &ab_ok)) return;
    wind_update(BEG_MCTRL);
    do {
        graf_mkstate(&mx, &my, &mb, &ks);
        in = in_rect(mx, my, &ab_ok);
        if (in != was) {
            was = in;
            graf_mouse(M_OFF, NULL); ab_draw_ok(in); graf_mouse(M_ON, NULL);
        }
    } while (mb & 1);
    wind_update(END_MCTRL);
    if (in) ab_close();
}

static void ab_key(short kr)
{
    short ch = kr & 0xff, scan = (kr >> 8) & 0xff;
    if (ch == 27 || ch == 13 || scan == 0x72 || scan == 0x61) ab_close();   /* Esc, Return, Enter, Undo */
}

/* ======================================================================
 * setup and main loop
 * ==================================================================== */
static int open_vdi(void)
{
    short work_in[11] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2 };
    short work_out[57], d;

    vh = graf_handle(&wchar, &hchar, &wbox, &hbox);
    v_opnvwk(work_in, &vh, work_out);
    if (!vh) return 0;
    scr_w = work_out[0] + 1;
    scr_h = work_out[1] + 1;
    vq_extnd(vh, 1, work_out);
    planes = work_out[4];

    vsf_interior(vh, 1);
    vsf_perimeter(vh, 0);
    vswr_mode(vh, MD_TRANS);
    vsl_type(vh, 1);
    vsl_width(vh, 1);
    vst_alignment(vh, 0, 5, &d, &d);
    can_rotate = vst_rotation(vh, 900) == 900;
    vst_rotation(vh, 0);
    return 1;
}

static int open_window(void)
{
    bw = scr_w;
    bh = BAR_H;
    bx = 0;
    by = opt_top ? hbox + 1 : scr_h - bh;

    {
        /* Make the WORK area exactly the bar: some XaAES themes give
         * frameless windows a thin edge, which then lands off-screen. */
        short ox, oy, ow, oh;
        if (!wind_calc(WC_BORDER, 0, bx, by, bw, bh, &ox, &oy, &ow, &oh) || ow <= 0) {
            ox = bx; oy = by; ow = bw; oh = bh;
        }
        win = wind_create(0, ox, oy, ow, oh);
        if (win < 0) return 0;
        win_outer.g_x = ox; win_outer.g_y = oy; win_outer.g_w = ow; win_outer.g_h = oh;
    }
    wind_set(win, WF_BEVENT, 1, 0, 0, 0);   /* clicks without topping */
    /* XaAES: float above every other window and never take the focus */
    if (opt_ontop) wind_set(win, WF_TOPMOST, 1, 0, 0, 0);
    wind_open(win, win_outer.g_x, win_outer.g_y, win_outer.g_w, win_outer.g_h);
    return 1;
}

/* the desktop work area without the bar, so fulled windows stop at it.
 * Needs XaAES with xaaes/apply-workarea.py; stock XaAES refuses the call
 * and nothing changes. */
static GRECT desk0;
static short desk_reserved;
static short wa_ok = -1;                 /* XaAES takes WF_WORKXYWH; -1 not tried */

static void reserve_desk(int on)
{
    if (on) {
        short x = desk0.g_x, y = desk0.g_y, w = desk0.g_w, h = desk0.g_h;
        if (opt_top) { short y2 = y + h; y = by + bh; h = y2 - y; }
        else h = by - y;
        desk_reserved = wind_set(0, WF_WORKXYWH, x, y, w, h) != 0;
        wa_ok = desk_reserved;
    } else if (desk_reserved) {
        wind_set(0, WF_WORKXYWH, -1, -1, -1, -1);
        desk_reserved = 0;
    }
}

/* does XaAES have the work area patch?  With auto-hide nothing was
 * reserved yet: set the whole desktop and back, which changes nothing */
static int workarea_ok(void)
{
    if (wa_ok < 0) {
        wa_ok = wind_set(0, WF_WORKXYWH, desk0.g_x, desk0.g_y, desk0.g_w, desk0.g_h) != 0;
        if (wa_ok) wind_set(0, WF_WORKXYWH, -1, -1, -1, -1);
    }
    return wa_ok;
}

/* auto-hide: the window shrinks to a 2 px strip at the bar's screen edge
 * (under the menu bar for a top bar) and grows back when the mouse
 * touches it */
static void strip_rect(GRECT *r)
{
    r->g_x = bx; r->g_w = bw; r->g_h = 2;
    r->g_y = opt_top ? by : scr_h - 2;
}

static void bar_place(int hide)
{
    GRECT r;
    short ox, oy, ow, oh;
    if (hide) strip_rect(&r);
    else { r.g_x = bx; r.g_y = by; r.g_w = bw; r.g_h = bh; }
    if (!wind_calc(WC_BORDER, 0, r.g_x, r.g_y, r.g_w, r.g_h, &ox, &oy, &ow, &oh) || ow <= 0) {
        ox = r.g_x; oy = r.g_y; ow = r.g_w; oh = r.g_h;
    }
    bar_hidden = (short)hide;
    hide_ticks = 0;
    wind_set(win, WF_CURRXYWH, ox, oy, ow, oh);
}

int main(void)
{
    short msg[8], ev, mx, my, mb, ks, kr, nc;
    int   quit = 0, last_min = -1;

    ap_id = appl_init();
    if (ap_id < 0) return 1;
    menu_register(ap_id, "  GoMiNT ");

    if (!open_vdi()) {
        form_alert(1, "[3][GoMiNT: no VDI workstation][ OK ]");
        appl_exit();
        return 1;
    }
    load_config();
#ifdef SHOTS
    {   /* test builds: which configuration file was found */
        FILE *lf = fopen("c:\\gomint\\launch.log", "a");
        char cwd[256];
        if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "?");
        if (lf) { fprintf(lf, "config: '%s' dir '%s' self '%s' cwd '%s'\n", cfg_path, cfg_dir, self_dir, cwd); fclose(lf); }
    }
#endif
    {   /* where this copy runs from, for "run" lines in xaaes.cnf */
        char cmd[256], tail[128];
        cmd[0] = 0;
        if (!shel_read(cmd, tail)) cmd[0] = 0;
        if (cmd[0] && cmd[1] == ':') norm_path(cmd, self_path, sizeof self_path);
        else snprintf(self_path, sizeof self_path, "%sgomint.app", cfg_dir);
    }
    font_find(&font_normal, opt_font);
    font_find(&font_small, opt_font_small);
    if (!font_small.data) font_small = font_normal;   /* one font for both */
    load_recent();
    uicons_init();
    {   /* quick launch icons may name icons from the resource files */
        short q, a;
        for (q = 0; q < quick.n && q < 16; q++)
            if (quick_icon[q][0])
                quick.it[q].icon = (a = icon_find(quick_icon[q])) >= 0 ? a : icon_find("app");
    }
    dhst_init();
    init_tray();
    stats_init();
    av_init();
    update_clock_text();
    scan_tasks();
    wind_get(0, WF_WORKXYWH, &desk0.g_x, &desk0.g_y, &desk0.g_w, &desk0.g_h);
    if (!open_window()) {
        form_alert(1, "[3][GoMiNT: no window available][ OK ]");
        v_clsvwk(vh);
        appl_exit();
        return 1;
    }
    graf_mouse(ARROW, NULL);
    layout();
    if (opt_autohide) { hide_ticks = 16; hide_hold = 1; }   /* show it for 2 s, then hide */
    else reserve_desk(1);

    while (!quit && !restart_me) {
        /* auto-hide watches the mouse every 125 ms (XaAES sends mouse
         * rectangle events only to the program in front, which the bar
         * never is); the meters still tick every 250 ms */
        /* an open tray panel is polled every 50 ms (see panel_poll) */
        int tick = 1;
        long period = pwin >= 0 ? 50L : opt_autohide ? 125L : 250L;
        ev = evnt_multi(MU_MESAG | MU_BUTTON | MU_TIMER | MU_KEYBD,
                        0x101, 3, 0,             /* any button down: with bit 8
                                                  * set the event is
                                                  * (buttons & 3) != 0 */
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msg, period, &mx, &my, &mb, &ks, &kr, &nc);
        if (ev & MU_TIMER) {                 /* the meters tick every 250 ms */
            static long elapsed;
            elapsed += period;
            tick = elapsed >= 250;
            if (tick) elapsed = 0;
        }
        if ((ev & MU_TIMER) && opt_autohide && pwin < 0) {   /* not while a panel is up */
            GRECT sr;
            short qx, qy, qb, qk;
            graf_mkstate(&qx, &qy, &qb, &qk);
            strip_rect(&sr);
            if (bar_hidden) {
                if (in_rect(qx, qy, &sr)) bar_place(0);
            } else if (qx >= bx && qx < bx + bw && qy >= by && qy < by + bh) {
                if (!hide_hold) hide_ticks = 0;          /* back on the bar */
            } else if (!hide_ticks) hide_ticks = HIDE_TICKS;   /* gone: hide after the delay */
            else if (--hide_ticks == 0) { hide_hold = 0; bar_place(1); }
        }

        if (ev & MU_MESAG) {
            switch (msg[0]) {
            case WM_REDRAW:
                if (msg[3] == win || (swin >= 0 && msg[3] == swin) ||
                    (tmwin >= 0 && msg[3] == tmwin) || (abwin >= 0 && msg[3] == abwin) ||
                    (pwin >= 0 && msg[3] == pwin)) {
                    GRECT r;
                    r.g_x = msg[4]; r.g_y = msg[5]; r.g_w = msg[6]; r.g_h = msg[7];
                    if (msg[3] == win) redraw(&r);
                    else if (msg[3] == pwin) win_paint(pwin, &r, pwin_draw_all);
                    else if (msg[3] == tmwin) tm_redraw_area(&r, tm_draw_all);
                    else if (msg[3] == abwin) ab_redraw_area(&r);
                    else s_redraw_area(&r, s_draw_all);
                }
                break;
            case WM_CLOSED:
                if (swin >= 0 && msg[3] == swin) settings_close(1);
                if (tmwin >= 0 && msg[3] == tmwin) tm_close();
                if (abwin >= 0 && msg[3] == abwin) ab_close();
                break;
            case WM_MOVED:
                if (swin >= 0 && msg[3] == swin) settings_moved(msg);
                if (tmwin >= 0 && msg[3] == tmwin) tm_moved(msg);
                if (abwin >= 0 && msg[3] == abwin) ab_moved(msg);
                break;
            case WM_TOPPED:
                if ((swin >= 0 && msg[3] == swin) || (tmwin >= 0 && msg[3] == tmwin) ||
                    (abwin >= 0 && msg[3] == abwin)) {
                    wind_set(msg[3], WF_TOP, 0, 0, 0, 0);
                    break;
                }
                /* AES without WF_BEVENT: treat it as a click, keep focus */
                if (msg[3] == win) {
                    short b;
                    graf_mkstate(&mx, &my, &mb, &ks);
                    do graf_mkstate(&mx, &my, &b, &ks); while (b & 3);
                    quit = click(mx, my, mb ? mb : 1);
                }
                break;
            case SHUT_COMPLETED:
                /* AESes that report completion; XaAES doesn't, and the
                 * timer (shutdown_tick) covers that */
                if (shutdown_mode >= 0 && msg[3] == 1) power_down();
                break;
            case AP_TERM:
                if (shutdown_mode < 0) quit = 1;
                break;
            case (short)DHST_ADD:            /* 0xdadd: msg[0] is signed */
                dhst_add(msg);
                break;
            case AP_DRAGDROP:                /* files dropped on the bar */
                dd_receive(msg);
                break;
            case VA_START: {                 /* a desktop's fallback drop */
                const char *a = (const char *)(((long)msg[3] << 16) | (unsigned short)msg[4]);
                short qx, qy, qb, qk, reply[8];
                graf_mkstate(&qx, &qy, &qb, &qk);
                dd_av(msg[1], a, qx, qy);
                memset(reply, 0, sizeof reply);
                reply[0] = AV_STARTED; reply[1] = ap_id;
                reply[3] = msg[3]; reply[4] = msg[4];
                appl_write(msg[1], 16, reply);
                break;
            }
            case VA_DRAGACCWIND:
                dd_av(msg[1], (const char *)(((long)msg[6] << 16) | (unsigned short)msg[7]), msg[4], msg[5]);
                break;
            }
        }

        if ((ev & MU_BUTTON) && !quit && (mb & 3) && wind_find(mx, my) == win) {
            short b;
            do graf_mkstate(&mx, &my, &b, &ks); while (b & 3);
            quit = click(mx, my, mb);
        } else if ((ev & MU_BUTTON) && !quit && (mb & 1) && pwin >= 0 &&
                   wind_find(mx, my) == pwin) {
            short b;
            do graf_mkstate(&mx, &my, &b, &ks); while (b & 3);
            panel_click(mx, my);
        } else if ((ev & MU_BUTTON) && !quit && (mb & 1) && swin >= 0 &&
                   wind_find(mx, my) == swin)
            settings_click(mx, my);
        else if ((ev & MU_BUTTON) && !quit && (mb & 1) && tmwin >= 0 &&
                 wind_find(mx, my) == tmwin)
            tm_click(mx, my);
        else if ((ev & MU_BUTTON) && !quit && (mb & 1) && abwin >= 0 &&
                 wind_find(mx, my) == abwin)
            ab_click(mx, my);
        if ((ev & MU_KEYBD) && pwin >= 0 && (kr & 0xff) == 27)
            panel_close();                   /* Esc: the open panel */
        else if (ev & MU_KEYBD) {            /* to the window in front */
            short top = -1, d;
            wind_get(0, WF_TOP, &top, &d, &d, &d);
            if (abwin >= 0 && (top == abwin || (swin < 0 && tmwin < 0))) ab_key(kr);
            else if (tmwin >= 0 && (top == tmwin || swin < 0)) tm_key(kr);
            else if (swin >= 0) settings_key(kr);
        }

#ifdef SHOTS
        /* test builds: "C:\gomint\open.txt" holding a tray slot number opens
         * that panel for 4 seconds, for screenshots without a mouse */
        if (ev & MU_TIMER) {
            long fd = Fopen("c:\\gomint\\open.txt", 0);
            if (fd >= 0) {
                char c = 0;
                Fread((short)fd, 1, &c);
                Fclose((short)fd);
                Fdelete("c:\\gomint\\open.txt");
                if (c >= '0' && c < '0' + TR_N) {
                    tray_click(c - '0');
                    shot_pclose = 16;                  /* closed again after 4 s */
                } else if (c == 'x') {                 /* close the open panel */
                    panel_close();
                } else if (c == 'h' || c == 'r' || c == 'H' || c == 'R') {
                    shot_force = c == 'H' || c == 'R';  /* capitals: go ahead */
                    begin_shutdown(c == 'h' || c == 'H' ? SHUT_POWER : SHUT_BOOT);
                } else if (c >= 'a' && c < 'a' + 16 && c - 'a' < quick.n) {
                    launch(&quick.it[c - 'a']);        /* a = first quick icon */
                } else if (c == 'L') {                 /* the Documents list */
                    MLIST *m = list_docs();
                    MITEM pick;
                    int ok;
                    FILE *lf;
                    memset(&pick, 0, sizeof pick);
                    shot_close = 200;
                    ok = m && run_menu(m, r_start.g_x, menu_y(scr_h), 0, &pick);
                    if ((lf = fopen("c:\\gomint\\launch.log", "a")) != NULL) {
                        fprintf(lf, "docs menu: %d items, picked %d\n", m ? m->n : -1, ok);
                        fclose(lf);
                    }
                    if (ok) {
                        do_item(&pick, -1);
                        free(pick.path); free(pick.args);
                    }
                    if (m) { ml_free(m); free(m); }
                    shot_close = 0;
                } else if (c == 'o' && docs.n) {       /* reopen the newest document */
                    MITEM t = docs.it[0];
                    t.path = xstrdup(t.path); t.args = xstrdup(t.args);
                    do_item(&t, -1);
                    free(t.path); free(t.args);
                } else if (c == 'B') {                 /* the bar's right-click menu */
                    shot_close = 200;
                    quit = bar_menu(r_start.g_x);
                    shot_close = 0;
                } else if (c == 'A') {                 /* About GoMiNT, again: closed */
                    if (abwin >= 0) ab_close(); else ab_open();
                } else if (c == 'M' && ntasks) {       /* the first task's menu */
                    shot_close = 200;
                    task_menu(0);
                    shot_close = 0;
                } else if (c == 'K') {                 /* the Task Manager, again: closed */
                    if (tmwin >= 0) tm_close(); else tm_open();
                } else if (c == 'S') {                 /* the settings window */
                    settings_open();
                } else if (c == 'T') {                 /* run C:\gomint\set.txt */
                    settings_test();
                } else if (c == 'P') {                 /* the Start menu, first submenu open */
                    sub_first = 0;
                    shot_close = 200;
                    start_menu();
                    shot_close = 0;
                } else if (c == 'Q' && tmwin >= 0) {   /* Task Manager: time each part, 20 times */
                    struct timeval a, b;
                    char buf[600], nm[24];
                    long t[8], fds[TM_MAX];
                    char fresh[3][200];
                    short k, i, row = 0;
                    FILE *lf;
                    for (k = 0; k < ntmv; k++) {          /* stat files kept open */
                        snprintf(nm, sizeof nm, "u:\\kern\\%d\\stat", tmv[k].pid);
                        fds[k] = Fopen(nm, 0);
                    }
                    {   /* does a kept file give fresh numbers? own stat, busy, again */
                        long me = -1, n;
                        for (k = 0; k < ntmv; k++) if (tmv[k].pid == Pgetpid()) me = fds[k];
                        if (me >= 0) {
                            struct timeval s0, s1;
                            Fseek(0, (short)me, 0); n = Fread((short)me, 199, fresh[0]); fresh[0][n > 0 ? n : 0] = 0;
                            gettimeofday(&s0, NULL);
                            do gettimeofday(&s1, NULL); while ((s1.tv_sec - s0.tv_sec) * 1000L + (s1.tv_usec - s0.tv_usec) / 1000 < 400);
                            Fseek(0, (short)me, 0); n = Fread((short)me, 199, fresh[1]); fresh[1][n > 0 ? n : 0] = 0;
                            snprintf(nm, sizeof nm, "%d\\stat", Pgetpid());
                            read_kern(nm, fresh[2], 200);
                        } else strcpy(fresh[0], "no own fd"), fresh[1][0] = fresh[2][0] = 0;
                    }
                    for (k = 0; k < 8; k++) {
                        gettimeofday(&a, NULL);
                        for (i = 0; i < 20; i++) {
                            short j;
                            if (k == 0) {                  /* the process list */
                                DIR *dp = opendir("u:\\kern");
                                struct dirent *de;
                                if (dp) { while ((de = readdir(dp)) != NULL) ; closedir(dp); }
                            } else if (k == 1 || k == 2) { /* stat, io files */
                                for (j = 0; j < ntmv; j++) {
                                    snprintf(nm, sizeof nm, "%d\\%s", tmv[j].pid, k == 1 ? "stat" : "io");
                                    read_kern(nm, buf, sizeof buf);
                                }
                            } else if (k == 3) {           /* appl_find */
                                for (j = 0; j < ntmv; j++)
                                    appl_find((const char *)(0xFFFF0000UL | (unsigned short)tmv[j].pid));
                            } else if (k == 4) {           /* the whole window */
                                tm_refresh();
                            } else if (k == 7) {           /* a whole tick */
                                tm_tick();
                            } else if (k == 6) {           /* kept stat files */
                                for (j = 0; j < ntmv; j++)
                                    if (fds[j] >= 0) { Fseek(0, (short)fds[j], 0); Fread((short)fds[j], sizeof buf - 1, buf); }
                            } else {                       /* one row */
                                GRECT g;
                                tm_row_now = row;
                                tm_row_rect(row, &g);
                                tm_redraw_area(&g, tm_draw_row_now);
                            }
                        }
                        gettimeofday(&b, NULL);
                        t[k] = (b.tv_sec - a.tv_sec) * 1000L + (b.tv_usec - a.tv_usec) / 1000;
                    }
                    if ((lf = fopen("c:\\gomint\\launch.log", "a")) != NULL) {
                        fprintf(lf, "tm parts, ms per 20, %d processes: list %ld, stat %ld, io %ld, "
                                "appl_find %ld, window %ld, row %ld, kept stat %ld, tick %ld\n", ntmv, t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7]);
                        fprintf(lf, "kept before: %.80s\nkept after:  %.80s\nfresh open:  %.80s\n", fresh[0], fresh[1], fresh[2]);
                        fclose(lf);
                    }
                    for (k = 0; k < ntmv; k++) if (fds[k] >= 0) Fclose((short)fds[k]);
                } else if (c == 'O') {                 /* Task Manager: sort by the next column */
                    if (tmwin >= 0) { tm_set_sort((tm_sort + 1) % TS_N); tm_refresh(); }
                } else if (c == 's') {                 /* the Start menu */
                    shot_close = 200;
                    start_menu();
                    shot_close = 0;
                } else if (c == 'N') {                 /* network lights: in, out, both, real */
                    shot_net = shot_net < 0 ? 1 : shot_net < 3 ? shot_net + 1 : -1;
                } else if (c == 'D') {                 /* drive light: on, real */
                    shot_io = shot_io < 0 ? 1 : -1;
                } else if (c == 'W') {                 /* log the desktop work area */
                    short wx, wy, ww, wh;
                    FILE *lf;
                    wind_get(0, WF_WORKXYWH, &wx, &wy, &ww, &wh);
                    if ((lf = fopen("c:\\gomint\\launch.log", "a")) != NULL) {
                        { short qx, qy, qb, qk; graf_mkstate(&qx, &qy, &qb, &qk); fprintf(lf, "workarea %d %d %d %d reserved %d hidden %d mouse %d,%d find %d win %d\n", wx, wy, ww, wh, desk_reserved, bar_hidden, qx, qy, wind_find(qx, qy), win); }
                        {   /* the top window's largest size */
                            short th, o, d, fx, fy, fw, fh;
                            if (wind_get(0, WF_TOP, &th, &o, &d, &d) && th > 0 &&
                                wind_get(th, WF_FULLXYWH, &fx, &fy, &fw, &fh))
                                fprintf(lf, "top %d full %d %d %d %d\n", th, fx, fy, fw, fh);
                        }
                        fclose(lf);
                    }
                }
            }
        }
#endif
        if ((ev & MU_TIMER) && tick) {
            short io = st.io_led, net = st.net_led, mem = mem_pct(st.mem_total, st.mem_free);
            stats_tick();
#ifdef SHOTS
            if (shot_net >= 0) st.net_led = shot_net;
            if (shot_io >= 0) st.io_led = shot_io;
            if (shot_pclose && --shot_pclose == 0) panel_close();
#endif
            if (pwin >= 0) panel_refresh();
            if (st.ticks == 0) shutdown_tick();
            if (st.ticks == 0) {                 /* once a second */
                time_t t = time(NULL);
                int changed = scan_tasks();
                int min = localtime(&t)->tm_min;
                if (min != last_min) {
                    last_min = min;
                    update_clock_text();
                    changed = 1;
                }
                if (changed) redraw_all();
                if (tmwin >= 0) tm_tick();
                else if (mem != mem_pct(st.mem_total, st.mem_free))
                    redraw_slot(TR_MEMORY);
            }
            if (io != st.io_led) redraw_slot(TR_DRIVE);
            if (net != st.net_led) redraw_slot(TR_NETWORK);
        }
        if ((ev & MU_TIMER) && pwin >= 0) panel_poll();
    }

    dhst_exit();
    panel_close();
    ab_close();
    tm_close();
    settings_close(0);
    reserve_desk(0);
    wind_close(win);
    wind_delete(win);
    v_clsvwk(vh);
    if (restart_me) {                        /* new settings: start again */
        char cmd[256], tail[128];
        if (shel_read(cmd, tail) && *cmd) shel_write(SWM_LAUNCH, 1, 0, cmd, tail);
    }
    appl_exit();
    return 0;
}
