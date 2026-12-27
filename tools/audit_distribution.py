# SPDX-License-Identifier: GPL-3.0-or-later
"""Audit the local distribution register and export a private, hash-checked library."""
import argparse
import csv
import hashlib
import json
import re
import shutil
import subprocess
from pathlib import Path
from urllib.parse import urlsplit


ROOT = Path(__file__).resolve().parents[1]
REGISTER = ROOT / "resources/catalog/distribution-register.json"
POLICIES = {
    "motec.com.au": "https://www.motec.com.au/site/information",
    "panduit.com": "https://www.panduit.com/en/legal-information.html",
    "hellermanntyton.com": "https://www.hellermanntyton.com/sg/terms-and-conditions",
    "te.com": "https://www.te.com/en/policies-agreements/copyright.html",
    "prowireusa.com": "https://www.prowireusa.com/terms",
    "milspecwiring.com": "https://www.milspecwiring.com/Terms-and-Conditions_ep_2-1.html",
}


def digest(data):
    return hashlib.sha256(data.replace(b"\r\n", b"\n")).hexdigest()


def urls(value):
    if isinstance(value, dict):
        for item in value.values():
            yield from urls(item)
    elif isinstance(value, list):
        for item in value:
            yield from urls(item)
    elif isinstance(value, str):
        yield from re.findall(r"https?://[^\s<>\x22|]+", value)


def last_change(path):
    result = subprocess.run(["git", "log", "-1", "--format=%H", "--", path],
                            cwd=ROOT, capture_output=True, text=True, check=True)
    return result.stdout.strip()


def assess(path, data, hosts, provenance):
    if path == "resources/catalog/review-1-51-private.json":
        return ("CatalogReview 1.51 private evidence", "Permission unestablished",
                "Private device and sensor references, STEP-derived measurements and supplier data. Require rights review.")
    if path == "resources/catalog/manifest.json":
        return ("Project manifest with embedded pack provenance and replacement scopes",
                "Dependent on the pack decisions", "Resolve every embedded pack and review the resulting manifest.")
    if path in ("resources/default-library/library.json", "resources/catalog-photos/index.json"):
        if data in ({}, []):
            return ("Empty project placeholder", "Eligible", "No catalog records, photographs or third-party expression.")
    if path.startswith("docs/help/"):
        return ("Project-authored diagnostic help", "Eligible",
                "Versioned application messages and original explanations under the project GPL. No supplier assets or manuals.")
    if path.startswith("resources/device-library/"):
        origin = f"{data.get('manufacturer', '')} {data.get('name', '')} · {data.get('source', {}).get('title', '')}"
        reason = "Device functions and pin tables require independent provenance review."
        if any("deviceFace" in item for item in data.get("connectors", [])):
            reason += " Includes a traced device-face layout."
    elif path.endswith("supplier-references-2026-12.json"):
        origin = "Supplier listing index"
        reason = "Compiled listing identities and descriptions require a database and terms review."
    elif path.endswith("pinout-references.json") or path.endswith("dtm04-12pd-accepted-1.6.json"):
        origin = "Connector drawings and pinout reference records"
        reason = "Review the original drawing-derived labels, geometry and source notes separately."
    else:
        origin = provenance or "Manufacturer and distributor catalog records"
        reason = "Review authored notes, product descriptions, selected records and drawing-derived fields by source."
    if any(host == "motec.com.au" or host.endswith(".motec.com.au") for host in hosts):
        reason += " MoTeC limits copying to personal use and requires consent for distribution."
    if any(host == "panduit.com" or host.endswith(".panduit.com") for host in hosts):
        reason += " Panduit requires written permission to reuse or distribute site text and graphics."
    if any(host == "hellermanntyton.com" or host.endswith(".hellermanntyton.com") for host in hosts):
        reason += " HellermannTyton's regional notice limits copies to personal use or research. Confirm territory."
    if any(host == "te.com" or host.endswith(".te.com") for host in hosts):
        reason += " TE restricts reuse and redistribution of its text and graphics."
    if any(host == "prowireusa.com" or host.endswith(".prowireusa.com") for host in hosts):
        reason += " ProWire restricts systematic compilation without written permission."
    if any(host == "milspecwiring.com" or host.endswith(".milspecwiring.com") for host in hosts):
        reason += " MilSpecWiring sales terms supply no redistribution grant."
    return origin, "Permission unestablished", reason


