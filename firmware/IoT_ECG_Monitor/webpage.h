#ifndef WEBPAGE_H
#define WEBPAGE_H

/*
  webpage.h - browser page for the live ECG trace.

  Served at "/". The sketch posts BPM, respiration, RR interval,
  and new waveform points to "/live". "y" is the filtered trace.
  "u" is the noisy trace. The trace scrolls as each batch arrives.
  The page does not use the internet. The data logger stores browser-timed
  vital-sign snapshots in this tab and exports a native Excel .xlsx workbook.
*/

#include <Arduino.h>

static const char PAGE[] PROGMEM = R"PAGE(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="theme-color" content="#f2f2f7">
<title>ECG</title>
<style>
:root{
  color-scheme:light;
  --bg:#f2f2f7;--card:#ffffff;--text:#1c1c1e;--muted:#8e8e93;--sep:rgba(60,60,67,.12);
  --green:#34c759;--red:#ff3b30;--blue:#007aff;--cyan:#32ade6;--lung:#ff8eae;--orange:#ff9500;--yellow:#ff9f0a;
  --scope:#fbfbfd;--grid:#ececf1;--grid-strong:#dedee4;--trace:#1f8f45;--glow:rgba(31,143,69,.16);
  --knob:#fff;--switch:#e9e9eb;--shadow:0 1px 2px rgba(0,0,0,.04),0 10px 28px rgba(0,0,0,.06);
  --pill:#fff;--dot-wait:#ff9f0a;
  --page-pad:clamp(10px,1.35vw,20px);--gap:clamp(8px,1.35vh,14px);
  --icon-h:clamp(48px,10vh,80px)
}
html[data-theme="night"]{
  color-scheme:dark;
  --bg:#000;--card:#1c1c1e;--text:#f2f2f7;--muted:#8e8e93;--sep:rgba(255,255,255,.1);
  --green:#30d158;--red:#ff453a;--blue:#0a84ff;--cyan:#64d2ff;--lung:#ffb3c9;--orange:#ff9f0a;--yellow:#ffd60a;
  --scope:#000;--grid:#13241c;--grid-strong:#1d3a2c;--trace:#30d158;--glow:rgba(48,209,88,.22);
  --knob:#fff;--switch:#39393d;--shadow:none;--pill:#2c2c2e;--dot-wait:#ffd60a
}
*{box-sizing:border-box}
html{margin:0;min-height:100%;background:var(--bg);color:var(--text)}
/* Fit the available browser viewport, not the physical panel's inch size.
   The middle row absorbs height changes; do not hide overflowing controls. */
