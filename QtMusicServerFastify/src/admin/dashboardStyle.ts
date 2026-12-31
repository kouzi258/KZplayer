export const dashboardStyle = String.raw`
* {box-sizing:border-box}
:root {
  color-scheme:light dark;
  --ink:light-dark(#282927,#f4f2e8);
  --muted:light-dark(#696a63,#aebdc5);
  --line:light-dark(#e7e3da,#314453);
  --paper:light-dark(#f8f6f0,#101c27);
  --panel:light-dark(#fffefa,#182834);
  --rail:light-dark(#fffdfa,#13222e);
  --accent:light-dark(#ad472a,#ffb878);
  --on-accent:light-dark(white,#38200e);
  --teal:light-dark(#216e65,#92e0cc);
  --red:light-dark(#aa3936,#ffafa5);
  --selected:color-mix(in srgb,var(--accent) 11%,var(--panel));
  --wash:color-mix(in srgb,var(--teal) 9%,var(--panel));
  --data:'Segoe UI','Microsoft YaHei UI',sans-serif;
  --heading:'Songti SC',SimSun,serif;
  --side:216px;
  --ease:cubic-bezier(.19,.77,.28,1);
}
:root[data-theme=light]{color-scheme:light}
:root[data-theme=dark]{color-scheme:dark}
body {margin:0;font:14px/1.55 var(--data);background:var(--paper);color:var(--ink);font-variant-numeric:tabular-nums}
button,input,textarea {font:inherit;color:inherit}
button,a {cursor:pointer;text-decoration:none;-webkit-tap-highlight-color:transparent}
button {
  border:1px solid transparent;border-radius:11px;font-weight:550;padding:10px 17px;background:var(--accent);
  color:var(--on-accent);display:inline-flex;gap:8px;align-items:center;justify-content:center;white-space:nowrap;
  transition:background-color .16s,box-shadow .18s,transform .23s var(--ease)
}
button:hover:not(:disabled){transform:translateY(-1px)}
button:active:not(:disabled){transform:scale(.97)}
button:disabled {opacity:.58;cursor:default}
button.primary:hover:not(:disabled),.search button[type=submit]:hover {
  background:color-mix(in srgb,var(--accent) 90%,var(--ink));
  box-shadow:0 6px 17px color-mix(in srgb,var(--accent) 19%,transparent)
}
.soft {background:var(--panel);color:var(--ink);border-color:var(--line)}
.soft:hover,nav a:hover {background:var(--selected);color:var(--accent)}
.link {background:transparent;padding:3px 0;color:var(--accent);font-size:13px}
.link:hover .ico,.task:hover>.ico {transform:translateX(3px)}
.danger {color:var(--red);background:color-mix(in srgb,var(--red) 8%,var(--panel))}
.danger:hover {border-color:currentColor}
[hidden]{display:none!important}
:focus-visible{outline:3px solid color-mix(in srgb,var(--teal) 67%,transparent);outline-offset:3px}
.ico {width:19px;height:19px;flex:none;vertical-align:middle;transition:transform .28s var(--ease)}
span[data-icon] {display:inline-flex}
small,p,label {color:var(--muted);font-size:13px;font-weight:400}
small {display:block}
h1,h2,h3,p {margin:0}
h1 {font:600 30px/1.36 var(--heading);letter-spacing:1px}
h2 {font-size:17px;font-weight:650}
h3 {font-size:16px}
aside {
  position:fixed;inset:0 auto 0 0;display:flex;flex-direction:column;overflow:auto;
  background:var(--rail);border-right:1px solid var(--line);width:var(--side);padding:31px 18px 24px
}
.brand,.authority,.server,.buttons,.song,.action,.controls {display:flex;align-items:center;gap:12px;min-width:0}
.brand {font:700 24px/1.15 Georgia,serif;letter-spacing:-1.1px;padding:0 10px}
.brand svg {width:45px;height:45px}
.brand small {font:12px var(--data);letter-spacing:2px;margin-top:4px}
nav {margin:43px 0 24px;display:grid;gap:6px}
nav a {
  display:flex;align-items:center;gap:13px;padding:13px 14px;border-radius:12px;
  font-weight:550;color:var(--muted);transition:color .18s,background-color .18s
}
nav a:hover .ico {transform:translateY(-2px) rotate(-5deg)}
nav a[aria-current] {color:var(--accent);background:var(--selected)}
nav em {font:600 12px/21px var(--data);background:var(--accent);color:var(--on-accent);margin-left:auto;padding:0 7px;border-radius:12px}
nav label {font-size:11px;padding:0 15px 7px;letter-spacing:2px}
nav label:not(:first-child){margin-top:24px}
.authority {margin-top:auto;border-top:1px solid var(--line);padding:22px 6px 0;font-size:13px;font-weight:600}
.authority small {font-size:12px}
.authority>span,.tile {width:38px;height:38px;display:grid;place-items:center;background:var(--wash);color:var(--teal);border-radius:12px;flex-shrink:0}
main {padding:0 clamp(22px,3.3vw,60px) 46px;margin-left:var(--side)}
header,#content,#warning {max-width:1440px;margin:auto}
header,.between,.panelHead {display:flex;align-items:center;justify-content:space-between;gap:12px}
header {height:76px;border-bottom:1px solid var(--line);margin-bottom:24px}
.server {gap:11px;font-size:14px;--signal:var(--muted)}
.server[data-state=online] {--signal:var(--teal)}
.server[data-state=error] {--signal:var(--red)}
.server strong {white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.server span {font-size:12px;color:var(--signal);white-space:nowrap}
.server i {width:8px;height:8px;border-radius:50%;background:var(--signal);box-shadow:0 0 0 4px color-mix(in srgb,var(--signal) 14%,transparent);flex:none}
.controls {gap:8px;flex:none}
.refresh,#theme {height:38px;padding:8px 12px;font-size:13px}
#theme {width:38px;padding:0}
#theme:hover .ico {transform:rotate(26deg)}
.refreshing .ico {animation:spin 1s linear infinite}
.title {margin-bottom:19px}
.title p {margin-top:4px}
.grid {display:grid;grid-template-columns:minmax(0,1.92fr) minmax(297px,1fr);gap:20px;align-items:stretch}
.panel,.hero {border-radius:19px;padding:22px 24px;min-width:0}
.panel {background:var(--panel);border:1px solid var(--line);box-shadow:0 4px 14px #25251e03}
.hero {
  --sky:light-dark(#f5a96d,#203652);--horizon:light-dark(#ffdfab,#7f7c8f);
  --sun:light-dark(#fff4c9,#ffdda3);--cloud:light-dark(#fff2cf,#eaba94);
  --far:light-dark(#daa27a,#536078);--ridge:light-dark(#877f68,#33485f);
  --near:light-dark(#3c6158,#1a3344);--pine:light-dark(#254a46,#0c2534);
  --water:light-dark(#91b1a3,#396179);--veil:light-dark(#ffe9ce,#1f3347);
  position:relative;overflow:hidden;isolation:isolate;display:flex;flex-direction:column;
  justify-content:space-between;min-height:284px;padding:28px 30px;background:var(--veil);
  color:light-dark(#432819,#fff3e2)
}
.lake {position:absolute;inset:0;width:100%;height:100%;z-index:-2}
.disc {
  width:43%;max-width:316px;max-height:94%;position:absolute;top:50%;right:3%;
  transform:translateY(-50%);filter:drop-shadow(1px 8px 6px #24181545);z-index:-1
}
.rings circle {transition:stroke-width .2s,opacity .2s}
.inspecting .rings circle:not(.lit) {opacity:.27}
.rings .lit {stroke-width:15}
.label-spin {transform-origin:center;animation:spin 5.2s linear infinite paused}
.hero:is(:hover,:focus-within,.scanning) .label-spin {animation-play-state:running}
.hero:is(:hover,:focus-within,.scanning) .ripples {animation:ripple 3.7s ease-in-out infinite alternate}
@keyframes ripple {to{transform:translateX(9px);opacity:.47}}
@keyframes spin {to{transform:rotate(360deg)}}
.artTitle {max-width:56%}
.big {font:600 clamp(40px,4.1vw,66px)/1.1 var(--data);letter-spacing:-.35px;margin:5px 0 13px;overflow-wrap:anywhere}
.big b {font:500 14px var(--data);letter-spacing:0;margin-left:8px;white-space:nowrap}
.hero p,.hero small {color:inherit}
.hero p {font-size:14px;font-weight:600}
.hero small {font-size:12px;margin-bottom:2px}
.numbers {
  display:flex;flex-wrap:wrap;align-self:flex-start;gap:7px 22px;margin-top:24px;padding:10px 15px;
  background:light-dark(#fff9eddb,#142437dc);backdrop-filter:blur(8px);border-radius:12px;max-width:57%
}
.numbers strong {font:600 19px/1.3 var(--data);overflow-wrap:anywhere}
.legend {display:flex;flex-wrap:wrap;align-items:center;gap:6px 11px}
.legend button {font:600 12px/1.6 var(--data);text-shadow:0 0 5px var(--veil);display:inline-flex;align-items:center;gap:5px;padding:2px;background:none;color:inherit;border-radius:6px}
.legend button:hover,.legend button:focus-visible {background:light-dark(#fff9,#11223488)}
.legend i {height:10px;width:10px;border-radius:50%;background:var(--dot);border:1px solid #5f452b42}
.panelHead {margin-bottom:16px}
.scan {display:flex;flex-direction:column;justify-content:space-between}
.ok,.badge {
  font-size:12px;color:var(--teal);padding:4px 9px;background:var(--wash);border-radius:7px;
  display:inline-block;white-space:nowrap
}
.badge {padding:3px 7px;font-size:11px;font-weight:650;letter-spacing:.25px}
.bad,.working {color:var(--accent);background:var(--selected)}
.scan .metric {font:600 28px var(--data)}
.scan p {overflow-wrap:anywhere}
progress {
  appearance:none;display:block;width:100%;height:7px;border:0;background:var(--line);margin:14px 0;
  border-radius:6px;overflow:hidden;accent-color:var(--teal)
}
progress::-webkit-progress-bar {background:transparent}
progress::-webkit-progress-value {background:var(--teal)}
progress:not([value]){
  background:linear-gradient(90deg,var(--line),var(--teal),var(--line));background-size:200%;
  animation:scan 1.3s linear infinite
}
@keyframes scan {to{background-position:200% 0}}
.stats {display:flex;margin-top:17px;gap:10px}
.stats>div {flex:1;min-width:0;overflow-wrap:anywhere}
.stats>div+div {padding-left:14px;border-left:1px solid var(--line)}
.stats b {font:600 20px var(--data)}
.stats small {font-size:12px}
.stack {display:grid;align-content:start;gap:20px;min-width:0}
.task {padding:14px 0;width:100%;display:flex;align-items:center;gap:13px;color:inherit}
.task+.task {border-top:1px solid var(--line)}
.task>.ico {color:var(--muted)}
.task:hover,.task:hover>.ico {color:var(--accent)}
.task:hover .tile .ico {transform:scale(1.12) rotate(-6deg)}
.task div:nth-child(2) {flex:1}
.task b {font:600 19px var(--data);overflow-wrap:anywhere}
.tile.blue {background:var(--paper);color:var(--muted)}
.tile.amber {background:var(--selected);color:var(--accent)}
.panel .task:nth-child(2) {padding-top:3px}
.panel .task:last-child {padding-bottom:2px}
.pair .panelHead {margin-bottom:6px}
.pair p {margin-bottom:20px}
.info {overflow-wrap:anywhere}
.data {display:grid;gap:3px;min-width:0}
.data strong,.data small {white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.line {
  display:grid;grid-template-columns:minmax(130px,1.8fr) minmax(64px,.5fr) minmax(80px,.65fr) minmax(86px,.7fr);
  gap:12px;align-items:center;padding:12px 0;position:relative;isolation:isolate
}
.line:not(.col):before {
  content:'';position:absolute;inset:3px 0;z-index:-1;border-radius:11px;
  background:var(--selected);box-shadow:8px 0 var(--selected),-8px 0 var(--selected);opacity:0;transition:opacity .2s
}
.line:not(.col):hover:before {opacity:1}
.line:hover .cover {transform:scale(1.06) rotate(-3deg)}
.recent .line {grid-template-columns:minmax(125px,1fr) 66px 85px}
.line:last-child {padding-bottom:8px}
.col {font-size:12px;color:var(--muted);padding:0 0 9px;border-bottom:1px solid var(--line)}
.line>span:last-child {text-align:right}
.line>span {font-size:13px;color:var(--muted);overflow-wrap:anywhere}
.cover {width:42px;height:42px;flex-shrink:0;border-radius:9px;transition:transform .32s var(--ease)}
.search {display:flex;gap:7px;margin-bottom:20px;align-items:center;position:relative}
.search>.ico {pointer-events:none;position:absolute;left:15px;color:var(--muted)}
.search input {flex:1;min-width:0;padding-left:44px}
input,textarea {border:1px solid var(--line);border-radius:11px;background:var(--paper);padding:11px 14px}
.pager {margin-top:18px;display:flex;align-items:center;justify-content:flex-end;gap:12px;flex-wrap:wrap}
.pager button,.buttons button {font-size:13px;padding:8px 12px}
.empty {padding:52px 10px;text-align:center}
.empty svg {display:block;width:36px;height:36px;margin:0 auto 15px;color:var(--teal)}
.action {padding:16px 0;justify-content:space-between;border-top:1px solid var(--line)}
.action:first-child {border-top:0;padding-top:0}
.action:last-child {padding-bottom:0}
.action .data {flex:1}
.buttons {gap:8px;flex-wrap:wrap}
.buttons .ico {width:15px;height:15px}
#toast,#warning {padding:13px 18px;background:var(--ink);color:var(--panel);border-radius:13px;overflow-wrap:anywhere}
#toast {position:fixed;z-index:4;bottom:28px;left:50%;transform:translateX(-50%);max-width:90vw;width:max-content;box-shadow:0 6px 20px #17285525}
#warning {background:var(--selected);color:var(--red);margin-bottom:18px}
dialog {
  border:none;border-radius:21px;padding:27px;width:min(440px,93vw);
  color:var(--ink);background:var(--panel);box-shadow:0 20px 80px #1c30483d
}
dialog[open] {animation:open .24s var(--ease)}
@keyframes open {from{opacity:.32;transform:translateY(6px) scale(.97)}}
dialog::backdrop {background:#111c2869;backdrop-filter:blur(5px)}
dialog p,.info p {margin:12px 0 18px;overflow-wrap:anywhere}
dialog textarea,audio {width:100%;margin-bottom:16px}
.end {display:flex;justify-content:flex-end;gap:10px}
code {display:block;word-break:break-all;background:var(--paper);border-radius:12px;font-size:14px;padding:14px;margin:7px 0 20px}
.pin {font:600 clamp(27px,9vw,43px) var(--data);text-align:center;letter-spacing:5px;color:var(--accent);margin:12px 0}
@media(max-width:1180px){
 :root {--side:178px}
 aside {padding:26px 13px}
 .brand {font-size:21px;padding:0 4px}
 .brand svg {width:38px}
 main {padding:0 24px 35px}
 .grid,.stack {gap:16px}
 .panel,.hero {padding:20px}
 .numbers {gap:8px 15px;padding:9px 12px}
 .numbers strong {font-size:16px}
}
@media(max-width:965px){
 .grid {grid-template-columns:minmax(0,1fr)}
 .panel.scan {gap:8px}
 .hero {min-height:245px}
 .numbers {gap:12px 20px}
 .stack {grid-template-columns:repeat(2,minmax(0,1fr))}
 .disc {right:4%}
}
@media(max-width:760px){
 aside {width:100%;position:static;padding:12px 15px 6px}
 .brand {padding-left:4px}
 .brand small,.authority,nav label,nav em {display:none}
 nav {display:grid;grid-template-columns:repeat(5,minmax(0,1fr));margin:9px 0 0;gap:3px}
 nav a {padding:9px 3px;font-size:12px;white-space:nowrap;justify-content:center;gap:5px}
 nav a .ico {width:17px}
 main {padding:0 15px 32px;margin:0}
 header {height:60px;margin-bottom:18px}
 .title {margin-bottom:15px}
 .title button {font-size:12px;padding:10px}
 .title p {font-size:12px}
 h1 {font-size:24px} h2{font-size:16px}
 .hero {min-height:222px}
 .numbers {gap:12px 18px}
 .numbers strong {font-size:16px}
 .panel,.hero {padding:17px;border-radius:16px}
 .line,.recent .line {grid-template-columns:minmax(0,1fr) 57px 72px;gap:6px}
 .line .extra {display:none}
 .song {gap:8px}
 .cover {width:34px;height:34px}
 .line>span {font-size:12px}
 .action {flex-wrap:wrap}
 .action .data {min-width:54%}
 .buttons {margin-left:auto}
 .server {gap:8px;padding-left:3px}
 .server strong {font-size:13px}
 .server span {display:none}
 .stack {grid-template-columns:minmax(0,1fr)}
 .brand svg {height:37px}
 .server .ico {width:16px}
 .refresh,#theme {height:34px}
 #theme {width:34px}
 .refresh {padding:7px 11px}
}
@media(max-width:540px){
 nav a {flex-direction:column;gap:4px;padding:8px 0;font-size:clamp(11px,3vw,12px)}
 nav a .ico {width:18px;height:18px}
 nav a[aria-current] {box-shadow:inset 0 -2px 0 var(--accent)}
 .line,.recent .line {grid-template-columns:minmax(0,1fr) 50px 60px}
 .line>span:nth-child(3) {text-align:right}
 .hero {min-height:235px}
 .artTitle {max-width:60%}
 .legend {gap:3px 5px}
 .legend button {font-size:11px}
 .disc {width:41%;right:2%;top:37%;max-height:55%}
 .numbers {max-width:100%;align-self:stretch;justify-content:space-between;gap:10px;margin-top:18px}
 .numbers small {font-size:11px}
 .search button {padding:10px 12px}
 .search>.ico {left:9px}
 .search input {padding:10px 7px 10px 32px;font-size:13px}
 .big {font-size:36px;margin-bottom:9px}
 .big b {font-size:12px}
 .stats>div+div {padding-left:11px}
}
@media(max-width:365px){
 .line,.recent .line {grid-template-columns:minmax(0,1fr) 50px}
 .line>span:nth-child(3) {display:none}
 .hero {padding:14px}
 .numbers {gap:6px}
 .numbers strong {font-size:14px}
 .title {gap:6px}
 dialog {padding:20px}
 .buttons {gap:4px}
 .buttons button {padding:8px 10px}
}
@media(prefers-reduced-motion:reduce){
 *,*::before,*::after {animation:none!important;transition:none!important;scroll-behavior:auto!important}
 .line:hover .cover,button:hover:not(:disabled),nav a:hover .ico,.task:hover .ico {transform:none}
}
`;
