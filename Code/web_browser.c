#include "apps.h"
#include "edit_keys.h"
#include "screen.h"
#include "shell_ui.h"
#include "web_network.h"
#include "web_image.h"

enum { URL_SIZE = 384, LINE_SIZE = 70, LINE_LIMIT = 260, HISTORY = 12, IMAGE_COUNT = 12 };
typedef struct { char text[LINE_SIZE], link[URL_SIZE]; int heading; unsigned image; } Line;
static Line lines[LINE_LIMIT];
typedef struct { char url[URL_SIZE]; WebImage bitmap; unsigned redirects; } PageImage;
static PageImage images[IMAGE_COUNT];
static unsigned image_count, image_next;
static int image_loading;
static char url[URL_SIZE] = "http://10.0.2.2:8080/", edit[URL_SIZE] = "http://10.0.2.2:8080/";
static char history[HISTORY][URL_SIZE];
static unsigned current, history_count, length, caret, top, visible, line_count, redirects, last_top;
static int focus = 1, selected = 1, loading;
static const char *status = "Enter a web address";

static int prefix(const char *s, const char *end, const char *word) {
    while (*word && s < end && (*s == *word || (*s >= 'A' && *s <= 'Z' && *s + 32 == *word))) {
        ++s; ++word;
    }
    return !*word;
}

static unsigned copy(char *dst, const char *src, unsigned max) {
    unsigned n = 0;
    while (n + 1 < max && src[n]) { dst[n] = src[n]; ++n; }
    dst[n] = 0;
    return n;
}

static void focus_address(void) {
    caret = length;
    focus = selected = 1;
}

static int digit(char c) { return c >= '0' && c <= '9'; }

static uint32_t parse_ipv4(const char *p, const char *end) {
    uint32_t address = 0;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned part = 0, count = 0;
        while (p < end && digit(*p) && count < 3) {
            part = part * 10 + (unsigned)(*p++ - '0');
            ++count;
        }
        if (!count || part > 255 || (i < 3 && (p == end || *p++ != '.'))) return 0;
        address = (address << 8) | part;
    }
    return p == end ? address : 0;
}

typedef struct {
    char host[254];
    const char *authority, *path, *end;
    uint32_t ip;
    uint16_t port;
    int secure;
} WebAddress;

static const char *parse_address(const char *target, WebAddress *address) {
    const char *p = target;
    unsigned n = 0;
    while (p[n]) ++n;
    address->secure = prefix(p,p + n,"https://");
    if (!address->secure && !prefix(p,p + n,"http://")) return "Use an HTTP or HTTPS address";
    p += address->secure ? 8 : 7;
    address->authority = p;
    int numeric = 1;
    while (*p && *p != ':' && *p != '/' && *p != '?' && *p != '#') {
        if (!digit(*p) && *p != '.') numeric = 0;
        if (!digit(*p) && *p != '.' && *p != '-' &&
            !(*p >= 'a' && *p <= 'z') && !(*p >= 'A' && *p <= 'Z')) return "Invalid web host name";
        ++p;
    }
    unsigned host_size = (unsigned)(p - address->authority);
    if (!host_size || host_size >= sizeof(address->host)) return "Invalid web host name";
    if (address->secure && numeric) return "Enter a site name for HTTPS";
    address->ip = numeric ? parse_ipv4(address->authority,p) : 0;
    for (unsigned i = 0; i < host_size; ++i) address->host[i] = address->authority[i];
    if (address->host[host_size - 1] == '.') --host_size;
    address->host[host_size] = 0;
    unsigned port = address->secure ? 443 : 80;
    if (*p == ':') {
        ++p; port = 0;
        while (digit(*p) && port <= 65535) port = port * 10 + (unsigned)(*p++ - '0');
    }
    if ((numeric && (!address->ip || (address->ip >> 24) >= 224)) || !port || port > 65535 ||
        (*p && *p != '/' && *p != '?' && *p != '#')) return "Invalid web address or port";
    address->port = (uint16_t)port;
    address->path = p;
    for (; *p && *p != '#'; ++p) {
        if ((unsigned char)*p < 33 || (unsigned char)*p > 126 || *p == '\\')
            return "The address contains an unsupported character";
    }
    address->end = p;
    return 0;
}

