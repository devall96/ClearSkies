#!/bin/bash
# Every automatic check of Clear Skies in one go. Run it before every push, on the exact commit:
#
#     scripts/check.sh
#
# It runs all checks, then lists what failed (exit code 1) and what it can't check. No sound, no windows, and
# nothing written in the repo that git doesn't ignore.
# Needs: git, python3, and on Linux a C compiler, the Vulkan loader with a driver, and shaderc
# (Ubuntu: gcc libc6-dev libvulkan1 mesa-vulkan-drivers libshaderc1).
# Works with macOS's old bash 3.2 too, so: no associative arrays, no mapfile, no ${x,,}.
# If a check is wrong, fix the check in the same commit and say why. Never loosen one to get a push through.
set -u
cd "$(dirname "$0")/.." || exit 1
renice -n 10 $$ >/dev/null 2>&1 # (a game or a build next to it goes first)
export LC_ALL=C.UTF-8 PYTHONUTF8=1 PYTHONDONTWRITEBYTECODE=1 GIT_OPTIONAL_LOCKS=0
[ "$(uname)" = Darwin ] && export LC_ALL=en_US.UTF-8

for tool in git python3; do
    command -v "$tool" >/dev/null 2>&1 || { echo "check: $tool is missing, and every check needs it"; exit 1; }
done
git rev-parse --git-dir >/dev/null 2>&1 || { echo "check: this isn't a git checkout"; exit 1; }

