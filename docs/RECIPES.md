# 配方与 agent 调用

一切操作都是 `op + JSON 参数`，返回 `{"ok":true,"result":...}` 或 `{"ok":false,"error":"..."}`。agent 只需要三步：

1. `describe`：取得所有引擎、操作、参数说明（机器可读）。
2. 按需调用 `"<engine>.<op>"`，或把多个步骤写成配方一次执行。
3. `export`：选择 `profile`、`formats`、`out`（目录或 `.zip`）；不给 `out` 时文件以 base64 内联返回。

## 配方格式

```json
{
  "engine": "world",
  "options": {"size": 193, "seed": 21, "device": "auto"},
  "steps": [
    {"op": "terrain.generate", "args": {"amplitude": 12, "scale": 70}},
    {"op": "hydro.port", "args": {"x": 21, "z": 16, "kind": "source", "rate": 25}},
    {"op": "world.bake", "args": {"max_seconds": 300}},
    {"op": "flora.scatter", "args": {"circle": {"x": 55, "z": 120, "r": 35}, "style": "mixed"}},
    {"op": "settlement.place", "args": {"mode": "village", "x": 140, "z": 60, "clear": true}}
  ],
  "export": {"profile": "unreal", "out": "out/valley.zip"}
}
```

运行：`tessera run recipe.json`，可用 `--out`、`--profile`、`--device` 覆盖。也可以在宿主内调用 `world.run {"steps":[...]}`。

## 常用参数约定

- 坐标单位为米，原点在网格角，`x`、`z` 取值 0 到 `size-1`。
- 路径：`[[x,z],...]`；封闭区域：`path`（自动闭合）或 `circle: {x,z,r}`；带 `radius` 的 `path` 表示沿线带状区域。
- 随机性只来自 `seed`：同一设备上，同样的输入得到同样的输出（CPU 与 GPU 之间只有浮点级差异）。
- 参数校验失败的操作不修改状态；配方在出错的步骤停止，之前的步骤已生效。错误信息说明原因；`notes` 给出降级与提示（例如 `device:"auto"` 时 GPU 回退 CPU；`device:"gpu"` 不回退，直接报错）。

## 单独使用一个分支引擎

`ts_open("hydro", ...)` 或 `Tessera(engine="hydro")`。此时操作不带前缀（`pour`、`simulate`），也接受带前缀写法。缺少的输入通道由宿主写入：调用宿主操作 `channel {"name":"terrain.height","values":[...]}`（或 `path` 指向 .f32 文件），之后也可以用 `ts_channel` 零拷贝修改。

## 状态持久化

`save {"path":...}` 写出无损快照（所有通道、记录、引擎内部状态，例如水流动量）；`load` 恢复后可以继续实时模拟。命令行用 `tessera call ENGINE OP ARGS --state snapshot.json` 在多次调用之间保存状态。
