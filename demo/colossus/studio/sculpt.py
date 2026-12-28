"""Author the editable head and export its evaluated Blender geometry."""
import bpy
from math import pi, sin, cos, exp, sqrt
from pathlib import Path
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree
from mathutils.geometry import barycentric_transform
import numpy as np
import json, base64, sys

folder = Path(__file__).resolve().parent
def export():
	graph = bpy.context.evaluated_depsgraph_get()
	groups = {}
	for ob in bpy.context.scene.objects:
		# Hair is laid by fit-hair.mjs.
		if not ob.get('part','').startswith('face.'):
			continue
		obj = ob.evaluated_get(graph)
		mesh = obj.to_mesh()
		mesh.calc_loop_triangles()
		data = groups.setdefault(ob['part'],[[],[],[],[],None])
		n = len(data[0])
		keys = ob.data.shape_keys
		# Always bake the neutral frame, even with an active preview key.
		for v in (keys.key_blocks[0].data if keys else mesh.vertices):
			x,y,z = obj.matrix_world @ v.co
			data[0].append([x,z,-y])
		data[1].extend([v.color[:3] for v in mesh.color_attributes["Paint"].data])
		data[2].extend([[n+j for j in t.vertices] for t in mesh.loop_triangles])
		if keys:
			basis = keys.key_blocks[0]
			channels = [k.name for k in keys.key_blocks][1:]
			channel = '+'.join(channels)
			assert len(channels)==1 or (n==0 and ob['part']=='face.form')
			assert data[4] in (None,channel) and len(basis.data)==len(mesh.vertices)
			data[4] = channel
			for name in channels:
				for b,k in zip(basis.data,keys.key_blocks[name].data):
					x,y,z = ob.matrix_world.to_3x3() @ (k.co-b.co)
					data[3].append((x,z,-y))
		else:
			data[3].extend([(0,0,0)]*len(mesh.vertices))
		obj.to_mesh_clear()
	def encode(a):
		return base64.b64encode(a.tobytes()).decode()
	records = {}
	for key,(p,c,f,delta,channel) in groups.items():
		assert len(p)==len(c) and len(p)<65536
		print(key,len(p),len(f))
		records[key] = [encode(np.rint(np.array(p)*100000).astype('<i4')),encode(np.rint(np.clip(c,0,1)*65535).astype('<u2')),encode(np.array(f,dtype='<u2'))]
		if channel:
			assert len(delta)==len(p)*len(channel.split('+'))
			values = np.rint(np.array(delta)*1e6)
			assert np.abs(values).max()<32767
			records[key].extend([channel,encode(values.astype('<i2'))])
	(folder.parent/'head-data.mjs').write_text('export const headData = '+json.dumps(records,separators=(',',':'))+';\n')
if '--export-head' in sys.argv:
	export()
	sys.exit(0)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
sheet = bpy.data.images.load(str(folder/'head-sheet.png'))
sheet.pack()
unit = .00059
def point(x,y,z):
	return (x*unit,-.007-z*unit,1.309-(y-508)*unit)
def collection(name):
	c = bpy.data.collections.new(name)
	scene.collection.children.link(c)
	return c
base = collection('01 · Head')
features = collection('02 · Eyes and expression')
cameras = collection('05 · Registration')
def rgb(s):
	return np.array([int(s[i:i+2],16)/255 for i in (0,2,4)])**2.2
def mix(a,b,t):
	return a+(b-a)*min(1,max(0,t))
def bell(t):
	return exp(-t*t)
def grid(group,key,name,rows,cols,fn,level=0,flip=False,loop=False):
	p,c,f = [],[],[]
	width = cols if loop else cols+1
	for j in range(rows+1):
		for i in range(width):
			x,y,z,color = fn(i/cols,j/rows)
			p.append(point(x,y,z))
			c.append((*color,1.))
			if j and (loop or i):
				d = j*width+i
				a = j*width+(i-1)%width
				face = [a-width,a,d,d-width]
				f.append(face[::-1] if flip else face)
	mesh = bpy.data.meshes.new(name)
	mesh.from_pydata(p,[],f)
	mesh.update()
	attr = mesh.color_attributes.new(name='Paint',type='FLOAT_COLOR',domain='POINT')
	attr.data.foreach_set('color',np.array(c,dtype='f').ravel())
	mesh.color_attributes.active_color = attr
	mesh.polygons.foreach_set('use_smooth',np.ones(len(f),dtype=bool))
	ob = bpy.data.objects.new(name,mesh)
	group.objects.link(ob)
	ob['part'] = key
	if level:
		mod = ob.modifiers.new('Contour smoothing','SUBSURF')
		mod.levels = mod.render_levels = level
		mod.boundary_smooth = 'PRESERVE_CORNERS'
	return ob

