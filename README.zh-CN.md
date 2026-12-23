# Tessera

[English](README.md) | 中文

Tessera 是一套世界生成与模拟中间件：一个世界引擎，搭配若干可独立使用的分支引擎。游戏可以把它当运行时中间件加载，编辑器和工具链可以把它当开发中间件加载；开发者和 agent 用同一套 JSON 接口调用，结果可以直接使用，也可以按目标编辑器导出为文件、目录或 zip。

许可证：Apache License 2.0。

## 组成

| 引擎 | 作用 | 单独使用 |
| --- | --- | --- |
| `world` | 加载、排序、驱动分支引擎；配方执行；realtime / bake / hybrid 模式；外部引擎加载 | `libtessera` |
| `planet` | 地图所在的星球（虚拟模式）：经纬度与朝向、日月方向、昼长、潮汐与海平面、重力、气候带、地面弧度；默认 1:1 地球，可改半径、重力、日长、年长、轴倾角 | 随 `world` 自动加载 |
| `terrain` | 高度场与地表覆盖：笔刷、区域塑形、路线（山脊、峡谷、河道、坡道、土路）、程序化生成、导入 | `libtessera_terrain` |
| `weather` | 天气与时钟：昼夜、季节、云、雨、风、气温、积雪；天空颜色由大气散射算出，雷阵雨带闪电并给出雷声到达时间；阵雨随云移动，屋顶挡雨，地面淋湿后逐渐变干；输出光照，雨水注入 `hydro` | `libtessera_weather` |
| `hydro` | 浅水流动：倒水、降雨、水源、排水口、排空；地图边界可开向虚拟海洋、虚拟下游或虚拟上游；输出海域与流速场；随天气降雨，水面随风起浪；`hydro.swell` 引入涌浪，近岸破碎起沫并冲上沙滩；实时步进或烘焙到静止；Metal GPU | `libtessera_hydro` |
| `sand` | 地表的松沙：干沙滑到安息角，湿沙能直立；水流与海浪搬运沙，水会下渗和渗出；按体积挖和倒，沙量守恒 | `libtessera_sand` |
| `stone` | 散石：沿节理与层理切出漂砾、石块、石板、碎石、卵石，分花岗岩、砂岩、石灰岩；落石滚下陡坡堆在坡脚，溪流按水力分选并磨圆石头，每块石头都落在地面或别的石头上；岩壁、岩丘和陡坡露出带岩层、裂缝与悬挑的岩面，与地面无缝相接 | `libtessera_stone` |
| `flora` | 植被：27 个物种分属六个大类（阔叶、针叶、棕榈、灌木、草本、肉质），由枝干骨架生长而成，有树龄、四季与细节级别；`forest` 按气候成层造林；也可按风格配比、密度、聚簇、坡度/海拔/岸线规则散布，沿线种植、疏林、替换、清除；`look` 可改任一物种的外观；植物按风速随风摇摆 | `libtessera_flora` |
| `settlement` | 道路与建筑：`develop` 按星球位置的人口密度与气候生成农庄、村庄、城镇或城市（分级路网、道路之间的土地全部切成临路地块、门朝路并有小路相连、平整路基与地基）；立面按楼层排窗、门窗分开；单栋、加路、城堡 | `libtessera_settlement` |
| `navigation` | 通行网格与 A* 寻路、可达性检查 | `libtessera_navigation` |
| `fauna` | 动物：鹿、羊、狐、鸟群、鱼群、海鱼群；按栖息地放置，成群游走、吃草、夜间休息、遇人逃跑；海鱼群从虚拟海洋游入游出，随洋流漂移。外观取自身体大类（四足、有翼、有鳍），`look` 可改，动作随速度切换 | `libtessera_fauna` |
| `people` | 居民：住在聚落建筑里，按时辰睡觉、上工、傍晚聚到村中心、回家；沿 A* 路径行走。外观是两足身体（男女老少、体型、衣着），`looks` 可换外观池 | `libtessera_people` |
| `physics` | 箱体、球体、材质、碰撞、浮力、冲量、射线与休眠 | `libtessera_physics` |
| `render` | 共享渲染引擎：把各引擎的渲染数据包绘制成图像；CPU 软光栅或 Metal GPU | `libtessera_render` |

`terrain`、`hydro`、`settlement`、`flora`、`weather`、`fauna`、`people` 是世界的核心引擎。每个世界都站在一个星球上：`world` 自动加载 `planet`，星球只提供参数与边界，不产生网格，计算仍只在地图范围内。所有引擎共用一个游戏时钟（宿主操作 `clock`）。宿主操作 `record` 可直接读取任意记录，例如 `fauna.animals`、`people.agents`、`weather.state`。

