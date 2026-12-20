"""Offline release checks. No network, signing credentials or real releases."""

import base64
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch
from urllib.request import Request
from zipfile import ZipFile

import publish_windows as release


SHA = "a" * 40
VERSION = "1.2.3"
NAME = f"Crystune-{VERSION}-windows-x64"
SIGNATURE = bytes(range(64))
BUILD = dict(id=42, head_sha=SHA, head_branch="main", status="completed", conclusion="success",
             event="push", path=".github/workflows/build.yml", head_repository={"full_name": release.REPO})


def archive(files):
    stream = io.BytesIO()
    with ZipFile(stream, "w") as z:
        for name, data in files.items():
            z.writestr(name, data)
    return stream.getvalue()


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.enterContext(contextlib.redirect_stdout(io.StringIO()))
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.files = {f"{NAME}/{name}": b"fixture" for name in release.package_files()}
        self.files[f"{NAME}/Crystune.exe"] = b"MZ" + release.pin()
        self.zip = archive(self.files)
        self.checksum = f"{hashlib.sha256(self.zip).hexdigest()}  {NAME}.zip\n".encode()
        self.outer = {**self.files, NAME + ".zip": self.zip, NAME + ".zip.sha256": self.checksum}
        data = archive(self.outer)
        self.metadata = dict(id=57, name="crystune-windows-x64", expired=False,
                             digest="sha256:" + hashlib.sha256(data).hexdigest(), size_in_bytes=len(data))
        self.api = Mock()
        self.api.download.return_value = data
        self.api.get.side_effect = lambda path: (
            {"sha": SHA} if path == "commits/main" else
            [] if path.startswith("git/matching-refs/tags/") else
            {"workflow_runs": [BUILD]} if path.startswith("actions/workflows/build.yml/runs?") else
            {"artifacts": [self.metadata]} if path.startswith("actions/runs/42/artifacts") else
            BUILD if path == "actions/runs/42" else self.fail(path)
        )

    def test_dry_run_never_signs_or_dispatches(self):
        with patch.object(release, "sign_or_verify") as signer:
            release.prepare(self.api, SHA, VERSION, self.folder)
            signer.assert_not_called()
            self.api.dispatch.assert_not_called()
        self.assertEqual((self.folder / (NAME + ".zip")).read_bytes(), self.zip)
        self.assertEqual(len(list(self.folder.iterdir())), 2)

    def test_dispatch_only_sends_public_fields_and_verifies_first(self):
        def sign(path, version, channel, *, verify):
            if not verify:
                Path(str(path) + ".sig").write_bytes(SIGNATURE)
            self.api.dispatch.assert_not_called()

        with patch.object(release, "sign_or_verify", side_effect=sign) as signer:
            release.prepare(self.api, SHA, VERSION, self.folder, publish=True)
        self.assertEqual([c.kwargs["verify"] for c in signer.call_args_list], [False, True])
        self.api.dispatch.assert_called_once_with({
            "commit": SHA, "run_id": "42", "artifact_id": "57", "channel": "stable",
            "signature": base64.b64encode(SIGNATURE).decode(),
        })

    def test_reject_failed_or_unrelated_runs(self):
        for item in (dict(head_sha="b" * 40), dict(head_branch="feature"), dict(event="pull_request"),
                     dict(conclusion="failure"), dict(status="queued"), dict(path=".github/workflows/other.yml"),
                     dict(head_repository={"full_name": "fork/Crystune"})):
            with self.subTest(item=item), self.assertRaises(ValueError):
                release.check_run({**BUILD, **item}, SHA)
        self.api.download.assert_not_called()

    def test_reject_expired_corrupt_or_wrong_artifact(self):
        for item in (dict(expired=True), dict(id=58), dict(digest=None), dict(digest="sha256:" + "0"*64),
                     dict(size_in_bytes=1), dict(name="crystune-macos-arm64")):
            with self.subTest(item=item), patch.dict(self.metadata, item), self.assertRaises(ValueError):
                release.fetch(self.api, SHA, 42, 57)

    def test_reject_ambiguous_artifact(self):
        self.api.get.side_effect = [BUILD, {"artifacts": [self.metadata, self.metadata]}]
        with self.assertRaises(ValueError):
            release.fetch(self.api, SHA, 42, 57)

    def test_reject_tamper_extra_file_wrong_version_and_wrong_pin(self):
        exe = NAME + "/Crystune.exe"
        bad_files = {**self.files, exe: b"MZwrong key"}
        bad_zip = archive(bad_files)
        for item in ({"../leak": b"no"}, {exe: b"changed"}, {NAME + ".zip.sha256": b"0"*64},
                     {**bad_files, NAME + ".zip": bad_zip, NAME + ".zip.sha256":
                      f"{hashlib.sha256(bad_zip).hexdigest()}  {NAME}.zip\n".encode()}):
            with self.subTest(keys=list(item)), self.assertRaises(ValueError):
                release.unpack(archive({**self.outer, **item}), VERSION, self.folder)
        with self.assertRaises(ValueError):
            release.unpack(archive(self.outer), "1.2.4", self.folder)
        self.assertEqual(list(self.folder.iterdir()), [])

    def test_reject_reused_tag_and_stale_checkout(self):
        for answers in ([{"sha": "f"*40}], [{"sha": SHA}, [{"ref": "refs/tags/v1.2.3"}]]):
            self.api.get.side_effect = answers
            with self.assertRaises(ValueError):
                release.check_target(self.api, SHA, VERSION)

    def test_verification_failure_never_dispatches(self):
        with patch.object(release, "sign_or_verify", side_effect=[None, ValueError("invalid signature")]):
            with self.assertRaisesRegex(ValueError, "invalid signature"):
                release.prepare(self.api, SHA, VERSION, self.folder, publish=True)
        self.api.dispatch.assert_not_called()

    def test_github_auth_stays_on_the_api_host(self):
        with patch.dict(os.environ, {"GH_TOKEN": "fixture"}):
            api = release.GitHub()
        with patch.object(api.opener, "open") as send:
            send.return_value.__enter__.return_value.read.return_value = b"artifact"
            api.download(57, 32)
            original = send.call_args.args[0]
        self.assertEqual(original.get_header("Authorization"), "Bearer fixture")
        redirect = release.ArtifactRedirect()
        location = "https://storage.blob.core.windows.net/file"
        target = redirect.redirect_request(original, None, 302, "", {}, location)
        self.assertFalse(target.has_header("Authorization"))
        for url in ("http://storage.blob.core.windows.net/file", "https://example.org/file"):
            with self.assertRaises(ValueError):
                redirect.redirect_request(original, None, 302, "", {}, url)
        with self.assertRaises(ValueError):
            redirect.redirect_request(Request("https://api.github.com/dispatches", data=b"{}"),
                                      None, 302, "", {}, location)

    def test_only_explicit_publish_flag_can_sign(self):
        with patch.object(release.sys, "argv", ["publish_windows.py", "--pub"]), \
                patch.object(release, "git", side_effect=AssertionError("unexpected command")), \
                contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as exc:
                release.main()
        self.assertEqual(exc.exception.code, 2)

    def test_dispatch_endpoint_is_fixed(self):
        with patch.dict(os.environ, {"GH_TOKEN": "fixture"}):
            api = release.GitHub()
        with patch.object(api, "request") as send:
            api.dispatch({"commit": SHA})
        self.assertEqual(send.call_args.args[0], "actions/workflows/release.yml/dispatches")
        self.assertEqual(json.loads(send.call_args.kwargs["data"]), {"ref": "main", "inputs": {"commit": SHA}})

    def test_cloud_only_verifies_the_exact_dispatch(self):
        inputs = dict(GITHUB_REPOSITORY=release.REPO, GITHUB_REF="refs/heads/main",
                      GITHUB_SHA=SHA, GITHUB_EVENT_NAME="workflow_dispatch", GITHUB_ACTIONS="true",
                      SOURCE_COMMIT=SHA, BUILD_RUN_ID="42", ARTIFACT_ID="57", CHANNEL="stable",
                      UPDATE_SIGNATURE=base64.b64encode(SIGNATURE).decode())
        with patch.dict(os.environ, inputs, clear=True), patch.object(release, "sign_or_verify") as signer:
            for key, value in (("SOURCE_COMMIT", "b"*40), ("GITHUB_REF", "refs/heads/test"),
                               ("GITHUB_EVENT_NAME", "push"), ("GITHUB_REPOSITORY", "fork/Crystune"),
                               ("UPDATE_SIGNATURE", "AA=="), ("BUILD_RUN_ID", "42/../"),
                               ("ARTIFACT_ID", "0"), ("CHANNEL", "stable\n")):
                with self.subTest(key=key), patch.dict(os.environ, {key: value}), self.assertRaises(ValueError):
                    release.verify_dispatch(self.api, SHA, VERSION, self.folder)
            signer.assert_not_called()
            release.verify_dispatch(self.api, SHA, VERSION, self.folder)
            signer.assert_called_once_with(self.folder / (NAME + ".zip"), VERSION, "stable", verify=True)
        self.assertEqual((self.folder / (NAME + ".zip.sig")).read_bytes(), SIGNATURE)
        self.api.dispatch.assert_not_called()

    def test_version_defaults_agree(self):
        version = release.version()
        for path, marker in (
            ("platform/windows/CMakeLists.txt", f'set(CRYSTUNE_VERSION "{version}"'),
            ("platform/macos/CMakeLists.txt", f'MACOSX_BUNDLE_SHORT_VERSION_STRING "{version}"'),
            ("scripts/build-windows.ps1", f'$Version = "{version}"'),
            ("scripts/package-windows.ps1", f'$Version = "{version}"'),
            ("scripts/package-macos.sh", f'Crystune-{version}-macos-'),
            ("Cargo.lock", f'name = "crystune-core"\nversion = "{version}"'),
        ):
            with self.subTest(path=path):
                self.assertIn(marker, (release.ROOT / path).read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
