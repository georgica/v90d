/* v90d/cfg - what the pages share: the style sheet, the frame around the
 * content (banner with the name, the menu of sections with their pages, the
 * footer) and the one script, /ui.js (PAGE_JS). The web interface is called
 * V.9x-OS. Nothing is fetched from elsewhere: the server's
 * Content-Security-Policy allows inline style and the box's own script, no
 * inline script; every page works without the script too. Written for this
 * project; light and dark follow the browser. */
#ifndef V90D_CFG_PAGE_H
#define V90D_CFG_PAGE_H
#include "sbuf.h"

#define PAGE_NAME "V.9x-OS"

/* the firmware's version: one place, fw/VERSION, handed in by the Makefiles
 * that build what goes into an image */
#ifndef V90D_VERSION
#define V90D_VERSION "dev"
#endif

/* the address the image always answers on besides its LAN address, so that
 * a wrong Ethernet setting cannot lock anybody out (fw/rcS sets it up) */
#define PAGE_RESCUE_IP "169.254.90.1"

/* the mark in the header: a box with three lamps and two antennas */
#define PAGE_LOGO \
    "<svg width=\"40\" height=\"40\" viewBox=\"0 0 40 40\" aria-hidden=\"true\">" \
    "<rect x=\"3\" y=\"14\" width=\"34\" height=\"14\" rx=\"2\" fill=\"#0b3a52\"/>" \
    "<circle cx=\"10\" cy=\"21\" r=\"2\" fill=\"#5ee07a\"/><circle cx=\"16\" cy=\"21\" r=\"2\" fill=\"#5ee07a\"/>" \
    "<circle cx=\"22\" cy=\"21\" r=\"2\" fill=\"#f2b33d\"/>" \
    "<path d=\"M12 14 L9 5 M28 14 L31 5\" stroke=\"#3d7590\" stroke-width=\"2.5\" stroke-linecap=\"round\"/></svg>"

/* the dark look's colours: when the browser asks for it, or the switch in
 * the header does (page_theme) */
#define PAGE_DARK \
    "--bg:#0b1115;--pn:#131c22;--fg:#e3e9ed;--mu:#9fb0bb;--lb:#b9c7d0;--ln:#26343d;--sf:#1a252c;" \
    "--hd:#08293a;--tb:#0f3a50;--lk:#7cc4e8;--ok:#2f9e4f;--er:#ff7b6b;--id:#56636c;--bt:#1f6a8f"

/* The style sheet, served at /ui.css (httpd.c): one copy in the browser's
 * cache for all the pages, which stay small */
