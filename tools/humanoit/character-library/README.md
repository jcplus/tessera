# Humanoit 本机人物底模库

| 模型 | 类型 | 源资产骨骼 |
| --- | --- | --- |
| Female Realistic | 写实女性 | 无 |
| Male Realistic | 写实男性 | 无 |
| Female Stylized | 风格化女性 | 无 |
| Male Stylized | 风格化男性 | 无 |
| Superhero Female | 英雄比例女性 | 保留 |
| Superhero Male | 英雄比例男性 | 保留 |

## 离线使用

1. 在仓库根目录运行 `node tools/humanoit/offline.mjs`。
2. 新建角色，在 **Humanoit 菜单 → Custom mesh… → Choose OBJ or GLB** 中，从本目录的 `models/` 选择底模。不要用通用的 GLB 导入；那个入口默认按服装处理。
3. 用 **Scan** 检查输入，确认轴向和姿势后再运行拟合。该流程生成 Humanoit 身体上的拟合副本，不会令源资产自动获得 Humanoit 滑杆，也不保留源模型的骨骼或贴图到拟合副本。
4. MCP 拟合时，从编辑器的 **Choose Projects folder** 选择 `models/`，再把其中一个 GLB 文件名交给 `humanoit_fit_mesh`。先看误差与实际形体，再决定是否应用。若将拟合文档保存到同一目录，另存时使用新名字。
5. 本库另备 `projects/` 用来保存经过验收的拟合工程。离线重新启动后，可从编辑器 **Open** 选择该目录。

`sources/` 保留原始发布包；`models/` 是可离线导入的 GLB；`checks/` 保留导入截图和检查记录。源资产及拟合数据默认不进入 Git，不发布。

## 验证结果

六款均已通过本机 Humanoit 的 **Custom mesh → Scan** 实际导入和预览；源 GLB 本身不是额外的内建参数化预设。风格化女性的组合拟合在 260 秒上限内未完成，没有应用拟合结果或写入工程。当前 `projects/` 没有通过验收的拟合工程。
