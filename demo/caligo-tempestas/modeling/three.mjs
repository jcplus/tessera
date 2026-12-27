// The page loads three.js as a plain script. The checks run the same file.
import {readFileSync} from 'node:fs';
import vm from 'node:vm';

const file = new URL('../vendor/three.js', import.meta.url);
export default vm.runInThisContext(readFileSync(file, 'utf8') + '\n;THREE', {filename: file.pathname});