# Sculpt stations: row, half breadth, occiput, face plane, centre relief.
cuts = np.array([[508,.2,-2,1,0],[510,25,-35,28,0],[518,49,-68,58,0],[535,77,-96,84,0],[556,98,-119,105,0],[585,113,-134,126,0],[615,121,-143,138,0],[639,123,-146,143,0],[663,120,-144,140,0],[680,114,-141,136,0],[699,108,-135,132,1],[712,104,-129,133,2],[720,101,-124,135,5],[726,98,-120,137,14],[730,97,-117,138,17],[734,96,-114,139,12],[742,93,-107,139,6],[754,89,-95,138,2],[765,84,-79,135.6,1],[770,81,-68,134.4,1],[774,78.5,-59,133.4,.9],[778,76,-47,132.3,1],[783,72,-30,130.8,1.3],[792,63,3,127,1],[803,46,34,122,0],[812,28,60,118,0],[818,13,79,113,0],[821,.3,98,100,0]],float)
skin,rose,shadow = map(rgb,['ffe4cf','ffaf9a','c07868'])
def surface(x,s):
	y,w,b,f,r = s
	q = max(0,1-(abs(x)/w)**(2+.64*bell((y-690)/64)))
	return (b+f)/2+(f-b)/2*sqrt(q)+r*bell(x/12)+3.5*bell((abs(x)-9)/5)*bell((y-730)/5)-1.4*bell((abs(x)-6)/3)*bell((y-733)/2.5)+2*bell((abs(x)-57)/30)*bell((y-729)/18)
def skull(u,v):
	s = cuts[round(v*(len(cuts)-1))]
	y,w,b,f,r = s
	a = (u-.5)*2*pi
	x = w*sin(a)
	z = surface(x,s) if cos(a)>=0 else (b+f+(f-b)*cos(a))/2
	c = mix(skin,rose,.64*bell((abs(x)-63)/33)*bell((y-729)/22)*max(0,cos(a)))
	c = mix(c,shadow,.18*bell((y-646)/26)*max(0,cos(a)))
	c = mix(c,shadow,.16*bell((y-793)/17)*abs(sin(a))**2)
	# Sculpt the helix and concha directly on the lateral skull.
	rho = sqrt(((z-5)/24)**2+((y-727)/36)**2)
	rim = bell((rho-.74)/.22)
	x += (1 if x>0 else -1)*(17*rim+9*bell(rho/.92)+4*bell((rho-.36)/.13))
	c = mix(c,shadow,.44*bell(rho/.47))
	return x,y,z,mix(c,shadow,.24*max(0,-cos(a)))
cranium = grid(base,'face.form','Cranium • jaw • nasal bridge',len(cuts)-1,64,skull,2,loop=True)
def neck(u,v):
	flare = v**4
	width = 49+6*v+19*flare
	depth = 55+5*v+15*flare
	return width*sin(2*pi*u),750+183*v,7-8*v+depth*cos(2*pi*u),mix(shadow,skin,.33+.5*v)
grid(base,'face.neck','Neck',16,48,neck,1,loop=True)
def plane(x,y):
	return surface(x,[np.interp(y,cuts[:,0],c) for c in cuts.T])
def patch(name,fn,rows=8,cols=24,side=1,key='face.lashes'):
	def pos(u,v):
		x,y,d,c = fn(u,v)
		return side*x,y,(sphere_depth(x,y)+d*.38 if key=="face.amber" else plane(x,y)+d),c
	grid(features,key,name,rows,cols,pos,flip=side<0)
def ellipse(name,x,y,w,h,d,color,side=1,key='face.amber',rows=6):
	def disc(u,v):
		a = -2*pi*u
		return x+w*cos(a)*v,y+h*sin(a)*v,d,color(v,cos(a)*v,sin(a)*v)
	patch(name,disc,rows,48,side,key)
ink,russet = rgb('421a22'),rgb('843333')
# Dimensions in the frontal drawing. Cut the evaluated cheeks, retain their
# actual boundary edges and turn each loop inward to meet the socket wall.
import bmesh
from math import atan2
def xyz(co):
	return co.x/unit,508+(1.309-co.z)/unit,(-.007-co.y)/unit
def eye_center(x,y):
	# Tuck the outer sclera under the curved temple, keeping the cornea convex.
	return min(98-.37*(abs(x)-56),plane(x,y)-25)
