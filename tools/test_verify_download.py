import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from verify_download import verify


class DownloadTest(unittest.TestCase):
    def test_empty_tag_cannot_select_preview(self):
        with patch("subprocess.check_output") as gh, self.assertRaisesRegex(SystemExit, "release tag"):
            verify(Path("archive.zip"), "ab" * 20, tag="")
        gh.assert_not_called()

    def test_signed_files_are_not_interchangeable(self):
        commit = "ab" * 20
        with tempfile.TemporaryDirectory() as directory, patch("subprocess.check_output") as gh:
            files = [Path(directory) / f"spc-preview-Windows-{cpu}.zip" for cpu in ("aarch64", "x86_64")]
            subjects = []
            for file in files:
                file.write_bytes(file.name.encode())
                digest = hashlib.sha256(file.read_bytes()).hexdigest()
                subjects.append({"name": file.name, "digest": {"sha256": digest}})
            gh.return_value = json.dumps([{"verificationResult": {"statement": {"subject": subjects}}}])
            for tag, ref, workflow, bundle in (
                (None, "refs/heads/main", "ci", "spc-provenance.jsonl"),
                ("v0.4.25", "refs/tags/v0.4.25", "release", "provenance.jsonl"),
            ):
                verify(files[0], commit, tag)
                args = gh.call_args.args[0]
                self.assertEqual(args[args.index("--source-ref") + 1], ref)
                self.assertEqual(args[args.index("--signer-workflow") + 1], f"Reddimus/spc-cpp/.github/workflows/{workflow}.yml")
                self.assertEqual(args[args.index("--bundle") + 1], str(Path(directory) / bundle))
            files[0].write_bytes(files[1].read_bytes())
            with self.assertRaisesRegex(SystemExit, "name or digest"):
                verify(files[0], commit)


if __name__ == "__main__":
    unittest.main()
