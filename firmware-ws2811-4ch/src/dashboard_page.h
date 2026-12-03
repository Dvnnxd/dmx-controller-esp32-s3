#pragma once

constexpr char DASHBOARD_PAGE[] = R"HTML(<!doctype html>
<html lang="id"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Selva Lights Pro · WS2811</title>
<style>
:root{color-scheme:dark;--bg:#07131f;--panel:#0b202f;--line:#254759;--ink:#e6f3fa;--muted:#a7bfcc;--accent:#26e0ce}
*{box-sizing:border-box}body{margin:0;background:radial-gradient(ellipse at top right,#103648,var(--bg) 55%);color:var(--ink);font:15px system-ui,sans-serif;min-height:100vh}
main{max-width:1024px;margin:auto;padding:28px 20px}header{padding:0 0 21px;border-bottom:1px solid var(--line)}header strong{color:var(--accent);letter-spacing:.12em;font-size:13px}
h1{margin:.35em 0 .15em;font-size:clamp(25px,5vw,38px)}h2{font-size:18px;margin:0 0 14px}p{color:var(--muted);line-height:1.5}
section,article{background:var(--panel);border:1px solid var(--line);border-radius:10px;padding:17px}section{margin-top:16px}
.grid{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:12px;margin-top:16px}
dl{margin:0}dl div{display:flex;justify-content:space-between;gap:8px;padding:5px 0}dt{color:var(--muted)}dd{margin:0;font-variant-numeric:tabular-nums}
.row{display:flex;align-items:end;gap:12px;flex-wrap:wrap}label{display:grid;gap:5px}
input,select,button{font:inherit;border:1px solid var(--line);border-radius:6px;background:#081926;color:var(--ink);min-height:40px;padding:7px 10px}
button{cursor:pointer;color:#062627;background:var(--accent);font-weight:650}button.secondary{color:var(--ink);background:#132d3c}button:disabled{opacity:.5;cursor:default}
input[type=color]{padding:4px;width:66px}input[type=number]{width:84px}.live{color:var(--accent)}
[hidden]{display:none!important}@media(max-width:700px){.grid{grid-template-columns:repeat(2,minmax(0,1fr))}}@media(max-width:380px){.grid{grid-template-columns:1fr}}
</style></head><body><main>
<header><strong>SELVA LIGHTS PRO</strong><h1>WS2811 Controller</h1><div id="connection" aria-live="polite">Menghubungkan…</div></header>
<section id="login" hidden><h2>Masuk ke controller</h2><form id="loginForm" class="row">
<label>Password<input id="password" type="password" autocomplete="current-password" required></label><button>Masuk</button></form></section>
<div id="dashboard" hidden>
<section><h2>Jaringan</h2><dl>
<div><dt>LAN / W5500</dt><dd id="lan"></dd></div>
<div><dt>Hotspot</dt><dd id="ap"></dd></div>
<div><dt>Art-Net</dt><dd>UDP 6454 · Net 0 · Sub-Net 0</dd></div>
</dl></section>
<div id="outputs" class="grid" aria-label="Status output WS2811"></div>
<section><h2>Tes warna</h2><form id="testForm" class="row">
<label>Output<select id="port"></select></label>
<label>Warna<input id="color" type="color" value="#200000"></label>
<label>Jumlah piksel<input id="pixels" type="number" min="1" max="170" value="1" required></label>
<button id="start">Tes 5 detik</button><button id="stop" class="secondary" type="button">Hentikan tes</button>
</form><p>Tes memakai output terpilih. Kontrol Art-Net kembali otomatis saat tes selesai.</p></section>
</div><p id="message" role="status"></p>
</main><script>
const byId = id => document.getElementById(id);
let token = '', busy = false;
const cards = [];
for (let i = 0; i < 4; i++) {
  const card = document.createElement('article');
  card.innerHTML = '<h2>Output ' + (i + 1) + '</h2><dl><div><dt>GPIO</dt><dd></dd></div><div><dt>Universe</dt><dd></dd></div><div><dt>Paket</dt><dd></dd></div><div><dt>Status</dt><dd></dd></div></dl>';
  byId('outputs').append(card);
  cards.push(card.querySelectorAll('dd'));
  byId('port').add(new Option('Output ' + (i + 1), i + 1));
}
async function request(path, data) {
  const options = {cache:'no-store'};
  if (data) {
    options.method = 'POST';
    options.body = new URLSearchParams(data);
    if (token) options.headers = {'X-Controller-Token':token};
  }
  const response = await fetch(path, options);
  if (response.status === 401) {
    token = '';
    byId('login').hidden = false;
    byId('dashboard').hidden = true;
    byId('connection').textContent = 'Login diperlukan';
  }
  if (!response.ok) throw Error(await response.text());
  return response.json();
}
async function refresh() {
  const status = await request('/api/status');
  token = status.token;
  byId('connection').textContent = status.ready ? 'Controller online' : 'Inisialisasi output gagal';
  byId('lan').textContent = status.lanIp + (status.link ? ' · Link UP' : ' · Link DOWN');
  byId('ap').textContent = status.apSsid + ' · ' + status.apIp;
  status.outputs.forEach((output, i) => {
    const values = [output.gpio, output.universe, output.packets,
                    output.testing ? 'Tes warna' : output.receiving ? 'Art-Net' : 'Siaga'];
    values.forEach((value, j) => cards[i][j].textContent = value);
    cards[i][3].classList.toggle('live', output.receiving || output.testing);
  });
  byId('start').disabled = !status.ready;
  byId('login').hidden = true;
  byId('dashboard').hidden = false;
}
async function run(action, message) {
  if (busy) return;
  busy = true;
  try {
    await action();
    await refresh();
    byId('message').textContent = message;
  } catch (error) {
    byId('message').textContent = error.message;
  } finally { busy = false; }
}
byId('loginForm').onsubmit = event => {
  event.preventDefault();
  run(async () => {
    await request('/api/login', {password:byId('password').value});
    byId('password').value = '';
  }, '');
};
byId('testForm').onsubmit = event => {
  event.preventDefault();
  run(() => request('/api/test', {output:byId('port').value,
    rgb:parseInt(byId('color').value.slice(1), 16), pixels:byId('pixels').value}),
    'Tes warna dimulai.');
};
byId('stop').onclick = () => run(() => request('/api/stop', {output:byId('port').value}), 'Tes dihentikan.');
async function poll() {
  if (!busy && byId('login').hidden) {
    try { await refresh(); }
    catch { if (byId('login').hidden) byId('connection').textContent = 'Koneksi terputus. Mencoba ulang…'; }
  }
  setTimeout(poll, 1000);
}
poll();
</script></body></html>)HTML";