def sphere_depth(x,y):
	q = ((abs(x)-56)/41)**2+((y-690)/39)**2
	return eye_center(x,y)+29*sqrt(max(0,1-q))
def open_face(ob):
	graph = bpy.context.evaluated_depsgraph_get()
	mesh = bpy.data.meshes.new_from_object(ob.evaluated_get(graph))
	# Sample the continuous paint before cutting out the sockets.
	mesh.calc_loop_triangles()
	points = [v.co.copy() for v in mesh.vertices]
	tris   = [tuple(t.vertices) for t in mesh.loop_triangles]
	colors = [Vector(v.color[:3]) for v in mesh.color_attributes['Paint'].data]
	tree   = BVHTree.FromPolygons(points,tris,all_triangles=True)
	def face_color(x,y):
		hit,_,index,_ = tree.ray_cast(point(x,y,250),(0,1,0))
		ids = tris[index]
		return np.array(barycentric_transform(hit,*(points[i] for i in ids),*(colors[i] for i in ids)))
	ob.modifiers.clear()
	ob.data = mesh
	bm = bmesh.new()
	bm.from_mesh(mesh)
	paint = bm.verts.layers.float_color['Paint']
	def radius(x,y):
		if y>747:
			return (x/19)**2+((y-773)/13)**2
		return ((abs(x)-56)/33)**2+((y-690+2.6*(abs(x)-56)/33 )/30)**2
	cut = []
	for f in bm.faces:
		x,y,z = xyz(f.calc_center_median())
		if z>60 and radius(x,y)<1:
			cut.append(f)
	bmesh.ops.delete(bm,geom=cut,context='FACES')
	# Walk the actual open edges, not a duplicate ellipse on top of the skin.
	transition = set()
	targets = {'Blink':{},'Speak':{}}
	for label,sign in [('Orbit L',-1),('Orbit R',1),('Lip rim',0)]:
		mouth = sign==0
		links = {}
		for e in bm.edges:
			if not e.is_boundary:
				continue
			x,y,z = xyz((e.verts[0].co+e.verts[1].co)*.5)
			if z>60 and ((mouth and 750<y<797) or (not mouth and 645<y<733 and sign*x>0)):
				for v in e.verts:
					links.setdefault(v,[]).append(e.other_vert(v))
		assert len(links)>12 and len(links)%2==0 and all(len(q)==2 for q in links.values()),label
		def phase(v):
			x,y,_ = xyz(v.co)
			return atan2((y-773)/13,x/19) if mouth else atan2((y-690+2.6*(abs(x)-56)/33)/30,(abs(x)-56)/33)
		first = min(links,key=lambda v:abs(phase(v)))
		last = [first,max(links[first],key=phase)]
		while len(last)<len(links):
			last.append(next(v for v in links[last[-1]] if v!=last[-2]))
		assert len(set(last))==len(links) and first in links[last[-1]]
		n = len(last)
		ob[label] = n
		print(label,n)
		# Redistribute the first transition loops by arclength. The original
		# edge remains shared; subsequent loops pair upper and lower margins.
		offset = np.unwrap([phase(v) for v in last])-np.arange(n)*2*pi/n
		shift = round(offset.mean()*n/(2*pi))
		last = [last[(j-shift)%n] for j in range(n)]
		# Relax the staircase cut into the cheek without moving the free rim.
		zone = set(last)
		for _ in range(3):
			zone.update({e.other_vert(v) for v in zone for e in v.link_edges})
		transition.update(zone)
		target = targets['Speak' if mouth else 'Blink']
		def profile(a,t,active):
			u,w = cos(a),sin(a)
			if mouth:
				x = (15.5-(5.4 if active else 3.5)*t)*u
				line = 773-.65*u*u+.35*bell(u/.2)
				gap = 6.35 if active else .055
				y = line+w*(10.2*(1-t)+gap*t)
				roll = (1.35+.65*bell((abs(u)-.32)/.22)) if w<0 else 2.05
				z = plane(x,y)+abs(w)*(roll*sin(pi*t*t)**1.45+.55*t*t)
				c = mix(face_color(x,y),rgb('eb998c'),.32*t*abs(w))
				c = mix(c,russet,max(0,(t-.84)*6))
			else:
				x = sign*(56+(29-3*t)*u)
				line = 690-2.6*u
				edge = 4.5*w*w+.04*w if active else (17.8 if w<0 else 19)*w
				y = line+26*w*(1-t)+t*edge
				base_z = plane(x,y)
				clearance = max(0,sphere_depth(x,y)+2.6-base_z)
				z = base_z+clearance*min(1,2.6*t)+.85*sin(pi*t)*abs(w)
				if active:
					z += 1.2*w*w*t
				c = mix(face_color(x,y),rgb('db9883'),t*t*.14)
				if w<0:
					c = mix(c,russet,.35*bell((t-.28)/.1)*abs(w))
					c = mix(c,ink,(t-.74)*5)
				else:
					c = mix(c,russet,(t-.88)*5*abs(w))
			return x,y,z,c
		for step in range(16):
			t = min(1,step/12)
			ring = []
			for j in range(n):
				a = 2*pi*j/n
				x,y,z,c = profile(a,t,False)
				X,Y,Z,_ = profile(a,t,True)
				if step>12:
					# Turn the free margin inward into the socket or oral cavity.
					depth = (step-12)*(2.7 if mouth else 1.65)
					z -= depth
					Z -= depth
					c = mix(c,rgb('481820') if mouth else ink,(step-12)/3)
				v = bm.verts.new(point(x,y,z))
				v[paint] = (*c,1)
				if step:
					target[v] = point(X,Y,Z)
				else:
					transition.add(v)
				ring.append(v)
			for j in range(n):
				bm.faces.new((last[j-1],last[j],ring[j],ring[j-1])).smooth = True
			last = ring
	for _ in range(7):
		bmesh.ops.smooth_vert(bm,verts=list(transition),factor=.68,use_axis_x=True,use_axis_y=True,use_axis_z=True)
	for v in transition:
		x,y,_ = xyz(v.co)
		v.co = tree.ray_cast(point(x,y,250),(0,1,0))[0]
		v[paint] = (*face_color(x,y),1)
	for v in bm.verts:
		x,y,z = xyz(v.co)
		if z<110 or abs(x)>19 or not 699<y<745:
			continue
		wing = bell((abs(x)-8)/4.4)*bell((y-729)/4)
		nostril = bell((abs(x)-5.8)/2.5)*bell((y-732)/1.9)
		tip = bell(x/5)*bell((y-725)/3.1)
		v.co = point(x,y,z+1.6*wing-2*nostril+tip)
		c = mix(np.array(v[paint][:3]),shadow,.55*nostril+.22*bell((y-733)/4)*bell(x/11))
		v[paint] = (*mix(c,rgb('fff8eb'),.7*tip),1)
	bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces))
	bm.verts.index_update()
	deltas = {key:{v.index:p for v,p in group.items()} for key,group in targets.items()}
	bm.to_mesh(mesh)
	bm.free()
	mesh.update()
	ob.shape_key_add(name='Basis')
	for name,positions in deltas.items():
		key = ob.shape_key_add(name=name,from_mix=False)
		for j,p in positions.items():
			key.data[j].co = p
		key.value = 0
	ob.active_shape_key_index = 0
