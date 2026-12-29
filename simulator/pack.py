"""Puts the web app, the compiled core and the control strip into one HTML file."""
import glob, os, re, sys
out = sys.argv[1]
esc = lambda s: s.replace('</script', '<\\/script').replace('<!--', '<\\!--')
read = lambda p: open(p, encoding='utf-8').read()
js = [p for p in glob.glob('fissioninterface/build/**/main*.js', recursive=True)]
css = [p for p in glob.glob('fissioninterface/build/**/main*.css', recursive=True)]
assert len(js) == 1, js
html = '''<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>NeuroGrow simulator</title>
<meta name="claude:search" content="A working simulator of a grow room controller. The real control program runs inside the page on a pretend board with sensors, pumps, a light, a fan and a heater. You add areas, sensors and automations, speed up time and switch on faults to see how it reacts. Dark blue dashboard with cards and charts.">
<style>%s
.sim{position:fixed;left:0;right:0;bottom:0;z-index:1250;background:#0b1220;color:#dbe5f1;border-top:1px solid #334155;padding:8px 12px;font:14px/1.4 system-ui,sans-serif;max-height:70vh;overflow:auto}
.MuiDrawer-paper{padding-bottom:56px}.sim-row{display:flex;flex-wrap:wrap;gap:6px 8px;align-items:center}.sim-info{flex:1;min-width:150px;color:#94a3b8;font-variant-numeric:tabular-nums}
.sim button{font:inherit;color:inherit;background:#1e293b;border:1px solid #334155;border-radius:6px;padding:5px 10px;min-height:34px;cursor:pointer}.sim button:hover{border-color:#64748b}.sim button[aria-pressed=true]{background:#0e7490;border-color:#22d3ee;color:#fff}
.sim :focus-visible{outline:2px solid #22d3ee;outline-offset:2px}.sim-more{display:grid;grid-template-columns:repeat(auto-fill,minmax(240px,1fr));gap:6px 16px;padding-bottom:10px}.sim-more[hidden]{display:none}.sim-more p,.sim-more .MuiDrawer-paper{padding-bottom:56px}.sim-row{grid-column:1/-1;margin:0}.sim-more p{color:#94a3b8;overflow-wrap:anywhere}
@media(max-width:700px){.sim>.sim-row{flex-wrap:nowrap;overflow-x:auto}.sim>.sim-row>*{flex:none}.sim>.sim-row strong{display:none}}
#sim-wait{position:fixed;inset:0;z-index:2000;display:grid;place-content:center;gap:12px;background:#0f172a;color:#e2e8f0;font:16px system-ui,sans-serif}#sim-wait[hidden]{display:none}#sim-wait div{height:4px;width:0;background:#22d3ee}
</style></head><body><div id="root"></div><div id="sim-wait"><span>Growing plants for two pretend days</span><div></div></div>
<script>%s</script><script>%s</script><script>%s</script></body></html>''' % (''.join(map(read, css)), esc(read(js[0])), esc(read('.pio/sim/core.js')), esc(read('simulator/panel.js')))
os.makedirs(out, exist_ok=True)
p = os.path.join(out, 'index.html')
open(p, 'w', encoding='utf-8').write(html)
print(p, len(html) // 1024, 'kB')