def write_csv(path, rows):
    with path.open("w", newline="", encoding="utf-8-sig") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--private-library", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    records = json.loads(REGISTER.read_text(encoding="utf-8-sig"))["resources"]
    manifest = json.loads((ROOT / "resources/catalog/manifest.json").read_text(encoding="utf-8-sig"))
    packs = {"resources/" + pack["path"][2:]: pack for pack in manifest["packs"]}
    required = set(packs) | {p.relative_to(ROOT).as_posix() for p in (ROOT / "resources/device-library").glob("*.json")}
    required |= {"resources/catalog/review-1-51-private.json", "resources/catalog/manifest.json", "resources/catalog/dtm04-12pd-accepted-1.6.json",
                 "resources/catalog/pinout-references.json", "resources/catalog/supplier-references-2026-12.json",
                 "resources/default-library/library.json", "resources/catalog-photos/index.json",
                 "docs/help/CatalogReview1.22-message-reference.json", "docs/help/CatalogReview1.24-message-additions.json"}
    if len(records) != len(required) or {entry["path"] for entry in records} != required:
        raise ValueError("Register does not match the actual embedded resource set")
    review, sources = [], []
    for entry in records:
        path = entry["path"]
        raw = (ROOT / path).read_bytes()
        if digest(raw) != entry["sha256"] or (path in packs and digest(raw) != packs[path]["sha256"]):
            raise ValueError(f"Resource integrity failure: {path}")
        data = json.loads(raw.decode("utf-8-sig"))
        links = sorted(set(urls(data)))
        hosts = sorted({urlsplit(url).hostname for url in links if urlsplit(url).hostname})
        origin, scope, reason = assess(path, data, hosts, packs.get(path, {}).get("provenance"))
        commit = last_change(path)
        if scope == "Eligible":
            if not commit or digest(subprocess.check_output(["git", "show", f"{commit}:{path}"], cwd=ROOT)) != entry["sha256"]:
                raise ValueError(f"Project source verification failed: {path}")
        if scope != "Eligible":
            reason += " No distribution grant for this digest in the reviewed evidence."
        policies = [url for domain, url in POLICIES.items() if any(h == domain or h.endswith("." + domain) for h in hosts)]
        review.append({"resource": path, "sha256_lf": entry["sha256"], "origin": origin,
                       "last_tracked_commit": commit, "source_domains": " | ".join(hosts),
                       "source_count": len(links), "assessment": scope, "reason": reason,
                       "distribution_basis": "Project GPL" if scope == "Eligible" else "Private only pending permission or reviewed replacement",
                       "policy_urls": " | ".join(policies), "register": entry["decision"],
                       "pack_gate": packs.get(path, {}).get("distribution", ""),
                       "evidence": entry["evidence"]})
        sources.extend({"resource": path, "source_url": link} for link in links)
    write_csv(args.output / "Distribution-Review.csv", review)
    write_csv(args.output / "Resource-Sources.csv", sources)
    if args.private_library:
        root = args.private_library.resolve()
        if not root.is_relative_to(ROOT / "build") or root.exists():
            raise ValueError("Use a new private directory inside build")
        for entry in records:
            path = entry["path"]
            target = root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / path, target)
            if digest(target.read_bytes()) != entry["sha256"]:
                raise ValueError(f"Private copy failed verification: {path}")
        shutil.copy2(REGISTER, root / "resources/catalog/distribution-register.json")
    print(f"Verified {len(review)} resources and {len(sources)} resource/source pairs.")
    print(f"Eligible {sum(item['assessment'] == 'Eligible' for item in review)}. "
          f"Approved {sum(item['register'] == 'approved' for item in review)}.")


if __name__ == "__main__":
    main()
