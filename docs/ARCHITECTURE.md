# 架构

## 分层

```
宿主（游戏、编辑器插件、命令行、Python、agent）
   │  C ABI：ts_open / ts_call / ts_tick / ts_channel，JSON 进出
   ▼
Host（src/kernel/context.cpp）        describe · devices · channel · export · save · load
   │
   ▼
根引擎：world，或任意一个分支引擎
   │  world 按 "<engine>.<op>" 路由，按依赖顺序 tick 与 present
   ▼
分支引擎（engines/<id>/，一个引擎一个目录）
   │  只读写 Context 中的通道与记录，彼此不直接调用
   ▼
Kernel：Json、Channel、Record、Mesh/Instance/Scene、Skin/Clip、MeshBuilder、通行网格与 A*、gpu、io
   │
身体模块（src/body）与植被模块（src/plant）：生物与植物的大类，共用内核的参数化设计与曲面生成
```

## 数据模型

- **通道（channel）**：边长 `n` 的方格浮点网格，每格 1 米，行优先。命名为 `<engine>.<name>`，例如 `terrain.height`、`terrain.cover`（RGBA）、`hydro.depth`、`navigation.blocked`。宿主可用 `ts_channel` 零拷贝读写。
- **记录（record）**：JSON 列表，例如 `flora.instances`、`settlement.sites`、`hydro.ports`。
- **渲染数据包（Scene）**：网格（位置、法线、线性颜色、索引）加实例（位置、偏航、缩放、色调）。Y 轴向上、右手系、米。带骨骼的网格另有 `Skin`：关节（父子与静止偏移）、每顶点 4 个关节与权重、循环动作（每帧每关节一个四元数，加根偏移）；实例给出动作与时间，渲染按实例做 CPU 蒙皮，glTF 导出骨骼、蒙皮与动画。

引擎之间只通过通道和记录协作。所以一个分支引擎单独加载时，缺什么输入就由宿主写入对应通道（例如单独使用 `hydro` 时，用宿主操作 `channel` 写入自己的 `terrain.height`），不需要其他引擎在场。

## 渲染：统一渲染引擎

决定：渲染独立为一个 `render` 引擎，所有引擎共用；每个引擎只保留 `present()`，负责把自身状态转成中立的渲染数据包。

理由：

- 渲染迭代集中在一个文件。光照、雾、抗锯齿、GPU 后端只改一处，所有引擎同时受益。
- 引擎的“自带渲染器”仍然存在，但只是数据：`present()` 不依赖任何图形 API，因此同一份数据既能被 `render` 引擎绘制，也能导出为 glTF/OBJ，或交给 Unreal、Unity、Godot 的原生渲染器。
- 外部引擎通过 `present` 操作返回网格 JSON，自动进入同一条渲染与导出链路。

`render` 引擎提供 CPU 软光栅（确定性、无窗口、支持超采样）、Metal 光栅（4x MSAA）和可选 Vulkan 计算光栅（单采样），使用相同的光照模型。

## 模式

- **realtime**：宿主每帧调用 `ts_tick(dt)`，模拟逐步推进。
- **bake**：`world.bake` 把所有可模拟的引擎推进到静止（或达到时间上限），之后 tick 不再改变结果，导出即为烘焙结果。
- **hybrid**：先烘焙得到稳定起点，再切到 `world.mode {"value":"hybrid"}` 继续实时推进。`export` 的 `package` 格式包含 `state.json`，运行时可从烘焙状态无缝接续。

## 设备

`device` 取 `cpu`（默认）、`gpu` 或 `auto`。Host 启动时探测 GPU（macOS 默认 Metal；显式构建 Vulkan 时使用 Vulkan；其余原生构建只报告加载器），并用 `gpu::selftest()` 编译、执行一个小计算核并核对结果。

- `gpu`：严格模式（`Context::gpu_required`）。探测或自检失败时 `ts_open` 返回错误；运行中任何 GPU 路径失败，该操作报错，不回退 CPU。
- `auto`：自检通过才用 GPU，否则用 CPU；运行中 GPU 失败时回退 CPU，并在 `notes` 中说明。

当前 GPU 覆盖：

- `hydro.simulate` / tick：输运分为 sources、edges、budget、scale、apply、outlets、boundary 七个计算核。测试 `gpu_matches_cpu` 对比水量和湿格数。
- `render.image`：Metal 或 Vulkan。测试 `gpu_raster_matches_cpu` 对比解压后的图像与 CPU 输出。