open_face(cranium)


# Closed volumes including the rear hemisphere. Weld the two polar fans.
def volume(key,name,fn,rows=20,cols=40):
	def sample(u,v):
		a,b = u*2*pi,(v-.5)*pi
		return fn(sin(a)*cos(b),sin(b),cos(a)*cos(b))
	ob = grid(features,key,name,rows,cols,sample,loop=True)
	bm = bmesh.new()
	bm.from_mesh(ob.data)
	bmesh.ops.remove_doubles(bm,verts=list(bm.verts),dist=.0000001)
	bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces))
	assert all(e.is_manifold for e in bm.edges),name
	bm.to_mesh(ob.data)
	bm.free()
	ob.data.update()
	return ob
def shape(ob,name,func):
	ob.shape_key_add(name='Basis')
	key = ob.shape_key_add(name=name)
	for j,p in enumerate(key.data):
		p.co = point(*func(j,*xyz(p.co)))
	key.value = 0
	ob.active_shape_key_index = 0
	if name=='Look':
		key.slider_min = -1
for side in [-1,1]:
	def globe(x,y,z):
		return side*(56+41*x),690+39*y,eye_center(56+41*x,690+39*y)+29*z,mix(rgb('fffaf4'),rgb('b08c90'),max(0,-y-.1))
	volume('face.sclera','Globe '+str(side),globe,36,72)
	for i in range(3):
		def lash(u,v,closed=False):
			x = 72+4*i+(4+i)*u
			y = (693-i*2 if closed else 674+5*i)-(6-3*i)*u+(1-u)*v*3
			return side*x,y,max(plane(x,y),sphere_depth(x,y))+3.2,ink
		ob = grid(features,'face.cilia','Outer lashes',2,8,lash,flip=side<0)
		shape(ob,'Blink',lambda j,*_:lash((j%9)/8,(j//9)/2,True)[:3])
def inner(u,v):
	a = u*2*pi
	r = (1+1.3*sin(pi*v))*(1-v**7)
	return 10.8*r*cos(a),773+6.8*r*sin(a),128-27*v,mix(rgb('783338'),rgb('310e1d'),v*2)
grid(features,'face.cavity','Oral vault',18,56,inner,loop=True)
volume('face.tongue','Tongue',lambda x,y,z:(x*7.8,781+4.3*y,119+8.5*z-.4*y,mix(rgb('ce5b65'),rgb('ffafa3'),z)),18,32)
for lower in [False,True]:
	for j in range(-3,3):
		cx = 3.55*(j+.5)
		def tooth(x,y,z):
			return cx+1.75*np.cbrt(x),(781.4 if lower else 765.6)+3.35*np.cbrt(y),124-.046*cx*cx+2.2*z,mix(rgb('b87269'),rgb('ffefdc'),z)
		volume('face.teeth',('Lower' if lower else 'Upper')+' tooth',tooth,10,16)
for sign in [-1,1]:
	def iris(r,x,y):
		c = mix(rgb('63251b'),rgb('ee8c1a'),.48+.8*y)
		c = mix(c,rgb('ffdf55'),(y-.12)*1.9)
		c = mix(c,rgb('fff293'),bell((r-.69)/.14)*max(0,y))
		return mix(c,ink,(r-.88)*9)
	ellipse('Amber iris',56,691,16.5,19.3,2.2,iris,sign,rows=18)
	ellipse('Pupil',56,691,4.9,7.6,2.8,lambda r,x,y:mix(rgb('471523'),rgb('aa4c16'),.55+.5*y),sign)
	for dx,y,w,h in [(-10,680,4.2,5.2),(9,684,2.3,2.8),(12,701,2.5,2),(-6,709,3.6,2.4),(4,714,2.5,1.1)]:
		ellipse('Catchlight',56+sign*dx*.8,691+(y-691)*.74,w*.87,h*.87,3.6,lambda *a:rgb('fffcef'),sign,rows=2)
	for y,w,start,bow,size in [(629,68,31,13,4)]:
		patch('Brow and lid contour',lambda u,v:(start+w*u,y-bow*sin(pi*u)+(v-.5)*size*sin(pi*u)**.6,3.9,mix(ink,russet,v)),3,32,sign)
# The iris slides over the curved anterior surface while the sclera stays seated.
for ob in features.objects:
	if ob['part']=='face.amber':
		shape(ob,'Look',lambda j,x,y,z:(x+3,y,z+sphere_depth(x+3,y)-sphere_depth(x,y)))
	elif ob['part']=='face.tongue':
		shape(ob,'Speak',lambda j,x,y,z:(x,y+1.5,z+1.4))
	elif ob.name.startswith('Lower tooth'):
		shape(ob,'Speak',lambda j,x,y,z:(x,y+2,z))
for title,a,cx in [('Front',0,238),('Turn',-.68,667),('Side',-pi/2,1087),('Back',pi,1538)]:
	for h in [0,1]:
		cam = bpy.data.cameras.new(title)
		cam.type = 'ORTHO'
		cam.ortho_scale = .261
		ob = bpy.data.objects.new(title+(' · style' if h else ' · form'),cam)
		cameras.objects.link(ob)
		ob.location = Vector(point(0,679,0))+Vector((3*sin(a),-3*cos(a),0))
		ob.rotation_euler = (pi/2,0,a)
		cam.show_background_images = True
		bg = cam.background_images.new()
		bg.image = sheet
		bg.display_depth = 'FRONT'
		bg.alpha = .38
		bg.frame_method = 'FIT'
		bg.scale = sheet.size[0]*unit/.261
		bg.offset = ((sheet.size[0]/2-cx)*unit/.261,(679-480*h-sheet.size[1]/2)*unit/.261)
		if not a and h:
			scene.camera = ob
scene.render.engine = 'BLENDER_WORKBENCH'
scene.render.resolution_x = scene.render.resolution_y = 1200
scene.view_settings.view_transform = 'Standard'
for area in bpy.context.screen.areas:
	if area.type=='VIEW_3D':
		space = area.spaces.active
		space.shading.color_type = 'VERTEX'
		space.shading.light = 'FLAT'
		space.overlay.show_overlays = False
		space.region_3d.view_perspective = 'CAMERA'
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(folder/'Head.blend'),compress=True)
export()
