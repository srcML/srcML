# Source through srcml stdin (pipe and redirected file) and through a URL
import functools, gzip, http.server, io, subprocess, sys, tarfile, threading, os
srcml = sys.argv[1]
os.makedirs("www", exist_ok=True)
class H(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass
s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(H, directory="www"))
threading.Thread(target=s.serve_forever, daemon=True).start()
bad = 0
def run(label, expect, args, **kw):
    global bad
    try:
        x = subprocess.run([srcml] + args, capture_output=True, timeout=60, **kw)
    except subprocess.TimeoutExpired:
        bad += 1; print("BAD ", label, "timeout"); return
    got = x.stdout.count(b"<decl_stmt>")
    bad += got != expect
    print("ok  " if got == expect else "BAD ", label, f"declarations {got} of {expect}, exit {x.returncode}", x.stderr[:200] if got != expect else "", flush=True)
def tosrc(label, src, args, **kw):
    global bad
    try:
        x = subprocess.run([srcml] + args, capture_output=True, timeout=60, **kw)
    except subprocess.TimeoutExpired:
        bad += 1; print("BAD ", label, "timeout"); return
    got = x.stdout.replace(b"\r\n", b"\n")
    ok = got == src
    bad += not ok
    print("ok  " if ok else "BAD ", label, f"to source {len(got)} of {len(src)} bytes, exit {x.returncode}", b"" if ok else x.stderr[:200], flush=True)
for count in (1, 100, 2000, 10000, 40000):
    src = "".join(f"int a{i};\n" for i in range(count)).encode()
    tb = io.BytesIO()
    with tarfile.open(fileobj=tb, mode="w") as t:
        ti = tarfile.TarInfo("a.cpp"); ti.size = len(src); t.addfile(ti, io.BytesIO(src))
    files = {"a.cpp": src, "a.cpp.gz": gzip.compress(src), "a.tar": tb.getvalue(), "a.tar.gz": gzip.compress(tb.getvalue())}
    for name, data in files.items():
        open("www/" + name, "wb").write(data)
        # archives on stdin are not single source files
        if "tar" not in name:
            run(f"stdin pipe {name} {len(data)}", count, ["-l", "C++"], input=data)
            with open("www/" + name, "rb") as f:
                run(f"stdin file {name} {len(data)}", count, ["-l", "C++"], stdin=f)
        run(f"URL {name} {len(data)}", count, [f"http://127.0.0.1:{s.server_port}/{name}"])
    open("www/a.cpp", "wb").write(src)
    subprocess.run([srcml, "www/a.cpp", "-o", "www/a.xml"], check=True)
    xml = open("www/a.xml", "rb").read()
    open("www/a.xml.gz", "wb").write(gzip.compress(xml))
    for name in ("a.xml", "a.xml.gz"):
        url = f"http://127.0.0.1:{s.server_port}/{name}"
        data = open("www/" + name, "rb").read()
        tosrc(f"URL {name} {len(data)}", src, [url])
        tosrc(f"local {name} {len(data)}", src, ["www/" + name])
        tosrc(f"stdin pipe {name} {len(data)}", src, [], input=data)
        run(f"URL query {name} {len(data)}", count, ["--xpath=//src:decl_stmt", url])
        run(f"local query {name} {len(data)}", count, ["--xpath=//src:decl_stmt", "www/" + name], stdin=subprocess.DEVNULL)
print("RESULT", bad, "bad")
sys.exit(bad != 0)
