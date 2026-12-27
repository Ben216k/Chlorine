// Chlorine's screens and buttons. The reports come from the console's error log (erpt.c) and the SD card (card.c).
#include <switch.h>

#include <string.h>

#include "reports.h"
#include "setup.h"

// The console: 80 columns and 45 rows of 16-pixel characters.
#define COLUMNS 80
#define MARGIN 2
#define WIDTH (COLUMNS - 2 * MARGIN)
#define HEADER_ROW 2
#define TITLE_ROW 3
#define BODY_TOP 5
#define BODY_ROWS 36
#define LIST_TOP 4
#define LIST_ROWS 37
#define STATUS_ROW 43
#define FOOTER_ROW 45

#define CYAN "\x1b[36m"
#define GREEN "\x1b[32m"
#define RED "\x1b[31m"
#define RESET "\x1b[0m"

#define QUIT "(+) Quit"

typedef enum {
    SCREEN_REPORT,
    SCREEN_LIST,
    SCREEN_MANAGE,
} Screen;

typedef enum {
    CONFIRM_NONE,
    CONFIRM_DELETE,  // deletes the console's copy first
    CONFIRM_CLEAR_CONSOLE,
    CONFIRM_CLEAR_CARD,
} Confirm;

static Screen g_screen;
static Confirm g_confirm;
static int g_current;
static int g_scroll;  // the first line on the report screen
static int g_top;     // the first report on the list screen
static int g_option;  // the manage screen's 0 is the console and 1 is the SD card
static bool g_others;  // the errors that aren't crashes are listed too
static Setup g_setup;
static char g_status[512];
static const char *g_status_color = GREEN;

// ---- counts and names -----------------------------------------------------------------------------------------------

// Chlorine's own reports on the console.
static int consoleCount(void) {
    int n = 0;
    for (int i = 0; i < g_report_count; i++) n += g_reports[i].kind == KIND_RECORD && g_reports[i].on_console;
    return n;
}

static int cardCount(void) {
    int n = 0;
    for (int i = 0; i < g_report_count; i++) n += g_reports[i].path[0] != 0;
    return n;
}

static int bothCount(void) {
    int n = 0;
    for (int i = 0; i < g_report_count; i++) n += g_reports[i].on_console && g_reports[i].path[0];
    return n;
}

static const char *place(const Report *r) {
    if (r->kind == KIND_STOCK) return r->saved ? "(stock, saved to SD card)" : "(stock creport)";
    if (r->kind == KIND_OTHER) return r->saved ? "(saved to SD card)" : "";
    if (!r->on_console) return "(only present on SD card)";
    return r->path[0] ? "(saved to SD card)" : "";
}

// Writes the game and time with `gap` between them. A name that doesn't fit in `width` ends in "...".
static void title(const Report *r, const char *gap, int width, char *out, size_t size) {
    const int name = width - (r->when[0] ? (int)(strlen(r->when) + strlen(gap)) : 0);
    const bool cut = (int)strlen(r->game) > name;
    snprintf(out, size, "%.*s%s%s%s", cut ? name - 3 : name, r->game, cut ? "..." : "", r->when[0] ? gap : "", r->when);
}

// ---- drawing --------------------------------------------------------------------------------------------------------

static void at(int row, int column) { printf("\x1b[%d;%dH", row, column + 1); }

static void atRight(int row, const char *text) {
    at(row, COLUMNS - MARGIN - (int)strlen(text));
    printf("%s", text);
}

static void drawReport(void) {
    const Report *r = &g_reports[g_current];
    const char *where = place(r);
    char line[WIDTH + 1];
    title(r, "  ", WIDTH - (where[0] ? (int)strlen(where) + 2 : 0), line, sizeof line);
    at(TITLE_ROW, MARGIN);
    printf("%s%s%s", line, where[0] ? "  " : "", where);
    for (int i = 0; i < BODY_ROWS && g_scroll + i < r->line_count; i++) {
        const Line *text = &r->lines[g_scroll + i];
        at(BODY_TOP + i, MARGIN);
        printf(text->kind == LINE_HEADING ? CYAN "%s" RESET : "%s", text->text);
    }
}

