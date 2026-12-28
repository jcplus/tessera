"""Inspect the exact shipped idle meshes with orthographic fitting guides."""
import base64
import gzip
import json
import math
from pathlib import Path
import bpy
import numpy as np
from mathutils import Vector

folder = Path(__file__).resolve().parent
page = (folder.parents[1] / 'mistborne-depths.html').read_text()
def part(name):
	return base64.b64decode(page.split('id="m-'+name+'">',1)[1].split('<',1)[0])

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = 'BLENDER_WORKBENCH'
scene.display.shading.color_type = 'VERTEX'
scene.display.shading.light = 'STUDIO'
scene.display.shading.show_cavity = True
scene.display.shading.cavity_type = 'WORLD'
scene.display.shading.show_specular_highlight = False
scene.world = bpy.data.worlds.new("Slate")
scene.world.color = (.17,.18,.20)
scene.view_settings.view_transform = 'Standard'
scene.view_settings.exposure = .85
scene.render.resolution_percentage = 100
scene.render.resolution_x = 1600
scene.render.resolution_y = 920
data = gzip.decompress(part("avatar"))
offset = 0
body = bpy.data.collections.new("Explorer")
scene.collection.children.link(body)
layers = {}
for title in ["01 Base and hair","02 Jacket","03 Trousers","04 Gloves","05 Boots","06 Carry","07 Hair"]:
	layer = bpy.data.collections.new(title)
	layers[title[:2]] = layer
	body.children.link(layer)
for item in json.loads(part("layout")):
	fields = {}
	for name,n in item["fields"].items():
		fields[name] = np.frombuffer(data,'<u4' if name=='indices' else '<f4',n,offset).reshape(-1,3)
		offset += n*4
	verts, faces = fields['positions'],fields['indices']
	used, ids = np.unique(faces.ravel(),return_inverse=True)
	mesh = bpy.data.meshes.new(item["name"])
	mesh.from_pydata((verts[used][:,[0,2,1]]*[1,-1,1]).tolist(),[],ids.reshape(-1,3).tolist())
	mesh.update()
	attr = mesh.color_attributes.new(name="Finish",type='FLOAT_COLOR',domain='POINT')
	attr.data.foreach_set('color',np.column_stack((fields['colors'][used],np.ones(len(used)))).astype('f').ravel())
	mesh.color_attributes.active_color = attr
	obj = bpy.data.objects.new(item["name"],mesh)
	name = item["name"]
	layer = "06" if name in {"holster","emitter"} else "01"
	if name.startswith(("roots","fringe","headband")):
		layer = "07"
	if item.get("fabric"):
		obj["fabric"] = item["fabric"]
		layer = {"trousers":"03","seat":"03","fingers":"04","glove":"04","boot":"05","sole":"05"}.get(name.split(".")[0],"02")
	layers[layer].objects.link(obj)
	obj['driver'] = item.get('bone','skin')
	mesh.polygons.foreach_set('use_smooth',np.ones(len(mesh.polygons),dtype=bool))
assert offset == len(data)
assert all(len(layer.objects) for layer in layers.values())
def camera(name,angle,scale,x=0,z=.67):
	cam = bpy.data.cameras.new(name)
	cam.type = 'ORTHO'
	cam.ortho_scale = scale
	ob = bpy.data.objects.new(name,cam)
	scene.collection.objects.link(ob)
	ob.location = (x+4*math.sin(angle),-4*math.cos(angle),z)
	ob.rotation_euler = (math.pi/2,0,angle)
	return ob

# Pixel registration: crown-to-sole, then midline. Other images are pose guides.
photos = {}
for path in folder.glob('*.png'):
	if len(path.stem) != 8 or not all(c in "0123456789abcdef" for c in path.stem):
		continue
	im = bpy.data.images.load(str(path))
	im.pack()
	im.use_fake_user = True
	photos[path.stem] = im
assert len(photos)==6
def guide(name,key,angle,cx,cy,span):
	image = photos[key]
	w,h = image.size
	cam = camera(name,angle,1.55)
	cam.data.show_background_images = True
	bg = cam.data.background_images.new()
	bg.image = image
	bg.display_depth = 'FRONT'
	bg.alpha = .38
	bg.frame_method = 'FIT'
	bg.scale = 1.33*max(w,h)/(span*1.55)
	bg.offset = ((.5*w-cx)*1.33/span/1.55,(cy-.5*h)*1.33/span/1.55)
	return cam

