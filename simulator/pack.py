"""Puts the compiled firmware, the virtual board and the interface into one HTML file."""
import glob, json, os, re, sys
out = sys.argv[1]
read = lambda p: open(p, encoding='utf-8').read()
script = lambda t: '<script>' + t.replace('</script', '<\\/script').replace('<!--', '<\\!--') + '</script>'
js, css = (glob.glob('fissioninterface/build/**/main*.' + e, recursive=True) for e in ('js', 'css'))
assert len(js) == 1, js
app = '<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><style>%s</style></head><body><!--start--><div id="root"></div>%s</body></html>' % (''.join(map(read, css)), script(read(js[0])))
drivers = {}
for j in re.findall(r'R"J\((.*?)\)J"', read('lib/ngcore/src/ng_drivers_builtin.cpp'), re.S):
    d = json.loads(j); drivers[d['id']] = d['name']
page = '''<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>NeuroGrow board simulator</title>
<meta name="claude:search" content="A virtual NeuroGrow main board. The real controller firmware runs on a simulated ESP32-S3 with the relay chip, I2C, RS-485, sensor ports, jumpers, fuses and relays around it. Plug sensors and loads into the connectors on a drawing of the green circuit board and use the NeuroGrow interface beside it.">
<style>%s</style></head><body>
<header class="top"><h1>NeuroGrow board simulator</h1>
<div class="group views"><button type="button" data-view="board" aria-pressed="true">Board</button><button type="button" data-view="app" aria-pressed="false">Your interface</button></div>
<div class="group"><button type="button" id="p24">24 V supply</button><button type="button" id="pusb">USB cable</button></div>
<div class="group"><button type="button" data-speed="0" aria-pressed="false">Pause</button><button type="button" data-speed="1" aria-pressed="true">Real time</button><button type="button" data-speed="10" aria-pressed="false">10 times</button><button type="button" id="hour">Skip 1 hour</button><span class="when dim live"></span></div>
<select id="begin" class="push" aria-label="Start again"><option value="">Start again with</option><option value="ready">A wired board, already set up</option><option value="wired">A wired board, first start</option><option value="empty">An empty board, first start</option></select></header>
<div class="main" data-view="board"><div class="left"><div class="board"></div><div class="tabs" role="tablist"></div><div class="pane"></div></div>
<div class="right"><div class="phone"><span>Your phone is on</span><div class="seg"><button type="button" data-phone="home">Home Wi-Fi</button><button type="button" data-phone="board" id="on-board">Board's setup network</button></div><span class="reach"></span></div></div></div>
<div class="cover"><span>Loading the board</span></div>
<script type="text/plain" id="app-page">%s</script>%s</body></html>''' % (
    read('simulator/ui.css'), app.replace('</', '<\u241f/'),
    ''.join(map(script, [read('.pio/sim/main.js'), read('.pio/sim/relay.js'), 'window.BOARD_LAYOUT=%s;window.DRIVERS=%s' % (read('simulator/board_layout.json'), json.dumps(drivers)), read('simulator/world.js'), read('simulator/ui.js')])))
os.makedirs(out, exist_ok=True)
p = os.path.join(out, 'index.html')
open(p, 'w', encoding='utf-8').write(page)
print(p, len(page) // 1024, 'kB')
