"""Embed the diagnostics UI into the existing firmware HTML, idempotently."""
from pathlib import Path
root=Path(__file__).resolve().parents[1]
path=root/'web_ui.h'
text=path.read_text(encoding='utf-8')
start='<!-- DIAGNOSTICS BEGIN -->'
end='<!-- DIAGNOSTICS END -->'
js_start='// DIAGNOSTICS JS BEGIN'
js_end='// DIAGNOSTICS JS END'
html=start+'\n'+(root/'assets/diagnostics_ui.html').read_text(encoding='utf-8')+'\n'+end
js=js_start+'\n'+(root/'assets/diagnostics_ui.js').read_text(encoding='utf-8')+'\n'+js_end
if start in text:
    a=text.index(start);b=text.index(end,a)+len(end);text=text[:a]+html+text[b:]
else:
    text=text.replace('</main>',html+'\n</main>',1)
if js_start in text:
    a=text.index(js_start);b=text.index(js_end,a)+len(js_end);text=text[:a]+text[b:]
pos=text.index('controls();treeStart();refresh();nmTick(true);')
text=text[:pos]+js+'\n'+text[pos:]
link='<li><a data-group="System" data-route="diagnostics" href="#diagnostics">Diagnostics / Burn-In</a></li>'
if 'data-route="diagnostics"' not in text:
    text=text.replace('<summary>System</summary><ul>','<summary>System</summary><ul>'+link,1)
path.write_text(text,encoding='utf-8')
print('Diagnostics page embedded')