front = guide('01 Front','b06b4f98',0,256,290,476)
guide('02 Back','b06b4f98',math.pi,549,290,470)
guide('03 Three-quarter','22f37322',.72,298,404,680)
guide('04 Chest','e64684dc',0,325,739,1370)
guide('05 Extended arm','d310aa05',-.23,298,430,665)
guide('06 Blade','9cf4acbf',2.34,246,682,1160)
guide('07 Sheet','b9e4d364',0,390,532,493)
camera('08 Side',math.pi/2,1.55)
sheet = bpy.data.images.load(str(folder/'head-sheet.png'))
sheet.pack()
# Solve the rigid registration from the paired bind and game vertices.
from mathutils import Matrix
payload = json.loads((folder.parent/'head-data.mjs').read_text().split(' = ',1)[1].rstrip(';\n'))
bind = np.frombuffer(base64.b64decode(payload['face.form'][0]),'<i4').reshape(-1,3)/100000
bind = bind[:,[0,2,1]]*[1,-1,1]
posed = np.array([v.co[:] for v in bpy.data.objects["face.form"].data.vertices])
u,_,vt = np.linalg.svd((bind-bind.mean(0)).T @ (posed-posed.mean(0)))
rotation = vt.T @ u.T
assert np.linalg.det(rotation)>.999
right,forward,up = Vector(rotation[:,0]),Vector(-rotation[:,1]),Vector(rotation[:,2])
center = Vector(posed.mean(0)+rotation@([0,-.007,1.309-.00059*171]-bind.mean(0)))
views = []
centers = []
for idx,(name,angle,cx) in enumerate([("Front",0,238),("Turn",-.68,667),("Profile",-math.pi/2,1087),("Back",math.pi,1538)]):
	for h in [0,1]:
		cam = camera(name+(" styled" if h else " form"),0,.261)
		direction = forward*math.cos(angle)+right*math.sin(angle)
		cam.matrix_world = Matrix((up.cross(direction),up,direction)).transposed().to_4x4()
		cam.location = center+direction*3
		cam.data.show_background_images = True
		bg = cam.data.background_images.new()
		bg.image = sheet
		bg.display_depth = 'FRONT'
		bg.alpha = .42
		bg.frame_method = 'FIT'
		bg.scale = sheet.size[0]*.00059/.261
		bg.offset = ((sheet.size[0]/2-cx)*.00059/.261,(679-480*h-sheet.size[1]/2)*.00059/.261)
		views.append(cam)
		centers.append((cx,679-480*h))
scene.camera = views[1]

scene.render.resolution_x = scene.render.resolution_y = 960
scene.render.filepath = '//view.png'
for area in bpy.context.screen.areas:
	if area.type=='VIEW_3D':
		space = area.spaces.active
		space.shading.color_type = 'VERTEX'
		space.overlay.show_floor = False
		space.overlay.show_axis_x = space.overlay.show_axis_y = False
		space.region_3d.view_perspective = 'CAMERA'
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(folder/'Explorer.blend'),compress=True)
scene.display.shading.light = 'FLAT'
scene.display.shading.show_cavity = False
scene.view_settings.exposure = 0
scene.render.resolution_x = scene.render.resolution_y = 640
for index in [0,1,5]:
	layers["07"].hide_render = index==0
	scene.camera = views[index]
	scene.render.filepath = str(folder/("head"+str(index)+".png"))
	bpy.ops.render.render(write_still=True)
# Expose the actual openings without covering them with the eye or oral meshes.
scene.camera = views[0]
layers["07"].hide_render = True
for ob in layers["01"].objects:
	ob.hide_render = ob.name!="face.form"
scene.display.shading.light = "STUDIO"
scene.render.filepath = str(folder/'openings.png')
bpy.ops.render.render(write_still=True)
for ob in layers["01"].objects:
	ob.hide_render = ob.name in {"face.form","face.cilia","face.lashes","face.neck"}
scene.render.filepath = str(folder/'interior.png')
bpy.ops.render.render(write_still=True)
for ob in layers["01"].objects:
	ob.hide_render = False
layers["07"].hide_render = False
scene.display.shading.light = "FLAT"
# Register two orthographic views to the paired photograph. Keep this
# compositor outside the saved fitting scene and the playable package.
scene.render.resolution_x = 800
scene.render.resolution_y = 571
scene.render.film_transparent = True
scene.camera = camera("Registration",0,800*1.33/476,(400-256)*1.33/476,.665+(290-285.5)*1.33/476)
copies = []
for ob in list(body.all_objects):
	copy = ob.copy()
	copy.rotation_euler.z = math.pi
	copy.location.x = (549-256)*1.33/476
	scene.collection.objects.link(copy)
	copies.append(copy)
