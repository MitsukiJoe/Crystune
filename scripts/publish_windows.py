"""Check a Windows CI build, or authorize its publication with a local CNG key."""

import argparse
import base64
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import tomllib
from urllib.error import HTTPError
from urllib.parse import urlsplit
from urllib.request import build_opener, HTTPRedirectHandler, Request
from zipfile import BadZipFile, ZipFile

ROOT = Path(__file__).resolve().parents[1]
REPO = "MitsukiJoe/Crystune"
ARTIFACT = "crystune-windows-x64"
MIB = 1024 * 1024


def require(condition, message):
    if not condition:
        raise ValueError(message)


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


def version():
    with (ROOT / "core/Cargo.toml").open("rb") as manifest:
        value = tomllib.load(manifest)["package"]["version"]
    require(re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?", value), "Invalid version")
    return value


def pin():
    key = (ROOT / "platform/windows/UpdatePublicKey.hex").read_bytes().strip()
    require(re.fullmatch(b"[0-9a-f]{128}", key), "Invalid update public key")
    return key


def package_files():
    # Keep the packaging script's explicit allowlist as the single source of
    # truth. A change to its format must fail closed until both agree.
    script = (ROOT / "scripts/package-windows.ps1").read_text(encoding="utf-8")
    names = {s.replace("\\", "/") for s in re.findall(r'Relative = "([^"]+)"', script)}
    require({"Crystune.exe", "README.md", "LICENSE"} <= names, "Cannot read package allowlist")
    return names | {"docs/third-party-sources.zip"}


class ArtifactRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        # Only GitHub's short-lived artifact URL may leave the REST endpoint.
        # Authorization is set as an unredirected header on the original request.
        target = urlsplit(newurl)
        require(req.get_method() == "GET" and req.host == "api.github.com"
                and req.selector.endswith("/zip") and target.scheme == "https"
                and (target.hostname or "").endswith((".blob.core.windows.net", ".actions.githubusercontent.com")),
                "Unexpected GitHub redirect")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


class GitHub:
    def __init__(self):
        self.opener = build_opener(ArtifactRedirect)
        self.token = os.environ.get("GH_TOKEN")
        if not self.token and not os.environ.get("GITHUB_ACTIONS"):
            # Reuse the account already configured for this project's HTTPS
            # remote. Never read a URL from the checkout or persist credentials.
            auth = subprocess.run(["git", "credential", "fill"], cwd=ROOT, text=True,
                                  input=f"url=https://github.com/{REPO}.git\n\n",
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                  env={**os.environ, "GIT_TERMINAL_PROMPT": "0", "GCM_INTERACTIVE": "never"})
            if auth.returncode == 0:
                self.token = next((s[9:] for s in auth.stdout.splitlines() if s.startswith("password=")), None)
        require(self.token, "Sign in to github.com with Git Credential Manager or set GH_TOKEN")

    def request(self, path, *, data=None, limit=4*MIB):
        req = Request(f"https://api.github.com/repos/{REPO}/{path}", data=data, headers={
            "User-Agent": "Crystune", "Accept": "application/vnd.github+json",
            "X-GitHub-Api-Version": "2022-11-28", "Content-Type": "application/json",
        })
        req.add_unredirected_header("Authorization", f"Bearer {self.token}")
        try:
            with self.opener.open(req, timeout=90) as response:
                result = response.read(limit + 1)
        except HTTPError as exc:
            raise ValueError(f"GitHub API returned HTTP {exc.code} for {path}") from None
        except OSError:
            raise ValueError(f"Could not reach GitHub for {path}") from None
        require(len(result) <= limit, "GitHub response exceeds the allowed size")
        return result

    def get(self, path):
        return json.loads(self.request(path))

    def download(self, artifact_id, size):
        return self.request(f"actions/artifacts/{artifact_id}/zip", limit=size)

    def dispatch(self, inputs):
        data = json.dumps({"ref": "main", "inputs": inputs}).encode()
        self.request("actions/workflows/release.yml/dispatches", data=data)
        print(f"Publication requested. Follow https://github.com/{REPO}/actions/workflows/release.yml")


def check_target(api, sha, ver):
    require(api.get("commits/main")["sha"] == sha, "Checkout must match the current main commit")
    tag = "tags/v" + ver
    refs = api.get(f"git/matching-refs/{tag}")
    require(not any(r["ref"] == f"refs/{tag}" for r in refs), "Tag already exists, choose a new version")


def check_run(run, sha):
    require(run["path"] == ".github/workflows/build.yml" and run["head_branch"] == "main"
            and run["head_repository"]["full_name"] == REPO and run["head_sha"] == sha
            and run["event"] in ("push", "workflow_dispatch")
            and run["status"] == "completed" and run["conclusion"] == "success",
            "Expected a successful main build for this commit")


def fetch(api, sha, run_id, artifact_id=None):
    # A run may have been retried or its artifacts deleted since local review.
    # Always re-read the exact run and compare the immutable artifact ID.
    run = api.get(f"actions/runs/{run_id}")
    check_run(run, sha)
    require(run["id"] == run_id, "Unexpected build ID")
    assets = api.get(f"actions/runs/{run_id}/artifacts?name={ARTIFACT}")["artifacts"]
    require(len(assets) == 1, "Expected exactly one Windows artifact")
    asset = assets[0]
    require(asset["name"] == ARTIFACT and asset["expired"] is False
            and (artifact_id is None or asset["id"] == artifact_id)
            and 0 < asset["size_in_bytes"] <= 80*MIB, "Invalid or expired build artifact")
    data = api.download(asset["id"], asset["size_in_bytes"])
    require(len(data) == asset["size_in_bytes"] and asset["digest"] == "sha256:" + hashlib.sha256(data).hexdigest(),
            "Artifact size or GitHub digest mismatch")
    return asset["id"], data


def checked_files(z, expected, limit):
    # Never extract paths supplied by an archive. Validate the complete member
    # set and total expanded size before decompressing any member.
    entries = z.infolist()
    require(len(entries) == len(expected) and {e.filename for e in entries} == expected
            and sum(e.file_size for e in entries) <= limit
            and all(e.orig_filename == e.filename and not e.is_dir() and not (e.flag_bits & 1)
                    and (e.external_attr >> 28) in (0, 8) for e in entries),
            "Unexpected, duplicate or oversized ZIP entries")


def unpack(data, ver, folder):
    base = f"Crystune-{ver}-windows-x64"
    name = base + ".zip"
    checksum = name + ".sha256"
    expected = {f"{base}/{s}" for s in package_files()}
    with ZipFile(io.BytesIO(data)) as outer:
        checked_files(outer, expected | {name, checksum}, 128*MIB)
        require(0 < outer.getinfo(name).file_size <= 32*MIB and outer.getinfo(checksum).file_size <= 512,
                "Invalid package size")
        payload = outer.read(name)
        digest = hashlib.sha256(payload).hexdigest()
        require(outer.read(checksum) == f"{digest}  {name}\n".encode(), "ZIP checksum mismatch")
        with ZipFile(io.BytesIO(payload)) as package:
            checked_files(package, expected, 96*MIB)
            for member in expected:
                content = package.read(member)
                require(outer.read(member) == content, "Archive differs from expanded Windows build")
                if member == base + "/Crystune.exe":
                    require(content.startswith(b"MZ") and pin() in content, "Missing embedded public key")
        (folder / name).write_bytes(payload)
        (folder / checksum).write_bytes(outer.read(checksum))
    print(f"Verified {name}  SHA-256 {digest}")
    return folder / name


def sign_or_verify(path, ver, channel, *, verify):
    mode = ["-VerifyOnly"] if verify else ["-LocalKeyName", "Crystune.Update.Signing.v1"]
    subprocess.run(["pwsh", "-NoProfile", "-NonInteractive", "-File", str(ROOT / "scripts/sign-update.ps1"),
                    "-Archive", str(path), "-Version", ver, "-Channel", channel, *mode], check=True)


def prepare(api, sha, ver, folder, *, publish=False, preview=False):
    check_target(api, sha, ver)
    query = f"branch=main&head_sha={sha}&status=success&per_page=20"
    runs = api.get(f"actions/workflows/build.yml/runs?{query}")["workflow_runs"]
    run = next((r for r in runs if r["event"] in ("push", "workflow_dispatch")), None)
    require(run, "No successful main build found. Run Build and test first.")
    check_run(run, sha)
    artifact_id, data = fetch(api, sha, run["id"])
    path = unpack(data, ver, folder)
    channel = "preview" if preview or "-" in ver else "stable"
    print(f"{channel} v{ver} from {sha}, run {run['id']}, artifact {artifact_id}", flush=True)
    if not publish:
        print("Dry run complete. Nothing signed or published.")
        return
    sign_or_verify(path, ver, channel, verify=False)
    sign_or_verify(path, ver, channel, verify=True)
    signature = Path(str(path) + ".sig").read_bytes()
    require(len(signature) == 64, "Invalid signature length")
    check_target(api, sha, ver)
    api.dispatch({"commit": sha, "run_id": str(run["id"]), "artifact_id": str(artifact_id),
                  "channel": channel, "signature": base64.b64encode(signature).decode("ascii")})


def verify_dispatch(api, sha, ver, folder):
    env = os.environ
    require(env["GITHUB_ACTIONS"] == "true" and env["GITHUB_REPOSITORY"] == REPO
            and env["GITHUB_REF"] == "refs/heads/main" and env["GITHUB_EVENT_NAME"] == "workflow_dispatch"
            and sha == env["GITHUB_SHA"] == env["SOURCE_COMMIT"], "Unexpected release source")
    channel = env["CHANNEL"]
    require(channel in ("stable", "preview") and ("-" not in ver or channel == "preview"), "Invalid channel")
    ids = (env["BUILD_RUN_ID"], env["ARTIFACT_ID"])
    require(all(re.fullmatch("[1-9][0-9]{0,19}", s) for s in ids), "Invalid run or artifact ID")
    signature = base64.b64decode(env["UPDATE_SIGNATURE"], validate=True)
    require(len(signature) == 64, "Invalid signature")
    check_target(api, sha, ver)
    _, data = fetch(api, sha, int(ids[0]), int(ids[1]))
    path = unpack(data, ver, folder)
    Path(str(path) + ".sig").write_bytes(signature)
    sign_or_verify(path, ver, channel, verify=True)


def main():
    # Publishing is opt-in. Never accept an abbreviated option such as --p.
    parser = argparse.ArgumentParser(description=__doc__ + " Defaults to a read-only check.", allow_abbrev=False)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--publish", action="store_true", help="Sign locally and request a GitHub Release")
    mode.add_argument("--verify-dispatch", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--preview", action="store_true", help="Use the preview channel")
    args = parser.parse_args()
    sha = git("rev-parse", "HEAD")
    ver = version()
    if args.verify_dispatch:
        require(os.environ.get("GITHUB_ACTIONS") == "true", "For GitHub Actions only")
        folder = ROOT / "release-assets"
        folder.mkdir()
        verify_dispatch(GitHub(), sha, ver, folder)
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
            print(f"version={ver}", file=output)
        return
    require(not os.environ.get("CI") and not os.environ.get("GITHUB_ACTIONS"), "Local command only")
    require(not args.publish or sys.platform == "win32", "Signing requires Windows")
    require(git("branch", "--show-current") == "main" and not git("status", "--porcelain"),
            "Use a clean, reviewed main checkout")
    with tempfile.TemporaryDirectory(prefix="crystune-publish-") as temp:
        prepare(GitHub(), sha, ver, Path(temp), publish=args.publish, preview=args.preview)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, BadZipFile, subprocess.CalledProcessError) as exc:
        sys.exit(f"Release check failed: {exc}")