static void drawList(void) {
    if (g_error[0]) {
        at(TITLE_ROW, MARGIN);
        printf(RED "%s" RESET, g_error);
    } else if (g_setup.state == SETUP_BROKEN) {
        at(TITLE_ROW, MARGIN);
        printf(RED "%s" RESET, g_setup.message);
    }
    if (!g_report_count) {
        at(LIST_TOP, MARGIN);
        printf("No crash reports.");
    }
    if (g_current < g_top) g_top = g_current;
    if (g_current >= g_top + LIST_ROWS) g_top = g_current - LIST_ROWS + 1;
    if (g_top > 0 && g_top + LIST_ROWS > g_report_count)
        g_top = g_report_count > LIST_ROWS ? g_report_count - LIST_ROWS : 0;
    for (int i = 0; i < LIST_ROWS && g_top + i < g_report_count; i++) {
        const Report *r = &g_reports[g_top + i];
        const bool selected = g_top + i == g_current;
        // The name gets what "> ", the time and the longest place() leave of the row.
        const int name = WIDTH - 2 - 2 - 16 - 2 - 25;
        const int room = r->when[0] ? name : name + 2 + 16;
        const bool cut = (int)strlen(r->game) > room;
        at(LIST_TOP + i, MARGIN);
        printf("%s%-*.*s%s", selected ? CYAN "> " : "  ", cut ? room - 3 : room, cut ? room - 3 : room, r->game,
               cut ? "..." : "");
        if (r->when[0]) printf("  %-16s", r->when);
        printf("  %s" RESET, place(r));
    }
}

static void drawManage(void) {
    const char *const options[] = {"Clear all Chlorine reports from the console error log",
                                   "Clear all Chlorine reports from the SD card"};
    const int counts[] = {consoleCount(), cardCount()};
    for (int i = 0; i < 2; i++) {
        at(LIST_TOP + i, MARGIN);
        printf("%s%s (%d)" RESET, g_option == i ? CYAN "> " : "  ", options[i], counts[i]);
    }
    int row = LIST_TOP + 4;
    at(row++, MARGIN);
    printf(CYAN "Setup" RESET);
    at(row++, MARGIN);
    printf("creport    %s%s", g_setup.creport[0] ? g_setup.creport : "none of Chlorine's",
           g_setup.built_in ? " (built into kaiHEN)" : "");
    at(row++, MARGIN);
    printf("kaiHEN     %s", g_setup.kaihen[0] ? g_setup.kaihen : "unknown version");
    at(row++, MARGIN);
    printf("LayeredFS  %s%s", g_setup.layeredfs ? "on" : "off", g_setup.layeredfs_live ? "" : " (from kaihen.ini)");
    if (g_setup.state == SETUP_WORKS) return;
    at(row + 1, MARGIN);
    printf("%s%s" RESET, g_setup.state == SETUP_BROKEN ? RED : "", g_setup.message);
}

static void drawConfirm(void) {
    char question[128], note[64] = "";
    const int console = consoleCount(), card = cardCount(), both = bothCount();
    if (g_confirm == CONFIRM_DELETE) {
        const Report *r = &g_reports[g_current];
        snprintf(question, sizeof question, "Are you sure you want to delete this report from the %s?",
                 r->on_console ? "system error log" : "SD card");
        if (r->kind == KIND_RECORD && r->on_console && !r->path[0])
            snprintf(note, sizeof note, "(Report not saved to SD card yet)");
    } else {
        const bool from_console = g_confirm == CONFIRM_CLEAR_CONSOLE;
        const int count = from_console ? console : card, only = count - both;
        snprintf(question, sizeof question, "Are you sure you want to clear %s%d report%s from the %s?",
                 count == 1 ? "" : "all ", count, count == 1 ? "" : "s", from_console ? "system error log" : "SD card");
        if (only)
            snprintf(note, sizeof note, from_console ? "(%d not saved to SD card yet)" : "(%d only present on SD card)",
                     only);
    }
    at(note[0] ? STATUS_ROW - 1 : STATUS_ROW, MARGIN);
    printf(RED "%s" RESET, question);
    if (note[0]) {
        at(STATUS_ROW, MARGIN);
        printf(RED "%s" RESET, note);
    }
}