static int request_address(const WebAddress *address, int image) {
    char request[768];
    unsigned used = copy(request,"GET ",sizeof(request));
    if (*address->path != '/') request[used++] = '/';
    for (const char *p = address->path; p < address->end; ++p) request[used++] = *p;
    request[used] = 0;
    used += copy(request + used,address->secure ? " HTTP/1.1\r\nHost: " : " HTTP/1.0\r\nHost: ",
                 sizeof(request) - used);
    for (const char *p = address->authority; p < address->path; ++p) request[used++] = *p;
    if (image) used += copy(request + used,"\r\nAccept: image/png,image/jpeg,image/gif",sizeof(request) - used);
    copy(request + used,"\r\nUser-Agent: YAAI-Browser/0.1\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",sizeof(request) - used);
    unsigned limit = image ? WEB_IMAGE_LIMIT : WEB_PAGE_LIMIT;
    return address->secure ? platform_web_get_secure(address->host,address->port,request,limit)
        : platform_web_get(address->ip,address->ip ? 0 : address->host,address->port,request,limit);
}

static int navigate(const char *target, int remember) {
    platform_web_cancel();
    loading = 0;
    redirects = 0;
    line_count = top = last_top = 0;
    image_count = image_next = image_loading = 0;
    WebAddress address;
    const char *error = parse_address(target,&address);
    if (error) { status = error; return 0; }
    copy(url,target,sizeof(url));
    caret = length = copy(edit,url,sizeof(edit));
    if (remember) {
        history_count = history_count ? current + 1 : 0;
        if (history_count == HISTORY) {
            for (unsigned i = 1; i < HISTORY; ++i) copy(history[i - 1],history[i],URL_SIZE);
            --history_count;
        }
        current = history_count++;
        copy(history[current],url,URL_SIZE);
    }
    focus = selected = 0;
    loading = request_address(&address,0);
    status = loading ? "Loading..." : "Network unavailable. Check Ethernet and DHCP.";
    return 1;
}

static void submit_address(void) {
    const char *start = edit;
    const char *end = edit + length;
    while (start < end && *start == ' ') ++start;
    while (end > start && end[-1] == ' ') --end;
    if (start == end) { status = "Enter a web address"; return; }

    const char *scheme = "";
    if (!prefix(start,end,"http://") && !prefix(start,end,"https://")) {
        const char *p = start;
        while (p < end && *p != '/' && *p != '?' && *p != '#') {
            if (*p == ':' && prefix(p,end,"://")) {
                status = "Use an HTTP or HTTPS address";
                return;
            }
            ++p;
        }
        if (p == start) { status = "Enter a site name"; return; }
        scheme = "https://";
    }

    char target[URL_SIZE];
    unsigned used = copy(target,scheme,sizeof(target));
    unsigned size = (unsigned)(end - start);
    if (used + size >= sizeof(target)) { status = "The web address is too long"; return; }
    for (unsigned i = 0; i < size; ++i) target[used + i] = start[i];
    target[used + size] = 0;
    navigate(target,1);
}

static void line(unsigned *column, const char *link, int heading) {
    if (!*column || line_count == LINE_LIMIT) return;
    lines[line_count].text[*column] = 0;
    copy(lines[line_count].link,link,URL_SIZE);
    lines[line_count].heading = heading;
    lines[line_count].image = 0;
    ++line_count;
    *column = 0;
}

static int heading_tag(const char *tag, const char *end) {
    return end - tag >= 2 && prefix(tag,end,"h") && tag[1] >= '1' && tag[1] <= '6' &&
           (end - tag == 2 || tag[2] == ' ' || tag[2] == '\t');
}

static char html_entity(const char **p, const char *end) {
    static const struct { const char *name; unsigned length; char character; } entities[] = {
        {"amp;",4,'&'}, {"lt;",3,'<'}, {"gt;",3,'>'},
        {"quot;",5,'"'}, {"apos;",5,39}, {"nbsp;",5,' '}
    };
    for (unsigned i = 0; i < sizeof(entities) / sizeof(entities[0]); ++i) {
        if (prefix(*p,end,entities[i].name)) {
            *p += entities[i].length;
            return entities[i].character;
        }
    }
    return '&';
}