每个引擎都有 core（算法）和 present（输出中立的渲染数据包）。渲染统一交给 `render` 引擎；宿主也可以不用它，直接取渲染数据包、glTF 或 OBJ 用自己的渲染器。设计说明见 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)。

## 构建

需要 CMake 3.20+ 和支持 C++20 的编译器。macOS 上自动启用 Metal GPU 后端。可选 Vulkan、WASM 和 Unity 本地包见[接入说明](docs/EDITOR-BINDINGS.md)。目录导出支持 `incremental:true`，跳过字节相同的文件。

```bash
cmake -S . -B build
```

```bash
cmake --build build -j
```

```bash
python3 tests/run.py
```

产物在 `build/`：`libtessera`（完整中间件）、`libtessera_<branch>`（单个分支引擎）、`tessera`（命令行）、`libtessera_example_external`（外部引擎示例）。

### 可选物理与几何后端

默认不依赖外部库。可选后端为 Jolt Physics 5.3.0 和 Manifold 3.2.1，使用本地源码目录静态编译，不随默认构建下载。把两者的源码解压到 `build/deps/` 后，按需开启一项或两项，无需系统安装：

```sh
cmake -S . -B build/solid \
  -DTESSERA_WITH_JOLT=ON -DTESSERA_JOLT_SOURCE_DIR="$PWD/build/deps/JoltPhysics-5.3.0" \
  -DTESSERA_WITH_MANIFOLD=ON -DTESSERA_MANIFOLD_SOURCE_DIR="$PWD/build/deps/manifold-3.2.1"
cmake --build build/solid -j
ctest --test-dir build/solid --output-on-failure
```

用 `build/solid/tessera describe` 检查 `engine.branches.physics.dynamics` 和 `engine.branches.settlement.walls`。启用时分别为 `jolt` 和 `manifold`，未启用时为 `builtin`。Python 使用可选构建时，将 `TESSERA_LIBRARY` 指向该目录中的 `libtessera.dylib` 或 `libtessera.so`。

#### 刚体与约束

```python
body = w.call("physics.add", position=[12, 5, 12], size=[2, 1, 1], ccd=True)
pin  = w.call("physics.constrain", type="hinge", a=body["id"],
              anchor=[11, 5, 12], axis=[0, 0, 1])
w.tick(1 / 60)
w.call("physics.unconstrain", id=pin["id"])
```

约束类型为 `fixed`（固定）、`point`（球铰）、`hinge`（铰链）、`distance`（定长）。传 `b` 可连接另一个刚体，省略或填 0 则连接世界。锚点和轴使用世界坐标。定长约束用 `anchor_b` 指定另一端，连接世界时必填。Jolt 默认对平移做直线扫掠，对旋转箱体按角点速度自适应细分时间步，避免细长物体绕固定轴快速转动时漏碰。可用 `ccd:false` 逐个关闭。内置后端只支持离散碰撞，不支持约束。

同时开启 Jolt 和 Manifold 后，`describe` 中的 `engine.branches.physics.building_collision` 为 `mesh`。尺寸合适的刚体可以穿过门窗洞口，在室内与墙面、楼板等碰撞。门板和玻璃仅用于显示，不需要先执行建筑导出。其余配置为 `box`，建筑仍是实心碰撞箱。

#### 水密建筑与地形布尔运算

```python
import base64
from pathlib import Path

w.call("settlement.place", mode="single", type="house", x=32, z=32)
solid = w.call("settlement.solid", index=0, operation="building", format="glb")
Path("house.glb").write_bytes(base64.b64decode(solid["base64"]))
```

`index` 是 `settlement.sites` 的零基序号。返回世界坐标、米制、Y 向上的单张网格，包含三角形数、体积（立方米）和闭合检查结果。`format` 为 `mesh` 时返回扁平数组 `positions`、`indices`；`glb` 和 `obj` 返回 Base64。实体输出使用统一颜色，与保留材质和实例的普通场景导出分开。

| operation | 输出 |
| --- | --- |
| `building` | 整栋建筑，包含基础和屋顶 |
| `union` | 建筑与局部地形并集 |
| `intersection` | 埋入地形的部分 |
| `above` | 建筑减去地形 |
| `cut` | 局部地形减去建筑 |

地形模式需要 `terrain.height`。局部范围按建筑世界包围盒外扩 `margin` 米（默认 2，范围 0–64），对齐网格并裁到地图边缘。操作不修改原地形，空结果报错。

## 使用

命令行运行一个配方并导出给 Godot：

```bash
./build/tessera run examples/recipes/valley.json --out out/valley.zip --profile godot
```

另一个示例 `examples/recipes/harbour.json` 是一个连着虚拟海洋的小渔港：海岸挖到地图边界，东侧与北侧开为海，海鱼群从外海游入游出。

