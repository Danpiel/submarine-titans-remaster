"""test_updates.py <Setup.exe or Setup-linux.run>: what the installer says about new versions, with a stand-in for GitHub."""
import sys, os, json, subprocess, tempfile, threading, http.server
program = os.path.abspath(sys.argv[1]); failed = 0
def check(name, ok, *info):
    global failed; failed += not ok; print('ok    ' if ok else 'FAILED', name, *(() if ok else info))
RELEASES = [dict(tag_name='v' + v, draft=v == '99.11.0', prerelease=False, body=b.replace('\n', '\r\n'), assets=[]) for v, b in (
    ('99.11.0', 'New in 99.11.0: a draft'), ('99.9.0', 'x\n\nNew in 99.9:\n\n* **One** thing\n* `Two`\n\nNew in 99.8: old\n\n---\n\nНовое в 99.9: да'), ('99.10.0', '**New in 99.10.0:** see [this](https://x). Good.\n\nNew in 99.9:\n\n* **One** thing'), ('1.0.0', 'New in 1.0.0: nothing'))]
class Latest(http.server.BaseHTTPRequestHandler):      # stands in for GitHub: /<version>/releases/latest leads to that version
    def do_HEAD(self): v = self.path.split('/')[1]; self.send_response(302 if v != 'none' else 404); self.send_header('Location', 'http://localhost/releases/tag/v' + v); self.end_headers()
    def do_GET(self): self.send_response(200); self.end_headers(); self.wfile.write(json.dumps(RELEASES).encode())
    def log_message(self, *a): pass
server = http.server.HTTPServer(('127.0.0.1', 0), Latest); threading.Thread(target=server.serve_forever, daemon=True).start()
def asked(version, port=server.server_port):
    r = subprocess.run([*([sys.executable] if program.endswith('.run') else []), program, '--check-updates'], stdout=subprocess.PIPE, env=dict(os.environ, ST_SETUP_LANGUAGE='en', ST_UPDATES='http://127.0.0.1:%d/%s' % (port, version))); return r.returncode, r.stdout.decode('utf-8').strip()
r = asked('99.10.0'); check('tells of a new version', r[0] == 0 and 'new version 99.10.0: https://github.com/Danpiel/' in r[1], r)
check('and of the changes since the own one', [l.strip(' •') for l in r[1].split('\n')[1:] if l.strip()] == ['Version 99.10.0', 'see this. Good.', 'Version 99.9.0', 'One thing', 'Two'], r)
r = asked('1.0.9'); check('an older release is no new version', r[0] == 0 and 'no newer' in r[1], r)
r = asked(r[1].split(':')[0]); check('nor is the same one', r[0] == 0 and 'no newer' in r[1], r)
for what, r in (('no release', asked('none')), ('a strange answer', asked('next')), ('no internet', asked('99.0.0', 9))): check(what + ': says so and goes on', r[0] == 1 and 'Could not' in r[1], r)
# A commit of this project with its signature by the release key, and the same with one bit changed somewhere
here = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'signed', 'commit'); text, sig = (open(here + e, 'rb').read() for e in ('', '.sig'))
def good(text, sig):
    with tempfile.TemporaryDirectory() as d:
        for e, b in (('', text), ('.sig', sig)):
            with open(os.path.join(d, 'x' + e), 'wb') as f: f.write(b)
        return subprocess.run([*([sys.executable] if program.endswith('.run') else []), program, '--verify', os.path.join(d, 'x')], stdout=subprocess.PIPE).stdout.decode().strip()
def changed(b, i): return b[:i] + bytes([b[i] ^ 1]) + b[i + 1:]
check('the real signature is good', good(text, sig) == 'good')
bad = {'text': (changed(text, 50), sig), 'longer text': (text + b'x', sig), 'empty': (text, b''), 'cut off': (text, sig[:-5]), 'longer': (text, sig + sig)}; bad.update({'byte %d' % i: (text, changed(sig, i)) for i in (0, 1, 3, 5, 10, len(sig) - 60, len(sig) - 10, len(sig) - 1)})
results = {n: good(*b) for n, b in bad.items()}; check('no other one is', set(results.values()) == {'BAD'}, results)
sys.exit(failed > 0)