static void drawReportFooter(void) {
    const Report *r = &g_reports[g_current];
    const char *const save = r->path[0] || r->saved ? "" : "(A) Save to SD   ";
    const char *const scroll = r->line_count > BODY_ROWS ? "   (Up/Down) Scroll" : "";
    const char *const labels[] = {r->on_console ? "Delete from Console" : "Delete from SD", "Delete"};
    char line[160];
    for (int i = 0; i < 2; i++) {
        snprintf(line, sizeof line, "%s(X) %s   (L/R) Switch Report (%d/%d)%s", save, labels[i], g_current + 1,
                 g_report_count, scroll);
        if (strlen(line) <= WIDTH) break;
    }
    at(FOOTER_ROW, MARGIN);
    printf("%.*s", WIDTH, line);
}

static void draw(void) {
    printf("\x1b[2J");
    at(HEADER_ROW, MARGIN);
    printf(CYAN "Chlorine v" CHLORINE_VERSION RESET);
    atRight(HEADER_ROW, g_screen == SCREEN_REPORT && !g_confirm ? "(-) All Reports   " QUIT : QUIT);
    if (g_screen == SCREEN_REPORT) drawReport();
    else if (g_screen == SCREEN_LIST) drawList();
    else drawManage();
    if (g_confirm) {
        drawConfirm();
        at(FOOTER_ROW, MARGIN);
        printf("(A) Confirm   (B) Cancel");
        return;
    }
    if (g_status[0]) {
        at(STATUS_ROW, MARGIN);
        printf("%s%.*s" RESET, g_status_color, WIDTH, g_status);
    }
    if (g_screen == SCREEN_REPORT) {
        drawReportFooter();
        return;
    }
    at(FOOTER_ROW, MARGIN);
    if (g_screen == SCREEN_MANAGE) {
        printf("(A) Select   (B) Back");
        return;
    }
    printf("%s(Y) Manage   (-) %s", g_report_count ? "(A) View   (X) Delete   " : "",
           g_others ? "Hide Other Errors" : "Show All Errors");
    if (g_report_count) {
        char position[32];
        snprintf(position, sizeof position, "(%d/%d)", g_current + 1, g_report_count);
        atRight(FOOTER_ROW, position);
    }
}

// ---- actions --------------------------------------------------------------------------------------------------------

static void saveCurrent(void) {
    Report *r = &g_reports[g_current];
    if (r->kind != KIND_RECORD) {
        int missing;
        const bool saved = saveError(r, &missing);
        g_status_color = saved ? GREEN : RED;
        if (!saved) snprintf(g_status, sizeof g_status, "Couldn't save to " ERRORS);
        else if (!missing) snprintf(g_status, sizeof g_status, "Saved to " ERRORS);
        else
            snprintf(g_status, sizeof g_status, "Saved to " ERRORS " (couldn't save %d attachment%s)", missing,
                     missing == 1 ? "" : "s");
        return;
    }
    bool with_screenshot = false;
    const bool saved = saveToCard(r, &with_screenshot);
    g_status_color = saved ? GREEN : RED;
    if (!saved) snprintf(g_status, sizeof g_status, "Couldn't save to " FOLDER);
    else snprintf(g_status, sizeof g_status, "Saved to %s%s", r->path,
                  with_screenshot ? " (and .jpg)" : r->has_screenshot ? " (couldn't save its screenshot)" : "");
}