#define PAGE_STYLE \
    ":root{color-scheme:light dark;--bg:#e9ecef;--pn:#fff;--fg:#141d23;--mu:#4a5760;--lb:#33414b;" \
    "--ln:#c8cfd5;--sf:#e3e7ea;--hd:#0b3a52;--tb:#154d6a;--sd:#d8e6ee;--ac:#f2b33d;--lk:#0b5c84;" \
    "--ok:#1e7b34;--er:#b3261e;--id:#6b7780;--bt:#0b5c84}" \
    "@media(prefers-color-scheme:dark){:root:not([data-theme=light]){" PAGE_DARK "}}" \
    ":root[data-theme=dark]{color-scheme:dark;" PAGE_DARK "}:root[data-theme=light]{color-scheme:light}" \
    "*{box-sizing:border-box}" \
    "body{margin:0;padding:16px 2vw 24px;background:var(--bg);color:var(--fg);font:13px/1.5 Arial,Helvetica,sans-serif}" \
    "a{color:var(--lk)}" \
    ".fr{max-width:1600px;margin:0 auto;background:var(--pn);border:1px solid var(--ln)}" \
    "header{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:8px 16px;" \
    "padding:10px 18px;border-bottom:1px solid var(--ln)}" \
    "h1{margin:0;display:grid;grid-template-columns:auto auto;column-gap:12px;align-items:center;" \
    "font-size:22px;line-height:1.1;color:var(--fg);letter-spacing:.02em}h1 svg{grid-row:span 2}" \
    "h1 small{font-size:11px;font-weight:400;letter-spacing:0;color:var(--mu)}" \
    "header p{margin:0;font-size:11px;color:var(--lb);text-align:right}" \
    "nav.tb{display:flex;flex-wrap:wrap;background:var(--tb);border-bottom:3px solid var(--hd)}" \
    "nav.tb a,nav.tb b{display:inline-flex;align-items:center;justify-content:center;min-height:44px;" \
    "min-width:96px;padding:0 16px;font-size:12px;font-weight:700;letter-spacing:.04em;" \
    "text-transform:uppercase;color:#fff;text-decoration:none;border-right:1px solid #3d7590}" \
    "nav.tb a:hover{background:#1f6a8f}" \
    "nav.tb .on,nav.tb b{background:var(--pn);color:var(--fg)}" \
    ".cols{display:flex;flex-wrap:wrap}" \
    "aside{flex:0 0 240px;background:var(--hd);padding:14px 0 18px}" \
    "aside p{margin:0;padding:4px 14px 8px;font-size:10px;font-weight:700;letter-spacing:.12em;" \
    "text-transform:uppercase;color:#8fb3c6}" \
    "aside a,aside b{display:flex;align-items:center;min-height:40px;padding:0 14px;font-size:12px;" \
    "font-weight:700;color:var(--sd);text-decoration:none;border-left:4px solid transparent}" \
    "aside a:hover{background:var(--tb);color:#fff}" \
    "aside b{background:var(--pn);color:var(--fg);border-left-color:var(--ac)}" \
    "aside .pn{margin:0 12px 12px;background:#0f4561;border:1px solid #2a6584;border-radius:3px;" \
    "color:#fff;font-size:12px}" \
    "aside .pn small{margin:0;padding:10px 10px 8px;font-size:10px;font-weight:700;letter-spacing:.12em;color:#8fb3c6}" \
    ".fp{display:flex;justify-content:space-between;margin:0 10px 10px;padding:8px 10px;background:#08293a;border-radius:3px}" \
    ".led{display:flex;flex-direction:column;align-items:center;gap:3px;font-size:9px;font-weight:700;color:#a9c6d6}" \
    ".led i{width:10px;height:10px;border-radius:50%;background:#2c3e48;border:1px solid #47606e}" \
    ".led i.gr{background:#5ee07a;border-color:#5ee07a;box-shadow:0 0 6px #5ee07a}" \
    ".led i.la{background:#f2b33d;border-color:#f2b33d;box-shadow:0 0 6px #f2b33d}" \
    ".sl{display:flex;justify-content:space-between;gap:8px;padding:6px 10px;border-top:1px solid #2a6584}" \
    ".sl:first-child{border-top:0}.sl span:first-child{color:#a9c6d6}.sl strong{color:#5ee07a}" \
    "aside a.rf{justify-content:center;margin:14px 12px 0;border:1px solid var(--hd);border-radius:3px;" \
    "background:var(--bt);color:#fff}aside a.rf:hover{background:#0a4f72}" \
    "main{flex:999 1 560px;min-width:0;padding:16px 18px 20px}" \
    "template{display:none}" \
    "input.def{position:absolute;left:-9999px;width:1px;height:1px;overflow:hidden}" \
    "section,.k{background:var(--pn);border:1px solid var(--ln);overflow:hidden}" \
    "section{margin-bottom:16px}" \
    "h2{margin:0;display:flex;justify-content:space-between;align-items:center;gap:8px;" \
    "padding:6px 12px;font-size:13px;color:#fff;background:var(--hd)}" \
    "h2.id{background:#4f5e68}h2 a{color:#fff;font-size:12px;font-weight:400}" \
    ".hp{background:var(--sf)}.hp h2{background:var(--ln);color:var(--fg)}" \
    ".bb{display:flex;flex-wrap:wrap;justify-content:center;gap:10px;margin:0 -18px -20px;padding:14px 18px;" \
    "background:var(--sf);border-top:1px solid var(--ln)}" \
    ".bb a{display:inline-flex;align-items:center;min-height:40px;padding:0 18px;font-weight:700;font-size:12px;" \
    "color:var(--fg);background:var(--sf);border:1px solid #7d8a94;border-radius:3px;text-decoration:none}" \
    "table{border-collapse:collapse;width:100%}" \
    "th,td{padding:5px 14px;text-align:left;vertical-align:top;border-top:1px solid var(--sf)}" \
    "tr:first-child>*{border-top:0}" \
    "th{width:36%;width:min(36%,260px);text-align:right;color:var(--lb)}" \
    "th:after{content:':'}" \
    "td{font-variant-numeric:tabular-nums}" \
    ".x{overflow-x:auto}.x th{width:auto;text-align:left;white-space:nowrap;background:var(--sf);" \
    "border:1px solid var(--ln)}.x th:after{content:none}.x td{border:1px solid var(--sf);white-space:nowrap}" \
    ".g{display:grid;grid-template-columns:repeat(auto-fit,minmax(320px,1fr));gap:0 16px}" \
    ".sw{margin:0 0 12px}.sw a,.sw b{display:inline-flex;align-items:center;min-height:36px;padding:0 14px;" \
    "border:1px solid #7d8a94;border-radius:3px;background:var(--sf);color:var(--fg);font-weight:700;" \
    "font-size:12px;text-decoration:none}" \
    ".sw b{background:var(--bt);border-color:var(--bt);color:#fff}" \
    ".pg{display:flex;flex-wrap:wrap;align-items:center;gap:6px;padding:4px 14px 14px;margin:0}" \
    ".pg a,.pg b{min-width:36px;justify-content:center}.pg span{color:var(--mu)}" \
    ".t{display:grid;grid-template-columns:repeat(auto-fit,minmax(170px,1fr));gap:12px;margin-bottom:16px}" \
    ".k{padding:10px 12px;color:var(--mu);border-top:3px solid var(--hd)}" \
    ".k small{margin:0 0 4px;font-size:11px;font-weight:700;letter-spacing:.08em;text-transform:uppercase}" \
    ".k b{font-size:22px;color:var(--fg);font-variant-numeric:tabular-nums}" \
    ".m{height:6px;margin-top:8px;background:var(--sf);overflow:hidden}" \
    ".m i{display:block;height:100%;background:var(--lk)}" \
    "main>p.sw{padding:0;background:none;border:0}" \
    "section>form>p{margin:10px 14px}" \
    ".b{display:inline-block;padding:1px 8px;border-radius:2px;font-size:11px;font-weight:700;" \
    "letter-spacing:.06em;text-transform:uppercase;background:var(--id);color:#fff}" \
    ".s1,.s2,.s4{background:var(--ac);color:#141d23}" \
    ".s3{background:var(--ok)}" \
    ".sum{margin:8px 0 0;font-size:18px;font-weight:700;color:var(--fg)}" \
    "input,select{font:inherit;color:var(--fg);background:var(--pn);border:1px solid #7d8a94;" \
    "border-radius:2px;padding:5px 8px;max-width:100%}" \
    "input[type=submit]{min-height:40px;padding:0 24px;font-weight:700;background:var(--bt);" \
    "border-color:var(--hd);color:#fff;cursor:pointer}" \
    "small{display:block;margin-top:2px;color:var(--mu)}" \
    "label{margin-right:14px;white-space:nowrap}" \
    "p{margin:0 0 16px}section>p{margin:10px 14px;color:var(--mu)}" \
    "main>p{padding:10px 14px;background:var(--sf);border:1px solid var(--ln);border-left:4px solid var(--ac)}" \
    ".lg{max-width:440px;margin:6vh auto}.lg section{border:0;background:none}" \
    ".lg h2{padding:0 0 10px;font-size:20px;color:var(--fg);background:none}.lg section>p{margin:0 0 14px}" \
    ".lg table th{width:120px}.lg section>p.act{margin:14px 0 0;padding:0;background:none;border:0;text-align:right}" \
    "section>p.err{color:var(--er);font-weight:700}" \
    "pre.log{margin:0;padding:10px 14px;max-height:70vh;overflow:auto;font:12px/1.45 ui-monospace,Menlo,Consolas,monospace;" \
    "white-space:pre;background:var(--sf);border-top:1px solid var(--ln)}" \
    "section>p.act,section>form>p.act{margin:0;padding:12px 14px 14px;background:var(--sf);" \
    "border-top:1px solid var(--ln);text-align:center}" \
    "footer{padding:10px 18px;font-size:11px;color:var(--mu);background:var(--sf);" \
    "border-top:1px solid var(--ln);text-align:center}" \
    "@media(max-width:900px){aside{flex-basis:200px}.g{grid-template-columns:minmax(0,1fr)}}" \
    "@media(max-width:640px){body{padding:0}.fr{border:0}header{padding:8px 12px}" \
    "header p{width:100%;text-align:left}h1{font-size:19px}" \
    "nav.tb{flex-wrap:nowrap;overflow-x:auto}nav.tb a,nav.tb b{flex:0 0 auto;min-width:0;padding:0 14px;white-space:nowrap}" \
    ".cols{display:block}aside{max-width:none;padding:10px 0 8px}aside [role=img],aside>p,aside a.rf{display:none}" \
    "aside .pn{display:flex;flex-wrap:wrap;margin:0 12px 8px}.sl{flex:1 1 auto;border-top:0;border-left:1px solid #2a6584}" \
    ".sl:first-child{border-left:0}aside nav{display:flex;gap:6px;overflow-x:auto;padding:0 12px}" \
    "aside a,aside b{flex:0 0 auto;min-height:36px;white-space:nowrap;border:1px solid #2a6584;border-radius:3px}" \
    "aside b{border-color:var(--ac)}main{padding:12px}.bb{margin:0 -12px -12px}" \
    "section>table th,section>table td{display:block;width:auto;text-align:left}" \
    "section>table th{padding-bottom:0}section>table td{border-top:0;padding-top:2px}" \
    "input[type=text],input[type=password],input[type=number],select{width:100%}.lg{margin:16px auto}aside .pn[role=img]{display:none}}"

