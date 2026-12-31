import assert from 'node:assert/strict'
import {join} from 'node:path'
import {fileURLToPath, pathToFileURL} from 'node:url'
import {browserFlags, startOfflineEditor} from '../tools/humanoit/offline.mjs'

const checkout = process.argv[2] || fileURLToPath(new URL('../../humanoit/', import.meta.url))
const load = path => import(pathToFileURL(join(checkout, 'node_modules', path)).href)
const {chromium} = await load('playwright-core/index.mjs')
const {Client} = await load('@modelcontextprotocol/sdk/dist/esm/client/index.js')
const {StdioClientTransport} = await load('@modelcontextprotocol/sdk/dist/esm/client/stdio.js')

const {origin, companionOrigin, close} = await startOfflineEditor(checkout)
let browser
const client = new Client({name: 'offline-editor-check', version: '1'})
const call = (name, args = {}) => client.callTool({name: 'humanoit_' + name, arguments: args})
async function run(name, args) {
	const reply = await call(name, args)
	assert(!reply.isError, reply.content[0].text)
	return reply.structuredContent
}

try {
	assert.notEqual(origin, companionOrigin)
	assert.equal((await fetch(origin + '/companion/manifest.json')).status, 404)
	assert.equal((await fetch(companionOrigin + '/v1/status', {headers: {Origin: 'https://example.invalid'}})).status, 403)
	browser = await chromium.launch({
		channel: 'chrome',
		args: [...browserFlags(origin), '--enable-unsafe-swiftshader'],
	})
	const context = await browser.newContext({locale: 'en-US', viewport: {width: 1440, height: 900}})
	const page = await context.newPage()
	page.setDefaultTimeout(15000)
	const unexpected = []
	page.on('pageerror', error => console.error('Page error:', error.message))
	context.on('request', req => {
		const url = new URL(req.url())
		if (url.protocol.startsWith('http') && ![origin, companionOrigin].includes(url.origin))
			unexpected.push(url.origin)
	})
	await page.addInitScript(() => {
		localStorage.setItem('humanoit-language', 'en')
		Object.defineProperty(navigator, 'clipboard', {value: {writeText() { throw Error('Use manual copy') }}})
	})
	await page.goto(origin + '/')
	await page.getByRole('button', {name: /New Project|新建项目/i}).click()
	const popup = page.waitForEvent('popup')
	await page.getByRole('button', {name: /^(Connect|连接)$/}).click()
	const approval = await popup
	await approval.getByText(origin, {exact: true}).waitFor()
	await approval.getByRole('button', {name: /Allow connection|允许连接/i}).click()
	await page.waitForSelector('html[data-ready=true]', {timeout: 90000})
	assert(await page.evaluate(() => Boolean(navigator.serviceWorker.controller)))

	await page.getByRole('button', {name: /^(Settings|设置)$/}).click()
	const mcp = page.getByRole('button', {name: /AI assistant \(MCP\)|助手.*MCP/i})
	if (!await mcp.isVisible())
		await page.getByRole('button', {name: /^(Integrations|集成)$/}).click()
	await mcp.click()
	await page.getByRole('button', {name: /Enable MCP|启用 MCP/i}).click()
	await page.getByRole('button', {name: /Copy instructions|复制说明/i}).click()
	const pairing = await page.locator('.mcp-pair textarea').inputValue()
	const configuration = JSON.parse(pairing.match(/\{.*\}/)[0])
	const [, code, port] = pairing.match(/with code ([a-f0-9-]+) and port (\d+)/)
	await client.connect(new StdioClientTransport(configuration))
	await run('pair', {code, port: Number(port)})
	assert.equal((await run('inspect')).access, 'inspect')
	const ids = ['face.jawWidth']
	assert((await call('set_controls', {changes: [{id: ids[0], value: 12}]})).isError)
	page.once('dialog', dialog => dialog.accept())
	await page.getByRole('checkbox', {name: /Allow editor control|允许.*控制/i}).check()
	await page.keyboard.press('Escape')
	const [initial] = (await run('list_controls', {ids})).controls
	const value = initial.value === 12 ? 0 : 12
	await run('set_controls', {changes: [{id: initial.id, expected: initial.value, value}]})
	assert.equal((await run('list_controls', {ids})).controls[0].value, value)
	await page.keyboard.press(process.platform === 'darwin' ? 'Meta+z' : 'Control+z')
	assert.equal((await run('list_controls', {ids})).controls[0].value, initial.value)
	assert.deepEqual(unexpected, [])
	const probe = await context.newPage()
	const blocked = await probe.goto('http://offline-check.invalid/').then(
		response => response.status(),
		error => {
			assert.match(error.message, /ERR_HTTP_RESPONSE_CODE_FAILURE/)
			return 403
		},
	)
	assert.equal(blocked, 403)
	await assert.rejects(probe.goto('https://offline-check.invalid/'), /ERR_(TUNNEL_CONNECTION_FAILED|EMPTY_RESPONSE)/)
} catch (error) {
	console.error('Editor:', (await browser?.contexts()[0]?.pages()[0]?.locator('body').innerText())?.slice(0, 1300))
	throw error
} finally {
	await client.close()
	await browser?.close()
	await close()
}
for (const url of [origin, companionOrigin])
	await assert.rejects(fetch(url), error => error.cause?.code === 'ECONNREFUSED')
console.log('Offline webpage, package approval, MCP permissions, edit, undo, blocked egress and port cleanup passed')
