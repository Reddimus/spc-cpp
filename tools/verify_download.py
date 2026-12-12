"""Check a release or preview archive against its GitHub attestation bundle."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def verify(archive, commit, tag=None):
    if not re.fullmatch("[0-9a-f]{40}", commit):
        raise SystemExit("Expected the full lowercase commit ID")
    if tag is None:
        ref, workflow, bundle = "refs/heads/main", "ci", "spc-provenance.jsonl"
    else:
        if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?", tag):
            raise SystemExit("Expected a release tag, e.g. v0.4.25")
        ref, workflow, bundle = f"refs/tags/{tag}", "release", "provenance.jsonl"
    repo = "Reddimus/spc-cpp"
    archive = archive.absolute()
    result = subprocess.check_output([
        "gh", "attestation", "verify", str(archive), "-R", repo,
        "--bundle", str(archive.with_name(bundle)), "--source-ref", ref, "--source-digest", commit,
        "--signer-workflow", f"{repo}/.github/workflows/{workflow}.yml", "--format", "json",
    ])
    statement, = json.loads(result)
    subjects = statement["verificationResult"]["statement"]["subject"]
    matches = [entry["digest"]["sha256"] for entry in subjects if entry["name"] == archive.name]
    digest = hashlib.sha256()
    with archive.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    if matches != [digest.hexdigest()]:
        raise SystemExit(f"Unexpected archive name or digest: {archive.name}")
    return sorted(f'{entry["digest"]["sha256"]}  {entry["name"]}' for entry in subjects)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("commit")
    parser.add_argument("--tag", help="release tag, e.g. v0.4.25 (default: main preview)")
    parser.add_argument("--manifest", action="store_true", help="print all signed SHA-256 pairs for comparison")
    args = parser.parse_args()
    try:
        rows = verify(args.archive, args.commit, args.tag)
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from error
    print("\n".join(rows) if args.manifest else f"Verified {args.archive.name} at {args.commit}")
