#pragma once
static const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="cs"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Naviják</title><style>
*{box-sizing:border-box}body{font:16px/1.4 system-ui,sans-serif;margin:0 auto;max-width:560px;padding:12px;background:#f3f4f2;color:#1d2321}
section{background:#fff;border:1px solid #d5d9d6;border-radius:10px;padding:14px;margin:0 0 12px}h2{font-size:15px;margin:0 0 10px}
#pos{font-size:46px;font-weight:650;font-variant-numeric:tabular-nums;line-height:1.1}#st{color:#56605c}#f{color:#a3230f;font-weight:600}
.r{display:flex;gap:8px;flex-wrap:wrap;margin-top:8px}button,input{font:inherit;padding:10px 12px;border-radius:8px;border:1px solid #aab2ae;background:#fff;color:inherit;min-height:44px}
button{cursor:pointer;flex:1}input{flex:1;min-width:70px;width:70px}.p{background:#17604f;color:#fff;border-color:#17604f}
#stop{width:100%;background:#b3261e;color:#fff;border:0;font-size:22px;font-weight:700;padding:16px;position:sticky;top:6px;margin-bottom:12px;z-index:1}
pre{white-space:pre-wrap;margin:8px 0 0;font-size:14px}label{flex:1;min-width:70px;font-size:13px;color:#56605c}label input{width:100%;display:block}a{color:#17604f}
</style></head><body><button id="stop" onclick="c('stop')">STOP</button>
<section><div id="w">Odvinuto</div><div id="pos">–</div><div id="st">připojuji…</div><div id="f"></div>
<div class="r"><button onclick="c('ack')">Potvrdit poruchu</button><button onclick="if(confirm('Motor přestane držet lanko a zavěšený radar může sjet dolů. Vypnout?'))c('off')">Motor vypnout</button></div></section>
<section><h2>Jízda</h2><div class="r"><input id="x" inputmode="decimal" placeholder="mm"><button class="p" onclick="c('go '+v('x'))">Jeď na</button></div>
<div class="r"><button onclick="c('jog -50')">−50</button><button onclick="c('jog -5')">−5</button><button onclick="c('jog 5')">+5</button><button onclick="c('jog 50')">+50</button></div>
<div class="r"><button onclick="c('home')">Najít nulu koncákem</button><button onclick="c('zero')">Tady je nula</button></div><div id="j" class="r"></div></section>
<section><h2>Výška radaru nad podlahou</h2><div class="r"><input id="h" inputmode="decimal" placeholder="změřeno mm"><button onclick="c('height '+v('h'))">Teď je tahle výška</button></div><div id="hi"></div></section>
<section><h2>Kalibrace délky pásmem</h2><div class="r"><input id="m" inputmode="decimal" placeholder="skutečně mm"><button onclick="c('point '+v('m'))">Přidat bod</button></div>
<div class="r"><button onclick="c('points')">Vypsat</button><button onclick="c('clear')">Smazat</button><button class="p" onclick="c('fit')">Spočítat</button></div></section>
<section><h2>Měřicí řada pro radar</h2><div class="r"><label>od mm<input id="a" inputmode="decimal" value="100"></label><label>do mm<input id="b" inputmode="decimal" value="1000"></label>
<label>krok mm<input id="s" inputmode="decimal" value="100"></label><label>stání s<input id="d" inputmode="decimal" value="5"></label></div>
<div class="r"><button class="p" onclick="c('seq '+['a','b','s','d'].map(v).join(' '))">Spustit</button><a href="/api/csv" style="flex:1;align-self:center">Stáhnout CSV</a></div><div id="q"></div></section>
<section><h2>Příkaz</h2><div class="r"><input id="k" placeholder="help"><button onclick="c(v('k')||'help')">Poslat</button></div><pre id="o"></pre></section>
<script>
const e=i=>document.getElementById(i),v=i=>e(i).value.trim();
async function c(t){try{const r=await fetch('/api/cmd',{method:'POST',headers:{'X-Navijak':'1','Content-Type':'text/plain'},body:t});e('o').textContent=t+' → '+await r.text()}catch(x){e('o').textContent='Příkaz neodešel: spojení vypadlo'}}
async function u(){try{const s=await(await fetch('/api/status',{signal:AbortSignal.timeout(2000)})).json();
e('pos').textContent=s.pos.toFixed(2)+' mm';e('w').textContent=s.heightMode?'Výška nad podlahou':'Odvinuto';e('j').textContent=s.heightMode?'+ zvedá, − spouští':'+ odvíjí, − navíjí';e('hi').textContent=s.heightMode?`Rozsah ${s.lowest.toFixed(0)} až ${s.top.toFixed(0)} mm`:'Nejdřív najdi nulu, pak změř výšku pásmem.';e('st').textContent=s.state+(s.ref?'':' · nula není nastavená')+(s.motor?' · motor drží':' · motor bez proudu')+(s.encErr?' · chyb enkodéru '+s.encErr:'');
e('f').textContent=s.fault?'Porucha: '+s.fault:'';e('q').textContent=s.seqTotal?`Hotovo ${s.seqDone} z ${s.seqTotal}`+(s.seqRun?' (běží)':''):''}
catch(x){e('st').textContent='spojení vypadlo'}setTimeout(u,300)}u()
</script></body></html>)HTML";
