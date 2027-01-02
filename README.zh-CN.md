# Tessera

[English](README.md) | 中文

Tessera 是一套世界生成与模拟中间件：一个世界引擎，搭配若干可独立使用的分支引擎。游戏可以把它当运行时中间件加载，编辑器和工具链可以把它当开发中间件加载；开发者和 agent 用同一套 JSON 接口调用，结果可以直接使用，也可以按目标编辑器导出为文件、目录或 zip。

在线试玩：[《没这个人》第一夜](https://jcplus.github.io/tessera/no-such-person)，雪夜小镇里的 HD-2D 恐怖游戏，浏览器直接打开；代码独立，不使用本引擎（[源码](demo/no-such-person/)）。

在线观看：[《雪谷伏击》](https://jcplus.github.io/tessera/caligo-tempestas)，装甲车队在雪谷遭伏击的三分钟短片，浏览器实时演算。谷地、火焰和士兵由本引擎预先算好，写进页面（[源码](demo/caligo-tempestas/)）。

许可证：Apache License 2.0。

## 组成

| 引擎 | 作用 | 单独使用 |
| --- | --- | --- |
| `world` | 加载、排序、驱动分支引擎；配方执行；realtime / bake / hybrid 模式；外部引擎加载 | `libtessera` |
| `planet` | 地图所在的星球：经纬度与朝向、日月方向、昼长、潮汐与海平面、重力、气候带、地面弧度；默认 1:1 地球，可改半径、重力、日长、年长、轴倾角。默认的虚拟模式只提供参数；`planet.configure mode:"real"` 给整个星球一片陆地与海洋（`relief`、`sea`、`gullies`、`seed`），画在地图四周，从地面到太空都能看；`terrain.generate preset:"planet"` 取出地图所在的那一块 | 随 `world` 自动加载 |
| `terrain` | 高度场与地表覆盖：笔刷、区域塑形、路线（山脊、峡谷、河道、坡道、土路）、程序化生成、导入。雪压实后才承重：居民和动物留下足迹，宿主自己移动的脚用 `press` 压出，刚体犁出带雪埂的沟，风把浮雪吹进洼处并堆成雪丘；新雪填平，融雪抹去。`generate` 的 `ribs` 在陡坡上切出棱脊和冲沟；`gully` 给任意现有地形切出逐级分叉的冲沟；`river` 沿河谷铺一条会摆动的河：弯道在平原上长大并向下游移动，凹岸切深，颈部截断后留下牛轭湖，水面向下游从不升高 | `libtessera_terrain` |
| `weather` | 随地点气候变化的天气：十个气候带的逐月均值，干湿期、毛毛雨、层状雨、阵雨、雪、雾、大风；地形影响风、雨和积雪，`forecast` 给出之后的实际天气。天空颜色由大气散射算出，雷阵雨带闪电并给出雷声到达时间；阵雨随云移动，远看是垂到地面的雨幕，闪电会把它照亮，屋顶挡雨，地面淋湿后逐渐变干。输出光照、供 `render` 绘制的云，以及供 `hydro` 使用的雨水和融雪 | `libtessera_weather` |
| `hydro` | 带动量和河床摩擦的浅水流动：倒水、降雨、水源、排水口、排空。地图边界开放，水会流出图外，河从图外流入，海和湖在图外延续；`hydro.rivers` 给整张地图的河谷配水。输出海域与流速场；随天气降雨，水面随风起浪，每处浪的大小取决于上风方向有多远没有遮挡；`hydro.swell` 引入涌浪，近岸破碎起沫并冲上沙滩；`hydro.fall` 放出瀑布。实时步进或烘焙到静止 | `libtessera_hydro` |
| `sand` | 地表的松沙：干沙滑到安息角，湿沙能直立；水流与海浪搬运沙，水会下渗和渗出；按体积挖和倒，沙量守恒；`dunes` 堆出横在风向上的沙丘，迎风坡缓、背风坡为安息角 | `libtessera_sand` |
| `stone` | 散石：沿节理与层理切出漂砾、石块、石板、碎石、卵石，分花岗岩、砂岩、石灰岩；落石滚下陡坡堆在坡脚，溪流按水力分选并磨圆石头，每块石头都落在地面或别的石头上；岩壁、岩丘和陡坡露出带岩层、裂缝与悬挑的岩面，与地面无缝相接 | `libtessera_stone` |
| `flora` | 植被：27 个物种分属六个大类（阔叶、针叶、棕榈、灌木、草本、肉质），由枝干骨架生长而成，有树龄、四季与细节级别；`forest` 按气候成层造林，真实星球上相邻两张地图在同一地点长出同一棵树；远处的植物改用从该方向看到的面片（`detail` 的 `far`）；可按风格、密度和选址规则散布，沿线种植、疏林、替换、清除。`turf` 按要求的覆盖率铺草皮并返回实际值，草皮会被踩倒再弹起；`moss` 长在石头、岩壁和墙上；`climb` 让常春藤等攀援植物上墙并绕开门窗。植物随阵风弯曲 | `libtessera_flora` |
| `settlement` | 道路与建筑：`develop` 按星球位置的人口密度与气候生成农庄、村庄、城镇或城市（分级路网与桥梁、道路之间的土地全部切成临路地块、门朝路、平整路基与地基、磨坊、码头与农田）。建筑有矩形、L、T、U、院落五种体量，按楼层排窗；墙与门槛挡水；夜里窗户和路灯发光。另有单栋、加路、城堡、旗帜。`settlement.furnish` 或 `develop`、`place` 的 `rooms` 给建筑做出室内：按用途分房间、摆家具、装楼梯，窗后就是走得进去的那间房；居民在里面睡觉、坐、干活，刚体能穿过门洞，每间房一盏灯，光不出墙。`settlement.rooms` 记录列出房间、洞口、家具、落脚点与碰撞盒。`render.image` 里，镜头 60 米外到 200 米的窗户照样看得见屋内。 | `libtessera_settlement` |
| `fire` | 以热气流计算的火焰与烟：营火、篝火、着火的房屋、做饭取暖时冒烟的烟囱。风带走烟，地形和屋顶使它绕行；自行绘制烟雾的宿主可以读取数据 | `libtessera_fire` |
| `navigation` | 脚、蹄、爪、涉水四类移动者的通行代价：坡度、水、道路、桥、静止的刚体、落差。A* 寻路、共用流场、可达性检查；人与动物互相避让 | `libtessera_navigation` |
| `flight` | 飞机：滑跑起飞、按剩余推力爬升、压坡度转弯、侧风修正，沿航线飞行并避开地形 | `libtessera_flight` |
| `effects` | 只供观看的光、火、烟：带闪光、火球、烟和火星的爆炸；沿给定路线飞行、带尾焰和烟迹的模型 | `libtessera_effects` |
| `sound` | 不用录音，现场合成声音：按地面区分的脚步，按材质、重量和速度变化的碰撞，落水，按天气给出的时刻到达的雷声，风、雨、流水和火。`listen` 放置耳朵并开启，之后每步把双声道采样写入 `sound.block`；`play` 加一个声音，例如开门；`sample` 与 `take` 写出 WAV | `libtessera_sound` |
| `grime` | 年久失修的痕迹：墙角的蛛网、把生物系在四周的丝束，拉得太急会断，微风或有人经过就会晃动，强风会吹断；`dense` 在主丝之间加细丝，人穿过时丝被扯断并挂在身上；粘液是粘稠流体：沿体表往下流，在底部积聚，成丝下垂、变细、断开、滴落，在地上铺开并干涸，总量守恒，被踩过、爬过的会涂抹到别处，踩进去会粘脚、走不快、跑不动，给出鞋底位置（`feet`）就拉出丝来；酸液（`acid`）落地后铺开、蚀出坑，冒泡、起雾，直到用尽，总量守恒；`wear` 让墙、地面或桌面逐步变旧，每一步都从上一步的结果出发；灰尘被脚印和拖痕扫开。`web`、`slime`、`age`（若干年的灰尘与蛛网）、`wear`、`spill`、`acid`、`feet`、`window` | `libtessera_grime` |
| `fauna` | 动物：鹿、羊、狐、马、鸟群、鱼群、海鱼群，新增物种只需数据，身体可用任一生物大类，例如六足的 `ant`、`giant_ant`、`beetle`、`giant_beetle`、`cricket`。按栖息地放置，成群游走、饮水、吃草、休息、逃跑；海鱼随洋流漂移。步态随速度变化。六个马品种可沿路线骑乘，马蹄着地不滑。`look` 可改任一物种的外观。`embody` 给出任意尺寸的蠕虫（在茧中嚅动）或水母（钟体收放），可放在原地，也可由 `physics` 的刚体携带，`pace` 调快慢，`slime` 让蠕虫体表挂粘液，`firm` 定软硬，躺着时被自重压平、吊着时下坠；`roam` 让携带它的刚体偶尔爬行一段或侧滚，`range` 限定离原地多远；`provoke` 让蠕虫在有人走近时先收缩几下，再朝那人喷酸，大的朝下喷，量随体型增加 | `libtessera_fauna` |
| `people` | 居民：以家庭入住，有岗位、日程，下雨会避雨。身体按性别、年龄、身高、体重等尺寸生成，脸会动、会眨眼。走 4 档、跑 3 档，支撑脚不滑，在雪里会下陷；`people.steps` 给出每次落脚的位置、速度和地面种类；`pose` 用数值摆姿势，手能抓握；`hold` 可让动作只做一遍，动作里有左右侧翻、前翻和后撤步；`wear` 给人穿披风、围巾、裙子、腰带，有九种面料；身体本身可带垂耳针织帽、背包、条纹宽袖、靴子或系带鞋、整件连衣裙、补丁与脏污，`drawn` 让脸从写实过渡到动画风格 | `libtessera_people` |
| `physics` | 箱体、球体、胶囊、凸体；碰撞、浮力、风阻、帆、舵、持续力、挂在刚体上的灯、会被掩体减弱的爆炸、能直立行走的刚体、固定不动的刚体、关节，以及会下垂、随风和经过者的气流飘动、能拉住物体的绳索；`gale` 是脆弱绳索被吹断的风速，`firm` 让物体按软硬变形。接触、落水、受击以事件给出。内置求解器或 Jolt | `libtessera_physics` |
| `render` | 共享渲染引擎：把各引擎的渲染数据包绘制成图像，含级联阴影、体积云（云内多次散射由一个小型网络估计）、星空、灯光、湿地面、顶面起伏的谷地雾、干沙上的风纹与雪面闪光、烟火和水下画面；CPU 软光栅、Metal 或 Vulkan。`render.capture` 把一间房从窗洞外拍 25 张带深度的照片，`render.windows` 让窗户按视线显示这间房。`render.texture` 生成九种无缝材质：混凝土、其表皮下的骨料、地坪、钢、锈、丝、针织、上漆木板与裸木板，并可叠上 `grime.wear` 推演出的旧化；网页里另有[实时渲染器](#实时渲染器) | `libtessera_render` |

`terrain`、`hydro`、`settlement`、`flora`、`weather`、`fauna`、`people` 是世界的核心引擎。每个世界都站在一个星球上：`world` 自动加载 `planet`，虚拟模式的星球只提供参数与边界，不产生网格；真实模式另画出地图以外的陆地与海面。模拟始终只在地图范围内。所有引擎共用一个游戏时钟（宿主操作 `clock`）。宿主操作 `record` 可直接读取任意记录，例如 `fauna.animals`、`people.agents`、`weather.state`。

每个引擎都有 core（算法）和 present（输出中立的渲染数据包）。渲染统一交给 `render` 引擎；宿主也可以不用它，直接取渲染数据包、glTF 或 OBJ 用自己的渲染器。设计见[结构](#结构)。

## 构建

需要 CMake 3.20+ 和支持 C++20 的编译器。macOS 上自动启用 Metal GPU 后端。可选 Vulkan、WASM 和 Unity 本地包见[编辑器与平台](#编辑器与平台)。目录导出支持 `incremental:true`，跳过字节相同的文件。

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

约束类型为 `fixed`（固定）、`point`（球铰）、`hinge`（铰链）、`distance`（定长）、`rope`（两端距离不超过 `length`），两种后端都支持。传 `b` 可连接另一个刚体，省略或填 0 则连接世界。锚点和轴使用世界坐标。定长约束用 `anchor_b` 指定另一端，连接世界时必填。Jolt 默认对平移做直线扫掠，对旋转箱体按角点速度自适应细分时间步，避免细长物体绕固定轴快速转动时漏碰。可用 `ccd:false` 逐个关闭。内置后端只支持离散碰撞。

`physics.add` 传 `pinned=True` 的刚体固定不动，可以承托其他物体。`physics.rope` 把绳索系在刚体上、某个位置上，或系在两者之间：

```python
shelf = w.call("physics.add", position=[12, 9, 12], size=[3, .3, 1], pinned=True)
lamp  = w.call("physics.add", position=[12, 6, 12], size=[.4, .3, .4], material="metal")
w.call("physics.rope", a=lamp["id"], anchor=[12, 6.15, 12], b=shelf["id"], anchor_b=[12, 8.85, 12], length=3)
w.call("physics.rope", anchor=[4, 8, 12], anchor_b=[10, 8, 12], length=7)   # 松弛的电缆
w.call("physics.rope", a=lamp["id"], anchor=[12, 5.85, 12], length=1.5)     # 自由垂下的一端
```

所有绳索的点在表 `physics.strands` 中（id、x、y、z、半径），每步更新；`present` 以网格 `physics.ropes` 给出绳索外皮，近处细、远处粗。

绳索可以有样子和性格：`laid=3` 画出三股绞合；`taper` 向末端变细，`frill` 加褶边，`curl` 是生来的弯曲，`stiff` 是保持弯曲的力，`lift` 抵消重量，`swirl` 是周围缓流的强弱。带褶边或漂浮的绳画在网格 `physics.feelers`，适合触须与口腕：

```python
w.call("physics.rope", anchor=[12, 20, 12], length=8, segments=48, radius=.02, taper=.8, lift=.97, stiff=.4, curl=.2, swirl=.35)
```

#### 踩水与毛发

`hydro.ripples` 在一扇跟随刚体的窗口里计算细波：脚和刚体进出浅水时激起涟漪并溅出水滴，波遇岸反射、逐渐平息。它不改变水量。物体落水时激起水冠：水膜 `hydro.film` 扩张、变薄、撕成水滴，并留下泡沫。`hydro.gleam` 给出波浪在水底各处聚集的阳光和水面泡沫。
细波窗口可开 `shore_spray=true`：由引擎把干湿交界处上涨的浪峰转成泡沫和飞沫，飞沫坐标、速度和半径从 `hydro.drops` 读取。
陡岸上高处的薄水膜不再把相邻海面三角形拉上岩壁，共用海面延伸到干岩下方。
可用细波窗口的 `shore_foam_gain`（0–4）单独调整拍岸泡沫和气泡，不抬高浪头，也不改变飞沫粒子。

```python
w.call("hydro.ripples", follow=girl["id"], size=16, cell=.0625)
```

#### 空中与树上的雪

`effects` 在第一次被调用后启用。此后刚体、脚步和枝条会自动扬雪：雪舌、落地后留下的雪块，以及下沉翻滚的雪尘。没有调用过 `effects` 时不扬雪。降雪时雪花布满镜头四周；`weather.state` 的 `ice` 是晴冷空气中的冰晶量，会画出日晕和幻日。

```python
w.call("effects.reset")
w.call("effects.snow", x=32, z=32, size=.3, power=1)
w.call("flora.shake", x=20, z=24)
```

`flora.shake` 抖落针叶树上的积雪，树顶先落；刚体撞上树干也会抖落，新雪会重新积上。

`people.groom` 给某人梳头：`style` 取 `strands`（逐根）、`cards`（发片）或 `tufts`（发束），`tie` 可扎起。`look` 取 `natural`（自然）或 `drawn`（二次元），发束默认为二次元。发根按头皮分布，发丝沿导向发摆动，静止时自然下垂，避开头和肩：

```python
w.call("people.groom", person=0, style="strands", length=.42, density=.9, wave=.3, fringe=.75, part=.25)
```

自然头发输出为网格 `people.hair`，二次元头发为 `people.hair_drawn`。实时渲染器对前者按发丝的反射与透光着色，比一个像素还细的发丝按覆盖率变淡；对后者用两段明暗、天使环、边缘光、描线和刘海投影。[毛发台](demo/hair-1.html)里可以试七种发型、风和急转头。

二次元发束由 `tessera/body/locks.hpp` 生成：每束是闭合的透镜形薄片，沿发丝画出根梢渐变、细丝、束间阴影和边线；底层加宽填缝，外层定轮廓，另有细束和碎发。不需要摆动的造型可用 `lay_locks` 直接铺满一个头：按刘海、鬓发、头顶、后脑、后颈分区，根部分散，`cut_lock` 可按弧长剪短而不改走向，锯齿光带也画在发束上。《雾潮深层》的角色就是这样做的。

同时开启 Jolt 和 Manifold 后，`describe` 中的 `engine.branches.physics.building_collision` 为 `mesh`。尺寸合适的刚体可以穿过门窗洞口，在室内与墙面、楼板等碰撞。门板和玻璃仅用于显示，不需要先执行建筑导出。其余配置为 `box`，建筑是实心碰撞箱；有室内的建筑例外，按墙、楼板、楼梯和家具的盒子碰撞，刚体能从大门进去。

#### 岁月、自重与气流

`grime.wear` 不直接画出旧的样子，而是从新表面开始逐步推演：潮气渗入，水往下流并带走污垢、锈和白霜，裂纹延伸，表皮剥落，露出的部分继续被侵蚀。一小时按分钟推，一百年按年推，一千年按十年推，也可用 `steps` 指定步数。给出 `id` 就从原来的状态接着推，环境可以不同：

```python
table = w.call("grime.wear", material="wood", face="floor", size=1.5, years=60, damp=.7, open=.1)
w.call("grime.wear", id=table["id"], years=40, damp=.2)      # 潮湿六十年后再干燥四十年
w.call("render.texture", kind="wood", worn=True, size=1024)  # 现在的表面
```

软的东西会被自重压变形，程度取决于密度、厚度和 `firm`（开始屈服的应力，Pa）：平放时底部贴平、近地处外鼓，两头吊住时中间下坠，单头吊着时下部变粗。这只改变外观，碰撞外形不变：

```python
w.call("physics.add", shape="sphere", size=1, position=[8, .5, 8], density=1000, firm=4000)
w.call("fauna.embody", position=[8, 1, 8], body={"preset": "giant_grub", "params": {"length": 6}}, firm=12000, rest="floor", floor=1)
```

人和物体经过时会带起气流，扰动近处的蛛网、绳索、头发和宽松衣物。脆弱的东西有 `gale`，即吹断它的风速（m/s）。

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

自己的房间也能放到窗后（开口是房间盒子的整面前墙）：

```python
w.call("render.submit", meshes=room)          # 房间的网格
w.call("render.capture", name="study", at=[0, 1.5, 0], width=4, height=3, depth=4)
w.call("render.submit", clear=True)
w.call("render.windows", windows=[{"room": "study", "at": [0, 1.5, 0], "width": 4, "height": 3}])
```

实测（CPU 与 Metal）：

- `render.windows` 的窗内画面与真房间逐像素平均差 1.1–1.5/255，贴平面照片为 19–30。CPU 与 Metal 差 0.2–0.5/255。
- `settlement` 远窗：在一栋房子和一栋店的正面，比较 60 米界线外侧与内侧真房间的窗内像素。平均差 6.5–8.9/255，封闭外壳为 28–101。
- 40 余栋的镇子首帧拍约 20 间房，多约 0.6–0.9 秒。之后每帧在 CPU 与 Metal 上多 2–5%。

限制：

- 房间是静止的，只能从屋外看，不能走进窗。
- 每份照片按整面墙。细线和没拍到的缝隙会毛糙。
- 每张图最多 24 间不同的远房间，超出的按原样画。`render.image` 的 `far_rooms=False` 关掉远窗。
- 远处关着的门不透视。
- 实时渲染器还没有。Vulkan 代码未编译、未运行。

C：

```c
#include "tessera/tessera.h"
ts_host* w = ts_open("world", "{\"size\":193}", NULL);
char* r = ts_call(w, "terrain.brush", "{\"x\":96,\"z\":96,\"radius\":12,\"amount\":3}");
ts_free(r);
ts_close(w);
```

C#（Unity 等）：`bindings/csharp/Tessera.cs`。操作与参数的完整列表：`tessera describe`，或运行 `python3 tools/gen_docs.py`，把操作表连同每个通道和记录的分量、单位、范围写入 `docs/ENGINES.md`。

### 配方与 agent 调用

agent 只需三步：`describe` 列出全部引擎、操作和参数；调用 `"<engine>.<op>"`，或把多个步骤写成配方；最后 `export`。每次调用返回 `{"ok":true,"result":...}` 或 `{"ok":false,"error":"..."}`。

```json
{
  "engine": "world",
  "options": {"size": 193, "seed": 21, "device": "auto"},
  "steps": [
    {"op": "terrain.generate", "args": {"amplitude": 12, "scale": 70}},
    {"op": "world.bake", "args": {"max_seconds": 300}},
    {"op": "settlement.develop", "args": {"density": "village"}}
  ],
  "export": {"profile": "unreal", "out": "out/valley.zip"}
}
```

用 `tessera run recipe.json` 运行（`--out`、`--profile`、`--device` 可覆盖），或在宿主内调用 `world.run`。

- 坐标单位为米，原点在网格角，`x`、`z` 取 0 到 `size-1`。
- 区域写成 `circle: {x,z,r}`、闭合的 `path`，或带 `radius` 的 `path`（沿线带状）。
- 随机性只来自 `seed`。同一设备上，同样的输入得到同样的输出；CPU 与 GPU 之间只有浮点级差异。
- 参数校验失败的操作不修改状态。配方在出错的步骤停止，之前的步骤已生效。
- 单独使用分支引擎时（`Tessera(engine="hydro")`），操作不带前缀。缺少的输入用宿主操作 `channel` 写入，例如 `terrain.height`。
- `save` 写出全部状态，包括水流动量；`load` 之后可继续模拟。命令行用 `tessera call ENGINE OP ARGS --state snapshot.json` 在多次调用之间保存状态。

## 输出

`export` 支持 `package`（无损通道与记录）、`heightmap`（RAW16 与 16 位 PNG）、`cover`、`water`、`glb`、`obj`、`instances`（JSON/CSV）、`preview`，按 `profile` 换算坐标系和单位：`generic`、`unreal`、`unity`、`godot`、`cocos`、`gamemaker`、`blender`、`max`、`c4d`。输出可以写成目录、zip，或以 base64 内联返回。每次导出附带 `manifest.json`，列出文件、坐标约定和导入步骤。各编辑器的接入方式见[编辑器与平台](#编辑器与平台)。

## 设备

默认 CPU。打开宿主时传 `device`：

- `"gpu"`：必须使用 GPU。打开时检测 GPU 并实际执行一次自检计算；检测不到或自检失败，打开直接报错。运行中 GPU 路径出错也直接报错，不回退 CPU。
- `"auto"`：GPU 可用就用，不可用时使用 CPU，并在 `notes` 中说明。
- `"cpu"`：只用 CPU。

Metal 和 Vulkan 覆盖水体、瀑布、沙、火与渲染，其余只用 CPU。每条 GPU 路径都有规律相同的 CPU 路径和对照测试。`tessera devices` 显示检测结果。

## 结构

```
宿主（游戏、编辑器插件、命令行、Python、agent）
   │  C ABI：ts_open / ts_call / ts_tick，JSON 进出；ts_channel / ts_view，二进制读取
   ▼
根引擎：world，或任意一个分支引擎
   │  world 按 "<engine>.<op>" 路由，按依赖顺序推进各分支
   ▼
分支引擎（engines/<id>/）：只读写通道与记录，彼此不直接调用
   ▼
内核（src/kernel）与大类模块：身体、植被、石头、飞行器
```

- **通道**：方格浮点网格，每米一个采样，例如 `terrain.height`、`hydro.depth`。用 `ts_channel` 零拷贝读写。
- **记录**：JSON 列表或对象，例如 `settlement.sites`、`people.agents`。
- **数表**：供宿主读取的浮点行，例如 `physics.poses`，用 `ts_view` 读取。
- **渲染数据包**：中立的网格、实例、灯和体积数据，右手系、Y 向上、米。带骨骼的网格附关节与动作。由宿主操作 `present` 产出，可只要某些引擎或网格；每个列表有版本号，内容变了才变。

水面只有一个，绘制、浮力和查询都用它。

**查询。** `world.raycast` 返回射线上最近的地形、水面、建筑、石头、刚体、人、动物或飞机，一次可传多条。`world.sample` 给出地面、水、流速、风，以及是否在屋内。`world.events` 给出接触、受击、落水、破浪、闪电、起火、进出门，每条只给一次。射线不认树木和桥面。

**模式。** `realtime` 由 `ts_tick(dt)` 推进；`world.bake` 推进到静止并固定结果；`hybrid` 先烘焙，再继续实时推进。

**外部引擎。** 能导出 C 函数的语言都可以写引擎：导出 `ts_engine_entry`，返回 `ts_engine_api`，不需要链接宿主库。示例：`examples/external/stones.c`。

## 已知限制

| 引擎 | 限制 |
| --- | --- |
| `terrain` | 257 米山地的河谷凹度低于真实值；`terrain.region` 只供宿主读取；足迹和雪沟只出现在露天的积雪上，泥地、沙地、道路上没有；动物的足迹都是同样的圆印，不分蹄形；足迹最多 12000 个，只画眼睛 50 米以内的；自己绘制地面的宿主须重新 `present` 一次 `terrain` 才能看到新足迹 |
| `planet` | 真实模式中地图以外的陆地只供观看：没有植物、建筑和天气变化，不能走上去；地图与周围的接缝靠边缘一条带过渡 |
| `hydro` | 每米一个采样，宽度小于约 2.5 米的船分浪不明显；贴着边界的河会被略去；飞溅只给事件，不绘制 |
| `sand` | 每米一个采样，沙纹只画不算，没有脚印；沙丘堆成后不随风移动；没有悬移质；河流从图外不带沙 |
| `stone` | 石头间接触有几厘米误差；落石只算停在哪里 |
| `weather` | 层状雨和雪不分雨区；闪电不造成破坏 |
| `settlement` | 坡地空地块多，丘陵约三到四成，山地约七成；水不推倒墙；没有隧道。室内按需开启，最多 300 栋；城堡、码头和窄于 3 米的翼没有室内；近处的窗没有玻璃（渲染不支持透明），刚体却不能从窗洞穿过；大门一直开着；屋内的人互不避让，也不避开刚体；一座 40 栋的城市 `settlement.rooms` 约 13 MB，首帧耗时约为三倍；与 Manifold 或 Jolt 合用的室内碰撞没有验证 |
| `flora` | 只有针叶树的枝条单独积雪，成年松树除外；苔藓和攀援植物不长在树和桥上，也不随风动；草叶只画到约 40 米，且不导出；相邻地图只有在同一气候带、并除去边缘一条带时植物才一致；远处的面片在切换距离上没有过渡，积雪的树不用面片 |
| `fire` | 不蔓延，不烧刚体，雨水浇不灭 |
| `navigation` | 狭窄处的密集人群会排队 |
| `flight` | 没有侧滑、尾旋和降落，飞机之间不避让 |
| `effects` | 只供观看，不产生推力、伤害或制导；烟不随风飘；雪尘只在一个高约 2.4 米的盒子里计算，盒子跟随最强的一次冲击；实时渲染器不绘制雪尘和其他体积 |
| `sound` | 墙不挡声，室内没有混响；只有一个听者；没有多普勒变调；动物、说话、爆炸、飞机、滚动与滑动没有声音；响度按经验设定，没有实测核对；正在响的声音不随存档保存；各绑定还不会播放 `sound.block`，由宿主交给音频设备 |
| `grime` | 蛛丝不拉动物体，也不挡路；粘液不使人打滑，只在地形上铺开；酸只蚀地形，蚀坑只供绘制，行走的地面高度不变，也不伤人，只在 `grime.burns` 里报告命中，不流到楼板和台阶上；灰尘只有一个全局厚度，积灰的外观由实时渲染器绘制，`render.image` 只画蛛网与粘液；`wear` 推演的是一块可重复的方形表面，不是逐面墙计算，各项快慢按观感取值，不是实测 |
| `people` 的头发 | 头发不与宽松衣物碰撞，发丝之间不互相推开；头转得快时会有细丝横过脸；二次元长发大多落在肩前。发丝着色与二次元着色只在实时渲染器里有，`render.image` 把头发当普通表面画 |
| `people`、`fauna` | 姿势不检查平衡；脚掌不随坡面倾斜；跑步时前掌入地最多约 2.5 厘米；布料的褶皱会互相穿过，坐姿裙子最明显；宽松衣物不与帽子、背包碰撞，围巾和披风会穿过它们；`embody` 的水母收放不产生推力；蠕虫在平地上爬行和侧滚，不绕障碍；形体的动作都不改变携带它的刚体的外形；软体只在平地上压平；连衣裙的腰部有一道缝，裙摆从那里挂住；补丁自身不起皱；刚体撞上人如同撞墙，没有伤害 |
| `physics` | 物体不会损坏；内置求解器只有离散碰撞；绳索按两端的直线距离拉住物体，绕过棱角时也如此；刚体感觉不到绳重，绳与绳不碰撞；`firm` 只改变外观，不改变碰撞 |
| `render` | `render.image` 的水不折射，倒影里的山和房屋只有一种暗色；雾只到地图边界；它也不使用 `render.texture`；沙纹、雪面闪光、雨幕与网络估计的云光只在 `render.image` 里有，实时渲染器没有；谷雾不随日晒消散。实时渲染器只有 WebGL 2 一条路径，没有等价的 CPU 路径；反射来自屏幕与一个环境立方体，画面外的近物不会出现在反射里；环境光照取自场景自身，不能载入 HDRI 文件 |

Caligo 离线动作研究使用身体模块的索引布片与点面、边边连续碰撞检测。人体单向驱动布料，有限次接触修正不保证消除所有穿插。普通网格布片保持原默认设置。

## 编辑器与平台

有两种接入方式：宿主加载库并调用，或读取 `export` 按 `profile` 写出的文件。`manifest.json` 写明坐标轴、手性、单位和导入步骤，没有专用 profile 的引擎也能读取。

| 目标 | profile | 运行时接入 | 文件接入 | 状态 |
| --- | --- | --- | --- | --- |
| Unreal Engine 5 | `unreal` | `bindings/unreal` 插件 | Landscape 导入 `heightmap.r16`，Interchange 导入 `scene.glb`，`instances.csv` 为厘米、Z 向上 | 文件已测试；插件已组装，未在编辑器内编译 |
| Unity | `unity` | `bindings/unity` 本地包 | Terrain Import Raw，glTFast 读 `scene.glb` | 组件已用 Unity 6 在编辑器外编译运行 |
| Godot 4 | `godot` | `bindings/godot` 扩展 | 拖入 `scene.glb`；`heightmap.png` 用于 HeightMapShape3D | 文件已测试；扩展未在编辑器内运行 |
| Cocos Creator | `cocos` | 原生插件链接 C ABI | `scene.glb` | 文件已测试 |
| GameMaker | `gamemaker` | 扩展调用 C ABI | `preview.png` 为俯视地图，`instances.json` 为像素坐标 | 文件已测试 |
| Blender | `blender` | `bindings/python/tessera.py` | `scene.glb`，`instances.json` 为 Z 向上 | 文件已测试；绑定在 Blender 外测试 |
| 3ds Max、Cinema 4D | `max`、`c4d` | Python 绑定 | `scene.glb`（2023+）或 `scene.obj` | 文件已测试 |
| 其他 | `generic` | 任意语言绑定 C ABI | `data/*.f32`、`records.json`、glTF | 已测试 |

“文件已测试”指测试套件校验了文件结构。在各编辑器内的实际导入均未验证。

**坐标。** 内部网格 x 为 +X，z 为 +Z。glTF 文件始终用 glTF 坐标。实例位置的换算：

| profile | 位置 | 偏航 |
| --- | --- | --- |
| `unreal` | (x·100, z·100, y·100) 厘米 | 取反 |
| `unity` | (x, y, n−1−z) | 取反 |
| `blender`、`max` | (x, −z, y) | 不变 |
| `c4d` | (x, y, −z) | 取反 |
| `gamemaker` | (x·px, z·px)，px 为每米像素 | 不变 |
| 其他 | (x, y, z) | 不变 |

实例朝 +Z，先滚转（右侧下沉为正），再俯仰（抬头为正），最后偏航。有俯仰或滚转的实例在 `instances.json` 和 `instances.csv` 中另带四元数。

**Godot。** 宿主 CMake 项目提供与编辑器匹配的 `godot-cpp` 目标（4.3 以上），用 `add_subdirectory` 加入 Tessera。构建 `tessera_godot`，把构建目录下的 `godot/addons/tessera` 放到 `res://addons/tessera`。GDScript 中依次使用 `TesseraWorld.new()`、`open_world`、`request`、`step`、`close_world`。

**Unreal。** 执行 `cmake --build build --target tessera_unreal`，把 `build/unreal/Tessera` 放入工程的 `Plugins/` 并编译工程。蓝图创建 `TesseraWorld` 对象，依次调用 Open World、Request、Step、Close World。

**Unity。** 执行 `cmake --build build --target tessera_unity`，在 Package Manager 中从磁盘添加 `build/unity/com.tessera.world/package.json`。包中只有当前平台的原生库。添加 `TesseraWorld` 组件后调用 `Session.Call(op, json)`。

**WebAssembly。** 需要 Emscripten 和 Node.js。浏览器须支持 WebAssembly SIMD 和原生异常。只用 CPU。

```sh
emcmake cmake -S . -B build/wasm
cmake --build build/wasm -j
ctest --test-dir build/wasm --output-on-failure
```

`host.mjs`、`three.mjs`、`live/`、`tessera.mjs`、`tessera.wasm` 放在同一目录。`three.mjs` 把网格和实例变成 three.js 几何体，只更新变化的部分，并在两步之间插值，示例见 `examples/three/main.mjs`。

```js
import { createTessera } from "./host.mjs";
const world = (await createTessera()).open("world", { size: 65 });
world.call("physics.add", { position: [16, 4, 16] });
world.tick(0.05);
```

#### 离线角色编辑器

运行 `node tools/humanoit/offline.mjs`，复用本机角色编辑器及其按会话开启的 MCP 通道。工具使用临时回环 HTTP 和独立浏览器配置，不下载角色数据。操作与结束方式见[离线编辑流程](tools/humanoit/README.md)。

#### 巨构

打开离线独立页面[《雾潮深层》](demo/mistborne-depths.html)。在《雾潮回声》的原栈道收集三组回声并点亮灯塔；下层通道打开后按 G 进入《巨构》的地下竖井，穿过庭院到观测台按 E 回传信号。下层默认手动操作，Esc 可恢复导览。方向键加空格侧翻、前翻或后撤步，用来躲巨茧喷出的酸。肩带夹灯射程 4.5 m，接触不良时断续闪烁。两层共用少女基模和独立制作的上衣、裤子、手套、靴子，布料引擎离线松弛裁片。两层均可按 Q 拔枪或收回右腿枪套，不含射击。其他装备仍隐藏，保留照明。

女性新基模的分束刘海沿额头弧面收拢。实时渲染器按主光方向计算最近发束对面部的遮挡，距离越远边缘越柔和，8 至 12 米间逐渐淡出。

女性新基模下移头部支点，颈根向肩部展开，实际头顶可能低于标称碰撞体。面部使用柔和环境补光，向领口渐隐。

加载页显示阶段加权进度、当前任务计数、已用时间和各模块状态。环境遮蔽按每批三个方向烘焙，GPU 确认后更新，首帧绘制后淡出。

实时演示增加面部视角校正、侧脸配色、唇线裁切与描边，不改中性脸。深度、阴影和着色阶段统一裁切描边与唇线。头部和躯干在颈部使用相同的截面与骨骼权重。

女性双足角色（sex=1，包括 woman 和 old_woman）默认使用新的中性头、身体和手部网格，沿用原发型、服装与碰撞代理。新脸仅接入左右闭眼，原捏脸和口型需设 female_base=0。4 米外三角形减到约四分之一，13 米外约三十分之一。百褶裙（pleated=true）增加相邻裙褶联动与抗拉伸约束，普通裙不启用。

羊毛布短时记住深折痕，其他面料保留原有弯曲响应。折边两侧的对角点受压时向外展开，拉伸时不额外收紧织物。仍不能消除所有自穿。详见[测量记录](demo/colossus.md)。

#### 实时渲染器

`live/sheets.mjs` 的 `piecesOf()` 把静止的大网格按空间分块，并生成几级较粗的索引；`coarserOf()` 对会弯曲的外皮做同样的分级。把结果连同 `pieces` 交给 `live.mesh()`，渲染器就只画视野内的块，并保证省去的细节小于半个像素。分级只改索引，顶点不变；硬边处的缝也小于半个像素。

`present` 带上 `eye` 和 `pixel`（一个像素对应的弧度，即 `2 * tan(fov / 2) / 画面高度`）后，画面上移动不到半个像素的绳索沿用上次的网格。不带 `pixel` 时，只沿用完全没动的绳索。

`live/live.mjs` 用 WebGL 2 直接绘制各引擎的网格、灯、水和材质，不依赖第三方库。场景里的每个物体都经过同一流程：法线与粗糙度贴图的物理材质、场景自身的高动态范围环境光照、级联软阴影与接触阴影、环境遮蔽、屏幕空间反射、体积光与空气、水的折射与吸收、时间抗锯齿、按速度的运动模糊、景深、辉光、自动曝光和电影色调映射。毛发、透光的软体、蛛丝和粘液各有自己的光照规律；灰尘积在标为 `dusty` 的物体上，浸湿和被扫过的地方除外。用法见 `demo/colossus/main.mjs`。

**灯的影子。** 位置不变的灯各有一张影子表：1024 个方位 × 128 个距离，记下灯光要多高才能越过更近处的遮挡。`render.image` 自动为离镜头和目标最近的 32 盏生成并沿用，附近的物体变了才重算；24 盏灯在 M2 Pro 上生成约 0.14 秒。影子边界与逐条光线相比误差不超过 10 厘米，CPU 与 GPU 用同一份计算。自己绘制的宿主用 `render.lampshades` 取表，读表 `render.lampshade`；`live.shades(结果, 表)` 载入后，给 `frame()` 的灯写上 `shade`（它在列表中的序号）即可，最多 24 盏同时有影子。门等物体动过后再问一次并照样载入：只有附近的灯会重算，结果里的 `changed` 标明哪些灯的表变了，只有这些会传给显卡。灯在空气里的光晕也查这张表，照不到的地方没有光晕，不再穿过墙和车；没有表的灯，最近 4 盏用自己的阴影图判断，其余照旧不挡。

限制：离地 0.5 米以上且不与下方物体相连的部分（如雨棚、桥面、树冠下缘）不投灯影；人、动物、飞行器和特效不进表；宽度不到 2.5 米、紧贴着灯的物体视为灯架，不挡自己的灯。会动的灯仍用原来的办法：`render.image` 粗略查看俯视图，实时渲染器只给其中最近的 4 盏影子。

**雪面。** 物体带 `snow: 0..1` 时，颜色发白的部分按雪绘制，`terrain` 的积雪地面即如此。阴影、足印边缘的透光和坑底的蓝色由高度图算出：近处 6 米见方、每格 8 毫米，远处 96 米见方、每格 12.5 厘米，再远按普通表面照明。近看是一堆冰晶，视线移动时有闪点。`live.style = { grain, sparkle, soak }` 分别控制颗粒、闪点和透光。改动这类物体后要经过 `live.next`、`live.stand` 或重新添加，高度图才会更新。

**水面。** `live.waves(window, ripples, gleam)` 带上 `hydro.gleam` 后，水底出现波浪聚集的光斑，水面出现泡沫；`live.sheetsInAir(film)` 绘制 `hydro.film`。


**网页近岸水。** WebGL 2 近岸上下文的默认入口 `gpu.createWater(weights, foam, scene, view)` 独立完成输运、浅水抬升、泡沫、反射、折射及光束聚焦。需要数值权重及泡沫贴图，不需要参照着色器；状态与 C++ 世界分开。默认按 scene.weather 的 wind_speed（米/秒）与 wind_dir（弧度）计算约 1–12 米和 4–42 厘米两层风浪，影响可见水面位移、法线、粗糙度和泡沫，不回写水深或浮力。

**水体求解器。** 默认求解器按浅水定律加短波色散推进，不依赖任何权重。陡波在深水里保持自身波速：水深 12、28、80 米的陡涟漪与线性理论相差约 10%–25%，能量不增长，沿格轴与斜向一致；水深按 240 米以内计算色散，更深处按 240 米处理。水从台阶、陡槽落下时按带来的功率起白沫，深水里过陡的浪峰沿前坡溢破。限制：破碎判据在水深 8 米以内保持原样，8–11 米之间过渡，近岸陡短波仍会偏快。

`hydro.solver kind="coastal"` 选用学习型通量：带 `layers` 时用自定义模型，不带时用本机构建打包的权重（`build/water-model.json`），没有权重则报错。它不计底床糙率和深水色散，溃坝、明渠和深水波的误差明显更大，适合做对照，不作默认；WebAssembly 构建从不打包权重。绘制、射线和浮力始终共用内核水面。

**网页 hydro 水面。** `engines/render/live/hydro-water.mjs` 的 `createHydroWater` 只读 hydro 的通道，不用权重和外部贴图。格子之间的岸线由细底床切出；折射、焦散、反射、湿沙、白沫漂移和大风白浪都在着色器里计算。

**hydro 画法展示。** 直接打开 `demo/hydro-styles.html`，不需要服务。七处水域、十八种画法（写实、电影、水彩、油画、水墨、动画、卡通、美漫、美国复古海报、浮世绘等）共用同一个实时求解。水面的 `sheet` 与 `lay` 把画面拆成深度、泡沫、离岸远近、水流、波峰和高光等图层，画法直接读这些数据，不是给成图加滤镜。源码在 `demo/hydro-styles/`，改后运行 `node demo/hydro-styles/pack.mjs`。需要 WebGL 2、浮点渲染目标和 `DecompressionStream`。

有本机权重的构建里，原生 `render.image` 的水上视角使用学习型水下光传输、天空和礁石反射、折射后的底床采样及两级焦散。CPU、Metal 和 Vulkan 共用光学规律；Vulkan 路径已在 Apple M2 Pro 上经 MoltenVK 实跑。原生反射／折射使用高度场，不是完整场景光线追踪，不还原悬挑、场景外物体或 WebGL 材质中最细的波纹和泡沫纹理；水下视角保留既有 Tessera 路径。模型数据及嵌入权重的原生构建仅限本机。

**画面风格。** `live.style = LOOKS.cel`（`live/styles.mjs`）同时改变水面、天空、地面、水花和成片，可选 `plain`、`clear`、`cel`、`woodblock`、`pixel`、`seaglow`、`synthwave`、`lava`、`ice`、`swamp`。`PLAIN` 里的每个数都能单独设置，例如 `{ ...LOOKS.lava, net: 1 }`；未知名称和无效数值会被拒绝。风格只改变画面；人物和建筑保持原材质，除非设置 `flatLight`。检查：`node tests/looks.mjs`。

限制：雪面高度图每处只记一个高度，屋顶和屋下都标为 `snow` 时，屋下按屋顶计算；雪不把光反射到其他物体上；风格水面对所有水体一律生效。

**像素人物。** `live.cast({ pixels, relief, w, h, cell, dot, foot, deep })` 载入一张人物图集，`relief` 可由 `live/sheets.mjs` 的 `reliefOf()` 从轮廓和线条推出，也可用自己画的法线（alpha 为凸起高度）。`live.figures` 列出在场的人：`{ cast, cell, at, flip, color, glow, casts, hidden, girth, owner }`。人物直立面向镜头，俯视时自动拉长以保持原图比例，像素方正锐利，并与场景走同一套灯光、遮蔽和空气。离注视点最近的 32 人对主光和每盏灯投下自己当前动作的轮廓，影子落在地面、墙和别人身上，从画面上的脚下开始；自己的影子不落在自己身上。人物拿着的灯可用相同的 `owner` 与灯 `id` 避免被自己挡住。

**分层移轴景深。** `live.look.lens = [0, 强度, 最大像素]` 按距离虚化；`live.look.tilt = [清晰带中心, 清晰半高, 全虚半高, 强度]` 在画面上下加虚化，数值为画面高度的比例，中心从底边算起。前景与背景分开虚化：前景的虚边会盖住清晰的物体，背景不会渗到清晰物体的边上。`frame()` 的 `focus` 可以是距离，也可以是一个位置，焦点会平滑移到那里。

限制：人物的影子是一张朝向灯的剪影，没有真实厚度；光从侧面来时，影子仍是正面的轮廓。人物不在反射环境图和光束里投影；水面与粘液等透明物只接受灯下的人影，不接受主光下的；蛛丝和细线两者都不接受。俯视超过约 51° 时不再继续拉长，人物会变矮。检查：`node tests/figures.mjs`，需要 Playwright 和 Chrome。

**跟上帧率。** 每帧绘制前调用 `live.keepUp(毫秒)`，传入与上一帧的间隔，渲染器会在七档之间升降，目标是每秒 60 帧：

| 档 | 分辨率 | 灯 | 景深取样 |
| --- | --- | --- | --- |
| 0 | 100% | 24 | 48 |
| 1 | 100% | 20 | 32 |
| 2 | 90% | 20 | 32 |
| 3 | 80% | 16 | 24 |
| 4 | 70% | 12 | 20 |
| 5 | 60% | 10 | 16 |
| 6 | 50% | 8 | 12 |

灯按远近排序，从最远的开始逐盏暗下去，不会一起熄灭。偶尔卡顿不降档；升档后又变慢就退回，并隔更久才再试。降到底仍不见快时，说明慢的不是绘制，或屏幕本身只有每秒 30 帧，画质会恢复并保持一分钟。要改目标、档位或最高档，把自己的 `new Pace({ want, stair, at, top })`（`live/pace.mjs`）放到 `live.pace`；不调用 `keepUp` 就固定在最高档。帧间隔分不清是显卡还是处理器慢，处理器慢时会先降几秒再恢复。检查：`node tests/pace.mjs`。

**Vulkan。** 默认关闭。需要 Vulkan 头文件、加载器、glslc 和 Python 3。只在一台设备上测试过：Apple M2 Pro，经 MoltenVK。

```sh
cmake -S . -B build/vulkan -DTESSERA_VULKAN=ON
cmake --build build/vulkan -j
python3 tests/run.py --bin build/vulkan --gpu-check vulkan
```

[A1 村庄联动验收](demo/village.md)：原生测量、离线 WebAssembly 预览构建、雨夜实测与桥下量点核对。[A2 虫潮复测](demo/swarm-a2-retest.md)：到达率沿用此前 300/300；通路恢复、掩体冲量比与本机网页前台帧率通过，300 只以上的网页引擎步进仍超预算。

[A3 海战复测](demo/sea-battle.md#a3-剩余指标复测)：现有夹具的回转、俯仰、甲板上浪、七船网页步进和前坡均达标。原 72 秒交互场景未做整场复跑。

## 目录

```
include/tessera/   C ABI（tessera.h）、内核头文件（kernel/，kernel.hpp 汇总）、身体模块（body/）、植被模块（plant/）
src/kernel/        JSON、上下文、宿主、蒙皮、设备层；io/ 为文件格式
src/body/          生物大类：两足、四足、六足、有翼、有鳍、蠕虫、水母的标准骨骼、形体与动作
src/plant/         植被大类：阔叶、针叶、棕榈、灌木、草本、肉质的标准生长算法，以及远处的面片
src/rock/          石头大类：漂砾、石块、石板、碎石、卵石的切割与风化，以及岩面
src/craft/         飞行器与弹体大类：战机、飞翼、导弹，按截面蒙皮，部件相交处裁去埋住的面
engines/<id>/      每个引擎一个目录，大引擎按职责分文件
tools/             命令行与文档生成
bindings/          Python、C#、Godot、Unreal、Unity、WASM
examples/          配方、three.js 页面、外部引擎示例
tests/             测试套件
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

**动作部分参考的思路。** 人物姿态求解（`src/body/motion/`）已实现，逐帧求解。这些论文所讲的整段动作求解与平衡控制尚未实现。

| 作者与年份 | 标题 | 发表于 | 用途 |
| --- | --- | --- | --- |
| Witkin, Kass 1988 | [Spacetime constraints](https://doi.org/10.1145/378456.378507) | Computer Graphics 22(4) | 以约束加省力目标求解动作 |
| Mordatch, Todorov, Popović 2012 | [Discovery of complex behaviors through contact-invariant optimization](https://doi.org/10.1145/2185520.2185539) | ACM Trans. Graphics 31(4) | 不依赖动作数据的多接触动作 |
| Yin, Loken, van de Panne 2007 | [SIMBICON: Simple Biped Locomotion Control](https://doi.org/10.1145/1276377.1276509) | ACM Trans. Graphics 26(3) | 以简单规则保持平衡 |
