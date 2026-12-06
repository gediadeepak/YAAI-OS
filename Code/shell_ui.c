#include "shell_ui.h"
#include "apps.h"
#include "edit_keys.h"
#include "screen.h"
#include "settings.h"
static const ShellApp app_list[SHELL_APP_COUNT] = {
    {6, SHELL_EVERYDAY, 9, "Files", "F4", "files folders documents storage"},
    {APP_WEB, SHELL_EVERYDAY, SHELL_WEB, "Browser", "", "browser web internet http pages"},
    {3, SHELL_EVERYDAY, 17, "Notes", "F12", "notes text editor write document create"},
    {SHELL_ICON_CALENDAR, SHELL_EVERYDAY, SHELL_CALENDAR, "Calendar", "", "calendar date month clock"},
    {2, SHELL_SYSTEM, 3, "Settings", "F2", "settings system preferences appearance display sound time"},
    {1, SHELL_UTILITIES, 2, "Terminal", "F1", "terminal console command shell"},
    {5, SHELL_UTILITIES, 15, "Calculator", "F11", "calculator arithmetic numbers maths"},
    {4, SHELL_SYSTEM, 12, "About", "F5", "about version memory information yaai"}
};

static const struct { const char *name; unsigned icon; } categories[] = {
    {"All apps", SHELL_ICON_APPS},
    {"Everyday", SHELL_ICON_CALENDAR},
    {"Create", SHELL_ICON_CREATE},
    {"Utilities", SHELL_ICON_TOOLS},
    {"System", 2}
};
const ShellApp *shell_app(unsigned i) { return i < SHELL_APP_COUNT ? &app_list[i] : 0; }
static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int matches(const char *s, const char *q) {
    if (!q[0])
        return 1;
    for (unsigned i = 0; s[i]; ++i) {
        unsigned k = 0;
        while (q[k] && s[i + k] && lower(q[k]) == lower(s[i + k]))
            ++k;
        if (!q[k])
            return 1;
    }
    return 0;
}
static int app_visible(const ShellLauncher *s, const ShellApp *app) {
    if (s->query[0]) return matches(app->keywords, s->query) || matches(app->name, s->query);
    return s->category == SHELL_ALL || s->category == app->category ||
           (s->category == SHELL_CREATE && app->id == APP_NOTES);
}

unsigned shell_launcher_count(const ShellLauncher *s) {
    unsigned n = 0;
    if (!s)
        return 0;
    for (unsigned i = 0; i < SHELL_APP_COUNT; ++i)
        if (app_visible(s, &app_list[i]))
            ++n;
    return n;
}
const ShellApp *shell_launcher_app(const ShellLauncher *s, unsigned index) {
    if (!s)
        return 0;
    for (unsigned i = 0; i < SHELL_APP_COUNT; ++i)
        if (app_visible(s, &app_list[i])) {
            if (!index)
                return &app_list[i];
            --index;
        }
    return 0;
}
void shell_launcher_init(ShellLauncher *s) {
    if (s)
        *s = (ShellLauncher){.category = SHELL_EVERYDAY};
}
void shell_launcher_category(ShellLauncher *s, unsigned category) {
    if (category >= SHELL_CATEGORY_COUNT) return;
    *s = (ShellLauncher){.category = category};
}

