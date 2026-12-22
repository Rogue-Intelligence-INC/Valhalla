# 从平行断言提炼有向双槽模板

输入是人工对齐的 `(规范关系, 主体, 客体, 同义句组)`，不是预先写好槽位的模板。
例如 `Nora reports to Hugo` 和 `Hugo manages Nora` 共有同一个员工和主管。
程序在每句中定位两个原文值，保留其间和末尾的字面串；若定位重复、重叠或
没有分隔串，则放弃。按抹掉角色名的句型分组，任何关系或方向冲突都拒绝，
并要求两个槽各自至少出现两个不同值。重复样例不能充当额外证据。

把通过的规则传给 `relation_surface.compile_surfaces`，再与单文件内已批准的
`TEMPLATES` 和产品入口 `extract` 对照。测试集另写新名字、地名和角色反转，
还检查否定、推测、历史、未来、假设、引用、同名和不完整语境。限定词和
词形变化由共享解析器处理，不是这个小样本学习出来的。实验不写文件、不自动发布规则。

## 复现

两仓库按 `Valhalla` 与 `universal-language-core` 同级放置。从 `Valhalla/ai-incubator`
运行 PowerShell（不要加 `-O`，实验用断言逐条核对）：

```powershell
$py = 'D:\inf-vein-editions\runtime-venv\Scripts\python.exe'
& $py -B -s experiments\relation_surface_incubation.py
Push-Location ..\..\universal-language-core
& $py -B -s -m unittest universal_language_core.tests.test_relation_surface
Pop-Location
```

预期：学得 14 个模板，拒绝 2 种冲突、1 种证据不足、1 条无法对齐的样例；
15 条迁移、7 条限定和 9 条拒绝对照全部通过。这是合成回归集，不是开放文本准确率。

## 分发边界

只需 `universal_language_core/relation_surface.py`，无模型、语料、文件读取或第三方依赖。
`extract(text: str) -> list[dict]` 按原文顺序给出 `subject, relation, object, polarity,
modality, time, start, end`。`text[start:end]` 按 Python 码位左闭右开，含句末标点，
不含两侧空白；槽值保留原文。只有 `1 / asserted / current` 是当前肯定断言。
`supervisor` 方向为员工到主管，`contains` 为容器到成员，`workplace` 和
`location` 的客体为地点。

仅接受整句短模板。拉丁名字限首字母大写的 1–3 个词，中文槽限 1–6 个汉字并排除
常见语气、时间和谓词片段；可能漏掉含这些字的真名，也不能识别所有歧义词。
句号等标点分句，单独换行不保证断句。相同两端拒绝；跨句同名只保留独立证据，
不推断身份。无指代消解、问句解析或跨句推理。
