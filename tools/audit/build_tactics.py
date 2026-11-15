#!/usr/bin/env python3
"""The tactics lab's page, built beside its data so that it opens with no server.

    python3 tools/audit/build_tactics.py [folder]        (default ~/Desktop/tactics-lab)

The folder holds one subfolder a run of illyria_tacticslab (`--out folder/before`, `--out folder/after`, any name),
each with its index.json and CSVs. This writes:
    folder/sets.json      the runs found, "before" first and "after" last (the page under the audit hub reads it)
    folder/tactics.html   tools/audit/tactics.html with audit.css and every CSV inside it
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def main():
    folder = os.path.expanduser(sys.argv[1] if len(sys.argv) > 1 else "~/Desktop/tactics-lab")
    os.makedirs(folder, exist_ok=True)
    names = sorted(d for d in os.listdir(folder) if os.path.isfile(os.path.join(folder, d, "index.json")))
    # Before first, after last, the rest between by name.
    names.sort(key=lambda n: (0 if n == "before" else 2 if n == "after" else 1, n))
    sets, missing = [], []
    for name in names:
        groups = []
        try:
            listed = json.loads(read(os.path.join(folder, name, "index.json")))["groups"]
        except (ValueError, KeyError):
            missing.append(f"{name}/index.json (not the runner's)")
            continue
        for g in listed:
            base = os.path.join(folder, name, g)
            if not os.path.isfile(base + ".csv"):
                missing.append(f"{name}/{g}.csv")
                continue
            groups.append({
                "name": g,
                "csv": read(base + ".csv"),
                "detail": read(base + ".detail.csv") if os.path.isfile(base + ".detail.csv") else "",
                "meta": read(base + ".meta.csv") if os.path.isfile(base + ".meta.csv") else "",
            })
        sets.append({"name": name, "groups": groups})
    if not sets:
        missing.append("before/index.json or after/index.json (run illyria_tacticslab --out <folder>/after)")
    with open(os.path.join(folder, "sets.json"), "w", encoding="utf-8") as f:
        json.dump({"sets": [s["name"] for s in sets]}, f)
        f.write("\n")

    page = read(os.path.join(HERE, "tactics.html"))
    link = '<link rel="stylesheet" href="audit.css">'
    assert link in page, "tactics.html no longer links audit.css"
    page = page.replace(link, "<style>\n" + read(os.path.join(HERE, "audit.css")) + "</style>")
    # Beside its data there is no hub to go back to.
    start, end = page.index("<nav>"), page.index("</nav>") + len("</nav>")
    page = page[:start] + '<nav><a class="here">Tactics lab</a></nav>' + page[end:]
    data = json.dumps({"sets": sets, "missing": missing}).replace("</", "<\\/")
    marker = "<script>\n// The tactics lab's report"
    assert marker in page, "tactics.html's script has moved"
    page = page.replace(marker, f'<script id="lab-inline" type="application/json">{data}</script>\n' + marker)
    out = os.path.join(folder, "tactics.html")
    with open(out, "w", encoding="utf-8") as f:
        f.write(page)
    fights = sum(g["csv"].count("\n") - 1 for s in sets for g in s["groups"])
    print(f"{out}: {', '.join(s['name'] for s in sets) or 'no runs'}; {fights} fights" + (f"; missing: {', '.join(missing)}" if missing else ""))


if __name__ == "__main__":
    main()