static int html_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

static void image_attribute(const char *p, const char *end, const char *name, char *out, unsigned capacity) {
    out[0] = 0;
    while (p < end) {
        while (p < end && html_space(*p)) ++p;
        const char *key = p;
        while (p < end && !html_space(*p) && *p != '=') ++p;
        const char *last = p;
        while (p < end && html_space(*p)) ++p;
        if (p == end) break;
        if (*p != '=') continue;
        ++p;
        while (p < end && html_space(*p)) ++p;
        if (p == end) break;
        char quote = *p == 39 || *p == '"' ? *p++ : 0;
        const char *value = p;
        while (p < end && (quote ? *p != quote : !html_space(*p))) ++p;
        const char *value_end = p;
        if (quote && p < end) ++p;
        unsigned name_size = 0;
        while (name[name_size]) ++name_size;
        if ((unsigned)(last - key) != name_size || !prefix(key,last,name)) continue;
        unsigned used = 0;
        while (value < value_end && used + 1 < capacity) {
            char c = *value++;
            out[used++] = c == '&' ? html_entity(&value,value_end) : c;
        }
        out[value == value_end ? used : 0] = 0;
        return;
    }
}

static int resolve_reference(char *target, const char *source, const char *end, const char *document) {
    WebAddress parent;
    if (source == end || *source == '#' || parse_address(document,&parent)) return 0;
    unsigned used = 0;
    if (!prefix(source,end,"https://") && !prefix(source,end,"http://")) {
        if (end - source >= 2 && source[0] == '/' && source[1] == '/') {
            used = copy(target,parent.secure ? "https:" : "http:",URL_SIZE);
        } else {
            for (const char *p = source; p < end && *p != '/' && *p != '?' && *p != '#'; ++p)
                if (*p == ':') return 0;
            const char *base_end = parent.path;
            if (*source == '?') {
                while (base_end < parent.end && *base_end != '?') ++base_end;
            } else if (*source != '/') {
                for (const char *p = parent.path; p < parent.end && *p != '?'; ++p)
                    if (*p == '/') base_end = p + 1;
            }
            while (document < base_end) target[used++] = *document++;
            if (*source != '/' && base_end == parent.path) target[used++] = '/';
        }
    }
    if ((unsigned)(end - source) >= URL_SIZE - used) return 0;
    while (source < end && *source != '#') target[used++] = *source++;
    target[used] = 0;
    WebAddress resolved;
    return !parse_address(target,&resolved) && (!parent.secure || resolved.secure);
}

static void add_image(const char *tag, const char *end, const char *link) {
    if (line_count == LINE_LIMIT) return;
    Line *row = &lines[line_count++];
    image_attribute(tag,end,"alt",row->text,sizeof(row->text));
    if (!row->text[0]) copy(row->text,"Image",sizeof(row->text));
    copy(row->link,link,sizeof(row->link));
    row->heading = row->image = 0;
    char source[URL_SIZE], target[URL_SIZE];
    image_attribute(tag,end,"src",source,sizeof(source));
    unsigned size = 0;
    while (source[size]) ++size;
    if (!resolve_reference(target,source,source + size,url)) return;
    for (unsigned i = 0; i < image_count; ++i) {
        const char *a = images[i].url, *b = target;
        while (*a && *a == *b) { ++a; ++b; }
        if (*a == *b) { row->image = i + 1; return; }
    }
    if (image_count == IMAGE_COUNT) return;
    PageImage *image = &images[image_count];
    copy(image->url,target,sizeof(image->url));
    image->bitmap.width = image->bitmap.height = image->redirects = 0;
    row->image = ++image_count;
}

