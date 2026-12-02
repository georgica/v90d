/* v90d/cfg - what the pages share: the style sheet, the frame around the
 * content (banner with the name, the menu of sections with their pages, the
 * footer) and the one script, /ui.js (PAGE_JS). The web interface is called
 * Nestaliga. Nothing is fetched from elsewhere: the server's
 * Content-Security-Policy allows inline style and the box's own script, no
 * inline script; every page works without the script too. Written for this
 * project; light and dark follow the browser. */
#ifndef V90D_CFG_PAGE_H
#define V90D_CFG_PAGE_H
#include "sbuf.h"

#define PAGE_NAME "Nestaliga"

/* the firmware's version: one place, fw/VERSION, handed in by the Makefiles
 * that build what goes into an image */
#ifndef V90D_VERSION
#define V90D_VERSION "dev"
#endif

/* the address the image always answers on besides its LAN address, so that
 * a wrong Ethernet setting cannot lock anybody out (fw/rcS sets it up) */
#define PAGE_RESCUE_IP "169.254.90.1"

#define PAGE_CSS \
    "<style>" \
    ":root{color-scheme:light dark;--bg:#eef1f5;--pn:#fff;--fg:#1b2230;--mu:#657084;" \
    "--ln:#dfe3ea;--lb:#f6f7fa;--hd:#1f2a44;--ac:#e8a33d;--ok:#1d8a55;--er:#c0392b;" \
    "--sh:0 1px 3px rgba(20,30,50,.08)}" \
    "@media(prefers-color-scheme:dark){:root{--bg:#0f131a;--pn:#182030;--fg:#e4e8ef;" \
    "--mu:#9aa5b8;--ln:#273044;--lb:#1c2536;--hd:#0b1019;--ok:#2f9e69;--er:#ff7b6b;--sh:none}}" \
    "*{box-sizing:border-box}" \
    "body{margin:0;background:var(--bg);color:var(--fg);font:14px/1.45 system-ui,sans-serif}" \
    "header{background:var(--hd);color:#fff;border-bottom:3px solid var(--ac)}" \
    "header>div,main,footer{max-width:1000px;margin:0 auto;padding:0 16px}" \
    "h1{margin:0;padding:16px 0 12px;font-size:22px;letter-spacing:.18em;text-transform:uppercase}" \
    "h1 i{display:inline-block;width:10px;height:10px;border-radius:50%;background:var(--ac);" \
    "margin-right:10px}" \
    "h1 small{display:inline;margin-left:12px;font-size:12px;font-weight:400;letter-spacing:.04em;" \
    "text-transform:none;color:#c3cbda}" \
    "nav{display:flex;flex-wrap:wrap;gap:3px}" \
    "nav a,nav b{padding:8px 18px;font-size:12px;font-weight:700;letter-spacing:.08em;" \
    "text-transform:uppercase;text-decoration:none;border-radius:6px 6px 0 0}" \
    "nav a{color:#fff;background:rgba(255,255,255,.12)}" \
    "nav b{color:#1f2a44;background:var(--ac)}" \
    "nav .r{margin-left:auto;background:none;color:#c3cbda}" \
    "template{display:none}" \
    "input.def{position:absolute;left:-9999px;width:1px;height:1px;overflow:hidden}" \
    "nav .mn{position:relative;display:flex}" \
    "nav .mn>a.on{color:#1f2a44;background:var(--ac)}" \
    "nav .dd{display:none;position:absolute;top:100%;left:0;z-index:9;min-width:100%;" \
    "padding:4px 0;background:var(--hd);border:1px solid rgba(255,255,255,.15);border-radius:0 6px 6px 6px;" \
    "box-shadow:0 6px 16px rgba(0,0,0,.3)}" \
    "nav .mn:hover .dd,nav .mn:focus-within .dd{display:block}" \
    "nav .dd a,nav .dd b{display:block;white-space:nowrap;border-radius:0;background:none;" \
    "padding:7px 18px;color:#fff;letter-spacing:.04em}" \
    "nav .dd a:hover{background:rgba(255,255,255,.12)}" \
    "nav .dd b{color:var(--ac)}" \
    "main{padding-top:18px}" \
    "section,.k{background:var(--pn);border:1px solid var(--ln);border-radius:10px;" \
    "box-shadow:var(--sh);overflow:hidden}" \
    "section{margin-bottom:16px}" \
    "h2{margin:0;padding:11px 14px;font-size:12px;letter-spacing:.08em;text-transform:uppercase;" \
    "color:var(--mu);border-bottom:1px solid var(--ln)}" \
    "h2:before{content:'';display:inline-block;width:8px;height:8px;margin-right:8px;" \
    "border-radius:2px;background:var(--ac)}" \
    "table{border-collapse:collapse;width:100%}" \
    "th,td{padding:7px 14px;text-align:left;vertical-align:top;border-top:1px solid var(--ln)}" \
    "tr:first-child>*{border-top:0}" \
    "th{width:36%;background:var(--lb);color:var(--mu);font-weight:600}" \
    "td{font-variant-numeric:tabular-nums}" \
    ".g{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:0 16px}" \
    ".sw{margin:0 0 12px}.sw a,.sw b{display:inline-block;padding:5px 14px;border:1px solid var(--lb);border-radius:4px;font-size:13px;text-decoration:none}" \
    ".sw b{background:var(--ac);border-color:var(--ac);color:#fff}" \
    ".pg{display:flex;flex-wrap:wrap;align-items:center;gap:6px;padding:4px 14px 14px;margin:0}" \
    ".pg a,.pg b{min-width:36px;padding:5px 11px;text-align:center;border-color:var(--ln)}.pg span{color:var(--mu)}" \
    ".t{display:grid;grid-template-columns:repeat(auto-fit,minmax(170px,1fr));gap:12px;" \
    "margin-bottom:16px}" \
    ".k{padding:12px 14px;color:var(--mu)}" \
    ".k small{margin:0 0 4px;font-size:11px;font-weight:700;letter-spacing:.08em;" \
    "text-transform:uppercase}" \
    ".k b{font-size:22px;color:var(--fg);font-variant-numeric:tabular-nums}" \
    ".m{height:6px;margin-top:8px;border-radius:3px;background:var(--lb);overflow:hidden}" \
    ".m i{display:block;height:100%;border-radius:3px;background:var(--ac)}" \
    ".x{overflow-x:auto}.x th{width:auto;white-space:nowrap}" \
    ".hero{padding:16px;border-left:4px solid var(--ac)}" \
    ".b{display:inline-block;padding:3px 14px;border-radius:99px;font-size:12px;font-weight:700;" \
    "letter-spacing:.06em;text-transform:uppercase;background:var(--lb);color:var(--mu);" \
    "border:1px solid var(--ln)}" \
    ".s1,.s2,.s4{background:var(--ac);border-color:var(--ac);color:#1f2a44}" \
    ".s3{background:var(--ok);border-color:var(--ok);color:#fff}" \
    ".sum{margin:8px 0 0;font-size:18px;font-weight:600;color:var(--fg)}" \
    "input,select{font:inherit;color:var(--fg);background:var(--pn);border:1px solid var(--ln);" \
    "border-radius:6px;padding:5px 8px;max-width:100%}" \
    "input[type=submit]{padding:9px 30px;font-weight:700;letter-spacing:.08em;" \
    "text-transform:uppercase;background:var(--ac);border-color:var(--ac);color:#1f2a44;cursor:pointer}" \
    "small{display:block;margin-top:2px;color:var(--mu)}" \
    "label{margin-right:14px;white-space:nowrap}" \
    "p{margin:0 0 16px}section>p{margin:10px 14px;color:var(--mu)}" \
    "main>p{padding:10px 14px;background:var(--pn);border:1px solid var(--ln);" \
    "border-left:4px solid var(--ac);border-radius:6px}" \
    ".lg{max-width:440px;margin:6vh auto}" \
    "section>p.err{color:var(--er);font-weight:600}" \
    "section>p.act,section>form>p.act{margin:0;padding:12px 14px 14px;border-top:1px solid var(--ln);text-align:right}" \
    "footer{padding-bottom:20px;font-size:12px;color:var(--mu)}" \
    "</style>\n"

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
/* The Dreamcast tab is shown only while a port has that service. Whoever
 * knows the settings says so before a page is made (the settings pages by
 * themselves, the server for the others); defined in status.c. */