static void search_changed(ShellLauncher *s) {
    s->selected = shell_launcher_count(s) ? 0 : -1;
    s->select_all = 0;
}
int shell_launcher_key(ShellLauncher *s, char key) {
    if (!s)
        return 0;
    unsigned k = (unsigned char)key, n = shell_launcher_count(s);
    if (key == 27) {
        if (s->query[0]) {
            shell_launcher_category(s, s->category);
            return 0;
        }
        return SHELL_CLOSE;
    }
    if (k == EDIT_SELECT_ALL) {
        s->select_all = 1;
        return 0;
    }
    if (key == '\b') {
        unsigned count = 0;
        while (s->query[count])
            ++count;
        if (count)
            s->query[s->select_all ? 0 : count - 1] = 0;
        search_changed(s);
        return 0;
    }
    if (key == '\n') {
        if (s->selected < 0)
            return 0;
        if ((unsigned)s->selected < n) {
            const ShellApp *app = shell_launcher_app(s, (unsigned)s->selected);
            return app ? app->target : 0;
        }
        return (unsigned)s->selected == n ? 13 : 14;
    }
    if (k == EDIT_HOME) {
        s->selected = n ? 0 : -1;
        return 0;
    }
    if (k == EDIT_END) {
        s->selected = (int)n + 1;
        return 0;
    }
    if (k == EDIT_PAGE_DOWN) {
        s->selected = (int)n;
        return 0;
    }
    if (k == EDIT_PAGE_UP) {
        s->selected = n ? 0 : -1;
        return 0;
    }
    if (!s->query[0] && (k == EDIT_LEFT || k == EDIT_RIGHT)) {
        unsigned step = k == EDIT_LEFT ? SHELL_CATEGORY_COUNT - 1 : 1;
        shell_launcher_category(s, (s->category + step) % SHELL_CATEGORY_COUNT);
        return 0;
    }
    if (key == '\t' || k == EDIT_DOWN || k == EDIT_UP) {
        int step = k == EDIT_UP ? -1 : 1, total = (int)n + 2;
        if (s->selected < 0)
            s->selected = 0;
        else
            s->selected = (s->selected + step % total + total) % total;
        return 0;
    }
    if (k == 1)
        return 2;
    if (k == 2)
        return 3;
    if (k == 3)
        return SHELL_DEVICES;
    if (k == 4)
        return 9;
    if (k == 5)
        return 12;
    if (k == 20)
        return 15;
    if (k == 30)
        return 17;
    if (k >= 32 && k <= 126) {
        unsigned count = 0;
        while (s->query[count])
            ++count;
        if (s->select_all)
            count = 0;
        if (count + 1 < sizeof(s->query)) {
            s->query[count] = key;
            s->query[count + 1] = 0;
            search_changed(s);
        }
        return 0;
    }
    return 0;
}
static int inside(GuiRect r, int x, int y) {
    return r.width > 0 && r.height > 0 && x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}
static int minimum(int a, int b) { return a < b ? a : b; }
static int rail_width(GuiRect b) { return minimum(186, b.width / 3); }

GuiRect shell_launcher_bounds(unsigned width, unsigned height, GuiRect dock) {
    (void)height;
    int w = minimum(690, (int)width - 24), h = minimum(540, dock.y - 24);
    if (h < 1) h = 1;
    int left = minimum(dock.x + 12, (int)width - w - 12);
    if (left < 12) left = 12;
    return (GuiRect){left, dock.y - h - 12, w, h};
}

static GuiRect search_rect(GuiRect b) {
    int x = rail_width(b) + 15;
    return (GuiRect){b.x + x, b.y + 15, b.width - x - 28, 34};
}

static GuiRect category_rect(GuiRect b, unsigned index) {
    int step = b.height < 430 ? 38 : 48;
    return (GuiRect){b.x + 10, b.y + 66 + (int)index * step, rail_width(b) - 20, step - 4};
}

GuiRect shell_launcher_tile(GuiRect b, unsigned index, unsigned count) {
    if (index >= count) return (GuiRect){0};
    int step = minimum(82, (b.height - 105) / (int)count);
    int x = rail_width(b) + 15;
    return (GuiRect){b.x + x, b.y + 91 + (int)index * step, b.width - x - 15, step - 6};
}