TMP=$(mktemp -d "${TMPDIR:-/tmp}/check.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
trap 'exit 130' INT TERM
FAILED=
SKIPPED=
START=$SECONDS

run() { # name, command...: runs one check and remembers how it went
    local name=$1 from=$SECONDS code
    shift
    "$@" >"$TMP/out" 2>&1 </dev/null
    code=$?
    if [ $code = 0 ]; then
        printf 'ok    %s (%ss)\n' "$name" $((SECONDS - from))
    else
        printf 'FAIL  %s (%ss)\n' "$name" $((SECONDS - from))
        grep -v '^NOTCHECKED: ' "$TMP/out" | tail -n 45 | cut -c1-400 | sed 's/^/      /'
        FAILED="$FAILED  - $name
"
    fi
    sed -n 's/^NOTCHECKED: //p' "$TMP/out" >"$TMP/skipped"
    while IFS= read -r line; do not_checked "$line"; done <"$TMP/skipped"
}

not_checked() { SKIPPED="$SKIPPED${SKIPPED:+; }$1"; }
missing() { echo "$1 is missing. $2"; return 1; }
py() { python3 -I "$TMP/checks.py" "$@"; }
# (what git sees: its status, and the contents of changed files)
state() { git status --porcelain; git diff HEAD | cksum; }

cat >"$TMP/checks.py" <<'PYTHON'
import html, json, os, re, struct, subprocess, sys
import xml.etree.ElementTree as ET
from html.parser import HTMLParser

OWNER = "devall96"
problems = []


def bad(msg):
    problems.append(msg)


def not_checked(what):
    print("NOTCHECKED: " + what)


def git(*args):
    return subprocess.run(("git",) + args, stdout=subprocess.PIPE, check=True).stdout


def names(*args):
    return [os.fsdecode(n) for n in git("ls-files", "-z", *args).split(b"\0") if n]


# What will be pushed (tracked), and that plus new files that aren't ignored.
SUBMODULES = [os.fsdecode(l.split(b"\t", 1)[1]) for l in git("ls-files", "-s", "-z").split(b"\0") if l.startswith(b"160000")]
TRACKED = [n for n in names() if n not in SUBMODULES]
ALL = [n for n in sorted(set(TRACKED + names("-o", "--exclude-standard"))) if os.path.isfile(n)]


def raw(name):
    with open(name, "rb") as f:
        return f.read()


def text(name):
    return raw(name).decode("utf-8-sig")


def is_text(data):
    return b"\0" not in data[:8000]


def ending(*suffixes):
    return [n for n in ALL if n.lower().endswith(suffixes)]


def line_of(s, pos):
    return s.count("\n", 0, pos) + 1


def only(pattern, name, flags=re.M):
    """The one value a file gives for something; a problem if it isn't there."""
    m = re.search(pattern, text(name), flags)
    if not m:
        bad("%s: can't find /%s/ (moved or renamed? then update scripts/check.sh)" % (name, pattern))
        return ""
    return m.group(1)


# ---- checks every project gets ----

def check_leftovers():
    """Conflict markers, and files that never belong in git."""
    for n in ALL:
        data = raw(n)
        if is_text(data):
            for i, line in enumerate(data.split(b"\n"), 1):
                if re.match(rb"(<{7}|>{7}|\|{7})( |\r?$)", line):
                    bad("%s:%d: conflict marker" % (n, i))
        if re.search(r"(\.(orig|rej|bak|swp|tmp|pem|key|keystore|jks|pfx)|~|/\.DS_Store|/Thumbs\.db|(^|/)\.env)$", n):
            bad("%s: a leftover or private file" % n)


PLACEHOLDER_USERS = {"user", "username", "you", "yourname", "your-name", "name", "me", "deck", "runner", "shared", "public"}
NOT_PEOPLE = set()  # (words after /Users/ that are part of a web address)
PATHS = re.compile(rb"(?:/home/|/Users/|[A-Za-z]:(?:\\{1,2}|/)Users(?:\\{1,2}|/))([A-Za-z0-9][A-Za-z0-9._-]*)")
EMAIL = re.compile(rb"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}")
PRIVATE = [
    ("a Tailscale name", re.compile(rb"\b[a-z0-9-]+\.ts\.net\b")),
    ("a Tailscale address", re.compile(rb"\b100\.(?:6[4-9]|[7-9]\d|1[01]\d|12[0-7])\.\d{1,3}\.\d{1,3}\b")),
    ("a home network address", re.compile(rb"\b192\.168\.(?!0\.0\b|1\.\d{1,3}\b|x)\d{1,3}\.\d{1,3}\b")),
    ("a GitHub token", re.compile(rb"\b(?:gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{30,})")),
    ("an API key", re.compile(rb"\b(?:sk-[A-Za-z0-9_-]{24,}|AKIA[0-9A-Z]{16}|AIza[0-9A-Za-z_-]{35})\b")),
    ("a private key", re.compile(rb"-----BEGIN [A-Z ]*PRIVATE KEY-----")),
]


def noreply(mail):
    mail = mail.lower()
    return mail.endswith("@users.noreply.github.com") or mail in ("noreply@github.com", "noreply@anthropic.com")


def private_in(data, where, emails=True):
    def at(m):
        return "%s:%d" % (where, data.count(b"\n", 0, m.start()) + 1) if is_text(data) else where
    for m in PATHS.finditer(data):
        # ($TMP/home/x in a script is no one's home; in a program or picture any letter can come before the path)
        if is_text(data) and re.match(rb"[\w}]", data[max(0, m.start() - 1):m.start()] or b" "):
            continue
        if m.group(1).decode().lower().rstrip(".") not in PLACEHOLDER_USERS | NOT_PEOPLE:
            bad("%s: a personal folder: %s" % (at(m), m.group().decode()))
    host = os.uname().nodename.split(".")[0]
    if len(host) > 5 and re.search(r"[-\d]", host) and not host.startswith(("runner", "fv-az", "ip-")):
        for m in re.finditer(rb"(?i)\b" + re.escape(host.encode()) + rb"\b", data):
            bad("%s: this computer's name" % at(m))
    if not is_text(data):
        return
    for what, pattern in PRIVATE:
        for m in pattern.finditer(data):
            bad("%s: %s: %s" % (at(m), what, m.group().decode()[:24]))
    for m in EMAIL.finditer(data) if emails else []:
        mail = m.group().decode().lower()
        if not noreply(mail) and mail not in KNOWN_EMAILS and not re.search(r"@(.*\.)?example\.(com|org|net)$", mail) \
                and not re.search(r"\.(png|jpe?g|webp|svg|ttf|git)$", mail):
            bad("%s: an email address: %s" % (at(m), mail))


def exif(data):
    """True if a picture carries an EXIF block (camera, place, date, software)."""
    if data[:2] == b"\xff\xd8":
        i = 2
        while i + 4 <= len(data) and data[i] == 0xFF and data[i + 1] != 0xDA:
            size = struct.unpack(">H", data[i + 2:i + 4])[0]
            if data[i + 1] == 0xE1 and data[i + 4:i + 8] == b"Exif":
                return True
            i += 2 + size
    elif data[:8] == b"\x89PNG\r\n\x1a\n":
        i = 8
        while i + 8 <= len(data):
            size, kind = struct.unpack(">I4s", data[i:i + 8])
            if kind == b"eXIf":
                return True
            i += 12 + size
    elif data[:4] == b"RIFF" and data[8:12] == b"WEBP":
        i = 12
        while i + 8 <= len(data):
            kind, size = struct.unpack("<4sI", data[i:i + 8])
            if kind == b"EXIF":
                return True
            i += 8 + size + (size & 1)
    return False


def check_personal():
    """Personal data in the files, and in the commits GitHub doesn't have yet."""
    for n in ALL:
        data = raw(n)
        private_in(data, n)
        private_in(n.encode(), "file name " + n)
        if exif(data):
            bad("%s: the picture has EXIF data (camera, place, date): strip it" % n)
    remotes = git("for-each-ref", "refs/remotes").strip()
    which = ["HEAD", "--not", "--remotes"] if remotes else ["-1", "HEAD"]
    log = git("log", "--format=%h%x01%ae%x01%ce%x01%B%x02", *which).decode("utf-8", "replace")
    count = 0
    for entry in log.split("\x02"):
        if not entry.strip():
            continue
        commit, author, committer, body = entry.strip().split("\x01", 3)
        count += 1
        for who, mail in (("author", author), ("committer", committer)):
            if not noreply(mail):
                bad("commit %s: the %s email isn't a GitHub noreply address" % (commit, who))
        private_in(body.encode(), "message of commit " + commit)
    print("%d files, %d commit(s) not on GitHub yet" % (len(ALL), count))


def no_doubles(pairs):
    seen = {}
    for k, v in pairs:
        if k in seen:
            raise ValueError("the key %r is there twice" % k)
        seen[k] = v
    return seen


def yaml_loader():
    try:
        import yaml
    except ImportError:
        return None

    class Strict(yaml.SafeLoader):
        pass

    def mapping(loader, node):
        loader.flatten_mapping(node)
        return no_doubles([(loader.construct_object(k, True), loader.construct_object(v, True)) for k, v in node.value])
    Strict.add_constructor(yaml.resolver.BaseResolver.DEFAULT_MAPPING_TAG, mapping)
    return lambda s: yaml.load(s, Strict)


def shell_ok(source, where, shell):
    r = subprocess.run([shell, "-n"], input=source.encode(), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        bad("%s: %s" % (where, r.stdout.decode("utf-8", "replace").strip().replace("\n", " | ")))


def check_syntax():
    """Every data file, script and workflow can be read by what reads it."""
    count = 0
    for n in ending(".json"):
        count += 1
        try:
            json.loads(text(n), object_pairs_hook=no_doubles)
        except ValueError as e:
            bad("%s: %s" % (n, e))
    for n in ending(".xml", ".axaml", ".csproj", ".props", ".targets", ".manifest", ".slnx", ".svg"):
        count += 1
        try:
            ET.fromstring(raw(n))
        except ET.ParseError as e:
            bad("%s: %s" % (n, e))
    for n in ending(".py"):
        count += 1
        try:
            compile(raw(n), n, "exec", dont_inherit=True)
        except SyntaxError as e:
            bad("%s:%s: %s" % (n, e.lineno, e.msg))
    toml = ending(".toml")
    if toml:
        try:
            import tomllib
        except ImportError:
            not_checked("TOML files (Python older than 3.11)")
        else:
            for n in toml:
                count += 1
                try:
                    tomllib.loads(text(n))
                except ValueError as e:
                    bad("%s: %s" % (n, e))
    # Shell scripts, by their first line
    for n in ALL:
        data = raw(n)
        m = re.match(rb"(?:\xef\xbb\xbf)?#! ?(\S+)(?: (\S+))?", data)
        if m and is_text(data):
            shell = (m.group(2) if m.group(1).endswith(b"env") and m.group(2) else m.group(1)).rsplit(b"/", 1)[-1].decode()
            if shell in ("sh", "bash"):
                count += 1
                if b"\r\n" in data:
                    bad("%s: Windows line endings in a shell script" % n)
                shell_ok(data.decode("utf-8-sig"), n, shell)
    # Workflows and the other YAML files
    load = yaml_loader()
    if not load:
        not_checked("YAML files and the shell steps in the workflows (Python has no yaml module: python3-yaml)")
    for n in ending(".yml", ".yaml") if load else []:
        count += 1
        try:
            doc = load(text(n))
        except Exception as e:
            bad("%s: %s" % (n, " ".join(str(e).split())))
            continue
        if n.startswith(".github/workflows/"):
            workflow(n, doc)
    print("%d files and scripts read" % count)


def workflow(n, doc):
    jobs = doc.get("jobs") or {}
    if not jobs:
        bad("%s: no jobs" % n)
    for job, j in jobs.items():
        needs = j.get("needs") or []
        for need in [needs] if isinstance(needs, str) else needs:
            if need not in jobs:
                bad("%s: job %s needs %s, which isn't there" % (n, job, need))
        windows = "windows" in str(j.get("runs-on", ""))
        default = ((j.get("defaults") or {}).get("run") or {})
        for step in j.get("steps") or []:
            run = step.get("run")
            if not run:
                continue
            where = "%s, %s: %s" % (n, job, step.get("name", "a step"))
            shell = step.get("shell") or default.get("shell") or ("pwsh" if windows else "bash")
            plain = re.sub(r"\$\{\{.*?\}\}", "X", run)
            if shell in ("bash", "sh"):
                shell_ok(plain, where, "bash")
            # Files of this repo that the step runs
            inside = default.get("working-directory", "")
            for m in re.finditer(r"(?:^|[\s;&(])((?:\./|\.github/|tools/|tests/|scripts/)[\w./-]+\.(?:sh|py|ps1)|\./\w+)(?=[\s;)]|$)", plain):
                path = os.path.normpath(os.path.join(inside, m.group(1)))
                before = plain[:m.start(1)].rstrip(" ").rsplit(None, 1)[-1:]
                if path not in TRACKED and "out/" not in path:
                    bad("%s: runs %s, which isn't in the repo" % (where, path))
                elif path in TRACKED and shell in ("bash", "sh") and before not in (["bash"], ["sh"], ["python3"], ["python"]) \
                        and not git("ls-files", "-s", "--", path).startswith(b"100755") and "chmod" not in plain:
                    bad("%s: runs %s, which isn't marked executable in git" % (where, path))


def slug(heading):
    s = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", heading)
    s = re.sub(r"<[^>]*>|[`*]", "", s).strip().lower()
    return "".join(c if c.isalnum() or c in "-_" else "-" if c == " " else "" for c in s)


class Page(HTMLParser):
    def __init__(self, source):
        super().__init__(convert_charrefs=True)
        self.links, self.ids = [], []
        self.feed(source)

    def handle_starttag(self, tag, attrs):
        for k, v in attrs:
            if not v:
                continue
            if k in ("id", "name") and not (k == "name" and tag in ("meta", "input")):
                self.ids.append(v)
            if k in ("href", "src", "poster", "data-src") or (k == "content" and v.startswith("http")):
                self.links.append((self.getpos()[0], v))
            if k == "srcset":
                self.links += [(self.getpos()[0], p.split()[0]) for p in v.split(",") if p.strip()]
            if k == "style":
                self.links += [(self.getpos()[0], u) for u in re.findall(r"url\(['\"]?([^'\")]+)", v)]


def md_parts(source):
    """Links and anchors of a Markdown file, code left out."""
    blank = lambda m: re.sub(r"[^\n]", " ", m.group())
    s = re.sub(r"^( *(?:> ?)*)(```|~~~).*?^\1\2 *$", blank, source, flags=re.M | re.S)
    anchors, seen = set(), {}
    for m in re.finditer(r"^(?:> ?)*#{1,6} +(.+?) *#* *$", s, re.M):
        a = slug(m.group(1))
        anchors.add(a + ("-%d" % seen[a] if a in seen else ""))
        seen[a] = seen.get(a, 0) + 1
    s = re.sub(r"(`+)(?!`).*?(?<!`)\1(?!`)", blank, s)
    links = [(line_of(s, m.start()), m.group(1)) for m in re.finditer(r"\]\(\s*<?([^)\s>]+)>?(?:\s+\"[^\"]*\")?\s*\)", s)]
    links += [(line_of(s, m.start()), m.group(1)) for m in re.finditer(r"^\[[^\]]+\]:\s*(\S+)", s, re.M)]
    page = Page(s)
    return links + page.links, anchors | set(page.ids)


def check_links():
    """Links and pictures of the README, the docs and the web page that point into this repo."""
    pages = {}
    for n in ending(".md"):
        if not n.startswith("third_party/"):
            pages[n] = md_parts(text(n))
    for n in ending(".html"):
        p = Page(text(n))
        for i in set(p.ids):
            if p.ids.count(i) > 1:
                bad("%s: id=\"%s\" is there %d times" % (n, i, p.ids.count(i)))
        css = [(line_of(text(n), m.start()), m.group(1)) for m in re.finditer(r"url\(['\"]?(?!data:|#)([^'\")\s]+)", text(n))]
        pages[n] = (p.links + css, set(p.ids))
    have = set(TRACKED)
    folders = {n[:i] for n in TRACKED for i, c in enumerate(n) if c == "/"} | {"."}
    site = re.compile(r"https?://%s\.github\.io/%s(?:/|$)" % (OWNER, REPO), re.I)
    blob = re.compile(r"https?://(?:github\.com/%s/%s/(?:blob|tree|raw)|raw\.githubusercontent\.com/%s/%s)/(?:main|HEAD)/" % (OWNER, REPO, OWNER, REPO), re.I)
    count = 0
    for n, (links, _) in sorted(pages.items()):
        for line, link in links:
            link = html.unescape(link)
            base = os.path.dirname(n)
            if site.match(link):
                link, base = site.sub("", link), "docs"
            elif blob.match(link):
                link, base = blob.sub("", link), ""
            elif re.match(r"[a-zA-Z][a-zA-Z0-9+.-]*:|//", link):
                continue
            path, _, anchor = link.partition("#")
            path = re.sub(r"%([0-9A-Fa-f]{2})", lambda m: chr(int(m.group(1), 16)), path.split("?")[0])
            # GitHub's own pages, written relative to the README (../../issues)
            if re.match(r"(\.\./)+(issues|releases|wiki|discussions|actions)", path):
                continue
            count += 1
            target = os.path.normpath(os.path.join(base, path.lstrip("/"))) if path or base == "docs" and not anchor else n
            if any(target == s or target.startswith(s + "/") for s in SUBMODULES):
                if os.listdir(target.split("/")[0]) and not os.path.exists(target):
                    bad("%s:%d: %s isn't in the submodule" % (n, line, link))
                continue
            if target in folders:
                if base == "docs" or n.endswith(".html"):
                    target = os.path.normpath(target + "/index.html")
                elif not anchor:
                    continue
            if target not in have:
                close = [h for h in have if h.lower() == target.lower()]
                extra = " (it's %s: capitals count on GitHub)" % close[0] if close else " (new, not added to git)" if target in ALL else ""
                bad("%s:%d: %s isn't in the repo%s" % (n, line, target, extra))
            elif anchor and target in pages and anchor not in pages[target][1] and anchor.lower() not in pages[target][1]:
                bad("%s:%d: no #%s in %s" % (n, line, anchor, target))
    print("%d links into the repo, on %d pages" % (count, len(pages)))


def check_code_paths(*sources):
    """Files that the docs name in `code` exist (tools/x.sh, docs/y.md...)."""
    tops = {n.split("/")[0] for n in TRACKED if "/" in n}
    have = set(TRACKED) | {n[:i] for n in TRACKED for i, c in enumerate(n) if c == "/"}
    for n in sources:
        for m in re.finditer(r"`([\w.-]+(?:[/\\][\w.-]+)+\.\w+)(?=[` ])", text(n)):
            path = m.group(1).replace("\\", "/")
            if path.split("/")[0] in tops and path not in have:
                if subprocess.run(["git", "check-ignore", "-q", path]).returncode:
                    bad("%s:%d: names %s, which isn't in the repo" % (n, line_of(text(n), m.start()), path))


def check_release_notes(version, notes, asset):
    """The notes of the current version: they exist, and every download link in them is that version's."""
    if notes not in TRACKED:
        bad("no %s for version %s" % (notes, version))
        return
    s = text(notes)
    if version not in s.split("\n")[0]:
        bad("%s: the first line doesn't say %s" % (notes, version))
    links = re.findall(r"github\.com/%s/%s/releases/download/v([^/]+)/([^)\s\"]+)" % (OWNER, REPO), s)
    if not links:
        bad("%s: no download links" % notes)
    for v, name in links:
        if v != version or (re.search(r"\d+\.\d+\.\d+", name) and version not in name):
            bad("%s: a download link of another version: v%s/%s" % (notes, v, name))
        elif not re.search(asset, name):
            bad("%s: %s isn't a file the release has" % (notes, name))


def limited(seconds, *command):
    """Runs a command, and stops it and everything it started if it takes too long."""
    import signal
    p = subprocess.Popen(command, stdin=subprocess.DEVNULL, start_new_session=True)
    try:
        sys.exit(p.wait(float(seconds)))
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
        print("stopped: still running after %s s: %s" % (seconds, " ".join(command)))
        sys.exit(1)

# ---- Clear Skies' own ----

REPO = "ClearSkies"
# Addresses that belong in the files (licences and credits)
KNOWN_EMAILS = {"slouken@libsdl.org"}  # (SDL's licence)


def check_versions():
    """One version in both launchers, the Windows file details, the changelog, the notes, the README and the web page."""
    v = only(r'^#define APP_VERSION "([^"]+)"', "src/launcher_sdl.c")
    commas = v.replace(".", ",") + ",0"
    for n, pattern, want in (
            ("src/launcher.c", r'^#define APP_VERSION L"([^"]+)"', v),
            ("src/launcher.rc", r'"FileVersion", "([^"]+)"', v),
            ("src/launcher.rc", r'"ProductVersion", "([^"]+)"', v),
            ("src/launcher.rc", r"^FILEVERSION (\S+)", commas),
            ("src/launcher.rc", r"^PRODUCTVERSION (\S+)", commas),
            ("src/launcher.manifest", r'name="ClearSkies\.Launcher" version="([^"]+)"', v + ".0"),
            ("CHANGELOG.md", r"^## (\d\S*)", v),
            ("README.md", r"\*\*New in (\d+\.\d+\.\d+)", v),
            ("README.md", r"ClearSkies-(\d[\d.]*)-x86_64\.AppImage", v),
            ("docs/index.html", r"<b>New in (\d+\.\d+\.\d+):</b>", v),
            ("docs/index.html", r">Get (\d+\.\d+\.\d+)</a>", v)):
        got = only(pattern, n)
        if got and got != want:
            bad("%s says %s, src/launcher_sdl.c says %s (/%s/)" % (n, got, v, pattern))
    check_release_notes(v, ".github/release-notes/v%s.md" % v, r"^ClearSkies-[\d.]+(\.zip|-x86_64\.AppImage)$")
    # Both downloads carry the same shaderc
    tags = set(re.findall(r"--branch (v\S+) https://github\.com/google/shaderc", text(".github/workflows/linux.yml")))
    tag = only(r"^SHADERC_TAG=(\S+)", "tools/appimage.sh")
    if tags != {tag}:
        bad("Windows gets shaderc %s (linux.yml), Linux %s (tools/appimage.sh)" % (", ".join(sorted(tags)) or "?", tag))


def check_presets(built):
    """The presets are the same everywhere: Cemu's files, the generated code, the ini, the README and the Lab."""
    for n in ("src/cemu_presets.h", "clearskies.ini"):
        if raw(n).replace(b"\r\n", b"\n") != raw(os.path.join(built, n)).replace(b"\r\n", b"\n"):
            bad("%s isn't what tools/gen_presets.py makes of third_party/cemu: run it, or undo the edit" % n)
    header = text("src/cemu_presets.h")
    table = header[header.index("k_presets[] = {"):header.index("#define CLARITY_NPRESETS")]
    code = re.findall(r'^    \{"(\w+)", "', table, re.M)
    params = len(re.findall(r"^    \{\"\w+\", '\w'\},", header, re.M))
    readme = text("README.md")
    section = readme[readme.index("\n## The presets"):]
    listed = re.findall(r"^\| `(\w+)` \|", section[:section.index("\n## ", 5)], re.M)
    if set(code) ^ (set(listed) - {"off"}):
        bad("README.md's table and the code have different presets: %s" % ", ".join(sorted(set(code) ^ (set(listed) - {"off"}))))
    for words in ("all %d of its presets" % len(code), "All %d presets" % len(code), "All %d of Clarity's settings" % params):
        if words not in readme:
            bad("README.md doesn't say '%s', the number in the code" % words)
    expected = only(r'--list \| wc -l\)" = (\d+)', "tests/appimage_test.sh")
    if expected and int(expected) != len(code) + 1:
        bad("tests/appimage_test.sh expects %s looks, there are %d and off" % (expected, len(code)))
    # The Lab: every look at every place, with HDR on and off
    lab = json.loads(text("docs/lab/data.json"))
    looks, places = [x["id"] for x in lab["looks"]], [x["id"] for x in lab["places"]]
    if set(looks) - {"own"} != set(code) - {"custom"}:
        bad("docs/lab/data.json and the code have different looks: %s" % ", ".join(sorted((set(looks) - {"own"}) ^ (set(code) - {"custom"}))))
    want = {"docs/lab/f/%s/%s_%s.webp" % (p, hdr, look) for p in places for hdr in ("on", "off") for look in looks}
    have = {n for n in TRACKED if n.startswith("docs/lab/f/")}
    for n in sorted(want - have):
        bad("%s is missing: the Lab shows it" % n)
    for n in sorted(have - want):
        bad("%s isn't shown by the Lab" % n)


def check_docs():
    check_code_paths("README.md", "CHANGELOG.md")
    # What build.sh, build.ps1 and appimage.sh put in the downloads is there
    for n in ("build.sh", "build.ps1", "tools/appimage.sh"):
        for m in re.finditer(r"(?<![\w$/\\}-])(?:\$ROOT/|\$root\\)?((?:src|tests|tools|docs|third_party)[/\\][\w./\\-]+\.\w+)", text(n)):
            path = m.group(1).replace("\\", "/")
            if path not in TRACKED and not path.startswith("tools/zig/"):
                bad("%s:%d: uses %s, which isn't in the repo" % (n, line_of(text(n), m.start()), path))


def copy_source(dest):
    """What a build needs, copied out: build.sh writes into its own folder."""
    import shutil
    for n in ALL:
        if not n.startswith(("docs/", ".github/")):
            os.makedirs(os.path.join(dest, os.path.dirname(n)), exist_ok=True)
            shutil.copy2(n, os.path.join(dest, n))

if __name__ == "__main__":
    globals()[sys.argv[1]](*sys.argv[2:])
    for p in problems[:40]:
        print(p)
    if len(problems) > 40:
        print("... and %d more" % (len(problems) - 40))
    sys.exit(1 if problems else 0)
PYTHON

state >"$TMP/before"
echo "Clear Skies, commit $(git rev-parse --short HEAD)$(git status --porcelain | grep -q . && echo ' with changes that are not committed')"

run "no conflict markers or leftover files" py check_leftovers
run "no personal data in files or new commits" py check_personal
run "data files, scripts and workflows can be read" py check_syntax
run "links and pictures in README, docs and web page" py check_links
run "files the docs and build scripts name exist" py check_docs
run "version numbers agree" py check_versions

BUILD=$TMP/build
mkdir "$BUILD"
py copy_source "$BUILD"

generate() { (cd "$BUILD" && python3 -I tools/gen_presets.py); }
run "the presets can be made from Cemu's files" generate
run "presets agree: code, ini, README, Lab" py check_presets "$BUILD"

build_layer() {
    command -v "${CC:-cc}" >/dev/null 2>&1 || { missing "A C compiler" "On Ubuntu: gcc and libc6-dev."; return 1; }
    (cd "$BUILD" && sh ./build.sh) >"$TMP/build.txt" 2>&1 || { cat "$TMP/build.txt"; return 1; }
    ! grep 'warning:' "$TMP/build.txt"
}

exports() { # build.sh: only the loader's entry points may be visible, or the game's own Vulkan calls get mixed up
    command -v nm >/dev/null 2>&1 || { missing "nm" "On Ubuntu: binutils."; return 1; }
    nm -D --defined-only "$BUILD/dist/ClearSkies-linux/libclearskies_layer.so" | awk '{ print $NF }' | sort >"$TMP/exports"
    cat "$TMP/exports"
    [ "$(wc -l <"$TMP/exports")" -eq 3 ] && ! grep -qv '^vk' "$TMP/exports"
}

layer_test() { # every preset through the layer, as tests/run_tests.sh does it in CI
    local d found= icd
    ldconfig -p 2>/dev/null | grep -q 'libvulkan\.so\.1' || { missing "The Vulkan loader" "On Ubuntu: libvulkan1 and mesa-vulkan-drivers."; return 1; }
    # shaderc: the system's, else the one tools/appimage.sh built, else the one in an unpacked Savage Wind
    if ! ldconfig -p | grep -Eq 'libshaderc(_shared)?\.so'; then
        for d in "${CLEARSKIES_SHADERC:-/nowhere}" build/appimage/shaderc "$HOME/Recomp Library/savagewindrecomp/usr/lib" \
            "$HOME/Games/Recomp Library/savagewindrecomp/usr/lib"; do
            [ -f "$d/libshaderc_shared.so.1" ] && { found=$(cd "$d" && pwd); break; }
        done
        [ -n "$found" ] || { missing "shaderc" "On Ubuntu: libshaderc1. Or set CLEARSKIES_SHADERC to a folder with libshaderc_shared.so.1."; return 1; }
    fi
    # Mesa's software driver when it's there, as in CI: the graphics card is left alone
    for icd in /usr/share/vulkan/icd.d/lvp_icd*.json; do
        [ -f "$icd" ] && export VK_DRIVER_FILES="$icd" VK_ICD_FILENAMES="$icd"
    done
    py limited 90 env -u DISPLAY -u WAYLAND_DISPLAY sh "$BUILD/tests/run_tests.sh" ${found:+"$found"}
}

if [ "$(uname)" = Linux ]; then
    run "the layer builds without warnings" build_layer
    if [ -x "$BUILD/build/layer_test" ]; then
        run "the layer shows only its three entry points" exports
        run "every preset, both games and the dump, on Vulkan" layer_test
    else
        not_checked "the layer's tests (the build failed)"
    fi
else
    not_checked "building the layer and testing every preset on Vulkan (only on Linux)"
fi
not_checked "PowerShell syntax of the .ps1 files and the workflow's Windows steps"

nothing_written() {
    state >"$TMP/after"
    cmp -s "$TMP/before" "$TMP/after" || { echo "The checks changed files in the repo:"; diff "$TMP/before" "$TMP/after"; return 1; }
}
run "the checks left the repo as it was" nothing_written

echo
not_checked "both launcher programs (src/launcher.c needs Zig for Windows, src/launcher_sdl.c needs SDL3: the GitHub workflow builds both); the finished AppImage (tests/appimage_test.sh) and the Windows zip; a real game: Savage Wind and TOTK, HDR on and off, every brightness, as administrator and not, with frame times, and how it looks"
if [ -n "$FAILED" ]; then
    printf 'FAILED after %ss:\n%s' $((SECONDS - START)) "$FAILED"
else
    echo "All checks passed in $((SECONDS - START))s."
fi
echo "NOT CHECKED HERE: $SKIPPED."
[ -z "$FAILED" ]
