import { landscape } from './landscape.js';
import { dashboardStyle } from './dashboardStyle.js';
import { dashboardScript } from './dashboardScript.js';

function escape(value: string) {
  return value
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#39;');
}
export function adminPage(input: {
  displayName: string;
  serverId: string;
  fingerprint: string;
  csrfToken: string;
  nonce: string;
}): string {
  return `<!doctype html>
<html lang="zh-CN"><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>QtMusic · 曲库管理</title>
<script nonce="${escape(input.nonce)}">try {
  const choice=localStorage.getItem('qtMusicAdminTheme');
  if (choice==='light' || choice==='dark') document.documentElement.dataset.theme=choice;
} catch {}</script>
<style>${dashboardStyle}</style></head>
<body>
<aside>
  <div class="brand">
    <svg viewBox="0 0 44 44" aria-hidden="true">
      <circle cx="28" cy="22" r="16" fill="#33333c"/>
      <g stroke="#96949c" fill="none"><circle cx="28" cy="22" r="12"/><circle cx="28" cy="22" r="9"/></g>
      <rect x="1" y="5" width="33" height="34" rx="7" fill="var(--accent)"/>
      <path d="M8 21v4m5-10v14m5-18v22m5-17v12m5-8v4" stroke="var(--on-accent)" stroke-width="2.8" stroke-linecap="round"/>
    </svg>
    <div>QtMusic<small>音乐管理台</small></div>
  </div>
  <nav aria-label="主导航"></nav>
  <div class="authority"><span data-icon="shield"></span><div>本机已验证<small>仅限授权设备</small></div></div>
</aside>
<main>
<header><div class="server" id="connection"><i></i><strong id="server">${escape(input.displayName)}</strong><span id="health">正在连接</span></div>
<div class="controls">
  <button class="soft" id="theme" type="button" data-action="theme" aria-label="切换主题"></button>
  <button class="soft refresh" data-action="refresh"><span data-icon="refresh"></span>刷新</button>
</div></header>
<div id="warning" role="alert" hidden></div>
<section id="content" aria-live="polite"><p>正在读取曲库…</p></section>
</main>
<template id="landscape">${landscape}</template>
<template id="identity"><h3>服务器身份</h3><p>设备配对前，请核对完整证书指纹。</p>
<label>服务器编号</label><code>${escape(input.serverId)}</code><label>SHA-256 证书指纹</label><code id="fingerprint">${escape(input.fingerprint)}</code></template>
<dialog id="dialog" aria-labelledby="dialogTitle"><div id="dialogBody"></div></dialog>
<div role="status" id="toast" hidden></div>
<script nonce="${escape(input.nonce)}">const csrf=${JSON.stringify(input.csrfToken).replaceAll('<', '\\u003c')};
${dashboardScript}</script></body></html>`;
}
