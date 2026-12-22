"""Learn literal two-slot surfaces from aligned claims; replay on unseen names."""

from collections import defaultdict
from pathlib import Path
import re
import sys


# Import exactly the file intended for distribution, not the installed package.
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "universal-language-core"
                       / "universal_language_core"))
import relation_surface as surface


# (canonical relation, subject, object, parallel statements). No slot markers.
TRAIN = (
    ("supervisor", "Nora", "Hugo", ("Nora reports to Hugo.", "Hugo manages Nora.",
                                    "Hugo is Nora's supervisor.", "Nora向Hugo汇报。", "Hugo管理Nora。")),
    ("supervisor", "Ivo", "Zed", ("Ivo reports to Zed.", "Zed manages Ivo.",
                                  "Zed is Ivo's supervisor.", "Ivo向Zed汇报。", "Zed管理Ivo。")),
    ("workplace", "Hugo", "Elm", ("Hugo works at Elm.", "Hugo在Elm工作。")),
    ("workplace", "Zed", "Oak", ("Zed works at Oak.", "Zed在Oak工作。")),
    ("contains", "Elm", "Pine", ("Elm contains Pine.", "Pine belongs to Elm.",
                                 "Elm包含Pine。", "Pine属于Elm。")),
    ("contains", "Oak", "Ash", ("Oak contains Ash.", "Ash belongs to Oak.",
                                "Oak包含Ash。", "Ash属于Oak。")),
    ("location", "Pine", "Bath", ("Pine is based in Bath.", "Pine is in Bath.", "Pine位于Bath。")),
    ("location", "Ash", "Bonn", ("Ash is based in Bonn.", "Ash is in Bonn.", "Ash位于Bonn。")),
    # Direction conflict, relation conflict, repeated singleton, indistinguishable roles.
    ("supervisor", "Nora", "Hugo", ("Nora links Hugo.", "Nora follows Hugo.")),
    ("supervisor", "Ivo", "Zed", ("Ivo links Zed.", "Ivo follows Zed.")),
    ("supervisor", "Ash", "Oak", ("Oak links Ash.",)),
    ("contains", "Oak", "Ash", ("Oak follows Ash.",)),
    ("location", "Ash", "Bonn", ("Ash rests in Bonn.", "Ash rests in Bonn.")),
    ("supervisor", "Nora", "Nora", ("Nora manages Nora.",)),
)


def induce(groups):
    """Group by unlabeled surface; require unanimous roles and independent support."""
    evidence = defaultdict(lambda: defaultdict(set))
    rejected = 0
    for relation, subject, obj, claims in groups:
        for claim in claims:
            text = claim.rstrip(".。")
            if any(text.count(value) != 1 for value in (subject, obj)):
                rejected += 1
                continue
            (a, left, role), (b, right, other) = sorted([
                (text.index(subject), subject, "{subject}"),
                (text.index(obj), obj, "{object}"),
            ])
            if a or a + len(left) >= b:
                rejected += 1
                continue
            template = role + text[len(left):b] + other + text[b + len(right):]
            skeleton = re.sub(r"\{(?:subject|object)\}", "{}", template)
            evidence[skeleton][relation, template].add((subject, obj))
    accepted, conflicts, sparse = [], [], []
    for skeleton, interpretations in evidence.items():
        if len(interpretations) != 1:
            conflicts.append(skeleton)
            continue
        rule, pairs = next(iter(interpretations.items()))
        if min(len(set(column)) for column in zip(*pairs)) < 2:
            sparse.append(skeleton)
            continue
        accepted.append(rule)
    return accepted, conflicts, sparse, rejected


def main():
    rules, conflicts, sparse, rejected = induce(TRAIN)
    assert set(conflicts) == {"{} links {}", "{} follows {}"}
    assert sparse == ["{} rests in {}"] and rejected == 1
    assert len(rules) == 14 and set(rules) <= set(surface.TEMPLATES)
    learned = surface.compile_surfaces(rules)
    # No training names, no training templates used to generate the test text.
    cases = (
        ("Linn reports to Kai.", "Linn", "supervisor", "Kai"),
        ("Kai manages Linn.", "Linn", "supervisor", "Kai"),
        ("Linn manages Kai.", "Kai", "supervisor", "Linn"),
        ("Kai is Linn's supervisor.", "Linn", "supervisor", "Kai"),
        ("小林向阿凯汇报。", "小林", "supervisor", "阿凯"),
        ("阿凯管理小林。", "小林", "supervisor", "阿凯"),
        ("Kai works at North Quay.", "Kai", "workplace", "North Quay"),
        ("阿凯在北码头工作。", "阿凯", "workplace", "北码头"),
        ("Atlas contains Reed.", "Atlas", "contains", "Reed"),
        ("Reed belongs to Atlas.", "Atlas", "contains", "Reed"),
        ("西区包含东港。", "西区", "contains", "东港"),
        ("东港属于西区。", "西区", "contains", "东港"),
        ("Vega is now based in Lima.", "Vega", "location", "Lima"),
        ("Vega is in York.", "Vega", "location", "York"),
        ("维加位于利马。", "维加", "location", "利马"),
    )
    controls = (
        ("Linn does not report to Kai.", "Linn", "supervisor", "Kai", -1, "asserted", "current"),
        ("Kai might manage Linn.", "Linn", "supervisor", "Kai", 1, "possible", "current"),
        ("Vega was based in York.", "Vega", "location", "York", 1, "asserted", "past"),
        ("小林将向阿凯汇报。", "小林", "supervisor", "阿凯", 1, "asserted", "future"),
        ("阿凯不管理小林。", "小林", "supervisor", "阿凯", -1, "asserted", "current"),
        ("Kai would manage Linn.", "Linn", "supervisor", "Kai", 1, "hypothetical", "current"),
        ('"Kai manages Linn."', "Linn", "supervisor", "Kai", 1, "quoted", "current"),
    )
    abstain = ("Linn links Kai.", "Linn follows Kai.", "Vega rests in York.", "Kai manages Kai.",
               "Kai manages Linn?", "If Kai manages Linn.", "Kai plans to manage Linn.",
               "阿凯管理小林吗？", "小林向阿凯汇报，前提是他同意。")
    positives = [(*case, 1, "asserted", "current") for case in cases]
    for text, subject, relation, obj, sign, mode, time in [*positives, *controls]:
        expected = [dict(subject=subject, relation=relation, object=obj, polarity=sign,
                         modality=mode, time=time, start=0, end=len(text))]
        assert learned(text) == surface.extract(text) == expected, text
    for text in abstain:
        assert learned(text) == surface.extract(text) == [], text
    print(f"learned={len(rules)} conflicts={len(conflicts)} sparse={len(sparse)} unaligned={rejected}")
    print(f"PASS transfer={len(cases)} scope={len(controls)} abstain={len(abstain)}")


if __name__ == "__main__":
    main()
