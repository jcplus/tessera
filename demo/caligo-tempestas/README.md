# 雪谷伏击（Caligo Tempestas）

在线观看：<https://jcplus.github.io/tessera/caligo-tempestas>

暴风雪中的冰峡谷：三台四足机甲在山脊伏低，等一支九辆车的装甲车队经过。成品只有一个文件 `caligo-tempestas.html`，用浏览器直接打开。

运行时不加载引擎，画面用 three.js 绘制。下列内容由 Tessera 预先算好，烘焙进页面：

| 内容 | 引擎 | 说明 |
|---|---|---|
| 谷地高度场 | `world` | `terrain.generate` 加 `terrain.route`，配方见 `tools/basin.json` |
| 爆炸、舱口喷焰、残骸大火 | `fire` | 每种是一串三维的烟、热、火焰网格。引擎只能慢慢起火，爆炸的起点是写入存档的一团热燃料，此后的燃烧、膨胀、上升和翻卷由引擎求解 |
| 士兵的身体与冬装 | `people` | 引擎的人体和蒙皮权重；大衣、腰带、裤子按身体外形加厚成形，靴子取自引擎 |
| 跑步与倒地 | `people` | 引擎动作片段换算到士兵骨架；双手仍由 demo 对到步枪上 |

后期画面（环境遮蔽、泛光、自动曝光、胶片曲线）按引擎实时渲染器的做法写成，在 `src/26_film.js`。车辆、装备、风雪、车辙、姿势衔接、枪战、声音、碎片拖烟、冲击波、焦痕与剪辑是 demo 自己的 JavaScript。

已知限制：烟团之间、烟与车体之间互不推挤；爆炸和大火只有烘焙好的三种过程，靠大小、朝向和细节噪声区分；尸体之间、尸体与车体互不推挤，炮塔落地不与车体碰撞；脚印和车辙只改画面，炮弹坑才是真实地形；全片最多 26 个炮弹坑，车辆不会开进坑里；被炸断的肢体之间互不推挤；旋翼和脚步声仍是合成的；页面约 18 MB，加载要几秒，大半用于解码声音和展开火焰数据。

## 播放

打开后先加载，画面列出九个步骤的进度和总百分比。加载完自动放映，没有任何操作；放完停在战场上空的航拍，刷新可重看。浏览器若禁止自动出声，点一下页面或按任意键即有声音。

- **行军**（66 秒，17 个镜头）：同一支车队在不同时刻的片段打乱剪接。镜头分五种拿法：手持、长焦三脚架、车载、无人机、无人机热成像。镜头表在 `src/13_reel.js`。
- **伏击**（1 分 44 秒，24 个镜头）：雷区引爆后双方步兵与车辆交火，指挥车、弹药车、主战坦克和两辆步战车依次被毁。由画面实时演算，每次的细节略有不同。镜头表在 `src/27_ambush.js`。

交火的做法：

- **弹药**（`src/29_gunfire.js`）：步枪、机枪、重机枪、30 毫米炮、主炮和火箭弹各有初速、阻力、曳光比例与口焰。每发都飞行、下坠并与地面、车体和人求交，擦过硬物的会跳弹。弹速约为真实的三分之二，好让眼睛跟得上。
- **步兵**（`src/30_skirmish.js`、`src/33_manners.js`）：山脊上十名白罩衣伏兵对车队的二十多名士兵。姿势之间按身体惯性过渡，站、蹲、卧逐级转换；转身先转头和上身，再踏步，脚落地后不滑。趴着转身靠肘和膝交替挪动：上身先弯过去，髋和腿再跟上，撑地的肘、脚不滑。
- **下车**（`src/41_dismount.js`）：坐在车沿的人先前倾、手撑甲板，滑出后双腿伸直下落，落地屈膝、手撑雪再起身；舱口和驾驶座上的人先爬到车沿。枪口对准目标才开火，子弹沿枪管方向飞出，没有凭空的弹道。
- **战术**（`src/40_tactics.js`）：双方找掩体，交替露头射击、低头和换位；结对掩护，机枪轮流压制，山脊上同时转移的不超过三人。
- **车辆与机甲**（`src/39_crews.js`）：行军时炮塔各守一段方向来回警戒，受袭后限速转向。开炮时炮身后退、车体摇晃。机甲的炮与头同向，俯仰靠腿和腰，开炮后蹲到山脊后面。被毁的车不再开火，炮管下垂。
- **伤亡**（`src/34_limp.js`、`src/38_gore.js`）：中弹先有反应再倒地，倒地是带关节限位的物理演算；伤口喷血、染衣、积成血泊。炸点附近的人被掀飞，近的断肢，最近的从腰部断开，断肢、碎块和血雾随雪雾一起抛起，各自落地。
- **近失弹**（`src/42_shellfall.js`、`src/10_valley.js`）：最多 24 发打偏的炮弹落在车队和山脊之间，先有来弹啸声。黑土成扇形喷起，雪雾贴地向外滚开，土块最后落下；落点留下带翻边的真实弹坑，人会踩进去。落点避开车体、岩石和已有的坑。时刻表在 `src/27_ambush.js` 的 `shells`。
- **走位**：士兵不会走进或趴进岩石、车体，趴着的人按身长避让；只有奉命后撤时才倒着爬，四秒到不了的地方就放弃。
- **火箭筒**：平时背在背上。发射前先挂好步枪，再取筒、上肩、瞄准，打完扔掉。
- **雪**（`src/36_traces.js`）：靴子、机甲脚掌、匍匐和倒下的身体都压出坑，步与步之间拖出沟，全片保留。
- **声音**（`src/31_soundbank.js`、`src/32_soundstage.js`）：枪炮、爆炸、来弹、弹着、发动机、履带、风、火和远处炮声剪自实录，内嵌在页面里；旋翼、脚步和山谷回声在加载时合成。发动机从怠速过渡到行驶，音高随车速变化。配乐不经过音效的压缩，响度高于音效。枪声密集时，远处的先让位并缩短尾音。命中声只由真正打中的子弹触发，打在人、车、石、雪上各不相同。声音按距离延迟到达、变闷，并带山谷回声；近处爆炸会短暂压住听觉。

