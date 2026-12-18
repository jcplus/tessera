# 编辑器与引擎适配

Tessera 有两种接入方式，所有编辑器都适用其中至少一种：

1. **运行时 / 插件接入**：宿主加载 `libtessera`（或单个分支库），通过 C ABI 调用，tick 推进模拟，用 `ts_channel` 零拷贝读取通道。
2. **文件接入**：`export` 按 `profile` 输出高度图、glTF、OBJ、实例表和 `manifest.json`，编辑器用自带导入器读取。

`manifest.json` 写明坐标轴、手性、单位和导入步骤，任何边缘引擎或自研引擎都可以按它读取，不需要专门适配。

| 目标 | profile | 运行时接入 | 文件接入 | 状态 |
| --- | --- | --- | --- | --- |
| Unreal Engine 5 | `unreal` | C++ 插件直接链接 `tessera.h` | Landscape 导入 `heightmap.r16`（Z 缩放见 manifest），Interchange 导入 `scene.glb`，`instances.csv` 为厘米、Z 向上 | 文件格式已测试；插件外壳待做 |
| Unity | `unity` | `bindings/csharp/Tessera.cs` + 原生库放入 `Assets/Plugins` | Terrain Import Raw 读 `heightmap.r16`（行序已按 Unity 排列），glTFast 读 `scene.glb` | C# 绑定未在 Unity 内运行验证 |
| Godot 4 | `godot` | GDExtension 链接 C ABI，或 C# 绑定（Godot .NET） | 直接拖入 `scene.glb`；`heightmap.png` 用于 HeightMapShape3D | 文件格式已测试；GDExtension 外壳待做 |
| Cocos Creator | `cocos` | 原生插件链接 C ABI | `scene.glb` 拖入资源 | 文件格式已测试 |
| GameMaker | `gamemaker` | 扩展（DLL/dylib）调用 C ABI | `preview.png` 为俯视地图，`instances.json` 为像素坐标 | 文件格式已测试 |
| Blender | `blender` | `bindings/python/tessera.py` 直接在 Blender Python 中使用 | 导入 `scene.glb`（顶点色在 Color 属性），`instances.json` 为 Z 向上 | Python 绑定已测试（系统 Python），未在 Blender 内验证 |
| 3ds Max | `max` | MaxPlus/pymxs 中使用 Python 绑定 | 导入 `scene.glb`（2023+）或 `scene.obj` | 文件格式已测试 |
| Cinema 4D | `c4d` | C4D Python 中使用 Python 绑定 | 导入 `scene.glb`（2023+）或 `scene.obj` | 文件格式已测试 |
| 其他 / 自研引擎 | `generic` | 任意语言绑定 C ABI | `data/*.f32` 原始通道 + `records.json` + glTF | 已测试 |

“已测试”指测试套件校验了 zip 结构、PNG 校验和与解压、GLB 结构和 manifest 完整性；在各编辑器内的实际导入尚未逐一验证。

## 坐标换算

内部坐标：Y 向上、右手系、米，网格 x → +X、z → +Z。

| profile | 实例位置 | 偏航 |
| --- | --- | --- |
| `unreal` | (x·100, z·100, y·100) 厘米 | 取反 |
| `unity` | (x, y, n−1−z) | 取反 |
| `blender`、`max` | (x, −z, y) | 不变 |
| `c4d` | (x, y, −z) | 取反 |
| `gamemaker` | (x·px, z·px)，px 为每米像素 | 不变 |
| 其他 | (x, y, z) | 不变 |

glTF 文件始终是 glTF 标准坐标（Y 向上、米），由各编辑器的 glTF 导入器自行换算。