// Selects the next report, or the last one if there is no next.
static void afterDeleting(void) {
    dropDeleted();
    g_scroll = 0;
    if (g_current >= g_report_count) g_current = g_report_count ? g_report_count - 1 : 0;
    if (!g_report_count) g_screen = SCREEN_LIST;
}

static void deleteCurrent(void) {
    Report *r = &g_reports[g_current];
    const bool from_console = r->on_console;
    const char *const from = from_console ? "console" : "SD card";
    uint32_t rc = 0;
    const bool deleted = from_console ? deleteFromConsole(r, &rc) : deleteFromCard(r);
    g_status_color = RED;
    if (deleted) {
        char name[WIDTH + 1];
        const char *const what = r->kind == KIND_OTHER ? "" : "Crash report ";
        title(r, " ", WIDTH - (int)(strlen(what) + strlen(" deleted from .") + strlen(from)), name, sizeof name);
        snprintf(g_status, sizeof g_status, "%s%s deleted from %s.", what, name, from);
    } else if (from_console) {
        snprintf(g_status, sizeof g_status, "Couldn't delete the report from the console (%08X).", (unsigned)rc);
    } else {
        snprintf(g_status, sizeof g_status, "Couldn't delete the report from the SD card.");
    }
    afterDeleting();
}

static void clearAll(bool from_console) {
    at(FOOTER_ROW, MARGIN);
    printf("%-*s", WIDTH, "Deleting reports...");
    consoleUpdate(NULL);
    const int count = from_console ? consoleCount() : cardCount();
    uint32_t rc = 0;
    for (int i = 0; i < g_report_count; i++) {
        Report *r = &g_reports[i];
        if (from_console && r->on_console && r->kind == KIND_RECORD) deleteFromConsole(r, &rc);
        if (!from_console && r->path[0]) deleteFromCard(r);
    }
    const int left = from_console ? consoleCount() : cardCount();
    const char *const from = from_console ? "console" : "SD card";
    g_status_color = RED;
    if (left) snprintf(g_status, sizeof g_status, "Couldn't delete %d of %d crash reports from %s.", left, count, from);
    else snprintf(g_status, sizeof g_status, "%d crash report%s deleted from %s.", count, count == 1 ? "" : "s", from);
    g_screen = SCREEN_LIST;
    afterDeleting();
}

// Calls `load` with the services open that reports' names and times come from.
static void withNames(void (*load)(void)) {
    const bool ncm = R_SUCCEEDED(ncmInitialize());
    const bool time = R_SUCCEEDED(timeInitialize());
    load();
    if (time) timeExit();
    if (ncm) ncmExit();
}

// Lists or hides the errors that aren't crashes, and keeps the selected report selected.
static void toggleOthers(void) {
    at(FOOTER_ROW, MARGIN);
    printf("%-*s", WIDTH, "Reading the error log...");
    consoleUpdate(NULL);
    Report selected = {0};
    if (g_report_count) selected = g_reports[g_current];
    g_others = !g_others;
    if (g_others) withNames(loadOthers);
    else dropOthers();
    g_current = 0;
    for (int i = 0; i < g_report_count; i++)
        if (!memcmp(&g_reports[i].id, &selected.id, sizeof selected.id) && !strcmp(g_reports[i].path, selected.path))
            g_current = i;
}

// ---- input ----------------------------------------------------------------------------------------------------------

static void show(Screen screen) {
    g_screen = screen;
    g_scroll = 0;
    g_status[0] = 0;
}

static void updateConfirm(u64 down) {
    const Confirm confirm = g_confirm;
    if (down & HidNpadButton_B) {
        g_confirm = CONFIRM_NONE;
    } else if (down & HidNpadButton_A) {
        if (confirm == CONFIRM_DELETE) deleteCurrent();
        else clearAll(confirm == CONFIRM_CLEAR_CONSOLE);
        g_confirm = CONFIRM_NONE;
    }
}

