// Optional browser checks, after building QtMusicServerFastify. No live server or local accounts.
import { strict as assert } from 'node:assert';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { adminPage } from '../../QtMusicServerFastify/dist/admin/adminPage.js';

const { chromium } = createRequire(import.meta.url)('playwright-core');
const rows = Array.from({length: 61}, (_, id) => ({
  id: String(id), title: 'Track ' + id, artist: 'Artist', quality: 'FLAC', fileSize: 1024
}));
const browser = await chromium.launch({ channel: process.env.QTMUSIC_BROWSER || 'chrome' });
const errors = [];
try {
  const page = await browser.newPage({ locale: 'zh-CN', reducedMotion: 'reduce', serviceWorkers: 'block' });
  page.setDefaultTimeout(5000);
  page.on('pageerror', e => errors.push(e.message));
  let offline = true;
  let releaseCode;
  const waiting = new Promise(resolve => { releaseCode = resolve; });
  await page.route('**/*', route => {
    const { hostname, pathname, searchParams: q } = new URL(route.request().url());
    if (hostname === 'qtmusic.local') {
      if (!/^\/(index\.html|(app|playlists)\.js|(style|playlists)\.css|lake-(sunset|nocturne)\.png)$/.test(pathname))
        return route.abort();
      const dir = pathname.endsWith('.png') ? 'styles/scenes' : 'mobile/companion/assets';
      return route.fulfill({path: fileURLToPath(new URL('../../' + dir + pathname, import.meta.url))});
    }
    if (hostname !== 'admin.test') return route.abort();
    if (pathname === '/') return route.fulfill({ contentType: 'text/html', body: adminPage({
      nonce:'test', csrfToken:'test', serverId:'test', displayName:'Studio', fingerprint:'demo'
    })});
    if (pathname === '/api/overview') return route.fulfill({json:{payload:{
      library:{total:61, bytes:62464, formats:[{quality:'flac', count:61}]},
      scan:{}, cache:{bytes:0}, recent:rows.slice(0,1)
    }}});
    if (pathname === '/api/devices') return route.fulfill({json:{payload:{devices:[]}}});
    if (pathname === '/api/pairing-code')
      return waiting.then(() => route.fulfill({json:{payload:{code:'OLD'}}}));
    if (pathname !== '/api/library') return route.abort();
    const start = Number(q.get('offset'));
    if (start && offline) {
      offline = false;
      return route.fulfill({status:502, json:{}});
    }
    return route.fulfill({json:{payload:{total:rows.length, tracks:rows.slice(start,start+Number(q.get('limit')))}}});
  });

  const click = selector => page.locator(selector).click();
  const fits = async () => {
    for (const width of [320,390,1024,1392]) {
      await page.setViewportSize({width,height:850});
      assert.ok(await page.evaluate(() => [document.documentElement, document.querySelector('main')]
        .every(n => n.scrollWidth <= n.clientWidth)), 'overflow at ' + width);
    }
  };
  await page.goto('https://admin.test/');
  await page.locator('.disc').waitFor();
  await fits();
  assert.ok(await page.evaluate(async () => {
    const button = document.querySelector('[data-action=library]');
    button.focus();
    await window.load(true);
    return document.activeElement === button;
  }));
  await click('[data-action=library]');
  await click('[data-action=next]');
  await page.locator('#warning').waitFor();
  await click('[data-action=next]');
  await page.locator('#warning').waitFor({state:'hidden'});
  assert.match(await page.locator('.pager').textContent(),/第 2 页/);

  // Leaving the devices screen must invalidate a slow pairing dialog, even
  // if the user has already returned to the same route when the reply arrives.
  await click('nav [href="#devices"]');
  const requested = page.waitForRequest(r => r.url().endsWith('/api/pairing-code'));
  await click('[data-action=pair]');
  await requested;
  await click('nav [href="#home"]');
  await page.locator('.disc').waitFor();
  await click('nav [href="#devices"]');
  await page.locator('[data-action=pair]').waitFor();
  const response = page.waitForResponse(r => r.url().endsWith('/api/pairing-code'));
  const oldTheme = await page.locator('#theme').getAttribute('title');
  await click('#theme');
  releaseCode();
  await (await response).finished();
  await page.evaluate(() => new Promise(done => requestAnimationFrame(() => requestAnimationFrame(done))));
  assert.equal(await page.locator('#dialog[open]').count(), 0, 'late dialog after navigation');
  assert.notEqual(await page.locator('#theme').getAttribute('title'), oldTheme, 'old request blocked next page');

  await page.addInitScript(() => {
    window.queries = [];
    window.Music = {send(op,arg){ window.lastOp = op; if (op === 'cloud.list') window.queries.push(arg); }};
  });
  await page.goto('https://qtmusic.local/index.html');
  const emit = (name,value) => page.evaluate(([n,v]) => window.receive(n,v), [name,value]);
  await emit('cloud',{name:'Studio', paired:true});
  await page.evaluate(() => browse('server'));
  await emit('cloudRows',{rows:rows.slice(0,60), offset:0, query:'', more:true});
  const first = await page.locator('#songs .trackRow').first().elementHandle();
  await click('#more');
  await emit('cloudLoading','failed');
  await click('#add');
  assert.equal(await page.evaluate(() => window.lastOp),'cloud.more','catalog lost the next offset');
  await emit('cloudRows',{rows:rows.slice(60), offset:60, query:'', more:false});
  assert.equal(await page.locator('#songs .trackRow').count(),61);
  assert.ok(await first.evaluate(node => node.isConnected));
  await fits();
  await page.fill('#find','Track 60');
  await page.waitForFunction(() => window.queries.at(-1) === 'Track 60');
  await emit('cloudRows',{rows:rows.slice(60),offset:0,query:'Track 60',more:false});
  await emit('playlists',[{id:1,name:'Test',count:0}]);
  await click('[data-source=lists]');
  await click('#collections button');
  await click('#pickSongs');
  assert.equal(await page.evaluate(() => window.queries.at(-1)), '', 'playlist inherits a filtered server catalog');
  await emit('cloudRows',{rows:rows.slice(60),offset:0,query:'Track 60',more:false});
  assert.equal(await page.locator('#pickRows .choice').count(),0);
  await emit('cloudLoading','failed');
  await click('#pickRows [aria-label="重试"]');
  await emit('cloudRows',{rows:rows.slice(0,60),offset:0,query:'',more:true});
  await emit('cloudRows',{rows:rows.slice(60),offset:0,query:'Track 60',more:false});
  assert.equal(await page.locator('#pickRows .choice').count(),60,'old search replaced the new page');
  await click('#pickRows .choice:first-child');
  await page.fill('#pickQuery','Track 60');
  assert.match(await page.locator('#pickRows').innerText(),/可继续加载/);
  await click('#pickRows [aria-label="显示更多"]');
  await emit('cloudLoading','failed');
  await click('#pickRows [aria-label="重试"]');
  assert.equal(await page.evaluate(() => window.lastOp),'cloud.more','retry starts over instead of resuming page 2');
  await emit('cloudRows',{rows:rows.slice(60),offset:60,query:'',more:false});
  assert.equal(await page.locator('#pickRows .choice').count(),1);
  await click('#pickRows .choice');
  await page.fill('#pickQuery','');
  await click('#pickRows [aria-label="显示更多"]');
  assert.equal(await page.locator('#pickRows .choice').count(),61);
  assert.equal(await page.locator('#pickRows [aria-pressed=true]').count(),2);
  await click('#songSheet [data-close]');
  await click('#listBack');
  await click('[data-source=server]');
  await emit('cloud',{paired:false});
  assert.equal(await page.locator('#songs .trackRow').count(),0);
  assert.ok(await page.locator('#find').isHidden());
  await click('#start');
  await page.locator('#directPanel').waitFor();
  assert.deepEqual(errors,[]);
  console.log('PASS · navigation, retry, focus, narrow screens, paging, playlists and disconnect');
} finally {
  await browser.close();
}
