# 雾潮深层

打开 [mistborne-depths.html](../mistborne-depths.html) 开始。页面包含两个场景、引擎和资源；不依赖网络，需支持 WebGL 2 的桌面浏览器。

上下层均按住鼠标左键拖动转镜头，松开或移出画面即停止，不锁定光标。上层靠近接收台时可单击交互。

- **上层栈道**：WASD 移动、空格跳跃、F 朝向目标、E 调频。收集三组回声并点亮中继灯塔。保留 P 暂停、M 静音、R 重开、T 限时以及原有触控。
- **下层竖井**：灯塔点亮动画结束后，按 G 或点「进入下层」。沿检修通道穿过庭院，跟随方位提示到绿色观测台，按 E 回传。保留肩灯、巨茧喷酸、方向键＋空格闪避与 Esc 导览。

两段分别使用原渲染器，切换时卸载上层后再启动下层；切换单向，不在后台运行另一场景。刷新从上层重新开始。

```sh
node demo/colossus/pack.mjs demo/mistborne-depths.html
node demo/colossus/check-campaign.mjs
node demo/colossus/check-explorer.mjs
node demo/colossus/measure.mjs
```

打包使用 `build/wasm` 中现有的 Tessera WASM。前两项验证打包内容与任务状态；最后一项不打开浏览器，通过 Tessera 走下层的原导览路线。


## 共用人物

上下层使用同一份少女基模。两层按 1 选择手枪、按 0 切回空手（支持数字小键盘），Q 仍可切换。拔插途中也可反向，不含射击。其他装备仍隐藏，肩灯照明逻辑不变。原装配保存在 `backups/tailoring-before-draft.tar.gz`。

上衣、裤子、手套、靴子按独立截面和裁剪线制版。40 片主料用 Cloth 固定边界离线松弛，按面料厚度生成内侧和封边。褶皱在制版时塑形；不是平面纸样缝合仿真，也不逐帧模拟碰撞。手套指部沿用手指表面加厚。上层使用原 13 节点骨架，下层用蒙皮标志点更新各段坐标系。

修改裁片或面料后先在仓库根目录运行 `node demo/colossus/fit-cloth.mjs`，再按上方命令打包。需要 C++20 编译器。打包后可在 Blender 后台运行 `studio/fit.py`，从单页读取待机网格，重建[检查工程](studio/Explorer.blend)、[服装四视图](studio/tailoring.png)、[正背叠图](studio/onion.png)和[发际线近景](studio/hairline.png)。检查工程不含动作骨架。

## 腿挂武器

`carry.mjs` 定义空腔枪套和武器。枪套跟随大腿，枪沿套口滑出后转到手部坐标系。[收枪](studio/carry.png)和[拔枪](studio/drawn.png)是待机姿势的两个端点。需要对比拔枪姿势时，用 `node demo/colossus/studio/draw.mjs /tmp/colossus-carry-pose.json` 导出变动顶点，执行 Blender 检查脚本时在命令末尾追加 `-- /tmp/colossus-carry-pose.json`。

## 头部检查

默认发型为栗棕渐变短发和红发箍。下层 H 切换发型。头发和发箍由 `fit-hair.cpp` 用引擎的发束算法（`tessera/body/locks.hpp`）按设定图尺寸铺在头上，改后运行 `node demo/colossus/fit-hair.mjs`，再重新打包。需要 C++20 编译器。

[Head.blend](studio/Head.blend) 为无发头部的可编辑源文件，含八台叠图相机。其中 Hair 和 Band 两个集合是旧发型，不再导出。修改后在仓库根目录导出，再重新打包：

```sh
blender --background --factory-startup --disable-autoexec demo/colossus/studio/Head.blend --python-exit-code 1 --python demo/colossus/studio/sculpt.py -- --export-head
node demo/colossus/pack.mjs demo/mistborne-depths.html
```

不加 `--export-head` 会从初始轮廓重新制版并覆盖源工程。导出使用对象的 part 属性和 Paint 顶点色，每组最多 65535 个顶点。[模型四视图](studio/head-views.png)与[叠图](studio/head-overlay.png)上排带发、下排无发。Blender 中切换 Form 或 Styled 对照相机；检查无发轮廓时隐藏 07 Hair 集合。两层共用眼睑、视线和口型形态键。默认闭口，按 V 触发 2.4 秒的无线电字幕对白，按音节开合，无语音音轨。自动眨眼和视线运动独立于对白，不使用旧版随视角变化的脸部修正。颈部从头部平滑过渡到胸部骨骼。

### 眼口及刘海

[面网开口](studio/openings.png)和[眼球及口腔](studio/interior.png)为装配检查视图。眼睑与嘴唇从面网边界连续延伸并内翻，面网共用 Blink 和 Speak 两个独立形态键。眼球、口腔内壁、上下牙和舌头分件。头发分刘海、鬓发、头顶、后脑、后颈五区，按底层、中层、外层、碎发四层交错，每束为闭合薄片。光带、束间阴影和束边线画在顶点色里，不随灯光移动。发箍按头发表面采样，不在运行时求解接触。头发随头部刚性转动，不摆动。设定图中的细麻花辫和露出的耳朵没有做。旧发型见 `backups/head-before-locks.tar.gz`。旧版见 `backups/head-before-sockets.tar.gz`。