static void render(const char *p, const char *end, int html) {
    unsigned column = 0;
    char link[URL_SIZE] = {0};
    int heading = 0;
    while (p < end && line_count < LINE_LIMIT) {
        char c = *p++;
        if (html && c == '<') {
            const char *tag = p;
            char quote = 0;
            while (p < end) {
                if (quote) { if (*p == quote) quote = 0; }
                else if (*p == 39 || *p == '"') quote = *p;
                else if (*p == '>') break;
                ++p;
            }
            if (p == end) break;
            if (prefix(tag,p,"script") || prefix(tag,p,"style") || (p - tag == 4 && prefix(tag,p,"head"))) {
                const char *close = *tag == 's' || *tag == 'S' ? (prefix(tag,p,"script") ? "</script" : "</style") : "</head";
                ++p;
                while (p < end && !prefix(p,end,close)) ++p;
                while (p < end && *p != '>') ++p;
            } else if (prefix(tag,p,"img") && (p - tag == 3 || html_space(tag[3]))) {
                line(&column,link,heading);
                add_image(tag + 3,p,link);
            } else if (heading_tag(tag,p) || (*tag == '/' && heading_tag(tag + 1,p))) {
                line(&column,link,heading);
                heading = *tag != '/';
            } else if ((p - tag == 2 && prefix(tag,p,"/a"))) {
                line(&column,link,heading); link[0] = 0;
            } else if (prefix(tag,p,"a ") || prefix(tag,p,"a\t")) {
                line(&column,link,heading); link[0] = 0;
                for (const char *a = tag + 2; a < p; ++a) {
                    if (a[-1] != ' ' && a[-1] != '\t') continue;
                    if (!prefix(a,p,"href=")) continue;
                    a += 5;
                    if (a == p || (*a != '"' && *a != '\'')) break;
                    char quote = *a++;
                    unsigned count = 0;
                    while (a < p && *a != quote && count + 1 < sizeof(link)) link[count++] = *a++;
                    link[a < p && *a == quote ? count : 0] = 0;
                    break;
                }
            } else if (prefix(tag,p,"p") || prefix(tag,p,"/p") || prefix(tag,p,"br") ||
                       prefix(tag,p,"li") ||
                       prefix(tag,p,"div")) line(&column,link,heading);
            if (p < end) ++p;
            continue;
        }
        if (html && c == '&') c = html_entity(&p,end);
        if (!html && c == '\n') { line(&column,link,heading); continue; }
        if (c == '\r' || c == '\t' || c == '\n') c = ' ';
        if ((unsigned char)c < 32 || (unsigned char)c > 126) c = '?';
        if (html && c == ' ' && (!column || lines[line_count].text[column - 1] == ' ')) continue;
        lines[line_count].text[column++] = c;
        if (column == LINE_SIZE - 1) line(&column,link,heading);
    }
    line(&column,link,heading);
}

static int redirect_target(char *target, const char *header, const char *end, const char *document) {
    for (const char *line = header + 1; line < end; ++line) {
        if (line[-1] != '\n' || !prefix(line,end,"location:")) continue;
        const char *location = line + 9;
        while (location < end && (*location == ' ' || *location == '\t')) ++location;
        const char *last = location;
        while (last < end && *last != '\r' && *last != '\n') ++last;
        while (last > location && (last[-1] == ' ' || last[-1] == '\t')) --last;
        return resolve_reference(target,location,last,document);
    }
    return 0;
}

static int redirect_code(unsigned code) {
    return code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
}

static unsigned response_code(const char *header, const char *end) {
    if (end - header < 16 || !prefix(header,end,"http/1.") || !digit(header[7]) || header[8] != ' ' ||
        !digit(header[9]) || !digit(header[10]) || !digit(header[11])) return 0;
    return (unsigned)(header[9] - '0') * 100 + (unsigned)(header[10] - '0') * 10 + (unsigned)(header[11] - '0');
}

static const char *headers_end(const char *p, const char *end) {
    while (end - p >= 4 && !(p[0] == '\r' && p[1] == '\n' && p[2] == '\r' && p[3] == '\n')) ++p;
    return end - p >= 4 ? p : 0;
}

static void follow_redirect(const char *header, const char *end) {
    if (redirects >= 5) { status = "Too many redirects"; return; }
    char target[URL_SIZE];
    if (!redirect_target(target,header,end,url)) {
        status = "The site returned an unsupported redirect";
        return;
    }
    unsigned count = redirects + 1;
    if (navigate(target,0)) {
        redirects = count;
        if (history_count) copy(history[current],url,URL_SIZE);
    }
}

