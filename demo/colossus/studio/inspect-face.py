"""Inspect the editable face without colour, lashes or attached organs."""
import bpy, bmesh
from pathlib import Path
folder = Path(__file__).resolve().parent
scene = bpy.context.scene
face, = [o for o in scene.objects if o.get('part')=='face.form']
for ob in scene.objects:
	ob.hide_render = ob.type=='MESH' and ob!=face
bm = bmesh.new()
bm.from_mesh(face.data)
assert all(e.is_boundary or e.is_manifold for e in bm.edges)
assert all(v.is_manifold for v in bm.verts)
bm.free()
scene.render.engine = 'BLENDER_WORKBENCH'
scene.display.shading.color_type = 'OBJECT'
scene.display.shading.light = 'STUDIO'
scene.display.shading.show_specular_highlight = False
scene.world = bpy.data.worlds.new('Backdrop')
scene.world.color = (.15,.17,.21)
face.color = (.62,.63,.65,1)
cam = scene.camera
cam.data.show_background_images = False
cam.data.ortho_scale = .126
cam.location.z = 1.184
scene.render.resolution_x = scene.render.resolution_y = 860
def render(name):
	scene.render.filepath = str(folder/(name+'.png'))
	bpy.ops.render.render(write_still=True)
render('face-clay')
face.data.shape_keys.key_blocks['Speak'].value = .85
face.data.shape_keys.key_blocks['Blink'].value = .5
wire = face.copy()
scene.collection.objects.link(wire)
wire.color = (.012,.02,.03,1)
mod = wire.modifiers.new('Topology','WIREFRAME')
mod.thickness = .000095
mod.offset = 1
mod.use_even_offset = False
mod.use_boundary = True
render('face-wire')