body{
  margin:0;height:100vh;height:100dvh;min-height:500px;
  display:grid;grid-template-rows:auto minmax(0,1fr) auto auto;gap:var(--gap);
  font-family:-apple-system,BlinkMacSystemFont,"SF Pro Text","Segoe UI",system-ui,sans-serif;
  -webkit-font-smoothing:antialiased;
  padding:max(8px,env(safe-area-inset-top)) max(var(--page-pad),env(safe-area-inset-right))
    max(8px,env(safe-area-inset-bottom)) max(var(--page-pad),env(safe-area-inset-left))
}
header{display:grid;grid-template-columns:100px minmax(0,1fr) auto;align-items:center;gap:16px;min-width:0;height:clamp(64px,10vh,88px)}
.eyebrow{margin:0;color:var(--muted);font-size:12px;font-weight:650}
h1{margin:1px 0 0;font-size:clamp(28px,4.2vh,36px);line-height:1.05;font-weight:700;letter-spacing:-.03em}
.tools{display:flex;align-items:center;gap:14px;flex-wrap:nowrap}
.tool{display:flex;align-items:center;gap:10px;min-height:40px;color:var(--text);font-size:14px;font-weight:600;white-space:nowrap}
.switch{
  appearance:none;-webkit-appearance:none;width:51px;height:31px;border:0;border-radius:16px;
  background:var(--switch);position:relative;padding:0;flex:0 0 auto;cursor:pointer
}
.switch:after{
  content:"";position:absolute;top:2px;left:2px;width:27px;height:27px;border-radius:50%;background:var(--knob);
  box-shadow:0 3px 8px rgba(0,0,0,.15),0 1px 1px rgba(0,0,0,.06);transition:transform .22s ease
}
.switch.on{background:var(--green)}
.switch.night.on{background:var(--blue)}
.switch.on:after{transform:translateX(20px)}
.switch:focus-visible{outline:2px solid var(--blue);outline-offset:3px}
.pill{display:flex;align-items:center;gap:8px;min-height:32px;background:var(--pill);border:1px solid var(--sep);border-radius:999px;padding:6px 12px;font-size:13px;font-weight:650;white-space:nowrap}
.dot{width:8px;height:8px;border-radius:50%;background:var(--green);flex:0 0 auto}
.dot.wait{background:var(--dot-wait)}
.dot.off{background:var(--red)}
/* Errors occupy reserved header space and never move the waveform. */
.alert-slot{position:relative;min-width:0;height:100%}
.banner{position:absolute;inset:0;margin:0;background:var(--card);border:1px solid var(--sep);border-radius:12px;padding:8px 14px 8px 18px;overflow:auto;overflow-wrap:anywhere;scrollbar-width:thin}
.banner:before{content:"";position:absolute;left:7px;top:10px;bottom:10px;width:3px;border-radius:3px;background:var(--red)}
.banner-t{margin:0;color:var(--red);font-size:14px;line-height:1.3;font-weight:700;letter-spacing:-.01em}
.banner-b{margin:3px 0 0;color:var(--text);font-size:13px;line-height:1.3}
[hidden]{display:none !important}
main{display:grid;grid-template-columns:minmax(0,1fr) clamp(280px,25vw,370px);gap:var(--gap);min-width:0;min-height:0;align-items:stretch}
.card{background:var(--card);border:1px solid var(--sep);border-radius:18px;box-shadow:var(--shadow)}
.scope{display:grid;grid-template-rows:auto minmax(0,1fr) auto;padding:clamp(10px,1.65vh,16px);min-width:0;min-height:0}
.card-top{display:flex;justify-content:space-between;align-items:center;gap:12px;min-width:0;min-height:44px;padding:0 4px 6px}
.card-top>div:first-child{min-width:0;flex:1}
.card-top>.tool{flex:0 0 auto}
.k{display:flex;align-items:center;gap:8px;font-size:13px;font-weight:650;color:var(--muted)}
.ico{width:22px;height:22px;flex:0 0 auto;display:block}
/* Equal visible height, while preserving both original SVG silhouettes. */
.ico.lg{width:calc(var(--icon-h)*1.25);height:var(--icon-h)}
.ico.lung{width:calc(var(--icon-h)*1.05);height:var(--icon-h)}
.well{width:calc(var(--icon-h)*1.25);height:calc(var(--icon-h)*1.2);display:grid;place-items:center;flex:0 0 auto;background:transparent}
.hr .well{color:var(--red)}
.resp .well{color:var(--lung)}
.pair{display:flex;align-items:center;gap:clamp(10px,1.2vw,16px);width:100%;min-width:0}
.pair>div{min-width:0}
.pair .metric{margin-top:3px}
.beat{color:var(--red);transform-origin:center;animation:beat 1s ease-in-out infinite}
.breathe{color:var(--lung);transform-origin:center;animation:breathe 3.6s ease-in-out infinite}
@keyframes beat{0%,54%,100%{transform:scale(1)}12%{transform:scale(1.18)}24%{transform:scale(1)}40%{transform:scale(1.1)}}
@keyframes breathe{0%,100%{opacity:.32;transform:scale(.9)}50%{opacity:1;transform:scale(1)}}
.state{margin-top:2px;font-size:14px;font-weight:650;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
/* A separate sizing box keeps the canvas bitmap's intrinsic dimensions from
   forcing the CSS grid (and consequently the entire page) to grow. */
.plot-area{position:relative;min-width:0;min-height:0;border-radius:12px;background:var(--scope);overflow:hidden}
canvas{position:absolute;inset:0;width:100%;height:100%;background:var(--scope);border-radius:12px;display:block}
.hint{margin:6px 4px 0;color:var(--muted);font-size:12px;line-height:1.3;min-width:0}
.side{display:grid;grid-template-rows:minmax(0,1fr) minmax(0,1fr) minmax(0,.85fr) 20px;gap:var(--gap);min-width:0;min-height:0}
.stat{display:flex;flex-direction:column;justify-content:center;padding:clamp(8px,1.5vh,16px);position:relative;min-width:0;min-height:0;overflow:hidden}
.stat:before{content:"";position:absolute;left:0;top:14px;bottom:14px;width:3px;border-radius:0 3px 3px 0}
.hr:before{background:var(--red)}
.resp:before{background:var(--lung)}
.rr:before{background:var(--orange)}
.stat .k{letter-spacing:.06em;text-transform:uppercase;font-size:11px;font-weight:750}
.hr .k,.hr .u{color:var(--red)}
.resp .k,.resp .u{color:var(--lung)}
.rr .k{color:var(--orange)}
.metric{display:flex;align-items:baseline;gap:7px;margin-top:6px;white-space:nowrap}
.v{font-size:clamp(32px,6.5vh,58px);line-height:1;font-weight:700;letter-spacing:-.04em;font-variant-numeric:tabular-nums}
.u{font-size:14px;font-weight:700;color:var(--muted)}
.pop{animation:pop .35s ease}
@keyframes pop{from{opacity:.45;transform:translateY(-2px)}to{opacity:1;transform:none}}
.status{margin:0;min-width:0;height:20px;overflow:auto;color:var(--muted);font-size:12px;line-height:20px;padding:0 3px;white-space:nowrap;scrollbar-width:thin}
footer{min-width:0;margin:0;padding:0 2px;color:var(--muted);font-size:11px;line-height:14px}
/* Compact logger stays visible below the chart. Its message row is reserved,
   including while hidden, so Start/Stop/export messages do not resize the plot. */
.logger{display:grid;grid-template-rows:auto auto 18px;gap:7px;margin:0;padding:10px 14px;min-width:0}
.logger-top{display:flex;align-items:center;justify-content:space-between;gap:14px;min-width:0}
.logger-top>div:first-child{min-width:0}
.logger-title{display:flex;align-items:center;gap:8px;margin:0;font-size:17px;font-weight:700;letter-spacing:-.02em;white-space:nowrap}
.logger-title svg{color:var(--blue);width:21px;height:21px;flex:0 0 auto}
.logger-sub{margin:3px 0 0;color:var(--muted);font-size:12px;line-height:1.3}
.log-summary{display:flex;align-items:center;gap:14px;flex-wrap:nowrap;font-size:12px;color:var(--muted)}
.log-summary>span{white-space:nowrap}
.log-summary strong{font-variant-numeric:tabular-nums;color:var(--text);font-weight:650}
.log-badge{display:flex;align-items:center;gap:6px;color:var(--muted);font-size:12px;font-weight:650}
.log-dot{width:7px;height:7px;border-radius:50%;background:var(--muted);flex:0 0 auto}
.log-badge.recording{color:var(--red)}
.log-badge.recording .log-dot{background:var(--red);animation:log-pulse 1.4s ease-in-out infinite}
@keyframes log-pulse{0%,100%{opacity:1}50%{opacity:.35}}
.log-controls{display:flex;align-items:center;gap:8px;flex-wrap:nowrap;min-width:0;margin:0}
.log-field{display:flex;align-items:center;gap:9px;margin:0 6px 0 0;font-size:13px;font-weight:600;white-space:nowrap}
.log-select,.log-btn{font:inherit;font-size:13px;min-height:38px;border:1px solid var(--sep);border-radius:10px}
.log-select{min-width:88px;padding:8px 26px 8px 10px;background:var(--bg);color:var(--text);cursor:pointer}
.log-btn{display:inline-flex;justify-content:center;align-items:center;gap:6px;padding:8px 14px;background:var(--bg);color:var(--text);font-weight:650;cursor:pointer;white-space:nowrap;transition:opacity .15s}
.log-btn svg{width:15px;height:15px;flex:0 0 auto}
.log-btn.primary{background:var(--blue);border-color:var(--blue);color:#fff}
.log-btn.stop{color:var(--red)}
.log-btn.export{color:var(--blue)}
.log-btn.clear{color:var(--muted);margin-left:auto}
.log-btn:disabled,.log-select:disabled{opacity:.38;cursor:default}
.log-btn:not(:disabled):hover{opacity:.8}
.log-btn:focus-visible,.log-select:focus-visible{outline:2px solid var(--blue);outline-offset:3px}
.log-message{grid-row:3;margin:0;min-width:0;height:18px;overflow:auto;font-size:12px;line-height:18px;color:var(--muted);white-space:nowrap;scrollbar-width:thin}
.log-message.warn{color:var(--orange)}
@media(max-height:740px){
  .logger-sub{display:none}
  .logger{padding:9px 12px;gap:6px}
  .scope{padding:10px}
}
/* Tablets and narrow windows: three compact readings beneath the waveform. */
@media(max-width:899px){
  body{min-height:600px}
  header{grid-template-columns:80px minmax(0,1fr) auto;gap:10px}
  .tools{gap:10px}
  main{grid-template-columns:minmax(0,1fr);grid-template-rows:minmax(0,1fr) auto}
  .side{grid-template-columns:repeat(3,minmax(0,1fr));grid-template-rows:clamp(108px,16vh,150px) 18px;gap:6px var(--gap)}
  .stat{grid-row:1;padding:10px}
  .status{grid-column:1 / -1;grid-row:2;height:18px;line-height:18px}
  .side{--icon-h:clamp(42px,6.5vw,64px)}
  .pair{gap:8px}
  .v{font-size:clamp(30px,4.5vw,44px)}
  .u{font-size:12px}
  .stat .k{font-size:10px;letter-spacing:.03em}
  .log-summary{gap:10px}
  .logger-sub{display:none}
}
/* Phones: keep all readings and logger actions in the viewport, with equal
   icon heights. The error slot is always reserved, even when no error exists. */
@media(max-width:639px){
  :root{--page-pad:10px;--gap:8px}
  body{min-height:600px;padding-top:max(6px,env(safe-area-inset-top));padding-bottom:max(6px,env(safe-area-inset-bottom))}
  header{height:118px;grid-template-columns:minmax(0,1fr) auto;grid-template-rows:44px minmax(0,1fr);gap:6px 10px}
  h1{font-size:26px}
  .eyebrow{font-size:11px}
  .alert-slot{grid-column:1 / -1;grid-row:2}
  header>.tools{grid-column:2;grid-row:1}
  header .tools{gap:8px}
  header .tool{gap:7px;font-size:13px}
  header .pill{padding:5px 8px;font-size:12px}
  .banner{padding:6px 10px 6px 16px}
  .banner-t{font-size:12px}
  .banner-b{font-size:12px;line-height:1.3}
  .scope{padding:8px}
  .card{border-radius:14px}
  .card-top{gap:8px;min-height:40px;padding:0 2px 5px}
  .card-top .tool{font-size:12px;gap:6px;min-height:35px}
  .card-top .k{font-size:11px}
  .state{font-size:12px}
  .hint{font-size:10px;line-height:13px;margin:4px 2px 0}
  .side{--icon-h:42px;grid-template-rows:126px 16px;gap:5px 6px}
  .stat{padding:7px 5px;align-items:center}
  .pair{flex-direction:column;gap:3px}
  .pair>div{width:100%}
  .stat .k{justify-content:center;font-size:9px;letter-spacing:.025em;gap:4px}
  .stat .metric{justify-content:center;gap:4px;margin-top:4px}
  .v{font-size:30px}
  .u{font-size:11px}
  .rr>.k{flex-direction:column;gap:6px}
  .rr>.k .ico{width:30px;height:30px;margin-bottom:9px}
  .status{height:16px;line-height:16px;font-size:11px}
  .logger{padding:9px 10px;gap:6px;grid-template-rows:auto auto 16px}
  .logger-top{flex-wrap:wrap;gap:5px 8px}
  .logger-title{font-size:15px;gap:6px}
  .logger-title svg{width:18px;height:18px}
  .log-summary{width:100%;justify-content:space-between;gap:6px;font-size:11px}
  .log-badge{font-size:11px}
  .log-controls{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:6px}
  .log-field{grid-column:1 / -1;justify-content:space-between;margin:0;font-size:12px}
  .log-select{min-width:120px;font-size:13px}
  .log-btn{gap:4px;padding:8px 4px;font-size:12px;min-width:0}
  .log-btn svg{width:12px;height:12px}
  .log-btn.clear{margin-left:0}
  .log-btn.export{font-size:11px;gap:3px}
  .log-message{height:16px;line-height:16px;font-size:11px}
  footer{font-size:10px;line-height:12px}
}
@media(max-width:639px) and (max-height:720px){
  :root{--gap:6px}
  header{height:110px}
  .side{--icon-h:34px;grid-template-rows:106px 16px;gap:4px 6px}
  .v{font-size:26px}
  .rr>.k .ico{width:26px;height:26px;margin-bottom:3px}
  .logger{padding:7px 8px;gap:5px}
}
/* Short landscape windows get a compact side panel instead of a tall stack. */
@media(min-width:640px) and (max-height:540px){
  :root{--gap:6px;--page-pad:10px;--icon-h:32px}
  body{min-height:360px;padding-top:max(5px,env(safe-area-inset-top));padding-bottom:max(5px,env(safe-area-inset-bottom))}
  header{height:58px;grid-template-columns:70px minmax(0,1fr) auto;gap:10px}
  h1{font-size:25px}
  .eyebrow{font-size:11px}
  .banner{padding:5px 10px 5px 16px}
  .banner-t{font-size:12px}
  .banner-b{font-size:11px;line-height:1.25}
  .tools{gap:8px}
  .tool{font-size:12px;min-height:34px;gap:6px}
  .pill{font-size:11px;padding:5px 8px}
  main{grid-template-columns:minmax(0,1fr) 230px;grid-template-rows:minmax(0,1fr)}
  .scope{padding:7px}
  .card-top{min-height:36px;padding-bottom:4px}
  .card-top .k{font-size:10px}
  .state{font-size:12px}
  .hint{font-size:10px;line-height:12px;margin-top:3px}
  .side{--icon-h:32px;grid-template-columns:minmax(0,1fr);grid-template-rows:minmax(0,1fr) minmax(0,1fr) minmax(0,.9fr) 14px;gap:5px}
  .stat{grid-row:auto;padding:6px 10px}
  .pair{gap:10px}
  .stat .k{font-size:9px}
  .v{font-size:28px}
  .u{font-size:11px}
  .metric{margin-top:2px;gap:5px}
  .rr{flex-direction:row;align-items:center;justify-content:space-between;gap:8px}
  .rr .k{max-width:88px;gap:5px;line-height:1.2}
  .rr .ico{width:20px;height:20px}
  .rr .metric{margin:0}
  .status{grid-column:auto;grid-row:auto;height:14px;line-height:14px;font-size:10px}
  .logger{padding:6px 10px;gap:4px;grid-template-rows:auto auto 15px}
  .logger-title{font-size:14px}
  .logger-title svg{width:18px;height:18px}
  .log-summary,.log-badge{font-size:11px}
  .log-field{font-size:12px}
  .log-btn,.log-select{min-height:34px;padding-top:6px;padding-bottom:6px;font-size:12px}
  .log-message{height:15px;line-height:15px;font-size:11px}
  footer{font-size:10px;line-height:12px}
}
/* At extreme zoom / tiny windows, allow natural scrolling rather than hide
   data or shrink interactive targets indefinitely. */
@media(max-width:359px){
  :root{--page-pad:7px}
  .tools{gap:5px}
  .log-btn{font-size:11px;gap:3px}
  .log-btn.export{font-size:10px}
  .log-btn.export svg{display:none}
  .stat .k{font-size:8px}
}
@media(prefers-reduced-motion:reduce){
  .beat,.breathe,.pop,.log-badge.recording .log-dot{animation:none}
  .switch:after{transition:none}
}
</style>
</head>
<body>
<script>
(function(){
  var t="day";
  try{
    t=localStorage.getItem("ecg-theme");
    if(t!=="night"&&t!=="day") t=matchMedia("(prefers-color-scheme: dark)").matches?"night":"day";
  }catch(e){
    t=matchMedia("(prefers-color-scheme: dark)").matches?"night":"day";
  }
  document.documentElement.setAttribute("data-theme", t);
  var meta=document.querySelector('meta[name="theme-color"]');
  if(meta) meta.setAttribute("content", t==="night"?"#000000":"#f2f2f7");
})();
</script>
<header>
  <div>
    <p class="eyebrow">Lead II</p>
    <h1>ECG</h1>
  </div>
  <div class="alert-slot">
    <section class="banner" id="alert" role="alert" aria-atomic="true" hidden>
      <div class="banner-t" id="alertTitle"></div>
      <p class="banner-b" id="alertBody"></p>
    </section>
  </div>
  <div class="tools">
    <div class="tool"><span>Night</span><button type="button" class="switch night" id="themeBtn" aria-label="Night mode" aria-pressed="false"></button></div>
    <div class="pill"><span class="dot wait" id="dot"></span><span id="pill">Wait</span></div>
  </div>
</header>
<main>
  <section class="card scope">
    <div class="card-top">
      <div>
        <div class="k">Waveform</div>
        <div class="state" id="ecgState">Waiting</div>
      </div>
      <div class="tool"><span id="filterName">Apply filter</span><button type="button" class="switch on" id="filterBtn" aria-label="Apply filter" aria-pressed="true"></button></div>
    </div>
    <div class="plot-area"><canvas id="ecg"></canvas></div>
    <p class="hint" id="filterHint">Smooth trace. Notch and low-pass are applied.</p>
  </section>
  <aside class="side">
    <article class="card stat hr"><div class="pair"><span class="well"><svg class="ico lg beat" viewBox="2 4.4 20 16.2" aria-hidden="true"><path fill="currentColor" d="M12 20.4S5.1 16.1 2.9 12.2C1.4 9.4 2.1 5.8 5.2 4.8c2.1-.7 4 .2 5.1 2L12 8.8l1.7-2c1.1-1.8 3-2.7 5.1-2 3.1 1 3.8 4.6 2.3 7.4-2.2 3.9-9.1 8.2-9.1 8.2z"/></svg></span><div><div class="k">Heart rate</div><div class="metric"><span class="v" id="bpm">--</span><span class="u">BPM</span></div></div></div></article>
    <article class="card stat resp"><div class="pair"><span class="well"><svg class="ico lung breathe" viewBox="0 0 100 94" aria-hidden="true"><path fill="currentColor" d="M50 0C47.2 0 45 2.8 45 6.5C45 10.5 46 15 46 20C46 25.4 45.6 29.4 42.8 32.8C41.5 34.5 40 35.7 40.5 32.6C41.6 24.8 41.6 14.3 39.8 11.1C37.6 7.2 31.3 7.1 27.5 9.1C22.4 11.6 16.5 19.1 11.4 27C3.9 38.8 0 51 0 62.2C0 72.5 2.1 85.6 6.4 91.1C9.6 95.3 13.4 91.3 17.7 86.3C23.9 79.2 29.1 80.6 34.2 79.3C40.7 77.7 44.4 74.1 45.2 68.2C46 61.7 43 50.8 43 42.2C43 38.8 46 35.7 50 35.7C54 35.7 57 38.8 57 42.2C57 50.8 54 61.7 54.8 68.2C55.6 74.1 59.3 77.7 65.8 79.3C70.9 80.6 76.1 79.2 82.3 86.3C86.6 91.3 90.4 95.3 93.6 91.1C97.9 85.6 100 72.5 100 62.2C100 51 96.1 38.8 88.6 27C83.5 19.1 77.6 11.6 72.5 9.1C68.7 7.1 62.4 7.2 60.2 11.1C58.4 14.3 58.4 24.8 59.5 32.6C60 35.7 58.5 34.5 57.2 32.8C54.4 29.4 54 25.4 54 20C54 15 55 10.5 55 6.5C55 2.8 52.8 0 50 0Z"/></svg></span><div><div class="k">Respiration</div><div class="metric"><span class="v" id="rpm">--</span><span class="u">RPM</span></div></div></div></article>
    <article class="card stat rr"><div class="k"><svg class="ico" viewBox="0 0 24 24" aria-hidden="true"><path fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" d="M2 13h4.2l1.7-7 2.7 11 1.9-6H22"/><path fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" d="M4 18.2h16M4 16.2v4M20 16.2v4"/></svg>RR interval</div><div class="metric"><span class="v" id="rr">--</span><span class="u">ms</span></div></article>
    <p class="status" id="status">Waiting for the monitor.</p>
  </aside>
</main>
<section class="card logger" aria-labelledby="loggerTitle">
  <div class="logger-top">
    <div>
      <h2 class="logger-title" id="loggerTitle"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"/><path d="M14 2v6h6M8 13h8M8 17h8"/></svg>Data logger</h2>
      <p class="logger-sub">Heart rate, respiration and RR interval &middot; Excel export</p>
    </div>
    <div class="log-summary">
      <span class="log-badge" id="logBadge"><span class="log-dot"></span><span id="logState">Ready</span></span>
      <span><strong id="logCount">0</strong> rows</span>
      <span><strong id="logElapsed">00:00:00</strong> elapsed</span>
    </div>
  </div>
  <div class="log-controls">
    <label class="log-field" for="logInterval">Log every
      <select class="log-select" id="logInterval">
        <option value="100">0.1 s</option><option value="200">0.2 s</option>
        <option value="500">0.5 s</option><option value="1000" selected>1 s</option>
        <option value="2000">2 s</option><option value="3000">3 s</option>
        <option value="5000">5 s</option><option value="10000">10 s</option>
      </select>
    </label>
    <button class="log-btn primary" type="button" id="logStart"><svg viewBox="0 0 16 16" aria-hidden="true"><path fill="currentColor" d="M4 2.5v11L13 8z"/></svg><span id="logStartLabel">Start</span></button>
    <button class="log-btn stop" type="button" id="logStop" disabled><svg viewBox="0 0 16 16" aria-hidden="true"><rect x="3" y="3" width="10" height="10" rx="2" fill="currentColor"/></svg>Stop</button>
    <button class="log-btn export" type="button" id="logExport" disabled><svg viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M10 2v10m-4-4 4 4 4-4M3 13v4h14v-4"/></svg>Export Excel</button>
    <button class="log-btn clear" type="button" id="logClear" disabled>Clear</button>
  </div>
  <p class="log-message" id="logMessage" role="status" aria-live="polite" hidden></p>
</section>
<footer>Prototype display for the bench. Not a medical device.</footer>
<script>
const cvs=document.getElementById("ecg");
const ctx=cvs.getContext("2d");
const themeBtn=document.getElementById("themeBtn");
const filterBtn=document.getElementById("filterBtn");
const CAP=480;
let smooth=[], noisy=[];
let epoch=0, seq=0, plotH=170, lastEcg="Waiting";
let colors={};
let night=document.documentElement.getAttribute("data-theme")==="night";
let filterOn=true;
try{filterOn=localStorage.getItem("ecg-filter")!=="0";}catch(e){}
function css(name){return getComputedStyle(document.documentElement).getPropertyValue(name).trim();}
function readColors(){
  colors={
    scope:css("--scope")||"#000",
    grid:css("--grid")||"#222",
    strong:css("--grid-strong")||"#333",
    trace:css("--trace")||"#30d158",
    glow:css("--glow")||"rgba(48,209,88,.2)"
  };
}
function setNum(id,v){
  const el=document.getElementById(id);
  const text=v>0?String(v):"--";
  if(el.textContent!==text){el.textContent=text;el.classList.remove("pop");void el.offsetWidth;el.classList.add("pop");}
}
function pace(el, perMin, fallback){
  if(!el) return;
  const sec=perMin>0?60/perMin:fallback;
  const text=sec.toFixed(2)+"s";
  if(el.dataset.pace===text) return;
  el.dataset.pace=text;
  el.style.animationDuration=text;
}
function paintMode(){
  document.documentElement.setAttribute("data-theme", night?"night":"day");
  const meta=document.querySelector('meta[name="theme-color"]');
  if(meta) meta.setAttribute("content", night?"#000000":"#f2f2f7");
  themeBtn.classList.toggle("on", night);
  themeBtn.setAttribute("aria-pressed", night?"true":"false");
  filterBtn.classList.toggle("on", filterOn);
  filterBtn.setAttribute("aria-pressed", filterOn?"true":"false");
  document.getElementById("filterName").textContent=filterOn?"Apply filter":"Filter off";
  document.getElementById("filterHint").textContent=filterOn
    ?"Smooth trace. Notch and low-pass are applied."
    :"Noisy trace. The filter is off, so hum and noise stay visible.";
  document.getElementById("ecgState").textContent=(filterOn?"Filtered":"Noisy")+"  ·  "+lastEcg;
  readColors();
}
function draw(){
  const samples=filterOn?smooth:noisy;
  const rect=cvs.getBoundingClientRect();
  const dpr=window.devicePixelRatio||1;
  const w=Math.max(1,Math.floor(rect.width*dpr));
  const h=Math.max(1,Math.floor(rect.height*dpr));
  if(cvs.width!==w||cvs.height!==h){cvs.width=w;cvs.height=h;}
  ctx.fillStyle=colors.scope||"#000";
  ctx.fillRect(0,0,w,h);
  ctx.lineWidth=1;
  const step=Math.max(10,Math.floor(w/32));
  for(let x=0;x<w;x+=step){
    ctx.strokeStyle=(Math.round(x/step)%5===0)?colors.strong:colors.grid;
    ctx.beginPath();ctx.moveTo(x+0.5,0);ctx.lineTo(x+0.5,h);ctx.stroke();
  }
  const ystep=Math.max(10,Math.floor(h/12));
  for(let y=0;y<h;y+=ystep){
    ctx.strokeStyle=(Math.round(y/ystep)%5===0)?colors.strong:colors.grid;
    ctx.beginPath();ctx.moveTo(0,y+0.5);ctx.lineTo(w,y+0.5);ctx.stroke();
  }
  const n=samples.length;
  if(n<2)return;
  function stroke(width,color){
    ctx.beginPath();
    ctx.lineWidth=width;
    ctx.strokeStyle=color;
    ctx.lineJoin="round";
    ctx.lineCap="round";
    let pen=false;
    for(let i=0;i<n;i++){
      const y=samples[i];
      const x=(CAP-n+i)*(w-1)/(CAP-1);
      if(y==null){pen=false;continue;}
      const py=4+(y/plotH)*(h-8);
      if(!pen){ctx.moveTo(x,py);pen=true;}
      else ctx.lineTo(x,py);
    }
    ctx.stroke();
  }
  if(filterOn){
    stroke(Math.max(4,dpr*4), colors.glow);
    stroke(Math.max(1.5,dpr*1.45), colors.trace);
  }else{
    stroke(Math.max(1.05,dpr*1.05), colors.trace);
  }
  const last=samples[n-1];
  if(last!=null){
    const x=(CAP-1)*(w-1)/(CAP-1);
    const py=4+(last/plotH)*(h-8);
    ctx.fillStyle=colors.trace;
    ctx.beginPath();ctx.arc(x,py,Math.max(2.2,dpr*2),0,6.2832);ctx.fill();
  }
}
function save(key,value){try{localStorage.setItem(key,value);}catch(e){}}
themeBtn.addEventListener("click",function(){
  night=!night;
  save("ecg-theme", night?"night":"day");
  paintMode();
  draw();
});
filterBtn.addEventListener("click",function(){
  filterOn=!filterOn;
  save("ecg-filter", filterOn?"1":"0");
  paintMode();
  draw();
});
readColors();
paintMode();
function showMonitorError(title,detail){
  const alertEl=document.getElementById("alert");
  const titleEl=document.getElementById("alertTitle");
  const bodyEl=document.getElementById("alertBody");
  const active=Boolean(title||detail);
  // Change text only when needed, avoiding repeated screen-reader alerts.
  if(titleEl.textContent!==title) titleEl.textContent=title;
  if(bodyEl.textContent!==detail) bodyEl.textContent=detail;
  alertEl.hidden=!active;
  // Preserve the side panel's height while the error is shown in the header.
  document.getElementById("status").style.visibility=active?"hidden":"visible";
}
async function tick(){
  const controller=new AbortController();
  const timeout=setTimeout(()=>controller.abort(),2000);
  try{
    const r=await fetch("/live?ep="+epoch+"&seq="+seq,{cache:"no-store",signal:controller.signal});
    if(!r.ok) throw new Error("Monitor HTTP "+r.status);
    const d=await r.json();
    acceptLive(d);
    if(d.reset){smooth=[];noisy=[];}
    plotH=d.h||plotH;
    epoch=d.ep;
    if(Array.isArray(d.y)){
      const raw=Array.isArray(d.u)?d.u:[];
      for(let i=0;i<d.y.length;i++){
        smooth.push(d.y[i]===null?null:d.y[i]);
        const sample=i<raw.length?raw[i]:d.y[i];
        noisy.push(sample===null?null:sample);
      }
      while(smooth.length>CAP){smooth.shift();noisy.shift();}
    }
    seq=d.seq;
    setNum("bpm",d.bpm);
    setNum("rpm",d.rpm);
    setNum("rr",d.rr);
    pace(document.querySelector(".beat"), d.bpm, 1);
    pace(document.querySelector(".breathe"), d.rpm, 3.6);
    lastEcg=d.ecg||"Waiting";
    document.getElementById("ecgState").textContent=(filterOn?"Filtered":"Noisy")+"  ·  "+lastEcg;
    const problem=typeof d.fix==="string"&&d.fix.trim().length>0;
    showMonitorError(problem?(d.note||"Check the monitor"):"",problem?d.fix:"");
    if(!problem) document.getElementById("status").textContent=d.note||"";
    const dot=document.getElementById("dot");
    const pill=document.getElementById("pill");
    if(d.ok&&problem){dot.className="dot wait";pill.textContent="Resp";}
    else if(d.ok){dot.className="dot";pill.textContent="Live";}
    else if(d.leads){dot.className="dot off";pill.textContent="Leads off";}
    else if(problem){dot.className="dot off";pill.textContent="Fix";}
    else{dot.className="dot wait";pill.textContent="Wait";}
    draw();
  }catch(e){
    liveOnline=false;
    document.getElementById("dot").className="dot off";
    document.getElementById("pill").textContent="Offline";
    showMonitorError("MONITOR OFFLINE","Connection lost. Check Wi-Fi and monitor power.");
  }
  clearTimeout(timeout);
  setTimeout(tick,80);
}
// Logger records the existing /live metrics, not the 500-SPS ECG waveform.
// Deadlines use a monotonic clock; rows contain actual browser timestamps.
// Missed deadlines are counted, never backfilled with invented measurements.
const logInterval=document.getElementById("logInterval");
const logStartBtn=document.getElementById("logStart");
const logStopBtn=document.getElementById("logStop");
const logExportBtn=document.getElementById("logExport");
const logClearBtn=document.getElementById("logClear");
const LOG_LIMIT=100000, LOG_FRESH_MS=1000;
const LOG_PERIODS=[100,200,500,1000,2000,3000,5000,10000];
let logRows=[], logRuns=[], logRunning=false, logTimer=0;
let logPeriod=1000, logOrigin=0, logStartWall=0, logStopAt=0, logNext=0;
let logUsedId=-1, logExported=0, logMissed=0, logBusy=false;
let liveLatest=null, liveId=0, liveOnline=false;
try{
  const saved=Number(localStorage.getItem("ecg-log-interval"));
  if(LOG_PERIODS.includes(saved)) logInterval.value=String(saved);
}catch(e){}
function acceptLive(d){
  if(!d || typeof d!=="object" ||
     ![d.bpm,d.rpm,d.rr].every(v=>typeof v==="number"&&Number.isFinite(v)))
    throw new Error("Invalid monitor response");
  liveLatest={id:++liveId,at:performance.now(),wall:Date.now(),
    bpm:d.bpm,rpm:d.rpm,rr:d.rr,ok:d.ok===1||d.ok===true,
    leads:d.leads===1||d.leads===true,ecg:String(d.ecg||"UNKNOWN"),
    resp:String(d.resp||"UNKNOWN"),ip:String(d.ip||"")};
  liveOnline=true;
}
function logMessage(message,warn=false){
  const el=document.getElementById("logMessage");
  if(el.textContent!==message) el.textContent=message;
  el.classList.toggle("warn",warn);
  el.hidden=!message;
}
function elapsedLabel(ms){
  const s=Math.max(0,Math.floor(ms/1000));
  return [Math.floor(s/3600),Math.floor(s/60)%60,s%60].map(v=>String(v).padStart(2,"0")).join(":");
}
function refreshLogger(){
  logStartBtn.disabled=logRunning||logBusy||logRows.length>=LOG_LIMIT;
  logStopBtn.disabled=!logRunning;
  logExportBtn.disabled=!logRows.length||logBusy;
  logClearBtn.disabled=logRunning||!logRows.length||logBusy;
  logInterval.disabled=logRunning||logBusy;
  document.getElementById("logStartLabel").textContent=logRuns.length?"Resume":"Start";
  document.getElementById("logBadge").classList.toggle("recording",logRunning);
  document.getElementById("logState").textContent=logRunning?"Recording":logRows.length?"Stopped":"Ready";
  document.getElementById("logCount").textContent=logRows.length.toLocaleString();
  document.getElementById("logElapsed").textContent=elapsedLabel(logRuns.length?((logRunning?performance.now():logStopAt)-logOrigin):0);
}
function stopLogger(message){
  if(!logRunning) return;
  logRunning=false;
  clearTimeout(logTimer);
  logTimer=0;
  logStopAt=performance.now();
  logRuns[logRuns.length-1].stop=Date.now();
  logMessage(message||"Stopped. Export your log, or press Resume to append more rows.",!!message);
  refreshLogger();
}
function captureLog(now,missed){
  const d=liveLatest;
  const age=d?Math.max(0,now-d.at):null;
  let bpm=null,rpm=null,rr=null,status="WAITING";
  let ecg=d?d.ecg:"UNKNOWN",resp=d?d.resp:"UNKNOWN";
  if(!liveOnline){status=d?"OFFLINE":"WAITING";ecg=resp=status;}
  else if(!d||age>LOG_FRESH_MS){status="STALE";ecg=resp="STALE";}
  else if(d.id===logUsedId){status="NO_NEW_UPDATE";}
  else if(d.leads){status="LEADS_OFF";}
  else if(!d.ok){status="NOT_READY";}
  else{
    const ecgReady=d.ecg.toUpperCase()==="READY";
    const respReady=d.resp.toUpperCase()==="READY";
    bpm=ecgReady&&d.bpm>0?d.bpm:null;
    rr=ecgReady&&d.rr>0?d.rr:null;
    rpm=respReady&&d.rpm>0?d.rpm:null;
    status=bpm!==null&&rpm!==null&&rr!==null?"LIVE":
      bpm!==null||rpm!==null||rr!==null?"PARTIAL":"UNAVAILABLE";
  }
  if(d) logUsedId=d.id;
  const wall=Date.now();
  logRows.push({wall,offset:new Date(wall).getTimezoneOffset(),elapsed:(now-logOrigin)/1000,
    bpm,rpm,rr,status,ecg,resp,period:logPeriod/1000,
    age:age===null?null:Math.round(age),missed,session:logRuns.length});
  logMissed+=missed;
  if(status==="LIVE"&&!missed){
    logMessage("Recording every "+(logPeriod/1000)+" s. "+
      (logMissed?logMissed+" missed interval(s) marked in the export.":"You can export without stopping."));
  }else{
    const note=status==="LIVE"?"Timing delay":status.replace(/_/g," ").toLowerCase();
    logMessage("Recording: "+note+". Unavailable readings stay blank; timing gaps are marked.",true);
  }
}
function logTick(){
  if(!logRunning) return;
  if(document.hidden){stopLogger("Stopped because this tab was hidden. Press Resume to continue.");return;}
  const now=performance.now();
  if(now+0.25<logNext){logTimer=setTimeout(logTick,Math.max(1,logNext-now));return;}
  const steps=Math.max(1,Math.floor((now-logNext)/logPeriod)+1);
  captureLog(now,steps-1);
  logNext+=steps*logPeriod;
  if(logRows.length>=LOG_LIMIT){stopLogger("100,000-row limit reached. Export your log, then Clear to start a new one.");return;}
  refreshLogger();
  logTimer=setTimeout(logTick,Math.max(1,logNext-performance.now()));
}
logStartBtn.addEventListener("click",()=>{
  if(logRunning||logBusy||logRows.length>=LOG_LIMIT) return;
  if(document.hidden){logMessage("Make this tab visible before starting.",true);return;}
  const period=Number(logInterval.value);
  if(!LOG_PERIODS.includes(period)) return;
  const now=performance.now(),wall=Date.now();
  if(!logRuns.length){logOrigin=now;logStartWall=wall;logExported=0;logMissed=0;}
  logPeriod=period;
  logUsedId=-1;
  logRuns.push({start:wall,stop:null,period:period/1000});
  logNext=now;
  logRunning=true;
  save("ecg-log-interval",String(period));
  logTick();
});
logStopBtn.addEventListener("click",()=>stopLogger());
logInterval.addEventListener("change",()=>save("ecg-log-interval",logInterval.value));
logClearBtn.addEventListener("click",()=>{
  if(logRunning||logBusy||!logRows.length) return;
  if(!confirm("Clear all recorded rows? Export first to keep a copy.")) return;
  logRows=[];logRuns=[];logExported=0;logMissed=0;logOrigin=0;logStartWall=0;logStopAt=0;
  logMessage("");
  refreshLogger();
});
document.addEventListener("visibilitychange",()=>{
  if(document.hidden&&logRunning) stopLogger("Stopped because this tab was hidden. Press Resume to continue.");
});
window.addEventListener("beforeunload",e=>{
  if(logRunning||logRows.length>logExported){e.preventDefault();e.returnValue="";}
});

// Small native XLSX writer: XML worksheets inside a ZIP with stored entries.
// All export work happens in the browser, including in ESP32 access-point mode.
// No CDN, third-party JavaScript, server upload, or Excel installation is needed.
// References: Microsoft SpreadsheetML structure; ECMA-376 Open Packaging Conventions.
function xmlText(value){
  return String(value).replace(/[\u0000-\u0008\u000B\u000C\u000E-\u001F\uFFFE\uFFFF]/g,"")
    .replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;")
    .replace(/"/g,"&quot;").replace(/'/g,"&apos;");
}
function xCell(ref,value,style=0){
  const s=style?' s="'+style+'"':"";
  if(value===null||value===undefined) return '<c r="'+ref+'"'+s+'/>';
  if(typeof value==="number") return Number.isFinite(value)?'<c r="'+ref+'"'+s+'><v>'+value+'</v></c>':'<c r="'+ref+'"'+s+'/>';
  // Inline strings ensure text cannot become an Excel formula.
  return '<c r="'+ref+'" t="inlineStr"'+s+'><is><t xml:space="preserve">'+xmlText(value)+'</t></is></c>';
}
function xColumn(i){let s="";for(++i;i;i=Math.floor((i-1)/26))s=String.fromCharCode(65+(i-1)%26)+s;return s;}
function xSheet(headers,widths,rows,styles){
  const last=xColumn(headers.length-1)+(rows.length+1);
  let parts=['<?xml version="1.0" encoding="UTF-8" standalone="yes"?>',
    '<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">',
    '<dimension ref="A1:'+last+'"/><sheetViews><sheetView workbookViewId="0" showGridLines="0">',
    '<pane ySplit="1" topLeftCell="A2" activePane="bottomLeft" state="frozen"/>',
    '<selection pane="bottomLeft" activeCell="A2" sqref="A2"/></sheetView></sheetViews>',
    '<sheetFormatPr defaultRowHeight="19"/><cols>'];
  widths.forEach((w,i)=>parts.push('<col min="'+(i+1)+'" max="'+(i+1)+'" width="'+w+'" customWidth="1"/>'));
  parts.push('</cols><sheetData><row r="1" ht="32" customHeight="1">');
  headers.forEach((h,i)=>parts.push(xCell(xColumn(i)+'1',h,1)));
  parts.push('</row>');
  rows.forEach((row,i)=>{
    const n=i+2;
    parts.push('<row r="'+n+'"'+(headers.length===2?' ht="32" customHeight="1"':"")+'>');
    row.forEach((v,j)=>parts.push(xCell(xColumn(j)+n,v,typeof styles==="function"?styles(i,j):styles[j]||0)));
    parts.push('</row>');
  });
  parts.push('</sheetData><autoFilter ref="A1:'+last+'"/></worksheet>');
  return parts.join("");
}
const zipCrcTable=(()=>{
  const table=new Uint32Array(256);
  for(let n=0;n<256;n++){let c=n;for(let k=0;k<8;k++)c=(c&1)?0xEDB88320^(c>>>1):c>>>1;table[n]=c>>>0;}
  return table;
})();
function zipCrc(bytes){let c=0xFFFFFFFF;for(let i=0;i<bytes.length;i++)c=zipCrcTable[(c^bytes[i])&255]^(c>>>8);return (c^0xFFFFFFFF)>>>0;}
function zipStored(files){
  const enc=new TextEncoder(),local=[],central=[];
  let offset=0,centralSize=0;
  const d=new Date(),year=Math.max(1980,Math.min(2107,d.getFullYear()));
  const dosTime=(d.getHours()<<11)|(d.getMinutes()<<5)|Math.floor(d.getSeconds()/2);
  const dosDate=((year-1980)<<9)|((d.getMonth()+1)<<5)|d.getDate();
  files.forEach(file=>{
    const name=enc.encode(file[0]),data=enc.encode(file[1]),crc=zipCrc(data);
    const lh=new Uint8Array(30),lv=new DataView(lh.buffer);
    lv.setUint32(0,0x04034B50,true);lv.setUint16(4,20,true);lv.setUint16(6,0x0800,true);
    lv.setUint16(10,dosTime,true);lv.setUint16(12,dosDate,true);lv.setUint32(14,crc,true);
    lv.setUint32(18,data.length,true);lv.setUint32(22,data.length,true);lv.setUint16(26,name.length,true);
    local.push(lh,name,data);
    const ch=new Uint8Array(46),cv=new DataView(ch.buffer);
    cv.setUint32(0,0x02014B50,true);cv.setUint16(4,20,true);cv.setUint16(6,20,true);cv.setUint16(8,0x0800,true);
    cv.setUint16(12,dosTime,true);cv.setUint16(14,dosDate,true);cv.setUint32(16,crc,true);
    cv.setUint32(20,data.length,true);cv.setUint32(24,data.length,true);cv.setUint16(28,name.length,true);
    cv.setUint32(42,offset,true);central.push(ch,name);
    offset+=lh.length+name.length+data.length;centralSize+=ch.length+name.length;
  });
  const end=new Uint8Array(22),ev=new DataView(end.buffer);
  ev.setUint32(0,0x06054B50,true);ev.setUint16(8,files.length,true);ev.setUint16(10,files.length,true);
  ev.setUint32(12,centralSize,true);ev.setUint32(16,offset,true);
  return new Blob([...local,...central,end],{type:"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"});
}
function buildLogWorkbook(rows,runs,exportTime){
  const decl='<?xml version="1.0" encoding="UTF-8" standalone="yes"?>';
  const ns='http://schemas.openxmlformats.org/spreadsheetml/2006/main';
  const rel='http://schemas.openxmlformats.org/officeDocument/2006/relationships/';
  const mime='application/vnd.openxmlformats-officedocument.spreadsheetml.';
  const types=decl+'<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'+
    '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'+
    '<Default Extension="xml" ContentType="application/xml"/>'+
    '<Override PartName="/xl/workbook.xml" ContentType="'+mime+'sheet.main+xml"/>'+
    '<Override PartName="/xl/styles.xml" ContentType="'+mime+'styles+xml"/>'+
    '<Override PartName="/xl/worksheets/sheet1.xml" ContentType="'+mime+'worksheet+xml"/>'+
    '<Override PartName="/xl/worksheets/sheet2.xml" ContentType="'+mime+'worksheet+xml"/></Types>';
  const rootRels=decl+'<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'+
    '<Relationship Id="rId1" Type="'+rel+'officeDocument" Target="xl/workbook.xml"/></Relationships>';
  const book=decl+'<workbook xmlns="'+ns+'" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">'+
    '<workbookPr date1904="0"/><bookViews><workbookView/></bookViews><sheets>'+
    '<sheet name="ECG Log" sheetId="1" r:id="rId1"/><sheet name="Session Info" sheetId="2" r:id="rId2"/></sheets></workbook>';
  const bookRels=decl+'<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'+
    '<Relationship Id="rId1" Type="'+rel+'worksheet" Target="worksheets/sheet1.xml"/>'+
    '<Relationship Id="rId2" Type="'+rel+'worksheet" Target="worksheets/sheet2.xml"/>'+
    '<Relationship Id="rId3" Type="'+rel+'styles" Target="styles.xml"/></Relationships>';
  const styles=decl+'<styleSheet xmlns="'+ns+'">'+
    '<numFmts count="3"><numFmt numFmtId="164" formatCode="yyyy-mm-dd hh:mm:ss.000"/>'+
    '<numFmt numFmtId="165" formatCode="0.000"/><numFmt numFmtId="166" formatCode="0.0"/></numFmts>'+
    '<fonts count="5"><font><sz val="11"/><color rgb="FF202B38"/><name val="Calibri"/></font>'+
    '<font><b/><sz val="11"/><color rgb="FFFFFFFF"/><name val="Calibri"/></font>'+
    '<font><sz val="11"/><color rgb="FF00784E"/><name val="Calibri"/></font>'+
    '<font><sz val="11"/><color rgb="FFB45A00"/><name val="Calibri"/></font>'+
    '<font><sz val="11"/><color rgb="FF64748B"/><name val="Calibri"/></font></fonts>'+
    '<fills count="3"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill>'+
    '<fill><patternFill patternType="solid"><fgColor rgb="FF1769AA"/><bgColor indexed="64"/></patternFill></fill></fills>'+
    '<borders count="1"><border><left/><right/><top/><bottom/><diagonal/></border></borders>'+
    '<cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs>'+
    '<cellXfs count="9">'+
    '<xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/>'+
    '<xf numFmtId="0" fontId="1" fillId="2" borderId="0" xfId="0" applyFont="1" applyFill="1" applyAlignment="1"><alignment vertical="center" wrapText="1"/></xf>'+
    '<xf numFmtId="164" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'+
    '<xf numFmtId="165" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'+
    '<xf numFmtId="1" fontId="2" fillId="0" borderId="0" xfId="0" applyFont="1" applyNumberFormat="1"/>'+
    '<xf numFmtId="166" fontId="0" fillId="0" borderId="0" xfId="0" applyNumberFormat="1"/>'+
    '<xf numFmtId="0" fontId="3" fillId="0" borderId="0" xfId="0" applyFont="1"/>'+
    '<xf numFmtId="1" fontId="4" fillId="0" borderId="0" xfId="0" applyFont="1" applyNumberFormat="1"/>'+
    '<xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0" applyAlignment="1"><alignment vertical="center" wrapText="1"/></xf>'+
    '</cellXfs><cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles></styleSheet>';
  const headers=['Sample','Time (local)','Elapsed (s)','Heart rate (BPM)','Respiration (RPM)','RR interval (ms)',
    'Status','ECG status','Resp. status','Interval (s)','Response age (ms)','Missed intervals','Session','Time (UTC)'];
  const data=rows.map((r,i)=>[i+1,25569+(r.wall-r.offset*60000)/86400000,r.elapsed,r.bpm,r.rpm,r.rr,
    r.status,r.ecg,r.resp,r.period,r.age,r.missed,r.session,new Date(r.wall).toISOString()]);
  const dataStyles=[7,2,3,4,4,4,0,0,0,5,7,7,7,0];
  const sheet=xSheet(headers,[10,27,15,20,20,20,23,22,22,14,22,18,11,28],data,
    (i,j)=>(j===6&&rows[i].status!=="LIVE")||(j===11&&rows[i].missed>0)?6:dataStyles[j]);
  let zone="Browser local timezone";
  try{zone=Intl.DateTimeFormat().resolvedOptions().timeZone||zone;}catch(e){}
  const first=rows[0],last=rows[rows.length-1];
  const info=[['Project','ESP32 + ADS1292R ECG monitor'],['Source','Existing /live dashboard endpoint'],
    ['Device IP',liveLatest?liveLatest.ip:""],['Exported (UTC)',new Date(exportTime).toISOString()],
    ['Browser timezone',zone],['Rows exported',rows.length],['Recording sessions',runs.length],
    ['First row (UTC)',new Date(first.wall).toISOString()],['Last row (UTC)',new Date(last.wall).toISOString()],
    ['Signals','Heart rate (BPM), respiration rate (RPM), RR interval (ms). No raw ECG waveform.'],
    ['Timestamp source','Actual browser logging time, not an ADS1292R sample timestamp. UTC is included on each row.'],
    ['Elapsed time','Seconds since the first Start, using a monotonic browser clock. Includes pauses between sessions.'],
    ['Timing','Requested intervals are best-effort browser timers. Delayed slots are counted, never backfilled.'],
    ['Response age','Milliseconds since the latest /live response reached the browser; not the physiological measurement age.'],
    ['Missing values','Blank cells mean unavailable data, not zero. Offline, stale, repeated responses and lead-off states are flagged.'],
    ['Readiness','Values are accepted only when the server reports a live session and the corresponding channel is READY.'],
    ['Validity','READY is a firmware status, not proof of clinical accuracy. Prototype only; not a medical device.'],
    ['Freshness rule','A response older than 1,000 ms, or already used in the preceding log row, is not logged again as a fresh reading.'],
    ['Unchanged readings','Separate fresh responses may legitimately contain the same numeric values.'],
    ['Visibility','Logging stops when the dashboard tab is hidden. Resume appends a new numbered session.'],
    ['Storage','In-memory browser log only. Export before reloading or closing the page.'],
    ['Filter switch','Changes the displayed waveform only, not the logged numerical vital signs.']];
  runs.forEach((r,i)=>info.push(['Session '+(i+1),'Start: '+new Date(r.start).toISOString()+
    ' | Stop: '+(r.stop?new Date(r.stop).toISOString():'Recording at export')+' | Interval: '+r.period+' s']));
  return zipStored([['[Content_Types].xml',types],['_rels/.rels',rootRels],['xl/workbook.xml',book],
    ['xl/_rels/workbook.xml.rels',bookRels],['xl/styles.xml',styles],['xl/worksheets/sheet1.xml',sheet],
    ['xl/worksheets/sheet2.xml',xSheet(['Field','Value'],[25,110],info,[8,8])]]);
}
function exportLog(){
  if(!logRows.length||logBusy) return;
  logBusy=true;refreshLogger();
  const rows=logRows.slice(),runs=logRuns.map(r=>({...r}));
  try{
    const blob=buildLogWorkbook(rows,runs,Date.now());
    const url=URL.createObjectURL(blob),a=document.createElement("a"),d=new Date(logStartWall);
    const pad=v=>String(v).padStart(2,"0");
    const name=d.getFullYear()+"-"+pad(d.getMonth()+1)+"-"+pad(d.getDate())+"_"+
      pad(d.getHours())+"-"+pad(d.getMinutes())+"-"+pad(d.getSeconds());
    a.href=url;a.download="ECG_Log_"+name+".xlsx";a.hidden=true;
    document.body.appendChild(a);a.click();a.remove();
    setTimeout(()=>URL.revokeObjectURL(url),60000);
    logExported=rows.length;
    logMessage("Excel export prepared: "+rows.length.toLocaleString()+" rows. "+
      (logRunning?"Recording continues.":"Your data remains here until you Clear or reload."));
  }catch(e){logMessage("Excel export failed. Your recorded data is still available; try again.",true);}
  logBusy=false;refreshLogger();
}
logExportBtn.addEventListener("click",exportLog);
refreshLogger();

// Resize only the presentation; keep acquisition, filters, and logger timing unchanged.
let plotResizeFrame=0;
function schedulePlotResize(){
  if(plotResizeFrame) return;
  plotResizeFrame=requestAnimationFrame(()=>{plotResizeFrame=0;draw();});
}
window.addEventListener("resize",schedulePlotResize);
if(typeof ResizeObserver!=="undefined"){
  const plotSizeObserver=new ResizeObserver(schedulePlotResize);
  plotSizeObserver.observe(cvs.parentElement);
}
if(window.visualViewport) window.visualViewport.addEventListener("resize",schedulePlotResize);
schedulePlotResize();
tick();
</script>
</body>
</html>
)PAGE";


#endif // WEBPAGE_H