Python（也适用于 Blender、Maya、3ds Max、C4D 的脚本环境）：

```python
import sys; sys.path.insert(0, "bindings/python")
from tessera import Tessera

with Tessera(size=257, seed=7, device="auto") as w:
    w.call("terrain.generate", amplitude=14, island=True)
    w.call("hydro.rain", depth=0.2)
    w.call("world.bake", max_seconds=300)
    w.call("flora.scatter", circle={"x": 128, "z": 128, "r": 60}, style="mixed")
    w.export("out/island", profile="unreal")
```

C：

```c
#include "tessera/tessera.h"
ts_host* w = ts_open("world", "{\"size\":193}", NULL);
char* r = ts_call(w, "terrain.brush", "{\"x\":96,\"z\":96,\"radius\":12,\"amount\":3}");
ts_free(r);
ts_close(w);
```

C#（Unity 等）：`bindings/csharp/Tessera.cs`。操作与参数的完整列表：`tessera describe`，或 [docs/ENGINES.md](docs/ENGINES.md)。给 agent 的调用方式见 [docs/RECIPES.md](docs/RECIPES.md)。

## 输出

`export` 支持 `package`（无损通道与记录）、`heightmap`（RAW16 与 16 位 PNG）、`cover`、`water`、`glb`、`obj`、`instances`（JSON/CSV）、`preview`，按 `profile` 换算坐标系和单位：`generic`、`unreal`、`unity`、`godot`、`cocos`、`gamemaker`、`blender`、`max`、`c4d`。输出可以写成目录、zip，或以 base64 内联返回。每次导出附带 `manifest.json`，列出文件、坐标约定和导入步骤。各编辑器的接入方式见 [docs/ADAPTERS.md](docs/ADAPTERS.md)。

## 设备

默认 CPU。打开宿主时传 `device`：

- `"gpu"`：必须使用 GPU。打开时检测 GPU 并实际执行一次自检计算；检测不到或自检失败，打开直接报错。运行中 GPU 路径出错也直接报错，不回退 CPU。
- `"auto"`：GPU 可用就用，不可用时使用 CPU，并在 `notes` 中说明。
- `"cpu"`：只用 CPU。

当前 Metal 后端覆盖水体模拟和渲染。`tessera devices` 显示检测结果。

## 目录

```
include/tessera/   C ABI（tessera.h）、内核头文件（kernel/，kernel.hpp 汇总）、身体模块（body/）、植被模块（plant/）
src/kernel/        JSON、上下文、宿主、蒙皮、设备层；io/ 为文件格式
src/body/          生物大类：两足、四足、有翼、有鳍的标准骨骼、形体与动作
src/plant/         植被大类：阔叶、针叶、棕榈、灌木、草本、肉质的标准生长算法
src/craft/         飞行器与弹体大类：战机、飞翼、导弹，按截面蒙皮，部件相交处裁去埋住的面
engines/<id>/      每个引擎一个目录，大引擎按职责分文件
tools/             命令行与文档生成
bindings/          Python、C#、Godot、Unreal、Unity、WASM
examples/          配方、外部引擎示例
tests/             测试套件
docs/              架构、引擎参考、适配、配方
```

## 论文

**代码中采用的方法。** 按公开方法独立实现，并按本项目需要调整。

