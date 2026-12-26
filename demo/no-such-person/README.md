# 《没这个人》第一夜

在线试玩：<https://jcplus.github.io/tessera/no-such-person>

成品只有一个文件：`no-such-person.html`，用浏览器直接打开。

| 目录 | 内容 |
|---|---|
| `design.md` | 故事与七夜设计 |
| `town-map.md`、`interiors.md`、`models.md`、`doors.md`、`people-ui.md`、`signs-ui.md`、`music.md` | 各类素材的提示词与说明 |
| `ref/` | 设计图原件 |
| `music/` | 配乐原件 |
| `src/` | 游戏源码与构建脚本 |
| `art/` | 构建用的贴图、模型数据、配乐，以及从 `ref/` 生成它们的脚本；`art/base/` 是脚本的底稿 |
| `font/` | 手写字体原件（CEF Fonts CJK，许可见 `font/OFL.txt`），构建时只截取用到的字 |
| `tests/` | 检查脚本 |
| `tools/` | 配乐导入、视频录制 |

## 构建

在本目录执行。首次先装依赖：

```bash
python3 -m venv .venv && .venv/bin/pip install fonttools brotli pypinyin
```

```bash
.venv/bin/python src/build.py
```

`art/` 里的生成脚本另需 `numpy pillow scipy scikit-image fast-simplification`（Python 3.9 用 `fast-simplification==0.1.12`），同样在本目录执行。

## 检查

检查脚本需要 Node、全局安装的 Playwright 和 Chrome，并在仓库根目录开着 8765 端口的静态服务器。截图和录音写到系统临时目录，可用环境变量 `OUT` 改位置。

```bash
sh tests/run.sh 100 /tmp/night.txt node tests/night.cjs
```
