# Source through srcml stdin (pipe and redirected file) and through a URL
import functools, gzip, http.server, io, subprocess, sys, tarfile, threading, os
srcml = sys.argv[1]
os.makedirs("www", exist_ok=True)
class H(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass
s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(H, directory="www"))
threading.Thread(target=s.serve_forever, daemon=True).start()
def run(label, expect, args, **kw):
    try:
        x = subprocess.run([srcml] + args, capture_output=True, timeout=60, **kw)
    except subprocess.TimeoutExpired:
        print("BAD ", label, "timeout"); return
    got = x.stdout.count(b"<decl_stmt>")
    print("ok  " if got == expect else "BAD ", label, f"declarations {got} of {expect}, exit {x.returncode}", x.stderr[:200] if got != expect else "", flush=True)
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