| 作者与年份 | 标题 | 发表于 | 用途 |
| --- | --- | --- | --- |
| Runions, Lane, Prusinkiewicz 2007 | [Modeling Trees with a Space Colonization Algorithm](https://doi.org/10.2312/NPH/NPH07/063-070) | Eurographics Workshop on Natural Phenomena | 乔木与灌木的枝干骨架（`src/plant/skeleton.cpp`） |
| Gibson 1998 | [Constrained elastic surface nets: Generating smooth surfaces from binary segmented data](https://doi.org/10.1007/bfb0056277) | LNCS (MICCAI) | 身体的连续表面：每个被穿过的格子一个顶点（`src/kernel/shape.cpp`） |
| Magnenat-Thalmann, Laperrière, Thalmann 1988 | [Joint-dependent local deformations for hand animation and object grasping](https://doi.org/10.20380/GI1988.04) | Graphics Interface '88 | 线性混合蒙皮（`src/kernel/skinning.cpp`） |
| Reynolds 1987 | [Flocks, herds and schools: A distributed behavioral model](https://doi.org/10.1145/37402.37406) | Computer Graphics 21(4) | 鸟群的分离、对齐与聚合（`engines/fauna/`） |
| Hart, Nilsson, Raphael 1968 | [A Formal Basis for the Heuristic Determination of Minimum Cost Paths](https://doi.org/10.1109/tssc.1968.300136) | IEEE Trans. Systems Science and Cybernetics 4(2) | A* 寻路（`src/kernel/paths.cpp`） |

**人体关节表中的测量数据**（`src/body/joints/biped.json`）。部分数值由文献数值推导得出。该表还使用了论文以外的参考资料；没有可靠测量值的关节保持未设。

| 作者与年份 | 标题 | 发表于 | 用途 |
| --- | --- | --- | --- |
| Ludewig et al. 2009 | [Motion of the Shoulder Complex During Multiplanar Humeral Elevation](https://doi.org/10.2106/jbjs.g.01483) | J Bone Joint Surg Am 91(2) | 肩、锁骨、肩胛的范围与联动 |
| Mount, Whitmore, Stealey 2003 | Evaluation of Neutral Body Posture on Shuttle Mission STS-57 (SPACEHAB-1) | NASA TM-2003-104805 | 舒适角 |
| Abdelhafiz et al. 2023 | [Biomimetic Tendon-Based Mechanism for Finger Flexion and Extension in a Soft Hand Exoskeleton](https://doi.org/10.3390/s23042272) | Sensors 23(4) | 手指末两节的联动比例 |
| Xu et al. 2022 | [The 6 degrees-of-freedom range of motion of the L1–S1 vertebrae in young and middle-aged asymptomatic people](https://doi.org/10.3389/fsurg.2022.1002133) | Front Surg 9 | 腰椎范围 |
| Pearcy et al. 1984 † | [Three-Dimensional X-ray Analysis of Normal Movement in the Lumbar Spine](https://doi.org/10.1097/00007632-198404000-00013) | Spine 9(3) | 腰椎屈与伸的比例 |
| Borkowski et al. 2016 | [Challenging the Conventional Standard for Thoracic Spine Range of Motion](https://doi.org/10.2106/jbjs.rvw.o.00048) | JBJS Reviews 4(4) | 胸椎范围 |
| Moroney et al. 1988 | [Load-displacement properties of lower cervical spine motion segments](https://doi.org/10.1016/0021-9290%2888%2990285-0) | J Biomech 21(9) | 颈椎刚度 |
| Panjabi, Brand, White 1976 † | [Three-dimensional flexibility and stiffness properties of the human thoracic spine](https://doi.org/10.1016/0021-9290%2876%2990003-8) | J Biomech 9(4) | 胸椎刚度 |
| Schultz et al. 1979 †; Berkson et al. 1979 † | Mechanical Properties of Human Lumbar Spine Motion Segments, [Part I](https://doi.org/10.1115/1.3426223), [Part II](https://doi.org/10.1115/1.3426225) | J Biomech Eng 101(1) | 腰椎刚度 |
| Lin, Ju, Huang 2005 ‡ | [Gender and age effects on elbow joint stiffness in healthy subjects](https://doi.org/10.1016/j.apmr.2003.12.027) | Arch Phys Med Rehabil 86(1) | 肘刚度 |
| Formica et al. 2012 ‡ | [The passive stiffness of the wrist and forearm](https://doi.org/10.1152/jn.01014.2011) | J Neurophysiol 108(4) | 腕刚度 |
| Kuo, Deshpande 2010 | [Contribution of passive properties of muscle-tendon units to the metacarpophalangeal joint torque of the index finger](https://doi.org/10.1109/biorob.2010.5626918) | IEEE BioRob | 食指根部的被动力矩 |
| Silder et al. 2007 | [Identification of passive elastic joint moment–angle relationships in the lower extremity](https://doi.org/10.1016/j.jbiomech.2006.12.017) | J Biomech 40(12) | 髋、膝、踝的被动力矩，含两处符号修正 |
| Leite et al. 2012 | [Relationship between joint passive stiffness and hip lateral rotator concentric torque](https://www.scielo.br/j/rbfis/a/sCSqRpNntJmyhdDTsbmk8GS/?lang=en) | Rev Bras Fisioter 16(5) | 髋旋转刚度 |

† 数值转引自后来的文献，未读原文。‡ 数值取自摘要或检索片段，未读全文。

**动作引擎规划参考的思路。** 仅用于设计，尚未实现，见 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)。

| 作者与年份 | 标题 | 发表于 | 用途 |
| --- | --- | --- | --- |
| Witkin, Kass 1988 | [Spacetime constraints](https://doi.org/10.1145/378456.378507) | Computer Graphics 22(4) | 以约束加省力目标求解动作 |
| Mordatch, Todorov, Popović 2012 | [Discovery of complex behaviors through contact-invariant optimization](https://doi.org/10.1145/2185520.2185539) | ACM Trans. Graphics 31(4) | 不依赖动作数据的多接触动作 |
| Yin, Loken, van de Panne 2007 | [SIMBICON: Simple Biped Locomotion Control](https://doi.org/10.1145/1276377.1276509) | ACM Trans. Graphics 26(3) | 以简单规则保持平衡 |
