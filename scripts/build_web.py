"""Builds the web app and packs it into one compressed page, web/index.html.gz,
which becomes part of the firmware. Run after changing anything in fissioninterface."""
import glob, gzip, os, subprocess, sys
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); os.chdir(root)
if "--no-build" not in sys.argv:
    subprocess.check_call("npm run build", shell=True, cwd="fissioninterface", env={**os.environ, "CI": "false", "GENERATE_SOURCEMAP": "false"})
read = lambda p: open(p, encoding="utf-8").read()
js, = glob.glob("fissioninterface/build/**/main*.js", recursive=True)
css = glob.glob("fissioninterface/build/**/main*.css", recursive=True)
page = """<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><meta name="theme-color" content="#0f172a"><title>NeuroGrow</title><link rel="icon" href="data:,"><style>%s</style></head><body><div id="root"></div><script>%s</script></body></html>""" % (
    "".join(map(read, css)), read(js).replace("</script", "<\\/script").replace("<!--", "<\\!--"))
os.makedirs("web", exist_ok=True)
data = gzip.compress(page.encode(), 9, mtime=0)
open("web/index.html.gz", "wb").write(data)
print("web/index.html.gz", len(data) // 1024, "kB")