static void next_image(void) {
    while (image_next < image_count) {
        WebAddress address;
        platform_web_cancel();
        if (!parse_address(images[image_next].url,&address) && request_address(&address,1)) {
            image_loading = 1;
            return;
        }
        ++image_next;
    }
    image_loading = 0;
}

static int poll_image(void) {
    if (!image_loading) return 0;
    WebResponse response = platform_web_response();
    if (response.state == WEB_LOADING) return 0;
    if (response.state == WEB_READY) {
        const char *header = response.bytes, *end = header + response.size;
        unsigned code = response_code(header,end);
        const char *body = code ? headers_end(header,end) : 0;
        PageImage *image = &images[image_next];
        if (body && redirect_code(code) && image->redirects < 5) {
            char target[URL_SIZE];
            if (redirect_target(target,header,body,image->url)) {
                copy(image->url,target,sizeof(image->url));
                ++image->redirects;
                next_image();
                return 1;
            }
        }
        if (body && code == 200) {
            int supported = 0, encoded = 0;
            for (const char *line = header + 1; line < body; ++line) {
                if (line[-1] != '\n') continue;
                if ((!response.dechunked && prefix(line,body,"transfer-encoding:")) ||
                    prefix(line,body,"content-encoding:")) encoded = 1;
                if (prefix(line,body,"content-type:")) {
                    const char *type = line + 13;
                    while (type < body && (*type == ' ' || *type == '\t')) ++type;
                    supported = prefix(type,body,"image/") || prefix(type,body,"application/octet-stream");
                }
            }
            if (!encoded && supported && web_decode_image(&image->bitmap,body + 4,(unsigned)(end - body - 4)))
                serial_write("BROWSER: image decoded\r\n");
        }
    }
    ++image_next;
    next_image();
    return 1;
}

int web_browser_tick(void) {
    if (!loading) return poll_image();
    WebResponse response = platform_web_response();
    if (response.state == WEB_LOADING) return 0;
    loading = 0;
    status = response.state == WEB_LIMIT ? "Response exceeded the 32 KiB limit" : "Connection failed or timed out";
    if (response.state != WEB_READY) {
        if (response.state == WEB_DNS_FAILED)
            status = "Could not resolve the site name. Check the address and network DNS.";
        if (response.state == WEB_CERT_FAILED) status = "The site's certificate could not be verified";
        if (response.state == WEB_TLS_FAILED) status = "The secure connection could not be completed";
        if (response.state == WEB_TLS_UNAVAILABLE) status = "HTTPS needs a valid clock and CPU randomness";
        return 1;
    }
    const char *header = response.bytes, *end = header + response.size;
    status = "Invalid HTTP response";
    unsigned code = response_code(header,end);
    const char *p = code ? headers_end(header,end) : 0;
    if (!p) return 1;
    if (redirect_code(code)) {
        follow_redirect(header,p);
        return 1;
    }
    if (code < 200 || code >= 300) {
        status = "The server returned an HTTP error";
        return 1;
    }
    int html = 0, text = 0;
    for (const char *a = header; a < p; ++a) {
        if (a != header && a[-1] != '\n') continue;
        if ((!response.dechunked && prefix(a,p,"transfer-encoding:")) || prefix(a,p,"content-encoding:")) {
            status = "Encoded HTTP responses are unsupported in this preview";
            return 1;
        }
        if (!prefix(a,p,"content-type:")) continue;
        a += 13;
        while (a < p && (*a == ' ' || *a == '\t')) ++a;
        html = prefix(a,p,"text/html");
        text = prefix(a,p,"text/plain");
    }
    if (!html && !text) { status = "The browser supports text/html and text/plain pages"; return 1; }
    render(p + 4,end,html);
    status = line_count == LINE_LIMIT ? "Page display limit reached"
           : prefix(url,url + sizeof(url),"https://") ? "Secure page loaded" : "Page loaded";
    serial_write("BROWSER: page loaded\r\n");
    next_image();
    return 1;
}

int web_browser_scroll(GuiRect w, int x, int y, int wheel) {
    if (y < w.y + 133 || y >= w.y + w.height - 12 || x < w.x || x >= w.x + w.width) return 0;
    int next = (int)top + wheel * 3;
    int last = (int)last_top;
    top = (unsigned)(next < 0 ? 0 : next > last ? last : next);
    return 1;
}