static GuiRect power_rect(GuiRect b, int shutdown) {
    return (GuiRect){b.x + 10, b.y + b.height - 80 + shutdown * 35, rail_width(b) - 20, 33};
}
int shell_launcher_hit(const ShellLauncher *s, GuiRect b, int x, int y) {
    if (!s || !inside(b, x, y))
        return 0;
    GuiRect search = search_rect(b);
    if (inside(search, x, y))
        return s->query[0] && x >= search.x + search.width - 32 ? SHELL_CLEAR : SHELL_SEARCH;
    for (unsigned i = 0; i < SHELL_CATEGORY_COUNT; ++i)
        if (inside(category_rect(b, i), x, y)) return SHELL_CATEGORY + (int)i;
    unsigned count = shell_launcher_count(s);
    for (unsigned i = 0; i < count; ++i)
        if (inside(shell_launcher_tile(b, i, count), x, y)) {
            const ShellApp *app = shell_launcher_app(s, i);
            return app ? app->target : 0;
        }
    if (inside(power_rect(b, 0), x, y))
        return 13;
    if (inside(power_rect(b, 1), x, y))
        return 14;
    return 0;
}
int shell_launcher_hover(ShellLauncher *s, GuiRect b, int x, int y) {
    if (!s)
        return 0;
    int target = shell_launcher_hit(s, b, x, y), before = s->selected;
    unsigned count = shell_launcher_count(s);
    for (unsigned i = 0; i < count; ++i) {
        const ShellApp *app = shell_launcher_app(s, i);
        if (app && app->target == target)
            s->selected = (int)i;
    }
    if (target == 13)
        s->selected = (int)count;
    if (target == 14)
        s->selected = (int)count + 1;
    return before != s->selected;
}
static uint32_t rgb(const BootInfo *s, unsigned r, unsigned g, unsigned b) {
    return color(s, (uint8_t)r, (uint8_t)g, (uint8_t)b);
}
ShellPalette shell_palette(const BootInfo *s) {
    int dark = settings_dark();
    return (ShellPalette){dark ? rgb(s, 14, 24, 40) : rgb(s, 240, 244, 250),
                          dark ? rgb(s, 46, 65, 87) : rgb(s, 204, 216, 231),
                          dark ? rgb(s, 25, 42, 62) : rgb(s, 255, 255, 255),
                          dark ? rgb(s, 35, 65, 82) : rgb(s, 218, 234, 243),
                          dark ? rgb(s, 229, 239, 249) : rgb(s, 31, 45, 63),
                          dark ? rgb(s, 153, 176, 197) : rgb(s, 99, 117, 139),
                          settings_current()->theme ? (dark ? rgb(s, 232, 195, 119) : rgb(s, 162, 115, 36))
                                                    : (dark ? rgb(s, 105, 218, 221) : rgb(s, 0, 117, 140))};
}
typedef struct {
    const BootInfo *s;
    GuiRect b;
    uint32_t tile, fg;
} Icon;
static int x(Icon *i, int n) { return i->b.x + n * i->b.width / 48; }
static int y(Icon *i, int n) { return i->b.y + n * i->b.height / 48; }
static void rect(Icon *i, int left, int top, int w, int h, int radius, uint32_t c) {
    gui_round_rect(i->s, (GuiRect){x(i, left), y(i, top), w * i->b.width / 48, h * i->b.height / 48},
                   radius * i->b.width / 48, c, 255);
}
static void stroke(Icon *i, int a, int b, int c, int d, int width, uint32_t fill) {
    int thickness = width * i->b.width / 48;
    if (thickness < 1)
        thickness = 1;
    gui_line(i->s, x(i, a), y(i, b), x(i, c), y(i, d), thickness, fill);
}
void shell_icon(const BootInfo *s, unsigned id, GuiRect box) {
    ShellPalette p = shell_palette(s);
    uint32_t tile, fg;
    switch (id) {
    case 0:
        tile = settings_dark() ? rgb(s, 22, 67, 75) : rgb(s, 208, 238, 238);
        fg = p.accent;
        break;
    case 1:
        tile = rgb(s, 24, 53, 71);
        fg = rgb(s, 131, 232, 218);
        break;
    case 2:
        tile = rgb(s, 52, 116, 174);
        fg = rgb(s, 224, 243, 255);
        break;
    case 3:
        tile = rgb(s, 54, 131, 148);
        fg = rgb(s, 231, 249, 250);
        break;
    case 4:
        tile = rgb(s, 70, 124, 180);
        fg = rgb(s, 235, 245, 255);
        break;
    case 5:
        tile = rgb(s, 114, 98, 173);
        fg = rgb(s, 243, 235, 255);
        break;
    case 6:
        tile = rgb(s, 171, 125, 56);
        fg = rgb(s, 255, 218, 145);
        break;
    case SHELL_ICON_WEB:
    case SHELL_ICON_CALENDAR:
    case SHELL_ICON_APPS:
    case SHELL_ICON_CREATE:
    case SHELL_ICON_TOOLS:
        tile = p.hover;
        fg = p.accent;
        break;
    default:
        tile = p.surface;
        fg = p.text;
        break;
    }
    Icon i = {s, box, tile, fg};
    rect(&i, 0, 0, 48, 48, 13, tile);
    rect(&i, 1, 1, 46, 17, 12, gui_blend(tile, rgb(s, 255, 255, 255), 24));
    // Keep one consistent 48-unit grid and stroke weight across every symbol.
    if (id == SHELL_ICON_APPS) {
        for (int row = 0; row < 2; ++row)
            for (int col = 0; col < 2; ++col)
                rect(&i, 11 + col * 14, 11 + row * 14, 12, 12, 3, fg);
    } else if (id == SHELL_ICON_CALENDAR) {
        rect(&i, 8, 12, 32, 28, 5, fg);
        rect(&i, 11, 22, 26, 15, 2, tile);
        stroke(&i, 16, 9, 16, 17, 3, fg);
        stroke(&i, 32, 9, 32, 17, 3, fg);
        for (int row = 0; row < 2; ++row)
            for (int col = 0; col < 3; ++col)
                rect(&i, 15 + col * 7, 25 + row * 6, 4, 3, 1, fg);
    } else if (id == SHELL_ICON_CREATE) {
        stroke(&i, 17, 32, 34, 13, 7, fg);
        rect(&i, 10, 30, 12, 9, 4, fg);
    } else if (id == SHELL_ICON_TOOLS) {
        stroke(&i, 13, 35, 34, 13, 5, fg);
        stroke(&i, 14, 13, 34, 35, 5, fg);
        rect(&i, 29, 9, 11, 9, 3, fg);
        rect(&i, 9, 9, 10, 10, 3, fg);
    } else if (id == SHELL_ICON_WEB) {
        rect(&i, 9, 9, 30, 30, 15, fg);
        rect(&i, 12, 12, 24, 24, 12, tile);
        rect(&i, 11, 22, 26, 3, 1, fg);
        rect(&i, 22, 11, 3, 26, 1, fg);
    } else if (id == 0) {
        stroke(&i, 13, 12, 24, 24, 3, fg);
        stroke(&i, 35, 12, 24, 24, 3, fg);
        stroke(&i, 24, 24, 24, 37, 3, fg);
    } else if (id == 1) {
        stroke(&i, 11, 15, 19, 23, 3, fg);
        stroke(&i, 19, 23, 11, 31, 3, fg);
        stroke(&i, 25, 32, 37, 32, 3, fg);
    } else if (id == 2) {
        int spokes[8][4] = {{24, 8, 24, 14},  {24, 34, 24, 40}, {8, 24, 14, 24},  {34, 24, 40, 24},
                            {12, 12, 17, 17}, {31, 31, 36, 36}, {12, 36, 17, 31}, {31, 17, 36, 12}};
        for (unsigned a = 0; a < 8; ++a)
            stroke(&i, spokes[a][0], spokes[a][1], spokes[a][2], spokes[a][3], 4, fg);
        rect(&i, 13, 13, 22, 22, 11, fg);
        rect(&i, 20, 20, 8, 8, 4, tile);
    } else if (id == 3) {
        rect(&i, 12, 8, 25, 33, 4, fg);
        for (int row = 0; row < 3; ++row)
            stroke(&i, 17, 16 + row * 6, 30, 16 + row * 6, 2, tile);
        stroke(&i, 29, 36, 39, 26, 4, rgb(s, 218, 183, 106));
        stroke(&i, 28, 38, 31, 36, 2, tile);
    } else if (id == 4) {
        rect(&i, 11, 11, 26, 26, 13, fg);
        rect(&i, 23, 17, 3, 3, 1, tile);
        stroke(&i, 24, 24, 24, 31, 3, tile);
    } else if (id == 5) {
        rect(&i, 12, 7, 25, 35, 5, fg);
        rect(&i, 16, 11, 17, 8, 2, tile);
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                rect(&i, 16 + col * 6, 23 + row * 5, 4, 3, 1, tile);
    } else if (id == 6) {
        rect(&i, 8, 11, 15, 9, 3, fg);
        rect(&i, 7, 17, 34, 24, 5, fg);
        rect(&i, 9, 21, 30, 17, 4, rgb(s, 255, 233, 180));
    } else if (id >= SHELL_ICON_UP) {
        if (id == SHELL_ICON_UP) {
            stroke(&i, 24, 35, 24, 13, 3, fg);
            stroke(&i, 14, 23, 24, 13, 3, fg);
            stroke(&i, 24, 13, 34, 23, 3, fg);
        } else if (id == SHELL_ICON_NEW_FOLDER) {
            rect(&i, 7, 13, 15, 7, 3, fg);
            rect(&i, 7, 19, 32, 21, 4, fg);
            stroke(&i, 23, 24, 23, 34, 3, tile);
            stroke(&i, 18, 29, 28, 29, 3, tile);
        } else if (id == SHELL_ICON_NEW_NOTE || id == SHELL_ICON_DOCUMENT) {
            rect(&i, 12, 8, 25, 33, 4, fg);
            if (id == SHELL_ICON_NEW_NOTE) {
                stroke(&i, 24, 19, 24, 31, 3, tile);
                stroke(&i, 18, 25, 30, 25, 3, tile);
            } else
                for (int n = 0; n < 3; ++n)
                    stroke(&i, 18, 18 + n * 6, 30, 18 + n * 6, 2, tile);
        } else if (id == SHELL_ICON_TRASH) {
            rect(&i, 15, 17, 21, 22, 3, fg);
            stroke(&i, 12, 13, 38, 13, 3, fg);
            stroke(&i, 20, 9, 30, 9, 3, fg);
            stroke(&i, 21, 22, 21, 33, 2, tile);
            stroke(&i, 29, 22, 29, 33, 2, tile);
        } else if (id == SHELL_ICON_REFRESH) {
            rect(&i, 11, 11, 27, 27, 13, fg);
            rect(&i, 15, 15, 19, 19, 9, tile);
            rect(&i, 27, 8, 14, 15, 0, tile);
            stroke(&i, 35, 10, 35, 22, 3, fg);
            stroke(&i, 35, 22, 24, 22, 3, fg);
        } else {
            int a = id == SHELL_ICON_PREVIOUS ? 29 : 19, b = id == SHELL_ICON_PREVIOUS ? 18 : 30;
            stroke(&i, a, 12, b, 24, 3, fg);
            stroke(&i, b, 24, a, 36, 3, fg);
        }
    } else {
        rect(&i, 12, 12, 25, 25, 12, fg);
        rect(&i, 15, 15, 19, 19, 9, tile);
        if (id == 7) {
            rect(&i, 20, 8, 10, 13, 0, tile);
            stroke(&i, 25, 8, 25, 23, 3, fg);
        } else {
            rect(&i, 29, 10, 12, 12, 0, tile);
            stroke(&i, 35, 10, 35, 22, 3, fg);
            stroke(&i, 35, 22, 24, 22, 3, fg);
        }
    }
}
static void text(const BootInfo *s, int x, int y, const char *label, GuiFont font, uint32_t c) {
    gui_text(s, x, y, label, font, c);
}
static void clipped(const BootInfo *s, int x, int y, int width, const char *label, GuiFont font,
                    uint32_t c) {
    char value[96];
    unsigned n = 0;
    for (; label[n] && n + 1 < sizeof(value); ++n) {
        value[n] = label[n];
        value[n + 1] = 0;
        if (gui_text_width(value, font) > width) {
            value[n] = 0;
            break;
        }
    }
    value[n] = 0;
    text(s, x, y, value, font, c);
}
void shell_tooltip(const BootInfo *s, GuiRect anchor, const char *name) {
    ShellPalette p = shell_palette(s);
    int width = gui_text_width(name, GUI_SMALL) + 26;
    int left = anchor.x + (anchor.width - width) / 2;
    if (left < 8)
        left = 8;
    if (left + width > (int)s->width - 8)
        left = (int)s->width - 8 - width;
    GuiRect b = {left, anchor.y - 44, width, 32};
    gui_shadow(s, b, 8);
    gui_round_rect(s, b, 9, p.border, 255);
    gui_round_rect(s, (GuiRect){b.x + 1, b.y + 1, b.width - 2, b.height - 2}, 8, p.surface, 255);
    text(s, b.x + 13, b.y + 9, name, GUI_SMALL, p.text);
}
static int corner_inset(int depth, int radius) {
    int dy = radius - depth - 1;
    int x = radius;
    while (x > 0 && (radius - x + 1) * (radius - x + 1) + dy * dy <= radius * radius)
        --x;
    return x;
}