tree = bpy.data.node_groups.new("Registration","CompositorNodeTree")
scene.compositing_node_group = tree
tree.interface.new_socket(name="Image",in_out="OUTPUT",socket_type="NodeSocketColor")
out = tree.nodes.new("NodeGroupOutput")
photo = tree.nodes.new("CompositorNodeImage")
photo.image = photos["b06b4f98"]
render = tree.nodes.new("CompositorNodeRLayers")
over = tree.nodes.new("CompositorNodeAlphaOver")
colors = [s for s in over.inputs if s.type=="RGBA"]
next(s for s in over.inputs if s.type=="VALUE").default_value = .57
tree.links.new(photo.outputs[0],colors[0])
tree.links.new(render.outputs[0],colors[1])
tree.links.new(over.outputs[0],out.inputs[0])
# Overlay the same eight registered camera frames on the full sheet.
onion = []
for ob in copies:
	ob.hide_render = True
body.hide_render = True
for idx,cam in enumerate(views):
	cx,cy = centers[idx]
	frame = Matrix.Translation(((cx-sheet.size[0]/2)*.00059,(sheet.size[1]/2-cy)*.00059,0)) @ cam.matrix_world.to_3x3().transposed().to_4x4() @ Matrix.Translation(-center)
	for ob in body.all_objects:
		if not (ob.name.startswith("face.") or idx%2 and ob in list(layers["07"].objects)):
			continue
		copy = ob.copy()
		copy.matrix_world = frame @ ob.matrix_world
		scene.collection.objects.link(copy)
		onion.append(copy)
scene.render.resolution_x,scene.render.resolution_y = sheet.size
scene.camera = camera("Head check",0,sheet.size[0]*.00059)
scene.camera.location = (0,0,3)
scene.camera.rotation_euler = (0,0,0)
photo.image = sheet
scene.compositing_node_group = None
scene.render.film_transparent = False
scene.render.filepath = str(folder/'head-views.png')
bpy.ops.render.render(write_still=True)
scene.compositing_node_group = tree
scene.render.film_transparent = True
scene.render.filepath = str(folder/'head-overlay.png')
bpy.ops.render.render(write_still=True)
for ob in onion:
	ob.hide_render = True
body.hide_render = False
for ob in copies:
	ob.hide_render = False
scene.display.shading.light = 'STUDIO'
scene.display.shading.show_cavity = True
scene.view_settings.exposure = .85
photo.image = photos["b06b4f98"]
scene.render.resolution_x = 800
scene.render.resolution_y = 571
scene.camera = bpy.data.objects["Registration"]
scene.render.filepath = str(folder/'onion.png')
bpy.ops.render.render(write_still=True)
scene.compositing_node_group = None
scene.render.film_transparent = False
for ob in copies:
	ob.hide_render = True
scene.render.resolution_x = scene.render.resolution_y = 720
scene.camera = camera("Hairline",.36,.32,0,1.18)
scene.render.filepath = str(folder/'hairline.png')
bpy.ops.render.render(write_still=True)
scene.camera = camera("Leg mount",-1.18,.48,-.02,.56)
scene.render.filepath = str(folder/'carry.png')
bpy.ops.render.render(write_still=True)
scene.render.resolution_x = 1600
scene.render.resolution_y = 920
for i,angle in enumerate([0,.75,math.pi/2,math.pi]):
	for ob in list(body.all_objects):
		copy = ob.copy()
		copy.rotation_euler.z = angle
		copy.location.x = (i-1.5)*.63
		scene.collection.objects.link(copy)
body.hide_render = True
scene.camera = camera('Review',0,2.58)


scene.render.filepath = str(folder/'turnaround.png')
bpy.ops.render.render(write_still=True)

for ob in scene.collection.objects:
	if ob.type=="MESH" and ob.data.name in {"holster","emitter"}:
		ob.hide_render = True
scene.render.filepath = str(folder/'tailoring.png')
bpy.ops.render.render(write_still=True)

# Optional second pose, using the same vertex order as the packed bind pose.
import sys
if '--' in sys.argv:
	pose = json.loads(Path(sys.argv[sys.argv.index('--')+1]).read_text())
	body.hide_render = False
	for ob in scene.collection.objects:
		if ob.type=="MESH":
			ob.hide_render = True
	for ob in body.all_objects:
		if ob.name not in pose:
			continue
		p = np.asarray(pose[ob.name],dtype='f').reshape(-1,3)
		assert len(p)==len(ob.data.vertices)
		ob.data.vertices.foreach_set("co",(p[:,[0,2,1]]*[1,-1,1]).astype('f').ravel())
		ob.data.update()
	scene.render.resolution_x = scene.render.resolution_y = 720
	scene.camera = camera("Drawn",-1.18,.48,-.02,.56)
	scene.render.filepath = str(folder/'drawn.png')
	bpy.ops.render.render(write_still=True)