static void updateReport(u64 down, int step) {
    const Report *r = &g_reports[g_current];
    const int most = r->line_count > BODY_ROWS ? r->line_count - BODY_ROWS : 0;
    if (step && g_scroll + step >= 0 && g_scroll + step <= most) g_scroll += step;
    if (down & (HidNpadButton_Minus | HidNpadButton_B)) {
        show(SCREEN_LIST);
    } else if (down & (HidNpadButton_L | HidNpadButton_R)) {
        g_current = (g_current + ((down & HidNpadButton_R) ? 1 : g_report_count - 1)) % g_report_count;
        show(SCREEN_REPORT);
    } else if (down & HidNpadButton_X) {
        g_confirm = CONFIRM_DELETE;
        g_status[0] = 0;
    } else if ((down & HidNpadButton_A) && !r->path[0] && !r->saved) {
        saveCurrent();
    }
}

static void updateList(u64 down, int step) {
    if (down & HidNpadButton_Y) {
        g_option = 0;
        show(SCREEN_MANAGE);
        return;
    }
    if (down & HidNpadButton_Minus) {
        g_status[0] = 0;
        toggleOthers();
        return;
    }
    if (!g_report_count) return;
    if (step && g_current + step >= 0 && g_current + step < g_report_count) {
        g_current += step;
        g_status[0] = 0;
    }
    if (down & HidNpadButton_A) {
        show(SCREEN_REPORT);
    } else if (down & HidNpadButton_X) {
        g_confirm = CONFIRM_DELETE;
        g_status[0] = 0;
    }
}

static void updateManage(u64 down, int step) {
    if (step) {
        g_option = step > 0;
        g_status[0] = 0;
    }
    if (down & HidNpadButton_B) {
        show(SCREEN_LIST);
    } else if (down & HidNpadButton_A) {
        g_status[0] = 0;
        if (g_option ? cardCount() : consoleCount()) {
            g_confirm = g_option ? CONFIRM_CLEAR_CARD : CONFIRM_CLEAR_CONSOLE;
        } else {
            g_status_color = RED;
            snprintf(g_status, sizeof g_status, "There are no Chlorine reports %s.",
                     g_option ? "on the SD card" : "on the console");
        }
    }
}

static void update(u64 down, int step) {
    if (g_confirm) updateConfirm(down);
    else if (g_screen == SCREEN_REPORT) updateReport(down, step);
    else if (g_screen == SCREEN_LIST) updateList(down, step);
    else updateManage(down, step);
}

// Opens the newest crash on the console. The list comes first if there is none, if Chlorine didn't catch it, or if the
// setup has a problem to show.
static void start(void) {
    int newest = 0;
    while (newest < g_report_count && !g_reports[newest].on_console) newest++;
    const bool crashed = newest < g_report_count;
    const char *record = crashed ? g_reports[newest].text : NULL;
    g_setup = checkSetup(record, crashed);
    g_current = crashed ? newest : 0;
    g_screen = record && g_setup.state != SETUP_BROKEN ? SCREEN_REPORT : SCREEN_LIST;
}

int main(void) {
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    at(HEADER_ROW, MARGIN);
    printf(CYAN "Chlorine v" CHLORINE_VERSION RESET);
    at(TITLE_ROW, MARGIN);
    printf("Reading crash reports...");
    consoleUpdate(NULL);

    withNames(loadConsole);
    loadCard();
    start();

    int held = 0;
    bool dirty = true;
    while (appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad), now = padGetButtons(&pad);
        if (down & HidNpadButton_Plus) break;
        // Up and Down move a line at a time, and keep moving while held.
        int step = 0;
        if (now & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) {
            if (held == 0 || (held > 20 && held % 3 == 0)) step = (now & HidNpadButton_AnyUp) ? -1 : 1;
            held++;
        } else {
            held = 0;
        }
        if (down || step) {
            update(down, step);
            dirty = true;
        }
        if (dirty) {
            draw();
            dirty = false;
        }
        consoleUpdate(NULL);
    }

    freeReports();
    consoleExit(NULL);
    return 0;
}
