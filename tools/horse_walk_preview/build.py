#!/usr/bin/env python3
"""Build the local comparison as a single, offline HTML file."""

import argparse
import base64
import html
import os
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
STRIDES = {"walk": "1.552", "trot": "2.432"}


def main():
	p = argparse.ArgumentParser(description=__doc__)
	p.add_argument("glb", type=Path)
	p.add_argument("output", type=Path)
	p.add_argument("--gait", choices=STRIDES, default="walk")
	p.add_argument("--diagonal", action="store_true", help="compare native, source-timed and diagonal Trot")
	p.add_argument("--transition", action="store_true", help="compare direct and contact-fitted Walk to Trot")
	p.add_argument("--acceleration", action="store_true", help="compare the complete Walk to Trot to Run sequence")
	p.add_argument("--pelvis-phase", action="store_true", help="compare native, diagonal baseline and pelvis retiming")
	p.add_argument("--three", type=Path, required=True, help="existing three package directory")
	p.add_argument("--esbuild", type=Path, required=True, help="existing esbuild executable")
	args = p.parse_args()
	if args.acceleration and (args.transition or args.diagonal or args.pelvis_phase):
		p.error("--acceleration selects its own finite comparison")
	finite = args.transition or args.acceleration
	if args.pelvis_phase and not args.diagonal:
		p.error("--pelvis-phase requires --diagonal")
	if args.diagonal and args.gait != "trot":
		p.error("--diagonal requires --gait trot")
	env = dict(os.environ, NODE_PATH=str(args.three.resolve().parent))
	bundle = subprocess.check_output([
		str(args.esbuild.resolve()), str(HERE / "preview.mjs"), "--bundle",
		"--format=iife", "--minify", "--legal-comments=inline",
	], env=env, text=True)
	license_text = (args.three / "LICENSE").read_text()
	asset = base64.b64encode(args.glb.read_bytes()).decode("ascii")
	page = (HERE / "index.html").read_text()
	mode = args.gait
	title = f"马匹 {mode.title()}｜三组循环对照"
	note  = ""
	if mode == "trot":
		note = "<p>Trot 是源文件名：落蹄版保留源片段较多的同侧支撑，不等同于原步态的对角小跑。</p>"
	second, third = f"horse_{mode}_retarget_sample", f"horse_{mode}_retarget_planted"
	second_label, third_label = "未修正", "落蹄修正"
	if args.diagonal:
		title = "马匹 Trot｜对角支撑对照"
		second, third = "horse_trot_retarget_planted", "horse_trot_retarget_diagonal"
		second_label, third_label = "源时序落蹄", "对角小跑"
		note = "<p>第二列保留源片段的支撑时序。第三列把左前＋右后、右前＋左后组成两拍；每列下方按这两对排列落蹄轨道。</p>"
	if args.pelvis_phase:
		title = "马匹 Trot｜第二拍骨盆相位"
		second, third = "horse_trot_retarget_diagonal", "horse_trot_retarget_pelvis_phase"
		second_label, third_label = "对角 Trot 基准", "第二拍骨盆相位"
		note = "<p>「第二拍」定位到右后蹄先触地的 54.2%。侧视速度是骨盆的垂直运动，不是受力。</p>"
	if finite:
		title = "马匹｜Walk → Trot 换步对照"
		second, third = "horse_walk_to_trot_blend", "horse_walk_to_trot_contact"
		second_label, third_label = "直接混合", "落蹄约束"
		note = "<p>完整动作先走、再加速换步、最后进入小跑；按实时时长播放，到终点停下。</p>"
		page = page.replace("02 · __SECOND_LABEL__", "01 · __SECOND_LABEL__").replace("03 · __THIRD_LABEL__", "02 · __THIRD_LABEL__")
		page = page.replace("各动作按自身时长归一化，三组同时回到接缝。", "两组按同一时间轴向前行进。")
		page = page.replace("地面刻度按 __STRIDE__ m／圈向后滑动；马身留在视野内。", "镜头随马前行，地面刻度固定在世界中。")
		page = page.replace("循环接缝与相位游标", "动作起止与时间游标").replace("定位接缝", "回到开头")
		page = page.replace("三组共用播放控制", "两组共用播放控制").replace("三列并排", "两列并排")
	buttons = '<button id="secondBeat" type="button" disabled>定位第二拍</button>' if args.pelvis_phase else ""
	if args.acceleration:
		title = "马匹｜Walk → Trot → Run 完整加速"
		second, third = "horse_walk_trot_run_blend", "horse_walk_trot_run_contact"
		second_label, third_label = "后段直接混合", "后段落蹄约束"
		note = "<p>两列的 Walk → Trot 前缀完全相同。区别从 2.246 秒开始；到终点停止。</p>"
		buttons = (
			'<button data-seek-time="0.8306" type="button" disabled>定位 Walk → Trot</button>'
			'<button data-seek-time="2.2459" type="button" disabled>定位 Trot → Run</button>'
		)
	fields = {
		"TITLE"       : title,
		"CLIP"        : "trot" if finite else mode,
		"STRIDE"      : STRIDES["trot"] if finite else STRIDES[mode],
		"TRANSITION"  : "yes" if finite else "no",
		"NATIVE_HIDDEN": "hidden" if finite else "",
		"PAIRED"      : "yes" if args.diagonal else "no",
		"PELVIS_PHASE": "yes" if args.pelvis_phase else "no",
		"SECOND_BEAT" : buttons,
		"SECOND_CLIP" : second,
		"THIRD_CLIP"  : third,
		"SECOND_LABEL": second_label,
		"THIRD_LABEL" : third_label,
		"GAIT_NOTE"   : note,
	}
	for key, value in fields.items():
		page = page.replace(f"__{key}__", value)
	page = page.replace("__PREVIEW__", bundle.replace("</script", "<\\/script")).replace("__ASSET__", asset)
	page += "\n<!--\n" + html.escape(license_text) + "\n-->\n"
	args.output.write_text(page)


if __name__ == "__main__":
	main()