/* The head and the frame down to the open <main>. title: after the name in
 * <title>; head: more lines for <head>; active: the tab of this page (the
 * index below, which for 1..5 is the settings page number of settings.h),
 * or, for a page outside the login, alone = the one tab it shows. */
#define PAGE_TAB_FIRMWARE 6
#define PAGE_TAB_CALLS 7
#define PAGE_TAB_CONSOLES 8
#define PAGE_TAB_BBS 9
#define PAGE_TAB_SERVICES 10
#define PAGE_TAB_FXO 11
#define PAGE_TAB_RADIUS 12
#define PAGE_TAB_SYSLOG 13
/* The Dreamcast tab is shown only while a port has that service. Whoever
 * knows the settings says so before a page is made (the settings pages by
 * themselves, the server for the others); defined in status.c. */
extern int page_consoles_tab;   /* a port uses the dreamcast or saturn service */
/* The box has an FXO line (the HT813): its dial-out modem gets a page, Modem
 * (FXO), and the page of the phone ports' modem is called Modem (FXS).
 * Set once at start (settings_set_fxo); defined in status.c. */
extern int page_fxo_tab;
/* The top of the left column on every page: the box's lamps and its lines
 * at a glance. Drawn by whoever knows the lines (status.c, status_side)
 * before a page is made; NULL draws nothing (the flash tools, the tests). */