extern int page_consoles_tab;   /* a port uses the dreamcast or saturn service */
/* The box has an FXO line (the HT813): its dial-out modem gets a page, Modem
 * (FXO), and the page of the phone ports' modem is called Modem (FXS).
 * Set once at start (settings_set_fxo); defined in status.c. */
extern int page_fxo_tab;
/* The menu: a row of sections; each drops down its pages when the pointer
 * is over it (or a key has brought the focus into it), by CSS alone. The
 * section's own link leads to its first page, so a browser without that
 * (a period one, a touch screen) still gets everywhere. */
static inline void page_top(sbuf_t *b, const char *title, const char *head, int active, const char *alone)
{
    static const struct { const char *href, *label; } tabs[] = {
        { "/", "Dashboard" }, { "/line", "Line" }, { "/modem", "Modem" }, { "/users", "Users" },
        { "/network", "Network" }, { "/system", "System" }, { "/firmware", "Firmware" },
        { "/calls", "Calls" }, { "/dreamcast", "Consoles" }, { "/bbs", "BBS" },
        { "/services", "Numbers" }, { "/dialout", "Modem (FXO)" },
    };
    /* the sections and their pages, in the order they are shown; -1 ends a section */
    static const struct { const char *label; signed char tab[5]; } sections[] = {
        { "Status",   { 0, 7, -1 } },
        { "Phone",    { 1, 2, PAGE_TAB_FXO, 3, -1 } },
        { "Services", { PAGE_TAB_BBS, PAGE_TAB_SERVICES, PAGE_TAB_CONSOLES, -1 } },
        { "System",   { 4, 5, PAGE_TAB_FIRMWARE, -1 } },
    };
    int s, k;

    sb_puts(b, "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">\n");
    sb_puts(b, head);
    sb_puts(b, "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
               "<title>" PAGE_NAME " "); sb_puts(b, title);
    sb_puts(b, "</title>\n" PAGE_CSS "<script src=\"/ui.js?v=" V90D_VERSION "\" defer></script>\n</head><body>\n"
               "<header><div><h1><i></i>" PAGE_NAME "<small>dial-up server</small></h1>\n<nav>");
    if (alone) {
        sb_puts(b, "<b>"); sb_puts(b, alone); sb_puts(b, "</b>");
    } else {
        for (s = 0; s < (int)(sizeof sections / sizeof sections[0]); s++) {
            int first = -1, mine = 0;
            for (k = 0; k < 5 && sections[s].tab[k] >= 0; k++) {
                int i = sections[s].tab[k];
                if (i == PAGE_TAB_CONSOLES && !page_consoles_tab && i != active) continue;
                if (i == PAGE_TAB_FXO && !page_fxo_tab) continue;
                if (first < 0) first = i;
                if (i == active) mine = 1;
            }
            sb_puts(b, "<span class=\"mn\"><a"); if (mine) sb_puts(b, " class=\"on\"");
            sb_puts(b, " href=\""); sb_puts(b, tabs[first].href); sb_puts(b, "\">");
            sb_puts(b, sections[s].label); sb_puts(b, "</a><span class=\"dd\">");
            for (k = 0; k < 5 && sections[s].tab[k] >= 0; k++) {
                int i = sections[s].tab[k];
                const char *label = i == 2 && page_fxo_tab ? "Modem (FXS)" : tabs[i].label;
                if (i == PAGE_TAB_CONSOLES && !page_consoles_tab && i != active) continue;
                if (i == PAGE_TAB_FXO && !page_fxo_tab) continue;
                if (i == active) { sb_puts(b, "<b>"); sb_puts(b, label); sb_puts(b, "</b>"); }
                else {
                    sb_puts(b, "<a href=\""); sb_puts(b, tabs[i].href); sb_puts(b, "\">");
                    sb_puts(b, label); sb_puts(b, "</a>");
                }
            }
            sb_puts(b, "</span></span>");
        }
        sb_puts(b, "<a class=\"r\" href=\"/logout\">Log out</a>");
    }
    sb_puts(b, "</nav></div></header>\n<main>\n");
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
    "</main>\n<footer>" PAGE_NAME " &middot; v90d firmware " V90D_VERSION "</footer>\n</body></html>\n"

#endif
