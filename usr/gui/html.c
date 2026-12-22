#include <fadal/kernel.h>
#include <fadal/web.h>
/* Small HTML -> text renderer (no CSS/JS/images): blocks, lists, tables as rows, links, entities, UTF-8 -> ASCII. */

/* ---------------------------------------------------------------- URLs */
static int has_scheme(const char *s){
    if(!((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z'))) return 0;
    int i = 1;
    while((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '+' || s[i] == '-' || s[i] == '.') i++;
    return s[i] == ':';
}
static usize origin_len(const char *u){                  /* "https://host:port" */
    const char *p = strchr(u, ':'); if(!p || p[1] != '/' || p[2] != '/') return 0;
    p += 3; while(*p && *p != '/' && *p != '?' && *p != '#') p++;
    return (usize)(p - u);
}
int url_join(const char *base, const char *ref, char *out, usize n){
    char tmp[2 * WEB_URLMAX]; usize ol = origin_len(base);
    while(*ref == ' ') ref++;
    if(has_scheme(ref)){ kstrlcpy(tmp, ref, sizeof tmp); }
    else if(ref[0] == '/' && ref[1] == '/'){ const char *c = strchr(base, ':'); usize sl = c ? (usize)(c - base) : 4; ksnprintf(tmp, sizeof tmp, "%.*s:%s", (int)sl, base, ref); }
    else if(!ol){ kstrlcpy(tmp, ref, sizeof tmp); }
    else if(ref[0] == '#'){ char b[WEB_URLMAX]; kstrlcpy(b, base, sizeof b); char *h = strchr(b, '#'); if(h) *h = 0; ksnprintf(tmp, sizeof tmp, "%s%s", b, ref); }
    else if(ref[0] == '/'){ ksnprintf(tmp, sizeof tmp, "%.*s%s", (int)ol, base, ref); }
    else if(ref[0] == '?'){ char b[WEB_URLMAX]; kstrlcpy(b, base, sizeof b); char *q = strchr(b + ol, '?'); if(q) *q = 0; q = strchr(b + ol, '#'); if(q) *q = 0; ksnprintf(tmp, sizeof tmp, "%s%s", b, ref); }
    else if(!*ref){ kstrlcpy(tmp, base, sizeof tmp); }
    else {
        char b[WEB_URLMAX]; kstrlcpy(b, base, sizeof b);
        char *q = strchr(b + ol, '?'); if(q) *q = 0; q = strchr(b + ol, '#'); if(q) *q = 0;
        char *slash = NULL; for(char *p = b + ol; *p; p++) if(*p == '/') slash = p;
        if(slash) slash[1] = 0; else kstrlcpy(b + ol, "/", sizeof b - ol);
        ksnprintf(tmp, sizeof tmp, "%s%s", b, ref);
    }
    /* normalise "." and ".." in the path part */
    usize o = origin_len(tmp); char res[2 * WEB_URLMAX]; usize r = 0;
    if(!o) { kstrlcpy(out, tmp, n); return 0; }
    memcpy(res, tmp, o); r = o;
    const char *p = tmp + o; const char *tail = p; while(*tail && *tail != '?' && *tail != '#') tail++;
    usize pathlen = (usize)(tail - p);
    if(pathlen == 0){ res[r++] = '/'; }
    else {
        usize i = 0;
        while(i < pathlen){
            usize s = i + 1; while(s < pathlen && p[s] != '/') s++;              /* segment p[i]=='/' .. s */
            usize sl = s - i - 1;
            if(sl == 1 && p[i+1] == '.'){ if(s >= pathlen) res[r++] = '/'; }
            else if(sl == 2 && p[i+1] == '.' && p[i+2] == '.'){
                while(r > o && res[r-1] != '/') r--;                              /* drop the previous segment name */
                if(r > o) r--;                                                      /* ... and the slash before it */
                if(s >= pathlen) res[r++] = '/';
            } else { if(r + sl + 2 >= sizeof res) break; memcpy(res + r, p + i, sl + 1); r += sl + 1; }
            i = s;
        }
        if(r == o) res[r++] = '/';
    }
    usize rest = strlen(tail); if(r + rest + 1 >= sizeof res) rest = sizeof res - r - 2;
    memcpy(res + r, tail, rest); r += rest; res[r] = 0;
    kstrlcpy(out, res, n); return 0;
}

/* ---------------------------------------------------------------- text helpers */
static const char *cp_map(u32 cp, char *buf){
    static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    if(cp < 128){ buf[0] = (char)cp; buf[1] = 0; return buf; }
    if(cp >= 0xC0 && cp <= 0xFF){ buf[0] = latin[cp - 0xC0]; buf[1] = 0; return buf; }
    switch(cp){
    case 0xA0: case 0x2009: case 0x200A: case 0x2002: case 0x2003: return " ";
    case 0xA9: return "(c)"; case 0xAE: return "(R)"; case 0xB0: return "deg"; case 0xB7: case 0x2027: return ".";
    case 0xAB: return "<<"; case 0xBB: return ">>"; case 0xA3: return "GBP"; case 0xA5: return "JPY"; case 0x20AC: return "EUR";
    case 0x2018: case 0x2019: case 0x2032: return "'"; case 0x201A: return ","; case 0x201C: case 0x201D: case 0x201E: case 0x2033: return "\"";
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2212: return "-"; case 0x2014: case 0x2015: return "--";
    case 0x2026: return "..."; case 0x2022: case 0x25CF: case 0x25AA: return "*"; case 0x2122: return "(TM)";
    case 0x2190: return "<-"; case 0x2192: return "->"; case 0x200B: case 0x200C: case 0x200D: case 0xFEFF: case 0xAD: return "";
    }
    return "?";
}
struct ent { const char *name; u32 cp; };
static const struct ent ents[] = { {"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},{"apos",'\''},{"nbsp",0xA0},{"copy",0xA9},{"reg",0xAE},
    {"trade",0x2122},{"mdash",0x2014},{"ndash",0x2013},{"hellip",0x2026},{"lsquo",0x2018},{"rsquo",0x2019},{"ldquo",0x201C},{"rdquo",0x201D},
    {"bull",0x2022},{"middot",0xB7},{"laquo",0xAB},{"raquo",0xBB},{"euro",0x20AC},{"pound",0xA3},{"yen",0xA5},{"deg",0xB0},{"times",0xD7},
    {"larr",0x2190},{"rarr",0x2192},{"shy",0xAD},{"eacute",0xE9},{"egrave",0xE8},{"agrave",0xE0},{"aacute",0xE1},{"uuml",0xFC},{"ouml",0xF6},
    {"auml",0xE4},{"ccedil",0xE7},{"ntilde",0xF1},{"iacute",0xED},{"oacute",0xF3},{"uacute",0xFA},{"szlig",0xDF} };
/* decodes "&...;" at s (s[0]=='&'); returns bytes consumed (0 = not an entity) and the code point */
static int entity(const u8 *s, const u8 *end, u32 *cp){
    const u8 *p = s + 1; int max = 12;
    if(p < end && *p == '#'){
        p++; u32 v = 0; int hex = 0;
        if(p < end && (*p == 'x' || *p == 'X')){ hex = 1; p++; }
        const u8 *d0 = p;
        while(p < end && max-- > 0){
            int c = *p, dv = (c >= '0' && c <= '9') ? c - '0' : (hex && c >= 'a' && c <= 'f') ? c - 'a' + 10 : (hex && c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
            if(dv < 0) break;
            v = v * (hex ? 16 : 10) + (u32)dv;
            if(v > 0x10FFFF) return 0;
            p++;
        }
        if(p == d0) return 0;
        if(p < end && *p == ';') p++;
        *cp = v; return (int)(p - s);
    }
    char name[12]; int l = 0;
    while(p < end && l < 10 && ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))) name[l++] = (char)*p++;
    if(!l || p >= end || *p != ';') return 0;
    name[l] = 0;
    for(usize i=0;i<sizeof ents/sizeof ents[0];i++) if(!strcmp(ents[i].name, name)){ *cp = ents[i].cp; return (int)(p + 1 - s); }
    return 0;
}

/* ---------------------------------------------------------------- renderer state */
struct hs {
    struct webstate *ws; const char *base;
    int pre, bold, ital, code, heading, link, pend_space, trail_nl, in_title, depth;
    int ol[8];                                   /* 0 = bullet list, n>0 = next number */
    int skipping;
};
static u8 cur_attr(const struct hs *h){
    u8 a = 0;
    if(h->link) a = 4 | 8; else if(h->heading == 1 || h->heading == 2) a = 3 | 16; else if(h->heading) a = 6 | 16;
    else if(h->code || h->pre) a = 1; else if(h->ital) a = 5;
    if(h->bold) a |= 16;
    return a;
}
static void put(struct hs *h, u8 ch, u8 attr, u16 link){
    struct webstate *ws = h->ws;
    if(ws->n >= ws->cap) return;
    ws->w[ws->n].ch = ch; ws->w[ws->n].attr = attr; ws->w[ws->n].link = link; ws->n++;
    h->trail_nl = ch == '\n' ? h->trail_nl + 1 : 0;
}
static int at_start(const struct hs *h){ return h->ws->n == 0 || h->trail_nl > 0; }
static void nl(struct hs *h){ put(h, '\n', 0, 0); h->pend_space = 0; }
static void line(struct hs *h){ if(!at_start(h)) nl(h); }
static void block(struct hs *h){ if(h->ws->n == 0) return; line(h); if(h->trail_nl < 2) nl(h); }
static void out_char(struct hs *h, u8 c){
    if(h->in_title){ usize l = strlen(h->ws->title); if(l + 1 < sizeof h->ws->title && c >= 32){ h->ws->title[l] = (char)c; h->ws->title[l+1] = 0; } return; }
    if(!h->pre && (c == ' ' || c == '\n' || c == '\t' || c == '\r')){ h->pend_space = 1; return; }
    if(h->pre){
        if(c == '\r') return;
        if(c == '\t'){ for(int i=0;i<4;i++) put(h, ' ', cur_attr(h), (u16)h->link); return; }
        put(h, c, cur_attr(h), (u16)h->link); return;
    }
    if(h->pend_space){ if(!at_start(h)) put(h, ' ', 0, 0); h->pend_space = 0; }      /* separators are never underlined/linked */
    if(c < 32 || c > 126) c = ' ';
    put(h, c, cur_attr(h), (u16)h->link);
}
static void out_str(struct hs *h, const char *s){ for(; *s; s++) out_char(h, (u8)*s); }
static void out_cp(struct hs *h, u32 cp){
    char b[2];
    if(cp == 0xA0 && !h->in_title){                    /* non-breaking space does not collapse */
        if(h->pend_space && !at_start(h)) put(h, ' ', 0, 0);
        h->pend_space = 0; put(h, ' ', 0, 0); return;
    }
    out_str(h, cp_map(cp, b));
}

static int lc(int c){ return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int eq_ci(const char *a, const char *b){ while(*a && *b){ if(lc(*a) != lc(*b)) return 0; a++; b++; } return !*a && !*b; }
struct attrs { char href[WEB_URLMAX], alt[80], type[16], value[48]; };
static void attr_val(char *dst, usize n, const u8 *v, usize l){
    usize o = 0; const u8 *end = v + l;
    while(v < end && o + 1 < n){
        if(*v == '&'){ u32 cp; int c = entity(v, end, &cp); if(c){ char b[2]; const char *m = cp_map(cp, b); while(*m && o + 1 < n) dst[o++] = *m++; v += c; continue; } }
        dst[o++] = (char)*v++;
    }
    dst[o] = 0;
}
/* parses attributes in [p,end) */
static void parse_attrs(const u8 *p, const u8 *end, struct attrs *a){
    a->href[0] = a->alt[0] = a->type[0] = a->value[0] = 0;
    while(p < end){
        while(p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '/')) p++;
        const u8 *ns = p; while(p < end && *p != '=' && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' && *p != '/' && *p != '>') p++;
        char name[12]; usize nl2 = (usize)(p - ns); if(nl2 >= sizeof name) nl2 = sizeof name - 1;
        for(usize i=0;i<nl2;i++) name[i] = (char)lc(ns[i]);
        name[nl2] = 0;
        while(p < end && (*p == ' ' || *p == '\t')) p++;
        const u8 *vs = p, *ve = p;
        if(p < end && *p == '='){
            p++; while(p < end && (*p == ' ' || *p == '\t')) p++;
            if(p < end && (*p == '"' || *p == '\'')){ u8 q = *p++; vs = p; while(p < end && *p != q) p++; ve = p; if(p < end) p++; }
            else { vs = p; while(p < end && *p != ' ' && *p != '\t' && *p != '\n' && *p != '>') p++; ve = p; }
        } else if(p == ns){ p++; continue; }
        if(!strcmp(name, "href")) attr_val(a->href, sizeof a->href, vs, (usize)(ve - vs));
        else if(!strcmp(name, "alt")) attr_val(a->alt, sizeof a->alt, vs, (usize)(ve - vs));
        else if(!strcmp(name, "type")) attr_val(a->type, sizeof a->type, vs, (usize)(ve - vs));
        else if(!strcmp(name, "value")) attr_val(a->value, sizeof a->value, vs, (usize)(ve - vs));
    }
}
static int tag_is(const char *n, const char *list){        /* n in space-separated list */
    usize l = strlen(n);
    for(const char *p = list; *p; ){
        const char *e = strchr(p, ' '); usize pl = e ? (usize)(e - p) : strlen(p);
        if(pl == l && !strncmp(p, n, l)) return 1;
        if(!e) break;
        p = e + 1;
    }
    return 0;
}
static void open_tag(struct hs *h, const char *t, const struct attrs *a){
    struct webstate *ws = h->ws;
    if(!strcmp(t, "br")){ nl(h); return; }
    if(!strcmp(t, "p") || !strcmp(t, "blockquote") || !strcmp(t, "pre") || !strcmp(t, "table") || !strcmp(t, "figure")){ block(h); if(t[0] == 'p' && t[1] == 'r') h->pre = 1; return; }
    if(t[0] == 'h' && t[1] >= '1' && t[1] <= '6' && !t[2]){ block(h); h->heading = t[1] - '0'; return; }
    if(tag_is(t, "div section article header footer nav main aside form fieldset address details summary dl figcaption center tr caption")){ line(h); return; }
    if(!strcmp(t, "ul") || !strcmp(t, "ol")){ if(h->depth < 8) h->ol[h->depth] = t[0] == 'o' ? 1 : 0; h->depth++; if(h->depth == 1) block(h); else line(h); return; }
    if(!strcmp(t, "li")){
        line(h); int d = h->depth > 0 ? h->depth - 1 : 0;
        for(int i=0;i<d*2;i++) put(h, ' ', 0, 0);
        if(h->depth > 0 && h->depth <= 8 && h->ol[h->depth-1] > 0){ char nb[12]; ksnprintf(nb, sizeof nb, "%d. ", h->ol[h->depth-1]++); for(char *c = nb; *c; c++) put(h, (u8)*c, 0, 0); }
        else { put(h, '*', 0, 0); put(h, ' ', 0, 0); }
        h->pend_space = 0; return;
    }
    if(!strcmp(t, "dt")){ line(h); h->bold++; return; }
    if(!strcmp(t, "dd")){ line(h); for(int i=0;i<4;i++) put(h, ' ', 0, 0); return; }
    if(!strcmp(t, "hr")){ block(h); for(int i=0;i<40;i++) put(h, '-', 7, 0); block(h); return; }
    if(!strcmp(t, "td") || !strcmp(t, "th")){ if(!at_start(h)){ put(h, ' ', 0, 0); put(h, '|', 7, 0); put(h, ' ', 0, 0); } h->pend_space = 0; if(t[1] == 'h') h->bold++; return; }
    if(!strcmp(t, "a")){
        if(a->href[0] && ws->nlinks < WEB_MAXLINKS){
            url_join(h->base, a->href, ws->links[ws->nlinks], WEB_URLMAX); ws->nlinks++; h->link = ws->nlinks;
        }
        return;
    }
    if(!strcmp(t, "b") || !strcmp(t, "strong")){ h->bold++; return; }
    if(!strcmp(t, "i") || !strcmp(t, "em") || !strcmp(t, "cite") || !strcmp(t, "var")){ h->ital++; return; }
    if(!strcmp(t, "code") || !strcmp(t, "kbd") || !strcmp(t, "samp") || !strcmp(t, "tt")){ h->code++; return; }
    if(!strcmp(t, "img")){ out_char(h, ' '); out_str(h, "["); out_str(h, a->alt[0] ? a->alt : "image"); out_str(h, "]"); return; }
    if(!strcmp(t, "input")){
        if(eq_ci(a->type, "hidden")) return;
        out_str(h, " ["); out_str(h, (eq_ci(a->type, "submit") || eq_ci(a->type, "button")) ? (a->value[0] ? a->value : "OK") : "____"); out_str(h, "] "); return;
    }
    if(!strcmp(t, "textarea")){ out_str(h, " [____] "); return; }
    if(!strcmp(t, "button")){ out_str(h, " ["); return; }
    if(!strcmp(t, "title")){ h->in_title = 1; ws->title[0] = 0; return; }
}
static void close_tag(struct hs *h, const char *t){
    if(!strcmp(t, "p") || !strcmp(t, "blockquote") || !strcmp(t, "table") || !strcmp(t, "figure")){ block(h); return; }
    if(!strcmp(t, "pre")){ h->pre = 0; block(h); return; }
    if(t[0] == 'h' && t[1] >= '1' && t[1] <= '6' && !t[2]){ h->heading = 0; block(h); return; }
    if(tag_is(t, "div section article header footer nav main aside form fieldset address details summary dl figcaption center tr caption li dd dt")){ if(!strcmp(t, "dt") && h->bold) h->bold--; line(h); return; }
    if(!strcmp(t, "ul") || !strcmp(t, "ol")){ if(h->depth > 0) h->depth--; if(h->depth == 0) block(h); else line(h); return; }
    if(!strcmp(t, "td") || !strcmp(t, "th")){ if(t[1] == 'h' && h->bold) h->bold--; return; }
    if(!strcmp(t, "a")){ h->link = 0; return; }
    if((!strcmp(t, "b") || !strcmp(t, "strong")) && h->bold){ h->bold--; return; }
    if((!strcmp(t, "i") || !strcmp(t, "em") || !strcmp(t, "cite") || !strcmp(t, "var")) && h->ital){ h->ital--; return; }
    if((!strcmp(t, "code") || !strcmp(t, "kbd") || !strcmp(t, "samp") || !strcmp(t, "tt")) && h->code){ h->code--; return; }
    if(!strcmp(t, "button")){ out_str(h, "] "); return; }
    if(!strcmp(t, "title")){ h->in_title = 0; return; }
}
void html_render(struct webstate *ws, const u8 *s, u32 n, const char *base){
    struct hs h; memset(&h, 0, sizeof h); h.ws = ws; h.base = base;
    ws->n = 0; ws->nlinks = 0; ws->title[0] = 0;
    char basebuf[WEB_URLMAX]; kstrlcpy(basebuf, base, sizeof basebuf); h.base = basebuf;
    const u8 *p = s, *end = s + n;
    while(p < end && ws->n + 8 < ws->cap){
        u8 c = *p;
        if(c == '<'){
            if(p + 3 < end && !memcmp(p, "<!--", 4)){                       /* comment */
                const u8 *q = p + 4; while(q + 2 < end && memcmp(q, "-->", 3)) q++;
                p = (q + 2 < end) ? q + 3 : end; continue;
            }
            if(p + 1 < end && (p[1] == '!' || p[1] == '?')){ while(p < end && *p != '>') p++; if(p < end) p++; continue; }
            int closing = p + 1 < end && p[1] == '/';
            const u8 *q = p + 1 + closing;
            if(!(q < end && ((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z')))){ out_char(&h, '<'); p++; continue; }
            char name[16]; int nl2 = 0;
            while(q < end && nl2 < 15 && *q != ' ' && *q != '\t' && *q != '\n' && *q != '\r' && *q != '/' && *q != '>') name[nl2++] = (char)lc(*q++);
            name[nl2] = 0;
            const u8 *as = q, *tend = q; int quote = 0;                      /* find end of tag, honouring quotes */
            while(tend < end){ if(quote){ if(*tend == quote) quote = 0; } else if(*tend == '"' || *tend == '\'') quote = *tend; else if(*tend == '>') break; tend++; }
            if(tend >= end) break;
            if(closing) close_tag(&h, name);
            else {
                struct attrs a; parse_attrs(as, tend, &a);
                if(tag_is(name, "script style svg template noframes")){        /* skip to the matching close tag */
                    const u8 *r = tend + 1; int found = 0;
                    while(r + 2 < end){
                        if(r[0] == '<' && r[1] == '/'){
                            usize l = strlen(name); int ok = 1;
                            for(usize i=0;i<l;i++) if(r + 2 + i >= end || lc(r[2 + i]) != name[i]){ ok = 0; break; }
                            if(ok){ while(r < end && *r != '>') r++; found = 1; break; }
                        }
                        r++;
                    }
                    p = found && r < end ? r + 1 : end; continue;
                }
                if(!strcmp(name, "base") && a.href[0]) url_join(basebuf, a.href, basebuf, sizeof basebuf);
                else open_tag(&h, name, &a);
            }
            p = tend + 1; continue;
        }
        if(c == '&'){ u32 cp; int k = entity(p, end, &cp); if(k){ out_cp(&h, cp); p += k; continue; } out_char(&h, '&'); p++; continue; }
        if(c >= 0xC0){                                                        /* UTF-8 */
            int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2; u32 cp = c & (len == 4 ? 7 : len == 3 ? 15 : 31); int ok = p + len <= end;
            for(int i=1;ok && i<len;i++){ if((p[i] & 0xC0) != 0x80) ok = 0; else cp = (cp << 6) | (p[i] & 63); }
            if(ok){ out_cp(&h, cp); p += len; continue; }
            out_char(&h, '?'); p++; continue;
        }
        if(c >= 0x80){ out_char(&h, '?'); p++; continue; }
        out_char(&h, c); p++;
    }
    while(ws->n && (ws->w[ws->n-1].ch == '\n' || ws->w[ws->n-1].ch == ' ')) ws->n--;      /* trim the end */
}
void text_render(struct webstate *ws, const u8 *d, u32 n){
    ws->n = 0; ws->nlinks = 0; ws->title[0] = 0;
    for(u32 i=0;i<n && ws->n < ws->cap;i++){
        u8 c = d[i];
        if(c == '\r') continue;
        if(c == '\t'){ for(int k=0;k<4 && ws->n < ws->cap;k++){ ws->w[ws->n].ch = ' '; ws->w[ws->n].attr = 0; ws->w[ws->n].link = 0; ws->n++; } continue; }
        if(c != '\n' && (c < 32 || c > 126)) c = '?';
        ws->w[ws->n].ch = c; ws->w[ws->n].attr = 0; ws->w[ws->n].link = 0; ws->n++;
    }
}

/* ---------------------------------------------------------------- page state + line wrapping */
struct webstate web;
void (*web_redraw)(void);
void web_init(void){
    if(web.w) return;
    web.cap = 300000; web.maxlines = 30000;
    web.w = kmalloc((usize)web.cap * sizeof(struct wc));
    web.ls = kmalloc((usize)web.maxlines * 4); web.le = kmalloc((usize)web.maxlines * 4);
    web.links = kmalloc((usize)WEB_MAXLINKS * WEB_URLMAX);
    if(!web.w || !web.ls || !web.le || !web.links){ web.w = NULL; web.cap = 0; }
}
void web_layout(int cols){
    if(!web.w) return;
    if(cols < 8) cols = 8;
    web.cols = cols; web.nlines = 0;
    u32 pos = 0, n = web.n;
    while(pos < n && web.nlines < web.maxlines){
        u32 i = pos, brk = 0; int col = 0, have_brk = 0;
        web.ls[web.nlines] = pos;
        for(;;){
            if(i >= n) break;
            char c = (char)web.w[i].ch;
            if(c == '\n') break;
            if(col == cols){
                if(c == ' ') break;
                if(have_brk && brk > pos) i = brk;
                break;
            }
            if(c == ' '){ brk = i; have_brk = 1; }
            col++; i++;
        }
        web.le[web.nlines] = i; web.nlines++;
        u32 next = i;
        if(next < n && web.w[next].ch == '\n') next++;
        else while(next < n && web.w[next].ch == ' ') next++;
        if(next == pos) next++;                       /* always make progress */
        pos = next;
    }
    if(n && web.w[n-1].ch == '\n' && web.nlines < web.maxlines){ web.ls[web.nlines] = n; web.le[web.nlines] = n; web.nlines++; }
}