热成像在全片出现两次，共约 6 秒。画面为 2.39:1；帧率不足时自动降低分辨率。全片用到的材质、火焰和断肢网格都在加载时备好，放映中不再临时编译。

检查用的网址参数：`?from=秒` 从行军的某一秒开始播，`?frame=帧`（每秒 60 帧）定格。

## 镜头与落雪

无人机沿一条连续的样条飞行，倾斜由航线的弯度算出；跟拍的镜头有自己的惯性，被拍的人中弹或被炸飞时，镜头不跟着飞。落雪是小雪粒，拖影是快门打开期间雪粒相对镜头走过的路程，越长越淡。

## 音效

`sounds/` 是剪好的成品，出处见仓库根目录的 `SOURCE.md`。更换录音后重新剪辑（需要 ffmpeg），再构建：

```bash
node tools/cut-sounds.mjs <录音目录>
```

没有 `sounds/` 时，全部改用加载时合成的声音。

## 配乐

三段原创管弦乐：行军、战斗、余烬，重音对准起爆、弹药车和坦克被毁的时刻。乐谱由 `tools/score.mjs` 写成 `music/caligo.mid`，由 GarageBand 自带的弦乐、铜管、合唱和打击乐演奏。战斗段跟着画面走：慢镜头或机器变慢时，大爆炸前的一小节循环等候，真正击中时才落重音。

1. 写出乐谱：

```bash
node tools/score.mjs
```

2. 用 GarageBand 打开 `music/caligo.mid`，乐器会自动配好；选“共享 → 将歌曲导出到磁盘”，存为 `music/caligo.m4a`（wav、aif、mp3 也可）。导出前关掉节拍器。
3. 切成三段（需要 ffmpeg），再构建：

```bash
node tools/cut-music.mjs
```

没有 `music/` 里的三段音频时，影片改用加载时合成的简单配乐。

## 讲解影片

`tools/film/` 把本页录成 1920×1080、60 帧的影片：先是约两分半的制作拆解，再接完整战场。录制用逐帧时钟，机器快慢不影响结果。需要 Node、Playwright、Chrome 与 ffmpeg；旁白由 macOS 的 `say` 合成。以下命令在本目录运行，`W` 是任意临时目录：

```bash
W=$(mktemp -d); mkdir $W/voice $W/clips
F=tools/film
node $F/voice.mjs $W/voice && cp $W/voice/plan.json $W/clips/ && node $F/mix.mjs $W/voice $W/intro.wav
node $F/capture.mjs "caligo-tempestas.html?sound=300" $F/battle.js $W/battle.mp4
for v in clay lit air final; do node $F/capture.mjs caligo-tempestas.html $F/layers.js $W/layer-$v.mp4 variant=$v to=9.5; done
node $F/clips.mjs $W/battle.mp4 $W $W/clips
node $F/capture.mjs $F/studio.html $F/studio.js $W/intro.mp4 clips=$W/clips
node $F/join.mjs $W 影片.mp4
```

旁白文字在 `script.json`。一次只录一项：同时录两项会使浏览器崩溃。

## 目录

| 位置 | 内容 |
|---|---|
| `template.html` | 页面、加载过场、场景与放映 |
| `src/` | 模型、地形、风雪、车队、燃烧等模块，按文件名顺序拼接 |
| `modeling/` | 网格构造与检查工具 |
| `data/` | 引擎算好的火焰、士兵与动作数据 |
| `vendor/three.js` | three.js r187 |
| `music/` | 乐谱与配乐 |
| `sounds/` | 剪好的音效与索引 |
| `tools/` | 地形与数据烘焙、乐谱、行为检查、讲解影片 |
| `inspect.html` | 单件模型的四视图；先构建，再经本地静态服务器打开 |

## 构建与检查

在本目录执行，只需要 Node。

```bash
node build.mjs
```

重新烘焙地形（需要仓库根目录的 `build/tessera`），之后再构建：

```bash
node tools/bake-basin.mjs
```

重新烘焙火焰（每种 15 至 50 秒，可只写一种的名字：`burst`、`jet`、`wreck`）、士兵和动作，需要 `build/libtessera`、numpy，士兵另需 scipy；之后再构建：

```bash
python3 tools/bake-fire.py
```

```bash
python3 tools/bake-soldier.py
```

```bash
python3 tools/bake-motion.py
```

`tools/bake-engines.mjs` 重做波场与碎片数据，另需与本仓库同级的 `water-fusion` 和 `frakt`；平时不必运行。

检查模型的拓扑、面数、骨骼和姿势（先构建）：

```bash
node modeling/check.mjs check.mjs
```

检查车队跟停、接地、索敌、护卫步态、燃烧、枪战（弹道、持枪姿势、音效）、趴姿转身与下车、走位、履带车轮、近失弹与弹坑：

```bash
for c in column contact engagement escort combustion gunfire manners paths running-gear shells; do node tools/check-$c.mjs || break; done
```