## 语言与框架

- C++20 实现内核与引擎：性能、可移植、无运行时依赖，Unreal、Godot（GDExtension）、Unity（原生插件）、Cocos 都能直接链接。
- C ABI 作为唯一的跨语言边界：C#、Python、Rust、Lua、GDScript 绑定都只是薄壳。
- Metal 和 Vulkan 共用 `gpu::Batch` / `gpu::raster` 接口。Metal 运行时编译，Vulkan 在构建时嵌入 SPIR-V；D3D12 尚未实现。
- 网页与 WASM：通过 Emscripten 生成 ES 模块和 CPU 版 WASM，禁用外部动态库。

## 刚体物理与建筑几何

- **physics（默认内置后端）**：自写 CPU 刚体求解器，不依赖外部物理库。支持箱体、球体和木、石、金属、橡胶、冰五种材质。按不超过 1/120 秒的子步推进，使用四元数积分、分离轴检测、接触冲量与摩擦。地形用中心采样的局部切平面近似，建筑用按朝向和立面高度放置的实心箱体。碰撞为离散检测，高速小物体可能穿透。
- 从 `planet.state` 读取重力；按 `hydro.depth` 估算浸没比例（球冠体积或箱体竖直跨度），按 `hydro.current` 计算相对水流阻力。刚体状态及休眠计时保存在 `physics.bodies`，随世界存档恢复。射线只查询动态刚体。呈现时合并为一张世界坐标网格。
- **Jolt Physics**：`TESSERA_WITH_JOLT=ON` 时，每个物理引擎持有自己的 `PhysicsSystem`。Jolt 负责宽相与窄相检测、动力学积分、接触和约束求解、冲量、休眠及唤醒。每步不超过 1/120 秒。地形使用静态平面或高度场；地形、建筑或刚体拓扑改变时重建。浮力和水阻仍来自通道。默认用 LinearCast 扫掠平移。旋转箱体按角速度与半对角线估算角点速度，将单步角点弧长限制在最短边的 1/4 以内，每次求解后重新估算，质心静止时也生效。这是有限步近似，不是解析旋转扫掠。单次物理推进超过 16384 个子步会报错，需缩短 tick。`ccd:false` 关闭该刚体的扫掠与主动细分。
- `physics.constrain` / `physics.unconstrain` 支持固定、球铰、铰链及定长约束。世界锚点和轴换算成局部参考系后保存在 `physics.constraints`，删除刚体时删除关联约束。存档保留位置、速度、旋转、休眠标志、CCD 和约束，不保存求解器内部接触缓存。
- **Manifold**：`TESSERA_WITH_MANIFOLD=ON` 时，普通建筑按立面计划生成 0.22 米厚的中空墙体，减去门窗切割体，并把门板和玻璃内移。未启用时保留块面与贴片。
- **建筑碰撞**：同时启用 Jolt 和 Manifold 时，settlement 在有刚体时按需生成 `settlement.colliders`，同规格建筑共享局部三角网格。碰撞体复用建筑布尔实体的墙体、楼板、台阶和屋顶，门窗洞口不填门板、玻璃或装饰件。physics 按场地位置、地面高度与朝向实例化静态 MeshShape。建筑修改或读档后重新生成。其他配置沿用有朝向的实心建筑箱。
- `settlement.solid` 复用建筑及城防构件的几何布局，合并墙壳、基础、屋顶、加厚的面板和装饰。可按原地形三角形对角线构造局部封底地块，进行交、并、双向差集。输出检查非退化三角形和每条边的反向配对；单张网格允许内腔及多个闭合分量。与 `present()` 的实例和着色网格分开，不回写高度场。操作与构建示例见 [README](../README.zh-CN.md#可选物理与几何后端)。

## 外部引擎

任何能导出 C 函数的语言都可以写引擎：导出 `ts_engine_entry`，返回 `ts_engine_api`。宿主在 `create()` 时传入 `ts_host_api` 函数表（通道、记录访问），所以外部引擎不需要链接宿主库。示例：`examples/external/stones.c`。

## 阶段

1. **已完成**：内核、C ABI、world 与六个分支引擎、Metal GPU（水体、渲染）、九种导出配置、Python/C# 绑定、命令行、外部引擎接口、测试。
1.5 **v1 已完成**：世界核心引擎补齐为地形、水、建筑、植被、天气、动物、人。world 顺序为 terrain → weather → hydro → flora → settlement → navigation → fauna → people → physics → render。耦合只经由通道与记录：`weather.state` 驱动水体降雨、风浪、渲染光照、动物与居民的作息；`weather.snow` 让地形变白；`people.agents` 让动物逃跑。效果为可用级别，未做精调（云是网格团块；动物与人后来改为身体大类，见下文）。
1.6 **星球虚拟模式已完成**：`planet` 引擎随 world 自动加载，默认 1:1 地球，地图中心锚定在某个经纬度（可按气候带自动选纬度）。星球不产生网格，只发布 `planet.state`：日月方向、昼长、潮汐与海平面、重力、气候带、弧度。游戏时钟上移到内核（`Context::clock`，宿主操作 `clock`），天文计算上移到内核（`sky_at`），天气只读取它们。水体的地图边界可开放为海、出口或上游入口（`hydro.edge`），海面随潮汐升降，重力来自星球。world 在 present 末尾按星球半径统一弯曲地面与实例。真实模式（星球或星系做成几何）尚未实现，`mode:"real"` 会报错。虚拟海洋：`planet.state.ocean` 给出外海漂流（按纬度带，可覆盖）、涨落潮、海温和鱼群丰度；水体输出 `hydro.sea`（与外海连通的水域）和 `hydro.current`（流速场，外海漂流叠加在海域上）；海鱼（`sea_fish`）只在海域里活动，成群从海边界游入、随洋流漂移、停留一段时间后游出（`fauna.ocean` 控制数量与停留时间）。地形工具与区域填充现在覆盖地图最外圈，海岸和河谷可以挖到边界。
2. **下一步：核心引擎初步细化**。星球、海洋等辅助系统停在粗糙可用的程度。每个核心引擎做一轮初步细化，可用即转下一个：
   - 地形（已完成初步）：`generate` 预设 plains / hills / mountains / coast，液滴侵蚀 `erode`，`paint` 按坡度、水边、雪线自动铺岩石、碎土、沙、雪。
   - 水（已完成初步）：`river` 用优先洪泛找到下坡路线，挖河床、填沿途湖泊、加水源与出口。
   - 天气（已完成初步）：雨丝与雪花粒子、雾（晨间潮湿无风时自然出现，可固定）、植被随季节变色并在积雪处变白。
   - 建筑（含道路，已完成初步）：道路分 arterial、street、road、lane、alley、track、path 七级，绘制车道线、人行道与路缘，路口处人行道断开，跨水处画成桥面；铺路时把路基整平并与两侧地面过渡。`develop` 先铺路，再沿路两侧切地块，建筑正面朝路，退让时从门口铺一条小路接到路上；接不上路的建筑不放。密度（rural、village、town、city）取自 `planet.state.population`（星球按经纬度生成人口分布，可用 `planet.anchor population` 固定），风格（alpine、nordic、temperate、mediterranean、desert、tropical）取自气候带与海拔。农庄是一条乡道加几条土路、农舍带谷仓；村庄是主路加支路、独栋房、教堂、旅店、商店；城镇是方格街道、联排房、沿干道的商店；城市是方格街区、四车道干道、后巷、写字楼与公寓，越靠中心越高。立面由同一份计划生成几何与记录：每层一排窗，门单占一个开间，门窗间距不小于 0.6 米，联排房侧墙无窗。
   - 生物（人与动物，已完成初步）：四个大类 biped、quadruped、winged、finned 各有一套标准骨骼、一套形体算法和一组标准动作，物种与体型只是参数。形体是沿骨骼的锥段做平滑并集，再用 surface nets 取出一张连续闭合的低面网格（平面着色），没有球体或六面体拼装；蒙皮权重按到最近骨骼及其骨架相邻骨骼的距离计算，所以左腿不会带动右腿。两足参数：身高、肌肉、脂肪、男女体态、驼背、头身比、腿长、发量、袖长；四足参数：体长、肩高、围度、腿粗、颈长与角度、头长、吻长、耳长与下垂、尾长与尾粗、羊毛、角、鹿角、蹄或爪；有翼：翼展、体长、翼宽、颈、头、喙长与喙厚、尾、腿；有鳍：体长、体高、体宽、头长、尾鳍、鳍。颜色按部位（皮肤、头发、上衣、裤子、鞋；体色、腹色、斑纹色、脸、腿、蹄、鼻、角），花纹 stripes、spots、patches。标准动作：两足 idle、walk、run、work、wave、sit；四足 idle、walk、trot、run、graze；有翼 idle、hop、fly、glide；有鳍 idle、swim、dart；动作时长随体型缩放。预设：man、woman、strong_man、heavy_man、old_man、old_woman、child、deer、sheep、fox、dog、cat、horse、cow、bird、gull、crow、fish、sea_fish、carp。glTF 中第二个场景 `rigs` 放每种外观的骨骼、蒙皮网格与动画，世界场景里是静止姿态，`instances.json` 给出每个实例的动作与时间。各编辑器对第二个场景与动画的导入未验证。
   - 植被（已完成初步）：六个大类各一个标准生长算法，物种只是参数。阔叶（broadleaf）：主干到分叉点，分出若干主枝，每枝再分两根细枝，枝端与树冠内是带噪声起伏的叶团，垂枝种（垂柳）从树冠外缘拱出成百条细垂丝，成帘垂向地面；参数为高度、干径、枝下高、冠幅、主枝数、开张角、下垂、叶团大小、充实度、花量、落叶。针叶（conifer）：直立主干，逐层轮生的枝片，按圆锥或圆柱轮廓收分；参数为高度、干径、枝下高、冠幅、冠形、层数、枝梢下垂、层次分明度、落叶。棕榈（palm）：带环纹的弯曲茎，顶端一圈拱形羽叶（叶片沿中脉折起，边缘成小叶锯齿）；参数为高度、茎径、弯曲、叶数、叶长、叶宽、下垂、环纹。灌木（shrub）：多茎丛生，叶团贴地展开，可开花、挂果。草本（herb）：一丛叶片或蕨叶，加花茎上的花朵或穗；用于花、芦苇、草、蕨、小麦、薰衣草。肉质（succulent）：带棱的柱茎与侧臂（仙人掌），或厚叶莲座（龙舌兰）。木质与叶团用内核的锥段平滑并集与 surface nets 生成连续闭合网格，叶团带噪声起伏，花与果按噪声成片着色；叶片、羽叶、花瓣、穗是双面薄带。每个物种生成 3 个变体，按位置挑选。植物随风摇摆：每株一条四节骨链（base、stem、crown、top），按高度蒙皮，悬垂的叶丝与羽叶跟随所挂的高度；三个循环动作 calm、breeze、gale，周期随株高变长，草本最柔、针叶较硬、肉质植物不动。flora 按 `weather.state` 的风速选动作（<3 m/s calm，<10 m/s breeze，否则 gale），每株相位不同；glTF 的 `rigs` 场景含这些动画。预设 27 个：oak、maple、birch、cherry、willow、poplar、cedar、pine、spruce、fir、cypress、larch、palm、date_palm、bush、juniper、rose、berry_bush、bloom、reed、grass、fern、wheat、lavender、cactus、barrel_cactus、agave；风格新增 boreal、tropical、desert、garden、field。记录 `flora.instances` 的种类序号保持不变，新物种只追加。
3. **进行中**：
   - Godot GDExtension 与 Unreal 插件外壳已写，使用同一份 C ABI 会话封装。已测试会话生命周期和错误处理，未在两款编辑器中编译、加载或运行。接入方法见 [编辑器绑定](EDITOR-BINDINGS.md)。
   - PNG/ZIP 压缩已实现。两者共用 32 KiB 滑动窗口、固定 Huffman 编码的 DEFLATE；PNG 加 zlib 封装，ZIP 按文件选择压缩或原样存储。已验证解压、校验和与高度值往返。
   - Vulkan 后端已写，尚未编译或实机验证。计算批次采用共享可见缓冲和显式屏障；离屏光栅分深度、同深度三角形选择、像素着色三次调度。当前仅验证 Metal 与 CPU 对照。构建和强制后端测试见 [接入说明](EDITOR-BINDINGS.md)。
4. **进行中**：
   - WASM：已用 Emscripten 构建并在 Node.js 验证会话、模拟、存档与导出，未在浏览器验证。
   - Unity：已组装本地 UPM 包，使用 Unity 6 的 C# 编译器和运行时验证原生调用，未在编辑器中导入或进入播放模式。
   - 增量导出：目录导出指定 `incremental:true` 时逐块比对文件内容，跳过相同文件并返回 `skipped` 路径列表。仍生成完整内存包，不删除旧文件，不支持 ZIP 或内联输出。
   - Manifold 已接入整栋水密网格及局部地形布尔运算，测试覆盖门窗、闭合边、体积守恒和 OBJ/GLB 输出。Jolt 已接入动力学世界、四类约束和连续碰撞。
