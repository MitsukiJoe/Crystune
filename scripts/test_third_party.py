"""Exercise publication checks with the real dependency graph and temporary copies."""

import copy
from pathlib import Path
import shutil
import tempfile
import unittest
import zipfile

import third_party as notices


class PublicationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.graph = notices.metadata()
        cls.packages = list(notices.dependencies(cls.graph))

    def test_current_notices(self):
        rendered = notices.render(self.packages)
        self.assertEqual(notices.NOTICES.read_text(encoding="utf-8"), rendered)
        # These are indirect dependencies. Checking only core/Cargo.toml misses them.
        for credit in ("Copyright 2022 Dietrich Epp", "Copyright (c) 2015 Bartłomiej Kamiński",
                       "Copyright (c) 2015 The RustFFT Developers", "Copyright © WHATWG"):
            self.assertIn(credit, rendered)
        for package in self.packages:
            name, version = package["name"], package["version"]
            if package["source"]:
                self.assertIn(f"/{name}/{name}-{version}.crate", rendered)
        self.assertIn("docs/third-party-sources.zip", rendered)
        self.assertIn("LGPL-2.1-or-later", rendered)

    def test_normal_edges_only(self):
        # A build helper can itself have ordinary dependencies. Do not start
        # a new traversal from that helper or from a dev-only test crate.
        graph = {"packages": [{"name": name, "id": name} for name in
                              ("crystune-core", "normal", "nested", "build", "dev", "tool")],
                 "resolve": {"nodes": []}}
        for name, edges in {
            "crystune-core": [("normal", None), ("build", "build"), ("dev", "dev")],
            "normal": [("nested", None)], "nested": [("normal", None)],
            "build": [("tool", None)], "dev": [], "tool": [],
        }.items():
            graph["resolve"]["nodes"].append({
                "id": name, "deps": [{"pkg": dest, "dep_kinds": [{"kind": kind}]}
                                     for dest, kind in edges]})
        self.assertEqual({p["name"] for p in notices.dependencies(graph)}, {"normal", "nested"})

    def test_review_required_for_new_terms_or_origin(self):
        package = next(p for p in self.packages if p["name"] == "extended")
        for change in ({"license": "MIT AND Unreviewed"}, {"source": None},
                       {"source": "git+https://example.invalid/dependency"}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                notices.render([dict(package, **change)])
        with tempfile.TemporaryDirectory() as directory:
            missing = dict(package, manifest_path=str(Path(directory) / "Cargo.toml"))
            with self.assertRaises((OSError, ValueError)):
                notices.render([missing])

    def test_update_reader_notices_require_the_reviewed_text(self):
        for (name, terms), (_, filename, _) in notices.UPDATE_LICENSES.items():
            with self.subTest(name=name), tempfile.TemporaryDirectory() as directory:
                package = next(p for p in self.packages if p["name"] == name)
                self.assertEqual(package["license"], terms)
                altered = dict(package, manifest_path=str(Path(directory) / "Cargo.toml"))
                (Path(directory) / filename).write_text("unreviewed", encoding="utf-8")
                with self.assertRaises(ValueError):
                    notices.render([altered])

    def test_stale_or_missing_credit_is_rejected(self):
        changed = copy.deepcopy(self.packages)
        next(p for p in changed if p["name"] == "extended")["version"] = "99.0.0"
        with self.assertRaises(ValueError):
            notices.check(notices.render(changed))
        with self.assertRaises(ValueError):
            notices.check(notices.render(self.packages).replace("Dietrich Epp", ""))

    def test_unreviewed_native_credit_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            file = root / notices.MPC / "file.c"
            file.parent.mkdir(parents=True)
            for data in (b"", b"/*\nPrivate data, The Musepack Development Team\n*/"):
                file.write_bytes(data)
                with self.assertRaises(ValueError):
                    notices.musepack_credits(root)

    def test_source_archive_is_exact_repeatable_and_closed_to_extra_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            tree = Path("core/third_party")
            shutil.copytree(notices.ROOT / tree, root / tree)
            crate = tree / "symphonia-format-mkv"
            (root / crate / "src" / "private.log").write_text("test", encoding="utf-8")
            (root / crate / "private.txt").write_text("test", encoding="utf-8")
            dest = root / "sources.zip"
            notices.write_sources(dest, root)
            first = dest.read_bytes()
            notices.write_sources(dest, root)
            self.assertEqual(dest.read_bytes(), first)
            with zipfile.ZipFile(dest) as archive:
                names = archive.namelist()
                self.assertIsNone(archive.testzip())
                self.assertEqual(len(names), len(set(names)))
                self.assertIn("core/third_party/musepack/COPYING.LESSER", names)
                self.assertIn("core/third_party/musepack/include/mpc/minimax.h", names)
                self.assertIn((crate / "Cargo.toml").as_posix(), names)
                self.assertIn((crate / "LICENSE").as_posix(), names)
                self.assertNotIn("private", "\n".join(names))
                compiler = notices.rust_notices()
                self.assertIn("rust/COPYRIGHT-library.html", names)
                self.assertEqual(set(names), {p.as_posix() for p in notices.SOURCE_FILES} | set(compiler))
                for name in names:
                    original = compiler[name] if name in compiler else (root / name).read_bytes()
                    self.assertEqual(archive.read(name), original)
                for source in (root / crate / "src").glob("*.rs"):
                    self.assertIn(source.relative_to(root).as_posix(), names)
            # A new module needs an explicit review before it can ship.
            for extra in (root / crate / "src" / "extra.rs", root / crate / "build.rs"):
                extra.touch()
                with self.assertRaises(ValueError):
                    notices.write_sources(dest, root)
                extra.unlink()
            license_file = root / notices.LGPL
            original = license_file.read_bytes()
            license_file.write_bytes(original[:500])
            with self.assertRaises(ValueError):
                notices.write_sources(dest, root)
            license_file.write_bytes(original)
            (root / crate / "src" / "lib.rs").unlink()
            with self.assertRaises((ValueError, OSError)):
                notices.write_sources(dest, root)
            self.assertEqual(dest.read_bytes(), first)


if __name__ == "__main__":
    unittest.main()
