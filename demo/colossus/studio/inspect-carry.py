"""Inspect packed gear in its local thigh axes, without changing the source file."""
import bpy, json, base64, math
from pathlib import Path
from mathutils import Matrix,Vector
folder = Path(__file__).resolve().parent
scene = bpy.context.scene
page = (folder.parents[1]/'mistborne-depths.html').read_text()
layout = json.loads(base64.b64decode(page.split('id="m-layout">')[1].split('<')[0]))
anchor = next(x for x in layout if x['name']=='holster')['anchors'][0]
hip = Matrix([anchor[i:i+4] for i in (0,4,8)]+[[0,0,0,1]])
origin = hip @ Vector((-.153,.583,.016))
axes = Matrix.Rotation(math.pi/2,4,'X')
world = axes @ hip.to_3x3().transposed().to_4x4() @ Matrix.Translation(-origin) @ axes.inverted()
scene.display.shading.color_type = 'VERTEX'
scene.display.shading.light = 'STUDIO'
scene.display.shading.show_cavity = False
scene.render.resolution_x = 1240
scene.render.resolution_y = 780
scene.render.resolution_percentage = 100
scene.view_settings.exposure = .6
for ob in scene.objects:
	ob.hide_render = ob.type=='MESH'
cam = scene.camera
cam.data.show_background_images = False
cam.location = (0,-3,0)
cam.rotation_euler = (math.pi/2,0,0)
def display(key):
	ob = bpy.data.objects[key]
	ob.data.transform(world)
	ob.hide_render = False
	ob.data.polygons.foreach_set('use_smooth',[False]*len(ob.data.polygons))
	return ob
def render(name,scale):
	cam.data.ortho_scale = scale
	scene.render.filepath = str(folder/(name+'.png'))
	bpy.ops.render.render(write_still=True)
gun = display('emitter')
view = Matrix(((0,0,1),(-1,0,0),(0,-1,0)))
gun.rotation_euler = view.to_euler()
gun.location = (.038,0,.086)
for x,angle in [(-.137,-math.pi/2),(.137,math.pi/2)]:
	copy = gun.copy()
	scene.collection.objects.link(copy)
	copy.rotation_euler = (Matrix.Rotation(angle,3,"Z") @ view).to_euler()
	copy.location.x = x
copy = gun.copy()
scene.collection.objects.link(copy)
copy.rotation_euler = (Matrix.Rotation(.27,3,"X") @ Matrix.Rotation(math.pi*1.16,3,"Z") @ view).to_euler()
copy.location = (-.034,0,-.036)
render('sidearm',.41)
scene.display.shading.color_type = 'SINGLE'
render('sidearm-clay',.41)
for ob in scene.objects:
	if ob.type=='MESH':
		ob.hide_render = True
for name in ['holster','trousers.L.1','trousers.L.2','trousers.L.3','trousers.L.loopTop','trousers.L.loopLow']:
	ob = display(name)
	ob.location.z = .06
	ob.rotation_euler.z = -.25
scene.display.shading.color_type = 'VERTEX'
cam.location.x = .06
render('saddle',.345)
for name in ['holster','emitter']:
	ob = bpy.data.objects[name]
	ob.hide_render = False
	ob.show_wire = True
	ob.show_all_edges = True
	ob.rotation_euler = (0,0,-1.35)
	ob.location = (.02 if name=='holster' else .13,0,.06)
	mod = ob.modifiers.new('Topology','WIREFRAME')
	mod.thickness = .00032
	mod.use_boundary = True
	mod.use_even_offset = False
for ob in scene.objects:
	if ob.name.startswith('trousers.'):
		ob.hide_render = True
render('carry-wire',.34)