extern void (*page_side)(sbuf_t *b);
/* the box's model as the header names it ("HT802"); NULL: not named */
extern const char *page_model;
/* the look the viewer chose with the switch in the header (its cookie,
 * httpd.c): 0 the browser's, 1 light, 2 dark; set before each page */
extern int page_theme;
/* a mark of the style sheet's text for its address (/ui.css?v=), so a
 * browser that keeps it fetches a changed one at once; set by httpd_init,
 * empty: the version stands in */
extern char page_mark[9];
/* The frame, laid out as a router's set-up pages: the name, the firmware
 * and the model at the top; a row of tabs, one per section; down the left
 * the lamps, the lines at a glance and the pages of this section, then
 * Refresh. A tab leads to its section's first page, so every page is two
 * links away with no script and no hover. */
static inline void page_top(sbuf_t *b, const char *title, const char *head, int active, const char *alone)
{
    static const struct { const char *href, *label; } tabs[] = {
        { "/", "Lines" }, { "/line", "Line Settings" }, { "/modem", "Modem Settings" }, { "/users", "Users" },
        { "/network", "Network" }, { "/system", "System" }, { "/firmware", "Firmware" },
        { "/calls", "Call Log" }, { "/dreamcast", "Consoles" }, { "/bbs", "BBS" },
        { "/services", "Numbers" }, { "/dialout", "Modem (FXO)" }, { "/radius", "RADIUS" },
        { "/syslog", "System Log" },
    };
    /* the sections and their pages, in the order they are shown; -1 ends a section */
    static const struct { const char *label; signed char tab[4]; } sections[] = {
        { "Status",         { 0, 7, PAGE_TAB_SYSLOG, -1 } },
        { "Phone Lines",    { 1, PAGE_TAB_FXO, -1 } },
        { "Modem",          { 2, -1 } },
        { "Users",          { 3, PAGE_TAB_RADIUS, -1 } },
        { "Services",       { PAGE_TAB_BBS, PAGE_TAB_SERVICES, PAGE_TAB_CONSOLES, -1 } },
        { "Administration", { 4, 5, PAGE_TAB_FIRMWARE, -1 } },
    };
    int s, k, here = -1;

    sb_puts(b, page_theme == 1 ? "<!DOCTYPE html>\n<html lang=\"en\" data-theme=\"light\">"
             : page_theme == 2 ? "<!DOCTYPE html>\n<html lang=\"en\" data-theme=\"dark\">" : "<!DOCTYPE html>\n<html lang=\"en\">");
    sb_puts(b, "<head><meta charset=\"utf-8\">\n");
    sb_puts(b, head);
    sb_puts(b, "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
               "<title>" PAGE_NAME " "); sb_puts(b, title);
    sb_puts(b, "</title>\n<link rel=\"stylesheet\" href=\"/ui.css?v="); sb_puts(b, page_mark[0] ? page_mark : V90D_VERSION);
    sb_puts(b, "\">\n<script src=\"/ui.js?v=" V90D_VERSION "\" defer></script>\n</head><body>\n");
    sb_puts(b,
               "<div class=\"fr\"><header><h1>" PAGE_LOGO PAGE_NAME "<small>Dial-up Access Server &middot; v90d</small></h1>"
               "<p>Firmware Version: <b>" V90D_VERSION "</b>");
    if (!alone) {
        sb_puts(b, "<br>");
        if (page_model) { sb_puts(b, "Model: <b>"); sb_puts(b, page_model); sb_puts(b, "</b> &middot; "); }
        sb_puts(b, "<a href=\"/logout\">Logout</a>");
    }
    {   /* the look: the browser's, or the one the switch below chose */
        static const char *const names[3] = { "Auto", "Light", "Dark" }, *const vals[3] = { "auto", "light", "dark" };
        const char *back = alone ? "/login" : tabs[active].href;
        int t;
        sb_puts(b, "<br>Theme: ");
        for (t = 0; t < 3; t++) {
            if (t) sb_puts(b, " &middot; ");
            if (t == page_theme) { sb_puts(b, "<b>"); sb_puts(b, names[t]); sb_puts(b, "</b>"); }
            else {
                sb_puts(b, "<a href=\"/theme?t="); sb_puts(b, vals[t]); sb_puts(b, "&amp;r="); sb_puts(b, back);
                sb_puts(b, "\">"); sb_puts(b, names[t]); sb_puts(b, "</a>");
            }
        }
    }
    sb_puts(b, "</p></header>\n<nav class=\"tb\">");
    if (alone) {
        sb_puts(b, "<b>"); sb_puts(b, alone); sb_puts(b, "</b></nav>\n<div class=\"cols\"><main>\n");
        return;
    }
    for (s = 0; s < (int)(sizeof sections / sizeof sections[0]); s++) {
        int first = -1;
        for (k = 0; k < 4 && sections[s].tab[k] >= 0; k++) {
            int i = sections[s].tab[k];
            if (i == PAGE_TAB_CONSOLES && !page_consoles_tab && i != active) continue;
            if (i == PAGE_TAB_FXO && !page_fxo_tab) continue;
            if (first < 0) first = i;
            if (i == active) here = s;
        }
        sb_puts(b, "<a"); if (here == s) sb_puts(b, " class=\"on\"");
        sb_puts(b, " href=\""); sb_puts(b, tabs[first].href); sb_puts(b, "\">");
        sb_puts(b, sections[s].label); sb_puts(b, "</a>");
    }
    sb_puts(b, "</nav>\n<div class=\"cols\"><aside>");
    if (page_side) page_side(b);
    if (here >= 0) {
        sb_puts(b, "<p>"); sb_puts(b, sections[here].label); sb_puts(b, "</p><nav>");
        for (k = 0; k < 4 && sections[here].tab[k] >= 0; k++) {
            int i = sections[here].tab[k];
            const char *label = i == 2 && page_fxo_tab ? "Modem (FXS)" : tabs[i].label;
            if (i == PAGE_TAB_CONSOLES && !page_consoles_tab && i != active) continue;
            if (i == PAGE_TAB_FXO && !page_fxo_tab) continue;
            if (i == active) { sb_puts(b, "<b>"); sb_puts(b, label); sb_puts(b, "</b>"); }
            else {
                sb_puts(b, "<a href=\""); sb_puts(b, tabs[i].href); sb_puts(b, "\">");
                sb_puts(b, label); sb_puts(b, "</a>");
            }
        }
        sb_puts(b, "</nav><a class=\"rf\" href=\""); sb_puts(b, tabs[active].href); sb_puts(b, "\">Refresh</a>");
    }
    sb_puts(b, "</aside><main>\n");
}

