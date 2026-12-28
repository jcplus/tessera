import { headData } from "./head-data.mjs";
import { hairData } from "./hair-data.mjs";

// Decode the head and the hair laid on it, in millimetres in the bind frame.
export function headParts() {
	const bytes = s=>Uint8Array.from(atob(s),c=>c.charCodeAt(0)).buffer;
	return Object.entries({...headData,...hairData}).map(([name,[xyz,rgb,tri,channel,data]])=>({
		channel,delta:data?Float32Array.from(new Int16Array(bytes(data)),v=>v*1e-6):null,
		name,head:true,hair:!name.startsWith("face."),
		p:Float32Array.from(new Int32Array(bytes(xyz)),v=>v/100),
		colors:Float32Array.from(new Uint16Array(bytes(rgb)),v=>v/65535),
		faces:new Uint16Array(bytes(tri))
	}));
}