static void launcher_panel(const BootInfo *s, GuiRect r, ShellPalette p) {
    enum { CUT = 26, RADIUS = 15 };
    for (int y = 0; y < r.height; ++y) {
        int bottom = r.height - y - 1;
        int left = y < RADIUS ? corner_inset(y, RADIUS) :
                   bottom < RADIUS ? corner_inset(bottom, RADIUS) : 0;
        int right = y < CUT ? CUT - y :
                    bottom < RADIUS ? corner_inset(bottom, RADIUS) : 0;
        gui_round_rect(s, (GuiRect){r.x + left, r.y + y, r.width - left - right, 1}, 0, p.border, 255);
        if (y && bottom)
            gui_round_rect(s, (GuiRect){r.x + left + 1, r.y + y, r.width - left - right - 2, 1},
                           0, p.background, 255);
    }
}

void shell_launcher_draw(const BootInfo *s, const ShellLauncher *state, GuiRect b) {
    ShellPalette p = shell_palette(s);
    int rail = rail_width(b), edge = b.x + rail;
    GuiRect panel = {edge - 12, b.y + 6, b.width - rail + 12, b.height - 6};
    launcher_panel(s, panel, p);
    GuiRect left = {b.x, b.y, rail, b.height};
    launcher_panel(s, left, p);

    shell_icon(s, 0, (GuiRect){b.x + 15, b.y + 13, 30, 30});
    text(s, b.x + 54, b.y + 14, "YAAI OS", GUI_BODY, p.text);
    gui_line(s, b.x + 14, b.y + 53, edge - 15, b.y + 53, 1, p.border);
    for (unsigned i = 0; i < SHELL_CATEGORY_COUNT; ++i) {
        GuiRect r = category_rect(b, i);
        if (i == state->category && !state->query[0]) {
            gui_round_rect(s, r, 8, p.hover, 255);
            gui_round_rect(s, (GuiRect){r.x + 1, r.y + 7, 3, r.height - 14}, 1, p.accent, 255);
        }
        shell_icon(s, categories[i].icon, (GuiRect){r.x + 7, r.y + (r.height - 26) / 2, 26, 26});
        text(s, r.x + 41, r.y + (r.height - 16) / 2, categories[i].name, GUI_SMALL, p.text);
        int x = r.x + r.width - 13, y = r.y + r.height / 2;
        gui_line(s, x - 3, y - 4, x + 1, y, 1, p.muted);
        gui_line(s, x + 1, y, x - 3, y + 4, 1, p.muted);
    }

    GuiRect search = search_rect(b);
    gui_round_rect(s, search, 8, p.surface, 255);
    if (state->select_all && state->query[0]) {
        int width = minimum(gui_text_width(state->query, GUI_SMALL) + 6, search.width - 52);
        gui_round_rect(s, (GuiRect){search.x + 28, search.y + 7, width, 20}, 4, p.hover, 255);
    }
    gui_round_rect(s, (GuiRect){search.x + 11, search.y + 10, 11, 11}, 5, p.muted, 255);
    gui_round_rect(s, (GuiRect){search.x + 13, search.y + 12, 7, 7}, 3, p.surface, 255);
    gui_line(s, search.x + 20, search.y + 19, search.x + 24, search.y + 23, 1, p.muted);
    clipped(s, search.x + 32, search.y + 9, search.width - 58,
            state->query[0] ? state->query : "Search apps", GUI_SMALL, state->query[0] ? p.text : p.muted);
    if (state->query[0]) text(s, search.x + search.width - 19, search.y + 9, "x", GUI_SMALL, p.muted);

    text(s, edge + 16, b.y + 55,
         state->query[0] ? "Search results" : categories[state->category].name, GUI_HEADING, p.text);
    unsigned count = shell_launcher_count(state);
    if (!count) text(s, edge + 17, b.y + 100, "No matching apps", GUI_BODY, p.muted);
    for (unsigned i = 0; i < count; ++i) {
        const ShellApp *app = shell_launcher_app(state, i);
        GuiRect r = shell_launcher_tile(b, i, count);
        int selected = state->selected == (int)i;
        gui_round_rect(s, r, 9, selected ? p.accent : p.border, 255);
        gui_round_rect(s, (GuiRect){r.x + 1, r.y + 1, r.width - 2, r.height - 2},
                       8, selected ? p.hover : p.surface, 255);
        int size = minimum(36, r.height - 5);
        shell_icon(s, app->id == APP_WEB ? SHELL_ICON_WEB : app->id,
                   (GuiRect){r.x + 8, r.y + (r.height - size) / 2, size, size});
        text(s, r.x + 18 + size, r.y + (r.height - 21) / 2, app->name, GUI_BODY, p.text);
        int hint = gui_text_width(app->hint, GUI_SMALL);
        text(s, r.x + r.width - 13 - hint, r.y + (r.height - 16) / 2, app->hint, GUI_SMALL, p.muted);
    }

    GuiRect first = power_rect(b, 0);
    gui_line(s, b.x + 14, first.y - 6, edge - 15, first.y - 6, 1, p.border);
    const char *names[] = {"Restart", "Shut down"};
    for (unsigned i = 0; i < 2; ++i) {
        GuiRect r = power_rect(b, (int)i);
        if (state->selected == (int)(count + i)) gui_round_rect(s, r, 8, p.hover, 255);
        shell_icon(s, i ? 7 : 8, (GuiRect){r.x + 7, r.y + 4, 25, 25});
        text(s, r.x + 41, r.y + 8, names[i], GUI_SMALL, p.text);
    }
}