/* The pages' one script, served at /ui.js (the policy allows script from
 * the box only, none inline). It does three things, and without it every
 * page still works:
 * - an Add button that names a template (data-tpl) puts a copy of it into
 *   its table (data-rows), the IDX in its field names replaced by the next
 *   row number, up to data-max rows, without leaving the page. A browser
 *   without it posts the button: the page is saved and comes back with one
 *   more row (settings.h);
 * - a link marked data-pop opens the text it leads to in a window on the
 *   page, with Copy and Close, and Tab goes round inside it. Only the reply
 *   to the link followed last is used, and none once the window was closed
 *   (or Esc pressed). Without the script, or when the text cannot be had (a
 *   login that has ended), the link is followed as any other. Copy is the
 *   old execCommand: the clipboard's newer interface needs https;
 * - the page of calls (id="calls") is read again every 15 s, but not while
 *   such a window is open (without script the page does it itself). */
#define PAGE_JS \
    "(function(){\n" \
    "var d=document,pop=null,from=null,ask=0;\n" \
    "function add(e,b){\n" \
    " if(b.getAttribute('name')!=='add'||!b.getAttribute('data-tpl'))return;\n" \
    " var t=d.getElementById(b.getAttribute('data-tpl')),r=d.getElementById(b.getAttribute('data-rows'));\n" \
    " if(!t||!r||!t.innerHTML||!r.insertAdjacentHTML)return;\n" \
    " if(e.preventDefault)e.preventDefault();\n" \
    " var n=r.getElementsByTagName('tr').length,m=+b.getAttribute('data-max');\n" \
    " if(n<m){\n" \
    "  r.insertAdjacentHTML('beforeend',t.innerHTML.replace(/IDX/g,String(n)));\n" \
    "  var f=r.getElementsByTagName('tr')[n].getElementsByTagName('input')[0];if(f&&f.focus)f.focus();\n" \
    " }\n" \
    " if(n+1>=m)b.disabled=true;\n" \
    " return false;\n" \
    "}\n" \
    "function make(tag,cls,text,to){\n" \
    " var x=d.createElement(tag);if(cls)x.className=cls;\n" \
    " if(text)x.appendChild(d.createTextNode(text));to.appendChild(x);return x;\n" \
    "}\n" \
    "function button(text,to){\n" \
    " var x=d.createElement('input');x.type='button';x.value=text;to.appendChild(x);return x;\n" \
    "}\n" \
    "function close(){\n" \
    " ask++;\n" \
    " if(!pop)return;\n" \
    " d.body.removeChild(pop);pop=null;\n" \
    " if(from&&from.focus)from.focus();\n" \
    "}\n" \
    "function show(text){\n" \
    " close();\n" \
    " pop=make('div','ov','',d.body);\n" \
    " var w=make('div','pop','',pop);w.setAttribute('role','dialog');w.setAttribute('aria-modal','true');\n" \
    " w.setAttribute('aria-label','Call log');\n" \
    " make('h2','','Call log',w);\n" \
    " var t=make('textarea','','',w);t.readOnly=true;t.setAttribute('wrap','off');t.value=text;\n" \
    " var p=make('p','','',w),s=make('span','','',p),c=button('Copy',p),x=button('Close',p);x.className='no';\n" \
    " c.onclick=function(){\n" \
    "  var ok=false;t.focus();t.select();\n" \
    "  try{ok=d.execCommand('copy');}catch(e){}\n" \
    "  s.innerHTML='';s.appendChild(d.createTextNode(ok?'Copied':'Press Ctrl+C to copy'));\n" \
    " };\n" \
    " x.onclick=close;\n" \
    " pop.stops=[t,c,x];\n" \
    " pop.onclick=function(e){if((e||window.event).target===pop)close();};\n" \
    " x.focus();\n" \
    "}\n" \
    "function tab(e){\n" \
    " var f=pop.stops,n=f.length,i=0;\n" \
    " while(i<n&&f[i]!==d.activeElement)i++;\n" \
    " i=i<n?(i+(e.shiftKey?n-1:1))%n:(e.shiftKey?n-1:0);\n" \
    " e.preventDefault();f[i].focus();\n" \
    "}\n" \
    "function open(e,a){\n" \
    " if(a.getAttribute('data-pop')===null||!window.XMLHttpRequest)return;\n" \
    " if(e.button||e.ctrlKey||e.metaKey||e.shiftKey||e.altKey)return;\n" \
    " e.preventDefault();from=a;\n" \
    " var r=new XMLHttpRequest(),mine=++ask;\n" \
    " r.onreadystatechange=function(){\n" \
    "  if(r.readyState!==4||mine!==ask)return;\n" \
    "  if(r.status===200&&/^text\\/plain/.test(r.getResponseHeader('Content-Type')||''))show(r.responseText);\n" \
    "  else window.location.href=a.href;\n" \
    " };\n" \
    " r.open('GET',a.href,true);r.send();\n" \
    "}\n" \
    "if(d.addEventListener){\n" \
    " d.addEventListener('click',function(e){\n" \
    "  var b=e.target;if(!b||!b.getAttribute)return;\n" \
    "  if(b.tagName==='A')open(e,b);else add(e,b);\n" \
    " },false);\n" \
    " d.addEventListener('keydown',function(e){\n" \
    "  if(e.keyCode===27)close();else if(e.keyCode===9&&pop)tab(e);\n" \
    " },false);\n" \
    "}\n" \
    "function again(){\n" \
    " setTimeout(function(){\n" \
    "  if(!d.getElementById('calls'))return;\n" \
    "  if(pop)again();else window.location.reload();\n" \
    " },15000);\n" \
    "}\n" \
    "again();\n" \
    "})();\n"

#define PAGE_END \
    "</main></div>\n<footer>" PAGE_NAME " &middot; v90d firmware " V90D_VERSION "</footer></div>\n</body></html>\n"

#endif
