import {spawn} from 'node:child_process'
import {once} from 'node:events'
import {createReadStream} from 'node:fs'
import {access, mkdtemp, readFile, realpath, rm, stat} from 'node:fs/promises'
import {createServer} from 'node:http'
import {tmpdir} from 'node:os'
import {dirname, extname, join, resolve} from 'node:path'
import {pipeline} from 'node:stream/promises'
import {fileURLToPath, pathToFileURL} from 'node:url'

const host = '127.0.0.1'
const defaultCheckout = fileURLToPath(new URL('../../../humanoit/', import.meta.url))
const chrome = '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'
const companionPlaceholder = 'http://127.0.0.1:5868'
const types = new Map([
	['.html', 'text/html; charset=utf-8'], ['.js', 'text/javascript; charset=utf-8'],
	['.css', 'text/css; charset=utf-8'], ['.json', 'application/json'], ['.txt', 'text/plain; charset=utf-8'],
	['.wasm', 'application/wasm'], ['.woff2', 'font/woff2'], ['.woff', 'font/woff'],
	['.jpg', 'image/jpeg'], ['.png', 'image/png'], ['.webp', 'image/webp'], ['.svg', 'image/svg+xml'],
])
const load = (checkout, path) => import(pathToFileURL(join(checkout, path)).href)
const address = server => 'http://' + host + ':' + server.address().port

async function listen(server) {
	server.listen(0, host)
	await once(server, 'listening')
	return address(server)
}

async function close(server) {
	if (!server?.listening)
		return
	const done = once(server, 'close')
	server.close()
	server.closeAllConnections()
	await done
}

export async function startOfflineEditor(checkout = defaultCheckout) {
	checkout = await realpath(checkout)
	const {companionPaths} = await load(checkout, 'services/companion-install.mjs')
	const data     = join(dirname(checkout), 'private-data')
	const paths    = companionPaths(data, {})
	const web      = await realpath(join(checkout, 'output/web'))
	const manifest = await readFile(join(checkout, 'services/web-assets.txt'), 'utf8')
	const assets   = new Set(['editor.html', 'pack-worker.js', ...manifest.trim().split(/\r?\n/)])
	await access(join(web, 'editor.html'))
	await access(join(web, 'pack-worker.js'))
	await access(paths.root)

	const {createCompanion} = await load(checkout, 'companion/server.mjs')
	const {chooseBridgePort} = await load(checkout, 'companion/main.mjs')
	const {mcpPorts} = await load(checkout, 'companion/ports.mjs')
	const {packageRoutes} = await load(checkout, 'services/package-catalog.mjs')
	const {packageHandler} = await load(checkout, 'services/package-service.mjs')
	const {libraryProtocol} = await load(checkout, 'services/content-catalog.mjs')
	const packages = packageHandler({
		...paths,
		download() { throw Error('Downloads are disabled in offline sessions.') },
	})

	let origin, companionOrigin, policy, companion
	const editor = createServer(async (req, res) => {
		const path = req.url?.split('?')[0]
		if (req.headers.host !== new URL(origin).host || !['GET', 'HEAD'].includes(req.method) || !path?.startsWith('/'))
			return res.writeHead(403).end()

		const key = ['/', '/editor'].includes(path) ? 'editor.html' : path.slice(1)
		if (!assets.has(key) && !/^assets\/[\w.-]+$/.test(key))
			return res.writeHead(404).end()

		try {
			const file = join(web, key)
			if (await realpath(file) !== file || !(await stat(file)).isFile())
				return res.writeHead(404).end()

			res.writeHead(200, {
				'Cache-Control': 'no-store',
				'Content-Security-Policy': policy,
				'Content-Type': types.get(extname(file)) || 'application/octet-stream',
				'Referrer-Policy': 'no-referrer',
				'X-Content-Type-Options': 'nosniff',
			})
			if (req.method === 'HEAD')
				return res.end()
			if (extname(file) === '.js') {
				// The production build uses a fixed Companion URL. Change only the
				// served copy so the installed build remains untouched.
				return res.end((await readFile(file, 'utf8')).replaceAll(companionPlaceholder, companionOrigin))
			}
			await pipeline(createReadStream(file), res)
		} catch {
			if (res.headersSent)
				res.destroy()
			else
				res.writeHead(404).end()
		}
	})
	// This HTTP listener doubles as a deny-only proxy for non-loopback URLs.
	editor.on('connect', (_req, socket) => {
		socket.end('HTTP/1.1 403 Forbidden\r\nConnection: close\r\nContent-Length: 0\r\n\r\n')
	})

	try {
		origin = await listen(editor)
		companion = createCompanion({
			origins: [origin],
			port: 0,
			async capabilities(feature) {
				const result = {
					connection: {available: true},
					packages: {available: true, tools: false, library: libraryProtocol},
				}
				if (!feature || feature === 'mcp') {
					const port = await chooseBridgePort()
					result.mcp = port ? {
						available: true,
						backend: 'stdio',
						port,
						command: process.execPath,
						args: [join(checkout, 'mcp/server.mjs')],
					} : {available: false, reason: 'The local MCP ports are busy.'}
				}
				return feature ? {[feature]: result[feature] ?? {available: false}} : result
			},
			services(req, res) {
				if (req.method === 'GET' && packageRoutes.get(req.url)?.includes('GET'))
					return packages(req, res, () => res.writeHead(404).end())
				res.writeHead(403).end()
			},
		})
		companionOrigin = await listen(companion)
		policy = [
			"default-src 'none'", "base-uri 'none'", "form-action 'none'", "frame-ancestors 'none'",
			"script-src 'self' 'wasm-unsafe-eval'", "style-src 'self' 'unsafe-inline'",
			"worker-src 'self' blob:", "img-src 'self' blob: data:", "font-src 'self' data:",
			"media-src 'self' blob: data:",
			["connect-src 'self' data: blob:", companionOrigin, ...mcpPorts.map(port => 'ws://' + host + ':' + port)].join(' '),
		].join('; ')
	} catch (error) {
		await close(companion)
		await close(editor)
		throw error
	}

	return {
		origin,
		companionOrigin,
		async close() {
			await close(companion)
			await close(editor)
		},
	}
}

