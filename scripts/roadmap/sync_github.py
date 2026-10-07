"""Idempotently create roadmap labels, milestones and issues from roadmap_data.py.

Usage: python scripts/roadmap/sync_github.py [--apply] [--project]
Default is a dry run. Existing issues are matched by exact title and never closed or deleted.
"""
import json
import subprocess
import sys

import roadmap_data as d

APPLY = "--apply" in sys.argv
REPO = "pedrolopesuk/game-engine"


def gh(*args, inp=None):
    r = subprocess.run(["gh", *args], capture_output=True, text=True, input=inp, encoding="utf-8")
    if r.returncode:
        raise RuntimeError(f"gh {' '.join(args)}\n{r.stderr}")
    return r.stdout


def bullets(s, empty="Not specified at roadmap level; define when the issue is scheduled."):
    items = [x.strip() for x in s.split(" | ") if x.strip()] if s else []
    return "\n".join(f"- {x}" for x in items) if items else empty


PRI_TXT = {k: f"{k.upper()} - {v[0]}" for k, v in d.PRIORITIES.items()}
LABEL_STATUS = {"done": "status:done", "next": "status:planned", "planned": "status:planned",
                "deferred": "status:deferred",
                "optional": "status:deferred", "experimental": "status:experimental",
                "foundation": "status:foundation", "blocked": "status:blocked"}
by_key = {i["key"]: i for i in d.ISSUES}


def body(i, nums):
    deps = ", ".join(f"#{nums[k]}" if k in nums else by_key[k]["title"] for k in i["deps"]) or "None"
    return f"""## Goal
{i['goal']}

## Why it exists
{i['why']}

## Scope
{bullets(i['scope'])}

## Out of scope
{bullets(i['out'], 'See neighbouring roadmap issues.')}

## Dependencies
{deps}

## Implementation considerations
{i['impl'] or 'Write an ADR before implementation; keep third-party types behind engine boundaries.'}

## Editor requirements
{i['editor'] or 'Define artist/designer workflow before implementation: no feature is mature if it needs hand-editing files.'}

## Runtime requirements
{i['runtime'] or 'Define at scheduling time.'}

## Test requirements
{i['tests'] or 'Unit + integration coverage; native GUI/visual checks where UI or GPU is involved.'}

## Acceptance criteria
{i['accept'] or 'Defined at scheduling time; must demonstrate a real consumer (no stub delivery).'}

## Related Unreal capability
{i['unreal'] or 'n/a'} (capability reference only, not an implementation target)

## Priority
{PRI_TXT[i['pri']]}

## Roadmap status
{i['status'].upper()} - see ROADMAP.md
"""


def labels_for(i):
    out = [f"area:{i['area']}", f"priority:{i['pri']}", LABEL_STATUS[i["status"]], "roadmap"]
    out += [f"area:{a}" for a in i["extra_areas"]]
    return out


def main():
    existing_labels = {l["name"] for l in json.loads(gh("label", "list", "--limit", "200", "--json", "name"))}
    wanted = [("roadmap", "ededed", "Roadmap item")]
    wanted += [(f"area:{a}", "c5def5", "") for a in d.AREAS]
    wanted += [(f"priority:{k}", c, t) for k, (t, c) in d.PRIORITIES.items()]
    wanted += [(f"status:{s}", "bfdadc", "") for s in d.STATUSES]
    for name, color, desc in wanted:
        if name in existing_labels:
            continue
        print("label", name)
        if APPLY:
            gh("label", "create", name, "--color", color, "--description", desc)

    ms = {m["title"]: m["number"] for m in json.loads(gh("api", f"repos/{REPO}/milestones?state=all&per_page=100"))}
    for title, desc in d.MILESTONES.values():
        if title in ms:
            continue
        print("milestone", title)
        if APPLY:
            ms[title] = json.loads(gh("api", f"repos/{REPO}/milestones", "-f", f"title={title}", "-f", f"description={desc}"))["number"]

    found = {x["title"]: x["number"] for x in json.loads(
        gh("issue", "list", "--state", "all", "--limit", "500", "--json", "title,number"))}
    nums = {}
    for i in d.ISSUES:
        if i["title"] in found:
            nums[i["key"]] = found[i["title"]]
    created = []
    for i in d.ISSUES:
        if i["key"] in nums:
            continue
        print("issue", i["title"])
        if not APPLY:
            continue
        args = ["issue", "create", "--title", i["title"], "--body-file", "-",
                "--milestone", d.MILESTONES[i["ms"]][0]]
        for l in labels_for(i):
            args += ["--label", l]
        url = gh(*args, inp=body(i, nums)).strip()
        nums[i["key"]] = int(url.rsplit("/", 1)[1])
        created.append(i)
    # second pass: resolve dependency links for new issues
    for i in created:
        gh("issue", "edit", str(nums[i["key"]]), "--body-file", "-", inp=body(i, nums))
    print(f"done; {len(created)} issues created, {len(nums)} known" if APPLY else "dry run (use --apply)")
    if APPLY:
        json.dump(nums, open("docs/roadmap/issue-numbers.json", "w"), indent=1)

    if "--project" in sys.argv and APPLY:
        project(nums)


def project(nums):
    owner = REPO.split("/")[0]
    p = json.loads(gh("project", "create", "--owner", owner, "--title", "FPS Engine Roadmap", "--format", "json"))
    n = str(p["number"])
    gh("project", "link", n, "--owner", owner, "--repo", REPO)
    for f, opts in [("Priority", [k.upper() for k in d.PRIORITIES]), ("Area", d.AREAS),
                    ("Phase", [m[0] for m in d.MILESTONES.values()])]:
        gh("project", "field-create", n, "--owner", owner, "--name", f, "--data-type", "SINGLE_SELECT",
           "--single-select-options", ",".join(opts))
    gh("project", "field-create", n, "--owner", owner, "--name", "Dependencies", "--data-type", "TEXT")
    gh("project", "field-create", n, "--owner", owner, "--name", "Target milestone", "--data-type", "TEXT")
    for num in nums.values():
        gh("project", "item-add", n, "--owner", owner, "--url", f"https://github.com/{REPO}/issues/{num}")
    print("project", n, "created; default Status field already has Todo/In Progress/Done - add Backlog/Planned/Ready/Blocked/Review/Verified/Complete/Deferred in the UI (gh cannot edit built-in Status options).")


main()
