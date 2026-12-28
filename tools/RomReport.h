#pragma once

constexpr char reportStart[] = R"HTML(<!doctype html>
<html lang="pt-BR"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>R2MEGA · Triagem de ROMs</title>
<style>
*{box-sizing:border-box}body{background:#10141c;color:#edf2fa;font:15px/1.5 system-ui;margin:0 auto;padding:24px;max-width:1550px}
header,nav,h2,.shots,footer{display:flex;align-items:center;gap:12px;flex-wrap:wrap}
header{justify-content:space-between}h1{font-size:26px;margin:0}b{color:#74d7fa}
small,footer,summary,p,output{color:#b4c1d5}nav{background:#10141cf5;padding:16px 0;position:sticky;top:0;z-index:1}
button,input{font:inherit;background:#202b3c;color:inherit;border:1px solid #42506a;border-radius:8px;padding:8px 14px}
button,summary{cursor:pointer}button[aria-pressed=true],button:hover{background:#dcecff;color:#162338}
input{flex:1;min-width:180px}article{background:#1a2130;margin:0 0 16px;padding:18px;border-radius:12px;border-left:4px solid var(--tone)}
[data-s="0"]{--tone:#78e1be}[data-s="1"]{--tone:#ffcb78}[data-s="2"]{--tone:#ff838d}
h2{font-size:17px;margin:0 0 8px;overflow-wrap:anywhere}span,li{color:var(--tone)}span{font-size:14px;margin-left:auto}
.shots{gap:8px;margin:14px 0}.shots a{flex:1;min-width:130px;max-width:320px;text-decoration:none;color:#b9c9de;text-align:center;font:13px monospace}
img{display:block;width:100%;aspect-ratio:4/3;background:#080b10;image-rendering:pixelated;border-radius:4px;margin-bottom:6px}
a:hover img{outline:2px solid #74d7fa}dialog{border:none;border-radius:12px;background:#1a2130;color:white;width:min(95vw,105vh,1024px)}
dialog::backdrop{background:#030712e8}dialog footer{justify-content:space-between}ul{margin:8px 0;padding-left:22px}
</style>
<body><header><h1><b>R2MEGA</b> / Triagem de ROMs</h1>)HTML";

constexpr char reportEnd[] = R"HTML(</main>
<dialog><img alt="Captura ampliada"><footer><button id="prev">←</button><output></output><button id="next">→</button><button id="close">Fechar</button></footer></dialog>
<script>
const cards = [...document.querySelectorAll('article')], search = document.querySelector('input'),
      filters = [...document.querySelectorAll('nav button')], modal = document.querySelector('dialog');
let selected = -1, index, gallery;
function filter(s) {
  selected = s;
  filters.forEach((b,i)=>b.setAttribute('aria-pressed',i===s+1));
  const term = search.value.toLowerCase().trim();
  for (const card of cards)
    card.hidden = (s>=0 && +card.dataset.s!==s) || !card.querySelector('h2').textContent.toLowerCase().includes(term);
  document.querySelector('nav output').textContent = cards.filter(c=>!c.hidden).length+' visíveis';
}
filters.forEach((b,i)=>b.onclick=()=>filter(i-1));
search.oninput=()=>filter(selected);
filter(-1);
function show(i) {
  index=(i+gallery.length)%gallery.length;
  const a=gallery[index];
  modal.querySelector('img').src=a.href;
  modal.querySelector('output').textContent=a.closest('article').querySelector('strong').textContent+' · '+a.textContent;
}
document.querySelector('main').onclick=e=>{
  const a=e.target.closest('a');
  if(!a || e.ctrlKey || e.metaKey)return;
  e.preventDefault();
  gallery=[...document.querySelectorAll('article:not([hidden]) a')];
  show(gallery.indexOf(a));
  modal.showModal();
};
document.getElementById('close').onclick=()=>modal.close();
document.getElementById('next').onclick=()=>show(index+1);
document.getElementById('prev').onclick=()=>show(index-1);
modal.onkeydown=e=>{
  if(e.key==='ArrowRight')show(index+1);
  if(e.key==='ArrowLeft')show(index-1);
};
</script></body></html>)HTML";