enum { BROWSER_BACK, BROWSER_FORWARD, BROWSER_RELOAD, BROWSER_ADDRESS, BROWSER_GO, BROWSER_STOP };

static GuiRect toolbar_rect(GuiRect w, unsigned item) {
    int y = w.y + 64;
    if (item < BROWSER_ADDRESS) return (GuiRect){w.x + 16 + (int)item * 43,y,38,36};
    if (item == BROWSER_ADDRESS) return (GuiRect){w.x + 151,y,w.width - 219,36};
    return (GuiRect){w.x + w.width - 60,y,44,36};
}

static int contains(GuiRect r, int x, int y) {
    return x >= r.x && y >= r.y && x - r.x < r.width && y - r.y < r.height;
}

static int can_navigate(unsigned item) {
    if (item == BROWSER_BACK) return current > 0;
    if (item == BROWSER_FORWARD) return current + 1 < history_count;
    return 1;
}

static void toolbar_icon(const BootInfo *s, GuiRect r, unsigned item, uint32_t ink) {
    int x = r.x + r.width / 2, y = r.y + r.height / 2;
    if (item == BROWSER_RELOAD) {
        static const int arc[][2] = {{7,0},{5,5},{0,7},{-5,5},{-7,0},{-5,-5},{0,-7},{5,-5},{7,-2}};
        for (unsigned i = 1; i < sizeof(arc) / sizeof(arc[0]); ++i)
            gui_line(s,x + arc[i - 1][0],y + arc[i - 1][1],x + arc[i][0],y + arc[i][1],2,ink);
        gui_line(s,x + 7,y - 2,x + 7,y - 8,2,ink);
        gui_line(s,x + 7,y - 2,x + 1,y - 2,2,ink);
    } else if (item == BROWSER_STOP) {
        gui_line(s,x - 5,y - 5,x + 5,y + 5,2,ink);
        gui_line(s,x + 5,y - 5,x - 5,y + 5,2,ink);
    } else {
        int direction = item == BROWSER_BACK ? -1 : 1;
        gui_line(s,x - 7,y,x + 7,y,2,ink);
        gui_line(s,x + 7 * direction,y,x + direction,y - 6,2,ink);
        gui_line(s,x + 7 * direction,y,x + direction,y + 6,2,ink);
    }
}

static void draw_address(const BootInfo *s, GuiRect r, ShellPalette p) {
    gui_round_rect(s,r,9,focus ? p.accent : p.border,255);
    gui_round_rect(s,(GuiRect){r.x + 1,r.y + 1,r.width - 2,r.height - 2},8,p.surface,255);
    if (r.width < 32) return;
    char text[URL_SIZE];
    unsigned start = 0, end = length;
    int limit = r.width - 23;
    if (focus && !selected) {
        copy(text,edit,sizeof(text));
        text[caret] = 0;
        while (start < caret && gui_text_width(text + start,GUI_SMALL) > limit) ++start;
    }
    copy(text,edit + start,sizeof(text));
    while (end > start && gui_text_width(text,GUI_SMALL) > limit) text[--end - start] = 0;
    int text_x = r.x + 11, text_y = r.y + 10;
    if (focus && selected && end > start) {
        int width = gui_text_width(text,GUI_SMALL);
        gui_round_rect(s,(GuiRect){text_x - 2,r.y + 7,width + 4,22},4,p.hover,255);
    }
    if (length || !focus)
        gui_text(s,text_x,text_y,length ? text : "Enter a web address",GUI_SMALL,length ? p.text : p.muted);
    if (focus && !selected && caret <= end && caret >= start) {
        text[caret - start] = 0;
        int x = text_x + gui_text_width(text,GUI_SMALL);
        gui_line(s,x,r.y + 9,x,r.y + 26,1,p.accent);
    }
}

static GuiRect scroll_track(GuiRect w) {
    return (GuiRect){w.x + w.width - 23,w.y + 139,10,w.height - 156};
}

static unsigned row_height(unsigned row) {
    unsigned image = lines[row].image;
    if (image && images[image - 1].bitmap.height) return images[image - 1].bitmap.height + 12;
    return 22;
}