export function browserFlags(origin) {
	return [
		'--no-first-run', '--no-default-browser-check', '--disable-background-networking',
		'--disable-component-update', '--disable-extensions', '--disable-quic', '--disable-sync',
		'--disable-background-mode', '--force-webrtc-ip-handling-policy=disable_non_proxied_udp',
		'--no-pings', '--proxy-server=' + origin,
		'--proxy-bypass-list=<-loopback>;127.0.0.1',
		'--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1',
	]
}

async function main() {
	if (process.argv.length > 3)
		throw Error('Usage: node tools/humanoit/offline.mjs [Humanoit checkout]')

	const browser = process.env.HUMANOIT_BROWSER || chrome
	await access(browser)
	const profile = await mkdtemp(join(tmpdir(), 'humanoit-offline-'))
	let editor, child, force, stopping = false
	const stop = () => {
		stopping = true
		if (child?.pid && !force) {
			child.kill()
			force = setTimeout(() => child.kill('SIGKILL'), 5000)
		}
	}
	process.on('SIGINT', stop)
	process.on('SIGTERM', stop)
	try {
		editor = await startOfflineEditor(process.argv[2])
		if (stopping)
			return
		const url = editor.origin + '/'
		child = spawn(browser, ['--user-data-dir=' + profile, ...browserFlags(editor.origin), '--app=' + url], {
			stdio: 'ignore',
		})
		const exited = once(child, 'exit')
		const deadline = setTimeout(stop, 2 * 60 * 60 * 1000)
		try {
			console.log('Humanoit: ' + url + ' (press Ctrl+C when finished)')
			await exited
		} finally {
			clearTimeout(deadline)
		}
	} finally {
		clearTimeout(force)
		await editor?.close()
		await rm(profile, {recursive: true, force: true})
		process.off('SIGINT', stop)
		process.off('SIGTERM', stop)
	}
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
	main().catch(error => {
		console.error(error.message)
		process.exitCode = 1
	})
}