static void draw_bitmap(const BootInfo *s, const WebImage *bitmap, int x, int y, uint32_t background, int max_width) {
    if (max_width < (int)bitmap->width) max_width = max_width < 0 ? 0 : max_width;
    else max_width = (int)bitmap->width;
    for (unsigned row = 0; row < bitmap->height; ++row) {
        for (int col = 0; col < max_width; ++col) {
            const uint8_t *rgba = bitmap->rgba + (row * bitmap->width + (unsigned)col) * 4;
            if (rgba[3]) pixel(s,x + col,y + (int)row,gui_blend(background,color(s,rgba[0],rgba[1],rgba[2]),rgba[3]));
        }
    }
}

static void draw(const BootInfo *s, GuiRect w) {
    ShellPalette p = shell_palette(s);
    gui_round_rect(s,(GuiRect){w.x + 2,w.y + 53,w.width - 4,w.height - 55},10,p.background,255);
    for (unsigned i = BROWSER_BACK; i <= BROWSER_RELOAD; ++i) {
        GuiRect r = toolbar_rect(w,i);
        int enabled = can_navigate(i);
        gui_round_rect(s,r,9,enabled ? p.surface : p.background,255);
        toolbar_icon(s,r,i,enabled ? p.text : p.muted);
    }
    draw_address(s,toolbar_rect(w,BROWSER_ADDRESS),p);
    GuiRect go = toolbar_rect(w,BROWSER_GO);
    gui_round_rect(s,go,9,p.hover,255);
    toolbar_icon(s,go,loading ? BROWSER_STOP : BROWSER_GO,p.accent);

    char message[128];
    unsigned message_size = copy(message,status,sizeof(message));
    while (message_size && gui_text_width(message,GUI_SMALL) > w.width - 32) message[--message_size] = 0;
    gui_text(s,w.x + 16,w.y + 110,message,GUI_SMALL,p.muted);

    gui_round_rect(s,(GuiRect){w.x + 12,w.y + 133,w.width - 24,w.height - 145},9,p.surface,255);
    unsigned height = w.height > 156 ? (unsigned)(w.height - 156) : 0;
    unsigned occupied = 0;
    last_top = line_count;
    while (last_top && row_height(last_top - 1) <= height - occupied)
        occupied += row_height(--last_top);
    if (last_top == line_count && last_top) --last_top;
    if (top > last_top) top = last_top;
    visible = 0;
    occupied = 0;
    while (top + visible < line_count && row_height(top + visible) <= height - occupied)
        occupied += row_height(top + visible++);
    unsigned last = last_top;
    GuiRect track = scroll_track(w);
    if (last && visible && track.height > 20) {
        int thumb = track.height * (int)visible / (int)line_count;
        if (thumb < 20) thumb = 20;
        gui_round_rect(s,track,5,p.background,255);
        gui_round_rect(s,(GuiRect){track.x,track.y + (track.height - thumb) * (int)top / (int)last,
                                  track.width,thumb},5,p.muted,255);
    }
    int y = w.y + 137;
    for (unsigned i = 0; i < visible; ++i) {
        const Line *l = &lines[top + i];
        const WebImage *bitmap = l->image ? &images[l->image - 1].bitmap : 0;
        if (bitmap && bitmap->width) {
            draw_bitmap(s,bitmap,w.x + 24,y + 4,p.surface,w.width - 56);
            y += (int)row_height(top + i);
            continue;
        }
        char label[LINE_SIZE];
        unsigned n = copy(label,l->text,sizeof(label));
        GuiFont font = l->heading ? GUI_BODY : GUI_SMALL;
        while (n && gui_text_width(label,font) > w.width - 56) label[--n] = 0;
        gui_text(s,w.x + 24,y,label,font,l->link[0] ? p.accent : p.text);
        y += 22;
    }
}

static int stop_loading(void) {
    if (!loading) return 0;
    platform_web_cancel();
    loading = 0;
    status = "Loading stopped";
    return 1;
}

static void action(unsigned i) {
    if (i == 0 && current) { --current; navigate(history[current],0); }
    if (i == 1 && current + 1 < history_count) { ++current; navigate(history[current],0); }
    if (i == 2) navigate(url,history_count == 0);
}

static void click(GuiRect w, int x, int y) {
    for (unsigned i = BROWSER_BACK; i <= BROWSER_RELOAD; ++i) {
        if (contains(toolbar_rect(w,i),x,y)) {
            action(i);
            return;
        }
    }
    if (contains(toolbar_rect(w,BROWSER_ADDRESS),x,y)) {
        focus_address();
    } else if (contains(toolbar_rect(w,BROWSER_GO),x,y)) {
        if (!stop_loading()) submit_address();
    } else if (y >= w.y + 137 && y < w.y + w.height - 12 && x >= w.x + 12 && x < w.x + w.width - 12) {
        GuiRect track = scroll_track(w);
        if (visible && last_top && track.height > 20 && contains(track,x,y)) {
            top = (unsigned)(y - track.y) * last_top / (unsigned)(track.height - 1);
            focus = 0;
            return;
        }
        unsigned offset = (unsigned)(y - w.y - 137), row = 0;
        while (row < visible && offset >= row_height(top + row)) offset -= row_height(top + row++);
        if (row >= visible) return;
        const char *link = lines[row + top].link;
        if (!link[0]) { focus = 0; return; }
        char target[URL_SIZE];
        unsigned size = 0;
        while (link[size]) ++size;
        if (resolve_reference(target,link,link + size,url)) navigate(target,1);
    }
}

static void key(char c) {
    unsigned k = (unsigned char)c;
    if (k == EDIT_ADDRESS) { focus_address(); return; }
    if (k == EDIT_REPLACE_ONE) { action(BROWSER_RELOAD); return; }
    if (c == '\t') {
        if (focus) focus = selected = 0;
        else focus_address();
        return;
    }
    if (k == EDIT_UP || k == EDIT_PAGE_UP) {
        unsigned count = k == EDIT_UP ? 1 : visible;
        top = top > count ? top - count : 0;
    } else if (k == EDIT_DOWN || k == EDIT_PAGE_DOWN) {
        unsigned count = k == EDIT_DOWN ? 1 : visible;
        unsigned last = last_top;
        top = top + count < last ? top + count : last;
    } else if (focus && c == '\n') {
        submit_address();
    } else if (focus && k == EDIT_SELECT_ALL) {
        focus_address();
    } else if (focus && (k == EDIT_LEFT || k == EDIT_RIGHT || k == EDIT_HOME || k == EDIT_END)) {
        if (k == EDIT_HOME || (k == EDIT_LEFT && selected)) caret = 0;
        else if (k == EDIT_END || (k == EDIT_RIGHT && selected)) caret = length;
        else if (k == EDIT_LEFT && caret) --caret;
        else if (k == EDIT_RIGHT && caret < length) ++caret;
        selected = 0;
    } else if (focus && (c == '\b' || k == EDIT_DELETE)) {
        if (selected) caret = length = 0;
        else if (c == '\b' ? caret > 0 : caret < length) {
            if (c == '\b') --caret;
            for (unsigned i = caret; i < length; ++i) edit[i] = edit[i + 1];
            --length;
        }
        edit[length] = 0;
        selected = 0;
    } else if (focus && k >= 32 && k <= 126 && (selected || length + 1 < sizeof(edit))) {
        if (selected) caret = length = 0;
        selected = 0;
        for (unsigned i = length; i > caret; --i) edit[i] = edit[i - 1];
        edit[caret++] = c;
        edit[++length] = 0;
    }
}

static void open(const AppServices *services) {
    (void)services;
    length = copy(edit,url,sizeof(edit));
    focus_address();
}

static int escape(void) {
    if (stop_loading()) return 1;
    if (!focus) return 0;
    caret = length = copy(edit,url,sizeof(edit));
    focus = selected = 0;
    return 1;
}

static int close(void) {
    if (image_loading) { platform_web_cancel(); image_loading = 0; }
    if (loading) {
        platform_web_cancel();
        status = "Loading stopped";
        loading = 0;
    }
    return 1;
}

const AppDefinition web_browser_application = {APP_WEB, "YAAI Browser", 400, 300, open, draw, key, click, 0, escape, close};
